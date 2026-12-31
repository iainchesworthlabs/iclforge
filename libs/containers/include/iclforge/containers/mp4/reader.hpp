#pragma once

#include <array>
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

// The read side of iclforge::containers::mp4::mux()/iclforge::containers::mp4::fragment(): pulling
// one audio track's samples back out of an MP4, plain or fragmented.
//
// A container reader and nothing more, in the sense mp4/mp4.hpp's writer is a
// container writer and nothing more: it walks ISOBMFF boxes, finds the
// 'ac-3'/'ec-3'/'ac-4' track, and hands each sample back as opaque bytes. It links
// nothing from iclforge::ac3. The one place MP4 forces a codec-shaped decision on
// this module is the same place the writer already had one - the sample
// entry's dac3/dec3 configuration box - and CodecConfig below is where that
// lands: the read twin of iclforge::ac3::io::build_codec_config_box (ac3/io/dec3.hpp),
// parsed here because the box is an ISOBMFF structure the walk is already
// standing on, and reported as plain numbers for a caller that knows what
// they mean.
//
// Two shapes, mirroring the write side, over one box walker:
//
//   demux()  - batch, and ZERO-COPY: samples come back as spans into the
//              caller's buffer. Reads a file whose moov sits either side of
//              mdat, since it can reach any offset.
//   Reader   - incremental, for a file too big to hold: push() chunks in,
//              samples come back through a callback. Needs moov BEFORE mdat
//              (the "faststart" layout mux() and fragment() both write); a
//              moov-last file is kMoovAfterMdat, because locating a sample
//              means seeking backwards and a stream cannot.
//   demux_seekable() - the same bounded memory for a source that CAN be read
//              at an offset: the boxes first (mdat jumped over), then each
//              sample where the table says. Reads a moov-last file a stream
//              refuses.
//
// PROTECTED TRACKS ARE READ WITH THE OPERATOR'S KEYS, AND REFUSED WITHOUT. A track whose sample
// entry is 'enca' (ISO/IEC 23001-7 Common Encryption: the entry type of a protected audio track,
// with a 'sinf' naming the scheme, the original format and, in 'tenc', the default key ID) holds
// ciphertext. ReadOptions::keys gives the reader the keys that the operator has for it, by key ID.
// With them the samples come back decrypted: all four schemes ('cenc', 'cbc1', 'cens', 'cbcs'),
// whole samples and subsample maps, and a track that starts clear or changes its key, whether it
// does that with a second sample entry or with a sample group. The reader never looks for a key
// anywhere else, and does not read the 'pssh' boxes, which are for licence servers.
//
// Without the key such a track is not read. demux(), Reader and demux_seekable() report
// DemuxError::kProtectedTrack when no key was given at all and it is the only candidate,
// kMissingKey when the file uses a key ID that has no key, and kWrongKey when the result is not
// the audio the track says it is. describe_refusal() says which track, with what scheme, original
// format and key ID. A track that holds a clear sample entry beside a protected one (how a packager
// writes a clear lead-in) is refused whole when there is no key, not read as far as its clear
// entry: a reader that returned the lead-in alone would hand back a truncated programme as if it
// were the whole of it. A protected track beside a readable one is listed in Demuxed::skipped with
// its Protection.
//
// UNTRUSTED INPUT. Every box length, chunk offset and sample size in an MP4
// is self-declared, and the sample table is an INDEX - a hostile stsc can
// point a chunk past the end of the file, an stsz can claim four billion
// samples, and boxes can nest until a recursive walker's stack gives out.
// ReadOptions bounds each of those, the walk is iterative, and every sample
// range is checked against the data actually present rather than trusted.
// libs/containers/fuzz/fuzz_mp4_demux.cpp drives the walker with arbitrary bytes.

namespace iclforge::inline v1::containers::mp4 {

namespace detail {
// Reader's parse state, defined in libs/containers/src/mp4/reader.cpp - a namespace-scope
// type rather than a private nested one so the walker's own free functions
// there can name it.
struct ReaderState;
}  // namespace detail

enum class DemuxError : std::uint8_t {
    kNotIsobmff,      // no box structure worth calling ISOBMFF
    kTruncated,       // the input ends before the track or its samples
    kMalformed,       // a box, sample table or fragment layout that cannot be parsed
    kNoAudioTrack,    // no 'ac-3'/'ec-3'/'ac-4'/'mlpa' track (see ReadOptions::track_id); protected
                      // ones are kProtectedTrack
    kLimitExceeded,   // a box size, sample count or nesting depth beyond ReadOptions
    kMoovAfterMdat,   // Reader only: the sample table follows the data it indexes
    kProtectedTrack,  // the audio track is protected (Common Encryption) and no key was given; see
                      // describe_refusal() for which and how, and the header comment above
    kMissingKey,      // ReadOptions::keys has no key for a key ID that the track uses
    kWrongKey,        // the key for a key ID gives something that is not the track's audio
    kUnsupportedProtection,  // a scheme, or a feature of one, that the reader does not know
};

[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string_view describe(DemuxError error);

// Whether the error is about the protection of a track, which list_refused_tracks() and
// describe_refusal() say more about than describe() does.
[[nodiscard]] constexpr bool is_protection_error(DemuxError error) {
    return error == DemuxError::kProtectedTrack || error == DemuxError::kMissingKey ||
           error == DemuxError::kWrongKey || error == DemuxError::kUnsupportedProtection;
}

// The parsed dac3/dec3 sample-entry configuration box - the read twin of
// iclforge::ac3::io::build_codec_config_box, whose own comments carry the field
// derivations and the primary sources (ETSI TS 102 366 Annex F §F.4/§F.6,
// TS 103 420 §8.3.1/§8.3.2.2 for the Atmos extension).
//
// Reported as the raw syntax values, not as iclforge:: enums: this module has no
// dependency on the codec library and no business deciding what fscod 0
// means. `payload` keeps the bytes verbatim so a caller remuxing into
// another container can hand them straight back without this struct having
// to round-trip losslessly.
struct CodecConfig {
    bool eac3 = false;  // dec3 (true) or dac3 (false)
    // dac4 (TS 103 190-2 Annex E.5): the box shares no field with dac3/dec3,
    // so when this is set only `payload` below is meaningful - the AC-3-shaped
    // fields stay at their defaults and iclforge::ac4::'s own parser is the authority.
    bool ac4 = false;
    // 'dmlp' (a TrueHD 'mlpa' track): the fields the box holds. Zero in the other layouts.
    bool mlp = false;
    std::uint32_t mlp_format_info = 0;
    int mlp_peak_data_rate = 0;  // 15 bits
    int fscod = 0;
    int bsid = 0;
    int bsmod = 0;
    int acmod = 0;
    bool lfeon = false;
    // dac3 only: Table 5.18's index into the fixed bit-rate table.
    int bit_rate_code = 0;
    // dec3 only.
    int data_rate_kbps = 0;
    int num_ind_sub = 0;  // as stored: one LESS than the substream count
    int num_dep_sub = 0;
    int chan_loc = 0;
    bool asvc = false;
    // TS 103 420's flag_ec3_extension_type_a / complexity_index_type_a - the
    // Atmos/JOC marker, and the one FFmpeg's E-AC-3 remux path is known to
    // drop. std::nullopt when the flag was clear or the box too short to
    // carry it (it is a trailing extension, and plenty of real dec3 boxes
    // stop before it).
    std::optional<int> oba_complexity_index;
    std::vector<std::byte> payload;
};

// One entry of a track's edit list (ISO/IEC 14496-12 §8.6.6, 'elst'): a
// stretch of the presentation and the part of the media that fills it.
// Reported as stored, for a caller that knows what the codec's samples mean;
// an audio encoder's usual edit list is one entry whose media_time skips the
// encoder's priming and whose duration stops before its padding.
struct EditListEntry {
    // In the movie's timescale (ReadTrack::movie_timescale), not the
    // track's. 0 in a fragmented file can mean "to the end of the media".
    std::uint64_t segment_duration = 0;
    // Where the stretch starts in the media, in the track's own timescale
    // (ReadTrack::timescale), or -1 for an empty edit: presentation time with
    // no media in it.
    std::int64_t media_time = 0;
    // 16.16 fixed point, media_rate_integer and media_rate_fraction together:
    // 0x00010000 plays the media at its own speed, 0 holds one instant.
    std::int32_t media_rate = 0x00010000;
};

// What a protected sample entry says about its protection: ISO/IEC 14496-12's protection scheme
// information box ('sinf') of an 'enca' or 'encv' entry, and the track encryption box ('tenc')
// that ISO/IEC 23001-7 puts in its 'schi'. Reported as stored, for a caller that tells a person
// what protects a track. The layouts are those of
// files written by GPAC, FFmpeg and Shaka Packager; the
// standard itself has not been read.
struct Protection {
    // The sample entry's four characters: "enca" (audio) or "encv" (video).
    std::string entry_type;
    // 'schm' scheme_type: "cenc", "cbc1", "cens" or "cbcs", or whatever else the file names.
    // Empty when the entry has no 'schm'.
    std::string scheme;
    std::uint32_t scheme_version = 0;
    // 'frma' data_format: the entry type the track had before it was protected ("ec-3", "ac-3",
    // "ac-4", "avc1", "mp4a"). Empty when the entry has no 'frma'.
    std::string original_format;
    // Whether the entry has a 'tenc'; the fields below are meaningful only then.
    bool has_tenc = false;
    bool default_is_protected = false;
    // default_Per_Sample_IV_Size: 8 or 16, or 0 for a track whose IV is constant (cbcs).
    std::uint8_t default_iv_size = 0;
    // default_KID, the 16 bytes as stored.
    std::array<std::uint8_t, 16> default_kid{};
    // 'tenc' version 1's pattern: crypt_byte_block and skip_byte_block, 0 and 0 in version 0.
    std::uint8_t crypt_byte_block = 0;
    std::uint8_t skip_byte_block = 0;
    // The 1-based position of this entry in 'stsd' (the value 'stsc' and 'tfhd' call
    // sample_description_index), for the first protected entry of the track.
    std::uint32_t entry_index = 0;
    // The track's 'stsd' also holds an entry that is not protected: a clear lead-in layout.
    bool track_has_clear_entry = false;
};

// What the container declares about the track - the read-side twin of
// AudioTrack.
struct ReadTrack {
    std::uint32_t track_id = 0;
    std::string codec_id;  // kCodecAc3, kCodecEac3, kCodecAc4 or kCodecTruehd
    // The sample entry's own 16.16 samplerate field, integer part.
    std::uint32_t sample_rate = 0;
    int channels = 0;
    // mdhd's timescale, which for an audio track is normally the sample rate
    // but is not required to be - reported separately rather than conflated.
    std::uint32_t timescale = 0;
    // mvhd's timescale, the unit an edit's segment_duration is counted in -
    // 1000 in many files, whatever the track's rate. 0 when the file has no
    // movie header, or one too short to read.
    std::uint32_t movie_timescale = 0;
    std::string language{"und"};
    CodecConfig codec_config;
    // The track's edit list in file order; empty when it has none - what
    // mux() writes unless MuxOptions::edit asks for one - and when it has one
    // that declares more entries than it holds or than
    // ReadOptions::max_edits allows. Neither box is needed to find a sample,
    // so a broken one is left out rather than failing the file.
    std::vector<EditListEntry> edits;
    // Set for a protected track that is read with ReadOptions::keys. Its samples come back
    // decrypted, so they are not the bytes that the file holds.
    std::optional<Protection> protection;
};

// What a track the reader did not select is, by the handler its mdia declares: "soun" is audio,
// "vide" is video, "text", "sbtl", "subt" and "clcp" are text, and any other handler is other.
enum class TrackKind : std::uint8_t { kAudio, kVideo, kText, kOther };

[[nodiscard]] constexpr std::string_view describe(TrackKind kind) {
    switch (kind) {
        case TrackKind::kAudio:
            return "audio";
        case TrackKind::kVideo:
            return "video";
        case TrackKind::kText:
            return "text";
        case TrackKind::kOther:
            break;
    }
    return "other";
}

// Why a protected track was refused.
enum class ProtectionRefusal : std::uint8_t {
    kNoKeys,       // ReadOptions::keys was not set
    kMissingKey,   // it has no key for the key ID
    kWrongKey,     // its key for the key ID does not decrypt the track
    kUnsupported,  // the protection is not one the reader knows, whatever the key
};

// A track the walk saw and did not read: what a file holds besides the audio it gave up. The
// reader reads no sample of one; this is what its boxes say, for a caller that wants to tell a
// person what else the file carries (a picture, a subtitle track).
struct SkippedTrack {
    std::uint32_t track_id = 0;
    TrackKind kind = TrackKind::kOther;
    // The first sample entry's four characters ("avc1", "mp4a", "tx3g", "wvtt"), with any byte
    // that is not printable ASCII shown as '?'; empty when the track has no sample entry.
    std::string codec_id;
    std::string language{"und"};
    // Set when a sample entry of the track is protected. The reader reads no sample of a track
    // like this one, whether or not its original format is one it would otherwise read.
    std::optional<Protection> protection;
    // For a track with a `protection` that the reader refused: why, and for a key that is missing
    // or wrong, its key ID. A track that changes its key can use another than the default one.
    ProtectionRefusal refusal = ProtectionRefusal::kNoKeys;
    std::array<std::uint8_t, 16> refused_kid{};
};

// A KID as lower-case hex in the 8-4-4-4-12 form DASH's cenc:default_KID attribute uses
// ("a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90"). A KID is public (it is in the MPD and in 'tenc'), so
// printing one is no leak; the key it names is something else, and nothing here prints one.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string format_kid(
    const std::array<std::uint8_t, 16>& kid);

// "cenc, original format ec-3, default KID a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90": the protection
// as a person reads it. A field the entry does not state is said not to be stated.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string describe(const Protection& protection);

// The sentence kProtectedTrack, kMissingKey, kWrongKey and kUnsupportedProtection stand for, one per
// refused track, joined by "; ": "track 2 is protected (cenc, original format ec-3, default KID
// ...): no decryption key was given". Empty `refused` gives the generic sentence
// describe(DemuxError::kProtectedTrack) has. The tracks come from Reader::refused_tracks() or
// list_refused_tracks().
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string describe_refusal(
    std::span<const SkippedTrack> refused);

// The codecs automatic track selection may take. A codec left false is passed over as if its
// tracks were not in the file (they are listed in Demuxed::skipped), so the next audio track that
// is wanted is taken. Every codec this reader selects is on by default, which is what the reader
// did before a caller could say.
struct AutoSelect {
    bool ac3 = true;     // 'ac-3'
    bool eac3 = true;    // 'ec-3'
    bool ac4 = true;     // 'ac-4'
    bool truehd = true;  // 'mlpa'
};

// Bounds on what the reader will do for one file - defences against a
// hostile container, not tuning knobs.
struct ReadOptions {
    // The track to extract. 0 auto-selects the first 'ac-3'/'ec-3'/'ac-4'/'mlpa' track that
    // auto_select allows and that is clear, or protected with a key ID that `keys` has; failing
    // that, the first protected one, if there are `keys`. Any other value names a track_ID
    // explicitly (auto_select does not apply to it).
    std::uint32_t track_id = 0;
    // Which codecs track_id 0 may take.
    AutoSelect auto_select{};
    // The keys for protected tracks (iclforge/base/crypto/decryption_keys.hpp). Without them a
    // protected track is refused.
    std::shared_ptr<const base::crypto::DecryptionKeys> keys{};
    // The largest single box the reader will hold. A box it does not need is
    // skipped without ever being buffered, however large.
    std::uint64_t max_box_bytes = 64U << 20;  // 64 MiB
    // Samples one track may declare. An MP4's sample table is an O(duration)
    // index by construction - that is what a sample table IS - so this
    // bounds the index, not the audio: 4 million access units is about 35
    // hours at 1536 samples and 48 kHz.
    std::uint32_t max_samples = 4'000'000;
    // Entries stsc and stco/co64 may declare, bounded separately because a
    // hostile file can inflate them independently of the sample count.
    std::uint32_t max_chunks = 4'000'000;
    // Entries one track's edit list may declare. A real audio track has one
    // or two; an edited programme might have hundreds. A longer list is left
    // out rather than failing the file, since the samples do not need it.
    std::uint32_t max_edits = 65'536;
    // How deep boxes may nest. The walk is iterative, so this bounds a
    // vector rather than the call stack. ISOBMFF's own deepest path here is
    // moov > trak > mdia > minf > stbl > stsd > sample entry.
    std::uint32_t max_depth = 16;
    // The most that the samples of a protected track may add up to in Demuxed::storage. A hostile
    // table can point many samples at the same bytes, so the size of the file does not bound them.
    // Reader and demux_seekable() keep no sample, and do not apply this.
    std::uint64_t max_decrypted_bytes = std::uint64_t{1} << 30;  // 1 GiB
};

struct Demuxed {
    ReadTrack track;
    // Views into the buffer passed to demux(), which must outlive this. In
    // decode order, which for audio is also presentation order. The decrypted samples of a
    // protected track are views into `storage` instead, so move this and do not copy it.
    std::vector<std::span<const std::byte>> samples;
    // The decrypted samples of a protected track, end to end; empty for any other.
    std::vector<std::byte> storage;
    // The other tracks the file declares, in file order, up to 64: none of their samples are read.
    std::vector<SkippedTrack> skipped;
};

// Reads a complete MP4 held in one buffer. Samples come back as views into
// `file` - no audio is copied, unless the track is protected.
//
// Reads both layouts the writer produces and both a real muxer does: a plain
// moov/mdat file (sample table walked through stsc/stsz/stco or co64) and a
// fragmented one (an init segment's mvex/trex defaults plus every
// moof/traf/tfhd/trun that follows). moov may sit either side of mdat.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<Demuxed, DemuxError> demux(
    std::span<const std::byte> file, const ReadOptions& options = {});

// Incrementally reads samples out of an MP4 as its bytes arrive, for a file
// too big to hold. Samples are delivered to a callback; the span handed to
// it is valid for that call only.
//
// Requires moov before mdat - the layout mux() and fragment() both write,
// and the one a "faststart"/web-optimised file has. A moov-last file reports
// kMoovAfterMdat from finish() rather than pretending: the sample table is
// the only thing that says where a sample begins, and a stream cannot go
// back for it. Use demux() for those.
//
// Move-only: the parse state lives behind a pointer.
class ICLFORGE_CONTAINERS_EXPORT Reader {
   public:
    using SampleFn = std::function<void(std::span<const std::byte>)>;

    explicit Reader(const ReadOptions& options = {});
    Reader(Reader&&) noexcept;
    Reader& operator=(Reader&&) noexcept;
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    ~Reader();

    // Feeds the next chunk of the file. Chunk boundaries are arbitrary.
    [[nodiscard]] std::expected<void, DemuxError> push(std::span<const std::byte> chunk,
                                                       const SampleFn& on_sample);

    // Call once, when the input ends: the verdict on the file as a whole.
    // Takes no callback - every ISOBMFF box declares its own length, so
    // push() has already emitted everything that was ever going to be
    // emitted.
    [[nodiscard]] std::expected<void, DemuxError> finish();

    [[nodiscard]] const ReadTrack& track() const;
    [[nodiscard]] bool track_found() const;
    [[nodiscard]] std::size_t samples_read() const;
    // The audio tracks refused so far for being protected, in file order, each with its
    // `protection` set. Complete once push() has returned an error or finish() has returned; the
    // way to say why one of them returned kProtectedTrack, kMissingKey, kWrongKey or
    // kUnsupportedProtection.
    [[nodiscard]] const std::vector<SkippedTrack>& refused_tracks() const;

   private:
    std::unique_ptr<detail::ReaderState> state_;
};

// A source that can be read at an offset - a file, a memory map - for the
// layouts a stream cannot do. Copies up to out.size() bytes starting at
// `offset` into `out` and returns how many it copied: fewer than asked at the
// end of the input, and 0 at or past it.
using ReadAtFn = std::function<std::size_t(std::uint64_t offset, std::span<std::byte> out)>;

// Called once, with the track as the container declares it, after the boxes
// are read and before the first sample is delivered.
using TrackFn = std::function<void(const ReadTrack&)>;

// Reads an MP4 from a source of `size` bytes that can be read at an offset,
// delivering each sample of the audio track through `on_sample` (valid for that
// call only), and returns the track.
//
// This is the incremental Reader's answer to a moov that follows its mdat: a
// stream cannot go back for the sample table, a seekable source can. The boxes
// are walked by the same parser, jumping over mdat by its own declared length so
// the audio is never read to find the table; the samples are then read one at a
// time at the offsets the table gives. Memory is the largest box the table
// needs (ReadOptions::max_box_bytes bounds it) plus one sample, whatever the
// file's size and whichever side of mdat the moov is on - fragmented files
// included.
//
// Handles what demux() does, with the same bounds; a sample whose declared
// range runs past `size` ends delivery there rather than being fabricated, as
// demux() does for a truncated download.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<ReadTrack, DemuxError> demux_seekable(
    const ReadAtFn& read_at, std::uint64_t size, const TrackFn& on_track,
    const Reader::SampleFn& on_sample, const ReadOptions& options = {});

// Delivers a sample and the offset in the source at which its bytes lie. For a protected track
// (ReadTrack::protection) that is where the encrypted bytes are, and the sample is not in the source.
using SampleAtFn = std::function<void(std::span<const std::byte>, std::uint64_t)>;

// demux_seekable(), with each sample's offset in the source: a caller that keeps the offsets and
// sizes can read the samples again later without walking the boxes.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<ReadTrack, DemuxError> demux_seekable_at(
    const ReadAtFn& read_at, std::uint64_t size, const TrackFn& on_track,
    const SampleAtFn& on_sample, const ReadOptions& options = {},
    std::vector<SkippedTrack>* skipped = nullptr);

// The audio tracks of an MP4 that the reader refuses for being protected, in file order, each
// with its `protection` set: the detail behind a kProtectedTrack, kMissingKey, kWrongKey or
// kUnsupportedProtection that demux() or demux_seekable() returned for the same `options`, for a
// caller that has no Reader to ask. Walks the boxes the way those do, and reads a sample only to try
// a key. An empty list means no track is refused, which is also what a file with a readable audio
// track and a protected video track gives. Errors are the walk's: kNotIsobmff, kMalformed and
// kLimitExceeded.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<std::vector<SkippedTrack>, DemuxError>
list_refused_tracks(std::span<const std::byte> file, const ReadOptions& options = {});

[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<std::vector<SkippedTrack>, DemuxError>
list_refused_tracks(const ReadAtFn& read_at, std::uint64_t size, const ReadOptions& options = {});

}  // namespace iclforge::containers::mp4
