#pragma once

#include <cstddef>
#include <string_view>

// The length limits the specification puts on the names and sentences a peer shows (README.md,
// plain text), counted in bytes of UTF-8. A reader refuses a longer value; a writer cuts what it was
// given with clip_utf8(), so that an operator's long name never costs a connection.

namespace iclforge::inline v1::sendspin {

// A server's, client's, group's or input's name, and each device_info string.
inline constexpr std::size_t kMaxNameBytes = 64;
// metadata@v1's title, artist, album artist and album.
inline constexpr std::size_t kMaxMetadataTextBytes = 255;

// The longest prefix of `text` of at most `max_bytes` that ends where a character does.
[[nodiscard]] constexpr std::string_view clip_utf8(std::string_view text, std::size_t max_bytes) {
    if (text.size() <= max_bytes) {
        return text;
    }
    std::size_t end = max_bytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
        --end;
    }
    return text.substr(0, end);
}

}  // namespace iclforge::sendspin
