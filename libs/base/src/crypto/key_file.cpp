#include "crypto/key_file.hpp"

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <fstream>
#include <ios>
#include <string>
#include <vector>

#include "crypto/wipe.hpp"

namespace iclforge::inline v1::base::crypto {

std::expected<std::vector<std::byte>, KeyFileError> read_key_file(const std::string& path,
                                                                  std::size_t max_bytes) {
    std::ifstream in;
    // Unbuffered, and set before the file is opened (a stream ignores the request after): a
    // stream's own buffer is a block of 4 to 8 KiB that the read fills with the file and that is
    // freed, unwiped, when the stream is closed. For a key file that is the key.
    in.rdbuf()->pubsetbuf(nullptr, 0);
    in.open(path, std::ios::binary);
    if (!in) {
        return std::unexpected(KeyFileError::kCannotOpen);
    }
    std::vector<std::byte> bytes;
    // A key file is read straight into the vector that is wiped later: no stack buffer and no
    // stream buffer holds a copy of it, and a vector reserved at the file's size is never regrown,
    // which would leave the smaller block freed with the key in it. (A source of unknown size, a
    // pipe, can still regrow.)
    // The size comes from the stream, not std::filesystem: the Intel macOS wheels' deployment
    // target (10.9 to 10.13) does not have std::filesystem::file_size, and a pipe has no size.
    in.seekg(0, std::ios::end);
    const std::streamoff file_size = in ? static_cast<std::streamoff>(in.tellg()) : -1;
    in.clear();
    in.seekg(0, std::ios::beg);
    in.clear();
    if (file_size >= 0 && static_cast<std::size_t>(file_size) <= max_bytes) {
        bytes.reserve(static_cast<std::size_t>(file_size) + 1);
    }
    constexpr std::size_t kChunk = 4096;
    for (;;) {
        const std::size_t before = bytes.size();
        const std::size_t room = bytes.capacity() > before ? bytes.capacity() - before : kChunk;
        bytes.resize(before + room);
        in.read(reinterpret_cast<char*>(bytes.data() + before), static_cast<std::streamsize>(room));
        const auto got = static_cast<std::size_t>(in.gcount());
        bytes.resize(before + got);
        if (got == 0) {
            break;
        }
        if (bytes.size() > max_bytes) {
            wipe(bytes);
            return std::unexpected(KeyFileError::kTooLarge);
        }
    }
    if (in.bad()) {
        wipe(bytes);
        return std::unexpected(KeyFileError::kCannotRead);
    }
    return bytes;
}

std::vector<std::byte> read_key_variable(const char* name) {
    std::vector<std::byte> bytes;
    if (const char* value = std::getenv(name); value != nullptr) {
        const auto* first = reinterpret_cast<const std::byte*>(value);
        bytes.assign(first, first + std::strlen(value));
    }
    return bytes;
}

}  // namespace iclforge::base::crypto
