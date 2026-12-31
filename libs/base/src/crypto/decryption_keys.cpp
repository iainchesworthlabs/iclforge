#include "iclforge/base/crypto/decryption_keys.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "crypto/key_file.hpp"
#include "crypto/wipe.hpp"
#include "iclforge/base/crypto/aes.hpp"
#include "iclforge/base/crypto/signing_key.hpp"

namespace iclforge::inline v1::base::crypto {
namespace {

// A list of keys is text of a few lines, at most some thousands.
constexpr std::size_t kMaxKeyFileBytes = 1U << 20;
// Longer than any key ID in use, and short enough that a wrong file is not taken for a list.
constexpr std::size_t kMaxKeyIdBytes = 64;

// 16 bytes that are wiped when they go out of scope.
struct SecretBlock {
    AesBlock bytes{};
    SecretBlock() = default;
    ~SecretBlock() { wipe(bytes.data(), bytes.size()); }
    SecretBlock(const SecretBlock&) = delete;
    SecretBlock& operator=(const SecretBlock&) = delete;
};

[[nodiscard]] int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// Reads `text` as hexadecimal bytes into `out`, and returns how many there were; nothing when it is
// not hexadecimal or does not fit. A `0x` in front is allowed.
[[nodiscard]] std::optional<std::size_t> read_hex(std::string_view text, std::span<std::byte> out) {
    if (text.starts_with("0x") || text.starts_with("0X")) {
        text.remove_prefix(2);
    }
    if (text.empty() || text.size() % 2 != 0 || text.size() / 2 > out.size()) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int high = hex_digit(text[i]);
        const int low = hex_digit(text[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        out[i / 2] = static_cast<std::byte>((high << 4) | low);
    }
    return text.size() / 2;
}

[[nodiscard]] bool read_block(std::string_view text, AesBlock& out) {
    return read_hex(text, out) == out.size();
}

[[nodiscard]] std::optional<std::vector<std::byte>> read_key_id(std::string_view text) {
    std::string digits;
    for (const char c : text) {
        if (c != '-') {
            digits.push_back(c);
        }
    }
    std::array<std::byte, kMaxKeyIdBytes> bytes{};
    const auto size = read_hex(digits, bytes);
    if (!size.has_value()) {
        return std::nullopt;
    }
    return std::vector<std::byte>{bytes.begin(),
                                  bytes.begin() + static_cast<std::ptrdiff_t>(*size)};
}

// Adds what one entry of the list says. False when it says nothing that is understood.
[[nodiscard]] bool add_entry(std::string_view entry, DecryptionKeys& keys) {
    const std::size_t colon = entry.find(':');
    if (colon == std::string_view::npos) {
        return false;
    }
    const std::string_view name = entry.substr(0, colon);
    std::string_view value = entry.substr(colon + 1);
    SecretBlock key;
    if (name == "sample-aes") {
        const std::size_t second = value.find(':');
        AesBlock iv{};
        if (second == std::string_view::npos || !read_block(value.substr(0, second), key.bytes) ||
            !read_block(value.substr(second + 1), iv)) {
            return false;
        }
        keys.set_sample_aes(key.bytes, iv);
        return true;
    }
    if (!read_block(value, key.bytes)) {
        return false;
    }
    if (name == "cissa" || name == "cissa-even" || name == "cissa-odd") {
        if (name != "cissa-odd") {
            keys.set_cissa_even(key.bytes);
        }
        if (name != "cissa-even") {
            keys.set_cissa_odd(key.bytes);
        }
        return true;
    }
    const auto key_id = read_key_id(name);
    if (!key_id.has_value()) {
        return false;
    }
    keys.add(*key_id, key.bytes);
    return true;
}

[[nodiscard]] bool ends_entry(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ';';
}

[[nodiscard]] std::expected<DecryptionKeys, KeyLoadError> keys_from_file(const std::string& path,
                                                                         std::string_view from) {
    const std::string source = "decryption key file '" + path + "'" + std::string{from};
    auto bytes = read_key_file(path, kMaxKeyFileBytes);
    if (!bytes.has_value()) {
        return std::unexpected(
            bytes.error() == KeyFileError::kTooLarge
                ? KeyLoadError{KeyErrorKind::kMalformed, source + " is too large to be a key list"}
                : KeyLoadError{KeyErrorKind::kUnreadable, "cannot read " + source});
    }
    auto keys = parse_decryption_keys(*bytes, source);
    wipe(*bytes);
    return keys;
}

}  // namespace

void DecryptionKeys::add(std::span<const std::byte> key_id,
                         std::span<const std::byte, kAesBlockBytes> key) {
    const auto known = std::ranges::find_if(entries_, [&key_id](const Entry& entry) {
        return std::ranges::equal(entry.key_id, key_id);
    });
    if (known != entries_.end()) {
        known->cipher = Aes128{key};
        return;
    }
    entries_.push_back(Entry{.key_id = {key_id.begin(), key_id.end()}, .cipher = Aes128{key}});
}

const Aes128* DecryptionKeys::find(std::span<const std::byte> key_id) const noexcept {
    const auto found = std::ranges::find_if(entries_, [&key_id](const Entry& entry) {
        return std::ranges::equal(entry.key_id, key_id);
    });
    return found == entries_.end() ? nullptr : &found->cipher;
}

void DecryptionKeys::set_sample_aes(std::span<const std::byte, kAesBlockBytes> key,
                                    const AesBlock& iv) {
    sample_aes_.emplace(SampleAes{.cipher = Aes128{key}, .iv = iv});
}

void DecryptionKeys::set_cissa_even(std::span<const std::byte, kAesBlockBytes> key) {
    cissa_even_.emplace(key);
}

void DecryptionKeys::set_cissa_odd(std::span<const std::byte, kAesBlockBytes> key) {
    cissa_odd_.emplace(key);
}

bool DecryptionKeys::empty() const noexcept {
    return entries_.empty() && !sample_aes_ && !cissa_even_ && !cissa_odd_;
}

void DecryptionKeys::merge(const DecryptionKeys& other) {
    for (const Entry& entry : other.entries_) {
        const auto known = std::ranges::find(entries_, entry.key_id, &Entry::key_id);
        if (known != entries_.end()) {
            known->cipher = entry.cipher;
        } else {
            entries_.push_back(entry);
        }
    }
    if (other.sample_aes_) {
        sample_aes_ = other.sample_aes_;
    }
    if (other.cissa_even_) {
        cissa_even_ = other.cissa_even_;
    }
    if (other.cissa_odd_) {
        cissa_odd_ = other.cissa_odd_;
    }
}

std::expected<DecryptionKeys, KeyLoadError> parse_decryption_keys(std::span<const std::byte> text,
                                                                  std::string_view source) {
    std::string_view list{reinterpret_cast<const char*>(text.data()), text.size()};
    // Some editors start a text file with a UTF-8 byte order mark.
    if (list.starts_with("\xEF\xBB\xBF")) {
        list.remove_prefix(3);
    }
    DecryptionKeys keys;
    std::size_t line = 1;
    for (std::size_t at = 0; at < list.size();) {
        if (list[at] == '#') {
            at = std::min(list.find('\n', at), list.size());
            continue;
        }
        if (ends_entry(list[at])) {
            if (list[at] == '\n') {
                ++line;
            }
            ++at;
            continue;
        }
        std::size_t end = at;
        while (end < list.size() && !ends_entry(list[end]) && list[end] != '#') {
            ++end;
        }
        if (!add_entry(list.substr(at, end - at), keys)) {
            // The entry itself stays out of the message: it may be a key.
            return std::unexpected(KeyLoadError{
                KeyErrorKind::kMalformed,
                std::string{source} + ", line " + std::to_string(line) +
                    ": not a decryption key; write <key ID>:<key>, sample-aes:<key>:<IV> or "
                    "cissa:<key>, in hexadecimal, with a key of 32 digits"});
        }
        at = end;
    }
    if (keys.empty()) {
        return std::unexpected(
            KeyLoadError{KeyErrorKind::kEmpty, std::string{source} + " holds no decryption key"});
    }
    return keys;
}

std::expected<DecryptionKeys, KeyLoadError> load_decryption_keys(std::string_view explicit_path) {
    if (!explicit_path.empty()) {
        return keys_from_file(std::string{explicit_path}, "");
    }
    if (const char* path = std::getenv("ICLFORGE_DECRYPTION_KEYS_FILE");
        path != nullptr && path[0] != '\0') {
        return keys_from_file(path, " (from ICLFORGE_DECRYPTION_KEYS_FILE)");
    }
    auto list = read_key_variable("ICLFORGE_DECRYPTION_KEYS");
    if (!list.empty()) {
        auto keys = parse_decryption_keys(list, "ICLFORGE_DECRYPTION_KEYS");
        wipe(list);
        return keys;
    }
    return std::unexpected(KeyLoadError{KeyErrorKind::kAbsent, "no decryption keys were given"});
}

}  // namespace iclforge::base::crypto
