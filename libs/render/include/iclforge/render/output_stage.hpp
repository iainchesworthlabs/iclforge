#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "iclforge/base/executor.hpp"
#include "iclforge/render/output_trim.hpp"
#include "iclforge/render/routing.hpp"

// What a player does to a rendered block on its way to the sink: the patch, each output's level and
// delay, the volume, and the level meter's peak and sum. process_outputs() does all of it one
// output at a time, in one pass over the samples where the output has no level or delay of its own.
//
// No output reads or writes what belongs to another, so the outputs are the tasks of an
// iclforge::base::Executor: with one of two lanes, two cores share the block. The samples and the
// levels are the same to the last bit with an executor, without one, and in any order
// (libs/render/tests/test_output_stage.cpp). A caller must be the one thread that may use the
// executor, at a time when no decoder does (base/executor.hpp).

namespace iclforge::inline v1::render {

// An output's peak and sum of squares over one block.
struct OutputLevel {
    float peak = 0.0F;
    double sum = 0.0;
};

struct OutputBlock {
    // The rendered slots, one span of at least `frames` samples each.
    std::span<const std::span<const float>> slots;
    // The outputs, one span of exactly `frames` samples each.
    std::span<const std::span<float>> outputs;
    std::size_t frames = 0;
    // The outputs to work on, bit n for output n. The others are not touched.
    std::uint32_t live = 0;
    // The volume before the block and after it: a straight line between the two over the block.
    float gain_from = 1.0F;
    float gain_to = 1.0F;
};

// The larger of a peak so far and a magnitude; a NaN never becomes the peak. The caller names one
// of the two: a comparison and a branch, or a maximum, which is one instruction on a RISC-V part
// with a floating-point unit (an ESP32-P4) and can be a call elsewhere. The results are the same.
struct PeakByComparison {
    [[nodiscard]] static float larger(float peak, float magnitude) {
        return std::max(peak, magnitude);
    }
};
struct PeakByMaximum {
    [[nodiscard]] static float larger(float peak, float magnitude) {
        return std::fmax(peak, magnitude);
    }
};

namespace detail {

// `n` samples of `in` times `gain()`, measured, and with kStore put into `out` (which may be `in`).
// The squares are summed in float sixteen at a time and those sums in double: a double operation is
// a software call on every ESP32. The sixteen are four sums of four, which a pipelined multiplier
// and adder need not wait for.
template <typename Peak, bool kStore = true, typename Gain>
inline OutputLevel scale_and_measure(const float* in, float* out, std::size_t n, Gain gain) {
    float peak = 0.0F;
    double sum = 0.0;
    std::size_t k = 0;
    for (; k + 16 <= n; k += 16) {
        float s0 = 0.0F;
        float s1 = 0.0F;
        float s2 = 0.0F;
        float s3 = 0.0F;
        for (std::size_t j = k; j < k + 16; j += 4) {
            const float a = gain(in[j]);
            const float b = gain(in[j + 1]);
            const float c = gain(in[j + 2]);
            const float d = gain(in[j + 3]);
            if constexpr (kStore) {
                out[j] = a;
                out[j + 1] = b;
                out[j + 2] = c;
                out[j + 3] = d;
            }
            s0 += a * a;
            s1 += b * b;
            s2 += c * c;
            s3 += d * d;
            peak = Peak::larger(peak, std::fabs(a));
            peak = Peak::larger(peak, std::fabs(b));
            peak = Peak::larger(peak, std::fabs(c));
            peak = Peak::larger(peak, std::fabs(d));
        }
        sum += static_cast<double>((s0 + s1) + (s2 + s3));
    }
    for (; k < n; ++k) {
        const float x = gain(in[k]);
        if constexpr (kStore) {
            out[k] = x;
        }
        sum += static_cast<double>(x * x);
        peak = Peak::larger(peak, std::fabs(x));
    }
    return {.peak = peak, .sum = sum};
}

}  // namespace detail

// The level of `n` samples, as process_outputs() measures them.
template <typename Peak = PeakByComparison>
[[nodiscard]] inline OutputLevel measure(const float* samples, std::size_t n) {
    return detail::scale_and_measure<Peak, false>(samples, nullptr, n, [](float x) { return x; });
}

// The outputs in `block.live`, from the slots to samples ready for the sink, and `levels[o]` set
// for each of them. `trim` moves its own state (delay lines, level ramps) on by the block for those
// outputs. An output with no slot patched to it gets silence. `executor` may be null.
template <typename Peak = PeakByComparison>
inline void process_outputs(iclforge::base::Executor* executor, const OutputBlock& block,
                            const Routing& routing, OutputTrim& trim,
                            std::span<OutputLevel> levels) {
    struct Work {
        const OutputBlock& block;
        const Routing& routing;
        OutputTrim& trim;
        std::span<OutputLevel> levels;
        bool trimmed;
        std::array<std::uint8_t, 32> order{};
        std::size_t count = 0;

        void one(std::size_t o) const {
            const std::size_t n = block.frames;
            float* const out = block.outputs[o].data();
            const int channel =
                o < routing.outputs() ? routing.channel_of(o) : Routing::kUnassigned;
            const float* in = channel != Routing::kUnassigned &&
                                      static_cast<std::size_t>(channel) < block.slots.size()
                                  ? block.slots[static_cast<std::size_t>(channel)].data()
                                  : nullptr;
            if (in == nullptr || trimmed) {
                if (in == nullptr) {
                    std::fill_n(out, n, 0.0F);
                } else {
                    std::copy_n(in, n, out);
                }
                if (trimmed) {
                    trim.process(block.outputs, std::uint32_t{1} << o);
                }
                in = out;
            }
            const float to = block.gain_to;
            if (block.gain_from != to) {
                float g = block.gain_from;
                const float step = (to - g) / static_cast<float>(n);
                levels[o] = detail::scale_and_measure<Peak>(in, out, n, [&g, step](float x) {
                    g += step;
                    return x * g;
                });
            } else if (to != 1.0F) {
                levels[o] =
                    detail::scale_and_measure<Peak>(in, out, n, [to](float x) { return x * to; });
            } else {
                levels[o] = detail::scale_and_measure<Peak>(in, out, n, [](float x) { return x; });
            }
        }
    };
    Work work{.block = block,
              .routing = routing,
              .trim = trim,
              .levels = levels,
              .trimmed = trim.active()};
    const std::size_t outputs =
        std::min<std::size_t>({block.outputs.size(), levels.size(), work.order.size()});
    for (std::size_t o = 0; o < outputs; ++o) {
        if (((block.live >> o) & 1U) != 0) {
            work.order[work.count++] = static_cast<std::uint8_t>(o);
        }
    }
    if (executor == nullptr || executor->lanes() < 2 || work.count < 2) {
        for (std::size_t i = 0; i < work.count; ++i) {
            work.one(work.order[i]);
        }
        return;
    }
    executor->run(
        work.count,
        [](void* context, std::size_t index, std::size_t /*lane*/) {
            const Work& w = *static_cast<const Work*>(context);
            w.one(w.order[index]);
        },
        &work);
}

}  // namespace iclforge::render
