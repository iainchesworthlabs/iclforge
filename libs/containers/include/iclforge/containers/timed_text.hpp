#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The text tracks of a container: what matroska::read_text_tracks() (matroska/text.hpp) and
// mp4::read_text_tracks() (mp4/text.hpp) give back. As everywhere in this library, what a track
// carries is opaque: a cue is a time and the bytes that were stored for it, and the codec's name says
// to the caller what those bytes are.

namespace iclforge::inline v1::containers {

// Reads up to `out.size()` bytes of a file at `offset` and returns how many there were. Fewer than
// were asked for is the end of the file, or a caller that wants the reading to stop.
using ReadAt = std::function<std::size_t(std::uint64_t offset, std::span<std::byte> out)>;

struct TextCue {
    std::int64_t start_ms = 0;
    // Unset where the file gives the cue no length.
    std::optional<std::int64_t> end_ms{};
    std::vector<std::byte> data{};
};

struct TextTrack {
    std::uint64_t id = 0;
    // Matroska's CodecID ("S_TEXT/UTF8", "S_TEXT/ASS", "S_TEXT/WEBVTT") or the MP4 sample entry's
    // type ("tx3g", "wvtt", "text").
    std::string codec{};
    // As stored, "und" where the file names none.
    std::string language{"und"};
    // Matroska's CodecPrivate: the script's header for S_TEXT/ASS. Empty for MP4.
    std::vector<std::byte> header{};
    // Ticks in a second of the times inside a cue's data, for a codec that has some (tx3g's karaoke
    // box). 1000 for Matroska.
    std::uint32_t timescale = 1000;
    // In file order.
    std::vector<TextCue> cues{};
};

// Bounds on what is held for one file, far above any lyrics or subtitles and far below what would
// exhaust a machine: a file that asks for more is read up to them.
struct TextReadLimits {
    std::size_t max_tracks = 32;
    std::size_t max_cues = 100'000;
    std::size_t max_cue_bytes = std::size_t{64} << 10U;
    std::size_t max_header_bytes = std::size_t{1} << 20U;
    // Of all cues together.
    std::size_t max_total_bytes = std::size_t{8} << 20U;
};

}  // namespace iclforge::containers
