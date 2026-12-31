#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "iclforge/containers/mp4/mp4.hpp"

// Small pieces shared between hls.cpp and dash.cpp: both manifest flavors
// describe the same CMAF segments (that sharing is the entire point of
// CMAF, ISO/IEC 23000-19 - see mp4/dash.hpp's own header comment), so both
// need the same segment-duration and bit-rate arithmetic. `inline`
// throughout: this header is included by more than one .cpp in the same
// target, so ODR requires it (matching isobmff_detail.hpp's own note).

namespace iclforge::inline v1::containers::mp4::manifest_detail {

// A segment's duration counts in the track's timescale (iclforge::containers::mp4::timescale_of()),
// which is its sample rate unless AudioTrack::timescale says otherwise.
[[nodiscard]] inline double segment_seconds(const SegmentInfo& segment, std::uint32_t timescale) {
    return static_cast<double>(segment.duration_samples) / static_cast<double>(timescale);
}

// EXT-X-TARGETDURATION. RFC 8216 §4.3.3.1: an integer number of seconds, "MUST be
// less than or equal to the target duration" for every segment - rounding UP
// (rather than to nearest) is what keeps that true when a segment's exact
// duration is not itself an integer.
[[nodiscard]] inline std::uint64_t target_duration_seconds(std::span<const SegmentInfo> segments,
                                                           std::uint32_t timescale) {
    double longest = 0.0;
    for (const auto& segment : segments) {
        longest = std::max(longest, segment_seconds(segment, timescale));
    }
    return static_cast<std::uint64_t>(std::ceil(longest));
}

// iclforge::containers::mp4::segment_info over a whole batch list, for both modules' MediaSegment
// convenience overloads - a manifest only ever reads a segment's bookkeeping,
// never its bytes (mp4.hpp's SegmentInfo).
[[nodiscard]] inline std::vector<SegmentInfo> segment_infos(
    std::span<const MediaSegment> segments) {
    std::vector<SegmentInfo> out;
    out.reserve(segments.size());
    for (const auto& segment : segments) {
        out.push_back(segment_info(segment));
    }
    return out;
}

// The peak segment bit rate, in bits/second, which is what HLS's BANDWIDTH and
// DASH's Representation @bandwidth both need. RFC 8216 §4.1 defines it as the
// largest bit rate of any contiguous set of segments whose total duration is
// between 0.5 and 1.5 times the target duration, and §4.3.4.2 makes BANDWIDTH
// that. DASH (ISO/IEC 23009-1 §5.3.5.2) wants a rate at which a client that
// buffers for @minBufferTime and then plays never runs dry, wherever it starts:
// no segment arrives late at the rate of the densest one. The average across the
// asset is below both for anything but a constant bit rate.
//
// A list with no such set - one shorter than half a second, since the target
// duration is a whole number of seconds - has its average.
[[nodiscard]] inline std::uint64_t peak_bandwidth_bps(std::span<const SegmentInfo> segments,
                                                      std::uint32_t timescale) {
    const double target = static_cast<double>(target_duration_seconds(segments, timescale));
    double peak = 0.0;
    std::uint64_t all_bytes = 0;
    double all_seconds = 0.0;
    for (std::size_t first = 0; first < segments.size(); ++first) {
        all_bytes += segments[first].byte_size;
        all_seconds += segment_seconds(segments[first], timescale);
        std::uint64_t bytes = 0;
        double seconds = 0.0;
        for (std::size_t last = first; last < segments.size(); ++last) {
            bytes += segments[last].byte_size;
            seconds += segment_seconds(segments[last], timescale);
            if (seconds > 1.5 * target) {
                break;
            }
            if (seconds > 0.0 && seconds >= 0.5 * target) {
                peak = std::max(peak, static_cast<double>(bytes) * 8.0 / seconds);
            }
        }
    }
    if (peak <= 0.0 && all_seconds > 0.0) {
        peak = static_cast<double>(all_bytes) * 8.0 / all_seconds;
    }
    return static_cast<std::uint64_t>(std::ceil(peak));
}

// The average segment bit rate, in bits/second, which is what HLS's AVERAGE-BANDWIDTH holds: RFC
// 8216 section 4.1 has it as the sizes of all the segments over the duration of the playlist.
[[nodiscard]] inline std::uint64_t average_bandwidth_bps(std::span<const SegmentInfo> segments,
                                                         std::uint32_t timescale) {
    std::uint64_t bytes = 0;
    double seconds = 0.0;
    for (const SegmentInfo& segment : segments) {
        bytes += segment.byte_size;
        seconds += segment_seconds(segment, timescale);
    }
    return seconds > 0.0
               ? static_cast<std::uint64_t>(std::ceil(static_cast<double>(bytes) * 8.0 / seconds))
               : 0;
}

}  // namespace iclforge::containers::mp4::manifest_detail
