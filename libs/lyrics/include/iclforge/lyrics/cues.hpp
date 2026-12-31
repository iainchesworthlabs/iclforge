#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "iclforge/lyrics/lyrics.hpp"

// Lyrics from the cues of a text track inside a media file (iclforge::containers::TextTrack), where
// lyrics.hpp reads them from a file of their own. A cue is a time and the bytes stored for it, and
// what the bytes are follows from the track's codec:
//
//   S_TEXT/UTF8        the text of a SubRip cue
//   S_TEXT/ASS, /SSA   an event of a script without its times, with the script's header apart, so its
//                      karaoke tags are word times as they are in a `.ass` file
//   S_TEXT/WEBVTT      the text of a WebVTT cue; its timestamp tags (`<00:12.500>`) are word times,
//                      counted from the cue (as Matroska stores them)
//   D_WEBVTT/...       WebM's: the same after a line with the cue's name and a line with its settings,
//                      and its timestamp tags count from the start of the file, as they were written
//   wvtt               the boxes of ISO/IEC 14496-30: the text of each 'vttc', whose timestamp tags
//                      count from its 'ctim' where it has one and from the start of the file where
//                      it has none
//   tx3g, text         the text sample of 3GPP TS 26.245: a length, the text in UTF-8 or UTF-16, and
//                      boxes, of which 'krok' (clause 5.17.1.3) is word times
//
// The singer of a line is read from an ASS script alone.

namespace iclforge::inline v1::lyrics {

struct TimedCue {
    std::int64_t start_ms = 0;
    // Unset where the file gives none: the cue lasts to the next.
    std::optional<std::int64_t> end_ms{};
    std::string data{};
};

// Whether a track of this codec is one lyrics_from_cues() reads.
[[nodiscard]] bool reads_cues_of(std::string_view codec);

// `header` is the track's private data (the script's header for ASS) and `timescale` the ticks in a
// second of a 'krok' box's times. The error is a sentence for the page, as parse_lyrics's is.
[[nodiscard]] std::expected<Lyrics, std::string> lyrics_from_cues(
    std::string_view codec, std::string_view header, std::uint32_t timescale,
    std::span<const TimedCue> cues, std::optional<std::int64_t> duration_ms = std::nullopt);

}  // namespace iclforge::lyrics
