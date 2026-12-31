#include "decoder/pcm/substream_pcm.hpp"

#include "iclforge/base/detail/profiling.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>

#include "core/aspx/hf_generator.hpp"
#include "decoder/pcm/asf_reconstruct.hpp"
#include "decoder/pcm/companding.hpp"
#include "decoder/pcm/immersive.hpp"
#include "decoder/pcm/lanes.hpp"
#include "decoder/pcm/multichannel.hpp"
#include "decoder/pcm/snf_random.hpp"
#include "decoder/pcm/stereo.hpp"
#include "tiered/scalar_traits.hpp"

namespace iclforge::inline v1::ac4::detail {
namespace {

// Table 188, d_pcm by frame_rate_index: 23.976 to 120 fps, then index 13,
// which is 23.4375 fps at 48 kHz and 21.5332 fps at 44.1 kHz and takes 352 at
// both.
constexpr std::array<int, 14> kAlignmentDelay = {288, 288, 352, 96, 96, 960, 960,
                                                 1056, 672, 672, 1312, 864, 864, 352};

// Table 188, d_ctrl by frame_rate_index: how many frames the QMF-domain
// control data waits for its signal.
constexpr std::array<int, 14> kControlDelay = {1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 4, 4, 4, 1};

// The inverse transform as Pseudocodes 60 to 64 print it, with no "factor of
// 2" from the informative example after Table 187, puts full scale at 2^15:
// DEE's streams of a -20 dBFS tone decode to 0.1 * 32 768 within 0.01 dB. The
// QMF domain works at that scale, and the output is scaled to full scale 1.0.
// See libs/ac4/ERRATA.md, "Full scale, and the overlap-add's factor of two".
// At Fixed32 the time and QMF domains are below the double decoder's by
// dsp::tiered::kTimeShift and dsp::tiered::kQmfShift (core/dsp/scalar_traits.hpp),
// where full scale is 2^(15 + the shift).
template <typename R>
[[nodiscard]] constexpr R qmf_full_scale() noexcept {
    if constexpr (dsp::tiered::kFixed<R>) {
        return R::from_raw(std::int32_t{1} << (R::kFractionBits + 15 + dsp::tiered::kQmfShift<R>));
    } else {
        return R(32768);
    }
}
constexpr Real kQmfFullScale = qmf_full_scale<Real>();

// The QMF analysis and synthesis banks together (libs/ac4/tests/core).
constexpr int kQmfPairDelay = 577;

// An output sample, times `gain`, at full scale 1.0. Output far beyond full
// scale comes only from streams that are not audio; at double and float a
// bound keeps the conversion to float defined, and Fixed32 cannot exceed 128.
// At Fixed32 the time domain's full scale is a power of two, which the float
// takes exactly.
template <typename R>
[[maybe_unused]] [[nodiscard]] float time_to_output(R value) noexcept {
    constexpr float kScale = 1.0F / static_cast<float>(std::int32_t{1} << (15 + dsp::tiered::kTimeShift<R>));
    return static_cast<float>(value) * kScale;
}
template <typename R>
[[nodiscard]] float output_sample(R value) noexcept {
    if constexpr (dsp::tiered::kFixed<R>) {
        return time_to_output(value);
    } else {
        constexpr R kFullScale = 32768;
        constexpr R kOutputLimit = R(1e9);
        return static_cast<float>(std::clamp(value / kFullScale, -kOutputLimit, kOutputLimit));
    }
}
template <typename R>
[[nodiscard]] float output_sample(R gain, R value) noexcept {
    if constexpr (dsp::tiered::kFixed<R>) {
        return time_to_output(gain * value);
    } else {
        constexpr R kFullScale = 32768;
        constexpr R kOutputLimit = R(1e9);
        return static_cast<float>(std::clamp(gain * value / kFullScale, -kOutputLimit, kOutputLimit));
    }
}

// Brings each of `tracks` to the largest of their `exponents`, the one a matrix
// that mixes them needs: a track below it is shifted down by the difference. At
// double and float every exponent is 0 and nothing moves.
template <typename R>
void align_exponents(std::span<std::vector<R>* const> tracks, std::span<int* const> exponents) {
    if (tracks.empty()) {
        return;
    }
    int common = *exponents[0];
    for (int* e : exponents) {
        common = std::max(common, *e);
    }
    for (std::size_t t = 0; t < tracks.size(); ++t) {
        if (*exponents[t] == common) {
            continue;
        }
        if constexpr (dsp::tiered::kFixed<R>) {
            const int down = *exponents[t] - common;
            for (R& v : *tracks[t]) {
                v = v.scaled_by_pow2(down);
            }
        }
        *exponents[t] = common;
    }
}

constexpr std::size_t kSubbands = dsp::tiered::kQmfSubbands;
// The slots the downmix gives an output's synthesis at a time: 1 KB of stack at float.
constexpr std::size_t kMixedSlots = 2;

// The most channels an element here has (22.2's 24), and aspx_data elements
// (22.2's eleven).
constexpr std::size_t kMaxChannels = 24;
constexpr std::size_t kMaxUnits = kMaxAspxElements;

[[nodiscard]] std::size_t at(int index) noexcept {
    return static_cast<std::size_t>(index);
}

// Whether an element of `kind` in `mode` applies A-CPL: the Part 1 A-CPL
// modes, and the immersive element's ASPX_ACPL_1 and 2 in full decoding (Part
// 2 clause 4.8.3.14; core decoding applies a gain instead).
[[nodiscard]] bool uses_acpl(ElementKind kind, int mode, DecodingMode decoding) noexcept {
    if (kind == ElementKind::kImmersive) {
        return decoding == DecodingMode::kFull &&
               (mode == immersive_mode::kAspxAcpl1 || mode == immersive_mode::kAspxAcpl2);
    }
    return mode == codec_mode::kAspxAcpl1 || mode == codec_mode::kAspxAcpl2 || mode == codec_mode::kAspxAcpl3;
}

// Whether an element of `kind` in `mode` carries A-SPX data.
[[nodiscard]] bool uses_aspx(ElementKind kind, int mode) noexcept {
    return kind == ElementKind::kImmersive ? mode != immersive_mode::kScpl
                                           : mode != codec_mode::kSimple;
}

// Whether core decoding of an element of `kind` in `mode`, a 9.X.4 mode's, takes its dialogue
// enhancement from Part 2's tool for A-JCC and A-CPL (clauses 5.8.2.1 and 5.8.2.2) rather than
// Part 1's.
[[nodiscard]] bool uses_core_de(ElementKind kind, int mode, DecodingMode decoding,
                                int ch_mode) noexcept {
    return kind == ElementKind::kImmersive && decoding == DecodingMode::kCore &&
           has_fronts(ch_mode) &&
           (mode == immersive_mode::kAspxAcpl2 || mode == immersive_mode::kAspxAjcc);
}

// Pseudocode 19: C_L = 1 - ajcc_dry1f_dq - ajcc_dry2f_dq and C_R = 1 - ajcc_dry3f_dq -
// ajcc_dry4f_dq, which are the left and right front modules' dry1 and dry2, with the modules'
// framing (ajcc_it_lf, ajcc_nps_lf, ajcc_psts_lf and the right's).
[[nodiscard]] DeCoreCoefficients de_coefficients(const AjccFrameValues& values) {
    DeCoreCoefficients out;
    out.num_bands = values.num_bands;
    for (std::size_t module = 0; module < 2; ++module) {
        out.framing[module] = values.framing[module];
        for (std::size_t ps = 0; ps < acpl::kMaxParamSets; ++ps) {
            for (std::size_t pb = 0; pb < static_cast<std::size_t>(values.num_bands); ++pb) {
                const ajcc::ModuleParams p = values.module_params_5fronts(module, ps, pb);
                out.values[module][ps][pb] = 1.0 - p.dry1 - p.dry2;
            }
        }
    }
    return out;
}

// Pseudocode 21: C_L = 0.5 (1 - acpl_alpha5_dq) and C_R = 0.5 (1 - acpl_alpha6_dq), the alpha1 of
// the fifth and sixth acpl_data_1ch(), with their framing.
[[nodiscard]] DeCoreCoefficients de_coefficients(const AcplFrameValues& values) {
    DeCoreCoefficients out;
    for (std::size_t module = 0; module < 2; ++module) {
        const AcplModuleValues& m = values.modules[4 + module];
        out.framing[module] = m.framing;
        out.num_bands = m.num_bands;
        for (std::size_t ps = 0; ps < acpl::kMaxParamSets; ++ps) {
            for (std::size_t pb = 0; pb < acpl::kMaxParamBands; ++pb) {
                out.values[module][ps][pb] = 0.5 * (1.0 - m.alpha[ps][pb]);
            }
        }
    }
    return out;
}

// The chparam_info()s a processed channel data element of `count` tracks
// holds: one for a pair, two for three tracks, four and five for the others.
[[nodiscard]] std::size_t chparams_of(int count) noexcept {
    switch (count) {
        case 2:
            return 1;
        case 3:
            return 2;
        default:
            return static_cast<std::size_t>(count);
    }
}

}  // namespace

int SubstreamPcm::delay_samples() const noexcept {
    if (hsf_multiplier_ > 1) {
        return delay_;  // no QMF banks, and no history of QMF slots
    }
    return delay_ + kQmfPairDelay + hfgen_ * dsp::tiered::kQmfSubbands;
}

int SubstreamPcm::output_delay_samples() const noexcept {
    if (!converter_filter_) {
        return delay_samples();
    }
    const double delay = static_cast<double>(delay_samples()) + converter_filter_->delay();
    return static_cast<int>(std::lround(delay * static_cast<double>(converter_filter_->up()) /
                                        static_cast<double>(converter_filter_->down())));
}

MixSource SubstreamPcm::qmf_output(int key) const noexcept {
    const std::span<const QmfMatrix> matrices = matrices_;
    return MixSource{.key = key,
                     .speakers = speakers_,
                     .matrices = matrices,
                     .side = side_kept_ ? std::span<const QmfMatrix>(side_matrices_) : matrices};
}

void SubstreamPcm::reset() {
    for (Channel& channel : channels_) {
        channel.synthesis.reset();
        std::ranges::fill(channel.delay, Real{});
        channel.analysis.reset();
        std::ranges::fill(channel.own, QmfValue{});
        channel.aspx = AspxChannelState{};
    }
    for (Ghost& ghost : ghosts_) {
        ghost.aspx = AspxChannelState{};
    }
    std::ranges::fill(history_, QmfValue{});
    scpl_mode_.reset();
    for (Output& output : outputs_) {
        output.synthesis.reset();
        if (output.converter) {
            output.converter->reset();
        }
    }
    held_.clear();
    master_.reset();
    if (acpl_) {
        acpl_->reset();
    }
    acpl_history_ = {};
    if (ajcc_) {
        ajcc_->reset();
    }
    ajcc_history_ = {};
    ajoc_.reset();
    ajoc_history_ = {};
    for (Output& output : object_outputs_) {
        output.synthesis.reset();
        if (output.converter) {
            output.converter->reset();
        }
    }
    decoded_mode_.reset();
    applied_mode_.reset();
    converter_phase_.reset();
    de_.reset();
    if (de_core_) {
        de_core_->reset();
    }
    drc_.reset();
    downmix_.reset();
    for (std::optional<dsp::tiered::Resampler<Real>>& converter : hsf_converters_) {
        if (converter) {
            converter->reset();
        }
    }
    hsf_dialnorm_.reset();
    last_spectra_.clear();
    last_lengths_.clear();
    losses_ = 0;
}

int SubstreamPcm::channel_of(Speaker speaker) const noexcept {
    for (std::size_t c = 0; c < speakers_.size(); ++c) {
        if (speakers_[c] == speaker) {
            return static_cast<int>(c);
        }
    }
    return -1;
}

void SubstreamPcm::configure_outputs(const SubstreamContext& ctx, const OutputConfig& output) {
    // The immersive element's source layout, which its presence flags give
    // (Part 2 clauses 6.3.2.7.3 to 6.3.2.7.5), for the renderer.
    std::optional<ImmersiveLayout> layout;
    if (is_immersive(ch_mode_)) {
        layout = ImmersiveLayout{.backs = ctx.b_4_back_channels_present,
                                 .tops = ctx.top_channels_present,
                                 .lfe = ch_mode_ == ch_mode::k7_1_4 || ch_mode_ == ch_mode::k9_1_4,
                                 .screen = has_fronts(ch_mode_),
                                 .decoding = decoding_};
    }
    const bool same_inputs = outputs_valid_ && add_ch_base_ == ctx.add_ch_base && layout_ == layout;
    if (same_inputs && downmix_target_ == output.downmix && mix_lfe_ == output.mix_lfe &&
        pro_logic_ii_ == output.pro_logic_ii) {
        return;
    }
    add_ch_base_ = ctx.add_ch_base;
    downmix_target_ = output.downmix;
    mix_lfe_ = output.mix_lfe;
    pro_logic_ii_ = output.pro_logic_ii;
    layout_ = layout;
    // DRC acts on the decoded channels before the downmix: a new target or
    // LFE choice leaves its dialnorm and smoothing where they were.
    if (!same_inputs) {
        drc_.configure(internal_rate_, slots_, speakers_, add_ch_base_,
                       layout_.has_value() || ch_mode_ == ch_mode::k22_2);
    }
    downmix_.configure(speakers_, add_ch_base_, downmix_target_, mix_lfe_, layout_,
                       pro_logic_ii_);
    outputs_.clear();
    for (std::size_t o = 0; o < downmix_.speakers().size(); ++o) {
        // In place: an Output is 10 KB at double.
        Output& out = outputs_.emplace_back();
        if (converter_filter_) {
            out.converter.emplace(converter_filter_);
        }
    }
    // New converters start their grid at the next frame's phase.
    converter_phase_.reset();
    outputs_valid_ = true;
}

ParseResult SubstreamPcm::configure(const SubstreamContext& ctx, DecodingMode decoding) {
    const std::span<const Speaker> speakers = speakers_of(ctx.ch_mode, decoding);
    if (speakers.empty()) {
        return fail(DecodeError::kUnsupported, "this channel mode is not decoded to PCM yet");
    }
    if (hsf_multiplier_ == 1 && full_length_ == ctx.frame_len_base && ch_mode_ == ctx.ch_mode &&
        frame_rate_index_ == ctx.frame_rate_index && fs_index_ == ctx.fs_index &&
        decoding_ == decoding && coding_ == ctx.coding && static_dmx_ == ctx.b_static_dmx &&
        dmx_signals_ == (ctx.b_static_dmx ? 5 : ctx.n_fullband_dmx) &&
        umx_signals_ == ctx.n_fullband_umx && object_lfe_ == ctx.b_lfe && transforms_.has_value()) {
        return {};
    }
    hsf_multiplier_ = 1;
    hsf_converters_.clear();
    hsf_aligned_.clear();
    hsf_mixed_.clear();
    coding_ = ctx.coding;
    static_dmx_ = ctx.b_static_dmx;
    dmx_signals_ = ctx.b_static_dmx ? 5 : ctx.n_fullband_dmx;
    umx_signals_ = ctx.n_fullband_umx;
    object_lfe_ = ctx.b_lfe;
    ajoc_.reset();
    ajoc_history_ = {};
    object_channels_.clear();
    silent_matrix_.clear();
    object_outputs_.clear();
    transforms_.emplace(ctx.frame_len_base, 1);
    if (!transforms_->valid() || ctx.frame_len_base % dsp::tiered::kQmfSubbands != 0) {
        transforms_.reset();
        return fail(DecodeError::kInvalidStream, "a frame length with no transform");
    }
    full_length_ = ctx.frame_len_base;
    ch_mode_ = ctx.ch_mode;
    frame_rate_index_ = ctx.frame_rate_index;
    fs_index_ = ctx.fs_index;
    decoding_ = decoding;
    delay_ = kAlignmentDelay[static_cast<std::size_t>(ctx.frame_rate_index)];
    control_delay_ = kControlDelay[static_cast<std::size_t>(ctx.frame_rate_index)];
    slots_ = full_length_ / dsp::tiered::kQmfSubbands;
    ts_in_ats_ = aspx::num_ts_in_ats(full_length_);
    hfgen_ = aspx::ts_offset_hfgen(full_length_);
    const int ext_slots = aspx::kTsOffsetHfadj + hfgen_ + slots_;
    speakers_ = speakers;
    // Part 1 clause 6.2.15: 48 kHz from the internal rate.
    const ResamplingRatio ratio = resampling_ratio(ctx.frame_rate_index);
    converter_filter_.reset();
    if (ratio.up != ratio.down) {
        converter_filter_ =
            std::make_shared<const dsp::tiered::BasicResamplerFilter<Real>>(ratio.up, ratio.down);
    }
    channels_.clear();
    for (std::size_t c = 0; c < speakers_.size(); ++c) {
        channels_.emplace_back(full_length_, static_cast<std::size_t>(delay_),
                               at(slots_) * kSubbands);
    }
    time_.clear();
    matrix_space_ = {};
    history_.clear();
    // Core decoding's ASPX_SCPL takes the first channel of four of its six
    // aspx_data elements; the second's state and matrices are kept here.
    ghosts_.clear();
    if (is_immersive(ctx.ch_mode) && decoding == DecodingMode::kCore) {
        ghosts_.resize(kMaxAspxElements);
        for (const AspxUnit& unit : aspx_units(ctx.ch_mode, immersive_mode::kAspxScpl, decoding)) {
            if (unit.first_only) {
                Ghost& ghost = ghosts_[at(unit.index)];
                ghost.ext.assign(at(ext_slots) * kSubbands, QmfValue{});
                ghost.out.assign(at(slots_) * kSubbands, QmfValue{});
            }
        }
    }
    scpl_mode_.reset();
    held_.clear();
    master_.reset();
    // A new configuration starts A-CPL and A-JCC afresh: the stages go, and the
    // first frame that applies one makes it.
    acpl_.reset();
    acpl_history_ = {};
    ajcc_.reset();
    ajcc_history_ = {};
    decoded_mode_.reset();
    applied_mode_.reset();
    converter_phase_.reset();
    de_.configure(slots_, speakers_);
    if (de_core_) {
        de_core_->configure(slots_);
    }
    // The QMF banks run at the internal rate.
    const double base_rate = ctx.fs_index == 0 ? 44100.0 : 48000.0;
    internal_rate_ = base_rate * static_cast<double>(ratio.down) / static_cast<double>(ratio.up);
    // The output stages follow on the frame's first configure_outputs().
    outputs_valid_ = false;
    last_spectra_.clear();
    last_lengths_.clear();
    losses_ = 0;
    return {};
}

// What one frame's A-SPX data would fail on when applied a frame later is
// checked now, before anything moves on: that the element carries the
// aspx_data elements and companding_control() Tables 212 and 213 give its
// codec mode, and each one's tables and interval.
ParseResult SubstreamPcm::check_control(const SubstreamContext& ctx,
                                        const ChannelElement& element) {
    if (!uses_aspx(element.kind, element.codec_mode)) {
        return {};
    }
    const std::vector<AspxUnit> units = aspx_units(ctx.ch_mode, element.codec_mode, decoding_);
    const std::size_t companded = companded_speakers(ctx.ch_mode, element.codec_mode).size();
    const auto pairs = static_cast<std::size_t>(std::ranges::count_if(units, &AspxUnit::pair));
    const std::size_t singles = units.size() - pairs;
    const bool companding = companded != 0;
    if (!element.aspx_config || element.aspx_2ch.size() != pairs || element.aspx_1ch.size() != singles ||
        element.companding.has_value() != companding ||
        (companding && element.companding->num_chan != static_cast<int>(companded))) {
        return fail(DecodeError::kInvalidStream, "a channel element without the A-SPX or companding data of its mode");
    }
    for (const AspxUnit& unit : units) {
        AspxFrame frame{.config = &*element.aspx_config,
                        .xover_subband_offset = 0,
                        .balance = false,
                        .master_reset = false,
                        .base_48k = ctx.fs_index == 1,
                        .num_qmf_timeslots = slots_,
                        .num_ts_in_ats = ts_in_ats_,
                        .ts_offset_hfgen = hfgen_};
        std::array<const AspxChannel*, 2> data{};
        if (unit.pair) {
            const AspxData2ch& two = element.aspx_2ch[at(unit.index)];
            frame.xover_subband_offset = two.xover_subband_offset;
            frame.balance = two.balance;
            data = {&two.channels[0], &two.channels[1]};
        } else {
            const AspxData1ch& one = element.aspx_1ch[at(unit.index)];
            frame.xover_subband_offset = one.xover_subband_offset;
            data[0] = &one.channel;
        }
        if (auto ok = check_aspx(frame,
                                 std::span<const AspxChannel* const>(data).first(unit.pair ? 2 : 1),
                                 aspx_tables_);
            !ok) {
            return ok;
        }
    }
    return {};
}

// Below the crossover and everywhere in SIMPLE mode: the analysis delayed by
// ts_offset_hfgen slots, the history the synthesis works behind (5.7.1).
void SubstreamPcm::pass_through(Channel& channel) const {
    // Towards the front of the same buffer, which std::copy allows.
    const QmfMatrix window = channel.window();
    std::copy(window.begin(), window.end(), channel.out().begin());
    channel.aspx.y_prev_slots = 0;
}

void SubstreamPcm::pass_through() {
    for (Channel& channel : channels_) {
        channel.aspx.y_prev_slots = 0;
    }
    out_in_ext_ = !lane_matrices_;
}

void SubstreamPcm::materialize_out() {
    if (!out_in_ext_) {
        return;
    }
    ICLFORGE_ZONE_SCOPED_N("ac4_materialise");
    // A copy of 16 KB a channel at 2048 samples, each channel's its own: on the second lane too.
    run_lanes(executor_, channels_.size(), [this](std::size_t c, std::size_t) {
        const QmfMatrix window = channels_[c].window();
        std::copy(window.begin(), window.end(), channels_[c].out().begin());
    });
    out_in_ext_ = false;
}

std::size_t SubstreamPcm::history_values() const noexcept {
    return at(aspx::kTsOffsetHfadj + hfgen_) * kSubbands;
}

std::size_t SubstreamPcm::ext_values() const noexcept {
    return history_values() + at(slots_) * kSubbands;
}

bool SubstreamPcm::one_task_each(const Control* control) const {
    if (!direct_outputs_) {
        return false;
    }
    const std::vector<int>& sources = objects_wanted_ ? object_channels_ : output_source_;
    if (std::ranges::any_of(sources, [](int source) { return source < 0; })) {
        return false;
    }
    if (control == nullptr) {
        return true;
    }
    if (control->ajoc ||
        (control->companding && !companded_speakers(ch_mode_, control->codec_mode).empty())) {
        return false;
    }
    if (control->kind == ElementKind::kImmersive) {
        return !control->ajcc;
    }
    return !control->acpl;
}

std::span<Real> SubstreamPcm::channel_time(std::size_t c, std::vector<Real>& time,
                                           std::size_t lane) {
    const std::size_t delay = channels_[c].delay.size();
    time.resize(delay + at(full_length_));
    const std::span<Real> samples = std::span<Real>(time).subspan(delay);
    transform_channel(c, samples, lane == 0 ? nullptr : &lanes_[lane - 1].transform);
    return samples;
}

void SubstreamPcm::front_end(std::size_t c, std::size_t lane, std::size_t slot, bool overwritten) {
    if (!front_ends_pending_) {
        return;
    }
    Channel& channel = channels_[c];
    if (lane_matrices_) {
        std::vector<QmfValue>& space =
            lane == 0 ? matrix_space_[slot] : lanes_[lane - 1].matrices[slot];
        space.resize(ext_values());
        channel.ext = space;
    }
    const std::span<Real> held = channel.delay;
    const std::size_t delay = held.size();
    const std::size_t history = history_values();
    const int enough =
        2 * full_length_ + static_cast<int>(delay + history) + dsp::tiered::kQmfWindowLength;
    channel.silent_samples =
        channel.silent ? std::min(channel.silent_samples + full_length_, enough + 1) : 0;
    // A channel that the codec mode codes in the QMF domain alone has silence for its spectrum.
    // Once the overlap, the alignment and the filter bank hold nothing but silence as well, the
    // matrix is silence too, with nothing to compute. The history is silence already.
    if (!scpl_ && channel.silent_samples > enough) {
        if (!overwritten) {
            std::ranges::fill(channel.ext, QmfValue{});
        }
        return;
    }
    // The last frame's last slots become this frame's history. Here and not at the last frame's
    // end: each channel's matrix is the front of its ext (Channel::out()), which the last frame's
    // stages, and the decode of a substream that mixed it in, read to the end of that frame.
    const std::span<QmfValue> apart =
        history_.empty() ? std::span<QmfValue>{}
                         : std::span<QmfValue>(history_).subspan(c * history, history);
    if (channel.history_apart) {
        std::ranges::copy(apart, channel.ext.begin());
    } else if (!channel.own.empty()) {
        const std::span<const QmfValue> last = std::span<const QmfValue>(channel.own).last(history);
        std::ranges::copy(last, channel.ext.begin());
    } else {
        std::ranges::fill(channel.ext.first(history), QmfValue{});
    }
    // Clause 5.6.2: out[n] = in[n - d_pcm]. d_pcm exceeds the frame at some rates (1 312 at 100
    // fps, whose frame is 512). The held samples and the frame's are one queue, whose front is the
    // frame's alignment and whose last samples are held for the next.
    std::vector<Real>& queue = scpl_ ? coupled_time_[c] : lane == 0 ? time_ : lanes_[lane - 1].time;
    if (!scpl_) {
        channel_time(c, queue, lane);
    }
    const std::span<Real> time = queue;
    std::ranges::copy(held, time.begin());
    std::ranges::copy(time.last(delay), held.begin());
    // Clause 5.7.3: this frame's slots after the history.
    channel.analysis.process(std::span<const Real>(time).first(at(full_length_)),
                             channel.ext.subspan(history), lane_qmf(lane));
    channel.history_apart = lane_matrices_;
    if (lane_matrices_) {
        std::ranges::copy(channel.ext.last(history), apart.begin());
    }
}

void SubstreamPcm::finish_front_ends(bool put) {
    if (!front_ends_pending_) {
        return;
    }
    run_lanes(executor_, channels_.size(), [&](std::size_t c, std::size_t lane) {
        ICLFORGE_ZONE_SCOPED_N("ac4_channel");
        front_end(c, lane);
        if (put) {
            put_out_channel(c, channels_[c].window(), lane);
        }
    });
    front_ends_pending_ = false;
}

SubstreamPcm::UnitIo SubstreamPcm::unit_io(const AspxUnit& unit, const Control& control, bool master_reset) {
    UnitIo out;
    out.frame = AspxFrame{.config = &*control.aspx_config,
                          .xover_subband_offset = 0,
                          .balance = false,
                          .master_reset = master_reset,
                          .base_48k = fs_index_ == 1,
                          .num_qmf_timeslots = slots_,
                          .num_ts_in_ats = ts_in_ats_,
                          .ts_offset_hfgen = hfgen_};
    std::array<const AspxChannel*, 2> data{};
    if (unit.pair) {
        const AspxData2ch& two = control.aspx_2ch[at(unit.index)];
        out.frame.xover_subband_offset = two.xover_subband_offset;
        out.frame.balance = two.balance;
        data = {&two.channels[0], &two.channels[1]};
    } else {
        const AspxData1ch& one = control.aspx_1ch[at(unit.index)];
        out.frame.xover_subband_offset = one.xover_subband_offset;
        data[0] = &one.channel;
    }
    out.count = unit.pair ? 2 : 1;
    for (std::size_t c = 0; c < out.count; ++c) {
        if (unit.first_only && c == 1) {
            Ghost& ghost = ghosts_[at(unit.index)];
            out.channels[c] = -1;
            out.io[c] = AspxChannelIo{
                .data = data[c], .state = &ghost.aspx, .ext = ghost.ext, .out = ghost.out};
            continue;
        }
        const int index = channel_of(unit.speakers[c]);
        Channel& channel = channels_[at(index)];
        out.channels[c] = index;
        out.io[c] = AspxChannelIo{.data = data[c], .state = &channel.aspx, .ext = channel.ext, .out = channel.out()};
    }
    return out;
}

void SubstreamPcm::apply(const Control& control) {
    out_in_ext_ = false;
    de_core_mode_ = false;
    de_core_pending_ = false;
    if (control.new_source) {
        // The new source's first frame takes none of the old one's envelopes
        // as the base of its differences along time (ERRATA.md, "A change of
        // source"); the signal and the generators carry on.
        const auto forget = [](AspxChannelState& state) {
            state.have_previous = false;
            state.qscf_sig_prev = {};
            state.qscf_noise_prev = {};
        };
        for (Channel& channel : channels_) {
            forget(channel.aspx);
        }
        for (Ghost& ghost : ghosts_) {
            forget(ghost.aspx);
        }
    }
    if (!uses_aspx(control.kind, control.codec_mode) || !control.aspx_config) {
        finish_front_ends(direct_outputs_ && !control.ajoc);
        pass_through();
        applied_mode_ = control.codec_mode;
        if (control.ajoc) {
            materialize_out();
            apply_ajoc(*control.ajoc, control.dialogue_db);
        }
        return;
    }
    units_ = aspx_units(ch_mode_, control.codec_mode, decoding_);
    companded_.clear();
    for (const Speaker speaker : companded_speakers(ch_mode_, control.codec_mode)) {
        companded_.push_back(channel_of(speaker));
    }
    const AspxConfig& config = *control.aspx_config;
    // 5.7.6.3.1.1: master_reset when the master table's parameters differ
    // from the last configuration's, and at the first.
    const std::array<int, 3> master = {config.master_freq_scale, config.start_freq, config.stop_freq};
    const bool master_reset = !master_ || *master_ != master;
    master_ = master;

    std::array<UnitIo, kMaxUnits> units{};
    std::array<const AspxTables*, kMaxUnits> tables{};
    {
        ICLFORGE_ZONE_SCOPED_N("ac4_aspx_tables");
        for (std::size_t u = 0; u < units_.size(); ++u) {
            units[u] = unit_io(units_[u], control, master_reset);
            tables[u] = aspx_tables_.find(units[u].frame);
            if (tables[u] == nullptr) {
                finish_front_ends(direct_outputs_ && !control.ajoc);
                pass_through();  // check_control() refused this a frame ago
                return;
            }
        }
    }

    // Companding first (Figure 6), over each channel's own crossover and
    // interval, in companding_control()'s order (Table 212).
    if (control.companding && !companded_.empty()) {
        finish_front_ends();
        ICLFORGE_ZONE_SCOPED_N("ac4_companding");
        std::array<CompandingChannel, 5> companded{};
        for (std::size_t k = 0; k < companded_.size(); ++k) {
            for (std::size_t u = 0; u < units_.size(); ++u) {
                for (std::size_t c = 0; c < units[u].count; ++c) {
                    if (units[u].channels[c] == companded_[k]) {
                        companded[k] = CompandingChannel{
                            .ext = channels_[at(companded_[k])].ext,
                            .sb1 = tables[u]->groups.sbx,
                            .interval = aspx_interval(units[u].io[c].data->framing, ts_in_ats_)};
                    }
                }
            }
        }
        // 5.7.5.2: from acpl_qmf_band in ASPX_ACPL_1, where the pair below it
        // is mid-side coded. The immersive element compands in ASPX_AJCC
        // alone, from subband 0.
        const int sb0 = control.kind != ElementKind::kImmersive &&
                                control.codec_mode == codec_mode::kAspxAcpl1 && control.acpl &&
                                control.acpl->module_count > 0
                            ? control.acpl->modules[0].qmf_band
                            : 0;
        apply_companding(*control.companding, sb0, kQmfFullScale,
                         std::span<const CompandingChannel>(companded).first(companded_.size()));
    }

    // A-CPL on what A-SPX makes (Figure 6, Table 214; Part 2 Table 12).
    const bool coupled =
        uses_acpl(control.kind, control.codec_mode, decoding_) && control.acpl.has_value();
    if (coupled) {
        if (!acpl_) {
            acpl_ = std::make_unique<AcplStage>();
        } else if (applied_mode_ != control.codec_mode) {
            acpl_->reset();
        }
        acpl_->set_executor(executor_);
        matrices_.clear();
        for (Channel& channel : channels_) {
            matrices_.push_back(channel.out());
        }
    }
    const AcplChannels acpl_channels{.speakers = speakers_, .matrices = matrices_};
    // The immersive element's modules each take one channel that A-SPX makes and one that it does
    // not, so that they run in the task of the A-SPX unit whose channel they take.
    const std::span<const AcplStage::ImmersiveTask> modules =
        coupled && control.kind == ElementKind::kImmersive
            ? acpl_->begin_immersive(*control.acpl, speakers_)
            : std::span<const AcplStage::ImmersiveTask>{};
    const bool residuals = control.codec_mode == immersive_mode::kAspxAcpl1;
    // The channels are what the output stages take once these tasks are over, unless something
    // below still works on them.
    const bool direct = direct_outputs_ && (!coupled || !modules.empty()) && !control.ajoc &&
                        !(control.kind == ElementKind::kImmersive && control.ajcc);

    // A-SPX for each aspx_data element's channels; what none carries (the
    // LFE, and the immersive element's residuals in ASPX_ACPL_1) passes
    // through.
    if (!aspx_scratch_) {
        aspx_scratch_ = std::make_unique<AspxScratch>();
    }
    for (Lane& lane : lanes_) {
        if (!lane.aspx) {
            lane.aspx = std::make_unique<AspxScratch>();
        }
    }
    aspx_envelopes_.resize(units_.size());
    run_lanes(executor_, units_.size(), [&](std::size_t u, std::size_t) {
        aspx_envelopes(units[u].frame, *tables[u],
                       std::span<const AspxChannelIo>(units[u].io).first(units[u].count),
                       aspx_envelopes_[u]);
    });
    // The tasks, a channel each, or the two channels of an A-CPL module. A task
    // takes its channel from the spectrum to the last of these stages, and to the output where
    // nothing else is left to do, while the matrix is in the cache. The tasks of two channels go
    // first, so that two lanes finish together.
    struct Task {
        std::int8_t channel = -1;  // -1 a ghost, whose unit `ghost` is
        std::int8_t partner = -1;
        std::int8_t module = -1;
        std::uint8_t ghost = 0;
    };
    std::array<Task, kMaxUnits + kMaxChannels> tasks{};
    std::size_t task_count = 0;
    // Each channel's A-SPX unit, or -1, and its place in it.
    std::array<std::int8_t, kMaxChannels> unit_of{};
    std::array<std::uint8_t, kMaxChannels> place_of{};
    unit_of.fill(-1);
    std::array<bool, kMaxChannels> taken{};
    const auto add = [&](int channel, int partner, int module) {
        tasks[task_count++] = Task{.channel = static_cast<std::int8_t>(channel),
                                   .partner = static_cast<std::int8_t>(partner),
                                   .module = static_cast<std::int8_t>(module)};
        taken[at(channel)] = true;
        if (partner >= 0) {
            taken[at(partner)] = true;
        }
    };
    for (std::size_t m = 0; m < modules.size(); ++m) {
        add(modules[m].channel, modules[m].partner, static_cast<int>(m));
    }
    for (std::size_t c = 0; c < channels_.size(); ++c) {
        if (!taken[c]) {
            add(static_cast<int>(c), -1, -1);
        }
    }
    for (std::size_t u = 0; u < units_.size(); ++u) {
        for (std::size_t c = 0; c < units[u].count; ++c) {
            if (units[u].channels[c] < 0) {
                tasks[task_count++].ghost = static_cast<std::uint8_t>(u);
            } else {
                unit_of[at(units[u].channels[c])] = static_cast<std::int8_t>(u);
                place_of[at(units[u].channels[c])] = static_cast<std::uint8_t>(c);
            }
        }
    }
    const auto assemble = [&](std::size_t u, std::size_t place, std::size_t lane) {
        AspxScratch& scratch = lane == 0 ? *aspx_scratch_ : *lanes_[lane - 1].aspx;
        assemble_aspx(units[u].frame, *tables[u], units[u].io[place], aspx_envelopes_[u][place],
                      scratch);
    };
    // Channel `c` as far as A-SPX takes it, and to the output where `put`.
    const auto run_channel = [&](std::size_t c, std::size_t lane, bool put) {
        Channel& channel = channels_[c];
        front_end(c, lane);
        if (unit_of[c] < 0) {
            if (put) {
                channel.aspx.y_prev_slots = 0;
                put_out_channel(c, channel.window(), lane);
            } else {
                pass_through(channel);
            }
            return;
        }
        const std::size_t u = at(unit_of[c]);
        units[u].io[place_of[c]].ext = channel.ext;
        units[u].io[place_of[c]].out = channel.out();
        assemble(u, place_of[c], lane);
        if (control.kind == ElementKind::kImmersive) {
            apply_immersive_gain(control.codec_mode, c, tables[u]->groups.sbx);
        }
        if (put) {
            put_out_channel(c, channel.out(), lane);
        }
    };
    run_lanes(executor_, task_count, [&](std::size_t t, std::size_t lane) {
        const Task& task = tasks[t];
        if (task.channel < 0) {
            assemble(task.ghost, 1, lane);
            return;
        }
        if (task.module < 0) {
            run_channel(at(task.channel), lane, direct);
            return;
        }
        run_channel(at(task.channel), lane, false);
        QmfMatrix second;
        if (task.partner >= 0) {
            Channel& partner = channels_[at(task.partner)];
            // Without a residual the module writes the whole matrix and reads none of it.
            front_end(at(task.partner), lane, 1, !residuals);
            if (residuals) {
                pass_through(partner);
            }
            partner.aspx.y_prev_slots = 0;
            second = partner.out();
        }
        const QmfMatrix first = channels_[at(task.channel)].out();
        acpl_->run_immersive(*control.acpl, at(task.module), residuals, slots_, first, second,
                             lane);
        if (direct) {
            put_out_channel(at(task.channel), first, lane);
            if (task.partner >= 0) {
                put_out_channel(at(task.partner), second, lane);
            }
        }
    });
    front_ends_pending_ = false;
    // Core decoding's A-JCC and A-CPL replacement have taken nothing yet: the dialogue
    // enhancement tool of clauses 5.8.2.1 and 5.8.2.2 reads their inputs.
    if (uses_core_de(control.kind, control.codec_mode, decoding_, ch_mode_)) {
        core_dialogue_enhancement(control);
    }

    if (coupled && modules.empty()) {
        acpl_->apply(ch_mode_, control.add_ch_base, control.kind, control.codec_mode, *control.acpl,
                     slots_, acpl_channels);
    }
    // A-JOC on what A-SPX made (Part 2 clause 4.8.3.13).
    if (control.ajoc) {
        apply_ajoc(*control.ajoc, control.dialogue_db);
    }
    // A-JCC on what A-SPX made (Part 2 clause 4.8.3.12).
    if (control.kind == ElementKind::kImmersive &&
        control.codec_mode == immersive_mode::kAspxAjcc && control.ajcc) {
        if (!ajcc_) {
            ajcc_ = std::make_unique<AjccStage>();
        } else if (applied_mode_ != control.codec_mode) {
            ajcc_->reset();
        }
        matrices_.clear();
        for (Channel& channel : channels_) {
            matrices_.push_back(channel.out());
        }
        ajcc_->apply(decoding_, *control.ajcc, slots_,
                     AcplChannels{.speakers = speakers_, .matrices = matrices_});
    }
    applied_mode_ = control.codec_mode;
}

void SubstreamPcm::apply_ajoc(const AjocFrameValues& values, double dialogue_db) {
    // QinAJOC: a var_channel_element()'s outputs through Pseudocode 14a, or a
    // static downmix's L, R, C, Ls and Rs (libs/ac4/ERRATA.md, "A static
    // downmix's inputs").
    const int m = values.params.num_dmx;
    ajoc_inputs_.clear();
    ajoc_inputs_in_place_.clear();
    constexpr std::array<Speaker, 5> kStatic = {Speaker::kLeft, Speaker::kRight, Speaker::kCentre,
                                                Speaker::kLeftSurround, Speaker::kRightSurround};
    for (int i = 0; i < m; ++i) {
        const int channel = static_dmx_ ? (i < 5 ? channel_of(kStatic[at(i)]) : -1)
                                        : ajoc_input_channel(i, dmx_signals_, object_lfe_);
        if (channel < 0 || at(channel) >= channels_.size()) {
            return;
        }
        ajoc_inputs_.push_back(channels_[at(channel)].out());
        ajoc_inputs_in_place_.push_back(channels_[at(channel)].out());
    }
    if (decoding_ == DecodingMode::kFull) {
        // Each object on to its output in the task that makes it.
        struct Sink final : ajoc::ObjectSink<Real> {
            explicit Sink(SubstreamPcm& substream) : pcm(substream) {}
            void object(std::size_t index, std::span<const QmfValue> matrix,
                        std::size_t lane) override {
                const std::size_t o = first + index;
                if (pcm.objects_wanted_ && o < pcm.object_channels_.size()) {
                    pcm.put_object(o, matrix, lane);
                    pcm.output_made_[o] = 1;
                }
            }
            SubstreamPcm& pcm;
            std::size_t first = 0;
        } sink(*this);
        sink.first = channel_of(Speaker::kLfe) >= 0 ? 1 : 0;
        ajoc_.reconstruct(values, dialogue_db, slots_, ajoc_inputs_, sink, executor_);
    } else {
        ajoc_.enhance_core(values, dialogue_db, slots_, ajoc_inputs_in_place_);
    }
}

void SubstreamPcm::prepare_objects(const FrameInputs& frame_inputs, const DrcFrameValues& drc,
                                   std::vector<std::vector<float>>& channels) {
    object_channels_.clear();
    if (const int lfe = channel_of(Speaker::kLfe); lfe >= 0) {
        object_channels_.push_back(lfe);
    }
    if (coding_ == AudioCoding::kAjoc && decoding_ == DecodingMode::kFull) {
        object_channels_.resize(object_channels_.size() + at(umx_signals_), -1);
    } else if (coding_ == AudioCoding::kAjoc && !static_dmx_) {
        for (int i = 0; i < dmx_signals_; ++i) {
            object_channels_.push_back(ajoc_input_channel(i, dmx_signals_, object_lfe_));
        }
    } else {
        // A static downmix's bed, and a direct-coded substream's objects: L, R, C,
        // Ls and Rs as the layout has them.
        for (const Speaker speaker : {Speaker::kLeft, Speaker::kRight, Speaker::kCentre,
                                      Speaker::kLeftSurround, Speaker::kRightSurround}) {
            if (const int channel = channel_of(speaker); channel >= 0) {
                object_channels_.push_back(channel);
            }
        }
    }
    const std::size_t count = object_channels_.size();
    if (object_outputs_.size() != count) {
        object_outputs_.clear();
        for (std::size_t o = 0; o < count; ++o) {
            Output& out = object_outputs_.emplace_back();
            if (converter_filter_) {
                out.converter.emplace(converter_filter_);
            }
        }
    }
    // Clause 5.7.9.3.3's output level gain, 2^((Lout - dialnorm) / 6), where
    // the system sets an output level; no compression, which Part 1 defines
    // on channels (libs/ac4/ERRATA.md, "DRC and object audio").
    double gain = 1.0;
    if (frame_inputs.output.output_level_dbfs && drc.dialnorm) {
        gain = std::pow(2.0, (*frame_inputs.output.output_level_dbfs - *drc.dialnorm) / 6.0);
    }
    object_gain_ = static_cast<Real>(gain);
    channels.resize(count);
    pcm_channels_ = channels;
    output_made_.assign(count, 0);
}

void SubstreamPcm::put_object(std::size_t o, std::span<const QmfValue> matrix, std::size_t lane) {
    ICLFORGE_ZONE_SCOPED_N("ac4_output");
    Output& output = object_outputs_[o];
    std::vector<Real>& pcm = lane == 0 ? pcm_ : lanes_[lane - 1].pcm;
    output.synthesis.process(matrix, pcm, lane_qmf(lane));
    const std::span<const Real> produced = convert(output, pcm, lane);
    std::vector<float>& out = pcm_channels_[o];
    out.resize(produced.size());
    for (std::size_t n = 0; n < produced.size(); ++n) {
        out[n] = output_sample(object_gain_, produced[n]);
    }
}

void SubstreamPcm::finish_objects() {
    // Until A-JOC's first control data arrive, its objects are silent.
    for (std::size_t o = 0; o < object_channels_.size(); ++o) {
        if (object_channels_[o] < 0 && !output_made_[o]) {
            silent_matrix_.resize(at(slots_) * kSubbands);
        }
    }
    run_lanes(executor_, object_channels_.size(), [this](std::size_t o, std::size_t lane) {
        if (!output_made_[o]) {
            const int channel = object_channels_[o];
            put_object(o,
                       channel >= 0 ? std::span<const QmfValue>(channels_[at(channel)].out())
                                    : std::span<const QmfValue>(silent_matrix_),
                       lane);
        }
    });
}

void SubstreamPcm::core_dialogue_enhancement(const Control& control) {
    de_core_mode_ = true;
    const bool ajcc = control.codec_mode == immersive_mode::kAspxAjcc;
    if (ajcc ? !control.ajcc.has_value() : !control.acpl.has_value()) {
        return;
    }
    if (!de_core_) {
        de_core_ = std::make_unique<DeCoreStage>();
        de_core_->configure(slots_);
    }
    if (!de_core_->active(de_gain_, control.de)) {
        return;
    }
    const DeCoreCoefficients coefficients =
        ajcc ? de_coefficients(*control.ajcc) : de_coefficients(*control.acpl);
    // m: A'', B'' and C'' at the scale of u, the outputs they are added to: A-JCC's input gain
    // (Pseudocode 12), or the replacement gain A-SPX's gains have already applied
    // (clause 4.8.3.14).
    constexpr double kAjccInputGain = 2.0 + 1.0 / std::numbers::sqrt2;
    const auto gain = static_cast<Real>(ajcc ? kAjccInputGain : 1.0);
    const std::size_t n = at(slots_) * kSubbands;
    std::array<QmfMatrix, kDeFront> inputs{};
    std::array<std::span<QmfValue>, kDeFront> delta{};
    constexpr std::array<Speaker, kDeFront> kFront = {Speaker::kLeft, Speaker::kRight,
                                                      Speaker::kCentre};
    for (std::size_t k = 0; k < kFront.size(); ++k) {
        const int channel = channel_of(kFront[k]);
        if (channel < 0) {
            return;
        }
        const QmfMatrix source = channels_[at(channel)].out();
        de_core_inputs_[k].resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            de_core_inputs_[k][i] = gain * source[i];
        }
        de_core_delta_[k].assign(n, QmfValue{});
        inputs[k] = de_core_inputs_[k];
        delta[k] = de_core_delta_[k];
    }
    de_core_->process(de_gain_, control.de, coefficients, inputs, delta);
    de_core_pending_ = true;
}

void SubstreamPcm::apply_immersive_gain(int codec_mode, std::size_t channel, int sbx) {
    // Every channel but the LFE comes out of A-SPX in the modes that apply a
    // gain; each takes its own unit's sbx.
    const BandGains gains =
        immersive_gains(codec_mode, decoding_, has_fronts(ch_mode_), speakers_[channel]);
    if (gains.low != 1.0 || gains.high != 1.0) {
        apply_band_gains(channels_[channel].out(), slots_, sbx, gains);
    }
}

// Clause 5.3: each channel data element's matrix on its tracks, in bitstream
// order; then every channel's lines in window order (Pseudocode 25); then the
// 7.X element's Table 183 steps, which pair channels of different elements.
ParseResult SubstreamPcm::matrix(const SubstreamContext& ctx, const ChannelElement& element) {
    // A StereoParameters is 32 KiB at double, so parameters_ grows to the most
    // chparam_info()s a part of this stream's elements holds, not to the five of a
    // five_channel_data() that a stereo stream never has.
    if (parameters_.empty()) {
        parameters_.resize(1);
    }
    dual_layouts_.clear();
    dual_layout_of_.assign(element.tracks.size(), -1);
    for (const DataElementRoute& part : route_.data) {
        if (!part.processed || part.discarded) {
            continue;
        }
        const Track& first = element.tracks[at(part.first_track)];
        const SfInfo& info = element.infos[at(first.info)];
        for (int k = 1; k < part.count; ++k) {
            if (element.tracks[at(part.first_track + k)].info != first.info) {
                return fail(DecodeError::kInvalidStream, "stereo processing over tracks of different sf_info()s");
            }
            if (hsf_multiplier_ > 1 &&
                core_lines_[at(part.first_track + k)] != core_lines_[at(part.first_track)]) {
                return fail(DecodeError::kInvalidStream,
                            "stereo processing over tracks of different band layouts");
            }
        }
        const std::size_t needed = chparams_of(part.count);
        if (parameters_.size() < needed) {
            parameters_.resize(needed);
        }
        for (std::size_t i = 0; i < needed; ++i) {
            stereo_parameters(ctx, info, element.chparams[at(part.first_chparam) + i], parameters_[i]);
        }
        if (part.count == 2) {
            // Clause 5.3.3.2, on tracks laid out alike: with b_dual_maxsfb
            // their bands differ.
            const std::size_t t0 = at(part.first_track);
            const SfData& second = element.tracks[t0 + 1].data;
            if (first.data.max_sfb != second.max_sfb) {
                align_tracks(ctx, info.psy, first.data, second, scaled_[t0], scaled_[t0 + 1],
                             dual_layouts_.emplace_back());
                dual_layout_of_[t0] = static_cast<int>(dual_layouts_.size()) - 1;
                dual_layout_of_[t0 + 1] = dual_layout_of_[t0];
            }
            const int dual = dual_layout_of_[t0];
            const SfData& layout = dual >= 0 ? dual_layouts_[at(dual)] : first.data;
            const std::array<std::vector<Real>*, 2> pair = {&scaled_[t0], &scaled_[t0 + 1]};
            const std::array<int*, 2> pair_exponents = {&scaled_exponents_[t0], &scaled_exponents_[t0 + 1]};
            align_exponents<Real>(pair, pair_exponents);
            apply_stereo(info, layout, parameters_[0], scaled_[t0], scaled_[t0 + 1]);
            if (hsf_multiplier_ > 1) {
                apply_stereo_beyond_bands(parameters_[0], scaled_[t0], scaled_[t0 + 1],
                                          core_lines_[t0]);
            }
            continue;
        }
        std::array<std::vector<Real>*, 5> tracks{};
        std::array<int*, 5> track_exponents{};
        for (int k = 0; k < part.count; ++k) {
            tracks[at(k)] = &scaled_[at(part.first_track + k)];
            track_exponents[at(k)] = &scaled_exponents_[at(part.first_track + k)];
        }
        align_exponents<Real>(std::span<std::vector<Real>* const>(tracks).first(at(part.count)),
                              std::span<int* const>(track_exponents).first(at(part.count)));
        if (auto ok = apply_channel_data(info, first.data, part.chel_matsel,
                                         std::span<const StereoParameters>(parameters_).first(needed),
                                         std::span<std::vector<Real>* const>(tracks).first(at(part.count)));
            !ok) {
            return ok;
        }
        if (hsf_multiplier_ > 1) {
            if (auto ok = apply_channel_data_beyond_bands(
                    part.chel_matsel, std::span<const StereoParameters>(parameters_).first(needed),
                    std::span<std::vector<Real>* const>(tracks).first(at(part.count)),
                    core_lines_[at(part.first_track)]);
                !ok) {
                return ok;
            }
        }
    }

    spectra_.resize(channels_.size());
    spectra_exponents_.assign(channels_.size(), 0);
    for (std::size_t c = 0; c < channels_.size(); ++c) {
        if (track_of_[c] < 0) {  // silent in this codec mode
            spectra_[c].clear();
            no_lines_.resize(at(full_length_));
            continue;
        }
        spectra_exponents_[c] = scaled_exponents_[at(track_of_[c])];
        const Track& track = element.tracks[at(track_of_[c])];
        const SfInfo& info = element.infos[at(track.info)];
        if (info.spec_frontend != 0) {
            // An SSF track's lines are in window order already (clause 5.2): there are no
            // scale factor bands to ungroup, and no stereo processing reaches such a track.
            spectra_[c] = scaled_[at(track_of_[c])];
            continue;
        }
        const int dual = dual_layout_of_[at(track_of_[c])];
        const SfData& layout = dual >= 0 ? dual_layouts_[at(dual)] : track.data;
        const std::size_t t = at(track_of_[c]);
        const std::size_t extension_lines =
            hsf_multiplier_ > 1 && scaled_[t].size() > core_lines_[t]
                ? scaled_[t].size() - core_lines_[t]
                : 0;
        if (extension_lines == 0 &&
            ungroup_in_place(ctx, info.psy, layout, lengths_[c], scaled_[t], spectra_[c])) {
            continue;
        }
        ungroup(ctx, info.psy, layout, lengths_[c], scaled_[t], spectra_[c]);
        if (extension_lines != 0) {
            // The lines of the HSF extension join the core's in each window.
            ungroup_hsf(ctx, info.psy, *track.hsf, hsf_multiplier_, lengths_[c], scaled_[t],
                        core_lines_[t], spectra_[c]);
        }
    }

    for (const PairStep& step : route_.steps) {
        const auto first = at(channel_of(step.first));
        const auto second = at(channel_of(step.second));
        const auto framing = at(channel_of(step.framing));
        for (const std::size_t c : {first, second}) {
            if (spectra_[c].empty()) {
                spectra_[c].assign(at(full_length_), Real{});
            }
        }
        const SfInfo& info = element.infos[at(element.tracks[at(track_of_[framing])].info)];
        stereo_parameters(ctx, info, element.chparams[at(step.chparam)], parameters_[0],
                          step.prediction ? StereoUse::kPrediction : StereoUse::kPair);
        const std::array<std::vector<Real>*, 2> pair = {&spectra_[first], &spectra_[second]};
        const std::array<int*, 2> pair_exponents = {&spectra_exponents_[first], &spectra_exponents_[second]};
        align_exponents<Real>(pair, pair_exponents);
        if (auto ok = apply_additional_pair(ctx, info.psy, parameters_[0], lengths_[first], lengths_[second],
                                            spectra_[first], spectra_[second]);
            !ok) {
            return ok;
        }
        if (hsf_multiplier_ > 1) {
            if (auto ok = apply_additional_pair_beyond_bands(ctx, info.psy, parameters_[0],
                                                             lengths_[first], spectra_[first],
                                                             spectra_[second]);
                !ok) {
                return ok;
            }
        }
    }
    return {};
}

ParseResult SubstreamPcm::decode(const SubstreamContext& ctx, const AudioSubstream& substream,
                                 const FrameInputs& frame_inputs,
                                 std::vector<std::vector<float>>& channels,
                                 std::vector<Speaker>& speakers) {
    const int sequence_counter = frame_inputs.sequence_counter;
    const ChannelElement& element = substream.element;
    if (ctx.sf_multiplier.has_value()) {
        return decode_hsf(ctx, substream, frame_inputs, channels, speakers);
    }
    // The element's layout: the channel mode, or object audio's
    // (pcm/routing.hpp), from here on the context's channel mode.
    const std::optional<int> layout = pcm_layout(ctx);
    if (!layout) {
        return fail(DecodeError::kInvalidStream,
                    "an object substream whose element has no channel mode");
    }
    SubstreamContext pcm_ctx = ctx;
    pcm_ctx.ch_mode = *layout;
    if (*layout == ch_mode::k22_2) {
        // Part 2 Table 8 lists the 22_2_channel_element for "only full
        // decoding supported", and no table of clause 5.10.2's renderer
        // (Tables 35 to 43) has a 22.2 input: the element is delivered as
        // coded, 24 channels, or not at all (libs/ac4/ERRATA.md, "The 22.2
        // element's output").
        if (frame_inputs.decoding == DecodingMode::kCore) {
            return fail(
                DecodeError::kUnsupported,
                "22_2_channel_element() has no core decoding (Part 2 Table 8: only full decoding)");
        }
        if (!frame_inputs.qmf_only && !frame_inputs.objects &&
            frame_inputs.output.downmix != DownmixTarget::kAsCoded) {
            return fail(DecodeError::kUnsupported,
                        "a 22.2 source has no downmix or render target but as coded (Part 2 Tables "
                        "35 to 43 have no 22.2 input)");
        }
    }
    if (auto ok = route_element(pcm_ctx, element, route_, frame_inputs.decoding); !ok) {
        return ok;
    }
    if (auto ok = configure(pcm_ctx, frame_inputs.decoding); !ok) {
        return ok;
    }
    if (!frame_inputs.qmf_only && !frame_inputs.objects) {
        configure_outputs(pcm_ctx, frame_inputs.output);
    }
    const std::size_t channel_count = channels_.size();

    // Everything that can fail is checked before any channel's overlap buffer
    // moves on, so a refused frame leaves the substream as it was.
    track_of_.assign(channel_count, -1);
    for (const DataElementRoute& part : route_.data) {
        if (part.discarded) {
            continue;
        }
        for (int k = 0; k < part.count; ++k) {
            const int channel = channel_of(part.outputs[at(k)]);
            if (channel < 0 || track_of_[at(channel)] >= 0) {
                return fail(DecodeError::kInvalidStream, "a channel element that codes one channel twice");
            }
            track_of_[at(channel)] = part.first_track + k;
        }
    }
    lengths_.resize(channel_count);
    for (std::size_t c = 0; c < channel_count; ++c) {
        if (track_of_[c] < 0) {
            // A channel the codec mode codes in the QMF domain alone: one
            // long block of silence.
            if (std::ranges::find(route_.silent, speakers_[c]) == route_.silent.end()) {
                return fail(DecodeError::kInvalidStream, "a channel element that leaves a channel uncoded");
            }
            lengths_[c].assign(1, full_length_);
            continue;
        }
        const Track& track = element.tracks[at(track_of_[c])];
        const SfInfo& info = element.infos[at(track.info)];
        if (info.spec_frontend != 0) {
            // The speech spectral frontend's blocks are the granules' (Table 187's 768|768,
            // 4*192|768, ...); they cover the frame by construction.
            ssf_window_lengths(track.ssf, lengths_[c]);
            continue;
        }
        if (auto ok = window_lengths(pcm_ctx, info.psy, lengths_[c]); !ok) {
            return ok;
        }
    }
    if (auto ok = check_control(pcm_ctx, element); !ok) {
        return ok;
    }
    // Clause 5.7.7.7 now, so that a value outside its table refuses the
    // frame; the history DIFF_TIME refers to moves on once the frame is kept.
    // Core decoding's dialogue enhancement for the 9.X.4 modes' ASPX_ACPL_2 reads the fifth and
    // sixth acpl_data_1ch() (clause 5.8.2.2), whose differential decoding runs as full decoding's.
    const bool acpl_used =
        uses_acpl(element.kind, element.codec_mode, decoding_) ||
        (uses_core_de(element.kind, element.codec_mode, decoding_, ctx.ch_mode) &&
         element.codec_mode == immersive_mode::kAspxAcpl2);
    const bool fresh = frame_inputs.new_source || decoded_mode_ != element.codec_mode;
    AcplQuantHistory acpl_history = fresh ? AcplQuantHistory{} : acpl_history_;
    if (acpl_used) {
        if (!acpl_next_) {
            acpl_next_ = std::make_unique<AcplFrameValues>();
        }
        if (auto ok = acpl_values(element, acpl_history, *acpl_next_); !ok) {
            return ok;
        }
    }
    // Part 2 clause 5.6.3.2 alike, for A-JCC.
    std::optional<AjccFrameValues> ajcc;
    AjccQuantHistory ajcc_history = fresh ? AjccQuantHistory{} : ajcc_history_;
    if (element.kind == ElementKind::kImmersive &&
        element.codec_mode == immersive_mode::kAspxAjcc) {
        if (!element.ajcc) {
            return fail(DecodeError::kInvalidStream,
                        "an ASPX_AJCC element without its ajcc_data()");
        }
        AjccFrameValues values;
        if (auto ok = ajcc_values(*element.ajcc, ajcc_history, values); !ok) {
            return ok;
        }
        ajcc = values;
    }
    // Part 2 clauses 5.7.3.2 and 5.7.3.3 alike, for A-JOC.
    std::optional<AjocFrameValues> ajoc;
    if (ctx.coding == AudioCoding::kAjoc) {
        if (!substream.ajoc) {
            return fail(DecodeError::kInvalidStream, "an A-JOC substream without its ajoc()");
        }
        ajoc_history_next_ = frame_inputs.new_source ? AjocQuantHistory{} : ajoc_history_;
        AjocFrameValues values;
        if (auto ok =
                ajoc_values(substream.ajoc->ajoc, substream.ajoc->de, ajoc_history_next_, values);
            !ok) {
            return ok;
        }
        ajoc = std::move(values);
    }
    // Clause 5.1.4.2: the noise fill's generator starts each frame from the
    // frame's sequence_counter, and runs through the tracks in syntax order.
    RandGenState noise = reset_rand_gen_state_snf(sequence_counter);
    scaled_.resize(element.tracks.size());
    scaled_exponents_.assign(element.tracks.size(), 0);
    for (std::size_t t = 0; t < element.tracks.size(); ++t) {
        ICLFORGE_ZONE_SCOPED_N("ac4_dequantise");
        const Track& track = element.tracks[t];
        const SfInfo& info = element.infos[static_cast<std::size_t>(track.info)];
        if (info.spec_frontend != 0) {
            reconstruct_ssf_track(track.ssf, scaled_[t], scaled_exponents_[t]);
        } else if (auto ok = reconstruct_track(info, track.data, sf_gain_, noise, scaled_[t],
                                               scaled_exponents_[t]);
                   !ok) {
            return ok;
        }
        // The track's lines are scaled_[t] now; what follows reads only its band layout.
        if (frame_inputs.release_tracks != nullptr) {
            (*frame_inputs.release_tracks)[t].data.quant_spec = {};
            (*frame_inputs.release_tracks)[t].ssf.lines = {};
        }
    }
    if (auto ok =
            [&] {
                ICLFORGE_ZONE_SCOPED_N("ac4_matrix");
                return matrix(pcm_ctx, element);
            }();
        !ok) {
        return ok;
    }
    // Nothing below reads the tracks: the spectra are spectra_ now, and the control data the
    // d_ctrl queue keeps is the element's own.
    if (frame_inputs.release_tracks != nullptr) {
        std::vector<Track>{}.swap(*frame_inputs.release_tracks);  // the tracks and their memory
    }
    acpl_history_ = acpl_history;
    ajcc_history_ = ajcc_history;
    if (ajoc) {
        std::swap(ajoc_history_, ajoc_history_next_);
    }
    decoded_mode_ = element.codec_mode;
    scpl_mode_.reset();
    if (element.kind == ElementKind::kImmersive) {
        scpl_mode_ = element.codec_mode;
    }
    // What concealment repeats: this frame's spectra and blocks, and the
    // values its output stages take.
    last_lengths_ = lengths_;
    for (std::size_t c = 0; c < channel_count; ++c) {
        channels_[c].silent = track_of_[c] < 0;
    }
    last_kind_ = element.kind;
    last_drc_ = frame_inputs.drc;
    last_drc_.reset = false;
    last_de_ = frame_inputs.de;
    last_downmix_ = frame_inputs.downmix;
    last_mix_ = frame_inputs.mix;
    losses_ = 0;

    // The frame's control data waits in the d_ctrl queue; it is built there.
    Control& control = held_.emplace_back();
    control.codec_mode = element.codec_mode;
    control.kind = element.kind;
    control.add_ch_base = ctx.add_ch_base;
    control.new_source = frame_inputs.new_source;
    control.aspx_config = element.aspx_config;
    control.companding = element.companding;
    control.aspx_1ch = element.aspx_1ch;
    control.aspx_2ch = element.aspx_2ch;
    if (acpl_used) {
        control.acpl.emplace(*acpl_next_);
    }
    control.ajcc = ajcc;
    control.ajoc = std::move(ajoc);
    control.dialogue_db = frame_inputs.output.dialogue_enhancement_db;
    control.drc = frame_inputs.drc;
    control.de = frame_inputs.de;
    control.downmix = frame_inputs.downmix;
    control.mix = frame_inputs.mix;
    ParseResult rendered = render(frame_inputs, channels, speakers);
    // What concealment repeats is this frame's spectra, which render() has used. They change places
    // with the previous frame's, whose buffers the next frame's matrix() writes over whole, in
    // place of a copy of 48 KB at 5.1.
    std::swap(last_spectra_, spectra_);
    last_exponents_ = spectra_exponents_;
    return rendered;
}

ParseResult SubstreamPcm::conceal(ConcealmentPolicy policy, const FrameInputs& frame_inputs,
                                  std::vector<std::vector<float>>& channels,
                                  std::vector<Speaker>& speakers) {
    if (!can_conceal()) {
        return fail(DecodeError::kInvalidStream, "no frame has decoded to conceal from");
    }
    ++losses_;
    // Silence, or the last good frame's spectra faded at the rate forge's
    // AC-3 and E-AC-3 decoders fade a repeat, 20 dB for each 32 ms lost, to
    // the level that fade reaches at the frame's end; either way through the
    // frame's own inverse transform, so the overlap with the last good frame
    // fades rather than cuts.
    constexpr double kSecondsPer20Db = 0.032;
    const double lost =
        static_cast<double>(losses_) * static_cast<double>(full_length_) / internal_rate_;
    const auto gain = static_cast<Real>(
        policy == ConcealmentPolicy::kRepeatFade ? std::pow(10.0, -lost / kSecondsPer20Db) : 0.0);
    spectra_ = last_spectra_;
    spectra_exponents_ = last_exponents_;
    for (std::vector<Real>& spectrum : spectra_) {
        for (Real& v : spectrum) {
            v *= gain;
        }
    }
    lengths_ = last_lengths_;
    if (hsf_multiplier_ > 1) {
        // At 96 and 192 kHz there is no QMF domain to hold control data in.
        return render_hsf(frame_inputs, last_downmix_, channels, speakers);
    }
    // No control data came with the frame: the QMF domain passes it through,
    // the d_ctrl queue keeps its place, and the output stages hold the last
    // good frame's values.
    Control& control = held_.emplace_back();
    control.codec_mode = codec_mode::kSimple;
    control.kind = last_kind_;
    control.add_ch_base = add_ch_base_;
    control.drc = last_drc_;
    control.de = last_de_;
    control.downmix = last_downmix_;
    control.mix = last_mix_;
    return render(frame_inputs, channels, speakers);
}

void SubstreamPcm::transform_channel(std::size_t c, std::span<Real> samples,
                                     dsp::tiered::TransformScratch<Real>* scratch) {
    // A channel without a spectrum is one that the codec mode codes in the QMF domain alone.
    const std::span<const Real> spectrum =
        spectra_[c].empty() ? std::span<const Real>(no_lines_) : spectra_[c];
    std::size_t offset = 0;
    for (const int length : lengths_[c]) {
        const auto n = static_cast<std::size_t>(length);
        // window_lengths() allows only lengths the transform set has.
        const std::span<const Real> lines = spectrum.subspan(offset, n);
        if (scratch != nullptr) {
            (void)channels_[c].synthesis.block(*transforms_, lines, spectra_exponents_[c],
                                               samples.subspan(offset, n), *scratch);
        } else {
            (void)channels_[c].synthesis.block(*transforms_, lines, spectra_exponents_[c],
                                               samples.subspan(offset, n));
        }
        offset += n;
    }
}

void SubstreamPcm::prepare_lanes(std::size_t lane_count, std::size_t frame) {
    if (lane_count < 2) {
        return;
    }
    if (lanes_.size() < lane_count - 1) {
        lanes_.resize(lane_count - 1);
    }
    for (Lane& lane : lanes_) {
        lane.pcm.resize(frame);
        if (lane.transform.block.size() != 2 * static_cast<std::size_t>(full_length_)) {
            lane.transform.reserve_for(full_length_);
        }
    }
}

void SubstreamPcm::align_channel(std::size_t c, std::span<const Real> samples,
                                 std::span<Real> aligned) {
    const auto frame = static_cast<std::size_t>(full_length_);
    // Clause 5.6.2: out[n] = in[n - d_pcm]. d_pcm exceeds the frame at
    // some rates (1 312 at 100 fps, whose frame is 512), so the held
    // samples and the new ones are one queue.
    std::vector<Real>& held = channels_[c].delay;
    if (samples.size() == frame && held.size() <= frame) {
        // The queue's delay is the shorter of the two, as at every frame length in Table 188
        // but 512 at 100 fps: this frame's alignment is the held samples and the frame's first,
        // and the queue the frame's last. The same samples that appending the frame to the
        // queue, taking the first `frame` and erasing them leave, moved once each rather than
        // twice.
        const std::size_t delay = held.size();
        std::copy(held.begin(), held.end(), aligned.begin());
        std::copy_n(samples.begin(), frame - delay,
                    aligned.begin() + static_cast<std::ptrdiff_t>(delay));
        std::copy_n(samples.begin() + static_cast<std::ptrdiff_t>(frame - delay), delay,
                    held.begin());
    } else {
        held.insert(held.end(), samples.begin(), samples.end());
        std::copy_n(held.begin(), frame, aligned.begin());
        held.erase(held.begin(), held.begin() + static_cast<std::ptrdiff_t>(frame));
    }
}

void SubstreamPcm::prepare_outputs(const FrameInputs& frame_inputs, const DrcFrameValues& drc,
                                   std::vector<std::vector<float>>& channels) {
    // Part 2 clause 5.11: the converter's grid starts at the frame's phase,
    // and moves where the phase jumps, so that each frame gives the count
    // Table 47 gives its phi_t.
    const int phase = frame_inputs.converter_phase;
    converter_grid_ = static_cast<std::int64_t>(phase) * full_length_;
    converter_jumped_ = converter_phase_ && phase != (*converter_phase_ + 1) % 5;
    if (frame_inputs.objects) {
        prepare_objects(frame_inputs, drc, channels);
        return;
    }
    if (frame_inputs.qmf_only) {
        return;
    }
    channels.resize(outputs_.size());
    pcm_channels_ = channels;
    output_made_.assign(outputs_.size(), 0);
    // The channel that an output takes alone, or -1.
    output_source_.assign(outputs_.size(), -1);
    for (std::size_t o = 0; o < outputs_.size(); ++o) {
        if (downmix_.passes_through()) {
            output_source_[o] = static_cast<int>(o);
            continue;
        }
        const std::vector<double>& row = downmix_.matrix()[o];
        const auto used = [](double w) { return w != 0.0; };
        if (std::ranges::count_if(row, used) == 1) {
            output_source_[o] = static_cast<int>(std::ranges::find_if(row, used) - row.begin());
        }
    }
}

void SubstreamPcm::put_out_channel(std::size_t c, QmfMatrix matrix, std::size_t lane) {
    if (objects_wanted_) {
        for (std::size_t o = 0; o < object_channels_.size(); ++o) {
            if (object_channels_[o] == static_cast<int>(c)) {
                put_object(o, matrix, lane);
                output_made_[o] = 1;
            }
        }
        return;
    }
    for (std::size_t o = 0; o < outputs_.size(); ++o) {
        if (output_source_[o] == static_cast<int>(c)) {
            std::array<QmfMatrix, kMaxChannels> matrices{};
            matrices[c] = matrix;
            put_out(o, std::span<const QmfMatrix>(matrices).first(channels_.size()), lane);
            output_made_[o] = 1;
        }
    }
}

std::span<const Real> SubstreamPcm::convert(Output& output, std::span<const Real> pcm,
                                            std::size_t lane) {
    if (!output.converter) {
        return pcm;
    }
    if (!converter_phase_) {
        output.converter->reset(converter_grid_);
    } else if (converter_jumped_) {
        output.converter->rephase(converter_grid_);
    }
    std::vector<Real>& converted = lane == 0 ? converted_ : lanes_[lane - 1].converted;
    converted.clear();
    output.converter->process(pcm, converted);
    return converted;
}

void SubstreamPcm::put_out(std::size_t o, std::span<const QmfMatrix> matrices, std::size_t lane) {
    ICLFORGE_ZONE_SCOPED_N("ac4_output");
    const auto frame = static_cast<std::size_t>(full_length_);
    Output& output = outputs_[o];
    std::vector<Real>& pcm = lane == 0 ? pcm_ : lanes_[lane - 1].pcm;
    // Clause 6.2.17: the downmix, and the channels that come out of it. A few slots at a time go
    // through the two, so that the downmix's matrix, 16 KB a channel, is never in memory whole.
    const int source = output_source_[o];
    if (source >= 0 && (downmix_.passes_through() || downmix_.matrix()[o][at(source)] == 1.0)) {
        output.synthesis.process(matrices[at(source)], pcm, lane_qmf(lane));
    } else {
        std::array<QmfValue, kMixedSlots * kSubbands> mixed;
        for (std::size_t first = 0; first < frame; first += mixed.size()) {
            const std::size_t count = std::min(mixed.size(), frame - first);
            const std::span<QmfValue> slots = std::span<QmfValue>(mixed).first(count);
            downmix_.mix_output(o, matrices, first, slots);
            output.synthesis.process(slots, std::span<Real>(pcm).subspan(first, count),
                                     lane_qmf(lane));
        }
    }
    const std::span<const Real> produced = convert(output, pcm, lane);
    std::vector<float>& out = pcm_channels_[o];
    out.resize(produced.size());
    for (std::size_t n = 0; n < produced.size(); ++n) {
        out[n] = output_sample(produced[n]);
    }
}

ParseResult SubstreamPcm::render(const FrameInputs& frame_inputs,
                                 std::vector<std::vector<float>>& channels,
                                 std::vector<Speaker>& speakers) {
    const int converter_phase = frame_inputs.converter_phase;
    const std::size_t channel_count = channels_.size();
    const auto frame = static_cast<std::size_t>(full_length_);
    // A-CPL's slots and decorrelators, in apply() below, take this lane too.
    executor_ = frame_inputs.executor;
    pcm_.resize(frame);
    // The stages of a channel read nothing of another's: with an executor that has
    // a second lane they run on both, each task in the space of the lane it lands on.
    Executor* const executor = frame_inputs.executor;
    prepare_lanes(executor != nullptr ? std::max<std::size_t>(executor->lanes(), 1) : 1, frame);
    // Part 2 clause 5.3's S-CPL works across the channels' inverse transforms, before the frame
    // alignment and the analysis, so a frame with it holds every channel's samples; any other frame
    // takes each channel through its transform, its alignment and its analysis before the next, in
    // one buffer. Every channel's blocks cover the frame (window_lengths()), so the buffer holds
    // none of another channel's samples.
    scpl_ = scpl_mode_ && couples_in_time(*scpl_mode_);
    if (scpl_) {
        const std::vector<ScplPart> parts =
            scpl_parts(*scpl_mode_, decoding_, has_fronts(ch_mode_), speakers_);
        coupled_time_.resize(channel_count);
        run_lanes(executor, parts.size(), [&](std::size_t p, std::size_t lane) {
            const auto samples = [&](int c) {
                return c < 0 ? std::span<Real>{} : channel_time(at(c), coupled_time_[at(c)], lane);
            };
            const std::span<Real> first = samples(parts[p].first);
            apply_scpl(parts[p], first, samples(parts[p].second));
        });
    }
    // Each channel's transform, alignment and analysis: front_end(), which apply() runs with the
    // channel's A-SPX where it can, and finish_front_ends() where not.
    front_ends_pending_ = true;

    // Clause 5.7.2: this frame's control data waits d_ctrl frames; the
    // signal now in the QMF domain is the frame's d_ctrl frames back; this frame's
    // is at the back of held_.
    // The DRC, dialnorm, dialogue enhancement and downmix gains of the frame
    // whose signal this is; none before the first one's arrives.
    DrcFrameValues drc;
    DeFrameValues de;
    DownmixValues downmix;
    MixValues mix;
    de_gain_ = frame_inputs.output.dialogue_enhancement_db;
    de_core_mode_ = false;
    de_core_pending_ = false;
    const bool due = held_.size() > static_cast<std::size_t>(control_delay_);
    if (due) {
        drc = held_.front().drc;
        de = held_.front().de;
        downmix = held_.front().downmix;
        mix = held_.front().mix;
    }
    // The downmix stage takes this frame's values before anything asks whether it passes the
    // channels through: the corrections of Part 2 clauses 4.8.5.4 and 4.8.5.5 scale channels that
    // come out as coded, and a stage that is not asked to process would never see them.
    downmix_.update(downmix);
    objects_wanted_ = frame_inputs.objects;
    prepare_outputs(frame_inputs, drc, channels);
    // Where nothing but the downmix stands between the QMF domain's channels and the output, an
    // output that takes one channel alone is made as soon as that channel is.
    // An object takes its channel, and the output level with it.
    direct_outputs_ = !frame_inputs.qmf_only && !mix.active &&
                      (frame_inputs.objects || !frame_inputs.output.output_level_dbfs) &&
                      !de_.active(frame_inputs.output.dialogue_enhancement_db, de) &&
                      decoding_ == DecodingMode::kFull;
    lane_matrices_ = one_task_each(due ? &held_.front() : nullptr);
    if (lane_matrices_) {
        history_.resize(channel_count * history_values());
    }
    for (Channel& channel : channels_) {
        if (!lane_matrices_ && channel.own.empty()) {
            channel.own.resize(ext_values());
        }
        channel.ext = lane_matrices_ ? QmfMatrix{} : QmfMatrix(channel.own);
    }
    if (due) {
        ICLFORGE_ZONE_SCOPED_N("ac4_apply");
        apply(held_.front());
        held_.pop_front();
    } else {
        finish_front_ends(direct_outputs_);
        pass_through();
    }

    // Clause 5.7.8, dialogue enhancement, then 5.7.9, the output level and
    // DRC, whose level is measured on the signal dialogue enhancement took
    // (6.2.13).
    matrices_.clear();
    for (Channel& channel : channels_) {
        matrices_.push_back(channel.out());
    }
    const double de_gain = frame_inputs.output.dialogue_enhancement_db;
    const bool enhance = de_core_mode_ ? de_core_pending_ : de_.active(de_gain, de);
    // In a presentation of several substreams the others are mixed in ahead
    // of DRC (clause 6.2.16; ERRATA, "Where the substreams are mixed").
    const bool mixing = !frame_inputs.qmf_only && mix.active;
    // DRC's side chain is the signal before dialogue enhancement: a copy of
    // it where the tool changes the signal and a curve measures it, where
    // another substream's decode mixes this one in and may measure it, and
    // where others are mixed into this one and a curve measures the mix.
    side_kept_ = (enhance && (drc.curve.has_value() || frame_inputs.qmf_only)) ||
                 (mixing && drc.curve.has_value());
    // A frame that was passed through whole is read from `ext` by the synthesis where nothing else
    // changes its matrix: no dialogue enhancement, mixing, copy of the side chain, objects or DRC
    // level gain. The stages that run (DRC's bookkeeping) do not read it. A downmix only reads it,
    // so it takes its input from `ext` too. Everywhere else the matrix is copied now, ahead of the
    // history's move, which overwrites the start of the window.
    const bool read_in_place = out_in_ext_ && !enhance && !mixing && !side_kept_ &&
                               !frame_inputs.objects && !frame_inputs.qmf_only &&
                               !frame_inputs.output.output_level_dbfs &&
                               (!downmix_.passes_through() || outputs_.size() == channels_.size());
    if (read_in_place) {
        matrices_.clear();
        for (const Channel& channel : channels_) {
            matrices_.push_back(channel.window());
        }
    } else {
        materialize_out();
    }
    std::span<const QmfMatrix> side = matrices_;
    if (side_kept_) {
        side_.resize(channels_.size());
        side_matrices_.clear();
        for (std::size_t c = 0; c < channels_.size(); ++c) {
            const QmfMatrix out = channels_[c].out();
            side_[c].assign(out.begin(), out.end());
            side_matrices_.push_back(side_[c]);
        }
        side = side_matrices_;
    }
    if (enhance && de_core_mode_) {
        // Clauses 5.8.2.1 and 5.8.2.2: y = (M_interp | I) (m, u): u, the core's L, R and C, is in
        // the matrices, and M_interp m was made when the frame's control data were applied.
        constexpr std::array<Speaker, kDeFront> kFront = {Speaker::kLeft, Speaker::kRight,
                                                          Speaker::kCentre};
        for (std::size_t k = 0; k < kFront.size(); ++k) {
            const QmfMatrix target = matrices_[at(channel_of(kFront[k]))];
            for (std::size_t i = 0; i < de_core_delta_[k].size() && i < target.size(); ++i) {
                target[i] += de_core_delta_[k][i];
            }
        }
    } else if (enhance) {
        de_.process(de_gain, de, matrices_,
                    frame_inputs.dialogue ? frame_inputs.dialogue->matrices
                                          : std::span<const QmfMatrix>{});
    }
    if (frame_inputs.objects) {
        finish_objects();
        converter_phase_ = converter_phase;
        speakers.clear();
        return {};
    }
    if (frame_inputs.qmf_only) {
        channels.clear();
        speakers.clear();
        return {};
    }
    if (mixing) {
        mix_.mix(mix, speakers_, matrices_, side, side_kept_, frame_inputs.sources);
    }
    {
        ICLFORGE_ZONE_SCOPED_N("ac4_drc");
        drc_.process(frame_inputs.output, drc, matrices_, side);
    }

    run_lanes(executor, outputs_.size(), [&](std::size_t o, std::size_t lane) {
        if (!output_made_[o]) {
            put_out(o, matrices_, lane);
        }
    });
    converter_phase_ = converter_phase;
    const std::span<const Speaker> out_speakers = downmix_.speakers();
    speakers.assign(out_speakers.begin(), out_speakers.end());
    return {};
}

ParseResult SubstreamPcm::configure_hsf(const SubstreamContext& ctx, DecodingMode decoding) {
    const std::span<const Speaker> speakers = speakers_of(ctx.ch_mode, decoding);
    if (speakers.empty() || !ctx.sf_multiplier.has_value()) {
        return fail(DecodeError::kUnsupported, "this channel mode is not decoded to PCM yet");
    }
    // Table 89: sf_multiplier 0 is 96 kHz and 1 is 192 kHz, 2 and 4 times the base rate and
    // blocks (Tables 99 to 105).
    const int multiplier = 2 << *ctx.sf_multiplier;
    const int full = ctx.frame_len_base * multiplier;
    if (hsf_multiplier_ == multiplier && full_length_ == full && ch_mode_ == ctx.ch_mode &&
        frame_rate_index_ == ctx.frame_rate_index && fs_index_ == ctx.fs_index &&
        decoding_ == decoding && transforms_.has_value()) {
        return {};
    }
    transforms_.emplace(full, multiplier);
    if (!transforms_->valid()) {
        transforms_.reset();
        return fail(DecodeError::kInvalidStream, "a frame length with no transform");
    }
    hsf_multiplier_ = multiplier;
    full_length_ = full;
    ch_mode_ = ctx.ch_mode;
    frame_rate_index_ = ctx.frame_rate_index;
    fs_index_ = ctx.fs_index;
    decoding_ = decoding;
    coding_ = AudioCoding::kChannel;
    static_dmx_ = false;
    speakers_ = speakers;
    // Clause 5.6's delay in samples at the substream's rate: Table 188's d_pcm for the base
    // rate's frame, as many times over as the frame is (ERRATA.md, "Frame alignment at 96 and 192
    // kHz").
    delay_ = kAlignmentDelay[static_cast<std::size_t>(ctx.frame_rate_index)] * multiplier;
    control_delay_ = 1;
    slots_ = 0;
    ts_in_ats_ = 1;
    hfgen_ = 0;
    // Clause 6.2.15: the converter takes the internal rate to the external one with the ratio of
    // Table 83, whose column is the same at 96 and 192 kHz.
    const ResamplingRatio ratio = resampling_ratio(ctx.frame_rate_index);
    converter_filter_.reset();
    if (ratio.up != ratio.down) {
        converter_filter_ =
            std::make_shared<const dsp::tiered::BasicResamplerFilter<Real>>(ratio.up, ratio.down);
    }
    channels_.clear();
    for (std::size_t c = 0; c < speakers_.size(); ++c) {
        // No QMF domain: a channel is its overlap buffer and its alignment delay.
        channels_.emplace_back(full_length_, static_cast<std::size_t>(delay_), 0);
    }
    time_.clear();
    matrix_space_ = {};
    history_.clear();
    ghosts_.clear();
    object_channels_.clear();
    silent_matrix_.clear();
    object_outputs_.clear();
    outputs_.clear();
    held_.clear();
    master_.reset();
    acpl_.reset();
    ajcc_.reset();
    ajoc_.reset();
    scpl_mode_.reset();
    decoded_mode_.reset();
    applied_mode_.reset();
    converter_phase_.reset();
    const double base_rate = ctx.fs_index == 0 ? 44100.0 : 48000.0;
    internal_rate_ = base_rate * static_cast<double>(multiplier) * static_cast<double>(ratio.down) /
                     static_cast<double>(ratio.up);
    outputs_valid_ = false;
    hsf_converters_.clear();
    hsf_aligned_.clear();
    hsf_mixed_.clear();
    last_spectra_.clear();
    last_lengths_.clear();
    losses_ = 0;
    return {};
}

void SubstreamPcm::configure_hsf_outputs(const SubstreamContext& ctx, const OutputConfig& output) {
    if (outputs_valid_ && add_ch_base_ == ctx.add_ch_base && downmix_target_ == output.downmix &&
        mix_lfe_ == output.mix_lfe && pro_logic_ii_ == output.pro_logic_ii) {
        return;
    }
    add_ch_base_ = ctx.add_ch_base;
    downmix_target_ = output.downmix;
    mix_lfe_ = output.mix_lfe;
    pro_logic_ii_ = output.pro_logic_ii;
    layout_.reset();
    downmix_.configure(speakers_, add_ch_base_, downmix_target_, mix_lfe_, std::nullopt,
                       pro_logic_ii_);
    hsf_converters_.clear();
    for (std::size_t o = 0; o < downmix_.speakers().size(); ++o) {
        if (converter_filter_) {
            hsf_converters_.emplace_back(std::in_place, converter_filter_);
        } else {
            hsf_converters_.emplace_back();
        }
    }
    // New converters start their grid at the next frame's phase.
    converter_phase_.reset();
    outputs_valid_ = true;
}

ParseResult SubstreamPcm::decode_hsf(const SubstreamContext& ctx, const AudioSubstream& substream,
                                     const FrameInputs& frame_inputs,
                                     std::vector<std::vector<float>>& channels,
                                     std::vector<Speaker>& speakers) {
    const ChannelElement& element = substream.element;
    // Part 1 clause 5.4: a stream with HSF data employs none of the QMF domain tools, and clause
    // 6.2.5.2 leaves it the SAP tool and the inverse transform. What follows from that is decoded;
    // what it takes away, and what the HSF text does not reach, is refused by name, before
    // anything moves on.
    if (ctx.coding != AudioCoding::kChannel) {
        return fail(DecodeError::kUnsupported,
                    "object audio at 96 or 192 kHz (no HSF text covers it)");
    }
    switch (element.kind) {
        case ElementKind::kSingle:
        case ElementKind::kPair:
        case ElementKind::k3_0:
        case ElementKind::k5X:
        case ElementKind::k7X:
            break;
        default:
            return fail(DecodeError::kUnsupported,
                        "the immersive and 22.2 channel elements at 96 or 192 kHz (no HSF text "
                        "covers them)");
    }
    if (element.codec_mode != codec_mode::kSimple) {
        return fail(DecodeError::kUnsupported,
                    "A-SPX and A-CPL at 96 or 192 kHz (Part 1 clause 5.4: HSF streams use no QMF "
                    "domain tool)");
    }
    for (const Track& track : element.tracks) {
        if (element.infos[at(track.info)].spec_frontend != 0) {
            return fail(DecodeError::kUnsupported,
                        "the speech spectral frontend at 96 or 192 kHz (the HSF extension carries "
                        "ASF data)");
        }
    }
    if (frame_inputs.qmf_only || frame_inputs.objects || !frame_inputs.sources.empty() ||
        frame_inputs.dialogue.has_value() || frame_inputs.mix.active) {
        return fail(
            DecodeError::kUnsupported,
            "mixing a presentation's substreams at 96 or 192 kHz (clause 6.2.16 has no HSF text)");
    }
    if (frame_inputs.output.dialogue_enhancement_db > 0.0 && frame_inputs.de.active &&
        frame_inputs.de.max_gain_db > 0.0) {
        return fail(DecodeError::kUnsupported,
                    "dialogue enhancement at 96 or 192 kHz (a QMF domain tool, clause 5.7.8.1)");
    }
    if (frame_inputs.drc.curve.has_value() || frame_inputs.drc.gains.has_value()) {
        return fail(
            DecodeError::kUnsupported,
            "dynamic range compression at 96 or 192 kHz (a QMF domain tool, clause 5.7.9.1); "
            "DrcMode::kOff leaves the output level gain");
    }

    SubstreamContext pcm_ctx = ctx;
    if (auto ok = route_element(pcm_ctx, element, route_, frame_inputs.decoding); !ok) {
        return ok;
    }
    if (auto ok = configure_hsf(pcm_ctx, frame_inputs.decoding); !ok) {
        return ok;
    }
    configure_hsf_outputs(pcm_ctx, frame_inputs.output);
    const std::size_t channel_count = channels_.size();

    // Everything that can fail is checked before any channel's overlap buffer moves on.
    track_of_.assign(channel_count, -1);
    for (const DataElementRoute& part : route_.data) {
        if (part.discarded) {
            continue;
        }
        for (int k = 0; k < part.count; ++k) {
            const int channel = channel_of(part.outputs[at(k)]);
            if (channel < 0 || track_of_[at(channel)] >= 0) {
                return fail(DecodeError::kInvalidStream,
                            "a channel element that codes one channel twice");
            }
            track_of_[at(channel)] = part.first_track + k;
        }
    }
    lengths_.resize(channel_count);
    for (std::size_t c = 0; c < channel_count; ++c) {
        if (track_of_[c] < 0) {
            if (std::ranges::find(route_.silent, speakers_[c]) == route_.silent.end()) {
                return fail(DecodeError::kInvalidStream,
                            "a channel element that leaves a channel uncoded");
            }
            lengths_[c].assign(1, full_length_);
            continue;
        }
        const SfInfo& info = element.infos[at(element.tracks[at(track_of_[c])].info)];
        if (auto ok = window_lengths(pcm_ctx, info.psy, lengths_[c], hsf_multiplier_); !ok) {
            return ok;
        }
    }

    // Clause 5.1.4.2: the noise fill's generator starts each frame from sequence_counter and runs
    // through the tracks in syntax order, each track's core and then its extension.
    RandGenState noise = reset_rand_gen_state_snf(frame_inputs.sequence_counter);
    scaled_.resize(element.tracks.size());
    scaled_exponents_.assign(element.tracks.size(), 0);
    core_lines_.assign(element.tracks.size(), 0);
    for (std::size_t t = 0; t < element.tracks.size(); ++t) {
        const Track& track = element.tracks[t];
        const SfInfo& info = element.infos[at(track.info)];
        core_lines_[t] = track.data.quant_spec.size();
        if (auto ok = reconstruct_track(info, track.data, sf_gain_, noise, scaled_[t],
                                        scaled_exponents_[t], track.hsf.get());
            !ok) {
            return ok;
        }
        if (frame_inputs.release_tracks != nullptr) {
            (*frame_inputs.release_tracks)[t].data.quant_spec = {};
            if (track.hsf) {
                // The bands stay: matrix() reads them.
                (*frame_inputs.release_tracks)[t].hsf->quant_spec = {};
            }
        }
    }
    if (auto ok = matrix(pcm_ctx, element); !ok) {
        return ok;
    }
    if (frame_inputs.release_tracks != nullptr) {
        std::vector<Track>{}.swap(*frame_inputs.release_tracks);  // the tracks and their memory
    }
    decoded_mode_ = element.codec_mode;
    last_lengths_ = lengths_;
    last_kind_ = element.kind;
    last_drc_ = frame_inputs.drc;
    last_drc_.reset = false;
    last_de_ = frame_inputs.de;
    last_downmix_ = frame_inputs.downmix;
    last_mix_ = frame_inputs.mix;
    losses_ = 0;
    if (frame_inputs.drc.dialnorm) {
        hsf_dialnorm_ = frame_inputs.drc.dialnorm;
    }
    ParseResult rendered = render_hsf(frame_inputs, frame_inputs.downmix, channels, speakers);
    std::swap(last_spectra_, spectra_);
    last_exponents_ = spectra_exponents_;
    return rendered;
}

ParseResult SubstreamPcm::render_hsf(const FrameInputs& frame_inputs, const DownmixValues& downmix,
                                     std::vector<std::vector<float>>& channels,
                                     std::vector<Speaker>& speakers) {
    const int converter_phase = frame_inputs.converter_phase;
    const std::size_t channel_count = channels_.size();
    const auto frame = static_cast<std::size_t>(full_length_);
    time_.resize(frame);
    hsf_aligned_.resize(channel_count);
    for (std::size_t c = 0; c < channel_count; ++c) {
        hsf_aligned_[c].resize(frame);
        // Clauses 5.5 and 5.6, at the substream's rate; clause 6.2.5.2: no QMF domain follows.
        transform_channel(c, time_);
        align_channel(c, time_, hsf_aligned_[c]);
    }

    // Clause 5.7.9.3.3's output level gain, 2^((Lout - dialnorm) / 6), the part of the DRC tool
    // that is a scalar: a stream that has sent no dialnorm yet is at the output level.
    double level_gain = 1.0;
    if (frame_inputs.output.output_level_dbfs) {
        const double lin = hsf_dialnorm_.value_or(*frame_inputs.output.output_level_dbfs);
        level_gain = std::exp2((*frame_inputs.output.output_level_dbfs - lin) / 6.0);
    }
    const auto gain = static_cast<Real>(level_gain);

    // Clause 6.2.17's downmix is a matrix on the channels' samples, whatever domain they are in.
    downmix_.update(downmix);
    const bool through = downmix_.passes_through();
    if (!through) {
        const std::vector<std::vector<double>>& matrix = downmix_.matrix();
        hsf_mixed_.resize(matrix.size());
        for (std::size_t o = 0; o < matrix.size(); ++o) {
            hsf_mixed_[o].assign(frame, Real{});
            for (std::size_t c = 0; c < channel_count && c < matrix[o].size(); ++c) {
                const double w = matrix[o][c];
                if (w == 0.0) {
                    continue;
                }
                const auto weight = static_cast<Real>(w);
                for (std::size_t i = 0; i < frame; ++i) {
                    hsf_mixed_[o][i] += weight * hsf_aligned_[c][i];
                }
            }
        }
    }
    const std::span<const Speaker> out_speakers = downmix_.speakers();
    const std::size_t outputs = out_speakers.size();
    channels.resize(outputs);
    // Part 2 clause 5.11: the converter's grid starts at the frame's phase, and moves where the
    // phase jumps.
    const auto grid = static_cast<std::int64_t>(converter_phase) * full_length_;
    const bool jumped = converter_phase_ && converter_phase != (*converter_phase_ + 1) % 5;
    for (std::size_t o = 0; o < outputs; ++o) {
        const std::vector<Real>& source = through ? hsf_aligned_[o] : hsf_mixed_[o];
        std::span<const Real> produced = source;
        if (o < hsf_converters_.size() && hsf_converters_[o]) {
            dsp::tiered::Resampler<Real>& converter = *hsf_converters_[o];
            if (!converter_phase_) {
                converter.reset(grid);
            } else if (jumped) {
                converter.rephase(grid);
            }
            converted_.clear();
            converter.process(source, converted_);
            produced = converted_;
        }
        std::vector<float>& out = channels[o];
        out.resize(produced.size());
        for (std::size_t n = 0; n < produced.size(); ++n) {
            out[n] = output_sample(gain, produced[n]);
        }
    }
    converter_phase_ = converter_phase;
    speakers.assign(out_speakers.begin(), out_speakers.end());
    return {};
}

}  // namespace iclforge::ac4::detail
