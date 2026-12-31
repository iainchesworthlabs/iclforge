#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ac4_objects_core.hpp"
#include "iclforge/ac3/encoder/plan.hpp"
#include "iclforge/ac4/io/carriage.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/ac4/encoder/encoder.hpp"

// The AC-4 page's choices, Qt-free so that iclforge-forge-gui-tests can hold them to the two
// things they must agree on: the iclforge::ac4::EncoderConfig the page encodes with and
// the `forge ac4-encode` tokens it echoes, each spelled as forge's parser
// reads it (apps/forge/cli/src/support.cpp). A choice at the command's own default
// echoes nothing, so a plain encode's command line stays plain.
//
// What the page leaves to the command line: hybrid dialogue enhancement, a further
// substream's own dialogue enhancement and codec mode, how a dialogue substream is
// mixed, a presentation's identifiers and associated pan, per-mode DRC profiles
// and transmitted gains, Lt/Rt's own mix levels, the downmix corrections, the LFE
// mix, I-frames at named frames or fragment boundaries, the syntax trace and every
// experimental= tool that is not a layout. The page encodes each source as a
// substream in its own layout, as `ac4-encode` takes a WAV file; in object mode, the
// objects of its sources as `atmos-encode ... codec=ac4` takes them (the last
// section).

namespace forge_gui {

struct Ac4Choice {
    std::string_view token;  // what follows the key= in forge's grammar
    std::string_view label;  // what the page shows
};

// Part 1 Table 83's frame rates at 48 kHz; index 13, the 2 048-sample frame,
// is the default and the only one at 44.1 kHz.
inline constexpr std::array<Ac4Choice, 14> kAc4FrameRates{{
    {"23.976", "23.976 fps"}, {"24", "24 fps"},         {"25", "25 fps"},
    {"29.97", "29.97 fps"},   {"30", "30 fps"},         {"47.95", "47.95 fps"},
    {"48", "48 fps"},         {"50", "50 fps"},         {"59.94", "59.94 fps"},
    {"60", "60 fps"},         {"100", "100 fps"},       {"119.88", "119.88 fps"},
    {"120", "120 fps"},       {"native", "Native (2 048-sample frames)"},
}};
inline constexpr std::size_t kAc4NativeFrameRate = 13;

inline constexpr std::array<Ac4Choice, 3> kAc4RateModes{{
    {"constant", "Constant"}, {"average", "Average"}, {"variable", "Variable"}}};

// Index 0 lets the encoder choose by the rate (iclforge::ac4::CodecMode::kAuto).
inline constexpr std::array<Ac4Choice, 6> kAc4CodecModes{{
    {"auto", "Automatic (by bit rate)"},
    {"simple", "SIMPLE"},
    {"aspx", "ASPX"},
    {"aspx-acpl-1", "ASPX_ACPL_1"},
    {"aspx-acpl-2", "ASPX_ACPL_2"},
    {"aspx-acpl-3", "ASPX_ACPL_3"},
}};

// Part 1 Table 156.
inline constexpr std::array<Ac4Choice, 7> kAc4LoudnessPractices{{
    {"ebu-r128", "EBU R 128"},
    {"atsc-a85", "ATSC A/85"},
    {"arib-tr-b32", "ARIB TR-B32"},
    {"freetv-op59", "Free TV OP-59"},
    {"manual", "Manual"},
    {"consumer-leveller", "Consumer leveller"},
    {"not-indicated", "Not indicated"},
}};

// Part 1 Table 160's profiles, as drc= names them.
inline constexpr std::array<Ac4Choice, 5> kAc4DrcProfiles{{
    {"film-standard", "Film standard"},
    {"film-light", "Film light"},
    {"music-standard", "Music standard"},
    {"music-light", "Music light"},
    {"speech", "Speech"},
}};

// Part 1 Table 149 (cmixlev=) and Table 149a (surmixlev=); "off" is a gain of
// 0, -infinity dB.
inline constexpr std::array<Ac4Choice, 8> kAc4CentreLevels{{
    {"+3", "+3 dB"}, {"+1.5", "+1.5 dB"}, {"0", "0 dB"},   {"-1.5", "-1.5 dB"},
    {"-3", "-3 dB"}, {"-4.5", "-4.5 dB"}, {"-6", "-6 dB"}, {"off", "Off"},
}};
inline constexpr std::array<Ac4Choice, 6> kAc4SurroundLevels{{
    {"0", "0 dB"}, {"-1.5", "-1.5 dB"}, {"-3", "-3 dB"}, {"-4.5", "-4.5 dB"}, {"-6", "-6 dB"},
    {"off", "Off"},
}};

// Part 1 Table 150, as dmixmod= names it.
inline constexpr std::array<Ac4Choice, 4> kAc4PreferredDownmixes{{
    {"loro", "Lo/Ro"}, {"ltrt", "Lt/Rt"}, {"pl2", "Lt/Rt (Pro Logic II)"},
    {"none", "Not indicated"}}};

// How a decoder raises the dialogue, as dialogue-method= names it.
inline constexpr std::array<Ac4Choice, 3> kAc4DialogueMethods{{
    {"independent", "Each channel"},
    {"mid", "The Mid of L and R"},
    {"cross", "A mix that follows the stem"},
}};
inline constexpr std::array<int, 4> kAc4DialogueMaxGains{3, 6, 9, 12};

// How an object stream is coded (iclforge::ac4::ObjectCoding), as atmos-encode's coding=
// names it: index 0, A-JOC, is the default.
inline constexpr std::array<Ac4Choice, 2> kAc4ObjectCodings{{
    {"ajoc", "A-JOC (a downmix and the matrices that rebuild the objects)"},
    {"direct", "Direct-coded (each object a channel of its own)"},
}};

// The additional pair of a 7.0 or 7.1 source, as experimental= names it: a file of 7
// or 8 channels does not say which it holds.
inline constexpr std::array<Ac4Choice, 3> kAc4SevenX{
    {{"7x-back", "Back"}, {"7x-wide", "Wide"}, {"7x-top-front", "Top front"}}};

// Part 2 clause 6.2.9.8 (height-downmix=) and Table 129 (height-gain=).
inline constexpr std::array<Ac4Choice, 3> kAc4HeightDownmixes{
    {{"front", "Front"}, {"surround", "Surround"}, {"front-and-surround", "Front and surround"}}};
inline constexpr std::array<Ac4Choice, 8> kAc4HeightGains{{{"0", "0 dB"},
                                                           {"-1.5", "-1.5 dB"},
                                                           {"-3", "-3 dB"},
                                                           {"-4.5", "-4.5 dB"},
                                                           {"-6", "-6 dB"},
                                                           {"-9", "-9 dB"},
                                                           {"-12", "-12 dB"},
                                                           {"off", "Off"}}};

// Part 1 Table 91's content classifiers, as substreamN-content= names them.
inline constexpr std::array<Ac4Choice, 8> kAc4Contents{{
    {"main", "Complete main"},
    {"music-and-effects", "Music and effects"},
    {"visually-impaired", "Visually impaired"},
    {"hearing-impaired", "Hearing impaired"},
    {"dialogue", "Dialogue"},
    {"commentary", "Commentary"},
    {"emergency", "Emergency"},
    {"voice-over", "Voice-over"},
}};

// Part 2 Table 53's presentation_config, those whose substreams are inputs: 1 and 4 play a
// dialogue enhancement substream, which the page does not make.
inline constexpr std::array<Ac4Choice, 5> kAc4PresentationConfigs{{
    {"", "One substream"},
    {"0", "Music and effects, then dialogue"},
    {"2", "Main, then associated audio"},
    {"3", "Music and effects, dialogue, then associated audio"},
    {"5", "Roles by each substream's content"},
}};

inline constexpr std::size_t kAc4MaxSubstreams = 32;
inline constexpr std::size_t kAc4MaxPresentations = 64;

// One source as a substream: substreamN-content=, -language=, -bitrate= and -emdf=.
struct Ac4SubstreamSettings {
    std::optional<std::size_t> content;  // into kAc4Contents
    std::string language;                // a BCP 47 tag, empty for none
    int bitrate_kbps = 0;                // 0 shares what the others leave
    std::vector<iclforge::ac4::EmdfPayload> emdf{};  // in each frame's metadata
};

// One presentation: presentationN=, -config=, -name=, -dialnorm=, -gains=, -main-gain=,
// -main-centre-gain=, -main-front-gain= and -emdf=.
struct Ac4PresentationSettings {
    std::vector<int> substreams;        // from 1, in the order its configuration gives them roles
    std::size_t config = 0;             // into kAc4PresentationConfigs
    std::string name;                   // an alternative presentation's, UTF-8
    std::optional<double> dialnorm_db;  // dB below full scale; unset, the stream's
    // Each substream's group gain in dB, 0 or below, -infinity for off; empty for 0 throughout.
    std::vector<double> gains_db{};
    // The main audio's gains beside associated audio: all of it, C, and L and R.
    std::optional<double> main_db{};
    std::optional<double> main_centre_db{};
    std::optional<double> main_front_db{};
    std::vector<iclforge::ac4::EmdfPayload> emdf{};  // in an EMDF payloads substream
};

struct Ac4EncodeSettings {
    std::size_t frame_rate = kAc4NativeFrameRate;  // into kAc4FrameRates
    std::size_t rate_mode = 0;                     // into kAc4RateModes
    std::size_t codec_mode = 0;                    // into kAc4CodecModes
    // dialnorm=: 0 to 31.75 dB below full scale in steps of 0.25, or
    // measured from the programme.
    double dialnorm_db = 31.0;
    bool measure_dialnorm = false;
    std::optional<std::size_t> loudness;          // into kAc4LoudnessPractices; unset, none sent
    std::optional<std::size_t> drc;               // into kAc4DrcProfiles; unset, no DRC
    std::optional<std::size_t> centre_level;      // into kAc4CentreLevels; unset, the default
    std::optional<std::size_t> surround_level;    // into kAc4SurroundLevels
    std::optional<std::size_t> preferred_downmix; // into kAc4PreferredDownmixes
    // Dialogue enhancement: the channels that carry dialogue alone, or a stem, a WAV file of
    // the dialogue in the first source's channels. A stem with no channel named is for each of
    // L, R and C that the source has.
    std::string dialogue_stem;
    bool dialogue_left = false;
    bool dialogue_right = false;
    bool dialogue_centre = false;
    std::size_t dialogue_method = 0;    // into kAc4DialogueMethods
    std::size_t dialogue_max_gain = 2;  // into kAc4DialogueMaxGains; 9 dB
    int iframe_interval = 24;
    bool crc = true;  // a raw stream's Annex G CRC; an MP4 sample has none
    // Object mode's one choice of its own, into kAc4ObjectCodings; what it shares
    // with the channels' encode is the dialnorm and the CRC.
    std::size_t object_coding = 0;
    // The layouts whose streams no other decoder has checked, which the command line takes
    // under experimental= names: 3.0, 7.X, 7.X.4, 9.X.4 and 22.2.
    bool experimental_layouts = false;
    std::size_t seven_x = 0;                    // into kAc4SevenX
    std::optional<std::size_t> height_downmix;  // into kAc4HeightDownmixes; unset, none sent
    std::optional<std::size_t> height_gain;     // into kAc4HeightGains
    // Of each source, by its position; a source past the end has the defaults.
    std::vector<Ac4SubstreamSettings> substreams;
    std::vector<Ac4PresentationSettings> presentations;
};

// A source as the page encodes it.
struct Ac4SourceShape {
    std::string name;  // what substreamN= names it by
    std::size_t channels = 0;
};

[[nodiscard]] bool ac4_downmix_named(const Ac4EncodeSettings& settings);
[[nodiscard]] bool ac4_dialogue_named(const Ac4EncodeSettings& settings);

// The trailing tokens of `forge ac4-encode <in> <out> <kbps>` for these
// settings, the output an MP4 file where `mp4`.
[[nodiscard]] std::vector<std::string> ac4_cli_tokens(const Ac4EncodeSettings& settings, bool mp4);

// The tokens the sources add to those: the experimental= names of their layouts, each further
// source as substreamN=, and what the settings say of each substream and presentation. Without
// `with_files`, no substreamN= (a project holds its sources by itself).
[[nodiscard]] std::vector<std::string> ac4_source_tokens(const Ac4EncodeSettings& settings,
                                                         std::span<const Ac4SourceShape> sources,
                                                         bool with_files = true);

// What one `key=value` of the line does to these settings: the inverse of ac4_cli_tokens and of
// ac4_object_cli_tokens, which is how a project file's AC-4 options reach the page. `key` is the
// command's own word and `value` its text, as forge's parser reads them.
//
//   kApplied   the setting holds the value.
//   kNotHeld   the command takes this key, or this value of it, and the page has no control for it
//              (lfemix=, programme2-*, experimental=; codec-mode=scpl): the settings are unchanged.
//   kBadValue  a key the page holds, with a value the command would refuse: unchanged.
//
// A key the command does not know is kNotHeld too: the caller keeps it, as a project does for a
// newer version's.
enum class Ac4OptionResult : std::uint8_t { kApplied, kNotHeld, kBadValue };

[[nodiscard]] Ac4OptionResult ac4_apply_option(Ac4EncodeSettings& settings, std::string_view key,
                                               std::string_view value);

// Whether `text` can be a substream's language tag: letters, digits and hyphens, at most the 63
// bytes content_type() holds.
[[nodiscard]] bool ac4_language_tag(std::string_view text);

// The payloads of `text`, "<id>:<hex bytes>" each, separated by spaces or commas; empty for an
// empty text, nothing where one does not read. ac4_emdf_text() writes such a text.
[[nodiscard]] std::optional<std::vector<iclforge::ac4::EmdfPayload>> ac4_emdf_list(
    std::string_view text);
[[nodiscard]] std::string ac4_emdf_text(std::span<const iclforge::ac4::EmdfPayload> payloads);

// A gain of 0 dB or below, or "off", and a comma-separated list of them; nothing where the text is
// not that. ac4_gain_text() writes one.
[[nodiscard]] std::optional<double> ac4_cut_gain(std::string_view text);
[[nodiscard]] std::optional<std::vector<double>> ac4_cut_gains(std::string_view text);
[[nodiscard]] std::string ac4_gain_text(double db);
[[nodiscard]] std::string ac4_gains_text(std::span<const double> gains_db);

// "1, 2" as the substreams a presentation plays, from 1; nothing where it is not such a list.
[[nodiscard]] std::optional<std::vector<int>> ac4_substream_list(std::string_view text);

// The keys ac4_apply_option holds, in the order ac4_cli_tokens writes them (coding, which is
// object mode's, last), the numbered families by their first member.
[[nodiscard]] const std::vector<std::string_view>& ac4_option_keys();

// Why ac4-encode refuses these settings for a source of `channels` channels at
// `sample_rate_hz` before it reads the audio, in its words; nothing where it
// does not. The encoder's own refusals (iclforge::ac4::Encoder::refusal_reason) come
// after this.
[[nodiscard]] std::optional<std::string> ac4_settings_refusal(const Ac4EncodeSettings& settings,
                                                              std::size_t channels,
                                                              int sample_rate_hz);

// The same for sources of these channel counts, a substream each.
[[nodiscard]] std::optional<std::string> ac4_settings_refusal(const Ac4EncodeSettings& settings,
                                                              std::span<const std::size_t> channels,
                                                              int sample_rate_hz);

// The encoder's input channels for a source of `channels` channels; empty where AC-4 does not
// take it, or takes it only with experimental_layouts.
[[nodiscard]] std::vector<iclforge::ac4::Speaker> ac4_source_speakers(
    const Ac4EncodeSettings& settings, std::size_t channels);

// The layout's name, "7.1.4".
[[nodiscard]] std::string ac4_source_layout(const Ac4EncodeSettings& settings,
                                            std::size_t channels);

// The configuration ac4-encode builds from the same tokens, for a source of
// `channels` channels, before it measures anything: dialnorm is the page's
// value, and the loudness values dialnorm=auto and loudness= measure are the
// caller's to add (iclforge::apps::measure_ac4_programme).
[[nodiscard]] iclforge::ac4::EncoderConfig ac4_encoder_config(const Ac4EncodeSettings& settings,
                                                    int channels, int sample_rate_hz,
                                                    int bitrate_kbps);

// The same for sources of these channel counts, the first the programme and a substream each.
[[nodiscard]] iclforge::ac4::EncoderConfig ac4_encoder_config(const Ac4EncodeSettings& settings,
                                                              std::span<const std::size_t> channels,
                                                              int sample_rate_hz, int bitrate_kbps);

// --- A take from a capture device -----------------------------------------------
//
// `forge record` and `forge live` with codec=ac4 take the layout, the rate, a
// dialnorm in whole dB (1 to 31) and drc=, and write AC-4's defaults for the rest: a
// take has no whole programme to measure either. The page's take does the same.

// The page's setting that a take has no option for, in a sentence's middle; nothing
// where the settings are a take's.
[[nodiscard]] std::optional<std::string> ac4_take_refusal(const Ac4EncodeSettings& settings);

// The settings as the metadata a take's plan carries: its dialnorm and DRC profile.
// The settings are a take's (ac4_take_refusal says nothing).
[[nodiscard]] iclforge::ac3::plan::Metadata ac4_take_metadata(const Ac4EncodeSettings& settings);

// The same as `forge live`'s and `forge record`'s tokens; empty at the defaults.
[[nodiscard]] std::vector<std::string> ac4_take_cli_tokens(const Ac4EncodeSettings& settings);

// The practice loudness= names, where it names one.
[[nodiscard]] std::optional<iclforge::ac4::LoudnessPractice> ac4_loudness_practice(
    const Ac4EncodeSettings& settings);

// --- Object mode ---------------------------------------------------------------
//
// Objects under the AC-4 codec are written by `forge atmos-encode ... codec=ac4`
// (apps/shared/media/src/ac4_objects_core.hpp), which takes fewer options than the channels'
// ac4-encode: an object stream is written at frame_rate_index 13 in a constant
// rate, and the loudness values, DRC, the stereo downmix and dialogue enhancement
// describe channels. What it takes is the coding (coding=), the dialnorm in whole
// dB (dialnorm=, 1 to 31, as atmos-encode reads it) and a raw stream's CRC
// (crc=). The other settings stay as they were, unread, for when the codec is
// channels again.

// The dialnorm object mode sends, in dB below full scale: the setting where it is
// a whole number from 1 to 31, nothing where it is measured, fractional or 0.
[[nodiscard]] std::optional<int> ac4_object_dialnorm(const Ac4EncodeSettings& settings);

// The trailing tokens of `forge atmos-encode <in> <out> <kbps> ... codec=ac4`
// for these settings, without the codec=ac4 itself: coding=direct, a dialnorm
// off 31, and crc=off on a raw stream. Empty at every default.
[[nodiscard]] std::vector<std::string> ac4_object_cli_tokens(const Ac4EncodeSettings& settings,
                                                             bool mp4);

// Why atmos-encode refuses these settings for objects before it reads the audio,
// in its words; nothing where it does not.
[[nodiscard]] std::optional<std::string> ac4_object_settings_refusal(
    const Ac4EncodeSettings& settings);

// What E9's writer is given for these settings at `sample_rate_hz` and
// `bitrate_kbps`: the coding and the dialnorm, and the rest at the writer's own.
[[nodiscard]] iclforge::apps::Ac4ObjectsParams ac4_objects_params(const Ac4EncodeSettings& settings,
                                                             std::uint32_t sample_rate_hz,
                                                             int bitrate_kbps);

}  // namespace forge_gui
