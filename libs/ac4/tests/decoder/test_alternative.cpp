// An alternative presentation's targets, and what the one that applies does to the presentation's
// substreams (ETSI TS 103 190-2 V1.3.1 clauses 6.3.3.1.6 to 6.3.3.1.15 and 6.3.9.4): the choice of
// the target, the alternative sets, and the decoder on the streams of objects.hpp with both.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "iclforge/ac4/decoder/decoder.hpp"
#include "oba/alternative.hpp"
#include "objects.hpp"

namespace {

namespace detail = iclforge::ac4::detail;
using ac4_decoder_test::AlternativeCase;
using ac4_decoder_test::build_objects;
using ac4_decoder_test::BuiltObjectStream;
using ac4_decoder_test::ObjectCase;
using iclforge::ac4::DownmixTarget;
using iclforge::ac4::ObjectProperties;
using iclforge::ac4::TargetDevice;

constexpr double kSilent = -std::numeric_limits<double>::infinity();
constexpr std::size_t kFrame = 2048;
constexpr int kStereo = 0b1000;
constexpr int kFlat = 0b0100;
constexpr int kHeight = 0b0010;
constexpr int kPortable = 0b0001;

[[nodiscard]] detail::PresentationTarget target(int level, int devices) {
    detail::PresentationTarget out;
    out.target_level = level;
    out.target_device_category = devices;
    return out;
}

// The frames of `stream` decoded, a decoder's settings changed by `change`.
template <typename Change>
[[nodiscard]] std::vector<iclforge::ac4::DecodedFrame> decode(const BuiltObjectStream& stream,
                                                              Change change) {
    iclforge::ac4::DecoderConfig config;
    change(config);
    iclforge::ac4::Decoder decoder(config);
    std::vector<iclforge::ac4::DecodedFrame> out;
    for (const auto& bytes : stream.frames) {
        const auto frame = decoder.decode(bytes);
        INFO(decoder.refusal_reason());
        REQUIRE(frame.has_value());
        REQUIRE(frame->has_value());
        out.push_back(**frame);
    }
    return out;
}

[[nodiscard]] auto on(TargetDevice device) {
    return [device](iclforge::ac4::DecoderConfig& c) { c.output.target_device = device; };
}

// The updates of each object over the stream, in order.
[[nodiscard]] std::vector<std::vector<ObjectProperties>> updates_of(
    const std::vector<iclforge::ac4::DecodedFrame>& frames) {
    std::vector<std::vector<ObjectProperties>> out(frames.front().objects.size());
    for (const iclforge::ac4::DecodedFrame& frame : frames) {
        REQUIRE(frame.objects.size() == out.size());
        for (std::size_t o = 0; o < out.size(); ++o) {
            for (const iclforge::ac4::ObjectUpdate& update : frame.objects[o].updates) {
                out[o].push_back(update.properties);
            }
        }
    }
    return out;
}

[[nodiscard]] float peak(const std::vector<float>& samples) {
    float out = 0.0F;
    for (const float s : samples) {
        out = std::max(out, std::abs(s));
    }
    return out;
}

// Two sets of an oamd_dyndata_single() of `objects` objects. The first has a gain and a position of
// its own for each object, sent in even frames and kept in odd ones; the second one gain for all.
[[nodiscard]] detail::AltFields two_sets(int frame, int objects) {
    detail::AltFields out;
    detail::AltDataSetFields each;
    each.keep = frame % 2 != 0;
    for (int o = 0; o < objects; ++o) {
        detail::AltDataSetFields::Point point;
        if (o != 1) {
            point.gain = o == 2 ? 63 : 20 + o;
        }
        point.position = {{62 - o, 10 + o, o % 2, 3 + o}};
        each.points.push_back(point);
    }
    detail::AltDataSetFields all;
    all.common = true;
    all.points.push_back({.gain = 8, .position = std::nullopt});
    out.sets = {each, all};
    return out;
}

}  // namespace

TEST_CASE("the device an output plays on follows its layout", "[ac4][decoder][alternative]") {
    using detail::device_of_layout;
    CHECK(device_of_layout(DownmixTarget::kLoRo, 12) == TargetDevice::k1D);
    CHECK(device_of_layout(DownmixTarget::kStereo, std::nullopt) == TargetDevice::k1D);
    CHECK(device_of_layout(DownmixTarget::kMono, 4) == std::nullopt);
    CHECK(device_of_layout(DownmixTarget::k5X, 12) == TargetDevice::k2D);
    CHECK(device_of_layout(DownmixTarget::k7X0, 12) == TargetDevice::k2D);
    CHECK(device_of_layout(DownmixTarget::k5X2, 12) == TargetDevice::k3D);
    CHECK(device_of_layout(DownmixTarget::k7X4, std::nullopt) == TargetDevice::k3D);
    CHECK(device_of_layout(DownmixTarget::kAsCoded, std::nullopt) == TargetDevice::k3D);
    // Table 56's channel modes, as coded.
    const std::array<std::optional<TargetDevice>, 16> coded{
        std::nullopt,      TargetDevice::k1D, std::nullopt,      TargetDevice::k2D,
        TargetDevice::k2D, TargetDevice::k2D, TargetDevice::k2D, TargetDevice::k2D,
        TargetDevice::k2D, TargetDevice::k3D, TargetDevice::k3D, TargetDevice::k3D,
        TargetDevice::k3D, TargetDevice::k3D, TargetDevice::k3D, std::nullopt};
    for (std::size_t mode = 0; mode < coded.size(); ++mode) {
        CAPTURE(mode);
        CHECK(device_of_layout(DownmixTarget::kAsCoded, static_cast<int>(mode)) == coded[mode]);
    }
}

TEST_CASE("the first target of the device's category that the decoder's level takes applies",
          "[ac4][decoder][alternative]") {
    using detail::target_for;
    const std::vector<detail::PresentationTarget> targets{
        target(5, kHeight), target(3, kStereo | kHeight), target(3, kHeight), target(1, kFlat)};
    CHECK(target_for(targets, TargetDevice::k3D, 7) == &targets[0]);
    CHECK(target_for(targets, TargetDevice::k3D, 3) == &targets[1]);
    CHECK(target_for(targets, TargetDevice::k1D, 7) == &targets[1]);
    CHECK(target_for(targets, TargetDevice::k2D, 3) == &targets[3]);
    CHECK(target_for(targets, TargetDevice::kPortable, 7) == nullptr);
    CHECK(target_for(targets, std::nullopt, 7) == nullptr);
    CHECK(target_for(targets, TargetDevice::k3D, 0) == nullptr);
    CHECK(target_for({}, TargetDevice::k3D, 7) == nullptr);

    // Table 17's fallbacks: 1D takes 2D then 3D, 2D takes 3D then 1D, 3D takes 2D then 1D, and
    // portable takes none.
    const std::vector<detail::PresentationTarget> no_stereo{target(0, kHeight), target(0, kFlat)};
    CHECK(target_for(no_stereo, TargetDevice::k1D, 7) == &no_stereo[1]);
    const std::vector<detail::PresentationTarget> no_flat{target(0, kStereo), target(0, kHeight)};
    CHECK(target_for(no_flat, TargetDevice::k2D, 7) == &no_flat[1]);
    const std::vector<detail::PresentationTarget> no_height{target(0, kStereo), target(0, kFlat)};
    CHECK(target_for(no_height, TargetDevice::k3D, 7) == &no_height[1]);
    CHECK(target_for(no_height, TargetDevice::kPortable, 7) == nullptr);
    const std::vector<detail::PresentationTarget> portable{target(0, kPortable)};
    CHECK(target_for(portable, TargetDevice::k1D, 7) == nullptr);
    CHECK(target_for(portable, TargetDevice::kPortable, 7) == &portable[0]);
}

TEST_CASE("an alternative set replaces an object's gain and position where it has them",
          "[ac4][decoder][alternative]") {
    ObjectProperties own;
    own.gain_db = -3.0;
    own.position = {0.25, 0.5, 0.75};
    own.width = {0.5, 0.5, 0.5};

    detail::AltDataSet set;
    detail::AltDataPoint both;
    both.alt_obj_gain = 0;
    both.b_alt_position = true;
    both.alt_pos3d_x = 31;
    both.alt_pos3d_y = 62;
    both.alt_pos3d_z_sign = 0;
    both.alt_pos3d_z = 6;
    detail::AltDataPoint silent;
    silent.alt_obj_gain = 63;
    set.points = {both, silent, detail::AltDataPoint{}};
    detail::ExtPrecPos ext;
    ext.ext_prec_pos3d_x = 0b01;  // 2
    ext.ext_prec_pos3d_y = 0b00;  // 1, past the wall
    ext.ext_prec_pos3d_z = 0b10;  // -1
    set.ext_prec_alt_pos = {ext, std::nullopt, std::nullopt};

    detail::AlternativeSets sets;
    // A set kept before one has come has nothing to give.
    detail::AltDataSet keep;
    keep.b_keep = true;
    sets.update(std::array{keep});
    CHECK(sets.apply(1, 0, true, own).gain_db == -3.0);

    sets.update(std::array{set});
    for (int frame = 0; frame < 2; ++frame) {
        CAPTURE(frame);
        const ObjectProperties p = sets.apply(1, 0, true, own);
        CHECK(p.gain_db == 14.0);
        CHECK(p.position[0] == Catch::Approx(31.4 / 62.0));
        CHECK(p.position[1] == 1.0);
        CHECK(p.position[2] == Catch::Approx(-5.8 / 15.0));
        CHECK(p.width == own.width);
        CHECK(sets.apply(1, 0, false, own).position == own.position);  // a bed or LFE object
        CHECK(sets.apply(1, 1, true, own).gain_db == kSilent);
        CHECK(sets.apply(1, 1, true, own).position == own.position);
        CHECK(sets.apply(1, 2, true, own).gain_db == -3.0);
        CHECK(sets.apply(0, 0, true, own).gain_db == -3.0);  // alt_data_set_index 0
        CHECK(sets.apply(2, 0, true, own).gain_db == -3.0);  // a set the frame does not have
        CHECK(sets.apply(1, 7, true, own).gain_db == -3.0);
        ObjectProperties inactive = own;
        inactive.active = false;
        CHECK(sets.apply(1, 0, true, inactive).gain_db == -3.0);
        sets.update(std::array{keep});
    }

    // One point is every object's.
    set.b_common_data = true;
    set.points.resize(1);
    sets.update(std::array{set});
    CHECK(sets.apply(1, 5, true, own).gain_db == 14.0);
    CHECK(sets.apply(1, 5, true, own).position[0] == 0.5);
}

TEST_CASE("an alternative presentation's target gives A-JOC objects their gains and positions",
          "[ac4][decoder][alternative]") {
    ObjectCase c;
    c.name = "alternative-ajoc";
    c.lfe = true;
    c.blocks = 2;
    AlternativeCase alternative;
    alternative.targets = {{.level = 5, .devices = kHeight, .sets = {2}},
                           {.level = 3, .devices = kHeight, .sets = {1}},
                           {.level = 0, .devices = kFlat, .sets = {std::nullopt}}};
    // The downmix's portion has 3 objects with its LFE, the upmix's 5: sets of 5 points serve both.
    alternative.fields = [](int frame, int) { return two_sets(frame, 5); };
    c.alternative = alternative;
    const BuiltObjectStream stream = build_objects(c, 8);

    ObjectCase plain = c;
    plain.alternative.reset();
    const BuiltObjectStream plain_stream = build_objects(plain, 8);

    for (const auto mode :
         {iclforge::ac4::DecodingMode::kFull, iclforge::ac4::DecodingMode::kCore}) {
        const bool full = mode == iclforge::ac4::DecodingMode::kFull;
        CAPTURE(full);
        const auto with = [&](int level, std::optional<TargetDevice> device) {
            return [=](iclforge::ac4::DecoderConfig& config) {
                config.decoding = mode;
                config.level = level;
                config.output.target_device = device;
            };
        };
        const auto own_frames = decode(plain_stream, with(3, std::nullopt));
        const auto own = updates_of(own_frames);
        REQUIRE(own.size() == (full ? 5U : 3U));
        // No device named: objects alone play on speakers with height, whose first target is of a
        // level above the decoder's.
        const auto each = updates_of(decode(stream, with(3, std::nullopt)));
        const auto all = updates_of(decode(stream, with(7, std::nullopt)));
        const auto none_frames = decode(stream, with(7, TargetDevice::k2D));
        const auto none = updates_of(none_frames);
        const auto portable = updates_of(decode(stream, with(7, TargetDevice::kPortable)));
        for (std::size_t o = 0; o < own.size(); ++o) {
            CAPTURE(o);
            const int k = static_cast<int>(o);
            REQUIRE(own[o].size() >= 14);
            REQUIRE(each[o].size() == own[o].size());
            for (std::size_t u = 0; u < own[o].size(); ++u) {
                CAPTURE(u);
                CHECK(each[o][u].gain_db == (o == 1   ? own[o][u].gain_db
                                             : o == 2 ? kSilent
                                                      : 14.0 - (20 + k)));
                const std::array<double, 3> moved{(62 - k) / 62.0, (10 + k) / 62.0,
                                                  (o % 2 != 0 ? 1.0 : -1.0) * (3 + k) / 15.0};
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    const double expected = o == 0 ? own[o][u].position[axis] : moved[axis];
                    CHECK(each[o][u].position[axis] == Catch::Approx(expected).margin(1e-12));
                }
                CHECK(all[o][u].gain_db == 6.0);
                CHECK(all[o][u].position == own[o][u].position);
                CHECK_FALSE(none[o][u].active);
                CHECK(none[o][u].gain_db == kSilent);
                CHECK(portable[o][u].gain_db == own[o][u].gain_db);
                CHECK(portable[o][u].position == own[o][u].position);
            }
            // The essences are the same whatever the target.
            CHECK(none_frames[5].objects[o].samples == own_frames[5].objects[o].samples);
        }
    }
}

TEST_CASE("each direct-coded substream takes the set its target gives it",
          "[ac4][decoder][alternative]") {
    ObjectCase c;
    c.name = "alternative-dynamic";
    c.kind = ObjectCase::Kind::kDynamic;
    AlternativeCase alternative;
    alternative.targets = {{.devices = kHeight, .sets = {2, 1}},
                           {.devices = kFlat, .sets = {std::nullopt, 0}}};
    alternative.fields = [](int frame, int substream) {
        return two_sets(frame, substream == 0 ? 4 : 1);
    };
    c.alternative = alternative;
    const BuiltObjectStream stream = build_objects(c, 8);
    const auto high = updates_of(decode(stream, on(TargetDevice::k3D)));
    const auto flat = updates_of(decode(stream, on(TargetDevice::k2D)));
    REQUIRE(high.size() == 5);
    for (std::size_t o = 0; o < high.size(); ++o) {
        CAPTURE(o);
        REQUIRE(high[o].size() >= 7);
        for (std::size_t u = 0; u < high[o].size(); ++u) {
            CAPTURE(u);
            CHECK(high[o][u].gain_db == (o < 4 ? 6.0 : -6.0));
            CHECK(flat[o][u].active == (o == 4));
        }
    }
    CHECK(high[4].back().position[0] == 1.0);
    CHECK(flat[4].back().position != high[4].back().position);
}

TEST_CASE("a static downmix's core objects are silent where the target leaves them out",
          "[ac4][decoder][alternative]") {
    ObjectCase c;
    c.name = "alternative-static";
    c.kind = ObjectCase::Kind::kAjocStatic;
    c.dmx = 5;
    AlternativeCase alternative;
    alternative.targets = {{.devices = kHeight, .sets = {std::nullopt}},
                           {.devices = kFlat, .sets = {1}}};
    alternative.fields = [](int frame, int) { return two_sets(frame, 4); };
    c.alternative = alternative;
    const BuiltObjectStream stream = build_objects(c, 4);
    for (const bool active : {false, true}) {
        const auto frames = decode(stream, [active](iclforge::ac4::DecoderConfig& config) {
            config.decoding = iclforge::ac4::DecodingMode::kCore;
            config.output.target_device = active ? TargetDevice::k2D : TargetDevice::k3D;
        });
        REQUIRE_FALSE(frames.back().objects.empty());
        for (const iclforge::ac4::DecodedObject& object : frames.back().objects) {
            CHECK(object.properties.active == active);
            CHECK(object.properties.gain_db == (active ? 0.0 : kSilent));
        }
    }
}

TEST_CASE("an intermediate spatial format takes one alternative gain for all its objects",
          "[ac4][decoder][alternative]") {
    ObjectCase c;
    c.name = "alternative-isf";
    c.kind = ObjectCase::Kind::kIsf;
    AlternativeCase alternative;
    alternative.targets = {{.devices = kStereo, .sets = {0, 0}},
                           {.devices = kHeight, .sets = {1, 1}},
                           {.devices = kFlat, .sets = {std::nullopt, std::nullopt}}};
    alternative.fields = [](int, int) {
        detail::AltDataSetFields set;
        set.points.push_back({.gain = 34, .position = std::nullopt});
        detail::AltFields out;
        out.sets = {set};
        return out;
    };
    c.alternative = alternative;
    const BuiltObjectStream stream = build_objects(c, 8);
    const auto own = decode(stream, on(TargetDevice::k1D));
    const auto quiet = decode(stream, on(TargetDevice::k3D));
    const auto silent = decode(stream, on(TargetDevice::k2D));
    REQUIRE_FALSE(own.back().channels.empty());
    for (std::size_t ch = 0; ch < own.back().channels.size(); ++ch) {
        CAPTURE(ch);
        const float level = peak(own.back().channels[ch]);
        CHECK(peak(quiet.back().channels[ch]) == Catch::Approx(level * 0.1F).margin(1e-6));
        CHECK(peak(silent.back().channels[ch]) == 0.0F);
    }
    CHECK(peak(own.back().channels.front()) > 0.01F);
}

TEST_CASE("a channel-coded substream that the target leaves out is silent",
          "[ac4][decoder][alternative]") {
    ObjectCase c;
    c.name = "alternative-channels";
    c.channels = true;
    AlternativeCase alternative;
    alternative.targets = {{.devices = kFlat, .sets = {0, std::nullopt}},
                           {.devices = kHeight, .sets = {std::nullopt, 0}}};
    alternative.fields = [](int frame, int) { return two_sets(frame, 4); };
    c.alternative = alternative;
    // With the objects the presentation's dialogue, and with both groups its main audio, where the
    // bed has no other substream mixed into it.
    for (const bool both_main : {false, true}) {
        CAPTURE(both_main);
        c.both_main = both_main;
        const BuiltObjectStream stream = build_objects(c, 6);
        // The channels as coded are 5.1, which takes the 2D target without a device named.
        const auto bed = decode(stream, [](iclforge::ac4::DecoderConfig&) {});
        const auto objects = decode(stream, on(TargetDevice::k3D));
        REQUIRE(bed.back().channels.size() == 6);
        REQUIRE(bed.back().channels.front().size() == kFrame);
        CHECK(peak(bed.back().channels.front()) > 0.01F);
        CHECK_FALSE(bed.back().objects.front().properties.active);
        for (const std::vector<float>& channel : objects.back().channels) {
            CHECK(peak(channel) == 0.0F);
        }
        CHECK(objects.back().objects.front().properties.active);
    }
}
