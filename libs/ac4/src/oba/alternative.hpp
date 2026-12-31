#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "decoder/syntax/oamd.hpp"
#include "decoder/syntax/presentation.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/decoder/config.hpp"

// An alternative presentation's targets and what they choose (ETSI TS 103 190-2 V1.3.1 clauses
// 6.3.3.1.6 to 6.3.3.1.15 and 6.3.9.4): which substreams play on the device in use, and which
// alternative gains and positions replace those of their objects' own metadata. libs/ac4/ERRATA.md,
// "Alternative object properties", has the readings.

namespace iclforge::inline v1::ac4::detail {

// The device category an output plays on where the system names none: Table 17's column for the
// layout `downmix` asks for, and for one that asks for the channels as coded, for the channel mode
// `channel_mode` (Table 56) of the presentation's channels, or 3D where it has objects alone
// (unset). Nothing for a mono, 3.0 or 22.2 output, which the table does not list.
[[nodiscard]] std::optional<TargetDevice> device_of_layout(
    DownmixTarget downmix, std::optional<int> channel_mode) noexcept;

// The target that applies: of those a decoder of `level` takes, the first that names `device`, or
// the first of its fallbacks in Table 17 that a target names. Null where none does.
[[nodiscard]] const PresentationTarget* target_for(std::span<const PresentationTarget> targets,
                                                   std::optional<TargetDevice> device,
                                                   int level) noexcept;

// What the target says of one substream of the presentation.
struct TargetUse {
    bool active = true;          // b_active
    std::uint64_t data_set = 0;  // alt_data_set_index: 0 for none, else the set's index plus 1
};
// Of the substream `position` of `target`; active with no set without a target.
[[nodiscard]] TargetUse use_of(const PresentationTarget* target, std::size_t position) noexcept;

// The alternative sets of one substream, each as the last frame that sent its values left it
// (b_keep, 6.3.9.4.5).
class AlternativeSets {
   public:
    // Takes a frame's sets.
    void update(std::span<const AltDataSet> sent);
    // `own`, the properties a block sets for the substream's object `object`, with the gain and the
    // position of `data_set` in place of its own where the set has them. `dynamic` as in
    // apply_block(). An inactive object stays as it is.
    [[nodiscard]] ObjectProperties apply(std::uint64_t data_set, std::size_t object, bool dynamic,
                                         const ObjectProperties& own) const;

   private:
    std::vector<std::optional<AltDataSet>> sets_;
};

// The properties of an object in a substream that is not active: silent.
[[nodiscard]] ObjectProperties silent_object();

}  // namespace iclforge::ac4::detail
