#pragma once

// What iclforge-membench's translation units share: the counters' snapshot, the result row, and the
// two functions that read and reset the allocation counters bench_memory.cpp keeps behind its
// replaced operator new. bench_memory.cpp holds the AC-3, E-AC-3 and AC-4 workloads. The TrueHD
// workloads are a translation unit of their own, bench_memory_truehd.cpp, because iclforge::truehd is
// an option (ICLFORGE_BUILD_TRUEHD) and the tests are not: CMake builds that file, or
// bench_memory_truehd_absent.cpp, which adds nothing, and neither carries a conditional.

#include <cstdint>
#include <string>
#include <vector>

#include "iclforge/ac3/io/wav.hpp"

namespace membench {

struct Snap {
    std::uint64_t allocs = 0;
    std::uint64_t bytes = 0;
    std::int64_t live = 0;
    std::int64_t peak = 0;
};

struct Result {
    std::string name;
    int frames = 0;
    std::uint64_t setup_allocs = 0;
    std::uint64_t setup_bytes = 0;
    std::uint64_t first_allocs = 0;
    std::uint64_t first_bytes = 0;
    double allocs_per_frame = 0.0;  // steady state: the frames after the warm-up
    double bytes_per_frame = 0.0;
    std::int64_t steady_live_growth = 0;  // live-byte drift across steady state
    std::int64_t peak_live_delta = 0;     // peak transient above pre-loop live
};

// The allocation counters now, and the peak reset to the live bytes. Defined in bench_memory.cpp.
[[nodiscard]] Snap snap();
void reset_peak();

// Frames that go by before the steady state is measured. A codec's buffers reach their full size
// over its first frames - an encoder's delay fills, a decoder meets its first transient - and that
// is set-up, not growth: counted from the second frame it read as up to 230 KB a stream "held",
// the same figure after 200 frames and after 1,000.
inline constexpr int kWarmFrames = 64;

// Runs step(0) to step(frames - 1) and fills in the first frame's counts and, over the frames after
// `warm`, the steady state's.
template <typename Step>
void measure(Result& r, int frames, int warm, const Step& step) {
    const Snap before_first = snap();
    reset_peak();
    step(0);
    const Snap after_first = snap();
    r.first_allocs = after_first.allocs - before_first.allocs;
    r.first_bytes = after_first.bytes - before_first.bytes;

    for (int frame = 1; frame < warm; ++frame) {
        step(frame);
    }
    const Snap start = snap();
    reset_peak();
    for (int frame = warm; frame < frames; ++frame) {
        step(frame);
    }
    const Snap end = snap();
    const auto steady = static_cast<double>(frames - warm);
    r.allocs_per_frame = static_cast<double>(end.allocs - start.allocs) / steady;
    r.bytes_per_frame = static_cast<double>(end.bytes - start.bytes) / steady;
    r.steady_live_growth = end.live - start.live;
    r.peak_live_delta = end.peak - start.live;
}

// Appends the TrueHD workloads' rows, measured on `audio`. Defined by bench_memory_truehd.cpp, or by
// bench_memory_truehd_absent.cpp when libs/truehd was not built, which appends nothing.
void add_truehd_results(std::vector<Result>& results, const iclforge::ac3::io::WavData& audio);

}  // namespace membench
