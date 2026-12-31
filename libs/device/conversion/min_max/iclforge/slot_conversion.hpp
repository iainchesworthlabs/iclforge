#pragma once

// The conversion iclforge/interleave.hpp's interleaves use by default, for a
// RISC-V part with a floating-point unit, which is the ESP32-P4: MinMaxConversion,
// which is FloatConversion with the 16-bit clip in two instructions and no branch.
//
// One of three headers at this path; conversion/float/ and conversion/bits/ hold
// the others, and interleave.hpp says what each computes.

namespace iclforge::inline v1 {

struct MinMaxConversion;
using SlotConversion = MinMaxConversion;

}  // namespace iclforge
