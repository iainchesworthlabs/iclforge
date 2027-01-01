#include <fmt/base.h>
#include <fmt/format.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>  // IWYU pragma: keep (stderr: libc++/MSVC want it, libstdc++ finds it elsewhere)
#include <filesystem>
#include <fstream>
#include <ios>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>

#include "../exit_codes.hpp"
#include "../support.hpp"
#include "encode.hpp"
#include "iclforge/ac3/encoder/plan.hpp"
#include "iclforge/base/wav.hpp"
#include "iclforge/dsp/resampler.hpp"
#include "iclforge/truehd/core/format.hpp"
#include "iclforge/truehd/io/elementary.hpp"
#include "iclforge/truehd/io/major_sync.hpp"
#include "truehd.hpp"

// `transcode` of a TrueHD or MLP stream to AC-3, E-AC-3 or AC-4: the decode of the presentation
// truehd-presentation= names (the best by default, as `decode` chooses it) re-encoded by the
// command that encodes a WAV for the target codec, so that the layout, the bitrate and the metadata
// options mean what they mean there. There is no E-AC-3 to TrueHD (a lossless copy of a lossy
// decode).
//
// AC-3 and AC-4 here stop at 5.1, and a 7.1 stream carries the producer's own 5.1 downmix in its
// 6 channel presentation: that is what they take, unless an option says otherwise. A stereo AC-4
// takes the 2 channel presentation in the same way.
//
// The stream's own dialogue norm is carried (stored_dialnorm): the 6 and 8 channel fields as the
// dialnorm, the 2 channel field less 6, as two DEE encodes of one programme settle them
// (libs/truehd/ERRATA.md, questions 51 to 55); dialnorm= overrides it and dialnorm=auto measures.

namespace forge_cli::commands {

namespace {

namespace fs = std::filesystem;

// The WAV of a decode at twice or four times the family's rate, brought down to it in place.
bool resample_wav(const fs::path& wav, std::uint32_t rate) {
    const auto decoded = iclforge::base::read_wav(wav.string());
    if (!decoded) {
        fmt::println(stderr, "error: {}: {}", wav.string(),
                     iclforge::base::describe(decoded.error()));
        return false;
    }
    const auto channels =
        iclforge::dsp::resample_planar(decoded->channels, decoded->sample_rate, rate);
    const auto written =
        iclforge::base::write_wav_f32(wav.string(), channels, rate, {}, decoded->channel_mask);
    if (!written) {
        fmt::println(stderr, "error: {}: {}", wav.string(),
                     iclforge::base::describe(written.error()));
        return false;
    }
    return true;
}

// The dialogue norm a TrueHD stream stores for the presentation a decode delivers, as an AC-3 or
// E-AC-3 dialnorm (1 to 31). The 6 and 8 channel fields (5 bits) hold the programme's dialogue norm
// n for -n dBFS, the same value as AC-3's; the 2 channel field (6 bits) holds it plus 6. Read from
// two DEE encodes of one programme at two settings, whose fields followed the dialnorm in both
// (libs/truehd/ERRATA.md, questions 51 to 55; one programme, not yet a second title). Nothing for a
// stream that stores none (a field of 0, as FFmpeg's streams have) or for MLP.
}  // namespace

std::optional<fs::path> claim_scratch_file(std::string_view extension) {
    static std::atomic<unsigned> counter{0};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path path = fs::temp_directory_path() /
                    fmt::format("forge-transcode-{}-{}{}", stamp, counter.fetch_add(1), extension);
    std::ofstream claim(path, std::ios::binary | std::ios::noreplace);
    if (!claim) {
        fmt::println(stderr, "error: could not claim the scratch file {}", path.string());
        return std::nullopt;
    }
    return path;
}

std::optional<int> stored_dialnorm(std::span<const std::byte> stream, std::string_view presentation) {
    namespace th = iclforge::truehd;
    const auto info = th::probe_stream(stream);
    if (!info || info->major_sync.kind != th::StreamKind::kTrueHd) {
        return std::nullopt;
    }
    const th::ChannelMeaning& meaning = info->major_sync.channel_meaning;
    const int available = std::min(info->num_substreams, 3);
    int which = available;  // 1: the 2 channel, 2: the 6 channel, 3: the 8 channel
    if (presentation == "2ch") {
        which = 1;
    } else if (presentation == "6ch") {
        which = 2;
    } else if (presentation == "8ch") {
        which = 3;
    }
    which = std::min(which, available);
    const int value = which == 1 ? static_cast<int>(meaning.twoch_dialogue_norm) - 6
                      : which == 2 ? static_cast<int>(meaning.sixch_dialogue_norm)
                                   : static_cast<int>(meaning.eightch_dialogue_norm);
    if (value < 1 || value > 31) {
        return std::nullopt;
    }
    return value;
}

int run_transcode_truehd(std::span<const std::byte> stream, std::string_view in_path,
                         std::string_view out_path, std::uint32_t bitrate,
                         std::string_view layout, const Options& meta,
                         iclforge::ac3::plan::Codec target) {
    namespace plan = iclforge::ac3::plan;
    const bool to_ac4 = target == plan::Codec::kAc4;
    if (const int refused = check_options_applied(
            meta, {"truehd-presentation=", "truehd-check=", "dialnorm=", "codec=", "drc="});
        refused != kExitOk) {
        return refused;
    }
    const auto info = iclforge::truehd::probe_stream(stream);
    if (to_ac4 && info && info->sample_rate != 48000 && info->sample_rate != 44100) {
        fmt::println(stderr,
                     "error: {} is at {} Hz, and AC-4 encoding takes 48 or 44.1 kHz; decode it and "
                     "resample the WAV first",
                     in_path, info->sample_rate);
        return kExitUsage;
    }
    // On the heap (PREfast's C6262, alert 10063): Options is 7.7 KB, and encode_meta is a second copy.
    const auto decode_options = std::make_unique<Options>(meta);
    Options& decode_meta = *decode_options;
    if (to_ac4 && !layout.empty()) {
        // The AC-4 encoder codes the channels it is given, so the layout is the presentation that
        // has it.
        const bool stereo = layout == "stereo" || layout == "20" || layout == "2.0";
        const bool surround = layout == "51" || layout == "5.1";
        if (!stereo && !surround) {
            fmt::println(stderr,
                         "error: a transcode of TrueHD or MLP to AC-4 takes the layout stereo or "
                         "51, the stream's own presentations (got '{}')",
                         layout);
            return kExitUsage;
        }
        const std::string_view named = stereo ? "2ch" : "6ch";
        if (!meta.truehd_presentation.empty() && meta.truehd_presentation != named) {
            fmt::println(stderr,
                         "error: layout {} is the {} presentation, and truehd-presentation={} "
                         "names another: give one of the two",
                         layout, named, meta.truehd_presentation);
            return kExitUsage;
        }
        decode_meta.truehd_presentation = named;
    } else if (meta.truehd_presentation.empty() && layout.empty() && target != plan::Codec::kEac3) {
        if (info && info->channels[2] > 6 && info->channels[1] != 0) {
            decode_meta.truehd_presentation = "6ch";
            if (!quiet_mode()) {
                fmt::println(stderr,
                             "note: {} channels have no {} coding here; taking the stream's own "
                             "6ch presentation (truehd-presentation= names another)",
                             info->channels[2], to_ac4 ? "AC-4" : "AC-3");
            }
        }
    }

    // The decode goes to a WAV that the encode command reads back; nothing of it is printed, since
    // the output may be stdout.
    const auto claimed = claim_scratch_file(".wav");
    if (!claimed) {
        return kExitRuntime;
    }
    const fs::path& wav = *claimed;
    const bool was_quiet = quiet_mode();
    const bool was_verbose = verbose_mode();
    set_verbosity(true, false);
    DecodeLoss loss;
    const int decoded = run_decode_truehd(stream, in_path, wav.string(), decode_meta, loss);
    set_verbosity(was_quiet, was_verbose);
    const auto remove_wav = [&wav] {
        std::error_code ec;
        fs::remove(wav, ec);
    };
    if (decoded != kExitOk) {
        remove_wav();
        return decoded;
    }
    // AC-3 and E-AC-3 stop at 48 kHz (A/52 Table 5.6), so 96 and 192 kHz become 48, and 88.2 and
    // 176.4 kHz 44.1. AC-4's rates were seen to above.
    if (!to_ac4 && info && info->sample_rate > 48000) {
        const std::uint32_t rate = info->sample_rate % 44100 == 0 ? 44100 : 48000;
        if (!quiet_mode()) {
            fmt::println(stderr, "note: {} is at {} Hz; resampled to {} Hz for {}", in_path,
                         info->sample_rate, rate, target == plan::Codec::kAc3 ? "AC-3" : "E-AC-3");
        }
        if (!resample_wav(wav, rate)) {
            remove_wav();
            return kExitRuntime;
        }
    }
    // The dialogue norm the stream stores for the presentation decoded is carried across, as the
    // DD+ path carries its source's, unless dialnorm= says otherwise (dialnorm=auto measures).
    Options encode_meta = meta;
    if (!meta.dialnorm_given) {
        if (const auto stored = stored_dialnorm(stream, decode_meta.truehd_presentation)) {
            encode_meta.p.dialnorm = static_cast<decltype(encode_meta.p.dialnorm)>(*stored);
            if (!quiet_mode()) {
                fmt::println(stderr,
                             "note: dialnorm {} carried from the dialogue norm {} stores for the "
                             "presentation decoded (one programme's encodes confirm the field; "
                             "libs/truehd/ERRATA.md, questions 51 to 55)",
                             *stored, in_path);
            }
        } else if (!quiet_mode()) {
            fmt::println(stderr,
                         "note: {} stores no dialogue norm (its field is 0, as FFmpeg's streams "
                         "have), so the encoder's default stands. Pass dialnorm=<1..31> or "
                         "dialnorm=auto",
                         in_path);
        }
    }
    if (to_ac4) {
        // ac4-encode reads its own spelling of the two values. A dialnorm this command read is a
        // whole number of dB; AC-4 sends 0.25 dB steps, which dialnorm=auto keeps.
        if (!encode_meta.p.measure_dialnorm) {
            encode_meta.ac4enc.dialnorm_db = static_cast<double>(encode_meta.p.dialnorm);
        }
        if (meta.p.drc.has_value()) {
            if (const auto id = profile_id_of(*meta.p.drc)) {
                encode_meta.ac4enc.drc = ac4_profile_of(*id);
            }
        }
        const int coded = run_ac4_encode(wav.string(), out_path, bitrate, encode_meta);
        remove_wav();
        return coded;
    }
    const int encoded = target == plan::Codec::kAc3
                            ? run_encode(wav.string(), out_path, bitrate, false, layout, encode_meta)
                            : run_eac3_encode(wav.string(), out_path, bitrate, "none", layout, "off",
                                              encode_meta);
    remove_wav();
    return encoded;
}

}  // namespace forge_cli::commands
