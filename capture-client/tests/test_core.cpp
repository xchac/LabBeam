// Small, dependency-free tests for the pieces that do not need FFmpeg/Qt.
// Run through CTest: ctest --test-dir capture-client/build --output-on-failure

#include "boundedqueue.h"
#include "timelineclock.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

using labbeam::BoundedQueue;
using labbeam::FrameTimeline;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& what)
{
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

void testBoundedQueueDropOldest()
{
    BoundedQueue<int> queue(2);
    check(queue.capacity() == 2, "capacity is preserved");
    check(queue.pushDropOldest(1), "push 1");
    check(queue.pushDropOldest(2), "push 2");
    check(queue.dropped() == 0, "no drop before capacity");
    check(queue.pushDropOldest(3), "push 3 evicts oldest");
    check(queue.dropped() == 1, "one element dropped");
    check(queue.size() == 2, "size stays at capacity");

    int value = 0;
    check(queue.pop(value) && value == 2, "oldest remaining is 2");
    check(queue.pop(value) && value == 3, "newest is 3");
    queue.close();
    check(!queue.pop(value), "closed and empty queue returns false");
}

void testBoundedQueueCloseDrains()
{
    BoundedQueue<int> queue(3);
    check(queue.pushDropOldest(10), "push 10");
    check(queue.pushDropOldest(20), "push 20");
    check(queue.pushDropOldest(30), "push 30");
    check(queue.pushDropOldest(40), "push 40 evicts 10");
    check(queue.dropped() == 1, "dropped count after eviction");

    queue.close();
    check(queue.isClosed(), "closed flag set");
    check(!queue.pushDropOldest(50), "push rejected after close");
    check(queue.dropped() == 1, "rejected push is not counted as eviction");

    int value = 0;
    check(queue.pop(value) && value == 20, "drain 20 after close");
    check(queue.pop(value) && value == 30, "drain 30 after close");
    check(queue.pop(value) && value == 40, "drain 40 after close");
    check(!queue.pop(value), "closed and drained returns false");
    check(queue.size() == 0, "queue empty after drain");
}

void testBoundedQueueCloseWakesBlockedConsumer()
{
    BoundedQueue<int> queue(1);
    bool popResult = true;
    int value = -1;

    std::thread consumer([&]() {
        popResult = queue.pop(value);
    });

    // Give the consumer time to block, then close without pushing anything.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    queue.close();
    consumer.join();
    check(!popResult, "blocked consumer is woken by close");
    check(value == -1, "blocked consumer does not get a value");
}

void testBoundedQueuePeek()
{
    BoundedQueue<int> queue(3);
    check(queue.pushDropOldest(5), "push 5");
    check(queue.pushDropOldest(6), "push 6");
    int value = 0;
    check(queue.peek(value) && value == 5, "peek sees the oldest element");
    check(queue.size() == 2, "peek does not remove the element");
    check(queue.pop(value) && value == 5, "pop returns the peeked element");
    check(queue.peek(value) && value == 6, "peek sees next element");
    check(queue.pop(value) && value == 6, "pop next element");
    check(!queue.peek(value), "peek returns false when empty");
}

void testBoundedQueueWaitThenDropOldest()
{
    BoundedQueue<int> queue(1);
    using namespace std::chrono_literals;
    check(queue.pushWaitThenDropOldest(1, 5ms), "wait-push 1 fits immediately");
    check(queue.pushWaitThenDropOldest(2, 5ms), "wait-push 2 waits, then evicts 1");
    check(queue.dropped() == 1, "timed-out wait-push counts the evicted element");
    int value = 0;
    check(queue.pop(value) && value == 2, "newest element kept after wait-drop");

    BoundedQueue<int> blocked(1);
    check(blocked.pushDropOldest(10), "fill queue");
    std::atomic<bool> pushResult{false};
    std::thread producer([&]() {
        pushResult.store(blocked.pushWaitThenDropOldest(20, 400ms), std::memory_order_relaxed);
    });
    std::this_thread::sleep_for(30ms);
    check(!pushResult.load(std::memory_order_relaxed), "wait-push is still waiting while queue is full");
    int popped = 0;
    check(blocked.pop(popped) && popped == 10, "consumer frees one slot");
    producer.join();
    check(pushResult.load(std::memory_order_relaxed), "wait-push completes after space is available");
    check(blocked.pop(value) && value == 20, "second element is accepted without dropping the first");
    check(blocked.dropped() == 0, "successful wait-push did not drop anything");

    blocked.close();
    check(!blocked.pushWaitThenDropOldest(30, 5ms), "wait-push rejected after close");
}

void testTimelineRealTimeAndGaps()
{
    FrameTimeline timeline;
    using Clock = FrameTimeline::Clock;
    const Clock::time_point base{};

    check(timeline.timestampMs(base + std::chrono::milliseconds(1000)) == 0, "first frame PTS 0");
    check(timeline.timestampMs(base + std::chrono::milliseconds(1033)) == 33, "normal 33 ms step");
    check(timeline.timestampMs(base + std::chrono::milliseconds(1100)) == 100, "gap is preserved on the timeline");
    check(timeline.clampCount() == 0, "no clamp for monotonic timestamps");
}

void testTimelineClampsDuplicatesAndBackward()
{
    FrameTimeline timeline;
    using Clock = FrameTimeline::Clock;
    const Clock::time_point base{};

    check(timeline.timestampMs(base + std::chrono::milliseconds(500)) == 0, "first PTS 0 for second test");
    check(timeline.timestampMs(base + std::chrono::milliseconds(500)) == 1, "duplicate timestamp clamped to +1 ms");
    check(timeline.clampCount() == 1, "one clamp counted");
    check(timeline.timestampMs(base + std::chrono::milliseconds(490)) == 2, "backward timestamp clamped to +1 ms");
    check(timeline.clampCount() == 2, "two clamps counted");

    timeline.reset();
    check(timeline.timestampMs(base + std::chrono::milliseconds(900)) == 0, "reset restarts at PTS 0");
    check(timeline.clampCount() == 0, "reset clears clamp count");
}

void testTimelineSinceSharedEpoch()
{
    FrameTimeline timeline;
    using Clock = FrameTimeline::Clock;
    const Clock::time_point base{};
    const Clock::time_point epoch = base + std::chrono::milliseconds(100);

    check(timeline.timestampSince(epoch, epoch) == 0, "first sample at shared epoch returns 0 without clamping");
    check(timeline.clampCount() == 0, "first sample at epoch is not a clamp");
    check(timeline.timestampSince(epoch, base + std::chrono::milliseconds(133)) == 33, "PTS is relative to shared epoch");
    check(timeline.timestampSince(epoch, base + std::chrono::milliseconds(240)) == 140, "gaps remain relative to epoch");
    check(timeline.timestampSince(epoch, base + std::chrono::milliseconds(240)) == 141, "duplicate timestamp clamped +1 ms");
    check(timeline.timestampSince(epoch, base + std::chrono::milliseconds(90)) == 142, "pre-epoch/backward timestamp clamped +1 ms");
    check(timeline.clampCount() == 2, "two clamps counted in shared-epoch mode");

    timeline.reset();
    check(timeline.timestampSince(base, base + std::chrono::milliseconds(50)) == 50, "reset allows a new epoch");
    check(timeline.clampCount() == 0, "reset clears shared-epoch clamp count");
}

} // namespace

int main()
{
    testBoundedQueueDropOldest();
    testBoundedQueueCloseDrains();
    testBoundedQueueCloseWakesBlockedConsumer();
    testBoundedQueuePeek();
    testBoundedQueueWaitThenDropOldest();
    testTimelineRealTimeAndGaps();
    testTimelineClampsDuplicatesAndBackward();
    testTimelineSinceSharedEpoch();

    if (g_failures == 0) {
        std::cout << "All core tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " core test(s) failed.\n";
    return 1;
}
