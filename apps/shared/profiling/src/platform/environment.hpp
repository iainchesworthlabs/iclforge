#pragma once

#include <optional>
#include <string>

// The process environment, which Tracy's client reads its settings from. One platform/<os>/ each.
namespace iclforge::profiling::platform {

[[nodiscard]] std::optional<std::string> read_environment(const char* name);
[[nodiscard]] bool write_environment(const char* name, const char* value) noexcept;

}  // namespace iclforge::profiling::platform
