#pragma once

#include <algorithm>
#include <array>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "iclforge/ac4/decoder/decoder.hpp"
#include "tiered/qmf.hpp"
#include "tiered/resampler.hpp"
#include "tiered/synthesis.hpp"
#include "decoder/pcm/acpl.hpp"
#include "decoder/pcm/asf_reconstruct.hpp"
#include "decoder/pcm/ajcc.hpp"
#include "decoder/pcm/ajoc.hpp"
#include "decoder/pcm/aspx.hpp"
#include "decoder/pcm/de.hpp"
#include "decoder/pcm/downmix.hpp"
#include "decoder/pcm/drc.hpp"
#include "decoder/pcm/immersive.hpp"
#include "decoder/pcm/mixer.hpp"
#include "decoder/pcm/routing.hpp"
#include "decoder/pcm/stereo.hpp"
#include "decoder/syntax/channel_elements.hpp"
#include "decoder/syntax/context.hpp"
#include "decoder/syntax/substream.hpp"

// One audio substream's reconstruction, frame after frame, along Part 1
// Figure 9 of ETSI TS 103 190-1 V1.4.1: the audio spectral frontend (clause
// 5.1), stereo and multichannel processing (5.3), the inverse transform with
// block switching (5.5) and frame alignment (5.6), then the QMF domain (5.7):
// analysis, companding, A-SPX, A-CPL and synthesis, for what this version
// decodes: the mono, pair, 3.0, 5.X and 7.X elements in every codec mode Part
// 1 gives them, SIMPLE, ASPX and the A-CPL modes; and the immersive element of
// the 7.X.4 modes along Part 2 Figure 5 of ETSI TS 103 190-2 V1.3.1, with its
// SMP (clause 5.2), S-CPL between the inverse transform and the analysis
// (5.3, pcm/immersive.hpp), A-SPX with its gains (4.8.3.11), A-CPL (5.5) and
// A-JCC (5.6, pcm/ajcc.hpp), in full or core decoding (4.7). What it does not
// decode yet it refuses with DecodeError::kUnsupported.
//
// Every codec mode passes through the QMF banks, SIMPLE included, as Figure
// 9 draws it, so the decoder's delay is one for all of them: d_pcm, the QMF
// pair's 577 samples and the ts_offset_hfgen slots of history the synthesis
// works behind (5.7.1), 352 + 577 + 384 samples at frame_rate_index 13. The
// LFE goes through the banks with the rest and nothing else touches it there:
// companding, A-SPX and A-CPL leave it out (Tables 212 to 214).
//
// At every frame_rate_index but 13 the frame is coded at an internal rate, and
// the sample rate converter (Part 1 clause 6.2.15, libs/dsp/src/tiered/
// resampler.hpp) takes the synthesis's output to 48 kHz, its phase locked to
// sequence_counter as Part 2 clause 5.11 locks it.
//
// Before the synthesis, the output processing the system configures
// (OutputConfig): dialogue enhancement (clause 5.7.8, pcm/de.hpp), then the
// output level and DRC (clause 5.7.9, pcm/drc.hpp), whose level is measured on
// the signal before dialogue enhancement (6.2.13), then the downmix (6.2.17,
// pcm/downmix.hpp), for the immersive element Part 2's channel renderer
// (clause 5.10.2, pcm/renderer.hpp), after which only the channels that come
// out are synthesised. Their values are held with the rest of the frame's control data
// until its signal reaches the QMF domain (5.7.2).
//
// A presentation of several substreams (Part 1 clause 6.2.16, Part 2 clause
// 4.8.4) decodes each of the others only as far as the QMF domain, after its
// dialogue enhancement (FrameInputs::qmf_only, then qmf_output()), and mixes
// them into the main or music and effects substream's channels ahead of its
// DRC (pcm/mixer.hpp); a hybrid dialogue enhancement method takes the
// dialogue enhancement substream's channels as its waveform. The output stages
// then run once, on the mix.
//
// A substream at 96 or 192 kHz (Part 1 clause 5.4, sf_multiplier) takes another way: its spectral
// frontend reads the core's lines and, from the HSF extension substream, the lines beyond
// 24 kHz, into transforms two or four times as long (clause 5.5.3, Tables 99 to 108), and its
// SIMPLE codec mode has none of the QMF domain tools, so the inverse transform's output is
// delayed by clause 5.6 and goes to the sample rate converter of clause 6.2.15 with no
// analysis or synthesis (decode_hsf(), render_hsf()). Of the output stages that clause 6.2.5.2
// leaves it, the output level gain (clause 5.7.9.3.3, a scalar) and the downmix (clause 6.2.17,
// a matrix on samples) apply; dialogue enhancement, the compression curve and gains of DRC,
// the A-SPX and A-CPL codec modes, mixing a presentation's substreams, the speech spectral
// frontend and the immersive, 22.2 and object elements are QMF-domain tools or have no HSF
// text, and are refused by name.
//
// An object audio substream (Part 2 clause 6.2.3) decodes its element the same
// way, in the layout pcm_layout() gives it (pcm/routing.hpp): an A-JOC
// substream's downmix, whose objects A-JOC makes after A-SPX in full decoding
// (pcm/ajoc.hpp), or a direct-coded substream's objects, the channels of its
// element. With FrameInputs::objects, decode() then puts out each object's
// PCM, with the output level gain alone (clause 5.7.9.3.3), in object order:
// the LFE first, then the upmix objects, or in core decoding the downmix's
// signals in QinAJOC's order (a static downmix's L, R, C, Ls and Rs), or the
// element's channels L, R, C, Ls and Rs as it has them.

namespace iclforge::inline v1::ac4::detail {

// What decode() takes besides the substream: the frame's place in the stream,
// the output processing the system asks for, and what the frame's metadata
// gives it.
struct FrameInputs {
    int sequence_counter = 0;
    int converter_phase = 0;  // Part 2 clause 5.11's phi_t
    // The first frame decoded since a change of source (Part 1 clause
    // 4.3.3.2.2), which is read without the values of the frames before it.
    bool new_source = false;
    OutputConfig output{};
    DrcFrameValues drc{};
    DeFrameValues de{};
    DownmixValues downmix{};
    DecodingMode decoding = DecodingMode::kFull;  // Part 2 clause 4.7
    // A substream another's decode() mixes in: decode() stops in the QMF
    // domain after dialogue enhancement and puts out nothing; qmf_output()
    // then gives the frame's matrices.
    bool qmf_only = false;
    // For the substream the others are mixed into: this frame's mixing, held
    // with its control data, and each other substream's qmf_output() of this
    // frame, whose signal is of the same frame as this one's.
    MixValues mix{};
    std::span<const MixSource> sources{};
    // The dialogue enhancement substream's qmf_output() of this frame, the
    // waveform of a hybrid dialogue enhancement method (clause 5.7.8.9).
    std::optional<MixSource> dialogue{};
    // An object audio substream: decode() puts out its objects' PCM in
    // `channels`, in object order, and no speakers.
    bool objects = false;
    // The substream's own tracks, where the caller holds them and needs them no more after the
    // frame: decode() frees them once the reconstruction and the stereo and multichannel steps
    // have read them, before the QMF stages (about 23 KB a channel pair at 2048 samples).
    std::vector<Track>* release_tracks = nullptr;
    // Where the substream may run a frame's per-channel stages on another thread
    // (DecoderConfig::executor); null runs them on the caller's.
    Executor* executor = nullptr;
};

class SubstreamPcm {
   public:
    // Decodes one frame of `substream`, read under `ctx`, to planar PCM in
    // `channels` (one vector per output channel, full scale 1.0) and names the
    // channels in `speakers`, in speakers_of()'s order. A frame is
    // frame_len_base samples at frame_rate_index 13, and otherwise as many as
    // the converter gives at the frame's phase: at 29.97 fps 1 601 or 1 602. A
    // substream whose channel mode or frame length differs from the last
    // frame's starts from silence.
    [[nodiscard]] ParseResult decode(const SubstreamContext& ctx, const AudioSubstream& substream,
                                     const FrameInputs& frame,
                                     std::vector<std::vector<float>>& channels,
                                     std::vector<Speaker>& speakers);

    // A frame of output for a frame that would not decode, as `policy` says:
    // silence, or the last good frame repeated, fading 20 dB for each 32 ms
    // lost in a row, through the frame's own inverse transform and output
    // stages, the QMF domain passing it through. Fails before any frame has
    // decoded.
    [[nodiscard]] ParseResult conceal(ConcealmentPolicy policy, const FrameInputs& frame,
                                      std::vector<std::vector<float>>& channels,
                                      std::vector<Speaker>& speakers);

    // Whether a frame has decoded since the last configuration, which
    // concealment needs.
    [[nodiscard]] bool can_conceal() const noexcept {
        return !last_spectra_.empty() && last_spectra_.size() == channels_.size();
    }

    // Silence in every overlap buffer, delay line and filter bank, and no
    // control data held.
    void reset();

    // The frame alignment delay, d_pcm of Table 188, in samples.
    [[nodiscard]] int alignment_delay() const noexcept { return delay_; }

    // The whole decoder's delay in samples: d_pcm, the QMF pair's 577
    // samples and ts_offset_hfgen QMF slots.
    [[nodiscard]] int delay_samples() const noexcept;

    // The same at the output rate: at every frame_rate_index but 13 the
    // converter's delay added and the sum taken through its ratio, to the
    // nearest sample (Decoder::latency_samples()).
    [[nodiscard]] int output_delay_samples() const noexcept;

    // After a decode() or conceal() with FrameInputs::qmf_only: the frame's
    // QMF-domain matrices, one per channel of the channel mode, and the same
    // before its dialogue enhancement. Valid until the next call.
    [[nodiscard]] MixSource qmf_output(int key) const noexcept;

   private:
    struct Channel {
        // Built where it stays (channels_.emplace_back): a Channel is 5 KB at double,
        // too much for a temporary.
        Channel(int full_length, std::size_t delay_samples, std::size_t out_values)
            : synthesis(full_length), delay(delay_samples, Real{}), out_count(out_values) {}

        // The QMF domain's matrix, which the output stages take: ext's first num_qmf_timeslots
        // slots. A-SPX writes each of them from a slot of ext at or after it, and the next
        // frame's history is ext's last slots, which it does not reach; the history moves to
        // the front when the next frame's render() begins, after every stage has read it.
        // Empty while `ext` is.
        [[nodiscard]] QmfMatrix out() const noexcept {
            return ext.first(std::min(out_count, ext.size()));
        }
        // What pass_through() makes `out` of: this frame's slots at the delay of A-SPX.
        [[nodiscard]] QmfMatrix window() const noexcept {
            return ext.empty() ? ext
                               : ext.subspan(static_cast<std::size_t>(aspx::kTsOffsetHfadj) *
                                                 dsp::tiered::kQmfSubbands,
                                             out_count);
        }

        dsp::tiered::ChannelSynthesis<Real> synthesis;
        std::vector<Real> delay;  // the last d_pcm samples of the previous frame
        dsp::tiered::QmfAnalysis<Real> analysis;
        // Q_low_ext (pcm/aspx.hpp): kTsOffsetHfadj + ts_offset_hfgen slots of
        // the previous frames' processed QMF matrix, then this frame's. It is `own`, or in a frame
        // that lane_matrices_ is set for, the space of the lane that takes the channel.
        QmfMatrix ext;
        std::vector<QmfValue> own;  // made by the first frame that needs it
        // Where the last frame's last slots are: in history_, or at the end of `own`.
        bool history_apart = false;
        std::size_t out_count = 0;  // out()'s values
        // Whether the last good frame codes the channel in the QMF domain alone, with silence for
        // its spectrum, and the samples of such silence since its last coded block, as far as
        // front_end() counts them.
        bool silent = false;
        int silent_samples = 0;
        AspxChannelState aspx;
    };

    // A channel that comes out, after the downmix: its synthesis bank and, at
    // every frame_rate_index but 13, its sample rate converter.
    struct Output {
        dsp::tiered::QmfSynthesis<Real> synthesis;
        std::optional<dsp::tiered::Resampler<Real>> converter;
    };

    // The QMF-domain control data of one frame, held d_ctrl frames until the
    // signal it belongs to reaches the QMF domain (5.7.2).
    struct Control {
        int codec_mode = codec_mode::kSimple;
        ElementKind kind = ElementKind::kPair;
        bool add_ch_base = false;
        bool new_source = false;  // FrameInputs::new_source, for A-SPX's time differences
        std::optional<AspxConfig> aspx_config;
        std::optional<CompandingControl> companding;
        std::vector<AspxData1ch> aspx_1ch;
        std::vector<AspxData2ch> aspx_2ch;
        std::optional<AcplFrameValues> acpl;  // dequantised when the frame was read
        std::optional<AjccFrameValues> ajcc;  // decoded when the frame was read
        std::optional<AjocFrameValues> ajoc;  // decoded and dequantised when the frame was read
        double dialogue_db = 0.0;             // G_DE, for A-JOC's dialogue enhancement
        DrcFrameValues drc;                   // the frame's DRC and dialnorm
        DeFrameValues de;                     // its dialogue enhancement
        DownmixValues downmix;                // its downmix gains
        MixValues mix;                        // its presentation's mixing
    };

    // The second channel of an aspx_data_2ch() core decoding takes the first
    // of alone (AspxUnit::first_only): its A-SPX state, which its data's
    // differences along time need, silence for its low band, and a matrix for
    // the high band nothing uses.
    struct Ghost {
        std::vector<QmfValue> ext;
        std::vector<QmfValue> out;
        AspxChannelState aspx;
    };

    // One aspx_data element's frame parameters and its channels' data and
    // matrices, for one of the units aspx_units() lists; a channel of -1 is a
    // ghost.
    struct UnitIo {
        AspxFrame frame;
        std::array<AspxChannelIo, 2> io{};
        std::array<int, 2> channels{};
        std::size_t count = 1;
    };

    // A substream at 96 or 192 kHz (ctx.sf_multiplier): refused by name for what its text does not
    // define, otherwise decoded to PCM at its own rate (decode()'s counterpart).
    [[nodiscard]] ParseResult decode_hsf(const SubstreamContext& ctx,
                                         const AudioSubstream& substream,
                                         const FrameInputs& frame_inputs,
                                         std::vector<std::vector<float>>& channels,
                                         std::vector<Speaker>& speakers);
    [[nodiscard]] ParseResult configure_hsf(const SubstreamContext& ctx, DecodingMode decoding);
    void configure_hsf_outputs(const SubstreamContext& ctx, const OutputConfig& output);
    // From the frame's spectra to its output, with no QMF domain: the inverse transform, frame
    // alignment, the output level gain and downmix, and the sample rate converter.
    [[nodiscard]] ParseResult render_hsf(const FrameInputs& frame_inputs,
                                         const DownmixValues& downmix,
                                         std::vector<std::vector<float>>& channels,
                                         std::vector<Speaker>& speakers);
    // Channel c's blocks through the inverse transform into `samples`, and the clause 5.6 delay
    // of the result into `aligned`.
    // Channel c's inverse transform to `samples`, in `scratch` where it is not the set's own
    // (a lane other than the first: render()).
    void transform_channel(std::size_t c, std::span<Real> samples,
                           dsp::tiered::TransformScratch<Real>* scratch = nullptr);
    // Makes the working space of `lane_count` lanes for frames of `frame` samples.
    void prepare_lanes(std::size_t lane_count, std::size_t frame);
    void align_channel(std::size_t c, std::span<const Real> samples, std::span<Real> aligned);

    // From the frame's spectra (spectra_ and lengths_) to its output: the
    // inverse transform, frame alignment and QMF analysis, the QMF domain with
    // the frame's control data, which the caller has made at the back of held_
    // (a Control is 7 KB, too much for a local), queued d_ctrl frames, the output
    // stages, synthesis and the converter.
    [[nodiscard]] ParseResult render(const FrameInputs& frame_inputs,
                                     std::vector<std::vector<float>>& channels,
                                     std::vector<Speaker>& speakers);
    [[nodiscard]] ParseResult configure(const SubstreamContext& ctx, DecodingMode decoding);
    // The output stages - DRC's channel groups, the downmix, and each channel
    // out's synthesis bank and converter - for add_ch_base, the immersive
    // element's presence flags and the output the system asks for, rebuilt
    // only where one of them changes.
    void configure_outputs(const SubstreamContext& ctx, const OutputConfig& output);
    [[nodiscard]] ParseResult check_control(const SubstreamContext& ctx,
                                            const ChannelElement& element);
    [[nodiscard]] UnitIo unit_io(const AspxUnit& unit, const Control& control, bool master_reset);
    [[nodiscard]] int channel_of(Speaker speaker) const noexcept;
    [[nodiscard]] ParseResult matrix(const SubstreamContext& ctx, const ChannelElement& element);
    void apply(const Control& control);
    // A-JOC on the downmix (pcm/ajoc.hpp), after A-SPX: the upmix objects in
    // full decoding, dialogue enhancement in core decoding.
    void apply_ajoc(const AjocFrameValues& values, double dialogue_db);
    // Where the object audio substream's objects come from, in object order (object_channels_),
    // and what put_object() takes of the frame.
    void prepare_objects(const FrameInputs& frame_inputs, const DrcFrameValues& drc,
                         std::vector<std::vector<float>>& channels);
    // Object `o`'s matrix to its PCM: the synthesis, the converter and the output level.
    void put_object(std::size_t o, std::span<const QmfValue> matrix, std::size_t lane);
    // Every object that is not made yet.
    void finish_objects();
    // The immersive element's A-SPX gain and core decoding's gain in place of A-CPL
    // (pcm/immersive.hpp) for one channel, after A-SPX made it with the crossover `sbx`.
    void apply_immersive_gain(int codec_mode, std::size_t channel, int sbx);
    // Core decoding's dialogue enhancement for the 9.X.4 modes' ASPX_AJCC and ASPX_ACPL_2 (clauses
    // 5.8.2.1 and 5.8.2.2): the increment of the frame `control` holds, from the core's inputs and
    // the A-JCC or A-CPL data's coefficients, into de_core_delta_.
    void core_dialogue_enhancement(const Control& control);
    // Below the crossover and everywhere in SIMPLE mode a channel's `out` is its `ext` from
    // ts_offset_hfadj on. pass_through() for the whole frame does not copy it: it leaves
    // `out_in_ext_` set, and the output stages that only read the matrix read the window of `ext`.
    // materialize_out() makes the copy where something else needs `out`.
    void pass_through();
    void pass_through(Channel& channel) const;
    void materialize_out();
    // Channel `c`'s way into the QMF domain, in lane `lane`'s space: the last slots of its `ext`
    // become the history, and the frame's spectrum goes through the inverse transform, the frame
    // alignment and the analysis into the slots after it. `overwritten` says that the caller writes
    // the whole of out() without reading any of `ext`.
    // Does nothing once front_ends_pending_ is false.
    // Where lane_matrices_ is set, `ext` becomes matrix `slot` of the lane first.
    void front_end(std::size_t c, std::size_t lane, std::size_t slot = 0, bool overwritten = false);
    // Channel `c`'s inverse transform into `time`, after room for the held samples of the frame
    // alignment. Returns the frame's samples.
    std::span<Real> channel_time(std::size_t c, std::vector<Real>& time, std::size_t lane);
    // Every channel's front_end(), where the stage that follows takes them all at once. With
    // `put`, nothing follows but the output, which takes each channel as it is.
    void finish_front_ends(bool put = false);
    // The values of a channel's `ext`, and of the history at its front.
    [[nodiscard]] std::size_t history_values() const noexcept;
    [[nodiscard]] std::size_t ext_values() const noexcept;
    // Whether each channel of this frame can go from the spectrum to the output in one task, with
    // `control` the control data that the frame takes, if any.
    [[nodiscard]] bool one_task_each(const Control* control) const;
    [[nodiscard]] dsp::tiered::QmfScratch<Real>& lane_qmf(std::size_t lane) noexcept {
        return lane == 0 ? qmf_scratch_ : lanes_[lane - 1].qmf;
    }
    // What put_out() takes of the frame: the channels it writes to, the converters' grid, and the
    // channel each output takes alone.
    void prepare_outputs(const FrameInputs& frame_inputs, const DrcFrameValues& drc,
                         std::vector<std::vector<float>>& channels);
    // Output `o` from the QMF domain's `matrices` to its PCM: the downmix, the synthesis and the
    // converter.
    void put_out(std::size_t o, std::span<const QmfMatrix> matrices, std::size_t lane);
    // `pcm` through `output`'s converter, if it has one.
    [[nodiscard]] std::span<const Real> convert(Output& output, std::span<const Real> pcm,
                                                std::size_t lane);
    // The outputs, or the objects, that take channel `c` alone.
    void put_out_channel(std::size_t c, QmfMatrix matrix, std::size_t lane);

    int full_length_ =
        0;  // the frame's samples at the internal rate: 96 and 192 kHz's are 2 and 4 times
    // 1 at 44.1 and 48 kHz, 2 at 96 kHz and 4 at 192 kHz: the substream's rate over the base rate
    // (Table 89), with which every block, the frame and the alignment delay are as long.
    int hsf_multiplier_ = 1;
    int ch_mode_ = -1;  // the element's layout: pcm_layout()'s
    // How the substream codes its audio, and an A-JOC substream's downmix.
    AudioCoding coding_ = AudioCoding::kChannel;
    bool static_dmx_ = false;
    int dmx_signals_ = 0;
    int umx_signals_ = 0;
    bool object_lfe_ = false;
    DecodingMode decoding_ = DecodingMode::kFull;
    int frame_rate_index_ = -1;
    int fs_index_ = 1;
    int delay_ = 0;
    int control_delay_ = 1;  // d_ctrl
    int slots_ = 0;          // num_qmf_timeslots
    int ts_in_ats_ = 1;      // num_ts_in_ats
    int hfgen_ = 0;          // ts_offset_hfgen
    std::optional<dsp::tiered::TransformSet<Real>> transforms_;
    std::span<const Speaker> speakers_;  // the channel mode's, speakers_of()
    std::vector<Channel> channels_;      // in speakers_'s order
    // Core decoding's ASPX_SCPL, by aspx_data_2ch() index; empty otherwise.
    std::vector<Ghost> ghosts_;
    // The immersive element's codec mode of the last frame decoded, whose
    // spectra S-CPL takes after the inverse transform, concealment's included;
    // unset for the other elements.
    std::optional<int> scpl_mode_;
    std::vector<AspxUnit> units_;        // aspx_units() of the control being applied
    std::vector<int> companded_;         // its companded_speakers(), as channel indices
    std::deque<Control> held_;
    // aspx_master_freq_scale, aspx_start_freq and aspx_stop_freq of the last
    // configuration applied, for master_reset (5.7.6.3.1.1).
    std::optional<std::array<int, 3>> master_;
    // A-CPL: the stage and its state, the quantised values DIFF_TIME refers
    // to, and the codec modes of the last frame read and of the last applied,
    // a change of which starts A-CPL from its first frame's state
    // (libs/ac4/ERRATA.md, "A change of codec mode"). The stage is 119 KB at
    // double and 65 KB at float, five decorrelators' history for the most part,
    // so it is made by the first frame whose codec mode applies A-CPL: a stream
    // with none holds none, and a stage just made is in the first frame's state.
    std::unique_ptr<AcplStage> acpl_;
    AcplQuantHistory acpl_history_;
    // The frame's A-CPL values, read before anything moves on and copied into the
    // frame's control data once it has: 4.7 KB, made with the first A-CPL frame.
    std::unique_ptr<AcplFrameValues> acpl_next_;
    // A-JCC's stage and the quantised values DIFF_TIME refers to, kept as
    // A-CPL's are; it is 169 KB at double and 103 KB at float.
    std::unique_ptr<AjccStage> ajcc_;
    AjccQuantHistory ajcc_history_;
    // A-JOC's stage, its quantised values DIFF_TIME refers to (and a copy to
    // decode a frame against).
    AjocStage ajoc_;
    AjocQuantHistory ajoc_history_;
    AjocQuantHistory ajoc_history_next_;
    // Every channel's matrix of this frame is the window of its `ext` (pass_through()), `out`
    // stale.
    bool out_in_ext_ = false;
    std::vector<QmfMatrix> ajoc_inputs_;
    std::vector<QmfMatrix> ajoc_inputs_in_place_;
    // Each object's channel in object order, or -1 for an upmix object of A-JOC's, and its
    // synthesis bank and converter; the frame's output level gain; and the matrix of the upmix
    // objects until A-JOC's first control data arrive, made if they are asked for.
    std::vector<int> object_channels_;
    std::vector<Output> object_outputs_;
    Real object_gain_{1};
    std::vector<QmfValue> silent_matrix_;
    std::optional<int> decoded_mode_;
    std::optional<int> applied_mode_;
    // The sample rate converter's filter, which every channel's converter
    // shares, and the phase of the last frame converted. Its table is kept in
    // Real (designed in double, rounded once), for the dot product to run in
    // Real.
    std::shared_ptr<const dsp::tiered::BasicResamplerFilter<Real>> converter_filter_;
    std::optional<int> converter_phase_;
    DeStage de_;
    // Core decoding of the 9.X.4 modes' ASPX_AJCC and ASPX_ACPL_2 takes dialogue enhancement from
    // this tool instead (Part 2 clauses 5.8.2.1 and 5.8.2.2): apply() makes the increment of the
    // frame it applies, which render() adds to the core's L, R and C where the frame's dialogue
    // enhancement acts.
    std::unique_ptr<DeCoreStage> de_core_;  // made by the first frame of a mode that uses it
    std::array<std::vector<QmfValue>, kDeFront> de_core_inputs_;
    std::array<std::vector<QmfValue>, kDeFront> de_core_delta_;
    double de_gain_ = 0.0;          // G_DE of the frame being rendered
    bool de_core_mode_ = false;     // the control applied this frame is such a mode's
    bool de_core_pending_ = false;  // and its increment is to be added
    DrcStage drc_;
    DownmixStage downmix_;
    MixStage mix_;
    double internal_rate_ = 48000.0;  // the rate the QMF banks run at
    bool outputs_valid_ = false;
    bool add_ch_base_ = false;
    DownmixTarget downmix_target_ = DownmixTarget::kAsCoded;
    bool mix_lfe_ = true;
    bool pro_logic_ii_ = false;
    std::optional<ImmersiveLayout> layout_;     // the immersive element's, for the renderer
    std::vector<Output> outputs_;               // in downmix_.speakers()'s order
    // The last good frame, which concealment repeats, and the frames lost
    // since it.
    std::vector<std::vector<Real>> last_spectra_;
    std::vector<int> last_exponents_;
    std::vector<std::vector<int>> last_lengths_;
    ElementKind last_kind_ = ElementKind::kPair;
    DrcFrameValues last_drc_;
    DeFrameValues last_de_;
    DownmixValues last_downmix_;
    MixValues last_mix_;
    int losses_ = 0;
    // The matrices before dialogue enhancement, DRC's side chain, where both act.
    std::vector<std::vector<QmfValue>> side_;
    std::vector<QmfMatrix> side_matrices_;
    bool side_kept_ = false;  // whether the last frame's side chain is side_ rather than the matrices

    // One thread's working space for render()'s per-channel stages when an executor runs them on
    // more than one: the first lane uses the members below, a lane after it has one of these
    // (lanes_[lane - 1]).
    struct Lane {
        std::vector<Real> time;  // one channel's inverse transform and alignment
        std::array<std::vector<QmfValue>, 2> matrices;  // `ext` where lane_matrices_ is set
        std::vector<Real> pcm;        // an output's synthesis
        std::vector<Real> converted;  // and its converter's output
        dsp::tiered::QmfScratch<Real> qmf{};
        dsp::tiered::TransformScratch<Real> transform;
        std::unique_ptr<AspxScratch> aspx;  // made by the first A-SPX frame a lane takes a unit of
    };
    std::vector<Lane> lanes_;
    // The frame being rendered: whether its channels' front_end()s are still to be run, whether
    // S-CPL has their samples (coupled_time_), whether an output may be made before the other
    // channels are (put_out_channel()), and what put_out() takes.
    bool front_ends_pending_ = false;
    bool scpl_ = false;
    bool direct_outputs_ = false;
    bool objects_wanted_ = false;                  // FrameInputs::objects
    std::vector<std::vector<Real>> coupled_time_;  // each as channel_time() makes it
    // Whether the channels' `ext` are the lanes' (one_task_each()): the matrix of a channel is then
    // gone once its task is over, and the next channel's is in the same place, still in the cache.
    // The history of such a frame goes to history_, each channel's after the last one's.
    bool lane_matrices_ = false;
    std::vector<QmfValue> history_;
    std::array<std::vector<QmfValue>, 2> matrix_space_;  // lane 0's Lane::matrices
    std::span<std::vector<float>> pcm_channels_;
    std::vector<std::uint8_t> output_made_;
    std::vector<int> output_source_;
    std::int64_t converter_grid_ = 0;
    bool converter_jumped_ = false;
    // The executor of the frame being rendered (FrameInputs::executor), for the stages apply()
    // runs, which reach it from the control and not from the frame's inputs.
    Executor* executor_ = nullptr;

    // Scratch, kept to save an allocation per frame.
    // The QMF banks' working space, which they use one after another: the banks
    // of the substream's channels share this one.
    dsp::tiered::QmfScratch<Real> qmf_scratch_{};
    // A-SPX's per-channel matrices (16 KB at double), made by the first frame that
    // decodes A-SPX.
    std::unique_ptr<AspxScratch> aspx_scratch_;
    AspxTableCache aspx_tables_;                                // kMaxAspxElements entries
    std::vector<std::array<AspxEnvelopes, 2>> aspx_envelopes_;  // of each unit of the frame
    ElementRoute route_;
    std::vector<StereoParameters> parameters_;  // one channel data element's, 16 or 32 KiB each
    std::vector<std::vector<Real>> scaled_;     // per track, in bitstream order
    // Each track's lines are its values times 2^-exponent, and each channel's
    // spectrum alike: 0 at double and float, the track's own at Fixed32
    // (pcm/asf_reconstruct.hpp), and one exponent for tracks or channels that
    // a matrix mixes.
    std::vector<int> scaled_exponents_;
    std::vector<int> spectra_exponents_;
    // reconstruct_track()'s 2^((sf - 100) / 4), made with the substream (1 KB at float).
    ScaleFactorGains sf_gain_ = scale_factor_gains();
    // The layouts align_tracks() gives a pair with b_dual_maxsfb, and per
    // track the one it takes, or -1 for its own.
    std::vector<SfData> dual_layouts_;
    std::vector<int> dual_layout_of_;
    // At 96 and 192 kHz: each track's number of core lines, the extension's following them in
    // scaled_[t]; the output level's last dialnorm (clause 5.7.9.3.3 holds it while the stream
    // sends none); the alignment's output per channel, the downmix's, and each output's converter.
    std::vector<std::size_t> core_lines_;
    std::optional<double> hsf_dialnorm_;
    std::vector<std::vector<Real>> hsf_aligned_;
    std::vector<std::vector<Real>> hsf_mixed_;
    std::vector<std::optional<dsp::tiered::Resampler<Real>>> hsf_converters_;
    std::vector<std::vector<Real>> spectra_;  // per channel, in window order; empty for silence
    std::vector<Real> no_lines_;              // a frame of silence, for those
    std::vector<int> track_of_;               // per channel, the track its lines are in
    std::vector<Real> pcm_;
    std::vector<Real> time_;  // lane 0's Lane::time
    std::vector<Real> converted_;
    std::vector<std::vector<int>> lengths_;  // per channel, its blocks' lengths
    std::vector<QmfMatrix> matrices_;  // per channel, its `out`, for A-CPL
};

}  // namespace iclforge::ac4::detail
