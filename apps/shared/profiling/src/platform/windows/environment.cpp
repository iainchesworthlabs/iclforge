#include "platform/environment.hpp"

#include <array>

#include <windows.h>

// Not the C runtime's copy of the environment: Tracy's client reads the process's own, with
// GetEnvironmentVariableA.
namespace iclforge::profiling::platform {

std::optional<std::string> read_environment(const char* name) {
    std::array<char, 256> value{};
    const DWORD length =
        ::GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size()));
    if (length == 0 || length >= value.size()) {
        return std::nullopt;
    }
    return std::string{value.data(), length};
}

bool write_environment(const char* name, const char* value) noexcept {
    return ::SetEnvironmentVariableA(name, value) != 0;
}

}  // namespace iclforge::profiling::platform
