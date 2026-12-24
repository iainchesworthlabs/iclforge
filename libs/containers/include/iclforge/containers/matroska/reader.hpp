#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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
// ENCRYPTED TRACKS ARE REFUSED, NOT READ. A TrackEntry that holds a ContentEncodings with a
// ContentEncryption declares that its frames are encrypted (Matroska's own scheme, which is not
// Common Encryption). The reader would otherwise hand those frames back as audio, since nothing
// else in the entry changes; it never selects such a track, and reports kEncryptedTrack when it
// was the only candidate. Nothing here decrypts or reads a key.
//
// COMPRESSED TRACKS ARE UNPACKED. A ContentEncoding with a ContentCompression over the frames means
// that a stored frame is not the codec's: zlib packs it, and header stripping leaves out the bytes
// that every frame starts with, which for AC-3 are the syncword. The reader undoes both, so the
// frames it gives are the codec's (ReadTrack::compression says which it was). A track packed with
// one of the other methods (bzip2, LZO, Zstandard), or more than once, is refused in the same way
// as an encrypted one, with kCompressedTrack.
//
// UNTRUSTED INPUT. A container arrives from a disc rip, a broadcast capture
// or an HTTP download - not from this project's own writer. Every length in
// an EBML file is self-declared, so a malformed or hostile one can claim an
// element is gigabytes long, nest masters until a recursive walker runs out
// of stack, or lace a block into hundreds of frames whose declared sizes
// overrun it. ReadOptions below bounds the first two, split_block() rejects
// the third, and libs/containers/fuzz/fuzz_matroska_demux.cpp drives the whole walker with
// arbitrary bytes.

namespace iclforge::containers::matroska {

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
    kEncryptedTrack,   // the audio track declares ContentEncryption: its frames are ciphertext
    kCompressedTrack,  // the audio track's frames are compressed in a way this does not undo
};

[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::string_view describe(DemuxError error);

// How a track's frames are stored (ContentCompAlgo). The frames the reader gives are the codec's
// own in each case.
enum class Compression : std::uint8_t { kNone, kZlib, kHeaderStripping };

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
};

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
};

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
    // The most that the frames of a compressed track may add up to in Demuxed::storage. zlib can
    // pack a thousand bytes into one, so the size of the file does not bound them. Reader keeps no
    // frame, and does not apply this.
    std::uint64_t max_unpacked_bytes = std::uint64_t{1} << 30;  // 1 GiB
};

struct Demuxed {
    ReadTrack track;
    // Views into the buffer passed to demux(), which must outlive this. Those of a compressed track
    // (track.compression) are views into `storage` instead, so move this and do not copy it.
    std::vector<std::span<const std::byte>> frames;
    // The unpacked frames of a compressed track; empty for any other.
    std::vector<std::vector<std::byte>> storage;
    // The other tracks the file declares, in file order, up to 64: none of their frames are read.
    std::vector<SkippedTrack> skipped;
};

// Reads a complete Matroska file held in one buffer. Frames come back as
// views into `file` - no audio is copied, unless the track is compressed.
//
// A file whose Segment uses EBML's "unknown size" (what iclforge::containers::matroska::Writer
// emits for a live recording) reads back exactly like a sized one, and so
// does one truncated mid-cluster: every whole frame before the cut is
// returned rather than an error, because a truncated capture is the normal
// way a live recording ends. A cut BEFORE the track is described has nothing
// to return and is kTruncated.
[[nodiscard]] ICLFORGE_CONTAINERS_EXPORT std::expected<Demuxed, DemuxError> demux(
    std::span<const std::byte> file, const ReadOptions& options = {});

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
    // without parsing the file. The exception is a compressed track (track().compression): the
    // offset is then that of the stored bytes, and the frame is not in the input.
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
    // track_found() is true.
    [[nodiscard]] const std::vector<SkippedTrack>& skipped() const;

   private:
    std::unique_ptr<detail::ReaderState> state_;
};

}  // namespace iclforge::containers::matroska
