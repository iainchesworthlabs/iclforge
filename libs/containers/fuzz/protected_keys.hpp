#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <string_view>

#include "iclforge/base/crypto/decryption_keys.hpp"

// The keys of the protected seeds, the same as testdata/protected/keys.txt: with them the harnesses
// reach what is behind a refusal (the sample tables of Common Encryption, the subsample maps, the
// key groups, the scrambled packets), whose sizes and offsets are also the file's say-so. They are
// test values and unlock nothing else.

namespace iclforge::inline v1::fuzz {

inline std::shared_ptr<const base::crypto::DecryptionKeys> protected_keys() {
    static const auto keys = [] {
        constexpr std::string_view kList =
            "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90:00112233445566778899aabbccddeeff\n"
            "b2c3d4e5-f607-1829-3a4b-5c6d7e8f90a1:112233445566778899aabbccddeeff00\n"
            "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0:ffeeddccbbaa99887766554433221100\n"
            "sample-aes:00112233445566778899aabbccddeeff:0102030405060708090a0b0c0d0e0f10\n"
            "cissa:00112233445566778899aabbccddeeff\n";
        const auto parsed =
            base::crypto::parse_decryption_keys(std::as_bytes(std::span{kList}), "seeds");
        return std::make_shared<const base::crypto::DecryptionKeys>(parsed.value());
    }();
    return keys;
}

}  // namespace iclforge::fuzz
