#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace crystune::ui {

template <typename Key, typename Value>
class AsyncResult final {
public:
    struct Request {
        uint64_t generation = 0;
        std::unique_ptr<Value> retired;
    };

    std::optional<Request> begin(Key key) {
        std::scoped_lock lock(mutex_);
        if (closed_ || (key_ && *key_ == key)) return std::nullopt;
        key_ = std::move(key);
        pending_ = true;
        const auto generation = generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
        return Request{generation, std::move(result_)};
    }

    bool current(uint64_t generation) const noexcept {
        return generation_.load(std::memory_order_acquire) == generation;
    }

    const std::atomic<uint64_t>& generationToken() const noexcept { return generation_; }

    bool matches(const Key& key) const {
        std::scoped_lock lock(mutex_);
        return !closed_ && key_ && *key_ == key;
    }

    bool publish(uint64_t generation, Value value) {
        auto result = std::make_unique<Value>(std::move(value));
        std::scoped_lock lock(mutex_);
        if (closed_ || !pending_ || !current(generation)) return false;
        result_ = std::move(result);
        pending_ = false;
        return true;
    }

    std::unique_ptr<Value> take() {
        std::scoped_lock lock(mutex_);
        return std::move(result_);
    }

    std::unique_ptr<Value> invalidate() {
        std::scoped_lock lock(mutex_);
        generation_.fetch_add(1, std::memory_order_acq_rel);
        key_.reset();
        pending_ = false;
        return std::move(result_);
    }

    std::unique_ptr<Value> close() {
        std::scoped_lock lock(mutex_);
        closed_ = true;
        generation_.fetch_add(1, std::memory_order_acq_rel);
        key_.reset();
        pending_ = false;
        return std::move(result_);
    }

private:
    mutable std::mutex mutex_;
    std::atomic<uint64_t> generation_{0};
    std::optional<Key> key_;
    std::unique_ptr<Value> result_;
    bool pending_ = false;
    bool closed_ = false;
};

template <typename Value>
void discardInBackground(std::unique_ptr<Value> value) {
    if (value) std::thread([value = std::move(value)] {}).detach();
}

template <typename Key, typename Value, typename Load>
bool startAsyncOnce(const std::shared_ptr<AsyncResult<Key, Value>>& mailbox,
                    Key key, Load load) {
    auto request = mailbox->begin(std::move(key));
    if (!request) return false;
    const uint64_t generation = request->generation;
    std::thread([mailbox, generation, load = std::move(load),
                 retired = std::move(request->retired)]() mutable {
        retired.reset();
        if (!mailbox->current(generation)) return;
        Value result{};
        try {
            result = load(generation);
        } catch (...) {
        }
        mailbox->publish(generation, std::move(result));
    }).detach();
    return true;
}

class SerialTaskQueue final {
public:
    bool submit(std::function<void()> task) {
        std::scoped_lock lock(state_->mutex);
        if (state_->closed) return false;
        state_->tasks.push_back(std::move(task));
        if (state_->running) return true;
        state_->running = true;
        try {
            std::thread([state = state_] {
                for (;;) {
                    std::function<void()> task;
                    {
                        std::scoped_lock lock(state->mutex);
                        if (state->tasks.empty()) {
                            state->running = false;
                            return;
                        }
                        task = std::move(state->tasks.front());
                        state->tasks.pop_front();
                    }
                    try {
                        task();
                    } catch (...) {
                    }
                }
            }).detach();
        } catch (...) {
            state_->tasks.pop_back();
            state_->running = false;
            return false;
        }
        return true;
    }

    void close() {
        std::deque<std::function<void()>> retired;
        {
            std::scoped_lock lock(state_->mutex);
            state_->closed = true;
            retired.swap(state_->tasks);
        }
    }

private:
    struct State {
        std::mutex mutex;
        std::deque<std::function<void()>> tasks;
        bool running = false;
        bool closed = false;
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
};

}
