#include "iclforge/containers/mpegts/reader.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/containers/mpegts/mpegts.hpp"
#include "ts_detail.hpp"

namespace iclforge::containers::mpegts {

namespace {

using namespace detail;

// The three packet grids in the wild. 188 is ISO/IEC 13818-1's own; 192 is
// M2TS (a Blu-ray/AVCHD rip, each packet prefixed by a 4-byte arrival
// timestamp); 204 is a DVB recording that kept its Reed-Solomon parity. The
// sync byte sits at the START of the 188 and 204 forms and 4 bytes into the
// 192 one, so a grid is identified by where 0x47 repeats, not by file size.
struct Grid {
    std::size_t stride = 0;  // bytes from one packet to the next
    std::size_t offset = 0;  // where the sync byte sits within a stride
};

constexpr std::array<Grid, 3> kGrids{Grid{188, 0}, Grid{192, 4}, Grid{204, 0}};

// How many consecutive packets must line up before the grid is believed.
// Five is enough that a stray 0x47 in payload cannot fake it (the odds of
// four more landing exactly a stride apart are about one in 2^32) and few
// enough that a capture starting mid-packet still locks within one PES.
constexpr int kSyncConfirmations = 5;

[[nodiscard]] std::uint8_t byte_at(std::span<const std::byte> data, std::size_t at) {
    return std::to_integer<std::uint8_t>(data[at]);
}

// Finds the packet grid: the first position where a sync byte repeats at a
// consistent stride. Returns the grid and the absolute offset of the first
// packet's own first byte (which for M2TS is 4 before the sync byte).
struct SyncLock {
    Grid grid;
    std::size_t start = 0;
    bool found = false;
};

[[nodiscard]] SyncLock find_sync(std::span<const std::byte> data, std::size_t limit) {
    const std::size_t search_end = std::min(data.size(), limit);
    for (std::size_t at = 0; at < search_end; ++at) {
        if (byte_at(data, at) != kSyncByte) {
            continue;
        }
        for (const auto grid : kGrids) {
            if (at < grid.offset) {
                continue;
            }
            bool ok = true;
            for (int i = 1; i < kSyncConfirmations; ++i) {
                const std::size_t next = at + (grid.stride * static_cast<std::size_t>(i));
                if (next >= data.size()) {
                    // Fewer than kSyncConfirmations packets are present. A
                    // short file is not a broken one, so accept what lined
                    // up rather than demanding a length the input may not
                    // have - but only if at least two did, which still rules
                    // out a lone stray 0x47.
                    ok = i >= 2;
                    break;
                }
                if (byte_at(data, next) != kSyncByte) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                return SyncLock{grid, at - grid.offset, true};
            }
        }
    }
    return SyncLock{};
}

// --- PSI ---------------------------------------------------------------------

// The last packet of one PID that carried a payload, for telling a repeat of it
// from new data. ISO/IEC 13818-1 §2.4.3.3 lets a multiplexer send a packet
// twice: the second has the same continuity_counter and, its PCR apart, the
// same bytes. Both are compared, so a stream whose writer never moves the
// counter still reads.
struct LastPacket {
    std::array<std::byte, kTsPacketSize> payload{};
    std::size_t size = 0;
    std::uint8_t continuity_counter = 0;

    [[nodiscard]] bool repeated_by(std::span<const std::byte> next, std::uint8_t counter) {
        if (size == next.size() && continuity_counter == counter &&
            std::equal(next.begin(), next.end(), payload.begin())) {
            // Twice is the limit, so a third is data again.
            size = 0;
            return true;
        }
        std::copy(next.begin(), next.end(), payload.begin());
        size = next.size();
        continuity_counter = counter;
        return false;
    }
};

// A section being reassembled across packets. PAT and PMT as this project
// writes them fit in one packet; a real multiplexer's may not, and a PMT
// with a long descriptor loop routinely does not.
struct SectionBuffer {
    std::vector<std::byte> bytes;
    std::size_t want = 0;  // total section length once known, 0 while unknown
    bool collecting = false;

    void reset() {
        bytes.clear();
        want = 0;
        collecting = false;
    }
};

// A PID the PAT gives for a programme's PMT, and the PMT as it arrives.
struct Programme {
    std::uint16_t pmt_pid = 0;
    SectionBuffer section;
    LastPacket last;
};

// How many programmes are followed: as many as one PAT section can list
// (ISO/IEC 13818-1 §2.4.4.3, a section_length of 1021), and a bound on what a
// hostile PAT can make the reader hold.
constexpr std::size_t kMaxProgrammes = 253;

[[nodiscard]] bool section_crc_ok(std::span<const std::byte> section) {
    // Annex B: the CRC covers the section including its own CRC field, and
    // the result over the whole thing is zero when it matches.
    return section.size() >= 4 && crc32_mpeg2(section) == 0;
}

// Whether a complete section is one to act on. A section whose CRC fails is
// thrown away rather than parsed: a transport stream is designed to survive bit
// errors, so a damaged PMT is an ordinary event, and believing one would mean
// locking onto a wrong PID for the rest of the file. A section whose
// current_next_indicator is 0 is well formed but describes the stream as it
// will be, not as it is (§2.4.4.5, §2.4.4.9).
[[nodiscard]] bool section_applies(std::span<const std::byte> section, std::uint8_t table_id) {
    return section.size() > 5 && byte_at(section, 0) == table_id &&
           (byte_at(section, 5) & 0x01U) != 0 && section_crc_ok(section);
}

// ISO/IEC 13818-1 §2.4.4.3: table_id(8), then section_syntax_indicator(1),
// '0'(1), reserved(2), section_length(12) - the length counting from just
// after itself to the end of CRC_32.
[[nodiscard]] std::size_t section_total_length(std::span<const std::byte> head) {
    const std::size_t declared =
        ((static_cast<std::size_t>(byte_at(head, 1)) & 0x0FU) << 8U) | byte_at(head, 2);
    return declared + 3;
}

}  // namespace

std::string_view describe(DemuxError error) {
    switch (error) {
        case DemuxError::kNotTransportStream:
            return "not a transport stream: no 188/192/204-byte sync grid found";
        case DemuxError::kNoProgramme:
            return "no PAT, or no PMT for the programme it named";
        case DemuxError::kNoAudioStream:
            return "the programme map holds no AC-3/E-AC-3 elementary stream";
        case DemuxError::kMalformed:
            return "malformed PES or PSI section layout";
        case DemuxError::kLimitExceeded:
            return "a PES packet or PSI section beyond the reader's limits";
        case DemuxError::kScrambled:
            return "the audio stream is scrambled: a packet has transport_scrambling_control "
                   "set, its payload is ciphertext and descrambling is not supported";
    }
    return "unknown error";
}

namespace detail {

// Everything the walk carries between calls: demux() keeps one on the stack
// and runs it once, Reader owns one across push()es, so both drive the same
// parser.
// The members are in the order that explains them; there is one of these a reader, so the padding
// does not matter.
// NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding)
struct ReaderState {
    ReadOptions options;

    Grid grid{};
    bool synced = false;
    // Bytes consumed looking for the grid, so the search gives up at
    // max_sync_search_bytes across chunks rather than per chunk.
    std::uint64_t searched = 0;

    bool saw_pat = false;
    std::vector<Programme> programmes;

    ReadStream stream;
    std::vector<ReadStream> others;
    bool stream_found = false;
    // Where a later PMT says the programme's audio goes on. Taken up when the first PES packet
    // starts there: until then the old PID may still have some to come.
    std::optional<ReadStream> next_stream;
    // A later PMT gives the PID being read to another stream, so nothing that starts there is ours.
    bool pid_reassigned = false;
    // The CRC_32 of the PMT section acted on last, so that its repeats cost nothing.
    std::uint32_t pmt_crc = 0;

    SectionBuffer pat;
    LastPacket pat_last;
    LastPacket audio_last;

    // The PES packet being reassembled on the audio PID.
    std::vector<std::byte> pes;
    bool pes_open = false;
    // The declared PES_packet_length, or 0 for the unbounded form that ends
    // only at the next payload_unit_start_indicator.
    std::size_t pes_want = 0;

    std::size_t payloads_read = 0;

    // Incremental input only: whole packets are parsed and dropped, so this
    // never holds more than one packet plus one chunk's remainder.
    std::vector<std::byte> buffer;
};

}  // namespace detail

namespace {

using detail::ReaderState;

// Hands one completed PES packet's payload to the caller. The PES header is
// stripped here, not by the caller: where the payload starts is
// PES-syntax, not codec-syntax (ISO/IEC 13818-1 §2.4.3.7).
void emit_pes(ReaderState& s, const Reader::PayloadFn& on_payload) {
    if (!s.pes_open) {
        return;
    }
    s.pes_open = false;
    const auto pes = std::span<const std::byte>{s.pes};
    // packet_start_code_prefix(3) + stream_id(1) + PES_packet_length(2), then
    // for the stream ids that carry one, flags(2) + PES_header_data_length(1).
    constexpr std::size_t kMinPesHeader = 9;
    if (pes.size() < kMinPesHeader) {
        s.pes.clear();
        return;
    }
    const std::size_t header_data_length = byte_at(pes, 8);
    const std::size_t payload_at = kMinPesHeader + header_data_length;
    if (payload_at >= pes.size()) {
        s.pes.clear();
        return;  // a header that swallows its own packet carries nothing
    }
    on_payload(pes.subspan(payload_at));
    ++s.payloads_read;
    s.pes.clear();
}

// A language descriptor's code (ISO/IEC 13818-1 section 2.6.18: three ISO 8859-1 characters of ISO
// 639-2), or nothing for bytes that are not three letters.
[[nodiscard]] std::string language_code(std::span<const std::byte> bytes) {
    std::string code;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const std::uint8_t c = byte_at(bytes, i);
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!letter) {
            return {};
        }
        code.push_back(static_cast<char>(c));
    }
    return code;
}

[[nodiscard]] std::uint16_t pmt_program_number(std::span<const std::byte> section) {
    return static_cast<std::uint16_t>((byte_at(section, 3) << 8U) | byte_at(section, 4));
}

[[nodiscard]] bool same_codec(const ReadStream& a, const ReadStream& b) {
    return a.eac3 == b.eac3 && a.ac4 == b.ac4 && a.truehd == b.truehd;
}

// Reads a PMT section that has already passed its CRC: every elementary stream
// of a codec this reader knows. Returns nothing when the section is well-formed
// but names nothing usable, which is not an error - a multi-programme stream
// has PMTs for programmes we do not want.
[[nodiscard]] std::vector<ReadStream> streams_of_pmt(std::span<const std::byte> section,
                                                     std::uint16_t pmt_pid, const ReaderState& s) {
    // table_id(1) + section_length(2) + program_number(2) + version(1) +
    // section_number(1) + last_section_number(1) + PCR_PID(2) +
    // program_info_length(2) = 12, then the descriptor loop.
    if (section.size() < 12 + 4) {
        return {};
    }
    const std::uint16_t program_number = pmt_program_number(section);
    if (s.options.program_number != 0 && program_number != s.options.program_number) {
        return {};
    }
    const std::size_t program_info_length =
        ((static_cast<std::size_t>(byte_at(section, 10)) & 0x0FU) << 8U) | byte_at(section, 11);
    std::size_t at = 12 + program_info_length;
    // The program-level descriptors: only the registration descriptor 'HDMV' matters, and only to
    // say which form of TrueHD signalling follows.
    bool hdmv = false;
    for (std::size_t d = 12; d + 2 <= std::min(at, section.size() - 4);) {
        const std::size_t length = byte_at(section, d + 1);
        if (d + 2 + length > at) {
            break;
        }
        if (byte_at(section, d) == kTagRegistrationDescriptor && length >= 4 &&
            byte_at(section, d + 2) == 'H' && byte_at(section, d + 3) == 'D' &&
            byte_at(section, d + 4) == 'M' && byte_at(section, d + 5) == 'V') {
            hdmv = true;
        }
        d += 2 + length;
    }
    // The CRC_32 is the last four bytes and is not part of the ES loop.
    const std::size_t loop_end = section.size() - 4;
    if (at > loop_end) {
        return {};
    }

    // Every stream of a codec this reader knows, in the PMT's order. A layout that stops making
    // sense ends the list, and what was read before that still counts.
    std::vector<ReadStream> listed;
    bool readable = true;
    while (readable && at + 5 <= loop_end) {
        const std::uint8_t stream_type = byte_at(section, at);
        const auto pid = static_cast<std::uint16_t>(
            ((static_cast<std::uint16_t>(byte_at(section, at + 1)) & 0x1FU) << 8U) |
            byte_at(section, at + 2));
        const std::size_t es_info_length =
            ((static_cast<std::size_t>(byte_at(section, at + 3)) & 0x0FU) << 8U) |
            byte_at(section, at + 4);
        const std::size_t descriptors_at = at + 5;
        if (descriptors_at + es_info_length > loop_end) {
            break;
        }

        bool eac3 = false;
        bool ac4 = false;
        bool truehd = false;
        bool matched = false;
        bool ac4_registered = false;
        CodecSignalling signalling = CodecSignalling::kAtscStreamType;

        // TrueHD names the codec in stream_type 0x83 (TH spec §21.2).
        if (stream_type == kStreamTypeTruehd) {
            truehd = true;
            matched = true;
            signalling =
                hdmv ? CodecSignalling::kHdmvStreamType : CodecSignalling::kBareTruehdStreamType;
        }

        // ATSC names the codec in stream_type itself.
        if (!matched && (stream_type == kStreamTypeAtscAc3 || stream_type == kStreamTypeAtscEac3)) {
            eac3 = stream_type == kStreamTypeAtscEac3;
            matched = true;
            signalling = CodecSignalling::kAtscStreamType;
        }

        // Blu-ray's two for E-AC-3, primary and secondary audio. Only the 'HDMV' registration gives
        // them that meaning: the values are user private in ISO/IEC 13818-1 Table 2-34.
        if (!matched && hdmv &&
            (stream_type == kStreamTypeHdmvEac3 || stream_type == kStreamTypeHdmvSecondaryEac3)) {
            eac3 = true;
            matched = true;
            signalling = CodecSignalling::kHdmvStreamType;
        }

        // DVB and the registration form both live in the descriptor loop.
        for (std::size_t d = descriptors_at; !matched && d + 2 <= descriptors_at + es_info_length;) {
            const std::uint8_t tag = byte_at(section, d);
            const std::size_t length = byte_at(section, d + 1);
            if (d + 2 + length > descriptors_at + es_info_length) {
                readable = false;
                break;
            }
            if (stream_type == kStreamTypePrivateData &&
                (tag == kTagAc3Descriptor || tag == kTagEnhancedAc3Descriptor)) {
                eac3 = tag == kTagEnhancedAc3Descriptor;
                matched = true;
                signalling = CodecSignalling::kDvbDescriptor;
                break;
            }
            // EN 300 468 Annex D.7: AC-4 is the extension descriptor (0x7F)
            // whose first payload byte - the descriptor_tag_extension - is
            // 0x15. The flag byte after it is configuration this reader does
            // not need; presence is the identification.
            if (stream_type == kStreamTypePrivateData && tag == 0x7F && length >= 1 &&
                byte_at(section, d + 2) == 0x15) {
                ac4 = true;
                matched = true;
                signalling = CodecSignalling::kDvbExtensionDescriptor;
                break;
            }
            if (tag == kTagRegistrationDescriptor && length >= 4) {
                const std::array<std::uint8_t, 4> id{byte_at(section, d + 2),
                                                     byte_at(section, d + 3),
                                                     byte_at(section, d + 4),
                                                     byte_at(section, d + 5)};
                const bool ac3_id = id == std::array<std::uint8_t, 4>{'A', 'C', '-', '3'};
                const bool eac3_id = id == std::array<std::uint8_t, 4>{'E', 'A', 'C', '3'};
                // EN 300 468 Annex D.7 does not name 'AC-4'. Writers give it all the same (mux()
                // does, for FFmpeg's demuxer), some with no AC-4_descriptor after it, so it counts
                // when the loop finds none.
                ac4_registered =
                    ac4_registered || id == std::array<std::uint8_t, 4>{'A', 'C', '-', '4'};
                if (ac3_id || eac3_id) {
                    eac3 = eac3_id;
                    matched = true;
                    signalling = CodecSignalling::kRegistrationDescriptor;
                    break;
                }
            }
            d += 2 + length;
        }

        if (!matched && ac4_registered) {
            ac4 = true;
            matched = true;
            signalling = CodecSignalling::kRegistrationDescriptor;
        }

        if (matched) {
            // The loop above only IDENTIFIES the codec: ATSC's own
            // stream_type match never even looks at the descriptor loop
            // (matched is already true, so the `!matched` guard on that
            // for-loop's own condition skips its body entirely), and the DVB
            // path stops at the first descriptor recognised for THAT
            // purpose. A second, independent pass - run regardless of which
            // branch above set `matched` - finds the A/52 audio descriptor's
            // raw bytes, if any, for parse_service_descriptor(). It never
            // changes matched/eac3/ac4/signalling, only what (if anything)
            // ends up in ReadStream::service.
            std::optional<ServiceInfo> service;
            std::string language;
            for (std::size_t d = descriptors_at; d + 2 <= descriptors_at + es_info_length;) {
                const std::size_t length = byte_at(section, d + 1);
                if (d + 2 + length > descriptors_at + es_info_length) {
                    break;
                }
                if (byte_at(section, d) == kTagLanguageDescriptor && length >= 4) {
                    language = language_code(section.subspan(d + 2, 3));
                    break;
                }
                d += 2 + length;
            }
            if (!ac4 && !truehd) {
                const std::uint8_t dvb_tag =
                    eac3 ? kTagEnhancedAc3Descriptor : kTagAc3Descriptor;
                const std::uint8_t atsc_tag =
                    eac3 ? kTagAtscEac3Descriptor : kTagAtscAc3Descriptor;
                for (std::size_t d = descriptors_at; d + 2 <= descriptors_at + es_info_length;) {
                    const std::uint8_t desc_tag = byte_at(section, d);
                    const std::size_t desc_length = byte_at(section, d + 1);
                    if (d + 2 + desc_length > descriptors_at + es_info_length) {
                        break;  // already bounds-checked by the identification pass above
                    }
                    if (desc_tag == dvb_tag || desc_tag == atsc_tag) {
                        service = parse_service_descriptor(desc_tag,
                                                            section.subspan(d + 2, desc_length));
                        break;
                    }
                    d += 2 + desc_length;
                }
            }

            listed.push_back(ReadStream{.program_number = program_number,
                                        .pmt_pid = pmt_pid,
                                        .elementary_pid = pid,
                                        .stream_type = stream_type,
                                        .eac3 = eac3,
                                        .ac4 = ac4,
                                        .truehd = truehd,
                                        .signalling = signalling,
                                        .packet_size = s.grid.stride,
                                        .service = service,
                                        .language = std::move(language)});
        }
        at = descriptors_at + es_info_length;
    }

    return listed;
}

// Whether a PMT section that has already passed its CRC gives `pid` to a stream, of any type.
[[nodiscard]] bool pmt_lists_pid(std::span<const std::byte> section, std::uint16_t pid) {
    const auto length_at = [section](std::size_t at) {
        return ((static_cast<std::size_t>(byte_at(section, at)) & 0x0FU) << 8U) |
               byte_at(section, at + 1);
    };
    if (section.size() < 12 + 4) {
        return false;
    }
    const std::size_t loop_end = section.size() - 4;
    for (std::size_t at = 12 + length_at(10); at + 5 <= loop_end; at += 5 + length_at(at + 3)) {
        if ((((static_cast<unsigned>(byte_at(section, at + 1)) & 0x1FU) << 8U) |
             byte_at(section, at + 2)) == pid) {
            return true;
        }
    }
    return false;
}

// Whether ReadOptions lets the reader take this stream: the one the caller names, or any of a codec
// auto_select allows. One it leaves out is passed over, as if the PMT did not list it.
[[nodiscard]] bool selectable(const ReadStream& stream, const ReadOptions& options) {
    if (options.elementary_pid != 0) {
        return stream.elementary_pid == options.elementary_pid;
    }
    const AutoSelect& allowed = options.auto_select;
    return stream.truehd ? allowed.truehd
           : stream.ac4  ? allowed.ac4
           : stream.eac3 ? allowed.eac3
                         : allowed.ac3;
}

// Whether two language codes are of the same language as far as they say. Broadcasters write them
// in either case.
[[nodiscard]] bool same_language(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) { return (x | 0x20) == (y | 0x20); });
}

// Whether a stream says what language it is in. "und" is ISO 639-2's code for undetermined.
[[nodiscard]] bool names_language(const ReadStream& stream) {
    return !stream.language.empty() && !same_language(stream.language, "und");
}

// The stream of `listed` that `current` goes on in when its PID is no longer there: one of the same
// codec and the same language, or failing that one where either does not say its language.
[[nodiscard]] std::optional<ReadStream> continuation(const std::vector<ReadStream>& listed,
                                                     const ReadStream& current) {
    std::optional<ReadStream> unnamed;
    for (const ReadStream& found : listed) {
        if (!same_codec(found, current)) {
            continue;
        }
        if (same_language(found.language, current.language)) {
            return found;
        }
        if (!unnamed && (!names_language(found) || !names_language(current))) {
            unnamed = found;
        }
    }
    return unnamed;
}

// Acts on a complete PMT section: the first one with a usable stream selects it, and a later one of
// the same programme that has moved the stream to another PID says where the audio goes on
// (ISO/IEC 13818-1 §2.4.4.9: a new version_number replaces the definition). A PID that is still
// listed for the same codec is kept, whatever else the new section lists ahead of it.
void on_pmt_section(std::span<const std::byte> section, std::uint16_t pmt_pid, ReaderState& s) {
    if (!section_applies(section, 0x02)) {
        return;
    }
    if (!s.stream_found) {
        std::vector<ReadStream> listed = streams_of_pmt(section, pmt_pid, s);
        const auto wanted = std::ranges::find_if(
            listed, [&s](const ReadStream& stream) { return selectable(stream, s.options); });
        if (wanted == listed.end()) {
            return;
        }
        s.stream = *wanted;
        s.stream_found = true;
        listed.erase(wanted);
        s.others = std::move(listed);
        return;
    }
    std::uint32_t crc = 0;
    for (const std::byte b : section.last(4)) {
        crc = (crc << 8U) | std::to_integer<std::uint32_t>(b);
    }
    if (pmt_program_number(section) != s.stream.program_number || crc == s.pmt_crc) {
        return;
    }
    s.pmt_crc = crc;
    s.next_stream.reset();
    const std::vector<ReadStream> listed = streams_of_pmt(section, pmt_pid, s);
    const bool here = std::ranges::any_of(listed, [&s](const ReadStream& found) {
        return found.elementary_pid == s.stream.elementary_pid && same_codec(found, s.stream);
    });
    s.pid_reassigned = !here && pmt_lists_pid(section, s.stream.elementary_pid);
    if (here) {
        s.stream.codec_changed = false;
        s.stream.language_changed = false;
        return;
    }
    s.next_stream = continuation(listed, s.stream);
    // Another codec, or another language, is another elementary stream, which cannot go on from
    // this one.
    const bool codec_listed = std::ranges::any_of(
        listed, [&s](const ReadStream& found) { return same_codec(found, s.stream); });
    s.stream.codec_changed = !listed.empty() && !codec_listed;
    s.stream.language_changed = codec_listed && !s.next_stream;
}

// Reads a PAT section that has already passed its CRC. Adds every programme with
// a non-zero program_number (0 is the network information table, not a
// programme), or only the one options.program_number asks for.
void select_from_pat(std::span<const std::byte> section, ReaderState& s) {
    // table_id(1) + section_length(2) + transport_stream_id(2) + version(1) +
    // section_number(1) + last_section_number(1) = 8, then the programme
    // loop, then CRC_32.
    if (section.size() < 8 + 4) {
        return;
    }
    const std::size_t loop_end = section.size() - 4;
    for (std::size_t at = 8; at + 4 <= loop_end; at += 4) {
        const auto program_number =
            static_cast<std::uint16_t>((byte_at(section, at) << 8U) | byte_at(section, at + 1));
        if (program_number == 0) {
            continue;  // network_PID, not a programme
        }
        if (s.options.program_number != 0 && program_number != s.options.program_number) {
            continue;
        }
        const auto pmt_pid = static_cast<std::uint16_t>(
            ((static_cast<std::uint16_t>(byte_at(section, at + 2)) & 0x1FU) << 8U) |
            byte_at(section, at + 3));
        // One entry a PID: programmes may share one, and then their PMT
        // sections take turns on it.
        const bool known = std::ranges::any_of(
            s.programmes, [&](const Programme& p) { return p.pmt_pid == pmt_pid; });
        if (!known && s.programmes.size() < kMaxProgrammes) {
            s.programmes.emplace_back().pmt_pid = pmt_pid;
        }
    }
}

// Appends to the section being collected, and hands it to on_section once it is
// whole. Returns what follows the section in `bytes`, which is nothing while it
// is still short.
template <typename SectionFn>
std::span<const std::byte> collect_section(SectionBuffer& section, std::span<const std::byte> bytes,
                                           std::uint32_t max_bytes, const SectionFn& on_section) {
    // The length is in the first three bytes, so those come first.
    while (section.bytes.size() < 3 && !bytes.empty()) {
        section.bytes.push_back(bytes.front());
        bytes = bytes.subspan(1);
    }
    if (section.bytes.size() < 3) {
        return {};
    }
    section.want = section_total_length(section.bytes);
    if (section.want > max_bytes) {
        section.reset();
        return {};
    }
    const std::size_t take = std::min(bytes.size(), section.want - section.bytes.size());
    section.bytes.insert(section.bytes.end(), bytes.begin(),
                         bytes.begin() + static_cast<std::ptrdiff_t>(take));
    if (section.bytes.size() < section.want) {
        return {};
    }
    on_section(std::span<const std::byte>{section.bytes});
    section.reset();
    return bytes.subspan(take);
}

// Feeds one packet's payload into a PSI section buffer, honouring the
// pointer_field a payload-unit-start packet begins with. on_section gets each
// section the packet completes.
template <typename SectionFn>
void feed_section(SectionBuffer& section, std::span<const std::byte> payload, bool unit_start,
                  std::uint32_t max_bytes, const SectionFn& on_section) {
    if (!unit_start) {
        // No section starts in this packet, so what follows the end of the one
        // being collected is stuffing.
        if (section.collecting) {
            (void)collect_section(section, payload, max_bytes, on_section);
        }
        return;
    }
    if (payload.empty()) {
        return;
    }
    // §2.4.4.1: the pointer_field says how many bytes of the PREVIOUS section's
    // tail come before the first one that starts here.
    const std::size_t pointer = byte_at(payload, 0);
    if (1 + pointer >= payload.size()) {
        section.reset();
        return;
    }
    if (section.collecting) {
        (void)collect_section(section, payload.subspan(1, pointer), max_bytes, on_section);
    }
    // Then sections back to back, up to the packet's end or the 0xFF that no
    // table_id is (§2.4.4.3) and stuffing is made of.
    auto rest = payload.subspan(1 + pointer);
    while (!rest.empty() && byte_at(rest, 0) != 0xFF) {
        section.reset();
        section.collecting = true;
        rest = collect_section(section, rest, max_bytes, on_section);
    }
}

// Parses exactly one 188-byte packet (the timestamp prefix and any RS parity
// having already been stripped by the caller).
std::expected<void, DemuxError> parse_packet(ReaderState& s, std::span<const std::byte> packet,
                                             const Reader::PayloadFn& on_payload) {
    if (packet.size() != kTsPacketSize || byte_at(packet, 0) != kSyncByte) {
        // A packet that is not where the grid says it is: the stream has
        // slipped. Dropping it and carrying on is what a receiver does -
        // resynchronising is the whole point of the grid.
        return {};
    }
    const bool unit_start = (byte_at(packet, 1) & 0x40U) != 0;
    const auto pid = static_cast<std::uint16_t>(
        ((static_cast<std::uint16_t>(byte_at(packet, 1)) & 0x1FU) << 8U) | byte_at(packet, 2));
    if (pid == kNullPid) {
        return {};
    }
    const std::uint8_t adaptation_control = (byte_at(packet, 3) >> 4U) & 0x03U;
    if ((adaptation_control & 0x01U) == 0) {
        return {};  // adaptation field only, no payload
    }
    std::size_t at = 4;
    if ((adaptation_control & 0x02U) != 0) {
        const std::size_t adaptation_length = byte_at(packet, 4);
        at = 5 + adaptation_length;
        if (at > kTsPacketSize) {
            return {};  // a length that runs off the packet: drop it
        }
    }
    if (at >= kTsPacketSize) {
        return {};
    }
    const auto payload = packet.subspan(at);

    const auto counter = static_cast<std::uint8_t>(byte_at(packet, 3) & 0x0FU);

    if (pid == kPatPid) {
        if (s.pat_last.repeated_by(payload, counter)) {
            return {};
        }
        feed_section(s.pat, payload, unit_start, s.options.max_section_bytes,
                     [&s](std::span<const std::byte> section) {
                         if (section_applies(section, 0x00)) {
                             s.saw_pat = true;
                             select_from_pat(section, s);
                         }
                     });
        return {};
    }

    if (!s.stream_found || pid != s.stream.elementary_pid) {
        if (s.next_stream && pid == s.next_stream->elementary_pid && unit_start) {
            // The audio has moved here. What the old PID left open is given out below, as at the
            // start of any other PES.
            s.stream = std::move(*s.next_stream);
            std::erase_if(s.others, [&s](const ReadStream& other) {
                return other.elementary_pid == s.stream.elementary_pid;
            });
            s.next_stream.reset();
            s.pid_reassigned = false;
            s.audio_last = {};
        } else {
            const auto programme = std::ranges::find(s.programmes, pid, &Programme::pmt_pid);
            if (programme != s.programmes.end() && !programme->last.repeated_by(payload, counter)) {
                feed_section(programme->section, payload, unit_start, s.options.max_section_bytes,
                             [&s, pid](std::span<const std::byte> section) {
                                 on_pmt_section(section, pid, s);
                             });
            }
            return {};
        }
    }

    if (s.pid_reassigned && (unit_start || !s.pes_open)) {
        // Another stream has the PID now. A PES left open ends where the new stream starts.
        emit_pes(s, on_payload);
        return {};
    }

    // The audio PID. transport_scrambling_control is the top two bits of the fourth header byte:
    // 00 is clear and anything else says the payload of this packet is scrambled
    // (ISO/IEC 13818-1 section 2.4.3.2; DVB uses 10 and 11 for the even and odd key). The PES
    // parse below would take those bytes for audio, so the stream is refused here, before them.
    // A packet with transport_error_indicator set has bit errors its receiver could not correct,
    // these two bits included, so it is dropped rather than believed.
    if ((byte_at(packet, 3) >> 6U) != 0) {
        if ((byte_at(packet, 1) & 0x80U) != 0) {
            return {};
        }
        return std::unexpected(DemuxError::kScrambled);
    }
    if (s.audio_last.repeated_by(payload, counter)) {
        return {};
    }
    if (unit_start) {
        // A new PES starts here, which is also what ends the previous one
        // when it used the unbounded length form.
        emit_pes(s, on_payload);
        if (payload.size() < 6) {
            return {};
        }
        // packet_start_code_prefix must be 0x000001, or this is not a PES.
        if (byte_at(payload, 0) != 0x00 || byte_at(payload, 1) != 0x00 ||
            byte_at(payload, 2) != 0x01) {
            return {};
        }
        s.pes_want =
            (static_cast<std::size_t>(byte_at(payload, 4)) << 8U) | byte_at(payload, 5);
        // §2.4.3.7: a PES_packet_length of 0 is the unbounded form. It
        // counts from after the length field, so the whole packet is 6 more.
        s.pes_want = s.pes_want == 0 ? 0 : s.pes_want + 6;
        s.pes.clear();
        s.pes_open = true;
    }
    if (!s.pes_open) {
        return {};  // mid-PES bytes with no start seen: we tuned in late
    }
    s.pes.insert(s.pes.end(), payload.begin(), payload.end());
    if (s.pes.size() > s.options.max_pes_bytes) {
        // Only reachable through the unbounded form - a bounded PES cannot
        // declare more than 64 KiB. A stream that never sends another
        // payload_unit_start_indicator would otherwise grow this forever.
        return std::unexpected(DemuxError::kLimitExceeded);
    }
    if (s.pes_want != 0 && s.pes.size() >= s.pes_want) {
        s.pes.resize(s.pes_want);
        emit_pes(s, on_payload);
    }
    return {};
}

// Parses whole packets out of `window`, returning how many bytes it
// consumed. Whatever is left is a partial packet.
std::expected<std::size_t, DemuxError> walk(ReaderState& s, std::span<const std::byte> window,
                                            const Reader::PayloadFn& on_payload) {
    std::size_t at = 0;
    if (!s.synced) {
        const auto remaining_search =
            s.options.max_sync_search_bytes > s.searched
                ? static_cast<std::size_t>(s.options.max_sync_search_bytes - s.searched)
                : std::size_t{0};
        const auto lock = find_sync(window, remaining_search);
        if (!lock.found) {
            // Keep the tail that might still hold the start of a grid, and
            // count the rest against the search budget.
            const std::size_t keep = std::min<std::size_t>(window.size(), 204 * kSyncConfirmations);
            const std::size_t drop = window.size() - keep;
            s.searched += drop;
            if (s.searched >= s.options.max_sync_search_bytes) {
                return std::unexpected(DemuxError::kNotTransportStream);
            }
            return drop;
        }
        s.synced = true;
        s.grid = lock.grid;
        at = lock.start;
    }

    while (at + s.grid.stride <= window.size()) {
        const auto packet = window.subspan(at + s.grid.offset, kTsPacketSize);
        const auto parsed = parse_packet(s, packet, on_payload);
        if (!parsed.has_value()) {
            return std::unexpected(parsed.error());
        }
        at += s.grid.stride;
    }
    return at;
}

[[nodiscard]] std::expected<void, DemuxError> finish_verdict(const ReaderState& s) {
    if (!s.synced) {
        return std::unexpected(DemuxError::kNotTransportStream);
    }
    if (!s.saw_pat || s.programmes.empty()) {
        return std::unexpected(DemuxError::kNoProgramme);
    }
    if (!s.stream_found) {
        return std::unexpected(DemuxError::kNoAudioStream);
    }
    return {};
}

}  // namespace

std::expected<Demuxed, DemuxError> demux(std::span<const std::byte> file,
                                         const ReadOptions& options) {
    detail::ReaderState s;
    s.options = options;

    Demuxed out;
    // Unlike the Matroska and MP4 readers this cannot be zero-copy: a PES
    // packet is sliced across 188-byte packets with headers in between, so
    // its payload is nowhere contiguous in the file. The reassembly buffer
    // is the only place a whole payload exists - and it is reused per
    // packet, so a span into it would dangle the moment the next one
    // arrives. Copying each out is what makes the returned views outlive the
    // walk; it is the format's cost, not a design choice.
    std::vector<std::vector<std::byte>> owned;
    const auto keep = [&owned](std::span<const std::byte> payload) {
        owned.emplace_back(payload.begin(), payload.end());
    };

    const auto walked = walk(s, file, keep);
    if (!walked.has_value()) {
        return std::unexpected(walked.error());
    }
    // The last PES of a capture using the unbounded length form is only
    // complete when the input stops.
    emit_pes(s, keep);

    const auto verdict = finish_verdict(s);
    if (!verdict.has_value()) {
        return std::unexpected(verdict.error());
    }

    out.stream = s.stream;
    out.others = s.others;
    out.storage = std::move(owned);
    out.payloads.reserve(out.storage.size());
    for (const auto& payload : out.storage) {
        out.payloads.emplace_back(payload);
    }
    return out;
}

Reader::Reader(const ReadOptions& options) : state_(std::make_unique<detail::ReaderState>()) {
    state_->options = options;
}

Reader::Reader(Reader&&) noexcept = default;
Reader& Reader::operator=(Reader&&) noexcept = default;
Reader::~Reader() = default;

const ReadStream& Reader::stream() const { return state_->stream; }
const std::vector<ReadStream>& Reader::others() const { return state_->others; }
bool Reader::stream_found() const { return state_->stream_found; }
std::size_t Reader::payloads_read() const { return state_->payloads_read; }

std::expected<void, DemuxError> Reader::push(std::span<const std::byte> chunk,
                                             const PayloadFn& on_payload) {
    auto& s = *state_;
    s.buffer.insert(s.buffer.end(), chunk.begin(), chunk.end());
    const auto consumed = walk(s, s.buffer, on_payload);
    if (!consumed.has_value()) {
        return std::unexpected(consumed.error());
    }
    s.buffer.erase(s.buffer.begin(), s.buffer.begin() + static_cast<std::ptrdiff_t>(*consumed));
    return {};
}

std::expected<void, DemuxError> Reader::finish(const PayloadFn& on_payload) {
    auto& s = *state_;
    // This finish() really does emit, unlike the Matroska and MP4 ones: a
    // PES using the unbounded length form ends at the next
    // payload_unit_start_indicator or at end-of-input, and for the last one
    // in a capture that is here.
    emit_pes(s, on_payload);
    return finish_verdict(s);
}

}  // namespace iclforge::containers::mpegts
