#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Decompression of zlib data (RFC 1950) that holds a "deflate" stream (RFC 1951): what Matroska's
// ContentCompAlgo 0 stores in place of each frame. Written from the two RFCs. It is here, and not a
// dependency, because this one use is the whole need: a frame at a time, read only.

namespace iclforge::inline v1::containers::matroska::detail {

enum class InflateStatus : std::uint8_t {
    kOk,
    kMalformed,  // not zlib data, cut short, or its check value does not match
    kTooLong,    // more than max_bytes come out
};

// Appends what `in` decompresses to onto `out`. Bytes after the check value are not read. On
// anything but kOk, `out` holds some of the data.
[[nodiscard]] InflateStatus inflate_zlib(std::span<const std::byte> in, std::uint64_t max_bytes,
                                         std::vector<std::byte>& out);

}  // namespace iclforge::containers::matroska::detail
