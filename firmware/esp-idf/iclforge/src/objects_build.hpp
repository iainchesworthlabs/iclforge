// Whether this build reconstructs an E-AC-3 stream's objects (CONFIG_ICLFORGE_OBJECTS), for the two
// players: a layout is served its bed in a build that cannot place objects, whatever was asked for.
#pragma once

#include "iclforge/ac3/decoder/serving.hpp"
#include "sdkconfig.h"

namespace iclforge::inline v1 {

[[nodiscard]] constexpr iclforge::ac3::render::ObjectsPolicy buildable_objects(
    iclforge::ac3::render::ObjectsPolicy wanted) {
#if CONFIG_ICLFORGE_OBJECTS
    return wanted;
#else
    (void)wanted;
    return iclforge::ac3::render::ObjectsPolicy::kNever;
#endif
}

}  // namespace iclforge
