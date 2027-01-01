#include "platform/environment.hpp"

#include <cstdlib>

namespace iclforge::profiling::platform {

std::optional<std::string> read_environment(const char* name) {
    const char* const value = std::getenv(name);
    return value != nullptr ? std::optional<std::string>{value} : std::nullopt;
}

bool write_environment(const char* name, const char* value) noexcept {
    return ::setenv(name, value, 1) == 0;
}

}  // namespace iclforge::profiling::platform
