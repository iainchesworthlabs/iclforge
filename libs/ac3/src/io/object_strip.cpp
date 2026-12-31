#include "iclforge/ac3/io/object_strip.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/ac3/core/crc16.hpp"
#include "iclforge/ac3/core/eac3_tables.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/syntax_trace.hpp"
#include "iclforge/ac3/emdf/frame_layout.hpp"
#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/core/types.hpp"

namespace iclforge::inline v1::ac3::io {

namespace {

using emdf::BitRange;
using emdf::FrameLayout;

// §E2.3.1: the syncframe's tail is auxdatae (1) + crcrsv (1) + crc2 (16),
// with auxbits padding in front of it. Same constant, same reason, as
// eac3_frame.cpp's own kTailBits on the encode side.
constexpr std::size_t kTailBits = 18;
constexpr std::uint16_t kSyncWord = 0x0B77;
constexpr int kAc3MaxBsid = 10;  // §5.4.1.3: 8 for the base standard, 10 with annexes

[[nodiscard]] bool sync_at(std::span<const std::byte> stream, std::size_t offset) {
    return offset + 2 <= stream.size() &&
           std::to_integer<std::uint8_t>(stream[offset]) == 0x0B &&
           std::to_integer<std::uint8_t>(stream[offset + 1]) == 0x77;
}

// An AC-3 syncframe's length from fscod and frmsizecod (§5.4.1.3-4, Table
// 5.18), the byte ahead of bsid. std::nullopt for a reserved code.
[[nodiscard]] std::optional<std::size_t> ac3_frame_size(std::span<const std::byte> frame) {
    const auto code = std::to_integer<std::uint32_t>(frame[4]);
    const std::uint32_t fscod = code >> 6;
    const std::uint32_t frmsizecod = code & 0x3F;
    if (fscod == 3 || (frmsizecod >> 1) >= kBitratesKbps.size()) {
        return std::nullopt;
    }
    return frame_size_bytes(static_cast<SampleRate>(fscod), kBitratesKbps[frmsizecod >> 1],
                            (frmsizecod & 1) != 0);
}

// A bit-at-a-time writer, deliberately: the whole point here is to move a
// run of bits that starts and ends on no particular boundary, so there is no
// byte-wise shortcut that would not just be this loop with extra steps.
class BitAppender {
   public:
    explicit BitAppender(std::size_t reserve_bits) { bytes_.reserve((reserve_bits + 7) / 8); }

    void push(bool bit) {
        if ((count_ & 7) == 0) {
            bytes_.push_back(std::byte{0});
        }
        if (bit) {
            bytes_.back() |= static_cast<std::byte>(1u << (7 - (count_ & 7)));
        }
        ++count_;
    }

    void push_zeros(std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            push(false);
        }
    }

    [[nodiscard]] std::size_t bit_count() const { return count_; }
    [[nodiscard]] std::vector<std::byte> take() { return std::move(bytes_); }

   private:
    std::vector<std::byte> bytes_{};
    std::size_t count_ = 0;
};

[[nodiscard]] bool bit_at(std::span<const std::byte> f, std::size_t p) {
    if ((p >> 3) >= f.size()) {
        return false;
    }
    return ((std::to_integer<std::uint32_t>(f[p >> 3]) >> (7 - (p & 7))) & 1) != 0;
}

struct FrameResult {
    std::vector<std::byte> bytes;
    bool changed = false;
};

// The part of a frame's map a rewrite needs, over and above the object signals
// emdf::walk_frame reads from any frame.
struct Excision {
    std::vector<BitRange> skip_fields{};
    std::size_t audio_end_bits = 0;
    // blkstrtinfoe and the element behind it, where the flag is set.
    std::optional<BitRange> block_start_info = std::nullopt;
};

[[nodiscard]] Excision excision_of(const FrameLayout& layout) {
    Excision out{.audio_end_bits = layout.audio_end_bits};
    out.skip_fields.reserve(layout.skip_fields.size());
    for (const auto& field : layout.skip_fields) {
        out.skip_fields.push_back(field.range);
    }
    return out;
}

// The same map for a frame outside walk_frame's scope: another channel mode, a
// dependent substream, fewer than six blocks, coupling, the adaptive hybrid
// transform. The decoder reads all of those and has to find every field to do
// it, so it says where they were (ac3/decoder/syntax_trace.hpp).
[[nodiscard]] std::expected<Excision, StripError> decoded_excision(std::span<const std::byte> frame,
                                                                   bool skipflde) {
    FrameSyntax syntax;
    DecoderConfig config;
    config.syntax = &syntax;
    config.skip_reconstruction = true;
    Eac3Decoder decoder{config};
    if (const auto decoded = decoder.decode_substream(frame); !decoded) {
        return std::unexpected(decoded.error() == DecodeError::kBadCrc
                                   ? StripError::kDamagedFrame
                                   : StripError::kUnsupportedFrame);
    }
    if (syntax.block_count < 1 || syntax.block_count > kBlocksPerFrame) {
        return std::unexpected(StripError::kUnsupportedFrame);
    }
    const auto blocks =
        std::span{syntax.blocks}.first(static_cast<std::size_t>(syntax.block_count));
    Excision out{.audio_end_bits = blocks.back().end_bit};
    if (out.audio_end_bits + kTailBits > frame.size() * 8) {
        return std::unexpected(StripError::kUnsupportedFrame);
    }
    if (skipflde) {
        for (const BlockSyntax& block : blocks) {
            const std::size_t bits =
                block.skip_field ? 1 + 9 + std::size_t{block.skip_bytes} * 8 : 1;
            out.skip_fields.push_back(
                BitRange{.first = block.skip_bit, .last = block.skip_bit + bits - 1});
        }
    }
    if (syntax.block_start_info_bits > 0) {
        out.block_start_info = BitRange{
            .first = syntax.block_start_info_bit,
            .last = std::size_t{syntax.block_start_info_bit} + syntax.block_start_info_bits};
    }
    return out;
}

// Rewrites one syncframe with its object layer taken out. `layout` supplies the
// object signals and `map` the rest.
[[nodiscard]] std::expected<FrameResult, StripError> rewrite_frame(std::span<const std::byte> frame,
                                                                   const FrameLayout& layout,
                                                                   const Excision& map) {
    // What comes out, and what is merely forced to zero in place.
    //
    // A skip field goes whole - flag bit, length and data - because §5.4.3.58's
    // skiple is only present at all when the frame-level skipflde is set, and
    // that flag is cleared below; leaving the per-block bits behind would
    // desync every mantissa after them.
    //
    // addbsi is the other way round: addbsie is UNCONDITIONAL in Table E1.2,
    // so the flag bit has to stay and be cleared, and only addbsil plus the
    // payload come out. Removing the flag as well would delete a field the
    // syntax always has.
    std::vector<BitRange> removed;
    removed.reserve(map.skip_fields.size() + 2);
    removed.insert(removed.end(), map.skip_fields.begin(), map.skip_fields.end());
    const bool strip_addbsi = layout.addbsi_object_extension && layout.addbsi.has_value();
    if (strip_addbsi && layout.addbsi->last > layout.addbsi->first) {
        removed.push_back(BitRange{.first = layout.addbsi->first + 1, .last = layout.addbsi->last});
    }
    // blkstrtinfo holds each later block's offset from the start of the frame,
    // in a field as wide as frmsiz makes it: both change here. It is optional,
    // and says nothing the blocks do not, so its flag is cleared and the element
    // goes - only from a frame that loses something else as well, which the check
    // below keeps to: a frame that keeps its bits keeps its offsets.
    const bool strip_block_starts = !removed.empty() && map.block_start_info.has_value();
    if (strip_block_starts) {
        removed.push_back(
            BitRange{.first = map.block_start_info->first + 1, .last = map.block_start_info->last});
    }
    std::sort(removed.begin(), removed.end(),
              [](const BitRange& a, const BitRange& b) { return a.first < b.first; });

    std::size_t removed_bits = 0;
    for (const auto& range : removed) {
        removed_bits += range.bits();
    }
    if (removed_bits == 0) {
        return FrameResult{.bytes = {frame.begin(), frame.end()}, .changed = false};
    }

    const std::size_t kept_bits = map.audio_end_bits - removed_bits;
    // A syncframe is a whole number of 16-bit words (§E2.3.1.3), so the
    // padding runs to the next word boundary that still fits the tail.
    const std::size_t words = (kept_bits + kTailBits + 15) / 16;
    const std::size_t total_bits = words * 16;
    const std::size_t spare = total_bits - kept_bits - kTailBits;

    BitAppender out{total_bits};
    std::size_t next = 0;  // index into `removed`
    for (std::size_t bit = 0; bit < map.audio_end_bits;) {
        if (next < removed.size() && bit == removed[next].first) {
            bit = removed[next].last + 1;
            ++next;
            continue;
        }
        // The flags whose fields have just gone: skipflde says there are no
        // per-block skip fields, addbsie that there is no addbsi element, and
        // blkstrtinfoe that there are no block offsets.
        const bool force_zero = bit == layout.skipflde_bit ||
                                (strip_addbsi && bit == layout.addbsi->first) ||
                                (strip_block_starts && bit == map.block_start_info->first);
        out.push(!force_zero && bit_at(frame, bit));
        ++bit;
    }
    out.push_zeros(spare);  // auxbits: padding, and nothing else
    out.push_zeros(1);      // auxdatae
    out.push_zeros(1);      // crcrsv
    out.push_zeros(16);     // crc2, stamped below

    std::vector<std::byte> bytes = out.take();
    if (bytes.size() != words * 2) {
        // Unreachable for a mapped frame - kept_bits came from the same walk
        // the copy loop above followed - but a size mismatch here would put
        // the frmsiz patch and the CRC on the wrong bytes.
        return std::unexpected(StripError::kUnsupportedFrame);
    }

    // §E2.3.1.3: frmsiz is the word count minus one, in the 11 bits that
    // straddle bytes 2 and 3 (the low 3 bits of byte 2, then all of byte 3).
    const auto frmsiz = static_cast<std::uint32_t>(words - 1);
    bytes[2] = static_cast<std::byte>((std::to_integer<std::uint32_t>(bytes[2]) & 0xF8u) |
                                      ((frmsiz >> 8) & 0x07u));
    bytes[3] = static_cast<std::byte>(frmsiz & 0xFFu);

    // §5.4.5.2: crc2 covers everything after the syncword up to itself, and
    // it is the LAST field in the frame, so this is a plain forward recompute
    // over the finished bytes. A crc2 that lands on the syncword would give a
    // stream scanner a false frame start, so the same escape the encoder uses
    // applies here: flip crcrsv (§5.4.5.1, a reserved bit with no other
    // meaning) and recompute.
    const std::span<const std::byte> view{bytes};
    std::uint16_t crc2 = crc16(view.subspan(2, bytes.size() - 4));
    if (crc2 == kSyncWord) {
        bytes[bytes.size() - 3] ^= std::byte{0x01};
        crc2 = crc16(view.subspan(2, bytes.size() - 4));
    }
    bytes[bytes.size() - 2] = static_cast<std::byte>(crc2 >> 8);
    bytes[bytes.size() - 1] = static_cast<std::byte>(crc2 & 0xFF);
    return FrameResult{.bytes = std::move(bytes), .changed = true};
}

}  // namespace

std::string_view describe(StripError error) {
    switch (error) {
        case StripError::kEmpty:
            return "no frames in stream";
        case StripError::kLostSync:
            return "lost sync: expected 0x0B77";
        case StripError::kTruncated:
            return "stream ends mid-frame";
        case StripError::kNotEac3:
            return "no E-AC-3 frame in the stream: only Annex E frames can carry an object layer";
        case StripError::kUnsupportedFrame:
            return "frame carries a skip field or object-audio marker in a bitstream shape this "
                   "build cannot rewrite";
        case StripError::kFrameSizeDependentField:
            return "frame carries blkstrtinfo, whose width depends on the frame size";
        case StripError::kDamagedFrame:
            return "frame carries a skip field or object-audio marker and fails its CRC check";
    }
    return "unknown error";
}

std::expected<StrippedStream, StripError> strip_objects(std::span<const std::byte> stream) {
    if (stream.size() < 6) {
        return std::unexpected(StripError::kEmpty);
    }
    StrippedStream result;
    result.bytes.reserve(stream.size());
    bool any_eac3 = false;
    std::size_t offset = 0;
    while (offset < stream.size()) {
        const auto rest = stream.subspan(offset);
        if (!sync_at(stream, offset) || rest.size() < 6) {
            return std::unexpected(StripError::kLostSync);
        }
        // Both formats put bsid at bit 40 (see elementary.hpp).
        const auto bsid = static_cast<int>((std::to_integer<std::uint32_t>(rest[5]) >> 3) & 0x1F);
        if (bsid <= kAc3MaxBsid) {
            // §E2.3.1.2's legacy core, which a Blu-ray 7.1 stream puts ahead of
            // its dependent substreams. It has none of the fields an object
            // layer lives in, so it goes through as it is.
            const auto core = ac3_frame_size(rest);
            if (!core) {
                return std::unexpected(StripError::kLostSync);
            }
            if (*core > rest.size()) {
                return std::unexpected(StripError::kTruncated);
            }
            ++result.frames_total;
            result.bytes.insert(result.bytes.end(), rest.begin(),
                                rest.begin() + static_cast<std::ptrdiff_t>(*core));
            offset += *core;
            continue;
        }
        if (bsid != eac3::kBsid) {
            return std::unexpected(StripError::kNotEac3);
        }
        any_eac3 = true;
        const std::size_t size = emdf::syncframe_size(rest);
        if (size > rest.size()) {
            return std::unexpected(StripError::kTruncated);
        }
        const auto frame = stream.subspan(offset, size);
        ++result.frames_total;

        const FrameLayout layout = emdf::walk_frame(frame);
        // A frame with neither signal has no object layer, whatever its shape.
        const bool carries_objects =
            layout.object_signals && (layout.skipflde || layout.addbsi_object_extension);
        if (!carries_objects) {
            result.bytes.insert(result.bytes.end(), frame.begin(), frame.end());
            offset += size;
            continue;
        }
        const auto map = layout.supported ? std::expected<Excision, StripError>{excision_of(layout)}
                                          : decoded_excision(frame, layout.skipflde);
        if (!map) {
            return std::unexpected(map.error());
        }
        auto rewritten = rewrite_frame(frame, layout, *map);
        if (!rewritten) {
            return std::unexpected(rewritten.error());
        }
        if (rewritten->changed) {
            ++result.frames_stripped;
            result.bytes_removed += size - rewritten->bytes.size();
        }
        result.bytes.insert(result.bytes.end(), rewritten->bytes.begin(), rewritten->bytes.end());
        offset += size;
    }
    if (result.frames_total == 0) {
        return std::unexpected(StripError::kEmpty);
    }
    // AC-3 frames alone are refused rather than reported as "nothing to strip",
    // which would read as a successful no-op on the wrong input.
    if (!any_eac3) {
        return std::unexpected(StripError::kNotEac3);
    }
    return result;
}

}  // namespace iclforge::ac3::io
