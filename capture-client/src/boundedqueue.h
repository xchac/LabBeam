#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <utility>

namespace labbeam {

// 用于实时媒体管线的有界线程安全队列。
//
// 阶段 1B 的策略：
//  - 视频生产者永不阻塞。队列满时丢弃最旧的元素并计数，保留最新的元素。
//    过期的屏幕帧或已编码数据包不如最新的有用。
//  - 音频数据包使用 pushWaitThenDropOldest()：短暂等待空位（避免 muxer 或
//    网络的瞬时卡顿立刻造成可听见的间隙），若仍然满则丢弃最旧的元素。
//    绝不无限阻塞。
//  - 消费者等待元素出现。close() 会唤醒它们；关闭后消费者先排空剩余元素，
//    随后 pop() 返回 false。
//  - 队列关闭后 pushDropOldest()/pushWaitThenDropOldest() 返回 false。
//  - mux 调度器用 peek() 比较视频/音频 DTS，再决定下一个写入哪个数据包。
//
// 阶段 1C 可能新增采用不同策略的音频队列（丢弃前先短暂背压），
// 因此队列本身不写死语义。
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

    // 音频风格的有界入队：最多等待 timeout 以获取空位，若仍然满则丢弃最旧的
    // 元素。用于 AAC 数据包；实时音频回调产生的 PCM 数据块使用
    // pushDropOldest()，从不等待。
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

    // 等待一个元素。队列已关闭且排空时返回 false。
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

    // 复制最旧的元素但不移除它。队列为空时返回 false。
    // 每个队列只有一个消费者（mux 线程），因此 peek() 之后再 pop()
    // 不会看到不同的队首元素。
    bool peek(T& out) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (items_.empty()) {
            return false;
        }
        out = items_.front();
        return true;
    }

    // 关闭后生产者不再调用 push；消费者继续排空剩余元素。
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

    // 因队列已满而被淘汰的元素数量。因队列已关闭而未能入队的元素
    // 不计入此数。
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
