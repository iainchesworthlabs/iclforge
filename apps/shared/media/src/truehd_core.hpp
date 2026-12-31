#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

// The AC-3 core of a Blu-ray TrueHD track, for `forge` and the Forge window. Compiled straight into
// each, as the other files beside this one are.

namespace iclforge::inline v1::apps {

// A TrueHD stream with the frames of its AC-3 compatibility core taken out. A Blu-ray's TrueHD
// track is said to carry the core in the same stream as the access units (libs/containers/ERRATA.md,
// C9, which says what is and is not known of the layout); a decoder that meets an AC-3 frame
// between two access units does not read it as one.
struct CoreStrip {
    std::vector<std::byte> bytes;  // the access units, back to back
    std::size_t frames = 0;        // AC-3 syncframes set aside
    std::size_t frame_bytes = 0;
    std::size_t leading_bytes = 0;  // bytes dropped before the first access unit with a major sync
};

// Walks `stream` from its start taking, at each boundary, an AC-3 syncframe (a valid header, bsid
// at most 10, the whole frame in the data) or a TrueHD access unit that reads, and nothing else:
// the first byte that begins neither, once the first major sync has been seen, ends the walk and
// the rest of the stream is copied as it is for the elementary reader to resynchronise in. Before
// the first major sync, bytes that begin neither are dropped (a capture starts anywhere).
// std::nullopt when no AC-3 frame was found, so that a stream without a core is not copied.
[[nodiscard]] std::optional<CoreStrip> strip_ac3_core(std::span<const std::byte> stream);

}  // namespace iclforge::apps
