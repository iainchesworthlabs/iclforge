#include "iclforge/ac3/oba/joc.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

// The variant of src/oba/joc.cpp for a decoder with no object reconstruction: what the
// minimum-footprint profile compiles without ICLFORGE_MINIMAL_OBJECTS (minimal.cmake).
//
// It reads no joc() payload. The decoder takes that as it takes a payload it cannot read (a reserved
// configuration, a bad codeword): the unit decodes, its object metadata is reported, no object audio
// comes with it, and the bed is what plays. It is the same output as
// DecoderConfig::skip_object_reconstruction gives, whatever that is set to.

namespace iclforge::inline v1::ac3::oba::joc {

std::optional<FrameParameters> parse_payload(std::span<const std::byte> /*payload*/) {
    return std::nullopt;
}

// Never reached: every caller reconstructs from what parse_payload() returned.
std::vector<std::vector<float>> reconstruct(std::span<const std::span<const float>> /*bed*/,
                                            const FrameParameters& /*params*/,
                                            ReconstructionState& /*state*/, bool /*fast_mdct*/,
                                            bool /*fast_imdct*/,
                                            iclforge::objects::oba::joc::Domain /*domain*/) {
    return {};
}

}  // namespace iclforge::ac3::oba::joc
