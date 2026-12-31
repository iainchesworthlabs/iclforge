#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/containers/matroska/matroska.hpp"
#include "iclforge/containers/matroska/reader.hpp"

// The reader's tests come in two halves, for two different questions.
//
// Round-trip (against iclforge::containers::matroska::mux/Writer) answers "does the reader
// understand what this project writes". That is the cheap half, and on its
// own it proves very little: a reader and a writer that share a
// misunderstanding round-trip perfectly.
//
// So the rest build Matroska by hand, byte by byte, out of shapes the
// writer never emits - all three lacing forms, BlockGroup-wrapped Blocks,
// several tracks, unknown-size clusters, and a pile of malformed layouts.
// Those are what a file from a disc rip or another muxer actually looks
// like, and they are the half that can fail.

namespace {

using Bytes = std::vector<std::byte>;

// --- a hand EBML writer, independent of libs/containers/src/matroska -------------------
// Deliberately NOT matroska.cpp's put_* helpers: a test that builds its
// input with the same code the reader was written against tests the pair
// against itself. These are transcribed from the EBML element layout.

void put_u8(Bytes& out, std::uint8_t value) { out.push_back(static_cast<std::byte>(value)); }

void put_id(Bytes& out, std::uint32_t id) {
    const int width = id <= 0xFF ? 1 : id <= 0xFFFF ? 2 : id <= 0xFF'FFFF ? 3 : 4;
    for (int i = width - 1; i >= 0; --i) {
        put_u8(out, static_cast<std::uint8_t>(id >> (8 * i)));
    }
}

// A size vint at an explicit width, so a test can pin the narrow forms the
// writer never chooses.
void put_vint_width(Bytes& out, std::uint64_t value, int width) {
    const auto marker = static_cast<std::uint64_t>(1) << (7 * width);
    const std::uint64_t encoded = value | marker;
    for (int i = width - 1; i >= 0; --i) {
        put_u8(out, static_cast<std::uint8_t>(encoded >> (8 * i)));
    }
}

void put_vint(Bytes& out, std::uint64_t value) {
    int width = 1;
    while (width < 8 && value >= (1ULL << (7 * width)) - 1) {
        ++width;
    }
    put_vint_width(out, value, width);
}

void put_bytes(Bytes& out, std::span<const std::byte> in) {
    out.insert(out.end(), in.begin(), in.end());
}

void put_element(Bytes& out, std::uint32_t id, std::span<const std::byte> body) {
    put_id(out, id);
    put_vint(out, body.size());
    put_bytes(out, body);
}

void put_uint_element(Bytes& out, std::uint32_t id, std::uint64_t value) {
    int width = 1;
    while (width < 8 && (value >> (8 * width)) != 0) {
        ++width;
    }
    Bytes body;
    for (int i = width - 1; i >= 0; --i) {
        put_u8(body, static_cast<std::uint8_t>(value >> (8 * i)));
    }
    put_element(out, id, body);
}

void put_f64_element(Bytes& out, std::uint32_t id, double value) {
    const auto bits = std::bit_cast<std::uint64_t>(value);
    Bytes body;
    for (int i = 7; i >= 0; --i) {
        put_u8(body, static_cast<std::uint8_t>(bits >> (8 * i)));
    }
    put_element(out, id, body);
}

void put_f32_element(Bytes& out, std::uint32_t id, float value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    Bytes body;
    for (int i = 3; i >= 0; --i) {
        put_u8(body, static_cast<std::uint8_t>(bits >> (8 * i)));
    }
    put_element(out, id, body);
}

void put_string_element(Bytes& out, std::uint32_t id, std::string_view value) {
    Bytes body;
    for (const char c : value) {
        put_u8(body, static_cast<std::uint8_t>(c));
    }
    put_element(out, id, body);
}

constexpr std::uint32_t kEbmlHeader = 0x1A45DFA3;
constexpr std::uint32_t kDocType = 0x4282;
constexpr std::uint32_t kSegment = 0x18538067;
constexpr std::uint32_t kTracks = 0x1654AE6B;
constexpr std::uint32_t kTrackEntry = 0xAE;
constexpr std::uint32_t kTrackNumber = 0xD7;
constexpr std::uint32_t kTrackType = 0x83;
constexpr std::uint32_t kCodecId = 0x86;
constexpr std::uint32_t kLanguage = 0x22B59C;
constexpr std::uint32_t kAudio = 0xE1;
constexpr std::uint32_t kSamplingFrequency = 0xB5;
constexpr std::uint32_t kChannels = 0x9F;
constexpr std::uint32_t kCluster = 0x1F43B675;
constexpr std::uint32_t kClusterTimestamp = 0xE7;
constexpr std::uint32_t kSimpleBlock = 0xA3;
constexpr std::uint32_t kBlockGroup = 0xA0;
constexpr std::uint32_t kBlock = 0xA1;
constexpr std::uint32_t kCues = 0x1C53BB6B;
constexpr std::uint32_t kAttachments = 0x1941A469;

Bytes ebml_header(std::string_view doc_type = "matroska") {
    Bytes body;
    put_string_element(body, kDocType, doc_type);
    Bytes out;
    put_element(out, kEbmlHeader, body);
    return out;
}

Bytes frame_of(std::size_t size, std::uint8_t fill);

struct TrackSpec {
    std::uint64_t number = 1;
    std::uint64_t type = 2;  // audio
    std::string codec_id{"A_EAC3"};
    double sample_rate = 48000.0;
    std::uint64_t channels = 6;
    std::string language{"eng"};
    bool float32_rate = false;
    // A ContentEncodings element: with a ContentEncryption (AES, a key ID) when `encrypted`, with
    // `compressed` ContentCompressions alone, each in a ContentEncoding of its own.
    bool encrypted = false;
    int compressed = 0;
    // ContentCompAlgo, left out when it has no value, and ContentCompSettings, left out when empty.
    std::optional<std::uint64_t> comp_algo = 3;
    Bytes comp_settings{};
    // ContentEncodingScope; the element is left out when 0, and its default is 1 (the frames).
    std::uint64_t encoding_scope = 1;
    // CodecDelay, left out when it has no value.
    std::optional<std::uint64_t> codec_delay_ns{};
};

Bytes track_entry(const TrackSpec& spec) {
    Bytes audio;
    if (spec.float32_rate) {
        put_f32_element(audio, kSamplingFrequency, static_cast<float>(spec.sample_rate));
    } else {
        put_f64_element(audio, kSamplingFrequency, spec.sample_rate);
    }
    put_uint_element(audio, kChannels, spec.channels);

    Bytes entry;
    put_uint_element(entry, kTrackNumber, spec.number);
    put_uint_element(entry, kTrackType, spec.type);
    put_string_element(entry, kCodecId, spec.codec_id);
    put_string_element(entry, kLanguage, spec.language);
    put_element(entry, kAudio, audio);
    if (spec.codec_delay_ns) {
        put_uint_element(entry, 0x56AA, *spec.codec_delay_ns);
    }
    if (spec.encrypted || spec.compressed > 0) {
        // ContentEncodings > ContentEncoding > ContentEncodingOrder, Scope, Type and then the
        // ContentEncryption (ContentEncAlgo 5 = AES, ContentEncKeyID) or ContentCompression
        // (ContentCompAlgo 0 = zlib, 3 = header stripping; ContentCompSettings). Ids as the
        // Matroska specification has them.
        Bytes encodings;
        for (int order = 0; order < std::max(spec.compressed, 1); ++order) {
            Bytes encoding;
            put_uint_element(encoding, 0x5031, static_cast<std::uint64_t>(order));
            if (spec.encrypted) {
                put_uint_element(encoding, 0x5033, 1);
                Bytes encryption;
                put_uint_element(encryption, 0x47E1, 5);
                put_element(encryption, 0x47E2, frame_of(16, 0x6B));
                put_element(encoding, 0x5035, encryption);
            } else {
                put_uint_element(encoding, 0x5033, 0);
                Bytes compression;
                if (spec.comp_algo) {
                    put_uint_element(compression, 0x4254, *spec.comp_algo);
                }
                if (!spec.comp_settings.empty()) {
                    put_element(compression, 0x4255, spec.comp_settings);
                }
                put_element(encoding, 0x5034, compression);
            }
            // After what it applies to, where a reader that acted on the compression as it met it
            // would have missed it.
            if (spec.encoding_scope != 0) {
                put_uint_element(encoding, 0x5032, spec.encoding_scope);
            }
            put_element(encodings, 0x6240, encoding);
        }
        put_element(entry, 0x6D80, encodings);
    }

    Bytes out;
    put_element(out, kTrackEntry, entry);
    return out;
}

// A SimpleBlock/Block payload: track vint, int16 relative timestamp, flags,
// then whatever the caller laced together.
Bytes block_payload(std::uint64_t track, std::int16_t relative, std::uint8_t flags,
                    std::span<const std::byte> laced) {
    Bytes out;
    put_vint(out, track);
    put_u8(out, static_cast<std::uint8_t>(static_cast<std::uint16_t>(relative) >> 8));
    put_u8(out, static_cast<std::uint8_t>(static_cast<std::uint16_t>(relative) & 0xFF));
    put_u8(out, flags);
    put_bytes(out, laced);
    return out;
}

Bytes frame_of(std::size_t size, std::uint8_t fill) {
    return Bytes(size, static_cast<std::byte>(fill));
}

std::vector<std::span<const std::byte>> views_of(const std::vector<Bytes>& frames) {
    return {frames.begin(), frames.end()};
}

// Collects a demux/Reader result into owned bytes so a comparison survives
// the buffer going away.
std::vector<Bytes> owned(std::span<const std::span<const std::byte>> frames) {
    std::vector<Bytes> out;
    out.reserve(frames.size());
    for (const auto& f : frames) {
        out.emplace_back(f.begin(), f.end());
    }
    return out;
}

// Drives iclforge::containers::matroska::Reader over `file` in fixed-size chunks, returning the
// frames it produced. Chunk sizes that do not divide any element cleanly are
// the point: an element must survive being split across pushes.
std::vector<Bytes> read_in_chunks(std::span<const std::byte> file, std::size_t chunk,
                                  const iclforge::containers::matroska::ReadOptions& options = {}) {
    iclforge::containers::matroska::Reader reader{options};
    std::vector<Bytes> got;
    const auto sink = [&got](std::span<const std::byte> frame) {
        got.emplace_back(frame.begin(), frame.end());
    };
    for (std::size_t offset = 0; offset < file.size(); offset += chunk) {
        const auto take = std::min(chunk, file.size() - offset);
        REQUIRE(reader.push(file.subspan(offset, take), sink).has_value());
    }
    REQUIRE(reader.finish().has_value());
    return got;
}

}  // namespace

TEST_CASE("Matroska round-trips mux()'s frames back byte-for-byte", "[matroska][reader]") {
    const std::vector<Bytes> frames{frame_of(700, 0x11), frame_of(512, 0x22),
                                    frame_of(1024, 0x33), frame_of(64, 0x44)};
    const iclforge::containers::matroska::AudioTrack track{
        .codec_id = std::string{iclforge::containers::matroska::kCodecEac3},
        .sample_rate = 48000,
        .channels = 6,
        .samples_per_frame = 1536,
        .language = "eng"};
    const auto file = iclforge::containers::matroska::mux(track, views_of(frames));
    REQUIRE(file.has_value());

    const auto out = iclforge::containers::matroska::demux(*file);
    REQUIRE(out.has_value());
    CHECK(out->track.codec_id == "A_EAC3");
    CHECK(out->track.sample_rate == 48000);
    CHECK(out->track.channels == 6);
    CHECK(out->track.language == "eng");
    CHECK(out->track.track_number == 1);
    CHECK(owned(out->frames) == frames);
}

TEST_CASE("Matroska reads back a Writer's unknown-size Segment", "[matroska][reader][writer]") {
    // The streaming writer leaves Segment open-ended (EBML's reserved
    // all-ones size) and omits Duration - the one shape mux() never
    // produces, and the one a live recording always has.
    const std::vector<Bytes> frames{frame_of(300, 0xA0), frame_of(300, 0xA1),
                                    frame_of(300, 0xA2), frame_of(300, 0xA3),
                                    frame_of(300, 0xA4)};
    auto writer = iclforge::containers::matroska::Writer::create(
        iclforge::containers::matroska::AudioTrack{
            .codec_id = std::string{iclforge::containers::matroska::kCodecAc3},
            .sample_rate = 44100,
            .channels = 2,
            .samples_per_frame = 1536,
            .language = "und"},
        iclforge::containers::matroska::MuxOptions{.cluster_ms = 100, .writing_app = "iclforge"});
    REQUIRE(writer.has_value());

    Bytes file = writer->header();
    for (const auto& frame : frames) {
        auto closed = writer->push(frame);
        REQUIRE(closed.has_value());
        file.insert(file.end(), closed->begin(), closed->end());
    }
    const auto tail = writer->finalize();
    file.insert(file.end(), tail.begin(), tail.end());

    const auto out = iclforge::containers::matroska::demux(file);
    REQUIRE(out.has_value());
    CHECK(out->track.codec_id == "A_AC3");
    CHECK(out->track.sample_rate == 44100);
    CHECK(out->track.channels == 2);
    CHECK(owned(out->frames) == frames);
}

TEST_CASE("Matroska Reader over arbitrary chunk boundaries matches demux()",
          "[matroska][reader]") {
    const std::vector<Bytes> frames{frame_of(700, 0x11), frame_of(3, 0x22), frame_of(1500, 0x33),
                                    frame_of(64, 0x44), frame_of(900, 0x55)};
    const auto file = iclforge::containers::matroska::mux(
        iclforge::containers::matroska::AudioTrack{
            .codec_id = std::string{iclforge::containers::matroska::kCodecEac3},
            .sample_rate = 48000,
            .channels = 6,
            .samples_per_frame = 1536,
            .language = "und"},
        views_of(frames),
        iclforge::containers::matroska::MuxOptions{.cluster_ms = 50, .writing_app = "iclforge"});
    REQUIRE(file.has_value());

    // 1 byte at a time splits every id, every size vint and every frame;
    // the primes split them in different places again.
    for (const std::size_t chunk : {std::size_t{1}, std::size_t{3}, std::size_t{7},
                                    std::size_t{64}, std::size_t{997}, file->size()}) {
        INFO("chunk size " << chunk);
        CHECK(read_in_chunks(*file, chunk) == frames);
    }
}

TEST_CASE("Matroska Reader reports the track and frame count it read", "[matroska][reader]") {
    const std::vector<Bytes> frames{frame_of(100, 1), frame_of(100, 2), frame_of(100, 3)};
    const auto file = iclforge::containers::matroska::mux(
        iclforge::containers::matroska::AudioTrack{
            .codec_id = std::string{iclforge::containers::matroska::kCodecEac3},
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536,
            .language = "und"},
        views_of(frames));
    REQUIRE(file.has_value());

    iclforge::containers::matroska::Reader reader{};
    CHECK_FALSE(reader.track_found());
    const auto sink = [](std::span<const std::byte>) {};
    REQUIRE(reader.push(*file, sink).has_value());
    REQUIRE(reader.finish().has_value());
    CHECK(reader.track_found());
    CHECK(reader.track().codec_id == "A_EAC3");
    CHECK(reader.frames_read() == frames.size());
}

TEST_CASE("Matroska reads every lacing form", "[matroska][reader][lacing]") {
    // iclforge::containers::matroska::mux never laces. Every one of these blocks is hand-built,
    // because a file from another muxer is where lacing actually comes from.
    const Bytes a = frame_of(5, 0xA1);
    const Bytes b = frame_of(9, 0xB2);
    const Bytes c = frame_of(4, 0xC3);

    Bytes clusters;

    SECTION("Xiph lacing") {
        Bytes laced;
        put_u8(laced, 2);  // frame count - 1
        put_u8(laced, 5);  // size of a
        put_u8(laced, 9);  // size of b; c takes the remainder
        put_bytes(laced, a);
        put_bytes(laced, b);
        put_bytes(laced, c);

        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80 | 0x02, laced));
        put_element(clusters, kCluster, cluster);
    }

    SECTION("Xiph lacing with a size past 255") {
        const Bytes big = frame_of(300, 0xD4);
        Bytes laced;
        put_u8(laced, 1);    // two frames
        put_u8(laced, 255);  // 300 = 255 + 45, the 0xFF-run encoding
        put_u8(laced, 45);
        put_bytes(laced, big);
        put_bytes(laced, c);

        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80 | 0x02, laced));
        put_element(clusters, kCluster, cluster);

        Bytes file = ebml_header();
        Bytes segment;
        Bytes tracks;
        put_bytes(tracks, track_entry(TrackSpec{}));
        put_element(segment, kTracks, tracks);
        put_bytes(segment, clusters);
        put_element(file, kSegment, segment);

        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        REQUIRE(owned(out->frames) == std::vector<Bytes>{big, c});
        return;
    }

    SECTION("EBML lacing") {
        Bytes laced;
        put_u8(laced, 2);   // three frames
        put_vint(laced, 5); // size of a
        // Signed delta to b's size: 9 - 5 = +4, biased by 2^6 - 1 at width 1.
        put_vint_width(laced, static_cast<std::uint64_t>(4 + 63), 1);
        put_bytes(laced, a);
        put_bytes(laced, b);
        put_bytes(laced, c);

        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80 | 0x06, laced));
        put_element(clusters, kCluster, cluster);
    }

    SECTION("fixed-size lacing") {
        Bytes laced;
        put_u8(laced, 2);  // three frames, all 5 bytes
        put_bytes(laced, a);
        put_bytes(laced, frame_of(5, 0xB2));
        put_bytes(laced, frame_of(5, 0xC3));

        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80 | 0x04, laced));
        put_element(clusters, kCluster, cluster);

        Bytes file = ebml_header();
        Bytes segment;
        Bytes tracks;
        put_bytes(tracks, track_entry(TrackSpec{}));
        put_element(segment, kTracks, tracks);
        put_bytes(segment, clusters);
        put_element(file, kSegment, segment);

        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        REQUIRE(owned(out->frames) ==
                std::vector<Bytes>{a, frame_of(5, 0xB2), frame_of(5, 0xC3)});
        return;
    }

    Bytes file = ebml_header();
    Bytes segment;
    Bytes tracks;
    put_bytes(tracks, track_entry(TrackSpec{}));
    put_element(segment, kTracks, tracks);
    put_bytes(segment, clusters);
    put_element(file, kSegment, segment);

    const auto out = iclforge::containers::matroska::demux(file);
    REQUIRE(out.has_value());
    CHECK(owned(out->frames) == std::vector<Bytes>{a, b, c});
}

TEST_CASE("Matroska reads a BlockGroup-wrapped Block", "[matroska][reader]") {
    // The writer only emits SimpleBlock; a muxer that wants to carry a
    // BlockDuration has to use the BlockGroup form instead, and plenty do.
    const Bytes frame = frame_of(256, 0x5A);

    Bytes group;
    put_element(group, kBlock, block_payload(1, 0, 0x00, frame));
    put_uint_element(group, 0x9B, 32);  // BlockDuration, an element to skip past

    Bytes cluster;
    put_uint_element(cluster, kClusterTimestamp, 0);
    put_element(cluster, kBlockGroup, group);

    Bytes file = ebml_header();
    Bytes segment;
    Bytes tracks;
    put_bytes(tracks, track_entry(TrackSpec{}));
    put_element(segment, kTracks, tracks);
    put_element(segment, kCluster, cluster);
    put_element(file, kSegment, segment);

    const auto out = iclforge::containers::matroska::demux(file);
    REQUIRE(out.has_value());
    REQUIRE(out->frames.size() == 1);
    CHECK(owned(out->frames)[0] == frame);
}

TEST_CASE("Matroska gives a track's codec delay as stored, and every frame", "[matroska][reader]") {
    const Bytes frame = frame_of(256, 0x5A);
    const auto file_with = [&](std::optional<std::uint64_t> delay) {
        Bytes tracks;
        put_bytes(tracks, track_entry(TrackSpec{.codec_delay_ns = delay}));
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80, frame));
        Bytes segment;
        put_element(segment, kTracks, tracks);
        put_element(segment, kCluster, cluster);
        Bytes file = ebml_header();
        put_element(file, kSegment, segment);
        return file;
    };

    const Bytes delayed = file_with(5'333'333);
    const auto out = iclforge::containers::matroska::demux(delayed);
    REQUIRE(out.has_value());
    CHECK(out->track.codec_delay_ns == 5'333'333);
    CHECK(owned(out->frames) == std::vector<Bytes>{frame});

    const Bytes plain = file_with(std::nullopt);
    const auto none = iclforge::containers::matroska::demux(plain);
    REQUIRE(none.has_value());
    CHECK(none->track.codec_delay_ns == 0);
}

TEST_CASE("Matroska track selection picks the audio AC-3 track", "[matroska][reader]") {
    // Track 1 is video, track 2 is a subtitle codec on an audio track type,
    // track 3 is the E-AC-3 one. Only the last is auto-selectable, and its
    // blocks are the only ones that come out.
    Bytes tracks;
    put_bytes(tracks, track_entry(TrackSpec{.number = 1, .type = 1, .codec_id = "V_MPEG4/ISO/AVC"}));
    put_bytes(tracks, track_entry(TrackSpec{.number = 2, .type = 2, .codec_id = "A_AAC"}));
    put_bytes(tracks,
              track_entry(TrackSpec{.number = 3, .type = 2, .codec_id = "A_EAC3", .channels = 8}));

    const Bytes wanted = frame_of(200, 0x33);
    Bytes cluster;
    put_uint_element(cluster, kClusterTimestamp, 0);
    put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80, frame_of(50, 0x11)));
    put_element(cluster, kSimpleBlock, block_payload(2, 0, 0x80, frame_of(50, 0x22)));
    put_element(cluster, kSimpleBlock, block_payload(3, 0, 0x80, wanted));

    Bytes file = ebml_header();
    Bytes segment;
    put_element(segment, kTracks, tracks);
    put_element(segment, kCluster, cluster);
    put_element(file, kSegment, segment);

    SECTION("auto-selection takes the E-AC-3 track and nothing else") {
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.track_number == 3);
        CHECK(out->track.channels == 8);
        REQUIRE(out->frames.size() == 1);
        CHECK(owned(out->frames)[0] == wanted);
    }

    SECTION("an explicit track number overrides the codec filter") {
        const auto out = iclforge::containers::matroska::demux(
            file, iclforge::containers::matroska::ReadOptions{.track_number = 2});
        REQUIRE(out.has_value());
        CHECK(out->track.codec_id == "A_AAC");
        REQUIRE(out->frames.size() == 1);
        CHECK(owned(out->frames)[0] == frame_of(50, 0x22));
    }

    SECTION("a track number nothing matches is kNoAudioTrack") {
        const auto out = iclforge::containers::matroska::demux(
            file, iclforge::containers::matroska::ReadOptions{.track_number = 99});
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kNoAudioTrack);
    }
}

TEST_CASE("Matroska lists the tracks it does not read, by type, codec and language",
          "[matroska][reader][skipped]") {
    // What a karaoke video rip holds beside its Dolby audio: the picture, a second audio track, a
    // text subtitle track, a bitmap subtitle track and a track of a type this reader has no
    // name for.
    Bytes tracks;
    put_bytes(tracks, track_entry(TrackSpec{.number = 1, .type = 1, .codec_id = "V_MPEG4/ISO/AVC"}));
    put_bytes(tracks, track_entry(TrackSpec{.number = 2, .type = 2, .codec_id = "A_AAC"}));
    put_bytes(tracks, track_entry(TrackSpec{.number = 3, .type = 2, .codec_id = "A_EAC3"}));
    put_bytes(tracks, track_entry(TrackSpec{.number = 4, .type = 17, .codec_id = "S_TEXT/UTF8",
                                            .language = "fre"}));
    put_bytes(tracks, track_entry(TrackSpec{.number = 5, .type = 17, .codec_id = "S_VOBSUB",
                                            .language = "jpn"}));
    put_bytes(tracks, track_entry(TrackSpec{.number = 6, .type = 33, .codec_id = "D_WEBVTT/METADATA"}));

    Bytes cluster;
    put_uint_element(cluster, kClusterTimestamp, 0);
    put_element(cluster, kSimpleBlock, block_payload(3, 0, 0x80, frame_of(40, 0x33)));
    Bytes file = ebml_header();
    Bytes segment;
    put_element(segment, kTracks, tracks);
    put_element(segment, kCluster, cluster);
    put_element(file, kSegment, segment);

    using iclforge::containers::matroska::TrackKind;

    SECTION("the selected track is read and is not listed; every other track is, in file order") {
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.track_number == 3);
        REQUIRE(out->skipped.size() == 5);
        const auto& skipped = out->skipped;
        CHECK(skipped[0].track_number == 1);
        CHECK(skipped[0].kind == TrackKind::kVideo);
        CHECK(skipped[0].codec_id == "V_MPEG4/ISO/AVC");
        CHECK(skipped[1].track_number == 2);
        CHECK(skipped[1].kind == TrackKind::kAudio);
        CHECK(skipped[1].codec_id == "A_AAC");
        CHECK(skipped[2].track_number == 4);
        CHECK(skipped[2].kind == TrackKind::kText);
        CHECK(skipped[2].codec_id == "S_TEXT/UTF8");
        CHECK(skipped[2].language == "fre");
        CHECK(skipped[3].track_number == 5);
        CHECK(skipped[3].kind == TrackKind::kText);
        CHECK(skipped[3].codec_id == "S_VOBSUB");
        CHECK(skipped[4].track_number == 6);
        CHECK(skipped[4].kind == TrackKind::kOther);
    }

    SECTION("an explicit track number is read and not listed, and the one auto-selection would take is") {
        const auto out = iclforge::containers::matroska::demux(
            file, iclforge::containers::matroska::ReadOptions{.track_number = 2});
        REQUIRE(out.has_value());
        CHECK(out->track.track_number == 2);
        REQUIRE(out->skipped.size() == 5);
        bool has_two = false;
        bool has_three = false;
        for (const auto& track : out->skipped) {
            has_two = has_two || track.track_number == 2;
            has_three = has_three || track.track_number == 3;
        }
        CHECK_FALSE(has_two);
        CHECK(has_three);
    }

    SECTION("the streaming Reader reads the same file without an error") {
        const auto frames = read_in_chunks(file, 7);
        CHECK(frames.size() == 1);
    }

    CHECK(iclforge::containers::matroska::describe(TrackKind::kText) == "text");
}

TEST_CASE("Matroska lists no more than 64 skipped tracks, however many Tracks declares",
          "[matroska][reader][skipped]") {
    Bytes tracks;
    for (std::uint64_t number = 1; number <= 70; ++number) {
        put_bytes(tracks, track_entry(TrackSpec{.number = number, .type = 1, .codec_id = "V_VP9"}));
    }
    put_bytes(tracks, track_entry(TrackSpec{.number = 71, .type = 2, .codec_id = "A_AC3"}));
    Bytes cluster;
    put_uint_element(cluster, kClusterTimestamp, 0);
    put_element(cluster, kSimpleBlock, block_payload(71, 0, 0x80, frame_of(40, 0x33)));
    Bytes file = ebml_header();
    Bytes segment;
    put_element(segment, kTracks, tracks);
    put_element(segment, kCluster, cluster);
    put_element(file, kSegment, segment);

    const auto out = iclforge::containers::matroska::demux(file);
    REQUIRE(out.has_value());
    CHECK(out->track.track_number == 71);
    REQUIRE(out->skipped.size() == 64);
    CHECK(out->skipped.front().track_number == 1);
    CHECK(out->skipped.back().track_number == 64);
}

TEST_CASE("Matroska reads a 32-bit SamplingFrequency and a defaulted track", "[matroska][reader]") {
    SECTION("a float32 sample rate") {
        Bytes tracks;
        put_bytes(tracks, track_entry(TrackSpec{.sample_rate = 32000.0, .float32_rate = true}));
        Bytes file = ebml_header();
        Bytes segment;
        put_element(segment, kTracks, tracks);
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80, frame_of(8, 0x01)));
        put_element(segment, kCluster, cluster);
        put_element(file, kSegment, segment);

        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.sample_rate == 32000);
    }

    SECTION("an Audio element omitted entirely keeps Matroska's own defaults") {
        Bytes entry;
        put_uint_element(entry, kTrackNumber, 1);
        put_uint_element(entry, kTrackType, 2);
        put_string_element(entry, kCodecId, "A_AC3");
        Bytes tracks;
        put_element(tracks, kTrackEntry, entry);

        Bytes file = ebml_header();
        Bytes segment;
        put_element(segment, kTracks, tracks);
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80, frame_of(8, 0x01)));
        put_element(segment, kCluster, cluster);
        put_element(file, kSegment, segment);

        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.sample_rate == 8000);
        CHECK(out->track.channels == 1);
        CHECK(out->track.language == "und");
    }
}

TEST_CASE("Matroska skips elements it has no use for", "[matroska][reader]") {
    // A Cues index and an Attachment sit between the tracks and the audio in
    // any real file. Neither is ever buffered - the reader counts past them.
    Bytes file = ebml_header();
    Bytes segment;
    Bytes tracks;
    put_bytes(tracks, track_entry(TrackSpec{}));
    put_element(segment, kTracks, tracks);
    put_element(segment, kAttachments, frame_of(4096, 0xEE));
    put_element(segment, kCues, frame_of(2048, 0xCC));

    const Bytes frame = frame_of(128, 0x77);
    Bytes cluster;
    put_uint_element(cluster, kClusterTimestamp, 0);
    put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80, frame));
    put_element(segment, kCluster, cluster);
    put_element(file, kSegment, segment);

    const auto out = iclforge::containers::matroska::demux(file);
    REQUIRE(out.has_value());
    REQUIRE(out->frames.size() == 1);
    CHECK(owned(out->frames)[0] == frame);

    // And the same across chunk boundaries, where a skip spans pushes.
    CHECK(read_in_chunks(file, 100) == std::vector<Bytes>{frame});
}

TEST_CASE("Matroska reads an unknown-size Cluster ended by its sibling", "[matroska][reader]") {
    // A live muxer may leave the Cluster open too, not just the Segment.
    // Nothing declares where it ends; the next Segment-level id does.
    const Bytes first = frame_of(64, 0x01);
    const Bytes second = frame_of(64, 0x02);

    Bytes file = ebml_header();
    Bytes segment;
    Bytes tracks;
    put_bytes(tracks, track_entry(TrackSpec{}));
    put_element(segment, kTracks, tracks);

    put_id(segment, kCluster);
    put_vint_width(segment, (std::uint64_t{1} << 56) - 1, 8);  // unknown size
    put_uint_element(segment, kClusterTimestamp, 0);
    put_element(segment, kSimpleBlock, block_payload(1, 0, 0x80, first));

    put_id(segment, kCluster);
    put_vint_width(segment, (std::uint64_t{1} << 56) - 1, 8);
    put_uint_element(segment, kClusterTimestamp, 1000);
    put_element(segment, kSimpleBlock, block_payload(1, 0, 0x80, second));

    put_element(file, kSegment, segment);

    const auto out = iclforge::containers::matroska::demux(file);
    REQUIRE(out.has_value());
    CHECK(owned(out->frames) == std::vector<Bytes>{first, second});
    CHECK(read_in_chunks(file, 5) == std::vector<Bytes>{first, second});
}

TEST_CASE("Matroska truncated mid-cluster keeps the frames before the cut", "[matroska][reader]") {
    // How a live recording actually ends: the process stopped. Everything
    // written before the cut is real audio and is returned; only a cut
    // before the track was ever described has nothing to give back.
    const std::vector<Bytes> frames{frame_of(400, 0x11), frame_of(400, 0x22),
                                    frame_of(400, 0x33)};
    const auto complete = iclforge::containers::matroska::mux(
        iclforge::containers::matroska::AudioTrack{
            .codec_id = std::string{iclforge::containers::matroska::kCodecEac3},
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536,
            .language = "und"},
        views_of(frames), iclforge::containers::matroska::MuxOptions{.cluster_ms = 30});
    REQUIRE(complete.has_value());

    SECTION("cut after some frames") {
        const Bytes cut{complete->begin(), complete->end() - 300};
        const auto out = iclforge::containers::matroska::demux(cut);
        REQUIRE(out.has_value());
        CHECK(out->frames.size() < frames.size());
        for (std::size_t i = 0; i < out->frames.size(); ++i) {
            CHECK(owned(out->frames)[i] == frames[i]);
        }
    }

    SECTION("cut before the track is described") {
        const Bytes cut{complete->begin(), complete->begin() + 30};
        const auto out = iclforge::containers::matroska::demux(cut);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kTruncated);
    }
}

TEST_CASE("Matroska refuses what is not Matroska", "[matroska][reader]") {
    SECTION("empty input") {
        const auto out = iclforge::containers::matroska::demux({});
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kNotMatroska);
    }

    SECTION("an MP4 file's ftyp") {
        const Bytes ftyp{std::byte{0}, std::byte{0},   std::byte{0},   std::byte{0x18},
                         std::byte{'f'}, std::byte{'t'}, std::byte{'y'}, std::byte{'p'}};
        const auto out = iclforge::containers::matroska::demux(ftyp);
        REQUIRE_FALSE(out.has_value());
        // A leading 0x00 has no EBML id marker at all.
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kMalformed);
    }

    SECTION("a valid element that is not the EBML header") {
        Bytes file;
        put_element(file, kSegment, {});
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kNotMatroska);
    }

    SECTION("an EBML header but no tracks") {
        const auto file = ebml_header();
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kTruncated);
    }

    SECTION("tracks that hold nothing selectable") {
        Bytes tracks;
        put_bytes(tracks, track_entry(TrackSpec{.type = 1, .codec_id = "V_VP9"}));
        Bytes file = ebml_header();
        Bytes segment;
        put_element(segment, kTracks, tracks);
        put_element(file, kSegment, segment);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kNoAudioTrack);
    }
}

TEST_CASE("Matroska rejects malformed and hostile layouts", "[matroska][reader]") {
    const auto with_cluster = [](const Bytes& cluster_body) {
        Bytes file = ebml_header();
        Bytes segment;
        Bytes tracks;
        put_bytes(tracks, track_entry(TrackSpec{}));
        put_element(segment, kTracks, tracks);
        put_element(segment, kCluster, cluster_body);
        put_element(file, kSegment, segment);
        return file;
    };

    SECTION("a Xiph lace whose declared sizes overrun the block") {
        Bytes laced;
        put_u8(laced, 1);    // two frames
        put_u8(laced, 200);  // but only 10 bytes follow
        put_bytes(laced, frame_of(10, 0xFF));
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80 | 0x02, laced));
        const auto out = iclforge::containers::matroska::demux(with_cluster(cluster));
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kMalformed);
    }

    SECTION("a fixed-size lace that does not divide evenly") {
        Bytes laced;
        put_u8(laced, 2);  // three frames out of 10 bytes
        put_bytes(laced, frame_of(10, 0xFF));
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80 | 0x04, laced));
        const auto out = iclforge::containers::matroska::demux(with_cluster(cluster));
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kMalformed);
    }

    SECTION("an EBML lace whose delta drives a size negative") {
        Bytes laced;
        put_u8(laced, 2);    // three frames
        put_vint(laced, 4);  // first is 4 bytes
        put_vint_width(laced, 0, 1);  // delta of -63, taking the next size below zero
        put_bytes(laced, frame_of(20, 0xFF));
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80 | 0x06, laced));
        const auto out = iclforge::containers::matroska::demux(with_cluster(cluster));
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kMalformed);
    }

    SECTION("a block too short to hold its own header") {
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, frame_of(2, 0x81));
        const auto out = iclforge::containers::matroska::demux(with_cluster(cluster));
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kMalformed);
    }

    SECTION("a wanted leaf claiming more bytes than the limit allows") {
        Bytes file = ebml_header();
        Bytes segment;
        Bytes tracks;
        put_bytes(tracks, track_entry(TrackSpec{}));
        put_element(segment, kTracks, tracks);
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        // A SimpleBlock header declaring 4 GiB, with nothing behind it.
        put_id(cluster, kSimpleBlock);
        put_vint(cluster, 4ULL << 30);
        put_element(segment, kCluster, cluster);
        put_element(file, kSegment, segment);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kLimitExceeded);
    }

    SECTION("nesting past max_depth") {
        Bytes file = ebml_header();
        // BlockGroup is a descended master, so a stack of them is the
        // cheapest way for an input to ask for unbounded depth.
        Bytes inner;
        for (int i = 0; i < 40; ++i) {
            Bytes wrapped;
            put_element(wrapped, kBlockGroup, inner);
            inner = wrapped;
        }
        Bytes segment;
        Bytes tracks;
        put_bytes(tracks, track_entry(TrackSpec{}));
        put_element(segment, kTracks, tracks);
        put_element(segment, kCluster, inner);
        put_element(file, kSegment, segment);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kLimitExceeded);
    }

    SECTION("an unknown size on an element that may not have one") {
        Bytes file = ebml_header();
        Bytes segment;
        put_id(segment, kTracks);
        put_vint_width(segment, (std::uint64_t{1} << 56) - 1, 8);
        put_element(file, kSegment, segment);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kMalformed);
    }

    SECTION("a Channels value no layout could mean") {
        Bytes audio;
        put_uint_element(audio, kChannels, 100000);
        Bytes entry;
        put_uint_element(entry, kTrackNumber, 1);
        put_uint_element(entry, kTrackType, 2);
        put_string_element(entry, kCodecId, "A_EAC3");
        put_element(entry, kAudio, audio);
        Bytes tracks;
        put_element(tracks, kTrackEntry, entry);
        Bytes file = ebml_header();
        Bytes segment;
        put_element(segment, kTracks, tracks);
        put_element(file, kSegment, segment);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kMalformed);
    }
}

TEST_CASE("Matroska describe() names every demux error", "[matroska][reader]") {
    for (const auto error : {iclforge::containers::matroska::DemuxError::kNotMatroska,
                             iclforge::containers::matroska::DemuxError::kTruncated,
                             iclforge::containers::matroska::DemuxError::kMalformed,
                             iclforge::containers::matroska::DemuxError::kNoAudioTrack,
                             iclforge::containers::matroska::DemuxError::kLimitExceeded,
                             iclforge::containers::matroska::DemuxError::kEncryptedTrack,
                             iclforge::containers::matroska::DemuxError::kCompressedTrack,
                             iclforge::containers::matroska::DemuxError::kMissingKey,
                             iclforge::containers::matroska::DemuxError::kWrongKey,
                             iclforge::containers::matroska::DemuxError::kUnsupportedEncryption}) {
        CHECK_FALSE(iclforge::containers::matroska::describe(error).empty());
        CHECK(iclforge::containers::matroska::describe(error) != "unknown error");
    }
}

namespace {

// A file of `tracks`, one cluster holding one block per entry of `blocks` (track, frame).
Bytes file_of(const std::vector<TrackSpec>& tracks,
              const std::vector<std::pair<std::uint64_t, Bytes>>& blocks) {
    Bytes track_entries;
    for (const auto& track : tracks) {
        put_bytes(track_entries, track_entry(track));
    }
    Bytes cluster;
    put_uint_element(cluster, kClusterTimestamp, 0);
    for (const auto& [number, frame] : blocks) {
        put_element(cluster, kSimpleBlock, block_payload(number, 0, 0x80, frame));
    }
    Bytes segment;
    put_element(segment, kTracks, track_entries);
    put_element(segment, kCluster, cluster);
    Bytes file = ebml_header();
    put_element(file, kSegment, segment);
    return file;
}

}  // namespace

TEST_CASE("Matroska refuses an audio track that declares ContentEncryption",
          "[matroska][reader][encrypted]") {
    using iclforge::containers::matroska::DemuxError;
    using iclforge::containers::matroska::ReadOptions;
    // Nothing else in the entry marks its frames as ciphertext, so a reader that ignored
    // ContentEncodings handed them back as audio with exit code 0 (audit M11, G4).
    const std::vector<std::pair<std::uint64_t, Bytes>> blocks{{1, frame_of(64, 0xEE)},
                                                              {1, frame_of(64, 0xEF)}};

    SECTION("the only audio track is encrypted") {
        const auto file = file_of({TrackSpec{.encrypted = true}}, blocks);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == DemuxError::kEncryptedTrack);

        // The streaming Reader reaches the same verdict, and delivers no frame on the way.
        iclforge::containers::matroska::Reader reader{};
        std::size_t delivered = 0;
        const auto sink = [&delivered](std::span<const std::byte>) { ++delivered; };
        for (std::size_t offset = 0; offset < file.size(); offset += 5) {
            const auto take = std::min<std::size_t>(5, file.size() - offset);
            REQUIRE(reader.push(std::span<const std::byte>{file}.subspan(offset, take), sink)
                        .has_value());
        }
        const auto done = reader.finish();
        REQUIRE_FALSE(done.has_value());
        CHECK(done.error() == DemuxError::kEncryptedTrack);
        CHECK(delivered == 0);
        CHECK_FALSE(reader.track_found());
    }

    SECTION("naming the encrypted track is a refusal, naming an absent one is not") {
        const auto file = file_of({TrackSpec{.encrypted = true}}, blocks);
        const auto named =
            iclforge::containers::matroska::demux(file, ReadOptions{.track_number = 1});
        REQUIRE_FALSE(named.has_value());
        CHECK(named.error() == DemuxError::kEncryptedTrack);
        const auto absent =
            iclforge::containers::matroska::demux(file, ReadOptions{.track_number = 7});
        REQUIRE_FALSE(absent.has_value());
        CHECK(absent.error() == DemuxError::kNoAudioTrack);
    }

    SECTION("a clear audio track beside it is read, and the encrypted one is listed") {
        const auto file =
            file_of({TrackSpec{.number = 1, .encrypted = true},
                     TrackSpec{.number = 2, .codec_id = "A_AC3", .channels = 2}},
                    {{1, frame_of(64, 0xEE)}, {2, frame_of(32, 0x21)}, {2, frame_of(32, 0x22)}});
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.track_number == 2);
        CHECK(owned(out->frames) == std::vector<Bytes>{frame_of(32, 0x21), frame_of(32, 0x22)});
        REQUIRE(out->skipped.size() == 1);
        CHECK(out->skipped[0].track_number == 1);
        // The encrypted track is still one the caller can ask for by number, and is refused.
        const auto named =
            iclforge::containers::matroska::demux(file, ReadOptions{.track_number = 1});
        REQUIRE_FALSE(named.has_value());
        CHECK(named.error() == DemuxError::kEncryptedTrack);
    }

    SECTION("an encrypted track of another codec is not this reader's to name") {
        const auto file = file_of({TrackSpec{.codec_id = "A_AAC", .encrypted = true}}, blocks);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == DemuxError::kNoAudioTrack);
    }
}

namespace {

// zlib streams of the data unpacked_data() names, from zlib 1.x by way of Python: one for each kind
// of block in RFC 1951 section 3.2.3, one whose copies reach back 30,200 bytes and run 258 at a
// time, and one of several blocks with an empty stored one between them.
constexpr std::string_view kStored =
    "7801013C00C3FFC67E816B4BFBE2FB54F6BDDF7C1CE18701BF31DE56720F4767668759AA883C59EA56137BD2"
    "85A1D83C54552F37AE655BDA027998CCE31A768E5FD999C5FD1E7D";
constexpr std::string_view kFixed =
    "7801636064666264666064620692CC40C4C404E2313032308165981840C24C40014606066646064620868831"
    "3003000B78005D";
constexpr std::string_view kDynamic =
    "78DA15503712004108C288E2FFFF7B7B163630A48B9DCE8D6169D77226F23083862D6E5DA1DB9BDA292BDBC8"
    "4DAB474996E763397C8BD142BACABCBD9B1528E9A19C104CF104906A6664712A57B634BBC07023AA6E301E76"
    "7A4A712CBC939CA2F0B3EEB9CBB5158BC2E89EAF37570D4DC2E8A6CA60A763BAD0445E4CEAAE391DAC465159"
    "EDCAB0111F5750A28C86DE89BE5F799F3BD6A2C7FD82E6D6DAE419E00FB17C7BB4F8C7DBF679A1D5B6E6F53A"
    "E305B137D4557046E0A13D70FD0ABEDFF172F3AD8631E11F0D7FD5649FFBF38909FB008C5A0826";
constexpr std::string_view kFar =
    "78DAEDDDDB8DC3300C04403E70FDB79CA56AC8FD0433311C99A4564905EED9DD9A9EEDEECD6DABF35029DFD7"
    "4EA53F35D32965EC169556A57B9FAC6EB4BB6E77CDBBFAF2329D98990BACC9A6AC2E27C31772F16FC7F65E75"
    "DED993665A7B1BA65EF18DA67A0989BA9FF0923274A7E79CFC81140000000000000000000000000000000000"
    "000000000000000000000000BEA37FE4BDAF7FF00F3E0A0C0E3F";
constexpr std::string_view kTwoBlocks =
    "78DA1C8D5B0A00400802CBD4BCFF8937163F041FCC5A39B9C7020A62776596A75E4D88F0DC28D9448F4622FC"
    "FB4EC1C541CCA10B69449B9A7674BB2EC02306C2269B65ADFAA23B4E923AB89A57EC516BC1A3ED030000FFFF"
    "1D8CC11103410CC2580386FE2B3E274F344806C68359C44532FBE4CA23064299D6736C22D67A1ABB8D068FD4"
    "6A4165DAB5825DEF89F9C195FA17D0C7CB49DEABD8209FE183F702789D2B56BD61BE58FA00FAC904F5";

// Bytes below `values` from a linear congruential generator (C's example rand).
Bytes noise(std::size_t count, std::uint32_t seed, std::uint32_t values) {
    Bytes out;
    std::uint32_t x = seed;
    for (std::size_t i = 0; i < count; ++i) {
        x = (x * 1103515245U + 12345U) & 0x7FFFFFFFU;
        put_u8(out, static_cast<std::uint8_t>((x >> 16U) % values));
    }
    return out;
}

Bytes from_hex(std::string_view hex) {
    Bytes out;
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'A' + 10; };
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        put_u8(out, static_cast<std::uint8_t>(digit(hex[i]) * 16 + digit(hex[i + 1])));
    }
    return out;
}

struct Packed {
    std::string_view name;
    std::string_view hex;
    Bytes data;
};

std::vector<Packed> packed_frames() {
    Bytes far = noise(200, 4, 4);
    far.resize(far.size() + 30'000);
    put_bytes(far, noise(200, 4, 4));
    far.insert(far.end(), 600, std::byte{0x05});
    return {{"stored", kStored, noise(60, 1, 256)},
            {"fixed codes", kFixed, noise(60, 2, 4)},
            {"dynamic codes", kDynamic, noise(400, 3, 12)},
            {"far copies", kFar, far},
            {"two blocks", kTwoBlocks, noise(300, 5, 9)}};
}

// The verdict of the streaming Reader over `file`, in chunks of 7 bytes.
std::expected<std::vector<Bytes>, iclforge::containers::matroska::DemuxError> stream(
    const Bytes& file) {
    iclforge::containers::matroska::Reader reader{};
    std::vector<Bytes> got;
    const auto sink = [&got](std::span<const std::byte> frame) {
        got.emplace_back(frame.begin(), frame.end());
    };
    for (std::size_t offset = 0; offset < file.size(); offset += 7) {
        const auto take = std::min<std::size_t>(7, file.size() - offset);
        const auto pushed =
            reader.push(std::span<const std::byte>{file}.subspan(offset, take), sink);
        if (!pushed.has_value()) {
            return std::unexpected(pushed.error());
        }
    }
    if (const auto done = reader.finish(); !done.has_value()) {
        return std::unexpected(done.error());
    }
    return got;
}

}  // namespace

TEST_CASE("Matroska puts back the bytes that header stripping left off every frame",
          "[matroska][reader][compressed]") {
    using iclforge::containers::matroska::Compression;
    // mkvmerge's own choice for AC-3 for some years: the syncword.
    const Bytes syncword{std::byte{0x0B}, std::byte{0x77}};
    const auto whole = [&](std::size_t size, std::uint8_t fill) {
        Bytes frame = syncword;
        put_bytes(frame, frame_of(size, fill));
        return frame;
    };
    const std::vector<Bytes> expected{whole(62, 0xEE), whole(62, 0xEF), whole(62, 0xF0)};

    for (const std::uint64_t scope : {0U, 1U, 3U}) {
        INFO("ContentEncodingScope " << scope << " (0: left out)");
        const TrackSpec track{.codec_id = "A_AC3",
                              .compressed = 1,
                              .comp_settings = syncword,
                              .encoding_scope = scope};
        // A block of one frame and a block of two in a lace, which strips each frame in it.
        Bytes laced;
        put_u8(laced, 1);
        put_bytes(laced, frame_of(62, 0xEF));
        put_bytes(laced, frame_of(62, 0xF0));
        Bytes cluster;
        put_uint_element(cluster, kClusterTimestamp, 0);
        put_element(cluster, kSimpleBlock, block_payload(1, 0, 0x80, frame_of(62, 0xEE)));
        put_element(cluster, kSimpleBlock, block_payload(1, 32, 0x84, laced));
        Bytes segment;
        put_element(segment, kTracks, track_entry(track));
        put_element(segment, kCluster, cluster);
        Bytes file = ebml_header();
        put_element(file, kSegment, segment);

        auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.compression == Compression::kHeaderStripping);
        CHECK(owned(out->frames) == expected);
        // The frames stay good when the result is moved and the file has gone.
        file.assign(file.size(), std::byte{0});
        const auto moved = std::move(*out);
        CHECK(owned(moved.frames) == expected);
    }

    // With no ContentCompSettings nothing was left off.
    const auto bare = iclforge::containers::matroska::demux(
        file_of({TrackSpec{.compressed = 1}}, {{1, frame_of(62, 0xEE)}}));
    REQUIRE(bare.has_value());
    CHECK(owned(bare->frames) == std::vector<Bytes>{frame_of(62, 0xEE)});
}

TEST_CASE("Matroska unpacks frames that zlib packed", "[matroska][reader][compressed]") {
    using iclforge::containers::matroska::Compression;
    std::vector<std::pair<std::uint64_t, Bytes>> blocks;
    std::vector<Bytes> expected;
    for (const Packed& frame : packed_frames()) {
        blocks.emplace_back(1, from_hex(frame.hex));
        expected.push_back(frame.data);
    }
    // ContentCompAlgo 0, by the element or by its default.
    for (const std::optional<std::uint64_t> algo : {std::optional<std::uint64_t>{0}, {}}) {
        const auto file = file_of({TrackSpec{.compressed = 1, .comp_algo = algo}}, blocks);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.compression == Compression::kZlib);
        CHECK(owned(out->frames) == expected);
        const auto streamed = stream(file);
        REQUIRE(streamed.has_value());
        CHECK(*streamed == expected);

        // The offsets are those of the bytes in the file.
        iclforge::containers::matroska::Reader reader{};
        std::size_t index = 0;
        REQUIRE(reader
                    .push_at(file,
                             [&](std::span<const std::byte> frame, std::uint64_t at) {
                                 REQUIRE(index < blocks.size());
                                 CHECK(Bytes(frame.begin(), frame.end()) == expected[index]);
                                 const Bytes& stored = blocks[index++].second;
                                 REQUIRE(at + stored.size() <= file.size());
                                 CHECK(std::equal(stored.begin(), stored.end(),
                                                  file.begin() + static_cast<std::ptrdiff_t>(at)));
                             })
                    .has_value());
        CHECK(index == blocks.size());
    }
}

TEST_CASE("Matroska refuses a zlib frame that is damaged or too long",
          "[matroska][reader][compressed]") {
    using iclforge::containers::matroska::DemuxError;
    using iclforge::containers::matroska::ReadOptions;
    const TrackSpec zlib{.compressed = 1, .comp_algo = 0};
    for (const Packed& frame : packed_frames()) {
        CAPTURE(frame.name);
        const Bytes good = from_hex(frame.hex);
        // Cut anywhere, and with any byte changed: the check value or the format finds it.
        for (std::size_t at = 0; at < good.size(); ++at) {
            CAPTURE(at);
            const Bytes cut(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(at));
            const auto short_one =
                iclforge::containers::matroska::demux(file_of({zlib}, {{1, cut}}));
            REQUIRE_FALSE(short_one.has_value());
            CHECK(short_one.error() == DemuxError::kMalformed);
            Bytes bad = good;
            bad[at] ^= std::byte{0x41};
            const auto damaged = iclforge::containers::matroska::demux(file_of({zlib}, {{1, bad}}));
            // A changed byte that gives the same data is no damage (a bit no code uses).
            if (damaged.has_value()) {
                CHECK(owned(damaged->frames) == std::vector<Bytes>{frame.data});
            } else {
                CHECK(damaged.error() == DemuxError::kMalformed);
            }
        }
    }

    // max_element_bytes is what a frame may unpack to, and max_unpacked_bytes all of them.
    const auto frames = packed_frames();
    const Bytes far = from_hex(frames[3].hex);
    const std::uint64_t size = frames[3].data.size();
    const auto file = file_of({zlib}, {{1, far}, {1, far}});
    for (const std::uint64_t limit : {size, size - 1, size - 600, std::uint64_t{190}}) {
        CAPTURE(limit);
        const auto out =
            iclforge::containers::matroska::demux(file, ReadOptions{.max_element_bytes = limit});
        CHECK(out.has_value() == (limit >= size));
        if (!out.has_value()) {
            CHECK(out.error() == DemuxError::kLimitExceeded);
        }
    }
    CHECK(iclforge::containers::matroska::demux(file, ReadOptions{.max_unpacked_bytes = 2 * size})
              .has_value());
    const auto over = iclforge::containers::matroska::demux(
        file, ReadOptions{.max_unpacked_bytes = 2 * size - 1});
    REQUIRE_FALSE(over.has_value());
    CHECK(over.error() == DemuxError::kLimitExceeded);
}

TEST_CASE("Matroska refuses a track compressed in a way it does not undo",
          "[matroska][reader][compressed]") {
    using iclforge::containers::matroska::DemuxError;
    using iclforge::containers::matroska::ReadOptions;
    const std::vector<std::pair<std::uint64_t, Bytes>> blocks{{1, frame_of(62, 0xEE)},
                                                              {1, frame_of(62, 0xEF)}};

    SECTION("bzip2, LZO, Zstandard, twice over, or a header longer than any frames share") {
        for (const TrackSpec& track :
             {TrackSpec{.compressed = 1, .comp_algo = 1},
              TrackSpec{.compressed = 1, .comp_algo = 2},
              TrackSpec{.compressed = 1, .comp_algo = 4},
              TrackSpec{.compressed = 2, .comp_algo = 0},
              TrackSpec{.compressed = 1, .comp_settings = frame_of(1025, 0x0B)}}) {
            const auto file = file_of({track}, blocks);
            const auto out = iclforge::containers::matroska::demux(file);
            REQUIRE_FALSE(out.has_value());
            CHECK(out.error() == DemuxError::kCompressedTrack);
            const auto named =
                iclforge::containers::matroska::demux(file, ReadOptions{.track_number = 1});
            REQUIRE_FALSE(named.has_value());
            CHECK(named.error() == DemuxError::kCompressedTrack);
        }
    }

    SECTION("compression of the CodecPrivate alone leaves the frames as they are") {
        const auto file = file_of({TrackSpec{.compressed = 1, .encoding_scope = 2}}, blocks);
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(owned(out->frames) == std::vector<Bytes>{frame_of(62, 0xEE), frame_of(62, 0xEF)});
    }

    SECTION("a plain audio track beside it is read, with nothing of the other's put on it") {
        const auto file = file_of({TrackSpec{.number = 1, .compressed = 1, .comp_algo = 1},
                                   TrackSpec{.number = 3,
                                             .codec_id = "A_AAC",
                                             .compressed = 1,
                                             .comp_settings = frame_of(4, 0x77)},
                                   TrackSpec{.number = 2, .codec_id = "A_AC3", .channels = 2}},
                                  {{1, frame_of(62, 0xEE)}, {2, frame_of(32, 0x21)}});
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.track_number == 2);
        CHECK(owned(out->frames) == std::vector<Bytes>{frame_of(32, 0x21)});
        REQUIRE(out->skipped.size() == 2);
        CHECK(out->skipped[0].track_number == 1);
    }
}

TEST_CASE("Matroska selects AC-3 by its older names, and MLP", "[matroska][reader]") {
    using iclforge::containers::matroska::AutoSelect;
    using iclforge::containers::matroska::DemuxError;
    using iclforge::containers::matroska::ReadOptions;
    struct Case {
        std::string codec_id;
        AutoSelect without;
    };
    for (const Case& c : {Case{"A_AC3/BSID9", {.ac3 = false}}, Case{"A_AC3/BSID10", {.ac3 = false}},
                          Case{"A_MLP", {.truehd = false}}}) {
        CAPTURE(c.codec_id);
        const auto file = file_of({TrackSpec{.codec_id = c.codec_id}}, {{1, frame_of(62, 0xEE)}});
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.codec_id == c.codec_id);
        CHECK(owned(out->frames) == std::vector<Bytes>{frame_of(62, 0xEE)});
        const auto passed_over =
            iclforge::containers::matroska::demux(file, ReadOptions{.auto_select = c.without});
        REQUIRE_FALSE(passed_over.has_value());
        CHECK(passed_over.error() == DemuxError::kNoAudioTrack);
    }
}

// A Blu-ray remux has TrueHD first and AC-3 or E-AC-3 after it. Auto-selection takes the first
// track of a codec it reads; AutoSelect lets a caller that cannot use one of them have the next.
TEST_CASE("Matroska auto-selection passes over a codec that ReadOptions::auto_select leaves out",
          "[matroska][reader][truehd]") {
    using iclforge::containers::matroska::AutoSelect;
    using iclforge::containers::matroska::ReadOptions;
    const Bytes truehd_frame = frame_of(80, 0x31);
    const Bytes eac3_frame = frame_of(120, 0x32);
    const auto file = file_of({TrackSpec{.number = 1, .codec_id = "A_TRUEHD", .channels = 8},
                               TrackSpec{.number = 2, .codec_id = "A_EAC3", .channels = 6}},
                              {{1, truehd_frame}, {2, eac3_frame}, {1, truehd_frame}});

    SECTION("by default the first track is taken, TrueHD, as it was") {
        const auto out = iclforge::containers::matroska::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->track.track_number == 1);
        CHECK(out->track.codec_id == "A_TRUEHD");
        CHECK(out->frames.size() == 2);
    }

    SECTION("without TrueHD the E-AC-3 track after it is taken, and the other is listed") {
        const auto out = iclforge::containers::matroska::demux(
            file, ReadOptions{.auto_select = AutoSelect{.truehd = false}});
        REQUIRE(out.has_value());
        CHECK(out->track.track_number == 2);
        CHECK(out->track.codec_id == "A_EAC3");
        CHECK(owned(out->frames) == std::vector<Bytes>{eac3_frame});
        REQUIRE(out->skipped.size() == 1);
        CHECK(out->skipped[0].track_number == 1);
        CHECK(out->skipped[0].kind == iclforge::containers::matroska::TrackKind::kAudio);
        CHECK(out->skipped[0].codec_id == "A_TRUEHD");

        // The streaming reader makes the same choice.
        CHECK(read_in_chunks(file, 7, ReadOptions{.auto_select = AutoSelect{.truehd = false}}) ==
              std::vector<Bytes>{eac3_frame});
    }

    SECTION("without E-AC-3 the first track stays the one taken") {
        const auto out = iclforge::containers::matroska::demux(
            file, ReadOptions{.auto_select = AutoSelect{.eac3 = false}});
        REQUIRE(out.has_value());
        CHECK(out->track.track_number == 1);
    }

    SECTION("with nothing left to take there is no audio track") {
        const auto out = iclforge::containers::matroska::demux(
            file, ReadOptions{.auto_select = AutoSelect{.eac3 = false, .truehd = false}});
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::matroska::DemuxError::kNoAudioTrack);
    }

    SECTION("naming a track number is not narrowed by it") {
        const auto out = iclforge::containers::matroska::demux(
            file, ReadOptions{.track_number = 1, .auto_select = AutoSelect{.truehd = false}});
        REQUIRE(out.has_value());
        CHECK(out->track.codec_id == "A_TRUEHD");
    }
}
