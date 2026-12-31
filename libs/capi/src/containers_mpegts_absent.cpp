#include "internal_containers.hpp"

// The C API without the MPEG-2 transport stream container (ICLFORGE_BUILD_MPEGTS off): containers.cpp gives
// ICLFORGE_ERROR_UNSUPPORTED for it.

namespace iclforge_c::containers {

const Format* mpegts_format() {
    return nullptr;
}

}  // namespace iclforge_c::containers
