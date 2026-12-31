#include "iclforge/lyrics/cues.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <utility>
#include <vector>

#include "text_detail.hpp"

namespace iclforge::inline v1::lyrics {

namespace {

// How long a last cue without an end is shown, as the last line of an LRC file is.
constexpr std::int64_t kLastCueMs = 5000;

// A stretch of a cue's text that is highlighted together, and when, where the cue says.
struct Piece {
    std::string text;
    std::optional<std::int64_t> start_ms{};
    std::optional<std::int64_t> end_ms{};
};

struct ReadCue {
    std::int64_t start_ms = 0;
    std::int64_t end_ms = 0;
    std::vector<Piece> pieces;
};

[[nodiscard]] bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

[[nodiscard]] std::uint32_t big_endian(std::string_view bytes, std::size_t at, std::size_t width) {
    if (at > bytes.size() || width > bytes.size() - at) {
        return 0;
    }
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < width; ++i) {
        value = (value << 8U) | static_cast<unsigned char>(bytes[at + i]);
    }
    return value;
}

// The next box of `bytes` from `at`, which moves past it: its type and its payload.
[[nodiscard]] std::optional<std::pair<std::string_view, std::string_view>> next_box(
    std::string_view bytes, std::size_t& at) {
    if (bytes.size() - at < 8) {
        return std::nullopt;
    }
    const std::size_t size = big_endian(bytes, at, 4);
    if (size < 8 || size > bytes.size() - at) {
        return std::nullopt;
    }
    const auto out = std::pair{bytes.substr(at + 4, 4), bytes.substr(at + 8, size - 8)};
    at += size;
    return out;
}

void append_utf8(std::string& out, std::uint32_t code) {
    if (code < 0x80) {
        out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
        out.push_back(static_cast<char>(0xC0U | (code >> 6U)));
        out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
    } else if (code < 0x10000) {
        out.push_back(static_cast<char>(0xE0U | (code >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((code >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (code >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((code >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((code >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
    }
}

// Text as its characters, each in UTF-8: what a 'krok' box's offsets count. UTF-16 begins with its
// byte-order mark (TS 26.245 clause 5.2); an unpaired surrogate is U+FFFD.
[[nodiscard]] std::vector<std::string> characters(std::string_view text) {
    std::vector<std::string> out;
    const std::uint32_t mark = big_endian(text, 0, 2);
    if (text.size() >= 2 && (mark == 0xFEFF || mark == 0xFFFE)) {
        const auto unit = [&](std::size_t at) {
            const std::uint32_t value = big_endian(text, at, 2);
            return mark == 0xFEFF ? value : ((value & 0xFFU) << 8U) | (value >> 8U);
        };
        for (std::size_t at = 2; at + 2 <= text.size(); at += 2) {
            std::uint32_t code = unit(at);
            if (code >= 0xD800 && code < 0xE000) {
                const std::uint32_t low = at + 4 <= text.size() ? unit(at + 2) : 0;
                if (code < 0xDC00 && low >= 0xDC00 && low < 0xE000) {
                    code = 0x10000 + ((code - 0xD800) << 10U) + (low - 0xDC00);
                    at += 2;
                } else {
                    code = 0xFFFD;
                }
            }
            std::string character;
            append_utf8(character, code);
            out.push_back(std::move(character));
        }
        return out;
    }
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0U) == 0x80U && !out.empty()) {
            out.back().push_back(c);
        } else {
            out.emplace_back(1, c);
        }
    }
    return out;
}

// A text sample of TS 26.245: its text, in the pieces a 'krok' box highlights one after another.
[[nodiscard]] std::vector<Piece> timed_text_pieces(const TimedCue& cue, std::uint32_t timescale) {
    const std::string_view data = cue.data;
    const std::size_t length = std::min<std::size_t>(big_endian(data, 0, 2),
                                                     data.size() < 2 ? 0 : data.size() - 2);
    if (length == 0) {
        return {};
    }
    const std::vector<std::string> text = characters(data.substr(2, length));
    const auto join = [&](std::size_t from, std::size_t to) {
        std::string out;
        for (std::size_t i = from; i < std::min(to, text.size()); ++i) {
            out += text[i];
        }
        return out;
    };
    std::vector<Piece> pieces;
    std::size_t reached = 0;
    std::size_t at = 2 + length;
    while (const auto box = next_box(data, at)) {
        if (box->first != "krok") {
            continue;
        }
        const auto time = [&](std::uint32_t ticks) {
            return cue.start_ms + (std::int64_t{ticks} * 1000 / std::max<std::uint32_t>(timescale, 1));
        };
        std::int64_t from = time(big_endian(box->second, 0, 4));
        const std::size_t count = std::min<std::size_t>(
            big_endian(box->second, 4, 2), box->second.size() < 6 ? 0 : (box->second.size() - 6) / 8);
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t record = 6 + (8 * i);
            const std::int64_t to = std::max(from, time(big_endian(box->second, record, 4)));
            const std::size_t first = big_endian(box->second, record + 4, 2);
            const std::size_t last = big_endian(box->second, record + 6, 2);
            // An entry with nothing in it is a pause, and one that goes back is not a word after
            // the one before.
            if (last > first && first >= reached && first < text.size()) {
                if (first > reached) {
                    pieces.push_back(Piece{.text = join(reached, first)});
                }
                pieces.push_back(Piece{.text = join(first, last), .start_ms = from, .end_ms = to});
                reached = std::min(last, text.size());
            }
            from = to;
        }
        break;
    }
    if (reached < text.size()) {
        pieces.push_back(Piece{.text = join(reached, text.size())});
    }
    return pieces;
}

// A WebVTT timestamp, "mm:ss.ttt" with hours before it where it has them.
[[nodiscard]] std::optional<std::int64_t> webvtt_time(std::string_view text) {
    std::array<std::int64_t, 4> parts{};
    std::size_t part = 0;
    bool digit = false;
    for (const char c : text) {
        if (c >= '0' && c <= '9') {
            parts[part] = (parts[part] * 10) + (c - '0');
            digit = true;
            if (parts[part] > 99'999) {
                return std::nullopt;
            }
        } else if ((c == ':' || c == '.') && digit && part + 1 < parts.size()) {
            ++part;
            digit = false;
        } else {
            return std::nullopt;
        }
    }
    if (!digit || part < 2) {
        return std::nullopt;
    }
    const std::size_t hours = part == 3 ? 1 : 0;
    return ((((hours != 0 ? parts[0] : 0) * 60) + parts[hours]) * 60 + parts[hours + 1]) * 1000 +
           parts[hours + 2];
}

// WebVTT's cue text: its tags left out, its character references read, and a new piece at each
// timestamp tag, whose time is moved by `shift_ms`.
[[nodiscard]] std::vector<Piece> webvtt_pieces(std::string_view text, std::int64_t shift_ms) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kReferences{{
        {"&amp;", "&"},
        {"&lt;", "<"},
        {"&gt;", ">"},
        {"&nbsp;", " "},
        {"&lrm;", "\xE2\x80\x8E"},
        {"&rlm;", "\xE2\x80\x8F"},
    }};
    std::vector<Piece> pieces(1);
    for (std::size_t at = 0; at < text.size();) {
        if (text[at] == '<') {
            const std::size_t close = std::min(text.find('>', at), text.size());
            if (const auto time = webvtt_time(text.substr(at + 1, close - at - 1))) {
                pieces.push_back(Piece{.text = {}, .start_ms = *time + shift_ms});
            }
            at = std::min(close + 1, text.size());
            continue;
        }
        const auto reference = std::ranges::find_if(
            kReferences, [&](const auto& r) { return text.substr(at).starts_with(r.first); });
        if (reference != kReferences.end()) {
            pieces.back().text += reference->second;
            at += reference->first.size();
            continue;
        }
        pieces.back().text.push_back(text[at++]);
    }
    return pieces;
}

// A WebVTT sample of ISO/IEC 14496-30: a 'vttc' box for each cue shown, or 'vtte' for none.
[[nodiscard]] std::vector<Piece> webvtt_sample_pieces(const TimedCue& cue) {
    std::vector<Piece> pieces;
    std::size_t at = 0;
    while (const auto box = next_box(cue.data, at)) {
        if (box->first != "vttc") {
            continue;
        }
        std::string_view text;
        std::int64_t shift = 0;
        std::size_t inner = 0;
        while (const auto part = next_box(box->second, inner)) {
            if (part->first == "payl") {
                text = part->second;
            } else if (part->first == "ctim") {
                shift = cue.start_ms - webvtt_time(part->second).value_or(cue.start_ms);
            }
        }
        if (!pieces.empty()) {
            pieces.push_back(Piece{.text = " "});
        }
        for (Piece& piece : webvtt_pieces(text, shift)) {
            pieces.push_back(std::move(piece));
        }
    }
    return pieces;
}

// The line of a cue: its text with each run of white space as one space, and its words where any
// piece has a time. A word keeps the space after it (LyricWord::text), so a space that begins a
// piece goes to the piece before.
[[nodiscard]] LyricLine line_of(const ReadCue& cue) {
    LyricLine line;
    line.start_ms = cue.start_ms;
    line.end_ms = cue.end_ms;
    std::vector<LyricWord> words;
    bool timed = false;
    for (const Piece& piece : cue.pieces) {
        LyricWord word;
        // A piece without a time of its own is drawn with the one before it, and at the start of the
        // line before anything is sung.
        word.start_ms = piece.start_ms.value_or(words.empty() ? cue.start_ms : words.back().end_ms);
        word.start_ms = std::clamp(word.start_ms, words.empty() ? cue.start_ms : words.back().start_ms,
                                   std::max(cue.end_ms, cue.start_ms));
        word.end_ms = std::clamp(piece.end_ms.value_or(word.start_ms), word.start_ms,
                                 std::max(cue.end_ms, word.start_ms));
        for (const char c : piece.text) {
            if (!is_space(c)) {
                word.text.push_back(c);
                line.text.push_back(c);
            } else if (!line.text.empty() && line.text.back() != ' ') {
                (word.text.empty() ? words.back().text : word.text).push_back(' ');
                line.text.push_back(' ');
            }
        }
        if (word.text.empty()) {
            continue;
        }
        if (piece.start_ms) {
            timed = true;
            // A WebVTT word lasts to the next timestamp, and the last to the end of the cue.
            if (!words.empty() && words.back().end_ms <= words.back().start_ms) {
                words.back().end_ms = word.start_ms;
            }
        }
        words.push_back(std::move(word));
    }
    while (!line.text.empty() && line.text.back() == ' ') {
        line.text.pop_back();
        words.back().text.pop_back();
    }
    if (timed) {
        if (words.back().end_ms <= words.back().start_ms) {
            words.back().end_ms = std::max(words.back().start_ms, cue.end_ms);
        }
        line.words = std::move(words);
    }
    return line;
}

[[nodiscard]] std::string clock(std::int64_t ms, char separator, int digits) {
    std::array<char, 48> text{};
    const auto fraction = digits == 3 ? ms % 1000 : ms % 1000 / 10;
    std::snprintf(text.data(), text.size(), digits == 3 ? "%02lld:%02lld:%02lld%c%03lld" : "%lld:%02lld:%02lld%c%02lld",
                  static_cast<long long>(ms / 3'600'000), static_cast<long long>(ms / 60'000 % 60),
                  static_cast<long long>(ms / 1000 % 60), separator,
                  static_cast<long long>(fraction));
    return text.data();
}

// One line of text: what the readers of a subtitle file take as a cue's or an event's.
void append_line(std::string& out, std::string_view text) {
    for (const char c : text) {
        out.push_back(c == '\n' || c == '\r' || c == '\0' ? ' ' : c);
    }
}

// The script again, from its header and its events: a stored event is "ReadOrder,Layer,Style,Name,
// MarginL,MarginR,MarginV,Effect,Text" (Matroska's subtitle specification), which is a Dialogue line
// with the two times taken out.
[[nodiscard]] std::string ass_script(std::string_view header, std::span<const TimedCue> cues,
                                     std::span<const std::int64_t> ends) {
    std::string script{header};
    script += "\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const std::string_view event = cues[i].data;
        const std::size_t order = event.find(',');
        const std::size_t layer = order == std::string_view::npos ? order : event.find(',', order + 1);
        if (layer == std::string_view::npos) {
            continue;
        }
        script += "Dialogue: ";
        append_line(script, event.substr(order + 1, layer - order - 1));
        script += "," + clock(cues[i].start_ms, '.', 2) + "," + clock(ends[i], '.', 2) + ",";
        append_line(script, event.substr(layer + 1));
        script += "\n";
    }
    return script;
}

[[nodiscard]] std::string subrip_file(std::span<const TimedCue> cues,
                                      std::span<const std::int64_t> ends) {
    std::string file;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        file += clock(cues[i].start_ms, ',', 3) + " --> " + clock(ends[i], ',', 3) + "\n";
        append_line(file, cues[i].data);
        file += "\n\n";
    }
    return file;
}

}  // namespace

bool reads_cues_of(std::string_view codec) {
    return codec == "S_TEXT/UTF8" || codec == "S_TEXT/ASCII" || codec == "S_TEXT/ASS" ||
           codec == "S_TEXT/SSA" || codec == "S_TEXT/WEBVTT" || codec.starts_with("D_WEBVTT/") ||
           codec == "wvtt" || codec == "tx3g" || codec == "text";
}

std::expected<Lyrics, std::string> lyrics_from_cues(std::string_view codec, std::string_view header,
                                                    std::uint32_t timescale,
                                                    std::span<const TimedCue> cues,
                                                    std::optional<std::int64_t> duration_ms) {
    if (!reads_cues_of(codec)) {
        return std::unexpected("Text of the kind " + std::string{codec} + " is not read as lyrics.");
    }
    std::vector<TimedCue> sorted(cues.begin(), cues.end());
    std::ranges::stable_sort(sorted, {}, &TimedCue::start_ms);
    std::vector<std::int64_t> ends(sorted.size());
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        const std::int64_t start = sorted[i].start_ms;
        const std::int64_t next = i + 1 < sorted.size()
                                      ? sorted[i + 1].start_ms
                                      : std::max(duration_ms.value_or(start), start) +
                                            (duration_ms.value_or(start) > start ? 0 : kLastCueMs);
        ends[i] = std::max(sorted[i].end_ms.value_or(next), start);
    }
    if (codec == "S_TEXT/ASS" || codec == "S_TEXT/SSA") {
        return parse_ass(ass_script(header, sorted, ends), duration_ms);
    }
    if (codec == "S_TEXT/UTF8" || codec == "S_TEXT/ASCII") {
        return parse_subrip(subrip_file(sorted, ends), duration_ms);
    }

    Lyrics lyrics;
    lyrics.timed = true;
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        const TimedCue& cue = sorted[i];
        ReadCue read{.start_ms = cue.start_ms, .end_ms = ends[i], .pieces = {}};
        if (codec == "wvtt") {
            read.pieces = webvtt_sample_pieces(cue);
        } else if (codec == "tx3g" || codec == "text") {
            read.pieces = timed_text_pieces(cue, timescale);
        } else {
            std::string_view text = cue.data;
            const bool webm = codec.starts_with("D_WEBVTT/");
            for (int line = 0; line < 2 && webm; ++line) {
                const std::size_t end = text.find('\n');
                text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
            }
            read.pieces = webvtt_pieces(text, webm ? 0 : cue.start_ms);
        }
        LyricLine line = line_of(read);
        if (!detail::valid_utf8(line.text)) {
            return std::unexpected(std::string{"The text track is not UTF-8 or UTF-16."});
        }
        if (line.text.empty()) {
            continue;  // nothing is shown: the gap is between the lines either side
        }
        // A cue on screen when another comes or goes is stored again from there on (ISO/IEC 14496-30).
        if (codec == "wvtt" && !lyrics.lines.empty() && lyrics.lines.back().text == line.text &&
            lyrics.lines.back().end_ms == line.start_ms &&
            line.words.size() == lyrics.lines.back().words.size() && line.words.empty()) {
            lyrics.lines.back().end_ms = line.end_ms;
            continue;
        }
        lyrics.lines.push_back(std::move(line));
    }
    if (lyrics.lines.empty()) {
        return std::unexpected(std::string{"The text track has no text in it."});
    }
    return lyrics;
}

}  // namespace iclforge::lyrics
