#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <utility>

namespace labbeam {

// A bounded, thread-safe queue for the real-time media pipeline.
//
// Policy for stage 1B:
//  - Producers never block. If the queue is full, the oldest element is
//    discarded and counted; the newest element is kept. Stale screen frames or
//    encoded packets are less useful than the newest ones.
//  - Consumers wait until an element exists. close() wakes them; after close
//    they drain the remaining elements, then pop() returns false.
//  - pushDropOldest() returns false once the queue is closed.
//
// Stage 1C may add an audio queue with a different policy (short backpressure
// before dropping), which is why the queue itself does not hard-code semantics.
template <typename T>
class BoundedQueue {
public:
    explicit BoundedQueue(std::size_t capacity)
        : capacity_(capacity > 0 ? capacity : 1)
    {
    }

    BoundedQueue(const BoundedQueue&) = delete;
    BoundedQueue& operator=(const BoundedQueue&) = delete;

    bool pushDropOldest(T value)
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (closed_) {
                return false;
            }
            while (items_.size() >= capacity_) {
                items_.pop_front();
                ++dropped_;
            }
            items_.push_back(std::move(value));
        }
        notEmpty_.notify_one();
        return true;
    }

    // Waits for an element. Returns false when the queue is closed and drained.
    bool pop(T& out)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        notEmpty_.wait(lock, [this]() { return !items_.empty() || closed_; });
        if (items_.empty()) {
            return false;
        }
        out = std::move(items_.front());
        items_.pop_front();
        return true;
    }

    // Producers stop calling push after close. Consumers drain remaining items.
    void close()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (closed_) {
                return;
            }
            closed_ = true;
        }
        notEmpty_.notify_all();
    }

    bool isClosed() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return closed_;
    }

    std::size_t size() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return items_.size();
    }

    std::size_t capacity() const
    {
        return capacity_;
    }

    // Number of elements evicted because the queue was full. Elements not
    // pushed because the queue was already closed are not counted here.
    std::uint64_t dropped() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return dropped_;
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable notEmpty_;
    std::deque<T> items_;
    const std::size_t capacity_;
    bool closed_ = false;
    std::uint64_t dropped_ = 0;
};

} // namespace labbeam
