#include "iclforge/ac4/decoder/decoder.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/base/detail/profiling.hpp"
#include "iclforge/base/bitreader.hpp"
#include "pcm/downmix.hpp"
#include "pcm/drc.hpp"
#include "pcm/renderer.hpp"
#include "oba/isf.hpp"
#include "oba/alternative.hpp"
#include "oba/objects.hpp"
#include "pcm/routing.hpp"
#include "pcm/substream_pcm.hpp"
#include "presentations.hpp"
#include "syntax/context.hpp"
#include "syntax/metadata.hpp"
#include "syntax/oamd.hpp"
#include "syntax/presentation.hpp"
#include "syntax/substream.hpp"

namespace iclforge::inline v1::ac4 {

std::string_view describe(DecodeError error) {
    switch (error) {
        case DecodeError::kTruncated:
            return "a syntax element runs past the end of its substream";
        case DecodeError::kInvalidToc:
            return "the table of contents could not be read";
        case DecodeError::kInvalidStream:
            return "the substream holds a value its syntax cannot follow";
        case DecodeError::kUnsupported:
            return "the substream uses syntax this decoder does not read yet";
        case DecodeError::kMissingIFrame:
            return "the frame needs configuration that no I-frame has sent";
    }
    return "unknown error";
}

std::string_view describe(Speaker speaker) {
    switch (speaker) {
        case Speaker::kLeft:
            return "L";
        case Speaker::kRight:
            return "R";
        case Speaker::kCentre:
            return "C";
        case Speaker::kLfe:
            return "LFE";
        case Speaker::kLeftSurround:
            return "Ls";
        case Speaker::kRightSurround:
            return "Rs";
        case Speaker::kLeftBack:
            return "Lb";
        case Speaker::kRightBack:
            return "Rb";
        case Speaker::kLeftWide:
            return "Lw";
        case Speaker::kRightWide:
            return "Rw";
        case Speaker::kTopFrontLeft:
            return "Tfl";
        case Speaker::kTopFrontRight:
            return "Tfr";
        case Speaker::kTopBackLeft:
            return "Tbl";
        case Speaker::kTopBackRight:
            return "Tbr";
        case Speaker::kTopSideLeft:
            return "Tsl";
        case Speaker::kTopSideRight:
            return "Tsr";
        case Speaker::kLfe2:
            return "LFE2";
        case Speaker::kLeftScreen:
            return "Lscr";
        case Speaker::kRightScreen:
            return "Rscr";
        case Speaker::kTopFrontCentre:
            return "Tfc";
        case Speaker::kTopBackCentre:
            return "Tbc";
        case Speaker::kTopCentre:
            return "Tc";
        case Speaker::kBottomFrontLeft:
            return "Bfl";
        case Speaker::kBottomFrontRight:
            return "Bfr";
        case Speaker::kBottomFrontCentre:
            return "Bfc";
        case Speaker::kCentreBack:
            return "Cb";
    }
    return "?";
}

std::string_view describe(DecodingMode mode) {
    switch (mode) {
        case DecodingMode::kFull:
            return "full";
        case DecodingMode::kCore:
            return "core";
    }
    return "?";
}

std::string_view describe(DownmixTarget target) {
    switch (target) {
        case DownmixTarget::kAsCoded:
            return "as coded";
        case DownmixTarget::k5X:
            return "5.X";
        case DownmixTarget::kStereo:
            return "stereo";
        case DownmixTarget::kLoRo:
            return "Lo/Ro";
        case DownmixTarget::kLtRt:
            return "Lt/Rt";
        case DownmixTarget::kMono:
            return "mono";
        case DownmixTarget::k7X4:
            return "7.X.4";
        case DownmixTarget::k7X2:
            return "7.X.2";
        case DownmixTarget::k7X0:
            return "7.X.0";
        case DownmixTarget::k5X4:
            return "5.X.4";
        case DownmixTarget::k5X2:
            return "5.X.2";
    }
    return "?";
}

std::string_view describe(DrcMode mode) {
    switch (mode) {
        case DrcMode::kOff:
            return "off";
        case DrcMode::kDefault:
            return "default";
        case DrcMode::kHomeTheatre:
            return "home theatre";
        case DrcMode::kFlatPanelTv:
            return "flat panel TV";
        case DrcMode::kPortableSpeakers:
            return "portable speakers";
        case DrcMode::kPortableHeadphones:
            return "portable headphones";
    }
    return "?";
}

std::string_view describe(SubstreamRole role) {
    switch (role) {
        case SubstreamRole::kMain:
            return "main";
        case SubstreamRole::kMusicAndEffects:
            return "music and effects";
        case SubstreamRole::kDialogue:
            return "dialogue";
        case SubstreamRole::kDialogueEnhancement:
            return "dialogue enhancement";
        case SubstreamRole::kAssociated:
            return "associated";
    }
    return "?";
}

namespace {

using detail::AudioSubstream;
using detail::AudioSubstreamState;
using iclforge::BitReader;
using detail::ParseResult;
using detail::PresentationContext;
using detail::PresentationSubstream;
using detail::PresentationSubstreamState;
using detail::Role;
using detail::role_from_classifier;
using detail::role_v1;
using detail::SubstreamContext;

// Immersive stereo: presentation_version 2, which Part 2 V1.3.1 names without
// defining, over a channel-coded substream carrying a channel_mode code that
// Table 56 gives to a 7.X mode: 0b1111000 (7.0: 3/4/0), which every DEE
// immersive-stereo encode uses, or 0b1111001 (7.1: 3/4/0.1), which Dolby's
// AC-4 in MPEG-DASH specification ("Signaling immersive stereo content") gives
// to immersive stereo made from Dolby Atmos content, both with ch_mode 1. Every
// such stream parses to the exact end of every substream only when that
// substream is read as stereo wherever its channel mode is used: its channel
// element, its metadata() and the presentation's pres_ch_mode. The Python
// transcription found the same. The first code is an observation of one
// encoder, the second a statement of a supplementary specification, neither the
// text of Part 2; the errata register records both. A group that such a
// presentation does not name is read the same way where its substream is one
// another group gives as stereo.
constexpr int kImsAnyContentChannelMode = 0b1111000;
constexpr int kImsAtmosChannelMode = 0b1111001;

void apply_observed_stereo_rule(Toc& toc) {
    // Each group is patched once however many presentations name it, and
    // however many times one names it: a presentation may repeat a group
    // reference, and walking a group per reference costs a walk per reference.
    std::vector<bool> named(toc.substream_groups.size(), false);
    for (const PresentationInfoV1& p : toc.presentations_v1) {
        if (p.presentation_version != 2) {
            continue;
        }
        for (const int group_index : p.group_refs) {
            if (group_index >= 0 && static_cast<std::size_t>(group_index) < toc.substream_groups.size()) {
                named[static_cast<std::size_t>(group_index)] = true;
            }
        }
    }
    const auto immersive_stereo_code = [](const GroupSubstream& sub) {
        return sub.kind == GroupSubstream::Kind::kChan && sub.chan &&
               (sub.chan->channel_mode == kImsAnyContentChannelMode ||
                sub.chan->channel_mode == kImsAtmosChannelMode);
    };
    bool elsewhere = false;  // a group no such presentation names carries a code
    for (std::size_t group_index = 0; group_index < named.size(); ++group_index) {
        for (GroupSubstream& sub : toc.substream_groups[group_index].substreams) {
            if (!immersive_stereo_code(sub)) {
                continue;
            }
            if (named[group_index]) {
                sub.chan->ch_mode = detail::ch_mode::kStereo;
            } else {
                elsewhere = true;
            }
        }
    }
    if (!elsewhere) {
        return;
    }
    // Two groups may name one substream, which holds one channel element: where
    // one of them gives it as stereo, the other's code can only be immersive
    // stereo's, whatever the presentation_version over it.
    std::set<int> stereo;
    for (const SubstreamGroupInfo& group : toc.substream_groups) {
        for (const GroupSubstream& sub : group.substreams) {
            if (sub.kind == GroupSubstream::Kind::kChan && sub.chan && sub.chan->substream_index &&
                sub.chan->ch_mode == detail::ch_mode::kStereo) {
                stereo.insert(*sub.chan->substream_index);
            }
        }
    }
    for (SubstreamGroupInfo& group : toc.substream_groups) {
        for (GroupSubstream& sub : group.substreams) {
            if (immersive_stereo_code(sub) && sub.chan->substream_index &&
                stereo.contains(*sub.chan->substream_index)) {
                sub.chan->ch_mode = detail::ch_mode::kStereo;
            }
        }
    }
}

// Where an object audio substream's intermediate spatial format objects sit
// in their format's t vector (Part 2 clause 5.10.3.4): the first one's place
// and the format's object count, 0 without one.
struct IsfPlace {
    int first = 0;
    int count = 0;
};

// The refusal of a substream no element of the table of contents this
// decoder reads names.
constexpr std::string_view kUnnamedSubstream =
    "no element of the table of contents this decoder reads names the substream";

// What the decoder decided a substream is, and what its syntax needs.
struct Assignment {
    SubstreamReport::Kind kind = SubstreamReport::Kind::kOther;
    SubstreamContext audio{};
    std::optional<PresentationContext> presentation;
    std::optional<detail::SyntaxError> refusal;  // set to refuse without reading
    // Which slot of carried state this substream reads and writes. It is the
    // substream's own index except in a frame-rate-multiplied series, where
    // every instance shares the first one's - see assign_instances().
    int state_key = 0;
    // For a kAudio assignment: the raw ac4_hsf_ext_substream_info() index its
    // group/channel carried, if any - resolved against the map in parse()
    // once every substream's own claim has been made, since the two are read
    // from different elements (see assign_v1()/assign_v0()).
    std::optional<int> hsf_ext_index;
    // An object audio substream's objects (SubstreamContext::coding kAjoc or
    // kObjects), and a kOamd substream's context.
    std::optional<detail::ObjectAudioContext> objects;
    std::optional<detail::OamdSubstreamContext> oamd;
    // The index of the OAMD substream of the group an object audio substream
    // or an OAMD substream belongs to, whose carried state (the timing) the
    // group's substreams share; unset for a group without one.
    std::optional<int> oamd_key;
    // An object audio substream's objects as decode() puts them out, in full
    // and in core decoding, the LFE first (SubstreamPcm's object order); and
    // where its objects start in its group's list, oamd_dyndata_multi()'s.
    std::vector<ObjectEntry> essences_full;
    std::vector<ObjectEntry> essences_core;
    int group_offset = 0;
    IsfPlace isf_full;
    IsfPlace isf_core;
    // An A-JOC substream's oamd_common_data() from the table of contents.
    std::optional<OamdCommonData> object_common;
};

[[nodiscard]] detail::ObjType obj_type_of(ObjectKind kind) noexcept {
    switch (kind) {
        case ObjectKind::kBed:
            return detail::ObjType::kBed;
        case ObjectKind::kIsf:
            return detail::ObjType::kIsf;
        default:
            return detail::ObjType::kDyn;
    }
}

// The objects of an A-JOC substream's OAMD portion (Part 2 clause 6.2.3.4): the
// LFE first where b_lfe is set (is_lfe[0] = 1), then the bed or intermediate
// spatial format objects bed_dyn_obj_assignment() lists, then dynamic objects
// up to the portion's fullband count (libs/ac4/ERRATA.md, "The objects of an
// A-JOC substream"). False where the assignment lists more than the count,
// which 6.3.2.8.1 leaves undefined.
[[nodiscard]] bool ajoc_portion(const std::vector<ObjectEntry>& assigned, int n_fullband,
                                bool b_lfe, detail::OamdObjectList& out) {
    out = detail::OamdObjectList{};
    if (static_cast<int>(assigned.size()) > n_fullband) {
        return false;
    }
    if (b_lfe) {
        out.push({.type = detail::ObjType::kDyn, .lfe = true, .ajoc_coded = true});
    }
    for (const ObjectEntry& entry : assigned) {
        out.push({.type = obj_type_of(entry.kind), .lfe = false, .ajoc_coded = true});
    }
    for (int i = static_cast<int>(assigned.size());
         i < n_fullband && out.count <= detail::kMaxOamdObjects; ++i) {
        out.push({.type = detail::ObjType::kDyn, .lfe = false, .ajoc_coded = true});
    }
    return true;
}

// A bed's or intermediate spatial format's objects, as the direct-coded
// substream that starts them lists them, and how many of them the group's
// substreams have taken so far (libs/ac4/ERRATA.md, "The objects of a
// direct-coded substream").
struct StaticRun {
    std::vector<ObjectEntry> objects;
    bool isf = false;
    std::size_t next = 0;  // the next fullband object to take
    int lfes_given = 0;    // the LFEs given to the run's substreams so far
};

// What a direct-coded substream codes: its objects in the order its audio
// carries them (an LFE, then its element's channels), and the element's
// fullband count and LFE. A refusal where the table of contents gives no such
// share.
struct ObjectShare {
    detail::OamdObjectList objects{};
    std::vector<ObjectEntry> entries;  // the same objects, as the table of contents lists them
    int n_objects = 0;
    bool b_lfe = false;
    IsfPlace isf;
    std::optional<detail::SyntaxError> refusal;
};

[[nodiscard]] ObjectShare object_share(const ObjSubstreamInfo& info,
                                       std::optional<StaticRun>& run) {
    ObjectShare share;
    if (!info.num_objects) {
        share.refusal =
            detail::SyntaxError{DecodeError::kInvalidStream, "a reserved n_objects_code"};
        return share;
    }
    share.n_objects = *info.num_objects;
    const auto add = [&share](const ObjectEntry& entry) {
        share.objects.push(
            {.type = obj_type_of(entry.kind), .lfe = entry.lfe, .ajoc_coded = false});
        share.entries.push_back(entry);
    };
    if (info.b_dynamic_objects) {
        share.b_lfe = info.b_lfe;
        for (const ObjectEntry& entry : info.objects) {
            add(entry);
        }
        return share;
    }
    if (info.static_kind == ObjSubstreamInfo::Static::kReserved) {
        if (share.n_objects != 0) {
            share.refusal = detail::SyntaxError{DecodeError::kUnsupported,
                                                "objects a substream of reserved data describes"};
        }
        return share;
    }
    const bool isf = info.static_kind == ObjSubstreamInfo::Static::kIsf;
    if (info.static_start) {
        run = StaticRun{.objects = info.objects, .isf = isf, .next = 0, .lfes_given = 0};
    } else if (!run || run->isf != isf) {
        share.refusal =
            detail::SyntaxError{DecodeError::kInvalidStream,
                                "a substream that extends a bed or intermediate spatial format "
                                "no substream before it started"};
        return share;
    }
    // The run's LFEs go one to each of its first substreams, LFE to the first
    // and LFE2 to the second (the NOTE after Part 2 clause 6.3.2.10.6); its
    // fullband objects go to its substreams in order, n_objects each.
    int lfe_seen = 0;
    for (const ObjectEntry& entry : run->objects) {
        if (!entry.lfe) {
            continue;
        }
        if (lfe_seen++ == run->lfes_given) {
            add(entry);
            share.b_lfe = true;
            ++run->lfes_given;
            break;
        }
    }
    if (isf) {
        // An intermediate spatial format has no LFE (bed_dyn_obj_assignment(),
        // ac4_substream_info_obj()), so its objects' places are the run's.
        share.isf = IsfPlace{.first = static_cast<int>(run->next),
                             .count = static_cast<int>(run->objects.size())};
    }
    int taken = 0;
    while (taken < share.n_objects && run->next < run->objects.size()) {
        const ObjectEntry& entry = run->objects[run->next++];
        if (!entry.lfe) {
            add(entry);
            ++taken;
        }
    }
    if (taken < share.n_objects) {
        share.refusal =
            detail::SyntaxError{DecodeError::kInvalidStream,
                                "a substream that codes more objects than its bed assigns"};
    }
    return share;
}

void refuse(std::map<int, Assignment>& out, int index, DecodeError error, std::string_view reason) {
    if (out.contains(index)) {
        return;
    }
    Assignment a;
    a.kind = SubstreamReport::Kind::kOther;
    a.refusal = detail::SyntaxError{error, reason};
    out.emplace(index, std::move(a));
}

// Claims `index` as an ac4_hsf_ext_substream(), the way refuse() claims one
// as kOther - a substream named twice (Part 1 Table 15) is read as the first
// element names it, so a collision (including a self-reference, where the
// owning channel's own claim on `index` already stands) leaves this call a
// no-op, exactly as it would if the second claim were a refusal instead.
void claim_hsf_ext(std::map<int, Assignment>& out, int index) {
    if (out.contains(index)) {
        return;
    }
    Assignment a;
    a.kind = SubstreamReport::Kind::kHsfExt;
    out.emplace(index, std::move(a));
}

// The context of the channel-coded substream instance `index` of `chan`.
// Refuses without reading what the syntax cannot follow: a reserved
// frame_rate_index or channel_mode.
void assign_audio(const Toc& toc, const ChannelSubstreamInfo& chan, int index, int state_key, int frame_rate_factor,
                  bool b_iframe, int presentation_version, int sus_ver, bool b_associated, bool b_dialog,
                  bool b_alternative, std::map<int, Assignment>& out) {
    if (out.contains(index)) {
        return;
    }
    const int base = detail::frame_len_base(toc.frame_rate_index, toc.sample_rate_hz);
    if (base == 0) {
        refuse(out, index, DecodeError::kInvalidStream, "a reserved frame_rate_index");
        return;
    }
    // Part 1 Tables 83 and 87: an instance of a frame-rate-multiplied series
    // covers its share of the base frame, and every (frame_rate_index, factor)
    // pair Table 87 permits lands on another index's listed length - 2048 at 25
    // fps doubled is 1024, the 50 fps entry. The length sets transform lengths
    // and the widths derived from them, so an instance read at the base length
    // is misread, not merely mis-scaled.
    if (frame_rate_factor <= 0 || base % frame_rate_factor != 0) {
        refuse(out, index, DecodeError::kInvalidStream,
               "a frame rate factor the frame length does not divide by");
        return;
    }
    if (!chan.ch_mode) {
        refuse(out, index, DecodeError::kInvalidStream, "a reserved channel_mode");
        return;
    }
    Assignment a;
    a.kind = SubstreamReport::Kind::kAudio;
    a.state_key = state_key;
    SubstreamContext& ctx = a.audio;
    ctx.bitstream_version = toc.bitstream_version;
    ctx.presentation_version = presentation_version;
    ctx.fs_index = toc.sample_rate_hz == 44100 ? 0 : 1;
    ctx.frame_rate_index = toc.frame_rate_index;
    ctx.frame_len_base = base / frame_rate_factor;
    ctx.b_iframe = b_iframe;
    ctx.sus_ver = sus_ver;
    ctx.ch_mode = *chan.ch_mode;
    ctx.sf_multiplier = chan.sf_multiplier;
    ctx.add_ch_base = chan.add_ch_base.value_or(false);
    if (chan.original_content) {
        ctx.b_4_back_channels_present = chan.original_content->b_4_back_channels_present;
        ctx.b_centre_present = chan.original_content->b_centre_present;
        ctx.top_channels_present = chan.original_content->top_channels_present;
    }
    ctx.b_associated = b_associated;
    ctx.b_dialog = b_dialog;
    ctx.b_alternative = b_alternative;
    out.emplace(index, std::move(a));
}

// The context of an object audio substream - A-JOC coded or direct coded - of
// `coding`, at `index`, instance of a series starting at `first` of
// `b_iframe.size()` instances (Part 1 4.3.3.7.9, as assign_instances() reads
// it for channel-coded substreams). `fill` completes the context's object
// fields. Its channel_mode is negative (Part 2 6.2.2.2's NOTE 2).
// An object audio substream's objects as decode() puts them out, full and
// core, and where they start in the group's list.
struct Essences {
    std::vector<ObjectEntry> full;
    std::vector<ObjectEntry> core;
    int group_offset = 0;
    IsfPlace isf_full;
    IsfPlace isf_core;
    std::optional<OamdCommonData> object_common;
};

template <typename Fill>
void assign_object_instances(const Toc& toc, std::optional<int> first_index,
                             const std::vector<bool>& b_iframe, std::optional<int> sf_multiplier,
                             int presentation_version, bool b_associated, bool b_dialog,
                             bool b_alternative, const detail::ObjectAudioContext& objects,
                             std::optional<int> oamd_key, const Essences& essences, Fill fill,
                             std::map<int, Assignment>& out) {
    if (!first_index) {
        return;
    }
    const std::size_t instances = b_iframe.empty() ? 1 : b_iframe.size();
    const std::int64_t first = *first_index;
    for (std::size_t i = 0; i < instances; ++i) {
        const std::int64_t wide = first + static_cast<std::int64_t>(i);
        if (wide > std::numeric_limits<int>::max()) {
            break;
        }
        const int index = static_cast<int>(wide);
        if (out.contains(index)) {
            continue;
        }
        const int base = detail::frame_len_base(toc.frame_rate_index, toc.sample_rate_hz);
        if (base == 0) {
            refuse(out, index, DecodeError::kInvalidStream, "a reserved frame_rate_index");
            continue;
        }
        const auto factor = static_cast<int>(instances);
        if (base % factor != 0) {
            refuse(out, index, DecodeError::kInvalidStream,
                   "a frame rate factor the frame length does not divide by");
            continue;
        }
        Assignment a;
        a.kind = SubstreamReport::Kind::kAudio;
        a.state_key = static_cast<int>(first);
        SubstreamContext& ctx = a.audio;
        ctx.bitstream_version = toc.bitstream_version;
        ctx.presentation_version = presentation_version;
        ctx.fs_index = toc.sample_rate_hz == 44100 ? 0 : 1;
        ctx.frame_rate_index = toc.frame_rate_index;
        ctx.frame_len_base = base / factor;
        ctx.b_iframe = !b_iframe.empty() && b_iframe[i];
        ctx.sus_ver = 1;
        ctx.ch_mode = -1;
        ctx.sf_multiplier = sf_multiplier;
        ctx.b_associated = b_associated;
        ctx.b_dialog = b_dialog;
        ctx.b_alternative = b_alternative;
        fill(ctx);
        a.objects = objects;
        a.oamd_key = oamd_key;
        a.essences_full = essences.full;
        a.essences_core = essences.core;
        a.group_offset = essences.group_offset;
        a.isf_full = essences.isf_full;
        a.isf_core = essences.isf_core;
        a.object_common = essences.object_common;
        out.emplace(index, std::move(a));
    }
}

// Part 1 4.3.3.7.9: with a frame_rate_factor above 1, substream_index names
// the first of that many consecutive substreams, one per instance, each with
// its own b_iframe or b_audio_ndot.
//
// The series is one audio signal cut into consecutive codec frames - 4.3.3.5.3
// says each of those substreams is decoded consecutively, and 4.3.3.2.7 makes
// b_iframe_global true when the FIRST b_iframe of a series is - so what an
// I-frame of the series configures serves the instances after it, and each
// instance predicts from the one before. They therefore share one slot of
// carried state, the first instance's. A slot per instance leaves instance 1
// with no configuration any I-frame ever sent, so every frame of a legal
// stream whose I-frames set only the first flag fails as missing its I-frame.
void assign_instances(const Toc& toc, const ChannelSubstreamInfo& chan, int presentation_version, int sus_ver,
                      bool b_associated, bool b_dialog, bool b_alternative, std::map<int, Assignment>& out) {
    if (!chan.substream_index) {
        return;
    }
    const std::size_t instances = chan.b_iframe.empty() ? 1 : chan.b_iframe.size();
    // substream_index carries a variable_bits() escape, so it reaches INT_MAX;
    // the sum is taken in 64 bits because instance INT_MAX + 1 would overflow.
    // An index past INT_MAX is past every substream the index table can hold,
    // so it and the instances after it name nothing.
    const std::int64_t first = *chan.substream_index;
    for (std::size_t i = 0; i < instances; ++i) {
        const std::int64_t index = first + static_cast<std::int64_t>(i);
        if (index > std::numeric_limits<int>::max()) {
            break;
        }
        const bool b_iframe = !chan.b_iframe.empty() && chan.b_iframe[i];
        assign_audio(toc, chan, static_cast<int>(index), static_cast<int>(first),
                     static_cast<int>(instances), b_iframe, presentation_version, sus_ver, b_associated, b_dialog,
                     b_alternative, out);
    }
}

// Which syntax each substream is read with (Part 1 Table 15, Part 2 Table 50).
// A substream named by several elements is read once, as the first names it:
// every presentation's EMDF payload and presentation substreams before any
// substream group's, the order the Python transcription takes too.
void assign_v1(const Toc& toc, std::map<int, Assignment>& out) {
    for (const PresentationInfoV1& p : toc.presentations_v1) {
        for (const int index : p.emdf_payloads_substream_indices) {
            if (!out.contains(index)) {
                Assignment a;
                a.kind = SubstreamReport::Kind::kEmdfPayloads;
                out.emplace(index, std::move(a));
            }
        }
        if (p.presentation_substream_index && !out.contains(*p.presentation_substream_index) &&
            detail::frame_len_base(toc.frame_rate_index, toc.sample_rate_hz) == 0) {
            // No frame length, so nothing in the substream that derives from
            // one can be read - the same refusal assign_audio() makes, rather
            // than reading on until channel-dependent DRC gains need it.
            refuse(out, *p.presentation_substream_index, DecodeError::kInvalidStream,
                   "a reserved frame_rate_index");
        }
        if (p.presentation_substream_index && !out.contains(*p.presentation_substream_index)) {
            Assignment a;
            a.kind = SubstreamReport::Kind::kPresentation;
            a.presentation = detail::presentation_context_v1(toc, p);
            out.emplace(*p.presentation_substream_index, std::move(a));
        }
    }
    std::vector<bool> seen(toc.substream_groups.size(), false);
    for (const PresentationInfoV1& p : toc.presentations_v1) {
        for (std::size_t position = 0; position < p.group_refs.size(); ++position) {
            const int group_index = p.group_refs[position];
            if (group_index < 0 || static_cast<std::size_t>(group_index) >= toc.substream_groups.size() ||
                seen[static_cast<std::size_t>(group_index)]) {
                continue;
            }
            seen[static_cast<std::size_t>(group_index)] = true;
            const SubstreamGroupInfo& group = toc.substream_groups[static_cast<std::size_t>(group_index)];
            if (!group.b_substreams_present) {
                continue;
            }
            const Role role = role_v1(p, position, group);
            // The group's OAMD substream is named before its substreams
            // (6.2.1.6), so its claim comes first; the objects its
            // oamd_dyndata_multi() lists are the group's substreams' in order,
            // filled in below.
            std::optional<int> oamd_key;
            bool oamd_claimed = false;
            if (group.oamd && group.oamd->substream_index) {
                const int index = *group.oamd->substream_index;
                oamd_key = index;
                if (!out.contains(index)) {
                    Assignment a;
                    a.kind = SubstreamReport::Kind::kOamd;
                    a.oamd = detail::OamdSubstreamContext{};
                    a.oamd->b_oamd_ndot = group.oamd->b_oamd_ndot;
                    a.oamd->b_alternative = p.b_alternative;
                    a.oamd_key = index;
                    out.emplace(index, std::move(a));
                    oamd_claimed = true;
                }
            }
            const int classifier = group.content_type ? group.content_type->content_classifier : 0;
            const bool b_associated = role == Role::kAssociated || role_from_classifier(classifier) == Role::kAssociated;
            const bool b_dialog = role == Role::kDialogue || classifier == 0b100;
            detail::OamdObjectList group_objects;
            std::optional<StaticRun> run;
            const auto refuse_series = [&out](std::optional<int> first, std::size_t instances,
                                              DecodeError error, std::string_view reason) {
                if (!first) {
                    return;
                }
                for (std::size_t i = 0; i < std::max<std::size_t>(instances, 1); ++i) {
                    const std::int64_t index = std::int64_t{*first} + static_cast<std::int64_t>(i);
                    if (index > std::numeric_limits<int>::max()) {
                        break;
                    }
                    refuse(out, static_cast<int>(index), error, reason);
                }
            };
            for (const GroupSubstream& sub : group.substreams) {
                // The substream's own claim on its own index goes first,
                // matching Python's substream_roles() (audio() before the
                // hsf_ext put()) - a fuzzed stream can send an
                // hsf_ext_substream_index equal to the substream's own
                // index, and out.contains()'s first-claim-wins means the
                // two transcriptions would otherwise disagree on which
                // claim that self-reference resolves to.
                if (sub.kind == GroupSubstream::Kind::kAjoc && sub.ajoc) {
                    const AjocSubstreamInfo& info = *sub.ajoc;
                    detail::ObjectAudioContext objects;
                    const bool dmx_ok =
                        info.b_static_dmx ||
                        ajoc_portion(info.static_objects, info.n_fullband_dmx_signals, info.b_lfe,
                                     objects.dmx);
                    const bool umx_ok = ajoc_portion(
                        info.upmix_objects, info.n_fullband_upmix_signals, info.b_lfe, objects.umx);
                    // Its objects: in full decoding the upmix's, in core
                    // decoding the downmix's, or a static downmix's bed (L, R,
                    // C, Ls and Rs, Table A.27's 0 to 4); the LFE first.
                    Essences essences;
                    essences.group_offset = group_objects.count;
                    const auto portion = [&info](const std::vector<ObjectEntry>& assigned,
                                                 int count, std::vector<ObjectEntry>& out_list) {
                        if (info.b_lfe) {
                            out_list.push_back({.kind = ObjectKind::kBed,
                                                .lfe = true,
                                                .ajoc_coded = true,
                                                .speaker = 11});
                        }
                        for (const ObjectEntry& entry : assigned) {
                            out_list.push_back(entry);
                        }
                        // No further than one past the most the decoder describes,
                        // as ajoc_portion() counts them: a portion of more is
                        // refused below and its list never read. `count` is the
                        // upmix's n_fullband_upmix_signals, which escapes through
                        // variable_bits(3) with nothing to bound it; a 391-byte
                        // frame sent 1.2 billion, and this loop grew the list to
                        // a 3 GiB allocation.
                        for (int i = static_cast<int>(assigned.size());
                             i < count &&
                             static_cast<int>(out_list.size()) <= detail::kMaxOamdObjects;
                             ++i) {
                            out_list.push_back({.kind = ObjectKind::kDyn,
                                                .lfe = false,
                                                .ajoc_coded = true,
                                                .speaker = {}});
                        }
                    };
                    portion(info.upmix_objects, info.n_fullband_upmix_signals, essences.full);
                    // An intermediate spatial format's objects lead
                    // bed_dyn_obj_assignment()'s list, the whole format.
                    const auto isf_objects = [](const std::vector<ObjectEntry>& assigned) {
                        return static_cast<int>(
                            std::ranges::count(assigned, ObjectKind::kIsf, &ObjectEntry::kind));
                    };
                    essences.isf_full.count = isf_objects(info.upmix_objects);
                    essences.object_common = info.oamd_common_data;
                    if (info.b_static_dmx) {
                        if (info.b_lfe) {
                            essences.core.push_back({.kind = ObjectKind::kBed,
                                                     .lfe = true,
                                                     .ajoc_coded = true,
                                                     .speaker = 11});
                        }
                        for (int s = 0; s < 5; ++s) {
                            essences.core.push_back({.kind = ObjectKind::kBed,
                                                     .lfe = false,
                                                     .ajoc_coded = true,
                                                     .speaker = s});
                        }
                    } else {
                        portion(info.static_objects, info.n_fullband_dmx_signals, essences.core);
                        essences.isf_core.count = isf_objects(info.static_objects);
                    }
                    // Every object counts, past the list's capacity too, so a
                    // group of more than it holds is refused where it is read.
                    for (int i = 0; i < objects.umx.count; ++i) {
                        group_objects.push(i < detail::kMaxOamdObjects ? objects.umx[i]
                                                                       : detail::OamdObjectType{});
                    }
                    if (!dmx_ok || !umx_ok) {
                        refuse_series(
                            info.substream_index, info.b_iframe.size(), DecodeError::kInvalidStream,
                            "bed_dyn_obj_assignment() assigns more objects than the signals");
                    } else if (objects.dmx.count > detail::kMaxOamdObjects ||
                               objects.umx.count > detail::kMaxOamdObjects) {
                        refuse_series(info.substream_index, info.b_iframe.size(),
                                      DecodeError::kUnsupported,
                                      "more A-JOC objects than the decoder describes");
                    } else {
                        assign_object_instances(
                            toc, info.substream_index, info.b_iframe, info.sf_multiplier,
                            p.presentation_version, b_associated, b_dialog, p.b_alternative,
                            objects, oamd_key, essences,
                            [&info](SubstreamContext& ctx) {
                                ctx.coding = detail::AudioCoding::kAjoc;
                                ctx.b_lfe = info.b_lfe;
                                ctx.b_static_dmx = info.b_static_dmx;
                                ctx.n_fullband_dmx = info.n_fullband_dmx_signals;
                                ctx.n_fullband_umx = info.n_fullband_upmix_signals;
                            },
                            out);
                    }
                } else if (sub.kind == GroupSubstream::Kind::kObj && sub.obj) {
                    const ObjSubstreamInfo& info = *sub.obj;
                    const ObjectShare share = object_share(info, run);
                    Essences essences;
                    essences.group_offset = group_objects.count;
                    essences.full = share.entries;
                    essences.core = share.entries;
                    essences.isf_full = share.isf;
                    essences.isf_core = share.isf;
                    for (int i = 0; i < share.objects.count; ++i) {
                        group_objects.push(i < detail::kMaxOamdObjects ? share.objects[i]
                                                                       : detail::OamdObjectType{});
                    }
                    if (share.refusal) {
                        refuse_series(info.substream_index, info.b_iframe.size(),
                                      share.refusal->error, share.refusal->reason);
                    } else {
                        detail::ObjectAudioContext objects;
                        objects.objects = share.objects;
                        assign_object_instances(
                            toc, info.substream_index, info.b_iframe, info.sf_multiplier,
                            p.presentation_version, b_associated, b_dialog, p.b_alternative,
                            objects, oamd_key, essences,
                            [&share](SubstreamContext& ctx) {
                                ctx.coding = detail::AudioCoding::kObjects;
                                ctx.b_lfe = share.b_lfe;
                                ctx.n_objects = share.n_objects;
                            },
                            out);
                    }
                } else if (sub.kind == GroupSubstream::Kind::kChan && sub.chan) {
                    // sus_ver is 1 for bitstream_version 2 (Part 2 6.2.1.6).
                    assign_instances(toc, *sub.chan, p.presentation_version, 1, b_associated, b_dialog,
                                     p.b_alternative, out);
                    if (sub.hsf_ext_substream_index && sub.chan->substream_index) {
                        if (auto it = out.find(*sub.chan->substream_index);
                            it != out.end() && it->second.kind == SubstreamReport::Kind::kAudio) {
                            it->second.hsf_ext_index = *sub.hsf_ext_substream_index;
                        }
                    }
                }
                if (sub.hsf_ext_substream_index) {
                    claim_hsf_ext(out, *sub.hsf_ext_substream_index);
                }
            }
            if (oamd_claimed) {
                // 6.3.9.5: oamd_dyndata_multi() lists "all object essences
                // present over all audio substreams of the according substream
                // group in the order of bitstream presence" (libs/ac4/
                // ERRATA.md, "The objects oamd_dyndata_multi() lists").
                out.at(*oamd_key).oamd->objects = group_objects;
            }
        }
    }
}

void assign_v0(const Toc& toc, std::map<int, Assignment>& out) {
    for (const PresentationInfoV0& p : toc.presentations_v0) {
        for (const int index : p.emdf_payloads_substream_indices) {
            if (!out.contains(index)) {
                Assignment a;
                a.kind = SubstreamReport::Kind::kEmdfPayloads;
                out.emplace(index, std::move(a));
            }
        }
        for (const auto& [role, chan] : p.substreams) {
            // Own claim before hsf_ext, matching assign_v1() - see its own
            // comment.
            const int classifier = chan.content_type ? chan.content_type->content_classifier : 0;
            const bool b_associated = role == "Associate" || role_from_classifier(classifier) == Role::kAssociated;
            const bool b_dialog = role == "Dialog" || classifier == 0b100;
            assign_instances(toc, chan, p.presentation_version, 0, b_associated, b_dialog, false, out);
            if (chan.hsf_ext_substream_index) {
                if (chan.substream_index) {
                    if (auto it = out.find(*chan.substream_index);
                        it != out.end() && it->second.kind == SubstreamReport::Kind::kAudio) {
                        it->second.hsf_ext_index = *chan.hsf_ext_substream_index;
                    }
                }
                claim_hsf_ext(out, *chan.hsf_ext_substream_index);
            }
        }
    }
}
// One audio substream of the presentation decode() decodes, as the walk
// parse() makes of the whole frame read it.
struct CapturedAudio {
    int index = -1;  // its substream_index
    int state_key = 0;
    SubstreamContext context{};
    AudioSubstream content{};
    bool read = false;  // read to its end, with no refusal
    // An object audio substream's objects and its group's OAMD substream
    // (Assignment's).
    std::vector<ObjectEntry> essences_full;
    std::vector<ObjectEntry> essences_core;
    int group_offset = 0;
    std::optional<int> oamd_key;
    IsfPlace isf_full;
    IsfPlace isf_core;
    std::optional<OamdCommonData> object_common;
};

// A group's OAMD substream as the frame carried it.
struct CapturedOamd {
    int key = -1;
    detail::OamdSubstream content{};
};

// What decode() keeps of the frame: the presentation select_presentation()
// gave, its audio substreams (one per member of its plan, in the plan's
// order) and its presentation substream.
struct Capture {
    const detail::PresentationPlan* plan = nullptr;
    std::vector<CapturedAudio> audio;
    PresentationSubstream presentation{};
    bool presentation_read = false;
    std::vector<CapturedOamd> oamd;

    [[nodiscard]] CapturedAudio* wants(int index) noexcept {
        for (CapturedAudio& a : audio) {
            if (a.index == index) {
                return &a;
            }
        }
        return nullptr;
    }
};

// A capture whose substream was refused back to the empty one it starts the frame with, made
// in place: a parsed substream is about 6 kB, too much for a temporary on the stack.
void forget_content(CapturedAudio* captured) {
    if (captured != nullptr) {
        std::destroy_at(&captured->content);
        std::construct_at(&captured->content);
    }
}

// The payloads of a parsed emdf_payloads_substream(), as the report carries them.
[[nodiscard]] std::vector<EmdfPayloadReport> emdf_payload_reports(
    const detail::EmdfPayloads& parsed) {
    std::vector<EmdfPayloadReport> reports;
    reports.reserve(parsed.payloads.size());
    for (const detail::EmdfPayload& payload : parsed.payloads) {
        reports.push_back({.id = payload.emdf_payload_id, .bytes = payload.bytes});
    }
    return reports;
}

// Mixing values a stream need not send in every frame, which a decoder keeps
// until new ones come or the stream is spliced (Part 1 clause 6.2.16.0),
// field by field: the associated audio's gains on the main audio and its pan,
// and a dialogue substream's maximum gain and pans.
struct AssociatedMixState {
    std::optional<int> scale_main;
    std::optional<int> scale_main_centre;
    std::optional<int> scale_main_front;
    std::optional<int> pan_associated;
};

struct DialogueMixState {
    std::optional<int> dialog_max_gain;  // unset: g_dialog_max is 0 dB
    std::optional<std::array<int, 2>> pan_dialog;
};

// Part 2 Table 70: -0.25 dB a step, 63 silence.
[[nodiscard]] double group_gain(int code) noexcept {
    return code >= 63 ? 0.0 : std::pow(10.0, -0.25 * static_cast<double>(code) / 20.0);
}

// Part 1 clauses 4.3.12.4.4 to 4.3.12.4.8: -0.3 dB a step, 255 silence; 0 dB
// where none has been sent.
[[nodiscard]] double scale_gain(const std::optional<int>& code) noexcept {
    if (!code) {
        return 1.0;
    }
    return *code >= 255 ? 0.0 : std::pow(10.0, -0.3 * static_cast<double>(*code) / 20.0);
}

// Part 1 clause 4.3.12.4.9: 1.5 degrees a step, clockwise from the front.
[[nodiscard]] double pan_degrees(int code) noexcept {
    return 1.5 * static_cast<double>(code);
}

// A listener's gain in dB; below -120 dB, silence.
[[nodiscard]] double listener_gain(double db) noexcept {
    return db < -120.0 ? 0.0 : std::pow(10.0, db / 20.0);
}

// Part 1 Table 92's premix codes: the associated audio was mixed into the
// main audio before encoding, so a listener's g_assoc has nothing to act on
// (clause 4.3.3.8.8).
[[nodiscard]] bool premixed(std::string_view tag) noexcept {
    const auto is = [tag](std::string_view code) {
        return tag.size() == code.size() && std::ranges::equal(tag, code, [](char a, char b) {
                   return std::tolower(static_cast<unsigned char>(a)) == static_cast<unsigned char>(b);
               });
    };
    return is("qax") || is("qtx") || is("qsx") || is("qex");
}

// The member whose dialnorm and DRC a version 0 presentation takes (Part 2
// clause 4.8.5.2 Table 16 and clause 4.8.6): the dialogue substream's in
// configurations 0 and 3, the main one's otherwise.
[[nodiscard]] std::size_t dialnorm_member(const detail::PresentationPlan& plan, std::size_t anchor) noexcept {
    if (plan.presentation_config == 0 || plan.presentation_config == 3) {
        for (std::size_t m = 0; m < plan.members.size(); ++m) {
            if (plan.members[m].role == Role::kDialogue) {
                return m;
            }
        }
    }
    return anchor;
}

// --- What the decoder reports of a stream ------------------------------------

// Part 1 clauses 4.3.12.3.8 to 4.3.12.3.31: an 11-bit loudness code is
// (value x 10 + 1/2) + 1 024, so the value is (code - 1 024) / 10.
[[nodiscard]] std::optional<double> loudness_value(const std::optional<int>& code) noexcept {
    if (!code) {
        return std::nullopt;
    }
    return static_cast<double>(*code - 1024) / 10.0;
}

// A mix gain as dB, -infinity for silence.
[[nodiscard]] double gain_db(double gain) noexcept {
    return gain > 0.0 ? 20.0 * std::log10(gain) : -std::numeric_limits<double>::infinity();
}

// A downmix loudness correction code as dB2: (15 - x) / 2 (Part 1 clause
// 4.3.12.2.11); 31, which clause reads as none, as nothing.
[[nodiscard]] std::optional<double> correction_db2(const std::optional<int>& code) noexcept {
    if (!code || *code == 31) {
        return std::nullopt;
    }
    return (15.0 - static_cast<double>(*code)) / 2.0;
}

// further_loudness_info()'s values into `out`, each where this one sends it.
void report_loudness(const detail::FurtherLoudnessInfo& sent, LoudnessInfo& out) {
    const auto keep = [](std::optional<double>& into, std::optional<double> value) {
        if (value) {
            into = value;
        }
    };
    if (sent.loud_prac_type) {
        out.practice = sent.loud_prac_type;
        out.correction_gating =
            sent.b_loudcorr_dialgate ? sent.dialgate_prac_type : std::optional<int>{};
        out.corrected_in_real_time = sent.b_loudcorr_type;
    }
    keep(out.integrated_lkfs, loudness_value(sent.loudrelgat));
    if (sent.loudspchgat) {
        out.speech_gated_lkfs = loudness_value(sent.loudspchgat);
        out.speech_gating = sent.loudspchgat_dialgate_prac_type;
    }
    keep(out.short_term_lufs, loudness_value(sent.loudstrm3s));
    keep(out.max_short_term_lufs, loudness_value(sent.max_loudstrm3s));
    keep(out.true_peak_dbtp, loudness_value(sent.truepk));
    keep(out.max_true_peak_dbtp, loudness_value(sent.max_truepk));
    if (sent.lra) {
        out.loudness_range_lu = static_cast<double>(*sent.lra) / 10.0;
        out.loudness_range_practice = sent.lra_prac_type;
    }
    keep(out.momentary_lufs, loudness_value(sent.loudmntry));
    keep(out.max_momentary_lufs, loudness_value(sent.max_loudmntry));
    if (sent.rtll_comp) {
        out.real_time_correction_db = (static_cast<double>(*sent.rtll_comp) - 128.0) / 4.0;
    }
}

// drc_config()'s modes, as the stream carries them.
void report_drc(const detail::DrcConfig& config, DrcInfo& out) {
    out.eac3_profile = config.drc_eac3_profile;
    out.modes.clear();
    const int count = std::clamp(config.drc_decoder_nr_modes + 1, 0, detail::kMaxDrcModes);
    for (int m = 0; m < count; ++m) {
        const int id = config.drc_decoder_mode[static_cast<std::size_t>(m)];
        if (id < 0 || id >= detail::kMaxDrcModes) {
            continue;
        }
        const detail::DrcDecoderModeConfig& mode = config.mode[static_cast<std::size_t>(id)];
        DrcModeInfo info;
        info.id = id;
        if (id > 3) {
            // Part 1 clause 4.3.13.3.2: from -drc_output_level_from to
            // -drc_output_level_to dBFS.
            info.output_level_from_db = -mode.drc_output_level_from;
            info.output_level_to_db = -mode.drc_output_level_to;
        }
        if (mode.drc_repeat_profile_flag) {
            info.repeat_of = mode.drc_repeat_id;
        }
        if (mode.drc_default_profile_flag) {
            info.compression = DrcModeInfo::Compression::kDefaultProfile;
        } else if (mode.drc_compression_curve_flag) {
            info.compression = DrcModeInfo::Compression::kCurve;
        } else {
            info.compression = DrcModeInfo::Compression::kGains;
            info.gains_config = mode.drc_gains_config;
        }
        out.modes.push_back(info);
    }
}

// The stereo downmix's values in force.
void report_downmix(const detail::StereoDmxCoeff& coeff, DownmixInfo& out) {
    out.loro_centre_db = gain_db(detail::centre_mix_gain(coeff.loro_centre_mixgain));
    out.loro_surround_db = gain_db(detail::surround_mix_gain(coeff.loro_surround_mixgain));
    out.ltrt_centre_db = coeff.b_ltrt_mixinfo
                             ? gain_db(detail::centre_mix_gain(coeff.ltrt_centre_mixgain))
                             : out.loro_centre_db;
    out.ltrt_surround_db = coeff.b_ltrt_mixinfo
                               ? gain_db(detail::surround_mix_gain(coeff.ltrt_surround_mixgain))
                               : out.loro_surround_db;
    // Part 1 clause 4.3.12.2.18: lfe_mg = 5.5 - lfe_mixgain dB.
    out.lfe_db = coeff.lfe_mixgain
                     ? std::optional<double>{5.5 - static_cast<double>(*coeff.lfe_mixgain)}
                     : std::nullopt;
    out.preferred =
        static_cast<DownmixInfo::Preferred>(std::clamp(coeff.preferred_dmx_method, 0, 3));
}

// The channels a member's channel mode has, where decode() renders it. An immersive mode's are the
// ones its source layout had (b_4_back_channels_present and top_channels_present), as decode()
// writes them as coded: a 5.1.4 stream is sent as 7.1.4 and has no Lb and Rb.
void speakers_into(int ch_mode, bool backs, int tops, std::vector<Speaker>& out) {
    out.clear();
    if (ch_mode < 0) {
        return;
    }
    if (detail::is_immersive(ch_mode)) {
        const detail::ImmersiveLayout layout{
            .backs = backs,
            .tops = tops,
            .lfe = ch_mode == detail::ch_mode::k7_1_4 || ch_mode == detail::ch_mode::k9_1_4,
            .screen = detail::has_fronts(ch_mode)};
        out = detail::render_plan(layout, DownmixTarget::kAsCoded).speakers;
        return;
    }
    const std::span<const Speaker> speakers = detail::speakers_of(ch_mode);
    out.assign(speakers.begin(), speakers.end());
}

// decode_by_block()'s blocks: the samples a frame leaves over, held for the
// next, and the position of the next sample handed over.
struct BlockQueue {
    // An object's part of what is held, and what a block says of it but its samples.
    struct Object {
        ObjectKind kind = ObjectKind::kDyn;
        bool lfe = false;
        std::optional<Speaker> speaker;
        std::vector<float> samples;         // kBlockSamples
        ObjectProperties properties;        // in force at the next block's first sample
        std::vector<ObjectUpdate> updates;  // in the held samples, counted from their first

        [[nodiscard]] bool is(const DecodedObject& object) const {
            return kind == object.kind && lfe == object.lfe && speaker == object.speaker;
        }
    };

    std::vector<std::vector<float>> held;  // per channel, kBlockSamples each
    std::vector<Object> objects;
    std::vector<BlockObject> object_views;  // a block's objects, for the sink
    std::vector<std::size_t> updates_used;  // per object, of the frame being handed over
    std::size_t count = 0;                 // samples held in each
    std::vector<Speaker> speakers;
    int rate = 0;
    bool concealed = false;  // whether any held sample came from a concealed frame
    std::uint64_t position = 0;
    std::vector<std::span<const float>> spans;  // a block's channels, for the sink
};

}  // namespace

// Nested in an exported class, Impl takes its visibility, so each member
// function defined out of line below would be exported from libiclforge_ac4.so with
// it. ICLFORGE_AC4_NO_EXPORT on each keeps them to the library, and the exported set
// to the header's (tools/ci/abi-allowlist/libiclforge_ac4.so.txt). Hiding Impl
// itself would make GCC warn that Decoder is more visible than its impl_.
struct Decoder::Impl {
    DecoderConfig config{};
    std::map<int, AudioSubstreamState> audio;
    std::map<int, PresentationSubstreamState> presentation;
    // What a substream group's OAMD substream sent last, keyed by its index:
    // the timing its substreams take where they send none (libs/ac4/
    // ERRATA.md, "Which oamd_timing_data() applies"), and the common data.
    struct OamdGroupState {
        std::optional<detail::OamdTimingData> timing;
        std::optional<detail::OamdCommonData> common;
    };
    std::map<int, OamdGroupState> oamd;
    // Of the frame being decoded, the state of each object substream's OAMD substream by its
    // place in the capture.
    std::vector<std::pair<std::size_t, OamdGroupState>> object_groups;
    // decode()'s reconstruction state, keyed as `audio` is.
    std::map<int, detail::SubstreamPcm> pcm;
    std::optional<int> previous_sequence_counter;
    // Part 2 clause 5.11's phi_t of the last frame decode() read, which a
    // change of source does not forget: the 0 a splicer writes continues it.
    std::optional<int> converter_phase;
    std::string_view refusal;
    // The keys in `pcm` of the substreams decode() last output: the one the
    // others were mixed into, and the others with what they are to the
    // presentation; its rate, and the presentation.
    struct LastMember {
        int key = 0;
        Role role = Role::kMain;
    };
    std::optional<int> last_key;
    std::vector<LastMember> last_members;
    int last_rate = 0;
    std::size_t last_presentation = 0;
    std::optional<int> last_presentation_id;
    // Set by a change of source until a frame decodes.
    bool new_source = false;
    // The plans of the frame's presentations, what decode() keeps of the
    // frame, and the members' matrices for the mix: kept from frame to frame
    // so that a frame allocates none of them once the first has sized them.
    std::vector<detail::PresentationPlan> plans;
    Capture frame_capture;
    // The frame read ahead: decode()'s `next`, read on the executor's
    // other lane while the frame before it is reconstructed, into a capture, plans and scratch of
    // its own, so that nothing the reconstruction reads is written. Its reports are made when
    // the following decode() takes it (take_ahead()), which is when a decode() without `next`
    // would have read it.
    struct ReadAhead {
        bool launched = false;  // a task is outstanding: wait_async() has not returned
        bool ready = false;     // a frame is read, for the next call
        std::vector<std::byte> bytes;
        std::expected<iclforge::ac4::RawFrame, iclforge::ac4::Error> frame;
        std::optional<std::expected<FrameReport, DecodeError>> report;
        Capture capture;
        std::vector<detail::PresentationPlan> plans;
        std::vector<std::uint8_t> reported;
        std::optional<int> previous;  // previous_sequence_counter, as reading it leaves it
        int level = 7;                // DecoderConfig::level when it was read
    };
    ReadAhead ahead;
    std::vector<detail::MixSource> sources;
    std::vector<std::vector<float>> scratch_channels;  // what a QMF-only decode puts out: nothing
    std::vector<Speaker> scratch_speakers;
    // The mixing values in force: by presentation substream in a version 1
    // presentation and by associated audio substream in a version 0 one, and
    // by dialogue substream.
    std::map<int, AssociatedMixState> associated_mix;
    std::map<int, DialogueMixState> dialogue_mix;
    // Object audio: each object's metadata and its updates that wait for
    // their output sample, by substream (its state key) and object; an A-JOC
    // substream's portions' own timings, the last each sent; the object
    // substreams decode() last output; and the output samples so far.
    struct ObjectTrack {
        detail::ObjectMetadataState state;
        ObjectProperties current;  // in force at the next output sample
        // The updates waiting, in order from `next`: a queue whose storage
        // stays from frame to frame.
        std::vector<std::pair<std::int64_t, ObjectUpdate>> pending;
        std::size_t next = 0;
        detail::IsfGain isf_gain;  // an intermediate spatial format object's
    };
    std::map<std::pair<int, int>, ObjectTrack> object_tracks;
    struct AjocTimings {
        std::optional<detail::OamdTimingData> dmx;
        std::optional<detail::OamdTimingData> umx;
    };
    std::map<int, AjocTimings> ajoc_timings;
    // An alternative presentation's sets of each object substream.
    std::map<int, detail::AlternativeSets> alternative_sets;
    std::vector<int> last_objects;
    std::int64_t output_samples = 0;
    // An object substream's objects, kept from frame to frame, and the
    // frame's length.
    std::vector<std::vector<float>> object_pcm;
    std::size_t object_samples = 0;
    std::size_t objects_used = 0;  // DecodedFrame::objects filled so far this frame
    // The frame's intermediate spatial format objects, for the ISF renderer
    // once the presentation's channels are decoded: the first `isf_used`,
    // their essences' storage kept from frame to frame.
    struct IsfObject {
        int config = 0;
        int index = 0;
        std::vector<float> samples;
    };
    std::vector<IsfObject> isf_objects;
    std::size_t isf_used = 0;
    std::vector<ObjectUpdate> isf_updates;
    std::vector<detail::IsfInput> isf_inputs;

    // Renders the frame's intermediate spatial format objects into `frame`'s
    // channels (clause 5.10.3), or where it has none into the output layout's.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT detail::ParseResult render_isf(DecodedFrame& frame);
    // What presentations() and metadata() report: the presentations of the
    // last frame read, their names by presentation substream, and the
    // selected presentation's metadata as the frames have sent it.
    std::vector<PresentationInfo> infos;
    std::map<int, detail::PresentationName> names;
    PresentationMetadata metadata;
    std::vector<std::uint8_t> reported;  // read()'s scratch: which substreams have a report
    // decode_by_block()'s frame, kept for its storage, and its queue.
    DecodedFrame block_frame;
    BlockQueue blocks;
    int latency = 0;  // latency_samples() of the last frame decoded

    [[nodiscard]] bool keeps(int key) const noexcept {
        return key == last_key ||
               std::ranges::any_of(last_members,
                                   [key](const LastMember& m) { return m.key == key; }) ||
               std::ranges::find(last_objects, key) != last_objects.end();
    }

    // The objects of one object audio member of the presentation, decoded,
    // their metadata applied, into `frame`. With `drain`, a frame of silence
    // in place of the member's own content, and no metadata of the frame's.
    // `use` is what the target of an alternative presentation says of it, and `group` what its
    // OAMD substream has sent up to this frame (group_of()), or null.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT detail::ParseResult decode_objects(
        const CapturedAudio& member, const detail::FrameInputs& base, const detail::TargetUse& use,
        const OamdGroupState* group, DecodedFrame& frame, bool drain = false);

    // The state of the OAMD substream that `member`'s objects belong to, or null.
    [[nodiscard]] const OamdGroupState* group_of(const CapturedAudio& member) const {
        if (!member.oamd_key) {
            return nullptr;
        }
        const auto group = oamd.find(*member.oamd_key);
        return group != oamd.end() ? &group->second : nullptr;
    }

    // The target of the captured frame's presentation, an alternative one,
    // for the device the output plays on; null for any other presentation.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT const detail::PresentationTarget* active_target(
        const detail::PresentationPlan& plan, std::optional<std::size_t> anchor) const;

    // A change of source (Part 1 clause 4.3.3.2.2): what was read from the
    // stream goes, the mixing values and what metadata() holds with it, and
    // the signal of the substreams that output last carries on, so that their
    // audio comes out to its end and overlaps the new source's first frame
    // (libs/ac4/ERRATA.md, "A change of source").
    void forget_stream() {
        audio.clear();
        presentation.clear();
        oamd.clear();
        associated_mix.clear();
        dialogue_mix.clear();
        ajoc_timings.clear();
        alternative_sets.clear();
        for (auto& [key, track] : object_tracks) {
            track.state = {};
        }
        names.clear();
        metadata = PresentationMetadata{};
        std::erase_if(pcm, [this](const auto& entry) { return !keeps(entry.first); });
        new_source = true;
    }

    // Part 1 4.3.3.2.2: a frame continues the stream when its sequence_counter is the previous
    // one plus 1, wraps from 1020 to 1, or follows a 0 (the splice mark). Anything else is a
    // change of source, and nothing read from before it may be used; frames that need
    // configuration wait for the next I-frame. Returns whether the frame continues.
    bool note_sequence_counter(int counter) {
        bool continues = true;
        if (previous_sequence_counter) {
            const int previous = *previous_sequence_counter;
            continues = counter == previous + 1 || (counter == 1 && previous == 1020) ||
                        (counter != 0 && previous == 0);
            if (!continues) {
                forget_stream();
            }
        }
        previous_sequence_counter = counter;
        return continues;
    }

    // Drops the signal too, so that the next frame decoded starts from
    // silence.
    void forget_signal() {
        pcm.clear();
        last_key.reset();
        last_members.clear();
        last_objects.clear();
        object_tracks.clear();
    }

    // This frame's mixing of `plan` (Part 1 clause 6.2.16, Part 2 clauses
    // 4.8.3.17 to 4.8.4), the substream at `anchor` taking the others, from
    // the captured frame and the values in force; `dialnorm` is the one the
    // DRC takes, which a version 0 presentation levels its associated audio
    // to.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT detail::MixValues mix_values(
        const detail::PresentationPlan& plan, std::size_t anchor, std::optional<double> dialnorm);

    // The substream a concealed frame comes from, the one that output last;
    // null without a concealment policy or a frame decoded to conceal from.
    [[nodiscard]] detail::SubstreamPcm* concealment_source() {
        if (config.concealment == ConcealmentPolicy::kNone || !last_key) {
            return nullptr;
        }
        const auto it = pcm.find(*last_key);
        return it != pcm.end() && it->second.can_conceal() ? &it->second : nullptr;
    }

    // A frame of concealed output in `frame` in place of the frame that failed
    // with `error`, at the sequence_counter and phase decode() took it to
    // have; the error where there is no concealment source.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT std::expected<bool, DecodeError> conceal_or(
        DecodeError error, DecodedFrame& frame);

    // What a frame that is not the stream's says of itself and is decoded with: the last frame's
    // rate and presentation, and the phase the frame would have.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT detail::FrameInputs stand_in(DecodedFrame& frame);

    // The channels of a frame made by `policy` from the last frame of `source` and of the
    // substreams mixed into it; false where one cannot be made.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT bool make_channels(detail::SubstreamPcm& source,
                                                            ConcealmentPolicy policy,
                                                            detail::FrameInputs inputs,
                                                            DecodedFrame& frame);

    // Decoder::drain() into `frame`.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT bool drain_into(DecodedFrame& frame);

    // Reads every substream of the frame, keeping the content of the
    // presentation decode() selects in frame_capture, and updates what
    // presentations() and metadata() report.
    // `frame` is parse_raw_frame()'s reading of `raw_ac4_frame`, or for a unit the efficient
    // high frame rate mode assembled (`assembled`), the unit's table of contents and its
    // substreams over `raw_ac4_frame`, the concatenated fragments. An assembled unit's
    // sequence_counter is its codec frame's, so its continuity is not checked here: collect()
    // checked each transmission frame's.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT std::expected<FrameReport, DecodeError> read(
        std::span<const std::byte> raw_ac4_frame,
        std::expected<iclforge::ac4::RawFrame, iclforge::ac4::Error> frame, bool assembled = false);

    // read() without what it reports (presentations() and metadata()), into `capture`, with the
    // plans of the frame's presentations in `plans_out`, and `reported` for scratch; `frame` keeps
    // the table of contents it has after apply_observed_stereo_rule(). It reads and writes what
    // a stream carries from frame to frame, and the members `capture`, `plans_out` and
    // `reported_scratch` stand for, and nothing else of the decoder's, so that it runs on the
    // executor's other lane while a frame is reconstructed from frame_capture and plans. With
    // `ahead_counter` it notes the frame's sequence_counter there, which the caller has checked
    // continues the stream, and not in previous_sequence_counter, which a failed
    // reconstruction's concealment reads.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT std::expected<FrameReport, DecodeError> parse_frame(
        std::span<const std::byte> raw_ac4_frame,
        std::expected<iclforge::ac4::RawFrame, iclforge::ac4::Error>& frame, bool assembled,
        Capture& capture, std::vector<detail::PresentationPlan>& plans_out,
        std::vector<std::uint8_t>& reported_scratch, std::optional<int>* ahead_counter = nullptr);

    // Starts reading `next` on the executor's other lane, where the frame now being reconstructed
    // has no objects and `next` is an ordinary frame that continues the stream (what
    // parse_frame() may be given while the reconstruction runs): true once it is outstanding,
    // which finish_ahead() must follow before decode() returns.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT bool start_ahead(std::span<const std::byte> next);
    ICLFORGE_AC4_NO_EXPORT void finish_ahead();

    // The frame read ahead, if `raw_ac4_frame` is it: its capture and plans become the frame's, and
    // what presentations() and metadata() report is made. A different frame than the one
    // announced is a change of source. Returns the report of a frame taken.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT std::optional<std::expected<FrameReport, DecodeError>>
    take_ahead(std::span<const std::byte> raw_ac4_frame);

    // Part 2 clause 5.1.3: what a transmission frame turns into. A frame of no presentation in
    // the efficient high frame rate mode is read as it stands (kFrame); the first f - 1 frames of
    // a unit are held (kPending) and the last gives the assembled unit (kFrame, `assembled`); a
    // unit that cannot be completed gives kLost.
    struct Collected {
        enum class Kind : std::uint8_t { kFrame, kPending, kLost };
        Kind kind = Kind::kFrame;
        std::span<const std::byte> bytes;
        std::expected<iclforge::ac4::RawFrame, iclforge::ac4::Error> frame;
        bool assembled = false;
    };
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT Collected
    collect(std::span<const std::byte> raw_ac4_frame);

    // The FIFO of Figure 8 (Part 2 clause 5.1.3): the frames of the unit being assembled, each
    // kept whole, with the unit once assembled. The storage stays from unit to unit.
    struct Fragment {
        std::vector<std::byte> bytes;
        iclforge::ac4::RawFrame frame;
        int counter = 0;
    };
    std::vector<Fragment> fragments;
    std::size_t fragments_used = 0;
    std::size_t fragments_missing = 0;  // frames of the unit that arrived damaged
    int fragment_fraction = 1;          // the fraction of the unit in progress
    std::vector<std::byte> unit_bytes;
    // Joins the fragments of the unit; false where they do not describe one.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT bool assemble_unit(int fraction,
                                                               iclforge::ac4::RawFrame& unit);

    // decode()'s work, into `frame`, whose storage it reuses: true for a frame
    // of output, false for a frame that has none.
    [[nodiscard]] ICLFORGE_AC4_NO_EXPORT std::expected<bool, DecodeError> decode_into(
        std::span<const std::byte> raw_ac4_frame, DecodedFrame& frame,
        std::span<const std::byte> next = {});

    // The presentations of `toc` as presentations() reports them, from the
    // plans select() left.
    ICLFORGE_AC4_NO_EXPORT void report_presentations(const Toc& toc, int level);
    // The selected presentation's metadata, from the frame just read.
    ICLFORGE_AC4_NO_EXPORT void report_metadata();

    // decode_by_block()'s queue: hands `frame` to `sink` in blocks, holding
    // what is left over; returns the blocks handed over. The samples of
    // the frame's object updates are counted afresh from their blocks' starts.
    ICLFORGE_AC4_NO_EXPORT std::size_t queue(DecodedFrame& frame, const BlockSink& sink);
    // Hands over what the queue holds as one shorter block; returns its
    // samples.
    ICLFORGE_AC4_NO_EXPORT std::size_t drain(const BlockSink& sink);
    // Hands `sink` the block the queue's views show, and moves the position
    // and the objects' properties on past it.
    ICLFORGE_AC4_NO_EXPORT void hand_over(const BlockSink& sink, std::size_t samples,
                                          bool concealed);
};

std::expected<bool, DecodeError> Decoder::Impl::conceal_or(DecodeError error, DecodedFrame& frame) {
    detail::SubstreamPcm* const source = concealment_source();
    if (source == nullptr) {
        return std::unexpected(error);
    }
    const detail::FrameInputs inputs = stand_in(frame);
    if (!make_channels(*source, config.concealment, inputs, frame)) {
        return std::unexpected(error);
    }
    frame.samples = frame.channels.empty() ? 0 : frame.channels.front().size();
    frame.objects.clear();
    frame.object_common.reset();
    output_samples += static_cast<std::int64_t>(frame.samples);
    frame.concealed = Concealment{.error = error,
                                  .action = config.concealment == ConcealmentPolicy::kRepeatFade
                                                ? ConcealmentAction::kRepeatFade
                                                : ConcealmentAction::kMute};
    return true;
}

detail::FrameInputs Decoder::Impl::stand_in(DecodedFrame& frame) {
    frame.concealed.reset();
    frame.sample_rate_hz = last_rate;
    frame.sequence_counter = previous_sequence_counter.value_or(0);
    frame.presentation = last_presentation;
    frame.presentation_id = last_presentation_id;
    return detail::FrameInputs{.sequence_counter = frame.sequence_counter,
                               .converter_phase = converter_phase.value_or(0),
                               .new_source = false,
                               .output = config.output,
                               .drc = {},
                               .de = {},
                               .downmix = {},
                               .decoding = config.decoding,
                               .executor = config.executor};
}

bool Decoder::Impl::make_channels(detail::SubstreamPcm& source, ConcealmentPolicy policy,
                                  detail::FrameInputs inputs, DecodedFrame& frame) {
    // The presentation's other substreams are concealed the same way, as far
    // as the QMF domain, and mixed in as the last good frame mixed them.
    detail::FrameInputs member_inputs = inputs;
    member_inputs.qmf_only = true;
    sources.clear();
    std::optional<detail::MixSource> dialogue;
    for (const LastMember& member : last_members) {
        const auto it = pcm.find(member.key);
        if (it == pcm.end() || !it->second.can_conceal() ||
            !it->second.conceal(policy, member_inputs, scratch_channels, scratch_speakers)) {
            continue;
        }
        const detail::MixSource out = it->second.qmf_output(member.key);
        if (member.role == Role::kDialogueEnhancement) {
            dialogue = dialogue.value_or(out);
        } else {
            sources.push_back(out);
        }
    }
    inputs.sources = sources;
    inputs.dialogue = dialogue;
    return source.conceal(policy, inputs, frame.channels, frame.speakers).has_value();
}

bool Decoder::Impl::drain_into(DecodedFrame& frame) {
    if (!last_key && last_objects.empty()) {
        return false;
    }
    refusal = {};
    // Part 2 clause 5.11: the phase of the frame after the last, so that the converter's grid
    // goes on.
    if (converter_phase) {
        converter_phase = (*converter_phase + 1) % 5;
    }
    detail::FrameInputs inputs = stand_in(frame);
    // The object substreams first, as decode_into() takes them: an intermediate spatial format's
    // are rendered into the channels.
    frame.object_common.reset();
    isf_used = 0;
    objects_used = 0;
    object_samples = 0;
    for (const CapturedAudio& member : frame_capture.audio) {
        if (std::ranges::find(last_objects, member.state_key) == last_objects.end()) {
            continue;
        }
        if (!decode_objects(member, inputs, {}, group_of(member), frame, /*drain=*/true)) {
            return false;
        }
    }
    frame.objects.resize(objects_used);
    if (last_key) {
        const auto source = pcm.find(*last_key);
        if (source == pcm.end() || !source->second.can_conceal() ||
            !make_channels(source->second, ConcealmentPolicy::kMute, inputs, frame)) {
            return false;
        }
    } else {
        frame.channels.clear();
        frame.speakers.clear();
    }
    if (!render_isf(frame)) {
        return false;
    }
    frame.samples = last_key ? (frame.channels.empty() ? 0 : frame.channels.front().size())
                             : object_samples;
    output_samples += static_cast<std::int64_t>(frame.samples);
    return frame.samples > 0;
}

std::size_t Decoder::Impl::queue(DecodedFrame& frame, const BlockSink& sink) {
    BlockQueue& q = blocks;
    const std::size_t channels = frame.channels.size();
    const std::size_t objects = frame.objects.size();
    // A block never spans two layouts, two sets of objects or two rates: what is held goes first.
    if (q.speakers.size() != frame.speakers.size() ||
        !std::ranges::equal(q.speakers, frame.speakers) || q.rate != frame.sample_rate_hz ||
        !std::ranges::equal(q.objects, frame.objects, &BlockQueue::Object::is)) {
        drain(sink);
        q.speakers.assign(frame.speakers.begin(), frame.speakers.end());
        q.rate = frame.sample_rate_hz;
        q.held.resize(channels);
        for (std::vector<float>& held : q.held) {
            held.resize(kBlockSamples);
        }
        q.objects.resize(objects);
        for (std::size_t o = 0; o < objects; ++o) {
            BlockQueue::Object& held = q.objects[o];
            held.kind = frame.objects[o].kind;
            held.lfe = frame.objects[o].lfe;
            held.speaker = frame.objects[o].speaker;
            held.samples.resize(kBlockSamples);
            held.updates.clear();
        }
    }
    // Substreams of different sampling frequencies can differ in length; the frame's is what plays.
    for (DecodedObject& object : frame.objects) {
        object.samples.resize(frame.samples);
    }
    q.updates_used.assign(objects, 0);
    if (q.count == 0) {
        for (std::size_t o = 0; o < objects; ++o) {
            q.objects[o].properties = frame.objects[o].properties;
        }
    }
    // The updates of the frame's object `o` before its sample `end`, that have not been taken yet,
    // counted from `start` and moved on by `base`.
    const auto take_updates = [&](std::size_t o, std::size_t start, std::size_t end,
                                  std::size_t base) {
        std::vector<ObjectUpdate>& updates = frame.objects[o].updates;
        const std::size_t first = q.updates_used[o];
        std::size_t last = first;
        while (last < updates.size() && updates[last].sample < end) {
            updates[last].sample = updates[last].sample - start + base;
            ++last;
        }
        q.updates_used[o] = last;
        return std::span<const ObjectUpdate>(updates).subspan(first, last - first);
    };
    const bool concealed = frame.concealed.has_value();
    std::size_t handed = 0;
    std::size_t at = 0;
    // The `count` samples of the frame from `at` on, after what is held.
    const auto hold = [&](std::size_t count) {
        for (std::size_t c = 0; c < channels; ++c) {
            std::copy_n(frame.channels[c].begin() + static_cast<std::ptrdiff_t>(at), count,
                        q.held[c].begin() + static_cast<std::ptrdiff_t>(q.count));
        }
        for (std::size_t o = 0; o < objects; ++o) {
            BlockQueue::Object& held = q.objects[o];
            std::copy_n(frame.objects[o].samples.begin() + static_cast<std::ptrdiff_t>(at), count,
                        held.samples.begin() + static_cast<std::ptrdiff_t>(q.count));
            const std::span<const ObjectUpdate> updates = take_updates(o, at, at + count, q.count);
            held.updates.insert(held.updates.end(), updates.begin(), updates.end());
        }
        q.count += count;
        q.concealed = q.concealed || concealed;
        at += count;
    };
    if (q.count > 0) {
        hold(std::min(kBlockSamples - q.count, frame.samples));
        if (q.count == kBlockSamples) {
            drain(sink);
            ++handed;
        }
    }
    for (; frame.samples - at >= kBlockSamples; at += kBlockSamples) {
        q.spans.resize(channels);
        for (std::size_t c = 0; c < channels; ++c) {
            q.spans[c] = std::span<const float>(frame.channels[c]).subspan(at, kBlockSamples);
        }
        q.object_views.resize(objects);
        for (std::size_t o = 0; o < objects; ++o) {
            q.object_views[o] = BlockObject{
                .kind = q.objects[o].kind,
                .lfe = q.objects[o].lfe,
                .speaker = q.objects[o].speaker,
                .samples =
                    std::span<const float>(frame.objects[o].samples).subspan(at, kBlockSamples),
                .properties = &q.objects[o].properties,
                .updates = take_updates(o, at, at + kBlockSamples, 0)};
        }
        hand_over(sink, kBlockSamples, concealed);
        ++handed;
    }
    if (at < frame.samples) {
        hold(frame.samples - at);
    }
    return handed;
}

std::size_t Decoder::Impl::drain(const BlockSink& sink) {
    BlockQueue& q = blocks;
    const std::size_t samples = q.count;
    if (samples == 0) {
        return 0;
    }
    q.spans.resize(q.held.size());
    for (std::size_t c = 0; c < q.held.size(); ++c) {
        q.spans[c] = std::span<const float>(q.held[c]).first(samples);
    }
    q.object_views.resize(q.objects.size());
    for (std::size_t o = 0; o < q.objects.size(); ++o) {
        const BlockQueue::Object& held = q.objects[o];
        q.object_views[o] =
            BlockObject{.kind = held.kind,
                        .lfe = held.lfe,
                        .speaker = held.speaker,
                        .samples = std::span<const float>(held.samples).first(samples),
                        .properties = &held.properties,
                        .updates = held.updates};
    }
    hand_over(sink, samples, q.concealed);
    for (BlockQueue::Object& held : q.objects) {
        held.updates.clear();
    }
    q.count = 0;
    q.concealed = false;
    return samples;
}

void Decoder::Impl::hand_over(const BlockSink& sink, std::size_t samples, bool concealed) {
    BlockQueue& q = blocks;
    sink(PcmBlock{.channels = q.spans,
                  .speakers = q.speakers,
                  .samples = samples,
                  .sample_rate_hz = q.rate,
                  .position = q.position,
                  .concealed = concealed,
                  .objects = q.object_views});
    q.position += samples;
    // The next block starts with what this one's last updates set.
    for (std::size_t o = 0; o < q.objects.size(); ++o) {
        if (!q.object_views[o].updates.empty()) {
            q.objects[o].properties = q.object_views[o].updates.back().properties;
        }
    }
}

const detail::PresentationTarget* Decoder::Impl::active_target(
    const detail::PresentationPlan& plan, std::optional<std::size_t> anchor) const {
    if (!frame_capture.presentation_read || frame_capture.presentation.targets.empty()) {
        return nullptr;
    }
    std::optional<TargetDevice> device = config.output.target_device;
    if (!device) {
        std::optional<int> mode;
        if (anchor) {
            const detail::Member& channels = plan.members[*anchor];
            mode = channels.ch_mode;
            // An immersive element whose source had no top channels comes out without them.
            if (channels.tops == 0 && channels.ch_mode >= detail::ch_mode::k7_0_4 &&
                channels.ch_mode <= detail::ch_mode::k9_1_4) {
                mode = detail::ch_mode::k7_0_340;
            }
        }
        device = detail::device_of_layout(config.output.downmix, mode);
    }
    return detail::target_for(frame_capture.presentation.targets, device, config.level);
}

detail::ParseResult Decoder::Impl::decode_objects(const CapturedAudio& member,
                                                  const detail::FrameInputs& base,
                                                  const detail::TargetUse& use,
                                                  const OamdGroupState* group, DecodedFrame& frame,
                                                  bool drain) {
    // The objects' PCM: the substream's element, then A-JOC in full
    // decoding, with the output level gain alone (SubstreamPcm).
    detail::FrameInputs inputs = base;
    inputs.de = {};
    inputs.downmix = {};
    inputs.mix = {};
    inputs.sources = {};
    inputs.dialogue.reset();
    inputs.qmf_only = false;
    inputs.objects = true;
    detail::SubstreamPcm& substream = pcm[member.state_key];
    if (auto ok = drain ? substream.conceal(ConcealmentPolicy::kMute, inputs, object_pcm, scratch_speakers)
                        : substream.decode(member.context, member.content, inputs, object_pcm,
                                           scratch_speakers);
        !ok) {
        return ok;
    }
    const bool full = config.decoding == DecodingMode::kFull;
    const std::vector<ObjectEntry>& essences = full ? member.essences_full : member.essences_core;
    if (object_pcm.size() != essences.size()) {
        return detail::fail(
            DecodeError::kInvalidStream,
            "an object audio substream whose objects its table of contents does not list");
    }
    const std::size_t length = object_pcm.empty() ? 0 : object_pcm.front().size();
    object_samples = length;
    // Part 2 clause 5.8.2.5: a direct-coded dialogue substream's objects take
    // the dialogue enhancement gain, up to the cap its dialog_max_gain sets
    // (0 dB without one), which is kept as a dialogue substream's is for the
    // mix (Part 1 clause 4.3.12.4.11).
    const detail::ExtendedMetadata& sent = member.content.metadata.extended;
    if (member.context.coding == detail::AudioCoding::kObjects && sent.b_dialog) {
        DialogueMixState& state = dialogue_mix[member.state_key];
        if (sent.dialog_max_gain) {
            state.dialog_max_gain = sent.dialog_max_gain;
        } else if (member.context.b_iframe) {
            state.dialog_max_gain.reset();
        }
        const double max_db =
            state.dialog_max_gain ? 3.0 * static_cast<double>(1 + *state.dialog_max_gain) : 0.0;
        if (const double db = std::min(config.output.dialogue_enhancement_db, max_db); db != 0.0) {
            const auto de_gain = static_cast<float>(std::pow(10.0, db / 20.0));
            for (std::vector<float>& samples : object_pcm) {
                for (float& sample : samples) {
                    sample *= de_gain;
                }
            }
        }
    }
    const IsfPlace isf = full ? member.isf_full : member.isf_core;
    const int isf_config = detail::isf_config_of(isf.count);

    // The metadata of this frame's objects and its timing (Part 2 Table 7):
    // an A-JOC substream's portion, the upmix's in full decoding and the
    // downmix's in core decoding; a direct-coded substream's in its group's
    // OAMD substream, or in its own metadata() in an alternative
    // presentation. A portion that sends no timing takes the downmix's
    // (b_derive_timing_from_dmx), the group's, or its own last (libs/ac4/
    // ERRATA.md, "Which oamd_timing_data() applies").
    // The common data: an A-JOC substream's own in the table of contents,
    // else its group's OAMD substream's.
    std::optional<detail::OamdTimingData> group_timing;
    if (member.object_common) {
        frame.object_common = member.object_common;
    }
    if (group != nullptr) {
        group_timing = group->timing;
        if (group->common && !member.object_common) {
            frame.object_common = group->common->data;
        }
    }
    const detail::OamdDynData* dyn = nullptr;
    int offset = 0;
    std::optional<detail::OamdTimingData> timing;
    if (member.context.coding == detail::AudioCoding::kAjoc && member.content.ajoc) {
        const detail::AjocSubstream& a = *member.content.ajoc;
        AjocTimings& own = ajoc_timings[member.state_key];
        const std::optional<detail::OamdTimingData> dmx_timing =
            a.dmx_timing ? a.dmx_timing : (group_timing ? group_timing : own.dmx);
        if (a.dmx_timing) {
            own.dmx = a.dmx_timing;
        }
        if (a.umx_timing) {
            own.umx = a.umx_timing;
        }
        if (full) {
            dyn = &a.umx;
            timing = a.umx_timing
                         ? a.umx_timing
                         : (a.b_derive_timing_from_dmx ? dmx_timing
                                                       : (group_timing ? group_timing : own.umx));
        } else if (!member.context.b_static_dmx) {
            dyn = a.dmx ? &*a.dmx : nullptr;
            timing = dmx_timing;
        }
    } else {
        if (member.content.metadata.oamd) {
            dyn = &*member.content.metadata.oamd;
        } else if (member.oamd_key) {
            for (const CapturedOamd& captured : frame_capture.oamd) {
                if (captured.key == *member.oamd_key && captured.content.dyndata) {
                    dyn = &*captured.content.dyndata;
                    offset = member.group_offset;
                }
            }
        }
        timing = group_timing;
    }

    // An alternative presentation's gains and positions, which take the place
    // of the objects' own in every block (6.3.9.4.7 and 6.3.9.4.9). The
    // objects' own stay in the track, for the blocks that refer to them.
    detail::AlternativeSets* alternative = nullptr;
    if (!drain && dyn != nullptr && dyn->alternative) {
        alternative = &alternative_sets[member.state_key];
        alternative->update(dyn->alt_sets);
    }

    // Each block's update, at its sample in the output: the codec frame's
    // first sample comes out the decoder's delay after this frame's first
    // output sample (clause 5.9.2).
    const std::int64_t start = output_samples;
    const auto origin = start + static_cast<std::int64_t>(substream.output_delay_samples());
    const int n = static_cast<int>(essences.size());
    if (!drain && dyn != nullptr && timing && dyn->n_blocks > 0 && offset + n <= dyn->n_objs) {
        for (int b = 0; b < dyn->n_blocks; ++b) {
            const detail::BlockTiming when = detail::block_timing(*timing, b);
            std::optional<double> previous_gain;
            for (int k = 0; k < n; ++k) {
                const ObjectEntry& e = essences[static_cast<std::size_t>(k)];
                const bool dynamic = e.kind == ObjectKind::kDyn && !e.lfe;
                ObjectTrack& track = object_tracks[{member.state_key, k}];
                ObjectProperties p = detail::apply_block(dyn->block(offset + k, b), dynamic,
                                                         previous_gain, track.state);
                previous_gain = p.gain_db;
                if (!use.active) {
                    p = detail::silent_object();
                } else if (alternative != nullptr) {
                    p = alternative->apply(use.data_set, static_cast<std::size_t>(k), dynamic, p);
                }
                track.pending.emplace_back(
                    origin + when.sample,
                    ObjectUpdate{.sample = 0, .ramp_samples = when.ramp, .properties = p});
            }
        }
    }

    // The objects of a static downmix, core decoding's, have no metadata.
    if (!drain && !full && member.context.b_static_dmx) {
        for (int k = 0; k < n; ++k) {
            object_tracks[{member.state_key, k}].current =
                use.active ? ObjectProperties{} : detail::silent_object();
        }
    }

    // The objects, each with the updates that fall in this frame; an
    // intermediate spatial format's, their gains applied, wait for the ISF
    // renderer.
    // A frame decode_by_block() keeps has its objects' storage from the frame
    // before, which the essences swap with object_pcm's.
    int isf_seen = 0;
    const auto end = start + static_cast<std::int64_t>(length);
    for (int k = 0; k < n; ++k) {
        const ObjectEntry& e = essences[static_cast<std::size_t>(k)];
        ObjectTrack& track = object_tracks[{member.state_key, k}];
        const bool rendered = e.kind == ObjectKind::kIsf;
        if (!rendered && objects_used == frame.objects.size()) {
            frame.objects.emplace_back();
        }
        DecodedObject* const object = rendered ? nullptr : &frame.objects[objects_used];
        std::vector<ObjectUpdate>& updates = rendered ? isf_updates : object->updates;
        updates.clear();
        if (object != nullptr) {
            object->properties = track.current;
        }
        while (track.next < track.pending.size() && track.pending[track.next].first < end) {
            auto [at_sample, update] = track.pending[track.next++];
            update.sample = at_sample < start ? 0 : static_cast<std::size_t>(at_sample - start);
            track.current = update.properties;
            updates.push_back(std::move(update));
        }
        if (track.next == track.pending.size()) {
            track.pending.clear();
            track.next = 0;
        }
        std::vector<float>& samples = object_pcm[static_cast<std::size_t>(k)];
        if (rendered) {
            if (isf_config < 0) {
                return detail::fail(
                    DecodeError::kInvalidStream,
                    "an intermediate spatial format of an object count Table 61 does not have");
            }
            track.isf_gain.apply(samples, isf_updates);
            if (isf_used == isf_objects.size()) {
                isf_objects.emplace_back();
            }
            IsfObject& slot = isf_objects[isf_used++];
            slot.config = isf_config;
            slot.index = isf.first + isf_seen++;
            slot.samples.swap(samples);
            continue;
        }
        object->kind = e.kind;
        object->lfe = e.lfe;
        object->speaker = e.speaker ? detail::speaker_of_index(*e.speaker) : std::nullopt;
        object->samples.swap(samples);
        ++objects_used;
    }
    return {};
}

detail::ParseResult Decoder::Impl::render_isf(DecodedFrame& frame) {
    if (isf_used == 0) {
        return {};
    }
    isf_inputs.clear();
    for (std::size_t i = 0; i < isf_used; ++i) {
        const IsfObject& o = isf_objects[i];
        isf_inputs.push_back({.config = o.config, .index = o.index, .samples = o.samples});
    }
    isf_used = 0;
    const std::size_t length =
        frame.channels.empty() ? object_samples : frame.channels.front().size();
    if (!detail::render_isf(isf_inputs, config.output.downmix, length, frame.channels,
                            frame.speakers)) {
        return detail::fail(
            DecodeError::kUnsupported,
            "an intermediate spatial format in channels Annex A.2.1 has no matrix for");
    }
    return {};
}

Decoder::Decoder() : Decoder(DecoderConfig{}) {}

Decoder::Decoder(const DecoderConfig& config) : impl_(std::make_unique<Impl>()) {
    impl_->config = config;
}

Decoder::~Decoder() = default;
Decoder::Decoder(Decoder&&) noexcept = default;
Decoder& Decoder::operator=(Decoder&&) noexcept = default;

void Decoder::reset() {
    impl_->forget_signal();
    impl_->forget_stream();
    impl_->new_source = false;
    impl_->converter_phase.reset();
    impl_->previous_sequence_counter.reset();
    impl_->fragments_used = 0;
    impl_->fragments_missing = 0;
    impl_->last_rate = 0;
    impl_->last_presentation = 0;
    impl_->last_presentation_id.reset();
    impl_->infos.clear();
    impl_->ahead.ready = false;
    impl_->ahead.report.reset();
    impl_->blocks.count = 0;
    for (BlockQueue::Object& object : impl_->blocks.objects) {
        object.updates.clear();
    }
    impl_->blocks.concealed = false;
    impl_->blocks.position = 0;
    impl_->latency = 0;
    impl_->output_samples = 0;
}

std::expected<FrameReport, DecodeError> Decoder::parse(std::span<const std::byte> raw_ac4_frame) {
    if (auto taken = impl_->take_ahead(raw_ac4_frame)) {
        return std::move(*taken);
    }
    Impl::Collected collected = impl_->collect(raw_ac4_frame);
    if (collected.kind != Impl::Collected::Kind::kFrame) {
        // A fragment of a unit not yet whole, or of one that was lost: nothing to read yet.
        FrameReport report;
        if (const auto frame = iclforge::ac4::parse_raw_frame(raw_ac4_frame)) {
            report.sequence_counter = frame->toc.sequence_counter;
            report.b_iframe_global = frame->toc.b_iframe_global;
        }
        return report;
    }
    return impl_->read(collected.bytes, std::move(collected.frame), collected.assembled);
}

std::string_view Decoder::refusal_reason() const noexcept {
    return impl_->refusal;
}

void Decoder::set_output(const OutputConfig& output) {
    impl_->config.output = output;
}

const OutputConfig& Decoder::output() const noexcept {
    return impl_->config.output;
}

void Decoder::set_presentation(const PresentationChoice& choice) {
    impl_->config.presentation = choice;
}

std::span<const PresentationInfo> Decoder::presentations() const {
    return impl_->infos;
}

std::optional<DecodedFrame> Decoder::drain() {
    DecodedFrame frame;
    if (!impl_->drain_into(frame)) {
        return std::nullopt;
    }
    return frame;
}

const PresentationMetadata& Decoder::metadata() const {
    return impl_->metadata;
}

int Decoder::latency_samples() const noexcept {
    return impl_->latency;
}

std::expected<std::optional<DecodedFrame>, DecodeError> Decoder::decode(
    std::span<const std::byte> raw_ac4_frame) {
    return decode(raw_ac4_frame, std::span<const std::byte>{});
}

std::expected<std::optional<DecodedFrame>, DecodeError> Decoder::decode(
    std::span<const std::byte> raw_ac4_frame, std::span<const std::byte> next) {
    DecodedFrame frame;
    const auto decoded = impl_->decode_into(raw_ac4_frame, frame, next);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    if (!*decoded) {
        return std::optional<DecodedFrame>{};
    }
    return std::optional<DecodedFrame>{std::move(frame)};
}

std::expected<std::optional<FrameInfo>, DecodeError> Decoder::decode_by_block(
    std::span<const std::byte> raw_ac4_frame, BlockSink sink) {
    return decode_by_block(raw_ac4_frame, std::span<const std::byte>{}, std::move(sink));
}

std::expected<std::optional<FrameInfo>, DecodeError> Decoder::decode_by_block(
    std::span<const std::byte> raw_ac4_frame, std::span<const std::byte> next, BlockSink sink) {
    Impl& d = *impl_;
    DecodedFrame& frame = d.block_frame;
    const auto decoded = d.decode_into(raw_ac4_frame, frame, next);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    if (!*decoded) {
        return std::optional<FrameInfo>{};
    }
    FrameInfo info;
    info.sample_rate_hz = frame.sample_rate_hz;
    info.sequence_counter = frame.sequence_counter;
    info.presentation = frame.presentation;
    info.presentation_id = frame.presentation_id;
    info.samples = frame.samples;
    info.concealed = frame.concealed;
    info.blocks = d.queue(frame, sink);
    info.speakers = d.blocks.speakers;
    return std::optional<FrameInfo>{info};
}

std::size_t Decoder::flush(BlockSink sink) {
    return impl_->drain(sink);
}

detail::MixValues Decoder::Impl::mix_values(const detail::PresentationPlan& plan, std::size_t anchor,
                                            std::optional<double> dialnorm) {
    detail::MixValues mix;
    // Part 2 clause 4.8.4, Table 70: each group's gain, which a version 1
    // presentation of several groups may send, 0 dB where it sends none.
    // A substream that an alternative presentation's target leaves out is
    // silent (6.3.3.1.14).
    const detail::PresentationTarget* const target = active_target(plan, anchor);
    const auto group = [&](std::size_t m) {
        const detail::Member& member = plan.members[m];
        if (!detail::use_of(target, m).active) {
            return 0.0;
        }
        if (!plan.v1 || !member.gain_slot || !frame_capture.presentation_read ||
            !frame_capture.presentation.b_substream_group_gains_present ||
            *member.gain_slot >= frame_capture.presentation.sg_gain.size()) {
            return 1.0;
        }
        return group_gain(frame_capture.presentation.sg_gain[*member.gain_slot]);
    };
    // The associated audio's gains on the main audio and its pan: from the
    // presentation substream in version 1 (Part 2 clause 4.8.3.17), from the
    // associated substream's extended_metadata() in version 0.
    const AssociatedMixState* associated = nullptr;
    for (std::size_t m = 0; m < plan.members.size(); ++m) {
        if (plan.members[m].role != Role::kAssociated) {
            continue;
        }
        const auto keep = [](std::optional<int>& into, const std::optional<int>& sent) {
            if (sent) {
                into = sent;
            }
        };
        if (plan.v1 && plan.presentation_substream) {
            AssociatedMixState& state = associated_mix[*plan.presentation_substream];
            if (frame_capture.presentation_read && frame_capture.presentation.b_associated) {
                const PresentationSubstream& p = frame_capture.presentation;
                keep(state.scale_main, p.scale_main);
                keep(state.scale_main_centre, p.scale_main_centre);
                keep(state.scale_main_front, p.scale_main_front);
                keep(state.pan_associated, p.pan_associated);
            }
            associated = &state;
        } else if (!plan.v1) {
            const detail::ExtendedMetadata& sent = frame_capture.audio[m].content.metadata.extended;
            AssociatedMixState& state = associated_mix[frame_capture.audio[m].state_key];
            keep(state.scale_main, sent.scale_main);
            keep(state.scale_main_centre, sent.scale_main_centre);
            keep(state.scale_main_front, sent.scale_main_front);
            keep(state.pan_associated, sent.pan_associated);
            associated = &state;
        }
        break;
    }
    mix.main_gain = group(anchor);
    if (associated != nullptr) {
        mix.scale_all = scale_gain(associated->scale_main);
        mix.scale_front = scale_gain(associated->scale_main_front);
        mix.scale_centre = scale_gain(associated->scale_main_centre);
    }
    for (std::size_t m = 0; m < plan.members.size() && mix.count < mix.members.size(); ++m) {
        const detail::Member& member = plan.members[m];
        if (m == anchor || (member.role != Role::kDialogue && member.role != Role::kAssociated)) {
            continue;
        }
        const CapturedAudio& captured = frame_capture.audio[m];
        detail::MixMember out;
        out.key = captured.state_key;
        out.gain = group(m);
        if (member.role == Role::kDialogue) {
            // Part 1 clause 4.3.12.4.11: g_dialog_max, which an I-frame that
            // does not send it sets to 0 dB; and the pans (6.2.16.1).
            const detail::ExtendedMetadata& sent = captured.content.metadata.extended;
            DialogueMixState& state = dialogue_mix[captured.state_key];
            if (sent.b_dialog && sent.dialog_max_gain) {
                state.dialog_max_gain = sent.dialog_max_gain;
            } else if (member.iframe) {
                state.dialog_max_gain.reset();
            }
            if (sent.b_dialog && sent.b_pan_dialog_present) {
                state.pan_dialog = sent.pan_dialog;
            }
            const double max_db = state.dialog_max_gain ? 3.0 * static_cast<double>(1 + *state.dialog_max_gain) : 0.0;
            out.gain *= listener_gain(std::min(config.output.dialogue_gain_db, max_db));
            // Part 2 clause 4.8.3.17: with associated audio, the dialogue is
            // scaled as the main audio is.
            if (associated != nullptr) {
                out.scale_all = mix.scale_all;
                out.scale_front = mix.scale_front;
                out.scale_centre = mix.scale_centre;
            }
            // A mono or two-channel dialogue substream takes a pan a channel;
            // a 3.0 one keeps its channels (ERRATA, "The dialogue's gain and pans").
            if (state.pan_dialog && (member.ch_mode == 0 || member.ch_mode == 1)) {
                out.pan[0] = pan_degrees((*state.pan_dialog)[0]);
                if (member.ch_mode == 1) {
                    out.pan[1] = pan_degrees((*state.pan_dialog)[1]);
                }
            }
        } else {
            // Part 1 clause 6.2.16.2: g_assoc, which a premixed service does
            // not take; a mono substream panned by pan_associated, 0 degrees
            // where none has been sent.
            if (!premixed(member.language)) {
                out.gain *= listener_gain(std::min(config.output.associated_gain_db, 0.0));
            }
            if (member.ch_mode == 0) {
                out.pan[0] = pan_degrees(associated != nullptr ? associated->pan_associated.value_or(0) : 0);
            }
            // Clause 6.2.16's levelling in a version 0 presentation, whose
            // associated substream carries a dialnorm of its own (Part 2
            // clause 4.8.5.2): to the dialnorm the DRC takes.
            if (!plan.v1 && dialnorm && captured.content.metadata.basic.dialnorm_bits) {
                const double own = -0.25 * static_cast<double>(*captured.content.metadata.basic.dialnorm_bits);
                out.gain *= std::pow(2.0, (*dialnorm - own) / 6.0);
            }
        }
        mix.members[mix.count++] = out;
    }
    mix.active = mix.count > 0 || !detail::use_of(target, anchor).active;
    return mix;
}

void Decoder::Impl::report_presentations(const Toc& toc, int level) {
    // select() planned every presentation of the frame, each at its index.
    const std::size_t count =
        toc.bitstream_version >= 2 ? toc.presentations_v1.size() : toc.presentations_v0.size();
    infos.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const detail::PresentationPlan& plan = plans[i];
        PresentationInfo& info = infos[i];
        info.index = plan.index;
        info.presentation_id = plan.presentation_id;
        info.presentation_version = plan.presentation_version;
        info.presentation_config = plan.presentation_config;
        info.md_compat = plan.md_compat;
        info.enabled = plan.enabled;
        info.pre_virtualized = plan.pre_virtualized;
        info.alternative = plan.v1 && toc.presentations_v1[i].b_alternative;
        info.name.clear();
        info.targets.clear();
        if (info.alternative && plan.presentation_substream) {
            if (const auto it = names.find(*plan.presentation_substream); it != names.end()) {
                info.name = it->second.name();
                info.targets = it->second.targets();
            }
        }
        info.language = detail::presentation_language(plan);
        if (plan.v1) {
            info.substream_groups = toc.presentations_v1[i].group_refs;
        } else {
            info.substream_groups.clear();
        }
        info.members.resize(plan.members.size());
        for (std::size_t m = 0; m < plan.members.size(); ++m) {
            const detail::Member& from = plan.members[m];
            PresentationMember& to = info.members[m];
            to.substream = from.substream;
            to.role = detail::public_role(from.role);
            to.group = from.group;
            to.content_classifier = from.content_classifier >= 0
                                        ? std::optional<int>{from.content_classifier}
                                        : std::nullopt;
            to.language = from.language;
            speakers_into(from.ch_mode, from.backs, from.tops, to.speakers);
            to.sample_rate_hz = toc.sample_rate_hz * from.rate_multiplier;
        }
        const std::optional<std::size_t> anchor = detail::anchor_member(plan);
        speakers_into(anchor ? plan.members[*anchor].ch_mode : -1,
                      anchor ? plan.members[*anchor].backs : true,
                      anchor ? plan.members[*anchor].tops : 3, info.speakers);
        info.sample_rate_hz =
            anchor ? toc.sample_rate_hz * plan.members[*anchor].rate_multiplier : 0;
        info.decodable = plan.decodable;
        info.selectable = detail::selectable(plan, level);
    }
}

void Decoder::Impl::report_metadata() {
    const Capture& capture = frame_capture;
    if (capture.plan == nullptr) {
        return;
    }
    const detail::PresentationPlan& plan = *capture.plan;
    PresentationMetadata& out = metadata;
    if (out.presentation != plan.index) {
        out = PresentationMetadata{};
        out.presentation = plan.index;
    }
    // Real-time data belongs to the frame that sends it (Part 2 clause 4.8.5.5), unlike the rest.
    out.loudness.real_time_correction_db.reset();
    const auto downmix = [&out](const std::optional<detail::StereoDmxCoeff>& coeff,
                                const std::optional<int>& loro, const std::optional<int>& ltrt) {
        if (coeff) {
            report_downmix(*coeff, out.downmix ? *out.downmix : out.downmix.emplace());
        }
        if (out.downmix) {
            if (const std::optional<double> db2 = correction_db2(loro)) {
                out.downmix->loro_correction_db2 = db2;
            }
            if (const std::optional<double> db2 = correction_db2(ltrt)) {
                out.downmix->ltrt_correction_db2 = db2;
            }
        }
    };
    // As decode() takes them: from the presentation substream where the
    // presentation has one, and otherwise from the metadata() of the
    // substream Part 2 Table 16 names.
    const std::size_t anchor = detail::anchor_member(plan).value_or(0);
    const detail::DrcState* drc_state = nullptr;
    bool drc_read = false;
    if (capture.presentation_read && plan.presentation_substream) {
        const PresentationSubstream& p = capture.presentation;
        out.loudness.dialnorm_dbfs = -0.25 * static_cast<double>(p.dialnorm_bits);
        if (p.further_loudness_info) {
            report_loudness(*p.further_loudness_info, out.loudness);
        }
        downmix(p.custom_dmx_data.stereo_dmx_coeff, p.loud_corr.loro_dmx_loud_corr,
                p.loud_corr.ltrt_dmx_loud_corr);
        if (const auto it = presentation.find(*plan.presentation_substream);
            it != presentation.end()) {
            drc_state = &it->second.drc;
        }
        drc_read = true;
    } else if (!plan.v1 && anchor < capture.audio.size()) {
        const CapturedAudio& levels = capture.audio[dialnorm_member(plan, anchor)];
        if (levels.read) {
            const detail::BasicMetadata& basic = levels.content.metadata.basic;
            if (basic.dialnorm_bits) {
                out.loudness.dialnorm_dbfs = -0.25 * static_cast<double>(*basic.dialnorm_bits);
            }
            if (basic.further_loudness_info) {
                report_loudness(*basic.further_loudness_info, out.loudness);
            }
            if (basic.stereo_dmx_coeff) {
                downmix(basic.stereo_dmx_coeff, basic.stereo_dmx_coeff->loro_dmx_loud_corr,
                        basic.stereo_dmx_coeff->ltrt_dmx_loud_corr);
            }
            if (const auto it = audio.find(levels.state_key); it != audio.end()) {
                drc_state = &it->second.metadata.drc;
            }
            drc_read = true;
        }
    }
    // DRC's configuration and dialogue enhancement's are what the states
    // hold: the last I-frame's, which an I-frame without one clears.
    if (drc_read) {
        if (drc_state != nullptr && drc_state->config_valid) {
            DrcInfo& drc = out.drc ? *out.drc : out.drc.emplace();
            report_drc(drc_state->config, drc);
            drc.applied_mode = config.output.output_level_dbfs
                                   ? detail::drc_mode_for(drc_state->config, config.output.drc,
                                                          *config.output.output_level_dbfs,
                                                          config.output.headphones)
                                   : std::nullopt;
        } else {
            out.drc.reset();
        }
    }
    if (anchor < capture.audio.size() && capture.audio[anchor].read) {
        const auto it = audio.find(capture.audio[anchor].state_key);
        if (it != audio.end() && it->second.metadata.de.config_valid) {
            const detail::DeConfig& de = it->second.metadata.de.config;
            DialogueEnhancementInfo& info = out.dialogue_enhancement
                                                ? *out.dialogue_enhancement
                                                : out.dialogue_enhancement.emplace();
            info.method = de.de_method;
            info.left = (de.de_channel_config & 4) != 0;
            info.right = (de.de_channel_config & 2) != 0;
            info.centre = (de.de_channel_config & 1) != 0;
            info.max_gain_db = 3.0 * static_cast<double>(de.de_max_gain + 1);
        } else {
            out.dialogue_enhancement.reset();
        }
    }
}

bool Decoder::Impl::assemble_unit(int fraction, iclforge::ac4::RawFrame& unit) {
    // Every frame of the unit has the first's number of substreams: Part 2 clause 5.1.3 gives
    // each successive raw_ac4_frame() "the same number n_substreams of substream fragments".
    const iclforge::ac4::RawFrame& first = fragments.front().frame;
    const std::size_t count = first.substreams.size();
    unit_bytes.clear();
    unit.substreams.assign(count, {});
    for (std::size_t index = 0; index < count; ++index) {
        iclforge::ac4::Substream& joined = unit.substreams[index];
        joined.offset = unit_bytes.size();
        joined.is_audio = first.substreams[index].is_audio;
        for (std::size_t member = 0; member < fragments_used; ++member) {
            const Fragment& fragment = fragments[member];
            if (fragment.frame.substreams.size() != count) {
                return false;
            }
            const iclforge::ac4::Substream& part = fragment.frame.substreams[index];
            const std::span<const std::byte> bytes(fragment.bytes);
            unit_bytes.insert(unit_bytes.end(),
                              bytes.begin() + static_cast<std::ptrdiff_t>(part.offset),
                              bytes.begin() + static_cast<std::ptrdiff_t>(part.offset + part.size));
        }
        joined.size = unit_bytes.size() - joined.offset;
    }
    // The unit is a frame of the codec's own rate (Table 18), numbered by its codec frame: its
    // first transmission frame's counter over the fraction. Those counters step by `fraction`
    // from one unit to the next, so this steps by one; the 0 a splicer writes stays 0
    // (libs/ac4/ERRATA.md, "The efficient high frame rate mode").
    unit.toc = first.toc;
    unit.toc.frame_rate_index =
        detail::audio_frame_rate_index(first.toc.frame_rate_index, fraction);
    unit.toc.sequence_counter = fragments.front().counter / fraction;
    for (PresentationInfoV1& info : unit.toc.presentations_v1) {
        if (info.frame_rate_fraction == fraction) {
            info.frame_rate_fraction = 1;
        }
    }
    unit.toc.substream_sizes.clear();
    for (const iclforge::ac4::Substream& joined : unit.substreams) {
        unit.toc.substream_sizes.push_back(static_cast<int>(joined.size));
    }
    return unit.toc.frame_rate_index >= 0;
}

Decoder::Impl::Collected Decoder::Impl::collect(std::span<const std::byte> raw_ac4_frame) {
    Collected out;
    out.bytes = raw_ac4_frame;
    out.frame = iclforge::ac4::parse_raw_frame(raw_ac4_frame);
    int counter = 0;
    int fraction = 1;
    bool damaged = false;
    if (!out.frame) {
        // A frame that cannot be read, inside a unit being assembled, is one of its fragments
        // lost: the unit is lost when its last frame comes, and the damaged frame is taken to
        // have the next counter, as read() takes it for any other frame.
        if (fragments_used == 0 || !previous_sequence_counter) {
            return out;
        }
        counter = *previous_sequence_counter == 1020 ? 1 : *previous_sequence_counter + 1;
        fraction = fragment_fraction;
        damaged = true;
    } else {
        const Toc& toc = out.frame->toc;
        if (std::ranges::none_of(toc.presentations_v1, [](const PresentationInfoV1& info) {
                return info.frame_rate_fraction != 1;
            })) {
            fragments_used = 0;
            fragments_missing = 0;
            return out;  // the usual frame
        }
        // The presentation the decoder takes decides the fraction. select() takes only
        // presentations it can decode, so it is asked on the table of contents as the unit will
        // have it, and the presentation it chooses is looked up in the one sent.
        Toc normalised = toc;
        for (PresentationInfoV1& info : normalised.presentations_v1) {
            info.frame_rate_fraction = 1;
        }
        const std::optional<std::size_t> selected =
            detail::select(normalised, config.presentation, config.level, plans);
        fraction = selected && *selected < toc.presentations_v1.size()
                       ? toc.presentations_v1[*selected].frame_rate_fraction
                       : 1;
        if (fraction == 1) {
            fragments_used = 0;
            fragments_missing = 0;
            return out;  // read() refuses what it cannot select, naming the mode
        }
        counter = toc.sequence_counter;
    }

    // Part 2 Figure 8, on the transmission frame's sequence_counter c and the fraction f.
    if (!note_sequence_counter(counter)) {
        fragments_used = 0;  // a change of source ends the unit being assembled
        fragments_missing = 0;
    }
    fragment_fraction = fraction;
    out.assembled = true;
    out.kind = Collected::Kind::kPending;
    bool lost = false;
    const bool first_frame = counter % fraction == 0;
    if (first_frame && fragments_used != 0) {
        lost = true;  // the unit before this one did not end
        fragments_used = 0;
        fragments_missing = 0;
    }
    // A frame that is not the first of a unit, with no first frame held, is the tail of a unit
    // the decoder joined part way through, or one a change of source cut: there is nothing to
    // assemble it with, and nothing to conceal.
    const bool orphan = !first_frame && fragments_used == 0;
    if (!damaged && !orphan) {
        if (fragments.size() <= fragments_used) {
            fragments.emplace_back();
        }
        Fragment& slot = fragments[fragments_used++];
        slot.bytes.assign(raw_ac4_frame.begin(), raw_ac4_frame.end());
        slot.frame = std::move(*out.frame);
        slot.counter = counter;
    } else if (damaged) {
        ++fragments_missing;
    }
    const bool last_frame = (counter + 1) % fraction == 0;
    if (last_frame) {
        iclforge::ac4::RawFrame unit;
        const bool had_first = fragments_used != 0;
        const bool whole = fragments_missing == 0 &&
                           fragments_used == static_cast<std::size_t>(fraction) &&
                           assemble_unit(fraction, unit);
        fragments_used = 0;
        fragments_missing = 0;
        if (whole) {
            out.kind = Collected::Kind::kFrame;
            out.bytes = unit_bytes;
            out.frame = std::move(unit);
            return out;
        }
        lost = lost || had_first || damaged;
    } else if (fragments_used + fragments_missing >= static_cast<std::size_t>(fraction)) {
        lost = true;  // the FIFO is full and the unit has not ended
        fragments_used = 0;
        fragments_missing = 0;
    }
    if (lost) {
        out.kind = Collected::Kind::kLost;
    }
    return out;
}

bool Decoder::Impl::start_ahead(std::span<const std::byte> next) {
    Executor* const executor = config.executor;
    if (next.empty() || executor == nullptr || executor->lanes() < 2 ||
        static_cast<bool>(config.syntax)) {
        return false;
    }
    // An ordinary frame, which continues the stream: a change of source or a unit of the
    // efficient high frame rate mode (whose fragments collect() holds and whose plans it makes)
    // is read where it is taken.
    auto raw = iclforge::ac4::parse_raw_frame(next);
    if (!raw) {
        return false;
    }
    const Toc& toc = raw->toc;
    if (std::ranges::any_of(toc.presentations_v1, [](const PresentationInfoV1& info) {
            return info.frame_rate_fraction != 1;
        })) {
        return false;
    }
    if (previous_sequence_counter) {
        const int previous = *previous_sequence_counter;
        const int counter = toc.sequence_counter;
        if (!(counter == previous + 1 || (counter == 1 && previous == 1020) ||
              (counter != 0 && previous == 0))) {
            return false;
        }
    }
    ahead.ready = false;
    ahead.report.reset();
    ahead.bytes.assign(next.begin(), next.end());
    ahead.frame = std::move(raw);
    ahead.previous = previous_sequence_counter;
    ahead.level = config.level;
    ahead.launched = true;
    executor->run_async(
        [](void* context, std::size_t, std::size_t) {
            Impl& d = *static_cast<Impl*>(context);
            ReadAhead& a = d.ahead;
            a.report =
                d.parse_frame(a.bytes, a.frame, false, a.capture, a.plans, a.reported, &a.previous);
        },
        this);
    return true;
}

void Decoder::Impl::finish_ahead() {
    if (!ahead.launched) {
        return;
    }
    config.executor->wait_async();
    ahead.launched = false;
    ahead.ready = true;
}

std::optional<std::expected<FrameReport, DecodeError>> Decoder::Impl::take_ahead(
    std::span<const std::byte> raw_ac4_frame) {
    if (!ahead.ready) {
        return std::nullopt;
    }
    ahead.ready = false;
    if (!ahead.report || ahead.bytes.size() != raw_ac4_frame.size() ||
        (!raw_ac4_frame.empty() &&
         std::memcmp(ahead.bytes.data(), raw_ac4_frame.data(), raw_ac4_frame.size()) != 0)) {
        // Not the frame announced: reading it moved on what the stream carries, so the stream
        // is taken to have changed source and the frame given is read as the first of the new.
        ahead.report.reset();
        forget_stream();
        return std::nullopt;
    }
    // What collect() does for an ordinary frame, and read()'s own note of its counter.
    fragments_used = 0;
    fragments_missing = 0;
    previous_sequence_counter = ahead.previous;
    std::swap(frame_capture, ahead.capture);
    std::swap(plans, ahead.plans);
    std::expected<FrameReport, DecodeError> report = std::move(*ahead.report);
    ahead.report.reset();
    if (report) {
        report_presentations(ahead.frame->toc, ahead.level);
        report_metadata();
    }
    return report;
}

std::expected<bool, DecodeError> Decoder::Impl::decode_into(
    std::span<const std::byte> raw_ac4_frame, DecodedFrame& frame,
    std::span<const std::byte> next) {
    Impl& d = *this;
    d.refusal = {};
    std::optional<std::expected<FrameReport, DecodeError>> taken = d.take_ahead(raw_ac4_frame);
    if (!taken) {
        Collected collected = d.collect(raw_ac4_frame);
        if (collected.kind == Collected::Kind::kPending) {
            return false;  // a fragment: the unit is not whole yet
        }
        if (collected.kind == Collected::Kind::kLost) {
            d.refusal = "a unit of the efficient high frame rate mode that did not arrive whole";
            if (d.converter_phase) {
                d.converter_phase = (*d.converter_phase + 1) % 5;
            }
            return d.conceal_or(DecodeError::kInvalidStream, frame);
        }
        taken = d.read(collected.bytes, std::move(collected.frame), collected.assembled);
    }
    auto report = std::move(*taken);
    if (!report) {
        d.refusal = describe(report.error());
        // read() took the frame to be the one the stream expected; its phase
        // follows the last frame's.
        if (d.converter_phase) {
            d.converter_phase = (*d.converter_phase + 1) % 5;
        }
        return d.conceal_or(report.error(), frame);
    }
    // Part 2 clause 5.11: phi_t is sequence_counter modulo 5, but where a
    // splicer wrote 0 it goes on from the frame before, and it is 0 for a
    // first frame of 0.
    // What follows is everything after the syntax: the reconstruction of the
    // presentation's channels, whose kernels carry markers of their own.
    ICLFORGE_ZONE_SCOPED_N("ac4_reconstruct");
    const int counter = report->sequence_counter;
    const int phase = counter != 0 ? counter % 5 : (d.converter_phase ? (*d.converter_phase + 1) % 5 : 0);
    d.converter_phase = phase;
    const Capture& capture = d.frame_capture;
    if (capture.plan == nullptr) {
        // Where a substream is one this decoder does not decode yet (an
        // immersive element or objects, say), that is why no presentation can
        // be selected, and its reason says so; a substream nothing names is
        // not the reason.
        const auto unsupported =
            std::ranges::find_if(report->substreams, [](const SubstreamReport& s) {
                return s.refused == DecodeError::kUnsupported &&
                       s.refused_reason != kUnnamedSubstream;
            });
        d.refusal = unsupported != report->substreams.end() ? unsupported->refused_reason
                                                            : std::string_view{"no presentation this decoder can select"};
        return d.conceal_or(DecodeError::kUnsupported, frame);
    }
    const detail::PresentationPlan& plan = *capture.plan;
    const std::optional<std::size_t> channel_anchor = detail::anchor_member(plan);
    const std::size_t anchor = channel_anchor.value_or(0);
    // The presentation needs every one of its substreams: one refused, or
    // missing, is the frame's failure.
    for (const CapturedAudio& member : capture.audio) {
        const auto it = std::ranges::find(report->substreams, member.index, &SubstreamReport::index);
        if (it != report->substreams.end() && it->refused) {
            d.refusal = it->refused_reason;
            if (*it->refused == DecodeError::kMissingIFrame && d.concealment_source() == nullptr) {
                // Nothing comes out for this frame, so the signal before it
                // is dropped rather than resumed a gap later.
                d.forget_signal();
                return false;
            }
            return d.conceal_or(*it->refused, frame);
        }
        if (!member.read) {
            d.refusal = "the substream to decode is not in the frame";
            return d.conceal_or(DecodeError::kInvalidStream, frame);
        }
    }
    const CapturedAudio& main = capture.audio[anchor];
    frame.concealed.reset();
    // Part 1 Table 89: a substream at 96 or 192 kHz is decoded at its own rate.
    frame.sample_rate_hz = (main.context.fs_index == 0 ? 44100 : 48000) *
                           (main.context.sf_multiplier ? 2 << *main.context.sf_multiplier : 1);
    const auto is_object = [&plan](std::size_t m) {
        return plan.members[m].coding != detail::Coding::kChannel;
    };
    frame.sequence_counter = report->sequence_counter;
    frame.presentation = plan.index;
    frame.presentation_id = plan.presentation_id;
    // Dialnorm and DRC come from the presentation substream where the
    // presentation has one, and otherwise from the metadata() of the
    // substream Part 2 Table 16 names (clauses 4.8.5.2 and 4.8.6).
    detail::FrameInputs inputs{.sequence_counter = report->sequence_counter,
                               .converter_phase = phase,
                               .new_source = d.new_source,
                               .output = d.config.output,
                               .drc = {},
                               .de = {},
                               .downmix = {},
                               .decoding = d.config.decoding,
                               .executor = d.config.executor};
    std::optional<double> dialnorm;
    const detail::DrcState* drc_state = nullptr;
    const detail::DrcFrame* drc_frame = nullptr;
    if (capture.presentation_read && plan.presentation_substream) {
        dialnorm = -0.25 * static_cast<double>(capture.presentation.dialnorm_bits);
        drc_state = &d.presentation[*plan.presentation_substream].drc;
        drc_frame = &capture.presentation.drc;
    } else {
        const CapturedAudio& levels = capture.audio[dialnorm_member(plan, anchor)];
        const detail::Metadata& sent = levels.content.metadata;
        if (sent.basic.dialnorm_bits) {
            dialnorm = -0.25 * static_cast<double>(*sent.basic.dialnorm_bits);
        }
        if (sent.drc) {
            drc_state = &d.audio[levels.state_key].metadata.drc;
            drc_frame = &*sent.drc;
        }
    }
    inputs.drc = detail::drc_frame_values(d.config.output, dialnorm, drc_state, drc_frame);
    // What the OAMD substreams have sent up to this frame, which the next frame's syntax writes to.
    d.object_groups.clear();
    for (std::size_t m = 0; m < capture.audio.size(); ++m) {
        if (const Impl::OamdGroupState* const group =
                is_object(m) ? d.group_of(capture.audio[m]) : nullptr) {
            d.object_groups.emplace_back(m, *group);
        }
    }
    // The next frame's syntax, read on the executor's other lane while this frame is
    // reconstructed (D14i). Everything this frame takes from what the stream carries is in
    // `inputs`, `capture`, `plan`, d.object_groups and the substreams' own state by now, and in the
    // mixing states, which no syntax writes. Concealment reads the rest, so that a frame that ends
    // in it joins the other lane first.
    struct AheadJoin {
        Impl& d;
        bool active = false;
        void finish() {
            if (std::exchange(active, false)) {
                d.finish_ahead();
            }
        }
        ~AheadJoin() { finish(); }
    } join{d};
    if (!next.empty()) {
        join.active = d.start_ahead(next);
    }
    const auto conceal = [&](DecodeError error) {
        join.finish();
        return d.conceal_or(error, frame);
    };
    // The presentation's object audio substreams, each decoded apart.
    const detail::PresentationTarget* const target = d.active_target(plan, channel_anchor);
    frame.object_common.reset();
    d.last_objects.clear();
    d.isf_used = 0;
    d.objects_used = 0;
    d.object_samples = 0;
    for (std::size_t m = 0; m < capture.audio.size(); ++m) {
        if (!is_object(m)) {
            continue;
        }
        // Told to place no objects, the decoder leaves a substream of them undecoded, unless it
        // carries an intermediate spatial format, which is rendered into the channels here.
        if (d.config.skip_objects) {
            const CapturedAudio& skipped = capture.audio[m];
            const IsfPlace isf =
                d.config.decoding == DecodingMode::kFull ? skipped.isf_full : skipped.isf_core;
            if (isf.count == 0) {
                continue;
            }
        }
        const auto sent = std::ranges::find(d.object_groups, m,
                                            &std::pair<std::size_t, Impl::OamdGroupState>::first);
        const Impl::OamdGroupState* const group =
            sent != d.object_groups.end() ? &sent->second : nullptr;
        if (const detail::ParseResult decoded =
                d.decode_objects(capture.audio[m], inputs, detail::use_of(target, m), group, frame);
            !decoded) {
            d.refusal = decoded.error().reason;
            return conceal(decoded.error().error);
        }
        d.last_objects.push_back(capture.audio[m].state_key);
        d.latency = d.pcm[capture.audio[m].state_key].output_delay_samples();
    }
    frame.objects.resize(d.objects_used);
    if (!channel_anchor && d.config.skip_objects && d.isf_used == 0) {
        // A presentation of object audio alone, which this decoder was told to leave undecoded:
        // there is nothing in it to play.
        d.refusal = "a presentation of object audio alone, which this decoder is set not to decode";
        return conceal(DecodeError::kUnsupported);
    }
    if (!channel_anchor) {
        // A presentation of object audio alone: no channels, but an
        // intermediate spatial format's.
        frame.channels.clear();
        frame.speakers.clear();
        if (const detail::ParseResult rendered = d.render_isf(frame); !rendered) {
            d.refusal = rendered.error().reason;
            return conceal(rendered.error().error);
        }
        frame.samples = d.object_samples;
        d.last_key.reset();
        d.last_members.clear();
        d.last_rate = frame.sample_rate_hz;
        d.last_presentation = plan.index;
        d.last_presentation_id = plan.presentation_id;
        d.new_source = false;
        d.output_samples += static_cast<std::int64_t>(d.object_samples);
        std::erase_if(d.pcm, [&d](const auto& entry) { return !d.keeps(entry.first); });
        return true;
    }
    inputs.de = detail::de_frame_values(main.content.metadata.dialog_enhancement,
                                        d.config.decoding == DecodingMode::kCore);
    inputs.downmix =
        detail::downmix_values(capture.presentation_read ? &capture.presentation : nullptr, main.content.metadata);
    inputs.downmix.device = d.config.output.target_device;
    inputs.mix = d.mix_values(plan, anchor, dialnorm);
    // The presentation's other substreams, each as far as the QMF domain,
    // after its own dialogue enhancement; the dialogue enhancement substream
    // is the waveform of the main substream's hybrid method.
    d.sources.clear();
    std::optional<detail::MixSource> dialogue;
    for (std::size_t m = 0; m < capture.audio.size(); ++m) {
        if (m == anchor || is_object(m)) {
            continue;
        }
        const CapturedAudio& member = capture.audio[m];
        detail::FrameInputs member_inputs{.sequence_counter = report->sequence_counter,
                                          .converter_phase = phase,
                                          .new_source = d.new_source,
                                          .output = d.config.output,
                                          .drc = {}};
        member_inputs.executor = d.config.executor;
        member_inputs.de = detail::de_frame_values(member.content.metadata.dialog_enhancement,
                                                   d.config.decoding == DecodingMode::kCore);
        member_inputs.decoding = d.config.decoding;
        member_inputs.qmf_only = true;
        // The capture is this frame's alone (read() clears it), and nothing after decode()
        // reads a track of it.
        member_inputs.release_tracks = &d.frame_capture.audio[m].content.element.tracks;
        detail::SubstreamPcm& member_pcm = d.pcm[member.state_key];
        if (const detail::ParseResult decoded =
                member_pcm.decode(member.context, member.content, member_inputs, d.scratch_channels,
                                  d.scratch_speakers);
            !decoded) {
            d.refusal = decoded.error().reason;
            return conceal(decoded.error().error);
        }
        const detail::MixSource out = member_pcm.qmf_output(member.state_key);
        if (plan.members[m].role == Role::kDialogueEnhancement) {
            dialogue = dialogue.value_or(out);
        } else {
            d.sources.push_back(out);
        }
    }
    inputs.sources = d.sources;
    inputs.dialogue = dialogue;
    inputs.release_tracks = &d.frame_capture.audio[anchor].content.element.tracks;
    const detail::ParseResult decoded =
        d.pcm[main.state_key].decode(main.context, main.content, inputs, frame.channels, frame.speakers);
    if (!decoded) {
        d.refusal = decoded.error().reason;
        return conceal(decoded.error().error);
    }
    if (const detail::ParseResult rendered = d.render_isf(frame); !rendered) {
        d.refusal = rendered.error().reason;
        return conceal(rendered.error().error);
    }
    frame.samples = frame.channels.empty() ? 0 : frame.channels.front().size();
    d.latency = d.pcm[main.state_key].output_delay_samples();
    d.last_key = main.state_key;
    d.last_members.clear();
    for (std::size_t m = 0; m < capture.audio.size(); ++m) {
        if (m != anchor && !is_object(m)) {
            d.last_members.push_back({.key = capture.audio[m].state_key, .role = plan.members[m].role});
        }
    }
    d.output_samples +=
        frame.channels.empty() ? 0 : static_cast<std::int64_t>(frame.channels.front().size());
    d.last_rate = frame.sample_rate_hz;
    d.last_presentation = plan.index;
    d.last_presentation_id = plan.presentation_id;
    d.new_source = false;
    // A substream the presentation no longer takes drops its signal.
    std::erase_if(d.pcm, [&d](const auto& entry) { return !d.keeps(entry.first); });
    return true;
}

std::expected<FrameReport, DecodeError> Decoder::Impl::read(
    std::span<const std::byte> raw_ac4_frame,
    std::expected<iclforge::ac4::RawFrame, iclforge::ac4::Error> frame, bool assembled) {
    auto report = parse_frame(raw_ac4_frame, frame, assembled, frame_capture, plans, reported);
    if (report) {
        report_presentations(frame->toc, config.level);
        report_metadata();
    }
    return report;
}

std::expected<FrameReport, DecodeError> Decoder::Impl::parse_frame(
    std::span<const std::byte> raw_ac4_frame,
    std::expected<iclforge::ac4::RawFrame, iclforge::ac4::Error>& frame, bool assembled,
    Capture& capture_out, std::vector<detail::PresentationPlan>& plans_out,
    std::vector<std::uint8_t>& reported_scratch, std::optional<int>* ahead_counter) {
    ICLFORGE_ZONE_SCOPED_N("ac4_parse");
    Capture* const capture = &capture_out;
    if (!frame) {
        // The frame is taken to be the one the stream expected next, so that
        // one damaged frame is not a change of source. After a splice mark
        // any counter but 0 continues, and still does.
        if (previous_sequence_counter && *previous_sequence_counter != 0) {
            previous_sequence_counter =
                *previous_sequence_counter == 1020 ? 1 : *previous_sequence_counter + 1;
        }
        return std::unexpected(DecodeError::kInvalidToc);
    }
    apply_observed_stereo_rule(frame->toc);
    const Toc& toc = frame->toc;
    capture->plan = nullptr;
    capture->audio.clear();
    capture->oamd.clear();
    capture->presentation_read = false;
    if (const std::optional<std::size_t> selected =
            detail::select(toc, config.presentation, config.level, plans_out)) {
        capture->plan = &plans_out[*selected];
        for (const detail::Member& member : capture->plan->members) {
            capture->audio.emplace_back().index = member.substream;
        }
    }

    if (!assembled) {
        if (ahead_counter != nullptr) {
            *ahead_counter = toc.sequence_counter;
        } else {
            note_sequence_counter(toc.sequence_counter);
        }
    }

    FrameReport report;
    report.sequence_counter = toc.sequence_counter;
    report.b_iframe_global = toc.b_iframe_global;

    std::map<int, Assignment> assignments;
    // Part 2 clause 5.1.3: collect() assembled the fragments of a presentation in the efficient
    // high frame rate mode into a unit whose presentations have a fraction of 1. A frame that
    // still has a presentation above 1 here is one collect() found no presentation to select in:
    // its substreams are fragments, and reading a fragment as a whole substream would report a
    // legal stream as a damaged one, so each is refused by name before anything claims it.
    const bool fragmented =
        std::ranges::any_of(toc.presentations_v1, [](const PresentationInfoV1& info) {
            return info.frame_rate_fraction != 1;
        });
    if (fragmented) {
        for (std::size_t index = 0; index < frame->substreams.size(); ++index) {
            refuse(assignments, static_cast<int>(index), DecodeError::kUnsupported,
                   "a frame of the efficient high frame rate mode, whose substreams are fragments");
        }
    }
    if (toc.bitstream_version >= 2) {
        assign_v1(toc, assignments);
    } else {
        assign_v0(toc, assignments);
    }

    // Owner substreams whose ac4_hsf_ext_substream_info() names a distinct,
    // still-unclaimed substream, on a channel that actually reports
    // sf_multiplier (Table 89 gives no HSF extension table for plain
    // 48 kHz, so a link without it - and a self-reference, since
    // assign_v1()/assign_v0() never set hsf_ext_index for one - is left for
    // the general handling below, which reads the channel plainly and
    // refuses the orphaned extension). Resolved together, in whichever order
    // this map holds them: the owner's own asf_section_data() needs
    // max_sfb_ext_hsf, a value only the extension's own bits carry, before
    // either can be fully read (ERRATA.md).
    std::vector<int> resolved;
    std::set<int> claimed_ext;
    for (auto& [index, assignment] : assignments) {
        if (assignment.kind != SubstreamReport::Kind::kAudio || !assignment.hsf_ext_index ||
            !assignment.audio.sf_multiplier || *assignment.hsf_ext_index == index) {
            continue;
        }
        const int ext_index = *assignment.hsf_ext_index;
        const auto ext_it = assignments.find(ext_index);
        if (ext_it == assignments.end() || ext_it->second.kind != SubstreamReport::Kind::kHsfExt ||
            !claimed_ext.insert(ext_index).second) {
            continue;
        }

        SubstreamReport owner_report;
        owner_report.index = index;
        owner_report.kind = SubstreamReport::Kind::kAudio;
        SubstreamReport ext_report;
        ext_report.index = ext_index;
        ext_report.kind = SubstreamReport::Kind::kHsfExt;
        resolved.push_back(index);
        resolved.push_back(ext_index);

        const bool owner_in_range = index >= 0 && static_cast<std::size_t>(index) < frame->substreams.size();
        const bool ext_in_range = ext_index >= 0 && static_cast<std::size_t>(ext_index) < frame->substreams.size();
        if (!owner_in_range || !ext_in_range) {
            owner_report.refused = DecodeError::kInvalidStream;
            owner_report.refused_reason = "a substream index outside the substream index table";
            ext_report.refused = DecodeError::kInvalidStream;
            ext_report.refused_reason = "a substream index outside the substream index table";
            report.substreams.push_back(owner_report);
            report.substreams.push_back(ext_report);
            continue;
        }
        const Substream& owner_loc = frame->substreams[static_cast<std::size_t>(index)];
        const Substream& ext_loc = frame->substreams[static_cast<std::size_t>(ext_index)];
        owner_report.size_bits = owner_loc.size * 8U;
        ext_report.size_bits = ext_loc.size * 8U;
        if (owner_loc.offset + owner_loc.size > raw_ac4_frame.size() ||
            ext_loc.offset + ext_loc.size > raw_ac4_frame.size()) {
            owner_report.refused = DecodeError::kTruncated;
            owner_report.refused_reason = "the substream runs past the end of the frame";
            ext_report.refused = DecodeError::kTruncated;
            ext_report.refused_reason = "the substream runs past the end of the frame";
            report.substreams.push_back(owner_report);
            report.substreams.push_back(ext_report);
            continue;
        }

        BitReader owner_reader(raw_ac4_frame.subspan(owner_loc.offset, owner_loc.size), index,
                               sink_of(config.syntax));
        BitReader ext_reader(raw_ac4_frame.subspan(ext_loc.offset, ext_loc.size), ext_index,
                             sink_of(config.syntax));
        AudioSubstreamState& state = audio[assignment.state_key];
        if (!state.carries(assignment.audio)) {
            state = AudioSubstreamState{};
            state.carry(assignment.audio);
        }
        // A parsed audio substream is about 6 kB; read() keeps it on the heap, as it does
        // for the one below, so that the frame stays under the 16 kB of stack PREfast allows.
        // A substream decode() takes is read straight into its capture, whose content nothing
        // reads until `read` says it was read whole, so that only one is held.
        CapturedAudio* const wanted = capture->wants(index);
        const std::unique_ptr<AudioSubstream> parsed_storage =
            wanted == nullptr ? std::make_unique<AudioSubstream>() : nullptr;
        AudioSubstream& parsed = wanted != nullptr ? wanted->content : *parsed_storage;
        const ParseResult owner_result =
            detail::parse_audio_substream(owner_reader, assignment.audio, state, parsed, &ext_reader);
        owner_report.bits_read = owner_reader.bit_position();
        if (owner_result && parsed.metadata.b_emdf_payloads_substream) {
            owner_report.emdf_payloads = emdf_payload_reports(parsed.metadata.emdf_payloads);
        }
        if (!owner_result) {
            owner_report.refused = owner_result.error().error;
            owner_report.refused_reason = owner_result.error().reason;
            ext_report.refused = DecodeError::kUnsupported;
            ext_report.refused_reason = "its owning channel substream could not be read";
            ext_report.bits_read = ext_reader.bit_position();
            forget_content(wanted);
        } else {
            ParseResult ext_result;
            for (detail::Track& track : parsed.element.tracks) {
                if (!track.hsf) {
                    // A track of the speech frontend has no extension lines.
                    track.hsf = std::make_unique<detail::HsfSfData>();
                }
                const int groups =
                    parsed.element.infos[static_cast<std::size_t>(track.info)].psy.num_window_groups;
                ext_result = detail::parse_sf_hsf_data(ext_reader, groups, track.data, *track.hsf);
                if (!ext_result) {
                    break;
                }
            }
            if (ext_result) {
                ext_reader.align();
                ext_result = detail::check(ext_reader);
            }
            ext_report.bits_read = ext_reader.bit_position();
            if (!ext_result) {
                ext_report.refused = ext_result.error().error;
                ext_report.refused_reason = ext_result.error().reason;
                forget_content(wanted);
            } else if (wanted != nullptr) {
                wanted->state_key = assignment.state_key;
                wanted->context = assignment.audio;
                wanted->read = true;
            }
        }
        report.substreams.push_back(owner_report);
        report.substreams.push_back(ext_report);
    }
    for (const int index : resolved) {
        assignments.erase(index);
    }

    // Two passes: the OAMD substreams first, whose timing the object audio
    // substreams of their groups take (libs/ac4/ERRATA.md, "Which
    // oamd_timing_data() applies"), then the rest in index order.
    for (const bool oamd_pass : {true, false}) {
        for (auto& [index, assignment] : assignments) {
            if ((assignment.kind == SubstreamReport::Kind::kOamd) != oamd_pass) {
                continue;
            }
            SubstreamReport substream;
            substream.index = index;
            substream.kind = assignment.kind;
            if (index < 0 || static_cast<std::size_t>(index) >= frame->substreams.size()) {
                substream.refused = DecodeError::kInvalidStream;
                substream.refused_reason = "a substream index outside the substream index table";
                report.substreams.push_back(substream);
                continue;
            }
            if (assignment.refusal) {
                substream.refused = assignment.refusal->error;
                substream.refused_reason = assignment.refusal->reason;
                report.substreams.push_back(substream);
                continue;
            }
            const Substream& located = frame->substreams[static_cast<std::size_t>(index)];
            substream.size_bits = located.size * 8U;
            if (located.offset + located.size > raw_ac4_frame.size()) {
                substream.refused = DecodeError::kTruncated;
                substream.refused_reason = "the substream runs past the end of the frame";
                report.substreams.push_back(substream);
                continue;
            }
            BitReader reader(raw_ac4_frame.subspan(located.offset, located.size), index,
                             sink_of(config.syntax));
            ParseResult result;
            switch (assignment.kind) {
                case SubstreamReport::Kind::kAudio: {
                    // What one substream carries from frame to frame belongs to
                    // its channel mode and substream syntax version; a change of
                    // either starts it afresh. The slot is the series' first
                    // index, which is this substream's own outside a frame-rate-
                    // multiplied series (assign_instances()).
                    AudioSubstreamState& state = audio[assignment.state_key];
                    if (!state.carries(assignment.audio)) {
                        state = AudioSubstreamState{};
                        state.carry(assignment.audio);
                    }
                    // An object audio substream's objects, and the num_obj_info_blocks
                    // its group's OAMD substream sent last, which it takes where it
                    // sends no timing of its own.
                    std::optional<detail::ObjectAudioContext> objects = assignment.objects;
                    if (objects && assignment.oamd_key) {
                        if (const auto group = oamd.find(*assignment.oamd_key);
                            group != oamd.end() && group->second.timing) {
                            objects->group_blocks = group->second.timing->num_obj_info_blocks;
                        }
                    }
                    // Into the capture where decode() takes the substream, as above.
                    CapturedAudio* const wanted = capture->wants(index);
                    const std::unique_ptr<AudioSubstream> parsed_storage =
                        wanted == nullptr ? std::make_unique<AudioSubstream>() : nullptr;
                    AudioSubstream& parsed = wanted != nullptr ? wanted->content : *parsed_storage;
                    result = detail::parse_audio_substream(reader, assignment.audio, state, parsed,
                                                           nullptr, objects ? &*objects : nullptr);
                    if (!result) {
                        forget_content(wanted);
                    } else if (parsed.metadata.b_emdf_payloads_substream) {
                        substream.emdf_payloads =
                            emdf_payload_reports(parsed.metadata.emdf_payloads);
                    }
                    if (CapturedAudio* const captured = result ? wanted : nullptr) {
                        captured->state_key = assignment.state_key;
                        captured->context = assignment.audio;
                        captured->read = true;
                        captured->essences_full = assignment.essences_full;
                        captured->essences_core = assignment.essences_core;
                        captured->isf_full = assignment.isf_full;
                        captured->isf_core = assignment.isf_core;
                        captured->object_common = assignment.object_common;
                        captured->group_offset = assignment.group_offset;
                        captured->oamd_key = assignment.oamd_key;
                    }
                    break;
                }
                case SubstreamReport::Kind::kOamd: {
                    detail::OamdSubstreamContext ctx = *assignment.oamd;
                    OamdGroupState& group = oamd[*assignment.oamd_key];
                    if (group.timing) {
                        ctx.carried_blocks = group.timing->num_obj_info_blocks;
                    }
                    detail::OamdSubstream parsed;
                    result = detail::parse_oamd_substream(reader, ctx, parsed);
                    if (result) {
                        // What the substream sent holds until it sends another.
                        if (parsed.timing) {
                            group.timing = parsed.timing;
                        }
                        if (parsed.common) {
                            group.common = parsed.common;
                            substream.oamd_common_data = parsed.common->data;
                        }
                        capture->oamd.push_back({.key = index, .content = std::move(parsed)});
                    }
                    break;
                }
                case SubstreamReport::Kind::kPresentation: {
                    PresentationSubstream parsed;
                    result = detail::parse_presentation_substream(reader, *assignment.presentation,
                                                                  presentation[index], parsed);
                    // An alternative presentation's name, whole or in chunks,
                    // one a frame (Part 2 clause 6.3.3.1.4).
                    if (result && assignment.presentation->b_alternative) {
                        detail::PresentationName& name = names[index];
                        if (parsed.b_name_present) {
                            name.add(parsed.presentation_name);
                        } else {
                            name.none();
                        }
                        name.set_targets(parsed.targets);
                    }
                    if (result && capture->plan != nullptr &&
                        capture->plan->presentation_substream == index) {
                        capture->presentation = std::move(parsed);
                        capture->presentation_read = true;
                    }
                    break;
                }
                case SubstreamReport::Kind::kEmdfPayloads: {
                    detail::EmdfPayloads parsed;
                    result = detail::parse_emdf_payloads_substream(reader, parsed);
                    if (result) {
                        substream.emdf_payloads = emdf_payload_reports(parsed);
                    }
                    break;
                }
                case SubstreamReport::Kind::kHsfExt:
                    // Reaching this case rather than the combined handling above
                    // means its owning channel substream either does not exist,
                    // has no sf_multiplier, or is this same substream (a
                    // self-reference) - see the loop above.
                    result = detail::fail(
                        DecodeError::kUnsupported,
                        "no active HSF extension was read alongside its owning channel substream");
                    break;
                default:
                    break;
            }
            substream.bits_read = reader.bit_position();
            if (!result) {
                substream.refused = result.error().error;
                substream.refused_reason = result.error().reason;
            }
            report.substreams.push_back(substream);
        }
    }
    // A substream no element this decoder reads names - an HSF extension no
    // ac4_hsf_ext_substream_info() points at, or one only a skipped
    // presentation_config_ext_info() names - is reported too, unread: without
    // a name the syntax to read it with is unknown.
    reported_scratch.assign(frame->substreams.size(), 0);
    for (const SubstreamReport& substream : report.substreams) {
        if (substream.index >= 0 &&
            static_cast<std::size_t>(substream.index) < reported_scratch.size()) {
            reported_scratch[static_cast<std::size_t>(substream.index)] = 1;
        }
    }
    for (std::size_t index = 0; index < frame->substreams.size(); ++index) {
        if (reported_scratch[index] != 0) {
            continue;
        }
        SubstreamReport substream;
        substream.index = static_cast<int>(index);
        substream.kind = SubstreamReport::Kind::kOther;
        substream.size_bits = frame->substreams[index].size * 8U;
        substream.refused = DecodeError::kUnsupported;
        substream.refused_reason = kUnnamedSubstream;
        report.substreams.push_back(substream);
    }
    // Put in order of index by sorting positions and moving each report once. Sorting the
    // reports themselves gives GCC 14's -O3 heap sort (the manylinux wheel build) a false
    // maybe-uninitialized on the vectors inside a moved-from oamd_common_data.
    std::vector<std::size_t> order(report.substreams.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::sort(order, {}, [&report](std::size_t i) { return report.substreams[i].index; });
    std::vector<SubstreamReport> in_order;
    in_order.reserve(order.size());
    for (const std::size_t i : order) {
        in_order.push_back(std::move(report.substreams[i]));
    }
    report.substreams = std::move(in_order);
    return report;
}

}  // namespace iclforge::ac4
