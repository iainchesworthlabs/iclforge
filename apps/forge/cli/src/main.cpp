#include <array>
#include <charconv>
#include <cstddef>
#include <exception>
#include <cstdint>
#include <cstdio>
#include <fmt/base.h>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "iclforge/audio/audio_backend.hpp"
#include "iclforge/ac3/version.hpp"
#include "adm/atmos_adm.hpp"
#include "commands/analysis.hpp"
#include "commands/atmos.hpp"
#include "commands/audio_io.hpp"
#include "commands/containers.hpp"
#include "commands/content_signature.hpp"
#include "commands/decode.hpp"
#include "commands/encode.hpp"
#include "commands/live_audio.hpp"
#include "commands/lyrics.hpp"
#include "commands/probe.hpp"
#include "commands/project.hpp"
#include "commands/stream_tools.hpp"
#include "commands/synth.hpp"
#include "commands/truehd.hpp"
#include "exit_codes.hpp"
#include "imf/imf_package.hpp"
#include "platform/console_encoding.hpp"
#include "profiling.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"
#include "iclforge/base/crypto/signing_key.hpp"
#include "operator_keys.hpp"
#include "support.hpp"
#include "usage.hpp"

int run_main(int argc, char** argv);

namespace {

namespace plan = iclforge::ac3::plan;

using namespace forge_cli;
using namespace forge_cli::commands;

// ---------------------------------------------------------------------------
// The command table. Every command is one row: its name, how many positional
// arguments it needs, the argument spec the usage text prints, and the code
// that runs it.
//
// It replaces a chain of `if (command == ...)` comparisons, each of which
// repeated `args.size() > N ? parse(args[N]) : default` for every parameter.
// That repetition is where this file kept going wrong: consolidating six
// parallel branches turned up SIX argv faults of exactly one shape - an entry
// counting from the wrong base, or reading a slot it had not checked. Two
// would have written output to a file named after the duration. None was
// visible in a build or a unit test, because the indices are only wrong
// relative to a convention nothing states in one place.
//
// Here the convention is stated once: args[0] is the command, so args[1] is
// the first parameter, and min_args is checked before any handler runs.
// usage.hpp's print_usage()/print_command_help() are generated from the
// same rows, so the help cannot drift from what dispatch accepts - it
// already had, with eac3-silence and eac3-sine missing from it entirely.
// ---------------------------------------------------------------------------

struct Args {
    std::span<char* const> a;
    const Options& meta;
    bool couple;

    [[nodiscard]] std::string_view str(std::size_t i, std::string_view fallback = {}) const {
        return i < a.size() ? std::string_view{a[i]} : fallback;
    }
    [[nodiscard]] std::uint32_t u32(std::size_t i, std::uint32_t fallback) const {
        return i < a.size() ? parse_u32_or(a[i], fallback) : fallback;
    }
    // A generator's [seconds] argument. Every generator counts whole seconds
    // (its frame count is seconds * 48000 rounded up to a frame), and u32's
    // silent fallback made "0.5" - which does not parse as one - quietly
    // produce the 5 s default instead. So a token that is present but is not
    // a whole number is refused by name (nullopt, already reported, for the
    // row to return kExitUsage), and only an ABSENT one takes the default.
    [[nodiscard]] std::optional<std::uint32_t> whole_seconds(std::size_t i,
                                                             std::uint32_t fallback) const {
        if (i >= a.size()) {
            return fallback;
        }
        const std::string_view text{a[i]};
        std::uint32_t value = 0;
        const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (ec != std::errc{} || ptr != text.data() + text.size()) {
            fmt::println(stderr, "error: seconds must be a whole number (got '{}')", text);
            return std::nullopt;
        }
        return value;
    }
    // Signed, unlike u32: routing a negative token through parse_u32_or (which
    // parses unsigned) always fails and silently returns 0 rather than
    // `fallback` - the wrong answer for the sentinel values several commands
    // read as "unset" or "default" (e.g. play's device index). from_chars
    // for a signed int accepts the leading '-' directly, so this parses
    // the token itself instead of bouncing through the unsigned path.
    [[nodiscard]] int i32(std::size_t i, int fallback) const {
        if (i >= a.size()) {
            return fallback;
        }
        const std::string_view text{a[i]};
        int value = 0;
        const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
        return ec == std::errc{} && ptr == text.data() + text.size() ? value : fallback;
    }
    // Every positional argument from index i onward, for the one command
    // whose argument list is variadic ('cat' joins as many inputs as it is
    // given). Returned as string_views over argv, which outlives the call.
    [[nodiscard]] std::vector<std::string_view> tail(std::size_t i) const {
        std::vector<std::string_view> out;
        for (; i < a.size(); ++i) {
            out.emplace_back(a[i]);
        }
        return out;
    }
};

// What a command needs beyond plain file I/O to run at all in THIS build. Most commands need
// nothing. Several need the machine's audio hardware; one (atmos-adm) needs a library that is not
// part of every build - either way, unmet() below answers with the same {available, reason} shape
// (iclforge::audio::Capability), so dispatch and the usage listing treat both kinds of "not here"
// identically.
//
// This is a column in the table rather than a check inside each handler for
// the same reason min_args is: stated once, beside the command it describes,
// and read by both dispatch and the usage text so the two cannot disagree
// about which commands exist here.
//
// 'live' needs kCapture, not a new combined category: capture is the one
// hard requirement (no capture endpoint, no session at all), while its
// monitor/passthrough legs are soft - unavailable or refused there degrades
// to a warning and a file-only session, exactly like plugging into a
// receiver that says no. Only 'monitor' (which does nothing BUT play back)
// needs kMonitor as a hard gate, the same way 'play'/'outputs' need
// kPassthrough.
//
// kAdm ('atmos-adm', ADM BWF reader phase 3): unlike the three audio ones, this is not a hardware
// question - it is whether iclforge::adm were linked into this build at all
// (ICLFORGE_BUILD_ADM, default OFF - see the root CMakeLists.txt's own option()). Answered the
// same way regardless: adm/atmos_adm.hpp's forge_cli::adm_capability(), backed by exactly one of
// adm/enabled/atmos_adm.cpp or adm/disabled/atmos_adm.cpp (see run_atmos_adm's own comment for
// why a CMake-selected file, not a preprocessor conditional, decides this).
//
// kIab ('imf-package') asks the same of iclforge::iab (ICLFORGE_BUILD_IAB, default ON), through
// imf/{enabled,disabled}/imf_package.cpp.
enum class Needs : std::uint8_t { kNothing, kCapture, kPassthrough, kMonitor, kSpatial, kAdm, kIab };

// The unmet requirement, or nullptr when this build/platform can satisfy it.
//
// Note what kCapture/kPassthrough/kMonitor are not: an OS test. main.cpp never asks whether it is
// on Windows - it asks the one translation unit CMake compiled from
// libs/audio/src/backend/<os>/ what that backend can do, and prints the answer
// that unit supplied. The day a Unix capture backend lands, capture flips to
// available in that file alone and 'devices' and 'record' start working here
// with no change to this file. kAdm asks the analogous question of
// adm/{enabled,disabled}/atmos_adm.cpp instead - a library-linked-or-not fact rather than an
// OS one, answered by the identical "ask the compiled-in file" shape.
const iclforge::audio::Capability* unmet(Needs needs) {
    const auto& backend = iclforge::audio::audio_backend();
    switch (needs) {
        case Needs::kNothing: return nullptr;
        case Needs::kCapture: return backend.capture.available ? nullptr : &backend.capture;
        case Needs::kPassthrough:
            return backend.passthrough.available ? nullptr : &backend.passthrough;
        case Needs::kMonitor: return backend.monitor.available ? nullptr : &backend.monitor;
        case Needs::kSpatial: return backend.spatial.available ? nullptr : &backend.spatial;
        case Needs::kAdm: {
            const auto& adm = forge_cli::adm_capability();
            return adm.available ? nullptr : &adm;
        }
        case Needs::kIab: {
            const auto& iab = forge_cli::iab_capability();
            return iab.available ? nullptr : &iab;
        }
    }
    return nullptr;
}

struct Command {
    std::string_view name;
    std::size_t min_args;  // positional count INCLUDING the command itself
    std::string_view spec;
    std::string_view note;
    // Which usage.hpp grammar sections this command's own arguments and
    // options actually reach - the column that turns the old "print all ~130
    // lines of prose on any argument error" into `forge help <command>`
    // printing just this row and just those paragraphs. Stated beside the
    // command it describes, for the same reason min_args and needs are.
    std::uint32_t topics;
    Needs needs;
    int (*run)(const Args&);
};

// The three commands that print rather than encode: the help itself, the
// generated man page and the generated shell completions. Declared here and
// defined below kCommands, because all three read that table - a forward
// declaration is cheaper than a self-referential constexpr initializer and
// makes the dependency obvious in the direction it actually runs.
int run_help(const Args& x);
int run_man();
int run_completions(std::string_view shell);

// One command, given as the words after `forge`, through the same entry point a shell's line goes
// through: `forge project` runs the commands a project stands for this way, so that they are
// parsed, refused and run by exactly the code a person's own line would meet.
int run_words(const std::vector<std::string>& words) {
    std::vector<std::string> storage{"forge"};
    storage.insert(storage.end(), words.begin(), words.end());
    std::vector<char*> pointers;
    pointers.reserve(storage.size());
    for (auto& word : storage) {
        pointers.push_back(word.data());
    }
    return run_main(static_cast<int>(pointers.size()), pointers.data());
}

// Every command, always - including atmos-adm and atmos-iab, whether or not ICLFORGE_BUILD_ADM
// linked iclforge::adm into this particular build (see Needs::kAdm/unmet()
// above and run_atmos_adm's own comment): a command this build cannot run is listed with Needs
// gating it, never sized out of the table entirely - the identical "listed, not hidden" treatment
// kCapture/kPassthrough/kMonitor commands already get (see print_usage()'s own comment below on
// why hiding would be a lie about a command that exists and would work elsewhere).
constexpr std::array<Command, 51> kCommands{{
    {"silence", 2, "<out.ac3|out.thd> [seconds] [bitrate_kbps]", "", topic::kNone,
     Needs::kNothing,
     [](const Args& x) {
         const auto seconds = x.whole_seconds(2, 5);
         return seconds ? run_silence(x.str(1), *seconds, x.u32(3, 192)) : kExitUsage;
     }},
    {"sine", 2, "<out.ac3|out.thd> [seconds] [bitrate_kbps] [freq_hz] [amp_pct] [layout]", "",
     topic::kLayout | topic::kMeta,
     Needs::kNothing,
     [](const Args& x) {
         const auto seconds = x.whole_seconds(2, 5);
         return seconds ? run_sine(x.str(1), *seconds, x.u32(3, 192), x.u32(4, 1000),
                                   x.u32(5, 50), x.str(6, "stereo"), x.couple, x.meta)
                        : kExitUsage;
     }},
    {"orbit", 2, "<out.ac3> [seconds] [bitrate_kbps] [orbit_seconds]", "", topic::kMeta,
     Needs::kNothing,
     [](const Args& x) {
         const auto seconds = x.whole_seconds(2, 8);
         return seconds ? run_orbit(x.str(1), *seconds, x.u32(3, 448), x.u32(4, 4), x.meta)
                        : kExitUsage;
     }},
    {"atmos", 2, "<out.ec3> [seconds] [bitrate_kbps] [objects] [orbit_seconds] [mode]", "",
     topic::kAtmos | topic::kMeta | topic::kObjects,
     Needs::kNothing,
     [](const Args& x) {
         const auto seconds = x.whole_seconds(2, 8);
         return seconds ? run_atmos(x.str(1), *seconds, x.u32(3, 448), x.u32(4, 4),
                                    x.u32(5, 6), x.str(6, "objects"), x.meta)
                        : kExitUsage;
     }},
    {"atmos-path", 3, "<out.ec3> <paths.txt> [seconds] [bitrate_kbps] [objects]",
     "makes objects that follow a scene file that you write, and not the built-in orbit",
     topic::kAtmos | topic::kPaths | topic::kMeta | topic::kObjects,
     Needs::kNothing,
     [](const Args& x) {
         const auto seconds = x.whole_seconds(3, 8);
         return seconds ? run_atmos_path(x.str(1), x.str(2), *seconds, x.u32(4, 448),
                                         x.u32(5, 0), x.meta)
                        : kExitUsage;
     }},
    {"atmos-encode", 3, "<in.wav> <out.ec3|out.ac4|out.mp4> [bitrate_kbps] [objects] [paths.txt]",
     "Makes each source channel an object. A scene file is optional, in the same formats as for "
     "atmos-path. It moves the objects that it names, and the others keep their default "
     "positions. With codec=ac4, the output is AC-4 objects (A-JOC, or coding=direct) in a raw "
     "stream or an MP4 file.",
     topic::kStdio | topic::kAtmos | topic::kPaths | topic::kMulti | topic::kMeta |
         topic::kObjects | topic::kContentSignature,
     Needs::kNothing,
     [](const Args& x) {
         return run_atmos_encode(x.str(1), x.str(2), x.u32(3, 448), x.u32(4, 0), x.meta,
                                 x.str(5));
     }},
    {"atmos-adm", 3, "<in.adm.wav> <out.ec3|out.ac4> [bitrate_kbps] [programme_id]",
     "Encodes an ADM BWF master (BS.2076-2 ADM XML in BW64 or RF64) to E-AC-3 with JOC (the "
     "default). With codec=ac4, it makes an AC-4 object substream: coding=ajoc (the default) or "
     "coding=direct. Each bed channel and object of the audioProgramme becomes a dynamic object, "
     "and moves as the file tells it to. No scene file is necessary. If the master has more of them "
     "than the stream can carry, the command mixes the nearest ones together. Only in builds with "
     "-DICLFORGE_BUILD_ADM=ON",
     topic::kAtmos | topic::kMeta | topic::kObjects,
     Needs::kAdm,
     [](const Args& x) {
         return run_atmos_adm(x.str(1), x.str(2), x.u32(3, 448), x.meta, x.str(4));
     }},
    {"atmos-iab", 3, "<in.iab|in.mxf> <out.ec3|out.ac4> [bitrate_kbps]",
     "Encodes a Dolby Atmos cinema or IMF master (SMPTE ST 2098-2 Immersive Audio Bitstream) to "
     "E-AC-3 with JOC (the default). The input is a bare .iab file or an MXF Track File. With "
     "codec=ac4, it makes an AC-4 object substream: coding=ajoc (the default) or coding=direct. "
     "Each bed channel and object of the file becomes a dynamic object, and moves as the file "
     "tells it to. No scene file is necessary. If the master has more of them than the stream can "
     "carry, the command mixes the nearest ones together. Only in builds with "
     "-DICLFORGE_BUILD_ADM=ON",
     topic::kAtmos | topic::kMeta | topic::kObjects,
     Needs::kAdm,
     [](const Args& x) { return run_atmos_iab(x.str(1), x.str(2), x.u32(3, 448), x.meta); }},
    {"imf-package", 3, "<in.iab|in.mxf> <out_dir>",
     "Makes an IMF package around an Immersive Audio Bitstream. It writes an IMF IAB track file "
     "(SMPTE ST 2067-201) from a .iab file, or copies an MXF track file as it is. Beside it, it "
     "writes the composition playlist (CPL), the packing list (PKL) and ASSETMAP.xml. With "
     "imf-base=, the CPL is a new version of a composition that has pictures.",
     topic::kImfPackage,
     Needs::kIab,
     [](const Args& x) {
         return run_imf_package({.input = std::string(x.str(1)),
                                 .directory = std::string(x.str(2)),
                                 .title = x.meta.imf_title,
                                 .base_cpl = x.meta.imf_base_cpl,
                                 .kind = x.meta.imf_kind,
                                 .issuer = x.meta.imf_issuer,
                                 .languages = x.meta.imf_languages,
                                 .applications = x.meta.imf_applications});
     }},
    {"atmos-cbi", 3, "<in.wav> <out.ec3> [bitrate_kbps] [layout]",
     "Encodes a channel-based immersive bed to E-AC-3 with JOC, with no dynamic objects "
     "(program.bed != 0). This is the shape of --input-format cbi_wav of Dolby's "
     "dee_ddpjoc_encoder. The layout is 5.1.4, 7.1.4 or 9.1.6 (default: from the number of "
     "channels in the file).",
     topic::kStdio | topic::kAtmos | topic::kMeta | topic::kObjects,
     Needs::kNothing,
     [](const Args& x) {
         return run_atmos_cbi(x.str(1), x.str(2), x.u32(3, 448), x.str(4), x.meta);
     }},
    {"lyrics-to-lrc", 3, "<in.lrc|in.srt|in.ass|in.kar> <out.lrc>",
     "Writes a lyrics file as UTF-8 LRC, which each player can read. It keeps the singers of a "
     "duet, the word times and the gaps between cues. lyrics-encoding=<page> reads a file in a "
     "code page (windows-1252, shift-jis, gbk, ...). It never replaces the file that it reads, "
     "and it replaces a different file only with overwrite=1.",
     topic::kLyricsConvert,
     Needs::kNothing,
     [](const Args& x) { return run_lyrics_convert(x.str(1), x.str(2), x.meta); }},
    {"strip-objects", 3, "<in.ec3> <out.ec3>",
     "removes the JOC and OAMD object data from an E-AC-3 stream, and keeps a bit-identical bed",
     topic::kStdio | topic::kMeta,
     Needs::kNothing,
     [](const Args& x) { return run_strip_objects(x.str(1), x.str(2), x.meta); }},
    {"record", 2, "<out.ac3|out.ec3|out.ac4> [seconds] [bitrate_kbps] [device_index]",
     "Captures audio directly to a file. layout=, codec= and container= set its shape, and "
     "codec=ac4 encodes AC-4.",
     topic::kTake | topic::kLayout | topic::kMeta,
     Needs::kCapture,
     [](const Args& x) {
         return run_record(x.str(1), x.u32(2, 5), x.u32(3, 192), x.i32(4, 0), x.meta);
     }},
    {"live", 3,
     "<out.ac3|out.ec3|out.ac4|out.thd> <capture_device> [seconds] [bitrate_kbps] [monitor_device] "
     "[passthrough_device] [mode]",
     "Captures, encodes, and plays the result on a monitor device, a passthrough device or the "
     "two. codec=ac4 encodes AC-4, and AC-4 objects with the mode atmos. codec=truehd "
     "encodes TrueHD. The monitor decodes the stream of the file.", topic::kLive | topic::kTake | topic::kLayout | topic::kAtmos | topic::kMulti | topic::kMeta,
     Needs::kCapture,
     [](const Args& x) {
         return run_live(x.str(1), x.i32(2, 0), x.u32(3, 10), x.u32(4, 192), x.i32(5, -2),
                         x.i32(6, -2), x.str(7, "channels"), x.meta);
     }},
    {"encode", 3, "<in.wav> <out.ac3> [bitrate_kbps] [layout] [in2.wav]",
     "in2.wav: the Ch2 of layout 1+1, if Ch1 is a different mono file. For more than one source, "
     "you can also use src= and map=.",
     topic::kStdio | topic::kLayout | topic::kMulti | topic::kMeta,
     Needs::kNothing,
     [](const Args& x) {
         return run_encode(x.str(1), x.str(2), x.u32(3, 192), x.couple, x.str(4), x.meta,
                           x.str(5));
     }},
    {"eac3-silence", 2, "<out.ec3> [seconds] [bitrate_kbps] [layout]", "", topic::kLayout | topic::kMeta,
     Needs::kNothing,
     [](const Args& x) {
         const auto seconds = x.whole_seconds(2, 5);
         return seconds ? run_eac3_silence(x.str(1), *seconds, x.u32(3, 192),
                                           x.str(4, "stereo"), x.meta)
                        : kExitUsage;
     }},
    {"eac3-sine", 2,
     "<out.ec3> [seconds] [bitrate_kbps] [freq_hz] [amp_pct] [layout]", "", topic::kLayout | topic::kMeta,
     Needs::kNothing,
     [](const Args& x) {
         const auto seconds = x.whole_seconds(2, 5);
         return seconds ? run_eac3_sine(x.str(1), *seconds, x.u32(3, 192), x.u32(4, 1000),
                                        x.u32(5, 50), x.str(6, "stereo"), x.meta)
                        : kExitUsage;
     }},
    {"eac3-encode", 3,
     "<in.wav> <out.ec3> [bitrate_kbps] [tools] [layout] [vbr] [in2.wav]",
     "in2.wav: the Ch2 of layout 1+1, if Ch1 is a different mono file. For more than one source, "
     "you can also use src= and map=. programme2= (up to programme8=) is different. It adds one "
     "more independent E-AC-3 substream, not a channel of this one. That substream has its own "
     "layout, bit rate, dialnorm and metadata (programmeN-layout=, -bitrate= and -<field>=).",
     topic::kStdio | topic::kLayout | topic::kTools | topic::kVbr | topic::kMulti | topic::kMeta,
     Needs::kNothing,
     [](const Args& x) {
         return run_eac3_encode(x.str(1), x.str(2), x.u32(3, 192), x.str(4, "none"), x.str(5),
                                x.str(6, "off"), x.meta, x.str(7));
     }},
    {"ac4-encode", 3, "<in.wav> <out.ac4|out.mp4> [bitrate_kbps]",
     "Encodes mono, stereo, 5.0, 5.1, 5.0.4 or 5.1.4 at 48 or 44.1 kHz to AC-4. The WAV order is "
     "that of decode. The output is raw sync frames with CRC, or an MP4 with the 'ac-4' sample "
     "entry for a .mp4, .m4a or .mov name. The codec mode comes from the bit rate for each "
     "channel. In mono and stereo, it is ASPX (A-SPX above a crossover, with companding at the "
     "lower rates) below 96 kbps, and SIMPLE from there. In 5.X, it is ASPX_ACPL_3 (a Lo/Ro "
     "downmix and A-CPL) below 22.4 kbps. It is ASPX_ACPL_2 (downmixes of each side and C, and "
     "A-CPL) below 33.6, ASPX below 76.8, and SIMPLE from there. 5.1.4 uses the immersive "
     "element, as the 5.1.4 streams of DEE do. It is in ASPX_ACPL_2 below 480 kbps in total, "
     "ASPX_SCPL below 640, and SCPL from there. The options below set the codec mode, the frame "
     "rate, the rate mode, the I-frames, the CRC and the metadata. substreamN= adds a substream "
     "with its own input, and presentationN= adds a presentation that plays substreams. "
     "syntax-trace=<file> writes what the encoder writes.",
     topic::kStdio | topic::kAc4Encode | topic::kContentSignature,
     Needs::kNothing,
     [](const Args& x) { return run_ac4_encode(x.str(1), x.str(2), x.u32(3, 192), x.meta); }},
    {"truehd-encode", 3, "<in.wav> <out.thd|out.mlp|out.mkv|out.mp4|out.ts|out.m2ts>",
     "Encodes 1 to 8 channels of 16 or 24 bit PCM to a lossless TrueHD stream. The rate is 44.1, "
     "48, 88.2, 96, 176.4 or 192 kHz. The speakers come from the channel mask of the WAV. Without "
     "a mask, the order is that of TrueHD (L R C LFE Ls Rs Lrs Rrs). src=, map= and offset= put "
     "the channels of more than one WAV at TrueHD channels. The output is a bare stream, or "
     "Matroska, MP4 or a Blu-ray transport stream for a .mkv, .mp4, .ts or .m2ts name. A .mlp name "
     "gives an MLP stream of 1 to 6 channels, with a peak rate of 9600 kbit/s and no downmix or "
     "channel meaning. A decode gives the same samples, bit for bit, and the strict decode of "
     "FFmpeg does too. Each restart interval (truehd-restart=, default 128 access units) has FIR prediction (truehd-fir-order=) "
     "and a pair matrix where it helps (truehd-matrix=). The encoder uses the shortest of three "
     "codebooks or raw residuals. With truehd-downmix=standard, the 2 and 6 channel presentations "
     "are a stereo and a 5.1 downmix of the source (truehd-downmix-gains=). With none, they are "
     "the first channels of the source. The stream stays in truehd-peak-rate= (18000 kbit/s, the "
     "maximum of Blu-ray) and in the 75 ms of TH spec section 18. truehd-rate-check=lenient "
     "writes a stream that does not, and counts the errors. verify decodes each access unit after "
     "its encode, and compares it with the input. 24 bit input stays 24 bit. 16 bit input gives "
     "the same samples, and the stream has its empty low bits as an output shift. "
     "truehd-dialnorm-6ch= and the options with similar names set the channel meaning (TH spec "
     "section 14) in each major sync. Without them, it is zero. This is provisional, with no "
     "reference until the DEE set.",
     topic::kStdio | topic::kTruehd,
     Needs::kNothing,
     [](const Args& x) { return run_truehd_encode(x.str(1), x.str(2), x.meta); }},
    {"truehd-atmos", 3,
     "<objects.wav|master.adm.wav|master.iab|master.mxf> <out.thd|out.mkv|out.mp4|out.ts|out.m2ts> [paths.txt]",
     "Encodes the object channels of a TrueHD Atmos stream. The input is 2 to 16 channels of 24 "
     "bit PCM at 48, 96 or 192 kHz, or an ADM master (BW64) or IAB master (a bare .iab file "
     "or an MXF Track File). The masters need -DICLFORGE_BUILD_ADM=ON. A "
     "master gives its LFE first, then its beds and objects, on their own paths. If there are "
     "more than fit, the command mixes the nearest ones together. The two "
     "higher rates are provisional: there is no record that a Dolby tool read the object metadata "
     "there. At all three rates, the bed is 7.1 and the metadata frame is 1536 samples. The "
     "objects go in substream 3 (restart sync 0x31EC). The first channel is the LFE "
     "(truehd-objects-lfe=off: all are objects). A 7.1 bed goes in substreams 0 to 2. It is "
     "truehd-bed=<7.1 WAV>, or the renderer puts the objects on 7.1 from the same metadata. The "
     "positions of the objects go in the evolution frames of the access units, one frame each "
     "1536 samples. paths.txt is the scene file of atmos-path, for the objects after the LFE. The "
     "others stay in an even fan around the room. A decode with truehd-presentation=all gives the "
     "object channels back, bit for bit, and the best presentation gives the bed. The "
     "open-source truehdd decoder reads substream 3. The stream has no signature, and a licensed "
     "decoder can refuse it (libs/truehd/ERRATA.md entries 61 to 64, and 104). "
     "The other truehd-* options are the same as for truehd-encode.",
     topic::kStdio | topic::kTruehd | topic::kObjects,
     Needs::kNothing,
     [](const Args& x) { return run_truehd_atmos(x.str(1), x.str(2), x.str(3), x.meta); }},
    {"ac4-sign", 3, "<in.ac4> <out.ac4> content-key=<path> content-chain=<path> [publisher-uuid=<uuid>]",
     "Makes a signed copy of a raw AC-4 stream. It adds a content signature after the last sync "
     "frame (ECDSA P-256, in Thrift, with the certificate chain). The key and the chain are your "
     "own, and the program has none. The sync frames do not change, so a signed file plays the "
     "same as the original. It refuses an MP4, because CS spec v2.6 does not include one. "
     "publisher-uuid= (the UUID of your publisher account), publisher-name=, product-id=, "
     "product-name=, wrapper-name=, os-name=, os-version= and os-description= tell who signed, "
     "and where. leaf-title= and signed-date= change what it writes and checks.",
     topic::kStdio | topic::kContentSignature,
     Needs::kNothing,
     [](const Args& x) { return run_ac4_sign(x.str(1), x.str(2), x.meta); }},
    {"ac4-verify", 2, "<in.ac4> [trust-anchor=<path>] [pin=<fingerprint>]",
     "Checks the content signature of a raw AC-4 stream. It checks the digests, the ECDSA "
     "signature, the chain and its dates, and the title of the signing certificate. It exits 0 "
     "only if the signature is correct and a trust-anchor= or pin= agrees with its certificates. "
     "unanchored-ok also accepts a correct signature without an anchor. check-content prints the "
     "checks and always exits 0. It checks the certificates at the signed date, unless "
     "verify-time= gives a different time. verify-content also refuses a signer nonce or a "
     "publisher UUID that is not as CS spec v2.6 section 5.3 asks. expect-publisher-uuid= gives "
     "the publisher accounts to accept, because the UUID is not in the certificate.",
     topic::kStdio | topic::kContentSignature,
     Needs::kNothing,
     [](const Args& x) { return run_ac4_verify(x.str(1), x.meta); }},
    {"decode", 3, "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> <out.wav> [objects_dir] [adm_out]",
     "Decodes AC-3, E-AC-3, AC-4, TrueHD or MLP, bare or in a container. The stream sets the "
     "codec. AC-4: all layouts up to 7.1.4, and the immersive element in all codec modes. A "
     "presentation with objects (A-JOC or direct-coded) renders them to the speakers of the "
     "output (default 7.1.4). syntax-trace=<file> writes what the decoder reads. objects_dir: "
     "writes the PCM of each object there, as object_NN.wav. For E-AC-3 Atmos, these are the "
     "objects from JOC. adm_out (needs -DICLFORGE_BUILD_ADM=ON): writes a Dolby Atmos Master ADM "
     "Profile BW64 there. Bed and LFE channels stay at their speakers, and dynamic objects move "
     "on their own timeline. TrueHD: truehd-presentation=all gives objects_dir each channel of "
     "substream 3, and gives adm_out its beds and objects (provisional, libs/truehd/ERRATA.md "
     "entry 61). A different presentation gives adm_out only its bed. strict: exits 2 if a frame "
     "or unit was lost after the first one that decoded, and the output still has all that "
     "decoded. A lost unit is an AC-4 frame that waits for an I-frame, a concealed frame, or a "
     "TrueHD unit that a lenient decode dropped. Without strict, such a decode exits 0 with a "
     "warning.",
     topic::kStdio | topic::kDecode | topic::kAc4Decode | topic::kTruehd | topic::kObjects |
         topic::kContentSignature,
     Needs::kNothing,
     [](const Args& x) { return run_decode(x.str(1), x.str(2), x.meta, x.str(3), x.str(4)); }},
    {"probe", 2, "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> [json=1] [detail=frames|blocks]",
     "Shows what is in a stream, bare or in a container, as a table or as JSON. AC-3 and E-AC-3: "
     "layout, substreams, metadata, objects, tools and CRC. AC-4: the TOC, presentations and "
     "substream groups. TrueHD and MLP: substreams, rate, and the parity and CRC checks. For "
     "TrueHD, it also shows the channel meaning of TH spec section 14 (provisional, with no "
     "reference until the DEE set). In a container, it also shows what the container tells about "
     "its track.",
     topic::kStdio | topic::kProbe,
     Needs::kNothing, [](const Args& x) { return run_probe(x.str(1), x.meta); }},
    {"transcode", 3, "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp> <out.ac3|out.ec3|out.ac4> [bitrate_kbps] [layout]",
     "Decodes a stream and encodes it again, and keeps dialnorm, compr and the mix metadata. Use "
     "it to send E-AC-3 as AC-3 to an optical output, or to an HDMI device that accepts only "
     "AC-3. It also goes between AC-4 and AC-3 or E-AC-3, in the two directions. From AC-4, the "
     "programme is one presentation, which it selects as decode does. It decodes that without "
     "DRC, and keeps its drc_eac3_profile, dialnorm and downmix values. To AC-4, it keeps the "
     "dialnorm and downmix values of the source, and drc= gives the DRC profile. It can encode "
     "TrueHD and MLP to each of the three codecs, and keeps their dialogue norm. The output codec "
     "comes from the end of the output name, or from codec=. The default bit rate is 448 kbps, or "
     "192 for AC-4.",
     topic::kLayout | topic::kStreamTools | topic::kAc4Decode,
     Needs::kNothing,
     [](const Args& x) {
         return run_transcode(x.str(1), x.str(2), x.u32(3, 0), x.str(4), x.meta);
     }},
    {"metadata", 3, "<in.ac3|in.ec3|in.ac4|in.thd> <out.ac3|out.ec3|out.ac4|out.thd>",
     "Changes dialnorm, compr, bsmod and dsurmod in a stream, and writes its CRCs again. It "
     "copies the audio with no change and no new encode. For AC-4, it changes dialnorm, the DRC "
     "profile and the stereo downmix values that the stream has, in each presentation. For TrueHD, it sets the channel meaning "
     "of TH spec section 14 in each major sync, with its CRC. truehd-dialnorm-6ch= and the "
     "options with similar names give the values. This is provisional, with no reference until "
     "the DEE set.",
     topic::kStreamTools | topic::kTruehd,
     Needs::kNothing,
     [](const Args& x) { return run_metadata(x.str(1), x.str(2), x.meta); }},
    {"normalize", 3, "<in.ac3|in.ec3|in.ac4|in.thd> <out.ac3|out.ec3|out.ac4|out.thd>",
     "Measures the BS.1770-4 loudness, and writes the dialnorm for it (ATSC A/85 §8). The audio "
     "does not change. For AC-4, it measures each presentation. For TrueHD, the integrated loudness of each presentation (BS.1770-5 Annex "
     "3) sets its dialogue norm in each major sync. The stream is lossless, so only the field "
     "changes, and there is no gain. This is provisional, with no reference until the DEE set.",
     topic::kStreamTools | topic::kTruehd,
     Needs::kNothing,
     [](const Args& x) { return run_normalize(x.str(1), x.str(2), x.meta); }},
    {"cut", 3, "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp> <out> [start_seconds] [duration_seconds]",
     "Copies a part of a stream, from one access unit to another, with no new encode. For AC-4, "
     "the part starts at the first I-frame at or after the start time. For TrueHD "
     "and MLP, the part starts at the first access unit with a major sync at or after the start "
     "time. The command prints the time that it used.",
     topic::kStreamTools | topic::kTruehd,
     Needs::kNothing,
     [](const Args& x) { return run_cut(x.str(1), x.str(2), x.str(3), x.str(4), x.meta); }},
    {"cat", 4, "<out> <in1> <in2> [in3...]",
     "Joins streams, one after the other. The output comes first, because the list of inputs can "
     "have any length. It refuses inputs with a different codec, rate, layout or substream shape. "
     "For AC-4, it also refuses an input that does not start with an I-frame. "
     "For TrueHD and MLP, it also refuses an input that does not start with a major sync.",
     topic::kStreamTools | topic::kTruehd,
     Needs::kNothing,
     [](const Args& x) {
         const auto inputs = x.tail(2);
         return run_cat(x.str(1), inputs, x.meta);
     }},
    {"levels", 2, "<in.wav|in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts>",
     "Shows the peak and RMS of each channel. AC-4: a presentation as coded. TrueHD and MLP: as "
     "decoded (truehd-presentation=, truehd-check=).",
     topic::kProgramme | topic::kAc4Decode | topic::kTruehd,
     Needs::kNothing,
     [](const Args& x) { return run_levels(x.str(1), x.meta); }},
    {"loudness", 2, "<in.wav|in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts>",
     "Measures the BS.1770-4 loudness, and shows the dialnorm for it adjacent to the value in the "
     "stream. AC-3 and E-AC-3: the first programme. AC-4: a presentation as coded, in the AC-4 "
     "steps of 0.25 dB. TrueHD and MLP: the integrated loudness and true peak (BS.1770-5 Annex 3 "
     "weights; truehd-presentation=, truehd-check=).",
     topic::kAc4Decode | topic::kTruehd,
     Needs::kNothing,
     [](const Args& x) { return run_loudness(x.str(1), x.meta); }},
    {"qc", 2,
     "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> [preset=<name>|all] "
     "[layout=bed|rendered] [objects=<71|512|514|714>] [report=<out.json|out.html>]",
     "Compares the measured loudness with the dialnorm and compr in the stream. It can also apply "
     "a preset gate, and render the objects again (BS.1770-5 Annex 4). AC-4: a presentation as "
     "coded, against its dialnorm and the loudness that it states. TrueHD and MLP: an integrity "
     "gate (lossless check, CRCs, parity and the data rate of TH spec section 18). It also shows "
     "the loudness of each presentation and its dialogue norm. The preset applies to "
     "truehd-presentation= (default: the largest). It exits 6 if a gate fails.",
     topic::kQc | topic::kProgramme | topic::kAc4Decode | topic::kTruehd,
     Needs::kNothing, [](const Args& x) { return run_qc(x.str(1), x.meta); }},
    {"spdif", 3, "<in.ac3|in.ec3|in.ac4|in.thd> <out.wav>",
     "Writes IEC 61937 bursts as a PCM16 WAV that you can play. From an E-AC-3 stream with more "
     "than one programme, it uses one (programme=). AC-4 uses the bursts of IEC 61937-14. TrueHD "
     "uses MAT bursts, in a WAV with eight channels, or as raw bursts for an output name without "
     ".wav.",
     topic::kNone,
     Needs::kNothing,
     [](const Args& x) { return run_spdif(x.str(1), x.str(2), x.meta); }},
    {"unspdif", 3, "<in.wav|in.raw|-> <out.ac3|out.ec3|out.ac4|out.thd|->",
     "Gets the elementary stream back from IEC 61937 bursts, the opposite of 'spdif'. The bursts "
     "can come from an S/PDIF or HDMI capture, or from 'spdif'. '-' is a pipe, for the input or "
     "the output.",
     topic::kStdio,
     Needs::kNothing,
     [](const Args& x) { return run_unspdif(x.str(1), x.str(2), x.meta.keep_partial); }},
    {"project", 2, "<project.forgeproj> [out] [print]",
     "Encodes what a Forge project file tells it to, with the same commands that the command bar "
     "of the Forge window shows. out is the location of the result (default: adjacent to the "
     "project, with the same name). print shows the commands, and does not run them.",
     topic::kNone,
     Needs::kNothing,
     [](const Args& x) {
         // out and print may come in either order: a file is never called print.
         std::string_view out;
         bool print = false;
         for (std::size_t i = 2; i < 4; ++i) {
             const auto word = x.str(i);
             if (word == "print") {
                 print = true;
             } else if (!word.empty()) {
                 out = word;
             }
         }
         return run_project(x.str(1), out, print, run_words);
     }},
    {"mkv", 3, "<in.ac3|in.ec3|in.thd|in.mlp> <out.mkv>",
     "Puts a stream in a Matroska file (A_AC3, A_EAC3 or A_TRUEHD). It refuses AC-4, because "
     "Matroska has no codec ID for it.",
     topic::kMkv,
     Needs::kNothing,
     [](const Args& x) { return run_mkv(x.str(1), x.str(2), x.meta); }},
    {"mp4", 3, "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp> <out.mp4>",
     "Puts a stream in an MP4 file: dac3 or dec3 for AC-3 and E-AC-3, dac4 for AC-4, and 'mlpa' "
     "and 'dmlp' for TrueHD and MLP.", topic::kNone,
     Needs::kNothing,
     [](const Args& x) { return run_mp4(x.str(1), x.str(2), x.meta); }},
    {"fmp4", 3, "<in.ac3|in.ec3|in.ac4|in.mkv|in.mp4|in.ts> <out_dir> [frames_per_fragment]",
     "Writes fragmented MP4 (CMAF) with HLS and DASH manifests, ready for a packager. fallback-51 "
     "also writes a 5.1 version without objects. AC-4 follows TS 103 190-2 Annex H. Each fragment "
     "starts at an I-frame, and the timescale is that of Table E.1. The brands are ca4m and ca4s, "
     "and the DASH descriptors are those of Annex G.",
     topic::kFmp4 | topic::kMeta,
     Needs::kNothing,
     [](const Args& x) { return run_fmp4(x.str(1), x.str(2), x.u32(3, 48), x.meta); }},
    {"ts", 3, "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp> <out.ts|out.m2ts> [dvb|atsc|bluray]",
     "Puts a stream in an MPEG-2 transport stream. AC-4 is for DVB only. TrueHD and MLP use "
     "stream_type 0x83 of Blu-ray (profile bluray, their default). bluray is also the default for "
     "an output with the name .m2ts, which has the 192-byte packets of Blu-ray.",
     topic::kTs | topic::kMeta,
     Needs::kNothing, [](const Args& x) { return run_ts(x.str(1), x.str(2), x.str(3), x.meta); }},
    {"demux", 3, "<in.mkv|in.mp4|in.ts> <out.ac3|out.ec3|out.ac4|out.thd>",
     "Gets the elementary stream out of a container, the opposite of 'mkv'. The first bytes of "
     "the file identify the container, not the file name. From a transport stream, an output name "
     "with .thd or .mlp takes the TrueHD track. A different name takes the first track that the "
     "command can read.",
     topic::kStdio,
     Needs::kNothing, [](const Args& x) { return run_demux(x.str(1), x.str(2)); }},
    {"remux", 3, "<in.mkv|in.mp4|in.ts> <out.mkv|out.mp4|out.ts|out.m2ts> [dvb|atsc|bluray]",
     "Copies a stream from one container to another. The first bytes of the input identify it, "
     "and the extension of the output sets its type. All that the two containers declare comes "
     "from the bitstream again, so this can repair a bad dec3. A .ts output without a profile is "
     "DVB for AC-3, E-AC-3 and AC-4. It is Blu-ray for TrueHD and MLP, which only bluray can "
     "carry. An .m2ts output is Blu-ray.",
     topic::kTs | topic::kMeta,
     Needs::kNothing,
     [](const Args& x) { return run_remux(x.str(1), x.str(2), x.str(3), x.meta); }},
    {"devices", 1, "", "shows the input devices and the loopback capture devices", topic::kNone,
     Needs::kCapture,
     [](const Args&) { return run_devices(); }},
    {"outputs", 1, "", "shows the output devices, and if they accept AC-3 and E-AC-3 passthrough", topic::kNone,
     Needs::kPassthrough,
     [](const Args&) { return run_outputs(); }},
    {"identify", 1, "[device_index] [layout] [seconds] [routing] [level_db]",
     "Plays pink noise on one speaker of an output at a time, through the routing patch, so that "
     "you can hear how the room is connected. layout \"-\" is the layout of the device. routing "
     "1,0,2,3,4,5 exchanges the front pair.",
     topic::kNone,
     Needs::kMonitor,
     [](const Args& x) {
         return run_identify(x.i32(1, -1), x.str(2, "-"), x.u32(3, 2), x.str(4, "-"),
                             static_cast<double>(x.i32(5, -20)));
     }},
    {"play", 2, "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> [device_index]",
     "Sends the stream to a receiver as IEC 61937, in exclusive mode. bsid gives the source "
     "format. If a named device refuses it, the command sends AC-3 or PCM (follow=off: it stops). "
     "TrueHD goes as MAT to an output that opens that link. On all other outputs, it plays the "
     "decode, or AC-3 if the PCM of the output is stereo. No receiver accepts AC-4 on IEC 61937 "
     "at this time, so AC-4 plays as decoded PCM, as 'monitor' plays it.",
     topic::kPlay | topic::kAc4Decode,
     Needs::kPassthrough,
     // -1, not 0: run_play reads a negative index as "the default endpoint",
     // where 0 names the first one 'outputs' lists and demands passthrough of it.
     [](const Args& x) { return run_play(x.str(1), x.i32(2, -1), x.meta); }},
    {"monitor", 2, "<in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> [device_index]",
     "Decodes a stream, and plays it as PCM on a usual output. For TrueHD and MLP, "
     "truehd-presentation= selects the presentation.",
     topic::kDecode | topic::kAc4Decode | topic::kObjects,
     Needs::kMonitor,
     [](const Args& x) { return run_monitor(x.str(1), x.i32(2, -1), x.meta); }},
    {"spatial", 2, "<in.ec3> [device_index]",
     "Plays the objects of a stream on Windows Spatial Sound. The dynamic objects go to their "
     "OAMD positions, and the LFE of the bed stays static.",
     topic::kDecode | topic::kObjects,
     Needs::kSpatial,
     [](const Args& x) { return run_spatial(x.str(1), x.i32(2, -1), x.meta); }},
    {"help", 1, "[<command>|exit-codes]",
     "shows the arguments of one command, not the full manual", topic::kNone,
     Needs::kNothing, run_help},
    {"man", 1, "", "writes the generated groff man page to standard output", topic::kNone, Needs::kNothing,
     [](const Args&) { return run_man(); }},
    {"completions", 2, "<bash|zsh|fish|powershell>",
     "writes the generated completion script for that shell to standard output", topic::kNone, Needs::kNothing,
     [](const Args& x) { return run_completions(x.str(1)); }},
}};

// kCommands as usage.hpp sees it: no handler, no Needs, and this build's own
// answer to "can it run here" already resolved. Rebuilt on every call - 42
// rows of string_view, so there is nothing worth caching and nothing that can
// go stale between the table and what gets printed.
std::vector<CommandInfo> command_infos() {
    std::vector<CommandInfo> infos;
    infos.reserve(kCommands.size());
    for (const auto& c : kCommands) {
        const auto* missing = unmet(c.needs);
        infos.push_back(CommandInfo{.name = c.name,
                                    .spec = c.spec,
                                    .note = c.note,
                                    .topics = c.topics,
                                    .available = missing == nullptr,
                                    .unavailable_reason =
                                        missing != nullptr ? missing->reason : std::string_view{}});
    }
    return infos;
}

const Command* find_command(std::string_view name) {
    for (const auto& c : kCommands) {
        if (c.name == name) {
            return &c;
        }
    }
    return nullptr;
}

// `forge help`, `forge help <command>`, `forge help exit-codes`.
int run_help(const Args& x) {
    const auto topic_name = x.str(1);
    if (topic_name.empty()) {
        print_usage(command_infos());
        return kExitOk;
    }
    if (topic_name == "exit-codes") {
        print_exit_codes();
        return kExitOk;
    }
    const auto infos = command_infos();
    for (const auto& info : infos) {
        if (info.name == topic_name) {
            print_command_help(info);
            return kExitOk;
        }
    }
    fmt::println(stderr, "error: unknown command '{}'", topic_name);
    print_command_index(infos);
    return kExitUsage;
}

int run_man() {
    print_man_page(command_infos());
    return kExitOk;
}

int run_completions(std::string_view shell) {
    return print_completions(shell, command_infos());
}

// decryption-keys= and decryption-key=, which every command takes: the keys for a protected input
// (operator_keys.hpp). They are taken off the command line before the options of a command are
// read, so that no command can repeat one in a message or a report.
struct DecryptionKeyOptions {
    std::vector<std::string_view> files;
    std::vector<std::string_view> entries;

    // Whether `token` was one of the two.
    bool take(std::string_view token) {
        constexpr std::string_view kFiles = "decryption-keys=";
        constexpr std::string_view kEntry = "decryption-key=";
        if (token.starts_with(kFiles)) {
            files.push_back(token.substr(kFiles.size()));
            return true;
        }
        if (token.starts_with(kEntry)) {
            entries.push_back(token.substr(kEntry.size()));
            return true;
        }
        return false;
    }
};

// Reads the keys, and gives them to everything that opens a file. The environment's are used when
// no file is named; what is wrong with them is then only a warning, as the command may not need
// them.
[[nodiscard]] int load_decryption_key_options(const DecryptionKeyOptions& given) {
    using namespace iclforge::base::crypto;
    DecryptionKeys keys;
    if (given.files.empty()) {
        if (const auto loaded = load_decryption_keys({})) {
            keys.merge(*loaded);
        } else if (loaded.error().kind != KeyErrorKind::kAbsent) {
            fmt::println(stderr, "warning: {}", loaded.error().message);
        }
    }
    for (const std::string_view path : given.files) {
        if (path.empty()) {
            fmt::println(stderr, "error: decryption-keys= needs a key file path");
            return kExitUsage;
        }
        const auto loaded = load_decryption_keys(path);
        if (!loaded.has_value()) {
            fmt::println(stderr, "error: {}", loaded.error().message);
            return kExitInput;
        }
        keys.merge(*loaded);
    }
    for (const std::string_view entry : given.entries) {
        const auto parsed =
            parse_decryption_keys(std::as_bytes(std::span{entry}), "decryption-key=");
        if (!parsed.has_value()) {
            fmt::println(stderr, "error: {}", parsed.error().message);
            return kExitUsage;
        }
        keys.merge(*parsed);
    }
    if (!keys.empty()) {
        iclforge::apps::set_operator_keys(std::make_shared<const DecryptionKeys>(std::move(keys)));
    }
    return kExitOk;
}

// Holds a Windows console on UTF-8 for the length of the run and puts its own
// code page back afterwards, so the section signs in this CLI's spec
// citations ("A/52 §7.8" and the seventy-nine others) render as themselves
// rather than as two bytes of the console's own code page. Inert everywhere
// else - platform/console_encoding.hpp is the whole story, including why
// redirected output is unaffected either way.
//
// A guard rather than two bare calls in main() because the code page has to
// go back on every path out, including the two catch blocks below, and a
// destructor is the only thing that covers them without repeating itself.
// The member's initialiser is where the console is switched: there is no
// second state to keep.
class ConsoleEncoding {
public:
    ConsoleEncoding() = default;

    ~ConsoleEncoding() {
        // Flush first, and this ordering is the whole point of the two lines
        // rather than an afterthought. A console interprets bytes with the
        // code page in force when they are WRITTEN, and the MSVC runtime does
        // not line-buffer a console: its setvbuf documentation says outright
        // that line buffering there is full buffering, so a run printing less
        // than one buffer's worth still has all of it pending when main
        // returns. Restoring first would hand that pending text to the CRT's
        // own exit-time flush, after the code page had already gone back -
        // which is the very rendering this class exists to prevent, arrived
        // at from the other direction. std::fflush(nullptr) is every open
        // output stream, which covers stderr as well and, since nothing here
        // calls sync_with_stdio(false), std::cout with them.
        //
        // (void) for the reason support.cpp casts its own two fflush calls:
        // cert-err33-c is on (.clang-tidy) and there is nothing to do about a
        // failure here anyway - the run is over and the report has been
        // written or it has not.
        (void)std::fflush(nullptr);
        iclforge::cli::platform::restore_console_encoding(previous_);
    }

    ConsoleEncoding(const ConsoleEncoding&) = delete;
    ConsoleEncoding& operator=(const ConsoleEncoding&) = delete;
    ConsoleEncoding(ConsoleEncoding&&) = delete;
    ConsoleEncoding& operator=(ConsoleEncoding&&) = delete;

private:
    unsigned int previous_ = iclforge::cli::platform::set_console_utf8();
};

}  // namespace

int run_main(int argc, char** argv) {
    const std::span<char*> raw{argv, static_cast<std::size_t>(argc)};
    if (raw.size() > 1 &&
        (std::string_view{raw[1]} == "--version" || std::string_view{raw[1]} == "-v")) {
        fmt::println("{}", iclforge::ac3::version_details());
        return kExitOk;
    }
    // Split the command line into positional arguments and metadata options. An
    // option is a key=value token or one of the bare flags, so the positional
    // arguments keep their places whether options are present or not, and
    // options may appear in any order.
    //
    // --help/-h are neither: they carry no '=' and are not option words, so
    // they would otherwise land among the positionals and be read as a file
    // name. They are lifted out here instead and answered before anything
    // else runs, so `forge encode --help` works whether or not the rest of
    // the command line would have satisfied `encode`.
    std::vector<char*> args{};      // args[0] is the command
    std::vector<char*> options{};
    bool couple_flag = false;
    bool help_flag = false;
    DecryptionKeyOptions decryption_keys;
    for (std::size_t i = 1; i < raw.size(); ++i) {
        const std::string_view token{raw[i]};
        if (decryption_keys.take(token)) {
            continue;
        }
        if (token == "--help" || token == "-h") {
            help_flag = true;
            continue;
        }
        const bool is_option = token.find('=') != std::string_view::npos ||
                               token == "couple" || token == "heavy" || token == "heavy2" ||
                               token == "mixmeta" || token == "sign-objects" ||
                               token == "verify-objects" || token == "gate-objects" ||
                               token == "sign-content" || token == "verify-content" ||
                               token == "check-content" || token == "unanchored-ok" ||
                               token == "verify" ||
                               token == "bed-only" ||
                               token == "keep-partial" || token == "fast-mdct" ||
                               token == "fast-imdct" || token == "mix-lfe" ||
                               token == "karaoke" || token == "headphones" ||
                               token == "fallback-51" || token == "insert" ||
                               token == "annexd" ||
                               token == "infomdat" || token == "encinfo" ||
                               token == "langcod" || token == "langcod2" ||
                               token == "copyright" || token == "sourcefscod" ||
                               token == "quiet" || token == "verbose" || token == "strict" ||
                               is_extra_programme_token(token);
        if (token == "couple") {
            couple_flag = true;
        }
        (is_option ? options : args).push_back(raw[i]);
    }
    if (help_flag) {
        const auto infos = command_infos();
        for (const auto& info : infos) {
            if (!args.empty() && info.name == std::string_view{args[0]}) {
                print_command_help(info);
                return kExitOk;
            }
        }
        print_usage(infos);
        return kExitOk;
    }
    Options meta;
    if (!parse_options(options, meta, args.empty() ? std::string_view{} : std::string_view{args[0]})) {
        return kExitUsage;
    }
    // Before the first handler runs, so every status printer downstream sees
    // the same answer - including the ones inside support.cpp that have no
    // Options in scope at all.
    set_verbosity(meta.quiet, meta.verbose);
    if (args.empty()) {
        print_usage(command_infos());
        return kExitOk;
    }

    const std::string_view command{args[0]};
    if (const auto* c = find_command(command)) {
        if (const int refused = load_decryption_key_options(decryption_keys); refused != kExitOk) {
            return refused;
        }
        if (args.size() < c->min_args) {
            // This command's own row and grammars, not the whole manual: the
            // one line the operator needs is the one they typed wrong, and
            // burying it under ~130 lines of prose about every other command
            // is what made the old behaviour worth replacing.
            fmt::println(stderr, "error: {} needs {}", c->name, c->spec);
            fmt::println(stderr, "  see 'forge help {}'", c->name);
            return kExitUsage;
        }
        // Refuse before the handler runs, so a command that cannot work here
        // says why once, in the platform's own words, instead of failing
        // partway through with whatever error code the no-backend stub
        // happened to return. Nothing silently does nothing.
        if (const auto* missing = unmet(c->needs)) {
            fmt::println(stderr, "error: '{}' is unavailable on this platform: {}", c->name,
                         missing->reason);
            if (c->needs == Needs::kPassthrough) {
                // The one live-audio capability with a portable substitute:
                // same bursts, written to a file instead of an endpoint.
                fmt::println(stderr,
                             "  'forge spdif <in.ac3> <out.wav>' wraps the same IEC 61937 "
                             "bursts into a WAV that any player will pass through untouched.");
            }
            return kExitUnavailable;
        }
        // lyrics=: a bad file is refused before the encode, and the words are written beside the
        // stream once it is written (the output is the second argument of the encoders that take
        // the key, which parse_options refuses it on otherwise).
        const std::string_view lyrics_out = args.size() > 2 ? std::string_view{args[2]} : std::string_view{};
        // lyrics-to-lrc takes lyrics-encoding= for its own input, and has no lyrics= to read it for.
        if (command != "lyrics-to-lrc") {
            if (const int refused = check_lyrics_option(meta, lyrics_out); refused != kExitOk) {
                return refused;
            }
        }
        const int code = c->run(Args{args, meta, couple_flag});
        if (code != kExitOk) {
            return code;
        }
        return place_lyrics_option(meta, lyrics_out);
    }
    fmt::println(stderr, "error: unknown command '{}'", command);
    print_command_index(command_infos());
    return kExitUsage;
}

// run_main is std::expected-clean throughout; the one realistic exception
// source left is fmt::format/fmt::println itself (fmt::format_error), which
// nothing here catches internally. Left uncaught, that unwinds out of main
// and terminates - a crash with no exit code a script could act on rather
// than the ordinary "error: ..." this CLI otherwise always prints on
// failure. This is the one place that catches it. clang-tidy still flags
// main() itself: it cannot see past this try/catch to know the escape is
// caught, and reports the one path it cannot fully close by construction -
// the catch block's own fmt::println, whose fixed one-argument format string
// has no realistic way to throw. NOLINTNEXTLINE(bugprone-exception-escape)
int main(int argc, char** argv) {
    // Before anything prints, and outside the try so it also covers what the
    // catch blocks print.
    const ConsoleEncoding console{};
    try {
        // It takes its own options out of argv, so run_main() does not see them.
        const iclforge::profiling::Session profiling{argc, argv};
        if (!profiling.ok()) {
            return kExitUsage;
        }
        return run_main(argc, argv);
    } catch (const std::exception& e) {
        fmt::println(stderr, "error: unhandled exception: {}", e.what());
        return kExitInternal;
    } catch (...) {
        fmt::println(stderr, "error: unhandled exception of unknown type");
        return kExitInternal;
    }
}
