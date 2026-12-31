#pragma once

// TrueHD Atmos for the interfaces that give it to other languages: an encoder of the object layer
// with the placements a caller sets while it encodes, cut into the stream's metadata frames, and
// the metadata of a decoded access unit read back. iclforge::truehd carries the payload as
// bytes and iclforge::objects builds and parses it; neither knows the other, so this joins them, as
// apps/forge/cli/src/commands/truehd_atmos_encode.cpp and truehd_objects.cpp do for the command
// line. Header only: the C API, the Python module and the browser modules each compile it in.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/objects/oamd.hpp"
#include "iclforge/objects/placement.hpp"
#include "iclforge/truehd/encoder/encoder.hpp"
#include "iclforge/truehd/encoder/layout.hpp"
#include "iclforge/truehd/io/access_unit.hpp"
#include "iclforge/truehd/io/evolution.hpp"

namespace iclforge_c::truehd_objects {

// Where the dynamic objects are over a stream, by the sample they were placed at.
class Timeline {
   public:
    Timeline(int dynamic_objects, bool lfe)
        : program_{.dynamic_only = true, .lfe = lfe, .dynamic_objects = dynamic_objects} {
        steps_[0].resize(static_cast<std::size_t>(dynamic_objects));
    }

    [[nodiscard]] std::size_t dynamic_objects() const noexcept {
        return static_cast<std::size_t>(program_.dynamic_objects);
    }

    // The placements from the next sample on. False, with nothing changed, for another count than
    // the programme's or a value the metadata cannot carry.
    [[nodiscard]] bool place(std::span<const iclforge::objects::oba::ObjectPlacement> placements) {
        if (placements.size() != dynamic_objects() ||
            !std::ranges::all_of(placements, [](const auto& p) {
                return std::isfinite(p.position.x) && std::isfinite(p.position.y) &&
                       std::isfinite(p.position.z) && std::isfinite(p.gain) && p.gain >= 0.0 &&
                       p.lfe_send == 0.0;
            })) {
            return false;
        }
        std::vector<iclforge::objects::oba::DynamicObject> objects;
        objects.reserve(placements.size());
        for (const auto& p : placements) {
            objects.push_back(object_of(p));
        }
        steps_[position_] = std::move(objects);
        return true;
    }

    // `frames` samples a channel were taken, and `coded` of the stream's are in access units.
    void advance(std::uint64_t frames, std::uint64_t coded) {
        position_ += frames;
        // The step in force at `coded` is still wanted; the ones before it are not.
        const auto next = steps_.upper_bound(coded);
        if (next != steps_.begin()) {
            steps_.erase(steps_.begin(), std::prev(next));
        }
    }

    // The next sample starts a new stream, with the objects where they are now.
    void restart() {
        auto last = std::move(std::prev(steps_.end())->second);
        steps_.clear();
        steps_[0] = std::move(last);
        position_ = 0;
    }

    // The evolution frame of metadata frame `frame`, which starts `offset` samples into its unit.
    [[nodiscard]] std::vector<std::byte> evolution_frame(std::uint64_t frame, int offset) const {
        namespace oba = iclforge::objects::oba;
        namespace th = iclforge::truehd;
        const auto after = steps_.upper_bound(frame * std::uint64_t{th::kOamdFrameSamples});
        const auto& objects = after == steps_.begin() ? after->second : std::prev(after)->second;
        const th::OamdOffset split = th::split_oamd_offset(offset);
        const oba::ObjectUpdate update{.sample_offset = split.sample_offset,
                                       .block_offset_factor = split.block_offset_factor,
                                       .ramp_duration = th::kOamdFrameSamples,
                                       .objects = objects};
        return th::layout_evolution_frame(static_cast<int>(th::kEvolutionPayloadOamd),
                                          oba::build_payload_updates(program_, {&update, 1}));
    }

   private:
    [[nodiscard]] static iclforge::objects::oba::DynamicObject object_of(
        const iclforge::objects::oba::ObjectPlacement& p) {
        iclforge::objects::oba::DynamicObject out;
        out.position = p.position;
        out.gain_db = p.gain > 0.0 ? 20.0 * std::log10(p.gain) : 0.0;
        out.active = p.gain > 0.0;
        out.size = p.size;
        out.snap = p.snap;
        out.zone = p.zone;
        out.enable_elevation = p.enable_elevation;
        out.divergence = p.divergence;
        out.screen_reference = p.screen_reference;
        out.screen_factor = p.screen_factor;
        out.depth_factor = p.depth_factor;
        return out;
    }

    iclforge::objects::oba::Program program_;
    std::map<std::uint64_t, std::vector<iclforge::objects::oba::DynamicObject>> steps_;
    std::uint64_t position_ = 0;
};

// An EncoderConfig::extra_data that writes `timeline`. An access unit holds 40 samples at 48 kHz.
[[nodiscard]] inline iclforge::truehd::ExtraDataSource extra_data_of(
    std::shared_ptr<const Timeline> timeline, std::uint32_t sample_rate) {
    return iclforge::truehd::oamd_extra_data(
        [timeline = std::move(timeline)](std::uint64_t frame, int offset) {
            return timeline->evolution_frame(frame, offset);
        },
        40 * static_cast<int>(sample_rate / 48000U));
}

// The object layer a caller asks for, in the ranges the interfaces give their fields.
struct AtmosOptions {
    int channels = 12;  // the channels of the object substream, the LFE included
    bool lfe = true;    // the first of them is the LFE
    iclforge::truehd::ObjectLayout layout = iclforge::truehd::ObjectLayout::kIndependent;
    int dialogue_norm = 0;
    int mix_level = 0;
    bool emit_object_metadata = true;
    int max_shape_bits = 0;
};

// Why the encoder cannot be asked for `options`, or an empty view: the values its narrower fields
// would not show it.
[[nodiscard]] inline std::string_view problem_of(const AtmosOptions& options) {
    if (options.channels < (options.lfe ? 2 : 1) || options.channels > 16) {
        return "1 to 16 object channels are written, and at least one of them is not the LFE";
    }
    if (options.dialogue_norm < 0 || options.dialogue_norm > 31) {
        return "the dialogue norm of the objects must be 0 to 31";
    }
    if (options.mix_level < 0 || options.mix_level > 63) {
        return "the mix level of the objects must be 0 to 63";
    }
    return {};
}

// `config` with the object layer of `options`, which has no problem_of().
[[nodiscard]] inline iclforge::truehd::EncoderConfig with_atmos(
    iclforge::truehd::EncoderConfig config, const std::optional<AtmosOptions>& options) {
    if (options) {
        iclforge::truehd::AtmosConfig& atmos = config.atmos.emplace();
        atmos.object_channels = options->channels;
        atmos.object_layout = options->layout;
        if (options->max_shape_bits != 0) {
            atmos.object_rate_mode = iclforge::truehd::RateMode::kShape;
            atmos.object_max_shape_bits = options->max_shape_bits;
        }
        atmos.object_meaning.dyn_object_only = true;
        atmos.object_meaning.lfe_present = options->lfe;
        atmos.object_meaning.sixteench_dialogue_norm =
            static_cast<std::uint8_t>(options->dialogue_norm);
        atmos.object_meaning.sixteench_mix_level = static_cast<std::uint8_t>(options->mix_level);
    }
    return config;
}

// Why StreamEncoder::create() refuses the two, or an empty view.
[[nodiscard]] inline std::string_view refusal_reason(const iclforge::truehd::EncoderConfig& config,
                                                     const std::optional<AtmosOptions>& options) {
    if (options) {
        if (const std::string_view problem = problem_of(*options); !problem.empty()) {
            return problem;
        }
    }
    return iclforge::truehd::Encoder::refusal_reason(with_atmos(config, options));
}

// iclforge::truehd::Encoder, and the placements of the objects when it writes their metadata.
class StreamEncoder {
   public:
    using Units = std::expected<std::vector<iclforge::truehd::EncodedAccessUnit>,
                                iclforge::truehd::EncodeError>;

    [[nodiscard]] static std::expected<StreamEncoder, iclforge::truehd::EncodeError> create(
        const iclforge::truehd::EncoderConfig& config, const std::optional<AtmosOptions>& options) {
        namespace th = iclforge::truehd;
        if (options) {
            if (const std::string_view problem = problem_of(*options); !problem.empty()) {
                return std::unexpected(th::EncodeError{.kind = th::EncodeErrorKind::kInvalidConfig,
                                                       .detail = problem});
            }
        }
        th::EncoderConfig full = with_atmos(config, options);
        // Checked before the extra data source is made, which divides by what the sample rate says.
        if (!th::Encoder::refusal_reason(full).empty()) {
            return std::unexpected(th::Encoder::create(full).error());
        }
        std::shared_ptr<Timeline> timeline;
        if (options && options->emit_object_metadata) {
            timeline = std::make_shared<Timeline>(options->channels - (options->lfe ? 1 : 0),
                                                  options->lfe);
            full.extra_data = extra_data_of(timeline, full.sample_rate);
        }
        auto encoder = th::Encoder::create(full);
        if (!encoder) {
            return std::unexpected(encoder.error());
        }
        int channels = config.channels;
        if (options) {
            channels = options->channels +
                       (options->layout == th::ObjectLayout::kBedMatrices ? 0 : config.channels);
        }
        return StreamEncoder(std::move(*encoder), channels, std::move(timeline));
    }

    // The values in a frame of the input: the channels, and the objects after them.
    [[nodiscard]] int input_channels() const noexcept { return channels_; }

    // The objects that place() takes; 0 when the encoder writes no metadata of them.
    [[nodiscard]] std::size_t dynamic_objects() const noexcept {
        return timeline_ ? timeline_->dynamic_objects() : 0;
    }

    // As Timeline::place(), and false when the encoder writes no metadata.
    [[nodiscard]] bool place(std::span<const iclforge::objects::oba::ObjectPlacement> placements) {
        return timeline_ && timeline_->place(placements);
    }

    [[nodiscard]] Units encode(std::span<const std::int32_t> pcm) {
        auto units = encoder_.encode(pcm);
        if (units && timeline_) {
            coded_units_ += units->size();
            timeline_->advance(
                pcm.size() / static_cast<std::size_t>(channels_),
                coded_units_ * static_cast<std::uint64_t>(encoder_.samples_per_access_unit()));
        }
        return units;
    }

    [[nodiscard]] Units flush() {
        auto units = encoder_.flush();
        if (units && timeline_) {
            coded_units_ = 0;
            timeline_->restart();
        }
        return units;
    }

    [[nodiscard]] const iclforge::truehd::Encoder& encoder() const noexcept { return encoder_; }

   private:
    StreamEncoder(iclforge::truehd::Encoder encoder, int channels,
                  std::shared_ptr<Timeline> timeline)
        : encoder_(std::move(encoder)), channels_(channels), timeline_(std::move(timeline)) {}

    iclforge::truehd::Encoder encoder_;
    int channels_;
    // Shared with the encoder's extra data source; null when no metadata is written.
    std::shared_ptr<Timeline> timeline_;
    std::uint64_t coded_units_ = 0;  // the access units of this stream so far
};

// One update of a unit's metadata, its sample counted from the unit's first.
struct Update {
    std::uint64_t sample = 0;
    int ramp = 0;
    std::vector<iclforge::objects::oba::DynamicObject> objects;
};

struct Metadata {
    // The channels of substream 3 before the first dynamic object, and the names of the ones the
    // metadata names (empty for a bed assignment with no labels).
    int bed_channels = 0;
    std::vector<iclforge::objects::oba::BedLabel> bed_labels;
    int dynamic_objects = 0;
    std::vector<Update> updates;
};

// The object audio metadata in a unit's extra data, or nothing when there is none that reads.
[[nodiscard]] inline std::optional<Metadata> read_metadata(std::span<const std::byte> extra_data) {
    namespace oba = iclforge::objects::oba;
    namespace th = iclforge::truehd;
    if (extra_data.empty()) {
        return std::nullopt;
    }
    const auto extra = th::read_extra_data(extra_data);
    if (!extra) {
        return std::nullopt;
    }
    const th::EvolutionRead evolution = th::read_evolution(*extra);
    const th::EvolutionPayload* payload =
        evolution.container ? evolution.container->find(th::kEvolutionPayloadOamd) : nullptr;
    if (payload == nullptr) {
        return std::nullopt;
    }
    auto decoded = oba::parse_payload(payload->bytes);
    if (!decoded) {
        return std::nullopt;
    }
    Metadata out;
    const oba::Program& program = decoded->program;
    out.bed_channels = oba::bed_channel_count(program) + oba::isf_object_count(program.isf_idx);
    if (program.dynamic_only) {
        if (program.lfe) {
            out.bed_labels.push_back(oba::BedLabel::kLfe);
        }
    } else if (program.nonstd_bed == 0 && program.extra_beds.empty() &&
               program.extra_bed_channels == 0) {
        out.bed_labels = oba::bed_labels(program.bed);
    }
    out.dynamic_objects = program.dynamic_objects;
    // TS 103 420 clause 5.5.6: the update's own sample offset, which parse_payload keeps on its
    // first block, then 32 samples to each unit of a block's offset factor.
    const std::uint64_t start =
        payload->config.sample_offset.value_or(0) +
        static_cast<std::uint64_t>(
            decoded->blocks.empty() ? 0 : std::max(decoded->blocks.front().sample_offset, 0));
    out.updates.reserve(decoded->blocks.size());
    for (oba::UpdateBlock& block : decoded->blocks) {
        out.updates.push_back(Update{.sample = start + std::uint64_t{th::kOamdOffsetStep} *
                                                           static_cast<std::uint64_t>(std::max(
                                                               block.block_offset_factor, 0)),
                                     .ramp = block.ramp_duration,
                                     .objects = std::move(block.objects)});
    }
    return out;
}

}  // namespace iclforge_c::truehd_objects
