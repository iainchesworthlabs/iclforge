#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace esphome {
namespace iclforge::inline v1 {

constexpr bool equals_ignoring_case(std::string_view a, std::string_view b) {
  const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
  return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                    [&](char x, char y) { return lower(x) == lower(y); });
}

// Whether a URI is an http or https one for a file named .ac3, .ec3 or .eac3. The name and not the
// content, because a media player asks each of its sources before any of them opens the URI.
constexpr bool is_dolby_uri(std::string_view uri) {
  const auto scheme_end = uri.find("://");
  if (scheme_end == std::string_view::npos) {
    return false;
  }
  const auto scheme = uri.substr(0, scheme_end);
  if (!equals_ignoring_case(scheme, "http") && !equals_ignoring_case(scheme, "https")) {
    return false;
  }
  auto path = uri.substr(scheme_end + 3);
  path = path.substr(0, path.find_first_of("?#"));
  const auto slash = path.rfind('/');
  const auto dot = path.rfind('.');
  if (slash == std::string_view::npos || dot == std::string_view::npos || dot < slash) {
    return false;
  }
  const auto extension = path.substr(dot + 1);
  constexpr std::array<std::string_view, 3> kExtensions = {"ac3", "ec3", "eac3"};
  return std::any_of(kExtensions.begin(), kExtensions.end(),
                     [&](std::string_view known) { return equals_ignoring_case(extension, known); });
}

}  // namespace iclforge
}  // namespace esphome
