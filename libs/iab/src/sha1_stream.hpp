#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

// SHA-1 (FIPS 180-4) over data that arrives in pieces, for the digests of the CPL and the Packing
// List: ST 2067-2:2020 Table J.2 has no other algorithm. It says that a file arrived as it was sent
// and proves nothing about who sent it. iclforge::base has a one-shot sha1(), which wants the whole
// file in memory; a track file can be many gigabytes.

namespace iclforge::inline v1::iab::detail {

class Sha1Stream {
   public:
    void update(std::span<const std::byte> data) {
        length_ += data.size();
        for (const auto b : data) {
            block_[used_++] = std::to_integer<std::uint8_t>(b);
            if (used_ == block_.size()) {
                process();
            }
        }
    }

    // 5.1.1's padding, then the digest. The object is spent afterwards.
    [[nodiscard]] std::array<std::uint8_t, 20> finish() {
        const auto bits = length_ * 8;
        pad(0x80);
        while (used_ != 56) {
            pad(0);
        }
        for (int shift = 56; shift >= 0; shift -= 8) {
            pad(static_cast<std::uint8_t>(bits >> shift));
        }
        std::array<std::uint8_t, 20> out{};
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i] = static_cast<std::uint8_t>(h_[i / 4] >> (24 - 8 * (i % 4)));
        }
        return out;
    }

   private:
    void pad(std::uint8_t b) {
        block_[used_++] = b;
        if (used_ == block_.size()) {
            process();
        }
    }

    // 6.1.2.
    void process() {
        std::array<std::uint32_t, 80> w{};
        for (std::size_t t = 0; t < 16; ++t) {
            w[t] = static_cast<std::uint32_t>(block_[4 * t]) << 24 |
                   static_cast<std::uint32_t>(block_[4 * t + 1]) << 16 |
                   static_cast<std::uint32_t>(block_[4 * t + 2]) << 8 | block_[4 * t + 3];
        }
        for (std::size_t t = 16; t < w.size(); ++t) {
            w[t] = std::rotl(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);
        }
        auto [a, b, c, d, e] = h_;
        for (std::size_t t = 0; t < w.size(); ++t) {
            const auto f = t < 20              ? ((b & c) | (~b & d))
                           : t < 40 || t >= 60 ? (b ^ c ^ d)
                                               : ((b & c) | (b & d) | (c & d));
            constexpr std::array<std::uint32_t, 4> k{0x5A827999U, 0x6ED9EBA1U, 0x8F1BBCDCU,
                                                     0xCA62C1D6U};
            const auto next = std::rotl(a, 5) + f + e + k[t / 20] + w[t];
            e = d;
            d = c;
            c = std::rotl(b, 30);
            b = a;
            a = next;
        }
        h_[0] += a;
        h_[1] += b;
        h_[2] += c;
        h_[3] += d;
        h_[4] += e;
        used_ = 0;
    }

    std::array<std::uint32_t, 5> h_{0x67452301U, 0xEFCDAB89U, 0x98BADCFEU, 0x10325476U,
                                    0xC3D2E1F0U};
    std::array<std::uint8_t, 64> block_{};
    std::size_t used_ = 0;
    std::uint64_t length_ = 0;
};

}  // namespace iclforge::iab::detail
