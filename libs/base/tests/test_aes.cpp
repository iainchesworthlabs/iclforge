// AES-128 and its modes, against the published examples: FIPS 197 appendix C.1, and the CBC and CTR
// examples of NIST SP 800-38A appendix F.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "crypto_test_support.hpp"
#include "iclforge/base/crypto/aes.hpp"

namespace {

namespace crypto = iclforge::base::crypto;
using crypto::AesBlock;
using iclforge::test::crypto::array_from_hex;
using iclforge::test::crypto::from_hex;
using iclforge::test::crypto::to_hex;

// SP 800-38A appendix F uses one key and one message of four blocks throughout.
constexpr const char* kKey = "2b7e151628aed2a6abf7158809cf4f3c";
constexpr const char* kMessage =
    "6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
    "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710";

crypto::Aes128 example_cipher() {
    return crypto::Aes128{array_from_hex<16>(kKey)};
}

}  // namespace

TEST_CASE("AES-128 gives the example of FIPS 197 appendix C.1", "[crypto][aes]") {
    const crypto::Aes128 cipher{array_from_hex<16>("000102030405060708090a0b0c0d0e0f")};
    const auto plain = array_from_hex<16>("00112233445566778899aabbccddeeff");
    const auto coded = array_from_hex<16>("69c4e0d86a7b0430d8cdb78070b4c55a");
    CHECK(to_hex(cipher.encrypt(plain)) == to_hex(coded));
    CHECK(to_hex(cipher.decrypt(coded)) == to_hex(plain));
}

TEST_CASE("AES-128-CBC decrypts the example of SP 800-38A F.2.2", "[crypto][aes]") {
    const auto cipher = example_cipher();
    const std::string coded =
        "7649abac8119b246cee98e9b12e9197d5086cb9b507219ee95db113a917678b2"
        "73bed6b8e3c1743b7116e69e222295163ff1caa1681fac09120eca307586e1a7";
    const auto iv = array_from_hex<16>("000102030405060708090a0b0c0d0e0f");

    SECTION("in one call") {
        auto data = from_hex(coded);
        AesBlock chain = iv;
        crypto::aes128_cbc_decrypt(cipher, chain, data);
        CHECK(to_hex(data) == kMessage);
    }
    SECTION("in two calls, the chain carried over") {
        auto data = from_hex(coded);
        AesBlock chain = iv;
        const std::span<std::byte> all{data};
        crypto::aes128_cbc_decrypt(cipher, chain, all.first(16));
        crypto::aes128_cbc_decrypt(cipher, chain, all.subspan(16));
        CHECK(to_hex(data) == kMessage);
    }
    SECTION("and leaves the bytes after the last whole block") {
        auto data = from_hex(coded + "0102030405");
        AesBlock chain = iv;
        crypto::aes128_cbc_decrypt(cipher, chain, data);
        CHECK(to_hex(data) == std::string{kMessage} + "0102030405");
        std::vector<std::byte> empty;
        crypto::aes128_cbc_decrypt(cipher, chain, empty);
        CHECK(empty.empty());
    }
}

TEST_CASE("AES-128-CTR gives the example of SP 800-38A F.5.1", "[crypto][aes]") {
    const auto cipher = example_cipher();
    const std::string coded =
        "874d6191b620e3261bef6864990db6ce9806f66b7970fdff8617187bb9fffdff"
        "5ae4df3edbd5d35e5b4f09020db03eab1e031dda2fbe03d1792170a0f3009cee";
    const auto counter = array_from_hex<16>("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff");
    // Every way to cut the message in two gives the same key stream.
    for (std::size_t cut = 0; cut <= 64; ++cut) {
        auto data = from_hex(coded);
        crypto::Aes128Ctr stream{cipher, counter};
        const std::span<std::byte> all{data};
        stream.apply(all.first(cut));
        stream.apply(all.subspan(cut));
        REQUIRE(to_hex(data) == kMessage);
    }
}

TEST_CASE("the block counter of AES-128-CTR wraps in its own 64 bits", "[crypto][aes]") {
    const auto cipher = example_cipher();
    std::vector<std::byte> stream(32);
    crypto::Aes128Ctr{cipher, array_from_hex<16>("0102030405060708ffffffffffffffff")}.apply(stream);
    // The second block comes from a counter of zero with the first half unchanged; a 128-bit
    // counter would have carried into the 08.
    const auto last = cipher.encrypt(array_from_hex<16>("0102030405060708ffffffffffffffff"));
    const auto wrapped = cipher.encrypt(array_from_hex<16>("01020304050607080000000000000000"));
    CHECK(std::equal(last.begin(), last.end(), stream.begin()));
    CHECK(std::equal(wrapped.begin(), wrapped.end(), stream.begin() + 16));
}
