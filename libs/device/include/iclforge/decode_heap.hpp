#pragma once

#include <cstddef>

// The heap an AC-3 or E-AC-3 stream's decode can ask for, by the shape its first access unit's
// headers give, so that a player can refuse a stream before it makes a decoder. On a part whose
// `new` cannot throw, an allocation that fails inside a decode aborts, and the board restarts.
//
// Each figure is the peak of the most demanding fixture of its shape, folded to stereo in fixed
// point (docs/platforms/bare-metal/esp32-c6.md, "The probe decodes six frames of each fixture"). A
// stream that uses fewer of Annex E's tools takes less: a plain 5.1 took 120,978 bytes. Which tools
// a stream uses is not in its first headers, and it can start to use one later.

namespace iclforge::inline v1 {

struct CodedShape {
    bool eac3 = false;
    // Of the independent substream, the LFE included.
    int channels = 0;
    // The dependent substreams that follow it in the access unit (7.1 and wider).
    int dependents = 0;
};

inline constexpr std::size_t kAc3DecodeHeapBytes = 58733;

[[nodiscard]] constexpr std::size_t decode_heap_bytes(const CodedShape& shape) {
    if (!shape.eac3) {
        return kAc3DecodeHeapBytes;
    }
    if (shape.dependents > 0) {
        return 234070;
    }
    return shape.channels > 2 ? 170422 : 108094;
}

// Holds a play to what is free. A play can meet a wider stream after a narrower one, and what the
// decoder already holds for the first is not asked for twice.
class DecodeHeapCheck {
   public:
    // Whether a unit of `shape` may be decoded with `free_bytes` of heap free now.
    [[nodiscard]] constexpr bool admits(const CodedShape& shape, std::size_t free_bytes) {
        const std::size_t needed = decode_heap_bytes(shape);
        if (needed <= admitted_) {
            return true;
        }
        if (free_bytes < needed - admitted_) {
            return false;
        }
        admitted_ = needed;
        return true;
    }

   private:
    std::size_t admitted_ = 0;
};

}  // namespace iclforge
