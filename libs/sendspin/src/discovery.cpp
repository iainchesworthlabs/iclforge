#include "iclforge/sendspin/discovery.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace iclforge::inline v1::sendspin::discovery {

std::optional<std::string> Service::txt_value(std::string_view key) const {
    const auto found = std::find_if(txt.begin(), txt.end(), [key](const TxtEntry& entry) { return entry.key == key; });
    if (found == txt.end()) {
        return std::nullopt;
    }
    return found->value;
}

namespace {

// RFC 3986's path-absolute: "/", then segments of pchar of which the first is not empty.
[[nodiscard]] bool path_absolute(std::string_view path) {
    if (!path.starts_with('/') || path.starts_with("//")) {
        return false;
    }
    const auto hex = [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    };
    for (std::size_t i = 0; i < path.size(); ++i) {
        const char c = path[i];
        if (c == '%') {
            if (i + 2 >= path.size() || !hex(path[i + 1]) || !hex(path[i + 2])) {
                return false;
            }
            i += 2;
            continue;
        }
        const bool letter_or_digit = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (!letter_or_digit && std::string_view("-._~!$&'()*+,;=:@/").find(c) == std::string_view::npos) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::optional<std::string> Service::url() const {
    const std::string path = txt_value("path").value_or("/sendspin");
    if (addresses.empty() || port == 0 || !path_absolute(path)) {
        return std::nullopt;
    }
    return "ws://" + addresses.front() + ":" + std::to_string(port) + path;
}

}  // namespace iclforge::sendspin::discovery
