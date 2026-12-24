#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/lyrics/cues.hpp"

// libs/lyrics/src/cues.cpp: lyrics from the cues of a text track inside a media file.

namespace {

using iclforge::lyrics::lyrics_from_cues;
using iclforge::lyrics::Singer;
using iclforge::lyrics::TimedCue;

std::string number(std::uint32_t value, int bytes) {
    std::string out;
    for (int i = bytes - 1; i >= 0; --i) {
        out.push_back(static_cast<char>((value >> (8 * i)) & 0xFFU));
    }
    return out;
}

std::string box(std::string_view type, const std::string& payload) {
    return number(static_cast<std::uint32_t>(payload.size() + 8), 4) + std::string{type} + payload;
}

}  // namespace

TEST_CASE("cues: SubRip text in Matroska is read as a .srt file is", "[lyrics][cues]") {
    // Out of order, as two tracks merged may be, and one cue without a length of its own.
    const std::vector<TimedCue> cues = {
        {.start_ms = 4000, .end_ms = std::nullopt, .data = "be <i>forgot</i>"},
        {.start_ms = 1000, .end_ms = 2500, .data = "Should auld\r\nacquaintance"},
    };
    const auto lyrics = lyrics_from_cues("S_TEXT/UTF8", {}, 1000, cues, 9000);
    REQUIRE(lyrics.has_value());
    CHECK(lyrics->timed);
    REQUIRE(lyrics->lines.size() == 2);
    CHECK(lyrics->lines[0].text == "Should auld acquaintance");
    CHECK(lyrics->lines[0].start_ms == 1000);
    CHECK(lyrics->lines[0].end_ms == 2500);
    CHECK(lyrics->lines[1].text == "be forgot");
    CHECK(lyrics->lines[1].start_ms == 4000);
    CHECK(lyrics->lines[1].end_ms == 9000);
}

TEST_CASE("cues: an ASS track's karaoke tags are word times and its singers are read",
          "[lyrics][cues]") {
    const std::string header =
        "[Script Info]\nTitle: A song\n\n[V4+ Styles]\nFormat: Name\nStyle: Default\n\n[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
    const std::vector<TimedCue> cues = {
        {.start_ms = 12000, .end_ms = 13000, .data = "0,0,Default,Ann,0,0,0,,{\\k50}Should {\\k30}auld"},
        {.start_ms = 14000, .end_ms = 15000, .data = "1,0,Default,Ben,0,0,0,,{\\k40}be, {\\k60}then"},
    };
    const auto lyrics = lyrics_from_cues("S_TEXT/ASS", header, 1000, cues);
    REQUIRE(lyrics.has_value());
    REQUIRE(lyrics->lines.size() == 2);
    CHECK(lyrics->lines[0].text == "Should auld");
    CHECK(lyrics->lines[0].singer == Singer::kFirst);
    REQUIRE(lyrics->lines[0].words.size() == 2);
    CHECK(lyrics->lines[0].words[1].start_ms == 12500);
    CHECK(lyrics->lines[0].words[1].end_ms == 12800);
    // A comma in the words is not a column.
    CHECK(lyrics->lines[1].text == "be, then");
    CHECK(lyrics->lines[1].singer == Singer::kSecond);
}

TEST_CASE("cues: a WebVTT cue's timestamps are word times", "[lyrics][cues]") {
    const std::vector<TimedCue> cues = {
        {.start_ms = 20000,
         .end_ms = 23000,
         .data = "<v Ann>Rock <00:00:01.000><c>&amp;</c> <00:01.500>roll</v>"},
    };
    const auto lyrics = lyrics_from_cues("S_TEXT/WEBVTT", {}, 1000, cues);
    REQUIRE(lyrics.has_value());
    REQUIRE(lyrics->lines.size() == 1);
    CHECK(lyrics->lines[0].text == "Rock & roll");
    const auto& words = lyrics->lines[0].words;
    REQUIRE(words.size() == 3);
    CHECK(words[0].text == "Rock ");
    CHECK(words[0].start_ms == 20000);
    CHECK(words[0].end_ms == 21000);
    CHECK(words[1].text == "& ");
    CHECK(words[1].start_ms == 21000);
    CHECK(words[1].end_ms == 21500);
    CHECK(words[2].text == "roll");
    CHECK(words[2].end_ms == 23000);

    // WebM's form, as FFmpeg writes it: two lines before the text, and times of the whole file.
    const std::vector<TimedCue> webm = {
        {.start_ms = 1000, .end_ms = 2500, .data = "\n\nShould <00:00:01.500>auld"}};
    const auto from_webm = lyrics_from_cues("D_WEBVTT/SUBTITLES", {}, 1000, webm);
    REQUIRE(from_webm.has_value());
    REQUIRE(from_webm->lines.size() == 1);
    CHECK(from_webm->lines[0].text == "Should auld");
    REQUIRE(from_webm->lines[0].words.size() == 2);
    CHECK(from_webm->lines[0].words[1].start_ms == 1500);
}

TEST_CASE("cues: WebVTT samples in MP4 are read, and one split in two is one line",
          "[lyrics][cues]") {
    const std::vector<TimedCue> cues = {
        {.start_ms = 0, .end_ms = 1000, .data = box("vtte", "")},
        {.start_ms = 1000, .end_ms = 2000, .data = box("vttc", box("payl", "one"))},
        {.start_ms = 2000, .end_ms = 3000, .data = box("vttc", box("payl", "one"))},
        // ctim: this sample starts at 00:03 of the times its text names.
        {.start_ms = 5000,
         .end_ms = 7000,
         .data = box("vttc", box("ctim", "00:00:03.000") + box("payl", "two <00:00:04.000>three"))},
    };
    const auto lyrics = lyrics_from_cues("wvtt", {}, 1000, cues);
    REQUIRE(lyrics.has_value());
    REQUIRE(lyrics->lines.size() == 2);
    CHECK(lyrics->lines[0].text == "one");
    CHECK(lyrics->lines[0].start_ms == 1000);
    CHECK(lyrics->lines[0].end_ms == 3000);
    REQUIRE(lyrics->lines[1].words.size() == 2);
    CHECK(lyrics->lines[1].words[1].start_ms == 6000);
}

TEST_CASE("cues: a tx3g sample's karaoke box is word times, counted in characters",
          "[lyrics][cues]") {
    // TS 26.245 clause 5.17.1.3: each record ends an event that starts where the one before ended,
    // and one with no characters is a pause. The e-acute is two bytes and one character.
    const std::string text = "\xC3\xA9t\xC3\xA9 bleu";
    const std::string krok = box("krok", number(300, 4) + number(3, 2) +            //
                                             number(600, 4) + number(0, 2) + number(3, 2) +  //
                                             number(900, 4) + number(3, 2) + number(3, 2) +  //
                                             number(1500, 4) + number(4, 2) + number(8, 2));
    const std::vector<TimedCue> cues = {
        {.start_ms = 10000,
         .end_ms = 13000,
         .data = number(static_cast<std::uint32_t>(text.size()), 2) + text +
                 box("styl", number(0, 2)) + krok},
        // No text: nothing is shown.
        {.start_ms = 13000, .end_ms = 14000, .data = number(0, 2)},
        // UTF-16 with its byte-order mark.
        {.start_ms = 14000, .end_ms = 15000, .data = number(6, 2) + "\xFE\xFF" + number(0x05D0, 2) + number(0x0041, 2)},
    };
    const auto lyrics = lyrics_from_cues("tx3g", {}, 600, cues);
    REQUIRE(lyrics.has_value());
    REQUIRE(lyrics->lines.size() == 2);
    const auto& line = lyrics->lines[0];
    CHECK(line.text == text);
    REQUIRE(line.words.size() == 2);
    CHECK(line.words[0].text == "\xC3\xA9t\xC3\xA9 ");
    CHECK(line.words[0].start_ms == 10500);
    CHECK(line.words[0].end_ms == 11000);
    CHECK(line.words[1].text == "bleu");
    CHECK(line.words[1].start_ms == 11500);
    CHECK(line.words[1].end_ms == 12500);
    CHECK(lyrics->lines[1].text == "\xD7\x90" "A");
}

TEST_CASE("cues: what cannot be read says why", "[lyrics][cues]") {
    const std::vector<TimedCue> cues = {{.start_ms = 0, .end_ms = 1000, .data = std::string("\0\x02\xFF\xFA", 4)}};
    CHECK_FALSE(iclforge::lyrics::reads_cues_of("S_HDMV/PGS"));
    CHECK_FALSE(lyrics_from_cues("S_HDMV/PGS", {}, 1000, cues).has_value());
    CHECK_FALSE(lyrics_from_cues("tx3g", {}, 1000, cues).has_value());
    CHECK_FALSE(lyrics_from_cues("tx3g", {}, 1000, {}).has_value());
    // Boxes and lengths that claim more than there is.
    for (const std::string& data : {std::string("\x7F\xFFzz", 4), box("krok", "") + "ab",
                                    number(1, 2) + "a" + box("krok", number(0, 4) + number(60000, 2))}) {
        const std::vector<TimedCue> broken = {{.start_ms = 0, .end_ms = 1000, .data = data}};
        CHECK_NOTHROW(lyrics_from_cues("tx3g", {}, 0, broken));
        CHECK_NOTHROW(lyrics_from_cues("wvtt", {}, 0, broken));
    }
}
