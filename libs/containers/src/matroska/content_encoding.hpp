#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "ebml_detail.hpp"
#include "iclforge/containers/matroska/reader.hpp"
#include "matroska/inflate.hpp"

// What a TrackEntry's ContentEncodings say was done to its frames, for the readers that undo it:
// reader.cpp for audio and text.cpp for text (RFC 9559 section 5.1.4.1.31).

namespace iclforge::containers::matroska::detail {

// The most bytes header stripping may take off a frame. They are the start every frame has in
// common, a few bytes in practice, and they are written once for all the frames they are put back
// on.
inline constexpr std::size_t kMaxStrippedHeader = 1024;

// One ContentEncoding, as its elements come in, with the values it has without them.
struct ContentEncoding {
    bool compresses = false;
    bool encrypts = false;
    std::uint64_t scope = kContentScopeFrames;
    std::uint64_t algo = kCompAlgoZlib;
    std::vector<std::byte> settings{};

    // One byte past the limit is kept, to tell that there were more.
    void set_settings(std::span<const std::byte> body) {
        const auto kept = body.first(std::min(body.size(), kMaxStrippedHeader + 1));
        settings.assign(kept.begin(), kept.end());
    }
};

// How to have what was stored back.
struct Unpacker {
    Compression compression = Compression::kNone;
    std::vector<std::byte> header{};  // what header stripping took off

    // Appends the original of `stored` to `out`.
    [[nodiscard]] InflateStatus unpack(std::span<const std::byte> stored, std::uint64_t max_bytes,
                                       std::vector<std::byte>& out) const {
        if (compression == Compression::kZlib) {
            return inflate_zlib(stored, max_bytes, out);
        }
        if (stored.size() > max_bytes || header.size() > max_bytes - stored.size()) {
            return InflateStatus::kTooLong;
        }
        out.insert(out.end(), header.begin(), header.end());
        out.insert(out.end(), stored.begin(), stored.end());
        return InflateStatus::kOk;
    }
};

// The unpacker for what `scope` covers, or nothing for a compression that is not undone: another
// method than zlib and header stripping, or one compression over another.
[[nodiscard]] inline std::optional<Unpacker> unpacker_for(
    std::span<const ContentEncoding> encodings, std::uint64_t scope) {
    Unpacker out;
    for (const ContentEncoding& encoding : encodings) {
        if (!encoding.compresses || (encoding.scope & scope) == 0) {
            continue;
        }
        if (out.compression != Compression::kNone) {
            return std::nullopt;
        }
        if (encoding.algo == kCompAlgoZlib) {
            out.compression = Compression::kZlib;
        } else if (encoding.algo == kCompAlgoHeaderStripping &&
                   encoding.settings.size() <= kMaxStrippedHeader) {
            out.compression = Compression::kHeaderStripping;
            out.header = encoding.settings;
        } else {
            return std::nullopt;
        }
    }
    return out;
}

}  // namespace iclforge::containers::matroska::detail
