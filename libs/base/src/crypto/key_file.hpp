#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

// Reading what an operator supplies - a key, a certificate, a list of keys - so that no copy is
// left in freed memory. The caller wipes the bytes it is given (wipe.hpp).

namespace iclforge::inline v1::base::crypto {

enum class KeyFileError : std::uint8_t { kCannotOpen, kCannotRead, kTooLarge };

[[nodiscard]] std::expected<std::vector<std::byte>, KeyFileError> read_key_file(
    const std::string& path, std::size_t max_bytes);

// The value of an environment variable as bytes, empty when it is not set. The process's own
// environment block, which `ps` and /proc can show, is not ours to wipe.
[[nodiscard]] std::vector<std::byte> read_key_variable(const char* name);

}  // namespace iclforge::base::crypto
