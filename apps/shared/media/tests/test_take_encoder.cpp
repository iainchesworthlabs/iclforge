#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include "ac4_objects_core.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/objects/scene.hpp"
#include "take_encoder.hpp"

// The object session of apps/shared/media/src/take_encoder.hpp, which `forge live` and the Forge
// window feed as the capture arrives.

using iclforge::apps::Ac4ObjectsParams;
using iclforge::apps::TakeEncoder;
using iclforge::objects::oba::ObjectPlacement;

namespace {

constexpr std::uint32_t kRate = 48000;

std::vector<ObjectPlacement> placed(double t) {
    return {{.position = {.x = 0.2 + 0.5 * t, .y = 0.1, .z = 0.0}, .gain = 0.7},
            {.position = {.x = 0.9, .y = 0.9 - 0.5 * t, .z = 0.5}, .gain = 0.5}};
}

}  // namespace

TEST_CASE("an AC-4 object session writes the bytes of an encode of the whole programme",
          "[ac4][take]") {
    // 24 blocks of 1536 samples, which are 18 frames of 2048: no block but the first two of each
    // eight starts where a frame does.
    constexpr std::size_t kSamples = 24 * 1536;
    std::vector<std::vector<float>> pcm(2, std::vector<float>(kSamples));
    for (std::size_t n = 0; n < kSamples; ++n) {
        const double t = static_cast<double>(n) / kRate;
        pcm[0][n] = static_cast<float>(0.4 * std::sin(2.0 * std::numbers::pi * 440.0 * t));
        pcm[1][n] = static_cast<float>(0.3 * std::sin(2.0 * std::numbers::pi * 1250.0 * t));
    }
    for (const auto coding :
         {iclforge::ac4::ObjectCoding::kAjoc, iclforge::ac4::ObjectCoding::kDirect}) {
        const Ac4ObjectsParams params{
            .sample_rate_hz = kRate, .bitrate_kbps = 256, .dialnorm_db = 24.0, .coding = coding};
        const std::vector<std::span<const float>> whole(pcm.begin(), pcm.end());
        const auto expected = iclforge::apps::encode_ac4_objects(params, {}, whole, placed);
        REQUIRE(expected.has_value());
        std::vector<std::byte> want;
        for (const auto& frame : expected->frames) {
            const auto bytes = iclforge::ac4::sync_frame(frame.raw_ac4_frame, true);
            want.insert(want.end(), bytes.begin(), bytes.end());
        }

        TakeEncoder session;
        REQUIRE(session.open_objects(params, {}, placed(0.0)) == "");
        REQUIRE(session.coded_channels() == 2);
        std::vector<std::byte> got;
        std::size_t updates = 0;
        const auto keep = [&got](const std::vector<TakeEncoder::Unit>& units) {
            for (const auto& unit : units) {
                got.insert(got.end(), unit.bytes.begin(), unit.bytes.end());
            }
        };
        for (std::size_t at = 0; at < kSamples; at += 1536) {
            const std::vector<std::span<const float>> block{std::span{pcm[0]}.subspan(at, 1536),
                                                            std::span{pcm[1]}.subspan(at, 1536)};
            const auto due = session.object_update_due(1536);
            updates += due.has_value() ? 1U : 0U;
            const auto units = session.encode_objects(
                block, due ? placed(static_cast<double>(*due) / kRate) : placed(9.0));
            REQUIRE(units.has_value());
            keep(*units);
        }
        const auto rest = session.flush();
        REQUIRE(rest.has_value());
        keep(*rest);
        CHECK(updates == 18);
        REQUIRE(got.size() == want.size());
        const bool same = got == want;
        const auto at = std::ranges::mismatch(got, want).in1 - got.begin();
        INFO("the first difference is at byte " << at);
        CHECK(same);
    }
}

TEST_CASE("an AC-4 object session says why it cannot open", "[ac4][take]") {
    TakeEncoder session;
    const auto at = placed(0.0);
    CHECK_FALSE(session.open_objects({.sample_rate_hz = 48000, .bitrate_kbps = 1}, {}, at).empty());
    const std::vector<float> silence(1536);
    const std::vector<std::span<const float>> block{silence, silence};
    CHECK_FALSE(session.encode_objects(block, at).has_value());
}

TEST_CASE("an AC-4 object session holds a position that the stream cannot code", "[ac4][take]") {
    // A sender on the network chooses these, and the session has to go on.
    TakeEncoder session;
    const auto at = placed(0.0);
    REQUIRE(session.open_objects({.sample_rate_hz = kRate, .bitrate_kbps = 256}, {}, at) == "");
    const std::vector<float> silence(2048);
    const std::vector<std::span<const float>> block{silence, silence};
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(session
              .encode_objects(block, {{{.position = {.x = 1.4, .y = -3.0, .z = -2.0}, .gain = 40.0},
                                       {.position = {.x = nan, .y = 0.5, .z = 9.0}, .gain = 1e-9}}})
              .has_value());
    CHECK(
        session
            .encode_objects(block, {{{.position = {}, .gain = nan}, {.position = {}, .gain = 0.0}}})
            .has_value());
}
