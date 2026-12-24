#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/containers/mp4/text.hpp"

// libs/containers/src/mp4/text.cpp: the text tracks of an MP4 file, from boxes laid out here by hand
// (ISO/IEC 14496-12), since this library writes none.

namespace {

using iclforge::containers::ReadAt;
using iclforge::containers::TextTrack;
namespace mp4 = iclforge::containers::mp4;

std::string number(std::uint64_t value, int bytes) {
    std::string out;
    for (int i = bytes - 1; i >= 0; --i) {
        // Past the value's own eight bytes there are zeros, which a shift by 64 or more does not give.
        out.push_back(i < 8 ? static_cast<char>((value >> (8 * i)) & 0xFFU) : '\0');
    }
    return out;
}
std::string u32s(std::initializer_list<std::uint32_t> values) {
    std::string out;
    for (const std::uint32_t value : values) {
        out += number(value, 4);
    }
    return out;
}
std::string box(std::string_view type, const std::string& payload) {
    return number(payload.size() + 8, 4) + std::string{type} + payload;
}

struct Layout {
    bool moov_first = false;
    bool wide = false;    // version 1 boxes and co64
    bool compact = false; // stz2
};

// Three samples in two chunks (two, then one) of an audio file's text track: 1.5 s in each at a
// timescale of 600, half a second of the media cut off by the edit list and two seconds of nothing
// before it.
std::string file_of(const Layout& layout, std::string_view entry = "tx3g") {
    const std::vector<std::string> samples = {"one", "", "three"};
    const std::string ftyp = box("ftyp", "isom" + number(0, 4));
    const auto moov = [&](std::uint32_t first, std::uint32_t second) {
        const std::string times = layout.wide ? number(0, 16) : number(0, 8);
        const std::string version = number(layout.wide ? 0x01000000 : 0, 4);
        const std::string mdhd =
            box("mdhd", version + times + number(600, 4) + number(2700, layout.wide ? 8 : 4) +
                            number((5U << 10U) | (14U << 5U) | 7U, 2) + number(0, 2));
        const std::string sizes =
            layout.compact ? box("stz2", u32s({0, 4, 3}) + "\x30\x50")
                           : box("stsz", u32s({0, 0, 3, 3, 0, 5}));
        const std::string chunks =
            layout.wide ? box("co64", u32s({0, 2}) + number(first, 8) + number(second, 8))
                        : box("stco", u32s({0, 2, first, second}));
        const std::string stbl =
            box("stbl", box("stsd", u32s({0, 1}) + box(entry, std::string(8, '\0'))) +
                            box("stts", u32s({0, 1, 3, 900})) +
                            box("stsc", u32s({0, 2, 1, 2, 1, 2, 1, 1})) + sizes + chunks);
        const std::string elst =
            layout.wide
                ? box("elst", version + number(2, 4) + number(2000, 8) + number(~std::uint64_t{0}, 8) +
                                  number(0x10000, 4) + number(4000, 8) + number(300, 8) + number(0x10000, 4))
                : box("elst", u32s({0, 2, 2000, 0xFFFFFFFF, 0x10000, 4000, 300, 0x10000}));
        const std::string text =
            box("trak", box("tkhd", version + times + number(7, 4) + std::string(60, '\0')) +
                            box("edts", elst) + box("mdia", mdhd + box("minf", stbl)));
        const std::string audio = box(
            "trak", box("mdia", box("minf", box("stbl", box("stsd", u32s({0, 1}) + box("ac-3", ""))))));
        return box("moov", box("mvhd", version + times + number(1000, 4)) + audio + text);
    };
    const std::string media = samples[0] + samples[1] + std::string(1000, 'a') + samples[2];
    if (layout.moov_first) {
        const auto base = static_cast<std::uint32_t>(ftyp.size() + moov(0, 0).size() + 8);
        return ftyp + moov(base, base + 1003) + box("mdat", media);
    }
    const auto base = static_cast<std::uint32_t>(ftyp.size() + 8);
    return ftyp + box("mdat", media) + moov(base, base + 1003);
}

ReadAt reader(const std::string& file) {
    return [&file](std::uint64_t at, std::span<std::byte> out) -> std::size_t {
        if (at >= file.size()) {
            return 0;
        }
        const std::size_t count = std::min<std::size_t>(out.size(), file.size() - at);
        std::transform(file.begin() + static_cast<std::ptrdiff_t>(at),
                       file.begin() + static_cast<std::ptrdiff_t>(at + count), out.begin(),
                       [](char c) { return static_cast<std::byte>(c); });
        return count;
    };
}

std::string text(const std::vector<std::byte>& bytes) {
    std::string out;
    for (const std::byte b : bytes) {
        out.push_back(static_cast<char>(b));
    }
    return out;
}

}  // namespace

TEST_CASE("mp4 text: samples are found through the tables and placed by the edit list", "[mp4][text]") {
    const Layout layout =
        GENERATE(Layout{}, Layout{.moov_first = true}, Layout{.wide = true}, Layout{.compact = true});
    const std::string file = file_of(layout);
    const std::vector<TextTrack> tracks = mp4::read_text_tracks(reader(file), file.size());
    REQUIRE(tracks.size() == 1);
    CHECK(tracks[0].id == 7);
    CHECK(tracks[0].codec == "tx3g");
    CHECK(tracks[0].language == "eng");
    CHECK(tracks[0].timescale == 600);
    REQUIRE(tracks[0].cues.size() == 3);
    CHECK(text(tracks[0].cues[0].data) == "one");
    CHECK(tracks[0].cues[0].start_ms == 1500);
    CHECK(tracks[0].cues[0].end_ms == 3000);
    CHECK(tracks[0].cues[1].data.empty());
    CHECK(text(tracks[0].cues[2].data) == "three");
    CHECK(tracks[0].cues[2].start_ms == 4500);
    CHECK(tracks[0].cues[2].end_ms == 6000);
}

TEST_CASE("mp4 text: other tracks and damaged files give no cues past their end", "[mp4][text]") {
    const std::string other = file_of({}, "stpp");
    CHECK(mp4::read_text_tracks(reader(other), other.size()).empty());
    const std::string whole = file_of({.moov_first = true});
    for (std::size_t cut = 0; cut < whole.size(); cut += 5) {
        const std::string part = whole.substr(0, cut);
        for (const TextTrack& track : mp4::read_text_tracks(reader(part), part.size())) {
            CHECK(track.cues.size() <= 3);
        }
    }
    // Every byte of the tables set to its largest: what they claim is held to what the file has.
    for (std::size_t at = 16; at < whole.size() - 1016; ++at) {
        std::string damaged = whole;
        damaged[at] = '\xFF';
        std::size_t cues = 0;
        for (const TextTrack& track : mp4::read_text_tracks(reader(damaged), damaged.size())) {
            cues += track.cues.size();
        }
        CHECK(cues <= 100'000);
    }
}
