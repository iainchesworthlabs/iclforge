#pragma once

#include <atomic>
#include <cstddef>
#include <span>

// A gain that an output applies to what it takes from its queue, on the device's thread, so that a
// change is heard after the device's own buffer and not after everything queued ahead of it.
//
// set() may be called from any thread. settle() and apply() belong to the device's thread, or to
// whoever starts it before it runs. No locks and no allocation.

namespace iclforge::inline v1::audio {

class OutputGain {
   public:
    // The linear factor to go to. 1 leaves the samples as they are, bit for bit.
    void set(float gain) { target_.store(gain, std::memory_order_relaxed); }
    [[nodiscard]] float target() const { return target_.load(std::memory_order_relaxed); }

    // Takes the target at once: for a stream that is starting, which has nothing to move from.
    void settle() { current_ = target(); }

    // Applies the gain to a block of whole interleaved frames. A block that finds a new target
    // moves to it in a straight line and ends on it, because a step in the gain is a click.
    void apply(std::span<float> interleaved, std::size_t channels) {
        const float to = target();
        const float from = current_;
        if (from == to) {
            if (to != 1.0F) {
                for (float& sample : interleaved) {
                    sample *= to;
                }
            }
            return;
        }
        const std::size_t frames = channels == 0 ? 0 : interleaved.size() / channels;
        if (frames == 0) {
            return;
        }
        const float step = (to - from) / static_cast<float>(frames);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            const float gain =
                frame + 1 == frames ? to : from + (step * static_cast<float>(frame + 1));
            for (float& sample : interleaved.subspan(frame * channels, channels)) {
                sample *= gain;
            }
        }
        current_ = to;
    }

   private:
    std::atomic<float> target_{1.0F};
    float current_ = 1.0F;
};

}  // namespace iclforge::audio
