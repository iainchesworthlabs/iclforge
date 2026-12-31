#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "byte_source.hpp"
#include "coded_stream.hpp"
#include "container_input.hpp"
#include "container_stream.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/containers/mp4/mp4.hpp"
#include "stream_window.hpp"

// coded_stream.hpp: an AC-3, E-AC-3 or AC-4 stream read a window at a time. Each case holds the
// windowed reading beside the one that has the whole stream in memory, with windows smaller than a
// frame up, because a unit that lies across the end of a window is where the two can differ.

namespace {

namespace apps = iclforge::apps;
namespace io = iclforge::ac3::io;
using Bytes = std::vector<std::byte>;

constexpr std::size_t kWindows[] = {64, 5000, apps::StreamWindow::kDefaultWindowBytes};

Bytes read_file(const std::string& name) {
    std::ifstream in{std::string{ICLFORGE_GOLDEN_EXTERNAL_BASELINE_DIR} + "/" + name,
                     std::ios::binary};
    REQUIRE(in.good());
    const std::vector<char> raw{std::istreambuf_iterator<char>{in},
                                std::istreambuf_iterator<char>{}};
    Bytes bytes(raw.size());
    std::ranges::transform(raw, bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
    return bytes;
}

std::shared_ptr<apps::ByteSource> source_of(Bytes bytes) {
    return std::make_shared<apps::MemoryByteSource>(std::move(bytes));
}

// A frame of an E-AC-3 stream as another substream of it: strmtyp and substreamid are the first
// five bits after the sync word (A/52 Table E1.2). A scan reads no checksum.
Bytes renumbered(std::span<const std::byte> frame, unsigned strmtyp, unsigned substreamid) {
    Bytes out;
    out.reserve(frame.size());
    for (const std::byte byte : frame) {
        out.push_back(out.size() == 2
                          ? static_cast<std::byte>((strmtyp << 6U) | (substreamid << 3U) |
                                                   (std::to_integer<unsigned>(byte) & 0x7U))
                          : byte);
    }
    return out;
}

void append(Bytes& out, std::span<const std::byte> more) {
    out.insert(out.end(), more.begin(), more.end());
}

// Three programmes: the first with a dependent substream, the second from the start, and the third,
// numbered between the two, from period `third_from` on.
Bytes three_programmes(std::size_t third_from) {
    const Bytes main = read_file("eac3-51-256/dee.ec3");
    const Bytes other = read_file("eac3-stereo-96/dee.ec3");
    const auto mains = io::scan(main);
    const auto others = io::scan(other);
    REQUIRE(mains.has_value());
    REQUIRE(others.has_value());
    const std::size_t periods = std::min(mains->access_units.size(), others->access_units.size());
    REQUIRE(periods > 10);
    Bytes out;
    for (std::size_t i = 0; i < periods; ++i) {
        append(out, mains->access_units[i]);
        append(out, renumbered(others->access_units[i], 1, 0));
        if (i >= third_from) {
            append(out, renumbered(others->access_units[i], 0, 1));
        }
        append(out, renumbered(others->access_units[i], 0, 2));
    }
    return out;
}

// An AC-3 core with an E-AC-3 dependent, after two units of the core alone.
Bytes core_and_extension() {
    const Bytes core = read_file("ac3-51-448/dee.ac3");
    const Bytes other = read_file("eac3-stereo-96/dee.ec3");
    const auto cores = io::scan(core);
    const auto others = io::scan(other);
    REQUIRE(cores.has_value());
    REQUIRE(others.has_value());
    Bytes out;
    for (std::size_t i = 0; i < 20; ++i) {
        append(out, cores->access_units[i]);
        if (i >= 2) {
            append(out, renumbered(others->access_units[i], 1, 0));
        }
    }
    return out;
}

void check_index(const Bytes& stream) {
    const auto scanned = io::scan(stream);
    REQUIRE(scanned.has_value());
    for (const std::size_t window : kWindows) {
        CAPTURE(window);
        apps::StreamWindow reader{source_of(stream), window};
        const auto index = apps::index_ac3(reader);
        REQUIRE(index.has_value());
        const io::ScannedStream& read = index->stream;
        CHECK(read.kind == scanned->kind);
        CHECK(read.sample_rate == scanned->sample_rate);
        CHECK(read.acmod == scanned->acmod);
        CHECK(read.lfe == scanned->lfe);
        CHECK(read.channels == scanned->channels);
        CHECK(read.channel_map == scanned->channel_map);
        CHECK(read.bsid == scanned->bsid);
        CHECK(read.bsmod == scanned->bsmod);
        CHECK(read.bsmod_present == scanned->bsmod_present);
        CHECK(read.substreams_per_unit == scanned->substreams_per_unit);
        CHECK(read.oba_complexity_index == scanned->oba_complexity_index);
        CHECK(read.independent_substreams == scanned->independent_substreams);
        for (std::size_t i = 0; i < read.associated_substreams.size(); ++i) {
            CHECK(read.associated_substreams[i].present ==
                  scanned->associated_substreams[i].present);
            CHECK(read.associated_substreams[i].acmod == scanned->associated_substreams[i].acmod);
        }
        CHECK(index->programmes.front().samples == scanned->access_unit_samples);
        REQUIRE(read.programmes.size() == scanned->programmes.size());
        REQUIRE(index->programmes.size() == scanned->programmes.size());
        for (std::size_t p = 0; p < read.programmes.size(); ++p) {
            CAPTURE(p);
            const io::ScannedProgramme& expected = scanned->programmes[p];
            CHECK(read.programmes[p].substreamid == expected.substreamid);
            CHECK(read.programmes[p].channels == expected.channels);
            CHECK(read.programmes[p].channel_map == expected.channel_map);
            CHECK(read.programmes[p].substreams_per_unit == expected.substreams_per_unit);
            const apps::ProgrammeUnits& units = index->programmes[p];
            REQUIRE(units.units.size() == expected.access_units.size());
            REQUIRE(units.samples.size() == expected.access_units.size());
            bool same = true;
            for (std::size_t i = 0; i < units.units.size(); ++i) {
                same = same &&
                       std::ranges::equal(reader.view(units.units[i]), expected.access_units[i]);
            }
            CHECK(same);
        }
    }
}

}  // namespace

TEST_CASE("index_ac3 finds in windows what scan() finds in the whole stream",
          "[containers][windows]") {
    SECTION("AC-3") {
        check_index(read_file("ac3-51-448/dee.ac3"));
    }
    SECTION("E-AC-3") {
        check_index(read_file("eac3-51-256/dee.ec3"));
    }
    SECTION("three programmes") {
        const Bytes stream = three_programmes(4);
        REQUIRE(io::scan(stream)->programmes.size() == 3);
        check_index(stream);
    }
    SECTION("an AC-3 core with a dependent that comes later") {
        const Bytes stream = core_and_extension();
        REQUIRE(io::scan(stream)->kind == io::StreamKind::kAc3CoreEac3Extension);
        check_index(stream);
    }
}

TEST_CASE("index_ac3 refuses what scan() refuses", "[containers][windows]") {
    const Bytes ac3 = read_file("ac3-51-448/dee.ac3");
    const Bytes eac3 = read_file("eac3-51-256/dee.ec3");
    std::vector<Bytes> refused;
    refused.emplace_back();
    refused.emplace_back(100, std::byte{0});
    refused.emplace_back(20000, std::byte{0x5A});
    // Cut at either end, damaged in the middle, and one format after the other.
    refused.emplace_back(ac3.begin(), ac3.end() - 1);
    refused.emplace_back(eac3.begin(), eac3.end() - 700);
    refused.emplace_back(eac3.begin() + 1, eac3.end());
    refused.push_back(ac3);
    refused.back()[1792 * 40] = std::byte{0};
    refused.push_back(eac3);
    append(refused.back(), ac3);
    refused.push_back(ac3);
    append(refused.back(), eac3);
    for (const Bytes& stream : refused) {
        CAPTURE(stream.size());
        const auto scanned = io::scan(stream);
        REQUIRE_FALSE(scanned.has_value());
        for (const std::size_t window : kWindows) {
            apps::StreamWindow reader{source_of(stream), window};
            const auto index = apps::index_ac3(reader);
            REQUIRE_FALSE(index.has_value());
            CHECK(index.error() == scanned.error());
        }
    }
}

TEST_CASE("find_cut_ends leaves out of a file what keep_whole_frames leaves out",
          "[containers][windows]") {
    std::vector<Bytes> streams;
    streams.push_back(read_file("ac3-music-stereo-192/dee.ac3"));
    streams.push_back(read_file("eac3-music-stereo-96/dee.ec3"));
    streams.push_back(three_programmes(0));
    streams.push_back(read_file("eac3-stereo-96/dee.ec3"));  // shorter than one look
    streams.push_back(read_file("ac4-51-tones-384/dee.ac4"));
    std::size_t found = 0;
    const auto compare = [&found](const Bytes& stream) {
        Bytes kept = stream;
        const apps::CutEnds expected = apps::keep_whole_frames(kept);
        const apps::CutEnds cut = apps::find_cut_ends(source_of(stream));
        CHECK(cut.skipped == expected.skipped);
        CHECK(cut.dropped == expected.dropped);
        CHECK(cut.frame_cut_off == expected.frame_cut_off);
        found += expected.skipped != 0 || expected.dropped != 0 ? 1U : 0U;
    };
    for (std::size_t s = 0; s < streams.size(); ++s) {
        const Bytes& stream = streams[s];
        for (const std::ptrdiff_t skipped : {0, 1, 100, 500, 3000}) {
            for (const std::ptrdiff_t dropped : {0, 1, 200, 383, 384, 500, 766, 1000, 2500}) {
                CAPTURE(s, skipped, dropped);
                compare(Bytes(stream.begin() + skipped, stream.end() - dropped));
            }
        }
        // Padding after the last frame, short and longer than a look at a frame.
        for (const std::size_t zeros : std::array<std::size_t, 3>{10, 5000, 300000}) {
            CAPTURE(s, zeros);
            Bytes padded = stream;
            padded.insert(padded.end(), zeros, std::byte{0});
            compare(padded);
        }
        // Damage is not an end, wherever it is.
        CAPTURE(s);
        Bytes damaged = stream;
        std::ranges::fill(std::span(damaged).subspan(stream.size() / 2, 3000), std::byte{0});
        compare(damaged);
    }
    compare(Bytes(200000, std::byte{0}));
    compare(Bytes(200000, std::byte{0x5A}));
    CHECK(found > 100);
}

TEST_CASE("walk_ac4 walks in windows what scan() walks in the whole stream",
          "[containers][windows]") {
    const Bytes whole = read_file("ac4-51-tones-384/dee.ac4");
    std::vector<Bytes> streams;
    streams.push_back(whole);
    streams.emplace_back(whole.begin(), whole.end() - 5);
    streams.push_back(whole);
    append(streams.back(), Bytes(3, std::byte{0xAC}));
    streams.push_back(whole);
    append(streams.back(), Bytes(50, std::byte{0}));
    streams.emplace_back(whole.begin() + 1, whole.end());
    streams.emplace_back();
    for (const Bytes& stream : streams) {
        CAPTURE(stream.size());
        const auto scanned = iclforge::ac4::scan(stream);
        for (const std::size_t window : kWindows) {
            CAPTURE(window);
            apps::StreamWindow reader{source_of(stream), window};
            std::size_t at = 0;
            bool same = true;
            const auto walk = apps::walk_ac4(reader, [&](const apps::CodedUnit& unit,
                                                         std::span<const std::byte> bytes,
                                                         const iclforge::ac4::SyncFrame& frame) {
                REQUIRE(at < scanned.frames.size());
                const auto& expected = scanned.frames[at++];
                same = same && unit.offset == expected.offset && unit.size == bytes.size() &&
                       frame.offset == expected.offset && frame.sync_word == expected.sync_word &&
                       frame.crc_ok == expected.crc_ok &&
                       std::ranges::equal(frame.raw_ac4_frame, expected.raw_ac4_frame);
            });
            CHECK(same);
            CHECK(walk.frames == scanned.frames.size());
            CHECK(at == scanned.frames.size());
            CHECK(walk.stopped_at == scanned.stopped_at);
            const std::size_t last = scanned.frames.empty() ? 0 : scanned.frames.back().offset;
            CHECK(std::ranges::equal(walk.tail, std::span(stream).subspan(last)));
        }
    }
}

TEST_CASE("an MP4's AC-4 samples are wrapped as they are read", "[containers][windows][ac4]") {
    namespace mp4 = iclforge::containers::mp4;
    const Bytes stream = read_file("ac4-51-tones-384/dee.ac4");
    const auto scanned = iclforge::ac4::scan(stream);
    REQUIRE(scanned.frames.size() > 10);
    std::vector<std::span<const std::byte>> samples;
    for (const auto& frame : scanned.frames) {
        samples.push_back(frame.raw_ac4_frame);
    }
    mp4::AudioTrack track;
    track.codec_id = mp4::kCodecAc4;
    track.sample_rate = 48000;
    track.channels = 6;
    track.samples_per_frame = 2048;
    track.codec_config = Bytes(16, std::byte{0});
    const auto file = mp4::mux(track, samples);
    REQUIRE(file.has_value());

    const auto source = source_of(*file);
    auto indexed = apps::index_container_track(*source);
    REQUIRE(indexed.error.empty());
    REQUIRE(indexed.codec == apps::TrackCodec::kAc4);
    const Bytes expected = apps::read_track_bytes(*source, indexed);
    CHECK(expected == apps::elementary_stream_from_bytes(*file).bytes);
    const auto wrapped = apps::track_source(source, std::move(indexed));
    REQUIRE(wrapped->size() == expected.size());
    CHECK(apps::read_whole(*wrapped) == expected);
    // From anywhere, across the samples' ends.
    for (std::size_t offset = 0; offset < expected.size(); offset += 997) {
        Bytes piece(3000);
        piece.resize(wrapped->read(offset, piece));
        REQUIRE(piece.size() == std::min<std::size_t>(3000, expected.size() - offset));
        REQUIRE(std::equal(piece.begin(), piece.end(),
                           expected.begin() + static_cast<std::ptrdiff_t>(offset)));
    }
    Bytes none(10);
    CHECK(wrapped->read(expected.size(), none) == 0);
}
