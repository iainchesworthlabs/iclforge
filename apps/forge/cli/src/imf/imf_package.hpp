#pragma once

#include <string>
#include <vector>

#include "iclforge/audio/audio_backend.hpp"

// forge's 'imf-package' command. It needs iclforge::iab (ICLFORGE_BUILD_IAB, default ON), so CMake
// compiles one of enabled/imf_package.cpp and disabled/imf_package.cpp, as it does for the commands
// of adm/. This header names nothing of that library.

namespace forge_cli {

struct ImfPackageRequest {
    std::string input;      // an .iab file or an MXF IAB track file
    std::string directory;  // made when it is not there
    // The options, each empty when it was not given.
    std::string title;
    std::string base_cpl;
    std::string kind;
    std::string issuer;
    std::vector<std::string> languages;
    std::vector<std::string> applications;
};

// Whether this build has iclforge::iab.
[[nodiscard]] const iclforge::audio::Capability& iab_capability();

// The command itself; returns a forge exit code.
[[nodiscard]] int run_imf_package(const ImfPackageRequest& request);

}  // namespace forge_cli
