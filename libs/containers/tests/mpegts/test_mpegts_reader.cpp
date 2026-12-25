#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/containers/mpegts/mpegts.hpp"
#include "iclforge/containers/mpegts/reader.hpp"
#include "multi_track_files.hpp"

// The same two halves the Matroska and MP4 reader tests have.
//
// Round-tripping mux()/Writer answers "does the reader understand what this
// project writes" - and for MPEG-TS that is a narrower question than usual,
// because the writer implements only the DVB signalling profile and only the
// 188-byte grid. So the rest build transport streams by hand: ATSC's own
// stream_types, a registration descriptor, the M2TS and 204-byte grids a
// disc rip and a satellite capture arrive on, the unbounded PES length
// broadcast uses, a stream that starts mid-packet, and sections whose CRC
// does not match.

namespace {

using Bytes = std::vector<std::byte>;

void put_u8(Bytes& out, std::uint8_t value) { out.push_back(static_cast<std::byte>(value)); }

void put_u16(Bytes& out, std::uint16_t value) {
    put_u8(out, static_cast<std::uint8_t>(value >> 8));
    put_u8(out, static_cast<std::uint8_t>(value & 0xFF));
}

void put_bytes(Bytes& out, std::span<const std::byte> in) {
    out.insert(out.end(), in.begin(), in.end());
}

// An independent CRC-32/MPEG-2, transcribed from the polynomial rather than
// shared with ts_detail.hpp - a test that stamps its sections with the same
// code the reader checks them with proves only that the two agree.
std::uint32_t crc32(std::span<const std::byte> data) {
    std::uint32_t crc = 0xFFFF'FFFFU;
    for (const auto b : data) {
        crc ^= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(b)) << 24U;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000'0000U) != 0 ? (crc << 1U) ^ 0x04C1'1DB7U : (crc << 1U);
        }
    }
    return crc;
}

void append_crc(Bytes& section) {
    const std::uint32_t value = crc32(section);
    put_u8(section, static_cast<std::uint8_t>(value >> 24U));
    put_u8(section, static_cast<std::uint8_t>((value >> 16U) & 0xFF));
    put_u8(section, static_cast<std::uint8_t>((value >> 8U) & 0xFF));
    put_u8(section, static_cast<std::uint8_t>(value & 0xFF));
}

// One 188-byte TS packet carrying `payload`, padded with an adaptation-field
// stuffing tail when the payload is short.
Bytes ts_packet(std::uint16_t pid, bool unit_start, std::uint8_t& cc,
                std::span<const std::byte> payload) {
    Bytes pkt;
    put_u8(pkt, 0x47);
    put_u16(pkt, static_cast<std::uint16_t>((unit_start ? 0x4000U : 0U) | (pid & 0x1FFFU)));
    const std::size_t budget = 184;
    const bool needs_stuffing = payload.size() < budget;
    put_u8(pkt, static_cast<std::uint8_t>((needs_stuffing ? 0x30U : 0x10U) | (cc & 0x0FU)));
    cc = static_cast<std::uint8_t>((cc + 1) & 0x0FU);
    if (needs_stuffing) {
        const std::size_t adaptation = budget - payload.size() - 1;
        put_u8(pkt, static_cast<std::uint8_t>(adaptation));
        if (adaptation > 0) {
            put_u8(pkt, 0x00);  // flags: nothing set
            for (std::size_t i = 1; i < adaptation; ++i) {
                put_u8(pkt, 0xFF);
            }
        }
    }
    put_bytes(pkt, payload);
    REQUIRE(pkt.size() == 188);
    return pkt;
}

Bytes psi_packet(std::uint16_t pid, std::uint8_t& cc, const Bytes& section) {
    Bytes payload;
    put_u8(payload, 0x00);  // pointer_field
    put_bytes(payload, section);
    return ts_packet(pid, true, cc, payload);
}

Bytes pat_section(std::uint16_t program_number, std::uint16_t pmt_pid) {
    Bytes body;
    put_u16(body, 1);      // transport_stream_id
    put_u8(body, 0xC1);    // version 0, current
    put_u8(body, 0x00);    // section_number
    put_u8(body, 0x00);    // last_section_number
    put_u16(body, program_number);
    put_u16(body, static_cast<std::uint16_t>(0xE000U | (pmt_pid & 0x1FFFU)));

    Bytes section;
    put_u8(section, 0x00);  // table_id
    put_u16(section, static_cast<std::uint16_t>(0xB000U | ((body.size() + 4) & 0x0FFFU)));
    put_bytes(section, body);
    append_crc(section);
    return section;
}

struct EsSpec {
    std::uint8_t stream_type = 0x81;
    std::uint16_t pid = 0x0100;
    Bytes descriptors;
};

Bytes registration(const std::string& format_identifier) {
    Bytes descriptor;
    put_u8(descriptor, 0x05);
    put_u8(descriptor, static_cast<std::uint8_t>(format_identifier.size()));
    for (const char c : format_identifier) {
        put_u8(descriptor, static_cast<std::uint8_t>(c));
    }
    return descriptor;
}

// ISO_639_language_descriptor (ISO/IEC 13818-1 section 2.6.18), with audio_type 0.
Bytes language(const std::string& code) {
    Bytes out{std::byte{0x0A}, std::byte{4}};
    for (const char c : code) {
        out.push_back(static_cast<std::byte>(c));
    }
    out.push_back(std::byte{0});
    return out;
}

Bytes pmt_section(std::uint16_t program_number, std::span<const EsSpec> streams,
                  const Bytes& program_info = {}, std::uint8_t version = 0) {
    Bytes es_loop;
    for (const auto& es : streams) {
        put_u8(es_loop, es.stream_type);
        put_u16(es_loop, static_cast<std::uint16_t>(0xE000U | (es.pid & 0x1FFFU)));
        put_u16(es_loop,
                static_cast<std::uint16_t>(0xF000U | (es.descriptors.size() & 0x0FFFU)));
        put_bytes(es_loop, es.descriptors);
    }

    Bytes body;
    put_u16(body, program_number);
    put_u8(body, static_cast<std::uint8_t>(0xC1U | (static_cast<unsigned>(version) << 1U)));
    put_u8(body, 0x00);
    put_u8(body, 0x00);
    put_u16(body, 0xE100);  // PCR_PID
    put_u16(body, static_cast<std::uint16_t>(0xF000U | program_info.size()));
    put_bytes(body, program_info);
    put_bytes(body, es_loop);

    Bytes section;
    put_u8(section, 0x02);  // table_id
    put_u16(section, static_cast<std::uint16_t>(0xB000U | ((body.size() + 4) & 0x0FFFU)));
    put_bytes(section, body);
    append_crc(section);
    return section;
}

// A PES packet carrying `payload`. length == 0 selects the unbounded form
// broadcast uses, which ends only when the next one starts.
Bytes pes_packet(std::span<const std::byte> payload, bool unbounded) {
    Bytes pes;
    put_u8(pes, 0x00);
    put_u8(pes, 0x00);
    put_u8(pes, 0x01);
    put_u8(pes, 0xBD);  // private_stream_1
    const std::size_t declared = unbounded ? 0 : 3 + payload.size();
    put_u16(pes, static_cast<std::uint16_t>(declared));
    put_u8(pes, 0x84);  // '10' marker + data_alignment_indicator
    put_u8(pes, 0x00);  // no PTS
    put_u8(pes, 0x00);  // PES_header_data_length
    put_bytes(pes, payload);
    return pes;
}

// Slices one PES packet across as many TS packets as it needs.
void emit_pes(Bytes& out, std::uint16_t pid, std::uint8_t& cc, const Bytes& pes) {
    std::size_t at = 0;
    bool first = true;
    while (at < pes.size()) {
        const std::size_t take = std::min<std::size_t>(184, pes.size() - at);
        const auto slice = std::span<const std::byte>{pes}.subspan(at, take);
        const auto pkt = ts_packet(pid, first, cc, slice);
        out.insert(out.end(), pkt.begin(), pkt.end());
        at += take;
        first = false;
    }
}

Bytes frame_of(std::size_t size, std::uint8_t fill) {
    return Bytes(size, static_cast<std::byte>(fill));
}

std::vector<std::span<const std::byte>> views_of(const std::vector<Bytes>& frames) {
    return {frames.begin(), frames.end()};
}

// The elementary stream a set of payloads concatenates to - which is the
// reader's actual contract for MPEG-TS, since a PES payload is not promised
// to be exactly one access unit.
Bytes concat(std::span<const std::span<const std::byte>> payloads) {
    Bytes out;
    for (const auto& payload : payloads) {
        out.insert(out.end(), payload.begin(), payload.end());
    }
    return out;
}

Bytes concat(const std::vector<Bytes>& frames) {
    Bytes out;
    for (const auto& frame : frames) {
        out.insert(out.end(), frame.begin(), frame.end());
    }
    return out;
}

// Re-wraps a 188-byte stream onto one of the other two grids a real capture
// arrives on: M2TS prefixes each packet with a 4-byte arrival timestamp,
// and a DVB recording that kept its error correction appends 16 parity
// bytes.
Bytes to_m2ts(std::span<const std::byte> ts) {
    Bytes out;
    for (std::size_t at = 0; at + 188 <= ts.size(); at += 188) {
        put_u8(out, 0x12);  // an arrival timestamp; its value is nothing to us
        put_u8(out, 0x34);
        put_u8(out, 0x56);
        put_u8(out, 0x78);
        put_bytes(out, ts.subspan(at, 188));
    }
    return out;
}

Bytes to_204(std::span<const std::byte> ts) {
    Bytes out;
    for (std::size_t at = 0; at + 188 <= ts.size(); at += 188) {
        put_bytes(out, ts.subspan(at, 188));
        for (int i = 0; i < 16; ++i) {
            put_u8(out, 0xA5);  // stand-in Reed-Solomon parity
        }
    }
    return out;
}

Bytes read_in_chunks(std::span<const std::byte> file, std::size_t chunk) {
    iclforge::containers::mpegts::Reader reader{};
    Bytes got;
    const auto sink = [&got](std::span<const std::byte> payload) {
        got.insert(got.end(), payload.begin(), payload.end());
    };
    for (std::size_t offset = 0; offset < file.size(); offset += chunk) {
        const auto take = std::min(chunk, file.size() - offset);
        REQUIRE(reader.push(file.subspan(offset, take), sink).has_value());
    }
    REQUIRE(reader.finish(sink).has_value());
    return got;
}

// A complete hand-built stream: PAT, PMT, then one PES per frame.
Bytes build_stream(std::span<const EsSpec> streams, const std::vector<Bytes>& frames,
                   bool unbounded_pes = false, std::uint16_t program_number = 1) {
    std::uint8_t pat_cc = 0;
    std::uint8_t pmt_cc = 0;
    std::uint8_t es_cc = 0;
    constexpr std::uint16_t kPmtPid = 0x1000;

    Bytes out;
    const auto pat = psi_packet(0x0000, pat_cc, pat_section(program_number, kPmtPid));
    out.insert(out.end(), pat.begin(), pat.end());
    const auto pmt = psi_packet(kPmtPid, pmt_cc, pmt_section(program_number, streams));
    out.insert(out.end(), pmt.begin(), pmt.end());
    for (const auto& frame : frames) {
        emit_pes(out, streams.front().pid, es_cc, pes_packet(frame, unbounded_pes));
    }
    return out;
}

}  // namespace

TEST_CASE("MPEG-TS round-trips mux()'s access units", "[mpegts][reader]") {
    const std::vector<Bytes> frames{frame_of(700, 0x11), frame_of(512, 0x22),
                                    frame_of(1024, 0x33), frame_of(64, 0x44)};
    const iclforge::containers::mpegts::AudioTrack track{
        .codec = iclforge::containers::mpegts::AudioCodec::kEac3,
        .sample_rate = 48000,
        .channels = 6,
        .samples_per_frame = 1536};
    const auto file = iclforge::containers::mpegts::mux(track, views_of(frames));
    REQUIRE(file.has_value());

    const auto out = iclforge::containers::mpegts::demux(*file);
    REQUIRE(out.has_value());
    CHECK(out->stream.eac3);
    CHECK(out->stream.packet_size == 188);
    // The writer is the DVB profile: private data plus a descriptor.
    CHECK(out->stream.stream_type == 0x06);
    CHECK(out->stream.signalling == iclforge::containers::mpegts::CodecSignalling::kDvbDescriptor);
    CHECK(out->stream.elementary_pid == 0x0100);
    // mux() writes one access unit per PES, so here - and only here - the
    // payloads line up one-to-one with the frames. The contract is the
    // concatenation, which is what is checked.
    CHECK(concat(out->payloads) == concat(frames));
}

TEST_CASE("MPEG-TS round-trips an AC-3 track and the Writer's own output", "[mpegts][reader]") {
    const std::vector<Bytes> frames{frame_of(400, 0xA1), frame_of(400, 0xA2),
                                    frame_of(400, 0xA3)};
    const iclforge::containers::mpegts::AudioTrack track{
        .codec = iclforge::containers::mpegts::AudioCodec::kAc3,
        .sample_rate = 48000,
        .channels = 2,
        .samples_per_frame = 1536};

    auto writer = iclforge::containers::mpegts::Writer::create(track);
    REQUIRE(writer.has_value());
    Bytes file;
    for (const auto& frame : frames) {
        auto pushed = writer->push(frame);
        REQUIRE(pushed.has_value());
        file.insert(file.end(), pushed->begin(), pushed->end());
    }
    const auto tail = writer->finalize();
    file.insert(file.end(), tail.begin(), tail.end());

    const auto out = iclforge::containers::mpegts::demux(file);
    REQUIRE(out.has_value());
    CHECK_FALSE(out->stream.eac3);
    CHECK(concat(out->payloads) == concat(frames));
}

TEST_CASE("MPEG-TS Reader over arbitrary chunk boundaries matches demux()", "[mpegts][reader]") {
    const std::vector<Bytes> frames{frame_of(700, 0x11), frame_of(3, 0x22), frame_of(1500, 0x33),
                                    frame_of(64, 0x44)};
    const auto file = iclforge::containers::mpegts::mux(
        iclforge::containers::mpegts::AudioTrack{
            .codec = iclforge::containers::mpegts::AudioCodec::kEac3,
            .sample_rate = 48000,
            .channels = 6,
            .samples_per_frame = 1536},
        views_of(frames));
    REQUIRE(file.has_value());

    for (const std::size_t chunk : {std::size_t{1}, std::size_t{7}, std::size_t{188},
                                    std::size_t{997}, file->size()}) {
        INFO("chunk size " << chunk);
        CHECK(read_in_chunks(*file, chunk) == concat(frames));
    }
}

TEST_CASE("MPEG-TS reads every way a PMT names the codec", "[mpegts][reader]") {
    const std::vector<Bytes> frames{frame_of(300, 0x51), frame_of(300, 0x52)};

    SECTION("ATSC stream_type 0x81 is AC-3") {
        const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x81, .pid = 0x0100, .descriptors = {}}};
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE(out.has_value());
        CHECK_FALSE(out->stream.eac3);
        CHECK(out->stream.signalling ==
              iclforge::containers::mpegts::CodecSignalling::kAtscStreamType);
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("ATSC stream_type 0x87 is E-AC-3") {
        const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = {}}};
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE(out.has_value());
        CHECK(out->stream.eac3);
        CHECK(out->stream.signalling ==
              iclforge::containers::mpegts::CodecSignalling::kAtscStreamType);
    }

    SECTION("DVB's Enhanced_AC3_descriptor on a private-data stream_type") {
        Bytes descriptors;
        put_u8(descriptors, 0x7A);
        put_u8(descriptors, 1);
        put_u8(descriptors, 0x00);
        const std::array<EsSpec, 1> streams{
            EsSpec{.stream_type = 0x06, .pid = 0x0100, .descriptors = descriptors}};
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE(out.has_value());
        CHECK(out->stream.eac3);
        CHECK(out->stream.signalling ==
              iclforge::containers::mpegts::CodecSignalling::kDvbDescriptor);
    }

    SECTION("a registration descriptor's 'EAC3' format identifier") {
        Bytes descriptors;
        put_u8(descriptors, 0x05);
        put_u8(descriptors, 4);
        for (const char c : std::string{"EAC3"}) {
            put_u8(descriptors, static_cast<std::uint8_t>(c));
        }
        const std::array<EsSpec, 1> streams{
            EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = descriptors}};
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE(out.has_value());
        CHECK(out->stream.eac3);
    }

    SECTION("a stream this reader has no use for") {
        const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x0F, .pid = 0x0100, .descriptors = {}}};  // AAC ADTS
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
    }

    SECTION("the audio stream is picked out of several") {
        Bytes ac3_descriptor;
        put_u8(ac3_descriptor, 0x6A);
        put_u8(ac3_descriptor, 1);
        put_u8(ac3_descriptor, 0x00);
        const std::array<EsSpec, 3> streams{
            EsSpec{.stream_type = 0x1B, .pid = 0x0101, .descriptors = {}},  // H.264 video
            EsSpec{.stream_type = 0x0F, .pid = 0x0102, .descriptors = {}},  // AAC
            EsSpec{.stream_type = 0x06, .pid = 0x0103, .descriptors = ac3_descriptor},
        };
        // build_stream puts the PES on streams.front()'s PID, so reorder:
        // the AC-3 one has to be first for the frames to land on it.
        const std::array<EsSpec, 3> reordered{streams[2], streams[0], streams[1]};
        const auto out = iclforge::containers::mpegts::demux(build_stream(reordered, frames));
        REQUIRE(out.has_value());
        CHECK(out->stream.elementary_pid == 0x0103);
        CHECK(concat(out->payloads) == concat(frames));
    }
}

TEST_CASE("MPEG-TS reads the M2TS and 204-byte grids", "[mpegts][reader]") {
    const std::vector<Bytes> frames{frame_of(500, 0x71), frame_of(500, 0x72),
                                    frame_of(500, 0x73), frame_of(500, 0x74),
                                    frame_of(500, 0x75), frame_of(500, 0x76)};
    const auto plain = iclforge::containers::mpegts::mux(
        iclforge::containers::mpegts::AudioTrack{
            .codec = iclforge::containers::mpegts::AudioCodec::kEac3,
            .sample_rate = 48000,
            .channels = 6,
            .samples_per_frame = 1536},
        views_of(frames));
    REQUIRE(plain.has_value());

    SECTION("M2TS, as a Blu-ray or AVCHD rip arrives") {
        const auto file = to_m2ts(*plain);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->stream.packet_size == 192);
        CHECK(concat(out->payloads) == concat(frames));
        CHECK(read_in_chunks(file, 333) == concat(frames));
    }

    SECTION("204 bytes, as a capture that kept its parity arrives") {
        const auto file = to_204(*plain);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->stream.packet_size == 204);
        CHECK(concat(out->payloads) == concat(frames));
    }
}

TEST_CASE("MPEG-TS reads the unbounded PES length broadcast uses", "[mpegts][reader]") {
    // PES_packet_length == 0: the packet ends when the next one starts, or
    // when the stream does. The last one is only complete at finish().
    const std::vector<Bytes> frames{frame_of(900, 0x81), frame_of(900, 0x82),
                                    frame_of(900, 0x83)};
    const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = {}}};
    const auto file = build_stream(streams, frames, /*unbounded_pes=*/true);

    const auto out = iclforge::containers::mpegts::demux(file);
    REQUIRE(out.has_value());
    CHECK(concat(out->payloads) == concat(frames));
    // And streamed, where the final packet depends on finish() emitting.
    CHECK(read_in_chunks(file, 188) == concat(frames));
}

TEST_CASE("MPEG-TS locks onto a capture that starts mid-stream", "[mpegts][reader]") {
    // Tuning in late is the normal way a transport stream is acquired: the
    // recording starts wherever the tuner was, not on a packet boundary.
    const std::vector<Bytes> frames{frame_of(600, 0x91), frame_of(600, 0x92)};
    const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = {}}};
    auto file = build_stream(streams, frames);

    Bytes prefixed;
    // 77 bytes of whatever the tuner had, including a decoy sync byte that
    // is not on the grid.
    for (int i = 0; i < 77; ++i) {
        put_u8(prefixed, i == 30 ? 0x47 : static_cast<std::uint8_t>(i));
    }
    prefixed.insert(prefixed.end(), file.begin(), file.end());

    const auto out = iclforge::containers::mpegts::demux(prefixed);
    REQUIRE(out.has_value());
    CHECK(concat(out->payloads) == concat(frames));
}

TEST_CASE("MPEG-TS refuses what it cannot read", "[mpegts][reader]") {
    SECTION("empty input") {
        const auto out = iclforge::containers::mpegts::demux({});
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNotTransportStream);
    }

    SECTION("a Matroska file") {
        Bytes ebml{std::byte{0x1A}, std::byte{0x45}, std::byte{0xDF}, std::byte{0xA3}};
        ebml.resize(4096, std::byte{0x00});
        const auto out = iclforge::containers::mpegts::demux(ebml);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNotTransportStream);
    }

    SECTION("a sync grid but no PAT") {
        std::uint8_t cc = 0;
        Bytes file;
        for (int i = 0; i < 8; ++i) {
            const auto pkt = ts_packet(0x0100, false, cc, frame_of(184, 0x5A));
            file.insert(file.end(), pkt.begin(), pkt.end());
        }
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoProgramme);
    }

    SECTION("a PAT whose CRC does not match is not believed") {
        const std::vector<Bytes> frames{frame_of(300, 0x61)};
        const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = {}}};
        auto file = build_stream(streams, frames);
        // The PAT is the first packet, and - being far smaller than 184
        // bytes - ts_packet() pads it with adaptation-field stuffing ahead
        // of the payload, so the section does not start at a fixed offset
        // from the packet's own start. The packet's LAST byte is always the
        // CRC_32's own last byte regardless of that padding, which is what
        // is flipped here - exactly what a bit error looks like.
        file[187] = static_cast<std::byte>(std::to_integer<std::uint8_t>(file[187]) ^ 0xFF);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoProgramme);
    }

    SECTION("an unbounded PES that never ends is bounded anyway") {
        // The one place a transport stream can ask for unbounded memory: a
        // PES_packet_length of 0 with no further payload_unit_start_indicator
        // ever sent.
        std::uint8_t pat_cc = 0;
        std::uint8_t pmt_cc = 0;
        std::uint8_t es_cc = 0;
        const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = {}}};
        Bytes file;
        const auto pat = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));
        file.insert(file.end(), pat.begin(), pat.end());
        const auto pmt = psi_packet(0x1000, pmt_cc, pmt_section(1, streams));
        file.insert(file.end(), pmt.begin(), pmt.end());
        // One PES start, then thousands of continuation packets.
        emit_pes(file, 0x0100, es_cc, pes_packet(frame_of(100, 0x01), /*unbounded=*/true));
        for (int i = 0; i < 2000; ++i) {
            const auto pkt = ts_packet(0x0100, false, es_cc, frame_of(184, 0xCC));
            file.insert(file.end(), pkt.begin(), pkt.end());
        }
        const auto out = iclforge::containers::mpegts::demux(
            file, iclforge::containers::mpegts::ReadOptions{.max_pes_bytes = 64 * 1024});
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kLimitExceeded);
    }
}

TEST_CASE("MPEG-TS describe() names every demux error", "[mpegts][reader]") {
    for (const auto error : {iclforge::containers::mpegts::DemuxError::kNotTransportStream,
                             iclforge::containers::mpegts::DemuxError::kNoProgramme,
                             iclforge::containers::mpegts::DemuxError::kNoAudioStream,
                             iclforge::containers::mpegts::DemuxError::kMalformed,
                             iclforge::containers::mpegts::DemuxError::kLimitExceeded,
                             iclforge::containers::mpegts::DemuxError::kScrambled,
                             iclforge::containers::mpegts::DemuxError::kSampleAes,
                             iclforge::containers::mpegts::DemuxError::kMissingKey,
                             iclforge::containers::mpegts::DemuxError::kWrongKey,
                             iclforge::containers::mpegts::DemuxError::kUnsupportedScrambling}) {
        CHECK_FALSE(iclforge::containers::mpegts::describe(error).empty());
        CHECK(iclforge::containers::mpegts::describe(error) != "unknown error");
    }
    // DemuxError has an explicit uint8_t underlying type, so a value outside
    // every enumerator is well-defined to construct and switch on - describe()'s
    // fallthrough is reachable this way without invoking any UB to get there.
    CHECK(iclforge::containers::mpegts::describe(
              static_cast<iclforge::containers::mpegts::DemuxError>(200)) == "unknown error");
}

// --- error-path and less-common-shape coverage -----------------------------
//
// Everything below builds a transport stream by hand (bypassing mux()/
// Writer, and often build_stream()'s own PMT/PES shortcuts) to reach a
// hostile-or-merely-unusual layout the round-trip and "reads every way a PMT
// names the codec" tests above never touch.

TEST_CASE("MPEG-TS select_from_pmt handles malformed and foreign shapes", "[mpegts][reader]") {
    const std::vector<Bytes> frames{frame_of(200, 0x81)};

    SECTION("a PMT section too short to hold its own fixed fields") {
        std::uint8_t pat_cc = 0;
        std::uint8_t pmt_cc = 0;
        Bytes file;
        const auto pat = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));
        file.insert(file.end(), pat.begin(), pat.end());
        Bytes short_body{std::byte{0x00}, std::byte{0x01}};
        Bytes section;
        put_u8(section, 0x02);
        put_u16(section, static_cast<std::uint16_t>(0xB000U | ((short_body.size() + 4) & 0x0FFFU)));
        put_bytes(section, short_body);
        append_crc(section);
        const auto pmt = psi_packet(0x1000, pmt_cc, section);
        file.insert(file.end(), pmt.begin(), pmt.end());
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
    }

    SECTION("a private-data stream with a descriptor tag this reader does not know") {
        Bytes descriptors;
        put_u8(descriptors, 0x9B);  // not the AC-3/Enhanced-AC-3 tag
        put_u8(descriptors, 1);
        put_u8(descriptors, 0x00);
        const std::array<EsSpec, 1> streams{
            EsSpec{.stream_type = 0x06, .pid = 0x0100, .descriptors = descriptors}};
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
    }

    SECTION("a registration descriptor shorter than a 4-byte format_identifier") {
        // stream_type 0x06 (private data), not an ATSC one - 0x81/0x87 would
        // match on stream_type alone before the descriptor loop is ever
        // reached, making the malformed descriptor below irrelevant.
        Bytes descriptors;
        put_u8(descriptors, 0x05);
        put_u8(descriptors, 2);
        put_u8(descriptors, 'A');
        put_u8(descriptors, 'C');
        const std::array<EsSpec, 1> streams{
            EsSpec{.stream_type = 0x06, .pid = 0x0100, .descriptors = descriptors}};
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
    }

    SECTION("a registration descriptor naming a format this reader does not recognise") {
        Bytes descriptors;
        put_u8(descriptors, 0x05);
        put_u8(descriptors, 4);
        for (const char c : std::string{"MPGA"}) {
            put_u8(descriptors, static_cast<std::uint8_t>(c));
        }
        const std::array<EsSpec, 1> streams{
            EsSpec{.stream_type = 0x06, .pid = 0x0100, .descriptors = descriptors}};
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
    }

    SECTION("options.program_number rejects a PMT whose own section disagrees with the PAT") {
        // The PAT names programme 5 at pid 0x1000 (matching options below),
        // but the PMT section actually sitting at 0x1000 declares itself
        // programme 7 - select_from_pmt's own check catches what the PAT
        // upstream could not.
        std::uint8_t pat_cc = 0;
        std::uint8_t pmt_cc = 0;
        Bytes file;
        const auto pat = psi_packet(0x0000, pat_cc, pat_section(5, 0x1000));
        file.insert(file.end(), pat.begin(), pat.end());
        const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x81, .pid = 0x0100, .descriptors = {}}};
        const auto pmt = psi_packet(0x1000, pmt_cc, pmt_section(7, streams));
        file.insert(file.end(), pmt.begin(), pmt.end());
        const auto out = iclforge::containers::mpegts::demux(
            file, iclforge::containers::mpegts::ReadOptions{.program_number = 5});
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
    }
}

TEST_CASE("MPEG-TS select_from_pat handles more than one programme entry", "[mpegts][reader]") {
    std::uint8_t pat_cc = 0;
    std::uint8_t pmt_cc = 0;
    std::uint8_t es_cc = 0;
    Bytes body;
    put_u16(body, 1);
    put_u8(body, 0xC1);
    put_u8(body, 0x00);
    put_u8(body, 0x00);
    put_u16(body, 0);          // program_number 0: the network_PID, not a programme
    put_u16(body, 0xE0AB);     // network_PID, irrelevant to a reader
    put_u16(body, 3);          // program_number 3
    put_u16(body, 0xE000U | 0x1000U);
    Bytes section;
    put_u8(section, 0x00);
    put_u16(section, static_cast<std::uint16_t>(0xB000U | ((body.size() + 4) & 0x0FFFU)));
    put_bytes(section, body);
    append_crc(section);

    Bytes file;
    const auto pat = psi_packet(0x0000, pat_cc, section);
    file.insert(file.end(), pat.begin(), pat.end());
    const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x81, .pid = 0x0100, .descriptors = {}}};
    const auto pmt = psi_packet(0x1000, pmt_cc, pmt_section(3, streams));
    file.insert(file.end(), pmt.begin(), pmt.end());
    const std::vector<Bytes> frames{frame_of(200, 0x91)};
    emit_pes(file, 0x0100, es_cc, pes_packet(frames.front(), false));

    const auto out = iclforge::containers::mpegts::demux(file);
    REQUIRE(out.has_value());
    CHECK(out->stream.program_number == 3);
    CHECK(concat(out->payloads) == concat(frames));
}

namespace {

// A PAT that lists several programmes, as {program_number, PMT PID}.
Bytes pat_of(std::span<const std::pair<std::uint16_t, std::uint16_t>> programmes) {
    Bytes section = pat_section(0, 0);
    section.resize(8);  // the header, up to the programme loop
    for (const auto& [number, pmt_pid] : programmes) {
        put_u16(section, number);
        put_u16(section, static_cast<std::uint16_t>(0xE000U | pmt_pid));
    }
    section[2] = static_cast<std::byte>(section.size() + 4 - 3);
    append_crc(section);
    return section;
}

// The same section with current_next_indicator 0: the one that will apply next.
Bytes not_yet_current(Bytes section) {
    section.resize(section.size() - 4);
    section[5] &= std::byte{0xFE};
    append_crc(section);
    return section;
}

void append(Bytes& out, const Bytes& in) { out.insert(out.end(), in.begin(), in.end()); }

}  // namespace

TEST_CASE("MPEG-TS takes the first programme that has audio it reads", "[mpegts][reader]") {
    std::uint8_t cc = 0;
    std::uint8_t es_cc = 0;
    const std::array<std::pair<std::uint16_t, std::uint16_t>, 3> programmes{
        {{1, 0x1000}, {2, 0x1001}, {3, 0x1002}}};
    const std::array<EsSpec, 1> aac{EsSpec{.stream_type = 0x0F, .pid = 0x0100, .descriptors = {}}};
    const std::array<EsSpec, 1> ac3{EsSpec{.stream_type = 0x81, .pid = 0x0200, .descriptors = {}}};
    const std::vector<Bytes> frames{frame_of(200, 0x91)};

    Bytes file;
    append(file, psi_packet(0x0000, cc, pat_of(programmes)));
    // Programme 1 has no audio this reader can use, and 2 is listed and never sent, as in a
    // recording of one programme that kept the multiplex's whole PAT.
    append(file, psi_packet(0x1000, cc, pmt_section(1, aac)));
    append(file, psi_packet(0x1002, cc, pmt_section(3, ac3)));
    emit_pes(file, 0x0200, es_cc, pes_packet(frames.front(), false));

    const auto out = iclforge::containers::mpegts::demux(file);
    REQUIRE(out.has_value());
    CHECK(out->stream.program_number == 3);
    CHECK(out->stream.pmt_pid == 0x1002);
    CHECK(concat(out->payloads) == concat(frames));

    // A programme asked for by number is that one or nothing.
    const auto first = iclforge::containers::mpegts::demux(file, {.program_number = 1});
    REQUIRE_FALSE(first.has_value());
    CHECK(first.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
}

TEST_CASE("MPEG-TS reads PSI sections wherever they lie in the packets", "[mpegts][reader]") {
    std::uint8_t pat_cc = 0;
    std::uint8_t pmt_cc = 0;
    std::uint8_t es_cc = 0;
    // A PMT too long for one packet, then a short section of another table on the same PID.
    Bytes descriptors;
    put_u8(descriptors, 0x80);
    put_u8(descriptors, 200);
    descriptors.resize(202);
    const std::array<EsSpec, 1> streams{
        EsSpec{.stream_type = 0x81, .pid = 0x0100, .descriptors = descriptors}};
    const Bytes pmt = pmt_section(1, streams);
    REQUIRE(pmt.size() > 183);
    Bytes other{std::byte{0x42}, std::byte{0xB0}, std::byte{0x06}, std::byte{0x00}, std::byte{0x01}};
    append_crc(other);
    const std::vector<Bytes> frames{frame_of(200, 0x91)};

    Bytes file = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));

    SECTION("a section whose tail shares its packet with the start of the next") {
        Bytes head{std::byte{0}};
        put_bytes(head, std::span<const std::byte>{pmt}.first(183));
        append(file, ts_packet(0x1000, true, pmt_cc, head));
        Bytes tail{static_cast<std::byte>(pmt.size() - 183)};  // pointer_field: past the tail
        put_bytes(tail, std::span<const std::byte>{pmt}.subspan(183));
        append(tail, other);
        append(file, ts_packet(0x1000, true, pmt_cc, tail));
    }
    SECTION("a section that starts after another in the same packet") {
        Bytes payload{std::byte{0}};
        append(payload, other);
        const std::size_t fits = 184 - payload.size();
        put_bytes(payload, std::span<const std::byte>{pmt}.first(fits));
        append(file, ts_packet(0x1000, true, pmt_cc, payload));
        append(file, ts_packet(0x1000, false, pmt_cc, std::span<const std::byte>{pmt}.subspan(fits)));
    }
    SECTION("a section whose length field is split between packets") {
        // A section of another table, as long as leaves room for two bytes after it.
        Bytes payload{std::byte{0}, std::byte{0x43}, std::byte{0xB0}, std::byte{184 - 2 - 4}};
        payload.resize(184 - 2);
        put_bytes(payload, std::span<const std::byte>{pmt}.first(2));
        append(file, ts_packet(0x1000, true, pmt_cc, payload));
        append(file, ts_packet(0x1000, false, pmt_cc,
                               std::span<const std::byte>{pmt}.subspan(2, 184)));
        append(file, ts_packet(0x1000, false, pmt_cc, std::span<const std::byte>{pmt}.subspan(186)));
    }

    emit_pes(file, 0x0100, es_cc, pes_packet(frames.front(), false));
    const auto out = iclforge::containers::mpegts::demux(file);
    REQUIRE(out.has_value());
    CHECK(out->stream.elementary_pid == 0x0100);
    CHECK(concat(out->payloads) == concat(frames));
}

TEST_CASE("MPEG-TS does not act on a PAT or PMT that is not current yet", "[mpegts][reader]") {
    std::uint8_t pat_cc = 0;
    std::uint8_t pmt_cc = 0;
    std::uint8_t es_cc = 0;
    const std::array<EsSpec, 1> now{EsSpec{.stream_type = 0x81, .pid = 0x0100, .descriptors = {}}};
    const std::array<EsSpec, 1> next{EsSpec{.stream_type = 0x81, .pid = 0x0101, .descriptors = {}}};
    const std::vector<Bytes> frames{frame_of(200, 0x91)};

    Bytes file = psi_packet(0x0000, pat_cc, not_yet_current(pat_section(9, 0x1009)));
    append(file, psi_packet(0x0000, pat_cc, pat_section(1, 0x1000)));
    append(file, psi_packet(0x1000, pmt_cc, not_yet_current(pmt_section(1, next))));
    append(file, psi_packet(0x1000, pmt_cc, pmt_section(1, now)));
    emit_pes(file, 0x0100, es_cc, pes_packet(frames.front(), false));

    const auto out = iclforge::containers::mpegts::demux(file);
    REQUIRE(out.has_value());
    CHECK(out->stream.program_number == 1);
    CHECK(out->stream.elementary_pid == 0x0100);
    CHECK(concat(out->payloads) == concat(frames));
}

TEST_CASE("MPEG-TS drops the second copy of a packet sent twice", "[mpegts][reader]") {
    const std::array<EsSpec, 1> streams{
        EsSpec{.stream_type = 0x81, .pid = 0x0100, .descriptors = {}}};
    std::vector<Bytes> frames;
    for (std::uint8_t i = 0; i < 4; ++i) {
        frames.push_back(frame_of(500, static_cast<std::uint8_t>(0x20 + i)));
    }
    const Bytes clean = build_stream(streams, frames);

    SECTION("every packet of the stream") {
        Bytes twice;
        for (std::size_t at = 0; at < clean.size(); at += 188) {
            const auto packet = std::span<const std::byte>{clean}.subspan(at, 188);
            put_bytes(twice, packet);
            put_bytes(twice, packet);
        }
        const auto out = iclforge::containers::mpegts::demux(twice);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
        CHECK(read_in_chunks(twice, 191) == concat(frames));
    }
    SECTION("two packets with the same bytes and their own counters are both data") {
        // 500 bytes of one value make middle packets that differ in the counter alone.
        const auto out = iclforge::containers::mpegts::demux(clean);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }
}

TEST_CASE("MPEG-TS parse_packet drops what it cannot use without losing the rest",
         "[mpegts][reader]") {
    const auto with_extra_packet_before = [](Bytes extra) {
        const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = {}}};
        const std::vector<Bytes> frames{frame_of(200, 0xA1)};
        auto file = build_stream(streams, frames);
        extra.insert(extra.end(), file.begin(), file.end());
        return std::pair{extra, frames};
    };

    SECTION("a null-PID packet is skipped") {
        std::uint8_t cc = 0;
        auto [file, frames] = with_extra_packet_before(ts_packet(0x1FFF, false, cc, frame_of(184, 0xFF)));
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("an adaptation-field-only packet (no payload) is skipped") {
        Bytes pkt;
        put_u8(pkt, 0x47);
        put_u16(pkt, 0x0000);
        put_u8(pkt, 0x20);  // adaptation_field_control = 0b10: adaptation only
        put_u8(pkt, 183);   // adaptation_length fills the rest of the packet
        put_u8(pkt, 0x00);
        Bytes stuffing(182, std::byte{0xFF});
        pkt.insert(pkt.end(), stuffing.begin(), stuffing.end());
        REQUIRE(pkt.size() == 188);
        auto [file, frames] = with_extra_packet_before(pkt);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("an adaptation_length that runs off the packet is dropped") {
        Bytes pkt;
        put_u8(pkt, 0x47);
        put_u16(pkt, 0x0000);
        put_u8(pkt, 0x30);  // adaptation_field_control = 0b11: both
        put_u8(pkt, 250);   // far past what 188 bytes can hold
        Bytes rest(183, std::byte{0x00});
        pkt.insert(pkt.end(), rest.begin(), rest.end());
        REQUIRE(pkt.size() == 188);
        auto [file, frames] = with_extra_packet_before(pkt);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("an adaptation field that consumes the whole packet leaves no payload") {
        Bytes pkt;
        put_u8(pkt, 0x47);
        put_u16(pkt, 0x0000);
        put_u8(pkt, 0x30);
        put_u8(pkt, 183);  // 5 + 183 == 188: no room left for a payload byte
        Bytes rest(183, std::byte{0x00});
        pkt.insert(pkt.end(), rest.begin(), rest.end());
        REQUIRE(pkt.size() == 188);
        auto [file, frames] = with_extra_packet_before(pkt);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("a packet whose sync byte has slipped is dropped, not fatal") {
        // Still a full 188 bytes (a genuinely wrong-sized slice can't reach
        // parse_packet at all - walk() only ever hands it a fixed-size
        // window), just with byte 0 corrupted, so the grid stays aligned
        // for every packet after it.
        std::uint8_t cc = 0;
        auto slipped = ts_packet(0x0100, false, cc, frame_of(184, 0x00));
        slipped[0] = std::byte{0x00};
        auto [file, frames] = with_extra_packet_before(slipped);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }
}

TEST_CASE("MPEG-TS PES reassembly handles a malformed or empty start", "[mpegts][reader]") {
    const std::array<EsSpec, 1> streams{EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = {}}};

    SECTION("a PES payload under 6 bytes at unit_start carries no start code to check") {
        std::uint8_t pat_cc = 0;
        std::uint8_t pmt_cc = 0;
        std::uint8_t es_cc = 0;
        Bytes file;
        const auto pat = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));
        file.insert(file.end(), pat.begin(), pat.end());
        const auto pmt = psi_packet(0x1000, pmt_cc, pmt_section(1, streams));
        file.insert(file.end(), pmt.begin(), pmt.end());
        const auto short_start = ts_packet(0x0100, true, es_cc, frame_of(3, 0x00));
        file.insert(file.end(), short_start.begin(), short_start.end());
        const std::vector<Bytes> frames{frame_of(200, 0xB1)};
        emit_pes(file, 0x0100, es_cc, pes_packet(frames.front(), false));

        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("a payload_unit_start packet without a real PES start code is dropped") {
        std::uint8_t pat_cc = 0;
        std::uint8_t pmt_cc = 0;
        std::uint8_t es_cc = 0;
        Bytes file;
        const auto pat = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));
        file.insert(file.end(), pat.begin(), pat.end());
        const auto pmt = psi_packet(0x1000, pmt_cc, pmt_section(1, streams));
        file.insert(file.end(), pmt.begin(), pmt.end());
        const auto bad_start = ts_packet(0x0100, true, es_cc, frame_of(184, 0xEE));
        file.insert(file.end(), bad_start.begin(), bad_start.end());
        const std::vector<Bytes> frames{frame_of(200, 0xB2)};
        emit_pes(file, 0x0100, es_cc, pes_packet(frames.front(), false));

        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("a non-unit-start packet before any PES has opened is dropped") {
        std::uint8_t pat_cc = 0;
        std::uint8_t pmt_cc = 0;
        std::uint8_t es_cc = 0;
        Bytes file;
        const auto pat = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));
        file.insert(file.end(), pat.begin(), pat.end());
        const auto pmt = psi_packet(0x1000, pmt_cc, pmt_section(1, streams));
        file.insert(file.end(), pmt.begin(), pmt.end());
        const auto stray = ts_packet(0x0100, false, es_cc, frame_of(184, 0xDD));
        file.insert(file.end(), stray.begin(), stray.end());
        const std::vector<Bytes> frames{frame_of(200, 0xB3)};
        emit_pes(file, 0x0100, es_cc, pes_packet(frames.front(), false));

        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("a PES that never reaches its own 9-byte header before the stream ends") {
        std::uint8_t pat_cc = 0;
        std::uint8_t pmt_cc = 0;
        std::uint8_t es_cc = 0;
        Bytes file;
        const auto pat = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));
        file.insert(file.end(), pat.begin(), pat.end());
        const auto pmt = psi_packet(0x1000, pmt_cc, pmt_section(1, streams));
        file.insert(file.end(), pmt.begin(), pmt.end());
        // Exactly 6 bytes: enough to pass the start-code check and open a
        // PES (unbounded form, PES_packet_length == 0), but nowhere near
        // emit_pes's own 9-byte minimum header - the stream simply ends
        // with the PES still open and too short to say anything about.
        Bytes truncated_pes{std::byte{0x00}, std::byte{0x00}, std::byte{0x01},
                            std::byte{0xBD}, std::byte{0x00}, std::byte{0x00}};
        const auto pkt = ts_packet(0x0100, true, es_cc, truncated_pes);
        file.insert(file.end(), pkt.begin(), pkt.end());

        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->payloads.empty());
    }

    SECTION("a PES header whose own fields fill the packet leaves no payload") {
        std::uint8_t pat_cc = 0;
        std::uint8_t pmt_cc = 0;
        std::uint8_t es_cc = 0;
        Bytes file;
        const auto pat = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));
        file.insert(file.end(), pat.begin(), pat.end());
        const auto pmt = psi_packet(0x1000, pmt_cc, pmt_section(1, streams));
        file.insert(file.end(), pmt.begin(), pmt.end());
        // PES_packet_length == 3, header_data_length == 0: the declared
        // length (9 bytes total: the 6 fixed bytes + this 3) is exactly the
        // fixed header's own size, so pes_want is reached the instant the
        // header itself arrives and emit_pes finds nothing past offset 9.
        Bytes header_only{std::byte{0x00}, std::byte{0x00}, std::byte{0x01}, std::byte{0xBD},
                          std::byte{0x00}, std::byte{0x03}, std::byte{0x84}, std::byte{0x00},
                          std::byte{0x00}};
        const auto pkt = ts_packet(0x0100, true, es_cc, header_only);
        file.insert(file.end(), pkt.begin(), pkt.end());
        const std::vector<Bytes> frames{frame_of(200, 0xB4)};
        emit_pes(file, 0x0100, es_cc, pes_packet(frames.front(), false));

        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }
}

TEST_CASE("MPEG-TS finish_verdict distinguishes no-PAT from a PAT naming no programme",
         "[mpegts][reader]") {
    // A PAT that parses fine (real CRC, table_id) but whose only entry is
    // program_number 0 (the network_PID, not a programme) - saw_pat becomes
    // true without ever setting have_pmt_pid, unlike the "no PAT at all"
    // case in the "refuses what it cannot read" TEST_CASE above.
    std::uint8_t pat_cc = 0;
    Bytes body;
    put_u16(body, 1);
    put_u8(body, 0xC1);
    put_u8(body, 0x00);
    put_u8(body, 0x00);
    put_u16(body, 0);       // program_number 0
    put_u16(body, 0xE0AB);  // network_PID
    Bytes section;
    put_u8(section, 0x00);
    put_u16(section, static_cast<std::uint16_t>(0xB000U | ((body.size() + 4) & 0x0FFFU)));
    put_bytes(section, body);
    append_crc(section);

    Bytes file;
    const auto pat = psi_packet(0x0000, pat_cc, section);
    file.insert(file.end(), pat.begin(), pat.end());
    // find_sync needs at least two packets on the grid to lock at all (see
    // the "very short capture" test below) - one more filler packet, not a
    // second PAT, so the ONLY thing that ever set saw_pat is the section above.
    std::uint8_t filler_cc = 0;
    const auto filler = ts_packet(0x2000, false, filler_cc, frame_of(184, 0x5A));
    file.insert(file.end(), filler.begin(), filler.end());

    const auto out = iclforge::containers::mpegts::demux(file);
    REQUIRE_FALSE(out.has_value());
    CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoProgramme);
}

TEST_CASE("MPEG-TS find_sync locks onto a very short capture", "[mpegts][reader]") {
    // Fewer than kSyncConfirmations (5) packets are present - only 3 here -
    // which is still believed once at least two lined up.
    std::uint8_t cc = 0;
    Bytes file;
    for (int i = 0; i < 3; ++i) {
        const auto pkt = ts_packet(0x0100, false, cc, frame_of(184, 0x33));
        file.insert(file.end(), pkt.begin(), pkt.end());
    }
    const auto out = iclforge::containers::mpegts::demux(file);
    // No PAT ever arrives, but sync itself must have locked (not
    // kNotTransportStream) for the verdict to reach the programme check.
    REQUIRE_FALSE(out.has_value());
    CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNoProgramme);
}

TEST_CASE("MPEG-TS gives up on a sync search past its own budget", "[mpegts][reader]") {
    Bytes file(2048, std::byte{0x00});  // no 0x47 anywhere
    const auto out = iclforge::containers::mpegts::demux(
        file, iclforge::containers::mpegts::ReadOptions{.max_sync_search_bytes = 512});
    REQUIRE_FALSE(out.has_value());
    CHECK(out.error() == iclforge::containers::mpegts::DemuxError::kNotTransportStream);
}

TEST_CASE("MPEG-TS Reader surfaces a walk error directly from push()", "[mpegts][reader]") {
    // walk() always keeps a 204*kSyncConfirmations (1020-byte) tail that
    // might still hold the start of a grid, counting only what it drops
    // beyond that against the search budget - so the pushed chunk has to be
    // bigger than that tail for one push() to exceed a small budget outright.
    iclforge::containers::mpegts::Reader reader{
        iclforge::containers::mpegts::ReadOptions{.max_sync_search_bytes = 64}};
    const Bytes garbage(1200, std::byte{0x00});  // no 0x47 anywhere
    const auto sink = [](std::span<const std::byte>) {};
    const auto pushed = reader.push(garbage, sink);
    REQUIRE_FALSE(pushed.has_value());
    CHECK(pushed.error() == iclforge::containers::mpegts::DemuxError::kNotTransportStream);
}

TEST_CASE("MPEG-TS reads the service descriptor back through mux()/demux()",
         "[mpegts][reader][service]") {
    const std::vector<Bytes> frames{frame_of(300, 0x11)};

    SECTION("DVB E-AC-3: an associated service with asvc and substreams round-trips") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kEac3,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536};
        track.service.bsmod = 2;  // visually impaired
        track.service.bsid = 16;
        track.service.mix_metadata = true;
        track.service.asvc = 0x05;  // main services 0 and 2
        track.service.associated_substreams[0] = {
            .present = true, .bsmod = 3, .bsmod_present = true};
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames));
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        const auto& service = *out->stream.service;
        CHECK(service.bsmod == 2);
        CHECK(service.bsmod_present);
        CHECK(service.bsid == 16);
        CHECK(service.mix_metadata);
        CHECK_FALSE(service.mainid.has_value());
        REQUIRE(service.asvc.has_value());
        CHECK(*service.asvc == 0x05);
        CHECK(service.associated_substreams[0].present);
        CHECK(service.associated_substreams[0].bsmod == 3);
        CHECK_FALSE(service.associated_substreams[1].present);
        CHECK((service.independent_substreams & 0x02) != 0);  // I1 present
    }

    SECTION("DVB AC-3: a main service round-trips, full_service resolves to Table D.4's pin") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kAc3,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536};
        track.service.bsmod = 0;  // complete main
        track.service.bsid = 8;
        // full_service left std::nullopt: Table D.4 pins CM to 1 regardless,
        // which is exactly what the wire's own resolved bit reads back as -
        // there is no wire state distinguishing "explicit true" from "CM's
        // own pinned default", so the parser reports the resolved value.
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames));
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        CHECK(out->stream.service->bsmod == 0);
        REQUIRE(out->stream.service->full_service.has_value());
        CHECK(*out->stream.service->full_service);
        CHECK_FALSE(out->stream.service->mainid.has_value());
        CHECK_FALSE(out->stream.service->asvc.has_value());
    }

    SECTION("ATSC E-AC-3: an associated service with asvc and substreams round-trips") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kEac3,
            .sample_rate = 48000,
            .channels = 6,
            .samples_per_frame = 1536};
        track.service.bsmod = 5;  // commentary
        track.service.bsid = 16;
        track.service.asvc = 0x01;
        track.service.associated_substreams[1] = {
            .present = true, .bsmod = 4, .bsmod_present = true};
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames),
                                      iclforge::containers::mpegts::MuxOptions{.profile = iclforge::containers::mpegts::BroadcastProfile::kAtsc});
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        const auto& service = *out->stream.service;
        CHECK(service.bsmod == 5);
        CHECK(service.bsid == 16);
        REQUIRE(service.asvc.has_value());
        CHECK(*service.asvc == 0x01);
        CHECK(service.associated_substreams[1].present);
        CHECK(service.associated_substreams[1].bsmod == 4);
    }

    SECTION("ATSC AC-3: a main service with mainid, priority and sample_rate_code round-trips") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kAc3,
            .sample_rate = 44100,
            .channels = 2,
            .samples_per_frame = 1536};
        track.service.bsmod = 0;
        track.service.bsid = 8;
        track.service.sample_rate_code = 1;  // 44.1 kHz, Table A4.2
        track.service.mainid = 3;
        track.service.priority = 2;
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames),
                                      iclforge::containers::mpegts::MuxOptions{.profile = iclforge::containers::mpegts::BroadcastProfile::kAtsc});
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        REQUIRE(out->stream.service->mainid.has_value());
        CHECK(*out->stream.service->mainid == 3);
        CHECK(out->stream.service->priority == 2);
        CHECK(out->stream.service->sample_rate_code == 1);
        CHECK_FALSE(out->stream.service->asvc.has_value());
    }

    SECTION("ATSC AC-3: the plain 3-byte form (no association) still parses") {
        const iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kAc3,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536};
        const auto file = iclforge::containers::mpegts::mux(
            track, views_of(frames),
            iclforge::containers::mpegts::MuxOptions{
                .profile = iclforge::containers::mpegts::BroadcastProfile::kAtsc});
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        CHECK(out->stream.service->bsmod == 0);
        CHECK_FALSE(out->stream.service->mainid.has_value());
        CHECK_FALSE(out->stream.service->asvc.has_value());
    }

    SECTION("a registration-descriptor-signalled stream has no A/52 descriptor to read") {
        Bytes descriptors;
        put_u8(descriptors, 0x05);
        put_u8(descriptors, 4);
        for (const char c : std::string{"EAC3"}) {
            put_u8(descriptors, static_cast<std::uint8_t>(c));
        }
        const std::array<EsSpec, 1> streams{
            EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = descriptors}};
        const auto out = iclforge::containers::mpegts::demux(build_stream(streams, frames));
        REQUIRE(out.has_value());
        CHECK_FALSE(out->stream.service.has_value());
    }

    SECTION("an AC-4 stream has no A/52 descriptor to read") {
        const iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kAc4,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 2048};
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames));
        REQUIRE(file.has_value());
        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        CHECK_FALSE(out->stream.service.has_value());
    }

    // The sections above cross DVB/ATSC with mainid XOR asvc XOR neither, one
    // codec each - these fill in the remaining corners of that grid, so
    // every one of the four parsers' mainid_flag/asvc_flag/extended branches
    // (parse_dvb_ac3_descriptor et al. in mpegts.cpp) is actually exercised
    // rather than merely reachable in principle.

    SECTION("DVB AC-3: mainid round-trips (the DVB E-AC-3 section above only covers asvc)") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kAc3,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536};
        track.service.bsmod = 0;
        track.service.mainid = 4;
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames));
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        REQUIRE(out->stream.service->mainid.has_value());
        CHECK(*out->stream.service->mainid == 4);
        CHECK_FALSE(out->stream.service->asvc.has_value());
    }

    SECTION("DVB AC-3: an associated service's asvc round-trips") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kAc3,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536};
        track.service.bsmod = 4;  // dialogue
        track.service.asvc = 0x02;
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames));
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        CHECK(out->stream.service->bsmod == 4);
        REQUIRE(out->stream.service->asvc.has_value());
        CHECK(*out->stream.service->asvc == 0x02);
        CHECK_FALSE(out->stream.service->mainid.has_value());
    }

    SECTION("DVB E-AC-3: mainid round-trips (the section above only covers asvc)") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kEac3,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536};
        track.service.bsmod = 0;
        track.service.mainid = 1;
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames));
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        REQUIRE(out->stream.service->mainid.has_value());
        CHECK(*out->stream.service->mainid == 1);
    }

    SECTION("ATSC AC-3: an associated service's asvc round-trips (svc >= 0x2 branch)") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kAc3,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536};
        track.service.bsmod = 3;  // hearing impaired
        track.service.asvc = 0x08;
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames),
                                      iclforge::containers::mpegts::MuxOptions{.profile = iclforge::containers::mpegts::BroadcastProfile::kAtsc});
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        CHECK(out->stream.service->bsmod == 3);
        REQUIRE(out->stream.service->asvc.has_value());
        CHECK(*out->stream.service->asvc == 0x08);
    }

    SECTION("ATSC AC-3: acmod 1+1 takes the langcod2 branch (num_channels_field == 0)") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kAc3,
            .sample_rate = 48000,
            .channels = 2,
            .samples_per_frame = 1536};
        track.service.acmod = 0;  // A/52 Table 5.8's own code for 1+1 (dual mono)
        track.service.bsmod = 0;
        track.service.mainid = 2;  // forces the extended form past langcod2
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames),
                                      iclforge::containers::mpegts::MuxOptions{.profile = iclforge::containers::mpegts::BroadcastProfile::kAtsc});
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        REQUIRE(out->stream.service->mainid.has_value());
        CHECK(*out->stream.service->mainid == 2);
    }

    SECTION("ATSC E-AC-3: mainid round-trips (the section above only covers asvc)") {
        iclforge::containers::mpegts::AudioTrack track{
            .codec = iclforge::containers::mpegts::AudioCodec::kEac3,
            .sample_rate = 48000,
            .channels = 6,
            .samples_per_frame = 1536};
        track.service.bsmod = 0;
        track.service.mainid = 5;
        track.service.priority = 1;
        const auto file = iclforge::containers::mpegts::mux(track, views_of(frames),
                                      iclforge::containers::mpegts::MuxOptions{.profile = iclforge::containers::mpegts::BroadcastProfile::kAtsc});
        REQUIRE(file.has_value());

        const auto out = iclforge::containers::mpegts::demux(*file);
        REQUIRE(out.has_value());
        REQUIRE(out->stream.service.has_value());
        REQUIRE(out->stream.service->mainid.has_value());
        CHECK(*out->stream.service->mainid == 5);
        CHECK(out->stream.service->priority == 1);
    }
}

// parse_service_descriptor called directly against hand-built bytes, the
// same reasoning test_mpegts.cpp's own write-side tests use for the
// builders it mirrors: a round trip through mux() can never produce a
// truncated or empty descriptor, so the bounds checks in each of the four
// parsers (mpegts.cpp) need their own malformed input, not a well-formed
// one that merely differs in content.
TEST_CASE("MPEG-TS parse_service_descriptor rejects truncated and unknown input",
         "[mpegts][reader][service]") {
    // Tags, mirrored from mpegts.cpp's own (unexported) constants rather
    // than re-declared with ICLFORGE_CONTAINERS_EXPORT: 0x6A/0x7A/0x81/0xCC are this
    // module's own public wire values (EN 300 468 Annex D.2/D.4, A/52
    // Annex A §A4.3, Annex G §G3.5), not implementation details.
    constexpr std::uint8_t kDvbAc3 = 0x6A;
    constexpr std::uint8_t kDvbEac3 = 0x7A;
    constexpr std::uint8_t kAtscAc3 = 0x81;
    constexpr std::uint8_t kAtscEac3 = 0xCC;

    SECTION("an unrecognised tag is refused, not guessed at") {
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(0x9B, Bytes{std::byte{0x00}})
                .has_value());
    }

    SECTION("DVB AC-3: an empty body") {
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbAc3, {}).has_value());
    }

    SECTION("DVB AC-3: component_type_flag set but the byte is missing") {
        const Bytes body{std::byte{0x80}};  // component_type_flag alone
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbAc3, body).has_value());
    }

    SECTION("DVB AC-3: bsid_flag set but the byte is missing") {
        const Bytes body{std::byte{0x40}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbAc3, body).has_value());
    }

    SECTION("DVB AC-3: mainid_flag set but the byte is missing") {
        const Bytes body{std::byte{0x20}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbAc3, body).has_value());
    }

    SECTION("DVB AC-3: asvc_flag set but the byte is missing") {
        const Bytes body{std::byte{0x10}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbAc3, body).has_value());
    }

    SECTION("DVB E-AC-3: an empty body") {
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbEac3, {}).has_value());
    }

    SECTION("DVB E-AC-3: component_type_flag set but the byte is missing") {
        const Bytes body{std::byte{0x80}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbEac3, body).has_value());
    }

    SECTION("DVB E-AC-3: bsid_flag set but the byte is missing") {
        const Bytes body{std::byte{0x40}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbEac3, body).has_value());
    }

    SECTION("DVB E-AC-3: mainid_flag set but the byte is missing") {
        const Bytes body{std::byte{0x20}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbEac3, body).has_value());
    }

    SECTION("DVB E-AC-3: asvc_flag set but the byte is missing") {
        const Bytes body{std::byte{0x10}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbEac3, body).has_value());
    }

    SECTION("DVB E-AC-3: substream1_flag set but the byte is missing") {
        const Bytes body{std::byte{0x04}};  // substream1_flag alone
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kDvbEac3, body).has_value());
    }

    SECTION("ATSC AC-3: a body shorter than the fixed 3-byte prefix") {
        const Bytes body{std::byte{0x00}, std::byte{0x00}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kAtscAc3, body).has_value());
    }

    SECTION("ATSC AC-3: longer than 3 bytes but the association byte never arrives") {
        // fscod/bsid, bit_rate_code/dsurmod, svc/num_channels/full_service,
        // then langcod - exactly 4 bytes, one short of the mainid/asvcflags
        // byte the 4th byte's own length implies should follow.
        const Bytes body{std::byte{0x00}, std::byte{0x00}, std::byte{0x08}, std::byte{0xFF}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kAtscAc3, body).has_value());
    }

    SECTION("ATSC E-AC-3: a body shorter than the fixed 3-byte prefix") {
        const Bytes body{std::byte{0x00}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kAtscEac3, body).has_value());
    }

    SECTION("ATSC E-AC-3: mainid_flag set but the byte is missing") {
        const Bytes body{std::byte{0x20}, std::byte{0x00}, std::byte{0x10}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kAtscEac3, body).has_value());
    }

    SECTION("ATSC E-AC-3: asvc_flag set but the byte is missing") {
        const Bytes body{std::byte{0x10}, std::byte{0x00}, std::byte{0x10}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kAtscEac3, body).has_value());
    }

    SECTION("ATSC E-AC-3: substream1_flag set but the byte is missing") {
        const Bytes body{std::byte{0x04}, std::byte{0x00}, std::byte{0x10}};
        CHECK_FALSE(
            iclforge::containers::mpegts::parse_service_descriptor(kAtscEac3, body).has_value());
    }
}

TEST_CASE("MPEG-TS round-trips an AC-4 track", "[mpegts][reader][ac4]") {
    const std::vector<Bytes> frames{frame_of(700, 0x1A), frame_of(512, 0x2B),
                                    frame_of(280, 0x3C)};
    const iclforge::containers::mpegts::AudioTrack track{
        .codec = iclforge::containers::mpegts::AudioCodec::kAc4,
        .sample_rate = 48000,
        .channels = 2,
        .samples_per_frame = 2048};
    const auto file = iclforge::containers::mpegts::mux(track, views_of(frames));
    REQUIRE(file.has_value());

    const auto out = iclforge::containers::mpegts::demux(*file);
    REQUIRE(out.has_value());
    CHECK(out->stream.ac4);
    CHECK_FALSE(out->stream.eac3);
    CHECK(out->stream.stream_type == 0x06);
    CHECK(out->stream.signalling ==
          iclforge::containers::mpegts::CodecSignalling::kDvbExtensionDescriptor);
    // The payload passes through untouched - the reader never frames it.
    CHECK(concat(out->payloads) == concat(frames));
}

namespace {

// Sets transport_scrambling_control (the top two bits of header byte 3) on every packet of `pid`
// from packet number `first` on.
Bytes scrambled(Bytes ts, std::uint16_t pid, std::uint8_t control, std::size_t first = 0) {
    for (std::size_t at = 0; at + 188 <= ts.size(); at += 188) {
        const auto packet_pid = static_cast<std::uint16_t>(
            ((std::to_integer<std::uint16_t>(ts[at + 1]) & 0x1FU) << 8U) |
            std::to_integer<std::uint16_t>(ts[at + 2]));
        if (packet_pid == pid && at / 188 >= first) {
            const auto byte3 = std::to_integer<std::uint8_t>(ts[at + 3]);
            ts[at + 3] = static_cast<std::byte>((byte3 & 0x3FU) | (static_cast<unsigned>(control) << 6U));
        }
    }
    return ts;
}

}  // namespace

TEST_CASE("MPEG-TS refuses an audio PID whose packets are scrambled",
          "[mpegts][reader][scrambled]") {
    using iclforge::containers::mpegts::DemuxError;
    // The packet bits are the only thing that says the payload is ciphertext; the PES parse
    // would take it for audio, and the demuxed stream would be noise with exit code 0 (G5).
    const std::array<EsSpec, 1> streams{
        EsSpec{.stream_type = 0x87, .pid = 0x0100, .descriptors = {}}};
    const std::vector<Bytes> frames{frame_of(300, 0x61), frame_of(300, 0x62), frame_of(300, 0x63)};
    const auto clear = build_stream(streams, frames);

    SECTION("the clear stream reads, as before") {
        const auto out = iclforge::containers::mpegts::demux(clear);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("any non-zero control on the audio PID is a refusal") {
        for (const int control : {1, 2, 3}) {
            CAPTURE(control);
            const auto file = scrambled(clear, 0x0100, static_cast<std::uint8_t>(control));
            const auto out = iclforge::containers::mpegts::demux(file);
            REQUIRE_FALSE(out.has_value());
            // 1 is reserved (ETSI TS 100 289 Table 1): no control word can be right for it.
            CHECK(out.error() == (control == 1 ? DemuxError::kUnsupportedScrambling
                                               : DemuxError::kScrambled));
        }
    }

    SECTION("a scrambling_descriptor that names another algorithm is a refusal, with any key") {
        // EN 300 468 section 6.2.32: 0x01 and 0x02 are DVB-CSA, 0x10 is DVB-CISSA version 1.
        for (const int mode : {0x01, 0x02, 0x10}) {
            CAPTURE(mode);
            const Bytes descriptor{std::byte{0x65}, std::byte{1}, static_cast<std::byte>(mode)};
            std::uint8_t cc = 0;
            auto file = clear;
            const auto pmt = psi_packet(0x1000, cc, pmt_section(1, streams, descriptor));
            std::ranges::copy(pmt, file.begin() + 188);
            file = scrambled(file, 0x0100, 2);
            const auto out = iclforge::containers::mpegts::demux(file);
            REQUIRE_FALSE(out.has_value());
            CHECK(out.error() == (mode == 0x10 ? DemuxError::kScrambled
                                               : DemuxError::kUnsupportedScrambling));
        }
    }

    SECTION("a packet marked as damaged is dropped, not believed") {
        // transport_error_indicator: the scrambling bits may be among the wrong ones.
        std::uint8_t cc = 0;
        Bytes damaged = ts_packet(0x0100, false, cc, frame_of(184, 0x5A));
        damaged[1] |= std::byte{0x80};
        damaged[3] |= std::byte{0xC0};
        Bytes file = clear;
        file.insert(file.begin() + (2 * 188), damaged.begin(), damaged.end());
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }

    SECTION("the streaming Reader stops at the first scrambled packet") {
        // Packets 0 and 1 are the PAT and PMT; the audio starts at 2, so the first PES is
        // clear and delivered when the second starts, and the scrambling begins in the second.
        const auto file = scrambled(clear, 0x0100, 2, /*first=*/5);
        iclforge::containers::mpegts::Reader reader{};
        const auto sink = [](std::span<const std::byte>) {};
        std::optional<DemuxError> error;
        for (std::size_t offset = 0; offset < file.size() && !error; offset += 188) {
            const auto pushed =
                reader.push(std::span<const std::byte>{file}.subspan(offset, 188), sink);
            if (!pushed.has_value()) {
                error = pushed.error();
            }
        }
        REQUIRE(error.has_value());
        CHECK(*error == DemuxError::kScrambled);
    }

    SECTION("scrambling on another PID is not this stream's") {
        // A second elementary stream the PMT does not name, scrambled: not the audio, not read.
        std::uint8_t other_cc = 0;
        Bytes file = clear;
        const auto extra = ts_packet(0x0200, false, other_cc, frame_of(184, 0x5A));
        file.insert(file.end(), extra.begin(), extra.end());
        file = scrambled(file, 0x0200, 2);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(frames));
    }
}

// A Blu-ray remux has TrueHD first and AC-3 or E-AC-3 after it. Auto-selection takes the first
// stream of a codec it reads; AutoSelect lets a caller that cannot use one of them have the next.
TEST_CASE("MPEG-TS auto-selection passes over a codec that ReadOptions::auto_select leaves out",
          "[mpegts][reader][truehd]") {
    using iclforge::containers::mpegts::AutoSelect;
    using iclforge::containers::mpegts::ReadOptions;
    namespace mt = iclforge::test::multi_track;
    const Bytes truehd_a = frame_of(80, 0x31);
    const Bytes truehd_b = frame_of(96, 0x33);
    const Bytes eac3_a = frame_of(120, 0x32);
    const Bytes eac3_b = frame_of(130, 0x34);
    const std::array<mt::Track, 3> tracks{
        mt::Track{.codec = mt::Codec::kTruehd, .channels = 8, .units = {truehd_a, truehd_b}},
        mt::Track{.codec = mt::Codec::kEac3, .channels = 6, .units = {eac3_a, eac3_b}},
        mt::Track{.codec = mt::Codec::kAc3, .channels = 6, .units = {eac3_b}}};
    const Bytes file = mt::mpegts_file(tracks);

    SECTION("by default the first stream is taken, TrueHD, as it was") {
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(out->stream.elementary_pid == 0x100);
        CHECK(out->stream.truehd);
        CHECK(concat(out->payloads) == concat(std::vector<Bytes>{truehd_a, truehd_b}));
    }

    SECTION("without TrueHD the next stream is taken") {
        const ReadOptions options{.auto_select = AutoSelect{.truehd = false}};
        const auto out = iclforge::containers::mpegts::demux(file, options);
        REQUIRE(out.has_value());
        CHECK(out->stream.elementary_pid == 0x101);
        CHECK_FALSE(out->stream.truehd);
        CHECK(out->stream.eac3);
        CHECK(concat(out->payloads) == concat(std::vector<Bytes>{eac3_a, eac3_b}));

        // The streaming reader makes the same choice.
        iclforge::containers::mpegts::Reader reader{options};
        Bytes got;
        const auto sink = [&got](std::span<const std::byte> payload) {
            got.insert(got.end(), payload.begin(), payload.end());
        };
        for (std::size_t offset = 0; offset < file.size(); offset += 97) {
            REQUIRE(reader
                        .push(std::span<const std::byte>{file}.subspan(
                                  offset, std::min<std::size_t>(97, file.size() - offset)),
                              sink)
                        .has_value());
        }
        REQUIRE(reader.finish(sink).has_value());
        CHECK(got == concat(std::vector<Bytes>{eac3_a, eac3_b}));
    }

    SECTION("each codec can be left out in turn") {
        const auto without_eac3 = iclforge::containers::mpegts::demux(
            file, ReadOptions{.auto_select = AutoSelect{.eac3 = false, .truehd = false}});
        REQUIRE(without_eac3.has_value());
        CHECK(without_eac3->stream.elementary_pid == 0x102);
        CHECK_FALSE(without_eac3->stream.eac3);
        const auto nothing = iclforge::containers::mpegts::demux(
            file, ReadOptions{.auto_select = AutoSelect{.ac3 = false,
                                                        .eac3 = false,
                                                        .ac4 = false,
                                                        .truehd = false}});
        REQUIRE_FALSE(nothing.has_value());
        CHECK(nothing.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
    }
}

TEST_CASE("MPEG-TS lists the programme's other audio streams, and reads the one asked for by its PID",
          "[mpegts][reader]") {
    using iclforge::containers::mpegts::ReadOptions;
    namespace mt = iclforge::test::multi_track;
    const Bytes english = frame_of(120, 0x32);
    const Bytes french = frame_of(130, 0x34);
    const Bytes plain = frame_of(90, 0x36);
    const std::array<mt::Track, 3> tracks{
        mt::Track{.codec = mt::Codec::kEac3, .units = {english, english}, .language = "eng"},
        mt::Track{.codec = mt::Codec::kAc3, .units = {french, french}, .language = "fra"},
        mt::Track{.codec = mt::Codec::kAc3, .units = {plain}}};
    const Bytes file = mt::mpegts_file(tracks);

    const auto first = iclforge::containers::mpegts::demux(file);
    REQUIRE(first.has_value());
    CHECK(first->stream.elementary_pid == 0x100);
    CHECK(first->stream.language == "eng");
    REQUIRE(first->others.size() == 2);
    CHECK(first->others[0].elementary_pid == 0x101);
    CHECK(first->others[0].language == "fra");
    CHECK_FALSE(first->others[0].eac3);
    CHECK(first->others[1].elementary_pid == 0x102);
    CHECK(first->others[1].language.empty());

    // Whatever auto_select says, which is for the automatic choice.
    const ReadOptions second{.auto_select = {.ac3 = false}, .elementary_pid = 0x101};
    const auto chosen = iclforge::containers::mpegts::demux(file, second);
    REQUIRE(chosen.has_value());
    CHECK(chosen->stream.elementary_pid == 0x101);
    CHECK(concat(chosen->payloads) == concat(std::vector<Bytes>{french, french}));
    REQUIRE(chosen->others.size() == 2);
    CHECK(chosen->others[0].elementary_pid == 0x100);

    iclforge::containers::mpegts::Reader reader{second};
    Bytes got;
    const auto sink = [&got](std::span<const std::byte> payload) {
        got.insert(got.end(), payload.begin(), payload.end());
    };
    REQUIRE(reader.push(file, sink).has_value());
    REQUIRE(reader.finish(sink).has_value());
    CHECK(got == concat(std::vector<Bytes>{french, french}));
    CHECK(reader.others().size() == 2);

    const auto absent =
        iclforge::containers::mpegts::demux(file, ReadOptions{.elementary_pid = 0x222});
    REQUIRE_FALSE(absent.has_value());
    CHECK(absent.error() == iclforge::containers::mpegts::DemuxError::kNoAudioStream);
}

TEST_CASE("MPEG-TS reads the codec names of Blu-ray and of an AC-4 registration",
          "[mpegts][reader][ac4]") {
    using iclforge::containers::mpegts::CodecSignalling;
    const std::vector<Bytes> frames{frame_of(300, 0x51), frame_of(300, 0x52)};
    const auto stream = [&frames](const EsSpec& es, const Bytes& program_info) {
        std::uint8_t cc = 0;
        std::uint8_t es_cc = 0;
        Bytes out = psi_packet(0x0000, cc, pat_section(1, 0x1000));
        cc = 0;
        put_bytes(out, psi_packet(0x1000, cc, pmt_section(1, std::array{es}, program_info)));
        for (const auto& frame : frames) {
            emit_pes(out, es.pid, es_cc, pes_packet(frame, false));
        }
        return out;
    };

    SECTION("0x84 and 0xA1 are E-AC-3 under the HDMV registration") {
        for (const std::uint8_t type : {std::uint8_t{0x84}, std::uint8_t{0xA1}}) {
            CAPTURE(type);
            const EsSpec es{.stream_type = type, .pid = 0x1100, .descriptors = {}};
            const auto out = iclforge::containers::mpegts::demux(stream(es, registration("HDMV")));
            REQUIRE(out.has_value());
            CHECK(out->stream.eac3);
            CHECK(out->stream.signalling == CodecSignalling::kHdmvStreamType);
            CHECK(concat(out->payloads) == concat(frames));

            // Without it the values are anybody's.
            CHECK_FALSE(iclforge::containers::mpegts::demux(stream(es, {})).has_value());
        }
    }

    SECTION("an 'AC-4' registration with no AC-4_descriptor") {
        const EsSpec es{.stream_type = 0x06, .pid = 0x0100, .descriptors = registration("AC-4")};
        const auto out = iclforge::containers::mpegts::demux(stream(es, {}));
        REQUIRE(out.has_value());
        CHECK(out->stream.ac4);
        CHECK_FALSE(out->stream.eac3);
        CHECK(out->stream.signalling == CodecSignalling::kRegistrationDescriptor);
        CHECK(concat(out->payloads) == concat(frames));
    }
}

TEST_CASE("MPEG-TS follows a programme map that changes", "[mpegts][reader]") {
    const EsSpec ac3{.stream_type = 0x81, .pid = 0x0100, .descriptors = {}};
    const EsSpec ac3_moved{.stream_type = 0x81, .pid = 0x0200, .descriptors = {}};
    const EsSpec eac3{.stream_type = 0x87, .pid = 0x0300, .descriptors = {}};
    const Bytes a = frame_of(300, 0x51);
    const Bytes b = frame_of(300, 0x52);
    const Bytes c = frame_of(300, 0x53);
    std::uint8_t pmt_cc = 0;
    std::map<std::uint16_t, std::uint8_t> es_cc;
    std::uint8_t pat_cc = 0;
    Bytes file = psi_packet(0x0000, pat_cc, pat_section(1, 0x1000));
    const auto pmt = [&](std::span<const EsSpec> streams, std::uint8_t version,
                         std::uint16_t program = 1) {
        put_bytes(file, psi_packet(0x1000, pmt_cc, pmt_section(program, streams, {}, version)));
    };
    const auto audio = [&](std::uint16_t pid, const Bytes& frame, bool unbounded = false) {
        emit_pes(file, pid, es_cc[pid], pes_packet(frame, unbounded));
    };

    SECTION("the audio moves to another PID") {
        for (const bool unbounded : {false, true}) {
            CAPTURE(unbounded);
            const std::size_t start = file.size();
            pmt(std::array{ac3}, 0);
            audio(0x0100, a, unbounded);
            pmt(std::array{ac3_moved}, 1);
            audio(0x0100, b, unbounded);  // what was still to come on the old PID
            audio(0x0200, c, unbounded);
            audio(0x0100, a);  // nobody's now
            const auto out = iclforge::containers::mpegts::demux(file);
            REQUIRE(out.has_value());
            CHECK(concat(out->payloads) == concat(std::vector<Bytes>{a, b, c}));
            CHECK(out->stream.elementary_pid == 0x0200);
            CHECK_FALSE(out->stream.codec_changed);
            CHECK(read_in_chunks(file, 61) == concat(std::vector<Bytes>{a, b, c}));
            file.resize(start);
            es_cc.clear();
            pmt_cc = 0;
        }
    }

    SECTION("the move waits for the start of a PES packet") {
        pmt(std::array{ac3}, 0);
        audio(0x0100, a);
        pmt(std::array{ac3_moved}, 1);
        // The new PID is met half-way through a PES packet, and the old one still has one.
        Bytes cut;
        emit_pes(cut, 0x0200, es_cc[0x0200], pes_packet(c, false));
        REQUIRE(cut.size() > 188);
        file.insert(file.end(), cut.begin() + 188, cut.end());
        audio(0x0100, b);
        audio(0x0200, c);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(std::vector<Bytes>{a, b, c}));
        CHECK(out->stream.elementary_pid == 0x0200);
    }

    SECTION("a stream listed ahead of the one being read does not take its place") {
        pmt(std::array{ac3}, 0);
        audio(0x0100, a);
        pmt(std::array{ac3_moved, ac3}, 1);
        audio(0x0200, c);
        audio(0x0100, b);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(std::vector<Bytes>{a, b}));
        CHECK(out->stream.elementary_pid == 0x0100);
    }

    SECTION("a PID that the new map gives to another stream is not read on") {
        // To another codec this reads, and to video, which it does not (H.264, stream_type 0x1B).
        for (const std::uint8_t type : {std::uint8_t{0x87}, std::uint8_t{0x1B}}) {
            for (const bool unbounded : {false, true}) {
                CAPTURE(static_cast<int>(type), unbounded);
                const std::size_t start = file.size();
                const EsSpec other{.stream_type = type, .pid = 0x0100, .descriptors = {}};
                pmt(std::array{ac3}, 0);
                audio(0x0100, a, unbounded);
                pmt(std::array{other, ac3_moved}, 1);
                audio(0x0100, b, unbounded);
                audio(0x0100, b, unbounded);
                audio(0x0200, c);
                const auto out = iclforge::containers::mpegts::demux(file);
                REQUIRE(out.has_value());
                CHECK(concat(out->payloads) == concat(std::vector<Bytes>{a, c}));
                CHECK(out->stream.elementary_pid == 0x0200);
                // And it is read again when a later map gives it back.
                pmt(std::array{other}, 2);
                audio(0x0200, b);
                pmt(std::array{ac3}, 3);
                audio(0x0100, a);
                const auto back = iclforge::containers::mpegts::demux(file);
                REQUIRE(back.has_value());
                CHECK(concat(back->payloads) == concat(std::vector<Bytes>{a, c, b, a}));
                file.resize(start);
                es_cc.clear();
                pmt_cc = 0;
            }
        }
    }

    SECTION("another codec is reported and not joined on") {
        pmt(std::array{ac3}, 0);
        audio(0x0100, a);
        pmt(std::array{eac3}, 1);
        audio(0x0300, b);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == a);
        CHECK_FALSE(out->stream.eac3);
        CHECK(out->stream.codec_changed);

        // It comes back, on the PID it moved to.
        pmt(std::array{ac3_moved}, 2);
        audio(0x0200, c);
        const auto back = iclforge::containers::mpegts::demux(file);
        REQUIRE(back.has_value());
        CHECK(concat(back->payloads) == concat(std::vector<Bytes>{a, c}));
        CHECK_FALSE(back->stream.codec_changed);
    }

    SECTION("a stream in another language does not go on from this one") {
        const EsSpec english{.stream_type = 0x81, .pid = 0x0100, .descriptors = language("eng")};
        const EsSpec french{.stream_type = 0x81, .pid = 0x0200, .descriptors = language("fra")};
        const EsSpec english_moved{
            .stream_type = 0x81, .pid = 0x0300, .descriptors = language("eng")};
        pmt(std::array{english}, 0);
        audio(0x0100, a);
        pmt(std::array{french}, 1);
        audio(0x0200, b);
        pmt(std::array{french, english_moved}, 2);
        audio(0x0200, b);
        audio(0x0300, c);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(std::vector<Bytes>{a, c}));
        CHECK(out->stream.elementary_pid == 0x0300);
        CHECK_FALSE(out->stream.codec_changed);
        CHECK_FALSE(out->stream.language_changed);

        // While the new map has the other language alone, the audio has ended.
        pmt(std::array{french}, 3);
        audio(0x0200, b);
        const auto ended = iclforge::containers::mpegts::demux(file);
        REQUIRE(ended.has_value());
        CHECK(concat(ended->payloads) == concat(std::vector<Bytes>{a, c}));
        CHECK(ended->stream.language == "eng");
        CHECK(ended->stream.language_changed);
        CHECK_FALSE(ended->stream.codec_changed);
    }

    SECTION("the same language is taken before a stream that names none") {
        const auto es = [](std::uint16_t pid, const std::string& code) {
            return EsSpec{.stream_type = 0x81,
                          .pid = pid,
                          .descriptors = code.empty() ? Bytes{} : language(code)};
        };
        struct Case {
            std::string before;
            std::string first;
            std::string second;
            std::uint16_t taken;
        };
        for (const Case& map : {Case{"eng", "", "eng", 0x0300}, Case{"eng", "und", "ENG", 0x0300},
                                Case{"eng", "fra", "", 0x0300}, Case{"eng", "fra", "und", 0x0300},
                                Case{"und", "fra", "deu", 0x0200}, Case{"", "fra", "", 0x0300}}) {
            CAPTURE(map.before, map.first, map.second);
            const std::size_t start = file.size();
            pmt(std::array{es(0x0100, map.before)}, 0);
            audio(0x0100, a);
            pmt(std::array{es(0x0200, map.first), es(0x0300, map.second)}, 1);
            audio(0x0200, b);
            audio(0x0300, b);
            const auto out = iclforge::containers::mpegts::demux(file);
            REQUIRE(out.has_value());
            CHECK(concat(out->payloads) == concat(std::vector<Bytes>{a, b}));
            CHECK(out->stream.elementary_pid == map.taken);
            CHECK_FALSE(out->stream.language_changed);
            file.resize(start);
            es_cc.clear();
            pmt_cc = 0;
        }
    }

    SECTION("another programme's map on the same PID changes nothing") {
        pmt(std::array{ac3}, 0);
        audio(0x0100, a);
        pmt(std::array{ac3_moved}, 0, 2);
        audio(0x0200, c);
        audio(0x0100, b);
        const auto out = iclforge::containers::mpegts::demux(file);
        REQUIRE(out.has_value());
        CHECK(concat(out->payloads) == concat(std::vector<Bytes>{a, b}));
    }
}
