#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/output.hpp"
#include "iclforge/ac3/decoder/serving.hpp"
#include "iclforge/render/layout.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/truehd/decoder/decoder.hpp"

// The decoder configuration model: what the app's decoder controls hold, and the
// library configuration they become. One place, so the settings page, the
// engine and the tests agree on what each control means.
//
// The controls are the plan's table, row for row. The operating mode chooses
// one of §7.7's two canonical modes or the custom switches under it; the
// stereo fold is what a two-speaker layout gets (a one-speaker layout folds to
// mono, a wider one is rendered); the mix levels replace the stream's in any
// fold. Dual mono is the one control no library setting holds - the output
// stage leaves the choice of programme to its caller - so StreamDecoder
// applies it after decoding.
//
// AC-4 shares
// the stereo fold, the LFE in a fold, the concealment and the layout with
// AC-3 and E-AC-3, and has controls of its own in Ac4Settings: the
// presentation, its DRC decoder mode and output level, which decision 12
// keeps apart from E-AC-3's operating mode, dialogue enhancement, and the
// dialogue and associated audio levels.

namespace iclforge::inline v1::hearth {

// AC-4's own controls, each a field of iclforge::ac4::DecoderConfig (iclforge/ac4/decoder/decoder.hpp)
// once decoder_setup() has made one of them.
struct Ac4Settings {
    // The presentation to play: the one that carries this presentation_id,
    // else the one at this position of the table of contents, else the
    // decoder's choice by the preferences below (ETSI TS 103 190-2 clause
    // 4.8.2). A choice the stream cannot meet falls to the next.
    std::optional<int> presentation_id = std::nullopt;
    std::optional<int> presentation_index = std::nullopt;
    // The listener's language, a BCP 47 tag: a presentation in it plays
    // first. The window sets it from its own language.
    std::string language{};
    // Audio description. On, a presentation that carries it plays first and
    // its associated audio is mixed in at associated_db; off, a presentation
    // without associated audio plays first, and the associated audio of one
    // chosen by hand is not heard.
    bool audio_description = false;
    // g_assoc (ETSI TS 103 190-1 clause 6.2.16.2), 0 dB or less.
    double associated_db = 0.0;
    // g_dialog (6.2.16.1): a presentation's dialogue against its music and
    // effects, up to the maximum the stream allows.
    double dialogue_db = 0.0;
    // G_DE (5.7.8), 0 to 12 dB, up to the stream's own cap.
    double dialogue_enhancement_db = 0.0;
    // Dialogue normalisation to the output level Lout (5.7.9.3.3), which cuts
    // or boosts; off, the stream plays at its coded level and the DRC
    // compresses nothing.
    bool normalise = true;
    double output_level_dbfs = -31.0;
    // Table 161's DRC decoder mode. kDefault takes the mode the output level
    // falls in; kPortableHeadphones also prefers a presentation made for
    // headphones (b_pre_virtualized).
    iclforge::ac4::DrcMode drc = iclforge::ac4::DrcMode::kDefault;
    // A stereo fold by the stream's preferred_dmx_method (Table 150), Lo/Ro
    // where it names none, rather than by DecoderSettings::stereo_fold.
    bool preferred_downmix = false;
    // An Lt/Rt fold in its Pro Logic II form (Table 218) whatever the stream prefers. Only read
    // where the fold is Lt/Rt.
    bool pro_logic_ii = false;
    // The immersive element's own output layout (ETSI TS 103 190-2 clause
    // 5.10.2), independent of the stereo fold above and only reached when the
    // output layout does not itself fold to stereo or mono (decoder_setup()'s
    // own comment): unset plays the source's coded layout; k7X4, k7X2, k7X0,
    // k5X4 or k5X2 fold Part 2's renderer down to a narrower one, the same
    // six forge decode's own speakers= takes.
    std::optional<iclforge::ac4::DownmixTarget> immersive_layout = std::nullopt;
    // Part 2 clause 4.7: full decoding (the default) reconstructs A-CPL,
    // A-JCC and A-JOC in full; core decoding replaces or skips them for
    // low-complexity playback, and renders to the core layout alone.
    bool core_decoding = false;

    friend bool operator==(const Ac4Settings&, const Ac4Settings&) = default;
};

// TrueHD and MLP's controls. The decoder reads
// dialogue normalisation and the dynamic range words and applies neither (libs/truehd/ERRATA.md,
// entry 10), so there is no control for either, and the Decoder tab says so.
struct TruehdSettings {
    // Which substreams a decode reads: the highest of the three that carry the 2, 6 and 8 channel
    // beds (kBest), or one of them. Unset is automatic: the presentation the output decision
    // states for a decode to a local output (OutputChoice::presentation), and the highest where it
    // states none, which is a network group's decode. The layout renderer places the channels that
    // result on the output layout, panning a coded channel the layout has no speaker for.
    std::optional<iclforge::truehd::Presentation> presentation = std::nullopt;
    // What a failed check does (iclforge::truehd::Strictness): strict drops the unit and the
    // substream plays silence until its next restart header; lenient counts the failure and
    // decodes what reads, which can be wrong for the rest of the restart interval.
    bool lenient = false;

    friend bool operator==(const TruehdSettings&, const TruehdSettings&) = default;
};

// The output levels Table 161's modes cover, which the page's control spans.
inline constexpr double kAc4MinOutputLevelDbfs = -31.0;
inline constexpr double kAc4MaxOutputLevelDbfs = 0.0;

// Which of dual mono's (acmod 1+1) two unrelated programmes is heard.
enum class DualMonoChoice : std::uint8_t {
    // Channel 1 on the left and channel 2 on the right.
    kBoth,
    // Channel 1 on both.
    kFirst,
    // Channel 2 on both.
    kSecond,
};

// Which of a file's audio tracks plays when it holds more than one, which a Blu-ray remux does: TrueHD
// first, and AC-3 or E-AC-3 after it. Many outputs that take a bitstream take AC-3 or E-AC-3 and not
// TrueHD (which needs the eight-channel MAT link), and the compressed track serves those better.
enum class TrackPreference : std::uint8_t {
    // The compressed (AC-3, E-AC-3 or AC-4) track where the output decision for it is a bitstream
    // to the output Hearth has open; otherwise the best track, which is the first Hearth can play.
    kAutomatic,
    // The first track Hearth can play, whatever the output.
    kBest,
    // The first AC-3, E-AC-3 or AC-4 track, whatever the output.
    kCompressed,
};

struct DecoderSettings {
    // See TrackPreference. Applied when an item opens, as `programme` is, so it is not part of the
    // decoder configuration.
    TrackPreference track = TrackPreference::kAutomatic;
    // §7.7's operating mode. kLine and kRf each fix the dynamic range
    // handling and normalise dialogue; kCustom uses the four switches below.
    ac3::OperatingMode mode = ac3::OperatingMode::kLine;
    // kRf only: OutputConfig::rf_ceiling, in dBFS rather than the library's
    // own linear magnitude - decoder_setup() converts it, held to full scale.
    // 0.0 is OutputConfig's own default, and this has no effect outside kRf.
    double rf_ceiling_db = 0.0;
    // kCustom only: §7.7.1's partial compression, as the share of each dynrng
    // cut and boost applied, 0 to 1.
    double drc_cut = 1.0;
    double drc_boost = 1.0;
    // kCustom only: §7.7.2's compr in place of dynrng where a frame has one.
    bool heavy_compression = false;
    // kCustom only: §5.4.2.8's normalisation onto -31 dBFS.
    bool normalise_dialogue = true;
    // The fold for a two-speaker layout: kLtRt, or kLoRo for anything else.
    ac3::DownmixTarget stereo_fold = ac3::DownmixTarget::kLoRo;
    bool ltrt_phase_shift = true;
    // Whether the LFE joins a fold (where the stream allows it). One control
    // for both formats with a default for each until the listener sets it:
    // off for AC-3 and E-AC-3, whose §7.8 fold leaves it out unless asked,
    // and on for AC-4, whose downmix takes it at lfe_mixgain (ETSI TS 103
    // 190-1 clause 6.2.17).
    std::optional<bool> mix_lfe = std::nullopt;
    // Levels to fold with in place of the stream's.
    ac3::MixLevelOverride mix_levels{};
    DualMonoChoice dual_mono = DualMonoChoice::kBoth;
    // Annex C's karaoke reproduction (ETSI TS 102 366 Annex C, informative),
    // for an AC-3 stream flagged bsmod 7 with a layout wider than 1/0. The
    // library ignores it for any other stream, and E-AC-3 and AC-4 never set
    // the flag, so it is on by default: a karaoke stream played as coded sends
    // its vocals to the surround speakers. kAware reproduces L, C and R with
    // the vocals at the stream's own level (Table C.2.2); kCapable lets the
    // listener choose which vocals are heard (Table C.2.3), below; kOff plays
    // the coded channels. Annex C defines no Lt/Rt reproduction, so a stereo
    // fold of Lt/Rt is left as it is.
    ac3::KaraokeReproduction karaoke = ac3::KaraokeReproduction::kAware;
    // kCapable only: which of the stream's vocals V1 and V2 are heard.
    ac3::KaraokeVocals karaoke_vocals = ac3::KaraokeVocals::kBoth;
    // kCapable only: the level of each part against the table, in dB (Annex C.2.3's
    // "additional flexibility"; OutputConfig::karaoke_*_gain, which these become
    // in linear terms). 0 dB is Table C.2.3 as it stands. Held to
    // ac3::kKaraokeMinLevelDb..kKaraokeMaxLevelDb (iclforge/ac3/decoder/output.hpp),
    // with the bottom of the range off, and a value that is not a number is 0 dB.
    // A part raised far enough lowers
    // the others: the output stage holds each output's coefficients to a sum of 1.
    double karaoke_melody_db = 0.0;
    double karaoke_vocal1_db = 0.0;
    double karaoke_vocal2_db = 0.0;
    // The programme of a multi-programme E-AC-3 stream to play, by its
    // independent substream id; unset plays the first. A session applies it
    // when an item opens, by choosing that programme's units, so it is not
    // part of the decoder configuration.
    std::optional<int> programme = std::nullopt;
    // The associated service of an E-AC-3 stream to mix into the programme that plays (A/52
    // §E3.10): the bsmod its programme is labelled with (Table 5.7: 2 is audio description), or
    // unset for none. Mixed by the stream's own gains and pan, at associated_service_db on top. A
    // stream without that service plays as it does with none asked for (Player::decoding_settings()
    // leaves the setting out for it); one with it plays without its objects, since the service is
    // mixed into the channels.
    std::optional<int> associated_service = std::nullopt;
    double associated_service_db = 0.0;
    ac3::render::ObjectsPolicy objects = ac3::render::ObjectsPolicy::kAuto;
    // Which domain a reconstruction runs the JOC matrix in (joc.hpp): kQmf,
    // TS 103 420's own domain, or the cheaper kMdctBand, which also lags the
    // bed less (256 samples against 576). Only reaches anything when objects
    // are reconstructed at all.
    oba::joc::Domain joc_domain = oba::joc::Domain::kQmf;
    // §7.10. A player keeps a stream continuous through a damaged frame.
    ac3::ConcealmentPolicy concealment = ac3::ConcealmentPolicy::kRepeatFade;
    // Passed straight to DecoderConfig::fast_imdct: the FFT evaluation of
    // §7.9.4 step 3's inverse transform, against its reference direct form.
    bool fast_inverse_transform = true;
    Ac4Settings ac4{};
    TruehdSettings truehd{};

    friend bool operator==(const DecoderSettings&, const DecoderSettings&) = default;
};

// What `settings` make of the decoders that serve `layout`: which fold the
// decoder does and whether it reconstructs objects, and the configuration to
// build them with - AC-3's and E-AC-3's, AC-4's, whose downmix is the
// same fold, and TrueHD's.
struct DecoderSetup {
    ac3::render::Serving serving{};
    ac3::DecoderConfig config{};
    iclforge::ac4::DecoderConfig ac4{};
    iclforge::truehd::DecoderConfig truehd{};
};

[[nodiscard]] DecoderSetup decoder_setup(const DecoderSettings& settings,
                                         const render::OutputLayout& layout);

// The presentation an AC-4 decoder is asked for: DecoderSetup::ac4's
// presentation, which does not depend on the layout.
[[nodiscard]] iclforge::ac4::PresentationChoice presentation_choice(
    const DecoderSettings& settings);

// Every control's value on one line, for the diagnostics file: "line mode,
// stereo fold Lo/Ro, no LFE in folds, the stream's mix levels, ...".
[[nodiscard]] std::string describe(const DecoderSettings& settings);

// The levels the page's control for DecoderSettings::associated_service_db spans; a level outside
// them is held to the nearer.
inline constexpr double kAssociatedServiceMinDb = -12.0;
inline constexpr double kAssociatedServiceMaxDb = 12.0;

// What a decode for re-encoding uses: the programme as coded, with no dynamic
// range gain, no dialogue normalisation and no objects - the receiver applies
// its own from the metadata carried across, and a JOC stream's bed is the
// mix its objects were coded against. Only the listener's choices a receiver
// cannot make are kept: which half of a dual mono programme is heard, how a
// damaged frame is concealed, and the programme, which is the session's
// choice of units in any case.
[[nodiscard]] DecoderSettings transcode_settings(const DecoderSettings& listener);

}  // namespace iclforge::hearth
