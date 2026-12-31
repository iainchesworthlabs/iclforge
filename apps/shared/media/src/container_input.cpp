#include "container_input.hpp"
#include "ac4_key_check.hpp"
#include "container_stream.hpp"
#include "stream_window.hpp"
#include "operator_keys.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <limits>
#include <memory>
#include <vector>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "ac4_sync_word.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/containers/matroska/matroska.hpp"
#include "iclforge/containers/mp4/mp4.hpp"
#include "iclforge/containers/matroska/reader.hpp"
#include "iclforge/containers/mp4/reader.hpp"
#include "iclforge/containers/mpegts/reader.hpp"

namespace iclforge::inline v1::apps {

namespace {

// EBML's own magic: the four bytes of the EBML header id every Matroska and
// WebM file opens with - the same kEbmlHeader constant
// libs/containers/src/matroska/ebml_detail.hpp holds, written out big-endian.
constexpr std::array<std::byte, 4> kEbmlMagic{std::byte{0x1A}, std::byte{0x45}, std::byte{0xDF},
                                              std::byte{0xA3}};

// ISOBMFF has no magic at offset 0 - it opens with a box, whose first four
// bytes are a LENGTH. The type is what identifies it, four bytes in, and
// 'ftyp' is what a well-formed file leads with (ISO/IEC 14496-12 4.3 says it
// "should be placed as early as possible"). 'styp' is a bare CMAF media
// segment, and a plain 'moov'/'mdat'/'moof' opener occurs in files written by
// tools that skipped ftyp - all of them are what a reader is handed in
// practice. So are the boxes that can come before any of them: space kept free
// ('free', 'skip', QuickTime's 'wide') and what leads a segment of a stream
// ('sidx', 'ssix', 'emsg', 'prft'). libs/containers/src/mp4/reader.cpp has the same list.
constexpr std::array<std::string_view, 13> kIsobmffLeadingTypes{
    "ftyp", "styp", "moov", "moof", "mdat", "free", "skip",
    "wide", "sidx", "ssix", "emsg", "prft", "pdin"};

[[nodiscard]] bool has_isobmff_box_at_start(std::span<const std::byte> head) {
    if (head.size() < 8) {
        return false;
    }
    const std::string_view type{reinterpret_cast<const char*>(head.data()) + 4, 4};
    return std::ranges::contains(kIsobmffLeadingTypes, type);
}

// RIFF/WAVE's magic: "RIFF", or RF64/BW64's 64-bit-size ids (EBU Tech 3306,
// ITU-R BS.2088), at offset 0 and "WAVE" at offset 8 - the same test
// libs/base/src/wav_format.cpp's is_riff_wave makes, repeated here because
// that header is private to forge. A WAV is not a container this reads, but
// it must be recognised positively BEFORE the packet grid below: PCM of a
// steady tone repeats bytes at a fixed period, and a 1 kHz sine at 48 kHz
// (48 samples a cycle) put five 0x47 bytes exactly 192 apart in a float WAV
// `forge decode` wrote, which the grid alone read as an M2TS capture.
[[nodiscard]] bool has_riff_wave_magic(std::span<const std::byte> head) {
    if (head.size() < 12) {
        return false;
    }
    const std::string_view id{reinterpret_cast<const char*>(head.data()), 4};
    const std::string_view form{reinterpret_cast<const char*>(head.data()) + 8, 4};
    return (id == "RIFF" || id == "RF64" || id == "BW64") && form == "WAVE";
}

// A transport stream has no header at all - it is a bare repeating grid of
// 188-byte packets, each starting with 0x47, and a capture may begin
// anywhere in it. So the test is the grid itself: a sync byte that recurs at
// one of the three strides in the wild (188, M2TS's 192, or 204 with parity)
// several times over. A lone 0x47 proves nothing; five in a row exactly a
// stride apart is not a coincidence.
//
// "Anywhere" still bounds where the grid can START, though: a capture cut
// mid-packet reaches its first whole packet's sync byte within one stride of
// its first byte, so a grid whose first sync sits a stride or more in has
// something before it that is not transport stream at all. Requiring the
// run to begin inside the first stride keeps a file that merely contains a
// periodic 0x47 pattern somewhere in its first 64 KiB (as steady PCM or a
// repetitive payload can) from being taken for one.
//
// Checked LAST, after the formats that do have magic: an MP4 or Matroska
// file can easily contain a 0x47 pattern by chance somewhere in its audio,
// and the grid test is the loosest of them.
constexpr std::array<std::size_t, 3> kTsStrides{188, 192, 204};
constexpr int kTsSyncRuns = 5;

[[nodiscard]] bool has_ts_packet_grid(std::span<const std::byte> head) {
    const std::size_t search_end = std::min(head.size(), kTsStrides.back());
    for (std::size_t at = 0; at < search_end; ++at) {
        if (std::to_integer<std::uint8_t>(head[at]) != 0x47) {
            continue;
        }
        for (const auto stride : kTsStrides) {
            if (at >= stride) {
                continue;  // not the first packet of this grid - see above
            }
            int seen = 1;
            for (int i = 1; i < kTsSyncRuns; ++i) {
                const std::size_t next = at + (stride * static_cast<std::size_t>(i));
                if (next >= head.size() || std::to_integer<std::uint8_t>(head[next]) != 0x47) {
                    break;
                }
                ++seen;
            }
            if (seen >= kTsSyncRuns) {
                return true;
            }
        }
    }
    return false;
}

// The size of the ID3v2 tag at the start of `bytes`, or 0 when there is none
// (ID3v2.4.0 section 3.1): "ID3", a version and revision that are never 0xFF,
// flags, and a body size of four bytes whose top bits are clear. A footer
// (flag 0x10) repeats the header's ten bytes after the body.
[[nodiscard]] std::size_t id3v2_tag_bytes(std::span<const std::byte> bytes) {
    constexpr std::size_t kHeader = 10;
    const auto at = [&bytes](std::size_t i) { return std::to_integer<std::uint8_t>(bytes[i]); };
    if (bytes.size() < kHeader || at(0) != 'I' || at(1) != 'D' || at(2) != '3' || at(3) == 0xFF ||
        at(4) == 0xFF) {
        return 0;
    }
    std::size_t body = 0;
    for (std::size_t i = 6; i < kHeader; ++i) {
        if (at(i) >= 0x80) {
            return 0;
        }
        body = (body << 7U) | at(i);
    }
    const std::size_t footer = (at(5) & 0x10U) != 0 ? kHeader : 0;
    return kHeader + body + footer;
}

// The presentation time in an ID3v2 tag's PRIV frame of that owner (RFC 8216
// section 3.4): eight bytes, big-endian, the top 31 bits zero. ID3v2.4 frame
// sizes are four 7-bit bytes; this frame is under 128 bytes, where ID3v2.3's
// plain size reads the same.
[[nodiscard]] std::optional<std::uint64_t> packed_audio_timestamp(std::span<const std::byte> tag) {
    constexpr std::string_view kOwner{"com.apple.streaming.transportStreamTimestamp\0", 45};
    constexpr std::size_t kFrameHeader = 10;
    const std::string_view text{reinterpret_cast<const char*>(tag.data()), tag.size()};
    const std::size_t owner = text.find(kOwner);
    if (owner == std::string_view::npos || owner < kFrameHeader ||
        text.substr(owner - kFrameHeader, 4) != "PRIV" || tag.size() - owner < kOwner.size() + 8) {
        return std::nullopt;
    }
    std::uint64_t ticks = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        ticks = (ticks << 8U) | std::to_integer<std::uint64_t>(tag[owner + kOwner.size() + i]);
    }
    return ticks;
}

// The size the sync frame at the start of `bytes` states, whether or not all
// of it is there; 0 when no AC-3, E-AC-3 or AC-4 sync frame starts there. AC-4's
// is Annex G.3.1's ac4_syncframe (TS 103 190-1): sync word 0xAC40, or 0xAC41
// with a 16-bit CRC at the end, and a 16-bit size that 0xFFFF extends to 24.
[[nodiscard]] std::size_t sync_frame_bytes(std::span<const std::byte> bytes) {
    const auto at = [&bytes](std::size_t i) { return std::to_integer<std::size_t>(bytes[i]); };
    if (bytes.size() >= 7 && at(0) == 0xAC && (at(1) == 0x40 || at(1) == 0x41)) {
        const std::size_t crc = at(1) == 0x41 ? 2 : 0;
        const std::size_t size = (at(2) << 8U) | at(3);
        return size != 0xFFFF ? 4 + size + crc : 7 + ((at(4) << 16U) | (at(5) << 8U) | at(6)) + crc;
    }
    const auto header = iclforge::ac3::io::read_frame_header(bytes);
    return header.has_value() ? header->bytes : 0;
}

// How much of the head of a file sniff_container needs to look at. Every
// magic/grid check above resolves within a few hundred bytes at most; this is
// generous headroom rather than a measured minimum, and small enough that
// sniffing a multi-gigabyte rip costs nothing.
constexpr std::size_t kContainerSniffBytes = 64 * 1024;

// One demuxed track/programme's frames, concatenated into a single owned
// buffer - iclforge::ac3::split_frames/split_access_units need one contiguous stream,
// but a container's frames are views scattered across the source file (or,
// for mpegts, across its own reassembly buffer), never contiguous with each
// other.
[[nodiscard]] std::vector<std::byte> concat_frames(
    std::span<const std::span<const std::byte>> frames) {
    std::size_t total = 0;
    for (const auto& frame : frames) {
        total += frame.size();
    }
    std::vector<std::byte> out;
    out.reserve(total);
    for (const auto& frame : frames) {
        out.insert(out.end(), frame.begin(), frame.end());
    }
    return out;
}

// `value` counted in 1/`from` seconds, as a count in 1/`to` seconds, to the
// nearest. Whole seconds first and the remainder after, so no step
// overflows for any value a file can hold; a result past 64 bits saturates.
[[nodiscard]] std::uint64_t rescale(std::uint64_t value, std::uint32_t to, std::uint32_t from) {
    constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
    const std::uint64_t whole = value / from;
    const std::uint64_t part = ((value % from) * to + (from / 2)) / from;
    if (whole > (kMax - part) / to) {
        return kMax;
    }
    return (whole * to) + part;
}

// The codec a reader names a track's codec by, in the reader's own words: Matroska's CodecID,
// MP4's sample entry type and MPEG-TS's stream type (reported as the flags ReadStream has).
[[nodiscard]] std::optional<TrackCodec> codec_of_matroska(std::string_view codec_id) {
    namespace mkv = iclforge::containers::matroska;
    if (codec_id == mkv::kCodecAc3 || codec_id == mkv::kCodecAc3Bsid9 ||
        codec_id == mkv::kCodecAc3Bsid10) {
        return TrackCodec::kAc3;
    }
    if (codec_id == mkv::kCodecEac3) return TrackCodec::kEac3;
    if (codec_id == mkv::kCodecTruehd || codec_id == mkv::kCodecMlp) return TrackCodec::kTruehd;
    return std::nullopt;
}

[[nodiscard]] std::optional<TrackCodec> codec_of_mp4(std::string_view codec_id) {
    namespace mp4 = iclforge::containers::mp4;
    if (codec_id == mp4::kCodecAc3) return TrackCodec::kAc3;
    if (codec_id == mp4::kCodecEac3) return TrackCodec::kEac3;
    if (codec_id == mp4::kCodecAc4) return TrackCodec::kAc4;
    if (codec_id == mp4::kCodecTruehd) return TrackCodec::kTruehd;
    return std::nullopt;
}

[[nodiscard]] TrackCodec codec_of_mpegts(const iclforge::containers::mpegts::ReadStream& stream) {
    if (stream.truehd) return TrackCodec::kTruehd;
    if (stream.ac4) return TrackCodec::kAc4;
    return stream.eac3 ? TrackCodec::kEac3 : TrackCodec::kAc3;
}

[[nodiscard]] ProtectionFacts protection_facts(const iclforge::containers::mp4::Protection& p) {
    return ProtectionFacts{
        .entry_type = p.entry_type,
        .scheme = p.scheme,
        .original_format = p.original_format,
        .default_kid =
            p.has_tenc ? iclforge::containers::mp4::format_kid(p.default_kid) : std::string{},
        .description = iclforge::containers::mp4::describe(p),
        .default_iv_size = p.default_iv_size,
        .crypt_byte_block = p.crypt_byte_block,
        .skip_byte_block = p.skip_byte_block,
        .has_clear_entry = p.track_has_clear_entry};
}

[[nodiscard]] ProtectionFacts protection_facts(
    const iclforge::containers::matroska::Encryption& encryption) {
    const std::string key_id = iclforge::containers::matroska::format_key_id(encryption.key_id);
    return ProtectionFacts{
        .scheme = "webm",
        .default_kid = key_id,
        .description = "ContentEncryption" +
                       (key_id.empty() ? std::string{", no key ID"} : ", key ID " + key_id)};
}

[[nodiscard]] std::optional<ProtectionFacts> protection_facts(
    const iclforge::containers::mpegts::ReadStream& stream) {
    if (stream.sample_aes) {
        return ProtectionFacts{.scheme = "sample-aes", .description = "HLS SAMPLE-AES"};
    }
    if (stream.descrambled) {
        return ProtectionFacts{.scheme = "cissa", .description = "DVB-CISSA"};
    }
    return std::nullopt;
}

// Appends a sample of an 'ac-4' track, which is the raw_ac4_frame ALONE (TS 103 190-2 Annex E.4):
// no sync word, no frame_size, no CRC. A plain concatenation is not an elementary stream anything
// can re-sync on, so each sample is wrapped in Annex G.3.1's ac4_syncframe: 0xAC40 (the no-CRC sync
// word), the 16-bit frame_size, and the escape (0xFFFF + 24-bit) for a frame the short field cannot
// hold.
void append_ac4_sync_frame(std::vector<std::byte>& out, std::span<const std::byte> sample) {
    const auto put = [&out](std::uint32_t v, int bytes) {
        for (int b = bytes - 1; b >= 0; --b) {
            out.push_back(static_cast<std::byte>((v >> (8 * b)) & 0xFFu));
        }
    };
    put(0xAC40u, 2);
    if (sample.size() >= 0xFFFF) {
        put(0xFFFFu, 2);
        put(static_cast<std::uint32_t>(sample.size()), 3);
    } else {
        put(static_cast<std::uint32_t>(sample.size()), 2);
    }
    out.insert(out.end(), sample.begin(), sample.end());
}

// The size append_ac4_sync_frame() gives a sample of `length` bytes.
[[nodiscard]] std::uint64_t ac4_sync_frame_size(std::size_t length) {
    return std::uint64_t{length} + (length >= 0xFFFF ? 7U : 4U);
}

[[nodiscard]] ContainerFacts mp4_facts(
    const iclforge::containers::mp4::ReadTrack& track,
    const std::vector<iclforge::containers::mp4::SkippedTrack>& skipped, std::size_t samples) {
    ContainerFacts facts;
    facts.kind = ContainerKind::kMp4;
    const auto keys = operator_keys();
    for (const auto& other : skipped) {
        OtherTrack listed{.id = other.track_id,
                          .kind = std::string{describe(other.kind)},
                          .codec_id = other.codec_id,
                          .codec = codec_of_mp4(other.codec_id),
                          .language = other.language};
        if (other.protection.has_value()) {
            listed.protection = protection_facts(*other.protection);
            // The sample entry is 'enca'; the codec is the one the 'frma' in it names.
            if (!listed.codec.has_value()) {
                listed.codec = codec_of_mp4(other.protection->original_format);
            }
            listed.has_key =
                keys != nullptr && other.protection->has_tenc &&
                keys->find(std::as_bytes(std::span{other.protection->default_kid})) != nullptr;
        }
        facts.other_tracks.push_back(std::move(listed));
    }
    facts.codec_id = track.codec_id;
    facts.track = track.track_id;
    facts.track_codec = codec_of_mp4(track.codec_id);
    if (track.protection.has_value()) {
        facts.protection = protection_facts(*track.protection);
    }
    facts.language = track.language;
    facts.samples = samples;
    facts.sample_rate = track.sample_rate;
    facts.channels = track.channels;
    facts.timescale = track.timescale;
    facts.movie_timescale = track.movie_timescale;
    facts.edits = track.edits.size();
    const iclforge::containers::mp4::CodecConfig& config = track.codec_config;
    if (!config.payload.empty()) {
        CodecBox box;
        box.bytes = config.payload.size();
        if (config.ac4) {
            box.type = "dac4";
        } else if (config.mlp) {
            // 'dmlp' (TrueHD): its format_info and peak data rate are in the TrueHD stream's own
            // major sync, which `forge probe` reads; the box is named here and nothing else.
            box.type = "dmlp";
        } else {
            box.type = config.eac3 ? "dec3" : "dac3";
            box.fscod = config.fscod;
            box.bsid = config.bsid;
            box.bsmod = config.bsmod;
            box.acmod = config.acmod;
            box.lfeon = config.lfeon;
            box.bit_rate_code = config.bit_rate_code;
            box.data_rate_kbps = config.data_rate_kbps;
            box.independent_substreams = config.eac3 ? config.num_ind_sub + 1 : 0;
            box.num_dep_sub = config.num_dep_sub;
            box.chan_loc = config.chan_loc;
            box.asvc = config.asvc;
            box.complexity_index = config.oba_complexity_index;
        }
        facts.codec_box = std::move(box);
    }
    return facts;
}

[[nodiscard]] ContainerFacts facts_of(const iclforge::containers::mp4::Demuxed& demuxed) {
    return mp4_facts(demuxed.track, demuxed.skipped, demuxed.samples.size());
}

[[nodiscard]] ContainerFacts matroska_facts(
    const iclforge::containers::matroska::ReadTrack& track,
    const std::vector<iclforge::containers::matroska::SkippedTrack>& skipped,
    std::size_t frames) {
    ContainerFacts facts;
    facts.kind = ContainerKind::kMatroska;
    const auto keys = operator_keys();
    for (const auto& other : skipped) {
        OtherTrack listed{.id = other.track_number,
                          .kind = std::string{describe(other.kind)},
                          .codec_id = other.codec_id,
                          .codec = codec_of_matroska(other.codec_id),
                          .language = other.language};
        if (other.encryption.has_value()) {
            listed.protection = protection_facts(*other.encryption);
            listed.has_key = keys != nullptr && keys->find(other.encryption->key_id) != nullptr;
        }
        facts.other_tracks.push_back(std::move(listed));
    }
    facts.codec_id = track.codec_id;
    facts.track = track.track_number;
    facts.track_codec = codec_of_matroska(track.codec_id);
    if (track.encryption.has_value()) {
        facts.protection = protection_facts(*track.encryption);
    }
    facts.language = track.language;
    facts.samples = frames;
    facts.sample_rate = track.sample_rate;
    facts.channels = track.channels;
    return facts;
}

[[nodiscard]] ContainerFacts facts_of(const iclforge::containers::matroska::Demuxed& demuxed) {
    return matroska_facts(demuxed.track, demuxed.skipped, demuxed.frames.size());
}

[[nodiscard]] std::string_view signalling_token(
    iclforge::containers::mpegts::CodecSignalling signalling) {
    switch (signalling) {
        case iclforge::containers::mpegts::CodecSignalling::kAtscStreamType:
            return "atsc_stream_type";
        case iclforge::containers::mpegts::CodecSignalling::kDvbDescriptor: return "dvb_descriptor";
        case iclforge::containers::mpegts::CodecSignalling::kRegistrationDescriptor:
            return "registration_descriptor";
        case iclforge::containers::mpegts::CodecSignalling::kDvbExtensionDescriptor:
            return "dvb_extension_descriptor";
        case iclforge::containers::mpegts::CodecSignalling::kHdmvStreamType:
            return "hdmv_stream_type";
        case iclforge::containers::mpegts::CodecSignalling::kBareTruehdStreamType:
            return "bare_truehd_stream_type";
        case iclforge::containers::mpegts::CodecSignalling::kSampleAesStreamType:
            return "sample_aes_stream_type";
    }
    return "";
}

[[nodiscard]] ContainerFacts facts_of(const iclforge::containers::mpegts::Demuxed& demuxed) {
    const iclforge::containers::mpegts::ReadStream& stream = demuxed.stream;
    ContainerFacts facts;
    facts.kind = ContainerKind::kMpegTs;
    const auto keys = operator_keys();
    facts.track = stream.elementary_pid;
    facts.track_codec = codec_of_mpegts(stream);
    facts.protection = protection_facts(stream);
    facts.samples = demuxed.payloads.size();
    facts.program_number = stream.program_number;
    facts.pmt_pid = stream.pmt_pid;
    facts.stream_type = stream.stream_type;
    facts.signalling = std::string{signalling_token(stream.signalling)};
    facts.packet_size = stream.packet_size;
    facts.language = stream.language;
    for (const iclforge::containers::mpegts::ReadStream& other : demuxed.others) {
        facts.other_tracks.push_back(OtherTrack{.id = other.elementary_pid,
                                                .kind = "audio",
                                                .codec_id = {},
                                                .codec = codec_of_mpegts(other),
                                                .language = other.language,
                                                .protection = protection_facts(other),
                                                .has_key = keys != nullptr && other.sample_aes &&
                                                           keys->sample_aes().has_value()});
    }
    facts.codec_changed = stream.codec_changed;
    facts.language_changed = stream.language_changed;
    if (stream.service.has_value()) {
        const iclforge::containers::mpegts::ServiceInfo& service = *stream.service;
        facts.service_present = true;
        facts.service_bsmod = service.bsmod;
        facts.service_bsmod_present = service.bsmod_present;
        facts.service_full_service = service.full_service;
        facts.service_bsid = service.bsid;
        facts.service_mainid = service.mainid;
        facts.service_priority = service.priority;
        facts.service_asvc = service.asvc.has_value() ? std::optional<int>{*service.asvc}
                                                       : std::nullopt;
        facts.service_mix_metadata = service.mix_metadata;
    }
    return facts;
}

// Every codec the readers select is allowed, so a track a demux did not find is not one the
// caller's set left out.
[[nodiscard]] bool allows_every_codec(const CodecSet& codecs) {
    return codecs.ac3 && codecs.eac3 && codecs.ac4 && codecs.truehd;
}

// What the readers say of a protected track that they refused: which one it is, how it is protected
// and what key is missing. The file is not damaged, so that comes first. The generic sentence stands
// in when the second walk finds nothing to name.
template <typename Refused, typename Error>
[[nodiscard]] std::string refusal_text(std::string_view file, const Refused& refused, Error error) {
    std::string named;
    if (refused.has_value()) {
        named = describe_refusal(*refused);
    }
    if (named.empty()) {
        named = std::string{describe(error)};
    }
    return std::string{file} + " file this build cannot demux: " + named;
}

// The error for a track asked for by an id the file has no readable audio track for.
[[nodiscard]] std::string no_such_track(std::string_view file, std::uint64_t track) {
    return std::string{file} + " with no track " + std::to_string(track) +
           " that this program reads";
}

// A track's id as the MP4 and MPEG-TS readers take it, 0 for none asked for. An id outside the
// field's range is one no file has: the largest value stands for it, which is reserved in both
// (ISO/IEC 14496-12's track_ID is allocated from 1, and PID 0x1FFF is the null packet's).
[[nodiscard]] std::uint32_t mp4_track_id(std::optional<std::uint64_t> track) {
    return static_cast<std::uint32_t>(
        std::min<std::uint64_t>(track.value_or(0), std::numeric_limits<std::uint32_t>::max()));
}
[[nodiscard]] std::uint16_t elementary_pid(std::optional<std::uint64_t> track) {
    return static_cast<std::uint16_t>(std::min<std::uint64_t>(track.value_or(0), 0x1FFF));
}

// The result for a container whose audio is all in codecs the caller's set leaves out: no bytes,
// and an error that names what the file holds, which is what this file's callers print after "is
// a" ("x.mkv is a Matroska/WebM file whose audio is TrueHD, ...").
[[nodiscard]] ElementaryStreamResult declined(std::string_view container, TrackCodec codec,
                                              ContainerFacts facts) {
    return {.bytes = {},
            .error = std::string{container} + " file whose audio is " +
                     std::string{codec_name(codec)} + ", which this program does not read",
            .declined_codec = codec,
            .container = std::move(facts)};
}

}  // namespace

std::string_view codec_name(TrackCodec codec) {
    switch (codec) {
        case TrackCodec::kAc3: return "AC-3";
        case TrackCodec::kEac3: return "E-AC-3";
        case TrackCodec::kAc4: return "AC-4";
        case TrackCodec::kTruehd: return "TrueHD";
    }
    return "";
}

std::string_view container_token(ContainerKind kind) {
    switch (kind) {
        case ContainerKind::kMatroska: return "matroska";
        case ContainerKind::kMp4: return "mp4";
        case ContainerKind::kMpegTs: return "mpegts";
        case ContainerKind::kUnknown: break;
    }
    return "";
}

StreamTrim trim_from_edit_list(const iclforge::containers::mp4::ReadTrack& track,
                               std::string& note) {
    StreamTrim trim;
    note.clear();
    const iclforge::containers::mp4::EditListEntry* media = nullptr;
    std::size_t with_media = 0;
    for (const iclforge::containers::mp4::EditListEntry& edit : track.edits) {
        if (edit.media_time < 0) {
            continue;  // an empty edit
        }
        ++with_media;
        if (media == nullptr) {
            media = &edit;
        }
    }
    if (media == nullptr) {
        return trim;
    }
    constexpr std::int32_t kNormalSpeed = 0x00010000;
    constexpr std::string_view kUntrimmed =
        ", so it is not applied and every sample of the track plays.";
    if (with_media > 1) {
        note = "The file's edit list has " + std::to_string(with_media) +
               " edits with audio in them" + std::string{kUntrimmed};
        return trim;
    }
    if (media->media_rate != kNormalSpeed) {
        note = "The file's edit list plays the audio at another speed" + std::string{kUntrimmed};
        return trim;
    }
    // The rate the stream's samples are counted at: the sample entry's field,
    // which holds every rate AC-3 and E-AC-3 code, and mdhd's timescale
    // otherwise, which is normally the same number.
    const std::uint32_t rate = track.sample_rate != 0 ? track.sample_rate : track.timescale;
    if (rate == 0 || track.timescale == 0) {
        note = "The file's edit list has no timescale to be read in" + std::string{kUntrimmed};
        return trim;
    }
    trim.start = rescale(static_cast<std::uint64_t>(media->media_time), rate, track.timescale);
    // A zero duration runs to the end of the media, as a fragmented file
    // writes it; without a movie timescale there is nothing to count one in.
    if (media->segment_duration != 0 && track.movie_timescale != 0) {
        trim.length = rescale(media->segment_duration, rate, track.movie_timescale);
    }
    return trim;
}

StreamTrim trim_from_codec_delay(const iclforge::containers::matroska::ReadTrack& track,
                                 std::string& note) {
    constexpr std::uint32_t kNanoseconds = 1'000'000'000;
    note.clear();
    if (track.codec_delay_ns > kNanoseconds) {
        note = "The file states a codec delay of more than one second, so it is not applied and "
               "every sample of the track plays.";
        return {};
    }
    if (track.sample_rate == 0) {
        return {};
    }
    // Rounded: 256 samples at 48 kHz are stored as 5,333,333 ns, a little under them.
    return {.start = rescale(track.codec_delay_ns, track.sample_rate, kNanoseconds)};
}

bool looks_like_packed_audio(std::span<const std::byte> head) {
    std::size_t at = 0;
    while (const std::size_t tag = id3v2_tag_bytes(head.subspan(at))) {
        if (tag >= head.size() - at) {
            return false;
        }
        at += tag;
    }
    return at != 0 && sync_frame_bytes(head.subspan(at)) != 0;
}

std::optional<PackedAudioStrip> strip_packed_audio(std::span<const std::byte> stream) {
    if (!looks_like_packed_audio(stream)) {
        return std::nullopt;
    }
    PackedAudioStrip out;
    out.bytes.reserve(stream.size());
    std::size_t at = 0;
    while (at < stream.size()) {
        const auto rest = stream.subspan(at);
        if (const std::size_t tag = id3v2_tag_bytes(rest); tag != 0 && tag <= rest.size()) {
            const auto after = rest.subspan(tag);
            if (after.empty() || id3v2_tag_bytes(after) != 0 || sync_frame_bytes(after) != 0) {
                if (out.facts.tags == 0) {
                    out.facts.first_timestamp = packed_audio_timestamp(rest.first(tag));
                }
                ++out.facts.tags;
                out.facts.tag_bytes += tag;
                at += tag;
                continue;
            }
        }
        // A whole frame is copied without a look inside it, and a byte that begins neither a frame
        // nor a tag by itself.
        const std::size_t frame = std::max<std::size_t>(sync_frame_bytes(rest), 1);
        const auto taken = rest.first(std::min(frame, rest.size()));
        out.bytes.insert(out.bytes.end(), taken.begin(), taken.end());
        at += taken.size();
    }
    return out;
}

ContainerKind sniff_container(std::span<const std::byte> head) {
    const auto sniffed = head.first(std::min(head.size(), kContainerSniffBytes));
    if (sniffed.size() >= kEbmlMagic.size() &&
        std::equal(kEbmlMagic.begin(), kEbmlMagic.end(), sniffed.begin())) {
        return ContainerKind::kMatroska;
    }
    if (has_isobmff_box_at_start(sniffed)) {
        return ContainerKind::kMp4;
    }
    // A raw AC-3/E-AC-3 elementary stream is checked for BEFORE the packet
    // grid below, not after: this is what actually reads a well-formed
    // syncframe rather than one coincidental byte, and it settles a real
    // collision the grid alone cannot - AC-3 at 48 kbps/48 kHz codes
    // exactly 192-byte frames, one of the grid's own three strides, and a
    // steady or otherwise low-entropy signal encodes near-identical frames,
    // so "0x47 recurs every 192 bytes" is something a perfectly ordinary
    // elementary stream can produce on its own, not just an MPEG-TS capture.
    // iclforge::ac3::io::read_frame_header validates the sync word and the whole of
    // bsi, which no accidental byte pattern satisfies by chance the way a
    // single recurring byte can.
    if (iclforge::ac3::io::read_frame_header(sniffed).has_value()) {
        return ContainerKind::kUnknown;
    }
    // Packed audio is that stream behind an ID3v2 tag, and its frames repeat at the same stride.
    if (looks_like_packed_audio(sniffed)) {
        return ContainerKind::kUnknown;
    }
    // A WAV likewise, by its magic - see has_riff_wave_magic.
    if (has_riff_wave_magic(sniffed)) {
        return ContainerKind::kUnknown;
    }
    if (looks_like_truehd(sniffed)) {
        return ContainerKind::kUnknown;
    }
    if (has_ts_packet_grid(sniffed)) {
        return ContainerKind::kMpegTs;
    }
    return ContainerKind::kUnknown;
}

namespace {

// How far into a stream its first AC-4 frame is looked for, as whole_access_units does for AC-3.
constexpr std::size_t kMaxLeadingBytes = 64 * 1024;

// Where the first AC-4 sync frame of a stream that does not open with one starts.
[[nodiscard]] std::optional<std::size_t> first_ac4_frame(std::span<const std::byte> stream) {
    std::vector<std::byte> storage(std::min(stream.size(), 2 * kMaxLeadingBytes));
    iclforge::ac4::SyncFrameSplitter splitter{storage};
    std::ranges::copy(stream.first(storage.size()), splitter.writable().begin());
    splitter.commit(storage.size());
    if (storage.size() == stream.size()) {
        splitter.finish();
    }
    const auto found = splitter.next();
    if (found.status != iclforge::ac4::SyncFrameSplitter::Status::kFrame ||
        found.frame.offset > kMaxLeadingBytes ||
        !iclforge::ac4::parse_raw_frame(found.frame.raw_ac4_frame).has_value()) {
        return std::nullopt;
    }
    return found.frame.offset;
}

}  // namespace

CutEnds keep_whole_frames(std::vector<std::byte>& stream) {
    if (has_riff_wave_magic(stream) || looks_like_truehd(stream) || is_ac4_stream(stream)) {
        return {};
    }
    const auto whole = iclforge::ac3::io::whole_access_units(stream);
    CutEnds cut{
        .skipped = whole.skipped, .dropped = whole.dropped, .frame_cut_off = whole.frame_cut_off};
    if (cut.skipped == 0 && cut.dropped == 0 &&
        !iclforge::ac3::io::read_frame_header(stream).has_value()) {
        cut.skipped = first_ac4_frame(stream).value_or(0);
    }
    stream.resize(stream.size() - cut.dropped);
    stream.erase(stream.begin(), stream.begin() + static_cast<std::ptrdiff_t>(cut.skipped));
    return cut;
}

std::string cut_ends_note(const CutEnds& cut) {
    std::string note;
    if (cut.skipped != 0) {
        note = "The first whole frame starts at byte " + std::to_string(cut.skipped) +
               ", and the bytes before it are left out.";
    }
    if (cut.dropped != 0) {
        note += (note.empty() ? "" : " ") + std::string{"The last "} + std::to_string(cut.dropped) +
                " bytes hold no whole frame and are left out.";
    }
    return note;
}

ElementaryStreamResult elementary_stream_from_bytes(std::span<const std::byte> file,
                                                    const CodecSet& codecs,
                                                    std::optional<std::uint64_t> track) {
    switch (sniff_container(file)) {
        case ContainerKind::kUnknown: {
            ElementaryStreamResult out;
            if (auto packed = strip_packed_audio(file)) {
                out.bytes = std::move(packed->bytes);
                out.packed_audio = packed->facts;
            } else {
                out.bytes.assign(file.begin(), file.end());
            }
            out.cut = keep_whole_frames(out.bytes);
            return out;
        }
        case ContainerKind::kMatroska: {
            namespace mkv = iclforge::containers::matroska;
            const mkv::ReadOptions options{.track_number = track.value_or(0),
                                           .auto_select = {.ac3 = codecs.ac3,
                                                           .eac3 = codecs.eac3,
                                                           .truehd = codecs.truehd},
                                           .keys = operator_keys()};
            const auto demuxed = mkv::demux(file, options);
            if (!demuxed && track && demuxed.error() == mkv::DemuxError::kNoAudioTrack) {
                return {.bytes = {}, .error = no_such_track("Matroska/WebM file", *track)};
            }
            if (!demuxed && demuxed.error() == mkv::DemuxError::kNoAudioTrack &&
                !allows_every_codec(codecs)) {
                // Nothing in a codec the caller can use: look again with every codec allowed,
                // to say what the file holds.
                const auto every = mkv::demux(file, {.keys = options.keys});
                const auto codec = every ? codec_of_matroska(every->track.codec_id) : std::nullopt;
                if (codec) {
                    return declined("Matroska/WebM", *codec, facts_of(*every));
                }
            }
            if (!demuxed && mkv::is_encryption_error(demuxed.error())) {
                return {.bytes = {},
                        .error = refusal_text("Matroska/WebM",
                                              mkv::list_refused_tracks(file, options),
                                              demuxed.error())};
            }
            if (!demuxed) {
                return {.bytes = {},
                        .error =
                            std::string{"Matroska/WebM file this build cannot demux ("} +
                            std::string{iclforge::containers::matroska::describe(demuxed.error())} +
                            ")"};
            }
            if (track && !codec_of_matroska(demuxed->track.codec_id)) {
                // The reader gives a named track whatever its codec.
                return {.bytes = {}, .error = no_such_track("Matroska/WebM file", *track)};
            }
            std::string note;
            const StreamTrim trim = trim_from_codec_delay(demuxed->track, note);
            return {.bytes = concat_frames(demuxed->frames),
                    .error = {},
                    .trim = trim,
                    .trim_note = std::move(note),
                    .container = facts_of(*demuxed),
                    .codec = codec_of_matroska(demuxed->track.codec_id)};
        }
        case ContainerKind::kMp4: {
            namespace mp4 = iclforge::containers::mp4;
            const mp4::ReadOptions options{.track_id = mp4_track_id(track),
                                           .auto_select = {.ac3 = codecs.ac3,
                                                           .eac3 = codecs.eac3,
                                                           .ac4 = codecs.ac4,
                                                           .truehd = codecs.truehd},
                                           .keys = operator_keys()};
            const auto demuxed = mp4::demux(file, options);
            if (!demuxed && track && demuxed.error() == mp4::DemuxError::kNoAudioTrack) {
                return {.bytes = {}, .error = no_such_track("MP4 file", *track)};
            }
            if (!demuxed && demuxed.error() == mp4::DemuxError::kNoAudioTrack &&
                !allows_every_codec(codecs)) {
                const auto every = mp4::demux(file, {.keys = options.keys});
                const auto codec = every ? codec_of_mp4(every->track.codec_id) : std::nullopt;
                if (codec) {
                    return declined("MP4", *codec, facts_of(*every));
                }
            }
            if (!demuxed) {
                if (mp4::is_protection_error(demuxed.error())) {
                    return {.bytes = {},
                            .error = refusal_text("MP4", mp4::list_refused_tracks(file, options),
                                                  demuxed.error())};
                }
                return {.bytes = {},
                        .error = std::string{"MP4 file this build cannot demux ("} +
                                 std::string{iclforge::containers::mp4::describe(demuxed.error())} +
                                 ")"};
            }
            if (demuxed->track.codec_id == iclforge::containers::mp4::kCodecAc4) {
                std::vector<std::byte> out;
                Ac4KeyCheck check;
                for (const auto sample : demuxed->samples) {
                    if (demuxed->track.protection.has_value()) {
                        check.add(sample);
                    }
                    append_ac4_sync_frame(out, sample);
                }
                if (check.failed()) {
                    return {.bytes = {}, .error = "MP4 file this build cannot demux: " +
                                      ac4_key_error(*demuxed->track.protection)};
                }
                return {.bytes = std::move(out),
                        .error = {},
                        .container = facts_of(*demuxed),
                        .codec = TrackCodec::kAc4};
            }
            std::string note;
            const StreamTrim trim = trim_from_edit_list(demuxed->track, note);
            return {.bytes = concat_frames(demuxed->samples),
                    .error = {},
                    .trim = trim,
                    .trim_note = std::move(note),
                    .container = facts_of(*demuxed),
                    .codec = codec_of_mp4(demuxed->track.codec_id)};
        }
        case ContainerKind::kMpegTs: {
            namespace ts = iclforge::containers::mpegts;
            const auto keys = operator_keys();
            const auto demuxed = ts::demux(
                file, ts::ReadOptions{.auto_select = {.ac3 = codecs.ac3,
                                                      .eac3 = codecs.eac3,
                                                      .ac4 = codecs.ac4,
                                                      .truehd = codecs.truehd},
                                      .elementary_pid = elementary_pid(track),
                                      .keys = keys});
            if (!demuxed && track && demuxed.error() == ts::DemuxError::kNoAudioStream) {
                return {.bytes = {}, .error = no_such_track("Transport Stream", *track)};
            }
            if (!demuxed && demuxed.error() == ts::DemuxError::kNoAudioStream &&
                !allows_every_codec(codecs)) {
                const auto every = ts::demux(file, {.keys = keys});
                if (every) {
                    return declined("Transport Stream", codec_of_mpegts(every->stream),
                                    facts_of(*every));
                }
            }
            if (!demuxed) {
                return {
                    .bytes = {},
                    .error = std::string{"Transport Stream this build cannot demux ("} +
                             std::string{iclforge::containers::mpegts::describe(demuxed.error())} +
                             ")"};
            }
            // A recording of a broadcast starts and stops where it was told to, and a PES packet
            // need not start with a frame.
            auto stream = concat_frames(demuxed->payloads);
            const CutEnds cut = keep_whole_frames(stream);
            return {.bytes = std::move(stream),
                    .error = {},
                    .cut = cut,
                    .container = facts_of(*demuxed),
                    .codec = codec_of_mpegts(demuxed->stream)};
        }
    }
    return {.bytes = {}, .error = "unrecognised container"};
}

// ---------------------------------------------------------------------------------------------
// A container's track where it lies (container_stream.hpp)
// ---------------------------------------------------------------------------------------------

void ExtentMap::add(std::uint64_t file_offset, std::size_t length, bool join) {
    if (length == 0) {
        return;
    }
    if (join && !runs_.empty()) {
        Run& last = runs_.back();
        if (last.file_offset + last.length == file_offset &&
            length <= std::numeric_limits<std::uint32_t>::max() - last.length) {
            last.length += static_cast<std::uint32_t>(length);
            size_ += length;
            return;
        }
    }
    // A frame is far below four gibibytes (the readers refuse elements past 16 MiB); split one that
    // is not rather than let its length wrap.
    while (length > std::numeric_limits<std::uint32_t>::max()) {
        constexpr std::uint32_t kPiece = std::numeric_limits<std::uint32_t>::max();
        runs_.push_back({.stream_offset = size_, .file_offset = file_offset, .length = kPiece});
        size_ += kPiece;
        file_offset += kPiece;
        length -= kPiece;
    }
    runs_.push_back({.stream_offset = size_,
                     .file_offset = file_offset,
                     .length = static_cast<std::uint32_t>(length)});
    size_ += length;
}

std::size_t ExtentMap::read(ByteSource& file, std::uint64_t offset, std::span<std::byte> out) const {
    if (offset >= size_ || out.empty()) {
        return 0;
    }
    // The last run that begins at or before `offset`.
    auto it = std::upper_bound(
        runs_.begin(), runs_.end(), offset,
        [](std::uint64_t at, const Run& run) { return at < run.stream_offset; });
    --it;
    std::size_t done = 0;
    for (; it != runs_.end() && done < out.size(); ++it) {
        const std::uint64_t into = offset + done - it->stream_offset;
        const std::size_t want =
            std::min<std::size_t>(out.size() - done, static_cast<std::size_t>(it->length - into));
        const std::size_t got = file.read(it->file_offset + into, out.subspan(done, want));
        done += got;
        if (got < want) {
            break;
        }
    }
    return done;
}

namespace {

// The error the batch path words for a container this build cannot demux.
[[nodiscard]] std::string cannot_demux(std::string_view container, std::string_view why) {
    return std::string{container} + " file this build cannot demux (" + std::string{why} + ")";
}

[[nodiscard]] StreamedTrack failed(std::string error) {
    StreamedTrack out;
    out.error = std::move(error);
    return out;
}

[[nodiscard]] StreamedTrack declined_track(std::string_view container, TrackCodec codec,
                                           ContainerFacts facts) {
    StreamedTrack out;
    out.error = std::string{container} + " file whose audio is " + std::string{codec_name(codec)} +
                ", which this program does not read";
    out.declined_codec = codec;
    out.container = std::move(facts);
    return out;
}

// The most of a compressed or decrypted track that is held: its frames are not in the file as they
// are, so there is no place in it to read them from later.
constexpr std::size_t kUnpackedLimit = std::size_t{1} << 30;

[[nodiscard]] StreamedTrack index_matroska(ByteSource& file, const CodecSet& codecs,
                                           const StreamOptions& options) {
    namespace mkv = iclforge::containers::matroska;
    std::vector<std::byte> window(std::max<std::size_t>(options.window_bytes, 4096));
    const std::uint64_t size = file.size();

    // Feeds the file to a reader in windows until the file ends, or `stop` says to; `on_frame`
    // gets each frame's place.
    const auto feed = [&](mkv::Reader& reader, const mkv::Reader::FrameAtFn& on_frame,
                          const auto& stop) -> std::expected<void, mkv::DemuxError> {
        for (std::uint64_t at = 0; at < size && !stop();) {
            const std::size_t got = file.read(at, window);
            if (got == 0) {
                break;
            }
            if (auto pushed =
                    reader.push_at(std::span<const std::byte>{window}.first(got), on_frame);
                !pushed.has_value()) {
                return std::unexpected(pushed.error());
            }
            at += got;
        }
        return reader.finish();
    };

    StreamedTrack out;
    std::size_t frames = 0;
    std::vector<std::byte> unpacked;
    bool too_long = false;
    const auto keys = operator_keys();
    mkv::Reader reader(mkv::ReadOptions{.track_number = options.track.value_or(0),
                                        .auto_select = {.ac3 = codecs.ac3,
                                                        .eac3 = codecs.eac3,
                                                        .truehd = codecs.truehd},
                                        .keys = keys});
    const auto verdict = feed(
        reader,
        [&](std::span<const std::byte> frame, std::uint64_t at) {
            ++frames;
            if (mkv::stored_as_is(reader.track())) {
                out.extents.add(at, frame.size());
            } else if (frame.size() > kUnpackedLimit - unpacked.size()) {
                too_long = true;
            } else {
                unpacked.insert(unpacked.end(), frame.begin(), frame.end());
            }
        },
        [&too_long] { return too_long; });
    if (too_long) {
        return failed(
            cannot_demux("Matroska/WebM",
                         "its audio track is compressed or encrypted, and is over 1 GiB unpacked: "
                         "this program holds one in memory"));
    }
    if (!verdict.has_value()) {
        if (options.track && verdict.error() == mkv::DemuxError::kNoAudioTrack) {
            return failed(no_such_track("Matroska/WebM file", *options.track));
        }
        if (verdict.error() == mkv::DemuxError::kNoAudioTrack && !allows_every_codec(codecs)) {
            // Nothing in a codec the caller can use: look at the Tracks element again with every
            // codec allowed, to say what the file holds. The frames are not wanted.
            mkv::Reader every{mkv::ReadOptions{.keys = keys}};
            const auto looked = feed(
                every, [](std::span<const std::byte>, std::uint64_t) {},
                [&every] { return every.track_found(); });
            (void)looked;
            if (every.track_found()) {
                if (const auto codec = codec_of_matroska(every.track().codec_id)) {
                    return declined_track("Matroska/WebM", *codec,
                                          matroska_facts(every.track(), every.skipped(), 0));
                }
            }
        }
        if (mkv::is_encryption_error(verdict.error())) {
            return failed(refusal_text("Matroska/WebM", std::optional{reader.skipped()},
                                       verdict.error()));
        }
        return failed(cannot_demux("Matroska/WebM", mkv::describe(verdict.error())));
    }
    out.container = matroska_facts(reader.track(), reader.skipped(), frames);
    out.codec = codec_of_matroska(reader.track().codec_id);
    if (options.track && !out.codec) {
        // The reader gives a named track whatever its codec.
        return failed(no_such_track("Matroska/WebM file", *options.track));
    }
    out.trim = trim_from_codec_delay(reader.track(), out.trim_note);
    if (!mkv::stored_as_is(reader.track())) {
        out.unpacked = std::make_shared<MemoryByteSource>(std::move(unpacked));
    }
    return out;
}

[[nodiscard]] StreamedTrack index_mp4(ByteSource& file, const CodecSet& codecs,
                                      const StreamOptions& options) {
    namespace mp4 = iclforge::containers::mp4;
    const auto read_at = [&file](std::uint64_t offset, std::span<std::byte> out) {
        return file.read(offset, out);
    };
    const std::uint64_t size = file.size();

    StreamedTrack out;
    std::vector<mp4::SkippedTrack> skipped;
    std::size_t samples = 0;
    bool join = true;
    // A protected track's samples are not in the file as they are, so they are held here.
    bool decrypted = false;
    bool too_long = false;
    std::vector<std::byte> unpacked;
    Ac4KeyCheck check;
    const mp4::ReadOptions read_options{.track_id = mp4_track_id(options.track),
                                        .auto_select = {.ac3 = codecs.ac3,
                                                        .eac3 = codecs.eac3,
                                                        .ac4 = codecs.ac4,
                                                        .truehd = codecs.truehd},
                                        .keys = operator_keys()};
    const auto track = mp4::demux_seekable_at(
        [&](std::uint64_t offset, std::span<std::byte> bytes) -> std::size_t {
            return too_long ? 0 : read_at(offset, bytes);
        },
        size,
        [&](const mp4::ReadTrack& t) {
            join = t.codec_id != mp4::kCodecAc4;
            decrypted = t.protection.has_value();
        },
        [&](std::span<const std::byte> sample, std::uint64_t at) {
            ++samples;
            if (!decrypted) {
                // AC-4 samples are wrapped one by one when they are read back, so each stays a run.
                out.extents.add(at, sample.size(), join);
            } else if (sample.size() > kUnpackedLimit - std::min(unpacked.size(), kUnpackedLimit)) {
                too_long = true;
            } else if (join) {
                unpacked.insert(unpacked.end(), sample.begin(), sample.end());
            } else {
                check.add(sample);
                append_ac4_sync_frame(unpacked, sample);
            }
        },
        read_options, &skipped);
    if (too_long) {
        return failed(cannot_demux("MP4",
                                   "its audio track is protected, and is over 1 GiB decrypted: "
                                   "this program holds one in memory"));
    }
    if (!track.has_value()) {
        if (options.track && track.error() == mp4::DemuxError::kNoAudioTrack) {
            return failed(no_such_track("MP4 file", *options.track));
        }
        if (track.error() == mp4::DemuxError::kNoAudioTrack && !allows_every_codec(codecs)) {
            // As for Matroska: the track the reader would have taken, found without reading a
            // sample. Once the boxes are read the source answers nothing more.
            bool boxes_done = false;
            std::vector<mp4::SkippedTrack> other;
            mp4::ReadTrack seen;
            const auto every = mp4::demux_seekable_at(
                [&](std::uint64_t offset, std::span<std::byte> bytes) -> std::size_t {
                    return boxes_done ? 0 : file.read(offset, bytes);
                },
                size,
                [&](const mp4::ReadTrack& t) {
                    boxes_done = true;
                    seen = t;
                },
                [](std::span<const std::byte>, std::uint64_t) {},
                mp4::ReadOptions{.keys = read_options.keys}, &other);
            if (every.has_value()) {
                if (const auto codec = codec_of_mp4(seen.codec_id)) {
                    return declined_track("MP4", *codec, mp4_facts(seen, other, 0));
                }
            }
        }
        if (mp4::is_protection_error(track.error())) {
            return failed(refusal_text("MP4", mp4::list_refused_tracks(read_at, size, read_options),
                                       track.error()));
        }
        return failed(cannot_demux("MP4", mp4::describe(track.error())));
    }
    if (check.failed()) {
        return failed("MP4 file this build cannot demux: " + ac4_key_error(*track->protection));
    }
    if (decrypted) {
        out.unpacked = std::make_shared<MemoryByteSource>(std::move(unpacked));
    }
    out.container = mp4_facts(*track, skipped, samples);
    out.codec = codec_of_mp4(track->codec_id);
    if (track->codec_id != mp4::kCodecAc4) {
        out.trim = trim_from_edit_list(*track, out.trim_note);
    }
    return out;
}

}  // namespace

StreamedTrack index_container_track(ByteSource& file, const CodecSet& codecs,
                                    const StreamOptions& options) {
    std::vector<std::byte> head(
        static_cast<std::size_t>(std::min<std::uint64_t>(file.size(), kContainerSniffBytes)));
    head.resize(file.read(0, head));
    switch (sniff_container(head)) {
        case ContainerKind::kUnknown: {
            StreamedTrack out;
            out.bare = true;
            return out;
        }
        case ContainerKind::kMatroska:
            return index_matroska(file, codecs, options);
        case ContainerKind::kMp4: return index_mp4(file, codecs, options);
        case ContainerKind::kMpegTs: {
            StreamedTrack out;
            out.whole_file = true;
            out.container.kind = ContainerKind::kMpegTs;
            return out;
        }
    }
    return failed("unrecognised container");
}

namespace {

// What find_cut_ends() looks at to find the first whole frame: more than keep_whole_frames() looks
// through, so that it is not taken for a whole stream.
constexpr std::size_t kHeadView = 136 * 1024;

// More than any syncframe: 4,096 bytes is the most an E-AC-3 one takes. A header that does not read
// from this many bytes does not read from more.
constexpr std::size_t kFrameView = 8192;

// Whether the source holds nothing but zero bytes from `offset` on.
[[nodiscard]] bool zeros_from(StreamWindow& stream, std::uint64_t offset) {
    while (offset < stream.size()) {
        const auto piece = stream.view(offset, StreamWindow::kDefaultWindowBytes);
        if (piece.empty() ||
            !std::ranges::all_of(piece, [](std::byte b) { return b == std::byte{0}; })) {
            return false;
        }
        offset += piece.size();
    }
    return true;
}

// Whether a frame opens a period, as whole_access_units() reads it: an AC-3 frame, or independent
// substream 0 (A/52 §E2.3.1.2).
[[nodiscard]] bool opens_period(const iclforge::ac3::io::FrameHeader& header) {
    return header.kind == iclforge::ac3::io::StreamKind::kAc3 ||
           (header.strmtyp != iclforge::ac3::eac3::StreamType::kDependent &&
            header.substreamid == 0);
}

// An MP4's AC-4 samples as a stream. A sample is the raw_ac4_frame alone (TS 103 190-2 Annex E.4),
// and a run of the map; each is wrapped in Annex G.3.1's ac4_syncframe as it is read.
class Ac4SampleSource final : public ByteSource {
   public:
    Ac4SampleSource(std::shared_ptr<ByteSource> file, ExtentMap map)
        : file_(std::move(file)), map_(std::move(map)) {
        starts_.reserve(map_.runs() + 1);
        std::uint64_t at = 0;
        for (const ExtentMap::Run& run : map_.all()) {
            starts_.push_back(at);
            at += ac4_sync_frame_size(run.length);
        }
        starts_.push_back(at);
    }

    [[nodiscard]] std::uint64_t size() const override { return starts_.back(); }

    [[nodiscard]] std::size_t read(std::uint64_t offset, std::span<std::byte> out) override {
        std::size_t copied = 0;
        while (copied < out.size() && offset < size()) {
            const auto after = std::ranges::upper_bound(starts_, offset);
            const auto index = static_cast<std::size_t>(after - starts_.begin()) - 1;
            if (!wrap(index)) {
                break;
            }
            const auto from = static_cast<std::size_t>(offset - starts_[index]);
            const std::size_t count = std::min(out.size() - copied, frame_.size() - from);
            std::ranges::copy(std::span<const std::byte>(frame_).subspan(from, count),
                              out.subspan(copied).begin());
            copied += count;
            offset += count;
        }
        return copied;
    }

   private:
    // Makes frame_ the sample `index`, wrapped. False when the file does not hold all of it.
    [[nodiscard]] bool wrap(std::size_t index) {
        if (wrapped_ == index) {
            return true;
        }
        wrapped_.reset();
        const ExtentMap::Run& run = map_.all()[index];
        sample_.resize(run.length);
        if (map_.read(*file_, run.stream_offset, sample_) != run.length) {
            return false;
        }
        frame_.clear();
        append_ac4_sync_frame(frame_, sample_);
        wrapped_ = index;
        return true;
    }

    std::shared_ptr<ByteSource> file_;
    ExtentMap map_;
    // Where each wrapped sample starts, and the end of the last.
    std::vector<std::uint64_t> starts_;
    std::optional<std::size_t> wrapped_;
    std::vector<std::byte> sample_;
    std::vector<std::byte> frame_;
};

}  // namespace

CutEnds find_cut_ends(const std::shared_ptr<ByteSource>& source) {
    StreamWindow stream{source};
    const std::uint64_t size = stream.size();
    const auto view = stream.view(0, kHeadView);
    std::vector<std::byte> head(view.begin(), view.end());
    if (head.size() == size) {
        return keep_whole_frames(head);
    }
    if (has_riff_wave_magic(head) || is_ac4_stream(head) || looks_like_truehd(head)) {
        return {};
    }
    const std::uint64_t start = iclforge::ac3::io::whole_access_units(head).skipped;
    if (start == 0 && !iclforge::ac3::io::read_frame_header(head).has_value()) {
        // No AC-3 or E-AC-3 frame: AC-4, perhaps, whose end is not looked at.
        return {.skipped = keep_whole_frames(head).skipped};
    }

    // The frames, to the last whole one, and the start of the period before the one it is in.
    std::uint64_t at = start;
    std::uint64_t period = start;
    std::uint64_t period_before = start;
    std::size_t frames = 0;
    while (at < size) {
        const auto header = iclforge::ac3::io::read_frame_header(stream.view(at, kFrameView));
        if (!header || at + header->bytes > size) {
            break;
        }
        if (opens_period(*header)) {
            period_before = std::exchange(period, at);
        }
        ++frames;
        at += header->bytes;
    }
    CutEnds cut{.skipped = static_cast<std::size_t>(start)};
    if (at >= size) {
        return cut;
    }
    if (size - at >= kFrameView) {
        // Not a frame cut short. Padding is left out, and damage is left for index_ac3() to report.
        if (frames < 2 || !zeros_from(stream, at)) {
            return {};
        }
        cut.dropped = static_cast<std::size_t>(size - at);
        return cut;
    }
    // Two periods are enough for whole_access_units() to say what of the end to drop.
    const auto end = iclforge::ac3::io::whole_access_units(
        stream.view(period_before, static_cast<std::size_t>(size - period_before)));
    if (end.dropped == 0) {
        return {};
    }
    cut.dropped = end.dropped;
    cut.frame_cut_off = end.frame_cut_off;
    return cut;
}

std::shared_ptr<ByteSource> track_source(std::shared_ptr<ByteSource> file, StreamedTrack track) {
    if (track.unpacked != nullptr) {
        return std::move(track.unpacked);
    }
    if (track.codec == TrackCodec::kAc4 && track.container.kind == ContainerKind::kMp4) {
        return std::make_shared<Ac4SampleSource>(std::move(file), std::move(track.extents));
    }
    return std::make_shared<ExtentSource>(std::move(file), std::move(track.extents));
}

std::vector<std::byte> read_track_bytes(ByteSource& file, const StreamedTrack& track) {
    std::vector<std::byte> out;
    if (track.unpacked != nullptr) {
        out.resize(static_cast<std::size_t>(track.unpacked->size()));
        out.resize(track.unpacked->read(0, out));
        return out;
    }
    if (track.codec != TrackCodec::kAc4 || track.container.kind != ContainerKind::kMp4) {
        out.resize(static_cast<std::size_t>(track.extents.size()));
        out.resize(track.extents.read(file, 0, out));
        return out;
    }
    // An 'ac-4' sample is the raw_ac4_frame alone (TS 103 190-2 Annex E.4): wrapped in Annex
    // G.3.1's ac4_syncframe, as elementary_stream_from_bytes does for the same samples.
    std::vector<std::byte> sample;
    for (const auto& run : track.extents.all()) {
        sample.resize(run.length);
        if (track.extents.read(file, run.stream_offset, sample) != run.length) {
            break;
        }
        append_ac4_sync_frame(out, sample);
    }
    return out;
}

}  // namespace iclforge::apps
