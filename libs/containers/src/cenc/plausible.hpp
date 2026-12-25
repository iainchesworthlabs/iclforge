#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

// How a wrong key shows: what comes out does not start as the codec's frames do. The readers know
// no codec beyond the name a track gives it, and these two fixed forms are all they look at.

namespace iclforge::containers::detail {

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

}  // namespace iclforge::containers::detail
