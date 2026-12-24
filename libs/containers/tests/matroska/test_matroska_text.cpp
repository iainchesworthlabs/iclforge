#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/containers/matroska/text.hpp"

// libs/containers/src/matroska/text.cpp: the text tracks of a Matroska file. The files are laid out
// here by hand, so that the elements a text track needs (BlockGroup, BlockDuration, CodecPrivate) are
// ones this library's own writer had no part in.

namespace {

namespace matroska = iclforge::containers::matroska;
using iclforge::containers::ReadAt;
using iclforge::containers::TextTrack;

using Bytes = std::vector<std::byte>;

void put(Bytes& out, std::uint64_t value, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) {
        out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFFU));
    }
}

// An element, its size in the 8-byte form. `unknown` writes the reserved size of a live recording.
Bytes element(std::uint32_t id, const Bytes& body, bool unknown = false) {
    Bytes out;
    put(out, id, id > 0xFFFFFF ? 4 : (id > 0xFFFF ? 3 : (id > 0xFF ? 2 : 1)));
    put(out, unknown ? 0x01FFFFFFFFFFFFFFULL : (std::uint64_t{1} << 56) | body.size(), 8);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}
Bytes number(std::uint32_t id, std::uint64_t value, int bytes = 2) {
    Bytes body;
    put(body, value, bytes);
    return element(id, body);
}
Bytes string(std::uint32_t id, std::string_view text) {
    Bytes body;
    for (const char c : text) {
        body.push_back(static_cast<std::byte>(c));
    }
    return element(id, body);
}
Bytes join(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& part : parts) {
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}
// A block's payload: track, relative time, flags, data.
Bytes block(std::uint32_t id, std::uint8_t track, std::int16_t time, std::string_view data) {
    Bytes body;
    put(body, 0x80U | track, 1);
    put(body, static_cast<std::uint16_t>(time), 2);
    put(body, 0, 1);
    for (const char c : data) {
        body.push_back(static_cast<std::byte>(c));
    }
    return element(id, body);
}

Bytes track(int id, int type, std::string_view codec, const Bytes& more = {}) {
    return element(0xAE, join({number(0xD7, static_cast<std::uint64_t>(id)),
                               number(0x83, static_cast<std::uint64_t>(type)), string(0x86, codec), more}));
}

ReadAt reader(const Bytes& file, std::uint64_t* read_bytes = nullptr) {
    return [&file, read_bytes](std::uint64_t at, std::span<std::byte> out) -> std::size_t {
        if (at >= file.size()) {
            return 0;
        }
        const std::size_t count = std::min<std::size_t>(out.size(), file.size() - at);
        std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(at), count, out.begin());
        if (read_bytes != nullptr) {
            *read_bytes += count;
        }
        return count;
    };
}

std::string text(const Bytes& bytes) {
    std::string out;
    for (const std::byte b : bytes) {
        out.push_back(static_cast<char>(b));
    }
    return out;
}

// A second of audio in one block, which is what lies between the cues of a real file.
const std::string kAudio(200'000, 'a');

// `live` is a file written as it is recorded: the Segment and the Clusters have no size.
Bytes song(bool live) {
    const Bytes header = element(0x1A45DFA3, string(0x4282, "matroska"));
    const Bytes info = element(0x1549A966, number(0x2AD7B1, 500'000, 4));  // half a millisecond
    const Bytes tracks =
        element(0x1654AE6B,
                join({track(1, 2, "A_AC3"),
                      track(2, 17, "S_TEXT/ASS",
                            join({string(0x63A2, "[Script Info]"), string(0x22B59C, "eng")})),
                      // Blocks compressed with bzip2 (ContentCompAlgo 1) are not text.
                      track(3, 17, "S_TEXT/UTF8",
                            element(0x6D80, element(0x6240, element(0x5034, number(0x4254, 1))))),
                      track(4, 17, "S_TEXT/UTF8",
                            join({string(0x22B59D, "de-CH"), string(0x22B59C, "ger")})),
                      track(5, 17, "S_VOBSUB")}));
    const Bytes first = element(
        0x1F43B675,
        join({number(0xE7, 2000), block(0xA3, 1, 0, kAudio),
              element(0xA0, join({block(0xA1, 2, 100, "one"), number(0x9B, 400)})),
              element(0xA0, join({number(0x9B, 600), block(0xA1, 4, 200, "eins")})),
              block(0xA3, 3, 0, "packed"), block(0xA3, 5, 0, "bitmap"), block(0xA3, 1, 0, kAudio)}),
        live);
    const Bytes second = element(
        0x1F43B675, join({number(0xE7, 8000), block(0xA3, 4, -100, "zwei"), block(0xA3, 1, 0, kAudio)}),
        live);
    return join({header, element(0x18538067, join({info, tracks, first, second}), live)});
}

}  // namespace

TEST_CASE("matroska text: the cues of every text track are read with their times", "[matroska][text]") {
    const bool live = GENERATE(false, true);
    const Bytes file = song(live);
    std::uint64_t read_bytes = 0;
    const std::vector<TextTrack> tracks =
        matroska::read_text_tracks(reader(file, &read_bytes), file.size());
    REQUIRE(tracks.size() == 2);
    CHECK(tracks[0].id == 2);
    CHECK(tracks[0].codec == "S_TEXT/ASS");
    CHECK(tracks[0].language == "eng");
    CHECK(text(tracks[0].header) == "[Script Info]");
    REQUIRE(tracks[0].cues.size() == 1);
    CHECK(text(tracks[0].cues[0].data) == "one");
    CHECK(tracks[0].cues[0].start_ms == 1050);
    CHECK(tracks[0].cues[0].end_ms == 1250);

    CHECK(tracks[1].id == 4);
    // LanguageBCP47 goes before Language, whichever comes first.
    CHECK(tracks[1].language == "de-CH");
    REQUIRE(tracks[1].cues.size() == 2);
    // The duration before the block in its group, and a block without one.
    CHECK(tracks[1].cues[0].start_ms == 1100);
    CHECK(tracks[1].cues[0].end_ms == 1400);
    CHECK(tracks[1].cues[1].start_ms == 3950);
    CHECK_FALSE(tracks[1].cues[1].end_ms.has_value());

    // The audio is stepped over.
    CHECK(read_bytes < file.size() / 10);
}

TEST_CASE("matroska text: a file without text is left at its first cluster, and a cut one gives what it has",
          "[matroska][text]") {
    const Bytes header = element(0x1A45DFA3, string(0x4282, "matroska"));
    Bytes clusters;
    for (int i = 0; i < 20; ++i) {
        const Bytes cluster = element(0x1F43B675, join({number(0xE7, 0), block(0xA3, 1, 0, kAudio)}));
        clusters.insert(clusters.end(), cluster.begin(), cluster.end());
    }
    const Bytes file = join(
        {header, element(0x18538067, join({element(0x1654AE6B, track(1, 2, "A_AC3")), clusters}))});
    std::uint64_t read_bytes = 0;
    CHECK(matroska::read_text_tracks(reader(file, &read_bytes), file.size()).empty());
    CHECK(read_bytes < 10'000);

    // Every length of the song: never more than the whole has, and never past the end.
    const Bytes whole = song(false);
    const std::vector<std::size_t> cuts = {0, 1, 7, 60, 150, 300, 500, 201'000, 401'500, 401'700, whole.size() - 1};
    for (const std::size_t cut : cuts) {
        const Bytes part(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(std::min(cut, whole.size())));
        std::size_t cues = 0;
        for (const TextTrack& track : matroska::read_text_tracks(reader(part), part.size())) {
            cues += track.cues.size();
        }
        CHECK(cues <= 3);
    }
    // The limits.
    iclforge::containers::TextReadLimits limits;
    limits.max_cues = 1;
    const auto few = matroska::read_text_tracks(reader(whole), whole.size(), limits);
    REQUIRE(few.size() == 2);
    CHECK(few[0].cues.size() + few[1].cues.size() == 1);
}

TEST_CASE("matroska text: compressed cues are unpacked", "[matroska][text][compressed]") {
    // From zlib by way of Python: "The rain in Spain, the rain in Spain" and "[Script Info]".
    const auto bytes = [](std::initializer_list<int> values) {
        std::string out;
        for (const int value : values) {
            out.push_back(static_cast<char>(value));
        }
        return out;
    };
    const std::string cue =
        bytes({0x78, 0xDA, 0x0B, 0xC9, 0x48, 0x55, 0x28, 0x4A, 0xCC, 0xCC, 0x53, 0x00, 0xA2, 0xE0,
               0x02, 0x20, 0x43, 0x47, 0xA1, 0x04, 0x5D, 0x08, 0x00, 0xE3, 0x2F, 0x0C, 0x67});
    const std::string script =
        bytes({0x78, 0xDA, 0x8B, 0x0E, 0x4E, 0x2E, 0xCA, 0x2C, 0x28, 0x51, 0xF0,
               0xCC, 0x4B, 0xCB, 0x8F, 0x05, 0x00, 0x21, 0xF4, 0x04, 0xDA});
    const auto encodings = [](const Bytes& encoding) {
        return element(0x6D80, element(0x6240, encoding));
    };
    const auto compression = [](const Bytes& body) { return element(0x5034, body); };
    const Bytes tracks = element(
        0x1654AE6B,
        // ContentCompAlgo left out is zlib. ContentEncodingScope 3 is the blocks and the header.
        join({track(1, 17, "S_TEXT/ASS",
                    join({string(0x63A2, script),
                          encodings(join({compression({}), number(0x5032, 3)}))})),
              track(2, 17, "S_TEXT/ASS",
                    join({string(0x63A2, "[Script Info]"),
                          encodings(compression(
                              join({number(0x4254, 3), string(0x4255, "Dialogue: ")})))})),
              // ContentEncryption, and two compressions one over the other.
              track(3, 17, "S_TEXT/UTF8", encodings(element(0x5035, {}))),
              track(4, 17, "S_TEXT/UTF8",
                    element(0x6D80, join({element(0x6240, compression({})),
                                          element(0x6240, compression({}))}))),
              // The CodecPrivate alone.
              track(5, 17, "S_TEXT/ASS",
                    join({string(0x63A2, script),
                          encodings(join({number(0x5032, 2), compression({})}))}))}));
    const Bytes cluster = element(
        0x1F43B675, join({number(0xE7, 0), block(0xA3, 1, 0, cue), block(0xA3, 1, 10, "not zlib"),
                          block(0xA3, 2, 20, "one"), block(0xA3, 3, 30, "secret"),
                          block(0xA3, 4, 40, cue), block(0xA3, 5, 50, "two")}));
    const Bytes file = join({element(0x1A45DFA3, string(0x4282, "matroska")),
                             element(0x18538067, join({tracks, cluster}))});

    const std::vector<TextTrack> read = matroska::read_text_tracks(reader(file), file.size());
    REQUIRE(read.size() == 3);
    CHECK(read[0].id == 1);
    CHECK(text(read[0].header) == "[Script Info]");
    // The damaged block is left out.
    REQUIRE(read[0].cues.size() == 1);
    CHECK(text(read[0].cues[0].data) == "The rain in Spain, the rain in Spain");
    CHECK(read[1].id == 2);
    CHECK(text(read[1].header) == "[Script Info]");
    REQUIRE(read[1].cues.size() == 1);
    CHECK(text(read[1].cues[0].data) == "Dialogue: one");
    CHECK(read[2].id == 5);
    CHECK(text(read[2].header) == "[Script Info]");
    REQUIRE(read[2].cues.size() == 1);
    CHECK(text(read[2].cues[0].data) == "two");

    // max_cue_bytes holds for the text that comes out.
    iclforge::containers::TextReadLimits limits;
    limits.max_cue_bytes = 36;
    CHECK(matroska::read_text_tracks(reader(file), file.size(), limits)[0].cues.size() == 1);
    limits.max_cue_bytes = 35;
    CHECK(matroska::read_text_tracks(reader(file), file.size(), limits)[0].cues.empty());
}
