// The BurstPlayer's block buffers, on the host: on a part with no PSRAM they are the size of the layout
// in force, they follow a change of layout in the middle of a stream, and what the sink is given is what
// a part with PSRAM, whose buffers never change, gives it.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "esp_heap_caps.h"
#include "harness.hpp"
#include "host_control.hpp"
#include "iclforge/render/layout.hpp"

namespace {

#ifndef ICLFORGE_TESTDATA_DIR
#error "ICLFORGE_TESTDATA_DIR names the repository's testdata directory"
#endif

// The rendered slots, the outputs, the playout's staging and the two PCM channels, 256 floats each.
[[nodiscard]] constexpr std::size_t buffer_bytes(std::size_t slots, std::size_t outputs) {
    return (slots + (2 * outputs) + 2) * 256 * sizeof(float);
}

[[nodiscard]] bool holds(std::size_t bytes, std::uint32_t caps) {
    const std::vector<fwhost::Allocation> live = fwhost::live_allocations();
    return std::ranges::any_of(
        live, [&](const fwhost::Allocation& a) { return a.bytes == bytes && (a.caps & caps) != 0; });
}

struct Change {
    std::size_t chunk;
    std::string layout;
};

// The stream from a layout of 2.0, with `changes` of layout on the way. `look` is called before each
// chunk, with the player idle.
[[nodiscard]] fwhost::Outcome play(bool psram, const std::vector<Change>& changes,
                                   const std::function<void(std::size_t)>& look = {}) {
    fwhost::set_psram_present(psram);
    fwhost::Scenario scenario;
    scenario.stream = fwhost::read_file(std::string(ICLFORGE_TESTDATA_DIR) + "/truehd/truehd_m51_s24.thd");
    scenario.layout = "2.0";
    scenario.units_per_chunk = 4;
    scenario.before_chunk = [&](iclforge::BurstPlayer& player, std::size_t chunk) {
        if (look) {
            look(chunk);
        }
        for (const Change& change : changes) {
            if (change.chunk == chunk) {
                const auto layout = iclforge::render::OutputLayout::parse(change.layout);
                REQUIRE(layout);
                REQUIRE(player.set_layout(*layout));
            }
        }
    };
    fwhost::Outcome out = fwhost::run(scenario);
    fwhost::set_psram_present(true);
    return out;
}

}  // namespace

TEST_CASE("without PSRAM the block buffers are the size of the layout in force", "[burst-player][memory]") {
    const std::size_t before = fwhost::live_allocations().size();
    std::vector<std::size_t> seen;
    const auto look = [&](std::size_t chunk) {
        const bool wide = chunk > 3 && chunk <= 6;
        CHECK(holds(buffer_bytes(2, 2), MALLOC_CAP_INTERNAL) == !wide);
        CHECK(holds(buffer_bytes(8, 8), MALLOC_CAP_INTERNAL) == wide);
        CHECK_FALSE(holds(buffer_bytes(16, 16), MALLOC_CAP_INTERNAL));
        seen.push_back(chunk);
    };
    const fwhost::Outcome out = play(false, {{3, "7.1"}, {6, "2.0"}}, look);
    REQUIRE(seen.size() > 8);
    REQUIRE(out.samples.size() == 8);
    CHECK(fwhost::live_allocations().size() == before);
}

TEST_CASE("with PSRAM the block buffers are made once, for the most outputs", "[burst-player][memory]") {
    (void)play(true, {{3, "7.1"}, {6, "2.0"}},
               [](std::size_t /*chunk*/) { CHECK(holds(buffer_bytes(16, 16), MALLOC_CAP_SPIRAM)); });
}

TEST_CASE("a change of layout gives the same output with and without PSRAM", "[burst-player][memory]") {
    const std::vector<Change> changes{{3, "5.1"}, {5, "7.1.4"}, {7, "2.0"}, {8, "1.0"}, {9, "5.1"}};
    const fwhost::Outcome with = play(true, changes);
    const fwhost::Outcome without = play(false, changes);
    REQUIRE(with.samples.size() == 12);
    CHECK(fwhost::samples_digest(without) == fwhost::samples_digest(with));
    CHECK(without.play_us == with.play_us);
}

TEST_CASE("a layout with no memory for its buffers is not taken, and the last one plays on",
          "[burst-player][memory]") {
    const fwhost::Outcome steady = play(false, {});
    const fwhost::Outcome refused = play(false, {{3, "7.1"}}, [](std::size_t chunk) {
        if (chunk == 3) {
            fwhost::set_largest_allocation(buffer_bytes(8, 8) - 1);
        }
    });
    fwhost::set_largest_allocation(0);
    REQUIRE(steady.samples.size() == 2);
    REQUIRE(refused.samples.size() == 2);
    CHECK(refused.writes > 0);
    CHECK(refused.status.outputs == 2);
}
