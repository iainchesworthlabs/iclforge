#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "stream_window.hpp"

// An AC-3, E-AC-3 or AC-4 stream as a program plays it from a ByteSource: where each of its units
// lies, and a window that reads one at a time. truehd_stream.hpp is the same for TrueHD, whose
// units are too many to list.
//
// iclforge::ac3::io::scan() and iclforge::ac4::scan() describe a stream that is in memory, with
// views of it. The indexes here give the same description from a stream that is not: they walk the
// frames once, a window at a time, and keep an offset and a length for each unit (24 bytes with
// its start, for the 32 ms of an E-AC-3 unit).

namespace iclforge::inline v1::apps {

// One programme's access units, and the samples each codes.
struct IndexedProgramme {
    std::vector<CodedUnit> units;
    std::vector<std::uint32_t> samples;
};

struct Ac3Index {
    // What scan() says of the stream, its programmes included, with no access unit in any list.
    iclforge::ac3::io::ScannedStream stream;
    // The units of stream.programmes, in the same order.
    std::vector<IndexedProgramme> programmes;
};

// Reads the whole stream once. It takes the streams that scan() takes and refuses those that it
// refuses, for the same reasons.
[[nodiscard]] std::expected<Ac3Index, iclforge::ac3::io::ScanError> index_ac3(StreamWindow& stream);

// How a walk over AC-4 sync frames ended, as iclforge::ac4::ScanResult says it.
struct Ac4Walk {
    std::size_t frames = 0;
    std::optional<iclforge::ac4::Error> stopped_at = std::nullopt;
    // From the start of the last whole frame to the end of the stream, or to kMaxTail bytes: what a
    // content signature after the frames is read from. The whole stream when it holds no frame.
    std::vector<std::byte> tail;
    // More than a content signature takes. What is longer is not one.
    static constexpr std::size_t kMaxTail = 1024 * 1024;
};

// Each ac4_syncframe() of the stream in turn: where it lies, its bytes, and what
// iclforge::ac4::scan() says of it. The views are valid during the call.
using Ac4FrameFn = std::function<void(const CodedUnit& unit, std::span<const std::byte> bytes,
                                      const iclforge::ac4::SyncFrame& frame)>;
Ac4Walk walk_ac4(StreamWindow& stream, const Ac4FrameFn& frame);

}  // namespace iclforge::apps
