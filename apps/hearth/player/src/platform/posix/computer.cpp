#include "platform/computer.hpp"

#include <unistd.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace iclforge::inline v1::hearth::player::platform {

std::string computer_name() {
    std::array<char, 256> name{};
    if (gethostname(name.data(), name.size() - 1) != 0) {
        return {};
    }
    const std::string host(name.data());
    return host.substr(0, host.find('.'));
}

// The XDG Base Directory Specification's: $XDG_DATA_HOME, and ~/.local/share where it is not set.
std::filesystem::path data_directory() {
    if (const char* const data = std::getenv("XDG_DATA_HOME"); data != nullptr && *data != '\0') {
        return data;
    }
    if (const char* const home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return std::filesystem::path(home) / ".local" / "share";
    }
    return std::filesystem::current_path();
}

bool prepare_console() {
    const char* const terminal = std::getenv("TERM");
    return isatty(STDOUT_FILENO) != 0 && terminal != nullptr && std::string(terminal) != "dumb";
}

}  // namespace iclforge::hearth::player::platform
