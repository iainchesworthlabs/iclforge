#include "containers.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fmt/base.h>
#include <fmt/format.h>
#include <fstream>
#include <ios>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "iclforge/ac3/analysis/levels.hpp"
#include "iclforge/ac3/core/types.hpp"
#include "iclforge/ac3/io/dec3.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac3/io/object_strip.hpp"
#include "iclforge/ac3/meta/bsi.hpp"
#include "iclforge/ac4/decoder/presentation.hpp"
#include "iclforge/ac4/io/carriage.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "ac4_key_check.hpp"
#include "container_input.hpp"
#include "operator_keys.hpp"
#include "iclforge/containers/matroska/matroska.hpp"
#include "iclforge/containers/matroska/reader.hpp"
#include "iclforge/containers/mp4/dash.hpp"
#include "iclforge/containers/mp4/hls.hpp"
#include "iclforge/containers/mp4/mp4.hpp"
#include "iclforge/containers/mp4/reader.hpp"
#include "iclforge/containers/mpegts/mpegts.hpp"
#include "iclforge/containers/mpegts/reader.hpp"
#include "../exit_codes.hpp"
#include "../platform/stdio_binary.hpp"
#include "../support.hpp"
#include "truehd.hpp"
#include "truehd_wrap.hpp"

namespace forge_cli::commands {

namespace {

// A Matroska track carries one programme, and this muxer writes one track, so
// a stream with several independent substreams (§E2.3.1.2) keeps its first
// here. Said out loud rather than left for someone to notice a missing
// commentary later. MP4, fragmented MP4 and MPEG-TS carry every programme
// instead (carried_units below): ETSI TS 102 366 F.2 and A/52 Annex G §3.3 both
// define a sample or PES payload as the syncframes of every substream present.
void warn_if_programmes_dropped(const iclforge::ac3::io::ScannedStream& scanned) {
    if (scanned.programmes.size() <= 1) {
        return;
    }
    fmt::println(stderr,
                 "warning: this stream carries {} programmes (§E2.3.1.2 independent "
                 "substreams); only programme {} is muxed - this Matroska track carries one "
                 "(programme=N picks another; mp4, fmp4 and ts keep them all)",
                 scanned.programmes.size(), scanned.programmes.front().substreamid);
}

// The units a MP4 / fMP4 / MPEG-TS writer is handed: every programme's, one
// frame period at a time and in wire order, which is what the sample entry's
// num_ind_sub declares (iclforge::ac3::io::build_codec_config_box). A stream
// whose programmes do not run in step has no such frame periods, and is
// refused with that reason rather than muxed into samples that are not one.
std::optional<std::vector<std::span<const std::byte>>> carried_units(
    const iclforge::ac3::io::ScannedStream& scanned, std::string_view in_path) {
    auto units = iclforge::ac3::io::all_programme_access_units(scanned);
    if (!units.has_value()) {
        fmt::println(stderr,
                     "error: {}: this stream's programmes do not run in step (a different number "
                     "of frame periods each, or substreams that are not adjacent), so no sample "
                     "can hold one frame period of all of them",
                     in_path);
    }
    return units;
}

// What the stream's shape reads as in a report: the programme count when
// there is more than one, otherwise the lead programme's substreams or layout.
std::string stream_shape(const iclforge::ac3::io::ScannedStream& scanned) {
    if (scanned.programmes.size() > 1) {
        return fmt::format("{} programmes", scanned.programmes.size());
    }
    return scanned.substreams_per_unit > 1
               ? fmt::format("{} substreams", scanned.substreams_per_unit)
               : std::string{iclforge::ac3::analysis::layout_name(scanned.acmod, scanned.lfe)};
}

// Every container writer here holds ONE samples_per_frame for the whole
// track (iclforge::containers::mp4::AudioTrack, iclforge::containers::mpegts::AudioTrack,
// iclforge::containers::matroska::AudioTrack), so a stream whose access units differ in length
// cannot be described to any of them. That was invisible while this passed
// iclforge::ac3::kSamplesPerFrame outright: an E-AC-3 stream coding fewer than six blocks per
// syncframe (numblkscod 0/1/2, §E2.3.1.4 - legal, and nothing this project's own encoders emit) got
// a track claiming 1536 samples a frame when its units really carry 256, 512 or 768, and every
// timestamp downstream was wrong by the ratio.
//
// iclforge::ac3::io::uniform_access_unit_samples answers the question these writers
// can actually act on. Nothing means the units genuinely differ from each
// other, which no fixed-duration track models at all - refused with a real
// reason rather than muxed to a silently wrong timeline.
std::optional<std::uint32_t> track_samples_per_frame(
    const iclforge::ac3::io::ScannedStream& scanned) {
    const auto uniform = iclforge::ac3::io::uniform_access_unit_samples(scanned);
    if (!uniform.has_value()) {
        fmt::println(stderr,
                     "error: this stream's access units are not all the same length, which no "
                     "fixed-duration container track can express");
    }
    return uniform;
}

bool write_bytes_to_path(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    std::ofstream out{path, std::ios::binary};
    if (!out) {
        fmt::println(stderr, "error: cannot open {} for writing", path.string());
        return false;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        fmt::println(stderr, "error: write failed for {}", path.string());
        return false;
    }
    return true;
}

bool write_text_to_path(const std::filesystem::path& path, std::string_view text) {
    return write_bytes_to_path(
        path, std::as_bytes(std::span{reinterpret_cast<const char*>(text.data()), text.size()}));
}

// §E2.3.1.2's legacy-core delivery - an AC-3 bed with Annex E dependent
// substreams extending it - is an E-AC-3 stream whose independent substream 0
// is an AC-3 frame, which an ISOBMFF 'ec-3' entry and a transport stream's
// E-AC-3 descriptor both describe (the core's bsid goes in the bsid field). A
// Matroska track cannot: the codec registry defines A_AC3 for bsid 10 and below
// and A_EAC3 for bsid 11 to 16, and names no ID for a stream that is both.
// Refused here, where the message can name the file and point somewhere useful,
// rather than written under an ID that contradicts the stream.
[[nodiscard]] bool reject_legacy_core(const iclforge::ac3::io::ScannedStream& scanned,
                                      std::string_view in_path, std::string_view container) {
    if (scanned.kind != iclforge::ac3::io::StreamKind::kAc3CoreEac3Extension) {
        return false;
    }
    fmt::println(stderr,
                "error: {} is an AC-3 core with E-AC-3 extension substreams (A/52 §E2.3.1.2); "
                "{}'s codec IDs cover bsid 10 and below (A_AC3) or 11 to 16 (A_EAC3) and none "
                "names that arrangement. `forge mp4`, `fmp4` and `ts` carry it; "
                "`forge decode` reads the stream itself.",
                in_path, container);
    return true;
}
}  // namespace

// AC-4 input for the mp4/ts commands (AC-4 bitstream inspector's carriage slice). The
// iclforge::ac3::io::scan above rejects a TS 103 190 stream outright (different sync
// word), so the commands that can carry AC-4 retry with iclforge::ac4::scan and take
// this path instead. Two framings come out of one scan because the two
// containers disagree about what a "sample" is: an ISOBMFF 'ac-4' sample is
// the raw_ac4_frame ALONE (Annex E.4 - no sync word, no frame_size, no
// CRC), while a PES payload carries whole ac4_syncframe()s exactly as an
// elementary stream does.
struct Ac4Input {
    iclforge::ac4::Toc toc;                                        // the first frame's
    std::vector<std::span<const std::byte>> mp4_samples; // raw_ac4_frame each
    std::vector<std::span<const std::byte>> ts_units;    // whole syncframes
    // Each frame's b_iframe_global: an MP4 track's sync samples (TS 103
    // 190-2 E.2), a frame whose table of contents does not read not one.
    std::vector<bool> iframes;
};

std::optional<Ac4Input> try_ac4_input(std::span<const std::byte> raw) {
    const auto scanned = iclforge::ac4::scan(raw);
    if (scanned.frames.empty()) {
        return std::nullopt;
    }
    if (scanned.stopped_at.has_value()) {
        fmt::println(stderr, "error: AC-4 stream stops parsing at byte {}: {}",
                     scanned.stopped_at_offset, iclforge::ac4::describe(*scanned.stopped_at));
        return std::nullopt;
    }
    auto first = iclforge::ac4::parse_raw_frame(scanned.frames.front().raw_ac4_frame);
    if (!first.has_value()) {
        fmt::println(stderr, "error: AC-4 TOC: {}", iclforge::ac4::describe(first.error()));
        return std::nullopt;
    }
    Ac4Input out;
    out.toc = std::move(first->toc);
    out.mp4_samples.reserve(scanned.frames.size());
    out.ts_units.reserve(scanned.frames.size());
    // Sized, not reserved: GCC 16's -Wnull-dereference flags vector<bool>::reserve on an
    // empty vector.
    out.iframes = std::vector<bool>(scanned.frames.size());
    for (std::size_t i = 0; i < scanned.frames.size(); ++i) {
        const auto& frame = scanned.frames[i];
        out.mp4_samples.push_back(frame.raw_ac4_frame);
        const auto parsed = iclforge::ac4::parse_raw_frame(frame.raw_ac4_frame);
        out.iframes[i] = parsed.has_value() && parsed->toc.b_iframe_global;
        const std::size_t end =
            i + 1 < scanned.frames.size() ? scanned.frames[i + 1].offset : raw.size();
        out.ts_units.push_back(raw.subspan(frame.offset, end - frame.offset));
    }
    return out;
}

namespace {

// What an alternative presentation's dac4 needs and the table of contents does
// not carry: its name and targets (TS 103 190-2 Annex E.12), which its
// presentation substream sends and iclforge::ac4::Decoder reads, from the frames up to
// the first that has given every alternative presentation both.
void describe_alternatives(iclforge::ac4::Toc& toc,
                           std::span<const std::span<const std::byte>> frames) {
    const auto alternative = [](const iclforge::ac4::PresentationInfoV1& p) {
        return p.b_alternative;
    };
    if (std::ranges::none_of(toc.presentations_v1, alternative)) {
        return;
    }
    iclforge::ac4::Decoder decoder;
    for (const std::span<const std::byte> frame : frames) {
        if (!decoder.parse(frame).has_value()) {
            continue;
        }
        const std::span<const iclforge::ac4::PresentationInfo> infos = decoder.presentations();
        bool all = true;
        for (std::size_t i = 0; i < toc.presentations_v1.size(); ++i) {
            iclforge::ac4::PresentationInfoV1& p = toc.presentations_v1[i];
            if (!p.b_alternative) {
                continue;
            }
            if (i < infos.size() && !infos[i].name.empty() && !infos[i].targets.empty()) {
                p.alternative_info = iclforge::ac4::AlternativeInfo{.name = infos[i].name,
                                                                    .targets = infos[i].targets};
            } else {
                all = false;
            }
        }
        if (all) {
            return;
        }
    }
}

}  // namespace

int run_mkv(std::string_view in_path, std::string_view out_path, const Options& meta) {
    // read_elementary_stream (container readers (mkv/mp4/ts)) also accepts an MP4 or MPEG-TS
    // input here, not just a raw .ac3/.ec3 - which is what makes this
    // container-to-container remux (`forge mkv broken.mp4 fixed.mkv`) rather
    // than only ever an encode target. Nothing below has to know the
    // difference: everything this container declares comes from iclforge::ac3::io::
    // scan(raw) a few lines down, never from whatever the SOURCE container
    // declared - see run_mp4's own comment for the sharpest case of that,
    // the dec3 box.
    auto raw = read_elementary_stream(in_path);
    if (raw.empty()) {
        return kExitInput;
    }
    // TrueHD and MLP: A_TRUEHD, one access unit a block (truehd_containers.cpp).
    if (is_truehd_stream(raw)) {
        if (const int refused = check_options_applied(meta, {}); refused != kExitOk) {
            return refused;
        }
        return run_mkv_truehd(raw, in_path, out_path);
    }
    if (!apply_programme_option(raw, meta, in_path)) {
        return kExitInput;
    }
    // Everything the container needs to declare comes out of the bitstream:
    // the format, the access-unit boundaries, the sample rate and the channel
    // count. This used to take a layout argument to learn the channel count,
    // which meant a wrong one silently produced a file that misdescribed
    // itself - and nothing could catch it.
    // AC-4 has no Matroska CodecID: the IETF cellar working group's codec
    // specification registers A_AC3 and A_EAC3 and none for TS 103 190, and
    // its request for one (matroska-specification issue 176) has no mapping
    // yet. A file under a CodecID of this project's own invention would be one
    // no other reader could name, so this refuses rather than invent one.
    if (is_ac4_stream(raw)) {
        fmt::println(stderr,
                     "error: {} is AC-4, for which Matroska registers no CodecID (its codec "
                     "specification has A_AC3 and A_EAC3); 'forge mp4', 'fmp4' and 'ts' carry "
                     "AC-4",
                     in_path);
        return kExitUsage;
    }
    const auto scanned = iclforge::ac3::io::scan(raw);
    if (!scanned.has_value()) {
        fmt::println(stderr, "error: {}", iclforge::ac3::io::describe(scanned.error()));
        return kExitInput;
    }
    warn_if_programmes_dropped(*scanned);
    if (reject_legacy_core(*scanned, in_path, "Matroska")) {
        return kExitInput;
    }
    const bool eac3 = scanned->kind == iclforge::ac3::io::StreamKind::kEac3;

    // scan()'s access units pass to the muxer as the views they already are
    // - the whole-stream copy that satisfied the old parameter type is gone.
    const auto& units = scanned->access_units;

    const auto samples_per_frame = track_samples_per_frame(*scanned);
    if (!samples_per_frame.has_value()) {
        return 1;
    }

    const iclforge::containers::matroska::AudioTrack track{
        .codec_id = std::string{eac3 ? iclforge::containers::matroska::kCodecEac3
                                     : iclforge::containers::matroska::kCodecAc3},
        .sample_rate = iclforge::ac3::sample_rate_hz(scanned->sample_rate),
        .channels = scanned->channels,
        .samples_per_frame = *samples_per_frame};
    const auto file = iclforge::containers::matroska::mux(track, units);
    if (!file.has_value()) {
        fmt::println(stderr, "error: {}", iclforge::containers::matroska::describe(file.error()));
        return kExitInput;
    }
    std::ofstream out{std::string{out_path}, std::ios::binary};
    if (!out) {
        fmt::println(stderr, "error: cannot write {}", out_path);
        return kExitOutput;
    }
    out.write(reinterpret_cast<const char*>(file->data()),
              static_cast<std::streamsize>(file->size()));
    if (!out) {
        fmt::println(stderr, "error: write failed");
        return kExitOutput;
    }
    // Name the layout only when one substream carries the whole thing. With
    // dependents the acmod describes the BED, so printing it beside a wider
    // rendered channel count would just contradict itself.
    const std::string shape =
        scanned->substreams_per_unit > 1
            ? fmt::format("{} substreams", scanned->substreams_per_unit)
            : std::string{iclforge::ac3::analysis::layout_name(scanned->acmod, scanned->lfe)};
    status_println(status_stream(), "wrote {} {} access units ({}, {} channels, {} bytes) to {}",
                   units.size(), eac3 ? "E-AC-3" : "AC-3", shape, track.channels,
                   file->size(), out_path);
    return kExitOk;
}

int run_mp4(std::string_view in_path, std::string_view out_path, const Options& meta) {
    // read_elementary_stream (container readers (mkv/mp4/ts)) also accepts a Matroska or
    // MPEG-TS input here, so this doubles as container-to-container remux
    // (`forge mp4 broken.mkv fixed.mp4`). That is what makes it the
    // dec3-repair case the Atmos dec3-repair remux case: codec_config below is
    // built by iclforge::ac3::io::build_codec_config_box(*scanned), which reads the
    // real bitstream iclforge::ac3::io::scan just walked - never whatever dec3 (or
    // its absence) the SOURCE container declared - so a source whose Atmos
    // dec3 flag is wrong or missing comes out correct on the far side.
    auto raw = read_elementary_stream(in_path);
    if (raw.empty()) {
        return kExitInput;
    }
    // TrueHD and MLP: the 'mlpa' sample entry and its 'dmlp' box (truehd_containers.cpp).
    if (is_truehd_stream(raw)) {
        if (const int refused = check_options_applied(meta, {}); refused != kExitOk) {
            return refused;
        }
        return run_mp4_truehd(raw, in_path, out_path);
    }
    if (!apply_programme_option(raw, meta, in_path)) {
        return kExitInput;
    }
    const auto scanned = iclforge::ac3::io::scan(raw);
    if (!scanned.has_value()) {
        // Not A/52? It may be AC-4, which this command can also carry
        // (AC-4 bitstream inspector): TS 103 190-2 Annex E's 'ac-4' sample entry and
        // 'dac4' box, timing from Table 84, RFC 6381 string for a
        // downstream HLS/DASH packager.
        if (auto ac4_in = try_ac4_input(raw)) {
            // TS 103 190-2 Table E.1's time scale: the sample rate, or
            // 240 000 at the rates whose frames alternate in length.
            const auto timing = iclforge::ac4::media_timing(ac4_in->toc);
            if (!timing.has_value()) {
                fmt::println(stderr,
                             "error: AC-4 frame_rate_index {} has no time scale in TS 103 190-2 "
                             "Table E.1",
                             ac4_in->toc.frame_rate_index);
                return kExitInput;
            }
            // The sample entry's dac4 (Annex E.6), each presentation whole,
            // or nothing: a box that leaves one out misdescribes the track.
            describe_alternatives(ac4_in->toc, ac4_in->mp4_samples);
            std::vector<std::byte> dac4 = iclforge::ac4::build_dac4(ac4_in->toc);
            if (dac4.empty()) {
                fmt::println(stderr, "error: {}: the MP4 sample entry's dac4 cannot describe {}",
                             in_path, iclforge::ac4::dac4_refusal(ac4_in->toc));
                return kExitInput;
            }
            const iclforge::containers::mp4::AudioTrack track{
                .codec_id = std::string{iclforge::containers::mp4::kCodecAc4},
                .sample_rate = static_cast<std::uint32_t>(ac4_in->toc.sample_rate_hz),
                // The TOC does not carry a channel count (presentations do,
                // per experience; Annex E's sample entry says set 2) - see
                // TS 103 190-2 E.4.5: channelcount "should be set to 2".
                .channels = 2,
                .samples_per_frame = timing->sample_delta,
                .codec_config = std::move(dac4),
                .rfc6381 = iclforge::ac4::rfc6381_codec_string(ac4_in->toc),
                .timescale = timing->timescale};
            iclforge::containers::mp4::MuxOptions options;
            options.sync_samples = ac4_in->iframes;
            const auto ac4_file =
                iclforge::containers::mp4::mux(track, ac4_in->mp4_samples, options);
            if (!ac4_file.has_value()) {
                fmt::println(stderr, "error: {}",
                             iclforge::containers::mp4::describe(ac4_file.error()));
                return kExitInput;
            }
            if (!write_bytes_to_path(std::filesystem::path{std::string{out_path}},
                                     *ac4_file)) {
                fmt::println(stderr, "error: cannot write {}", out_path);
                return kExitOutput;
            }
            status_println(
                status_stream(), "wrote {} AC-4 frames ({} Hz, {}, {} bytes, codecs {}) to {}",
                ac4_in->mp4_samples.size(), track.sample_rate,
                timing->timescale == track.sample_rate
                    ? fmt::format("{} samples/frame", timing->sample_delta)
                    : fmt::format("{}/{} s a frame", timing->sample_delta, timing->timescale),
                ac4_file->size(), track.rfc6381, out_path);
            return kExitOk;
        }
        fmt::println(stderr, "error: {}", iclforge::ac3::io::describe(scanned.error()));
        return kExitInput;
    }
    // A legacy core (§E2.3.1.2) is an E-AC-3 stream whose independent
    // substream 0 is an AC-3 frame, so it takes the 'ec-3' entry like any
    // other with dependents.
    const bool eac3 = scanned->kind != iclforge::ac3::io::StreamKind::kAc3;

    // scan()'s access units pass to the muxer as the views they already are
    // - the whole-stream copy that satisfied the old parameter type is gone.
    // Every programme's, a frame period to a sample (ETSI TS 102 366 F.2).
    const auto carried = carried_units(*scanned, in_path);
    if (!carried.has_value()) {
        return kExitInput;
    }
    const auto& units = *carried;

    const auto samples_per_frame = track_samples_per_frame(*scanned);
    if (!samples_per_frame.has_value()) {
        return 1;
    }

    const iclforge::containers::mp4::AudioTrack track{
        .codec_id = std::string{eac3 ? iclforge::containers::mp4::kCodecEac3
                                     : iclforge::containers::mp4::kCodecAc3},
        .sample_rate = iclforge::ac3::sample_rate_hz(scanned->sample_rate),
        .channels = scanned->channels,
        .samples_per_frame = *samples_per_frame,
        // Every programme is in the samples, so every programme is in the box.
        .codec_config = iclforge::ac3::io::build_codec_config_box(
            *scanned, iclforge::ac3::io::BoxProgrammes::kAll)};
    const auto file = iclforge::containers::mp4::mux(track, units);
    if (!file.has_value()) {
        fmt::println(stderr, "error: {}", iclforge::containers::mp4::describe(file.error()));
        return kExitInput;
    }
    std::ofstream out{std::string{out_path}, std::ios::binary};
    if (!out) {
        fmt::println(stderr, "error: cannot write {}", out_path);
        return kExitOutput;
    }
    out.write(reinterpret_cast<const char*>(file->data()),
              static_cast<std::streamsize>(file->size()));
    if (!out) {
        fmt::println(stderr, "error: write failed");
        return kExitOutput;
    }
    const std::string shape = stream_shape(*scanned);
    const std::string atmos =
        scanned->oba_complexity_index
            ? fmt::format(", Atmos complexity {}", *scanned->oba_complexity_index)
            : std::string{};
    status_println(status_stream(), "wrote {} {} access units ({}, {} channels{}, {} bytes) to {}",
                   units.size(), eac3 ? "E-AC-3" : "AC-3", shape, track.channels, atmos,
                   file->size(), out_path);
    return kExitOk;
}

namespace {

// One CMAF rendition on disk: the init segment, the media segments and the
// media playlist that names them, all inside `dir` and all referring to each
// other by names relative to it - which is what lets a second rendition live
// in a subdirectory beside the first without either one's playlist changing.
struct RenditionFiles {
    iclforge::containers::mp4::AudioTrack track;
    iclforge::containers::mp4::FragmentedOutput fragmented;
    std::string channels_attribute;
};

bool write_rendition(const std::filesystem::path& dir, const RenditionFiles& rendition) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        fmt::println(stderr, "error: cannot create directory {} ({})", dir.string(), ec.message());
        return false;
    }
    if (!write_bytes_to_path(dir / "init.mp4", rendition.fragmented.init_segment)) {
        return false;
    }
    for (const auto& segment : rendition.fragmented.media_segments) {
        const auto name = fmt::format("segment{}.m4s", segment.sequence_number);
        if (!write_bytes_to_path(dir / name, segment.bytes)) {
            return false;
        }
    }
    const iclforge::containers::mp4::HlsOptions options{.channels_attribute =
                                                            rendition.channels_attribute};
    return write_text_to_path(dir / "audio.m3u8",
                              iclforge::containers::mp4::build_hls_media_playlist(
                                  rendition.track, rendition.fragmented.media_segments, options));
}

// Everything iclforge::containers::mp4::fragment needs about one elementary stream, read off the
// bitstream rather than taken on trust - the same derivation for the JOC
// rendition and for its stripped companion.
std::optional<RenditionFiles> build_rendition(const iclforge::ac3::io::ScannedStream& scanned,
                                              std::uint32_t frames_per_fragment,
                                              std::string_view in_path) {
    // A legacy core is E-AC-3-shaped: see run_mp4.
    const bool eac3 = scanned.kind != iclforge::ac3::io::StreamKind::kAc3;
    const auto samples_per_frame = track_samples_per_frame(scanned);
    if (!samples_per_frame.has_value()) {
        return std::nullopt;
    }
    const auto units = carried_units(scanned, in_path);
    if (!units.has_value()) {
        return std::nullopt;
    }
    iclforge::containers::mp4::AudioTrack track{
        .codec_id = std::string{eac3 ? iclforge::containers::mp4::kCodecEac3
                                     : iclforge::containers::mp4::kCodecAc3},
        .sample_rate = iclforge::ac3::sample_rate_hz(scanned.sample_rate),
        .channels = scanned.channels,
        .samples_per_frame = *samples_per_frame,
        // Every programme is in the samples, so every programme is in the box.
        .codec_config = iclforge::ac3::io::build_codec_config_box(
            scanned, iclforge::ac3::io::BoxProgrammes::kAll)};
    // ETSI TS 103 420 §E.5's 'ceao' compatibility brand, which DASH-IF IOP
    // Part 8 v5.0.0 §5.3.3 asks for on a backward-compatible object-audio
    // E-AC-3 track: iclforge::containers::mp4:: never reads the object layer itself, so this front
    // end - which already has oba_complexity_index from the same scan that
    // built the dec3 box above - is the one that says so. A stripped
    // companion's own scan carries no such marker, so this naturally comes
    // out false for it without a separate branch.
    auto fragmented = iclforge::containers::mp4::fragment(
        track, *units,
        iclforge::containers::mp4::FragmentOptions{.frames_per_fragment = frames_per_fragment,
                             .object_audio_brand = scanned.oba_complexity_index.has_value()});
    if (!fragmented.has_value()) {
        fmt::println(stderr, "error: {}", iclforge::containers::mp4::describe(fragmented.error()));
        return std::nullopt;
    }
    // Dolby Digital Plus with Atmos objects needs CHANNELS="<N>/JOC" instead
    // of a plain channel count (see mp4/hls.hpp's own citations) - N is the
    // same decodable-object count iclforge::ac3::io::scan already read off the
    // bitstream to build the dec3 box above (TS 103 420 §8.3.2's
    // complexity_index_type_a). iclforge::containers::mp4:: itself never reads that field; only
    // this CLI front end, which already has it, does. A stripped stream has
    // no such marker left, so its companion falls through to the plain
    // channel count on exactly the same code path.
    return RenditionFiles{.track = std::move(track),
                          .fragmented = std::move(*fragmented),
                          .channels_attribute =
                              scanned.oba_complexity_index
                                  ? fmt::format("{}/JOC", *scanned.oba_complexity_index)
                                  : std::string{}};
}

// HlsRendition::segments is span<const SegmentInfo> - a manifest only ever
// reads a segment's bookkeeping, never its bytes (mp4.hpp's SegmentInfo) -
// while RenditionFiles keeps the real MediaSegment list (write_rendition
// needs the bytes). The vector this returns has to outlive the HlsRendition
// built over it, hence a named local at each call site rather than a
// temporary.
std::vector<iclforge::containers::mp4::SegmentInfo> segment_infos_of(
    const RenditionFiles& rendition) {
    std::vector<iclforge::containers::mp4::SegmentInfo> out;
    out.reserve(rendition.fragmented.media_segments.size());
    for (const auto& segment : rendition.fragmented.media_segments) {
        out.push_back(iclforge::containers::mp4::segment_info(segment));
    }
    return out;
}

// fmp4 for AC-4: a CMAF track of the stream's raw frames (ETSI TS 103 190-2
// Annex H) with its HLS and DASH manifests (Annex G). What CMAF asks of the
// stream is checked first, every sample's table of contents against the
// first's: H.1.2.1's rules (iclforge::ac4::cmaf_refusal()), H.1.2.3's single stream (no
// presentation's groups in another elementary stream, b_multi_pid), and
// H.1.2.4's equivalent configurations. Each fragment starts at an I-frame
// (E.3), the first once it holds frames_per_fragment frames, and the track
// counts in Table E.1's timescale. Its brands are Table H.1's 'ca4m' and
// 'ca4s' (libs/ac4/ERRATA.md, "A single-stream track's brands"); its codecs
// parameter, channel configuration, frame rate and channel count describe the
// presentation with the widest compatibility (G.2.3, iclforge::ac4::signalled_presentation()).
int fmp4_ac4(Ac4Input& input, std::string_view in_path, std::string_view out_dir,
             std::uint32_t frames_per_fragment, const Options& meta) {
    const auto refuse = [&](std::string_view what, std::string_view clause) {
        fmt::println(stderr, "error: {}: a CMAF track cannot carry {} (TS 103 190-2 Annex {})",
                     in_path, what, clause);
        return kExitInput;
    };
    for (std::size_t i = 0; i < input.mp4_samples.size(); ++i) {
        const auto frame = iclforge::ac4::parse_raw_frame(input.mp4_samples[i]);
        if (!frame.has_value()) {
            fmt::println(stderr, "error: {}: frame {}'s table of contents does not read: {}",
                         in_path, i + 1, iclforge::ac4::describe(frame.error()));
            return kExitInput;
        }
        if (const std::string_view refusal = iclforge::ac4::cmaf_refusal(frame->toc);
            !refusal.empty()) {
            return refuse(refusal, "H.1.2.1");
        }
        if (std::ranges::any_of(
                frame->toc.presentations_v1,
                [](const iclforge::ac4::PresentationInfoV1& p) { return p.b_multi_pid; })) {
            return refuse(
                "a presentation whose substream groups other elementary streams carry "
                "(b_multi_pid)",
                "H.1.2.3");
        }
        if (const std::string_view differs =
                iclforge::ac4::configuration_difference(input.toc, frame->toc);
            !differs.empty()) {
            fmt::println(stderr,
                         "error: {}: frame {} has another {} than the first, and every sample of "
                         "a CMAF track has an equivalent configuration (TS 103 190-2 Annex "
                         "H.1.2.4)",
                         in_path, i + 1, differs);
            return kExitInput;
        }
    }
    if (input.iframes.empty() || !input.iframes.front()) {
        fmt::println(stderr,
                     "error: {}: the stream's first frame is not an I-frame, and a fragment starts "
                     "at one (TS 103 190-2 Annex E.3)",
                     in_path);
        return kExitInput;
    }
    const auto timing = iclforge::ac4::media_timing(input.toc);
    if (!timing.has_value()) {
        fmt::println(stderr,
                     "error: AC-4 frame_rate_index {} has no time scale in TS 103 190-2 Table E.1",
                     input.toc.frame_rate_index);
        return kExitInput;
    }
    describe_alternatives(input.toc, input.mp4_samples);
    std::vector<std::byte> dac4 = iclforge::ac4::build_dac4(input.toc);
    if (dac4.empty()) {
        fmt::println(stderr, "error: {}: the track's dac4 cannot describe {}", in_path,
                     iclforge::ac4::dac4_refusal(input.toc));
        return kExitInput;
    }
    const iclforge::containers::mp4::AudioTrack track{
        .codec_id = std::string{iclforge::containers::mp4::kCodecAc4},
        .sample_rate = static_cast<std::uint32_t>(input.toc.sample_rate_hz),
        // TS 103 190-2 E.4.5: channelcount "should be set to 2".
        .channels = 2,
        .samples_per_frame = timing->sample_delta,
        .codec_config = std::move(dac4),
        .rfc6381 = iclforge::ac4::rfc6381_codec_string(input.toc),
        .timescale = timing->timescale};
    auto fragmented = iclforge::containers::mp4::fragment(
        track, input.mp4_samples,
        iclforge::containers::mp4::FragmentOptions{.frames_per_fragment = frames_per_fragment,
                                       .sync_samples = input.iframes,
                                       .brands = {"ca4m", "ca4s"}});
    if (!fragmented.has_value()) {
        fmt::println(stderr, "error: {}", iclforge::containers::mp4::describe(fragmented.error()));
        return kExitInput;
    }
    // HLS's CHANNELS, the signalled presentation's speakers; DASH's
    // AudioChannelConfiguration and supplemental properties, Annex G.3's.
    const std::optional<int> channels = iclforge::ac4::presentation_channel_count(input.toc);
    const RenditionFiles rendition{
        .track = track,
        .fragmented = std::move(*fragmented),
        .channels_attribute = channels ? fmt::format("{}", *channels) : std::string{}};
    const std::filesystem::path dir{std::string{out_dir}};
    if (!write_rendition(dir, rendition)) {
        return kExitOutput;
    }
    const std::vector<iclforge::containers::mp4::SegmentInfo> segments =
        segment_infos_of(rendition);
    const std::array<iclforge::containers::mp4::HlsRendition, 1> renditions{
        iclforge::containers::mp4::HlsRendition{.track = rendition.track,
                          .segments = segments,
                          .media_playlist_uri = "audio.m3u8",
                          .name = "Audio",
                          .channels_attribute = rendition.channels_attribute,
                          .is_default = true}};
    if (!write_text_to_path(dir / "master.m3u8",
                            iclforge::containers::mp4::build_hls_master_playlist(renditions))) {
        return kExitOutput;
    }
    iclforge::containers::mp4::DashOptions dash;
    if (const auto configuration = iclforge::ac4::dash_channel_configuration(input.toc)) {
        dash.channel_configuration = iclforge::containers::mp4::Descriptor{
            .scheme_id_uri = configuration->scheme_id_uri, .value = configuration->value};
    }
    for (const iclforge::ac4::ManifestDescriptor& property :
         iclforge::ac4::dash_supplemental_properties(input.toc)) {
        dash.supplemental_properties.push_back(iclforge::containers::mp4::Descriptor{
            .scheme_id_uri = property.scheme_id_uri, .value = property.value});
    }
    const auto adaptation_set = iclforge::containers::mp4::build_dash_adaptation_set(
        track, rendition.fragmented.media_segments, dash);
    if (!write_text_to_path(dir / "manifest.mpd",
                            iclforge::containers::mp4::build_dash_mpd(
                                track, rendition.fragmented.media_segments, adaptation_set))) {
        return kExitOutput;
    }
    if (meta.hls_fallback_51) {
        fmt::println(
            "note: fallback-51 ignored - {} is AC-4, which carries no object layer to strip",
            in_path);
    }
    const std::size_t iframes = static_cast<std::size_t>(std::ranges::count(input.iframes, true));
    status_println(status_stream(),
                   "wrote {} AC-4 frames ({} of them I-frames; {} Hz, codecs {}) as {} fragment(s) "
                   "to {} (init.mp4, segment*.m4s, audio.m3u8, master.m3u8, manifest.mpd; brands "
                   "ca4m and ca4s)",
                   input.mp4_samples.size(), iframes, track.sample_rate, track.rfc6381,
                   rendition.fragmented.media_segments.size(), out_dir);
    return kExitOk;
}

}  // namespace

int run_fmp4(std::string_view in_path, std::string_view out_dir,
             std::uint32_t frames_per_fragment, const Options& meta) {
    // read_elementary_stream also takes a Matroska, MP4 or MPEG-TS input, as
    // mkv/mp4/ts do: 'ac4-encode' and 'mp4' write MP4, which this fragments
    // as readily as the raw stream.
    auto raw = read_elementary_stream(in_path, /*reads_truehd=*/false);
    if (raw.empty()) {
        return kExitInput;
    }
    if (is_truehd_stream(raw)) {
        fmt::println(stderr,
                     "error: {} is TrueHD or MLP, for which no CMAF, HLS or DASH signalling is "
                     "defined here ('forge mp4' writes the 'mlpa' track the container library "
                     "can fragment; libs/containers/ERRATA.md says what is known of it)",
                     in_path);
        return kExitUsage;
    }
    if (!apply_programme_option(raw, meta, in_path)) {
        return kExitInput;
    }
    const auto scanned = iclforge::ac3::io::scan(raw);
    if (!scanned.has_value()) {
        // AC-4, which keeps TS 103 190-2 Annex H's rules for a CMAF track.
        if (auto ac4_in = try_ac4_input(raw)) {
            return fmp4_ac4(*ac4_in, in_path, out_dir, frames_per_fragment, meta);
        }
        fmt::println(stderr, "error: {}", iclforge::ac3::io::describe(scanned.error()));
        return kExitInput;
    }
    const auto primary = build_rendition(*scanned, frames_per_fragment, in_path);
    if (!primary.has_value()) {
        return kExitInput;
    }

    const std::filesystem::path dir{std::string{out_dir}};
    if (!write_rendition(dir, *primary)) {
        return kExitOutput;
    }

    const std::vector<iclforge::containers::mp4::SegmentInfo> primary_segments =
        segment_infos_of(*primary);
    std::vector<iclforge::containers::mp4::HlsRendition> renditions;
    renditions.push_back(iclforge::containers::mp4::HlsRendition{.track = primary->track,
                                           .segments = primary_segments,
                                           .media_playlist_uri = "audio.m3u8",
                                           .name = scanned->oba_complexity_index
                                                       ? "Dolby Atmos"
                                                       : "Audio",
                                           .channels_attribute = primary->channels_attribute,
                                           .is_default = true});

    // The 5.1 companion: the SAME bed audio, bit for bit, with the object
    // layer taken out (iclforge::ac3::io::strip_objects). Its bytes have to outlive the
    // scan that views them, hence the locals here rather than a block.
    std::vector<std::byte> stripped_bytes;
    iclforge::ac3::io::ScannedStream stripped_scan;
    std::optional<RenditionFiles> companion;
    std::vector<iclforge::containers::mp4::SegmentInfo> companion_segments;
    if (meta.hls_fallback_51 && scanned->oba_complexity_index.has_value()) {
        auto stripped = iclforge::ac3::io::strip_objects(raw);
        if (!stripped.has_value()) {
            fmt::println(stderr, "error: {}", iclforge::ac3::io::describe(stripped.error()));
            return kExitInput;
        }
        stripped_bytes = std::move(stripped->bytes);
        const auto rescanned = iclforge::ac3::io::scan(stripped_bytes);
        if (!rescanned.has_value()) {
            fmt::println(stderr, "error: stripped stream did not scan: {}",
                         iclforge::ac3::io::describe(rescanned.error()));
            return kExitInternal;
        }
        stripped_scan = *rescanned;
        companion = build_rendition(stripped_scan, frames_per_fragment, in_path);
        if (!companion.has_value()) {
            return kExitInternal;
        }
        if (!write_rendition(dir / "bed51", *companion)) {
            return kExitOutput;
        }
        companion_segments = segment_infos_of(*companion);
        renditions.push_back(iclforge::containers::mp4::HlsRendition{.track = companion->track,
                                               .segments = companion_segments,
                                               .media_playlist_uri = "bed51/audio.m3u8",
                                               .name = "5.1",
                                               .channels_attribute =
                                                   companion->channels_attribute,
                                               .is_default = false});
    } else if (meta.hls_fallback_51) {
        fmt::println("note: fallback-51 ignored - {} carries no object layer to strip", in_path);
    }

    if (!write_text_to_path(dir / "master.m3u8",
                            iclforge::containers::mp4::build_hls_master_playlist(renditions))) {
        return kExitOutput;
    }

    // The DASH side of the same two facts: TS 103 420 §D.2's JOC extension
    // type and complexity index (DASH-IF IOP Part 8 §5.3.2), and the
    // AudioChannelConfiguration @value TS 102 366 clause I.1.2.1 defines -
    // iclforge::ac3::io::dash_channel_configuration is the one place that word is
    // derived from the bitstream (ac3/io/dec3.hpp).
    //
    // The MPD stays single-representation: mp4/dash.hpp builds one
    // <AdaptationSet> for one track by design, so this describes the primary
    // rendition only - the 5.1 companion has no DASH representation.
    const iclforge::containers::mp4::DashOptions dash_options{
        .joc_complexity_index = scanned->oba_complexity_index,
        .dolby_channel_configuration = iclforge::ac3::io::dash_channel_configuration(*scanned)};
    const auto adaptation_set = iclforge::containers::mp4::build_dash_adaptation_set(
        primary->track, primary->fragmented.media_segments, dash_options);
    const auto mpd = iclforge::containers::mp4::build_dash_mpd(
        primary->track, primary->fragmented.media_segments, adaptation_set);
    if (!write_text_to_path(dir / "manifest.mpd", mpd)) {
        return kExitOutput;
    }

    const std::string shape = stream_shape(*scanned);
    const std::string atmos =
        scanned->oba_complexity_index
            ? fmt::format(", Atmos complexity {}", *scanned->oba_complexity_index)
            : std::string{};
    const std::string companion_note =
        companion ? fmt::format(", and bed51/ with the same {} channels and the objects stripped",
                                companion->track.channels)
                  : std::string{};
    const bool eac3 = scanned->kind != iclforge::ac3::io::StreamKind::kAc3;
    status_println(
        status_stream(),
        "wrote {} {} access units ({}, {} channels{}) as {} fragment(s) to {} "
        "(init.mp4, segment*.m4s, audio.m3u8, master.m3u8, manifest.mpd{})",
        scanned->access_units.size(), eac3 ? "E-AC-3" : "AC-3", shape, primary->track.channels,
        atmos, primary->fragmented.media_segments.size(), out_dir, companion_note);
    return kExitOk;
}

namespace {

// iclforge::containers::mpegts::ServiceInfo is plain A/52 field values (see its own header comment
// on why that module maps them onto each registry's tables rather than being
// handed finished descriptor bytes), so this is a field-for-field copy out of
// what iclforge::ac3::io::scan already read off the bitstream - no derivation here, and
// nothing invented. The two values that are NOT in any bitstream, because
// they describe how services in a multiplex relate rather than what one
// stream contains, come from the operator via mainid=/asvc= and stay unset
// otherwise.
iclforge::containers::mpegts::ServiceInfo service_info_from(
    const iclforge::ac3::io::ScannedStream& scanned, const Options& meta) {
    iclforge::containers::mpegts::ServiceInfo service{
        .bsmod = scanned.bsmod,
        .bsmod_present = scanned.bsmod_present,
        .acmod = static_cast<int>(scanned.acmod),
        .lfe = scanned.lfe,
        .channels = scanned.channels,
        .bsid = scanned.bsid,
        .dsurmod = scanned.dsurmod,
        .bit_rate_code = scanned.bit_rate_code,
        .sample_rate_code = static_cast<int>(scanned.sample_rate),
        .mix_metadata = scanned.mix_metadata,
        .independent_substreams = scanned.independent_substreams,
    };
    for (std::size_t i = 0; i < service.associated_substreams.size(); ++i) {
        const auto& from = scanned.associated_substreams[i];
        service.associated_substreams[i] =
            iclforge::containers::mpegts::SubstreamService{.present = from.present,
                                     .bsmod = from.bsmod,
                                     .bsmod_present = from.bsmod_present,
                                     .acmod = static_cast<int>(from.acmod),
                                     .lfe = from.lfe,
                                     .dsurmod = 0,
                                     .mix_metadata = from.mix_metadata};
    }
    service.mainid = meta.mainid;
    if (meta.mainid.has_value()) {
        // A/52 Table A4.6: with a main-service number given and nothing said
        // about ranking, "primary audio" is what a lone main service is.
        service.priority = 1;
    }
    if (meta.asvc.has_value()) {
        service.asvc = static_cast<std::uint8_t>(*meta.asvc);
    }
    return service;
}

// mainid=/asvc= describe how THIS service relates to others in a multiplex,
// and which of the two even makes sense is exactly what the stream's own
// bsmod already says (§5.4.2.2, Table 5.7's main-vs-associated split) -
// asvc= on what bsmod calls a main service, or mainid= on what it calls an
// associated one, describes a relationship this file cannot actually have.
// An absent bsmod (bsmod_present false) resolves to complete main here, the
// same convention service_info_from()/the descriptor writer itself use.
[[nodiscard]] bool validate_service_association(const iclforge::ac3::io::ScannedStream& scanned,
                                                const Options& meta) {
    const auto bsmod = scanned.bsmod_present
                           ? static_cast<iclforge::ac3::meta::BitstreamMode>(scanned.bsmod)
                           : iclforge::ac3::meta::BitstreamMode::kCompleteMain;
    const bool associated = iclforge::ac3::meta::is_associated_service(bsmod, scanned.acmod);
    if (meta.mainid.has_value() && associated) {
        fmt::println(stderr,
                     "error: mainid= given but this stream's bsmod ({}) is an associated "
                     "service - did you mean asvc=?",
                     iclforge::ac3::meta::describe(bsmod, scanned.acmod));
        return false;
    }
    if (meta.asvc.has_value() && !associated) {
        fmt::println(stderr,
                     "error: asvc= given but this stream's bsmod ({}) is a main service - "
                     "did you mean mainid=?",
                     iclforge::ac3::meta::describe(bsmod, scanned.acmod));
        return false;
    }
    return true;
}

}  // namespace

int run_ts(std::string_view in_path, std::string_view out_path, std::string_view profile_name,
           const Options& meta) {
    // read_elementary_stream (container readers (mkv/mp4/ts)) also accepts a Matroska or MP4
    // input here - container-to-container remux, same as run_mkv/run_mp4
    // above.
    auto raw = read_elementary_stream(in_path);
    if (raw.empty()) {
        return kExitInput;
    }
    // TrueHD and MLP: Blu-ray's stream_type 0x83, the only transport profile that carries them
    // (TH spec §21.2); the dvb and atsc profiles of the other codecs do not apply.
    if (is_truehd_stream(raw)) {
        // mainid=, asvc= and programme= describe a service of the AC-3 family; none is written here.
        if (const int refused = check_options_applied(meta, {"truehd-core="}); refused != kExitOk) {
            return refused;
        }
        return run_ts_truehd(raw, in_path, out_path, profile_name, meta);
    }
    if (!meta.thd_core.empty()) {
        fmt::println(stderr, "error: truehd-core= is for a TrueHD track, and {} is not TrueHD",
                     in_path);
        return kExitUsage;
    }
    // An .m2ts name asks for Blu-ray's file, unless the profile says otherwise.
    namespace wrap = iclforge::apps::truehd_wrap;
    const bool m2ts = wrap::container_of(out_path) == wrap::Container::kM2ts;
    iclforge::containers::mpegts::MuxOptions options;
    if (profile_name == "atsc") {
        options.profile = iclforge::containers::mpegts::BroadcastProfile::kAtsc;
    } else if (profile_name == "bluray" || (profile_name.empty() && m2ts)) {
        options.profile = iclforge::containers::mpegts::BroadcastProfile::kBluray;
        if (m2ts) {
            options = iclforge::containers::mpegts::m2ts_options();
        }
    } else if (!profile_name.empty() && profile_name != "dvb") {
        fmt::println(stderr, "error: unknown TS profile '{}' (expected dvb, atsc or bluray)",
                     profile_name);
        return kExitUsage;
    }
    const bool bluray = options.profile == iclforge::containers::mpegts::BroadcastProfile::kBluray;
    if (bluray && (meta.mainid.has_value() || meta.asvc.has_value())) {
        fmt::println(stderr,
                     "error: mainid= and asvc= are fields of the dvb and atsc descriptors, which "
                     "the bluray profile does not write");
        return kExitUsage;
    }
    if (!apply_programme_option(raw, meta, in_path)) {
        return kExitInput;
    }
    const auto scanned = iclforge::ac3::io::scan(raw);
    if (!scanned.has_value()) {
        if (const auto ac4_in = try_ac4_input(raw)) {
            // EN 300 468 Annex D.7 is DVB signalling; ATSC never registered
            // AC-4 for MPEG-2 TS (see iclforge::containers::mpegts::AudioCodec::kAc4). Said here,
            // where the operator chose the profile, rather than surfaced as
            // a bare kInvalidOptions from the muxer.
            if (bluray) {
                fmt::println(
                    stderr,
                    "error: Blu-ray does not carry AC-4 - use the dvb profile, or name the "
                    "output .ts");
                return kExitUsage;
            }
            if (options.profile == iclforge::containers::mpegts::BroadcastProfile::kAtsc) {
                fmt::println(stderr,
                             "error: AC-4 has no ATSC MPEG-2 TS signalling (A/342-2 is "
                             "ATSC 3.0's ROUTE/MMT) - use the dvb profile");
                return kExitUsage;
            }
            // A PES stream's timing is a sample count a frame, which the
            // rates whose frames alternate in length do not have.
            const auto samples = iclforge::ac4::samples_per_frame(ac4_in->toc);
            if (!samples.has_value()) {
                fmt::println(stderr,
                             "error: AC-4 frame_rate_index {} has no whole-sample frame length "
                             "(the 1000/1001-family rates alternate frame sizes) - this muxer "
                             "cannot lay out its timing",
                             ac4_in->toc.frame_rate_index);
                return kExitInput;
            }
            const iclforge::containers::mpegts::AudioTrack ac4_track{
                .codec = iclforge::containers::mpegts::AudioCodec::kAc4,
                .sample_rate = static_cast<std::uint32_t>(ac4_in->toc.sample_rate_hz),
                .channels = 2,  // presentation detail lives in the TOC, not the PMT
                .samples_per_frame = *samples};
            const auto ac4_file =
                iclforge::containers::mpegts::mux(ac4_track, ac4_in->ts_units, options);
            if (!ac4_file.has_value()) {
                fmt::println(stderr, "error: {}",
                             iclforge::containers::mpegts::describe(ac4_file.error()));
                return kExitInput;
            }
            std::ofstream ac4_out{std::string{out_path}, std::ios::binary};
            if (!ac4_out) {
                fmt::println(stderr, "error: cannot write {}", out_path);
                return kExitOutput;
            }
            ac4_out.write(reinterpret_cast<const char*>(ac4_file->data()),
                          static_cast<std::streamsize>(ac4_file->size()));
            if (!ac4_out) {
                fmt::println(stderr, "error: write failed");
                return kExitOutput;
            }
            status_println(status_stream(),
                           "wrote {} AC-4 syncframes ({} Hz, {} samples/frame, {} bytes) "
                           "to {} (DVB profile)",
                           ac4_in->ts_units.size(), ac4_track.sample_rate,
                           ac4_track.samples_per_frame, ac4_file->size(), out_path);
            return kExitOk;
        }
        fmt::println(stderr, "error: {}", iclforge::ac3::io::describe(scanned.error()));
        return kExitInput;
    }
    if (!validate_service_association(*scanned, meta)) {
        return kExitUsage;
    }
    // A legacy core is carried as E-AC-3 (A/52 §E2.3.1.2 makes its AC-3 frame
    // independent substream 0; the descriptor's bsid is that substream's).
    const bool eac3 = scanned->kind != iclforge::ac3::io::StreamKind::kAc3;

    // scan()'s access units pass to the muxer as the views they already are
    // - the whole-stream copy that satisfied the old parameter type is gone.
    // Every programme's, one frame period per PES payload (A/52 Annex G §3.3),
    // which is also what the descriptor's substream1-3 fields describe.
    const auto carried = carried_units(*scanned, in_path);
    if (!carried.has_value()) {
        return kExitInput;
    }
    const auto& units = *carried;

    const auto samples_per_frame = track_samples_per_frame(*scanned);
    if (!samples_per_frame.has_value()) {
        return 1;
    }

    const iclforge::containers::mpegts::AudioTrack track{
        .codec = eac3 ? iclforge::containers::mpegts::AudioCodec::kEac3
                      : iclforge::containers::mpegts::AudioCodec::kAc3,
        .sample_rate = iclforge::ac3::sample_rate_hz(scanned->sample_rate),
        .channels = scanned->channels,
        .samples_per_frame = *samples_per_frame,
        .service = service_info_from(*scanned, meta)};
    const auto file = iclforge::containers::mpegts::mux(track, units, options);
    if (!file.has_value()) {
        fmt::println(stderr, "error: {}", iclforge::containers::mpegts::describe(file.error()));
        return kExitInput;
    }
    std::ofstream out{std::string{out_path}, std::ios::binary};
    if (!out) {
        fmt::println(stderr, "error: cannot write {}", out_path);
        return kExitOutput;
    }
    out.write(reinterpret_cast<const char*>(file->data()),
              static_cast<std::streamsize>(file->size()));
    if (!out) {
        fmt::println(stderr, "error: write failed");
        return kExitOutput;
    }
    const std::string shape = stream_shape(*scanned);
    status_println(
        status_stream(),
        "wrote {} {} access units ({}, {} channels, {} bytes) to {} ({} profile{})", units.size(),
        eac3 ? "E-AC-3" : "AC-3", shape, track.channels, file->size(), out_path,
        bluray                                                                     ? "Blu-ray"
        : options.profile == iclforge::containers::mpegts::BroadcastProfile::kAtsc ? "ATSC"
                                                                                   : "DVB",
        options.source_packets ? ", 192-byte packets" : "");
    return kExitOk;
}

// --- container input (container readers (mkv/mp4/ts)) -------------------------------------
//
// ContainerKind/sniff_container used to live here alone; both are now
// apps/shared/media/src/container_input.hpp's, promoted so forge's own
// read_elementary_stream (support.cpp) and forge-gui's QC/Inspect pickers can
// each sniff a file the same way this command does - see that header's own
// comment for why apps/shared/media/src rather than support.hpp itself or iclforge::ac3.

namespace {

// How much of the file is read at a time. Big enough that a whole cluster
// usually lands in one or two reads, small enough that this is the memory
// figure for a two-hour rip as much as for a ten-second clip.
constexpr std::size_t kDemuxChunkBytes = 64 * 1024;

}  // namespace

int run_demux(std::string_view in_path, std::string_view out_path) {
    std::ifstream file;
    std::istream* in = &std::cin;
    if (is_stdio_path(in_path)) {
        // Binary mode before the first byte, the same rule read_all and the
        // sinks already follow - see platform/stdio_binary.hpp.
        iclforge::cli::platform::set_stdio_binary();
    } else {
        file.open(std::string{in_path}, std::ios::binary);
        if (!file) {
            fmt::println(stderr, "error: cannot open {}", in_path);
            return kExitInput;
        }
        in = &file;
    }

    std::vector<std::byte> chunk(kDemuxChunkBytes);
    const auto read_chunk = [&in, &chunk]() -> std::span<const std::byte> {
        in->read(reinterpret_cast<char*>(chunk.data()),
                 static_cast<std::streamsize>(chunk.size()));
        return std::span<const std::byte>{chunk}.first(static_cast<std::size_t>(in->gcount()));
    };

    const auto first = read_chunk();
    const auto kind = iclforge::apps::sniff_container(first);
    if (kind == iclforge::apps::ContainerKind::kUnknown) {
        fmt::println(
            stderr,
            "error: {} is not a container this build reads (expected Matroska/WebM, MP4 or "
            "MPEG-2 Transport Stream)",
            in_path);
        return kExitInput;
    }

    EncodedStreamSink sink;
    if (!sink.open(out_path, /*keep_partial=*/false)) {
        return kExitOutput;
    }
    // A write failure is latched rather than thrown out of the callback: a
    // reader cannot be told to stop mid-chunk, and unwinding through one
    // would leave its parse state undefined.
    bool write_failed = false;
    const auto on_frame = [&sink, &write_failed](std::span<const std::byte> frame) {
        if (!write_failed && !sink.push(frame)) {
            write_failed = true;
        }
    };
    const auto fail = [&sink](std::string_view message, int code) {
        fmt::println(stderr, "error: {}", message);
        sink.abort();
        return code;
    };

    // The two readers have the same shape but no common base class - the
    // modules are deliberately independent of each other, not just of
    // iclforge::ac3 - so the drive loop is written once against whichever one
    // the sniff picked, as a template over the pair.
    std::string codec_id;
    std::uint32_t sample_rate = 0;
    int channels = 0;
    int status = 0;
    const auto drive = [&]<typename Reader, typename Describe, typename Callback>(
                           Reader& reader, Describe describe, const Callback& deliver) {
        for (auto bytes = first; !bytes.empty(); bytes = read_chunk()) {
            const auto pushed = reader.push(bytes, deliver);
            if (!pushed.has_value()) {
                status = fail(describe(pushed.error()), kExitInput);
                return;
            }
            if (write_failed) {
                status = fail("write failed", kExitOutput);
                return;
            }
        }
        // iclforge::containers::mpegts::Reader::finish() takes the callback and the other two do
        // not, because only a transport stream can have a packet that ends
        // at end-of-input (the unbounded PES length form). The difference is
        // real, so it is dispatched on rather than papered over.
        const auto finished = [&] {
            if constexpr (requires { reader.finish(deliver); }) {
                return reader.finish(deliver);
            } else {
                return reader.finish();
            }
        }();
        if (!finished.has_value()) {
            status = fail(describe(finished.error()), kExitInput);
            return;
        }
        if (write_failed) {
            status = fail("write failed", kExitOutput);
            return;
        }
    };

    // A protected track is read with the operator's keys. A refusal says which track, how it is
    // protected and what key is missing: the input is not damaged.
    const auto keys = iclforge::apps::operator_keys();
    iclforge::apps::Ac4KeyCheck ac4_key;
    if (kind == iclforge::apps::ContainerKind::kMatroska) {
        iclforge::containers::matroska::Reader reader{
            iclforge::containers::matroska::ReadOptions{.keys = keys}};
        drive(
            reader,
            [&reader](iclforge::containers::matroska::DemuxError e) {
                return iclforge::containers::matroska::is_encryption_error(e)
                           ? iclforge::containers::matroska::describe_refusal(reader.skipped())
                           : std::string{iclforge::containers::matroska::describe(e)};
            },
            on_frame);
        codec_id = std::string{reader.track().codec_id};
        sample_rate = reader.track().sample_rate;
        channels = reader.track().channels;
    } else if (kind == iclforge::apps::ContainerKind::kMp4) {
        // An 'ac-4' sample is the raw_ac4_frame alone (TS 103 190-2 Annex
        // E.4); writing samples back to back would produce a stream nothing
        // can re-sync on, so each is re-wrapped in Annex G.3.1's
        // ac4_syncframe on the way out - the same re-framing
        // apps/shared/media/src/container_input.cpp applies for the decode/qc path,
        // and byte-for-byte what 'forge ts' produces for the same input.
        // A/52 tracks pass through untouched, exactly as before.
        const auto emit_mp4_sample = [&on_frame, &ac4_key](
                                         const iclforge::containers::mp4::ReadTrack& track,
                                         std::span<const std::byte> sample) {
            if (track.codec_id != iclforge::containers::mp4::kCodecAc4) {
                on_frame(sample);
                return;
            }
            if (track.protection.has_value()) {
                ac4_key.add(sample);
            }
            std::vector<std::byte> framed;
            framed.reserve(sample.size() + 7);
            const auto put = [&framed](std::uint32_t v, int bytes) {
                for (int b = bytes - 1; b >= 0; --b) {
                    framed.push_back(static_cast<std::byte>((v >> (8 * b)) & 0xFFu));
                }
            };
            put(0xAC40u, 2);
            if (sample.size() >= 0xFFFF) {
                put(0xFFFFu, 2);
                put(static_cast<std::uint32_t>(sample.size()), 3);
            } else {
                put(static_cast<std::uint32_t>(sample.size()), 2);
            }
            framed.insert(framed.end(), sample.begin(), sample.end());
            on_frame(framed);
        };
        iclforge::containers::mp4::ReadTrack found;
        if (!is_stdio_path(in_path)) {
            // A file can be read at an offset, which a pipe cannot: the
            // sample table is found by walking the boxes and jumping over
            // mdat, and each sample is then read where the table says. That
            // reads an MP4 whose moov follows its mdat - the layout the
            // chunk-fed Reader below has to refuse, since it cannot go back -
            // in the same bounded memory, and a faststart file in no more.
            std::error_code size_error;
            const auto file_size = std::filesystem::file_size(std::string{in_path}, size_error);
            if (size_error) {
                return fail("cannot size the input", kExitInput);
            }
            const auto read_at = [&file](std::uint64_t offset, std::span<std::byte> out) {
                file.clear();
                file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
                file.read(reinterpret_cast<char*>(out.data()),
                          static_cast<std::streamsize>(out.size()));
                return static_cast<std::size_t>(file.gcount());
            };
            const iclforge::containers::mp4::ReadOptions options{.keys = keys};
            const auto track = iclforge::containers::mp4::demux_seekable(
                read_at, file_size,
                [&found](const iclforge::containers::mp4::ReadTrack& t) { found = t; },
                [&](std::span<const std::byte> sample) { emit_mp4_sample(found, sample); },
                options);
            if (!track.has_value()) {
                // The source can be read again, so the detail is one more walk of the boxes.
                std::string why{iclforge::containers::mp4::describe(track.error())};
                if (iclforge::containers::mp4::is_protection_error(track.error())) {
                    if (const auto refused = iclforge::containers::mp4::list_refused_tracks(
                            read_at, file_size, options)) {
                        why = iclforge::containers::mp4::describe_refusal(*refused);
                    }
                }
                status = fail(why, kExitInput);
            } else {
                codec_id = track->codec_id;
                sample_rate = track->sample_rate;
                channels = track->channels;
            }
        } else {
            iclforge::containers::mp4::Reader reader{
                iclforge::containers::mp4::ReadOptions{.keys = keys}};
            drive(
                reader,
                [&reader](iclforge::containers::mp4::DemuxError e) -> std::string {
                    if (e == iclforge::containers::mp4::DemuxError::kMoovAfterMdat) {
                        return "this MP4's sample table (moov) follows its media data, which "
                               "cannot be read from a pipe: give demux the file's path instead";
                    }
                    if (iclforge::containers::mp4::is_protection_error(e)) {
                        return iclforge::containers::mp4::describe_refusal(reader.refused_tracks());
                    }
                    return std::string{iclforge::containers::mp4::describe(e)};
                },
                [&reader, &emit_mp4_sample](std::span<const std::byte> sample) {
                    emit_mp4_sample(reader.track(), sample);
                });
            found = reader.track();
            codec_id = reader.track().codec_id;
            sample_rate = reader.track().sample_rate;
            channels = reader.track().channels;
        }
        // Only the samples of a protected track go to the check, so `protection` has a value here.
        if (status == kExitOk && ac4_key.failed() && found.protection.has_value()) {
            status = fail(iclforge::apps::ac4_key_error(*found.protection), kExitInput);
        }
    } else {
        // A Blu-ray transport stream lists its AC-3 and other tracks beside the TrueHD one, and
        // the reader takes the first it can use: an output named .thd or .mlp asks for TrueHD.
        const std::filesystem::path out_name{std::string{out_path}};
        const bool wants_truehd = out_name.extension() == ".thd" || out_name.extension() == ".mlp";
        iclforge::containers::mpegts::Reader reader{iclforge::containers::mpegts::ReadOptions{
            .auto_select = {.ac3 = !wants_truehd,
                            .eac3 = !wants_truehd,
                            .ac4 = !wants_truehd,
                            .truehd = true},
            .keys = keys}};
        drive(
            reader,
            [](iclforge::containers::mpegts::DemuxError e) {
                return iclforge::containers::mpegts::describe(e);
            },
            on_frame);
        // A transport stream's PMT names the codec but carries no sample
        // rate or channel count - those live in the bitstream, which this
        // command deliberately never looks inside. Reported as absent
        // rather than guessed.
        codec_id = reader.stream().truehd ? "TrueHD"
                   : reader.stream().ac4  ? "AC-4"
                   : reader.stream().eac3 ? "E-AC-3"
                                          : "AC-3";
        if (reader.stream().codec_changed) {
            warn_codec_changed(in_path, codec_id);
        }
        if (reader.stream().language_changed) {
            warn_language_changed(in_path, reader.stream().language);
        }
    }
    if (status != kExitOk) {
        return status;
    }
    if (write_failed) {
        return fail("write failed", kExitOutput);
    }
    if (sink.frames() == 0) {
        return fail("the container holds no access units on its audio track", kExitInput);
    }
    if (!sink.close()) {
        return kExitOutput;
    }

    // The container declares the codec; this command never looks inside an
    // access unit, which is exactly why it can hand one back untouched.
    if (sample_rate != 0) {
        status_println(status_stream(out_path),
                       "wrote {} access units ({}, {} Hz, {} channels, {} bytes) to {}",
                       sink.frames(), codec_id, sample_rate, channels, sink.total_bytes(),
                       out_path);
    } else {
        // MPEG-TS: the container named the codec and nothing else. 'probe'
        // or 'levels' on the result reads the rest off the bitstream.
        status_println(status_stream(out_path), "wrote {} PES payloads ({}, {} bytes) to {}",
                       sink.frames(), codec_id, sink.total_bytes(), out_path);
    }
    return kExitOk;
}

namespace {

// The extensions each target writer answers to. Matched case-sensitively
// against std::filesystem::path::extension()'s own lowercase-preserving
// behaviour - a caller on a case-sensitive filesystem gets an accurate
// "unrecognised" error rather than a silent wrong guess.
[[nodiscard]] bool has_extension(std::string_view out_path, std::span<const std::string_view> exts) {
    const std::filesystem::path path{std::string{out_path}};
    const auto ext = path.extension().string();
    return std::ranges::any_of(exts, [&](std::string_view candidate) { return ext == candidate; });
}

}  // namespace

int run_remux(std::string_view in_path, std::string_view out_path, std::string_view profile,
              const Options& meta) {
    constexpr std::array<std::string_view, 2> kMkvExts{".mkv", ".webm"};
    constexpr std::array<std::string_view, 3> kMp4Exts{".mp4", ".m4a", ".mov"};
    constexpr std::array<std::string_view, 3> kTsExts{".ts", ".m2ts", ".mts"};

    if (has_extension(out_path, kMkvExts)) {
        return run_mkv(in_path, out_path, meta);
    }
    if (has_extension(out_path, kMp4Exts)) {
        return run_mp4(in_path, out_path, meta);
    }
    if (has_extension(out_path, kTsExts)) {
        return run_ts(in_path, out_path, profile, meta);
    }
    fmt::println(stderr,
                 "error: {} does not name a container this build writes (expected .mkv/.webm, "
                 ".mp4/.m4a/.mov or .ts/.m2ts)",
                 out_path);
    return kExitUsage;
}

}  // namespace forge_cli::commands
