#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "iclforge/containers/export.hpp"

// TrueHD in an IEC 61937 burst, the way HDMI carries it: MAT 1.0 (Metadata-enhanced Audio
// Transport), the coded bitstream and no metadata beyond it. TH spec §21.1 gives the data type (22)
// and §21.3 the frame size (61,440 bytes) and the number of access units in it (24). It gives no
// syntax: the start, middle and end code words, where each access unit sits, what Pd counts and how
// the words are ordered are all read off the output of FFmpeg's `spdif` muxer for TrueHD, the one
// oracle there is (libs/containers/ERRATA.md, entries M1 to M6). Every constant below carries the
// entry that records it.
//
// The layout, in the payload's own byte order (a burst written as 16-bit little-endian words has
// each pair of bytes swapped relative to this):
//
//     offset 0      20-byte start code
//     offset 30708  12-byte middle code
//     offset 61408  16-byte end code
//     offset 61424  8 bytes of zero stuffing, which Pd does not count
//
// and access units and zero padding everywhere else. A unit's place is its time: the carrier moves
// 2,560 bytes in the time one unit lasts, and a unit starts as many bytes after the one before it
// as their input_timing fields are samples apart. In a stream of even timing that is unit k of a
// burst at 2,560 k. In a stream of uneven timing, which is any whose rate comes near its peak, a
// unit can start anywhere, be longer than 2,560 bytes, have a code word in the middle of it, or
// begin in one burst and end in the next.
//
// The library knows no codec. The only fields of a TrueHD stream read here are an access unit's
// length and input_timing, which open it (TH spec §3.1), and the sync word and sampling rate of a
// major sync, which say how many samples a unit lasts.

namespace iclforge::inline v1::containers::iec61937 {

// One burst, preamble included: the period of a MAT frame in the carrier (TH spec §21.3). ERRATA
// M1.
inline constexpr std::size_t kMatBurstBytes = 61440;
// Pa, Pb, Pc and Pd.
inline constexpr std::size_t kMatPreambleBytes = 8;
// What follows the preamble in a burst.
inline constexpr std::size_t kMatPayloadBytes = kMatBurstBytes - kMatPreambleBytes;
// The access units a burst lasts (TH spec §21.3). In a stream of uneven timing the number that
// start in one burst is more or fewer. ERRATA M2.
inline constexpr std::size_t kMatAccessUnitsPerFrame = 24;
// The bytes of carrier in the time one access unit lasts. ERRATA M3.
inline constexpr std::size_t kMatUnitPeriodBytes = kMatBurstBytes / kMatAccessUnitsPerFrame;
inline constexpr std::size_t kMatStartCodeBytes = 20;
inline constexpr std::size_t kMatMiddleCodeBytes = 12;
inline constexpr std::size_t kMatMiddleCodeOffset = kMatBurstBytes / 2 - kMatMiddleCodeBytes;
inline constexpr std::size_t kMatEndCodeBytes = 16;
// The end code ends where Pd's count ends; the 8 bytes after it are stuffing. ERRATA M4.
inline constexpr std::size_t kMatCountedPayloadBytes = 61424;
inline constexpr std::size_t kMatEndCodeOffset = kMatCountedPayloadBytes - kMatEndCodeBytes;

// Pc: IEC 61937 data type 22 (TH spec §21.1), no other bits. Pd: kMatCountedPayloadBytes. ERRATA
// M4.
inline constexpr std::uint16_t kMatPc = 0x0016;
inline constexpr std::uint16_t kMatPd = 0xEFF0;

enum class MatError : std::uint8_t {
    kNotAnAccessUnit,  // fewer than four bytes, an odd length, or a length field that disagrees
                       // with the bytes
    kNoSync,           // no Pa/Pb preamble where a burst has to start
    kNotMat,           // a preamble whose Pc names another data type
    kTruncatedBurst,   // the carrier ends part-way through a burst
    kBadCode,          // a start, middle or end code that is not the one the layout needs
    kBadAccessUnit,    // bytes where an access unit has to start that cannot be one
};

[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string_view describe(MatError error);

// Places access units in bursts by their input_timing. A burst is in the carrier's order: 16-bit
// little-endian words, Pa 0xF872 first, the order FFmpeg's `spdif` muxer writes and the one a PCM16
// carrier expects.
//
// Two units are taken as not following on, and put one unit's time apart, when their timing says
// that they are more than 90 units (75 ms at 48 kHz) apart: the join of two streams, whose
// input_timing starts again. No stream has a longer gap, because a unit starts to arrive at most
// 75 ms before its decode (TH spec §18.1). So are units before the first major sync, whose sampling
// rate is not known.
class ICLFORGE_CONTAINERS_EXPORT MatPacker {
   public:
    // Adds one access unit (the bytes the elementary stream holds, header first). Returns the
    // bursts that this unit completes, in order: usually none or one, and up to four after a long
    // gap, of which those in the gap hold padding only. A burst is complete when a unit reaches its
    // end, so the last burst of a run of units comes with the unit after them, or from flush().
    [[nodiscard]] std::expected<std::vector<std::vector<std::byte>>, MatError> push(
        std::span<const std::byte> access_unit);

    // The burst that holds the last of the units pushed, the rest of it zero padding; nothing when
    // every unit pushed is in a burst already returned. FFmpeg's muxer drops this burst. The next
    // unit pushed starts a new one. ERRATA M5.
    [[nodiscard]] std::optional<std::vector<std::byte>> flush();

    // The units that have bytes in the burst being filled: 0 when flush() has nothing to return.
    [[nodiscard]] std::size_t pending() const { return held_; }

   private:
    [[nodiscard]] std::vector<std::byte> take_burst();

    // The burst being filled, in natural order.
    std::vector<std::byte> burst_ = std::vector<std::byte>(kMatBurstBytes);
    std::size_t held_ = 0;
    // Offsets in burst_: where the next byte may go, and where the timing of the last unit put its
    // start, which is behind the end of burst_ taken last when it started in an earlier one.
    std::int64_t cursor_ = 0;
    std::int64_t unit_start_ = 0;
    bool started_ = false;
    std::uint16_t input_timing_ = 0;
    // The samples an access unit lasts, from the last major sync; 0 before the first.
    int unit_samples_ = 0;
};

// All of a stream's access units packed into bursts, the last one padded (MatPacker::flush).
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<std::vector<std::byte>, MatError>
wrap_mat_stream(std::span<const std::span<const std::byte>> access_units);

// The access units of a carrier of MAT bursts, in order. Accepts either word order, found from the
// first burst's Pa and Pb. Every start, middle and end code must be the expected one.
//
// A carrier cut from a longer one can begin and end inside an access unit. A unit that the end cuts
// is left out, and so is everything before the first major sync, where a decoder has to start. A
// carrier with no major sync is read from its first byte.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT
    std::expected<std::vector<std::vector<std::byte>>, MatError>
    unwrap_mat_stream(std::span<const std::byte> carrier);

}  // namespace iclforge::containers::iec61937
