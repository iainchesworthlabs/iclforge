#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>

// UUIDs for the MXF writer and the IMF package writer.

namespace iclforge::inline v1::iab::detail {

class UidSource {
   public:
    explicit UidSource(std::uint64_t seed) : state_(seed) {}

    // The seed the caller asked for, or one from the system.
    static std::uint64_t seed_or_random(const std::optional<std::uint64_t>& seed) {
        if (seed.has_value()) {
            return *seed;
        }
        std::random_device device;
        return (static_cast<std::uint64_t>(device()) << 32) ^ device();
    }

    // RFC 4122 version 4: random, with the version and variant bits set.
    std::array<std::uint8_t, 16> uuid() {
        std::array<std::uint8_t, 16> id{};
        for (std::size_t i = 0; i < 16; i += 8) {
            const auto v = next();
            for (std::size_t j = 0; j < 8; ++j) {
                id[i + j] = static_cast<std::uint8_t>(v >> (8 * j));
            }
        }
        id[6] = static_cast<std::uint8_t>((id[6] & 0x0F) | 0x40);
        id[8] = static_cast<std::uint8_t>((id[8] & 0x3F) | 0x80);
        return id;
    }

   private:
    // SplitMix64.
    std::uint64_t next() {
        state_ += 0x9E3779B97F4A7C15ULL;
        auto z = state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    std::uint64_t state_;
};

}  // namespace iclforge::iab::detail
