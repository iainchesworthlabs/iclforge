#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "iclforge/adm/bridge.hpp"
#include "iclforge/adm/export.hpp"
#include "iclforge/objects/motion.hpp"
#include "iclforge/iab/ac3iab.hpp"

// Roadmap item IM1 phase 3 of 3 ("IAB (SMPTE ST 2098-2) reader"): maps the parsed
// IAB bed/object graph (iclforge::iab, phases 1-2) onto iclforge::ac3::oba::AtmosEncoder's input
// shape - one iclforge::objects::oba::ObjectPath plus one mono PCM buffer per bed speaker feed or
// dynamic object, the same destination shape build() (bridge.hpp) already produces for ADM. This is
// still the one place iclforge::iab and iclforge::ac3/iclforge::oba are allowed to meet - see
// bridge.hpp's own top comment on why that boundary exists - just a second source feeding it. Gated
// by the same ICLFORGE_BUILD_ADM flag as the rest of iclforge::adm (this module's own
// CMakeLists.txt has the full reasoning); ICLFORGE_BUILD_IAB (default ON) is a separate,
// always-satisfied prerequisite this module's own CMakeLists.txt now enforces with a FATAL_ERROR
// guard.
//
// What is structurally different from build()'s own ADM mapping, and why:
//
//   - IAB has no whole-file object graph the way ADM's audioProgramme->audioContent->audioObject
//     tree does - it is a flat SEQUENCE of self-contained IAFrames, each carrying its own
//     Bed/Object metadata scoped to that frame alone (§9.2/§9.4). build_iab() therefore takes the
//     WHOLE parsed frame sequence (std::span<const iclforge::iab::IABitstreamFrame>, exactly what
//     iclforge::iab::parse_iabitstream()/parse_mxf_iab() already return) rather than one
//     already-resolved document, and does its own two-pass walk: an identity pass unions every
//     unconditionally- Activated top-level Bed channel / Object across every frame, keyed by
//     §10.3.1's own MetaID
//     ("the ID that allows the system to track metadata information between audio
//     frames"/"Elements with the same ElementID and MetaID in contiguous IAFrames typically
//     represent continuous audio" - for a Bed channel, combined with its own ChannelID per
//     §10.3.5's note on ST 2098-1's Channel Identifier function) - fixing AtmosEncoder's channel
//     count and order once, the same role collect_leaf_objects() plays for build()'s own ADM walk.
//     A timeline pass then builds one iclforge::objects::oba::ObjectPath per identity spanning the
//     WHOLE sequence: a frame where that identity is absent, or only conditionally Activated (an
//     alternate-target-environment mix per §10.3.2/§10.5.1's own Activation/UseCase fields - the
//     same "pick the one primary set" choice build() already makes among several audioProgrammes),
//     contributes no new keyframe (silence-filled PCM, the timeline simply holds/interpolates
//     through the gap) rather than shrinking the channel count.
//   - Bed channels have no per-block position data at all (unlike ADM's audioBlockFormat
//     sequence) - a Bed's own ChannelID (Table 19) is a closed, physical-position vocabulary
//     resolved once via iclforge::objects::oba::bed_label_position(), the same "pinned, unmoving
//     placement" bed channels already get from ADM's speakerLabel; only BedChannel::gain (§10.3.8)
//     can legitimately vary frame to frame, so a bed channel's timeline is one keyframe per frame
//     it is present in. An LFE bed channel (ChannelID 0xD, or 0x86/0x87's BS.2051-2 LFE1/LFE2
//     aliases) is not an object, for the reason bridge.hpp's own top comment gives for ADM ("Objects
//     never reach the LFE by panning"): is_lfe marks it, its PCM is for AtmosEncoder::encode_frame's
//     `lfe` span, and its path is the same inert gain 0 / lfe_send 1.
//   - Table 19's cinema channel vocabulary is richer than iclforge::objects::oba::BedLabel's
//     consumer-layout one (three surround zones per side, Left/Right Center, a height layer of
//     Center/Surround/Side Surround/Rear Surround Height, Top Surround), but a bed channel reaches
//     the encode as a pinned position, not a label, so every code Table 19 defines has one:
//     the ones with a BedLabel use bed_label_position(), and "Side Surround" (0x5/0x9) sits where
//     "Surround" (0x6/0xA) does; the rest are placed from ST 2098-5 Annex B's description of where
//     their loudspeaker typically is (informative, so a reading: libs/adm/ERRATA.md). The reserved
//     codes (0x18-0x7F, and above 0x89) have no meaning and are refused,
//     BridgeError::kUnsupportedIabChannel, the same "refuse clearly" precedent bridge.hpp's own top
//     comment states for ADM's unsupported pack types.
//   - ObjectSpread (§10.5.15-17) becomes the keyframe's ObjectSize (iab_spread_to_size()), and the
//     object's zone control (the nine zones of §10.5.11-14, or the 19 of an ObjectZoneDefinition19
//     child, which replaces them, §10.6) becomes its ZoneConstraint and b_enable_elevation
//     (iab_zones_to_constraint(), iab_zones19_to_constraint()). Both are transmitted in OAMD and
//     stop there, exactly as the ADM bridge's width, height and depth do: AtmosEncoder folds each
//     object into its 5.1 bed as a point, because spreading it there would have the receiving
//     renderer spread it a second time. A zone control maps exactly when its include/exclude
//     pattern is one of TS 103 420 Table 20's six presets. OAMD has nothing finer, so any other
//     pattern takes the preset that covers every zone it includes and admits the object to the
//     nearest extra zones, and the channel's `unmapped` says so. A zone19 update in a sub block
//     with no pan information has no keyframe to ride on and takes effect at the next sub block
//     that has one.
//   - PCM is concatenated across many independently-parsed frames, so IabBridgeResult::pcm is
//     OWNED (std::vector<std::vector<float>>), not borrowed the way BridgeResult::pcm is from a
//     single caller-owned AdmDocument - there is no equivalent single upstream object here to
//     borrow spans from once this function returns. This is the one reason IabBridgeResult is a
//     new struct rather than a reuse of BridgeResult, even though every other field lines up.
namespace iclforge::inline v1::adm {

// The result of bridging a whole parsed IAB frame sequence - everything needed to construct and
// drive an iclforge::ac3::oba::AtmosEncoder, one entry per channel, all vectors indexed
// identically. See this header's own top comment for exactly how each field differs from
// BridgeResult's own ADM shape.
struct IabBridgeResult {
    std::vector<std::string> channel_ids;      // "bed:<MetaID>:<ChannelID>" / "object:<MetaID>",
                                                // for diagnostics - IAB has no free-text channel
                                                // name the way ADM's audioChannelFormat::id is
    std::vector<bool> is_bed;
    std::vector<bool> is_lfe;                  // an LFE bed channel: not an AtmosEncoder object -
                                                // see this header's own top comment
    std::vector<iclforge::objects::oba::ObjectPath>
        paths;  // pass directly to iclforge::objects::oba::evaluate_placements
    std::vector<std::vector<float>> pcm;       // owned - see this header's own top comment
    std::uint32_t sample_rate = 0;             // the first frame's own IaFrame::sample_rate,
                                                // unconverted - same convention build()'s own
                                                // BridgeResult::sample_rate documents
    std::vector<std::vector<std::string>>
        unmapped;  // per channel: IAB metadata the Atmos encode carries only approximately or not
                   // at all - a zone control no Table 20 preset says exactly (and the preset it was
                   // carried as), a zone gain strictly between 0 and 1, decorrelation, a snap
                   // tolerance. Empty for a channel whose metadata is carried as written

    [[nodiscard]] std::size_t channel_count() const { return paths.size(); }
    // As BridgeResult's: the LFE channels, and the rest, which are the ones AtmosEncoder takes
    // as objects and which the cap counts.
    [[nodiscard]] std::size_t lfe_count() const {
        return static_cast<std::size_t>(std::ranges::count(is_lfe, true));
    }
    [[nodiscard]] std::size_t object_slot_count() const { return channel_count() - lfe_count(); }
};

// Bridges a whole parsed IAB frame sequence - iclforge::iab::parse_iabitstream() or
// iclforge::iab::parse_mxf_iab()'s own return value, unmodified - onto AtmosEncoder's input shape.
// `max_objects` caps the channels that become objects (every one but the LFE bed channels), as it
// does for build().
[[nodiscard]] ICLFORGE_ADM_EXPORT std::expected<IabBridgeResult, BridgeError> build_iab(
    std::span<const iclforge::iab::IABitstreamFrame> frames,
    std::size_t max_objects = kAtmosObjectSlots);

}  // namespace iclforge::adm
