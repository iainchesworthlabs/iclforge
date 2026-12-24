#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/core/crc16.hpp"
#include "iclforge/ac3/core/eac3_tables.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/syntax_trace.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/base/bitwriter.hpp"
#include "iclforge/objects/emdf.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/encoder/silent_frame.hpp"
#include "iclforge/ac3/emdf/frame_layout.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac3/io/object_strip.hpp"
#include "iclforge/ac3/oba/atmos.hpp"

// The claim iclforge::ac3::io::strip_objects makes is narrow and checkable: the object
// layer goes, and the AUDIO does not change at all. So the assertions here
// are mostly decode-and-compare - the stripped stream's PCM against the
// original's, sample for sample - rather than assertions about which bytes
// moved where. A rewrite that shifted a mantissa by one bit would still
// produce a stream that frames and CRC-checks; only the decoded audio catches
// it.

namespace {

using Bytes = std::vector<std::byte>;

std::vector<float> tone(double hz, std::uint64_t start) {
    std::vector<float> out(static_cast<std::size_t>(iclforge::ac3::kSamplesPerFrame));
    for (int n = 0; n < iclforge::ac3::kSamplesPerFrame; ++n) {
        const double t = static_cast<double>(start + static_cast<std::uint64_t>(n)) / 48000.0;
        out[static_cast<std::size_t>(n)] =
            static_cast<float>(0.3 * std::sin(2.0 * std::numbers::pi * hz * t));
    }
    return out;
}

// A short Atmos stream, container emitted (or not) per `emit_objects` -
// the same fixture shape libs/ac3/tests/signing/test_signing.cpp builds, for the same
// reason: it is the one stream in the tree that really carries an EMDF
// object container.
Bytes encode_atmos_stream(int frames, bool emit_objects, int objects = 2) {
    iclforge::ac3::oba::AtmosEncoder encoder{
        {.bitrate_kbps = 448, .num_bands_idx = 4, .emit_object_metadata = emit_objects},
        objects};
    std::vector<iclforge::objects::oba::ObjectPlacement> placement(
        static_cast<std::size_t>(objects));
    std::vector<std::vector<float>> essence(static_cast<std::size_t>(objects));
    std::vector<std::span<const float>> views(static_cast<std::size_t>(objects));
    Bytes stream;
    for (int f = 0; f < frames; ++f) {
        for (int o = 0; o < objects; ++o) {
            essence[static_cast<std::size_t>(o)] = tone(
                440.0 * (o + 1), static_cast<std::uint64_t>(f) *
                                     static_cast<std::uint64_t>(iclforge::ac3::kSamplesPerFrame));
            views[static_cast<std::size_t>(o)] = essence[static_cast<std::size_t>(o)];
        }
        auto unit = encoder.encode_frame(views, placement);
        REQUIRE(unit.has_value());
        stream.insert(stream.end(), unit->bytes.begin(), unit->bytes.end());
    }
    return stream;
}

// Every rendered sample of a decoded stream, concatenated channel by channel
// - one value to compare rather than a nested structure.
std::vector<float> decode_all(std::span<const std::byte> stream) {
    const auto units = iclforge::ac3::split_access_units(stream);
    REQUIRE(units.has_value());
    iclforge::ac3::Eac3Decoder decoder;
    std::vector<std::vector<float>> rendered;
    for (const auto& unit : *units) {
        const auto decoded = decoder.decode_access_unit(unit);
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->has_value());
        if (rendered.empty()) {
            rendered.resize((*decoded)->channels.size());
        }
        REQUIRE((*decoded)->channels.size() == rendered.size());
        for (std::size_t ch = 0; ch < rendered.size(); ++ch) {
            rendered[ch].insert(rendered[ch].end(), (*decoded)->channels[ch].begin(),
                                (*decoded)->channels[ch].end());
        }
    }
    std::vector<float> out;
    for (const auto& channel : rendered) {
        out.insert(out.end(), channel.begin(), channel.end());
    }
    return out;
}

// A plain stereo E-AC-3 stream: a shape iclforge::ac3::emdf::walk_frame does not map,
// and one that plainly has no object layer either.
Bytes stereo_eac3_stream(int frames) {
    const iclforge::ac3::eac3::AccessUnitConfig config{
        .independent = {.bitrate_kbps = 192, .acmod = iclforge::ac3::Acmod::k2_0}};
    Bytes stream;
    for (int f = 0; f < frames; ++f) {
        const auto unit = iclforge::ac3::eac3::build_silent_access_unit(config);
        REQUIRE(unit.has_value());
        stream.insert(stream.end(), unit->bytes.begin(), unit->bytes.end());
    }
    return stream;
}

// A stream carrying TS 103 420 §8.3.1's addbsi object marker with no EMDF
// container behind it - the shape libs/ac3/src/oba/atmos.cpp used to emit
// for a bed51 request before PR #344 closed that hole at the source (see
// AtmosConfig::emit_object_metadata's own comment). AtmosEncoder can no
// longer build this shape - that IS the fix - so strip_objects' "marker left
// without a container" case is exercised by setting oba_complexity_index
// directly, the same way stereo_eac3_stream above bypasses AtmosEncoder.
Bytes bed_stream_with_dangling_marker(int frames) {
    const iclforge::ac3::eac3::AccessUnitConfig config{
        .independent = {.bitrate_kbps = 448,
                        .acmod = iclforge::ac3::Acmod::k3_2,
                        .lfe = true,
                        .oba_complexity_index = 1}};
    Bytes stream;
    for (int f = 0; f < frames; ++f) {
        const auto unit = iclforge::ac3::eac3::build_silent_access_unit(config);
        REQUIRE(unit.has_value());
        stream.insert(stream.end(), unit->bytes.begin(), unit->bytes.end());
    }
    return stream;
}

Bytes stereo_ac3_stream(int frames) {
    Bytes stream;
    for (int f = 0; f < frames; ++f) {
        const auto frame = iclforge::ac3::build_silent_stereo_frame({.bitrate_kbps = 192});
        REQUIRE(frame.has_value());
        stream.insert(stream.end(), frame->begin(), frame->end());
    }
    return stream;
}

}  // namespace

TEST_CASE("strip_objects leaves the bed audio bit-identical", "[io][strip]") {
    const Bytes original = encode_atmos_stream(6, /*emit_objects=*/true);
    const auto scanned = iclforge::ac3::io::scan(original);
    REQUIRE(scanned.has_value());
    REQUIRE(scanned->oba_complexity_index.has_value());

    const auto stripped = iclforge::ac3::io::strip_objects(original);
    REQUIRE(stripped.has_value());
    CHECK(stripped->frames_total == 6);
    CHECK(stripped->frames_stripped == 6);
    CHECK(stripped->bytes_removed > 0);
    CHECK(stripped->bytes.size() + stripped->bytes_removed == original.size());

    // The whole point: same samples, exactly.
    CHECK(decode_all(stripped->bytes) == decode_all(original));
}

TEST_CASE("strip_objects removes every trace of the object layer", "[io][strip]") {
    const Bytes original = encode_atmos_stream(4, /*emit_objects=*/true);
    const auto stripped = iclforge::ac3::io::strip_objects(original);
    REQUIRE(stripped.has_value());

    const auto rescanned = iclforge::ac3::io::scan(stripped->bytes);
    REQUIRE(rescanned.has_value());
    // TS 103 420 §8.3.1's addbsi marker is gone, so nothing downstream - a
    // dec3 box's Atmos extension, an HLS CHANNELS="<N>/JOC" attribute -
    // signals an object layer for a stream that no longer has one.
    CHECK_FALSE(rescanned->oba_complexity_index.has_value());
    CHECK(rescanned->access_units.size() == 4);
    CHECK(rescanned->channels == 6);
    CHECK(rescanned->acmod == iclforge::ac3::Acmod::k3_2);
    CHECK(rescanned->lfe);

    // And the container itself: no skip field is left to hold one, emptied or
    // otherwise (docs/concepts/atmos-joc.md's own fallback rule).
    for (const auto& unit : rescanned->access_units) {
        const auto layout = iclforge::ac3::emdf::walk_frame(unit);
        REQUIRE(layout.object_signals);
        CHECK_FALSE(layout.skipflde);
        CHECK_FALSE(layout.addbsi_object_extension);
        CHECK_FALSE(layout.has_container);
    }
}

TEST_CASE("strip_objects re-derives frmsiz and re-stamps crc2", "[io][strip]") {
    const Bytes original = encode_atmos_stream(4, /*emit_objects=*/true);
    const auto stripped = iclforge::ac3::io::strip_objects(original);
    REQUIRE(stripped.has_value());

    // §E2.3.1.3: frmsiz is the word count minus one, so the declared size and
    // the real one have to agree for scan() to walk the stream at all - which
    // it just did above. What is left to check is that every frame really did
    // shrink, and that crc2 checks out over the new bytes.
    const auto rescanned = iclforge::ac3::io::scan(stripped->bytes);
    REQUIRE(rescanned.has_value());
    const auto before = iclforge::ac3::io::scan(original);
    REQUIRE(before.has_value());
    REQUIRE(rescanned->access_units.size() == before->access_units.size());
    for (std::size_t i = 0; i < rescanned->access_units.size(); ++i) {
        CHECK(rescanned->access_units[i].size() < before->access_units[i].size());
        // A/52 §5.4.5.2: running the covered region through the CRC register
        // yields zero when crc2 is right. crc2 covers everything after the
        // syncword, itself included.
        const auto unit = rescanned->access_units[i];
        CHECK(iclforge::ac3::crc16(unit.subspan(2)) == 0);
    }
}

// A stream can carry the addbsi object-audio marker with no EMDF container
// behind it - real E-AC-3 in the wild predating this project, or a bed51
// stream from before PR #344 fixed AtmosEncoder at the source - so scan
// would report an object layer for a stream that has none, and anything
// reading that (a dec3 box's Atmos extension, an HLS CHANNELS="<N>/JOC"
// attribute) claims objects that were never encoded. Taking the marker out
// is the same rule the container itself follows: objects, or no signalling
// at all.
TEST_CASE("strip_objects removes an object marker left without a container", "[io][strip]") {
    const Bytes bed51 = bed_stream_with_dangling_marker(3);
    const auto before = iclforge::ac3::io::scan(bed51);
    REQUIRE(before.has_value());
    REQUIRE(before->oba_complexity_index.has_value());

    const auto stripped = iclforge::ac3::io::strip_objects(bed51);
    REQUIRE(stripped.has_value());
    CHECK(stripped->frames_total == 3);
    CHECK(stripped->frames_stripped == 3);
    const auto after = iclforge::ac3::io::scan(stripped->bytes);
    REQUIRE(after.has_value());
    CHECK_FALSE(after->oba_complexity_index.has_value());
    CHECK(decode_all(stripped->bytes) == decode_all(bed51));
}

TEST_CASE("strip_objects passes through what has no object layer", "[io][strip]") {
    SECTION("a stream of a shape the frame walker does not map") {
        // A stereo E-AC-3 stream is outside iclforge::ac3::emdf::walk_frame's scope,
        // but it plainly has no object layer either - so it comes back
        // untouched rather than refused. That distinction is the whole reason
        // FrameLayout::object_signals is read separately from the full map.
        const Bytes stream = stereo_eac3_stream(3);
        const auto stripped = iclforge::ac3::io::strip_objects(stream);
        REQUIRE(stripped.has_value());
        CHECK(stripped->frames_total == 3);
        CHECK(stripped->frames_stripped == 0);
        CHECK(stripped->bytes == stream);
    }
}

namespace {

// One E-AC-3 substream of any shape, with TS 103 420's object marker and an EMDF
// container in every syncframe. AtmosEncoder only makes the 5.1 one, so this
// puts the two parts on the general encoder. The container's payload is not
// OAMD: what is under test is where the fields are, not what they say.
Bytes marked_substream(iclforge::ac3::eac3::FrameConfig config, int frames, bool objects = true) {
    if (objects) {
        config.oba_complexity_index = 1;
    }
    iclforge::ac3::eac3::FrameEncoder encoder{config};
    const auto channels = static_cast<std::size_t>(encoder.channel_count());
    const auto samples = static_cast<std::size_t>(encoder.samples_per_frame());
    std::vector<std::vector<float>> pcm(channels, std::vector<float>(samples));
    std::uint32_t noise = 7;
    Bytes stream;
    for (int f = 0; f < frames; ++f) {
        for (std::size_t ch = 0; ch < channels; ++ch) {
            for (std::size_t i = 0; i < samples; ++i) {
                noise = noise * 1664525U + 1013904223U;
                const double t = static_cast<double>(static_cast<std::size_t>(f) * samples + i);
                pcm[ch][i] = static_cast<float>(
                    0.25 * std::sin(2.0 * std::numbers::pi *
                                    (300.0 + 210.0 * static_cast<double>(ch)) * t / 48000.0) +
                    0.02 * (static_cast<double>(noise >> 16) / 32768.0 - 1.0));
            }
        }
        const std::vector<std::span<const float>> views(pcm.begin(), pcm.end());
        const Bytes payload(static_cast<std::size_t>(20 + f), std::byte{0x5A});
        const std::array<iclforge::objects::emdf::Payload, 1> payloads{
            iclforge::objects::emdf::Payload{.id = 3, .bytes = payload}};
        const Bytes container =
            objects ? iclforge::objects::emdf::build_container(payloads) : Bytes{};
        const auto frame = encoder.encode_frame(views, container);
        REQUIRE(frame.has_value());
        stream.insert(stream.end(), frame->begin(), frame->end());
    }
    return stream;
}

// Each substream's own samples, without the access-unit layer: a dependent on
// its own is not a programme.
std::vector<float> decode_substreams(std::span<const std::byte> stream) {
    const auto frames = iclforge::ac3::split_frames(stream);
    REQUIRE(frames.has_value());
    iclforge::ac3::Eac3Decoder decoder;
    std::vector<float> out;
    for (const auto& frame : *frames) {
        const auto decoded = decoder.decode_substream(frame);
        REQUIRE(decoded.has_value());
        if (decoded->has_value()) {
            for (const auto& channel : (*decoded)->channels) {
                out.insert(out.end(), channel.begin(), channel.end());
            }
        }
    }
    REQUIRE_FALSE(out.empty());
    return out;
}

void check_no_object_layer(std::span<const std::byte> stream) {
    const auto frames = iclforge::ac3::split_frames(stream);
    REQUIRE(frames.has_value());
    for (const auto& frame : *frames) {
        if (iclforge::ac3::stream_bsid(frame) != iclforge::ac3::eac3::kBsid) {
            continue;
        }
        const auto layout = iclforge::ac3::emdf::walk_frame(frame);
        REQUIRE(layout.object_signals);
        CHECK_FALSE(layout.skipflde);
        CHECK_FALSE(layout.addbsi_object_extension);
    }
}

iclforge::ac3::FrameSyntax syntax_of(std::span<const std::byte> frame) {
    iclforge::ac3::FrameSyntax syntax;
    iclforge::ac3::DecoderConfig config;
    config.syntax = &syntax;
    config.skip_reconstruction = true;
    iclforge::ac3::Eac3Decoder decoder{config};
    REQUIRE(decoder.decode_substream(frame).has_value());
    return syntax;
}

bool bit_of(std::span<const std::byte> bytes, std::size_t pos) {
    return ((std::to_integer<unsigned>(bytes[pos >> 3]) >> (7 - (pos & 7))) & 1U) != 0;
}

// `frame` with blkstrtinfoe set and the element behind it filled with ones,
// which no encoder here writes. The frame grows by whole words to hold it.
Bytes with_block_start_info(std::span<const std::byte> frame) {
    const auto syntax = syntax_of(frame);
    REQUIRE(syntax.block_start_info_bit > 0);
    REQUIRE(syntax.block_start_info_bits == 0);
    const std::size_t old_bits = frame.size() * 8;
    std::size_t words = frame.size() / 2;
    std::size_t width = 0;
    std::size_t spare = 0;
    for (;; ++words) {
        width = static_cast<std::size_t>(iclforge::ac3::eac3::block_start_info_bits(
            syntax.block_count, static_cast<std::uint32_t>(words)));
        if (words * 16 >= old_bits + width) {
            spare = words * 16 - old_bits - width;
            break;
        }
    }
    iclforge::BitWriter w;
    const auto copy = [&](std::size_t from, std::size_t to) {
        for (std::size_t bit = from; bit < to; ++bit) {
            w.put(bit_of(frame, bit) ? 1 : 0, 1);
        }
    };
    copy(0, 21);
    w.put(static_cast<std::uint32_t>(words - 1), 11);  // frmsiz
    copy(32, syntax.block_start_info_bit);
    w.put(1, 1);  // blkstrtinfoe
    for (std::size_t i = 0; i < width; ++i) {
        w.put(1, 1);
    }
    copy(syntax.block_start_info_bit + std::size_t{1}, old_bits - 18);
    for (std::size_t i = 0; i < spare; ++i) {
        w.put(0, 1);
    }
    copy(old_bits - 18, old_bits - 16);
    w.put(0, 16);
    Bytes out = w.take();
    const std::uint16_t crc =
        iclforge::ac3::crc16(std::span<const std::byte>{out}.subspan(2, out.size() - 4));
    out[out.size() - 2] = static_cast<std::byte>(crc >> 8);
    out[out.size() - 1] = static_cast<std::byte>(crc & 0xFF);
    REQUIRE(syntax_of(out).block_start_info_bits == width);
    return out;
}

}  // namespace

TEST_CASE("strip_objects takes the object layer out of every shape the decoder reads",
          "[io][strip]") {
    using iclforge::ac3::Acmod;
    using iclforge::ac3::eac3::FrameConfig;
    struct Row {
        const char* name;
        FrameConfig config;
        // Whether a frame used the tool the row is named after: an encoder
        // offered one may decline it, and the row would then test nothing.
        bool (*uses_tool)(const iclforge::ac3::FrameSyntax&) = nullptr;
    };
    using iclforge::ac3::FrameSyntax;
    const Row rows[] = {
        {"mono", {.bitrate_kbps = 128, .acmod = Acmod::k1_0}},
        {"1+1", {.bitrate_kbps = 256, .acmod = Acmod::kDualMono, .dialnorm2 = 25}},
        {"stereo", {.bitrate_kbps = 256, .acmod = Acmod::k2_0}},
        {"3/0 with LFE", {.bitrate_kbps = 320, .acmod = Acmod::k3_0, .lfe = true}},
        {"2/2", {.bitrate_kbps = 384, .acmod = Acmod::k2_2}},
        {"5.0", {.bitrate_kbps = 448, .acmod = Acmod::k3_2}},
        {"5.1 with coupling",
         {.bitrate_kbps = 384, .acmod = Acmod::k3_2, .lfe = true, .coupling = true},
         [](const FrameSyntax& s) { return s.blocks[0].coupling; }},
        {"5.1 with enhanced coupling",
         {.bitrate_kbps = 384,
          .acmod = Acmod::k3_2,
          .lfe = true,
          .coupling = true,
          .enhanced = true},
         [](const FrameSyntax& s) { return s.blocks[0].enhanced_coupling; }},
        {"5.1 with spectral extension",
         {.bitrate_kbps = 384, .acmod = Acmod::k3_2, .lfe = true, .spx = true},
         [](const FrameSyntax& s) { return s.blocks[0].spectral_extension; }},
        {"5.1 with the adaptive hybrid transform",
         {.bitrate_kbps = 448, .acmod = Acmod::k3_2, .lfe = true, .aht = true},
         [](const FrameSyntax& s) {
             return std::ranges::any_of(s.aht_stream, [](bool on) { return on; });
         }},
        {"one block", {.bitrate_kbps = 640, .acmod = Acmod::k2_0, .numblkscod = 0}},
        {"two blocks", {.bitrate_kbps = 640, .acmod = Acmod::k3_2, .lfe = true, .numblkscod = 1}},
        {"three blocks", {.bitrate_kbps = 448, .acmod = Acmod::k3_2, .lfe = true, .numblkscod = 2}},
        {"half rate",
         {.sample_rate = iclforge::ac3::SampleRate::k24000,
          .bitrate_kbps = 128,
          .acmod = Acmod::k2_0}},
        {"dependent",
         {.bitrate_kbps = 384,
          .acmod = Acmod::k2_2,
          .strmtyp = iclforge::ac3::eac3::StreamType::kDependent,
          .chanmap = iclforge::ac3::eac3::chanmap::k71Rear}},
    };
    constexpr int kFrames = 5;
    for (const Row& row : rows) {
        CAPTURE(row.name);
        const Bytes original = marked_substream(row.config, kFrames);
        const auto stripped = iclforge::ac3::io::strip_objects(original);
        REQUIRE(stripped.has_value());
        CHECK(stripped->frames_total == kFrames);
        CHECK(stripped->frames_stripped == kFrames);
        CHECK(stripped->bytes_removed > 0);
        CHECK(stripped->bytes.size() + stripped->bytes_removed == original.size());
        check_no_object_layer(stripped->bytes);
        CHECK(decode_substreams(stripped->bytes) == decode_substreams(original));
        if (row.uses_tool != nullptr) {
            const auto frames = iclforge::ac3::split_frames(original);
            REQUIRE(frames.has_value());
            CHECK(std::ranges::any_of(
                *frames, [&](const auto& frame) { return row.uses_tool(syntax_of(frame)); }));
        }
    }
}

TEST_CASE("strip_objects keeps a Blu-ray 7.1 stream's AC-3 core and strips its dependent",
          "[io][strip]") {
    constexpr int kFrames = 4;
    iclforge::ac3::FrameEncoder core{
        {.bitrate_kbps = 448, .acmod = iclforge::ac3::Acmod::k3_2, .lfe = true}};
    const Bytes dependents =
        marked_substream({.bitrate_kbps = 384,
                          .acmod = iclforge::ac3::Acmod::k2_2,
                          .strmtyp = iclforge::ac3::eac3::StreamType::kDependent,
                          .chanmap = iclforge::ac3::eac3::chanmap::k71Rear},
                         kFrames);
    const std::size_t dependent_bytes = dependents.size() / kFrames;

    Bytes original;
    std::vector<Bytes> cores;
    for (int f = 0; f < kFrames; ++f) {
        std::vector<std::vector<float>> pcm;
        for (int ch = 0; ch < 6; ++ch) {
            pcm.push_back(tone(200.0 * (ch + 1),
                               static_cast<std::uint64_t>(f) *
                                   static_cast<std::uint64_t>(iclforge::ac3::kSamplesPerFrame)));
        }
        const std::vector<std::span<const float>> views(pcm.begin(), pcm.end());
        const auto frame = core.encode_frame(views);
        REQUIRE(frame.has_value());
        cores.push_back(*frame);
        original.insert(original.end(), frame->begin(), frame->end());
        const auto dependent = std::span{dependents}.subspan(
            static_cast<std::size_t>(f) * dependent_bytes, dependent_bytes);
        original.insert(original.end(), dependent.begin(), dependent.end());
    }

    const auto stripped = iclforge::ac3::io::strip_objects(original);
    REQUIRE(stripped.has_value());
    CHECK(stripped->frames_total == 2 * kFrames);
    CHECK(stripped->frames_stripped == kFrames);
    check_no_object_layer(stripped->bytes);

    const auto scanned = iclforge::ac3::io::scan(stripped->bytes);
    REQUIRE(scanned.has_value());
    REQUIRE(scanned->access_units.size() == kFrames);
    CHECK(scanned->channels == 8);
    for (std::size_t f = 0; f < cores.size(); ++f) {
        const auto unit = scanned->access_units[f];
        REQUIRE(unit.size() > cores[f].size());
        CHECK(std::ranges::equal(unit.first(cores[f].size()), cores[f]));
    }
    // The programme: core and dependent put together, as a player hears it.
    CHECK(decode_all(stripped->bytes) == decode_all(original));
}

TEST_CASE("strip_objects drops block start information, whose offsets no longer hold",
          "[io][strip]") {
    const iclforge::ac3::eac3::FrameConfig config{
        .bitrate_kbps = 448, .acmod = iclforge::ac3::Acmod::k3_2, .lfe = true, .numblkscod = 2};

    // Ones where the offsets go, so a bit left behind or one too many taken
    // shows in the comparison: the result is the frame that never had them.
    const Bytes plain = marked_substream(config, 1);
    const Bytes flagged = with_block_start_info(plain);
    const auto from_plain = iclforge::ac3::io::strip_objects(plain);
    const auto from_flagged = iclforge::ac3::io::strip_objects(flagged);
    REQUIRE(from_plain.has_value());
    REQUIRE(from_flagged.has_value());
    CHECK(from_flagged->bytes == from_plain->bytes);

    // A frame with nothing to strip keeps its offsets, because they still hold.
    const Bytes no_objects = with_block_start_info(marked_substream(config, 1, false));
    const auto untouched = iclforge::ac3::io::strip_objects(no_objects);
    REQUIRE(untouched.has_value());
    CHECK(untouched->frames_stripped == 0);
    CHECK(untouched->bytes == no_objects);
}

TEST_CASE("strip_objects refuses what it cannot honestly strip", "[io][strip]") {
    SECTION("an AC-3 stream has no Annex E object layer at all") {
        const auto stripped = iclforge::ac3::io::strip_objects(stereo_ac3_stream(3));
        REQUIRE_FALSE(stripped.has_value());
        CHECK(stripped.error() == iclforge::ac3::io::StripError::kNotEac3);
    }

    SECTION("empty input") {
        const auto stripped = iclforge::ac3::io::strip_objects({});
        REQUIRE_FALSE(stripped.has_value());
        CHECK(stripped.error() == iclforge::ac3::io::StripError::kEmpty);
    }

    SECTION("a truncated final frame") {
        Bytes original = encode_atmos_stream(3, /*emit_objects=*/true);
        original.resize(original.size() - 16);
        const auto stripped = iclforge::ac3::io::strip_objects(original);
        REQUIRE_FALSE(stripped.has_value());
        CHECK(stripped.error() == iclforge::ac3::io::StripError::kTruncated);
    }

    SECTION("a damaged frame of a shape only the decoder maps") {
        Bytes damaged =
            marked_substream({.bitrate_kbps = 256, .acmod = iclforge::ac3::Acmod::k2_0}, 1);
        damaged[damaged.size() / 2] ^= std::byte{0x10};
        const auto stripped = iclforge::ac3::io::strip_objects(damaged);
        REQUIRE_FALSE(stripped.has_value());
        CHECK(stripped.error() == iclforge::ac3::io::StripError::kDamagedFrame);
    }

    SECTION("every error has a description") {
        for (const auto error :
             {iclforge::ac3::io::StripError::kEmpty, iclforge::ac3::io::StripError::kLostSync,
              iclforge::ac3::io::StripError::kTruncated, iclforge::ac3::io::StripError::kNotEac3,
              iclforge::ac3::io::StripError::kUnsupportedFrame,
              iclforge::ac3::io::StripError::kFrameSizeDependentField,
              iclforge::ac3::io::StripError::kDamagedFrame}) {
            CHECK_FALSE(iclforge::ac3::io::describe(error).empty());
        }
    }
}

TEST_CASE("stripping twice is the same as stripping once", "[io][strip]") {
    const Bytes original = encode_atmos_stream(4, /*emit_objects=*/true);
    const auto once = iclforge::ac3::io::strip_objects(original);
    REQUIRE(once.has_value());
    const auto twice = iclforge::ac3::io::strip_objects(once->bytes);
    REQUIRE(twice.has_value());
    CHECK(twice->frames_stripped == 0);
    CHECK(twice->bytes == once->bytes);
}
