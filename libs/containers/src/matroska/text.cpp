#include "iclforge/containers/matroska/text.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "ebml_detail.hpp"
#include "iclforge/containers/matroska/reader.hpp"
#include "iclforge/containers/timed_text.hpp"
#include "matroska/content_encoding.hpp"
#include "matroska/inflate.hpp"

namespace iclforge::inline v1::containers::matroska {

namespace {

using namespace detail;

// The elements this reader has and the audio reader does not (RFC 9559).
constexpr std::uint32_t kBlockDuration = 0x9B;
constexpr std::uint32_t kCodecPrivate = 0x63A2;
constexpr std::uint32_t kLanguageBcp47 = 0x22B59D;
constexpr std::uint64_t kTrackTypeSubtitle = 17;

// An element's id is at most 4 bytes and its size 8, and a block's own header is a track number of
// at most 8 and 3 more: what is read to decide whether the rest is wanted.
constexpr std::size_t kElementHeader = 12;
constexpr std::size_t kBlockHeader = 11;

// Small reads out of one held stretch of the file. The stretch is short, because what lies between
// two cues is audio or video that is stepped over.
class Window {
   public:
    Window(const ReadAt& read, std::uint64_t size) : read_(&read), size_(size) {}

    // The bytes at `offset`, `count` of them or as many as the file has; valid to the next call.
    [[nodiscard]] std::span<const std::byte> at(std::uint64_t offset, std::size_t count) {
        if (offset >= size_) {
            return {};
        }
        count = static_cast<std::size_t>(std::min<std::uint64_t>(count, size_ - offset));
        if (offset < begin_ || offset + count > begin_ + held_) {
            begin_ = offset;
            const auto want =
                static_cast<std::size_t>(std::min<std::uint64_t>(buffer_.size(), size_ - offset));
            held_ = std::min((*read_)(offset, std::span<std::byte>(buffer_).first(want)), want);
        }
        const auto from = static_cast<std::size_t>(offset - begin_);
        return std::span<const std::byte>(buffer_).subspan(from, std::min(count, held_ - from));
    }

   private:
    const ReadAt* read_;
    std::uint64_t size_;
    std::array<std::byte, 4096> buffer_{};
    std::uint64_t begin_ = 0;
    std::size_t held_ = 0;
};

struct Vint {
    std::uint64_t value = 0;
    std::size_t width = 0;
    bool unknown = false;
};

// A vint of at most `most` bytes, its marker kept (an id) or dropped (a size, a track number).
[[nodiscard]] std::optional<Vint> read_vint(std::span<const std::byte> bytes, std::size_t most,
                                            bool keep_marker) {
    if (bytes.empty()) {
        return std::nullopt;
    }
    const auto first = std::to_integer<std::uint8_t>(bytes[0]);
    std::size_t width = 1;
    while (width <= most && (first & (0x80U >> (width - 1))) == 0) {
        ++width;
    }
    if (width > most || bytes.size() < width) {
        return std::nullopt;
    }
    Vint out;
    out.width = width;
    out.value = keep_marker ? first : first & (0xFFU >> width);
    for (std::size_t i = 1; i < width; ++i) {
        out.value = (out.value << 8U) | std::to_integer<std::uint8_t>(bytes[i]);
    }
    out.unknown = !keep_marker && out.value == unknown_size_at(static_cast<int>(width));
    return out;
}

[[nodiscard]] std::uint64_t read_uint(std::span<const std::byte> body) {
    std::uint64_t value = 0;
    for (const std::byte b : body) {
        value = (value << 8U) | std::to_integer<std::uint8_t>(b);
    }
    return value;
}

[[nodiscard]] std::string read_string(std::span<const std::byte> body) {
    std::string out;
    for (const std::byte b : body) {
        const auto c = static_cast<char>(std::to_integer<std::uint8_t>(b));
        if (c == '\0') {
            break;
        }
        out.push_back(c);
    }
    return out;
}

[[nodiscard]] bool is_text_codec(const std::string& codec) {
    return codec.starts_with("S_TEXT/") || codec.starts_with("D_WEBVTT/");
}

struct Entry {
    TextTrack track;
    std::uint64_t type = 0;
    std::vector<ContentEncoding> encodings;
    // The blocks and the header made text again; nothing where that cannot be done.
    std::optional<Unpacker> blocks = Unpacker{};
    std::optional<Unpacker> header = Unpacker{};
    // LanguageBCP47 was read, which takes the place of Language (RFC 9559 section 5.1.4.1.20).
    bool bcp47 = false;
};

class TextWalker {
   public:
    TextWalker(const ReadAt& read, std::uint64_t size, const TextReadLimits& limits)
        : read_(&read), window_(read, size), size_(size), limits_(limits) {}

    // The walk is flat. A master element's children follow its header, and what comes after the last
    // of them is its next sibling, so stepping into the masters that matter and over everything else
    // visits every element in order without a stack, and without needing the length of a Segment or
    // a Cluster whose size is not known.
    [[nodiscard]] std::vector<TextTrack> run() {
        std::uint64_t at = 0;
        bool first = true;
        while (at < size_) {
            const auto header = window_.at(at, kElementHeader);
            const auto id = read_vint(header, 4, true);
            if (!id) {
                break;
            }
            const auto size = read_vint(header.subspan(id->width), 8, false);
            if (!size || (first && id->value != kEbmlHeader)) {
                break;
            }
            first = false;
            const std::uint64_t body = at + id->width + size->width;
            if (!step(static_cast<std::uint32_t>(id->value), body, size->value, size->unknown)) {
                break;
            }
            if (descends(static_cast<std::uint32_t>(id->value))) {
                at = body;
                continue;
            }
            if (size->unknown || size->value > size_ - std::min(body, size_)) {
                break;  // cut short, or an element that may not leave its size out
            }
            at = body + size->value;
        }
        if (!settled_) {
            settle_encodings();
        }
        std::vector<TextTrack> out;
        for (Entry& entry : entries_) {
            if (wanted(entry)) {
                entry.track.header =
                    unpacked(entry.header, std::move(entry.track.header), limits_.max_header_bytes)
                        .value_or(std::vector<std::byte>{});
                out.push_back(std::move(entry.track));
            }
        }
        return out;
    }

   private:
    [[nodiscard]] static bool descends(std::uint32_t id) {
        return id == kSegment || id == kInfo || id == kTracks || id == kTrackEntry ||
               id == kCluster || id == kBlockGroup || id == kContentEncodings ||
               id == kContentEncoding || id == kContentCompression;
    }

    [[nodiscard]] static bool wanted(const Entry& entry) {
        return entry.type == kTrackTypeSubtitle && entry.blocks && is_text_codec(entry.track.codec);
    }

    // The whole of a small element, or nothing where it is larger than `most` or cut short.
    [[nodiscard]] std::optional<std::vector<std::byte>> body_of(std::uint64_t at,
                                                                std::uint64_t size,
                                                                std::size_t most) {
        if (size > most || at > size_ || size > size_ - at) {
            return std::nullopt;
        }
        std::vector<std::byte> out(static_cast<std::size_t>(size));
        if (!out.empty() && (*read_)(at, out) != out.size()) {
            return std::nullopt;
        }
        return out;
    }
    // A number of at most 8 bytes; 0 for one that is longer or cut short.
    [[nodiscard]] std::uint64_t number(std::uint64_t at, std::uint64_t size) {
        if (size > 8) {
            return 0;
        }
        const auto bytes = window_.at(at, static_cast<std::size_t>(size));
        return bytes.size() == size ? read_uint(bytes) : 0;
    }
    [[nodiscard]] std::string text(std::uint64_t at, std::uint64_t size) {
        const auto bytes = body_of(at, size, 256);
        return bytes ? read_string(*bytes) : std::string{};
    }

    // Takes what an element says. False ends the walk.
    [[nodiscard]] bool step(std::uint32_t id, std::uint64_t at, std::uint64_t size, bool unknown) {
        switch (id) {
            case kTimestampScale:
                scale_ns_ = number(at, size);
                return scale_ns_ != 0;
            case kTrackEntry:
                if (entries_.size() >= kMaxEntries) {
                    return false;
                }
                entries_.emplace_back();
                return true;
            case kCluster:
                // Tracks come before the first cluster, so a file without a text track is done.
                cluster_ = 0;
                group_ = false;
                if (!std::exchange(settled_, true)) {
                    settle_encodings();
                }
                return std::ranges::any_of(entries_, wanted);
            case kClusterTimestamp:
                cluster_ = number(at, size);
                return true;
            case kBlockGroup:
                group_ = true;
                group_cue_ = nullptr;
                group_duration_.reset();
                return true;
            case kBlockDuration:
                if (group_) {
                    group_duration_ = number(at, size);
                    end_group_cue();
                }
                return true;
            case kSimpleBlock:
                group_ = false;
                return unknown || block(at, size);
            case kBlock:
                return unknown || block(at, size);
            default:
                return entries_.empty() || track_element(id, at, size);
        }
    }

    [[nodiscard]] bool track_element(std::uint32_t id, std::uint64_t at, std::uint64_t size) {
        Entry& entry = entries_.back();
        switch (id) {
            case kTrackNumber:
                entry.track.id = number(at, size);
                break;
            case kTrackType:
                entry.type = number(at, size);
                break;
            case kCodecId:
                entry.track.codec = text(at, size);
                break;
            case kLanguage:
                if (!entry.bcp47) {
                    entry.track.language = text(at, size);
                }
                break;
            case kLanguageBcp47:
                entry.bcp47 = true;
                entry.track.language = text(at, size);
                break;
            case kCodecPrivate:
                // Only a text track's is ever used, but the type may come after it.
                if (auto header = body_of(at, size, limits_.max_header_bytes)) {
                    entry.track.header = std::move(*header);
                }
                break;
            case kContentEncoding:
                if (entry.encodings.size() >= kMaxEncodings) {
                    return false;
                }
                entry.encodings.emplace_back();
                break;
            case kContentEncodingScope:
            case kContentCompression:
            case kContentCompAlgo:
            case kContentCompSettings:
            case kContentEncryption:
                if (!entry.encodings.empty()) {
                    encoding_element(entry.encodings.back(), id, at, size);
                }
                break;
            default:
                break;
        }
        return true;
    }

    void encoding_element(ContentEncoding& encoding, std::uint32_t id, std::uint64_t at,
                          std::uint64_t size) {
        if (id == kContentEncodingScope) {
            encoding.scope = number(at, size);
        } else if (id == kContentCompression) {
            encoding.compresses = true;
        } else if (id == kContentCompAlgo) {
            encoding.algo = number(at, size);
        } else if (id == kContentEncryption) {
            encoding.encrypts = true;
        } else {
            // Longer settings than are read are longer than any that are used.
            encoding.set_settings(body_of(at, size, kMaxStrippedHeader)
                                      .value_or(std::vector<std::byte>(kMaxStrippedHeader + 1)));
        }
    }

    // Once the Tracks element is read: how to have each track's text back.
    void settle_encodings() {
        for (Entry& entry : entries_) {
            entry.blocks = unpacker_for(entry.encodings, kContentScopeFrames);
            entry.header = unpacker_for(entry.encodings, kContentScopePrivate);
            if (std::ranges::any_of(entry.encodings, &ContentEncoding::encrypts)) {
                entry.blocks.reset();
            }
        }
    }

    // `stored` as it was before it was compressed, or nothing where it is damaged or over `most`.
    [[nodiscard]] static std::optional<std::vector<std::byte>> unpacked(
        const std::optional<Unpacker>& unpacker, std::vector<std::byte> stored, std::size_t most) {
        if (unpacker && unpacker->compression == Compression::kNone) {
            return stored;
        }
        std::vector<std::byte> out;
        if (!unpacker || unpacker->unpack(stored, most, out) != InflateStatus::kOk) {
            return std::nullopt;
        }
        return out;
    }

    // One block: false once the limits are reached.
    [[nodiscard]] bool block(std::uint64_t at, std::uint64_t size) {
        const auto header = window_.at(at, kBlockHeader);
        const auto number = read_vint(header, 8, false);
        if (!number || header.size() < number->width + 3) {
            return true;
        }
        const auto entry = std::ranges::find_if(
            entries_, [&](const Entry& e) { return e.track.id == number->value && wanted(e); });
        const std::uint64_t taken = number->width + 3;
        // Text is not laced: a cue is a block of its own.
        const bool laced =
            (std::to_integer<std::uint8_t>(header[number->width + 2]) & 0x06U) != 0;
        if (entry == entries_.end() || laced || size < taken) {
            return true;
        }
        const auto relative = static_cast<std::int16_t>(
            (std::to_integer<std::uint16_t>(header[number->width]) << 8U) |
            std::to_integer<std::uint16_t>(header[number->width + 1]));
        auto data = body_of(at + taken, size - taken, limits_.max_cue_bytes);
        if (data) {
            data = unpacked(entry->blocks, std::move(*data), limits_.max_cue_bytes);
        }
        if (!data) {
            return true;
        }
        total_ += data->size();
        if (++cues_ > limits_.max_cues || total_ > limits_.max_total_bytes) {
            return false;
        }
        TextCue cue;
        cue.start_ms = milliseconds(static_cast<double>(cluster_) + static_cast<double>(relative));
        cue.data = std::move(*data);
        entry->track.cues.push_back(std::move(cue));
        if (group_) {
            group_cue_ = &entry->track.cues.back();
            end_group_cue();
        }
        return true;
    }

    // A group's block and its duration come in either order.
    void end_group_cue() {
        if (group_cue_ != nullptr && group_duration_) {
            group_cue_->end_ms =
                group_cue_->start_ms + milliseconds(static_cast<double>(*group_duration_));
        }
    }

    [[nodiscard]] std::int64_t milliseconds(double ticks) const {
        // A year, which no real file reaches and a hostile one may claim to pass.
        constexpr double kMost = 366.0 * 86'400'000.0;
        return static_cast<std::int64_t>(
            std::clamp(ticks * static_cast<double>(scale_ns_) / 1e6, 0.0, kMost));
    }

    // Tracks of any kind (ReadOptions::max_tracks).
    static constexpr std::size_t kMaxEntries = 128;
    // ContentEncodings of one track, as the audio reader has it.
    static constexpr std::size_t kMaxEncodings = 16;

    const ReadAt* read_;
    Window window_;
    std::uint64_t size_;
    TextReadLimits limits_;
    std::vector<Entry> entries_;
    std::uint64_t scale_ns_ = kTimestampScaleNs;
    std::uint64_t cluster_ = 0;
    bool settled_ = false;
    bool group_ = false;
    // Into the cues of the group's track, which no other block is added to before the group ends.
    TextCue* group_cue_ = nullptr;
    std::optional<std::uint64_t> group_duration_;
    std::size_t cues_ = 0;
    std::size_t total_ = 0;
};

}  // namespace

std::vector<TextTrack> read_text_tracks(const ReadAt& read, std::uint64_t file_size,
                                        const TextReadLimits& limits) {
    std::vector<TextTrack> tracks = TextWalker(read, file_size, limits).run();
    if (tracks.size() > limits.max_tracks) {
        tracks.resize(limits.max_tracks);
    }
    return tracks;
}

}  // namespace iclforge::containers::matroska
