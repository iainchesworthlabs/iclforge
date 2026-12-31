#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

// How a wrong key shows: what comes out does not start as the codec's frames do. The readers know
// no codec beyond the name a track gives it, and these two fixed forms are all they look at.

namespace iclforge::inline v1::containers::detail {

// An AC-3 or E-AC-3 frame starts with the syncword (TS 102 366 section 5.3.1).
[[nodiscard]] inline bool starts_with_ac3_syncword(std::span<const std::byte> frame) {
    return frame.size() >= 2 && frame[0] == std::byte{0x0B} && frame[1] == std::byte{0x77};
}

// TrueHD and MLP: whole access units end to end, each with its length in 16-bit words in the last
// 12 bits of its first two bytes (access_unit_length).
[[nodiscard]] inline bool is_mlp_access_units(std::span<const std::byte> frame) {
    constexpr std::size_t kSmallestUnit = 4;
    std::size_t at = 0;
    while (frame.size() - at >= kSmallestUnit) {
        const std::size_t words = ((std::to_integer<std::size_t>(frame[at]) & 0x0FU) << 8U) |
                                  std::to_integer<std::size_t>(frame[at + 1]);
        if (2 * words < kSmallestUnit || 2 * words > frame.size() - at) {
            return false;
        }
        at += 2 * words;
    }
    return at == frame.size() && at != 0;
}

// The fields that the start of an AC-4 frame (ac4_toc(), TS 103 190-2 section 6.2.1.1) and the
// 'dac4' box of its track (Annex E.6, `box` is the box's body) both have: the bitstream version,
// the base sampling frequency and the frame rate, 7 bits in all. True too when the two cannot be
// compared: a later version of either layout, or fewer bytes than the fields need.
[[nodiscard]] inline bool agrees_with_dac4(std::span<const std::byte> frame,
                                           std::span<const std::byte> box) {
    constexpr unsigned kLastBoxVersion = 1;
    constexpr unsigned kLastBitstreamVersion = 2;
    constexpr std::size_t kBytes = 3;
    if (frame.size() < kBytes || box.size() < kBytes) {
        return true;
    }
    const auto first_bits = [](std::span<const std::byte> bytes) {
        return (std::to_integer<unsigned>(bytes[0]) << 16U) |
               (std::to_integer<unsigned>(bytes[1]) << 8U) | std::to_integer<unsigned>(bytes[2]);
    };
    // The `count` bits at `at` of the 24 above.
    const auto field = [](unsigned bits, unsigned at, unsigned count) {
        return (bits >> (24U - at - count)) & ((1U << count) - 1U);
    };
    // ac4_dsi_version(3), bitstream_version(7), fs_index(1), frame_rate_index(4)
    const unsigned dsi = first_bits(box);
    if (field(dsi, 0, 3) > kLastBoxVersion || field(dsi, 3, 7) > kLastBitstreamVersion) {
        return true;
    }
    // bitstream_version(2), sequence_counter(10), b_wait_frames(1), and with that bit set
    // wait_frames(3) and, when it is not 0, 2 more bits. Then fs_index(1), frame_rate_index(4).
    const unsigned toc = first_bits(frame);
    unsigned at = 13;
    if (field(toc, 12, 1) != 0) {
        at += field(toc, 13, 3) != 0 ? 5U : 3U;
    }
    return field(toc, 0, 2) == field(dsi, 3, 7) && field(toc, at, 5) == field(dsi, 10, 5);
}

}  // namespace iclforge::containers::detail
