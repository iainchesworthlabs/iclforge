// decode_by_block() over presentations with objects: the blocks carry each object's samples, the
// properties in force and the updates, and put end to end they say what decode()'s frames say.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "iclforge/ac4/decoder/decoder.hpp"
#include "objects.hpp"

namespace {

using ac4_decoder_test::BuiltObjectStream;
using ac4_decoder_test::ObjectCase;
using iclforge::ac4::kBlockSamples;
using iclforge::ac4::ObjectProperties;

// What a renderer reads of an object's properties.
struct Placed {
    bool active = true;
    double gain_db = 0.0;
    std::array<double, 3> position{};
    bool operator==(const Placed&) const = default;
};

Placed placed(const ObjectProperties& p) {
    return {.active = p.active, .gain_db = p.gain_db, .position = p.position};
}

struct Update {
    std::uint64_t at = 0;  // in the whole output
    int ramp = 0;
    Placed to;
    bool operator==(const Update&) const = default;
};

// One object over a whole stream.
struct Heard {
    iclforge::ac4::ObjectKind kind = iclforge::ac4::ObjectKind::kDyn;
    bool lfe = false;
    std::optional<iclforge::ac4::Speaker> speaker;
    std::vector<float> samples;
    std::vector<Update> updates;
    bool operator==(const Heard&) const = default;
};

ObjectCase named(const std::string& name) {
    for (const ObjectCase& c : ac4_decoder_test::committed_object_cases()) {
        if (c.name == name) {
            return c;
        }
    }
    FAIL("no committed case of that name");
    return {};
}

std::vector<Heard> by_frame(const BuiltObjectStream& stream,
                            std::vector<std::vector<float>>& channels) {
    iclforge::ac4::Decoder decoder;
    std::vector<Heard> out;
    std::uint64_t position = 0;
    for (const auto& raw : stream.frames) {
        const auto decoded = decoder.decode(raw);
        INFO(decoder.refusal_reason());
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->has_value());
        const iclforge::ac4::DecodedFrame& frame = **decoded;
        out.resize(frame.objects.size());
        channels.resize(frame.channels.size());
        for (std::size_t c = 0; c < channels.size(); ++c) {
            channels[c].insert(channels[c].end(), frame.channels[c].begin(),
                               frame.channels[c].end());
        }
        for (std::size_t o = 0; o < out.size(); ++o) {
            const iclforge::ac4::DecodedObject& object = frame.objects[o];
            REQUIRE(object.samples.size() == frame.samples);
            out[o].kind = object.kind;
            out[o].lfe = object.lfe;
            out[o].speaker = object.speaker;
            out[o].samples.insert(out[o].samples.end(), object.samples.begin(),
                                  object.samples.end());
            for (const iclforge::ac4::ObjectUpdate& update : object.updates) {
                out[o].updates.push_back({.at = position + update.sample,
                                          .ramp = update.ramp_samples,
                                          .to = placed(update.properties)});
            }
        }
        position += frame.samples;
    }
    return out;
}

std::vector<Heard> by_block(const BuiltObjectStream& stream,
                            std::vector<std::vector<float>>& channels, std::size_t& held) {
    iclforge::ac4::Decoder decoder;
    std::vector<Heard> out;
    const auto sink = [&](const iclforge::ac4::PcmBlock& block) {
        const bool first = out.empty();
        if (first) {
            out.resize(block.objects.size());
            channels.resize(block.channels.size());
        }
        REQUIRE(block.objects.size() == out.size());
        REQUIRE(block.channels.size() == channels.size());
        for (std::size_t c = 0; c < channels.size(); ++c) {
            channels[c].insert(channels[c].end(), block.channels[c].begin(),
                               block.channels[c].end());
        }
        for (std::size_t o = 0; o < out.size(); ++o) {
            const iclforge::ac4::BlockObject& object = block.objects[o];
            REQUIRE(object.samples.size() == block.samples);
            REQUIRE(object.properties != nullptr);
            // The properties in force are the last update's.
            if (!out[o].updates.empty()) {
                CHECK(placed(*object.properties) == out[o].updates.back().to);
            }
            out[o].kind = object.kind;
            out[o].lfe = object.lfe;
            out[o].speaker = object.speaker;
            out[o].samples.insert(out[o].samples.end(), object.samples.begin(),
                                  object.samples.end());
            for (const iclforge::ac4::ObjectUpdate& update : object.updates) {
                CHECK(update.sample < block.samples);
                out[o].updates.push_back({.at = block.position + update.sample,
                                          .ramp = update.ramp_samples,
                                          .to = placed(update.properties)});
            }
        }
    };
    for (const auto& raw : stream.frames) {
        const auto info = decoder.decode_by_block(raw, sink);
        INFO(decoder.refusal_reason());
        REQUIRE(info.has_value());
        REQUIRE(info->has_value());
    }
    held = decoder.flush(sink);
    return out;
}

}  // namespace

TEST_CASE("decode_by_block hands over a presentation's objects, their properties and their updates",
          "[ac4][decoder][objects][api]") {
    for (const char* name :
         {"direct-dynamic", "ajoc-2to4-coarse", "ajoc-5lfe-aspx-decorr-sparse", "direct-bed-5_1"}) {
        for (const bool channels : {false, true}) {
            for (const bool film : {false, true}) {
                ObjectCase c = named(name);
                if (film && c.aspx) {
                    continue;
                }
                c.channels = channels;
                c.film = film;
                CAPTURE(c.name, channels, film);
                const BuiltObjectStream stream = ac4_decoder_test::build_objects(c, 12);
                std::vector<std::vector<float>> frame_channels;
                std::vector<std::vector<float>> block_channels;
                std::size_t held = 0;
                const std::vector<Heard> frames = by_frame(stream, frame_channels);
                const std::vector<Heard> blocks = by_block(stream, block_channels, held);
                REQUIRE_FALSE(frames.empty());
                CHECK(std::ranges::any_of(frames, [](const Heard& o) {
                    return std::ranges::any_of(o.samples,
                                               [](float x) { return std::fabs(x) > 1e-3F; });
                }));
                CHECK(
                    std::ranges::any_of(frames, [](const Heard& o) { return !o.updates.empty(); }));
                // 24 000 samples of twelve 2 000 sample frames leave 192 over.
                CHECK(held == (film ? 192U : 0U));
                CHECK(frame_channels == block_channels);
                CHECK(frames == blocks);
            }
        }
    }
}

TEST_CASE("decode_by_block hands over what it holds before a change of objects",
          "[ac4][decoder][objects][api]") {
    ObjectCase c = named("ajoc-2to4-coarse");
    c.film = true;
    const BuiltObjectStream four = ac4_decoder_test::build_objects(c, 4);
    c.umx = 3;
    const BuiltObjectStream three = ac4_decoder_test::build_objects(c, 4);
    {
        iclforge::ac4::Decoder fresh;
        REQUIRE(fresh.decode(three.frames[0]).has_value());
    }
    iclforge::ac4::Decoder decoder;
    std::vector<std::size_t> objects;
    std::vector<std::size_t> lengths;
    const auto sink = [&](const iclforge::ac4::PcmBlock& block) {
        objects.push_back(block.objects.size());
        lengths.push_back(block.samples);
    };
    REQUIRE(decoder.decode_by_block(four.frames[0], sink).has_value());
    REQUIRE(objects == std::vector<std::size_t>(7, 4));
    const auto changed = decoder.decode_by_block(three.frames[0], sink);
    INFO(decoder.refusal_reason());
    REQUIRE(changed.has_value());
    REQUIRE(objects.size() == 15);
    CHECK(objects[7] == 4);
    CHECK(lengths[7] == 2000 - 7 * kBlockSamples);
    CHECK(objects[8] == 3);
    CHECK(lengths[8] == kBlockSamples);
    // A reset forgets what is held.
    decoder.reset();
    CHECK(decoder.flush(sink) == 0);
}
