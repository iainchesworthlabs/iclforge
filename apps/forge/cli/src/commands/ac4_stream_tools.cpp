#include "ac4_stream_tools.hpp"

#include <fmt/base.h>
#include <fmt/format.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../exit_codes.hpp"
#include "../support.hpp"
#include "ac4_stream_edit.hpp"
#include "analysis.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/io/carriage.hpp"

// The four commands that change a `.ac4` stream without a new encode. A cut is a run of whole
// frames that starts at an I-frame, where a decoder needs nothing from before; a join is two runs
// back to back, the second marked as a splice; metadata and normalize write over values that the
// stream already sends (apps/shared/media/src/ac4_stream_edit.hpp).
//
// None of them copies a content signature: it covers the bytes of the stream it was made for, and
// these write another stream. Each says so, and ac4-sign signs the result.

namespace forge_cli::commands {

namespace {

namespace ac4 = iclforge::ac4;
namespace edit = iclforge::apps::ac4_edit;

std::expected<edit::Stream, int> read_frames(std::span<const std::byte> stream,
                                             std::string_view path) {
    auto read = edit::read_stream(stream);
    if (!read) {
        fmt::println(stderr, "error: {}: {}", path, read.error());
        return std::unexpected(kExitInput);
    }
    return std::move(*read);
}

void say_signature_dropped(FILE* status, std::string_view path) {
    status_println(status,
                   "  the content signature of {} is not copied: it covers that stream alone "
                   "(ac4-sign signs the new one)",
                   path);
}

bool write_whole(std::string_view out_path, std::span<const std::byte> bytes) {
    EncodedStreamSink sink;
    if (!sink.open(out_path, false)) {
        return false;
    }
    if (!sink.push(bytes)) {
        sink.abort();
        return false;
    }
    return sink.close();
}

// What a field's code says, in the units its option takes.
// `sent` is unset where the stream sends no value.
std::string value_text(edit::Field field, std::optional<std::uint32_t> sent) {
    if (!sent) {
        return "not sent";
    }
    const std::uint32_t code = *sent;
    const auto gain = [code](std::uint32_t first) {
        return code == 7      ? std::string("off")
               : code < first ? std::string("reserved")
                              : fmt::format("{:+g} dB", 3.0 - 1.5 * code);
    };
    switch (field) {
        case edit::Field::kDialnorm:
            return fmt::format("{:g} dBFS", 0.0 - 0.25 * code);
        case edit::Field::kDrcProfile: {
            constexpr std::array<std::string_view, 6> kNames{
                "none", "film-standard", "film-light", "music-standard", "music-light", "speech"};
            return code < kNames.size() ? std::string(kNames[code]) : std::string("reserved");
        }
        case edit::Field::kLoroCentre:
        case edit::Field::kLtrtCentre:
            return gain(0);
        case edit::Field::kLoroSurround:
        case edit::Field::kLtrtSurround:
            return gain(2);
        case edit::Field::kLfe:
            return fmt::format("{:+g} dB", 5.5 - code);
        case edit::Field::kPreferredDownmix: {
            constexpr std::array<std::string_view, 4> kNames{"none", "loro", "ltrt", "pl2"};
            return code < kNames.size() ? std::string(kNames[code]) : std::string("reserved");
        }
        case edit::Field::kLoroCorrection:
        case edit::Field::kLtrtCorrection:
            return code == 31 ? std::string("reserved") : fmt::format("{:+g} dB", 7.5 - 0.5 * code);
    }
    return {};
}

// Each field with the option of `metadata` that sets it.
constexpr std::array<std::pair<edit::Field, std::string_view>, edit::kFieldCount> kOptions{{
    {edit::Field::kDialnorm, "dialnorm"},
    {edit::Field::kDrcProfile, "drc"},
    {edit::Field::kLoroCentre, "lorocmixlev"},
    {edit::Field::kLoroSurround, "lorosurmixlev"},
    {edit::Field::kLtrtCentre, "ltrtcmixlev"},
    {edit::Field::kLtrtSurround, "ltrtsurmixlev"},
    {edit::Field::kLfe, "lfemix"},
    {edit::Field::kPreferredDownmix, "dmixmod"},
    {edit::Field::kLoroCorrection, "loro-correction"},
    {edit::Field::kLtrtCorrection, "ltrt-correction"},
}};

// The edit the line asks for. Its values were checked as they were read (parse_ac4_encode_option),
// by the grids the codes are on.
edit::Edit requested_edit(const Options::Ac4Encode& opts) {
    edit::Edit out;
    if (opts.dialnorm_db) {
        out[edit::Field::kDialnorm] = edit::dialnorm_code(-*opts.dialnorm_db);
    }
    if (opts.drc) {
        out[edit::Field::kDrcProfile] = static_cast<std::uint32_t>(*opts.drc);
    }
    if (opts.loro_centre_db) {
        out[edit::Field::kLoroCentre] = edit::centre_code(*opts.loro_centre_db);
    }
    if (opts.loro_surround_db) {
        out[edit::Field::kLoroSurround] = edit::surround_code(*opts.loro_surround_db);
    }
    if (opts.ltrt_centre_db) {
        out[edit::Field::kLtrtCentre] = edit::centre_code(*opts.ltrt_centre_db);
    }
    if (opts.ltrt_surround_db) {
        out[edit::Field::kLtrtSurround] = edit::surround_code(*opts.ltrt_surround_db);
    }
    if (opts.lfe_db) {
        out[edit::Field::kLfe] = edit::lfe_code(*opts.lfe_db);
    }
    if (opts.preferred_downmix) {
        out[edit::Field::kPreferredDownmix] = static_cast<std::uint32_t>(*opts.preferred_downmix);
    }
    if (opts.loro_correction_db) {
        out[edit::Field::kLoroCorrection] = edit::correction_code(*opts.loro_correction_db);
    }
    if (opts.ltrt_correction_db) {
        out[edit::Field::kLtrtCorrection] = edit::correction_code(*opts.ltrt_correction_db);
    }
    return out;
}

std::string_view key_of(std::string_view token) {
    return token.substr(0, token.find('='));
}

// Refuses, by name, each option of the line that the command does not apply to AC-4, so that none
// is dropped from a run that exits 0. `applied` holds the keys it does.
int check_ac4_options(const Options& meta, std::span<const std::string_view> applied) {
    std::string refused;
    for (const std::string& token : meta.given) {
        const std::string_view key = key_of(token);
        if (key != "quiet" && key != "verbose" &&
            std::ranges::find(applied, key) == applied.end()) {
            refused += fmt::format("{}{}", refused.empty() ? "" : ", ", token);
        }
    }
    if (refused.empty()) {
        return kExitOk;
    }
    std::string takes;
    for (const std::string_view key : applied) {
        takes += fmt::format("{}=, ", key);
    }
    fmt::println(stderr,
                 "error: {} does not apply {} to AC-4, and an option that is not applied is "
                 "refused, not dropped. For AC-4 it takes {}quiet and verbose",
                 meta.command, refused, takes);
    return kExitUsage;
}

constexpr std::array<std::string_view, 12> kMetadataKeys{
    "dialnorm",    "drc",           "cmixlev", "lorocmixlev", "surmixlev",       "lorosurmixlev",
    "ltrtcmixlev", "ltrtsurmixlev", "lfemix",  "dmixmod",     "loro-correction", "ltrt-correction"};

}  // namespace

int run_cut_ac4(std::span<const std::byte> stream, std::string_view in_path,
                std::string_view out_path, std::string_view start_seconds,
                std::string_view duration_seconds, const Options& meta) {
    if (const int refused = check_ac4_options(meta, {}); refused != kExitOk) {
        return refused;
    }
    const auto read = read_frames(stream, in_path);
    if (!read) {
        return read.error();
    }
    const double start = start_seconds.empty() ? 0.0 : parse_seconds_or(start_seconds, 0.0);
    if (start < 0.0) {
        fmt::println(stderr, "error: start must not be negative");
        return kExitUsage;
    }
    const std::vector<edit::Frame>& frames = read->frames;
    const std::size_t total = frames.size();
    const auto at = [&](std::size_t frame) {
        return static_cast<double>(frame) / read->frames_per_second;
    };

    // The first frame at or after the requested time that a decoder can start at. The small
    // allowance keeps a time that is a whole number of frames from landing one frame late.
    const double position = std::ceil(start * read->frames_per_second - 1e-6);
    const std::size_t wanted =
        position < static_cast<double>(total) ? static_cast<std::size_t>(position) : total;
    std::size_t first = wanted;
    while (first < total && !frames[first].start) {
        ++first;
    }
    if (wanted >= total) {
        fmt::println(stderr, "error: start {:.3f} s is past the end of {} ({:.3f} s)", start,
                     in_path, at(total));
        return kExitUsage;
    }
    if (first >= total) {
        const auto last_start = std::ranges::find_last_if(frames, &edit::Frame::start);
        if (last_start.empty()) {
            fmt::println(stderr, "error: {} has no I-frame, and a cut can start only at one",
                         in_path);
            return kExitInput;
        }
        fmt::println(stderr,
                     "error: no I-frame at or after {:.3f} s in {}: a cut can start only at one "
                     "(the last is at {:.3f} s)",
                     start, in_path,
                     at(static_cast<std::size_t>(last_start.begin() - frames.begin())));
        return kExitUsage;
    }

    std::size_t last = total;  // exclusive
    if (!duration_seconds.empty()) {
        const double duration = parse_seconds_or(duration_seconds, 0.0);
        if (duration <= 0.0) {
            fmt::println(stderr, "error: duration must be positive");
            return kExitUsage;
        }
        // Whole units: a coded frame spread over several is no use without all of them.
        const double unit = static_cast<double>(read->unit_frames);
        const double count =
            std::max(unit, unit * std::ceil(duration * read->frames_per_second / unit - 1e-6));
        if (count < static_cast<double>(total - first)) {
            last = first + static_cast<std::size_t>(count);
        }
    }

    const std::size_t from = frames[first].offset;
    const std::size_t to = frames[last - 1].offset + frames[last - 1].length;
    if (!write_whole(out_path, stream.subspan(from, to - from))) {
        return kExitOutput;
    }

    FILE* status = status_stream(out_path);
    status_println(status, "cut {} frames of {} from {} -> {}", last - first, total, in_path,
                   out_path);
    status_println(status, "  AC-4, {:.3f} s from {:.3f} s", at(last - first), at(first));
    if (first != wanted) {
        status_println(status,
                       "  started at the first I-frame at or after {:.3f} s: frame {} at {:.3f} s",
                       start, first, at(first));
    } else {
        status_println(status, "  started at frame {}, which is an I-frame", first);
    }
    if (read->signature) {
        say_signature_dropped(status, in_path);
    }
    return kExitOk;
}

int run_cat_ac4(std::string_view out_path, std::span<const std::string_view> in_paths,
                const Options& meta) {
    if (const int refused = check_ac4_options(meta, {}); refused != kExitOk) {
        return refused;
    }
    // run_cat() has refused an input that is also the output, which the sink would truncate.
    EncodedStreamSink sink;
    if (!sink.open(out_path, false)) {
        return kExitOutput;
    }
    const auto stop = [&sink](int code) {
        sink.abort();
        return code;
    };
    std::optional<ac4::Toc> reference;
    std::size_t total = 0;
    double seconds = 0.0;
    std::vector<std::string_view> signed_inputs;
    for (const std::string_view path : in_paths) {
        const auto bytes = read_all(path);
        if (bytes.empty()) {
            fmt::println(stderr, "error: cannot read {}", path);
            return stop(kExitInput);
        }
        if (!is_ac4_stream(bytes)) {
            fmt::println(stderr,
                         "error: {} is not an AC-4 stream, and a join takes streams of one codec "
                         "({} is)",
                         path, in_paths.front());
            return stop(kExitUsage);
        }
        const auto read = read_frames(bytes, path);
        if (!read) {
            return stop(read.error());
        }
        if (!read->frames.front().start) {
            fmt::println(stderr,
                         "error: {} does not open with an I-frame: a join can be made only at one",
                         path);
            return stop(kExitUsage);
        }
        if (!reference) {
            reference = read->toc;
        } else {
            const std::string_view what =
                read->toc.bitstream_version != reference->bitstream_version
                    ? std::string_view("bitstream_version")
                    : ac4::configuration_difference(*reference, read->toc);
            if (!what.empty()) {
                fmt::println(stderr,
                             "error: {} differs from {} in {} - a decoder cannot follow that "
                             "across a join",
                             path, in_paths.front(), what);
                return stop(kExitUsage);
            }
        }
        std::size_t from = 0;
        if (total != 0) {
            // The mark that tells a decoder to forget the stream before it. Without it, a stream
            // whose counter happened to go on from the last one's would be decoded as its
            // continuation.
            if (!sink.push(edit::as_splice(bytes, read->frames.front()))) {
                return stop(kExitOutput);
            }
            from = read->frames.front().length;
        }
        const std::size_t end = read->frames.back().offset + read->frames.back().length;
        if (end > from && !sink.push(std::span(bytes).subspan(from, end - from))) {
            return stop(kExitOutput);
        }
        total += read->frames.size();
        seconds += static_cast<double>(read->frames.size()) / read->frames_per_second;
        if (read->signature) {
            signed_inputs.push_back(path);
        }
    }
    if (!sink.close()) {
        return kExitOutput;
    }
    FILE* status = status_stream(out_path);
    status_println(status, "joined {} files, {} AC-4 frames -> {}", in_paths.size(), total,
                   out_path);
    status_println(status, "  {:.3f} s; the first frame of each later input is marked as a splice",
                   seconds);
    for (const std::string_view path : signed_inputs) {
        say_signature_dropped(status, path);
    }
    return kExitOk;
}

int refuse_ac4_metadata(std::string_view in_path, const Options& meta) {
    for (const std::string& token : meta.given) {
        const std::string_view key = key_of(token);
        if (key != "dialnorm" && std::ranges::find(kMetadataKeys, key) != kMetadataKeys.end()) {
            fmt::println(stderr,
                         "error: {} is not AC-4, and metadata changes {}= in an AC-4 stream only",
                         in_path, key);
            return kExitUsage;
        }
    }
    if (const auto& db = meta.ac4enc.dialnorm_db;
        db && (*db < 1.0 || *db > 31.0 || *db != std::floor(*db))) {
        fmt::println(stderr,
                     "error: {} is not AC-4, and its dialnorm must be a whole number from 1 to 31 "
                     "(§5.4.2.8)",
                     in_path);
        return kExitUsage;
    }
    return kExitOk;
}

int run_metadata_ac4(std::vector<std::byte> stream, std::string_view in_path,
                     std::string_view out_path, const Options& meta) {
    if (const int refused = check_ac4_options(meta, kMetadataKeys); refused != kExitOk) {
        return refused;
    }
    if (meta.p.measure_dialnorm) {
        fmt::println(stderr,
                     "error: dialnorm=auto needs a measurement - use 'forge normalize', which "
                     "decodes the stream to measure it");
        return kExitUsage;
    }
    const edit::Edit wanted = requested_edit(meta.ac4enc);
    if (wanted.empty()) {
        fmt::println(stderr,
                     "error: nothing to change - for AC-4, give at least one of dialnorm=, drc=, "
                     "lorocmixlev=, lorosurmixlev=, ltrtcmixlev=, ltrtsurmixlev=, lfemix=, "
                     "dmixmod=, loro-correction=, ltrt-correction=");
        return kExitUsage;
    }
    const auto read = read_frames(stream, in_path);
    if (!read) {
        return read.error();
    }
    const bool signature = read->signature;
    const std::size_t end = read->frames.back().offset + read->frames.back().length;
    stream.resize(end);
    const auto summary = edit::edit_metadata(stream, [&wanted](std::size_t) { return wanted; });
    if (!summary) {
        fmt::println(stderr, "error: {}: {}", in_path, summary.error());
        return kExitUsage;
    }
    if (!write_whole(out_path, stream)) {
        return kExitOutput;
    }
    FILE* status = status_stream(out_path);
    status_println(status, "rewrote {} of {} AC-4 frames -> {} (audio untouched)", summary->changed,
                   summary->frames, out_path);
    for (const auto& [presentation, before] : summary->before) {
        if (summary->before.size() > 1) {
            status_println(status, "  presentation {}", presentation);
        }
        for (const auto& [field, option] : kOptions) {
            if (const auto& code = wanted[field]) {
                status_println(status, "  {}  {} -> {}", option,
                               value_text(field, before[static_cast<std::size_t>(field)]),
                               value_text(field, code));
            }
        }
    }
    if (signature) {
        say_signature_dropped(status, in_path);
    }
    return kExitOk;
}

int run_normalize_ac4(std::vector<std::byte> stream, std::string_view in_path,
                      std::string_view out_path, const Options& meta) {
    if (const int refused = check_ac4_options(meta, {}); refused != kExitOk) {
        return refused;
    }
    const auto read = read_frames(stream, in_path);
    if (!read) {
        return read.error();
    }
    const bool signature = read->signature;
    const ac4::Toc toc = read->toc;
    stream.resize(read->frames.back().offset + read->frames.back().length);

    // Each presentation is a mix of its own with a dialnorm of its own, so each is decoded and
    // measured. Below bitstream_version 2 the presentations share the substreams that carry it, and
    // the one the decoder selects by itself stands for all.
    struct Measured {
        double lkfs = 0.0;
        std::optional<std::uint32_t> code;
    };
    std::map<std::size_t, Measured> measured;
    const bool own_values = toc.bitstream_version >= 2;
    const std::size_t count = own_values ? toc.presentations_v1.size() : 1;
    for (std::size_t p = 0; p < count; ++p) {
        if (own_values && !toc.presentations_v1[p].presentation_substream_index) {
            continue;  // EMDF payloads alone
        }
        Options choice = meta;
        if (own_values && count > 1) {
            choice.ac4_presentation = p;
        }
        const auto loudness = measure_ac4_loudness(stream, in_path, choice);
        if (!loudness) {
            return kExitInput;
        }
        if (!loudness->integrated_lkfs) {
            fmt::println(stderr,
                         "error: {}no audio above the -70 LKFS absolute gate; nothing to "
                         "normalise against",
                         count > 1 ? fmt::format("presentation {}: ", p) : std::string());
            return kExitRuntime;
        }
        const double lkfs = *loudness->integrated_lkfs;
        // AC-4's dialnorm is in steps of 0.25 dB, from 0 to -31.75 dBFS.
        const double dialnorm = 0.0 - std::clamp(std::round(-lkfs * 4.0) / 4.0, 0.0, 31.75);
        measured.emplace(p, Measured{.lkfs = lkfs, .code = edit::dialnorm_code(dialnorm)});
    }
    if (measured.empty()) {
        fmt::println(stderr, "error: {} has no presentation with audio", in_path);
        return kExitInput;
    }

    const auto summary = edit::edit_metadata(stream, [&](std::size_t p) {
        edit::Edit out;
        if (const auto found = measured.find(own_values ? p : 0); found != measured.end()) {
            out[edit::Field::kDialnorm] = found->second.code;
        }
        return out;
    });
    if (!summary) {
        fmt::println(stderr, "error: {}: {}", in_path, summary.error());
        return kExitUsage;
    }
    if (!write_whole(out_path, stream)) {
        return kExitOutput;
    }
    FILE* status = status_stream(out_path);
    status_println(status, "normalised {} ({} AC-4 frames, audio untouched) -> {}", in_path,
                   summary->frames, out_path);
    for (const auto& [p, m] : measured) {
        const std::string label =
            measured.size() > 1 ? fmt::format("presentation {}: ", p) : std::string();
        status_println(
            status, "  {}measured {:+.2f} LKFS (BS.1770-4 gated), dialnorm {} -> {}", label, m.lkfs,
            value_text(edit::Field::kDialnorm,
                       summary->before.at(p)[static_cast<std::size_t>(edit::Field::kDialnorm)]),
            value_text(edit::Field::kDialnorm, m.code));
    }
    if (signature) {
        say_signature_dropped(status, in_path);
    }
    return kExitOk;
}

}  // namespace forge_cli::commands
