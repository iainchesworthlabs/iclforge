#include "iclforge/containers/iamf/container.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cenc/sample_cipher.hpp"
#include "cenc/track_encryption.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"
#include "isobmff_writer.hpp"
#include "obu_io.hpp"
#include "sequence_detail.hpp"

// ISO-BMFF writing and reading for the IAMF encapsulation. Box layouts are ISO/IEC 14496-12;
// what makes the file IAMF is the `iamf` brand, the `iamf` sample entry holding an `iacb` box of
// configOBUs, and one IA Sample per Temporal Unit.

namespace iclforge::inline v1::containers::iamf {

namespace {

using detail::Cursor;
using detail::Out;
namespace cenc = containers::detail::cenc;

// --- Writing -----------------------------------------------------------------------------------

// A Box and a FullBox, by the containers' box writer (isobmff_writer.hpp). Files stay below
// 4 GiB, so no largesize is needed.
[[nodiscard]] Bytes box(std::string_view type, std::span<const std::byte> body) {
    Bytes out;
    containers::detail::put_box(out, type, body);
    return out;
}

[[nodiscard]] Bytes full_box(std::string_view type, std::uint8_t version, std::uint32_t flags,
                             std::span<const std::byte> body) {
    Bytes out;
    containers::detail::put_fullbox(out, type, version, flags, body);
    return out;
}

void append(Bytes& out, const Bytes& more) { out.insert(out.end(), more.begin(), more.end()); }

[[nodiscard]] Bytes ftyp_box() {
    Out body;
    body.fourcc("iamf");  // major_brand
    body.u32(0);          // minor_version
    body.fourcc("iamf");  // compatible_brands: the iamf brand and a structural brand
    body.fourcc("iso6");
    return box("ftyp", body.data());
}

constexpr std::array<std::uint32_t, 9> kUnityMatrix{0x00010000, 0, 0, 0, 0x00010000, 0, 0, 0, 0x40000000};

[[nodiscard]] Bytes mvhd_box(std::uint32_t timescale, std::uint64_t duration) {
    Out body;
    body.u32(0);  // creation_time
    body.u32(0);  // modification_time
    body.u32(timescale);
    body.u32(static_cast<std::uint32_t>(duration));
    body.u32(0x00010000);  // rate
    body.u16(0x0100);      // volume
    body.u16(0);
    body.u32(0);
    body.u32(0);
    for (const auto v : kUnityMatrix) {
        body.u32(v);
    }
    for (int i = 0; i < 6; ++i) {
        body.u32(0);  // pre_defined
    }
    body.u32(2);  // next_track_ID
    return full_box("mvhd", 0, 0, body.data());
}

[[nodiscard]] Bytes tkhd_box(std::uint64_t duration) {
    Out body;
    body.u32(0);
    body.u32(0);
    body.u32(1);  // track_ID
    body.u32(0);
    body.u32(static_cast<std::uint32_t>(duration));
    body.u32(0);
    body.u32(0);
    body.u16(0);       // layer
    body.u16(0);       // alternate_group
    body.u16(0x0100);  // volume
    body.u16(0);
    for (const auto v : kUnityMatrix) {
        body.u32(v);
    }
    body.u32(0);  // width
    body.u32(0);  // height
    return full_box("tkhd", 0, 0x000007, body.data());  // enabled, in movie, in preview
}

[[nodiscard]] Bytes mdhd_box(std::uint32_t timescale, std::uint64_t duration) {
    Out body;
    body.u32(0);
    body.u32(0);
    body.u32(timescale);
    body.u32(static_cast<std::uint32_t>(duration));
    body.u16(0x55C4);  // language "und": 'u'=0x15, 'n'=0x0E, 'd'=0x04 as 5-bit codes
    body.u16(0);
    return full_box("mdhd", 0, 0, body.data());
}

[[nodiscard]] Bytes hdlr_box(std::string_view name) {
    Out body;
    body.u32(0);
    body.fourcc("soun");
    body.u32(0);
    body.u32(0);
    body.u32(0);
    body.string(name);
    return full_box("hdlr", 0, 0, body.data());
}

[[nodiscard]] Bytes dinf_box() {
    const Bytes url = full_box("url ", 0, 0x000001, {});  // media data is in the same file
    Out dref;
    dref.u32(1);
    dref.bytes(url);
    return box("dinf", full_box("dref", 0, 0, dref.data()));
}

// IASampleEntry: AudioSampleEntry('iamf') with channelcount and samplerate 0, then the iacb box.
[[nodiscard]] Bytes sample_entry(std::span<const std::byte> config_obus) {
    Out body;
    body.u32(0);
    body.u16(0);  // reserved[6]
    body.u16(1);  // data_reference_index
    body.u32(0);
    body.u32(0);  // reserved[2]
    body.u16(0);  // channelcount: 0
    body.u16(0);  // samplesize
    body.u16(0);  // pre_defined
    body.u16(0);  // reserved
    body.u32(0);  // samplerate: 0, and no SamplingRateBox
    Out iacb;
    iacb.u8(1);  // configurationVersion
    iacb.leb128(static_cast<std::uint32_t>(config_obus.size()));
    iacb.bytes(config_obus);
    body.bytes(box("iacb", iacb.data()));
    return box("iamf", body.data());
}

[[nodiscard]] Bytes stsd_box(std::span<const std::byte> config_obus) {
    Out body;
    body.u32(1);
    body.bytes(sample_entry(config_obus));
    return full_box("stsd", 0, 0, body.data());
}

// Run-length stts for the sample durations.
[[nodiscard]] Bytes stts_box(std::span<const std::uint32_t> durations) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> runs;  // count, delta
    for (const std::uint32_t d : durations) {
        if (!runs.empty() && runs.back().second == d) {
            ++runs.back().first;
        } else {
            runs.emplace_back(1, d);
        }
    }
    Out body;
    body.u32(static_cast<std::uint32_t>(runs.size()));
    for (const auto& [count, delta] : runs) {
        body.u32(count);
        body.u32(delta);
    }
    return full_box("stts", 0, 0, body.data());
}

[[nodiscard]] Bytes stsc_box(bool empty) {
    Out body;
    if (empty) {
        body.u32(0);
    } else {
        body.u32(1);  // one sample per chunk: the simplest legal pairing with stco
        body.u32(1);
        body.u32(1);
        body.u32(1);
    }
    return full_box("stsc", 0, 0, body.data());
}

[[nodiscard]] Bytes stsz_box(std::span<const std::uint32_t> sizes) {
    Out body;
    body.u32(0);  // sample_size 0: each size is in the table
    body.u32(static_cast<std::uint32_t>(sizes.size()));
    for (const std::uint32_t s : sizes) {
        body.u32(s);
    }
    return full_box("stsz", 0, 0, body.data());
}

[[nodiscard]] Bytes chunk_offset_box(std::span<const std::uint64_t> offsets, bool wide) {
    Out body;
    body.u32(static_cast<std::uint32_t>(offsets.size()));
    for (const std::uint64_t o : offsets) {
        if (wide) {
            body.u64(o);
        } else {
            body.u32(static_cast<std::uint32_t>(o));
        }
    }
    return full_box(wide ? "co64" : "stco", 0, 0, body.data());
}

// stss: the 1-based numbers of the sync samples.
[[nodiscard]] Bytes stss_box(std::span<const std::uint32_t> sync_samples) {
    Out body;
    body.u32(static_cast<std::uint32_t>(sync_samples.size()));
    for (const std::uint32_t n : sync_samples) {
        body.u32(n);
    }
    return full_box("stss", 0, 0, body.data());
}

[[nodiscard]] Bytes elst_edts(const EditList& edit) {
    Out entries;
    entries.u32(1);  // entry_count
    entries.u32(static_cast<std::uint32_t>(edit.segment_duration));
    entries.u32(static_cast<std::uint32_t>(static_cast<std::int32_t>(edit.media_time)));
    entries.u16(1);  // media_rate_integer
    entries.u16(0);  // media_rate_fraction
    return box("edts", full_box("elst", 0, 0, entries.data()));
}

[[nodiscard]] std::uint32_t resolve_timescale(const Sequence& sequence, const IsobmffOptions& options) {
    if (options.timescale != 0) {
        return options.timescale;
    }
    if (!sequence.codec_configs.empty()) {
        if (const auto rate = detail::codec_sample_rate(sequence.codec_configs.front()); rate.has_value()) {
            return *rate;
        }
    }
    return 48000;
}

// 6.2.2: with Opus or AAC-LC every IA Sample belongs to a `roll` sample group whose roll_distance
// is the Codec Config's audio_roll_distance.
[[nodiscard]] std::optional<std::int16_t> roll_distance(const Sequence& sequence) {
    for (const CodecConfig& config : sequence.codec_configs) {
        if (config.codec_id == "Opus" || config.codec_id == "mp4a") {
            return config.audio_roll_distance;
        }
    }
    return std::nullopt;
}

// SampleGroupDescriptionBox (version 1, so a default_length): one AudioRollRecoveryEntry.
[[nodiscard]] Bytes roll_description_box(std::int16_t distance) {
    Out body;
    body.fourcc("roll");
    body.u32(2);  // default_length: the size of an AudioRollRecoveryEntry
    body.u32(1);  // entry_count
    body.u16(static_cast<std::uint16_t>(distance));
    return full_box("sgpd", 1, 0, body.data());
}

// SampleToGroupBox: all `samples` samples in group description 1.
[[nodiscard]] Bytes roll_samples_box(std::uint32_t samples) {
    Out body;
    body.fourcc("roll");
    body.u32(samples == 0 ? 0 : 1);  // entry_count
    if (samples != 0) {
        body.u32(samples);
        body.u32(1);  // group_description_index
    }
    return full_box("sbgp", 0, 0, body.data());
}

// The `mdat` header: a 32-bit size, or the 64-bit largesize form (size 1).
[[nodiscard]] Bytes mdat_header(std::uint64_t payload_bytes, bool large) {
    Out out;
    if (large) {
        out.u32(1);
        out.fourcc("mdat");
        out.u64(16 + payload_bytes);
    } else {
        out.u32(static_cast<std::uint32_t>(8 + payload_bytes));
        out.fourcc("mdat");
    }
    return out.take();
}

[[nodiscard]] bool needs_large_mdat(std::uint64_t payload_bytes, bool requested) {
    return requested || payload_bytes + 8 > 0xFFFFFFF0ULL;
}

[[nodiscard]] std::uint32_t frame_samples(const Sequence& sequence) {
    return sequence.codec_configs.empty() ? 0 : sequence.codec_configs.front().num_samples_per_frame;
}

// The duration of the IA Sample for `unit`: the frame length less the samples trimmed from the end.
[[nodiscard]] std::uint32_t sample_duration(const TemporalUnit& unit, std::uint32_t frame_length) {
    std::uint32_t trim_end = 0;
    for (const AudioFrame& frame : unit.audio_frames) {
        trim_end = std::max(trim_end, frame.num_samples_to_trim_at_end);
    }
    return trim_end >= frame_length ? 0 : frame_length - trim_end;
}

[[nodiscard]] std::uint32_t trim_at_start(const TemporalUnit& unit) {
    std::uint32_t trim = 0;
    for (const AudioFrame& frame : unit.audio_frames) {
        trim = std::max(trim, frame.num_samples_to_trim_at_start);
    }
    return trim;
}

[[nodiscard]] Bytes track_box(const Bytes& stbl, std::uint32_t timescale, std::uint64_t duration,
                              std::string_view writing_app, const std::optional<EditList>& edit) {
    Out minf;
    {
        Out smhd;
        smhd.u16(0);  // balance
        smhd.u16(0);
        minf.bytes(full_box("smhd", 0, 0, smhd.data()));
    }
    minf.bytes(dinf_box());
    minf.bytes(stbl);

    Out mdia;
    mdia.bytes(mdhd_box(timescale, duration));
    mdia.bytes(hdlr_box(writing_app));
    mdia.bytes(box("minf", minf.data()));

    Out trak;
    trak.bytes(tkhd_box(edit.has_value() ? edit->segment_duration : duration));
    if (edit.has_value()) {
        trak.bytes(elst_edts(*edit));
    }
    trak.bytes(box("mdia", mdia.data()));
    return box("trak", trak.data());
}

}  // namespace

std::expected<Bytes, Error> write_isobmff(const Sequence& sequence, const IsobmffOptions& options) {
    auto config_obus = write_descriptors(sequence);
    if (!config_obus.has_value()) {
        return std::unexpected(config_obus.error());
    }
    const std::uint32_t frame_length = frame_samples(sequence);
    const auto index = detail::index_parameters(sequence);

    std::vector<Bytes> samples;
    std::vector<std::uint32_t> sizes;
    std::vector<std::uint32_t> durations;
    std::vector<std::uint32_t> sync_samples;
    bool any_non_sync = false;
    std::uint64_t total = 0;
    std::uint64_t start_trim = 0;
    std::uint64_t end_trim = 0;
    samples.reserve(sequence.temporal_units.size());
    for (std::size_t i = 0; i < sequence.temporal_units.size(); ++i) {
        const TemporalUnit& unit = sequence.temporal_units[i];
        auto bytes = detail::write_unit_obus(index, unit, false);
        if (!bytes.has_value()) {
            return std::unexpected(bytes.error());
        }
        sizes.push_back(static_cast<std::uint32_t>(bytes->size()));
        const std::uint32_t duration = sample_duration(unit, frame_length);
        durations.push_back(duration);
        total += duration;
        start_trim += trim_at_start(unit);
        for (const AudioFrame& frame : unit.audio_frames) {
            if (i + 1 == sequence.temporal_units.size()) {
                end_trim = std::max<std::uint64_t>(end_trim, frame.num_samples_to_trim_at_end);
            }
        }
        if (unit.is_not_key_frame) {
            any_non_sync = true;
        } else {
            sync_samples.push_back(static_cast<std::uint32_t>(i + 1));
        }
        samples.push_back(std::move(*bytes));
    }

    const std::uint32_t timescale = resolve_timescale(sequence, options);
    std::optional<EditList> edit;
    if (start_trim != 0 || end_trim != 0) {
        edit = EditList{total >= start_trim ? total - start_trim : 0, static_cast<std::int64_t>(start_trim)};
    }

    const Bytes ftyp = ftyp_box();
    const auto build_moov = [&](std::span<const std::uint64_t> offsets, bool wide) {
        Out stbl;
        stbl.bytes(stsd_box(*config_obus));
        stbl.bytes(stts_box(durations));
        stbl.bytes(stsc_box(samples.empty()));
        stbl.bytes(stsz_box(sizes));
        stbl.bytes(chunk_offset_box(offsets, wide));
        if (any_non_sync) {
            stbl.bytes(stss_box(sync_samples));
        }
        if (const auto roll = roll_distance(sequence); roll.has_value()) {
            stbl.bytes(roll_description_box(*roll));
            stbl.bytes(roll_samples_box(static_cast<std::uint32_t>(samples.size())));
        }
        Out moov;
        moov.bytes(mvhd_box(timescale, edit.has_value() ? edit->segment_duration : total));
        moov.bytes(track_box(box("stbl", stbl.data()), timescale, total, options.writing_app, edit));
        return box("moov", moov.data());
    };

    // stco offsets are absolute file positions, which depend on moov's size. Box sizes do not
    // depend on the offset values, so moov is built once with placeholders to measure it.
    std::uint64_t payload_bytes = 0;
    for (const auto& sample : samples) {
        payload_bytes += sample.size();
    }
    const bool large = needs_large_mdat(payload_bytes, options.large_mdat);
    const std::uint64_t header_bytes = large ? 16 : 8;
    std::vector<std::uint64_t> offsets(samples.size(), 0);
    bool wide = false;
    Bytes moov = build_moov(offsets, wide);
    for (int pass = 0; pass < 2; ++pass) {
        std::uint64_t cursor = ftyp.size() + moov.size() + header_bytes;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            offsets[i] = cursor;
            cursor += samples[i].size();
        }
        const bool needs_wide = !offsets.empty() && offsets.back() > 0xFFFFFFFFULL;
        if (needs_wide != wide) {
            wide = needs_wide;
            moov = build_moov(offsets, wide);
            continue;
        }
        moov = build_moov(offsets, wide);
        break;
    }

    Bytes file;
    // The sum is 64-bit; a vector on a 32-bit target (WebAssembly) cannot hold more than
    // max_size() whatever the file says, and the reservation is only a hint.
    const std::uint64_t file_bytes = ftyp.size() + moov.size() + header_bytes + payload_bytes;
    file.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(file_bytes, file.max_size())));
    append(file, ftyp);
    append(file, moov);
    append(file, mdat_header(payload_bytes, large));
    for (const auto& sample : samples) {
        append(file, sample);
    }
    return file;
}

// --- Fragmented writer -------------------------------------------------------------------------

std::expected<FragmentedWriter, Error> FragmentedWriter::create(const Sequence& descriptors,
                                                                 const IsobmffOptions& options) {
    auto config_obus = write_descriptors(descriptors);
    if (!config_obus.has_value()) {
        return std::unexpected(config_obus.error());
    }
    FragmentedWriter writer;
    writer.descriptors_ = descriptors;
    writer.descriptors_.temporal_units.clear();
    writer.default_sample_duration_ = frame_samples(descriptors);
    writer.large_mdat_ = options.large_mdat;
    const std::uint32_t timescale = resolve_timescale(descriptors, options);

    Out stbl;
    stbl.bytes(stsd_box(*config_obus));
    stbl.bytes(stts_box({}));
    stbl.bytes(stsc_box(true));
    stbl.bytes(stsz_box({}));
    stbl.bytes(chunk_offset_box({}, false));
    if (const auto roll = roll_distance(descriptors); roll.has_value()) {
        stbl.bytes(roll_description_box(*roll));  // each fragment's traf maps its samples to it
    }

    Out trex;
    trex.u32(1);  // track_ID
    trex.u32(1);  // default_sample_description_index
    trex.u32(writer.default_sample_duration_);
    trex.u32(0);  // default_sample_size
    trex.u32(0);  // default_sample_flags
    Out mvex;
    mvex.bytes(full_box("trex", 0, 0, trex.data()));

    Out moov;
    moov.bytes(mvhd_box(timescale, 0));
    moov.bytes(track_box(box("stbl", stbl.data()), timescale, 0, options.writing_app, std::nullopt));
    moov.bytes(box("mvex", mvex.data()));

    writer.initialization_segment_ = ftyp_box();
    append(writer.initialization_segment_, box("moov", moov.data()));
    return writer;
}

std::expected<Bytes, Error> FragmentedWriter::fragment(std::span<const TemporalUnit> units) {
    if (units.empty()) {
        return std::unexpected(Error::kInvalidArgument);
    }
    const auto index = detail::index_parameters(descriptors_);
    std::vector<Bytes> samples;
    std::vector<std::uint32_t> durations;
    std::vector<std::uint32_t> flags;
    std::uint64_t duration_total = 0;
    for (const TemporalUnit& unit : units) {
        auto bytes = detail::write_unit_obus(index, unit, false);
        if (!bytes.has_value()) {
            return std::unexpected(bytes.error());
        }
        samples.push_back(std::move(*bytes));
        const std::uint32_t duration = sample_duration(unit, default_sample_duration_);
        durations.push_back(duration);
        duration_total += duration;
        flags.push_back(unit.is_not_key_frame ? 0x00010000U : 0U);  // sample_is_non_sync_sample
    }

    const auto build_moof = [&](std::uint32_t data_offset) {
        Out mfhd;
        mfhd.u32(sequence_number_);

        Out tfhd;
        tfhd.u32(1);  // track_ID
        // 0x020000: default-base-is-moof, so trun's data_offset counts from the start of moof.
        const Bytes tfhd_box = full_box("tfhd", 0, 0x020000, tfhd.data());

        Out tfdt;
        tfdt.u64(decode_time_);
        const Bytes tfdt_box = full_box("tfdt", 1, 0, tfdt.data());

        // trun flags: data-offset-present 0x1, sample-duration 0x100, sample-size 0x200, sample-flags 0x400.
        Out trun;
        trun.u32(static_cast<std::uint32_t>(samples.size()));
        trun.u32(data_offset);
        for (std::size_t i = 0; i < samples.size(); ++i) {
            trun.u32(durations[i]);
            trun.u32(static_cast<std::uint32_t>(samples[i].size()));
            trun.u32(flags[i]);
        }
        const Bytes trun_box = full_box("trun", 0, 0x000701, trun.data());

        Out traf;
        traf.bytes(tfhd_box);
        traf.bytes(tfdt_box);
        traf.bytes(trun_box);
        if (roll_distance(descriptors_).has_value()) {
            traf.bytes(roll_samples_box(static_cast<std::uint32_t>(samples.size())));
        }
        Out moof;
        moof.bytes(full_box("mfhd", 0, 0, mfhd.data()));
        moof.bytes(box("traf", traf.data()));
        return box("moof", moof.data());
    };

    std::uint64_t payload_bytes = 0;
    for (const auto& sample : samples) {
        payload_bytes += sample.size();
    }
    const bool large = needs_large_mdat(payload_bytes, large_mdat_);
    const Bytes measured = build_moof(0);
    const Bytes moof = build_moof(static_cast<std::uint32_t>(measured.size() + (large ? 16 : 8)));

    Bytes out = moof;
    append(out, mdat_header(payload_bytes, large));
    for (const auto& sample : samples) {
        append(out, sample);
    }
    ++sequence_number_;
    decode_time_ += duration_total;
    return out;
}

// --- Reading -----------------------------------------------------------------------------------

namespace {

struct BoxView {
    std::string type;
    std::size_t start = 0;   // the box's first byte (its size field)
    std::size_t body = 0;    // the first byte after the header
    std::size_t end = 0;     // one past the box's last byte
};

[[nodiscard]] std::string fourcc_at(std::span<const std::byte> data, std::size_t pos) {
    std::string s(4, '\0');
    for (std::size_t i = 0; i < 4; ++i) {
        s[i] = static_cast<char>(std::to_integer<std::uint8_t>(data[pos + i]));
    }
    return s;
}

[[nodiscard]] std::uint32_t be32(std::span<const std::byte> data, std::size_t pos) {
    return (std::to_integer<std::uint32_t>(data[pos]) << 24) | (std::to_integer<std::uint32_t>(data[pos + 1]) << 16) |
           (std::to_integer<std::uint32_t>(data[pos + 2]) << 8) | std::to_integer<std::uint32_t>(data[pos + 3]);
}

[[nodiscard]] std::uint64_t be64(std::span<const std::byte> data, std::size_t pos) {
    return (static_cast<std::uint64_t>(be32(data, pos)) << 32) | be32(data, pos + 4);
}

// The boxes between [begin, end): size 0 runs to `end`, size 1 is followed by a 64-bit size.
[[nodiscard]] std::expected<std::vector<BoxView>, Error> list_boxes(std::span<const std::byte> data, std::size_t begin,
                                                                    std::size_t end) {
    std::vector<BoxView> boxes;
    std::size_t pos = begin;
    while (pos < end) {
        if (end - pos < 8) {
            return std::unexpected(Error::kBadBox);
        }
        std::uint64_t size = be32(data, pos);
        BoxView view;
        view.type = fourcc_at(data, pos + 4);
        view.start = pos;
        view.body = pos + 8;
        if (size == 1) {
            if (end - pos < 16) {
                return std::unexpected(Error::kBadBox);
            }
            size = be64(data, pos + 8);
            view.body = pos + 16;
        } else if (size == 0) {
            size = end - pos;
        }
        if (size < view.body - pos || size > end - pos) {
            return std::unexpected(Error::kBadBox);
        }
        view.end = pos + static_cast<std::size_t>(size);
        boxes.push_back(std::move(view));
        pos = boxes.back().end;
    }
    return boxes;
}

[[nodiscard]] const BoxView* find_box(const std::vector<BoxView>& boxes, std::string_view type) {
    for (const auto& b : boxes) {
        if (b.type == type) {
            return &b;
        }
    }
    return nullptr;
}

struct SampleRange {
    std::uint64_t offset = 0;
    std::uint32_t size = 0;
    std::uint32_t duration = 0;
    bool non_sync = false;
    std::uint32_t protection = cenc::TrackDecryptor::kClear;  // what `decryptor` gave it
};

struct TrackTables {
    Bytes config_obus;
    std::uint32_t track_id = 0;
    std::uint32_t timescale = 0;
    std::uint64_t media_duration = 0;
    std::optional<EditList> edit;
    std::vector<SampleRange> samples;
    std::uint64_t sample_bytes = 0;  // of all of `samples`
    std::uint32_t trex_duration = 0;
    std::uint32_t trex_size = 0;
    std::uint32_t trex_flags = 0;
    std::uint32_t trex_description = 1;
    // The stsd's entries, and for a track that has a protected one, the protection of its samples
    // (Common Encryption, ISO/IEC 23001-7). `track_boxes` and the two after it are what the stbl
    // says of the samples in it: their protection boxes, their entries and where the chunks start.
    std::vector<cenc::EntryEncryption> entries;
    bool has_clear_entry = false;  // of the IA ones
    std::optional<cenc::TrackDecryptor> decryptor;
    cenc::ScopeBoxes track_boxes;
    std::vector<std::uint32_t> descriptions;
    std::vector<std::size_t> chunk_starts;
};

[[nodiscard]] Error error_of(cenc::Status status) {
    switch (status) {
        case cenc::Status::kOk:
        case cenc::Status::kMalformed:
            return Error::kBadBox;
        case cenc::Status::kUnsupported:
        case cenc::Status::kLimit:
            return Error::kUnsupported;
        case cenc::Status::kMissingKey:
            return Error::kMissingKey;
    }
    return Error::kUnsupported;
}

// Whether a track is refused for its protection, and not because it is damaged.
[[nodiscard]] bool is_refusal(Error error) {
    return error == Error::kProtected || error == Error::kMissingKey || error == Error::kWrongKey ||
           error == Error::kUnsupported;
}

// Gives the protection boxes among `boxes` to `scope`.
void take_protection_boxes(std::span<const std::byte> data, const std::vector<BoxView>& boxes,
                           cenc::ScopeBoxes& scope) {
    for (const BoxView& box : boxes) {
        const std::uint32_t type = be32(data, box.start + 4);
        if (cenc::ScopeBoxes::wants(type)) {
            scope.take(type, data.subspan(box.body, box.end - box.body));
        }
    }
}

// Settles how the samples from `first` on are protected, once their scope's boxes are read. The
// auxiliary information can be anywhere in the file, which is all here.
[[nodiscard]] std::expected<void, Error> resolve_protection(
    std::span<const std::byte> data, TrackTables& tables, std::size_t first,
    const cenc::ScopeBoxes& boxes, const cenc::TrackDecryptor::ScopeSamples& scope,
    bool whole_track) {
    std::vector<std::uint32_t> records(tables.samples.size() - first);
    cenc::TrackDecryptor& decryptor = *tables.decryptor;
    const cenc::Status status = whole_track ? decryptor.add_track(boxes, scope, records)
                                            : decryptor.add_fragment(boxes, scope, records);
    if (status != cenc::Status::kOk) {
        return std::unexpected(error_of(status));
    }
    while (const cenc::TrackDecryptor::Fetch* fetch = decryptor.next_fetch()) {
        if (fetch->offset > data.size() || fetch->bytes > data.size() - fetch->offset) {
            return std::unexpected(Error::kBadBox);
        }
        decryptor.fetched(data.subspan(static_cast<std::size_t>(fetch->offset), fetch->bytes));
    }
    for (std::size_t i = 0; i < records.size(); ++i) {
        tables.samples[first + i].protection = records[i];
    }
    return {};
}

// Adds a sample that lies inside the file. A track's samples together are no larger than the file,
// so a table of a few bytes that states a huge number of them, or many that name the same bytes,
// cannot take more memory than the file accounts for.
[[nodiscard]] bool add_sample(std::span<const std::byte> data, TrackTables& tables,
                              const SampleRange& sample) {
    if (sample.offset > data.size() || sample.size > data.size() - sample.offset ||
        sample.size > data.size() - tables.sample_bytes) {
        return false;
    }
    tables.sample_bytes += sample.size;
    tables.samples.push_back(sample);
    return true;
}

// A FullBox's version and flags, and the body offset after them.
struct FullHeader {
    std::uint8_t version = 0;
    std::uint32_t flags = 0;
    std::size_t body = 0;
};

[[nodiscard]] std::expected<FullHeader, Error> full_header(std::span<const std::byte> data, const BoxView& b) {
    if (b.end - b.body < 4) {
        return std::unexpected(Error::kBadBox);
    }
    return FullHeader{std::to_integer<std::uint8_t>(data[b.body]),
                      be32(data, b.body) & 0x00FFFFFFU, b.body + 4};
}

// 6.3: a protected IA track keeps its sample entry's original format ("iamf") in the frma box of
// the sinf box of an `enca` entry. What the sinf says of the encryption, for such an entry.
[[nodiscard]] std::expected<std::optional<cenc::EntryEncryption>, Error> read_protected_iamf_entry(
    std::span<const std::byte> data, const std::vector<BoxView>& children) {
    const BoxView* sinf = find_box(children, "sinf");
    if (sinf == nullptr) {
        return std::nullopt;
    }
    auto protection = list_boxes(data, sinf->body, sinf->end);
    if (!protection.has_value()) {
        return std::unexpected(protection.error());
    }
    const BoxView* frma = find_box(*protection, "frma");
    if (frma == nullptr || frma->end - frma->body < 4 || fourcc_at(data, frma->body) != "iamf") {
        return std::nullopt;
    }
    cenc::EntryEncryption encryption{.is_protected = true, .defaults = cenc::read_tenc({})};
    if (const BoxView* schm = find_box(*protection, "schm");
        schm != nullptr && schm->end - schm->body >= 12) {
        encryption.scheme = cenc::scheme_of(fourcc_at(data, schm->body + 4));
    }
    if (const BoxView* schi = find_box(*protection, "schi"); schi != nullptr) {
        auto information = list_boxes(data, schi->body, schi->end);
        if (!information.has_value()) {
            return std::unexpected(information.error());
        }
        if (const BoxView* tenc = find_box(*information, "tenc"); tenc != nullptr) {
            encryption.defaults = cenc::read_tenc(data.subspan(tenc->body, tenc->end - tenc->body));
        }
    }
    return encryption;
}

[[nodiscard]] std::expected<Bytes, Error> read_iacb(std::span<const std::byte> data,
                                                    const std::vector<BoxView>& children) {
    const BoxView* iacb = find_box(children, "iacb");
    if (iacb == nullptr) {
        return std::unexpected(Error::kNotIamf);
    }
    Cursor in(data.subspan(iacb->body, iacb->end - iacb->body));
    auto version = in.u8();
    auto size = in.leb128();
    if (!version.has_value() || !size.has_value()) {
        return std::unexpected(Error::kBadBox);
    }
    if (*version != 1) {
        return std::unexpected(Error::kNotIamf);  // a configurationVersion this reader ignores
    }
    auto bytes = in.bytes(*size);
    if (!bytes.has_value()) {
        return std::unexpected(Error::kBadBox);
    }
    return Bytes(bytes->begin(), bytes->end());
}

// The entries of the stsd. The first IA one gives the Descriptor OBUs; a track that is clear at
// first and then protected has two with the same.
[[nodiscard]] std::expected<void, Error> read_sample_entries(std::span<const std::byte> data,
                                                             const BoxView& stsd,
                                                             TrackTables& tables, bool& is_iamf) {
    constexpr std::size_t kAudioSampleEntryBytes = 28;
    auto header = full_header(data, stsd);
    if (!header.has_value() || stsd.end - header->body < 4) {
        return std::unexpected(Error::kBadBox);
    }
    auto entries = list_boxes(data, header->body + 4, stsd.end);
    if (!entries.has_value()) {
        return std::unexpected(entries.error());
    }
    for (const BoxView& entry : *entries) {
        tables.entries.emplace_back();
        const bool is_protected = entry.type == "enca";
        if (entry.type != "iamf" && !is_protected) {
            continue;
        }
        if (entry.end - entry.body < kAudioSampleEntryBytes) {
            if (is_protected) {
                continue;
            }
            return std::unexpected(Error::kBadBox);
        }
        auto children = list_boxes(data, entry.body + kAudioSampleEntryBytes, entry.end);
        if (!children.has_value()) {
            return std::unexpected(children.error());
        }
        if (is_protected) {
            auto encryption = read_protected_iamf_entry(data, *children);
            if (!encryption.has_value()) {
                return std::unexpected(encryption.error());
            }
            if (!encryption->has_value()) {
                continue;  // another codec's
            }
            tables.entries.back() = **encryption;
        }
        tables.has_clear_entry = tables.has_clear_entry || !is_protected;
        is_iamf = true;
        // A protected entry without its Descriptor OBUs still says that the track is protected.
        if (tables.config_obus.empty() &&
            (!is_protected || find_box(*children, "iacb") != nullptr)) {
            auto config = read_iacb(data, *children);
            if (!config.has_value()) {
                return std::unexpected(config.error());
            }
            tables.config_obus = std::move(*config);
        }
    }
    return {};
}

// The sample tables of a trak into byte ranges.
[[nodiscard]] std::expected<void, Error> read_stbl(std::span<const std::byte> data, const BoxView& stbl,
                                                   TrackTables& tables, bool& is_iamf) {
    auto children = list_boxes(data, stbl.body, stbl.end);
    if (!children.has_value()) {
        return std::unexpected(children.error());
    }
    if (const BoxView* stsd = find_box(*children, "stsd"); stsd != nullptr) {
        if (auto status = read_sample_entries(data, *stsd, tables, is_iamf); !status.has_value()) {
            return std::unexpected(status.error());
        }
    }
    if (!is_iamf) {
        return {};
    }

    std::vector<std::uint32_t> sizes;
    if (const BoxView* stsz = find_box(*children, "stsz"); stsz != nullptr) {
        auto header = full_header(data, *stsz);
        if (!header.has_value() || stsz->end - header->body < 8) {
            return std::unexpected(Error::kBadBox);
        }
        const std::uint32_t fixed = be32(data, header->body);
        const std::uint32_t count = be32(data, header->body + 4);
        if (fixed == 0 ? static_cast<std::uint64_t>(count) * 4 > stsz->end - header->body - 8
                       : static_cast<std::uint64_t>(count) * fixed > data.size()) {
            return std::unexpected(Error::kBadBox);
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            sizes.push_back(fixed != 0 ? fixed : be32(data, header->body + 8 + static_cast<std::size_t>(i) * 4));
        }
    }

    std::vector<std::uint32_t> durations;
    if (const BoxView* stts = find_box(*children, "stts"); stts != nullptr) {
        auto header = full_header(data, *stts);
        if (!header.has_value() || stts->end - header->body < 4) {
            return std::unexpected(Error::kBadBox);
        }
        const std::uint32_t entries = be32(data, header->body);
        if (static_cast<std::uint64_t>(entries) * 8 > stts->end - header->body - 4) {
            return std::unexpected(Error::kBadBox);
        }
        for (std::uint32_t i = 0; i < entries; ++i) {
            const std::size_t at = header->body + 4 + static_cast<std::size_t>(i) * 8;
            const std::uint32_t count = be32(data, at);
            const std::uint32_t delta = be32(data, at + 4);
            for (std::uint32_t j = 0; j < count && durations.size() < sizes.size(); ++j) {
                durations.push_back(delta);
            }
        }
    }

    std::vector<std::uint64_t> chunk_offsets;
    for (const char* type : {"stco", "co64"}) {
        const BoxView* offsets = find_box(*children, type);
        if (offsets == nullptr) {
            continue;
        }
        auto header = full_header(data, *offsets);
        const std::size_t width = std::string_view(type) == "co64" ? 8 : 4;
        if (!header.has_value() || offsets->end - header->body < 4) {
            return std::unexpected(Error::kBadBox);
        }
        const std::uint32_t count = be32(data, header->body);
        if (static_cast<std::uint64_t>(count) * width > offsets->end - header->body - 4) {
            return std::unexpected(Error::kBadBox);
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::size_t at = header->body + 4 + static_cast<std::size_t>(i) * width;
            chunk_offsets.push_back(width == 8 ? be64(data, at) : be32(data, at));
        }
    }

    struct StscEntry {
        std::uint32_t first_chunk;
        std::uint32_t samples_per_chunk;
        std::uint32_t description;
    };
    std::vector<StscEntry> stsc_entries;
    if (const BoxView* stsc = find_box(*children, "stsc"); stsc != nullptr) {
        auto header = full_header(data, *stsc);
        if (!header.has_value() || stsc->end - header->body < 4) {
            return std::unexpected(Error::kBadBox);
        }
        const std::uint32_t entries = be32(data, header->body);
        if (static_cast<std::uint64_t>(entries) * 12 > stsc->end - header->body - 4) {
            return std::unexpected(Error::kBadBox);
        }
        for (std::uint32_t i = 0; i < entries; ++i) {
            const std::size_t at = header->body + 4 + static_cast<std::size_t>(i) * 12;
            stsc_entries.push_back({be32(data, at), be32(data, at + 4), be32(data, at + 8)});
        }
    }

    std::vector<bool> sync(sizes.size(), true);
    if (const BoxView* stss = find_box(*children, "stss"); stss != nullptr) {
        auto header = full_header(data, *stss);
        if (!header.has_value() || stss->end - header->body < 4) {
            return std::unexpected(Error::kBadBox);
        }
        const std::uint32_t entries = be32(data, header->body);
        if (static_cast<std::uint64_t>(entries) * 4 > stss->end - header->body - 4) {
            return std::unexpected(Error::kBadBox);
        }
        std::fill(sync.begin(), sync.end(), false);
        for (std::uint32_t i = 0; i < entries; ++i) {
            const std::uint32_t n = be32(data, header->body + 4 + static_cast<std::size_t>(i) * 4);
            if (n >= 1 && n <= sync.size()) {
                sync[n - 1] = true;
            }
        }
    }

    // Chunk layout: stsc says how many samples each run of chunks holds.
    std::size_t sample = 0;
    for (std::size_t chunk = 0; chunk < chunk_offsets.size() && sample < sizes.size(); ++chunk) {
        std::uint32_t per_chunk = 1;
        std::uint32_t description = 1;
        for (const auto& entry : stsc_entries) {
            if (entry.first_chunk <= chunk + 1) {
                per_chunk = entry.samples_per_chunk;
                description = entry.description;
            }
        }
        tables.chunk_starts.push_back(sample);
        std::uint64_t offset = chunk_offsets[chunk];
        for (std::uint32_t j = 0; j < per_chunk && sample < sizes.size(); ++j, ++sample) {
            if (!add_sample(data, tables,
                            {offset, sizes[sample],
                             sample < durations.size() ? durations[sample] : 0, !sync[sample]})) {
                return std::unexpected(Error::kBadBox);
            }
            tables.descriptions.push_back(description);
            offset += sizes[sample];
        }
    }
    take_protection_boxes(data, *children, tables.track_boxes);
    return {};
}

[[nodiscard]] std::expected<void, Error> read_trak(std::span<const std::byte> data, const BoxView& trak,
                                                   TrackTables& tables, bool& is_iamf) {
    auto children = list_boxes(data, trak.body, trak.end);
    if (!children.has_value()) {
        return std::unexpected(children.error());
    }
    const BoxView* mdia = find_box(*children, "mdia");
    if (mdia == nullptr) {
        return {};
    }
    auto media = list_boxes(data, mdia->body, mdia->end);
    if (!media.has_value()) {
        return std::unexpected(media.error());
    }
    const BoxView* minf = find_box(*media, "minf");
    if (minf == nullptr) {
        return {};
    }
    auto minf_children = list_boxes(data, minf->body, minf->end);
    if (!minf_children.has_value()) {
        return std::unexpected(minf_children.error());
    }
    const BoxView* stbl = find_box(*minf_children, "stbl");
    if (stbl == nullptr) {
        return {};
    }
    TrackTables local;
    bool local_iamf = false;
    if (auto status = read_stbl(data, *stbl, local, local_iamf); !status.has_value()) {
        return std::unexpected(status.error());
    }
    if (!local_iamf) {
        return {};
    }
    is_iamf = true;
    tables = std::move(local);
    take_protection_boxes(data, *children, tables.track_boxes);  // GPAC puts a senc here

    if (const BoxView* tkhd = find_box(*children, "tkhd"); tkhd != nullptr) {
        auto header = full_header(data, *tkhd);
        if (!header.has_value()) {
            return std::unexpected(header.error());
        }
        // creation and modification times are 4 bytes each in version 0 and 8 in version 1.
        const std::size_t id_at = header->body + (header->version == 1 ? 16 : 8);
        if (tkhd->end < id_at + 4) {
            return std::unexpected(Error::kBadBox);
        }
        tables.track_id = be32(data, id_at);
    }

    if (const BoxView* mdhd = find_box(*media, "mdhd"); mdhd != nullptr) {
        auto header = full_header(data, *mdhd);
        if (!header.has_value()) {
            return std::unexpected(header.error());
        }
        // creation and modification times are 4 bytes each in version 0 and 8 in version 1.
        const std::size_t timescale_at = header->body + (header->version == 1 ? 16 : 8);
        const std::size_t duration_at = timescale_at + 4;
        if (mdhd->end < duration_at + (header->version == 1 ? 8 : 4)) {
            return std::unexpected(Error::kBadBox);
        }
        tables.timescale = be32(data, timescale_at);
        tables.media_duration = header->version == 1 ? be64(data, duration_at) : be32(data, duration_at);
    }
    if (const BoxView* edts = find_box(*children, "edts"); edts != nullptr) {
        auto edit_children = list_boxes(data, edts->body, edts->end);
        if (!edit_children.has_value()) {
            return std::unexpected(edit_children.error());
        }
        if (const BoxView* elst = find_box(*edit_children, "elst"); elst != nullptr) {
            auto header = full_header(data, *elst);
            if (!header.has_value() || elst->end - header->body < 4) {
                return std::unexpected(Error::kBadBox);
            }
            const std::uint32_t entries = be32(data, header->body);
            const std::size_t entry_size = header->version == 1 ? 20 : 12;
            if (entries >= 1 && elst->end - header->body - 4 >= entry_size) {
                const std::size_t at = header->body + 4;
                EditList edit;
                if (header->version == 1) {
                    edit.segment_duration = be64(data, at);
                    edit.media_time = static_cast<std::int64_t>(be64(data, at + 8));
                } else {
                    edit.segment_duration = be32(data, at);
                    edit.media_time = static_cast<std::int32_t>(be32(data, at + 4));
                }
                tables.edit = edit;
            }
        }
    }
    return {};
}

// One movie fragment's samples for the IA track, appended to `tables.samples`.
[[nodiscard]] std::expected<void, Error> read_moof(std::span<const std::byte> data, const BoxView& moof,
                                                   TrackTables& tables) {
    auto children = list_boxes(data, moof.body, moof.end);
    if (!children.has_value()) {
        return std::unexpected(children.error());
    }
    for (const BoxView& traf : *children) {
        if (traf.type != "traf") {
            continue;
        }
        auto parts = list_boxes(data, traf.body, traf.end);
        if (!parts.has_value()) {
            return std::unexpected(parts.error());
        }
        if (const BoxView* tfhd = find_box(*parts, "tfhd"); tfhd != nullptr && tables.track_id != 0) {
            auto header = full_header(data, *tfhd);
            if (!header.has_value() || tfhd->end - header->body < 4) {
                return std::unexpected(Error::kBadBox);
            }
            if (be32(data, header->body) != tables.track_id) {
                continue;  // another track's fragment
            }
        }
        std::uint64_t base = moof.start;
        std::uint32_t default_duration = tables.trex_duration;
        std::uint32_t default_size = tables.trex_size;
        std::uint32_t default_flags = tables.trex_flags;
        std::uint32_t description = tables.trex_description;
        if (const BoxView* tfhd = find_box(*parts, "tfhd"); tfhd != nullptr) {
            auto header = full_header(data, *tfhd);
            if (!header.has_value() || tfhd->end - header->body < 4) {
                return std::unexpected(Error::kBadBox);
            }
            std::size_t at = header->body + 4;  // after track_ID
            const auto take = [&](std::size_t width) -> std::expected<std::uint64_t, Error> {
                if (tfhd->end - at < width) {
                    return std::unexpected(Error::kBadBox);
                }
                const std::uint64_t v = width == 8 ? be64(data, at) : be32(data, at);
                at += width;
                return v;
            };
            if ((header->flags & 0x01U) != 0) {
                auto v = take(8);
                if (!v.has_value()) {
                    return std::unexpected(v.error());
                }
                base = *v;
            }
            if ((header->flags & 0x02U) != 0) {
                auto v = take(4);
                if (!v.has_value()) {
                    return std::unexpected(v.error());
                }
                description = static_cast<std::uint32_t>(*v);
            }
            if ((header->flags & 0x08U) != 0) {
                auto v = take(4);
                if (!v.has_value()) {
                    return std::unexpected(v.error());
                }
                default_duration = static_cast<std::uint32_t>(*v);
            }
            if ((header->flags & 0x10U) != 0) {
                auto v = take(4);
                if (!v.has_value()) {
                    return std::unexpected(v.error());
                }
                default_size = static_cast<std::uint32_t>(*v);
            }
            if ((header->flags & 0x20U) != 0) {
                auto v = take(4);
                if (!v.has_value()) {
                    return std::unexpected(v.error());
                }
                default_flags = static_cast<std::uint32_t>(*v);
            }
        }
        const std::size_t first_sample = tables.samples.size();
        std::vector<std::size_t> run_starts;
        std::uint64_t next_offset = base;
        for (const BoxView& trun : *parts) {
            if (trun.type != "trun") {
                continue;
            }
            auto header = full_header(data, trun);
            if (!header.has_value() || trun.end - header->body < 4) {
                return std::unexpected(Error::kBadBox);
            }
            run_starts.push_back(tables.samples.size() - first_sample);
            const std::uint32_t count = be32(data, header->body);
            std::size_t at = header->body + 4;
            const auto need = [&](std::size_t width) { return trun.end - at >= width; };
            if ((header->flags & 0x001U) != 0) {
                if (!need(4)) {
                    return std::unexpected(Error::kBadBox);
                }
                next_offset = static_cast<std::uint64_t>(static_cast<std::int64_t>(base) +
                                                        static_cast<std::int32_t>(be32(data, at)));
                at += 4;
            }
            std::optional<std::uint32_t> first_flags;
            if ((header->flags & 0x004U) != 0) {
                if (!need(4)) {
                    return std::unexpected(Error::kBadBox);
                }
                first_flags = be32(data, at);
                at += 4;
            }
            // A Temporal Unit is never empty, and nothing else would limit a count of empty
            // samples.
            if (count != 0 && (header->flags & 0x200U) == 0 && default_size == 0) {
                return std::unexpected(Error::kBadBox);
            }
            for (std::uint32_t i = 0; i < count; ++i) {
                SampleRange sample;
                sample.duration = default_duration;
                sample.size = default_size;
                std::uint32_t flags = i == 0 && first_flags.has_value() ? *first_flags : default_flags;
                if ((header->flags & 0x100U) != 0) {
                    if (!need(4)) {
                        return std::unexpected(Error::kBadBox);
                    }
                    sample.duration = be32(data, at);
                    at += 4;
                }
                if ((header->flags & 0x200U) != 0) {
                    if (!need(4)) {
                        return std::unexpected(Error::kBadBox);
                    }
                    sample.size = be32(data, at);
                    at += 4;
                }
                if ((header->flags & 0x400U) != 0) {
                    if (!need(4)) {
                        return std::unexpected(Error::kBadBox);
                    }
                    const std::uint32_t sample_flags = be32(data, at);
                    at += 4;
                    flags = i == 0 && first_flags.has_value() ? *first_flags : sample_flags;
                }
                if ((header->flags & 0x800U) != 0) {
                    if (!need(4)) {
                        return std::unexpected(Error::kBadBox);
                    }
                    at += 4;  // sample_composition_time_offset: IA tracks have CTS = DTS
                }
                sample.offset = next_offset;
                sample.non_sync = (flags & 0x00010000U) != 0;
                next_offset += sample.size;
                if (!add_sample(data, tables, sample)) {
                    return std::unexpected(Error::kBadBox);
                }
            }
        }
        if (tables.decryptor.has_value()) {
            cenc::ScopeBoxes boxes;
            take_protection_boxes(data, *parts, boxes);
            const std::vector<std::uint32_t> descriptions(tables.samples.size() - first_sample,
                                                          description);
            if (auto status = resolve_protection(
                    data, tables, first_sample, boxes,
                    {.entries = descriptions, .run_starts = run_starts, .base = base}, false);
                !status.has_value()) {
                return status;
            }
        }
    }
    return {};
}

}  // namespace

namespace {

// The `trex` defaults of one track.
struct TrackDefaults {
    std::uint32_t duration = 0;
    std::uint32_t size = 0;
    std::uint32_t flags = 0;
    std::uint32_t description = 1;
};

// 6.2.1 stores an IA Sequence as one track; a file with more than a few is not a real one, and each
// track is matched against every movie fragment.
constexpr std::size_t kMaxIaTracks = 64;

void set_defaults(TrackTables& tables, const TrackDefaults& defaults) {
    tables.trex_duration = defaults.duration;
    tables.trex_size = defaults.size;
    tables.trex_flags = defaults.flags;
    tables.trex_description = defaults.description;
}

[[nodiscard]] bool has_protected_entry(const TrackTables& tables) {
    return std::ranges::any_of(tables.entries, &cenc::EntryEncryption::is_protected);
}

// One IA track, once the moov is read: its fragments, its descriptors and its Temporal Units.
[[nodiscard]] std::expected<IsobmffFile, Error> read_track(std::span<const std::byte> file,
                                                           const std::vector<BoxView>& top,
                                                           TrackTables& tables,
                                                           const IsobmffInfo& shared,
                                                           const IsobmffReadOptions& options) {
    const bool has_keys = options.keys != nullptr;
    if (!has_keys && !tables.has_clear_entry) {
        return std::unexpected(Error::kProtected);
    }
    if (has_protected_entry(tables)) {
        tables.decryptor.emplace(
            has_keys ? options.keys : std::make_shared<const base::crypto::DecryptionKeys>(),
            tables.entries);
        if (auto status = resolve_protection(file, tables, 0, tables.track_boxes,
                                             {.entries = tables.descriptions,
                                              .run_starts = tables.chunk_starts,
                                              .base = 0},
                                             true);
            !status.has_value()) {
            return std::unexpected(status.error());
        }
    }
    for (const BoxView& b : top) {
        if (b.type == "moof") {
            if (auto status = read_moof(file, b, tables); !status.has_value()) {
                return std::unexpected(status.error());
            }
        }
    }

    auto descriptors = read_descriptors(tables.config_obus);
    if (!descriptors.has_value()) {
        return std::unexpected(descriptors.error());
    }
    IsobmffFile track;
    track.sequence = std::move(*descriptors);
    track.info = shared;
    track.info.track_id = tables.track_id;
    track.info.timescale = tables.timescale;
    track.info.edit = tables.edit;
    Bytes decrypted;
    for (const SampleRange& sample : tables.samples) {
        // add_sample() has held it to the file.
        auto bytes = file.subspan(static_cast<std::size_t>(sample.offset), sample.size);
        bool shows_key = false;
        if (sample.protection != cenc::TrackDecryptor::kClear) {
            decrypted.assign(bytes.begin(), bytes.end());
            if (const auto status = tables.decryptor->decrypt(sample.protection, decrypted);
                status != cenc::Status::kOk) {
                return std::unexpected(status == cenc::Status::kMissingKey && !has_keys
                                           ? Error::kProtected
                                           : error_of(status));
            }
            shows_key = tables.decryptor->place_in_its_key() == 0;
            bytes = decrypted;
        }
        auto unit = read_temporal_unit(track.sequence, bytes);
        // The OBUs of a sample that a wrong key decrypted do not add up to a Temporal Unit.
        if (shows_key && (!unit.has_value() || unit->audio_frames.empty())) {
            return std::unexpected(Error::kWrongKey);
        }
        if (!unit.has_value()) {
            return std::unexpected(unit.error());
        }
        unit->is_not_key_frame = sample.non_sync;
        track.sequence.temporal_units.push_back(std::move(*unit));
        track.info.sample_durations.push_back(sample.duration);
        track.info.duration += sample.duration;
    }
    return track;
}

[[nodiscard]] std::expected<std::vector<IsobmffFile>, Error> read_tracks(
    std::span<const std::byte> file, bool first_only, const IsobmffReadOptions& options) {
    auto top = list_boxes(file, 0, file.size());
    if (!top.has_value() || top->empty() || (*top)[0].type != "ftyp") {
        return std::unexpected(top.has_value() ? Error::kNotIsobmff : top.error());
    }

    IsobmffInfo shared;
    const BoxView& ftyp = (*top)[0];
    if (ftyp.end - ftyp.body >= 8) {
        shared.brands.push_back(fourcc_at(file, ftyp.body));
        for (std::size_t at = ftyp.body + 8; at + 4 <= ftyp.end; at += 4) {
            shared.brands.push_back(fourcc_at(file, at));
        }
    }

    std::vector<TrackTables> tracks;
    std::map<std::uint32_t, TrackDefaults> defaults;
    bool have_moov = false;
    for (const BoxView& b : *top) {
        if (b.type != "moov") {
            continue;
        }
        have_moov = true;
        auto children = list_boxes(file, b.body, b.end);
        if (!children.has_value()) {
            return std::unexpected(children.error());
        }
        for (const BoxView& child : *children) {
            // A protected track may be passed over, and then the next one is the first.
            if (child.type != "trak" ||
                (first_only && !tracks.empty() && !has_protected_entry(tracks.back()))) {
                continue;
            }
            TrackTables tables;
            bool is_iamf = false;
            if (auto status = read_trak(file, child, tables, is_iamf); !status.has_value()) {
                return std::unexpected(status.error());
            }
            if (is_iamf) {
                if (tracks.size() >= kMaxIaTracks) {
                    return std::unexpected(Error::kUnsupported);
                }
                tracks.push_back(std::move(tables));
            }
        }
        if (const BoxView* mvex = find_box(*children, "mvex"); mvex != nullptr) {
            shared.fragmented = true;
            auto entries = list_boxes(file, mvex->body, mvex->end);
            if (!entries.has_value()) {
                return std::unexpected(entries.error());
            }
            for (const BoxView& trex : *entries) {
                if (trex.type == "trex" && trex.end - trex.body >= 24) {
                    defaults[be32(file, trex.body + 4)] = {be32(file, trex.body + 12), be32(file, trex.body + 16),
                                                           be32(file, trex.body + 20), be32(file, trex.body + 8)};
                }
            }
        }
    }
    if (!have_moov || tracks.empty()) {
        return std::unexpected(Error::kNotIamf);
    }
    if (std::find(shared.brands.begin(), shared.brands.end(), "iamf") == shared.brands.end()) {
        return std::unexpected(Error::kNotIamf);
    }

    std::vector<IsobmffFile> result;
    std::optional<Error> refused;
    for (TrackTables& tables : tracks) {
        if (const auto it = defaults.find(tables.track_id); it != defaults.end()) {
            set_defaults(tables, it->second);
        } else if (defaults.size() == 1 && tables.track_id == 0) {
            set_defaults(tables, defaults.begin()->second);
        }
        auto track = read_track(file, *top, tables, shared, options);
        if (!track.has_value()) {
            // A protected track that cannot be read is passed over for one that can.
            if (!has_protected_entry(tables) || !is_refusal(track.error())) {
                return std::unexpected(track.error());
            }
            refused = refused.value_or(track.error());
            continue;
        }
        result.push_back(std::move(*track));
        if (first_only) {
            break;
        }
    }
    if (result.empty()) {
        return std::unexpected(refused.value_or(Error::kNotIamf));
    }
    return result;
}

}  // namespace

std::expected<IsobmffFile, Error> read_isobmff(std::span<const std::byte> file,
                                              const IsobmffReadOptions& options) {
    auto tracks = read_tracks(file, true, options);
    if (!tracks.has_value()) {
        return std::unexpected(tracks.error());
    }
    return std::move(tracks->front());
}

std::expected<std::vector<IsobmffFile>, Error> read_isobmff_tracks(
    std::span<const std::byte> file, const IsobmffReadOptions& options) {
    return read_tracks(file, false, options);
}

}  // namespace iclforge::containers::iamf
