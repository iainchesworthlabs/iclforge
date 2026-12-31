#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/base/executor.hpp"
#include "iclforge/objects/oamd.hpp"
#include "iclforge/render/object_glide.hpp"
#include "iclforge/render/render.hpp"

#include "ac4_bridge.hpp"

// An AC-4 presentation's objects placed on the player's layout, block by block, for
// LayoutRenderer::render_with(). It follows the rules that the desktop applications' renderer
// follows (apps/shared/media/src/ac4_object_render.hpp, which this component cannot reach): a
// dynamic object goes where its position says at its gain, silent while it is inactive; a bed
// object and an LFE go to their speaker; an update takes effect at its sample and the gains move
// to it in a straight line over its ramp.

namespace iclforge::inline v1::ac4bridge {

// How many of a block's objects count against a limit: all but the LFEs, which cost no placement.
[[nodiscard]] inline std::size_t placed_objects(const iclforge::ac4::PcmBlock& block) {
    return static_cast<std::size_t>(
        std::ranges::count_if(block.objects, [](const auto& object) { return !object.lfe; }));
}

// The channels beside them that count too: a channel is decoded as an object is, so a bed takes the
// time of as many objects as it has channels.
[[nodiscard]] inline std::size_t full_channels(const iclforge::ac4::PcmBlock& block) {
    return static_cast<std::size_t>(std::ranges::count_if(block.speakers, [](auto speaker) {
        return speaker != iclforge::ac4::Speaker::kLfe && speaker != iclforge::ac4::Speaker::kLfe2;
    }));
}

// What a play leaves out of a presentation that has more objects than the board decodes in real
// time.
enum class ObjectsLeftOut : std::uint8_t {
    kNone,
    // The objects beside the channels: the channels play alone.
    kObjects,
    // The reconstruction of objects alone from the signals they are coded in: core decoding (ETSI
    // TS 103 190-2 clause 4.7) plays those few signals, each at its own place, and nothing is
    // missing but the separation. Objects that are each coded as a signal of their own are all
    // still there.
    kReconstruction,
};

// What to leave out of a play whose block is `block`, when `max` objects and channels together (the
// LFEs not counted) are what the board decodes in real time; kNone where the block fits.
[[nodiscard]] inline ObjectsLeftOut to_leave_out(const iclforge::ac4::PcmBlock& block,
                                                 std::size_t max) {
    if (block.objects.empty() || placed_objects(block) + full_channels(block) <= max) {
        return ObjectsLeftOut::kNone;
    }
    return block.channels.empty() ? ObjectsLeftOut::kReconstruction : ObjectsLeftOut::kObjects;
}

// `config` for a decoder that leaves `out` out.
inline void leave_out(ObjectsLeftOut out, iclforge::ac4::DecoderConfig& config) {
    config.skip_objects = config.skip_objects || out == ObjectsLeftOut::kObjects;
    if (out == ObjectsLeftOut::kReconstruction) {
        config.decoding = iclforge::ac4::DecodingMode::kCore;
    }
}

class ObjectPlacer {
   public:
    // Each object starts afresh, at its own gains and with no ramp, with the next block.
    void reset() { tracks_.clear(); }

    // `block`'s objects added into the slots of `renderer`'s layout. With an `executor` that has a
    // second lane, which nothing else may use for this time, the lanes share the work; the samples
    // are the same.
    void add(const iclforge::ac4::PcmBlock& block, const iclforge::render::LayoutRenderer& renderer,
             std::span<const std::span<float>> out, iclforge::base::Executor* executor = nullptr) {
        // Blocks that nobody placed, or another set of objects: the tracks say nothing of these.
        if (block.position != next_ || tracks_.size() != block.objects.size()) {
            tracks_.assign(block.objects.size(), Track{});
            for (std::size_t o = 0; o < block.objects.size(); ++o) {
                const iclforge::ac4::BlockObject& object = block.objects[o];
                if (object.properties != nullptr) {
                    tracks_[o].glide.set(
                        gains_of(object, *object.properties, renderer, tracks_[o]));
                }
            }
        }
        next_ = block.position + block.samples;
        // First the stretches between the updates, in order; then the gains of each object's
        // updates, which are the slow part where objects move; and then the slots.
        steps_.clear();
        for (std::size_t o = 0; o < block.objects.size(); ++o) {
            const iclforge::ac4::BlockObject& object = block.objects[o];
            Track& track = tracks_[o];
            track.first_step = steps_.size();
            std::size_t at = 0;
            std::size_t left = track.glide.left();
            for (const iclforge::ac4::ObjectUpdate& update : object.updates) {
                const std::size_t until = std::clamp(update.sample, at, object.samples.size());
                steps_.push_back(Step{.glide = &track.glide,
                                      .samples = object.samples.subspan(at, until - at),
                                      .at = at,
                                      .left = left,
                                      .update = &update});
                at = until;
                left = Glide::ramp_of(update.ramp_samples);
            }
            steps_.push_back(Step{.glide = &track.glide,
                                  .samples = object.samples.subspan(at),
                                  .at = at,
                                  .left = left});
            track.glide.set_left(Glide::left_after(left, object.samples.size() - at));
        }
        share(executor, block.objects.size(), [&](std::size_t o) {
            Track& track = tracks_[o];
            for (std::size_t s = track.first_step; steps_[s].update != nullptr; ++s) {
                steps_[s].to =
                    gains_of(block.objects[o], steps_[s].update->properties, renderer, track);
            }
        });
        share(executor, std::tuple_size_v<Gains>, [&](std::size_t slot) {
            float* const dst = slot < out.size() ? out[slot].data() : nullptr;
            for (const Step& step : steps_) {
                step.glide->mix_slot(slot, step.samples, dst != nullptr ? dst + step.at : nullptr,
                                     step.left);
                if (step.update != nullptr) {
                    step.glide->move_slot(slot, step.to[slot], step.update->ramp_samples);
                }
            }
        });
    }

   private:
    using Glide = iclforge::render::ObjectGlide;
    using Gains = Glide::Gains;

    // `task(0)` to `task(count - 1)`, on the executor's lanes where it has more than one.
    template <typename Task>
    static void share(iclforge::base::Executor* executor, std::size_t count, const Task& task) {
        if (executor == nullptr || executor->lanes() < 2) {
            for (std::size_t i = 0; i < count; ++i) {
                task(i);
            }
            return;
        }
        const Task* shared = &task;
        executor->run(
            count,
            [](void* context, std::size_t index, std::size_t /*lane*/) {
                (**static_cast<const Task**>(context))(index);
            },
            &shared);
    }

    // One stretch of an object's samples, and the update that comes after it, if one does.
    struct Step {
        Glide* glide = nullptr;
        std::span<const float> samples;
        std::size_t at = 0;    // the first of them in the block
        std::size_t left = 0;  // of the ramp, before the first of them
        const iclforge::ac4::ObjectUpdate* update = nullptr;
        Gains to{};  // the update's
    };

    struct Track {
        iclforge::render::ObjectGlide glide;
        // The last properties gains were worked out for, and those gains: most updates repeat the
        // ones before them, and the panner's trigonometry is in double.
        std::optional<iclforge::objects::oba::DisplayObject> placed;
        Gains gains{};
        std::size_t first_step = 0;  // of this block, in steps_
    };

    [[nodiscard]] static const Gains& gains_of(const iclforge::ac4::BlockObject& object,
                                               const iclforge::ac4::ObjectProperties& properties,
                                               const iclforge::render::LayoutRenderer& renderer,
                                               Track& track) {
        iclforge::objects::oba::DisplayObject wanted;
        wanted.position = {
            .x = properties.position[0], .y = properties.position[1], .z = properties.position[2]};
        wanted.gain_db = properties.gain_db;
        wanted.active = properties.active;
        if (track.placed.has_value() && track.placed->position.x == wanted.position.x &&
            track.placed->position.y == wanted.position.y &&
            track.placed->position.z == wanted.position.z &&
            track.placed->gain_db == wanted.gain_db && track.placed->active == wanted.active) {
            return track.gains;
        }
        track.placed = wanted;
        if (object.lfe || (object.kind == iclforge::ac4::ObjectKind::kBed && object.speaker)) {
            const auto where = location(object.speaker.value_or(iclforge::ac4::Speaker::kLfe));
            track.gains = where.has_value() ? renderer.gains_at(*where) : Gains{};
            const float gain =
                wanted.active ? static_cast<float>(std::pow(10.0, wanted.gain_db / 20.0)) : 0.0F;
            for (float& g : track.gains) {
                g *= gain;
            }
        } else {
            track.gains = renderer.gains_of(wanted);
        }
        return track.gains;
    }

    std::vector<Track> tracks_;
    std::vector<Step> steps_;  // kept for its memory
    std::uint64_t next_ = 0;  // the position of the block after the last one placed
};

}  // namespace iclforge::ac4bridge
