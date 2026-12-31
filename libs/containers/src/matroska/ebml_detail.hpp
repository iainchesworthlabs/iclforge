#pragma once

#include <cstdint>

// The EBML element ids and reserved values shared between matroska.cpp (the
// writer: mux() and Writer) and reader.cpp (the reader: demux() and Reader).
// Internal to libs/containers/src/matroska/ on purpose - this is plumbing between
// translation units of the same library, not public API; see
// libs/containers/src/mp4/isobmff_detail.hpp for the identical pattern in the sibling
// container module.
//
// One list, not two: a reader that transcribed its own copy of these numbers
// could drift from the writer's and the round-trip test would be the only
// thing that noticed - and only for the elements that test happens to cover.
//
// Ids are stored exactly as they appear on the wire: an id already carries
// its own length marker in the leading bits, so unlike a size it is never
// re-encoded.

namespace iclforge::inline v1::containers::matroska::detail {

inline constexpr std::uint32_t kEbmlHeader = 0x1A45DFA3;
inline constexpr std::uint32_t kEbmlVersion = 0x4286;
inline constexpr std::uint32_t kEbmlReadVersion = 0x42F7;
inline constexpr std::uint32_t kEbmlMaxIdLength = 0x42F2;
inline constexpr std::uint32_t kEbmlMaxSizeLength = 0x42F3;
inline constexpr std::uint32_t kDocType = 0x4282;
inline constexpr std::uint32_t kDocTypeVersion = 0x4287;
inline constexpr std::uint32_t kDocTypeReadVersion = 0x4285;

inline constexpr std::uint32_t kSegment = 0x18538067;
inline constexpr std::uint32_t kInfo = 0x1549A966;
inline constexpr std::uint32_t kTimestampScale = 0x2AD7B1;
inline constexpr std::uint32_t kDuration = 0x4489;
inline constexpr std::uint32_t kMuxingApp = 0x4D80;
inline constexpr std::uint32_t kWritingApp = 0x5741;

inline constexpr std::uint32_t kTracks = 0x1654AE6B;
inline constexpr std::uint32_t kTrackEntry = 0xAE;
inline constexpr std::uint32_t kTrackNumber = 0xD7;
inline constexpr std::uint32_t kTrackUid = 0x73C5;
inline constexpr std::uint32_t kTrackType = 0x83;
inline constexpr std::uint32_t kFlagLacing = 0x9C;
inline constexpr std::uint32_t kCodecId = 0x86;
inline constexpr std::uint32_t kLanguage = 0x22B59C;
inline constexpr std::uint32_t kAudio = 0xE1;
inline constexpr std::uint32_t kSamplingFrequency = 0xB5;
inline constexpr std::uint32_t kChannels = 0x9F;
inline constexpr std::uint32_t kBitDepth = 0x6264;
// Read-side only: the TrackEntry child that says how much of the start of the decoded audio is the
// encoder's delay (RFC 9559, section 5.1.4.1.25). The writer emits none.
inline constexpr std::uint32_t kCodecDelay = 0x56AA;

inline constexpr std::uint32_t kCluster = 0x1F43B675;
inline constexpr std::uint32_t kClusterTimestamp = 0xE7;
inline constexpr std::uint32_t kSimpleBlock = 0xA3;

// Read-side only: a Block carries the same payload layout as a SimpleBlock
// (track-number vint, signed 16-bit relative timestamp, flags, frame data),
// wrapped in a BlockGroup that adds the duration/reference elements a
// SimpleBlock encodes in its own flags byte instead. The writer never emits
// this shape - one SimpleBlock per frame is strictly smaller - but plenty of
// real muxers do, so the reader has to know both.
inline constexpr std::uint32_t kBlockGroup = 0xA0;
inline constexpr std::uint32_t kBlock = 0xA1;

// Read-side only: the remaining Segment-level children, needed not to parse
// them but to recognise them - they are what ends a Cluster written with the
// "unknown size" pattern below, since such a Cluster has no length of its own
// to run out. Also the elements a reader skips wholesale.
inline constexpr std::uint32_t kSeekHead = 0x114D9B74;
inline constexpr std::uint32_t kCues = 0x1C53BB6B;
inline constexpr std::uint32_t kAttachments = 0x1941A469;
inline constexpr std::uint32_t kChapters = 0x1043A770;
inline constexpr std::uint32_t kTags = 0x1254C367;

// Read-side only: ContentEncodings, the TrackEntry child that declares how a track's frames were
// transformed before they were stored, one ContentEncoding each, as compression or as encryption
// (ContentEncryption, which holds the algorithm and key ID). The writer emits none. The ids are
// RFC 9559's (section 5.1.4.1.31); a track that has a ContentEncryption is encrypted, whatever else
// its encodings say. ContentEncodingScope is a set of bits, of which 0x1, the default, is the
// contents of the frames. ContentCompAlgo is 0 (zlib) when it is left out; 3 is header stripping,
// which leaves the bytes in ContentCompSettings off the start of every frame.
inline constexpr std::uint32_t kContentEncodings = 0x6D80;
inline constexpr std::uint32_t kContentEncoding = 0x6240;
inline constexpr std::uint32_t kContentEncodingScope = 0x5032;
inline constexpr std::uint32_t kContentCompression = 0x5034;
inline constexpr std::uint32_t kContentCompAlgo = 0x4254;
inline constexpr std::uint32_t kContentCompSettings = 0x4255;
inline constexpr std::uint32_t kContentEncodingOrder = 0x5031;
inline constexpr std::uint32_t kContentEncryption = 0x5035;
inline constexpr std::uint32_t kContentEncAlgo = 0x47E1;
inline constexpr std::uint32_t kContentEncKeyId = 0x47E2;
inline constexpr std::uint32_t kContentEncAesSettings = 0x47E7;
inline constexpr std::uint32_t kAesSettingsCipherMode = 0x47E8;
inline constexpr std::uint64_t kContentEncAlgoAes = 5;
inline constexpr std::uint64_t kAesCipherModeCtr = 1;
inline constexpr std::uint64_t kContentScopeFrames = 0x1;
inline constexpr std::uint64_t kContentScopePrivate = 0x2;
inline constexpr std::uint64_t kCompAlgoZlib = 0;
inline constexpr std::uint64_t kCompAlgoHeaderStripping = 3;

inline constexpr std::uint8_t kTrackTypeAudio = 0x02;
inline constexpr std::uint64_t kTimestampScaleNs = 1'000'000;  // one tick == 1 ms

// EBML's reserved "unknown size": a size vint whose value bits are ALL set.
// The writer emits it at the widest width it ever writes (8 bytes) for a
// streamed Segment; the reader has to recognise it at EVERY width, since the
// reserved pattern is per-width and a different muxer may pick a narrower
// one. kUnknownSize is the decoded value the reader compares against after
// stripping the marker - see reader.cpp's read_size - and simultaneously the
// exact 8-byte-width pattern the writer reserves so put_vint's automatic
// width-stepping can never emit it by accident for a real size.
inline constexpr std::uint64_t kUnknownSize = (std::uint64_t{1} << 56) - 1;

// The decoded all-ones value at a given vint width, i.e. that width's own
// "unknown size" pattern. width is 1-8.
[[nodiscard]] inline constexpr std::uint64_t unknown_size_at(int width) {
    return (std::uint64_t{1} << (7 * width)) - 1;
}

}  // namespace iclforge::containers::matroska::detail
