#pragma once

#include <cstdint>
#include <vector>

#include "iclforge/containers/export.hpp"
#include "iclforge/containers/timed_text.hpp"

// The text tracks of a Matroska file (TrackType 17 with a CodecID that begins "S_TEXT/", or
// "D_WEBVTT/"), with their cues. reader.hpp takes one audio track from bytes as they arrive; this
// takes every text track from a file it can seek in, so that the audio and video in between are
// passed over and not read, and a file with no text track is left as soon as its Tracks element says
// so.

namespace iclforge::inline v1::containers::matroska {

// The file's text tracks, each with the cues found, and none for a file that is not Matroska or has
// no text track. A damaged or cut file gives what comes before the damage. Blocks that are
// compressed with zlib or by header stripping (ContentCompression) are unpacked. A track that is
// encrypted, or compressed in another way, is left out, since its bytes are not text.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::vector<TextTrack> read_text_tracks(
    const ReadAt& read, std::uint64_t file_size, const TextReadLimits& limits = {});

}  // namespace iclforge::containers::matroska
