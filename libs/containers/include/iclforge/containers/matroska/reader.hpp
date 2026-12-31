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

// The read side of iclforge::containers::matroska::mux()/iclforge::containers::matroska::Writer:
// pulling one audio track's frames back out of a Matroska file.
//
// This is a container reader and nothing more, in exactly the sense the
// writer beside it is a container writer and nothing more (see
// matroska/matroska.hpp): it walks EBML, finds the track the caller asked
// for, and hands each frame back as opaque bytes. It has NO dependency on
// iclforge::ac3 and no knowledge of AC-3 - what comes out is whatever the muxer
// put in. The one place it names a codec is track auto-selection
// (kCodecAc3/kCodecEac3/kCodecTruehd, the CodecID strings the writer already
// declares, narrowed by ReadOptions::auto_select); a caller that wants some
// other track says so by number.
//
// Two shapes, mirroring the write side exactly:
//
//   demux()  - batch, and ZERO-COPY: the frames it returns are spans into
//              the caller's own buffer, the way iclforge::ac3::io::scan already hands
//              back access units. For a caller that has the file resident
//              anyway.
//   Reader   - incremental, for a file too big to hold: push() chunks in,
//              frames come back through a callback. Peak memory is one
//              frame plus one chunk, never the file - the same bound
//              iclforge::containers::matroska::Writer offers on the way out.
//
// Both run the same EBML walker (libs/containers/src/matroska/reader.cpp); the only
// difference is where the bytes come from and where the frames point.
//
// ENCRYPTED TRACKS ARE READ WITH THE OPERATOR'S KEYS, AND REFUSED WITHOUT. A TrackEntry that holds
// a ContentEncodings with a ContentEncryption declares that its frames are encrypted. This is
// Matroska's own scheme, and WebM's, not Common Encryption, and the one form of it with a published
// frame layout is read: AES-128 in counter mode, with a signal byte and an IV in front of each
// frame ("WebM Encryption", webmproject.org). ReadOptions::keys gives the reader the keys that the
// operator has, by ContentEncKeyID. Without the key such a track is never selected, since nothing
// else in its entry says that its frames are not audio: the reader reports kEncryptedTrack when no
// key was given and it was the only candidate, kMissingKey when there is none for its key ID,
// kWrongKey when the frames do not come out as the codec's, and kUnsupportedEncryption for any
// other form. describe_refusal() says which track and which key ID.
//
// COMPRESSED TRACKS ARE UNPACKED. A ContentEncoding with a ContentCompression over the frames means
// that a stored frame is not the codec's: zlib packs it, and header stripping leaves out the bytes
// that every frame starts with, which for AC-3 are the syncword. The reader undoes both, so the
// frames it gives are the codec's (ReadTrack::compression says which it was). A track packed with
// one of the other methods (bzip2, LZO, Zstandard), or more than once, is refused with
// kCompressedTrack. A track may be compressed and encrypted, in either order.
//
// UNTRUSTED INPUT. A container arrives from a disc rip, a broadcast capture
// or an HTTP download - not from this project's own writer. Every length in
// an EBML file is self-declared, so a malformed or hostile one can claim an
// element is gigabytes long, nest masters until a recursive walker runs out
// of stack, or lace a block into hundreds of frames whose declared sizes
// overrun it. ReadOptions below bounds the first two, split_block() rejects
// the third, and libs/containers/fuzz/fuzz_matroska_demux.cpp drives the whole walker with
// arbitrary bytes.

namespace iclforge::inline v1::containers::matroska {

namespace detail {
// Reader's parse state, defined in libs/containers/src/matroska/reader.cpp. A
// namespace-scope type rather than a nested one so the walker's own
// free functions there can name it - a private nested struct would be
// unreachable from them.
struct ReaderState;
}  // namespace detail

enum class DemuxError : std::uint8_t {
    kNotMatroska,      // no EBML header where one has to be
    kTruncated,        // the input ends before a track was ever described
    kMalformed,        // a vint, element or block layout that cannot be parsed
    kNoAudioTrack,     // Tracks held no track this reader could use
    kLimitExceeded,    // an element size or nesting depth beyond ReadOptions
    kEncryptedTrack,   // the audio track declares ContentEncryption, and no key was given
    kCompressedTrack,  // the audio track's frames are compressed in a way this does not undo
    kMissingKey,       // ReadOptions::keys has no key for the track's key ID
    kWrongKey,         // the key for its key ID gives frames that are not the codec's
    kUnsupportedEncryption,  // a ContentEncryption that this does not undo
};

[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string_view describe(DemuxError error);

// Whether the error is about a track's encryption: the ones that describe_refusal() says more of.
[[nodiscard]] constexpr bool is_encryption_error(DemuxError error) {
    return error == DemuxError::kEncryptedTrack || error == DemuxError::kMissingKey ||
           error == DemuxError::kWrongKey || error == DemuxError::kUnsupportedEncryption;
}

// How a track's frames are stored (ContentCompAlgo). The frames the reader gives are the codec's
// own in each case.
enum class Compression : std::uint8_t { kNone, kZlib, kHeaderStripping };

// What a ContentEncryption says, as stored.
struct Encryption {
    std::uint64_t algorithm = 0;  // ContentEncAlgo: 5 is AES
    std::vector<std::byte> key_id{};  // ContentEncKeyID: any length, 16 bytes in most files
};

// A key ID as lower-case hexadecimal digits. A key ID is public; the key it names is not.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string format_key_id(
    std::span<const std::byte> key_id);

// What the container itself declares about the track - the read-side twin of
// AudioTrack, minus the fields Matroska has nowhere to put
// (samples_per_frame is the muxer's own input, recoverable only from the
// bitstream).
struct ReadTrack {
    std::uint64_t track_number = 0;
    std::string codec_id;
    // Matroska defines both of these as absent-with-a-default (8000 Hz, one
    // channel), and that default is what a file omitting them MEANS - not
    // "unknown", so it is what this reports.
    std::uint32_t sample_rate = 8000;
    int channels = 1;
    std::string language{"und"};
    Compression compression = Compression::kNone;
    // Set for an encrypted track that is read with ReadOptions::keys. Its frames come back
    // decrypted.
    std::optional<Encryption> encryption{};
    // CodecDelay as stored: the time at the start of the decoded audio that is the encoder's delay
    // and not the programme, in nanoseconds; 0 when the file states none. The reader does not apply
    // it: every frame is given, and a player leaves out that much of what the frames decode to.
    std::uint64_t codec_delay_ns = 0;
};

// Whether the frames that the reader gives are bytes of the file. Those of a compressed or an
// encrypted track are not.
[[nodiscard]] inline bool stored_as_is(const ReadTrack& track) {
    return track.compression == Compression::kNone && !track.encryption.has_value();
}

// What a track the reader did not select is, by its TrackType: 1 is video, 2 is audio, 17 is a
// subtitle track (text, or a bitmap such as VobSub or PGS: the codec says which), and any other
// type is other.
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

// A track the reader saw and did not read: what a file holds besides the audio it gave up. Its
// frames are not read through this; it is what the Tracks element says, for a caller that wants to
// tell a person what else the file carries.
struct SkippedTrack {
    std::uint64_t track_number = 0;
    TrackKind kind = TrackKind::kOther;
    // The CodecID as stored ("V_MPEG4/ISO/AVC", "A_AAC", "S_TEXT/UTF8", "S_VOBSUB").
    std::string codec_id;
    // As stored, "und" when the file names none.
    std::string language{"und"};
    // Set when the track declares a ContentEncryption.
    std::optional<Encryption> encryption{};
    // Set for a track that the reader would have read, and refused: kEncryptedTrack,
    // kCompressedTrack, kMissingKey, kWrongKey or kUnsupportedEncryption.
    std::optional<DemuxError> refusal{};
};

// One sentence for each track of `tracks` that has a `refusal`, joined by "; ", with its number
// and its key ID. Empty when there is none.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string describe_refusal(
    std::span<const SkippedTrack> tracks);

// The codecs automatic track selection may take. A codec left false is passed over as if its
// tracks were not in the file (they are listed in Demuxed::skipped), so the next audio track
// that is wanted is taken. Every codec this reader selects is on by default, which is what the
// reader did before a caller could say.
struct AutoSelect {
    bool ac3 = true;     // kCodecAc3, kCodecAc3Bsid9 and kCodecAc3Bsid10
    bool eac3 = true;    // kCodecEac3
    bool truehd = true;  // kCodecTruehd and kCodecMlp
};

// Bounds on what the reader will do for one file - defences against a
// hostile container rather than tuning knobs (see the header comment). The
// defaults sit far above anything a real AC-3/E-AC-3 file reaches (the
// largest legal access unit is under 64 KiB) and far below anything that
// would exhaust a machine.
struct ReadOptions {
    // The track to extract. 0 auto-selects: the first audio TrackEntry whose
    // CodecID is one of those AutoSelect names and which auto_select
    // allows. Any other value names a TrackNumber explicitly and accepts
    // whatever CodecID it carries, which is how a caller reads a track this
    // module has no opinion about; auto_select does not apply to it.
    std::uint64_t track_number = 0;
    // Which codecs track_number 0 may take.
    AutoSelect auto_select{};
    // The keys for encrypted tracks (iclforge/base/crypto/decryption_keys.hpp). Without them an
    // encrypted track is refused.
    std::shared_ptr<const base::crypto::DecryptionKeys> keys{};
    // The largest single element the reader will hold. Elements bigger than
    // this that it does not need (an attachment, a cue index) are skipped
    // without ever being buffered; one it does need is kLimitExceeded.
    // One frame of a compressed track may not unpack to more either.
    std::uint64_t max_element_bytes = 16U << 20;  // 16 MiB
    // Frames one laced block may carry. Lacing packs several frames into one
    // block and the count field's own ceiling is 256; a file claiming that
    // many is not rejected for it, but nothing beyond it is entertained.
    std::uint32_t max_frames_per_block = 256;
    // TrackEntry elements read before the reader stops believing the file.
    std::uint32_t max_tracks = 128;
    // How deep master elements may nest. The walker is iterative, so this
    // bounds a vector rather than the call stack, but an unbounded one is
    // still a memory claim an input should not get to make. Matroska's own
    // deepest path here is Segment > Cluster > BlockGroup.
    std::uint32_t max_depth = 16;
    // The most that the frames of a compressed or encrypted track may add up to in
    // Demuxed::storage. zlib can
    // pack a thousand bytes into one, so the size of the file does not bound them. Reader keeps no
    // frame, and does not apply this.
    std::uint64_t max_unpacked_bytes = std::uint64_t{1} << 30;  // 1 GiB
};

struct Demuxed {
    ReadTrack track;
    // Views into the buffer passed to demux(), which must outlive this. Those of a compressed or
    // encrypted track are views into `storage` instead, so move this and do not copy it.
    std::vector<std::span<const std::byte>> frames;
    // The frames of a compressed or encrypted track, unpacked; empty for any other.
    std::vector<std::vector<std::byte>> storage;
    // The other tracks the file declares, in file order, up to 64: none of their frames are read.
    std::vector<SkippedTrack> skipped;
};

// Reads a complete Matroska file held in one buffer. Frames come back as
// views into `file` - no audio is copied, unless the track is compressed or
// encrypted.
//
// A file whose Segment uses EBML's "unknown size" (what iclforge::containers::matroska::Writer
// emits for a live recording) reads back exactly like a sized one, and so
// does one truncated mid-cluster: every whole frame before the cut is
// returned rather than an error, because a truncated capture is the normal
// way a live recording ends. A cut BEFORE the track is described has nothing
// to return and is kTruncated.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<Demuxed, DemuxError> demux(
    std::span<const std::byte> file, const ReadOptions& options = {});

// The tracks of `file` that demux() refuses with the same `options`, each with its `refusal` set:
// what describe_refusal() turns into words, for a caller that has no Reader to ask.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<std::vector<SkippedTrack>, DemuxError>
list_refused_tracks(std::span<const std::byte> file, const ReadOptions& options = {});

// Incrementally reads frames out of a Matroska file as its bytes arrive -
// iclforge::containers::matroska::Writer's mirror image, and the shape `forge demux` uses so a
// multi-gigabyte rip never lands in memory.
//
// Frames are delivered to a callback rather than returned, so nothing
// accumulates: the span handed to it is valid for the duration of that call
// only (it points into the reader's own buffer, which the next push()
// reuses). A caller that wants to keep a frame copies it there.
//
// Constructed directly rather than through a validating create() like
// Writer's, because unlike a track there is nothing here to reject: every
// ReadOptions value, including zero, describes a coherent (if strict)
// limit, and a file that trips one reports kLimitExceeded when it does.
//
// Move-only: the parse state lives behind a pointer (a partially-parsed
// container is not a value worth copying).
class ICLFORGE_CONTAINERS_EXPORT Reader {
   public:
    using FrameFn = std::function<void(std::span<const std::byte>)>;
    // A frame and the offset in the pushed input at which its bytes lie.
    using FrameAtFn = std::function<void(std::span<const std::byte>, std::uint64_t)>;

    explicit Reader(const ReadOptions& options = {});
    Reader(Reader&&) noexcept;
    Reader& operator=(Reader&&) noexcept;
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    ~Reader();

    // Feeds the next chunk of the file. Chunk boundaries are arbitrary - an
    // element may span any number of them.
    [[nodiscard]] std::expected<void, DemuxError> push(std::span<const std::byte> chunk,
                                                       const FrameFn& on_frame);

    // push(), and each frame comes with the offset in the input (the chunks pushed so far,
    // end to end) of its first byte. A frame is always one run of bytes in the input, laced or
    // not, so a caller that keeps the offsets and lengths can read the frames again later
    // without parsing the file. The exception is a compressed or an encrypted track (see
    // stored_as_is()): the offset is then that of the stored bytes, and the frame is not in the
    // input.
    [[nodiscard]] std::expected<void, DemuxError> push_at(std::span<const std::byte> chunk,
                                                          const FrameAtFn& on_frame);

    // Call once, when the input ends: the verdict on the file as a whole.
    // Reports kTruncated only if it stopped before a track was ever
    // described; a cut mid-cluster is not an error (see demux() above).
    //
    // Takes no callback and emits no frames, unlike the finish() of a
    // container whose last packet can be terminated by end-of-input alone:
    // every Matroska element declares its own length, so push() has already
    // parsed everything that was ever going to parse, and whatever is still
    // buffered is the head of an element whose rest never arrived.
    [[nodiscard]] std::expected<void, DemuxError> finish();

    // What the container declared, once Tracks has been read - track_found()
    // says whether it has been.
    [[nodiscard]] const ReadTrack& track() const;
    [[nodiscard]] bool track_found() const;
    [[nodiscard]] std::size_t frames_read() const;
    // The other tracks the Tracks element declared, as Demuxed::skipped lists them. Complete once
    // track_found() is true. The track itself is added when push() returns kWrongKey for it, so
    // that describe_refusal() can name it.
    [[nodiscard]] const std::vector<SkippedTrack>& skipped() const;

   private:
    std::unique_ptr<detail::ReaderState> state_;
};

}  // namespace iclforge::containers::matroska
