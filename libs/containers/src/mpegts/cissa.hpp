#pragma once

#include <array>
#include <cstddef>
#include <span>

#include "iclforge/base/crypto/aes.hpp"

namespace iclforge::inline v1::containers::mpegts::detail {

// Descrambles in place one run of DVB-CISSA version 1 (ETSI TS 103 127 section 6.3): the payload of
// a transport stream packet, or the part of a PES packet's payload that is in one. AES-128 in CBC
// mode with a fixed IV over the whole blocks; the 0 to 15 bytes after them are clear.
inline void cissa_descramble(const base::crypto::Aes128& control_word,
                             std::span<std::byte> payload) {
    // Section 6.3.1.2: "DVBTMCPTAESCISSA".
    base::crypto::AesBlock chain{std::byte{0x44}, std::byte{0x56}, std::byte{0x42}, std::byte{0x54},
                                 std::byte{0x4D}, std::byte{0x43}, std::byte{0x50}, std::byte{0x54},
                                 std::byte{0x41}, std::byte{0x45}, std::byte{0x53}, std::byte{0x43},
                                 std::byte{0x49}, std::byte{0x53}, std::byte{0x53}, std::byte{0x41}};
    base::crypto::aes128_cbc_decrypt(control_word, chain, payload);
}

}  // namespace iclforge::containers::mpegts::detail
