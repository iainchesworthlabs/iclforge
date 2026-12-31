#pragma once

// The keys that an operator supplies to read protected media: for each key ID, the 128-bit key
// that the media was encrypted with. The container readers (iclforge::containers) take them in
// their ReadOptions.
//
// The operator already has the keys. Nothing here asks a licence server for one, takes one out of
// a file, or gets round a protection: without the key, a protected track is not read.
//
// A key is never written anywhere. The errors below name the source and the line, not what is on
// it, and the memory that held a key is overwritten before it is freed. A key ID is public (the
// file it belongs to states it), so a message may show one.

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "iclforge/base/crypto/aes.hpp"
#include "iclforge/base/crypto/signing_key.hpp"
#include "iclforge/base/export.hpp"

namespace iclforge::inline v1::base::crypto {

class ICLFORGE_BASE_EXPORT DecryptionKeys {
   public:
    // HLS SAMPLE-AES: a transport stream has no key ID, and its initialisation vector is in the
    // playlist, not in the stream.
    struct SampleAes {
        Aes128 cipher;
        AesBlock iv;
    };

    // Common Encryption and WebM: the key for a key ID. A key ID of Common Encryption has 16
    // bytes; one of Matroska has any length. A second key for the same ID replaces the first.
    void add(std::span<const std::byte> key_id, std::span<const std::byte, kAesBlockBytes> key);
    [[nodiscard]] const Aes128* find(std::span<const std::byte> key_id) const noexcept;

    void set_sample_aes(std::span<const std::byte, kAesBlockBytes> key, const AesBlock& iv);
    [[nodiscard]] const std::optional<SampleAes>& sample_aes() const noexcept {
        return sample_aes_;
    }

    // DVB-CISSA (ETSI TS 103 127): the control words of the even and the odd
    // transport_scrambling_control value. One fixed control word is the same for both.
    void set_cissa_even(std::span<const std::byte, kAesBlockBytes> key);
    void set_cissa_odd(std::span<const std::byte, kAesBlockBytes> key);
    [[nodiscard]] const std::optional<Aes128>& cissa_even() const noexcept { return cissa_even_; }
    [[nodiscard]] const std::optional<Aes128>& cissa_odd() const noexcept { return cissa_odd_; }

    [[nodiscard]] bool empty() const noexcept;

    // Adds the keys of `other`, which replace those already here for the same use.
    void merge(const DecryptionKeys& other);

   private:
    struct Entry {
        std::vector<std::byte> key_id;
        Aes128 cipher;
    };
    std::vector<Entry> entries_;
    std::optional<SampleAes> sample_aes_;
    std::optional<Aes128> cissa_even_;
    std::optional<Aes128> cissa_odd_;
};

// Reads a list of keys. An entry is one of these, with every value in hexadecimal:
//
//   <key ID>:<key>            Common Encryption and WebM (a key ID may have the hyphens of a UUID)
//   sample-aes:<key>:<IV>     HLS SAMPLE-AES in a transport stream
//   cissa:<key>               DVB-CISSA with one fixed control word
//   cissa-even:<key>          DVB-CISSA, the even control word
//   cissa-odd:<key>           DVB-CISSA, the odd control word
//
// White space, a comma or a semicolon ends an entry, and `#` starts a comment that goes on to the
// end of the line. `source` is what an error calls the list.
[[nodiscard]] ICLFORGE_BASE_EXPORT std::expected<DecryptionKeys, KeyLoadError>
parse_decryption_keys(std::span<const std::byte> text, std::string_view source);

// Reads the keys from the file at `explicit_path`, or, when that is empty, from the file that
// $ICLFORGE_DECRYPTION_KEYS_FILE names, or from the list in $ICLFORGE_DECRYPTION_KEYS. With none
// of them the error is KeyErrorKind::kAbsent.
[[nodiscard]] ICLFORGE_BASE_EXPORT std::expected<DecryptionKeys, KeyLoadError>
load_decryption_keys(std::string_view explicit_path);

}  // namespace iclforge::base::crypto
