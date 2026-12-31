// The BurstPlayer's AC-4 output over two cores, on the host: the decode task and the decode lane
// share the outputs of each block (iclforge/render/output_stage.hpp), right after they shared the
// decode. What the sink is given and the levels stay what one task alone makes, with the volume,
// the trims and the delays in use. A thread sanitizer build of these is the check that the two
// never touch the same thing.

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ac4_harness.hpp"
#include "harness.hpp"

namespace {

[[nodiscard]] std::vector<std::vector<std::uint8_t>> tones(const std::string& name,
                                                           std::size_t count) {
    std::vector<std::vector<std::uint8_t>> chunks =
        fwhost::ac4_chunks("external-baseline/ac4-514-tones-" + name + "/dee.ac4");
    REQUIRE(chunks.size() > count);
    chunks.resize(count);
    return chunks;
}

void same_on_one_core_and_two(const std::vector<std::vector<std::uint8_t>>& chunks,
                              fwhost::Ac4Play how, std::size_t outputs) {
    how.lane = false;
    const fwhost::Outcome one = fwhost::play_ac4(chunks, how);
    how.lane = true;
    const fwhost::Outcome two = fwhost::play_ac4(chunks, how);
    REQUIRE(one.samples.size() == outputs);
    REQUIRE(one.samples[0].size() > (chunks.size() - 2) * 2048U);
    for (const fwhost::Outcome* o : {&one, &two}) {
        CHECK(o->status.counters.bursts_played == chunks.size());
        CHECK(o->status.counters.invalid_chunks == 0);
        CHECK(o->status.counters.late_chunks == 0);
    }
    CHECK(two.status.read_ahead > 0);
    CHECK(fwhost::samples_digest(one) == fwhost::samples_digest(two));
    REQUIRE(two.status.have_levels);
    CHECK(one.status.levels_serial == two.status.levels_serial);
    CHECK(one.status.peak_db == two.status.peak_db);
    CHECK(one.status.rms_db == two.status.rms_db);
    CHECK(one.status.stream_rms == two.status.stream_rms);
}

}  // namespace

TEST_CASE("5.1.4 AC-4 plays the same from one core and from two", "[burst-player][ac4][lanes]") {
    for (const char* name : {"256", "512", "768"}) {
        CAPTURE(name);
        same_on_one_core_and_two(tones(name, 20), {.together = 4, .layout = "5.1.4"}, 10);
    }
}

TEST_CASE(
    "5.1.4 AC-4 with a volume that moves, levels and delays plays the same from one core and from "
    "two",
    "[burst-player][ac4][lanes]") {
    fwhost::Ac4Play how{.together = 4, .layout = "5.1.4", .volume = {100, 40, 40, 75}};
    REQUIRE(how.trim
                .apply_text("L level=-3; C level=2 distance=2.5; LFE level=1.5; Ls distance=1.8; "
                            "Rts distance=3")
                .ok);
    same_on_one_core_and_two(tones("512", 24), how, 10);
}

TEST_CASE("5.1.4 AC-4 folded to a smaller room plays the same from one core and from two",
          "[burst-player][ac4][lanes]") {
    same_on_one_core_and_two(tones("256", 12), {.together = 4, .layout = "5.1", .volume = {60}}, 6);
    same_on_one_core_and_two(tones("256", 12), {.together = 4, .layout = "2.0", .volume = {60}}, 2);
}

// A console that nobody reads can hold its writer for 50 ms, as long as the sink's queue lasts, so
// the decode task only notes the line.
TEST_CASE("the progress lines of a stream are left for another task to print",
          "[burst-player][ac4]") {
    std::size_t reports = 0;
    const fwhost::Outcome out = fwhost::play_ac4(
        tones("256", 20),
        {.together = 4, .layout = "5.1.4", .report_every = 8, .reports = &reports});
    CHECK(out.status.counters.bursts_played == 20);
    CHECK(reports == 2);
}

TEST_CASE("AC-4 objects are placed the same from one core and from two",
          "[burst-player][ac4][lanes][objects]") {
    for (const char* name :
         {"bed-ajoc-2to4", "encoder-ajoc-beds-decorr", "ajoc-5lfe-aspx-decorr-sparse"}) {
        CAPTURE(name);
        std::vector<std::vector<std::uint8_t>> chunks =
            fwhost::ac4_chunks("ac4/objects/" + std::string(name) + ".ac4");
        REQUIRE(chunks.size() >= 8);
        same_on_one_core_and_two(chunks, {.together = 4, .layout = "5.1.4", .max_objects = 24}, 10);
    }
}
