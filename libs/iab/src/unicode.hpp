#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// UTF-8 in and out, for the strings of the Header Metadata (UTF-16 in the file) and of the IMF
// package's XML.

namespace iclforge::inline v1::iab::detail {

inline constexpr char32_t kReplacementCharacter = 0xFFFD;

// Takes one character off the front of `text`, which must not be empty. nullopt for a byte that
// starts no valid sequence (RFC 3629: no overlong form, no surrogate, nothing above U+10FFFF); that
// one byte is taken.
inline std::optional<char32_t> take_utf8(std::string_view& text) {
    const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(text[i]); };
    const auto lead = byte(0);
    std::size_t length = 1;
    char32_t c = lead;
    char32_t least = 0;
    if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
        c = lead & 0x07U;
        least = 0x10000;
    } else if (lead >= 0xE0 && lead < 0xF0) {
        length = 3;
        c = lead & 0x0FU;
        least = 0x800;
    } else if (lead >= 0xC2 && lead < 0xE0) {
        length = 2;
        c = lead & 0x1FU;
        least = 0x80;
    } else if (lead >= 0x80) {
        text.remove_prefix(1);
        return std::nullopt;
    }
    bool valid = length <= text.size();
    for (std::size_t i = 1; valid && i < length; ++i) {
        valid = (byte(i) & 0xC0) == 0x80;
        c = (c << 6) | (byte(i) & 0x3FU);
    }
    if (!valid || c < least || (c >= 0xD800 && c < 0xE000) || c > 0x10FFFF) {
        text.remove_prefix(1);
        return std::nullopt;
    }
    text.remove_prefix(length);
    return c;
}

inline void append_utf8(std::string& out, char32_t c) {
    const auto put = [&](char32_t v) {
        out.push_back(static_cast<char>(static_cast<std::uint8_t>(v)));
    };
    if (c < 0x80) {
        put(c);
    } else if (c < 0x800) {
        put(0xC0 | (c >> 6));
        put(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        put(0xE0 | (c >> 12));
        put(0x80 | ((c >> 6) & 0x3F));
        put(0x80 | (c & 0x3F));
    } else {
        put(0xF0 | (c >> 18));
        put(0x80 | ((c >> 12) & 0x3F));
        put(0x80 | ((c >> 6) & 0x3F));
        put(0x80 | (c & 0x3F));
    }
}

}  // namespace iclforge::iab::detail
