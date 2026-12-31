#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "iclforge/base/layout.hpp"
#include "iclforge/objects/joc_domain.hpp"
#include "iclforge/objects/oamd.hpp"
#include "iclforge/render/float_biquad.hpp"
#include "iclforge/render/layout.hpp"
#include "iclforge/render/pcm_block.hpp"
#include "iclforge/render/spatial.hpp"

// From what the decoder rendered to what the speakers want, one 256-sample
// block at a time.
//
// The decoder hands over a PcmBlock: the coded channels of the programme in
// Table E2.5 order and, when the stream carries an object layer and the
// decoder reconstructed it, the objects beside them with the metadata that
// places them. This turns that into one block per output slot of an
// OutputLayout, two ways:
//
//   THE BED, when there are no objects to place (an AC-3 or plain E-AC-3
//   stream, or a player that chose not to reconstruct). Every coded channel is
//   a source at its Table E2.5 direction, panned onto the layout's speakers by
//   iclforge::spatial::pan_direction - which for a channel whose location the layout
//   has is unit gain to that one slot, exactly, and for one it lacks (a 7.1
//   stream's rear surrounds on a 5.1 room) is the pairwise spread the panner
//   gives. The LFE goes to the LFE slots and nowhere else.
//
//   THE OBJECTS, when a unit carries them and the player asked for them. Each
//   object's own reconstructed audio is summed into the speakers by its OAMD
//   position, at its own gain - the render firmware/baremetal/probe.cpp's
//   eac3_atmos_render row performs and forge's `qc objects=` meters, in the
//   same arithmetic and the same order, so a level measured here agrees with
//   the probe's reference to the digit. The bed's other channels are NOT added
//   on top: for a JOC programme the bed IS the objects' 5.1 fold, and adding it
//   would render everything twice. The bed's LFE passes through, because it is
//   not an object - and it passes through late. A reconstructed object comes
//   out oba::joc::reconstruction_delay() samples after the bed it was pulled
//   from (docs/library/decoding.md, "Atmos objects lag the bed"): 576 in the
//   QMF domain a decoder reconstructs in by default, 256 in the MDCT-band one
//   (set_joc_domain). Played as it arrives, the LFE would reach the room that
//   far ahead of the objects it goes with, so it goes through a delay line of
//   that length first. The bass a small speaker hands to the LFE feed (below)
//   is the objects' own and already late, so it is not held back again.
//   libs/render/tests/test_object_lfe_timing.cpp measures both, end to end.
//
// The gains are trigonometry in double, refreshed when the coded layout
// changes (set_bed) and once per unit for the objects (set_objects, on the
// unit's first block); the per-sample work is float multiply-adds on the FPU,
// which is where an ESP32-S3 spends its time well. render() never allocates.
// Outside it, nothing here does but describe_objects' own vector of
// descriptions, once per unit, and the LFE's delay line, once, when
// set_objects() first has an object to place - 2,304 bytes for a 5.1 bed in
// the QMF domain, 1,024 in the MDCT-band one, and nothing for a renderer that
// only ever plays the bed. The line is a vector rather than an array in the
// object because this object is copied by value onto small FreeRTOS stacks
// (the ESP32 player constructs one there), the case OutputLayout::kTextBytes'
// comment records a boot loop from.
//
// Moved from the ESP-IDF component with layout.hpp, and tested on the host in
// libs/render/tests/test_layout.cpp: the geometry has its own tests under
// libs/render/tests/, so what is checked here is the indexing between coded
// channels, objects and slots - the part where a swapped subscript is silent.
//
// Bass management. A slot marked ":small" (OutputLayout::listed()) cannot
// reproduce the bottom two octaves, so its bass is redirected to the LFE
// feed rather than sent there - the same thing every AVR's speaker-size
// setting does. A matched high-pass/low-pass pair per small slot, same
// corner frequency and Q (Butterworth, 1/sqrt(2)) on both sides, since a
// mismatched pair would leave a dip or a peak in the room's response around
// the crossover. Only ever reached through render(): fold() never returns a
// target for a layout with an LFE feed, and a small speaker is rejected
// unless the layout has one, so a layout with any small speaker can never
// reach render_folded() - nothing to branch on there. The filters are
// FloatBiquad (ac3/render/float_biquad.hpp), which says why they are float
// rather than iclforge::dsp::Biquad. The corner is a setting (set_crossover_hz),
// in the range an AVR's speaker setup offers.

namespace iclforge::inline v1::render {

class LayoutRenderer {
   public:
    using Location = iclforge::base::Location;
    static constexpr std::size_t kMaxSlots = OutputLayout::kMaxSlots;
    // JOC carries at most sixteen objects (TS 103 420); a rendered programme
    // has at most sixteen slots (§E3.8.2).
    static constexpr std::size_t kMaxObjects = 16;
    static constexpr std::size_t kMaxCoded = 16;
    // The standard AVR bass-management crossover - not §7.8's LFE handling
    // (iclforge::ac3::OutputConfig::mix_lfe) or bundle C's ~120 Hz LFE-channel
    // low-pass (iclforge::dsp::LfeLowpass), both different questions.
    static constexpr double kDefaultCrossoverHz = 80.0;
    // What set_crossover_hz() accepts: the span an AVR's speaker setup offers
    // (40 to 250 Hz is typical), well inside the rates the renderer runs at.
    static constexpr double kMinCrossoverHz = 40.0;
    static constexpr double kMaxCrossoverHz = 250.0;

    // sample_rate_hz and crossover_hz only matter when `layout` has a
    // ":small" speaker (OutputLayout::has_small()); with none, small_slots_
    // stays empty, crossover_hp_/crossover_lp_ are never resized, and this
    // costs three empty vector headers rather than filter state for slots
    // nothing uses - the ESP32-S3 WiFi shape's internal heap has been seen
    // with under 1 KB free during a 7.1.4 play,
    // and a fixed per-instance cost paid by every layout regardless of
    // whether it is small-aware would eat straight into that. sample_rate_hz
    // defaults to the boards' only rate. crossover_hz is taken as given here;
    // set_crossover_hz() is the checked way to change it.
    explicit LayoutRenderer(const OutputLayout& layout, std::uint32_t sample_rate_hz = 48000,
                            double crossover_hz = kDefaultCrossoverHz)
        : layout_(layout), sample_rate_hz_(sample_rate_hz), crossover_hz_(crossover_hz) {
        int lfe_slot = -1;
        int any_lfe_slot = -1;
        // Table A.7's note 2: a surround pair is Back in a 5.X layout or
        // smaller and Side in a larger one, so the zones of a speaker depend
        // on the room it is in - settled once, here, for the objects'
        // zone constraints (set_objects).
        bool wide_layout = false;
        for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
            const Speaker& speaker = layout_.slot(slot);
            if (speaker.kind == Speaker::Kind::kSpeaker && speaker.location.has_value()) {
                const Location where = *speaker.location;
                wide_layout = wide_layout || where == Location::kLrs || where == Location::kRrs ||
                              where == Location::kLsd || where == Location::kRsd ||
                              where == Location::kLw || where == Location::kRw;
            }
        }
        for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
            const Speaker& speaker = layout_.slot(slot);
            if (speaker.kind == Speaker::Kind::kSpeaker) {
                target_directions_[targets_] = speaker.direction;
                target_slots_[targets_] = slot;
                target_zones_[targets_] =
                    static_cast<std::uint8_t>(speaker.location.has_value()
                                                  ? iclforge::spatial::speaker_zones(
                                                        *speaker.location, wide_layout)
                                                  : iclforge::spatial::direction_zones(
                                                        speaker.direction));
                ++targets_;
                if (speaker.small) {
                    small_slots_.push_back(slot);
                }
            } else if (speaker.kind == Speaker::Kind::kLfe) {
                if (any_lfe_slot < 0) {
                    any_lfe_slot = static_cast<int>(slot);
                }
                // The same feed set_bed()'s own LFE routing prefers: never
                // the one named LFE2 while another LFE feed exists.
                if (lfe_slot < 0 && speaker.location != Location::kLfe2) {
                    lfe_slot = static_cast<int>(slot);
                }
            }
        }
        has_small_ = !small_slots_.empty();
        lfe_slot_ = lfe_slot >= 0 ? lfe_slot : any_lfe_slot;
        if (has_small_) {
            crossover_hp_.resize(small_slots_.size());
            crossover_lp_.resize(small_slots_.size());
            configure_crossover();
            // Bass management works on these whatever is fed (reached_slots()).
            for (const std::size_t slot : small_slots_) {
                always_reach_ |= std::uint32_t{1} << slot;
            }
            if (lfe_slot_ >= 0) {
                always_reach_ |= std::uint32_t{1} << static_cast<unsigned>(lfe_slot_);
            }
        }
    }

    [[nodiscard]] const OutputLayout& layout() const { return layout_; }

    [[nodiscard]] double crossover_hz() const { return crossover_hz_; }

    // A new bass-management corner for the small speakers, from the next block.
    // The filters keep their state, so a change while playing is a change of
    // response rather than a click. False, changing nothing, outside
    // [kMinCrossoverHz, kMaxCrossoverHz]. Kept, and reported by
    // crossover_hz(), for a layout with no small speaker, which has no filter
    // to change.
    bool set_crossover_hz(double hz) {
        if (!(hz >= kMinCrossoverHz && hz <= kMaxCrossoverHz)) {
            return false;
        }
        crossover_hz_ = hz;
        configure_crossover();
        return true;
    }

    // The domain the decoder reconstructs the objects in
    // (iclforge::ac3::DecoderConfig::joc_domain), which is what decides how far they
    // trail their bed: object_lag() becomes oba::joc::reconstruction_delay()
    // of it. kQmf, the decoder's default, until this says otherwise. A change
    // empties the LFE's delay line, so the LFE is silent for the new lag
    // rather than played out of order.
    void set_joc_domain(iclforge::objects::oba::joc::Domain domain) {
        const auto lag =
            static_cast<std::size_t>(iclforge::objects::oba::joc::reconstruction_delay(domain));
        if (lag != object_lag_) {
            object_lag_ = lag;
            size_lfe_delay();
        }
    }

    // How many samples render() holds the bed's LFE back while it places
    // objects.
    [[nodiscard]] std::size_t object_lag() const { return object_lag_; }

    // The coded layout of the units about to arrive: the channels a PcmBlock
    // will carry, in its order. Recomputes every bed gain. Call when it
    // changes, which for a stream is once - but idempotent for a caller that
    // announces the same layout again: the LFE's delay line, when there is
    // one, is only emptied if the coded LFE channels themselves actually
    // move or change count, not on every call.
    void set_bed(const iclforge::base::Layout& coded) {
        coded_ = coded;
        bed_channels_ = std::min(static_cast<std::size_t>(coded.count), kMaxCoded);
        for (auto& row : bed_gains_) {
            row.fill(0.0F);
        }
        // set_bed() has to be idempotent when the bed is unchanged - a caller
        // that re-announces the same coded layout every unit (decode_and_render
        // in apps/hearth/engine/tests/test_group.cpp does; BurstOutput::place() instead
        // guards the call with same_layout()) must not disturb the LFE's delay
        // line, or two renderers fed the identical programme through the two
        // styles of caller fall out of phase with each other and diverge
        // sample by sample from there on - see the header comment on the
        // delay line. So the old topology is kept here and compared after the
        // loop below rebuilds it; only a genuine change - a different coded
        // index, or a different count of LFE channels - empties the line.
        const std::array<std::uint8_t, kMaxCoded> previous_lfe_coded = lfe_coded_;
        const std::size_t previous_lfe_channels = lfe_channels_;
        lfe_channels_ = 0;
        // Where the coded surrounds sit depends on the coded layout's own
        // company, exactly as the output layout's do - see OutputLayout.
        const bool has_rears = coded.index_of(Location::kLrs) >= 0;
        const bool has_side_discrete = coded.index_of(Location::kLsd) >= 0;
        for (std::size_t c = 0; c < bed_channels_; ++c) {
            const Location location = coded[static_cast<int>(c)];
            if (location == Location::kLfe || location == Location::kLfe2) {
                lfe_coded_[lfe_channels_++] = static_cast<std::uint8_t>(c);
            }
            place_location(location, has_rears, has_side_discrete, bed_gains_[c]);
        }
        const bool lfe_topology_changed =
            lfe_channels_ != previous_lfe_channels ||
            !std::equal(lfe_coded_.begin(), lfe_coded_.begin() + static_cast<std::ptrdiff_t>(lfe_channels_),
                       previous_lfe_coded.begin());
        if (lfe_topology_changed) {
            size_lfe_delay();
        }
        direct_ = true;
        bed_reach_ = 0;
        for (std::size_t c = 0; c < bed_channels_; ++c) {
            for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
                if (bed_gains_[c][slot] != 0.0F) {
                    if (bed_gains_[c][slot] != 1.0F || ((bed_reach_ >> slot) & 1U) != 0) {
                        direct_ = false;
                    }
                    direct_coded_[slot] = static_cast<std::uint8_t>(c);
                    bed_reach_ |= std::uint32_t{1} << slot;
                }
            }
        }
    }

    // render_reached() without objects at unity gain, for a block it would only copy: each slot
    // that the bed reaches carries one coded channel, at 1.0, and nothing works on the slots
    // afterwards (no small speaker, no LFE held back for objects). `from[slot]` is then set to the
    // first `n` samples of that channel for each slot in the mask it returns, which is
    // render_reached()'s, and the caller reads the channels where they are. Nothing, with `from` as
    // it was, for any other block. A sample of -0.0 stays -0.0, where the render would add it to
    // 0.0 and give 0.0.
    [[nodiscard]] std::optional<std::uint32_t> direct_slots(
        const iclforge::render::PcmBlock& block, std::size_t n,
        std::span<std::span<const float>> from) const {
        if (!direct_ || has_small_ || lfe_delay_taken_ || block.channels.size() < bed_channels_ ||
            from.size() < layout_.slots()) {
            return std::nullopt;
        }
        for (std::size_t c = 0; c < bed_channels_; ++c) {
            if (block.channels[c].size() < n) {
                return std::nullopt;
            }
        }
        for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
            if (((bed_reach_ >> slot) & 1U) != 0) {
                from[slot] = block.channels[direct_coded_[slot]].first(n);
            }
        }
        return bed_reach_;
    }

    // The objects of the unit about to be rendered, as describe_objects sees
    // them: position, gain and whether active. Only the first kMaxObjects are
    // placed. The first call with any takes the LFE's delay line (see the
    // header comment); later ones reuse it.
    void set_objects(std::span<const iclforge::objects::oba::DisplayObject> objects) {
        object_count_ = std::min(objects.size(), kMaxObjects);
        for (std::size_t i = 0; i < object_count_; ++i) {
            object_gains_[i] = gains_of(objects[i]);
        }
        if (object_count_ > 0 && !lfe_delay_taken_) {
            lfe_delay_taken_ = true;
            size_lfe_delay();
        }
        object_reach_ = 0;
        for (std::size_t i = 0; i < object_count_; ++i) {
            for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
                if (object_gains_[i][slot] > 0.0F) {
                    object_reach_ |= std::uint32_t{1} << slot;
                }
            }
        }
    }

    // The same, from the metadata a PcmBlock carries. `audio_count` is how
    // many object signals the block has (PcmBlock::objects.size()); the
    // description and the audio are parallel, so the shorter wins.
    void set_objects(const iclforge::objects::oba::DecodedProgram* metadata,
                     std::size_t audio_count) {
        if (metadata == nullptr || audio_count == 0) {
            object_count_ = 0;
            return;
        }
        const std::vector<iclforge::objects::oba::DisplayObject> described = iclforge::objects::oba::describe_objects(*metadata);
        const std::size_t count = std::min(described.size(), audio_count);
        set_objects(
            std::span<const iclforge::objects::oba::DisplayObject>(described.data(), count));
    }

    // One gain a slot of the layout, 0 past its last.
    using SlotGains = std::array<float, kMaxSlots>;

    // The gain of `object` into each slot, as set_objects() would give it, with nothing set: for a
    // caller that moves its objects' gains itself (ObjectGlide, render_with()).
    [[nodiscard]] SlotGains gains_of(const iclforge::objects::oba::DisplayObject& object) const {
        SlotGains out{};
        if (!object.active || targets_ == 0) {
            return out;
        }
        std::array<double, kMaxSlots> gains{};
        pan_object(object, std::span<double>(gains.data(), targets_));
        const double linear = std::pow(10.0, object.gain_db / 20.0);
        for (std::size_t t = 0; t < targets_; ++t) {
            // Double until here, float from here: the probe's arithmetic.
            out[target_slots_[t]] = static_cast<float>(gains[t] * linear);
        }
        return out;
    }

    // The gain of a sound meant for the speaker at `location` into each slot, as set_bed() gives a
    // bed of that one channel, with nothing set.
    [[nodiscard]] SlotGains gains_at(Location location) const {
        SlotGains out{};
        place_location(location, /*has_rears=*/false, /*has_side_discrete=*/false, out);
        return out;
    }

    [[nodiscard]] std::size_t object_count() const { return object_count_; }
    [[nodiscard]] std::size_t bed_channels() const { return bed_channels_; }
    [[nodiscard]] float bed_gain(std::size_t coded, std::size_t slot) const {
        return bed_gains_[coded][slot];
    }
    [[nodiscard]] float object_gain(std::size_t object, std::size_t slot) const {
        return object_gains_[object][slot];
    }

    // The slots the bed reaches, bit n for slot n: every slot a coded channel
    // has a gain into, or with `lfe_only` the ones the bed's LFE reaches -
    // which is all of the bed render() plays while it places objects. Also
    // sets the LFE feed's bit when bass management would reach it: a small
    // slot the bed itself feeds has its low end redirected to the LFE feed by
    // render() regardless of `lfe_only` or whether that call places objects
    // instead of the bed - see render.hpp's header comment on the crossover.
    [[nodiscard]] std::uint16_t bed_slots(bool lfe_only = false) const {
        std::uint16_t mask = 0;
        for (std::size_t c = 0; c < bed_channels_; ++c) {
            const Location location = coded_[static_cast<int>(c)];
            if (lfe_only && location != Location::kLfe && location != Location::kLfe2) {
                continue;
            }
            for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
                if (bed_gains_[c][slot] != 0.0F) {
                    mask = static_cast<std::uint16_t>(mask | (1U << slot));
                }
            }
        }
        if (has_small_ && lfe_slot_ >= 0 && bed_feeds_a_small_slot()) {
            mask = static_cast<std::uint16_t>(mask | (1U << static_cast<unsigned>(lfe_slot_)));
        }
        return mask;
    }

    // The slots the current objects reach (set_objects), the same way.
    [[nodiscard]] std::uint16_t object_slots() const {
        std::uint16_t mask = 0;
        for (std::size_t i = 0; i < object_count_; ++i) {
            for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
                if (object_gains_[i][slot] > 0.0F) {
                    mask = static_cast<std::uint16_t>(mask | (1U << slot));
                }
            }
        }
        return mask;
    }

    // One block. `out` is one span per slot of the layout (out.size() ==
    // layout().slots()), each at least as long as the block; the first
    // block-length samples of every slot are OVERWRITTEN - an empty slot with
    // zeros, so a bus reused from the last block never replays it. `objects`
    // says whether to place the objects the block carries (when it carries
    // none, the bed is placed whatever this says); `gain` is applied to
    // everything, 1.0 being free. While objects are placed, the LFE a slot
    // plays is the bed's of object_lag() samples before.
    void render(const iclforge::render::PcmBlock& block, bool objects, float gain,
                std::span<const std::span<float>> out) {
        render_slots(block, objects, gain, out, all_slots());
    }

    // The slots the layout has, bit n for slot n.
    [[nodiscard]] std::uint32_t all_slots() const {
        return layout_.slots() >= 32 ? ~std::uint32_t{0} : (std::uint32_t{1} << layout_.slots()) - 1U;
    }

    // The slots a render() with these settings can put anything but zeros in, bit n for slot n:
    // every slot a coded channel has a gain into (and, with `objects`, a placed object does), the
    // slots bass management works on (every small slot and the LFE feed they redirect to, whatever
    // the bed feeds, since a filter keeps ringing after its input stops), and nothing else. The
    // rest of a block is silence, so a caller that knows this need not zero it, route it, meter it
    // or copy it: render_reached() skips it. Worked out when the bed and the objects are set, not
    // per block.
    [[nodiscard]] std::uint32_t reached_slots(bool objects) const {
        std::uint32_t mask = bed_reach_ | always_reach_;
        if (objects && object_count_ > 0) {
            mask |= object_reach_;
        }
        return mask;
    }

    // render(), for the slots reached_slots(objects) names alone: they are written, zeros and sums,
    // exactly as render() writes them, and every other slot of `out` is LEFT AS IT WAS, not zeroed.
    // Returns the mask, which is what the caller may read: a slot outside it holds whatever it held
    // before, and is silence for this block all the same.
    std::uint32_t render_reached(const iclforge::render::PcmBlock& block, bool objects, float gain,
                                 std::span<const std::span<float>> out) {
        const std::uint32_t reached = reached_slots(objects);
        render_slots(block, objects, gain, out, reached);
        return reached;
    }

    // A block of a programme whose objects are heard beside its bed, not in its place, and move
    // within the block (AC-4's): the block's channels as render() places a bed, then `add(n, out)`,
    // which adds the objects into the first n samples of any slot, then bass management and `gain`
    // over the sum. The block has n samples whether it has channels or not. Every slot is written.
    template <typename Add>
    void render_with(const iclforge::render::PcmBlock& block, std::size_t n, float gain,
                     std::span<const std::span<float>> out, Add&& add) {
        for (const std::span<float>& slot : out) {
            n = std::min(n, slot.size());
        }
        const std::size_t slots = std::min(out.size(), layout_.slots());
        for (std::size_t slot = 0; slot < slots; ++slot) {
            std::fill_n(out[slot].data(), n, 0.0F);
        }
        place_bed(block, n, slots, out);
        add(n, out.first(slots));
        finish_slots(n, slots, gain, out, all_slots());
    }

    // Drops the crossover filters' delay-line state (not their
    // coefficients) and silences the LFE's delay line, for reuse across
    // streams - the same reasoning iclforge::ac3::OutputStage::reset() has for its own
    // Lt/Rt phase-shift history. A no-op when nothing is small and no object
    // has been placed.
    void reset() {
        for (FloatBiquad& hp : crossover_hp_) {
            hp.reset();
        }
        for (FloatBiquad& lp : crossover_lp_) {
            lp.reset();
        }
        std::fill(lfe_delay_.begin(), lfe_delay_.end(), 0.0F);
        lfe_delay_at_ = 0;
    }

    // A block the decoder's own output stage already folded (kLoRo, kLtRt,
    // kMono): channel j goes to the j-th full-bandwidth slot, or by name when
    // the slots have names - L to the slot named L, R to R - so a list that
    // wires a stereo DAC as "R,L" still plays the right way round. Empty and
    // LFE slots are written as zeros.
    void render_folded(const iclforge::render::PcmBlock& block, float gain,
                       std::span<const std::span<float>> out) const {
        const std::size_t slots = std::min(out.size(), layout_.slots());
        const std::size_t n = block_length(block, out);
        for (std::size_t slot = 0; slot < slots; ++slot) {
            std::fill_n(out[slot].data(), n, 0.0F);
        }
        std::size_t next_speaker = 0;
        for (std::size_t ch = 0; ch < block.channels.size(); ++ch) {
            int slot = -1;
            if (block.channels.size() == 2) {
                slot = layout_.index_of(ch == 0 ? Location::kLeft : Location::kRight);
            }
            if (slot < 0) {
                while (next_speaker < slots &&
                       layout_.slot(next_speaker).kind != Speaker::Kind::kSpeaker) {
                    ++next_speaker;
                }
                if (next_speaker >= slots) {
                    break;
                }
                slot = static_cast<int>(next_speaker++);
            }
            const std::span<const float> src = block.channels[ch];
            float* const dst = out[static_cast<std::size_t>(slot)].data();
            const std::size_t m = std::min(n, src.size());
            if (gain == 1.0F) {
                std::copy_n(src.data(), m, dst);
            } else {
                for (std::size_t k = 0; k < m; ++k) {
                    dst[k] = src[k] * gain;
                }
            }
        }
    }

    // The slot channel `channel` of a folded block of `channels` channels is written to by render_folded(),
    // or -1 for a channel it has no slot for. The same rule, asked without rendering: a stereo pair goes to
    // the slots named L and R (so "R,L" still plays the right way round), anything else to the full-bandwidth
    // slots in order. A folded channel is copied to its slot as it is.
    [[nodiscard]] int folded_slot(std::size_t channel, std::size_t channels) const {
        std::size_t next_speaker = 0;
        for (std::size_t ch = 0; ch <= channel && ch < channels; ++ch) {
            int slot = -1;
            if (channels == 2) {
                slot = layout_.index_of(ch == 0 ? Location::kLeft : Location::kRight);
            }
            if (slot < 0) {
                while (next_speaker < layout_.slots() && layout_.slot(next_speaker).kind != Speaker::Kind::kSpeaker) {
                    ++next_speaker;
                }
                if (next_speaker >= layout_.slots()) {
                    return -1;
                }
                slot = static_cast<int>(next_speaker++);
            }
            if (ch == channel) {
                return slot;
            }
        }
        return -1;
    }

    // The one slot coded channel `coded` of the bed (set_bed) is rendered to when nothing else is done to it:
    // a speaker of the room named for the channel (gain 1, no other slot), in a room with no small speaker
    // (whose bass management would split it) and not an LFE channel (which goes through a delay line when
    // objects are placed). The slot then carries the channel's samples, bit for bit, so a meter may read the
    // channel in the slot's place. -1 for every other channel: one the room has no speaker for, which is
    // panned across several, or one in a room with a small speaker.
    [[nodiscard]] int unity_slot(std::size_t coded) const {
        if (coded >= bed_channels_ || has_small_) {
            return -1;
        }
        for (std::size_t i = 0; i < lfe_channels_; ++i) {
            if (lfe_coded_[i] == coded) {
                return -1;
            }
        }
        int found = -1;
        for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
            const float gain = bed_gains_[coded][slot];
            if (gain == 0.0F) {
                continue;
            }
            if (found >= 0 || gain != 1.0F) {
                return -1;
            }
            found = static_cast<int>(slot);
        }
        return found;
    }

   private:
    // set_bed()'s and gains_at()'s gains for a channel at `location` into `row`, which is zeros.
    void place_location(Location location, bool has_rears, bool has_side_discrete,
                        SlotGains& row) const {
        if (location == Location::kLfe || location == Location::kLfe2) {
            // LFE to the LFE feeds. A second LFE goes to a second feed when
            // the room has one, and joins the first otherwise; the first
            // never lands on a slot named LFE2.
            const bool layout_has_lfe2 = layout_.index_of(Location::kLfe2) >= 0;
            for (std::size_t slot = 0; slot < layout_.slots(); ++slot) {
                const Speaker& speaker = layout_.slot(slot);
                if (speaker.kind != Speaker::Kind::kLfe) {
                    continue;
                }
                const bool slot_is_lfe2 = speaker.location == Location::kLfe2;
                const bool wanted = location == Location::kLfe2
                                        ? (layout_has_lfe2 ? slot_is_lfe2 : !slot_is_lfe2)
                                        : !slot_is_lfe2;
                if (wanted) {
                    row[slot] = 1.0F;
                }
            }
            return;
        }
        const int exact = layout_.index_of(location);
        if (exact >= 0 &&
            layout_.slot(static_cast<std::size_t>(exact)).kind == Speaker::Kind::kSpeaker) {
            row[static_cast<std::size_t>(exact)] = 1.0F;
            return;
        }
        if (targets_ == 0) {
            return;
        }
        std::array<double, kMaxSlots> gains{};
        const auto direction =
            iclforge::spatial::direction_of(location, has_rears, has_side_discrete);
        iclforge::spatial::pan_direction(
            direction,
            std::span<const iclforge::spatial::Direction>(target_directions_.data(), targets_),
            std::span<double>(gains.data(), targets_));
        for (std::size_t t = 0; t < targets_; ++t) {
            row[target_slots_[t]] = static_cast<float>(gains[t]);
        }
    }

    // The unit-power gains of one object over the layout's speakers
    // (`gains` is sized to targets_ and overwritten, sum of squares 1).
    //
    // An object that says nothing about HOW it may be rendered - a point, no
    // lock, no zone, elevation allowed - is pan_direction of its direction
    // over every speaker, exactly what set_objects did before it knew of the
    // rest. The rest is spatial::pan_constrained: channel lock, zone
    // constraints and extent (§5.2.5, §5.2.6, §5.2.2), which §4.3 leaves to
    // the renderer but whose meaning §5.2 fixes. Object divergence (§5.2.7) is
    // not applied: the standard gives the amount and nothing about where the
    // two objects it makes should be.
    void pan_object(const iclforge::objects::oba::DisplayObject& object,
                    std::span<double> gains) const {
        const iclforge::spatial::ObjectConstraints constraints{
            .zone_constraints_idx = static_cast<int>(object.zone),
            .enable_elevation = object.enable_elevation,
            .snap = object.snap,
            .width = object.size.width,
            .depth = object.size.depth,
            .height = object.size.height};
        iclforge::spatial::pan_constrained(
            object.position.x, object.position.y, object.position.z, constraints,
            std::span<const iclforge::spatial::Direction>(target_directions_.data(), targets_),
            std::span<const std::uint8_t>(target_zones_.data(), targets_), gains);
    }

    // Every small slot's filter pair at the current corner: a matched
    // high-pass and low-pass, same frequency and Q, as the header comment
    // says. Their state is left alone.
    void configure_crossover() {
        for (std::size_t i = 0; i < crossover_hp_.size(); ++i) {
            crossover_hp_[i].set_highpass(crossover_hz_, sample_rate_hz_);
            crossover_lp_[i].set_lowpass(crossover_hz_, sample_rate_hz_);
        }
    }

    // Whether the bed's own gains reach any small slot at all - the
    // condition bed_slots() redirects into the LFE bit, since that is what
    // the crossover has something to act on. Independent of any `lfe_only`
    // filtering bed_slots() itself applies to the mask it returns.
    [[nodiscard]] bool bed_feeds_a_small_slot() const {
        for (std::size_t c = 0; c < bed_channels_; ++c) {
            for (const std::size_t slot : small_slots_) {
                if (bed_gains_[c][slot] != 0.0F) {
                    return true;
                }
            }
        }
        return false;
    }

    // High-passes every small slot in place and sums its low-passed
    // complement into the primary LFE slot - see the header comment. Called
    // only when has_small_; a no-op if the layout somehow has no LFE slot at
    // all (OutputLayout::listed() already refuses that combination, so this
    // is a defensive bound rather than a real case).
    void apply_crossover(std::size_t n, std::size_t slots, std::span<const std::span<float>> out) {
        if (lfe_slot_ < 0 || static_cast<std::size_t>(lfe_slot_) >= slots) {
            return;
        }
        float* const lfe = out[static_cast<std::size_t>(lfe_slot_)].data();
        for (std::size_t i = 0; i < small_slots_.size(); ++i) {
            const std::size_t slot = small_slots_[i];
            if (slot >= slots) {
                continue;
            }
            float* const dst = out[slot].data();
            FloatBiquad& hp = crossover_hp_[i];
            FloatBiquad& lp = crossover_lp_[i];
            for (std::size_t k = 0; k < n; ++k) {
                const float x = dst[k];
                dst[k] = hp.process(x);
                lfe[k] += lp.process(x);
            }
        }
    }

    // render() for the slots in `write`, which must hold every slot reached_slots() names (or be
    // every slot): the others are not touched at all. The writes below only ever land in reached
    // slots, so that is all `write` gates: the zeroing and the gain.
    void render_slots(const iclforge::render::PcmBlock& block, bool objects, float gain,
                      std::span<const std::span<float>> out, std::uint32_t write) {
        const std::size_t slots = std::min(out.size(), layout_.slots());
        const std::size_t n = block_length(block, out);
        for (std::size_t slot = 0; slot < slots; ++slot) {
            if ((write >> slot) & 1U) {
                std::fill_n(out[slot].data(), n, 0.0F);
            }
        }
        const bool place_objects = objects && object_count_ > 0 && !block.objects.empty();
        if (place_objects) {
            const std::size_t count = std::min(object_count_, block.objects.size());
            for (std::size_t i = 0; i < count; ++i) {
                const std::span<const float> audio = block.objects[i];
                if (audio.size() < n) {
                    continue;
                }
                for (std::size_t t = 0; t < targets_; ++t) {
                    const std::size_t slot = target_slots_[t];
                    if (slot >= slots) {
                        continue;
                    }
                    const float g = object_gains_[i][slot];
                    if (g <= 0.0F) {
                        continue;
                    }
                    float* const dst = out[slot].data();
                    for (std::size_t k = 0; k < n; ++k) {
                        dst[k] += g * audio[k];
                    }
                }
            }
            // The LFE, by way of its delay line, which set_objects() took
            // before object_count_ could be anything but zero.
            add_lfe(block, n, slots, out, /*delayed=*/true);
        } else {
            place_bed(block, n, slots, out);
        }
        finish_slots(n, slots, gain, out, write);
    }

    // The block's channels into the slots, at the gains set_bed() worked out.
    void place_bed(const iclforge::render::PcmBlock& block, std::size_t n, std::size_t slots,
                   std::span<const std::span<float>> out) {
        for (std::size_t c = 0; c < bed_channels_ && c < block.channels.size(); ++c) {
            // Once there is a delay line, the LFE goes by way of it below.
            if (!lfe_delay_taken_ || !coded_is_lfe(c)) {
                add_channel(block.channels[c], c, n, slots, out);
            }
        }
        // The bed's LFE as it arrives, and into the line too, so that objects
        // placed after a unit without them still find the LFE they go with.
        if (lfe_delay_taken_) {
            add_lfe(block, n, slots, out, /*delayed=*/false);
        }
    }

    // What follows the sum in each slot: bass management, and `gain` on the slots in `write`.
    void finish_slots(std::size_t n, std::size_t slots, float gain,
                      std::span<const std::span<float>> out, std::uint32_t write) {
        if (has_small_) {
            apply_crossover(n, slots, out);
        }
        if (gain != 1.0F) {
            for (std::size_t slot = 0; slot < slots; ++slot) {
                if (!((write >> slot) & 1U)) {
                    continue;
                }
                float* const dst = out[slot].data();
                for (std::size_t k = 0; k < n; ++k) {
                    dst[k] *= gain;
                }
            }
        }
    }

    static std::size_t block_length(const iclforge::render::PcmBlock& block,
                                    std::span<const std::span<float>> out) {
        std::size_t n = block.channels.empty() ? 0 : block.channels.front().size();
        if (n == 0 && !block.objects.empty()) {
            n = block.objects.front().size();
        }
        for (const auto& slot : out) {
            n = std::min(n, slot.size());
        }
        return n;
    }

    [[nodiscard]] bool coded_is_lfe(std::size_t c) const {
        const Location location = coded_[static_cast<int>(c)];
        return location == Location::kLfe || location == Location::kLfe2;
    }

    void add_channel(std::span<const float> src, std::size_t c, std::size_t n, std::size_t slots,
                     std::span<const std::span<float>> out) const {
        if (src.size() < n) {
            return;
        }
        add_samples(src.data(), n, c, 0, slots, out);
    }

    // `count` samples of coded channel `c` into every slot it reaches, at its
    // gain, starting `offset` samples into each.
    void add_samples(const float* src, std::size_t count, std::size_t c, std::size_t offset,
                     std::size_t slots, std::span<const std::span<float>> out) const {
        for (std::size_t slot = 0; slot < slots; ++slot) {
            const float g = bed_gains_[c][slot];
            if (g == 0.0F) {
                continue;
            }
            float* const dst = out[slot].data() + offset;
            if (g == 1.0F) {
                for (std::size_t k = 0; k < count; ++k) {
                    dst[k] += src[k];
                }
            } else {
                for (std::size_t k = 0; k < count; ++k) {
                    dst[k] += g * src[k];
                }
            }
        }
    }

    // The LFE's delay line for the bed and the lag as they now are, silent:
    // object_lag_ samples for each coded LFE channel, end to end. Nothing
    // until set_objects() has taken it.
    void size_lfe_delay() {
        if (!lfe_delay_taken_) {
            return;
        }
        lfe_delay_.assign(lfe_channels_ * object_lag_, 0.0F);
        lfe_delay_at_ = 0;
    }

    // The bed's LFE channels into their slots by way of the delay line. When
    // `delayed`, what the line gives back - each channel as it was
    // object_lag_ samples ago - and otherwise the block's own samples; into
    // the line, either way, go the block's samples, a run at a time up to the
    // line's end, so a block longer than the lag works too. A channel the
    // block lacks, or has short, is silence, as add_channel() takes it.
    void add_lfe(const iclforge::render::PcmBlock& block, std::size_t n, std::size_t slots,
                 std::span<const std::span<float>> out, bool delayed) {
        const std::size_t lag = object_lag_;
        for (std::size_t i = 0; i < lfe_channels_; ++i) {
            const std::size_t c = lfe_coded_[i];
            const std::span<const float> src =
                c < block.channels.size() ? block.channels[c] : std::span<const float>{};
            const bool present = src.size() >= n;
            float* const line = lfe_delay_.data() + (i * lag);
            std::size_t at = lfe_delay_at_;
            for (std::size_t k = 0; k < n;) {
                const std::size_t run = std::min(n - k, lag - at);
                if (delayed) {
                    add_samples(line + at, run, c, k, slots, out);
                } else if (present) {
                    add_samples(src.data() + k, run, c, k, slots, out);
                }
                if (present) {
                    std::copy_n(src.data() + k, run, line + at);
                } else {
                    std::fill_n(line + at, run, 0.0F);
                }
                k += run;
                at += run;
                if (at == lag) {
                    at = 0;
                }
            }
        }
        lfe_delay_at_ = (lfe_delay_at_ + n) % lag;
    }

    OutputLayout layout_;
    std::uint32_t sample_rate_hz_ = 48000;
    double crossover_hz_ = kDefaultCrossoverHz;
    std::array<iclforge::spatial::Direction, kMaxSlots> target_directions_{};
    std::array<std::size_t, kMaxSlots> target_slots_{};
    // Per target, for an object's zone constraints: the zone_bit:: mask of
    // the speaker (the centre speaker carries zone_bit::kCentre).
    std::array<std::uint8_t, kMaxSlots> target_zones_{};
    std::size_t targets_ = 0;
    iclforge::base::Layout coded_{};
    std::size_t bed_channels_ = 0;
    std::array<std::array<float, kMaxSlots>, kMaxCoded> bed_gains_{};
    std::array<std::array<float, kMaxSlots>, kMaxObjects> object_gains_{};
    std::size_t object_count_ = 0;
    // The slots the bed's gains and the objects' gains reach, and the ones bass management always
    // works on, bit n for slot n (reached_slots()): kept beside the gains they come from.
    std::uint32_t bed_reach_ = 0;
    // Whether each slot the bed reaches carries one coded channel at 1.0, and which
    // (direct_slots()).
    bool direct_ = false;
    std::array<std::uint8_t, kMaxSlots> direct_coded_{};
    std::uint32_t object_reach_ = 0;
    std::uint32_t always_reach_ = 0;
    // Bass management: which slots are small, the LFE slot their bass is
    // redirected to, and each small slot's own filter pair - small_slots_[i]
    // owns crossover_hp_[i]/crossover_lp_[i]. All three stay empty, and
    // has_small_ false, when the layout has no small speaker: three vector
    // headers rather than sixteen slots' worth of filter state nothing
    // uses - see the constructor's comment on why that distinction matters
    // on this target.
    bool has_small_ = false;
    int lfe_slot_ = -1;
    std::vector<std::size_t> small_slots_;
    std::vector<FloatBiquad> crossover_hp_;
    std::vector<FloatBiquad> crossover_lp_;
    // The bed's LFE, held back while objects are placed: by how much
    // (set_joc_domain; kQmf's lag, as DecoderConfig::joc_domain defaults),
    // which coded channels are LFEs (set_bed), and the line itself -
    // object_lag_ samples for each of them, written at lfe_delay_at_. The
    // line stays empty until set_objects() first has an object
    // (lfe_delay_taken_), and is a vector rather than an array for the stack
    // reason the header comment gives. add_lfe()'s modulo relies on the lag
    // never being zero.
    std::size_t object_lag_ =
        static_cast<std::size_t>(iclforge::objects::oba::joc::reconstruction_delay(
            iclforge::objects::oba::joc::Domain::kQmf));
    std::array<std::uint8_t, kMaxCoded> lfe_coded_{};
    std::size_t lfe_channels_ = 0;
    bool lfe_delay_taken_ = false;
    std::size_t lfe_delay_at_ = 0;
    std::vector<float> lfe_delay_;
    static_assert(iclforge::objects::oba::joc::reconstruction_delay(
                      iclforge::objects::oba::joc::Domain::kQmf) > 0 &&
                  iclforge::objects::oba::joc::reconstruction_delay(
                      iclforge::objects::oba::joc::Domain::kMdctBand) > 0);
};

}  // namespace iclforge::render
