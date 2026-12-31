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

// The place macOS gives a program for its own files.
std::filesystem::path data_directory() {
    if (const char* const home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return std::filesystem::path(home) / "Library" / "Application Support";
    }
    return std::filesystem::current_path();
}

bool prepare_console() {
    const char* const terminal = std::getenv("TERM");
    return isatty(STDOUT_FILENO) != 0 && terminal != nullptr && std::string(terminal) != "dumb";
}

}  // namespace iclforge::hearth::player::platform
