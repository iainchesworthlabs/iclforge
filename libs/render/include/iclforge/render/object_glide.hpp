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

namespace iclforge::render {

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
        target_ = target;
        left_ = static_cast<std::size_t>(std::max(ramp_samples, 0));
        if (left_ == 0) {
            gains_ = target;
            return;
        }
        for (std::size_t slot = 0; slot < step_.size(); ++slot) {
            step_[slot] = (target_[slot] - gains_[slot]) / static_cast<float>(left_);
        }
    }

    // `samples` added to every slot of `out` from its sample `offset` on, each slot as long as
    // that needs.
    void mix(std::span<const float> samples, std::span<const std::span<float>> out,
             std::size_t offset) {
        const std::size_t ramp = std::min(left_, samples.size());
        const bool arrives = left_ > 0 && ramp == left_;
        const std::size_t slots = std::min(out.size(), gains_.size());
        for (std::size_t slot = 0; slot < slots; ++slot) {
            float* const dst = out[slot].data() + offset;
            float gain = gains_[slot];
            std::size_t k = 0;
            if (ramp > 0 && (gain != 0.0F || target_[slot] != 0.0F)) {
                // The last sample of the ramp takes the target itself, and not what the steps
                // add up to.
                const std::size_t steps = arrives ? ramp - 1 : ramp;
                for (; k < steps; ++k) {
                    gain += step_[slot];
                    dst[k] += gain * samples[k];
                }
                if (arrives) {
                    gain = target_[slot];
                    dst[k] += gain * samples[k];
                }
                gains_[slot] = gain;
            }
            if (gain == 0.0F) {
                continue;
            }
            for (k = ramp; k < samples.size(); ++k) {
                dst[k] += gain * samples[k];
            }
        }
        left_ -= ramp;
        if (arrives) {
            gains_ = target_;
        }
    }

   private:
    Gains gains_{};
    Gains target_{};
    Gains step_{};
    std::size_t left_ = 0;  // samples of the ramp still to come
};

}  // namespace iclforge::render
