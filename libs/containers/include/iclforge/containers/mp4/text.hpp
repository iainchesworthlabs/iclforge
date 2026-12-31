#pragma once

#include <cstdint>
#include <vector>

#include "iclforge/containers/export.hpp"
#include "iclforge/containers/timed_text.hpp"

// The text tracks of an MP4 file: 'tx3g' (3GPP timed text, TS 26.245), 'wvtt' (WebVTT, ISO/IEC
// 14496-30) and QuickTime's 'text', with their samples. Read from a file that can be seeked in,
// through the moov box's sample tables, so that nothing else of the file is read.
//
// A cue is one sample, with its time on the presentation's timeline: an edit list's start is
// applied. A sample may be empty of text, which is how such a track says that nothing is shown.
// The samples of a fragmented file (moof) are not read.

namespace iclforge::inline v1::containers::mp4 {

// None for a file that is not MP4, has no text track, or whose tables do not agree.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::vector<TextTrack> read_text_tracks(
    const ReadAt& read, std::uint64_t file_size, const TextReadLimits& limits = {});

}  // namespace iclforge::containers::mp4
