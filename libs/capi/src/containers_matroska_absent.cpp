#include "internal_containers.hpp"

// The C API without the Matroska container (ICLFORGE_BUILD_MATROSKA off): containers.cpp gives
// ICLFORGE_ERROR_UNSUPPORTED for it.

namespace iclforge_c::containers {

const Format* matroska_format() {
    return nullptr;
}

}  // namespace iclforge_c::containers
