#include "UiAsync.h"
#include "TestChecks.h"

#include <chrono>
#include <condition_variable>
#include <future>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

using namespace std::chrono_literals;

struct Gate {
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false;
    bool released = false;

    void block() {
        std::unique_lock lock(mutex);
        entered = true;
        changed.notify_all();
        changed.wait(lock, [&] { return released; });
    }

    void waitUntilEntered() {
        std::unique_lock lock(mutex);
        CHECK(changed.wait_for(lock, 2s, [&] { return entered; }));
    }

    void release() {
        std::scoped_lock lock(mutex);
        released = true;
        changed.notify_all();
    }
};

template <typename Predicate>
void waitUntil(Predicate predicate) {
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (!predicate()) {
        CHECK(std::chrono::steady_clock::now() < deadline);
        std::this_thread::sleep_for(1ms);
    }
}

using Target = std::pair<int, int>;
using Mailbox = crystune::ui::AsyncResult<Target, int>;

std::unique_ptr<int> waitForResult(const std::shared_ptr<Mailbox>& mailbox) {
    std::unique_ptr<int> result;
    waitUntil([&] {
        result = mailbox->take();
        return static_cast<bool>(result);
    });
    return result;
}

void failedAndSuccessfulTargetsAreTriedOnce() {
    auto mailbox = std::make_shared<Mailbox>();
    std::atomic<int> attempts{0};
    const Target first{1, 2};
    auto failingLoad = [&](uint64_t) -> int {
        ++attempts;
        throw std::runtime_error("simulated inaccessible file");
    };
    CHECK(crystune::ui::startAsyncOnce(mailbox, first, failingLoad));
    CHECK(*waitForResult(mailbox) == 0);
    for (int tick = 0; tick < 300; ++tick) {
        CHECK(!crystune::ui::startAsyncOnce(mailbox, first, failingLoad));
    }
    CHECK(attempts == 1);

    mailbox->invalidate();
    CHECK(crystune::ui::startAsyncOnce(mailbox, first, [&](uint64_t) {
        ++attempts;
        return 42;
    }));
    CHECK(*waitForResult(mailbox) == 42);
    CHECK(!crystune::ui::startAsyncOnce(mailbox, first, failingLoad));

    const Target nextSource{3, 2};
    CHECK(crystune::ui::startAsyncOnce(mailbox, nextSource, failingLoad));
    CHECK(*waitForResult(mailbox) == 0);
    CHECK(attempts == 3);
}

void replacementDoesNotWaitForOldIoOrAcceptItsResult() {
    auto mailbox = std::make_shared<Mailbox>();
    auto gate = std::make_shared<Gate>();
    auto oldFinished = std::make_shared<std::promise<void>>();
    auto oldDone = oldFinished->get_future();
    CHECK(crystune::ui::startAsyncOnce(mailbox, Target{1, 2}, [gate, oldFinished](uint64_t) {
        gate->block();
        oldFinished->set_value();
        return 12;
    }));
    gate->waitUntilEntered();

    CHECK(crystune::ui::startAsyncOnce(mailbox, Target{4, 5}, [](uint64_t) { return 45; }));
    CHECK(*waitForResult(mailbox) == 45);
    CHECK(oldDone.wait_for(0ms) == std::future_status::timeout);
    gate->release();
    CHECK(oldDone.wait_for(2s) == std::future_status::ready);

    auto oldGeneration = mailbox->begin(Target{7, 8});
    CHECK(oldGeneration.has_value());
    auto nextGeneration = mailbox->begin(Target{8, 9});
    CHECK(nextGeneration.has_value());
    CHECK(!mailbox->publish(oldGeneration->generation, 78));
    CHECK(mailbox->publish(nextGeneration->generation, 89));
    CHECK(*waitForResult(mailbox) == 89);
    CHECK(!mailbox->take());
}

void closeAndOwnerDestructionDoNotWaitForIo() {
    auto mailbox = std::make_shared<Mailbox>();
    std::weak_ptr<Mailbox> lifetime = mailbox;
    auto gate = std::make_shared<Gate>();
    CHECK(crystune::ui::startAsyncOnce(mailbox, Target{1, 2}, [gate](uint64_t) {
        gate->block();
        return 12;
    }));
    gate->waitUntilEntered();
    const auto generation = mailbox->generationToken().load();
    auto closing = std::async(std::launch::async, [mailbox] { return mailbox->close(); });
    CHECK(closing.wait_for(200ms) == std::future_status::ready);
    CHECK(!closing.get());
    CHECK(!mailbox->current(generation));
    CHECK(!mailbox->publish(generation, 99));
    CHECK(!mailbox->begin(Target{2, 3}));
    mailbox.reset();
    CHECK(!lifetime.expired());
    gate->release();
    waitUntil([&] { return lifetime.expired(); });
}

void recentWritesAndReadsKeepSubmissionOrder() {
    crystune::ui::SerialTaskQueue queue;
    auto gate = std::make_shared<Gate>();
    auto history = std::make_shared<std::vector<int>>();
    auto completed = std::make_shared<std::promise<std::vector<int>>>();
    auto result = completed->get_future();
    CHECK(queue.submit([gate, history] {
        gate->block();
        history->push_back(1);
    }));
    gate->waitUntilEntered();
    CHECK(queue.submit([history] { history->push_back(2); }));
    CHECK(queue.submit([history, completed] { completed->set_value(*history); }));
    CHECK(result.wait_for(0ms) == std::future_status::timeout);
    gate->release();
    CHECK(result.wait_for(2s) == std::future_status::ready);
    CHECK((result.get() == std::vector<int>{1, 2}));
    queue.close();
    CHECK(!queue.submit([] {}));
}

void closingSerialQueueDiscardsQueuedWorkWithoutWaiting() {
    auto queue = std::make_unique<crystune::ui::SerialTaskQueue>();
    auto gate = std::make_shared<Gate>();
    auto ran = std::make_shared<std::atomic<bool>>(false);
    auto completed = std::make_shared<std::promise<void>>();
    auto done = completed->get_future();
    CHECK(queue->submit([gate, completed] {
        gate->block();
        completed->set_value();
    }));
    gate->waitUntilEntered();
    CHECK(queue->submit([ran] { *ran = true; }));
    auto closing = std::async(std::launch::async, [&] { queue->close(); });
    CHECK(closing.wait_for(200ms) == std::future_status::ready);
    closing.get();
    queue.reset();
    gate->release();
    CHECK(done.wait_for(2s) == std::future_status::ready);
    CHECK(!*ran);
}

}

int main() {
    failedAndSuccessfulTargetsAreTriedOnce();
    replacementDoesNotWaitForOldIoOrAcceptItsResult();
    closeAndOwnerDestructionDoNotWaitForIo();
    recentWritesAndReadsKeepSubmissionOrder();
    closingSerialQueueDiscardsQueuedWorkWithoutWaiting();
    std::cout << "UI async lifetime, cancellation, attempt caching, and ordering passed\n";
}
