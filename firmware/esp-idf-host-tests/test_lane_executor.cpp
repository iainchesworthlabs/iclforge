// The decode lane (../esp-idf/iclforge/src/lane_executor.hpp) with threads for the part's two
// cores: every task of every run is done once, before run() returns, however the worker is late or
// busy.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <thread>

#include "lane_executor.hpp"

namespace {

struct Run {
    // Plain integers: a task done twice, or still going when run() is over, is a data race that a
    // thread sanitizer build reports.
    std::array<std::uint32_t, 255> done{};
    std::array<std::uint32_t, 2> by_lane{};
    bool slow_worker = false;

    static void task(void* context, std::size_t index, std::size_t lane) {
        Run& run = *static_cast<Run*>(context);
        if (run.slow_worker && lane == 1) {
            std::this_thread::yield();
        }
        ++run.done[index];
        ++run.by_lane[lane];
    }
};

}  // namespace

TEST_CASE("the decode lane does each task of each run once", "[lane-executor]") {
    iclforge::lanes::TaskExecutor lane;
    REQUIRE(lane.start(1, 5, 4096, true));
    REQUIRE(lane.lanes() == 2);
    std::uint32_t worker = 0;
    for (std::size_t r = 0; r < 20'000; ++r) {
        // Runs of every length from none to twelve, one straight after another, as the outputs of
        // the blocks of a frame are, and a context that is gone when each is over.
        const std::size_t count = r % 13;
        Run run;
        run.slow_worker = r % 7 == 0;
        lane.run(count, &Run::task, &run);
        const auto end = run.done.begin() + static_cast<std::ptrdiff_t>(count);
        REQUIRE(std::all_of(run.done.begin(), end, [](std::uint32_t n) { return n == 1; }));
        REQUIRE(std::all_of(end, run.done.end(), [](std::uint32_t n) { return n == 0; }));
        REQUIRE(run.by_lane[0] + run.by_lane[1] == count);
        worker += run.by_lane[1];
    }
    CHECK(worker > 0);
    lane.stop();
    CHECK(lane.lanes() == 1);
}

TEST_CASE("the decode lane does the runs beside its background task and after it",
          "[lane-executor]") {
    iclforge::lanes::TaskExecutor lane;
    REQUIRE(lane.start(1, 5, 4096, true));
    for (std::size_t frame = 0; frame < 3000; ++frame) {
        std::uint32_t read = 0;
        lane.run_async(
            [](void* context, std::size_t, std::size_t) {
                std::this_thread::yield();
                ++*static_cast<std::uint32_t*>(context);
            },
            &read);
        // The decode of a frame, with the next one's syntax beside it; then the outputs of its
        // blocks.
        for (std::size_t r = 0; r < 12; ++r) {
            if (r == 4) {
                lane.wait_async();
                REQUIRE(read == 1);
            }
            Run run;
            lane.run(10, &Run::task, &run);
            REQUIRE(std::all_of(run.done.begin(), run.done.begin() + 10,
                                [](std::uint32_t n) { return n == 1; }));
        }
    }
    lane.stop();
}
