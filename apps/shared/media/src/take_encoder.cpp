#include "take_encoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include "iclforge/ac3/core/eac3_tables.hpp"
#include "iclforge/ac3/core/types.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/encoder/plan.hpp"
#include "iclforge/ac3/encoder/silent_frame.hpp"
#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge/ac4/io/carriage.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/containers/iec61937/iec61937.hpp"
#include "iclforge/containers/mp4/dash.hpp"
#include "iclforge/containers/mp4/mp4.hpp"

namespace iclforge::inline v1::apps {

namespace plan = iclforge::ac3::plan;

std::optional<iclforge::ac3::meta::ProfileId> profile_id_of(const iclforge::ac3::meta::Profile& p) {
    for (const auto id :
         {iclforge::ac3::meta::ProfileId::kFilmStandard, iclforge::ac3::meta::ProfileId::kFilmLight,
          iclforge::ac3::meta::ProfileId::kMusicStandard,
          iclforge::ac3::meta::ProfileId::kMusicLight, iclforge::ac3::meta::ProfileId::kSpeech}) {
        const iclforge::ac3::meta::Profile q = iclforge::ac3::meta::profile(id);
        if (p.null_low_db == q.null_low_db && p.null_high_db == q.null_high_db &&
            p.boost_ratio == q.boost_ratio && p.max_boost_db == q.max_boost_db &&
            p.early_cut_ratio == q.early_cut_ratio && p.early_cut_end_db == q.early_cut_end_db &&
            p.cut_ratio == q.cut_ratio && p.max_cut_db == q.max_cut_db &&
            p.attack_ms == q.attack_ms && p.release_ms == q.release_ms) {
            return id;
        }
    }
    return std::nullopt;
}

iclforge::ac4::DrcProfile ac4_profile_of(iclforge::ac3::meta::ProfileId id) {
    switch (id) {
        case iclforge::ac3::meta::ProfileId::kFilmStandard:
            return iclforge::ac4::DrcProfile::kFilmStandard;
        case iclforge::ac3::meta::ProfileId::kFilmLight:
            break;
        case iclforge::ac3::meta::ProfileId::kMusicStandard:
            return iclforge::ac4::DrcProfile::kMusicStandard;
        case iclforge::ac3::meta::ProfileId::kMusicLight:
            return iclforge::ac4::DrcProfile::kMusicLight;
        case iclforge::ac3::meta::ProfileId::kSpeech:
            return iclforge::ac4::DrcProfile::kSpeech;
    }
    return iclforge::ac4::DrcProfile::kFilmLight;
}

iclforge::ac4::EncoderConfig ac4_config_for(const plan::Plan& p) {
    iclforge::ac4::EncoderConfig config;
    config.channels = static_cast<int>(plan::coded_channels(plan::resolve(p)).size());
    config.sample_rate_hz = static_cast<int>(iclforge::ac3::sample_rate_hz(p.sample_rate));
    config.bitrate_kbps = static_cast<int>(p.bitrate_kbps);
    config.dialnorm_db = -static_cast<double>(p.meta.dialnorm);
    if (p.meta.drc.has_value()) {
        if (const auto id = profile_id_of(*p.meta.drc)) {
            iclforge::ac4::DrcConfig drc;
            drc.profile = ac4_profile_of(*id);
            config.drc = drc;
        }
    }
    return config;
}

TakeEncoder::TakeEncoder() = default;
TakeEncoder::~TakeEncoder() = default;
TakeEncoder::TakeEncoder(TakeEncoder&&) noexcept = default;
TakeEncoder& TakeEncoder::operator=(TakeEncoder&&) noexcept = default;

namespace {

// Where AC-4's encoder takes a coded channel (iclforge::ac4::EncoderConfig::channels):
// L, R, C, the LFE, Ls, Rs.
int ac4_input_rank(iclforge::ac3::eac3::chanmap::Location location) {
    using L = iclforge::ac3::eac3::chanmap::Location;
    switch (location) {
        case L::kLeft:
            return 0;
        case L::kRight:
            return 1;
        case L::kCentre:
            return 2;
        case L::kLfe:
            return 3;
        case L::kLeftSurround:
            return 4;
        case L::kRightSurround:
            return 5;
        default:
            return 99;
    }
}

}  // namespace

std::string TakeEncoder::open(const plan::Plan& p,
                              const std::optional<iclforge::ac4::EncoderConfig>& ac4) {
    ac3_.reset();
    eac3_.reset();
    ac4_.reset();
    coded_channels_ = 0;
    ac4_max_frame_bytes_ = 0;
    switch (p.codec) {
        case plan::Codec::kAc3:
            // Heap-allocated: FrameEncoder carries several KB of MDCT
            // scratch/history state (PREfast's C6262).
            ac3_ = std::make_unique<iclforge::ac3::FrameEncoder>(plan::ac3_config(p));
            coded_channels_ = static_cast<std::size_t>(ac3_->channel_count());
            return {};
        case plan::Codec::kEac3: {
            const auto config = plan::eac3_config(p);
            eac3_ = std::make_unique<iclforge::ac3::eac3::AccessUnitEncoder>(config);
            coded_channels_ = static_cast<std::size_t>(eac3_->channel_count());
            // AccessUnitEncoder refuses a configuration by building no
            // substreams; build_silent_access_unit() makes the same checks
            // and names the one that failed.
            if (coded_channels_ == 0) {
                const auto check = iclforge::ac3::eac3::build_silent_access_unit(config);
                return fmt::format("the encoder cannot express this configuration: {}",
                                   check.has_value() ? std::string_view{"no substreams were built"}
                                                     : iclforge::ac3::describe(check.error()));
            }
            return {};
        }
        case plan::Codec::kAc4: {
            const auto coded = plan::coded_channels(plan::resolve(p));
            ac4_order_.resize(coded.size());
            std::iota(ac4_order_.begin(), ac4_order_.end(), std::size_t{0});
            std::ranges::stable_sort(
                ac4_order_, {}, [&](std::size_t c) { return ac4_input_rank(coded[c].location); });
            iclforge::ac4::EncoderConfig config = ac4.value_or(ac4_config_for(p));
            config.channels = static_cast<int>(coded.size());
            config.sample_rate_hz = static_cast<int>(iclforge::ac3::sample_rate_hz(p.sample_rate));
            config.bitrate_kbps = static_cast<int>(p.bitrate_kbps);
            if (std::string why = open_ac4(config); !why.empty()) {
                return why;
            }
            ac4_views_.resize(coded.size());
            coded_channels_ = coded.size();
            return {};
        }
    }
    return "a codec outside the plan's";
}

std::string TakeEncoder::open_ac4(const iclforge::ac4::EncoderConfig& config) {
    auto encoder = iclforge::ac4::Encoder::create(config);
    if (!encoder.has_value()) {
        return fmt::format("the AC-4 encoder refuses {}",
                           iclforge::ac4::Encoder::refusal_reason(config));
    }
    ac4_ = std::make_unique<iclforge::ac4::Encoder>(std::move(*encoder));
    // The largest sync frame: the rate's share of the longest frame
    // (a frame at 29.97 fps is a sample longer every other time), its
    // head with frame_size's escape, and its CRC.
    const auto timing = iclforge::ac4::media_timing(ac4_->toc());
    const double seconds = timing.has_value() ? static_cast<double>(timing->sample_delta) /
                                                    static_cast<double>(timing->timescale)
                                              : 2048.0 / static_cast<double>(config.sample_rate_hz);
    ac4_max_frame_bytes_ =
        static_cast<std::size_t>(
            std::ceil(static_cast<double>(config.bitrate_kbps) * 125.0 * seconds * 1.001)) +
        9;
    return {};
}

namespace {

// A session takes its positions as they come, from a room view or from the network, and the encoder
// refuses what TS 103 190-2 cannot code. The nearest that it can: a place inside the room, and a
// gain from +15 to -49 dB or silence.
iclforge::ac4::ObjectProperties codable_properties(
    const iclforge::objects::oba::ObjectPlacement& placement) {
    constexpr double kMaxGainDb = 15.0;
    constexpr double kMinGainDb = -49.0;
    // The comparison is false for a NaN, which goes to `low`.
    const auto inside = [](double value, double low, double high) {
        return value > low ? std::min(value, high) : low;
    };
    iclforge::objects::oba::ObjectPlacement held = placement;
    held.position = {.x = inside(placement.position.x, 0.0, 1.0),
                     .y = inside(placement.position.y, 0.0, 1.0),
                     .z = inside(placement.position.z, -1.0, 1.0)};
    iclforge::ac4::ObjectProperties out = ac4_object_properties(held);
    out.gain_db = out.gain_db >= kMinGainDb ? std::min(out.gain_db, kMaxGainDb)
                                            : -std::numeric_limits<double>::infinity();
    return out;
}

}  // namespace

std::string TakeEncoder::open_objects(
    const Ac4ObjectsParams& params, const std::vector<bool>& lfe,
    std::span<const iclforge::objects::oba::ObjectPlacement> initial) {
    ac3_.reset();
    eac3_.reset();
    ac4_.reset();
    coded_channels_ = 0;
    object_samples_ = 0;
    if (std::string why = open_ac4(ac4_objects_config(params, lfe, initial)); !why.empty()) {
        return why;
    }
    coded_channels_ = initial.size();
    return {};
}

std::optional<std::int64_t> TakeEncoder::object_update_due(std::size_t samples) const {
    // The first frame boundary at or after the next sample.
    const std::int64_t start = (object_samples_ + kAc4ObjectFrameSamples - 1) /
                               kAc4ObjectFrameSamples * kAc4ObjectFrameSamples;
    if (start >= object_samples_ + static_cast<std::int64_t>(samples)) {
        return std::nullopt;
    }
    return start + kAc4ObjectFrameSamples;
}

std::expected<std::vector<TakeEncoder::Unit>, std::string> TakeEncoder::encode_objects(
    std::span<const std::span<const float>> objects,
    std::span<const iclforge::objects::oba::ObjectPlacement> placements) {
    if (!ac4_ || objects.size() != coded_channels_) {
        return std::unexpected(std::string{"no object encoder is open for these objects"});
    }
    const std::size_t samples = objects.empty() ? 0 : objects.front().size();
    object_updates_.clear();
    if (const auto end = object_update_due(samples)) {
        for (std::size_t i = 0; i < placements.size(); ++i) {
            object_updates_.push_back({.object = static_cast<int>(i),
                                       // Counted from this block's first sample.
                                       .sample = *end - kAc4ObjectFrameSamples - object_samples_,
                                       .ramp_samples = static_cast<int>(kAc4ObjectFrameSamples),
                                       .properties = codable_properties(placements[i])});
        }
    }
    auto frames = ac4_->encode(objects, object_updates_);
    if (!frames.has_value()) {
        return std::unexpected(
            fmt::format("the AC-4 encoder: {}", iclforge::ac4::describe(frames.error())));
    }
    object_samples_ += static_cast<std::int64_t>(samples);
    return ac4_units(*frames);
}

std::vector<TakeEncoder::Unit> TakeEncoder::ac4_units(
    const std::vector<iclforge::ac4::EncodedFrame>& frames) const {
    std::vector<Unit> out;
    out.reserve(frames.size());
    for (const iclforge::ac4::EncodedFrame& frame : frames) {
        out.push_back(Unit{.bytes = iclforge::ac4::sync_frame(frame.raw_ac4_frame, true),
                           .sync = frame.iframe});
    }
    return out;
}

std::expected<std::vector<TakeEncoder::Unit>, std::string> TakeEncoder::encode(
    std::span<const std::span<const float>> coded, std::size_t samples) {
    std::vector<Unit> out;
    if (ac4_) {
        for (std::size_t k = 0; k < ac4_order_.size(); ++k) {
            ac4_views_[k] = coded[ac4_order_[k]].first(samples);
        }
        auto frames = ac4_->encode(ac4_views_);
        if (!frames.has_value()) {
            return std::unexpected(
                fmt::format("the AC-4 encoder: {}", iclforge::ac4::describe(frames.error())));
        }
        return ac4_units(*frames);
    }
    if (eac3_) {
        auto unit = eac3_->encode_access_unit(coded);
        if (!unit.has_value()) {
            return std::unexpected(fmt::format("the encoder cannot express this configuration: {}",
                                               iclforge::ac3::describe(unit.error())));
        }
        out.push_back(Unit{.bytes = std::move(unit->bytes), .sync = true});
        return out;
    }
    if (ac3_) {
        auto frame = ac3_->encode_frame(coded);
        if (!frame.has_value()) {
            return std::unexpected(fmt::format("the encoder cannot express this configuration: {}",
                                               iclforge::ac3::describe(frame.error())));
        }
        out.push_back(Unit{.bytes = std::move(*frame), .sync = true});
        return out;
    }
    return std::unexpected(std::string{"no encoder is open"});
}

std::expected<std::vector<TakeEncoder::Unit>, std::string> TakeEncoder::flush() {
    if (!ac4_) {
        return std::vector<Unit>{};
    }
    auto frames = ac4_->flush();
    if (!frames.has_value()) {
        return std::unexpected(
            fmt::format("the AC-4 encoder: {}", iclforge::ac4::describe(frames.error())));
    }
    return ac4_units(*frames);
}

const iclforge::ac4::Toc* TakeEncoder::ac4_toc() const {
    return ac4_ ? &ac4_->toc() : nullptr;
}

RecordingSink::Ac4Carriage ac4_carriage(const TakeEncoder& encoder) {
    const iclforge::ac4::Toc& toc = *encoder.ac4_toc();
    RecordingSink::Ac4Carriage ac4;
    // A PES timestamp's step. The 1000/1001 rates' frames alternate in
    // length, which a fixed step cannot follow; the encoder writes frame
    // rate index 13 unless asked otherwise, whose frames do not.
    ac4.samples_per_frame = iclforge::ac4::samples_per_frame(toc).value_or(2048);
    // IEC 61937-14's smallest burst type that carries the rate's largest
    // frame, as run_spdif chooses it for a finished stream; no carrier where
    // none does.
    ac4.carrier_rate_hz = 0;
    const int fs_index = toc.sample_rate_hz == 44100 ? 0 : 1;
    if (const auto type = iclforge::containers::iec61937::ac4_burst_type_for(
            encoder.ac4_max_frame_bytes(), fs_index, toc.frame_rate_index)) {
        if (const auto timing = iclforge::containers::iec61937::ac4_burst_timing(
                *type, fs_index, toc.frame_rate_index)) {
            const bool hbr16 = *type == iclforge::containers::iec61937::BurstDataType::kAc4Hbr16;
            ac4.burst_type = *type;
            ac4.carrier_rate_hz = hbr16 ? timing->link_rate_hz / 4 : timing->link_rate_hz;
            ac4.carrier_channels = hbr16 ? 8 : 2;
        }
    }
    // TS 103 190-2 Annexes E, G and H: the 'ac-4' sample entry, Table E.1's
    // time scale, Table H.1's brands, and the manifests' values for the
    // presentation with the widest compatibility, as fmp4 writes them.
    if (const auto timing = iclforge::ac4::media_timing(toc)) {
        ac4.fmp4.audio = iclforge::containers::mp4::AudioTrack{
            .codec_id = std::string{iclforge::containers::mp4::kCodecAc4},
            .sample_rate = static_cast<std::uint32_t>(toc.sample_rate_hz),
            .channels = 2,  // TS 103 190-2 E.4.5
            .samples_per_frame = timing->sample_delta,
            .codec_config = iclforge::ac4::build_dac4(toc),
            .rfc6381 = iclforge::ac4::rfc6381_codec_string(toc),
            .timescale = timing->timescale};
    }
    ac4.fmp4.brands = {"ca4m", "ca4s"};
    if (const std::optional<int> channels = iclforge::ac4::presentation_channel_count(toc)) {
        ac4.fmp4.hls.channels_attribute = fmt::format("{}", *channels);
    }
    if (const auto configuration = iclforge::ac4::dash_channel_configuration(toc)) {
        ac4.fmp4.dash.channel_configuration = iclforge::containers::mp4::Descriptor{
            .scheme_id_uri = configuration->scheme_id_uri, .value = configuration->value};
    }
    for (const iclforge::ac4::ManifestDescriptor& property :
         iclforge::ac4::dash_supplemental_properties(toc)) {
        ac4.fmp4.dash.supplemental_properties.push_back(iclforge::containers::mp4::Descriptor{
            .scheme_id_uri = property.scheme_id_uri, .value = property.value});
    }
    return ac4;
}

}  // namespace iclforge::apps
