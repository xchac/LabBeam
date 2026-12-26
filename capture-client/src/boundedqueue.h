#pragma once

#include <chrono>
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
//  - Video producers never block. If the queue is full, the oldest element is
//    discarded and counted; the newest element is kept. Stale screen frames or
//    encoded packets are less useful than the newest ones.
//  - Audio packets use pushWaitThenDropOldest(): wait briefly for space (so a
//    transient muxer/network stall does not immediately create an audible gap),
//    then drop the oldest element if still full. Never blocks indefinitely.
//  - Consumers wait until an element exists. close() wakes them; after close
//    they drain the remaining elements, then pop() returns false.
//  - pushDropOldest()/pushWaitThenDropOldest() return false once closed.
//  - peek() is used by the mux scheduler to compare video/audio DTS before
//    choosing which packet to write next.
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

    // Audio-style bounded push: wait up to timeout for space, then drop the
    // oldest element if still full. Used for AAC packets; PCM chunks from the
    // real-time audio callback use pushDropOldest() and never wait.
    template <typename Rep, typename Period>
    bool pushWaitThenDropOldest(T value, std::chrono::duration<Rep, Period> timeout)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (closed_) {
            return false;
        }
        notFull_.wait_for(lock, timeout, [this]() { return items_.size() < capacity_ || closed_; });
        if (closed_) {
            return false;
        }
        if (items_.size() >= capacity_) {
            items_.pop_front();
            ++dropped_;
        }
        items_.push_back(std::move(value));
        lock.unlock();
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
        lock.unlock();
        notFull_.notify_one();
        return true;
    }

    // Copies the oldest element without removing it. Returns false if empty.
    // With one consumer per queue (the mux thread), peek() followed by pop()
    // cannot observe a different front element.
    bool peek(T& out) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (items_.empty()) {
            return false;
        }
        out = items_.front();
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
        notFull_.notify_all();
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
    std::condition_variable notFull_;
    std::deque<T> items_;
    const std::size_t capacity_;
    bool closed_ = false;
    std::uint64_t dropped_ = 0;
};

} // namespace labbeam
