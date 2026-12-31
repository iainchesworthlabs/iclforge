#include "lyric_console.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include "iclforge/lyrics/lyrics.hpp"
#include "iclforge/lyrics/stage.hpp"

namespace iclforge::inline v1::hearth::player {

namespace {

constexpr std::string_view kReset = "\x1b[0m";
constexpr std::string_view kDim = "\x1b[2m";
constexpr std::string_view kBold = "\x1b[1m";
// The rows of a song with no times that the live view shows.
constexpr std::size_t kPlainRows = 16;
// The words already sung.
constexpr std::string_view kSung = "\x1b[1;36m";

[[nodiscard]] std::string time_text(std::int64_t ms) {
    const std::int64_t seconds = std::max<std::int64_t>(0, ms) / 1000;
    return fmt::format("{}:{:02}", seconds / 60, seconds % 60);
}

[[nodiscard]] std::string song_text(const sink::LyricFrame& frame) {
    if (frame.artist.empty()) {
        return frame.title;
    }
    return frame.title.empty() ? frame.artist : frame.artist + " - " + frame.title;
}

[[nodiscard]] std::string singer_text(const sink::LyricFrame& frame, lyrics::Singer singer) {
    if (!frame.duet) {
        return {};
    }
    switch (singer) {
        case lyrics::Singer::kFirst:
            return (frame.first_singer.empty() ? "1" : frame.first_singer) + ": ";
        case lyrics::Singer::kSecond:
            return (frame.second_singer.empty() ? "2" : frame.second_singer) + ": ";
        case lyrics::Singer::kBoth:
            return "Both: ";
        case lyrics::Singer::kUnmarked:
            break;
    }
    return {};
}

// Text put together from styled parts and cut to a number of characters. The text is a server's, so
// what would move the cursor or change the console's state (a control character) is left out.
class Row {
   public:
    explicit Row(std::size_t columns) : left_(columns) {}

    void add(std::string_view text, std::string_view style = {}) {
        std::string kept;
        for (std::size_t at = 0; at < text.size();) {
            const auto lead = static_cast<unsigned char>(text[at]);
            const std::size_t length = lead < 0x80 ? 1 : lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
            // The C0 controls and DEL, and the C1 controls, which are 0xC2 and a byte below 0xA0.
            const bool control = lead < 0x20 || lead == 0x7F ||
                                 (lead == 0xC2 && at + 1 < text.size() &&
                                  static_cast<unsigned char>(text[at + 1]) < 0xA0);
            if (!control) {
                if (left_ == 0) {
                    break;
                }
                --left_;
                kept += text.substr(at, length);
            }
            at += length;
        }
        if (kept.empty()) {
            return;
        }
        text_ += style.empty() ? kept : std::string(style) + kept + std::string(kReset);
    }
    [[nodiscard]] std::string take() { return std::move(text_); }

   private:
    std::size_t left_;
    std::string text_;
};

[[nodiscard]] std::string plain_row(std::string_view text, std::size_t columns,
                                    std::string_view style = {}) {
    Row row(columns);
    row.add(text, style);
    return row.take();
}

}  // namespace

std::vector<std::string> LyricLines::next(const sink::LyricFrame& frame) {
    std::vector<std::string> out;
    if (!frame.streaming) {
        song_.reset();
        line_number_ = 0;
        return out;
    }
    const std::string song = song_text(frame);
    if (!song.empty() && song_ != song) {
        song_ = song;
        line_number_ = 0;
        out.push_back("song: " + plain_row(song, 200));
    }
    if (frame.mode != lyrics::StageMode::kLine) {
        return out;
    }
    // A line that is sung again (a seek back) is printed again.
    if (frame.line_number != line_number_ || frame.position_ms + 1000 < position_ms_) {
        line_number_ = frame.line_number;
        out.push_back(
            "lyric " + time_text(frame.position_ms) + "  " +
            plain_row(singer_text(frame, frame.current.singer) + frame.current.text, 400));
    }
    position_ms_ = frame.position_ms;
    return out;
}

std::vector<std::string> lyric_rows(const sink::LyricFrame& frame, std::size_t columns) {
    std::vector<std::string> rows;
    if (!frame.streaming || frame.mode == lyrics::StageMode::kNoLyrics) {
        return rows;
    }
    Row head(columns);
    if (frame.mode != lyrics::StageMode::kPlain) {
        head.add(time_text(frame.position_ms));
        if (frame.length_ms) {
            head.add(" / " + time_text(*frame.length_ms));
        }
        head.add("  ");
    }
    head.add(song_text(frame), kBold);
    rows.push_back(head.take());

    if (frame.mode == lyrics::StageMode::kPlain) {
        // Not timed, so there is no line to follow: as much as is drawn over itself without
        // scrolling.
        for (const sink::LyricRow& line : frame.plain) {
            if (rows.size() > kPlainRows) {
                rows.push_back(plain_row("  ...", columns));
                break;
            }
            rows.push_back(plain_row("  " + line.text, columns));
        }
        return rows;
    }
    for (const sink::LyricRow& line : frame.before) {
        rows.push_back(
            plain_row("  " + singer_text(frame, line.singer) + line.text, columns, kDim));
    }
    if (frame.mode == lyrics::StageMode::kLine) {
        Row row(columns);
        row.add("> " + singer_text(frame, frame.current.singer), kBold);
        if (frame.word_timed) {
            for (std::size_t word = 0; word < frame.words.size(); ++word) {
                const bool begun = word < frame.words_sung || (frame.word && word == *frame.word);
                row.add(frame.words[word], begun ? kSung : kBold);
            }
        } else {
            row.add(frame.current.text, kBold);
        }
        rows.push_back(row.take());
    } else if (frame.instrumental) {
        std::string dots;
        for (std::size_t dot = 0; dot < frame.count_in; ++dot) {
            dots += "* ";
        }
        rows.push_back(
            plain_row("  " + (dots.empty() ? std::string("(instrumental)") : dots), columns));
    } else {
        rows.emplace_back();
    }
    for (const sink::LyricRow& line : frame.after) {
        rows.push_back(plain_row("  " + singer_text(frame, line.singer) + line.text, columns));
    }
    return rows;
}

}  // namespace iclforge::hearth::player
