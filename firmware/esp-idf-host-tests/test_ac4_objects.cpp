// The BurstPlayer places an AC-4 presentation's objects, on the host: what the sink is given is
// held to the frames that the decoder gives, each object panned by the layout renderer and moved
// sample by sample here.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "ac4_bridge.hpp"
#include "ac4_harness.hpp"
#include "ac4_objects.hpp"
#include "harness.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/ac4_sync_frame.hpp"
#include "iclforge/objects/oamd.hpp"
#include "iclforge/render/render.hpp"

namespace {

using iclforge::ac3::render::ObjectsPolicy;
using iclforge::render::LayoutRenderer;
using iclforge::render::OutputLayout;

using Chunks = std::vector<std::vector<std::uint8_t>>;
using Slots = std::vector<std::vector<float>>;
using Gains = std::array<double, LayoutRenderer::kMaxSlots>;

// The gains of one object, from the renderer's own setters.
[[nodiscard]] Gains gains_of(LayoutRenderer& renderer, const iclforge::ac4::DecodedObject& object,
                             const iclforge::ac4::ObjectProperties& p) {
    Gains out{};
    if (object.lfe || object.kind == iclforge::ac4::ObjectKind::kBed) {
        iclforge::base::Layout bed;
        bed.items[0] =
            *iclforge::ac4bridge::location(object.speaker.value_or(iclforge::ac4::Speaker::kLfe));
        bed.count = 1;
        renderer.set_bed(bed);
        for (std::size_t s = 0; s < renderer.layout().slots(); ++s) {
            out[s] = p.active ? static_cast<double>(renderer.bed_gain(0, s)) *
                                    std::pow(10.0, p.gain_db / 20.0)
                              : 0.0;
        }
        return out;
    }
    iclforge::objects::oba::DisplayObject wanted;
    wanted.position = {.x = p.position[0], .y = p.position[1], .z = p.position[2]};
    wanted.gain_db = p.gain_db;
    wanted.active = p.active;
    renderer.set_objects(std::span(&wanted, 1));
    for (std::size_t s = 0; s < renderer.layout().slots(); ++s) {
        out[s] = static_cast<double>(renderer.object_gain(0, s));
    }
    return out;
}

// What the slots of `layout` are to have of the stream: its channels, and with `objects` its
// objects beside them.
[[nodiscard]] Slots expected(const Chunks& chunks, const std::string& layout_name, bool objects) {
    const OutputLayout layout = *OutputLayout::parse(layout_name);
    LayoutRenderer renderer{layout};
    iclforge::ac4::Decoder decoder;
    struct Track {
        Gains now{};
        Gains from{};
        Gains to{};
        int ramp = 0;
        int done = 0;
    };
    std::vector<Track> tracks;
    Slots out(layout.slots());
    for (const std::vector<std::uint8_t>& chunk : chunks) {
        const auto decoded =
            decoder.decode(iclforge::ac4_raw_frame(std::as_bytes(std::span(chunk))));
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->has_value());
        const iclforge::ac4::DecodedFrame& frame = **decoded;
        const std::size_t start = out[0].size();
        for (std::vector<float>& slot : out) {
            slot.resize(start + frame.samples);
        }
        if (!frame.channels.empty()) {
            renderer.set_bed(iclforge::ac4bridge::bed(frame.speakers));
        }
        for (std::size_t c = 0; c < frame.channels.size(); ++c) {
            for (std::size_t s = 0; s < out.size(); ++s) {
                for (std::size_t k = 0; k < frame.samples; ++k) {
                    out[s][start + k] += renderer.bed_gain(c, s) * frame.channels[c][k];
                }
            }
        }
        if (!objects) {
            continue;
        }
        if (tracks.empty()) {
            for (const iclforge::ac4::DecodedObject& object : frame.objects) {
                tracks.push_back({.now = gains_of(renderer, object, object.properties)});
            }
        }
        for (std::size_t o = 0; o < frame.objects.size(); ++o) {
            const iclforge::ac4::DecodedObject& object = frame.objects[o];
            Track& t = tracks[o];
            std::size_t u = 0;
            for (std::size_t k = 0; k < frame.samples; ++k) {
                for (; u < object.updates.size() && object.updates[u].sample == k; ++u) {
                    t.from = t.now;
                    t.to = gains_of(renderer, object, object.updates[u].properties);
                    t.ramp = object.updates[u].ramp_samples;
                    t.done = 0;
                    if (t.ramp == 0) {
                        t.now = t.to;
                    }
                }
                if (t.done < t.ramp) {
                    ++t.done;
                    for (std::size_t s = 0; s < out.size(); ++s) {
                        t.now[s] = t.from[s] + (t.to[s] - t.from[s]) * t.done / t.ramp;
                    }
                }
                for (std::size_t s = 0; s < out.size(); ++s) {
                    out[s][start + k] +=
                        static_cast<float>(t.now[s] * static_cast<double>(object.samples[k]));
                }
            }
        }
    }
    return out;
}

[[nodiscard]] double largest(const Slots& slots) {
    double most = 0.0;
    for (const std::vector<float>& slot : slots) {
        for (const float x : slot) {
            most = std::max(most, static_cast<double>(std::fabs(x)));
        }
    }
    return most;
}

// The largest difference between `want` and what is in `got` from its sample `at` on.
[[nodiscard]] double difference(const Slots& got, const Slots& want, std::size_t at = 0) {
    REQUIRE(got.size() == want.size());
    double most = 0.0;
    for (std::size_t s = 0; s < got.size(); ++s) {
        // The sink takes whole blocks, so a part of one can be left at the end.
        REQUIRE(got[s].size() + 256 > at + want[s].size());
        const std::size_t n = std::min(want[s].size(), got[s].size() - at);
        for (std::size_t k = 0; k < n; ++k) {
            most = std::max(most, static_cast<double>(std::fabs(got[s][at + k] - want[s][k])));
        }
    }
    return most;
}

// The silence before the stream: the sink's clock starts 30 ms ahead of the first chunk
// (play_ac4()).
constexpr std::size_t kSilence = 1440;

}  // namespace

TEST_CASE("an AC-4 presentation of objects alone is placed on the layout",
          "[burst-player][ac4][objects]") {
    for (const char* name : {"direct-dynamic", "ajoc-5lfe-aspx-decorr-sparse", "direct-bed-5_1"}) {
        const Chunks chunks = fwhost::ac4_chunks("ac4/objects/" + std::string(name) + ".ac4");
        for (const char* layout : {"5.1.4", "5.1", "2.0"}) {
            CAPTURE(name, layout);
            const fwhost::Outcome out =
                fwhost::play_ac4(chunks, {.layout = layout, .max_objects = 7});
            CHECK(out.status.counters.invalid_chunks == 0);
            CHECK(out.status.counters.bursts_played == chunks.size());
            REQUIRE(out.status.have_decoder);
            CHECK(out.status.decoder.objects > 0);
            CHECK(out.status.decoder.objects_placed);
            const Slots want = expected(chunks, layout, true);
            CHECK(largest(want) > 0.01);
            CHECK(difference(out.samples, want, kSilence) < 1e-5);
        }
    }
}

TEST_CASE(
    "AC-4 objects beside a bed are placed where the layout asks for them, and left out where not",
    "[burst-player][ac4][objects]") {
    const Chunks chunks = fwhost::ac4_chunks("ac4/objects/bed-ajoc-2to4.ac4");
    struct Leg {
        const char* layout;
        ObjectsPolicy policy;
        std::size_t max_objects;
        bool placed;
    };
    // Four objects, and the bed's five channels beside its LFE, which count too.
    for (const Leg& leg :
         {Leg{"5.1.4", ObjectsPolicy::kAuto, 9, true},
          Leg{"5.1.4", ObjectsPolicy::kNever, 9, false},
          Leg{"5.1.4", ObjectsPolicy::kAuto, 8, false},
          Leg{"5.1.4", ObjectsPolicy::kAlways, 8, true},
          Leg{"5.1.4", ObjectsPolicy::kAuto, 0, false}, Leg{"5.1", ObjectsPolicy::kAuto, 9, false},
          Leg{"5.1", ObjectsPolicy::kAlways, 9, true}}) {
        CAPTURE(leg.layout, static_cast<int>(leg.policy), leg.max_objects);
        const fwhost::Outcome out = fwhost::play_ac4(chunks, {.together = 4,
                                                              .layout = leg.layout,
                                                              .max_objects = leg.max_objects,
                                                              .objects = leg.policy});
        CHECK(out.status.counters.invalid_chunks == 0);
        CHECK(out.status.counters.bursts_played == chunks.size());
        CHECK(out.status.decoder.objects == (leg.max_objects == 0 ? 0 : 4));
        CHECK(out.status.decoder.objects_placed == leg.placed);
        const Slots want = expected(chunks, leg.layout, leg.placed);
        CHECK(difference(out.samples, want, kSilence) < 1e-5);
        CHECK(difference(want, expected(chunks, leg.layout, !leg.placed)) > 0.01);
    }
}

TEST_CASE("AC-4 objects alone past the board's limit are refused", "[burst-player][ac4][objects]") {
    const Chunks chunks = fwhost::ac4_chunks("ac4/objects/ajoc-2to4-coarse.ac4");
    const fwhost::Outcome out = fwhost::play_ac4(chunks, {.layout = "5.1.4", .max_objects = 3});
    CHECK(out.status.counters.invalid_chunks > 0);
    CHECK_FALSE(out.status.have_decoder);
}

TEST_CASE("AC-4 objects start afresh after a clear", "[burst-player][ac4][objects]") {
    const Chunks chunks = fwhost::ac4_chunks("ac4/objects/bed-ajoc-2to4.ac4");
    for (const std::size_t limit : {std::size_t{9}, std::size_t{8}}) {
        CAPTURE(limit);
        const fwhost::Outcome plain =
            fwhost::play_ac4(chunks, {.layout = "5.1.4", .max_objects = limit});
        const fwhost::Outcome out =
            fwhost::play_ac4(chunks, {.clear_after = 5, .layout = "5.1.4", .max_objects = limit});
        CHECK(out.status.counters.invalid_chunks == 0);
        REQUIRE(out.samples.size() == plain.samples.size());
        for (std::size_t o = 0; o < out.samples.size(); ++o) {
            const std::vector<float>& a = plain.samples[o];
            const std::vector<float>& b = out.samples[o];
            REQUIRE(a.size() > 4096);
            REQUIRE(b.size() >= a.size());
            CHECK(std::equal(a.end() - 4096, a.end(), b.end() - 4096));
        }
    }
}

TEST_CASE("a play leaves out what is past the board's limit, and nothing below it",
          "[player][ac4][objects]") {
    using iclforge::ac4bridge::ObjectsLeftOut;
    struct Frame {
        ObjectsLeftOut out = ObjectsLeftOut::kNone;
        std::size_t channels = 0;
        std::size_t objects = 0;
        std::vector<float> first;  // the first channel, or the first object where there is none
    };
    // The first frame of a stream from a decoder of `config`, and what `max` has a play leave out
    // of it.
    const auto first_frame = [](const Chunks& chunks, const iclforge::ac4::DecoderConfig& config,
                                std::size_t max) {
        iclforge::ac4::Decoder decoder{config};
        Frame frame;
        const auto decoded = decoder.decode_by_block(
            iclforge::ac4_raw_frame(std::as_bytes(std::span(chunks[0]))),
            [&](const iclforge::ac4::PcmBlock& block) {
                frame.out = iclforge::ac4bridge::to_leave_out(block, max);
                frame.channels = block.channels.size();
                frame.objects = block.objects.size();
                const std::span<const float> samples =
                    block.channels.empty() ? block.objects[0].samples : block.channels[0];
                frame.first.insert(frame.first.end(), samples.begin(), samples.end());
            });
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->has_value());
        return frame;
    };

    // A 5.1 bed and four objects: nine without the LFE.
    const Chunks bed = fwhost::ac4_chunks("ac4/objects/bed-ajoc-2to4.ac4");
    iclforge::ac4::DecoderConfig config;
    const Frame whole = first_frame(bed, config, 9);
    CHECK(whole.out == ObjectsLeftOut::kNone);
    CHECK(whole.channels == 6);
    CHECK(whole.objects == 4);
    REQUIRE(first_frame(bed, config, 8).out == ObjectsLeftOut::kObjects);
    iclforge::ac4bridge::leave_out(ObjectsLeftOut::kObjects, config);
    const Frame alone = first_frame(bed, config, 8);
    CHECK(alone.out == ObjectsLeftOut::kNone);
    CHECK(alone.objects == 0);
    CHECK(alone.first == whole.first);

    // Four objects coded in two signals, and no bed.
    const Chunks objects = fwhost::ac4_chunks("ac4/objects/ajoc-2to4-coarse.ac4");
    config = {};
    const Frame four = first_frame(objects, config, 4);
    CHECK(four.out == ObjectsLeftOut::kNone);
    CHECK(four.channels == 0);
    CHECK(four.objects == 4);
    REQUIRE(first_frame(objects, config, 3).out == ObjectsLeftOut::kReconstruction);
    iclforge::ac4bridge::leave_out(ObjectsLeftOut::kReconstruction, config);
    const Frame two = first_frame(objects, config, 3);
    CHECK(two.out == ObjectsLeftOut::kNone);
    CHECK(two.objects == 2);
    CHECK(two.first.size() == four.first.size());
}
