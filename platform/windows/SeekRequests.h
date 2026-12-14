#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>

// One UI producer and one playback worker per session. Hold the mutex only
// while transferring a request. Decoder and audio-device calls stay outside.
class SeekRequests final {
public:
    struct Request {
        uint64_t sequence;
        uint64_t positionMs;
    };

    bool submit(uint64_t positionMs) {
        std::scoped_lock lock(mutex_);
        if (closed_) return false;
        next_ = Request{++submitted_, positionMs};
        return true;
    }

    std::optional<Request> take() {
        std::scoped_lock lock(mutex_);
        return std::exchange(next_, std::nullopt);
    }

    void complete(const Request& request) {
        std::scoped_lock lock(mutex_);
        // If another seek arrived during decoding it remains pending.
        if (!closed_) completed_ = request.sequence;
    }

    bool pending() const {
        std::scoped_lock lock(mutex_);
        return completed_ != submitted_;
    }

    // At EOF either the UI already submitted a seek (the worker stays alive)
    // or the worker owns termination (the UI must reopen for a new track).
    bool closeIfIdle() {
        std::scoped_lock lock(mutex_);
        if (completed_ != submitted_) return false;
        closed_ = true;
        return true;
    }

    void close() {
        std::scoped_lock lock(mutex_);
        closed_ = true;
        next_.reset();
        completed_ = submitted_;
    }

private:
    mutable std::mutex mutex_;
    bool closed_ = false;
    std::optional<Request> next_;
    uint64_t submitted_ = 0;
    uint64_t completed_ = 0;
};
