#include "../imf_package.hpp"

#include <cstdio>
#include <fmt/base.h>

#include "../../exit_codes.hpp"

// Compiled when ICLFORGE_BUILD_IAB is off. Dispatch refuses the command first, with the same
// reason.

namespace forge_cli {

const iclforge::audio::Capability& iab_capability() {
    static constexpr iclforge::audio::Capability kUnavailable{
        .available = false,
        .reason =
            "this build was configured with -DICLFORGE_BUILD_IAB=OFF "
            "(iclforge::iab was not linked in)"};
    return kUnavailable;
}

int run_imf_package(const ImfPackageRequest& /*request*/) {
    fmt::println(stderr, "error: {}", iab_capability().reason);
    return kExitUnavailable;
}

}  // namespace forge_cli
