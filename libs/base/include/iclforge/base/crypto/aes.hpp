#pragma once

// AES-128 (FIPS 197) and the two modes of NIST SP 800-38A that protected media uses: counter (CTR)
// and cipher block chaining (CBC), CBC in the decrypting direction only. iclforge::containers
// decrypts the samples of a protected track with these, with a key that the operator supplies
// (decryption_keys.hpp); nothing in the project encrypts media.
//
// Not for a secret that an attacker on the same machine times. The tables are looked up with
// indexes that depend on the key, which leaves a trace in the processor's cache. A caller that
// decrypts a file for the person who holds its key has nothing to hide from that person; a server
// that decrypts for strangers would.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "iclforge/base/export.hpp"

namespace iclforge::inline v1::base::crypto {

inline constexpr std::size_t kAesBlockBytes = 16;

using AesBlock = std::array<std::byte, kAesBlockBytes>;

// The key schedules of one 128-bit key. Writes zeros over them when it is destroyed.
class ICLFORGE_BASE_EXPORT Aes128 {
   public:
    explicit Aes128(std::span<const std::byte, kAesBlockBytes> key) noexcept;
    ~Aes128();
    Aes128(const Aes128&) = default;
    Aes128& operator=(const Aes128&) = default;

    // FIPS 197 section 5.1 (Cipher) and section 5.3.5 (EquivalentInverseCipher).
    [[nodiscard]] AesBlock encrypt(const AesBlock& block) const noexcept;
    [[nodiscard]] AesBlock decrypt(const AesBlock& block) const noexcept;

   private:
    static constexpr std::size_t kScheduleWords = 44;
    std::array<std::uint32_t, kScheduleWords> encrypt_schedule_{};
    std::array<std::uint32_t, kScheduleWords> decrypt_schedule_{};
};

// CTR (SP 800-38A section 6.5), which is the same operation in both directions. The counter block
// is a fixed first half and a 64-bit big-endian block counter in the second half, which returns to
// zero after its last value and leaves the first half as it is: the counter that Common Encryption
// and WebM use. Keeps its place in the key stream, so that bytes that are not next to each other
// can be one message.
class ICLFORGE_BASE_EXPORT Aes128Ctr {
   public:
    // `cipher` must outlive this.
    Aes128Ctr(const Aes128& cipher, const AesBlock& counter_block) noexcept
        : cipher_(&cipher), counter_(counter_block) {}
    ~Aes128Ctr();
    Aes128Ctr(const Aes128Ctr&) = default;
    Aes128Ctr& operator=(const Aes128Ctr&) = default;

    void apply(std::span<std::byte> data) noexcept;

   private:
    const Aes128* cipher_;
    AesBlock counter_;
    AesBlock key_stream_{};
    std::size_t used_ = kAesBlockBytes;  // bytes of key_stream_ that are spent
};

// CBC decryption (SP 800-38A section 6.2) of the whole blocks of `data`, in place. Bytes after the
// last whole block are left as they are. `chain` is the initialisation vector on the way in and the
// last ciphertext block on the way out, so that a later call goes on with the same message.
ICLFORGE_BASE_EXPORT void aes128_cbc_decrypt(const Aes128& cipher, AesBlock& chain,
                                             std::span<std::byte> data) noexcept;

}  // namespace iclforge::base::crypto
