// Small, dependency-free tests for the pieces that do not need FFmpeg/Qt.
// Run through CTest: ctest --test-dir capture-client/build --output-on-failure

#include "boundedqueue.h"
#include "timelineclock.h"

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

} // namespace

int main()
{
    testBoundedQueueDropOldest();
    testBoundedQueueCloseDrains();
    testBoundedQueueCloseWakesBlockedConsumer();
    testTimelineRealTimeAndGaps();
    testTimelineClampsDuplicatesAndBackward();

    if (g_failures == 0) {
        std::cout << "All core tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " core test(s) failed.\n";
    return 1;
}
