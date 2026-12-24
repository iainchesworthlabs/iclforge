#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <initializer_list>
#include <cstdint>
#include <vector>

#include "iclforge/audio/speakers.hpp"
#include "iclforge/ac3/core/eac3_tables.hpp"
#include "iclforge/ac3/encoder/plan.hpp"

// iclforge::audio's speaker mask: WAVEFORMATEXTENSIBLE's positions against the
// renderer's locations (libs/audio/src/speakers.cpp).
//
// Nothing here touches a device. The one judgement worth testing at all is the
// pair of names that depends on the company it keeps: SPEAKER_BACK_LEFT and
// SPEAKER_BACK_RIGHT are a 5.1 ring's surrounds on their own and a 7.1 room's
// rear surrounds beside SPEAKER_SIDE_*, which is how ITU-R BS.2051 lays 7.1
// out - read the wrong way round, a 7.1 device would be handed its side
// channels to its rear speakers.

namespace {

using iclforge::ac3::eac3::chanmap::Location;

std::vector<Location> locations(std::uint32_t mask) {
    return iclforge::audio::locations_of(mask);
}

}  // namespace

TEST_CASE("speakers: a mask's positions are the renderer's locations, in interleave order",
          "[audio-backend][speakers]") {
    using namespace iclforge::audio;

    CHECK(speaker_count(0) == 0);
    CHECK(speaker_count(kSpeakersStereo) == 2);
    CHECK(speaker_count(kSpeakers5_1) == 6);
    CHECK(speaker_count(kSpeakers7_1) == 8);
    CHECK(speaker_count(kSpeakers7_1_4) == 12);

    // WAVE's own order: FL FR FC LFE BL BR.
    CHECK(locations(kSpeakersStereo) == std::vector{Location::kLeft, Location::kRight});
    CHECK(locations(kSpeakers5_1) == std::vector{Location::kLeft, Location::kRight, Location::kCentre,
                                                 Location::kLfe, Location::kLeftSurround,
                                                 Location::kRightSurround});
    // With the sides present the backs are the rears, and the surrounds move
    // to the sides: FL FR FC LFE BL BR SL SR.
    CHECK(locations(kSpeakers7_1) ==
          std::vector{Location::kLeft, Location::kRight, Location::kCentre, Location::kLfe,
                      Location::kLrs, Location::kRrs, Location::kLeftSurround,
                      Location::kRightSurround});
    CHECK(locations(kSpeakers7_1_4) ==
          std::vector{Location::kLeft, Location::kRight, Location::kCentre, Location::kLfe,
                      Location::kLrs, Location::kRrs, Location::kLeftSurround,
                      Location::kRightSurround, Location::kVhl, Location::kVhr, Location::kLts,
                      Location::kRts});
    CHECK(locations(kSpeakers5_1_4) ==
          std::vector{Location::kLeft, Location::kRight, Location::kCentre, Location::kLfe,
                      Location::kLeftSurround, Location::kRightSurround, Location::kVhl,
                      Location::kVhr, Location::kLts, Location::kRts});
    CHECK(locations(0).empty());
}

TEST_CASE("speakers: one bit at a time, and the bits with no location", "[audio-backend][speakers]") {
    using namespace iclforge::audio;

    CHECK(location_of(kSpeakerFrontLeft) == Location::kLeft);
    CHECK(location_of(kSpeakerFrontCentre) == Location::kCentre);
    CHECK(location_of(kSpeakerLowFrequency) == Location::kLfe);
    CHECK(location_of(kSpeakerBackCentre) == Location::kCs);
    CHECK(location_of(kSpeakerTopCentre) == Location::kTs);
    CHECK(location_of(kSpeakerFrontRightOfCentre) == Location::kRc);
    // A 5.1 ring's surrounds on their own.
    CHECK(location_of(kSpeakerBackLeft) == Location::kLeftSurround);

    // Table E2.5 has no position above and behind, and SPEAKER_ALL names every
    // speaker without naming one.
    CHECK_FALSE(location_of(kSpeakerTopBackCentre).has_value());
    CHECK_FALSE(location_of(0).has_value());
    CHECK_FALSE(location_of(kSpeakersStereo).has_value());
    CHECK_FALSE(location_of(0x80000000).has_value());

    // The positions WAVEFORMATEXTENSIBLE cannot name.
    CHECK(speaker_of(Location::kLw) == 0);
    CHECK(speaker_of(Location::kRw) == 0);
    CHECK(speaker_of(Location::kLsd) == 0);
    CHECK(speaker_of(Location::kRsd) == 0);
    CHECK(speaker_of(Location::kLfe2) == 0);
    CHECK(speaker_of(Location::kLeft) == kSpeakerFrontLeft);
    CHECK(speaker_of(Location::kLrs) == kSpeakerBackLeft);
}

TEST_CASE("speakers: a layout's locations make the mask that reads them back",
          "[audio-backend][speakers]") {
    using namespace iclforge::audio;

    const std::vector<Location> five_one{Location::kLeft,          Location::kRight,
                                         Location::kCentre,        Location::kLfe,
                                         Location::kLeftSurround,  Location::kRightSurround};
    CHECK(speakers_of(five_one) == kSpeakers5_1);
    CHECK(locations_of(speakers_of(five_one)) == five_one);

    // A room with rear surrounds puts the surrounds at the sides, so eight
    // locations still make eight bits rather than colliding on the back pair.
    std::vector<Location> seven_one = five_one;
    seven_one.push_back(Location::kLrs);
    seven_one.push_back(Location::kRrs);
    CHECK(speakers_of(seven_one) == kSpeakers7_1);
    CHECK(speaker_count(speakers_of(seven_one)) == 8);

    // Locations with no position of their own leave the mask alone.
    CHECK(speakers_of(std::vector{Location::kLw, Location::kRw}) == 0);
    CHECK(speakers_of({}) == 0);
}

TEST_CASE("speakers: the arrangement a width implies, and the widths it does not",
          "[audio-backend][speakers]") {
    using namespace iclforge::audio;

    CHECK(default_speakers(1) == kSpeakersMono);
    CHECK(default_speakers(2) == kSpeakersStereo);
    CHECK(default_speakers(4) == kSpeakersQuad);
    CHECK(default_speakers(6) == kSpeakers5_1);
    CHECK(default_speakers(8) == kSpeakers7_1);
    CHECK(default_speakers(12) == kSpeakers7_1_4);
    for (const std::uint16_t width : std::array<std::uint16_t, 9>{0, 3, 5, 7, 9, 10, 11, 14, 16}) {
        // Ten channels is 5.1.4 or 7.1.2 and fourteen 7.1.6 or 9.1.4; a device
        // that does not say cannot be guessed at.
        CHECK(default_speakers(width) == 0);
    }
    CHECK(speaker_count(default_speakers(6)) == 6);
    CHECK(speaker_count(default_speakers(8)) == 8);
    CHECK(speaker_count(default_speakers(12)) == 12);
}

TEST_CASE("speakers: a mask reads back as the names a report shows", "[audio-backend][speakers]") {
    using namespace iclforge::audio;

    CHECK(describe_speakers(kSpeakersStereo) == "L R");
    CHECK(describe_speakers(kSpeakers5_1) == "L R C LFE Ls Rs");
    CHECK(describe_speakers(kSpeakers7_1) == "L R C LFE Lrs Rrs Ls Rs");
    CHECK(describe_speakers(kSpeakers7_1_4) == "L R C LFE Lrs Rrs Ls Rs Vhl Vhr Lts Rts");
    CHECK(describe_speakers(0).empty());
    // A position with no location is counted rather than dropped silently.
    CHECK(describe_speakers(kSpeakerTopBackCentre) == "+1");
    CHECK(describe_speakers(kSpeakersStereo | kSpeakerTopBackCentre) == "L R +1");
}

TEST_CASE("speakers: one bit's own output name, unlike a rendered location",
          "[audio-backend][speakers]") {
    using namespace iclforge::audio;

    CHECK(mask_position_name(kSpeakerFrontLeft) == "FL");
    CHECK(mask_position_name(kSpeakerLowFrequency) == "LFE");
    CHECK(mask_position_name(kSpeakerSideLeft) == "SL");
    CHECK(mask_position_name(kSpeakerSideRight) == "SR");
    // The back pair is always BL/BR here, never resolved to the rear
    // surrounds the way locations_of() reads them beside SPEAKER_SIDE_* - an
    // output's own name does not depend on the mask's other bits.
    CHECK(mask_position_name(kSpeakerBackLeft) == "BL");
    CHECK(mask_position_name(kSpeakerBackRight) == "BR");
    // Named here even though Table E2.5 has no render location for it
    // (location_of() answers nullopt for the same bit).
    CHECK(mask_position_name(kSpeakerTopBackCentre) == "TBC");

    CHECK_FALSE(mask_position_name(0).has_value());
    CHECK_FALSE(mask_position_name(kSpeakersStereo).has_value());
    CHECK_FALSE(mask_position_name(0x80000000).has_value());
}

TEST_CASE("speakers: the routing grid's per-output names, in interleave order",
          "[audio-backend][speakers]") {
    using namespace iclforge::audio;

    // The mockup's own 8-output case (docs/hearth/design/screenshots/
    // speakers-setup.png, "03 Routing"): "1 FL" .. "8 SR".
    CHECK(output_names(kSpeakers7_1, 8) ==
          std::vector<std::string>{"FL", "FR", "FC", "LFE", "BL", "BR", "SL", "SR"});
    CHECK(output_names(kSpeakers5_1, 6) ==
          std::vector<std::string>{"FL", "FR", "FC", "LFE", "BL", "BR"});

    // No mask reported: default_speakers(outputs) is tried instead, the same
    // fallback speaker_routing() uses for its default patch.
    CHECK(output_names(0, 6) == output_names(kSpeakers5_1, 6));
    CHECK(output_names(0, 8) == output_names(kSpeakers7_1, 8));

    // A width with no standard arrangement, and no mask either: nothing to
    // name any output by, so every entry is empty for the caller to show a
    // bare number instead - never fewer than `outputs` entries.
    CHECK(output_names(0, 10) == std::vector<std::string>{"", "", "", "", "", "", "", "", "", ""});

    // Always exactly `outputs` entries even when the mask names a different
    // count: a short mask pads with empty strings, a long one is truncated.
    CHECK(output_names(kSpeakersStereo, 4) == std::vector<std::string>{"FL", "FR", "", ""});
    CHECK(output_names(kSpeakers5_1, 2) == std::vector<std::string>{"FL", "FR"});

    CHECK(output_names(0, 0).empty());
}

// iclforge::ac3::plan reads and writes a WAV's dwChannelMask for the encoder
// (plan::wav_mask_locations / wav_channel_mask), and cannot link this library:
// iclforge::audio is the family's device layer, and the codec library stays
// below it. The two must agree on every mask a file or a device actually
// states - the SPEAKER_BACK_* pair above all - or a file read one way would be
// played another.
TEST_CASE("speakers: the encoder plan's reading of a mask is this library's",
          "[audio-backend][speakers]") {
    using namespace iclforge::audio;
    namespace plan = iclforge::ac3::plan;

    const std::uint32_t masks[] = {
        kSpeakersMono,
        kSpeakersStereo,
        kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerFrontCentre,    // 3/0
        kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerBackCentre,     // 2/1
        kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerFrontCentre | kSpeakerBackCentre,  // 3/1
        kSpeakersQuad,                                                   // 2/2, back pair
        kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerSideLeft | kSpeakerSideRight,  // 2/2, sides
        kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerFrontCentre | kSpeakerLowFrequency,
        kSpeakers5_1,                                                    // back pair
        kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerFrontCentre | kSpeakerLowFrequency |
            kSpeakerSideLeft | kSpeakerSideRight,                        // sides
        kSpeakers7_1,
        kSpeakers5_1_2,
        kSpeakers5_1_4,
        kSpeakers7_1_2,
        kSpeakers7_1_4,
    };
    for (const auto mask : masks) {
        INFO("mask 0x" << std::hex << mask);
        const auto here = locations_of(mask);
        const auto there = plan::wav_mask_locations(mask, speaker_count(mask));
        REQUIRE(there.has_value());
        CHECK(*there == here);
        // And what the plan writes for those locations is what this library
        // writes - for the lists a file can actually carry in that order.
        if (here.size() >= 3) {
            const auto written = plan::wav_channel_mask(here);
            if (written != 0) {
                CHECK(written == speakers_of(here));
            }
        }
    }

    // A mask the plan cannot place, this library leaves a gap for: both say
    // "no location" for SPEAKER_TOP_BACK_CENTRE.
    const std::uint32_t with_tbc = kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerTopBackCentre;
    CHECK(locations_of(with_tbc).size() == 2);
    CHECK_FALSE(plan::wav_mask_locations(with_tbc, 3).has_value());
}

namespace {

using iclforge::audio::SpeakerOrder;
using iclforge::audio::speaker_order;
using BaseLocation = iclforge::audio::Location;

std::vector<std::size_t> indices(std::initializer_list<std::size_t> list) {
    return std::vector<std::size_t>(list);
}

}  // namespace

TEST_CASE("a stream already in the device's order is not moved", "[audio][speakers][speaker-order]") {
    SECTION("stereo") {
        const std::array layout{BaseLocation::kLeft, BaseLocation::kRight};
        const SpeakerOrder order = speaker_order(layout);
        REQUIRE(order.placed());
        CHECK(order.source == indices({0, 1}));
        CHECK(order.mask == 0x3U);
    }
    SECTION("5.1 with its surrounds behind, which is KSAUDIO_SPEAKER_5POINT1") {
        const std::array layout{BaseLocation::kLeft,         BaseLocation::kRight,         BaseLocation::kCentre,
                                BaseLocation::kLfe,          BaseLocation::kLeftSurround,  BaseLocation::kRightSurround};
        const SpeakerOrder order = speaker_order(layout);
        REQUIRE(order.placed());
        CHECK(order.source == indices({0, 1, 2, 3, 4, 5}));
        CHECK(order.mask == 0x3FU);
    }
}

TEST_CASE("TrueHD's 7.1 puts the side surrounds ahead of the rears, the 7.1 mask behind them",
          "[audio][speakers][speaker-order]") {
    // L R C LFE Ls Rs Lrs Rrs, as the decoder lists a 7.1 presentation.
    const std::array layout{BaseLocation::kLeft, BaseLocation::kRight,        BaseLocation::kCentre, BaseLocation::kLfe,
                            BaseLocation::kLeftSurround, BaseLocation::kRightSurround, BaseLocation::kLrs, BaseLocation::kRrs};
    const SpeakerOrder order = speaker_order(layout);
    REQUIRE(order.placed());
    // KSAUDIO_SPEAKER_7POINT1_SURROUND: FL FR FC LFE BL BR SL SR, the rears first.
    CHECK(order.mask == 0x63FU);
    CHECK(order.source == indices({0, 1, 2, 3, 6, 7, 4, 5}));
}

TEST_CASE("heights go to their own bits and every channel is used once", "[audio][speakers][speaker-order]") {
    const std::array layout{BaseLocation::kLeft, BaseLocation::kRight, BaseLocation::kCentre, BaseLocation::kLfe,
                            BaseLocation::kLeftSurround, BaseLocation::kRightSurround, BaseLocation::kVhl, BaseLocation::kVhr};
    const SpeakerOrder order = speaker_order(layout);
    REQUIRE(order.placed());
    CHECK(order.mask == (0x3FU | 0x1000U | 0x4000U));  // 5.1 with the top front pair
    std::vector<bool> seen(layout.size(), false);
    for (const std::size_t index : order.source) {
        REQUIRE(index < layout.size());
        CHECK_FALSE(seen[index]);
        seen[index] = true;
    }
}

TEST_CASE("a stream with a channel no speaker bit names is left in its own order", "[audio][speakers][speaker-order]") {
    SECTION("the second LFE") {
        const std::array layout{BaseLocation::kLeft, BaseLocation::kRight, BaseLocation::kLfe2};
        const SpeakerOrder order = speaker_order(layout);
        CHECK_FALSE(order.placed());
        CHECK(order.mask == 0U);
    }
    SECTION("the same location twice") {
        const std::array layout{BaseLocation::kLeft, BaseLocation::kLeft};
        CHECK_FALSE(speaker_order(layout).placed());
    }
    SECTION("no channels") {
        CHECK_FALSE(speaker_order({}).placed());
    }
    SECTION("rear surrounds with no side surrounds are read back as surrounds") {
        // The mask cannot tell them apart from a 5.1 ring's, so the device would call them Ls Rs.
        const std::array layout{BaseLocation::kLeft, BaseLocation::kRight, BaseLocation::kLrs, BaseLocation::kRrs};
        CHECK_FALSE(speaker_order(layout).placed());
    }
}

TEST_CASE("speakers: a stream is put in the order of the device's own channels",
          "[audio-backend][speakers]") {
    using namespace iclforge::audio;
    // ALSA's analogue 5.1 map: FL FR RL RR FC LFE. The stream is FL FR FC LFE RL RR.
    const std::vector<std::uint32_t> analogue{kSpeakerFrontLeft,   kSpeakerFrontRight,
                                              kSpeakerBackLeft,    kSpeakerBackRight,
                                              kSpeakerFrontCentre, kSpeakerLowFrequency};
    CHECK(device_order(kSpeakers5_1, analogue) == std::vector<std::size_t>{0, 1, 4, 5, 2, 3});

    // The same speakers under the other name, sides for backs.
    const std::vector<std::uint32_t> sides{kSpeakerFrontLeft,   kSpeakerFrontRight,
                                           kSpeakerSideLeft,    kSpeakerSideRight,
                                           kSpeakerFrontCentre, kSpeakerLowFrequency};
    CHECK(device_order(kSpeakers5_1, sides) == std::vector<std::size_t>{0, 1, 4, 5, 2, 3});
    CHECK(device_order(kSpeakersStereo | kSpeakerFrontCentre | kSpeakerLowFrequency |
                           kSpeakerSideLeft | kSpeakerSideRight,
                       analogue) == std::vector<std::size_t>{0, 1, 4, 5, 2, 3});

    // Nothing to do, and nothing that can be done: in order already, another width, a speaker the
    // device lacks, no mask.
    const std::vector<std::uint32_t> stereo{kSpeakerFrontLeft, kSpeakerFrontRight};
    CHECK(device_order(kSpeakersStereo, stereo).empty());
    CHECK(device_order(kSpeakers5_1, stereo).empty());
    CHECK(device_order(kSpeakersStereo, std::vector<std::uint32_t>{kSpeakerFrontLeft, 0}).empty());
    CHECK(device_order(0, analogue).empty());
}

TEST_CASE("speakers: reordering moves whole frames and silences a channel with no source",
          "[audio-backend][speakers]") {
    using namespace iclforge::audio;
    std::vector<float> samples{1, 2, 3, 4, 5, 6};
    std::vector<float> frame(3);
    reorder(samples, std::vector<std::size_t>{2, 0, kNoStreamChannel}, frame);
    CHECK(samples == std::vector<float>{3, 1, 0, 6, 4, 0});
    reorder(samples, {}, frame);
    CHECK(samples == std::vector<float>{3, 1, 0, 6, 4, 0});
}
