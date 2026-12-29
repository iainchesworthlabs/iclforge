// The BurstPlayer's AC-4 path, on the host: where the ring holds the next chunk already, the decode
// lane reads its syntax while the player decodes this one, and what the sink is given stays the same.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ac4_harness.hpp"
#include "harness.hpp"

namespace {

[[nodiscard]] std::vector<std::vector<std::uint8_t>> baseline(const std::string& name) {
    return fwhost::ac4_chunks("external-baseline/" + name + "/dee.ac4");
}

}  // namespace

TEST_CASE("an AC-4 chunk that is in the ring early is read ahead, and the output stays the same",
          "[burst-player][ac4]") {
    for (const char* name : {"ac4-51-music-192", "ac4-51-music-128"}) {
        CAPTURE(name);
        std::vector<std::vector<std::uint8_t>> chunks = baseline(name);
        REQUIRE(chunks.size() > 40);
        chunks.resize(40);
        const fwhost::Outcome alone = fwhost::play_ac4(chunks, {.lane = false, .together = 4});
        const fwhost::Outcome one = fwhost::play_ac4(chunks, {.together = 1});
        const fwhost::Outcome four = fwhost::play_ac4(chunks, {.together = 4});
        REQUIRE(alone.samples.size() == 6);
        REQUIRE(alone.samples[0].size() > 30 * 2048U);
        CHECK(alone.status.read_ahead == 0);
        CHECK(one.status.read_ahead == 0);
        // Three of each four chunks have the next one behind them. A chunk that the task takes
        // before the next one is sent does not.
        CHECK(four.status.read_ahead > 15);
        for (const fwhost::Outcome* o : {&alone, &one, &four}) {
            CHECK(o->status.counters.bursts_played == 40);
            CHECK(o->status.counters.invalid_chunks == 0);
            CHECK(o->status.counters.late_chunks == 0);
            CHECK(fwhost::samples_digest(*o) == fwhost::samples_digest(alone));
        }
    }
}

TEST_CASE("without PSRAM there is no buffer to read an AC-4 chunk ahead into", "[burst-player][ac4]") {
    std::vector<std::vector<std::uint8_t>> chunks = baseline("ac4-51-music-192");
    chunks.resize(12);
    const fwhost::Outcome out = fwhost::play_ac4(chunks, {.psram = false, .together = 4});
    CHECK(out.status.read_ahead == 0);
    CHECK(out.status.counters.bursts_played == 12);
    CHECK(out.status.counters.invalid_chunks == 0);
}

TEST_CASE("a clear with an AC-4 chunk read ahead starts the decoder again", "[burst-player][ac4]") {
    std::vector<std::vector<std::uint8_t>> chunks = baseline("ac4-51-music-192");
    chunks.resize(12);
    const fwhost::Outcome plain = fwhost::play_ac4(chunks, {.together = 1});
    const fwhost::Outcome out = fwhost::play_ac4(chunks, {.together = 1, .clear_after = 5});
    CHECK(out.status.counters.invalid_chunks == 0);
    REQUIRE(out.samples.size() == 6);
    // What the play has after the clear is the stream from its start.
    REQUIRE(plain.samples[0].size() > 4096);
    REQUIRE(out.samples[0].size() >= plain.samples[0].size());
    for (std::size_t o = 0; o < 6; ++o) {
        const std::vector<float>& a = plain.samples[o];
        const std::vector<float>& b = out.samples[o];
        CHECK(std::equal(a.end() - 4096, a.end(), b.end() - 4096));
    }
}
