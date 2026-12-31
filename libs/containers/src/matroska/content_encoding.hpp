#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "ebml_detail.hpp"
#include "iclforge/base/crypto/aes.hpp"
#include "iclforge/containers/matroska/reader.hpp"
#include "matroska/inflate.hpp"

// What a TrackEntry's ContentEncodings say was done to its frames, for the readers that undo it:
// reader.cpp for audio and text.cpp for text (RFC 9559 section 5.1.4.1.31).

namespace iclforge::inline v1::containers::matroska::detail {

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
    std::uint64_t order = 0;
    // Of a ContentEncryption. The values are those an element that is left out has.
    std::uint64_t encryption_algo = 0;
    std::uint64_t cipher_mode = kAesCipherModeCtr;
    std::vector<std::byte> key_id{};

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

// How the frames of a track are encrypted, for the one form that is read: AES-128 in counter mode,
// once, over the frames, as the WebM encryption document lays a frame out.
struct FrameEncryption {
    std::vector<std::byte> key_id{};
    // The frame was compressed first and then encrypted, so that decryption comes first. A decoder
    // starts with the highest ContentEncodingOrder (RFC 9559 section 5.1.4.1.31.2).
    bool outermost = true;
};

// The encryption of the frames, or nothing for one that is not read. `encodings` has one.
[[nodiscard]] inline std::optional<FrameEncryption> frame_encryption_of(
    std::span<const ContentEncoding> encodings) {
    const auto encrypts = [](const ContentEncoding& encoding) { return encoding.encrypts; };
    const auto found = std::ranges::find_if(encodings, encrypts);
    if (std::ranges::count_if(encodings, encrypts) != 1 ||
        (found->scope & kContentScopeFrames) == 0 || found->compresses ||
        found->encryption_algo != kContentEncAlgoAes || found->cipher_mode != kAesCipherModeCtr) {
        return std::nullopt;
    }
    const bool outermost = std::ranges::none_of(encodings, [&found](const ContentEncoding& other) {
        return other.compresses && (other.scope & kContentScopeFrames) != 0 &&
               other.order > found->order;
    });
    return FrameEncryption{.key_id = found->key_id, .outermost = outermost};
}

// Undoes the encryption of one frame into `out`. The layout is that of "WebM Encryption"
// (webmproject.org, sections 4.5 to 4.7): a signal byte, whose bit 0 says that the frame is
// encrypted and bit 1 that only parts of it are; an 8-byte IV; for parts, a count and that many
// 32-bit offsets, at which clear and encrypted bytes take turns, clear first; then the bytes. The
// counter block is the IV and a 64-bit block counter from zero that runs through the encrypted
// parts as if they were one. False for a layout that cannot be read.
[[nodiscard]] inline bool decrypt_frame(const base::crypto::Aes128& key,
                                        std::span<const std::byte> stored,
                                        std::vector<std::byte>& out) {
    constexpr unsigned kEncrypted = 0x01;
    constexpr unsigned kPartitioned = 0x02;
    constexpr std::size_t kIvBytes = 8;
    out.clear();
    if (stored.empty()) {
        return false;
    }
    const auto signal = std::to_integer<unsigned>(stored[0]);
    auto rest = stored.subspan(1);
    if ((signal & ~(kEncrypted | kPartitioned)) != 0) {
        return false;  // a bit with no meaning yet, or the extension bit
    }
    if ((signal & kEncrypted) == 0) {
        out.assign(rest.begin(), rest.end());
        return true;
    }
    if (rest.size() < kIvBytes) {
        return false;
    }
    base::crypto::AesBlock counter{};
    std::ranges::copy(rest.first(kIvBytes), counter.begin());
    rest = rest.subspan(kIvBytes);
    base::crypto::Aes128Ctr stream{key, counter};
    if ((signal & kPartitioned) == 0) {
        out.assign(rest.begin(), rest.end());
        stream.apply(out);
        return true;
    }
    if (rest.empty()) {
        return false;
    }
    const auto count = std::to_integer<std::size_t>(rest[0]);
    rest = rest.subspan(1);
    if (rest.size() < 4 * count) {
        return false;
    }
    const auto offsets = rest.first(4 * count);
    rest = rest.subspan(4 * count);
    out.assign(rest.begin(), rest.end());
    std::size_t from = 0;
    for (std::size_t i = 0; i <= count; ++i) {
        std::size_t to = out.size();
        if (i < count) {
            to = 0;
            for (const std::byte b : offsets.subspan(4 * i, 4)) {
                to = (to << 8U) | std::to_integer<std::size_t>(b);
            }
        }
        if (to < from || to > out.size()) {
            return false;
        }
        if (i % 2 == 1) {
            stream.apply(std::span<std::byte>{out}.subspan(from, to - from));
        }
        from = to;
    }
    return true;
}

}  // namespace iclforge::containers::matroska::detail
