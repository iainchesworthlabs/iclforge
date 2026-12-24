// The cuts a server makes in what a player has queued (iclforge/stream_cuts.hpp), on the host.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "iclforge/stream_cuts.hpp"

using iclforge::StreamCuts;

namespace {

constexpr std::int32_t kRate = 48000;
// 20 ms at that rate.
constexpr std::size_t kFrames = 960;

}  // namespace

TEST_CASE("stream cuts: a cut takes what plays from its time on, of what was queued before it", "[stream_cuts]") {
    StreamCuts cuts;
    const std::uint16_t queued = cuts.count();
    CHECK(cuts.kept(queued, 1'000'000, kFrames, kRate) == kFrames);

    cuts.cut(1'030'000);
    CHECK(cuts.kept(queued, 1'000'000, kFrames, kRate) == kFrames);
    CHECK(cuts.kept(queued, 1'020'000, kFrames, kRate) == kFrames / 2);
    CHECK(cuts.kept(queued, 1'040'000, kFrames, kRate) == 0);
    // What the server sends after it replaces that, and plays in full.
    CHECK(cuts.kept(cuts.count(), 1'030'000, kFrames, kRate) == kFrames);
}

TEST_CASE("stream cuts: a chunk that starts at the cut goes, though its time was rounded", "[stream_cuts]") {
    StreamCuts cuts;
    const std::uint16_t queued = cuts.count();
    cuts.cut(1'000'000);
    CHECK(cuts.kept(queued, 999'995, kFrames, kRate) == 0);
    CHECK(cuts.kept(queued, 980'003, kFrames, kRate) == kFrames);
}

TEST_CASE("stream cuts: each chunk answers to the cuts made after it", "[stream_cuts]") {
    StreamCuts cuts;
    const std::uint16_t first = cuts.count();
    cuts.cut(1'000'000);
    const std::uint16_t second = cuts.count();
    cuts.cut(2'000'000);

    // Queued before both: the earlier time holds, though the later cut came last.
    CHECK(cuts.kept(first, 1'500'000, kFrames, kRate) == 0);
    CHECK(cuts.kept(second, 1'500'000, kFrames, kRate) == kFrames);
    CHECK(cuts.kept(second, 2'000'000, kFrames, kRate) == 0);
}

TEST_CASE("stream cuts: more cuts than are remembered leave the newest", "[stream_cuts]") {
    StreamCuts cuts;
    const std::uint16_t queued = cuts.count();
    // Past the count's own wrap at 65,536 as well.
    for (int i = 0; i < 70'000; ++i) {
        cuts.cut(5'000'000);
    }
    CHECK(cuts.kept(queued, 6'000'000, kFrames, kRate) == 0);
    CHECK(cuts.kept(queued, 1'000'000, kFrames, kRate) == kFrames);
    const std::uint16_t last = cuts.count();
    cuts.cut(3'000'000);
    CHECK(cuts.kept(last, 4'000'000, kFrames, kRate) == 0);
    CHECK(cuts.kept(cuts.count(), 4'000'000, kFrames, kRate) == kFrames);
}
