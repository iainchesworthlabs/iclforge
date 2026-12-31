#include "iclforge/truehd/core/crc.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace iclforge::inline v1::truehd {

namespace {

// MSB-first, non-reflected CRC tables for polynomial `poly` (the polynomial without its top bit).
constexpr std::array<std::uint16_t, 256> make_crc16_table(std::uint16_t poly) {
    std::array<std::uint16_t, 256> table{};
    for (unsigned i = 0; i < 256; ++i) {
        auto reg = static_cast<std::uint16_t>(i << 8U);
        for (int bit = 0; bit < 8; ++bit) {
            reg = (reg & 0x8000U) != 0 ? static_cast<std::uint16_t>((reg << 1U) ^ poly)
                                       : static_cast<std::uint16_t>(reg << 1U);
        }
        table[i] = reg;
    }
    return table;
}

constexpr std::array<std::uint8_t, 256> make_crc8_table(std::uint8_t poly) {
    std::array<std::uint8_t, 256> table{};
    for (unsigned i = 0; i < 256; ++i) {
        auto reg = static_cast<std::uint8_t>(i);
        for (int bit = 0; bit < 8; ++bit) {
            reg = (reg & 0x80U) != 0 ? static_cast<std::uint8_t>((reg << 1U) ^ poly)
                                     : static_cast<std::uint8_t>(reg << 1U);
        }
        table[i] = reg;
    }
    return table;
}

// The substream CRC takes kCrcSlices bytes a step (slicing): table k holds the register that a byte
// leaves after k further zero bytes, so that a register and the next kCrcSlices bytes combine in
// kCrcSlices independent lookups. Table 0 is the plain byte-at-a-time table. Each slice is 256
// bytes of flash.
constexpr std::size_t kCrcSlices = 8;

constexpr std::array<std::array<std::uint8_t, 256>, kCrcSlices> make_crc8_slices(
    const std::array<std::uint8_t, 256>& table) {
    std::array<std::array<std::uint8_t, 256>, kCrcSlices> slices{};
    slices[0] = table;
    for (std::size_t k = 1; k < kCrcSlices; ++k) {
        for (std::size_t i = 0; i < 256; ++i) {
            slices[k][i] = table[slices[k - 1][i]];
        }
    }
    return slices;
}

constexpr auto kCrc16Table = make_crc16_table(0x002D);
constexpr auto kCrc8SubstreamSlices = make_crc8_slices(make_crc8_table(0x63));
constexpr auto kBlockHeaderTable = make_crc8_table(0x1D);  // the block header CRC, a byte a step

// A table wrong for a known input fails the build rather than a test (CONTRIBUTING.md): the first
// entries of a CRC table are fixed by the polynomial alone.
static_assert(kCrc16Table[1] == 0x002D);
static_assert(kCrc8SubstreamSlices[0][1] == 0x63);
static_assert(kBlockHeaderTable[1] == 0x1D);

[[nodiscard]] std::uint8_t bit_at(std::span<const std::byte> data, std::size_t bit) noexcept {
    const std::size_t byte = bit >> 3U;
    if (byte >= data.size()) {
        return 0;
    }
    return static_cast<std::uint8_t>((std::to_integer<unsigned>(data[byte]) >> (7U - (bit & 7U))) &
                                     1U);
}

}  // namespace

std::uint16_t major_sync_crc(std::span<const std::byte> covered) noexcept {
    if (covered.size() < 2) {
        return 0;
    }
    std::uint16_t reg = 0;
    const std::size_t run = covered.size() - 2;
    for (std::size_t i = 0; i < run; ++i) {
        reg = static_cast<std::uint16_t>(
            (reg << 8U) ^
            kCrc16Table[((reg >> 8U) ^ std::to_integer<unsigned>(covered[i])) & 0xFFU]);
    }
    const auto last = static_cast<std::uint16_t>((std::to_integer<unsigned>(covered[run]) << 8U) |
                                                 std::to_integer<unsigned>(covered[run + 1]));
    return static_cast<std::uint16_t>(reg ^ last);
}

std::uint8_t restart_header_crc(std::span<const std::byte> data, std::size_t first_bit,
                                std::size_t crc_bit) noexcept {
    // The register runs over every covered bit but the last eight; headers are rare, so bit by bit.
    constexpr std::uint8_t kPoly = 0x1D;
    std::uint8_t reg = 0;
    if (crc_bit < first_bit + 8) {
        return 0;
    }
    const std::size_t run_end = crc_bit - 8;
    for (std::size_t bit = first_bit; bit < run_end; ++bit) {
        const bool feedback = ((reg >> 7U) & 1U) != (bit_at(data, bit) != 0);
        reg = static_cast<std::uint8_t>(reg << 1U);
        if (feedback) {
            reg ^= kPoly;
        }
    }
    std::uint8_t last = 0;
    for (std::size_t bit = run_end; bit < crc_bit; ++bit) {
        last = static_cast<std::uint8_t>((last << 1U) | bit_at(data, bit));
    }
    return static_cast<std::uint8_t>(reg ^ last);
}

std::uint8_t block_header_crc(std::span<const std::byte> data, std::size_t first_bit,
                              std::size_t end_bit) noexcept {
    constexpr std::uint8_t kPoly = 0x1D;
    std::uint8_t reg = 0xA2;
    const auto step = [&reg](unsigned in) noexcept {
        const bool top = (reg & 0x80U) != 0;
        reg = static_cast<std::uint8_t>((static_cast<unsigned>(reg) << 1U) | in);
        if (top) {
            reg ^= kPoly;
        }
    };
    std::size_t bit = first_bit;
    // The bits up to the first byte boundary, one at a time.
    for (; bit < end_bit && (bit & 7U) != 0; ++bit) {
        step(bit_at(data, bit));
    }
    // A whole byte shifts in as the register run through eight zero bits, with the byte XORed in
    // (the byte's bits never reach the top before the eighth step). Only bytes the data holds: the
    // bits past its end read as zero, and those go through below.
    for (; bit + 8 <= end_bit && (bit >> 3U) < data.size(); bit += 8) {
        reg = static_cast<std::uint8_t>(kBlockHeaderTable[reg] ^
                                        std::to_integer<unsigned>(data[bit >> 3U]));
    }
    for (; bit < end_bit; ++bit) {
        step(bit_at(data, bit));
    }
    return reg;
}

std::uint8_t substream_parity(std::span<const std::byte> payload) noexcept {
    // XOR is the same in any order, so the payload is folded a machine word at a time (two words
    // in flight) and the word's bytes are folded together at the end.
    using Word = std::size_t;
    constexpr std::size_t kWord = sizeof(Word);
    const std::byte* const data = payload.data();
    const std::size_t size = payload.size();
    Word even = 0;
    Word odd = 0;
    std::size_t i = 0;
    for (; i + 2 * kWord <= size; i += 2 * kWord) {
        Word a = 0;
        Word b = 0;
        std::memcpy(&a, data + i, kWord);
        std::memcpy(&b, data + i + kWord, kWord);
        even ^= a;
        odd ^= b;
    }
    if (i + kWord <= size) {
        Word a = 0;
        std::memcpy(&a, data + i, kWord);
        even ^= a;
        i += kWord;
    }
    Word folded = even ^ odd;
    for (unsigned bits = kWord * 4U; bits >= 8U; bits /= 2U) {
        folded ^= folded >> bits;
    }
    auto xor_all = static_cast<std::uint8_t>(folded & 0xFFU);
    for (; i < size; ++i) {
        xor_all ^= static_cast<std::uint8_t>(data[i]);
    }
    return static_cast<std::uint8_t>(xor_all ^ 0xA9U);
}

std::uint8_t substream_crc(std::span<const std::byte> payload) noexcept {
    if (payload.empty()) {
        return 0;
    }
    static_assert(kCrcSlices == 8);
    const auto& t = kCrc8SubstreamSlices;
    const auto& s0 = t[0];
    const std::byte* const data = payload.data();
    std::uint8_t reg = 0x3C;
    const std::size_t run = payload.size() - 1;
    std::size_t i = 0;
    for (; i + kCrcSlices <= run; i += kCrcSlices) {
        reg = static_cast<std::uint8_t>(t[7][reg ^ std::to_integer<unsigned>(data[i])] ^
                                        t[6][std::to_integer<unsigned>(data[i + 1])] ^
                                        t[5][std::to_integer<unsigned>(data[i + 2])] ^
                                        t[4][std::to_integer<unsigned>(data[i + 3])] ^
                                        t[3][std::to_integer<unsigned>(data[i + 4])] ^
                                        t[2][std::to_integer<unsigned>(data[i + 5])] ^
                                        t[1][std::to_integer<unsigned>(data[i + 6])] ^
                                        s0[std::to_integer<unsigned>(data[i + 7])]);
    }
    for (; i < run; ++i) {
        reg = s0[reg ^ std::to_integer<unsigned>(data[i])];
    }
    return static_cast<std::uint8_t>(reg ^ std::to_integer<unsigned>(data[run]));
}

std::uint8_t extra_data_check_nibble(std::uint32_t extra_data_length) noexcept {
    return static_cast<std::uint8_t>(
        ((extra_data_length >> 8U) ^ (extra_data_length >> 4U) ^ extra_data_length ^ 0xFU) & 0xFU);
}

}  // namespace iclforge::truehd
