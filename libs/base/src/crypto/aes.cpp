#include "iclforge/base/crypto/aes.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

#include "crypto/wipe.hpp"

namespace iclforge::inline v1::base::crypto {
namespace {

// Every table below is computed from its definition in FIPS 197, so there is no table to mistype.

// Multiplication by x in GF(2^8) with the polynomial x^8 + x^4 + x^3 + x + 1 (section 4.2.1).
constexpr std::uint8_t xtime(std::uint8_t a) {
    const unsigned int doubled = static_cast<unsigned int>(a) << 1U;
    return static_cast<std::uint8_t>(doubled ^ ((a & 0x80U) != 0 ? 0x1BU : 0U));
}

constexpr std::uint8_t multiply(std::uint8_t a, std::uint8_t b) {
    std::uint8_t product = 0;
    for (; b != 0; b = static_cast<std::uint8_t>(b >> 1U)) {
        if ((b & 1U) != 0) {
            product = static_cast<std::uint8_t>(product ^ a);
        }
        a = xtime(a);
    }
    return product;
}

using ByteTable = std::array<std::uint8_t, 256>;
using WordTable = std::array<std::uint32_t, 256>;

// Section 5.1.1: the multiplicative inverse (zero stays zero) and then the affine transformation.
// The powers of 3, a generator of the field, give the inverses: 3^i times 3^(255-i) is 1.
consteval ByteTable make_sbox() {
    std::array<std::uint8_t, 255> powers{};
    std::uint8_t power = 1;
    for (auto& entry : powers) {
        entry = power;
        power = multiply(power, 3);
    }
    ByteTable sbox{};
    sbox[0] = 0x63;
    for (std::size_t i = 0; i < powers.size(); ++i) {
        const std::uint8_t b = powers[(powers.size() - i) % powers.size()];
        sbox[powers[i]] = static_cast<std::uint8_t>(b ^ std::rotl(b, 1) ^ std::rotl(b, 2) ^
                                                    std::rotl(b, 3) ^ std::rotl(b, 4) ^ 0x63);
    }
    return sbox;
}

consteval ByteTable make_inverse_sbox(const ByteTable& sbox) {
    ByteTable inverse{};
    for (std::size_t i = 0; i < sbox.size(); ++i) {
        inverse[sbox[i]] = static_cast<std::uint8_t>(i);
    }
    return inverse;
}

constexpr std::uint32_t word(std::uint8_t a, std::uint8_t b, std::uint8_t c, std::uint8_t d) {
    return (static_cast<std::uint32_t>(a) << 24U) | (static_cast<std::uint32_t>(b) << 16U) |
           (static_cast<std::uint32_t>(c) << 8U) | d;
}

// One column of SubBytes and MixColumns together, for a byte in the first row (sections 5.1.1 and
// 5.1.3). The other rows are the same word rotated.
consteval WordTable make_round_table(const ByteTable& sbox, std::uint8_t m0, std::uint8_t m1,
                                     std::uint8_t m2, std::uint8_t m3) {
    WordTable table{};
    for (std::size_t i = 0; i < table.size(); ++i) {
        const std::uint8_t s = sbox[i];
        table[i] = word(multiply(s, m0), multiply(s, m1), multiply(s, m2), multiply(s, m3));
    }
    return table;
}

constexpr ByteTable kSbox = make_sbox();
constexpr ByteTable kInverseSbox = make_inverse_sbox(kSbox);
constexpr WordTable kEncryptRound = make_round_table(kSbox, 2, 1, 1, 3);
constexpr WordTable kDecryptRound = make_round_table(kInverseSbox, 14, 9, 13, 11);

constexpr std::size_t kRounds = 10;

using State = std::array<std::uint32_t, 4>;

[[nodiscard]] std::uint32_t load(std::span<const std::byte> bytes, std::size_t at) {
    return word(std::to_integer<std::uint8_t>(bytes[at]),
                std::to_integer<std::uint8_t>(bytes[at + 1]),
                std::to_integer<std::uint8_t>(bytes[at + 2]),
                std::to_integer<std::uint8_t>(bytes[at + 3]));
}

[[nodiscard]] constexpr std::size_t byte_of(std::uint32_t value, unsigned row) {
    return (value >> (24U - 8U * row)) & 0xFFU;
}

[[nodiscard]] constexpr std::uint32_t substitute(const ByteTable& box, std::uint32_t a,
                                                 std::uint32_t b, std::uint32_t c,
                                                 std::uint32_t d) {
    return word(box[byte_of(a, 0)], box[byte_of(b, 1)], box[byte_of(c, 2)], box[byte_of(d, 3)]);
}

// The rounds of either direction. `step` is how many columns to the right the next row's byte comes
// from: 1 for ShiftRows (section 5.1.2) and 3 for InvShiftRows (section 5.3.1).
template <std::size_t step>
[[nodiscard]] AesBlock run_rounds(const AesBlock& block, const std::uint32_t* schedule,
                                  const WordTable& round_table, const ByteTable& last_box) {
    State state{};
    for (std::size_t c = 0; c < 4; ++c) {
        state[c] = load(block, 4 * c) ^ schedule[c];
    }
    for (std::size_t round = 1; round < kRounds; ++round) {
        State next{};
        for (std::size_t c = 0; c < 4; ++c) {
            next[c] = round_table[byte_of(state[c], 0)] ^
                      std::rotr(round_table[byte_of(state[(c + step) % 4], 1)], 8) ^
                      std::rotr(round_table[byte_of(state[(c + 2 * step) % 4], 2)], 16) ^
                      std::rotr(round_table[byte_of(state[(c + 3 * step) % 4], 3)], 24) ^
                      schedule[4 * round + c];
        }
        state = next;
    }
    AesBlock out{};
    for (std::size_t c = 0; c < 4; ++c) {
        const std::uint32_t column =
            substitute(last_box, state[c], state[(c + step) % 4], state[(c + 2 * step) % 4],
                       state[(c + 3 * step) % 4]) ^
            schedule[4 * kRounds + c];
        for (unsigned row = 0; row < 4; ++row) {
            out[4 * c + row] = static_cast<std::byte>(byte_of(column, row));
        }
    }
    return out;
}

}  // namespace

Aes128::Aes128(std::span<const std::byte, kAesBlockBytes> key) noexcept {
    // Section 5.2, KeyExpansion.
    for (std::size_t i = 0; i < 4; ++i) {
        encrypt_schedule_[i] = load(key, 4 * i);
    }
    std::uint8_t round_constant = 1;
    for (std::size_t i = 4; i < kScheduleWords; ++i) {
        std::uint32_t previous = encrypt_schedule_[i - 1];
        if (i % 4 == 0) {
            previous = std::rotl(previous, 8);
            previous = substitute(kSbox, previous, previous, previous, previous) ^
                       (static_cast<std::uint32_t>(round_constant) << 24U);
            round_constant = xtime(round_constant);
        }
        encrypt_schedule_[i] = encrypt_schedule_[i - 4] ^ previous;
    }
    // Section 5.3.5: the same words with the rounds in reverse, InvMixColumns over all but the first
    // and the last. kDecryptRound undoes a substitution as it mixes, so SubBytes goes first.
    for (std::size_t round = 0; round <= kRounds; ++round) {
        for (std::size_t c = 0; c < 4; ++c) {
            const std::uint32_t source = encrypt_schedule_[4 * (kRounds - round) + c];
            std::uint32_t mixed = source;
            if (round != 0 && round != kRounds) {
                mixed = 0;
                for (unsigned row = 0; row < 4; ++row) {
                    mixed ^= std::rotr(kDecryptRound[kSbox[byte_of(source, row)]],
                                       static_cast<int>(8 * row));
                }
            }
            decrypt_schedule_[4 * round + c] = mixed;
        }
    }
}

Aes128::~Aes128() {
    wipe(encrypt_schedule_.data(), sizeof encrypt_schedule_);
    wipe(decrypt_schedule_.data(), sizeof decrypt_schedule_);
}

AesBlock Aes128::encrypt(const AesBlock& block) const noexcept {
    return run_rounds<1>(block, encrypt_schedule_.data(), kEncryptRound, kSbox);
}

AesBlock Aes128::decrypt(const AesBlock& block) const noexcept {
    return run_rounds<3>(block, decrypt_schedule_.data(), kDecryptRound, kInverseSbox);
}

Aes128Ctr::~Aes128Ctr() {
    wipe(key_stream_.data(), key_stream_.size());
}

void Aes128Ctr::apply(std::span<std::byte> data) noexcept {
    for (std::byte& value : data) {
        if (used_ == kAesBlockBytes) {
            key_stream_ = cipher_->encrypt(counter_);
            used_ = 0;
            for (std::size_t i = kAesBlockBytes; i-- > kAesBlockBytes / 2;) {
                counter_[i] = static_cast<std::byte>(std::to_integer<unsigned>(counter_[i]) + 1U);
                if (counter_[i] != std::byte{0}) {
                    break;
                }
            }
        }
        value ^= key_stream_[used_++];
    }
}

void aes128_cbc_decrypt(const Aes128& cipher, AesBlock& chain, std::span<std::byte> data) noexcept {
    for (std::size_t at = 0; data.size() - at >= kAesBlockBytes; at += kAesBlockBytes) {
        AesBlock coded{};
        for (std::size_t i = 0; i < kAesBlockBytes; ++i) {
            coded[i] = data[at + i];
        }
        const AesBlock plain = cipher.decrypt(coded);
        for (std::size_t i = 0; i < kAesBlockBytes; ++i) {
            data[at + i] = plain[i] ^ chain[i];
        }
        chain = coded;
    }
}

}  // namespace iclforge::base::crypto
