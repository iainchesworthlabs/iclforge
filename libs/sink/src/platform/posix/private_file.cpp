#include "iclforge/sink/private_file.hpp"

#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <filesystem>
#include <string_view>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>

namespace iclforge::inline v1::sink {

namespace {

[[nodiscard]] bool write_all(int file, std::string_view text) {
    while (!text.empty()) {
        const ssize_t written = ::write(file, text.data(), text.size());
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            return false;
        }
        text.remove_prefix(static_cast<std::size_t>(written));
    }
    return true;
}

}  // namespace

bool replace_private_file(const std::filesystem::path& path, std::string_view text) {
    const std::filesystem::path temporary = std::filesystem::path(path).concat(".new");
    std::error_code error;
    // One that a crash left. It is not opened again: another user could have it open, or have put a
    // link in its place. O_EXCL refuses both.
    std::filesystem::remove(temporary, error);
    const int file = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0) {
        return false;
    }
    const bool written = write_all(file, text);
    const bool closed = ::close(file) == 0;
    if (written && closed) {
        std::filesystem::rename(temporary, path, error);
        if (!error) {
            return true;
        }
    }
    std::filesystem::remove(temporary, error);
    return false;
}

}  // namespace iclforge::sink
