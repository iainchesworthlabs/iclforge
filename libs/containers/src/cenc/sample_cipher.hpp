#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "iclforge/base/crypto/aes.hpp"

// How the four schemes of Common Encryption (ISO/IEC 23001-7) encrypt one sample, undone. This
// file knows no box and no container: the MP4 and IAMF readers find out which scheme, which IV and
// which bytes (track_encryption.hpp), and this decrypts them.
//
// The project does not hold the text of the standard. The schemes are written from its public
// contents list and W3C's and Apple's public descriptions, and each reading below was put to
// GPAC, FFmpeg and Shaka Packager as programs. libs/containers/ERRATA.md, "Common Encryption",
// records what each of them did.

namespace iclforge::inline v1::containers::detail::cenc {

enum class Scheme : std::uint8_t {
    kUnknown,
    kCenc,  // AES-CTR over every protected byte
    kCbc1,  // AES-CBC over the whole blocks of each protected range, one chain through the sample
    kCens,  // AES-CTR over the blocks that a pattern picks
    kCbcs,  // AES-CBC over the blocks that a pattern picks, the chain restarted in each range
};

// The scheme that a scheme_type of 'schm' names; kUnknown for any other four characters.
[[nodiscard]] Scheme scheme_of(std::string_view scheme_type);

// The pattern of 'tenc' and 'seig': `crypt` blocks encrypted, then `skip` blocks clear, and again.
struct Pattern {
    std::uint8_t crypt = 0;
    std::uint8_t skip = 0;
};

// The subsample map of a sample, as 'senc' stores it: for each subsample a 16-bit count of clear
// bytes and a 32-bit count of protected bytes after them, big-endian.
inline constexpr std::size_t kSubsampleBytes = 6;

// Decrypts `sample` in place. `subsamples` is the stored map, a whole number of kSubsampleBytes;
// with none, the whole sample is protected. False when the map covers more bytes than the sample
// has, which leaves the sample as it was.
[[nodiscard]] bool decrypt_sample(Scheme scheme, const base::crypto::Aes128& key,
                                  const base::crypto::AesBlock& iv, Pattern pattern,
                                  std::span<const std::byte> subsamples,
                                  std::span<std::byte> sample);

}  // namespace iclforge::containers::detail::cenc
