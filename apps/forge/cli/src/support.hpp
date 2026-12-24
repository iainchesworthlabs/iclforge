#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <expected>
#include <filesystem>
#include <fmt/base.h>
#include <fmt/format.h>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/ac3/quality/distortion.hpp"
#include "iclforge/ac3/analysis/levels.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/output.hpp"
#include "iclforge/ac3/encoder/assignment.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/encoder/plan.hpp"
#include "iclforge/ac3/io/wav.hpp"
#include "iclforge/ac3/meta/loudness.hpp"
#include "iclforge/ac3/oba/joc.hpp"
#include "iclforge/objects/oamd.hpp"
#include "iclforge/ac3/signing/emdf_atmos_signer.hpp"
#include "iclforge/base/crypto/signing_key.hpp"
#include "ac4_objects_core.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "ac4_sync_word.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/ac4/encoder/encoder.hpp"
#include "iclforge/containers/matroska/matroska.hpp"
#include "iclforge/containers/mp4/dash.hpp"
#include "iclforge/containers/mp4/hls.hpp"
#include "iclforge/containers/mp4/mp4.hpp"
#include "iclforge/truehd/io/metadata_edit.hpp"
#include "recording_sink.hpp"
#include "associated_mix.hpp"
#include "stream_playback.hpp"

// The CLI-wide support layer: option/metadata parsing, path/stdio conventions, frame and WAV I/O,
// and level reporting shared by nearly every command in main.cpp's kCommands table. Split out of
// main.cpp (which used to define all of this in its own anonymous namespace) as the first step of
// the repo-structure review's H4 monolith split - see that review for why, and main.cpp's own
// command-table comment for the design these helpers serve.
//
// Everything here has external linkage (namespace forge_cli, not main.cpp's old anonymous
// namespace) because it is now called from a different translation unit. A few helpers that are
// genuinely private to one function's own implementation (parse_double, to_bytes,
// write_wav_f32_arg) stay out of this header entirely and live in an anonymous namespace inside
// support.cpp instead, preserving the original "internal unless something else needs it" default.
//
// Everything about layouts, coding tools and metadata itself lives in iclforge::ac3::plan, so the
// GUI cannot mean something different by "514" or by "all" than this does. What is here is argument
// shape, validation and printing - Options carries plan::Metadata verbatim rather than a second,
// CLI-specific copy of the same fields.
namespace forge_cli {

std::uint32_t parse_u32_or(std::string_view text, std::uint32_t fallback);

// A positional argument in seconds, which several stream tools take and the
// command table's own u32()/i32() accessors cannot express - `cut` in
// particular needs sub-second precision to name an access unit at all
// (1536 samples at 48 kHz is 32 ms).
double parse_seconds_or(std::string_view text, double fallback);

// --- metadata options -------------------------------------------------------
// Bare words and key=value tokens, appended after the positional arguments in
// any order, the same way 'couple' already works. Everything defaults off, so
// a command line that says nothing about metadata produces exactly the stream
// it produced before this layer existed.

// --- verbosity -------------------------------------------------------------
// Set once by main(), from the `quiet`/`verbose` tokens, and read by every
// status printer below. A global rather than another field threaded through
// every run_* signature: the two tokens are properties of the invocation, not
// of any one command's arguments, and every command already takes an Options
// it would otherwise have to reach into at ~90 separate print sites.
void set_verbosity(bool quiet, bool verbose);

// True when `verbose` was given: the progress line runs whatever the run's
// length, and the routing/source decisions name themselves as they are made.
[[nodiscard]] bool verbose_mode();

// True when `quiet` was given. Only the progress/status printers need to ask;
// everything else goes through status_stream()/status_println(), which
// already account for it.
[[nodiscard]] bool quiet_mode();

// 'live' mode=atmos only: positions=<scheme>:[<bind>:]<port>, parsed from the
// command line by parse_options. Scheme-prefixed deliberately - the
// MIDI and game-controller follow-ons land as new schemes under this
// same token ("midi:<port name>", "gamepad:<n>") rather than a new token or
// a grammar change; only "osc" exists today. bind is "127.0.0.1" (the
// default - see run_live's own comment on why loopback, not any-interface,
// is what a bare positions=osc:<port> gets) or "0.0.0.0" (positions=
// osc:any:<port>, explicit opt-in) or a dotted-quad IPv4 literal - never a
// hostname, so starting a session never blocks on DNS.
struct PositionSourceSpec {
    std::string scheme;
    std::string bind;
    std::uint16_t port = 0;
};

// What a decode lost after the first frame or unit had decoded, for `decode strict`. A frame that
// waits for a sync point (an AC-4 I-frame, a TrueHD restart header) before any has decoded is the
// start of a stream cut in the middle of a group, and is not counted.
struct DecodeLoss {
    std::size_t waiting =
        0;  // frames or units that waited for a sync point, after output had begun
    std::size_t concealed = 0;  // frames or units made in place of ones that failed (conceal=)
    std::size_t dropped =
        0;  // TrueHD: units a lenient decode could not read, or the reader skipped
    [[nodiscard]] std::size_t total() const noexcept { return waiting + concealed + dropped; }
};

// Everything a command accepts after its positional arguments, in any order.
// The metadata group is iclforge::ac3::plan::Metadata verbatim; drc_scale is decode-
// side local, because nothing an encoder is configured with corresponds to
// it; sources/map_spec describe routing rather than metadata, but share this
// same trailing-options surface (parse_options) the way dialnorm2= already
// shares it despite being layout-1+1-specific - a command that has no use
// for a field simply never sets it.
//
// One instance exists per process, filled in by parse_options, so the padding the analyzer
// counts costs nothing; the fields sit in the order of the option groups their comments
// describe, which reordering for padding would scatter.
// NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding)
struct Options {
    // Decoder side, for 'decode'.
    double drc_scale = 0.0;
    // 'decode' only: when non-empty, write a bap census (ac3/verify/
    // bap_census.hpp) to this path - how many bins each coded stream was given
    // zero bits for, over the whole decode. Empty by default, and the trace
    // that feeds it is only attached when it is set, so an ordinary decode
    // pays one null pointer and no per-block work. See the header for why this
    // has to exist before any masked comparison does.
    std::string bap_census_path;
    // The command the options were given to, and every option token of the line in the order given,
    // as parse_options read them. A run that reads TrueHD or MLP applies few options, and says which
    // of the others it was given and refuses them (commands/truehd.hpp, check_options_applied)
    // where it would otherwise accept them and drop them.
    std::string command;
    std::vector<std::string> given;
    // 'decode', 'levels' and 'loudness' of TrueHD and MLP only: the substreams to read (best, 2ch,
    // 6ch, 8ch or all; empty is best), and whether a failed check is counted instead of stopping.
    std::string truehd_presentation;
    // decode of a TrueHD Atmos stream: the speaker layout to place the objects on instead of writing
    // the channels of substream 3 (an iclforge::render::OutputLayout name or list); empty: none.
    std::string truehd_render;
    bool truehd_lenient = false;
    // `decode truehd-reading=`: the other reading of a point the specification leaves open, for
    // scoring a provisional reading (libs/truehd/ERRATA.md question 101); empty is the library's.
    std::string truehd_reading;
    // 'decode' only: `strict` makes a decode that lost frames or units after the first one decoded
    // exit with kExitInput, after writing what it could decode. Without
    // it such a decode exits 0 and warns where it always did.
    bool strict = false;
    // 'truehd-encode' only: iclforge::truehd::EncoderConfig's choices. Unset means the encoder's
    // own default.
    struct TruehdEncode {
        std::string downmix;                          // truehd-downmix=: "" or none, standard
        std::optional<int> restart_units;             // truehd-restart=
        std::optional<std::uint32_t> peak_rate_kbps;  // truehd-peak-rate=
        bool rate_lenient = false;                    // truehd-rate-check=lenient
        // truehd-bitrate=: the bitrate the stream is held to over 75 ms (the encoders), or the rate
        // the arrival model runs at (probe detail=rate; the declared peak rate when unset).
        std::optional<std::uint32_t> bitrate_kbps;
        bool shape = false;                   // truehd-rate-mode=shape (truehd-atmos only)
        std::optional<int> shape_bits;        // truehd-shape-bits=
        std::optional<int> major_sync_units;  // truehd-major-sync=
        // truehd-evo-frames= (truehd-atmos only): which of the metadata frames get an evolution
        // frame. N > 0: every N-th (1 is all, the default), 0: none, -1: the first only.
        int evo_stride = 1;
        std::optional<int> fir_order;                 // truehd-fir-order=
        bool matrix = true;                           // truehd-matrix=
        unsigned stereo_mode = 0;  // truehd-stereo-mode=: stereo, ltrt, headphone
        // truehd-downmix-gains=: the linear gains of C, Ls/Rs, LFE and Lrs/Rrs, "off" being 0.
        std::optional<std::array<double, 4>> downmix_gains;
    };
    TruehdEncode thdenc{};
    // 'truehd-atmos' only: truehd-bed= (the 7.1 bed as a WAV; empty: rendered from the objects) and
    // truehd-objects-lfe= (the first channel of the objects WAV is the LFE; the default).
    std::string thd_bed_path;
    bool thd_objects_lfe = true;
    // 'truehd-encode' and 'metadata' of TrueHD: the channel meaning of TH spec §14.1 the line names,
    // per presentation (2, 6 and 8 channels): dialogue norm, mix level, source format, the
    // control-enabled bit, and the two DRC start-up gains. Unset members are not touched.
    // Provisional, no oracle until the DEE set (libs/truehd/ERRATA.md, questions 51 to 55).
    iclforge::truehd::ChannelMeaningEdit thd_meaning{};
    // 'ac4-encode' and 'decode' of AC-4 only: when non-empty, write the
    // syntax trace to this path - one line per syntax element the encoder
    // wrote or the decoder read, frame, substream, bit offset, width, value
    // and name, tab-separated, in the shape tools/references/ac4_syntax.py's
    // `trace` command writes, so the three can be compared line by line.
    std::string syntax_trace_path;
    // 'ac4-encode' only: codec-mode=, "auto" (or empty), "simple", "aspx",
    // "aspx-acpl-1", "aspx-acpl-2", "aspx-acpl-3", "scpl", "aspx-scpl" or
    // "aspx-ajcc" (iclforge::ac4::CodecMode), and experimental=, the experimental tools
    // asked for, with the 7.X element's additional pair as "back", "wide" or
    // "top-front" (iclforge::ac4::AdditionalPair), or empty.
    std::string ac4_codec_mode;
    bool ac4_experimental_balance = false;
    bool ac4_experimental_varvar = false;
    bool ac4_experimental_interleave = false;
    bool ac4_experimental_coding_configs = false;
    bool ac4_experimental_acpl = false;
    bool ac4_experimental_three_zero = false;
    bool ac4_experimental_back_pair = false;
    bool ac4_experimental_ajcc = false;
    bool ac4_experimental_nine_x_4 = false;
    bool ac4_experimental_noise_fill = false;
    // experimental=hfr-2 or hfr-4: the efficient high frame rate mode's fraction, 1 for off
    int ac4_experimental_frame_rate_fraction = 1;
    bool ac4_experimental_twenty_two_two = false;
    std::string ac4_experimental_seven_x;
    // 'ac4-encode' only: experimental=objects, and objects=, the path of a
    // scene file that makes the WAV file's channels objects
    // (commands/ac4_encode_objects.cpp), empty for none.
    bool ac4_experimental_objects = false;
    std::string ac4_objects_path;
    // 'atmos-adm'/'atmos-iab' with codec=ac4 only: coding=, "ajoc" (default) or "direct"
    // (iclforge::ac4::ObjectCoding) - the same choice 'ac4-encode objects=<scene>' makes with the
    // scene file's own "coding" directive.
    std::optional<iclforge::ac4::ObjectCoding> ac4_atmos_coding;
    // 'decode' of AC-4 only: output-level=, the level in dBFS the stream's
    // dialnorm is taken to (iclforge::ac4::OutputConfig::output_level_dbfs), unset to
    // leave the coded level; and the DRC decoder mode drcmode= names there,
    // "off", "default", "home-theatre", "flat-panel-tv", "portable-speakers"
    // or "portable-headphones" (iclforge::ac4::DrcMode), empty for the default.
    std::optional<double> ac4_output_level;
    std::string ac4_drc_mode;
    // 'decode' of AC-4 only: dialogue-enhancement=, G_DE in dB, 0 to 12
    // (iclforge::ac4::OutputConfig::dialogue_enhancement_db).
    double ac4_dialogue_enhancement = 0.0;
    // 'decode' of AC-4 only: decoding=core, core decoding (iclforge::ac4::DecodingMode);
    // full decoding by default.
    bool ac4_core_decoding = false;
    // 'decode' of AC-4 only: speakers=, the layout Part 2's renderer takes an
    // immersive element to, "5.1", "5.1.2", "5.1.4", "7.1", "7.1.2" or
    // "7.1.4" (iclforge::ac4::DownmixTarget), empty for the source's own; a fold that
    // channels= or downmix= asks for wins.
    std::string ac4_speakers;
    // 'decode' of AC-4 only: which presentation (iclforge::ac4::PresentationChoice):
    // presentation=, a position in the table of contents; presentation-id=,
    // a presentation_id; language=, a BCP 47 tag; associated=, the associated
    // audio service, as a Table 91 content_classifier and its Table 92
    // refinement. And the mix: dialogue-gain= and associated-gain=, g_dialog
    // and g_assoc in dB (iclforge::ac4::OutputConfig::dialogue_gain_db and
    // associated_gain_db).
    std::optional<std::size_t> ac4_presentation;
    std::optional<int> ac4_presentation_id;
    std::string ac4_language;
    std::optional<int> ac4_associated;
    iclforge::ac4::AssociatedType ac4_associated_type = iclforge::ac4::AssociatedType::kAny;
    double ac4_dialogue_gain = 0.0;
    double ac4_associated_gain = 0.0;
    // 'decode' of AC-4 only: whether a downmix takes the LFE, as AC-4 does
    // unless mix-lfe=off (iclforge::ac4::OutputConfig::mix_lfe); headphones, a listener
    // on headphones, which takes the portable headphones DRC mode where the
    // output level falls in the portable range and prefers a pre-virtualized
    // presentation (OutputConfig::headphones, PresentationChoice::headphones);
    // md-compat=, the md_compat level the decoder claims (DecoderConfig::
    // level); and channels=5.1, a 7.X element folded to 5.X
    // (DownmixTarget::k5X).
    bool ac4_mix_lfe = true;
    bool ac4_headphones = false;
    int ac4_level = 7;
    bool ac4_fold_5x = false;
    // 'decode' only: the options given that one format's decode reads and
    // the other's does not, so that decode says which it ignores for the
    // stream it finds rather than ignoring them silently: AC-3's and
    // E-AC-3's (drc=, heavy, ltrt-phase=, fast-imdct, mode=, programme=,
    // bed-only, joc-domain=), and AC-4's.
    std::vector<std::string> eac3_decode_tokens;
    std::vector<std::string> ac4_decode_tokens;
    // 'ac4-encode' only: the frame rate, rate mode, I-frames and metadata
    // (iclforge::ac4::EncoderConfig) as its options set them; print_meta_usage says
    // what each takes. Where a key other commands also read (dialnorm=, drc=,
    // the mix levels, lfemix=, dmixmod=) means something else in AC-4, or
    // takes values AC-4 alone has, ac4-encode reads it into here instead.
    struct Ac4Encode {
        int frame_rate_index = 13;                           // frame-rate=
        iclforge::ac4::RateMode rate_mode = iclforge::ac4::RateMode::kConstant;  // rate-mode=
        std::optional<int> iframe_interval;                  // iframe-interval=
        std::vector<std::int64_t> iframes;                   // iframes=
        std::optional<double> fragment_seconds;              // fragment=
        // dialnorm=: 0 to 31.75 dB below full scale, in steps of 0.25 dB;
        // dialnorm=auto is plan::Metadata's measure_dialnorm.
        std::optional<double> dialnorm_db;
        std::optional<iclforge::ac4::LoudnessPractice> loudness;  // loudness=
        // drc=, and a profile of its own for any of Table 161's modes 0 to 3
        // (drc-home-theatre= and the rest); experimental=drc-gains-N.
        std::optional<iclforge::ac4::DrcProfile> drc;
        std::array<std::optional<iclforge::ac4::DrcProfile>, 4> drc_modes{};
        std::optional<int> drc_gains;
        // The downmix values, in dB: cmixlev= and lorocmixlev= alike set the
        // Lo/Ro centre gain, surmixlev= and lorosurmixlev= its surround gain.
        std::optional<double> loro_centre_db;
        std::optional<double> loro_surround_db;
        std::optional<double> ltrt_centre_db;
        std::optional<double> ltrt_surround_db;
        std::optional<double> lfe_db;                            // lfemix=
        std::optional<iclforge::ac4::PreferredDownmix> preferred_downmix;  // dmixmod=
        std::optional<double> loro_correction_db;                // loro-correction=
        std::optional<double> ltrt_correction_db;                // ltrt-correction=
        // An immersive layout's downmix to 5.X: height-downmix= (front,
        // surround or front-and-surround, where the top pairs go) and
        // height-gain= (0, -1.5, -3, -4.5, -6, -9, -12 dB or off).
        std::optional<iclforge::ac4::HeightDownmix> height_downmix;
        std::optional<double> height_db;
        // crc=on|off: whether a raw stream's sync frames carry Part 2 Annex
        // G's CRC (sync word 0xAC41), which they do unless crc=off.
        std::optional<bool> crc;
        // A substream's dialogue enhancement (iclforge::ac4::DialogueConfig):
        // dialogue-channels= (any of l, r and c), dialogue-stem=,
        // dialogue-method=, dialogue-max-gain= and dialogue-hybrid= (the
        // waveform's share, 0 to 1, which a dialogue enhancement substream
        // carries), for the positional input, and as substreamN-dialogue-...=
        // for substream N.
        struct Dialogue {
            std::optional<std::string> channels{};
            std::string stem{};
            iclforge::ac4::DialogueMethod method =
                iclforge::ac4::DialogueMethod::kChannelIndependent;
            int max_gain_db = 9;
            std::optional<double> hybrid_share{};
        };
        // Substreams, from 1, the first being the positional input:
        // substreamN= (N from 2) names another input WAV, whose channel count
        // is its layout, and substreamN-<key>= sets what iclforge::ac4::SubstreamConfig
        // takes of substream N. Substream 1's dialogue enhancement and codec
        // mode are the bare dialogue-...= and codec-mode= keys, which its
        // substream1-... spellings set too.
        struct Substream {
            std::string path{};                               // substreamN=
            std::optional<int> bitrate_kbps{};                // -bitrate=
            std::string codec_mode{};                         // -codec-mode=, as codec-mode=
            std::optional<iclforge::ac4::ContentClassifier> content{};  // -content=
            std::string language{};                           // -language=
            std::optional<int> enhances{};                    // -enhances=, a substream from 1
            Dialogue dialogue{};                              // -dialogue-...=
            std::optional<int> max_dialogue_gain_db{};        // -max-dialogue-gain=
            std::vector<double> pan_degrees{};                // -pan=
            std::vector<iclforge::ac4::EmdfPayload> emdf{};             // -emdf=, one a token
            bool named = false;                               // any substreamN token
        };
        std::vector<Substream> substreams{Substream{}};  // [N - 1]
        // Presentations, from 1: presentationN= lists the substreams it plays,
        // from 1, in Table 53's order, and presentationN-<key>= sets what
        // iclforge::ac4::PresentationConfig takes of presentation N.
        struct Presentation {
            std::vector<int> substreams{};        // presentationN=
            std::optional<int> config{};          // -config=, Table 53
            std::optional<int> id{};              // -id=
            std::optional<int> md_compat{};       // -md-compat=
            std::optional<bool> enabled{};        // -enabled=
            bool pre_virtualized = false;         // -pre-virtualized=
            std::string name{};                   // -name=
            std::optional<double> dialnorm_db{};  // -dialnorm=
            std::vector<double> gains_db{};       // -gains=
            // -main-gain=, -main-centre-gain=, -main-front-gain= and
            // -associated-pan=: the associated audio's mixing values.
            std::optional<double> main_db{};
            std::optional<double> main_centre_db{};
            std::optional<double> main_front_db{};
            std::optional<double> associated_pan{};
            std::vector<iclforge::ac4::EmdfPayload> emdf{};  // -emdf=, one a token
            bool named = false;                    // any presentationN token
        };
        std::vector<Presentation> presentations{};  // [N - 1]
    };
    Ac4Encode ac4enc{};
    // 'decode'/'monitor' only: the §7.8 output stage (ac3/decoder/output.hpp).
    // Every field defaults off, so a plain invocation still writes the coded
    // channels untouched - see channels=/downmix=/drcmode= in
    // print_meta_usage. Set straight into DecoderConfig::output.
    iclforge::ac3::OutputConfig output{};
    // Each src= occurrence, in order given - additional input sources beyond
    // the primary positional argument. encode/eac3-encode only; empty unless
    // multi-source input is in play.
    std::vector<std::string> sources;
    // lyrics= (encode, eac3-encode, ac4-encode): a lyrics file, in any format libs/lyrics reads, to
    // put beside the stream as its own UTF-8 `.lrc` (commands/lyrics.cpp). Empty for none.
    std::string lyrics_path;
    // lyrics-encoding= (with lyrics=): the code page lyrics= is read in when it is neither UTF-8
    // nor UTF-16, by its canonical name (apps/shared/text-encoding). Empty: such a file is refused.
    std::string lyrics_encoding;
    // overwrite= (lyrics-to-lrc): replace the output file where there is one. Never the file read.
    bool lyrics_overwrite = false;
    // Each offset= occurrence: (sourceIndex, seconds) - leading silence ahead
    // of that source's own audio, in the same 0-based numbering src=
    // establishes (0 = the primary positional argument, 1..N = each src= in
    // order). encode/eac3-encode only, including the classic single-file
    // path, where source 0 is the only source there is. A given sourceIndex
    // may appear more than once; the last occurrence wins (see
    // offset_samples_for).
    std::vector<std::pair<std::size_t, double>> offsets;
    // The raw map= text, if given - parsed into a plan::Assignment once the
    // sources are loaded and their channel counts are known, which
    // parse_options itself cannot do (it only sees command-line text, not
    // opened files).
    std::optional<std::string> map_spec;
    // signing-key=<path>, read by sign-objects/verify-objects/gate-objects
    // below - kept apart from those so their own comments stay about what they
    // DO rather than where the key comes from. Repeatable: verify-objects and
    // gate-objects try each in the order given (a keyring), while sign-objects
    // signs with exactly one and refuses a second. Empty means "no path given",
    // which still lets ICLFORGE_SIGNING_KEY[_FILE] supply the one key.
    std::vector<std::string> signing_keys;
    // 'probe' only: how much per-frame detail the report carries - unset for
    // the stream summary alone, "frames" for one entry per access unit,
    // "blocks" to also dump every block's coding tools and exponent
    // strategies. A string rather than an enum for the same reason
    // qc_preset below is one: parse_options only ever sees command-line text,
    // and the command that consumes it is the one that knows what the values
    // mean.
    std::optional<std::string> detail;
    // 'qc' only: which delivery gate(s) to check the measurement against -
    // one of iclforge::ac3::meta::kQcPresetNames, or "all" to check every preset.
    // Unset (measure-only, no gate) is the default - a plain
    // 'forge qc <file>' just reports the numbers, no pass/fail verdict.
    std::optional<std::string> qc_preset;
    iclforge::ac3::plan::Metadata p{};
    // Atmos object signing (atmos/atmos-path/atmos-encode). Off unless the
    // operator both asks (sign-objects) and provides a key - either
    // signing-key=<path> here, or the ICLFORGE_SIGNING_KEY[_FILE] env vars
    // load_signing_key() falls back to. The key is never stored by this tool;
    // see docs/concepts/object-signing.md.
    bool sign_objects = false;
    // 'decode'/'monitor' only: check each frame's EMDF object container
    // against signing-key= (same option sign-objects uses - a decode never
    // signs, so there is no ambiguity in sharing it) instead of just playing
    // it. Off by default: a signed-but-unchecked stream decodes exactly like
    // an unsigned one unless the operator opts in here - see
    // docs/concepts/object-signing.md.
    bool verify_objects = false;
    // 'decode'/'monitor'/'spatial' only: the licensed policy, the permissive
    // half of verify-objects. A frame whose object layer verifies against
    // signing-key= is played as objects; one that does not - another key's,
    // unsigned, altered - is played as its 5.1 bed and the decode carries on,
    // where verify-objects would refuse the command. Off by default, like
    // verify-objects; the two cannot be combined (one says "refuse", the other
    // "play the bed"). See ac3::signing::gate_atmos_stream.
    bool gate_objects = false;
    // AC-4 content signing (docs/concepts/object-signing.md, "AC-4 content signing"): a signature
    // over the whole stream, made with the operator's own key and certificate chain and carried as
    // a trailer after the last sync frame. Unlike the EMDF tag it is not per frame, and nothing
    // here is on by default: signing, checking and reporting each need their own token.
    // 'ac4-encode'/'atmos-encode codec=ac4': sign what was just written (needs content-key= and
    // content-chain=).
    bool sign_content = false;
    // 'decode'/'ac4-verify': refuse unless the signature, its chain and its trust anchor all check.
    bool verify_content = false;
    // 'decode'/'ac4-verify': say what the checks found and carry on, whatever they found.
    bool check_content = false;
    // With verify-content: accept a signature that checks out against a chain no trust-anchor= or
    // pin= vouches for. Off by default, because that is the integrity of the file against itself
    // and not the identity of its signer.
    bool unanchored_ok = false;
    // content-key=<path>: the operator's private key; content-chain=<path>, repeatable: the
    // certificates (a bundle, or several files) that vouch for it.
    std::string content_key;
    std::vector<std::string> content_chains;
    // trust-anchor=<path> (repeatable): certificates the operator trusts as the top of a chain;
    // pin=<hex> (repeatable): a certificate by SHA-1 or SHA-256 fingerprint.
    std::vector<std::string> trust_anchors;
    std::vector<std::string> pins;
    // trust-key=<path> (repeatable): a P-256 public key (PEM "PUBLIC KEY" or DER) the operator
    // trusts to sign; a chain whose leaf carries it is anchored.
    std::vector<std::string> trust_keys;
    // expect-publisher-uuid=<UUID> (repeatable): the publisher accounts the operator accepts. A
    // signature naming another is a finding in ac4-verify and a refusal in verify-content. CS spec
    // v2.6 §5.3: the UUID is not in the signing certificate, so without this it is only reported.
    std::vector<std::string> expect_publisher_uuids;
    // leaf-title=<title|any>: the `title` the signer certificate must carry (default
    // "Code/Content Signer", CS spec v2.3 §6.1 step 4); "any" checks none. Unset: the default.
    std::optional<std::string> leaf_title;
    // signed-date=<YYYY-MM-DDTHH:MM:SS>: the date written into a signature, UTC; unset: now. CS spec
    // v2.6 §5.3 says signedDate is the time of signing, so a date that is not that is warned about.
    std::optional<std::string> signed_date;
    // The signer information of CS spec v2.6 §5.3, for ac4-sign and sign-content: whom the
    // signature names as its publisher and product, and the platform it was made on. Unset: left
    // empty (publisher-uuid= is the one the specification asks for; its absence is warned about).
    std::string publisher_uuid;  // publisher-uuid=<UUID>
    std::string publisher_name;  // publisher-name=<text>
    std::optional<int> product_id;  // product-id=<n>
    std::string product_name;       // product-name=<text>
    std::string wrapper_name;       // wrapper-name=<text>
    std::string os_name;            // os-name=<text>
    std::string os_version;         // os-version=<text>
    std::string os_description;     // os-description=<text>
    // verify-time=now|signed|ignore|<YYYY-MM-DDTHH:MM:SS>: the instant every certificate must be
    // valid at. Unset, it depends on how the signature is being checked: "now", CS spec v2.6 §6.1
    // steps 3 and 4, for ac4-verify and verify-content (the strict checks), and "signed", the date
    // the signer wrote (only as good as the signer), for check-content, which reports and carries on.
    std::optional<std::string> verify_time;
    // 'fmp4' only: also write the object-stripped 5.1 companion rendition
    // into the same #EXT-X-MEDIA group, which is what Apple's HLS Authoring
    // Specification asks for alongside a CHANNELS="<N>/JOC" Atmos rendition.
    // Off by default, matching every bare token here: a plain invocation
    // writes exactly the single-rendition directory it always has, and a
    // stream with no object layer has no companion to write anyway.
    bool hls_fallback_51 = false;
    // 'metadata' only: add a field the stream does not transmit instead of
    // refusing it. Off by default because it is not an in-place edit - the
    // syncframes that gain a field are re-packed, and E-AC-3 ones get longer
    // (see iclforge::ac3::io::insert_stream_metadata), so a stream that was a
    // constant rate no longer is.
    bool insert_missing = false;
    // 'insert=next-rate': the same, and AC-3 frames go one bit rate up to make
    // the room (iclforge::ac3::io::Ac3InsertSize).
    bool insert_next_rate = false;
    // 'ts' only, both broadcast profiles: the identification values neither
    // registry's descriptor can read off the bitstream because they describe
    // how services in a multiplex RELATE, not what one elementary stream
    // contains. Unset omits the field rather than inventing a number - see
    // iclforge::containers::mpegts::ServiceInfo::mainid.
    std::optional<int> mainid = std::nullopt;
    std::optional<int> asvc = std::nullopt;
    // 'eac3-encode' only: run iclforge::ac3::verify's E-AC-3 encoder/decoder mirror
    // self-check (ac3/verify/eac3_selfcheck.hpp) over every access unit this
    // command emits, and refuse the run on the first disagreement. Off by
    // default like every bare token here, and deliberately so: it decodes
    // every access unit a second time on top of encoding it, which roughly
    // doubles the work. What it buys is the one class of defect a round trip
    // cannot see - a misreading of Annex E that the encoder and the decoder
    // share - which for ecpl, tpn, fscod2 and 7.1.4 is otherwise unchecked
    // by anything at all (docs/verification.md).
    bool verify = false;
    // 'live' only: a second ("slave") capture device index, same numbering
    // iclforge::audio::enumerate_devices()/'devices' uses and the capture_device
    // positional already reads. Unset means the classic single-device
    // session, unchanged from before this option existed.
    std::optional<int> capture2 = std::nullopt;
    // 'record'/'live' only: which container the take is written into - the
    // same five RecordingSink streams the GUI's own Container combo offers
    // (EncoderController::recording_sink_container). Defaults to the bare
    // elementary stream, so a plain invocation writes exactly the .ac3/.ec3
    // it always has. Every one of the five is written incrementally through
    // RecordingSink itself (wide-layout record/live paths - there is no accumulate-then-mux
    // path left on either command), kFmp4 included: RecordingSink's own
    // kFmp4 backend (Fmp4FolderWriter) now takes the rolling-window option
    // fmp4_window_segments below needs, so there is no separate writer left
    // to maintain here the way there briefly was.
    RecordingSink::Container container = RecordingSink::Container::kElementary;
    // container=fmp4 only: how many of the most recent media segments the
    // HLS playlist and DASH MPD list - a rolling live window
    // (iclforge::containers::mp4::FragmentOptions::playlist_window_segments). 0, the default,
    // lists every segment, which is what a session whose directory will be
    // served whole afterwards wants; a real origin deleting segments behind
    // itself sets its own depth here.
    std::uint32_t fmp4_window_segments = 0;
    // 'record'/'live' only: the encoded layout, and whether the codec is
    // derived from it or forced. Empty layout means stereo, which is what
    // both commands did before they could be told otherwise; codec unset
    // means "AC-3 unless the layout needs E-AC-3", plan::carries()'s own
    // answer. Wide layouts on record/live are wide-layout record/live paths - the GUI has
    // always done them.
    std::string take_layout;
    std::optional<iclforge::ac3::plan::Codec> take_codec;
    // record codec=truehd: a lossless TrueHD take (audio_io.cpp), which is not a plan::Codec.
    bool take_truehd = false;
    // 'record'/'live' only: how long the capture device may deliver nothing
    // before the session stops as a failure rather than sitting there
    // reading "running" (iclforge::audio::SilenceWatchdog, the same class and the
    // same 3 s default the GUI's live session uses). 0 disables it, for a
    // device that legitimately goes quiet for longer than that.
    std::chrono::milliseconds watchdog{3000};
    // 'live' only: the object-slot budget for mode=atmos, allocated once at
    // session start so a slot bound later cannot change the stream's object
    // count mid-session. Unset means one slot per captured channel, which is
    // what live has always done.
    std::optional<std::size_t> live_objects;
    // 'live' mode=atmos only: a real live object-position source
    // instead of the built-in synthetic orbit. Unset means the orbit,
    // unchanged - see PositionSourceSpec's own comment for the grammar.
    std::optional<PositionSourceSpec> positions;
    // 'live' only: whether an AC-3-only passthrough endpoint gets the
    // parallel 5.1 AC-3 downmix leg (the default, matching the GUI's
    // wants_downmix_leg) or a plain refusal (downmix=off, what the CLI did
    // before wide-layout record/live paths).
    bool downmix_leg = true;
    // 'play' only: whether a source format the chosen sink does not accept
    // gets an automatic fallback - an in-memory transcode to AC-3 when the
    // sink takes AC-3 but not E-AC-3, or a decoded PCM leg over MonitorSink
    // when it takes neither - or the plain refusal 'play' always gave before
    // play/monitor follow mode (follow=off). Same on-by-default, off-to-restore-the-old-
    // behaviour shape as downmix_leg above.
    bool follow_sink = true;
    // Off by default, matching every bare token here - keep whatever frames
    // a failed encode already produced, written beside the intended output
    // as <name>.partial.<ext> instead of discarded outright. The same
    // "named and kept, never silently discarded" behaviour the GUI's own
    // keepPartialOutput preference gives EncoderController's file encodes
    // (see gui/encoder_controller.cpp's partial_output_path), offered here
    // per invocation rather than as a standing preference - see
    // write_partial_output.
    bool keep_partial = false;
    // The §7.9.4 fast forward MDCT, on by default like the library configs
    // it feeds; fast-mdct=off forces the direct §8.2.3.2 reference form
    // wherever this command encodes (encode/sine and the atmos/record/live
    // session builders, via plan::Tools::fast_mdct) AND wherever it decodes
    // JOC's own bed analysis under joc-domain=mdct (via
    // DecoderConfig::fast_mdct, PF8 - a decode's only forward transform,
    // reached from 'decode'/'monitor'/'live'; QMF-domain reconstruction,
    // the default, has no forward/direct choice to make). Same key=off
    // shape surmixlev=/lfemix= already use. E-AC-3's own tools= string
    // reaches the encode-side field with its own tokens ("nofastmdct" to
    // force direct, matching "noatten"; the old opt-in "fastmdct" parses as
    // a no-op) - AC-3 has no tools= string to extend, so this option is its
    // equivalent, the same relationship 'couple' has to cpl/cpl:N. The bare
    // word 'fast-mdct' (the opt-in spelling from when this defaulted off)
    // stays accepted and now names what already happens.
    bool fast_mdct = true;
    // The decode-side counterpart for INVERSE transforms: §7.9.4 step 3's
    // complex transform via the radix-2 FFT instead of the pseudocode's
    // direct sum (DecoderConfig::fast_imdct - see its own comment for the
    // accepted quality evidence). Covers PCM reconstruction, enhanced
    // coupling and JOC object synthesis; fast_mdct above is the one FORWARD
    // exception (JOC bed analysis). On by default like the library config
    // it feeds; fast-imdct=off - or mode=reference, which turns this AND
    // fast_mdct off together - forces the direct evaluation for runs where
    // agreement with the spec's stated arithmetic matters more than speed.
    // 'decode' reads it; the QC/levels/playback decoders stay on the
    // library default, where a ~1e-12 difference cannot move a reported
    // figure.
    bool fast_imdct = true;
    // The two verbosity tokens, recorded here as well as in the file-scope
    // flags set_verbosity settles (see above): a command that wants to reason
    // about them - run_live names each leg only when verbose - reads them off
    // the Options it already has rather than calling back into a global.
    bool quiet = false;
    bool verbose = false;
    // Which domain JOC estimates and applies its reconstruction matrix in
    // (AtmosConfig::joc_domain / DecoderConfig::joc_domain). QMF - §7.1's
    // 64-band complex filterbank, what §6.6.6 describes and what a licensed
    // decoder runs - is the default; joc-domain=mdct selects the cheaper
    // 256-bin MDCT approximation this project used before it had a
    // filterbank.
    //
    // Deliberately outside mode= in both directions. The two transform
    // switches mode= drives are the same answer computed two ways, agreeing
    // to ~1e-12, so naming the fast one costs nothing; these two domains
    // are different answers about 5 dB apart, and a speed preference should
    // not silently pick the worse one. mode=reference has nothing to add
    // either - the default is already §6.6.6's own domain - so mode= stays
    // exactly the two transform switches it has always been.
    iclforge::objects::oba::joc::Domain joc_domain = iclforge::objects::oba::joc::Domain::kQmf;
    // 'bed-only' on decode: DecoderConfig::skip_object_reconstruction. Render
    // the 5.1 bed an Atmos stream carries and do not reconstruct its objects.
    // Not a quality option - the bed is bit-identical either way - but a memory
    // one, and it matters where the object state does not fit at all (see
    // docs/platforms/bare-metal/esp32-s3.md). Harmless on a stream with no object layer,
    // which is why it needs no interaction with 'objects='.
    bool bed_only = false;
    // §E2.3.1.4 short syncframes for the atmos* encode commands
    // (AtmosConfig::numblkscod): 3 (the default six-block frame) or 0/1/2
    // for 1/2/3 blocks. A key=value here rather than eac3-encode's tools
    // token because the atmos commands take no [tools] positional - their
    // bed's coding tools are the encoder's own business - and this is the
    // one frame-structure choice that changes the object layer's timing
    // with it (the OAMD ramp and the JOC interpolation window both cover
    // exactly one frame, whatever its length).
    int atmos_numblkscod = 3;
    // The per-frame search over §7.2.2's transmitted bit allocation
    // parameters, judged on the reconstruction error the decoder will
    // produce (EncoderConfig::search, ac3/quality/distortion.hpp).
    // search=distortion minimises that error; search=perceptual weights it
    // by a tonality/masking model first. Off by default, like the library
    // config it feeds - it costs encode time, and this project does not turn
    // a decision knob on without the numbers. AC-3 encodes only.
    iclforge::ac3::quality::Criterion search = iclforge::ac3::quality::Criterion::kNone;
    // §7.2.2.4 fast gain, Table 7.11 - the OTHER axis search= moves, offered
    // here as a pin for the runs that want one code held across a whole
    // encode rather than chosen per frame (plan::Tools::fgaincod, reaching
    // EncoderConfig::fgaincod and eac3::FrameConfig::fgaincod). -1 is
    // 'auto', which means different things to the two codecs and
    // deliberately so: AC-3 hangs fgaincod off an element it already sends
    // every block, so auto follows iclforge::ac3::rate_adaptive_fgaincod()'s measured
    // curve for free; E-AC-3's baie does not carry fgaincod at all, so auto
    // leaves Table E1.4's implied 0x4 and writes no element. Pinning 0..7
    // makes E-AC-3 pay for the per-block fgaincode element in all six
    // blocks - which is exactly the trade this option exists to let a
    // measurement run put a number on. Not command-scoped, for the same
    // reason dither=/search= are not: every command that encodes at all can
    // answer it, in either codec.
    int fgaincod = -1;
    // 'probe' only: emit the JSON document (schema iclforge.probe/1) instead
    // of the human-readable table. Off by default - a bare `forge probe
    // <file>` is meant to be read by a person, and every other command here
    // prints for one too.
    bool json = false;
    // §7.3.4 dithflag (plan::Tools::dither), on by default like the library
    // configs it feeds; dither=off pins it at 0 unconditionally wherever this
    // command encodes, the same key=off shape fast-mdct=off already uses -
    // AC-3 has no tools= string, so this is that field's equivalent. E-AC-3's
    // own tools= string reaches the same field with "nodither". The only
    // reason to reach for this: a caller needs bit-for-bit agreement between
    // two decoders of the SAME encode more than it needs dither's real
    // perceptual benefit - real dither values are decoder-defined, so two
    // independent, spec-correct decoders diverge in the dithered bins by
    // design (see EncoderConfig::dither's own comment), which is exactly
    // what tools/checks/verify_gold_reference.sh needs this for.
    bool dither = true;
    // §7.2.2.6 delta bit allocation (plan::Tools::delta), on by default;
    // delta=off is the encoders' first effort level - see the field's own
    // comment in ac3/encoder/encoder.hpp - reached the same way dither=off
    // is. eac3-encode's [tools] positional has the equivalent bare nodelta
    // token; it is not a tools= key/value option.
    bool delta = true;
    // Whether channels= or downmix= actually named a target this run, so the
    // two can cooperate without either silently winning: downmix=ltrt on its
    // own means stereo, channels=2 on its own means Lo/Ro, and the pair in
    // either order means what both said.
    bool downmix_named = false;
    // downmix=auto (decode/monitor): the fold is the stream's own preference,
    // which only the stream can say - `output.target` holds Lo/Ro until
    // resolve_output() reads it. A later downmix=loro|ltrt|mono, channels=1 or
    // channels=as-coded clears it, the same last-token-wins rule as the rest.
    bool downmix_auto = false;
    // 'decode'/'monitor' only: §7.10 error concealment. Off by default, so a
    // damaged frame is still reported rather than papered over.
    iclforge::ac3::ConcealmentPolicy concealment = iclforge::ac3::ConcealmentPolicy::kNone;
    // 'transcode' only: the OUTPUT codec, when out_path's own suffix cannot
    // say (stdout, or a file named something other than .ac3/.ec3). Unset
    // means "take it from the suffix", which is what every ordinary
    // invocation does.
    std::optional<iclforge::ac3::plan::Codec> codec = std::nullopt;
    // Whether dialnorm=/dialnorm2= appeared on the command line at all, as
    // opposed to `p.dialnorm` merely holding its default of 31. Only
    // 'transcode' reads these, and only because its default is to PRESERVE
    // the source stream's own value: without this it could not tell an
    // explicit `dialnorm=31` from silence on the subject, and would quietly
    // preserve 27 for an operator who asked for 31.
    bool dialnorm_given = false;
    bool dialnorm2_given = false;
    // 'metadata' only: the §7.7.2 compr word (and Ch2's own) to STAMP onto
    // an existing stream, as the 8-bit wire value the requested dB gain
    // implies. Distinct from `p.heavy`, which asks an ENCODER to derive one
    // from the signal - there is no signal to derive from here, only bits to
    // overwrite, and only where the stream already carries a compr word.
    std::optional<std::uint8_t> compr_word = std::nullopt;
    std::optional<std::uint8_t> compr2_word = std::nullopt;
    // 'metadata' only: Table 5.5's service type and Table 5.11's Dolby
    // Surround mode. Neither has an encode-side equivalent in plan::Metadata
    // - this project's encoders write bsmod 0 and dsurmod 0 unconditionally -
    // so these exist for the rewrite path alone.
    std::optional<int> bsmod = std::nullopt;
    std::optional<int> dsurmod = std::nullopt;
    // 'decode'/'qc'/'levels': which programme of a multi-programme E-AC-3
    // stream to work on - the §E2.3.1.2 substreamid of its independent
    // substream. Unset takes the first programme the stream carries, which is
    // the only one there is for effectively all content; the commands say so
    // when a stream turns out to carry more than one. Never a fold of several
    // programmes unless associated= asks for it: they are alternatives (a
    // second language, an audio description), not layers, and the only
    // combination §E3.10 defines is a main with an associated service.
    std::optional<int> programme;
    // 'decode' and 'monitor' of E-AC-3: the independent substream
    // (§E2.3.1.2's substreamid, 0..7) of an associated service to mix into
    // `programme`, by associated= given a number. associated= given a service name selects by bsmod
    // instead, through ac4_associated's classifier, which is the same code
    // (Table 5.7 and TS 103 190-1 Table 91 number the services alike).
    // associated-gain= is the listener's trim on it (ac4_associated_gain).
    std::optional<int> eac3_associated_programme;
    // 'eac3-encode': further programmes to author into the same stream, each
    // its own independent substream (§E2.3.1.2's I1-I7) - up to
    // iclforge::ac3::eac3::kMaxProgrammes - 1 of them, so index 0 is I1 (the CLI's
    // programme2=) and the last is I7 (programme8=). An entry with no `path`
    // is unused. §E2.3.1.2 assigns substreamid sequentially with no gaps, so
    // neither can the CLI: run_eac3_encode refuses a later slot with a path
    // when an earlier one has none (programme4= without programme2=/
    // programme3=), rather than silently renumbering programme4's own file
    // onto I1 - the number in the token is a promise about which substream it
    // becomes. Unset - the default - writes the single-programme stream this
    // command always has.
    struct ExtraProgramme {
        std::optional<std::string> path;
        // Its own layout token and bit rate - plan::Plan fields, not
        // plan::Metadata ones, so they live here rather than in `meta`
        // below. Empty/unset follow the source's own channel count and half
        // the primary's rate (an associated service is normally much
        // narrower than the main mix), the same defaults programme2= always
        // had.
        std::string layout;
        std::optional<std::uint32_t> bitrate;
        // Everything else about this programme - dialnorm (defaults to 31,
        // plan::Metadata's own default), DRC, bsmod, the whole mixmdate
        // group - set via programmeN-<field>=, the same key vocabulary the
        // primary programme's bare tokens above use. Its own, not the
        // primary's: a commentary track is levelled independently of the
        // mix it is played against, which is the whole point of carrying it
        // as a separate programme. See parse_programme_metadata_option in
        // support.cpp for exactly which of the primary's keys generalize
        // here and which do not (the five 1+1-only fields and AC-3's own
        // Annex D fields - an extra programme is always E-AC-3).
        iclforge::ac3::plan::Metadata meta{};
    };
    std::array<ExtraProgramme, iclforge::ac3::eac3::kMaxProgrammes - 1> extra_programmes{};
    // 'qc' only: which soundfield to meter. false (layout=bed, the default)
    // measures the independent substream's own Table 5.8 bed through
    // BS.1770 Annex 1's basic algorithm - what this command has always
    // done. true (layout=rendered) measures the whole assembled program,
    // every dependent substream's height/wide/rear channels included,
    // through BS.1770-5 Annex 3's extended algorithm. See run_qc.
    bool qc_rendered_layout = false;
    // 'qc' only: objects=<layout>. Set when the stream's
    // dynamic objects should be re-rendered by their own OAMD position onto
    // the named advanced sound system layout and metered through BS.1770-5
    // Annex 4, instead of (or as well as - the two are independent switches)
    // the channel-based measurement layout= above selects. See run_qc.
    std::optional<iclforge::ac3::plan::LayoutId> qc_objects_layout;
};

// Returns false and prints the offending token on anything unrecognised: a
// silently ignored metadata flag looks exactly like metadata that did not work.
//
// `command` decides what `layout=` means: `qc`'s own is a bed/rendered switch
// (see Options::qc_rendered_layout's comment), record/live's is a channel
// layout name or list (Options::take_layout's). The two commands settled on
// the same token independently - matching the GUI's own "layout" language in
// each context - so this is the one place that has to know which command is
// asking, everywhere else in this function stays command-agnostic.
bool parse_options(std::span<char*> tokens, Options& out, std::string_view command);

// True for "programmeN" or "programmeN-<suffix>" (N = 2..8): the whole
// family of extra-programme tokens, bare ones (programmeN-heavy, the
// refused programmeN-annexd) included. main()'s own positional/option split
// has to recognize a BARE token (no '=') as an option by name before
// parse_options ever sees it - the same reason it already lists "heavy",
// "annexd" and the rest of the primary's bare words - and this is that
// check for the programmeN- family, so the two can never disagree about
// what counts as one.
[[nodiscard]] bool is_extra_programme_token(std::string_view token);

// Reads a loudness measurement someone else already pushed every sample
// into, reports it the same way every dialnorm=auto path does, and returns
// the dialnorm it implies. Factored out of measured_dialnorm/
// measured_dialnorm_channel below so a measurement built incrementally
// across many frames (the src=/map= routed-programme pre-pass) reports
// itself identically to one built from a single whole-buffer push - same
// text, same rounding, one place either could go wrong. `programme` is the
// println's leading label ("Ch1"/"Ch2"), empty for a whole-programme
// measurement that is not about one dual-mono channel; `field` is the
// bitstream field this measurement feeds ("dialnorm"/"dialnorm2"). `out`
// defaults to stdout for callers with no "-" output stream to protect (the
// standalone loudness command); every dialnorm=auto/dialnorm2=auto encode
// path passes status_stream(out) instead, the same convention
// print_channel_summary and print_routing use.
std::optional<int> finish_measurement(const iclforge::ac3::meta::LoudnessMeter& meter,
                                      std::string_view programme, std::string_view field,
                                      FILE* out = stdout);

// BS.1770 integrated loudness of a whole WAV, and the dialnorm it implies.
// Never meaningful for a dual-mono (1+1) target - Ch1 and Ch2 are two
// unrelated programmes sharing one syncframe (§E1.3, no downmix between
// them), so a single BS.1770 pass across both channels would measure a
// blend of two different things rather than either programme's own level;
// callers route dual mono through measured_dialnorm_channel on each
// programme's own channel alone instead.
//
// A file that states its speakers (WavData::channel_mask) is metered by them,
// each of the bed's coded channels looked up by location; one that does not,
// or that has no channel the bed needs, goes by the channel count, so a
// three-channel file is 3/0 and nothing else.
std::optional<int> measured_dialnorm(const iclforge::ac3::io::WavData& wav,
                                     iclforge::ac3::SampleRate rate, iclforge::ac3::Acmod acmod,
                                     bool lfe, FILE* out = stdout);

// Same measurement, for one dual-mono programme's own channel alone - never a
// programme's worth of BS.1770 surround weighting, since a 1+1 channel is not
// part of a soundfield. `programme`/`field` are finish_measurement's own
// labels above - "Ch1"/"dialnorm" or "Ch2"/"dialnorm2", the two programmes
// sharing this one function since the measurement itself does not differ.
std::optional<int> measured_dialnorm_channel(std::span<const float> channel,
                                             iclforge::ac3::SampleRate rate,
                                             std::string_view programme, std::string_view field,
                                             FILE* out = stdout);

// Dual mono's Ch1/Ch2 arrive as either one two-channel file or two mono ones;
// this settles which shape `wav` is in and merges a second file's channel in
// when there is one, so everything downstream sees a plain two-channel source
// the same way it always has - `plan::route`'s own 1+1 handling only ever
// looks at the channel count, never how many files it came from.
bool prepare_dual_mono_source(iclforge::ac3::io::WavData& wav, std::string_view layout,
                              std::string_view in2_path);

// The conventional Unix "-" file argument: a lone dash means stdin for an
// input path or stdout for an output path, the same convention ffmpeg, sox
// and most other Unix tools use for pipe-based workflows (e.g.
// `forge encode - - 448 couple < in.wav > out.ac3`). Checked by exact
// string match only - a path that merely starts with '-' is an ordinary
// (if oddly named) filename, not this convention.
bool is_stdio_path(std::string_view path);

// Where a command's human-readable status report goes, once out_path's own
// destination is settled: stdout as always, unless out_path IS "-" - the
// binary payload itself is going to stdout then, and a status line like
// "encoded N frames..." landing in the middle of that stream would corrupt
// whatever is reading it downstream. The same split ffmpeg and friends make
// between their progress/log output and the media they actually pipe.
// Under `quiet` this returns nullptr instead - "nowhere" - which every
// status printer here treats as "print nothing". nullptr rather than the
// platform's null device: a FILE* to NUL/dev/null would need a per-platform
// name in a tree that deliberately has no preprocessor conditionals, and a
// discarded write is cheaper than a real one to a real handle anyway.
//
// What quiet does NOT silence is a REPORTING command's report - 'levels',
// 'loudness', 'qc', 'devices' and 'outputs' print their answer with plain
// fmt::println, because that answer is the command's output rather than
// commentary on it. Silencing those would leave the command doing nothing
// observable at all.
FILE* status_stream(std::string_view out_path);

// The same, for a command with no "-"-capable output path to protect: stdout,
// or nowhere under quiet.
FILE* status_stream();

// The programme ids iclforge::ac3::programme_ids() found, as "0, 1" - what every
// command that takes programme= prints when a stream turns out to carry more
// than one, and what it lists back when the id asked for is not among them.
std::string format_programme_ids(std::span<const int> ids);

// The programme a command should work on: `wanted` when the stream carries it,
// else the first one it does carry; a message on stderr and std::nullopt when
// `wanted` names a programme that is not there. `ids` is what
// iclforge::ac3::programme_ids() returned and must not be empty. Shared by decode, qc
// and levels so all three answer a bad programme= the same way.
std::optional<int> choose_programme(std::span<const int> ids, std::optional<int> wanted);

// What monitor, spatial and play do first with an E-AC-3 stream: choose the one
// programme they play (`wanted` is programme=; omitted takes the first the
// stream carries, as decode does) and split out its units - see
// iclforge::apps::select_programme, which does the choosing without any
// printing, for why it is one and never a fold of several.
//
// On failure the reason is already on stderr and the value is the exit code:
// kExitInput for a stream that does not frame (`in_path` is named, as these
// commands always have), kExitUsage for a programme= the stream does not carry
// (choose_programme lists the ones it does). Not decode's own wording - decode
// keeps its `stream framing failed` messages and its codes, which a script may
// already gate on.
[[nodiscard]] std::expected<iclforge::apps::ProgrammeUnits, int> select_programme_units(
    std::span<const std::byte> stream, std::optional<int> wanted, std::string_view in_path);

// The same choice, for a command that hands the programme to a RECEIVER (play,
// spdif) rather than to a decoder: the units come back as a receiver has to be
// given them. A receiver takes independent substream 0 and ignores the rest, so
// another programme's frames as they stand would be a stream with nothing it
// will play - for a programme other than 0 the result's units are the cut-out,
// renumbered programme's (iclforge::apps::cut_programme), and `cut` is where
// their bytes live: it must outlive every use of the units, and is untouched
// when the units are the stream's own. `programme` and `ids` are the choice's,
// for report_programme. Failures are select_programme_units's.
[[nodiscard]] std::expected<iclforge::apps::ProgrammeUnits, int> select_receiver_units(
    std::span<const std::byte> stream, std::optional<int> wanted, std::string_view in_path,
    std::vector<std::byte>& cut);

// `  programme 1 of 2 (0, 1)` on `status`, only when the stream carries more
// than one - the line decode prints, so a multi-programme stream is never
// played without saying which programme it was.
void report_programme(FILE* status, const iclforge::apps::ProgrammeUnits& selected);

// §E3.10: the programme associated= names beside `main` - a substream number
// (`meta.eac3_associated_programme`) or a service name (`meta.ac4_associated`,
// which labels the programme through its bsmod) - or std::nullopt after saying
// on stderr why there is none. `ids` is what iclforge::ac3::programme_ids()
// found. decode and monitor both ask this, so a stream that cannot give one is
// refused the same way, in the same words, by both before anything decodes;
// the caller picks the exit code.
[[nodiscard]] std::optional<iclforge::apps::AssociatedChoice> choose_associated_programme(
    std::span<const std::byte> stream, std::span<const int> ids, int main, const Options& meta);

// True when associated= asked for a second programme, by number or by name.
[[nodiscard]] bool wants_associated(const Options& meta);

// What decode and monitor say of an associated-gain= with no associated= to
// scale: the gain is ignored, and the command goes on.
void warn_associated_gain_unused();

// associated= (or associated-gain=) given to a command that decodes nothing to
// mix a second programme into: `play` hands a coded programme to a receiver, and
// `spatial` places one programme's objects. Said once on stderr, and ignored -
// silently dropping it would play the main alone and read as the service
// having been mixed. `command` and `why` complete the line.
void warn_associated_not_mixed(const Options& meta, std::string_view command,
                               std::string_view why);

// True when karaoke (or karaoke=<choice>) asked for Annex C's reproduction.
[[nodiscard]] bool wants_karaoke(const Options& meta);

// karaoke given to a command that hands the coded stream on without decoding it:
// `spdif` wraps it in IEC 61937 bursts and `play` passes it to a receiver. The
// receiver reproduces the stream, and a karaoke-capable one is the only kind that
// does anything with the choice. Said once on stderr, and ignored - silently
// dropping it would read as the vocals having been chosen. `command` and `why`
// complete the line.
void warn_karaoke_not_applied(const Options& meta, std::string_view command,
                              std::string_view why);

// karaoke given with an AC-4 stream: Annex C is AC-3's (and, by analogy, E-AC-3's), AC-4 has
// no karaoke mode, and the reproduction is not applied. The words `decode` uses for the same case.
void warn_karaoke_not_ac3(const Options& meta, std::string_view codec);

// karaoke given to `spatial`, which places an E-AC-3 stream's objects and decodes
// no karaoke bed. Said once on stderr, and ignored.
void warn_karaoke_not_spatial(const Options& meta);

// A service type of 7 (bsmod 7) asked for on a layout that cannot carry karaoke: Table 5.7
// gives mono's code 7 the meaning of a voice-over, and Annex A (Table A5.2) and Annex G
// (Table G.2) prohibit a karaoke service on mono and on 1+1. The stream is written as asked;
// the words say what it is. Nothing for any other layout or service type. `whose` leads the
// line for a programme other than the first ("programme 2: ").
void warn_karaoke_service_layout(const iclforge::ac3::plan::Metadata& meta,
                                 iclforge::ac3::Acmod acmod, std::string_view whose = {});

// karaoke with an explicit downmix=ltrt: Annex C defines no Lt/Rt reproduction, so
// the command is refused (with the reason on stderr) rather than quietly taking
// one or the other. True when it was; the caller returns kExitUsage.
[[nodiscard]] bool refuse_karaoke_with_ltrt(const iclforge::ac3::OutputConfig& output);

// Whether `output` is going to leave this frame as Annex C's karaoke 3/0
// reproduction - L, C, R and the LFE, in place of the coded layout - which is
// what a sink is then opened for, as it is for a fold. The stage is the one that
// decides (a frame that is not karaoke, an acmod with nothing to reproduce, and
// a stereo or mono target all leave the layout alone), so this asks it by its own
// channel count rather than restating its rules.
[[nodiscard]] bool karaoke_reproduced(const iclforge::ac3::OutputConfig& output,
                                      const iclforge::ac3::DecodedFrame& frame);

// The same question of an assembled E-AC-3 programme: the
// decoder's own rule, iclforge::ac3::is_karaoke_programme(), says whether it is one independent
// substream flagged karaoke with no object layer, and the stage's channel count says whether
// the reproduction changed anything.
[[nodiscard]] bool karaoke_reproduced(const iclforge::ac3::OutputConfig& output,
                                      const iclforge::ac3::DecodedAccessUnit& unit);

// The layout the channels of `unit` are in when the reproduction replaced the coded one:
// DecodedAccessUnit::layout still names the coded bed, as it does under a fold, and this is
// iclforge::ac3::output_mode()'s answer as a layout. `unit.layout` itself when nothing was
// reproduced.
[[nodiscard]] iclforge::ac3::eac3::chanmap::Layout reproduced_layout(
    const iclforge::ac3::OutputConfig& output, const iclforge::ac3::DecodedAccessUnit& unit);

// What `decode` and `monitor` say of a karaoke choice, from the first frame of a
// stream: which reproduction was applied, or why none was. `folded` is whether the
// stage folds to stereo or mono, `reproduced` is karaoke_reproduced(), and `verb`
// completes "... and was <verb> as coded" ("decoded" or "played"). Prints nothing
// when no reproduction was asked for.
void report_karaoke(FILE* status, const iclforge::ac3::OutputConfig& output,
                    const iclforge::ac3::DecodedFrame& first, bool folded, bool reproduced,
                    std::string_view verb);

// The same for an E-AC-3 programme: which reproduction was applied, or why none was (a
// programme with a dependent substream, an object layer, or no karaoke flag at all).
void report_karaoke(FILE* status, const iclforge::ac3::OutputConfig& output,
                    const iclforge::ac3::DecodedAccessUnit& first, bool folded, bool reproduced,
                    std::string_view verb);

// `programme 1 (associated service: visually impaired, mono)`: the programme as
// the stream labels it.
[[nodiscard]] std::string describe_associated(const iclforge::apps::AssociatedChoice& choice);

// What the mix did, on `status`: which programme went into which, the range
// each gain took and, for a mono service, where it sat.
void print_mix_report(FILE* status, const iclforge::apps::AssociatedChoice& choice, int main,
                      const iclforge::apps::MixReport& report);

// The reason an AssociatedMix stopped, on stderr: the service's decoder refused
// a unit, or the mixer refused the pair.
void report_mix_error(const iclforge::apps::AssociatedMixError& error);

// programme=N on a command that wraps or re-codes a stream: the stream becomes
// that programme alone, as a stream of its own (iclforge::ac3::io::
// extract_programme renumbers it as independent substream 0, which is what a
// player takes). Without it the command's own default stands - every programme
// carried (MP4, fMP4, MPEG-TS), the first one (Matroska, transcode). A stream
// with no programme of that id is refused by name (false, the reason on
// stderr), and one this reader does not scan (AC-4, say) is left for the
// command to report as it always did.
[[nodiscard]] bool apply_programme_option(std::vector<std::byte>& raw, const Options& meta,
                                          std::string_view in_path);

// The output stage a decode/monitor run actually uses: `meta.output`, with
// downmix=auto settled into a concrete fold. §D3.1.1's automatic Lt/Rt-or-
// Lo/Ro choice is made once, from the first dmixmod (and its acmod) the
// programme's independent substream sends (`meta.programme`'s, or the
// stream's first programme's) - iclforge::ac3::automatic_stereo_target() holds the
// rule, including what a reserved or absent dmixmod gets and which acmods
// Table D2.2 leaves the field meaning nothing at - and the choice is reported
// on `status`. Without downmix=auto this returns `meta.output` untouched.
[[nodiscard]] iclforge::ac3::OutputConfig resolve_output(const Options& meta,
                                               std::span<const std::byte> stream, FILE* status);

// fmt::println with a "nowhere" destination: a no-op when `out` is nullptr
// (see status_stream above), an ordinary println otherwise. Every status line
// in this CLI goes through this, so `quiet` is honoured in one place rather
// than at each site. A status stream must never reach plain fmt::println:
// under quiet it is nullptr, which fmt passes on to the C runtime, and MSVC's
// runtime ends the process on it (0xC0000409).
template <typename... Args>
void status_println(FILE* out, fmt::format_string<Args...> format, Args&&... args) {
    if (out != nullptr) {
        fmt::println(out, format, std::forward<Args>(args)...);
    }
}

inline void status_println(FILE* out) {
    if (out != nullptr) {
        fmt::println(out, "");
    }
}

// What can take an output away mid-run, for the error that says it went.
// A PassthroughSink or MonitorSink whose device goes away stops itself
// (PassthroughSink::running()), and every command that plays to one ends up
// saying so the same way: 'play', 'monitor', 'identify' and the output legs
// of 'live'.
inline constexpr std::string_view kOutputGoneReasons =
    "unplugged, switched off, disabled, or taken by the system";

// A one-line "done / total" report on stderr for a run long enough to be
// worth watching, rewritten in place the way print_live_meter's own line is.
// stderr, never stdout: a '-' output owns stdout, and a progress line in the
// middle of a piped elementary stream would corrupt whatever is reading it.
//
// Off for a short run unless `verbose` asked for it, and off entirely under
// `quiet` - a two-second encode that prints a progress bar is noise, and the
// point of the token pair is that a script can choose. start() decides once;
// tick() and finish() do nothing at all when it decided no.
class Progress {
   public:
    // `verb` leads the line ("encoding", "decoding"); `total` is the unit
    // count when it is known up front (frames or access units), 0 when it is
    // not - the line then counts up without a percentage.
    void start(std::string_view verb, std::uint64_t total);
    void tick(std::uint64_t done);
    // Prints the finished line and ends it, so a captured log keeps the
    // final count instead of a half-overwritten one.
    void finish();

   private:
    bool active_ = false;
    std::string verb_;
    std::uint64_t total_ = 0;
    std::uint64_t done_ = 0;
    std::chrono::steady_clock::time_point last_{};
};

bool write_frames(std::string_view path, std::span<const std::vector<std::byte>> frames);

// Where a failed encode's frames land when keep-partial is given: ".partial"
// spliced in before the suffix, so "out.ec3" keeps its half-finished take as
// "out.partial.ec3" - the same naming EncoderController::partial_output_path
// gives the GUI's own keepPartialOutput preference (see gui/
// encoder_controller.cpp), so a file produced either way is named alike.
std::string partial_output_path(std::string_view path);

// One frame written `count` times, for the silence generators: they used to
// materialise `count` identical copies of a single ~2 KB frame first (~268
// MB for an hour of silence) purely to satisfy write_frames' list shape.
bool write_repeated_frame(std::string_view path, std::span<const std::byte> frame,
                          std::uint64_t count);

// Writes whatever frames a failed encode already produced to
// partial_output_path(out_path) when keep_partial asked for it and there is
// at least one - "named and kept, never silently discarded", the same rule
// the GUI's own keep-partial-output preference follows. A no-op (silently)
// when keep_partial is false or nothing was encoded yet; a write failure for
// the partial itself is reported but does not change the caller's own exit
// code, since the ORIGINAL error is still the one that matters.
void write_partial_output(std::string_view out_path, bool keep_partial,
                          std::span<const std::vector<std::byte>> frames);

// Streams encoded frames to their destination as they are produced, so an
// encode's output no longer accumulates (~3.4 MB per minute at 448 kbps -
// the last O(duration) term the encode commands carried once their input
// went streaming). A file destination is written incrementally; abort() -
// the encoder failed mid-stream - honours keep-partial exactly as
// write_partial_output does: the bytes already written are renamed to
// partial_output_path() and reported when asked for, deleted otherwise, so
// a failed run's observable outcome is unchanged. "-" accumulates and
// writes stdout once at close(): a pipe cannot take bytes back, and a
// failed run without keep-partial must leave stdout untouched. Tracks the
// per-frame size stats the E-AC-3 VBR report used to re-walk its frame
// list for.
//
// `defer` keeps the frames instead of streaming them - for the Atmos
// commands' sign-objects path, where apply_object_signing rewrites every
// frame AFTER the encode loop and the bytes therefore cannot leave until
// then. Deferred frames are reachable through deferred() for exactly that
// rewrite; close() then writes them all (write_frames) and abort() hands
// them to write_partial_output, so the defer path IS the pre-sink code
// shape, just held behind the same five-call interface the streaming path
// uses.
class EncodedStreamSink {
   public:
    [[nodiscard]] bool open(std::string_view path, bool keep_partial, bool defer = false);
    [[nodiscard]] bool push(std::span<const std::byte> frame);
    // Keeps the vector's own allocation when deferring (the callers all
    // have one to give up); the streaming path just forwards to the span
    // overload.
    [[nodiscard]] bool push(std::vector<std::byte>&& frame);
    // Success path; flushes the "-" buffer / writes the deferred frames.
    // False if the destination failed.
    [[nodiscard]] bool close();
    void abort();

    [[nodiscard]] std::vector<std::vector<std::byte>>& deferred() { return deferred_; }

    [[nodiscard]] std::size_t frames() const { return frames_; }
    [[nodiscard]] std::size_t min_bytes() const { return min_bytes_; }
    [[nodiscard]] std::size_t max_bytes() const { return max_bytes_; }
    [[nodiscard]] std::uint64_t total_bytes() const { return total_bytes_; }

   private:
    std::string path_;
    bool stdio_ = false;
    bool keep_partial_ = false;
    bool defer_ = false;
    bool open_ = false;
    std::ofstream file_;
    std::vector<std::byte> buffered_;                 // "-" only
    std::vector<std::vector<std::byte>> deferred_;    // defer only
    std::size_t frames_ = 0;
    std::size_t min_bytes_ = 0;
    std::size_t max_bytes_ = 0;
    std::uint64_t total_bytes_ = 0;
};

// Interleaves `channels` (one vector per decoded channel, AC-3/E-AC-3 coded
// order) into WAV/Windows speaker order for playback, reading order[i] as
// which channels[] entry belongs at interleaved position i - the same
// permutation iclforge::ac3::io::write_wav_f32 and plan::wav_order/wav_channel_order
// already produce for exactly this AC-3-order-vs-WAV-order reconciliation
// (see ac3/io/wav.hpp).
std::vector<float> interleave_reordered(std::span<const std::vector<float>> channels,
                                        std::span<const std::size_t> order);

std::vector<std::byte> read_all(std::string_view path);

// The elementary stream at `in_path`: `in_path`'s own bytes verbatim if it is
// already one, or (container readers (mkv/mp4/ts)) the first AC-3/E-AC-3 track demuxed out of a
// recognised Matroska/MP4/MPEG-TS container, via apps/shared/media/src/
// container_input.hpp's iclforge::apps::elementary_stream_from_bytes - the same
// three readers `forge demux` already streams through, run here in their
// batch/zero-copy form since every caller has the file resident anyway.
// `decode`, `qc`, `levels`, `play` and `monitor` all used to call
// read_all(path) directly and now call this instead, so all five accept a
// container in place of a raw .ac3/.ec3 with no other change to how they
// work.
//
// Prints its own error and returns empty on ANY failure - a missing file, an
// unreadable one, or a recognised container with no AC-3/E-AC-3 track - so a
// caller's own "cannot read" message is not also needed; every existing
// caller's `if (stream.empty()) { ...; return kExitInput; }` guard already
// does the right thing with an empty result regardless of which of those it
// was.
// For a TrueHD transport stream (stream_type 0x83), or a file that opens with an AC-3 core and then
// TrueHD, the AC-3 frames between the access units are set aside; `ac3_core_frames`, when given,
// receives how many, and the stream says so on stderr.
//
// A file with more than one audio track gives its first, whatever the codec, to a caller that
// reads TrueHD (`reads_truehd`, the default: decode, probe, levels, loudness and the container
// commands). A command that does not read it (qc, play, monitor, transcode, fmp4) says false and
// gets the first track of another codec, so that a Blu-ray remux with its TrueHD track first is
// read as its AC-3 or E-AC-3 one. A file with TrueHD alone is returned whole for the command to
// refuse by name (refuse_truehd).
[[nodiscard]] std::vector<std::byte> read_elementary_stream(std::string_view in_path,
                                                            bool reads_truehd = true,
                                                            std::size_t* ac3_core_frames = nullptr);

// Wraps iclforge::ac3::io::read_wav to honor the "-" stdin convention (is_stdio_path
// above): "-" reads the WAV from stdin, binary mode set first, instead of
// opening a file with that literal name.
std::expected<iclforge::ac3::io::WavData, iclforge::ac3::io::WavError> read_wav_arg(
    std::string_view path);

// Streams planar float channels into a WAV as they decode, so the decoded
// programme never sits in memory whole (it used to: ~69 MB per minute of
// 5.1). Channels arrive per SLOT and may momentarily advance unevenly -
// E-AC-3's transient-pre-noise flush appends per mapped slot - so each slot
// keeps a small carry, and whole interleaved frames go to WavStreamWriter as
// soon as every slot has them. Two deliberate fallbacks: out_path "-"
// accumulates and writes in one shot at close (stdout cannot seek, and
// WavStreamWriter patches its header), and any residue left by slots of
// unequal final length is dropped with a warning - the whole-buffer write
// this replaces indexed every channel to the first one's length, so equal
// lengths are the only case that ever actually occurred.
class PlanarWavSink {
   public:
    // `order`: entry i names the source slot that belongs at WAV position i
    // (write_wav_f32's convention); empty means identity. `channel_mask` is
    // the SPEAKER_* bits of the speakers those positions are, in increasing
    // bit order (plan::wav_channel_mask() produces one): non-zero, and naming
    // exactly `slots` speakers, it makes the header WAVE_FORMAT_EXTENSIBLE so
    // a reader can tell a 2/1 file from a 3/0 one; 0 is the plain header
    // every decode wrote before.
    [[nodiscard]] bool open(std::string_view path, std::uint32_t sample_rate, std::size_t slots,
                            std::span<const std::size_t> order, std::uint32_t channel_mask = 0);

    [[nodiscard]] bool is_open() const { return open_; }

    [[nodiscard]] bool append(std::size_t slot, std::span<const float> samples);

    // Finalize; reports whether the write side stayed healthy. Unequal
    // residue across slots (never produced by a healthy stream) is dropped.
    [[nodiscard]] std::expected<void, iclforge::ac3::io::WavError> close();

    // The decode failed part-way: close and remove whatever was written, so
    // a failed run leaves no output file - exactly like the whole-buffer
    // write it replaces, which never ran at all on failure.
    void abort();

   private:
    [[nodiscard]] bool drain();

    std::string path_;
    bool stdio_ = false;
    bool open_ = false;
    std::uint32_t sample_rate_ = 0;
    std::uint32_t channel_mask_ = 0;
    iclforge::ac3::io::WavStreamWriter writer_;
    std::vector<std::vector<float>> slots_;
    std::vector<std::size_t> consumed_;
    std::vector<std::size_t> order_;
    std::vector<float> scratch_;
};

// Streams raw little-endian PCM16 payload bytes into a WAV as they are
// produced - 'spdif''s IEC 61937 burst carrier, whose payload used to
// accumulate whole before one write_wav_pcm16_raw() call (~0.7 MB per
// second at an E-AC-3 4x carrier rate, the largest O(duration) term the
// CLI had left). The header is byte-identical to write_wav_pcm16_raw's;
// its two size fields are patched at close(), because an E-AC-3 burst
// payload's length is only known once the packer has seen the last unit.
class Pcm16RawWavSink {
   public:
    [[nodiscard]] bool open(std::string_view path, std::uint32_t sample_rate,
                            std::uint16_t channels);

    [[nodiscard]] bool is_open() const { return open_; }

    [[nodiscard]] bool push(std::span<const std::byte> bytes);

    // Finalize: patch the RIFF/data sizes to what was actually written.
    [[nodiscard]] bool close();

    // The wrap failed part-way: close and remove whatever was written, so a
    // failed run leaves no output file - exactly like the whole-buffer
    // write this replaces, which never ran at all on failure.
    void abort();

   private:
    std::string path_;
    bool open_ = false;
    std::fstream file_;
    std::uint64_t data_bytes_ = 0;
};

// ---------------------------------------------------------------------------
// Level reporting. Every number comes from iclforge::ac3::analysis, so a level reads
// the same here as on the GUI's meters; only the drawing is local.
// ---------------------------------------------------------------------------

// A bar on the same -60..0 dBFS scale the GUI's meters use. ASCII rather than
// block glyphs: this has to stay legible in a bare console whatever code page
// it happens to be running.
std::string meter_bar(double db, int width);

// The exact figures for a finished run. Peak and RMS here are unweighted over
// the whole signal — ballistics exist to make a moving display readable, and
// would only blur a question that has a right answer.
// `out` defaults to stdout for every existing caller; the only ones that
// pass anything else are the "-" stdout-output commands (encode/eac3-encode/
// atmos-encode/decode), which redirect it to stderr so this human-readable
// report doesn't land in the middle of the binary stream those commands may
// be writing to the very same stdout - see status_stream()'s own comment.
void print_channel_summary(const iclforge::ac3::analysis::LevelMeter& meter, FILE* out = stdout);

// One line, rewritten in place. A carriage return rather than ANSI cursor
// moves, so it behaves the same in a bare console as in a terminal that
// speaks escape sequences. Every field is fixed width, so the line never
// leaves fragments of a longer previous line behind.
void print_live_meter(const iclforge::ac3::analysis::LevelMeter& meter, double seconds);

// Sets `plan`'s channels from `name` and writes a human-readable label for
// it into `label`, reporting a bad token against the set the codec can
// actually carry (so asking AC-3 for 7.1.4 says which of the two things is
// wrong) or false on anything neither a named layout nor a channel list
// accepts. Tried in that order: a name recognised by parse_layout wins, so a
// custom list can never shadow one of the seven presets.
bool resolve_layout(std::string_view name, iclforge::ac3::plan::Codec codec,
                    iclforge::ac3::plan::Plan& plan, std::string& label);

// The bed's LFE is not an object, so it never goes through JOC reconstruction
// - but a decoded programme's dynamic objects did, and that costs
// iclforge::objects::oba::joc::reconstruction_delay(domain) samples the LFE does not pay
// (docs/library/decoding.md, "Atmos objects lag the bed"). Any command that
// submits or meters a decoded unit's object_audio beside that same unit's
// undelayed bed LFE - 'spatial', 'qc objects=' - has to hold the LFE back by
// that many samples first, or it reaches the room/meter that far ahead of the
// objects beside it. A plain FIFO rather than a fixed-size ring: a decoded
// access unit's sample count is not always iclforge::ac3::kSamplesPerFrame (a short
// E-AC-3 frame, or the last, partial one).
class LfeDelayLine {
public:
    explicit LfeDelayLine(std::size_t delay_samples) : pending_(delay_samples, 0.0F) {}

    // Pushes `in` and returns in.size() samples delayed by the line's own
    // fixed lag: the first calls return silence, drawn from the zeros this
    // was constructed with, until enough history has passed through - exactly
    // as if `in` had started delay_samples late.
    std::vector<float> process(std::span<const float> in) {
        pending_.insert(pending_.end(), in.begin(), in.end());
        std::vector<float> out(in.size());
        for (float& sample : out) {
            sample = pending_.front();
            pending_.pop_front();
        }
        return out;
    }

private:
    std::deque<float> pending_;
};

// What `record`/`live` resolved their layout=/codec=/bitrate into: one
// plan::Plan, the label to print for it, and the two facts every caller
// immediately needs from it (which codec, how many coded channels). Shared
// because the two commands must agree exactly - a take is a take whether or
// not it also monitors and passes through, and wide-layout record/live paths's whole point is
// that neither is stereo-AC-3-only any more.
//
// codec= forces the codec; without it, the codec is derived - AC-3 unless the
// layout needs the dependent substreams only E-AC-3 has, the same
// plan::carries() answer plan::derive_codec would give for a file encode.
struct TakePlan {
    iclforge::ac3::plan::Plan plan;
    std::string label;
    bool eac3 = false;
    // What the encoder is fed: bed plus every dependent substream's channels.
    int coded_channels = 0;
    // What a decoder renders from them - fewer than coded_channels wherever a
    // dependent REPLACES a bed channel (7.1 renders 8 speakers from 10 coded).
    // The container and the monitor both want this one: 'mkv'/'ts' scanning
    // the same finished stream count the channels it renders (iclforge::ac3::io::scan),
    // so a streamed take must declare the same number the after-the-fact wrap
    // would, and MonitorSink is fed the decoder's own rendered channels.
    int rendered_channels = 0;
};

// nullopt with the reason already printed: a bad layout name, a layout the
// forced codec cannot carry, or a bitrate that codec has no frame size for.
std::optional<TakePlan> resolve_take_plan(const Options& meta, std::uint32_t bitrate,
                                          iclforge::ac3::SampleRate rate);

class TakeEncoder;

// The RecordingSink::Config a resolved take implies, so 'record' and 'live'
// cannot describe the same take differently to the container. An AC-4 take's
// container is described from its encoder's table of contents (`encoder`,
// opened on the take's plan): the MPEG-TS frame length, the IEC 61937-14
// burst type the rate needs, and the fragmented MP4 track of TS 103 190-2
// Annexes E, G and H.
RecordingSink::Config take_sink_config(const Options& meta, const TakePlan& take,
                                       std::uint32_t sample_rate_hz,
                                       const TakeEncoder* encoder = nullptr);

// Which of Table 162's profiles a drc= curve is: plan::Metadata keeps the
// curve (meta::profile()), where AC-4 names the profile (drc_eac3_profile).
[[nodiscard]] std::optional<iclforge::ac3::meta::ProfileId> profile_id_of(
    const iclforge::ac3::meta::Profile& profile);
[[nodiscard]] iclforge::ac4::DrcProfile ac4_profile_of(iclforge::ac3::meta::ProfileId id);

// The AC-4 encoder configuration a plan asks for: its coded channels, rate
// and bitrate, its dialnorm in whole dB, and the DRC profile drc= names as
// drc_eac3_profile; AC-4's defaults for the rest (frame rate index 13, an
// I-frame every 24 frames, the codec mode the rate selects).
[[nodiscard]] iclforge::ac4::EncoderConfig ac4_config_for(const iclforge::ac3::plan::Plan& plan);

// The encode half of a record or live take, and of a transcode: the plan's
// encoder, AC-3, E-AC-3 or AC-4, a frame of its coded channels in, what that
// frame completes out. AC-4's encoder takes the channels in its own order (L
// R C, the LFE, Ls Rs) and holds frames back for its delay, so a frame in can
// complete none or two, and flush() ends the stream; its frames leave as sync
// frames with TS 103 190-2 Annex G's CRC.
class TakeEncoder {
   public:
    struct Unit {
        // An AC-3 frame, an E-AC-3 access unit or an AC-4 sync frame.
        std::vector<std::byte> bytes{};
        // AC-4: whether it is an I-frame (b_iframe_global); every AC-3 and
        // E-AC-3 unit starts afresh.
        bool sync = true;
    };

    TakeEncoder();
    ~TakeEncoder();
    TakeEncoder(const TakeEncoder&) = delete;
    TakeEncoder& operator=(const TakeEncoder&) = delete;
    TakeEncoder(TakeEncoder&&) noexcept;
    TakeEncoder& operator=(TakeEncoder&&) noexcept;

    // The encoder `plan` asks for, and for AC-4 `ac4` in place of
    // ac4_config_for(plan) where given (its channels, rate and bitrate taken
    // from the plan all the same). Empty where it opens, else why not.
    [[nodiscard]] std::string open(
        const iclforge::ac3::plan::Plan& plan,
        const std::optional<iclforge::ac4::EncoderConfig>& ac4 = std::nullopt);
    [[nodiscard]] std::size_t coded_channels() const { return coded_channels_; }

    // A frame of the plan's coded channels (plan::coded_channels' order),
    // each iclforge::ac3::kSamplesPerFrame long, `samples` of them the programme's: AC-4
    // codes those alone, AC-3 and E-AC-3 the frame whole. The units it
    // completes, or why the encoder refused it.
    [[nodiscard]] std::expected<std::vector<Unit>, std::string> encode(
        std::span<const std::span<const float>> coded, std::size_t samples = 1536);
    // What AC-4's encoder still holds, to the end of its last frame; nothing
    // for AC-3 and E-AC-3.
    [[nodiscard]] std::expected<std::vector<Unit>, std::string> flush();

    // AC-4's table of contents, which describes the stream to a container;
    // null for AC-3 and E-AC-3.
    [[nodiscard]] const iclforge::ac4::Toc* ac4_toc() const;
    // The largest sync frame the AC-4 encoder writes at its rate, 0 for AC-3
    // and E-AC-3.
    [[nodiscard]] std::size_t ac4_max_frame_bytes() const { return ac4_max_frame_bytes_; }

   private:
    [[nodiscard]] std::vector<Unit> ac4_units(
        const std::vector<iclforge::ac4::EncodedFrame>& frames) const;

    std::unique_ptr<iclforge::ac3::FrameEncoder> ac3_;
    std::unique_ptr<iclforge::ac3::eac3::AccessUnitEncoder> eac3_;
    std::unique_ptr<iclforge::ac4::Encoder> ac4_;
    // The coded channel each of the AC-4 encoder's inputs takes, and the
    // views handed to it.
    std::vector<std::size_t> ac4_order_{};
    std::vector<std::span<const float>> ac4_views_{};
    std::size_t ac4_max_frame_bytes_ = 0;
    std::size_t coded_channels_ = 0;
};

// One dynamic object's source taps and the object slots a map= assignment
// describes: shared by `atmos-encode`, `live mode=atmos` and the AC-4 objects,
// and by the GUI, so that the objects a given map= produces are the same
// objects every way - a GUI assignment reproduced headlessly has to reproduce.
// They live in apps/shared/media/src/ac4_objects_core.hpp, where the GUI reaches them.
using iclforge::apps::object_slots_from_assignment;
using iclforge::apps::ObjectSlot;

// What a "wrote N frames to <path>" line says about the container it went
// into - " (Matroska)", " (MPEG-TS)", " (IEC 61937 WAV carrier)", or nothing
// at all for the bare elementary stream, which is what the path's own suffix
// already says. One function so 'record' and 'live' word it identically.
std::string_view container_note(RecordingSink::Container container);

// A WAV's rate as an fscod (or, for E-AC-3, fscod2), or a diagnosis. Shared
// because every encode path asks the same question. Classic AC-3 has only
// A/52 Table 5.6's three rates; E-AC-3 additionally accepts the three Annex E
// fscod2 half rates (24/22.05/16 kHz), which have no AC-3 counterpart at all.
std::optional<iclforge::ac3::SampleRate> wav_sample_rate(std::uint32_t hz, std::string_view codec,
                                                    bool eac3);

// Where a WAV source says its channels are, one Table E2.5 location per
// channel in file order: `channel_mask` (the file's dwChannelMask, 0 when it
// states none) read as locations. Empty - and a caller then goes by the
// channel COUNT, as it always has - when the file states none, names a speaker
// Table E2.5 has no location for (SPEAKER_TOP_BACK_CENTER), or does not name
// exactly `channels` speakers.
std::vector<iclforge::ac3::eac3::chanmap::Location> source_locations(std::uint32_t channel_mask,
                                                                      std::size_t channels);

// The AC-3 coding mode a WAV is, for the commands that name or meter a file's
// channels as A/52 does: the Table 5.8 mode (with or without LFE) its stated
// speakers are exactly, with `wav_index` the file position of each coded
// channel; or, for a file that states none or whose speakers are no one mode,
// the channel count's answer (iclforge::ac3::io::ac3_layout_for). Nothing for
// a width no mode has.
std::optional<iclforge::ac3::io::Ac3Layout> wav_source_layout(
    const iclforge::ac3::io::WavData& wav);

// Gives `p` the layout a source with these stated `locations` has, for an
// unnamed layout= (the layout then follows the source): the named layout that
// renders exactly them, else a custom Table E2.5 selection, and `label` says
// which. False - `p` and `label` untouched - when the locations are not a
// layout this codec can carry (no full-bandwidth channel, a pair named by one
// half, or a dependent substream for AC-3), so the caller falls back to the
// channel count's own answer and its own diagnosis.
bool plan_from_locations(iclforge::ac3::plan::Plan& p, std::string& label,
                         std::span<const iclforge::ac3::eac3::chanmap::Location> locations);

// A source's channels routed onto a plan's coded channels, or a diagnosis.
// `locations` are the source's own stated speakers (source_locations()); empty
// means the file stated none and the routing goes by `channels` alone.
std::optional<iclforge::ac3::plan::Routing> routing_or_error(
    const iclforge::ac3::plan::Plan& p, std::size_t channels,
    std::span<const iclforge::ac3::eac3::chanmap::Location> locations = {});

// --- AC-4 ----------------------------------------------------------------------

// Whether `bytes` opens with an AC-4 sync word (apps/shared/media/src/ac4_sync_word.hpp):
// how every command that reads a stream decides which decoder reads it.
using iclforge::apps::is_ac4_stream;

// The iclforge::ac4::DecoderConfig AC-4's decode options ask for, which decode, monitor
// and play read alike: the presentation presentation=, presentation-id=,
// language=, associated= and headphones choose at the level md-compat= claims,
// mixed at dialogue-gain= and associated-gain=; the output level and DRC decoder
// mode of output-level= and drcmode=, dialogue-enhancement=, the layout
// channels= and downmix= ask for and mix-lfe=; and conceal='s policy.
[[nodiscard]] iclforge::ac4::DecoderConfig ac4_decoder_config(const Options& meta);

// The same presentation, mixed the same way, as the stream codes it: no output
// level and so no DRC, no dialogue enhancement and no downmix. What qc, levels
// and loudness measure, and what transcode re-encodes, since a transcoder to
// AC-3 or E-AC-3 applies no DRC (ETSI TS 103 190-1 clause 5.7.9.4).
[[nodiscard]] iclforge::ac4::DecoderConfig ac4_coded_config(const Options& meta);

// What an AC-4 decode's output processing does to the decoded channels, in
// words, for a status line.
[[nodiscard]] std::string ac4_processing(const iclforge::ac4::OutputConfig& output);

// The channels the presentation `config` selects comes out in as coded, read
// off the first of `frames` that selects one, without decoding any audio: what
// a command sizes an output for, or decides a fold by, before the first frame
// decodes. Nothing where no frame selects a presentation, or the decoder does
// not turn the one selected into PCM.
[[nodiscard]] std::optional<std::vector<iclforge::ac4::Speaker>> ac4_presentation_speakers(
    std::span<const iclforge::ac4::SyncFrame> frames, const iclforge::ac4::DecoderConfig& config);

// Checks EMDF object signatures on a stream about to be decoded/monitored,
// when the operator asked for it (verify-objects) and supplied a key. Reads
// the raw stream bytes the same way sign_atmos_stream does - independent of,
// and either before or alongside, whatever Eac3Decoder itself does with
// those same bytes; never routed through it, since that class's own stance
// is that the protection field is opaque per spec (see decoder.hpp). Returns
// the summary, or nullopt if verification was requested but the key could
// not be loaded, or if any signed frame's tag did not match (both cases
// already print their own message). Not requested -> an all-zero summary,
// nothing checked, stream untouched either way: this only reads bytes, it
// never signs. A signed stream is either fully verified or the command
// refuses - matching this project's own "graceful 5.1 fallback is
// either/or" stance - never a silent partial pass. The summary line goes to
// `status`, the caller's status stream: nowhere under quiet, and stderr when
// a "-" output owns stdout (see status_stream above).
std::optional<iclforge::ac3::signing::VerifySummary> apply_object_verification(
    std::span<const std::byte> stream, const Options& meta, FILE* status);

// The keys verify-objects and gate-objects try: each signing-key=<path> in the
// order given, or - with none - the one key ICLFORGE_SIGNING_KEY_FILE /
// ICLFORGE_SIGNING_KEY names. `option` is the word the error uses. nullopt
// means a key could not be loaded or none was offered (both already printed).
[[nodiscard]] std::optional<std::vector<iclforge::base::crypto::SigningKey>> load_object_keyring(
    const Options& meta, std::string_view option);

// gate-objects: the licensed policy (see Options::gate_objects). Returns the
// stream to decode instead of `stream` - every frame whose object layer
// verifies against the keyring byte for byte, every other one reduced to its
// bed by taking the object layer out (iclforge::ac3::signing::gate_atmos_stream)
// - or nullopt, with the reason printed, when a key could not be loaded or a
// frame carries an object layer that can be neither verified nor removed (the
// gate fails closed rather than play objects nothing vouched for). Call it
// only when meta.gate_objects; the caller keeps its own `stream` otherwise,
// so an ordinary decode never copies the stream. The summary line goes to
// `status`, as apply_object_verification's does.
[[nodiscard]] std::optional<std::vector<std::byte>> apply_object_gate(
    std::span<const std::byte> stream, const Options& meta, FILE* status);

// The object layer (TS 103 420's OAMD) an E-AC-3 decode found, reported the
// same way by 'decode' and 'monitor'; nothing when `metadata` is empty. The
// first line is the program's shape - "N dynamic objects[ + the bed's LFE] =
// M objects" for a dynamic-object-only program, the only kind AtmosEncoder
// writes, and "bed [L R C LFE ...] + N dynamic objects = M objects" for a bed
// program, which is what channel-based immersive third-party content is -
// ended by `joc_note`, the caller's word on what became of the JOC audio. A
// trim element, skipped elements and more than one update block per frame
// each add a line. Every line goes to `status` (see status_stream above).
void print_object_summary(FILE* status,
                          const std::optional<iclforge::objects::oba::DecodedProgram>& metadata,
                          std::string_view joc_note);

}  // namespace forge_cli
