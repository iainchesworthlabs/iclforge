#pragma once

#include <string_view>

// What the lyrics library's own sources share about text.

namespace iclforge::inline v1::lyrics::detail {

// Whether `text` is UTF-8 from end to end (lyrics.cpp, which refuses a file that is not).
[[nodiscard]] bool valid_utf8(std::string_view text);

}  // namespace iclforge::lyrics::detail
