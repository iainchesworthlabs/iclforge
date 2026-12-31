#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

#include "iclforge/render/layout.hpp"

// One object's gains into the slots of a layout, and their way from one set to the next: a sample
// at a time, in a straight line over the ramp that its metadata gives. LayoutRenderer::gains_of()
// and gains_at() give the sets, and LayoutRenderer::render_with() the block to mix into.
//
// The block sizes that a caller mixes in do not change the samples that come out.

namespace iclforge::inline v1::render {

class ObjectGlide {
   public:
    using Gains = std::array<float, OutputLayout::kMaxSlots>;

    // At `gains` from the next sample, with no ramp.
    void set(const Gains& gains) {
        gains_ = gains;
        left_ = 0;
    }

    // From where the gains are now to `target`, which they have at the last of the next
    // `ramp_samples` samples; at once for a ramp of none.
    void move_to(const Gains& target, int ramp_samples) {
        for (std::size_t slot = 0; slot < target.size(); ++slot) {
            move_slot(slot, target[slot], ramp_samples);
        }
        left_ = ramp_of(ramp_samples);
    }

    // `samples` added to every slot of `out` from its sample `offset` on, each slot as long as
    // that needs.
    void mix(std::span<const float> samples, std::span<const std::span<float>> out,
             std::size_t offset) {
        const std::size_t slots = std::min(out.size(), gains_.size());
        for (std::size_t slot = 0; slot < gains_.size(); ++slot) {
            mix_slot(slot, samples, slot < slots ? out[slot].data() + offset : nullptr, left_);
        }
        left_ = left_after(left_, samples.size());
    }

    // --- One slot at a time ---
    //
    // The same two steps for one slot, so that more than one thread can share the slots of a block.
    // The slots do not touch each other. The samples of the ramp still to come belong to all of
    // them: the caller follows the number, from left() through ramp_of() and left_after(), and
    // gives it back with set_left() once every slot is done.

    [[nodiscard]] std::size_t left() const { return left_; }
    void set_left(std::size_t left) { left_ = left; }
    [[nodiscard]] static std::size_t ramp_of(int ramp_samples) {
        return static_cast<std::size_t>(std::max(ramp_samples, 0));
    }
    [[nodiscard]] static std::size_t left_after(std::size_t left, std::size_t samples) {
        return left - std::min(left, samples);
    }

    void move_slot(std::size_t slot, float target, int ramp_samples) {
        const std::size_t left = ramp_of(ramp_samples);
        target_[slot] = target;
        if (left == 0) {
            gains_[slot] = target;
            return;
        }
        step_[slot] = (target - gains_[slot]) / static_cast<float>(left);
    }

    // `samples` added to `dst`, with `left` samples of the ramp still to come before the first.
    // Without a `dst`, for a slot that nothing plays, nothing is added.
    void mix_slot(std::size_t slot, std::span<const float> samples, float* dst, std::size_t left) {
        const std::size_t ramp = std::min(left, samples.size());
        const bool arrives = left > 0 && ramp == left;
        float gain = gains_[slot];
        if (dst != nullptr && ramp > 0 && (gain != 0.0F || target_[slot] != 0.0F)) {
            // The last sample of the ramp takes the target itself, and not what the steps add up
            // to.
            const std::size_t steps = arrives ? ramp - 1 : ramp;
            gain = add_ramp(samples.data(), dst, steps, gain, step_[slot]);
            if (arrives) {
                gain = target_[slot];
                dst[steps] += gain * samples[steps];
            }
        }
        if (arrives) {
            gain = target_[slot];
        }
        gains_[slot] = gain;
        if (dst != nullptr && gain != 0.0F) {
            add(samples.data() + ramp, dst + ramp, samples.size() - ramp, gain);
        }
    }

   private:
    // Four samples at a time, all read before the first is written: a processor that does its
    // operations in order need not wait for each result before it starts the next.
    static void add(const float* in, float* out, std::size_t n, float gain) {
        std::size_t k = 0;
        for (; k + 4 <= n; k += 4) {
            const float a = out[k] + (gain * in[k]);
            const float b = out[k + 1] + (gain * in[k + 1]);
            const float c = out[k + 2] + (gain * in[k + 2]);
            const float d = out[k + 3] + (gain * in[k + 3]);
            out[k] = a;
            out[k + 1] = b;
            out[k + 2] = c;
            out[k + 3] = d;
        }
        for (; k < n; ++k) {
            out[k] += gain * in[k];
        }
    }

    // The same with a gain that takes a step before each sample. Returns the last gain.
    static float add_ramp(const float* in, float* out, std::size_t n, float gain, float step) {
        std::size_t k = 0;
        for (; k + 4 <= n; k += 4) {
            const float g0 = gain + step;
            const float g1 = g0 + step;
            const float g2 = g1 + step;
            gain = g2 + step;
            const float a = out[k] + (g0 * in[k]);
            const float b = out[k + 1] + (g1 * in[k + 1]);
            const float c = out[k + 2] + (g2 * in[k + 2]);
            const float d = out[k + 3] + (gain * in[k + 3]);
            out[k] = a;
            out[k + 1] = b;
            out[k + 2] = c;
            out[k + 3] = d;
        }
        for (; k < n; ++k) {
            gain += step;
            out[k] += gain * in[k];
        }
        return gain;
    }

    Gains gains_{};
    Gains target_{};
    Gains step_{};
    std::size_t left_ = 0;  // samples of the ramp still to come
};

}  // namespace iclforge::render
