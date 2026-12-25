// The list of keys an operator supplies: what it may hold, where it may come from, and that no
// message about it shows what it held.

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <string_view>
#include <vector>

#include "crypto_test_support.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"
#include "platform/process.hpp"

namespace {

namespace crypto = iclforge::base::crypto;
using iclforge::test::crypto::array_from_hex;
using iclforge::test::crypto::from_hex;
using iclforge::test::crypto::text_bytes;
using iclforge::test::crypto::to_hex;

constexpr const char* kKid1 = "a1b2c3d4e5f60718293a4b5c6d7e8f90";
constexpr const char* kKey1 = "00112233445566778899aabbccddeeff";
constexpr const char* kKid2 = "0f1e2d3c4b5a69788796a5b4c3d2e1f0";
constexpr const char* kKey2 = "ffeeddccbbaa99887766554433221100";

// A cipher says which key it has by what it does to one block.
std::string print_of(const crypto::Aes128& cipher) {
    return to_hex(cipher.encrypt(crypto::AesBlock{}));
}

std::string print_of(const char* key) {
    return print_of(crypto::Aes128{array_from_hex<16>(key)});
}

std::expected<crypto::DecryptionKeys, crypto::KeyLoadError> parse(std::string_view text) {
    return crypto::parse_decryption_keys(text_bytes(text), "the test list");
}

std::string write_list(std::string_view text) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path{ICLFORGE_TEST_SCRATCH_DIR} /
                         ("decryption_keys_" + iclforge::test::platform::process_id());
    fs::create_directories(dir);
    const fs::path path = dir / "keys.txt";
    std::ofstream{path, std::ios::binary | std::ios::trunc} << text;
    return path.string();
}

}  // namespace

TEST_CASE("a key list gives each key ID its key", "[crypto][decryption-keys]") {
    const auto keys = parse(std::string{"\xEF\xBB\xBF# two keys\r\n"} + kKid1 + ":" + kKey1 +
                            "   # the first\r\n\r\n0F1E2D3C-4B5A-6978-8796-A5B4C3D2E1F0:0x" +
                            kKey2 + "\n");
    REQUIRE(keys.has_value());
    REQUIRE(keys->find(from_hex(kKid1)) != nullptr);
    REQUIRE(keys->find(from_hex(kKid2)) != nullptr);
    CHECK(print_of(*keys->find(from_hex(kKid1))) == print_of(kKey1));
    CHECK(print_of(*keys->find(from_hex(kKid2))) == print_of(kKey2));
    CHECK(keys->find(from_hex("00")) == nullptr);
    CHECK_FALSE(keys->sample_aes().has_value());
    CHECK_FALSE(keys->cissa_even().has_value());
    CHECK_FALSE(keys->empty());
}

TEST_CASE("a key list takes commas and semicolons, for one line", "[crypto][decryption-keys]") {
    const auto keys = parse(std::string{kKid1} + ":" + kKey1 + "," + kKid2 + ":" + kKey2 +
                            ";0102:" + kKey2);
    REQUIRE(keys.has_value());
    CHECK(keys->find(from_hex(kKid1)) != nullptr);
    CHECK(keys->find(from_hex(kKid2)) != nullptr);
    // A Matroska key ID has any length.
    CHECK(keys->find(from_hex("0102")) != nullptr);
}

TEST_CASE("a key list holds the keys of transport streams", "[crypto][decryption-keys]") {
    const std::string iv = "000102030405060708090a0b0c0d0e0f";
    const auto sample_aes = parse("sample-aes:" + std::string{kKey1} + ":" + iv);
    REQUIRE(sample_aes.has_value());
    REQUIRE(sample_aes->sample_aes().has_value());
    CHECK(print_of(sample_aes->sample_aes()->cipher) == print_of(kKey1));
    CHECK(to_hex(sample_aes->sample_aes()->iv) == iv);

    const auto fixed = parse("cissa:" + std::string{kKey1});
    REQUIRE(fixed.has_value());
    REQUIRE(fixed->cissa_even().has_value());
    REQUIRE(fixed->cissa_odd().has_value());
    CHECK(print_of(*fixed->cissa_even()) == print_of(kKey1));
    CHECK(print_of(*fixed->cissa_odd()) == print_of(kKey1));

    const auto pair =
        parse("cissa-even:" + std::string{kKey1} + "\ncissa-odd:" + std::string{kKey2});
    REQUIRE(pair.has_value());
    CHECK(print_of(*pair->cissa_even()) == print_of(kKey1));
    CHECK(print_of(*pair->cissa_odd()) == print_of(kKey2));

    const auto odd = parse("cissa-odd:" + std::string{kKey2});
    REQUIRE(odd.has_value());
    CHECK_FALSE(odd->cissa_even().has_value());
}

TEST_CASE("a later key replaces an earlier one for the same use", "[crypto][decryption-keys]") {
    auto keys = parse(std::string{kKid1} + ":" + kKey1 + " " + kKid1 + ":" + kKey2);
    REQUIRE(keys.has_value());
    CHECK(print_of(*keys->find(from_hex(kKid1))) == print_of(kKey2));

    const auto more = parse(std::string{kKid1} + ":" + kKey1 + " " + kKid2 + ":" + kKey2 +
                            " cissa:" + kKey1);
    REQUIRE(more.has_value());
    keys->merge(*more);
    CHECK(print_of(*keys->find(from_hex(kKid1))) == print_of(kKey1));
    CHECK(print_of(*keys->find(from_hex(kKid2))) == print_of(kKey2));
    CHECK(keys->cissa_odd().has_value());
}

TEST_CASE("a bad key list says which line, and not what is on it", "[crypto][decryption-keys]") {
    const std::string key = kKey1;
    for (const std::string& entry : {
             std::string{"not-a-key-list"},
             key,                                          // no key ID
             std::string{kKid1} + ":" + key.substr(1),     // an odd number of digits
             std::string{kKid1} + ":" + key.substr(2),     // too short
             std::string{kKid1} + ":" + key + "00",        // too long
             std::string{kKid1} + ":" + key + ":" + key,   // too many parts
             ":" + key,                                    // an empty key ID
             "sample-aes:" + key,                          // no initialisation vector
             "cissa:" + key + ":" + key,
         }) {
        CAPTURE(entry);
        const auto keys = parse("# a comment\n" + entry + "\n");
        REQUIRE_FALSE(keys.has_value());
        CHECK(keys.error().kind == crypto::KeyErrorKind::kMalformed);
        CHECK(keys.error().message.starts_with("the test list, line 2:"));
        CHECK(keys.error().message.find("0011223344") == std::string::npos);
        CHECK(keys.error().message.find("a1b2c3") == std::string::npos);
        CHECK(keys.error().message.find("not-a-key") == std::string::npos);
    }
    for (const char* nothing : {"", "\n", "# only a comment"}) {
        const auto keys = parse(nothing);
        REQUIRE_FALSE(keys.has_value());
        CHECK(keys.error().kind == crypto::KeyErrorKind::kEmpty);
    }
}

TEST_CASE("the key list comes from a path, then from the environment",
          "[crypto][decryption-keys]") {
    namespace platform = iclforge::test::platform;
    platform::unset_environment("ICLFORGE_DECRYPTION_KEYS_FILE");
    platform::unset_environment("ICLFORGE_DECRYPTION_KEYS");

    const auto absent = crypto::load_decryption_keys("");
    REQUIRE_FALSE(absent.has_value());
    CHECK(absent.error().kind == crypto::KeyErrorKind::kAbsent);

    const std::string path = write_list(std::string{kKid1} + ":" + kKey1 + "\n");
    platform::set_environment("ICLFORGE_DECRYPTION_KEYS", std::string{kKid2} + ":" + kKey2);
    const auto from_list = crypto::load_decryption_keys("");
    const auto from_path = crypto::load_decryption_keys(path);
    platform::set_environment("ICLFORGE_DECRYPTION_KEYS_FILE", path);
    const auto from_file = crypto::load_decryption_keys("");
    platform::set_environment("ICLFORGE_DECRYPTION_KEYS_FILE", path + ".missing");
    const auto missing = crypto::load_decryption_keys("");
    platform::unset_environment("ICLFORGE_DECRYPTION_KEYS_FILE");
    platform::unset_environment("ICLFORGE_DECRYPTION_KEYS");

    REQUIRE(from_list.has_value());
    CHECK(from_list->find(from_hex(kKid2)) != nullptr);
    REQUIRE(from_path.has_value());
    CHECK(from_path->find(from_hex(kKid1)) != nullptr);
    CHECK(from_path->find(from_hex(kKid2)) == nullptr);
    REQUIRE(from_file.has_value());
    CHECK(from_file->find(from_hex(kKid1)) != nullptr);
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().kind == crypto::KeyErrorKind::kUnreadable);
    CHECK(missing.error().message.find("ICLFORGE_DECRYPTION_KEYS_FILE") != std::string::npos);
}
