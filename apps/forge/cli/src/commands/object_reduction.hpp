#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include "iclforge/objects/motion.hpp"
#include "iclforge/objects/reduce.hpp"

namespace forge_cli::commands {

// The objects an E-AC-3 Atmos stream carries besides its LFE (TS 103 420 §8.3.2.2: 16 with it).
inline constexpr std::size_t kAtmosObjects = 15;

// Brings a master's bed channels and objects down to what the stream carries
// (iclforge::objects::oba::reduce_objects), and prints a warning that says so: the result plays the
// same audio with less separation than the master. Does nothing when they fit.
//
// The LFE channels must be out of the lists already. `mixed` receives the audio of the new objects,
// which `pcm` then borrows, so it must outlive every read of `pcm`. The new objects are no longer
// speaker feeds, so `is_bed` is cleared. False when the lists cannot be reduced; the reason is
// printed.
[[nodiscard]] bool reduce_to_fit(std::string_view in_path,
                                 const iclforge::objects::oba::ReduceOptions& options,
                                 std::vector<bool>& is_bed,
                                 std::vector<iclforge::objects::oba::ObjectPath>& paths,
                                 std::vector<std::span<const float>>& pcm,
                                 std::vector<std::vector<float>>& mixed);

}  // namespace forge_cli::commands
