#pragma once

// The conversion iclforge/interleave.hpp's interleaves use by default, for a
// part with a floating-point unit: FloatConversion, which is to_pcm16 and
// to_slot_24in32 scaling, clipping and truncating in float.
//
// One of three headers at this path. The component's CMakeLists.txt puts this
// directory on the include path for a part with a floating-point unit that is not
// RISC-V, which is the ESP32-S3. The host tests use this one and name BitConversion where they test
// the other. interleave.hpp says what the two compute and why a part without an
// FPU wants the other one.

namespace iclforge::inline v1 {

struct FloatConversion;
using SlotConversion = FloatConversion;

}  // namespace iclforge
