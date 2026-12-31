#pragma once

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/base/crypto/aes.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"

// What the readers' tests of encrypted input share: the files of testdata/protected, which other
// programs encrypted (tools/generators/gen_protected_fixtures.py), a list of keys, and AES-CBC in
// the direction that the library has no use for.

namespace iclforge::inline v1::containers::encrypted_files {

using Bytes = std::vector<std::byte>;
using Keys = std::shared_ptr<const base::crypto::DecryptionKeys>;

// The generators' key, whose key ID is `kKeyId`, and a key that is one bit away from it.
inline constexpr std::string_view kKeyId = "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90";
inline constexpr std::string_view kKey = "00112233445566778899aabbccddeeff";
inline constexpr std::string_view kWrongKey = "00112233445566778899aabbccddeefe";
inline constexpr std::string_view kSampleAesIv = "0102030405060708090a0b0c0d0e0f10";

inline Bytes read_file(const std::string& path) {
    INFO(path);
    std::ifstream in{path, std::ios::binary};
    REQUIRE(in.good());
    const std::vector<char> raw{std::istreambuf_iterator<char>{in},
                                std::istreambuf_iterator<char>{}};
    Bytes out(raw.size());
    std::ranges::transform(raw, out.begin(), [](char c) { return static_cast<std::byte>(c); });
    return out;
}

inline Bytes protected_file(std::string_view name) {
    return read_file(std::string{ICLFORGE_PROTECTED_DIR} + "/" + std::string{name});
}

inline Keys keys_of(std::string_view list) {
    const auto parsed = base::crypto::parse_decryption_keys(std::as_bytes(std::span{list}), "test");
    REQUIRE(parsed.has_value());
    return std::make_shared<const base::crypto::DecryptionKeys>(*parsed);
}

inline Keys key_for(std::string_view key_id, std::string_view key) {
    return keys_of(std::string{key_id} + ":" + std::string{key});
}

inline base::crypto::AesBlock block_of(std::span<const std::byte> bytes) {
    REQUIRE(bytes.size() == base::crypto::kAesBlockBytes);
    base::crypto::AesBlock out{};
    std::ranges::copy(bytes, out.begin());
    return out;
}

// Encrypts the whole blocks of `data` in place, and leaves what is after them.
inline void cbc_encrypt(const base::crypto::Aes128& key, base::crypto::AesBlock chain,
                        std::span<std::byte> data) {
    constexpr std::size_t kBlock = base::crypto::kAesBlockBytes;
    for (std::size_t at = 0; at + kBlock <= data.size(); at += kBlock) {
        for (std::size_t i = 0; i < kBlock; ++i) {
            chain[i] ^= data[at + i];
        }
        chain = key.encrypt(chain);
        std::ranges::copy(chain, data.begin() + static_cast<std::ptrdiff_t>(at));
    }
}

}  // namespace iclforge::containers::encrypted_files
