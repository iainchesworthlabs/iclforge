#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "iclforge/adm/coordinates.hpp"
#include "iclforge/adm/iab_bridge.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/oba/atmos.hpp"
#include "iclforge/objects/motion.hpp"
#include "iclforge/iab/ac3iab.hpp"
#include "iclforge/iab/model.hpp"

// iclforge::adm::build_iab - IAB reader bridge, phase 3 ("IAB (SMPTE ST 2098-2) reader", see
// ROADMAP.md). Most cases here construct iclforge::iab::IABitstreamFrame/IaFrame/BedDefinition/
// ObjectDefinition values directly (plain aggregates, per ac3iab/model.hpp's own design - no
// parser needed to build one), the same "construct the model directly, no byte-level round trip"
// approach test_adm_bridge.cpp already uses for its own non-flagship cases. The one flagship test
// at the bottom goes through a REAL byte-level IABitstream fixture and
// iclforge::iab::parse_iabitstream() end to end, then through a real
// iclforge::ac3::oba::AtmosEncoder/iclforge::ac3::Eac3Decoder round trip, per this project's own
// standard for codec-adjacent behaviour.

namespace {

// §10.2.4 Table 17 / Table 23: 24 fps -> 8 pan sub blocks - used by every non-flagship fixture
// below except the one exercising sub-block timing directly, which picks its own smaller count
// for a simpler fixture (the flagship test likewise uses its own frame rate).
constexpr std::uint8_t kFrameRateCode = 0x0;

iclforge::iab::IABitstreamFrame make_frame(std::vector<iclforge::iab::BedDefinition> beds = {},
                                    std::vector<iclforge::iab::ObjectDefinition> objects = {},
                                    std::uint32_t sample_rate = 48000) {
    iclforge::iab::IABitstreamFrame entry;
    entry.frame.version = 1;
    entry.frame.sample_rate = sample_rate;
    entry.frame.bit_depth = 16;
    entry.frame.frame_rate_code = kFrameRateCode;
    entry.frame.beds = std::move(beds);
    entry.frame.objects = std::move(objects);
    return entry;
}

iclforge::iab::BedChannel make_bed_channel(std::uint32_t channel_id,
                                           std::uint32_t audio_data_id = 0, double gain = 1.0) {
    iclforge::iab::BedChannel channel;
    channel.channel_id = channel_id;
    channel.audio_data_id = audio_data_id;
    channel.gain = gain;
    return channel;
}

iclforge::iab::BedDefinition make_bed(std::uint32_t meta_id,
                                      std::vector<iclforge::iab::BedChannel> channels,
                                      bool conditional = false) {
    iclforge::iab::BedDefinition bed;
    bed.meta_id = meta_id;
    bed.activation.conditional = conditional;
    bed.channels = std::move(channels);
    return bed;
}

iclforge::iab::ObjectPanSubBlock make_sub_block(double x, double y, double z, double gain = 1.0) {
    iclforge::iab::ObjectPanSubBlock block;
    block.has_pan_info = true;
    block.gain = gain;
    block.position = {.x = x, .y = y, .z = z};
    return block;
}

iclforge::iab::ObjectDefinition make_object(std::uint32_t meta_id,
                                     std::vector<iclforge::iab::ObjectPanSubBlock> sub_blocks,
                                     std::uint32_t audio_data_id = 0, bool conditional = false) {
    iclforge::iab::ObjectDefinition object;
    object.meta_id = meta_id;
    object.audio_data_id = audio_data_id;
    object.activation.conditional = conditional;
    object.sub_blocks = std::move(sub_blocks);
    return object;
}

iclforge::iab::AudioDataPcm make_pcm(std::uint32_t audio_data_id, std::size_t count,
                                     float value = 0.0f) {
    iclforge::iab::AudioDataPcm pcm;
    pcm.audio_data_id = audio_data_id;
    pcm.samples.assign(count, value);
    return pcm;
}

// A minimal AudioDataDLC element (Annex B): 48 kHz, no predictor, every sub block direct PCM with
// `magnitude` as the residual of each sample (BitDepth 8, positive), ShiftBits 16. At 24 fps
// (Table 30) that is 10 sub blocks of 200 samples, so a frame of 2000 samples of 127 << 16.
iclforge::iab::AudioDataDlc make_dlc(std::uint32_t audio_data_id, unsigned magnitude) {
    std::vector<bool> bits;
    const auto push = [&bits](std::uint64_t value, unsigned width) {
        for (unsigned i = 0; i < width; ++i) {
            bits.push_back(((value >> (width - 1 - i)) & 1U) != 0);
        }
    };
    push(0, 2);   // DLCSampleRate: 48 kHz
    push(16, 5);  // ShiftBits
    push(0, 2);   // NumPredRegions48
    for (unsigned n = 0; n < 10; ++n) {
        push(0, 1);  // CodeType: direct PCM
        push(8, 5);  // BitDepth
        for (unsigned i = 0; i < 200; ++i) {
            push(magnitude, 8);
            push(0, 1);  // sign
        }
    }
    iclforge::iab::AudioDataDlc element;
    element.audio_data_id = audio_data_id;
    element.coded.assign((bits.size() + 7) / 8, std::byte{0});
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (bits[i]) {
            element.coded[i / 8] |= static_cast<std::byte>(0x80U >> (i % 8));
        }
    }
    return element;
}

}  // namespace

// ---------------------------------------------------------------------------
// Coordinate conversion
// ---------------------------------------------------------------------------

TEST_CASE("iab_position_to_room is a direct passthrough", "[adm][bridge][iab][coordinates]") {
    // §11.1 vs oamd.hpp's own §4.2.1 comment - see coordinates.hpp's own top comment on why no
    // formula is needed: x/y already share the same convention, and z's zero is the same
    // screen/ear-height reference, just never negative on the IAB side.
    SECTION("front left corner, screen height") {
        const auto room = iclforge::adm::iab_position_to_room({.x = 0.0, .y = 0.0, .z = 0.0});
        CHECK_THAT(room.x, Catch::Matchers::WithinAbs(0.0, 1e-9));
        CHECK_THAT(room.y, Catch::Matchers::WithinAbs(0.0, 1e-9));
        CHECK_THAT(room.z, Catch::Matchers::WithinAbs(0.0, 1e-9));
    }
    SECTION("middle of ceiling") {
        const auto room = iclforge::adm::iab_position_to_room({.x = 0.5, .y = 0.5, .z = 1.0});
        CHECK_THAT(room.x, Catch::Matchers::WithinAbs(0.5, 1e-9));
        CHECK_THAT(room.y, Catch::Matchers::WithinAbs(0.5, 1e-9));
        CHECK_THAT(room.z, Catch::Matchers::WithinAbs(1.0, 1e-9));
    }
    SECTION("back right corner, screen height") {
        const auto room = iclforge::adm::iab_position_to_room({.x = 1.0, .y = 1.0, .z = 0.0});
        CHECK_THAT(room.x, Catch::Matchers::WithinAbs(1.0, 1e-9));
        CHECK_THAT(room.y, Catch::Matchers::WithinAbs(1.0, 1e-9));
        CHECK_THAT(room.z, Catch::Matchers::WithinAbs(0.0, 1e-9));
    }
}

// ---------------------------------------------------------------------------
// Table 19 ChannelID -> placement (indirect - see iab_bridge.cpp's own placement_for_channel_id
// comment for the full cited mapping table; tested here through build_iab()'s public behaviour,
// the smallest fixture that isolates it, rather than exposing that lookup itself)
// ---------------------------------------------------------------------------

TEST_CASE("build_iab maps supported Table 19 ChannelIDs to the right BedLabel position",
          "[adm][bridge][iab]") {
    struct Case {
        std::uint32_t channel_id;
        iclforge::objects::oba::BedLabel label;
    };
    // A representative subset, not the full table - see iab_bridge.cpp's own comment for the rest.
    const auto test_case = GENERATE(Case{0x0, iclforge::objects::oba::BedLabel::kL},
                                    Case{0x2, iclforge::objects::oba::BedLabel::kC},
                                    Case{0x4, iclforge::objects::oba::BedLabel::kR},
                                    Case{0x6, iclforge::objects::oba::BedLabel::kLs},
                                    Case{0xA, iclforge::objects::oba::BedLabel::kRs},
                                    Case{0x7, iclforge::objects::oba::BedLabel::kLb},
                                    Case{0x8, iclforge::objects::oba::BedLabel::kRb},
                                    Case{0x86, iclforge::objects::oba::BedLabel::kLfe},
                                    Case{0x87, iclforge::objects::oba::BedLabel::kLfe2},
                                    Case{0x88, iclforge::objects::oba::BedLabel::kLw},
                                    Case{0x89, iclforge::objects::oba::BedLabel::kRw},
                                    Case{0x80, iclforge::objects::oba::BedLabel::kTfl},
                                    Case{0x84, iclforge::objects::oba::BedLabel::kTsl});
    CAPTURE(test_case.channel_id);

    auto frame = make_frame({make_bed(1, {make_bed_channel(test_case.channel_id)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->channel_count() == 1);
    CHECK(result->is_bed[0]);

    const auto expected = iclforge::objects::oba::bed_label_position(test_case.label);
    const auto placement = result->paths[0].evaluate(0.0);
    CHECK_THAT(placement.position.x, Catch::Matchers::WithinAbs(expected.x, 1e-9));
    CHECK_THAT(placement.position.y, Catch::Matchers::WithinAbs(expected.y, 1e-9));
    CHECK_THAT(placement.position.z, Catch::Matchers::WithinAbs(expected.z, 1e-9));
}

TEST_CASE("build_iab places the Table 19 codes that have no BedLabel from ST 2098-5 Annex B",
          "[adm][bridge][iab]") {
    struct Case {
        std::uint32_t channel_id;
        double x;
        double y;
        double z;
    };
    // x 0 left wall to 1 right, y 0 screen to 1 rear wall, z 0 ear height to 1 ceiling.
    const auto test_case = GENERATE(Case{0x1, 0.25, 0.0, 0.0},        // Left Center
                                    Case{0x3, 0.75, 0.0, 0.0},        // Right Center
                                    Case{0x5, 0.0, 0.5, 0.0},         // Left Side Surround
                                    Case{0x9, 1.0, 0.5, 0.0},         // Right Side Surround
                                    Case{0xB, 0.25, 0.5, 1.0},        // Left Top Surround
                                    Case{0xC, 0.75, 0.5, 1.0},        // Right Top Surround
                                    Case{0x10, 0.5, 0.0, 1.0},        // Center Height
                                    Case{0x11, 0.0, 2.0 / 3.0, 1.0},  // Left Surround Height
                                    Case{0x12, 1.0, 2.0 / 3.0, 1.0},  // Right Surround Height
                                    Case{0x13, 0.0, 0.5, 1.0},        // Left Side Surround Height
                                    Case{0x14, 1.0, 0.5, 1.0},        // Right Side Surround Height
                                    Case{0x15, 0.0, 1.0, 1.0},        // Left Rear Surround Height
                                    Case{0x16, 1.0, 1.0, 1.0},        // Right Rear Surround Height
                                    Case{0x17, 0.5, 0.5, 1.0});       // Top Surround
    CAPTURE(test_case.channel_id);

    auto frame = make_frame({make_bed(1, {make_bed_channel(test_case.channel_id)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->channel_count() == 1);
    CHECK(result->is_bed[0]);
    CHECK_FALSE(result->is_lfe[0]);

    const auto placement = result->paths[0].evaluate(0.0);
    CHECK_THAT(placement.position.x, Catch::Matchers::WithinAbs(test_case.x, 1e-9));
    CHECK_THAT(placement.position.y, Catch::Matchers::WithinAbs(test_case.y, 1e-9));
    CHECK_THAT(placement.position.z, Catch::Matchers::WithinAbs(test_case.z, 1e-9));
}

TEST_CASE(
    "build_iab accepts every Table 19 code the standard defines and refuses the reserved ones",
    "[adm][bridge][iab]") {
    // 0x0-0x17 and 0x80-0x89 are defined; 0x18-0x7F are Reserved for D-Cinema and the rest are not
    // in the table (§10.3.5).
    const auto channel_id = GENERATE(0x0, 0x7, 0xA, 0xD, 0x17, 0x80, 0x89, 0x18, 0x7F, 0x8A, 0xFF);
    CAPTURE(channel_id);
    const bool defined = channel_id <= 0x17 || (channel_id >= 0x80 && channel_id <= 0x89);
    auto frame =
        make_frame({make_bed(1, {make_bed_channel(static_cast<std::uint32_t>(channel_id))})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    CHECK(result.has_value() == defined);
    if (!defined) {
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error() == iclforge::adm::BridgeError::kUnsupportedIabChannel);
    }
}

TEST_CASE(
    "build_iab bridges the Dolby Atmos cinema 9.1 bed: Lss, Rss, Lrs, Rrs and an overhead pair",
    "[adm][bridge][iab]") {
    // L C R Lss Rss Lrs Rrs LFE Lts Rts: the bed 9.1OH of ST 2098-5 Table 2 names. Every one of the
    // side-surround and top-surround codes used to be refused, so a stream with the usual cinema
    // bed could not be bridged at all.
    auto frame = make_frame(
        {make_bed(1, {make_bed_channel(0x0), make_bed_channel(0x2), make_bed_channel(0x4),
                      make_bed_channel(0x5), make_bed_channel(0x9), make_bed_channel(0x7),
                      make_bed_channel(0x8), make_bed_channel(0xD), make_bed_channel(0xB),
                      make_bed_channel(0xC)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->channel_count() == 10);
    CHECK(std::count(result->is_lfe.begin(), result->is_lfe.end(), true) == 1);
    CHECK(result->unmapped.size() == 10);
    for (const auto& notes : result->unmapped) {
        CHECK(notes.empty());
    }
}

TEST_CASE("build_iab routes an LFE bed channel at gain 0 / lfe_send 1", "[adm][bridge][iab]") {
    auto frame = make_frame({make_bed(1, {make_bed_channel(0xD /* LFE */)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->is_lfe[0]);
    const auto placement = result->paths[0].evaluate(0.0);
    CHECK(placement.gain == 0.0);
    CHECK(placement.lfe_send == 1.0);
}

// ---------------------------------------------------------------------------
// MetaID cross-frame identity (§10.3.1)
// ---------------------------------------------------------------------------

TEST_CASE("build_iab tracks a channel's identity by MetaID across frames", "[adm][bridge][iab]") {
    // AudioDataID left at its default (0) - legitimate silence per §10.3.6, so this fixture stays
    // focused on identity tracking and does not also need a matching AudioDataPCM element.
    std::vector<iclforge::iab::IABitstreamFrame> frames;
    frames.push_back(make_frame({make_bed(7, {make_bed_channel(0x2)})}));
    frames.push_back(make_frame({make_bed(7, {make_bed_channel(0x2)})}));
    frames.push_back(make_frame({make_bed(7, {make_bed_channel(0x2)})}));

    const auto result = iclforge::adm::build_iab(frames);
    REQUIRE(result.has_value());
    // Same MetaID+ChannelID every frame -> ONE channel, not three.
    CHECK(result->channel_count() == 1);
}

TEST_CASE("build_iab silence-fills a frame where a channel is absent", "[adm][bridge][iab]") {
    const auto samples_per_frame = *iclforge::iab::sample_count(kFrameRateCode, false);

    std::vector<iclforge::iab::IABitstreamFrame> frames;
    auto present = make_frame({make_bed(1, {make_bed_channel(0x2, 1)})});
    present.frame.audio_pcm.push_back(make_pcm(1, samples_per_frame, 0.5f));
    frames.push_back(present);
    frames.push_back(make_frame());  // the bed is entirely absent this frame

    const auto result = iclforge::adm::build_iab(frames);
    REQUIRE(result.has_value());
    REQUIRE(result->channel_count() == 1);
    REQUIRE(result->pcm[0].size() == 2 * samples_per_frame);
    for (std::size_t i = 0; i < samples_per_frame; ++i) {
        CHECK(result->pcm[0][i] == 0.5f);
    }
    for (std::size_t i = samples_per_frame; i < 2 * samples_per_frame; ++i) {
        CHECK(result->pcm[0][i] == 0.0f);
    }
}

TEST_CASE("build_iab excludes a conditionally-Activated Bed from the channel set",
          "[adm][bridge][iab]") {
    auto frame = make_frame({make_bed(1, {make_bed_channel(0x2)}, /*conditional=*/true)});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    CHECK(result->channel_count() == 0);
}

// ---------------------------------------------------------------------------
// Object position / gain
// ---------------------------------------------------------------------------

TEST_CASE("build_iab places an Object via iab_position_to_room and its own gain",
          "[adm][bridge][iab]") {
    auto frame = make_frame({}, {make_object(2, {make_sub_block(0.9, 0.5, 0.0, 0.5)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->channel_count() == 1);
    CHECK_FALSE(result->is_bed[0]);

    // Sub block 0 of 8 -> keyframe at 1/8 of the frame's own duration (its own END - see
    // iab_bridge.cpp's own comment on why - not its start). Evaluated well inside that span, so a
    // KeyframePath clamped to a single keyframe (holding everywhere) still reads the same value -
    // see the dedicated timing test below for a fixture that actually distinguishes "at the
    // sub-block's end" from "at its start".
    const auto duration =
        static_cast<double>(*iclforge::iab::sample_count(kFrameRateCode, false)) / 48000.0;
    const auto placement = result->paths[0].evaluate(duration / 8.0);
    CHECK_THAT(placement.position.x, Catch::Matchers::WithinAbs(0.9, 1e-9));
    CHECK_THAT(placement.position.y, Catch::Matchers::WithinAbs(0.5, 1e-9));
    CHECK_THAT(placement.gain, Catch::Matchers::WithinAbs(0.5, 1e-9));
    CHECK(placement.lfe_send == 0.0);  // objects never route to the LFE by panning
}

TEST_CASE("build_iab places each active Object sub block's keyframe at its own end-time",
          "[adm][bridge][iab]") {
    // A frame rate with exactly 2 pan sub blocks (§10.2.4 Table 17 / Table 23: 0x8 = 120 fps),
    // both carrying distinct, real pan info - the smallest fixture that can tell "keyframe at
    // sub-block (i+1)/N * duration" apart from "at i/N * duration" (see iab_bridge.cpp's own
    // sub-block loop comment for the citation this proves).
    constexpr std::uint8_t kTwoSubBlockRate = 0x8;
    iclforge::iab::IABitstreamFrame frame;
    frame.frame.version = 1;
    frame.frame.sample_rate = 48000;
    frame.frame.bit_depth = 16;
    frame.frame.frame_rate_code = kTwoSubBlockRate;
    frame.frame.objects = {
        make_object(2, {make_sub_block(0.0, 0.5, 0.0), make_sub_block(1.0, 0.5, 0.0)})};

    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());

    const auto duration =
        static_cast<double>(*iclforge::iab::sample_count(kTwoSubBlockRate, false)) / 48000.0;
    // With the correct "keyframe at (sb+1)/N * duration" formula, the two keyframes land at
    // (duration/2, x=0.0) and (duration, x=1.0). A quarter of the way through the frame is BEFORE
    // the first keyframe, so KeyframePath holds x at 0.0 there; a wrong "at sb/N * duration"
    // formula would instead put keyframes at (0, x=0.0) and (duration/2, x=1.0), which by that
    // point would already be interpolated up to x=0.5 - a clearly different, wrong value, not one
    // that could coincidentally match.
    const auto quarter = result->paths[0].evaluate(duration / 4.0);
    CHECK_THAT(quarter.position.x, Catch::Matchers::WithinAbs(0.0, 1e-9));
    // Three-quarters through: correctly halfway between the two real keyframes (x=0.5); the wrong
    // formula would already be held at its own last keyframe's value (x=1.0) by this point.
    const auto three_quarters = result->paths[0].evaluate(3.0 * duration / 4.0);
    CHECK_THAT(three_quarters.position.x, Catch::Matchers::WithinAbs(0.5, 1e-9));
}

// ---------------------------------------------------------------------------
// ObjectSpread and zone control
// ---------------------------------------------------------------------------

namespace {

using iclforge::objects::oba::ZoneConstraint;

// Zone order of ST 2098-2 Table 24: screen left, screen centre, screen right, left wall, right
// wall, rear left, rear right, overhead left, overhead right.
std::array<double, iclforge::iab::kZoneCount> nine_zones(std::array<bool, 9> included) {
    std::array<double, iclforge::iab::kZoneCount> gains{};
    for (std::size_t i = 0; i < gains.size(); ++i) {
        gains[i] = included[i] ? 1.0 : 0.0;
    }
    return gains;
}

}  // namespace

TEST_CASE("iab_spread_to_size renames spread onto width, depth and height", "[adm][bridge][iab][spread]") {
    using iclforge::iab::ObjectSpread;
    using iclforge::iab::ObjectSpreadMode;

    SECTION("a point source has no extent") {
        const auto size = iclforge::adm::iab_spread_to_size({.mode = ObjectSpreadMode::kNone});
        CHECK(size.is_point());
    }
    SECTION("an isotropic spread is the same on every axis") {
        const auto size = iclforge::adm::iab_spread_to_size(
            {.mode = ObjectSpreadMode::kOneD, .x = 0.25, .y = 0.25, .z = 0.25});
        CHECK(size.width == 0.25);
        CHECK(size.depth == 0.25);
        CHECK(size.height == 0.25);
        CHECK(size.is_isotropic());
    }
    SECTION("a 3-D spread keeps its axes: x is width, y depth, z height") {
        const auto size = iclforge::adm::iab_spread_to_size(
            {.mode = ObjectSpreadMode::kThreeD, .x = 0.1, .y = 0.5, .z = 1.0});
        CHECK(size.width == 0.1);
        CHECK(size.depth == 0.5);
        CHECK(size.height == 1.0);
    }
}

TEST_CASE("iab_zones_to_constraint maps Table 24's include patterns onto Table 20's presets",
          "[adm][bridge][iab][zones]") {
    struct Row {
        std::array<bool, 9> included;
        ZoneConstraint zone;
        bool elevation;
    };
    const std::vector<Row> rows{
        {{true, true, true, true, true, true, true, true, true}, ZoneConstraint::kNone, true},
        {{true, true, true, true, true, false, false, true, true}, ZoneConstraint::kBackExcluded, true},
        {{true, true, true, false, false, true, true, true, false}, ZoneConstraint::kSideExcluded, true},
        {{false, true, false, false, false, true, true, false, false}, ZoneConstraint::kCentreAndBackOnly, false},
        {{true, true, true, false, false, false, false, false, false}, ZoneConstraint::kScreenOnly, false},
        {{false, false, false, true, true, true, true, true, true}, ZoneConstraint::kSurroundOnly, true},
    };
    for (const auto& row : rows) {
        const auto mapping = iclforge::adm::iab_zones_to_constraint(nine_zones(row.included));
        CHECK(mapping.exact);
        CHECK(mapping.zone == row.zone);
        CHECK(mapping.enable_elevation == row.elevation);
    }
}

TEST_CASE("iab_zones_to_constraint takes the preset that covers a pattern no preset says exactly",
          "[adm][bridge][iab][zones]") {
    struct Row {
        std::array<bool, 9> included;
        ZoneConstraint zone;
        bool elevation;
    };
    // The presets cannot say these exactly; each takes the preset that includes every zone the
    // pattern does and lets the object into the nearest extra zones.
    const std::vector<Row> rows{
        // Screen left alone: the screen preset adds the centre and right screen zones.
        {{true, false, false, false, false, false, false, true, true},
         ZoneConstraint::kScreenOnly,
         true},
        // Screen centre alone.
        {{false, true, false, false, false, false, false, false, false},
         ZoneConstraint::kScreenOnly,
         false},
        // Left wall alone: surround only adds the right wall and the rear.
        {{false, false, false, true, false, false, false, false, false},
         ZoneConstraint::kSurroundOnly,
         false},
        // Both walls: surround only adds the rear pair, which is nearer than back excluded's
        // screen.
        {{false, false, false, true, true, false, false, false, false},
         ZoneConstraint::kSurroundOnly,
         false},
        // Screen left and the left wall: back excluded adds the rest of the front and the right
        // wall.
        {{true, false, false, true, false, false, false, false, false},
         ZoneConstraint::kBackExcluded,
         false},
        // The left screen and the rear: side excluded is the narrowest that holds both.
        {{true, false, false, false, false, true, true, false, false},
         ZoneConstraint::kSideExcluded,
         false},
    };
    for (const auto& row : rows) {
        CAPTURE(static_cast<int>(row.zone));
        const auto mapping = iclforge::adm::iab_zones_to_constraint(nine_zones(row.included));
        CHECK_FALSE(mapping.exact);
        CHECK(mapping.zone == row.zone);
        CHECK(mapping.enable_elevation == row.elevation);
    }
}

TEST_CASE("iab_zones_to_constraint never excludes a zone the pattern includes",
          "[adm][bridge][iab][zones]") {
    // Every non-empty horizontal pattern: the preset it maps to includes every included zone, and
    // the mapping is exact exactly for the six presets' own patterns.
    const std::array<std::array<bool, 7>, 6> presets{{
        {true, true, true, true, true, true, true},
        {true, true, true, true, true, false, false},
        {true, true, true, false, false, true, true},
        {false, true, false, false, false, true, true},
        {true, true, true, false, false, false, false},
        {false, false, false, true, true, true, true},
    }};
    const std::array<ZoneConstraint, 6> constraints{
        ZoneConstraint::kNone,         ZoneConstraint::kBackExcluded,
        ZoneConstraint::kSideExcluded, ZoneConstraint::kCentreAndBackOnly,
        ZoneConstraint::kScreenOnly,   ZoneConstraint::kSurroundOnly};
    for (unsigned pattern = 1; pattern < 128; ++pattern) {
        std::array<bool, 9> included{};
        for (std::size_t zone = 0; zone < 7; ++zone) {
            included[zone] = ((pattern >> zone) & 1U) != 0;
        }
        CAPTURE(pattern);
        const auto mapping = iclforge::adm::iab_zones_to_constraint(nine_zones(included));
        const auto chosen = static_cast<std::size_t>(
            std::find(constraints.begin(), constraints.end(), mapping.zone) - constraints.begin());
        REQUIRE(chosen < presets.size());
        std::array<bool, 7> horizontal{};
        std::copy_n(included.begin(), 7, horizontal.begin());
        for (std::size_t zone = 0; zone < 7; ++zone) {
            if (horizontal[zone]) {
                CHECK(presets[chosen][zone]);
            }
        }
        const bool is_preset =
            std::find(presets.begin(), presets.end(), horizontal) != presets.end();
        CHECK(mapping.exact == is_preset);
    }
}

TEST_CASE("iab_zones_to_constraint with no zone included has nothing to cover",
          "[adm][bridge][iab][zones]") {
    const auto mapping = iclforge::adm::iab_zones_to_constraint(
        nine_zones({false, false, false, false, false, false, false, true, true}));
    CHECK_FALSE(mapping.exact);
    CHECK(mapping.zone == ZoneConstraint::kNone);
    CHECK(mapping.enable_elevation);
}

TEST_CASE("iab_zones_to_constraint treats a zone gain as included from 0.5", "[adm][bridge][iab][zones]") {
    auto gains = nine_zones({true, true, true, true, true, false, false, true, true});
    gains[5] = 0.49;
    gains[6] = 0.1;
    CHECK(iclforge::adm::iab_zones_to_constraint(gains).zone == ZoneConstraint::kBackExcluded);
    gains[5] = 0.5;
    gains[6] = 0.5;
    CHECK(iclforge::adm::iab_zones_to_constraint(gains).zone == ZoneConstraint::kNone);
}

TEST_CASE("iab_zones19_to_constraint reads the base layer for the horizontal zones", "[adm][bridge][iab][zones]") {
    // Table 28: 0-2 base screen, 3-5 height screen, 6-8 base rear, 9-11 height rear, 12 base left
    // wall, 13 height left wall, 14 base right wall, 15 height right wall, 16-18 ceiling.
    std::array<double, iclforge::iab::kZone19Count> gains{};
    gains.fill(1.0);

    auto mapping = iclforge::adm::iab_zones19_to_constraint(gains);
    CHECK(mapping.exact);
    CHECK(mapping.zone == ZoneConstraint::kNone);
    CHECK(mapping.enable_elevation);

    // Screen only, no height or ceiling zones.
    gains.fill(0.0);
    gains[0] = gains[1] = gains[2] = 1.0;
    mapping = iclforge::adm::iab_zones19_to_constraint(gains);
    CHECK(mapping.zone == ZoneConstraint::kScreenOnly);
    CHECK_FALSE(mapping.enable_elevation);

    // Everything but the rear and the height rear: back excluded; a ceiling zone keeps elevation.
    gains.fill(1.0);
    gains[6] = gains[7] = gains[8] = 0.0;
    gains[9] = gains[10] = gains[11] = 0.0;
    mapping = iclforge::adm::iab_zones19_to_constraint(gains);
    CHECK(mapping.zone == ZoneConstraint::kBackExcluded);
    CHECK(mapping.enable_elevation);

    // Only part of the rear included: no preset says it exactly, and every other zone is in.
    gains[7] = 1.0;
    mapping = iclforge::adm::iab_zones19_to_constraint(gains);
    CHECK_FALSE(mapping.exact);
    CHECK(mapping.zone == ZoneConstraint::kNone);

    // The rear-left zone alone: the rear is one group in the presets, so it asks for all of it, and
    // surround only is the nearest preset that has it.
    gains.fill(0.0);
    gains[6] = 1.0;
    mapping = iclforge::adm::iab_zones19_to_constraint(gains);
    CHECK_FALSE(mapping.exact);
    CHECK(mapping.zone == ZoneConstraint::kSurroundOnly);
    CHECK_FALSE(mapping.enable_elevation);
}

TEST_CASE("build_iab carries spread and zone control onto the keyframe", "[adm][bridge][iab][spread][zones]") {
    auto block = make_sub_block(0.5, 0.5, 0.25);
    block.spread = {.mode = iclforge::iab::ObjectSpreadMode::kThreeD, .x = 0.2, .y = 0.4, .z = 0.6};
    block.zone_gains = nine_zones({true, true, true, false, false, false, false, false, false});
    block.snap = true;
    auto frame = make_frame({}, {make_object(2, {block})});

    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    const auto placement = result->paths[0].evaluate(0.0);
    CHECK(placement.size.width == 0.2);
    CHECK(placement.size.depth == 0.4);
    CHECK(placement.size.height == 0.6);
    CHECK(placement.zone == ZoneConstraint::kScreenOnly);
    CHECK_FALSE(placement.enable_elevation);
    CHECK(placement.snap);
}

TEST_CASE("build_iab without spread or zone control leaves the object a constraint-free point",
          "[adm][bridge][iab][spread][zones]") {
    auto frame = make_frame({}, {make_object(2, {make_sub_block(0.5, 0.5, 0.0)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    const auto placement = result->paths[0].evaluate(0.0);
    CHECK(placement.size.is_point());
    CHECK(placement.zone == ZoneConstraint::kNone);
    CHECK(placement.enable_elevation);
}

TEST_CASE("build_iab lists what the Atmos encode carries only approximately",
          "[adm][bridge][iab][zones]") {
    auto block = make_sub_block(0.5, 0.5, 0.0);
    // Screen left alone has no preset; its gain is not a whole one; the object has decorrelation
    // and a snap tolerance tighter than the default.
    block.zone_gains = nine_zones({true, false, false, false, false, false, false, false, false});
    (*block.zone_gains)[0] = 0.6;
    block.decorrelation = 0.3;
    block.snap = true;
    block.snap_tolerance = 0.2;
    auto frame = make_frame({}, {make_object(2, {block})});

    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->unmapped.size() == 1);
    const auto& notes = result->unmapped[0];
    REQUIRE(notes.size() == 4);
    CHECK(notes[0] == "zone control (matches no Table 20 preset; carried as screen only)");
    CHECK(notes[1] == "zone gain between 0 and 1 (read as included from 0.5)");
    CHECK(notes[2] == "decorrelation");
    CHECK(notes[3] == "snap tolerance");
    CHECK(result->paths[0].evaluate(0.0).zone == ZoneConstraint::kScreenOnly);
}

TEST_CASE("build_iab lists nothing for an object whose metadata is carried as written",
          "[adm][bridge][iab][zones]") {
    auto block = make_sub_block(0.5, 0.5, 0.0);
    block.zone_gains = nine_zones({true, true, true, false, false, false, false, false, false});
    block.snap = true;  // no tolerance: the default of 1.0, always snap
    auto frame = make_frame({}, {make_object(2, {block})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->unmapped.size() == 1);
    CHECK(result->unmapped[0].empty());
}

TEST_CASE("build_iab lets ObjectZoneDefinition19 replace the nine-zone control", "[adm][bridge][iab][zones]") {
    // 120 fps has two pan sub blocks. The object's own control says screen only in both; the
    // zone19 child says everything in sub block 0 and holds (no ZoneInfoExists) in sub block 1.
    constexpr std::uint8_t kTwoSubBlockRate = 0x8;
    auto first = make_sub_block(0.0, 0.5, 0.0);
    first.zone_gains = nine_zones({true, true, true, false, false, false, false, false, false});
    auto second = make_sub_block(1.0, 0.5, 0.0);
    second.zone_gains = first.zone_gains;
    auto object = make_object(2, {first, second});

    iclforge::iab::ObjectZoneDefinition19 zone19;
    zone19.sub_blocks.resize(2);
    zone19.sub_blocks[0].zone_gains.fill(1.0);
    zone19.sub_blocks[1].has_zone_info = false;
    object.zone19 = zone19;

    iclforge::iab::IABitstreamFrame frame;
    frame.frame.sample_rate = 48000;
    frame.frame.bit_depth = 16;
    frame.frame.frame_rate_code = kTwoSubBlockRate;
    frame.frame.objects = {object};

    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    const auto duration = static_cast<double>(*iclforge::iab::sample_count(kTwoSubBlockRate, false)) / 48000.0;
    CHECK(result->paths[0].evaluate(duration / 2.0).zone == ZoneConstraint::kNone);
    CHECK(result->paths[0].evaluate(duration).zone == ZoneConstraint::kNone);
}

// ---------------------------------------------------------------------------
// Error paths
// ---------------------------------------------------------------------------

TEST_CASE("build_iab refuses an empty frame span", "[adm][bridge][iab]") {
    const auto result = iclforge::adm::build_iab({});
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == iclforge::adm::BridgeError::kEmptyIabStream);
}

TEST_CASE("build_iab refuses a non-zero AudioDataID with no matching essence",
          "[adm][bridge][iab]") {
    auto frame = make_frame({make_bed(1, {make_bed_channel(0x2, /*audio_data_id=*/9)})});
    // No AudioDataPCM element with audio_data_id == 9 anywhere in the frame.
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == iclforge::adm::BridgeError::kNoIabEssenceForChannel);
}

TEST_CASE("build_iab decodes AudioDataDLC essence", "[adm][bridge][iab]") {
    auto frame = make_frame({make_bed(1, {make_bed_channel(0x2, /*audio_data_id=*/9)})});
    frame.frame.audio_dlc.push_back(make_dlc(9, 127));

    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->pcm.size() == 1);
    REQUIRE(result->pcm[0].size() == 2000);
    const float expected = static_cast<float>((127.0 * 65536.0) / 2147483648.0);
    CHECK(result->pcm[0].front() == expected);
    CHECK(result->pcm[0].back() == expected);
}

TEST_CASE("build_iab reports an AudioDataDLC element that fails to decode", "[adm][bridge][iab]") {
    auto frame = make_frame({make_bed(1, {make_bed_channel(0x2, /*audio_data_id=*/9)})});
    auto broken = make_dlc(9, 127);
    broken.coded.resize(40);
    frame.frame.audio_dlc.push_back(std::move(broken));

    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == iclforge::adm::BridgeError::kBadIabAudio);
}

TEST_CASE("build_iab treats AudioDataID 0 as legitimate silence, not an error",
          "[adm][bridge][iab]") {
    auto frame = make_frame({make_bed(1, {make_bed_channel(0x2, /*audio_data_id=*/0)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    REQUIRE(result->pcm[0].size() == *iclforge::iab::sample_count(kFrameRateCode, false));
    for (const float sample : result->pcm[0]) {
        CHECK(sample == 0.0f);
    }
}

namespace {

// Every ChannelID here maps to a distinct BedLabel (§10.3.5's own uniqueness rule - "A ChannelID
// shall not be indicated more than once within a BedDefinition element"), so these exercise the
// count cap itself, not the mapping table. Sixteen channels, of which 0xD is the LFE: fifteen speaker
// feeds and the LFE.
constexpr std::array<std::uint32_t, 16> kSixteenIds = {0x0, 0x2, 0x4,  0x6,  0xA,  0x7,  0x8,  0xD,
                                                       0xE, 0xF, 0x82, 0x83, 0x84, 0x85, 0x88, 0x89};

std::vector<iclforge::iab::BedChannel> sixteen_channels() {
    std::vector<iclforge::iab::BedChannel> channels;
    for (const auto id : kSixteenIds) {
        channels.push_back(make_bed_channel(id));
    }
    return channels;
}

}  // namespace

TEST_CASE("build_iab holds fifteen channels and the LFE, because the LFE is not one of them",
          "[adm][bridge][iab]") {
    // TS 103 420 8.3.2.2's sixteen are fifteen objects and AtmosEncoder's own implicit LFE, so the
    // LFE channel must not be counted against the fifteen as well - it was, and this was refused.
    auto frame = make_frame({make_bed(1, sixteen_channels())});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    CHECK(result->channel_count() == 16);
    CHECK(result->object_slot_count() == 15);
    CHECK(result->lfe_count() == 1);
}

TEST_CASE("build_iab refuses a sixteenth channel that is not the LFE", "[adm][bridge][iab]") {
    // The same sixteen, and one more from a second bed (a different MetaID is a different
    // channel): sixteen that take an object slot, one too many beside the LFE.
    auto frame = make_frame({make_bed(1, sixteen_channels()), make_bed(2, {make_bed_channel(0x0)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == iclforge::adm::BridgeError::kTooManyChannels);
}

TEST_CASE("build_iab takes a larger programme when the caller asks for one", "[adm][bridge][iab]") {
    auto frame =
        make_frame({make_bed(1, sixteen_channels()), make_bed(2, {make_bed_channel(0x0)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1}, 16);
    REQUIRE(result.has_value());
    CHECK(result->object_slot_count() == 16);
    CHECK(result->lfe_count() == 1);
}

TEST_CASE("build_iab counts neither LFE of a dual-LFE programme against the fifteen",
          "[adm][bridge][iab]") {
    // 0xD is the LFE and 0x87 the BS.2051-2 LFE2 alias, in two beds. Fifteen speaker feeds beside them.
    std::vector<iclforge::iab::BedChannel> feeds;
    for (const auto id : kSixteenIds) {
        if (id != 0xD) {
            feeds.push_back(make_bed_channel(id));
        }
    }
    feeds.push_back(make_bed_channel(0xD));
    auto frame = make_frame({make_bed(1, feeds), make_bed(2, {make_bed_channel(0x87)})});
    const auto result = iclforge::adm::build_iab(std::span{&frame, 1});
    REQUIRE(result.has_value());
    CHECK(result->lfe_count() == 2);
    CHECK(result->object_slot_count() == 15);
}

namespace {

double channel_energy(std::span<const float> samples) {
    double energy = 0.0;
    for (const auto v : samples) {
        const double sd = static_cast<double>(v);
        energy += sd * sd;
    }
    return energy;
}

// A from-scratch MSB-first bit writer (§5.1), used only to build this test's own byte-level
// fixture - independent of libs/iab's own implementation, the same convention
// libs/iab/tests/test_ac3iab.cpp, examples/read_iab.cpp and examples/encode_iab.cpp already
// establish.
class BitWriter {
   public:
    void push_bits(std::uint64_t value, unsigned width) {
        for (unsigned i = 0; i < width; ++i) {
            push_bit(static_cast<unsigned>((value >> (width - 1 - i)) & 0x1u));
        }
    }

    void push_plex(std::uint64_t value, unsigned initial_width) {
        unsigned width = initial_width;
        // §5.2 guarantees a Plex symbol is at most 0xFFFFFFFE, so the escape
        // chain always ends at or before a 32-bit field - exactly the bound
        // BitReader::read_plex enforces on the way back in, where a longer
        // chain is kBadEscape. Stopping the loop there is what keeps
        // `1 << width` defined: one more doubling reaches 64, and a shift that
        // wide is undefined for std::uint64_t.
        while (width <= 32) {
            const std::uint64_t escape = (std::uint64_t{1} << width) - 1;
            if (value < escape) {
                push_bits(value, width);
                return;
            }
            push_bits(escape, width);
            width *= 2;
        }
        assert(false && "Plex value exceeds the 0xFFFFFFFE maximum section 5.2 allows");
    }

    void align_to_byte() {
        while (bit_count_ % 8 != 0) {
            push_bit(0);
        }
    }

    void push_raw_byte(unsigned char byte) {
        align_to_byte();
        bytes_.push_back(static_cast<std::byte>(byte));
        bit_count_ += 8;
    }

    [[nodiscard]] const std::vector<std::byte>& bytes() const { return bytes_; }

   private:
    void push_bit(unsigned bit) {
        if (bit_count_ % 8 == 0) {
            bytes_.push_back(std::byte{0});
        }
        if (bit) {
            bytes_.back() |= static_cast<std::byte>(1u << (7 - (bit_count_ % 8)));
        }
        ++bit_count_;
    }

    std::vector<std::byte> bytes_;
    std::size_t bit_count_ = 0;
};

void append(std::vector<std::byte>& out, const std::vector<std::byte>& more) {
    out.insert(out.end(), more.begin(), more.end());
}

std::vector<std::byte> wrap_element(std::uint32_t id, const std::vector<std::byte>& payload) {
    BitWriter bw;
    bw.push_plex(id, 8);
    bw.push_plex(payload.size(), 8);
    auto bytes = bw.bytes();
    append(bytes, payload);
    return bytes;
}

constexpr std::uint8_t kFlagshipFrameRateCode = 0x8;  // 120 fps -> 2 pan sub blocks
constexpr std::uint32_t kFlagshipSamplesPerIabFrame = 400;
constexpr unsigned kFlagshipTotalFrames = 20;
// §5.4: valid ObjectPosX/Y domain is the upper half of the 16-bit range - see
// examples/encode_iab.cpp's identical comment for the citation.
constexpr std::uint16_t kPosMin = 0x8000;
constexpr std::uint16_t kPosMax = 0xFFFF;

std::vector<std::byte> build_bed_payload() {
    BitWriter bw;
    bw.push_plex(1, 8);
    bw.push_bits(0, 1);
    bw.push_plex(1, 4);
    bw.push_plex(0x2, 4);  // Center
    bw.push_plex(1, 8);
    bw.push_bits(0, 2);
    bw.push_bits(0, 1);
    bw.push_bits(0x180, 10);
    bw.align_to_byte();
    bw.push_bits(0x01, 8);
    bw.push_plex(0, 8);
    return bw.bytes();
}

std::vector<std::byte> build_object_payload(std::uint16_t pos_x, std::uint16_t pos_y) {
    BitWriter bw;
    bw.push_plex(2, 8);
    bw.push_plex(2, 8);
    bw.push_bits(0, 1);
    bw.push_bits(0, 1);

    bw.push_bits(0, 2);
    bw.push_bits(0b001, 3);
    bw.push_bits(pos_x, 16);
    bw.push_bits(pos_y, 16);
    bw.push_bits(0, 16);
    bw.push_bits(0, 1);
    bw.push_bits(0, 1);
    bw.push_bits(0x1, 2);
    bw.push_bits(0, 4);
    bw.push_bits(0, 2);

    bw.push_bits(0, 1);  // sub block 1: PanInfoExists = 0 (carried forward)

    bw.align_to_byte();
    bw.push_bits(0x01, 8);
    bw.push_plex(0, 8);
    return bw.bytes();
}

std::vector<std::byte> build_pcm_payload(std::uint32_t audio_data_id,
                                         const std::vector<std::int16_t>& samples) {
    BitWriter bw;
    bw.push_plex(audio_data_id, 8);
    for (const auto sample : samples) {
        bw.push_raw_byte(static_cast<unsigned char>(static_cast<std::uint16_t>(sample) & 0xFFu));
        bw.push_raw_byte(
            static_cast<unsigned char>((static_cast<std::uint16_t>(sample) >> 8) & 0xFFu));
    }
    return bw.bytes();
}

std::vector<std::byte> build_iaframe(unsigned index) {
    const bool right_half = index < kFlagshipTotalFrames / 2;
    const std::uint16_t pos_x = right_half ? kPosMax : kPosMin;
    constexpr std::uint16_t kPosYMid = 0xC000;

    std::vector<std::int16_t> bed_samples(kFlagshipSamplesPerIabFrame);
    std::vector<std::int16_t> object_samples(kFlagshipSamplesPerIabFrame);
    for (std::uint32_t i = 0; i < kFlagshipSamplesPerIabFrame; ++i) {
        const double t = static_cast<double>(index * kFlagshipSamplesPerIabFrame + i) / 48000.0;
        bed_samples[i] =
            static_cast<std::int16_t>(0.3 * 32767.0 * std::sin(2.0 * std::numbers::pi * 300.0 * t));
        object_samples[i] =
            static_cast<std::int16_t>(0.3 * 32767.0 * std::sin(2.0 * std::numbers::pi * 800.0 * t));
    }

    BitWriter header;
    header.push_bits(1, 8);
    header.push_bits(0, 2);
    header.push_bits(0, 2);
    header.push_bits(kFlagshipFrameRateCode, 4);
    header.push_plex(0, 8);
    header.align_to_byte();
    header.push_plex(4, 8);

    std::vector<std::byte> iaframe_payload = header.bytes();
    append(iaframe_payload, wrap_element(0x10, build_bed_payload()));
    append(iaframe_payload, wrap_element(0x40, build_object_payload(pos_x, kPosYMid)));
    append(iaframe_payload, wrap_element(0x400, build_pcm_payload(1, bed_samples)));
    append(iaframe_payload, wrap_element(0x400, build_pcm_payload(2, object_samples)));

    std::vector<std::byte> segment;
    segment.push_back(std::byte{0x01});
    for (int shift : {24, 16, 8, 0}) {
        segment.push_back(static_cast<std::byte>((0u >> shift) & 0xFFu));
    }
    segment.push_back(std::byte{0x02});
    const auto element = wrap_element(0x08, iaframe_payload);
    const auto frame_length = static_cast<std::uint32_t>(element.size());
    for (int shift : {24, 16, 8, 0}) {
        segment.push_back(static_cast<std::byte>((frame_length >> shift) & 0xFFu));
    }
    append(segment, element);
    return segment;
}

}  // namespace

TEST_CASE(
    "a real IAB fixture's bed and moving object survive the ADM bridge into a real "
    "AtmosEncoder bitstream",
    "[adm][bridge][iab][atmos]") {
    std::vector<std::byte> file;
    for (unsigned i = 0; i < kFlagshipTotalFrames; ++i) {
        append(file, build_iaframe(i));
    }
    std::string view(reinterpret_cast<const char*>(file.data()), file.size());
    std::istringstream in(std::move(view), std::ios::binary);

    const auto frames = iclforge::iab::parse_iabitstream(in);
    REQUIRE(frames.has_value());
    REQUIRE(frames->size() == kFlagshipTotalFrames);

    const auto result = iclforge::adm::build_iab(*frames);
    REQUIRE(result.has_value());
    REQUIRE(result->channel_count() == 2);
    CHECK(result->is_bed[0]);
    CHECK_FALSE(result->is_bed[1]);
    CHECK(result->sample_rate == 48000);

    iclforge::ac3::oba::AtmosEncoder encoder{{.bitrate_kbps = 448},
                                   static_cast<int>(result->channel_count())};
    iclforge::ac3::Eac3Decoder decoder;
    std::vector<std::span<const float>> views(result->channel_count());

    constexpr int kFrame = iclforge::ac3::kSamplesPerFrame;
    const auto total_samples = result->pcm.front().size();
    const auto total_ac3_frames = total_samples / static_cast<std::size_t>(kFrame);
    REQUIRE(total_ac3_frames >= 3);  // real content, more than one AC-3 frame - CONTRIBUTING's rule

    // AC-3 3/2 coded order (Table 5.8): L, C, R, Ls, Rs.
    constexpr int kLCh = 0;
    constexpr int kCCh = 1;
    constexpr int kRCh = 2;
    constexpr int kSLCh = 3;
    constexpr int kSRCh = 4;

    for (std::size_t f = 0; f < total_ac3_frames; ++f) {
        const auto start = f * static_cast<std::size_t>(kFrame);
        for (std::size_t ch = 0; ch < result->channel_count(); ++ch) {
            views[ch] = std::span<const float>(result->pcm[ch])
                            .subspan(start, static_cast<std::size_t>(kFrame));
        }
        const double t = static_cast<double>(start + static_cast<std::size_t>(kFrame)) / 48000.0;
        const auto placement = iclforge::objects::oba::evaluate_placements(result->paths, t);
        const auto unit = encoder.encode_frame(views, placement);
        REQUIRE(unit.has_value());

        const auto decoded = decoder.decode_access_unit(unit->bytes);
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->has_value());

        const double energy_l = channel_energy((*decoded)->channels[kLCh]);
        const double energy_c = channel_energy((*decoded)->channels[kCCh]);
        const double energy_r = channel_energy((*decoded)->channels[kRCh]);
        const double energy_sl = channel_energy((*decoded)->channels[kSLCh]);
        const double energy_sr = channel_energy((*decoded)->channels[kSRCh]);
        CAPTURE(f, energy_l, energy_c, energy_r, energy_sl, energy_sr);

        // The bed (Center) is static throughout: C should always carry real energy.
        CHECK(energy_c > 1.0);

        // The object pans from hard right (x=1.0) to hard left (x=0.0) at the fixture's own
        // midpoint - checked on the settled half of each side, mirroring
        // test_adm_bridge.cpp's own "last frame of a hold, not mid-transition" convention.
        const bool object_on_right =
            static_cast<double>(f) < static_cast<double>(total_ac3_frames) / 2.0 - 1.0;
        const bool object_on_left =
            static_cast<double>(f) > static_cast<double>(total_ac3_frames) / 2.0 + 1.0;
        if (object_on_right) {
            CHECK(energy_r + energy_sr > energy_l + energy_sl);
        } else if (object_on_left) {
            CHECK(energy_l + energy_sl > energy_r + energy_sr);
        }
    }
}
