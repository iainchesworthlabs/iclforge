#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/base/crypto/decryption_keys.hpp"
#include "iclforge/containers/export.hpp"
#include "iclforge/containers/mpegts/mpegts.hpp"

// The read side of iclforge::containers::mpegts::mux()/iclforge::containers::mpegts::Writer:
// pulling one programme's audio back out of a transport stream.
//
// A container reader and nothing more, the same way the writer beside it is
// a container writer and nothing more (see mpegts/mpegts.hpp): it locks to
// the packet grid, follows PAT to PMT to an elementary PID, reassembles PES,
// and hands the payloads back as opaque bytes. It links nothing from
// iclforge::ac3.
//
// WHAT A "FRAME" IS HERE, AND WHY IT DIFFERS FROM THE SIBLINGS. A Matroska
// SimpleBlock and an MP4 sample each hold exactly one access unit, so those
// readers hand back access units. A PES packet does not promise that: it may
// carry one access unit (which is what mux() writes), several, or - with the
// unbounded PES_packet_length broadcast uses - a run of them ending only
// when the next one starts. So this reader hands back PES PAYLOADS, and what
// they concatenate to is the elementary stream. That is exactly what
// iclforge::ac3::io::scan wants, and re-framing them into access units is its job, not
// this module's: doing it here would mean knowing what an AC-3 syncframe is.
//
// BOTH SIGNALLING PROFILES, unlike the writer. mux() implements DVB
// (stream_type 0x06 plus ETSI EN 300 468 Annex D's AC3_descriptor /
// Enhanced_AC3_descriptor) and says why in its own header. A reader has no
// such luxury: an ATSC broadcast capture or a North American disc rip uses
// stream_type 0x81/0x87 instead, and a third family of streams names the
// codec through a registration_descriptor's 'AC-3'/'EAC3' format_identifier.
// All three are recognised, because all three are what arrives. Blu-ray's own
// stream_types for E-AC-3 are read too, under its 'HDMV' registration.
//
// A PROGRAMME MAP THAT CHANGES. A broadcast may send a new PMT that moves the
// audio to another PID. The reader goes on there when its first PES packet
// starts, as long as the codec is the same and the map does not name another
// language; see ReadStream::codec_changed and language_changed.
//
// PACKET SIZES. 188 bytes is the ISO/IEC 13818-1 packet. A Blu-ray or AVCHD
// rip is M2TS: the same packets with a 4-byte arrival timestamp in front of
// each, so 192. A DVB recording off a satellite card may carry 16 bytes of
// Reed-Solomon parity after each, so 204. The grid size is detected from the
// sync-byte spacing rather than assumed.
//
// PROTECTED STREAMS ARE READ WITH THE OPERATOR'S KEYS, AND REFUSED WITHOUT. ReadOptions::keys gives
// the reader the keys for two protections:
//
// DVB-CISSA version 1 (ETSI TS 103 127), at the level of the transport stream or of the PES. The
// two transport_scrambling_control bits of a packet header, or the PES_scrambling_control bits of a
// PES header, say that the payload is scrambled and with which of two control words, the even or
// the odd one. They do not say with which algorithm; the PMT's scrambling_descriptor does, and where
// it names another one than DVB-CISSA the stream is refused with kUnsupportedScrambling. DVB-CSA is
// not read: its definition is not public. Only one pair of control words can be given, so a stream
// whose control words change, as they do under conditional access, stops being read when they do.
//
// HLS SAMPLE-AES for AC-3 and E-AC-3 (Apple, "MPEG-2 Stream Encryption Format for HTTP Live
// Streaming"), which the PMT names with stream types of its own. The key and the initialisation
// vector are in the playlist or come with it, not in the stream. The payloads that the reader gives
// are then whole syncframes, not the payloads as they were cut.
//
// Without the key the reader stops with kScrambled or kSampleAes at the first protected packet, and
// with kWrongKey when what comes out is not what the PMT says. The payloads before that were clear.
// Whole segments that HLS encrypted (METHOD=AES-128) are not transport streams before they are
// decrypted, so they are not found here. The PMT's conditional_access_descriptor is not read.
//
// UNTRUSTED INPUT. A transport stream is the format most likely to arrive
// damaged - it is designed to be tuned into mid-flight and to survive bit
// errors - so "malformed" is the normal case rather than the exceptional
// one. Every PSI section's CRC is checked before it is believed, a section
// or PES that outruns its declared length is dropped rather than trusted,
// and ReadOptions bounds what may be buffered. libs/containers/fuzz/fuzz_mpegts_demux.cpp
// drives both entry points with arbitrary bytes.

namespace iclforge::inline v1::containers::mpegts {

namespace detail {
// Reader's parse state, defined in libs/containers/src/mpegts/reader.cpp - a
// namespace-scope type rather than a private nested one so the walker's own
// free functions there can name it.
struct ReaderState;
}  // namespace detail

enum class DemuxError : std::uint8_t {
    kNotTransportStream,  // no 188/192/204-byte sync grid anywhere in the input
    kNoProgramme,         // never found a PAT, or a PMT for the programme it named
    kNoAudioStream,       // the PMT held no AC-3/E-AC-3 elementary stream
    kMalformed,           // a PES or section layout that cannot be parsed
    kLimitExceeded,       // a PES or section beyond ReadOptions
    // A packet of the audio PID is scrambled (DVB transport_scrambling_control or
    // PES_scrambling_control), and ReadOptions::keys has no control word.
    kScrambled,
    kSampleAes,   // the stream is HLS SAMPLE-AES, and ReadOptions::keys has no key for that
    kMissingKey,  // only the other of the two control words, even and odd, was given
    kWrongKey,    // the key given does not turn the stream into what the PMT says it is
    kUnsupportedScrambling,  // scrambled, and not with DVB-CISSA version 1
};

[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string_view describe(DemuxError error);

// How the PMT named the codec. Reported rather than resolved because the
// three are not interchangeable claims: an ATSC stream_type is a statement
// about the payload, a DVB descriptor is a statement about a private-data
// PID, and a registration descriptor is a format identifier. A caller
// remuxing back out wants to know which it was.
enum class CodecSignalling : std::uint8_t {
    kAtscStreamType,          // stream_type 0x81 / 0x87
    kDvbDescriptor,           // stream_type 0x06 + AC3_descriptor / Enhanced_AC3_descriptor
    kRegistrationDescriptor,  // format_identifier 'AC-3' / 'EAC3' / 'AC-4'
    kDvbExtensionDescriptor,  // stream_type 0x06 + extension descriptor 0x7F/0x15 (AC-4)
    // Under a program-level 'HDMV' registration: stream_type 0x83 (TrueHD), 0x84 or 0xA1 (E-AC-3).
    // Its 0x81 for AC-3 is ATSC's own value and is reported as that.
    kHdmvStreamType,
    kBareTruehdStreamType,  // stream_type 0x83 alone, as FFmpeg's muxer writes it (TrueHD)
    kSampleAesStreamType,   // HLS SAMPLE-AES: stream_type 0xC1 (AC-3) or 0xC2 (E-AC-3)
};

struct ReadStream {
    std::uint16_t program_number = 0;
    std::uint16_t pmt_pid = 0;
    std::uint16_t elementary_pid = 0;
    std::uint8_t stream_type = 0;
    bool eac3 = false;  // E-AC-3 rather than AC-3, per whichever signalling was found
    // AC-4 (EN 300 468 Annex D.7's extension descriptor). When set, `eac3`
    // is meaningless - the payload is TS 103 190 sync frames, not A/52 ones,
    // and this module hands its PES bytes back without framing them.
    bool ac4 = false;
    // Dolby TrueHD (stream_type 0x83, TH spec §21.2). The reader is more permissive here than
    // FFmpeg's demuxer, which needs the HDMV registration: signalling says which of the two forms
    // was found (ERRATA C8). The PES payloads, concatenated, are the elementary stream; a PES holds
    // one or several whole access units.
    bool truehd = false;
    // A later programme map gives the programme no stream of this codec, and one of another that
    // the reader could read. The payloads end where this codec's stream does; another codec is
    // another elementary stream, so read the rest by itself. A programme map that only moves the
    // stream to another PID is followed, and `elementary_pid` is then the PID it went to.
    bool codec_changed = false;
    // A later programme map has streams of this codec and all of them name another language than
    // this one did: another audio, so the payloads end here too. A stream with no language, or the
    // code "und" (undetermined), is not another one.
    bool language_changed = false;
    CodecSignalling signalling = CodecSignalling::kAtscStreamType;
    // The PMT says that the stream is encrypted with HLS SAMPLE-AES. The payloads are decrypted. In
    // a stream whose first part is clear, this is what the last PMT said.
    bool sample_aes = false;
    // A packet of the stream was scrambled, and has been descrambled with a control word of
    // ReadOptions::keys.
    bool descrambled = false;
    // The scrambling_mode of the PMT's scrambling_descriptor (EN 300 468), when it has one. 0x10 is
    // DVB-CISSA version 1.
    std::optional<std::uint8_t> scrambling_mode = std::nullopt;
    // The detected grid: 188 (TS), 192 (M2TS) or 204 (TS with RS parity).
    std::size_t packet_size = 188;
    // The PMT's own AC-3/E-AC-3 audio descriptor, decoded back into the same
    // ServiceInfo shape iclforge::containers::mpegts::mux()'s caller supplies - see mpegts.hpp's
    // own header comment on why this module's job stops at descriptor
    // syntax. std::nullopt when signalling carries no such
    // descriptor to read (kAtscStreamType's own stream_type IDs the codec
    // without one being required, kRegistrationDescriptor has no A/52-shaped
    // descriptor at all, and ac4 never does either) or when this codec's
    // descriptor is malformed - never a guessed value. Some ServiceInfo
    // fields cannot be recovered exactly from these bytes (see
    // iclforge::containers::mpegts::parse_service_descriptor's own comment) and are left at their
    // ServiceInfo default rather than approximated; acmod/channels/lfe/
    // dsurmod in particular are better read from iclforge::ac3::io::scan() on the
    // elementary stream itself, the same source mux()'s caller used to fill
    // this in the first place.
    std::optional<ServiceInfo> service = std::nullopt;
    // The first ISO 639-2 code of the stream's ISO_639_language_descriptor (ISO/IEC 13818-1
    // section 2.6.18), as stored. Empty when the PMT has none for the stream.
    std::string language{};
};

// The codecs the reader may take the programme's stream from. A stream of a codec left false is
// passed over as if the PMT did not list it, so the next one that is wanted is taken. Every codec
// this reader selects is on by default, which is what the reader did before a caller could say.
struct AutoSelect {
    bool ac3 = true;
    bool eac3 = true;
    bool ac4 = true;
    bool truehd = true;
};

struct ReadOptions {
    // The programme to extract. 0 takes the first one whose PMT names a stream
    // this reader can use, in the order the PMTs arrive, which for a
    // single-programme capture is the only one there is.
    std::uint16_t program_number = 0;
    // Which codecs the first stream of the programme may be of.
    AutoSelect auto_select{};
    // The PID of the audio stream to extract, whatever `auto_select` says. 0 takes the first one
    // `auto_select` allows. A PID the PMT does not give to a stream this reader knows is
    // kNoAudioStream.
    std::uint16_t elementary_pid = 0;
    // The keys for protected streams (iclforge/base/crypto/decryption_keys.hpp): sample_aes() and
    // cissa_even() and cissa_odd(). Without them a protected stream is refused.
    std::shared_ptr<const base::crypto::DecryptionKeys> keys{};
    // The largest PES packet the reader will assemble. PES_packet_length is
    // 16 bits, so a bounded PES cannot exceed 64 KiB - but the UNBOUNDED
    // form (length 0) has no ceiling of its own and ends only at the next
    // payload_unit_start_indicator, which a hostile stream simply never
    // sends. This is that ceiling.
    std::uint32_t max_pes_bytes = 1U << 20;  // 1 MiB
    // The largest PSI section. ISO/IEC 13818-1's own section_length is 12
    // bits, so 4093 bytes of body is the format's ceiling; this exists so
    // the buffer is bounded by a named constant rather than by luck.
    std::uint32_t max_section_bytes = 4096;
    // How far into the input the reader will look for the packet grid before
    // giving up on it being a transport stream at all.
    std::uint32_t max_sync_search_bytes = 1U << 20;  // 1 MiB
};

struct Demuxed {
    ReadStream stream;
    // The programme's other streams in a codec this reader knows, in the PMT's order: a second
    // language, an audio description, the AC-3 beside a disc's TrueHD. ReadOptions::elementary_pid
    // reads one of them.
    std::vector<ReadStream> others;
    // Each entry is one PES payload, NOT necessarily one access unit - see
    // the header comment. Concatenated, in order, they are the elementary
    // stream.
    //
    // OWNED, unlike the Matroska and MP4 readers' zero-copy results, and
    // that is the format's doing rather than a design choice: a PES packet
    // is sliced across 188-byte packets with headers in between, so its
    // payload is nowhere contiguous in the file and something has to
    // reassemble it. `payloads` views into `storage` below, so the two move
    // together and a caller can keep using the same span-list shape the
    // sibling readers return.
    std::vector<std::vector<std::byte>> storage;
    std::vector<std::span<const std::byte>> payloads;
};

// Reads a complete transport stream held in one buffer.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<Demuxed, DemuxError> demux(
    std::span<const std::byte> file, const ReadOptions& options = {});

// Incrementally reads payloads out of a transport stream as its bytes
// arrive - iclforge::containers::mpegts::Writer's mirror image, and the natural shape for the one
// container here that was designed to be read as a stream in the first
// place.
//
// Move-only: the parse state lives behind a pointer.
class ICLFORGE_CONTAINERS_EXPORT Reader {
   public:
    using PayloadFn = std::function<void(std::span<const std::byte>)>;

    explicit Reader(const ReadOptions& options = {});
    Reader(Reader&&) noexcept;
    Reader& operator=(Reader&&) noexcept;
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    ~Reader();

    [[nodiscard]] std::expected<void, DemuxError> push(std::span<const std::byte> chunk,
                                                       const PayloadFn& on_payload);

    // Call once, when the input ends. Unlike the Matroska and MP4 readers'
    // finish(), this one CAN emit: a PES packet with the unbounded length
    // broadcast uses is terminated by the next one starting or by the stream
    // stopping, so the last one in a capture is only complete here.
    [[nodiscard]] std::expected<void, DemuxError> finish(const PayloadFn& on_payload);

    [[nodiscard]] const ReadStream& stream() const;
    // As Demuxed::others, once stream_found().
    [[nodiscard]] const std::vector<ReadStream>& others() const;
    [[nodiscard]] bool stream_found() const;
    [[nodiscard]] std::size_t payloads_read() const;

   private:
    std::unique_ptr<detail::ReaderState> state_;
};

}  // namespace iclforge::containers::mpegts
