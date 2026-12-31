#include "internal_containers.hpp"

// The C API without the MP4 container (ICLFORGE_BUILD_MP4 off): containers.cpp gives
// ICLFORGE_ERROR_UNSUPPORTED for it.

namespace iclforge_c::containers {

const Format* mp4_format() {
    return nullptr;
}

}  // namespace iclforge_c::containers
