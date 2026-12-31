#include "iclforge/containers/iec61937/mat.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace iclforge::inline v1::containers::iec61937 {

namespace {

// ERRATA M6: the three code words, in the payload's own byte order, as FFmpeg's `spdif` muxer
// writes them for TrueHD. TH spec §21.3 names no code word.
constexpr std::array<std::uint8_t, kMatStartCodeBytes> kStartCode{
    0x07, 0x9E, 0x00, 0x03, 0x84, 0x01, 0x01, 0x01, 0x80, 0x00,
    0x56, 0xA5, 0x3B, 0xF4, 0x81, 0x83, 0x49, 0x80, 0x77, 0xE0};
constexpr std::array<std::uint8_t, kMatMiddleCodeBytes> kMiddleCode{
    0xC3, 0xC1, 0x42, 0x49, 0x3B, 0xFA, 0x82, 0x83, 0x49, 0x80, 0x77, 0xE0};
constexpr std::array<std::uint8_t, kMatEndCodeBytes> kEndCode{
    0xC3, 0xC2, 0xC0, 0xC4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x97, 0x11};

// TH spec §3.1: the access unit's length is the 12 bits after the check nibble, in 16-bit words.
constexpr std::size_t kLengthMask = 0x0FFF;
constexpr std::size_t kMinAccessUnitBytes = 4;

// A code word, or the edge of a burst, that access units go round: [begin, end) in burst offsets.
struct Gap {
    std::int64_t begin = 0;
    std::int64_t end = 0;
};

constexpr std::int64_t kBurst = static_cast<std::int64_t>(kMatBurstBytes);
constexpr std::int64_t kPayloadAt = static_cast<std::int64_t>(kMatPreambleBytes);
constexpr std::array<Gap, 3> kGaps{{
    {.begin = 0, .end = kPayloadAt + static_cast<std::int64_t>(kMatStartCodeBytes)},
    {.begin = kPayloadAt + static_cast<std::int64_t>(kMatMiddleCodeOffset),
     .end = kPayloadAt + static_cast<std::int64_t>(kMatMiddleCodeOffset + kMatMiddleCodeBytes)},
    {.begin = kPayloadAt + static_cast<std::int64_t>(kMatEndCodeOffset), .end = kBurst},
}};

// How far apart two access units' timing may put them before they are taken as not following on. A
// unit starts to arrive at least one unit and at most 75 ms before its decode (TH spec §18.1), so
// 75 ms is the longest step from one start to the next: 90 units at 48 kHz.
constexpr std::int64_t kLongestStepBytes = 90 * static_cast<std::int64_t>(kMatUnitPeriodBytes);

// The first offset at or after `at` that can hold a byte of an access unit; kBurst when this burst
// has none.
[[nodiscard]] std::int64_t next_free(std::int64_t at) {
    for (const Gap& gap : kGaps) {
        if (at >= gap.begin && at < gap.end) {
            at = gap.end;
        }
    }
    return at;
}

// How many bytes can go in a row from `at`, which next_free() gave.
[[nodiscard]] std::int64_t room_at(std::int64_t at) {
    for (const Gap& gap : kGaps) {
        if (at < gap.begin) {
            return gap.begin - at;
        }
    }
    return 0;
}

[[nodiscard]] std::uint8_t u8(std::byte b) {
    return std::to_integer<std::uint8_t>(b);
}

// The access unit's own length from its first two bytes, or 0 when they say none.
[[nodiscard]] std::size_t length_of(std::span<const std::byte> bytes) {
    if (bytes.size() < 2) {
        return 0;
    }
    return ((static_cast<std::size_t>(u8(bytes[0])) << 8U | u8(bytes[1])) & kLengthMask) * 2U;
}

// Whether the access unit opens with a major sync, after its four-byte header: format_sync is
// 0xF8726FBA for TrueHD and 0xF8726FBB for MLP (TH spec §4.1).
[[nodiscard]] bool has_major_sync(std::span<const std::byte> unit) {
    return unit.size() >= 8 && u8(unit[4]) == 0xF8 && u8(unit[5]) == 0x72 && u8(unit[6]) == 0x6F &&
           (u8(unit[7]) & 0xFEU) == 0xBA;
}

// The samples an access unit lasts, from the rate its major sync states: 40 at 48 and 44.1 kHz,
// doubled and doubled again (TH spec §1.4). The rate is the first field after format_sync in TrueHD
// and follows the two groups' bit depths in MLP. 0 when the unit has no major sync or names no
// rate.
[[nodiscard]] int samples_of(std::span<const std::byte> unit) {
    if (unit.size() < 10 || !has_major_sync(unit)) {
        return 0;
    }
    const unsigned rate = u8(unit[u8(unit[7]) == 0xBA ? 8 : 9]) >> 4U;
    return (rate & 0x7U) <= 2U ? 40 << (rate & 0x7U) : 0;
}

void swap_words(std::span<std::byte> bytes) {
    for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
        std::swap(bytes[i], bytes[i + 1]);
    }
}

void put_bytes(std::span<std::byte> out, std::size_t at, std::span<const std::uint8_t> code) {
    for (std::size_t i = 0; i < code.size(); ++i) {
        out[at + i] = static_cast<std::byte>(code[i]);
    }
}

[[nodiscard]] bool matches(std::span<const std::byte> bytes, std::size_t at,
                           std::span<const std::uint8_t> code) {
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (u8(bytes[at + i]) != code[i]) {
            return false;
        }
    }
    return true;
}

// Reads access units out of the payload of consecutive bursts, code words already left out.
class UnitReader {
   public:
    explicit UnitReader(std::vector<std::vector<std::byte>>& out) : out_(&out) {}

    // False when what is there cannot be an access unit.
    [[nodiscard]] bool feed(std::span<const std::byte> bytes) {
        for (std::size_t at = 0; at + 1 < bytes.size();) {
            if (unit_.empty()) {
                const std::size_t length = length_of(bytes.subspan(at, 2));
                if (length == 0 && u8(bytes[at]) == 0) {
                    at += 2;  // padding: no access unit starts with a zero word
                    continue;
                }
                if (length < kMinAccessUnitBytes && !lost_) {
                    if (locked_) {
                        return false;
                    }
                    lose();
                }
                // Lost, the bytes are only gathered, for the search below.
                needed_ = lost_ ? kSearchBytes : length;
            }
            const std::size_t take = std::min(needed_ - unit_.size(), bytes.size() - at);
            const auto first = bytes.begin() + static_cast<std::ptrdiff_t>(at);
            unit_.insert(unit_.end(), first, first + static_cast<std::ptrdiff_t>(take));
            at += take;
            if (unit_.size() == needed_ && !take_unit()) {
                return false;
            }
        }
        return true;
    }

    // Whether what was read is access units: false when it was not, and no major sync was found.
    [[nodiscard]] bool finish() {
        if (lost_) {
            const std::size_t at = find_sync();
            return at < unit_.size() && restart(at);
        }
        return true;
    }

   private:
    // An access unit's header and the format_sync after it.
    static constexpr std::size_t kSyncReach = 8;
    static constexpr std::size_t kSearchBytes = 4096;

    void lose() {
        lost_ = true;
        out_->clear();
    }

    // The unit gathered is whole. Until the first major sync, what reads as units may be the rest
    // of one that the start of the carrier cut, so the sync is looked for inside them as well, and
    // reading starts again at the unit it opens.
    [[nodiscard]] bool take_unit() {
        if (!locked_) {
            if (const std::size_t at = find_sync(); at < unit_.size()) {
                return restart(at);
            }
        }
        if (lost_) {
            // Keep what a sync word could still begin in.
            unit_.erase(unit_.begin(), unit_.end() - static_cast<std::ptrdiff_t>(kSyncReach - 2));
            return true;
        }
        out_->push_back(std::move(unit_));
        unit_.clear();
        return true;
    }

    // Where in the bytes gathered an access unit with a major sync starts; their size when none
    // does.
    [[nodiscard]] std::size_t find_sync() const {
        for (std::size_t at = 0; at + kSyncReach <= unit_.size(); at += 2) {
            const std::span<const std::byte> here = std::span<const std::byte>{unit_}.subspan(at);
            if (has_major_sync(here) && length_of(here) >= kSyncReach) {
                return at;
            }
        }
        return unit_.size();
    }

    // Reads the bytes gathered again from `at`, and drops what was read before them.
    [[nodiscard]] bool restart(std::size_t at) {
        const std::vector<std::byte> rest(unit_.begin() + static_cast<std::ptrdiff_t>(at),
                                          unit_.end());
        out_->clear();
        unit_.clear();
        lost_ = false;
        locked_ = true;
        return feed(rest);
    }

    std::vector<std::vector<std::byte>>* out_;
    std::vector<std::byte> unit_;
    std::size_t needed_ = 0;
    bool locked_ = false;
    bool lost_ = false;
};

}  // namespace

std::string_view describe(MatError error) {
    switch (error) {
        case MatError::kNotAnAccessUnit:
            return "not a TrueHD access unit: fewer than four bytes, an odd length, or a length "
                   "field that "
                   "disagrees with the bytes";
        case MatError::kNoSync:
            return "no IEC 61937 preamble where a MAT burst has to start";
        case MatError::kNotMat:
            return "a burst whose data type is not 22";
        case MatError::kTruncatedBurst:
            return "the carrier ends part-way through a MAT burst";
        case MatError::kBadCode:
            return "a MAT start, middle or end code that is not the expected one";
        case MatError::kBadAccessUnit:
            return "bytes in a MAT burst that are neither padding nor an access unit";
    }
    return "unknown error";
}

std::vector<std::byte> MatPacker::take_burst() {
    // Pa, Pb, Pc and Pd in natural order; the swap below puts them in the carrier's.
    const std::array<std::uint16_t, 4> preamble{0xF872, 0x4E1F, kMatPc, kMatPd};
    for (std::size_t i = 0; i < preamble.size(); ++i) {
        burst_[2 * i] = static_cast<std::byte>(preamble[i] >> 8U);
        burst_[(2 * i) + 1] = static_cast<std::byte>(preamble[i] & 0xFFU);
    }
    put_bytes(burst_, kMatPreambleBytes, kStartCode);
    put_bytes(burst_, kMatPreambleBytes + kMatMiddleCodeOffset, kMiddleCode);
    put_bytes(burst_, kMatPreambleBytes + kMatEndCodeOffset, kEndCode);
    swap_words(burst_);
    std::vector<std::byte> out(kMatBurstBytes);
    out.swap(burst_);
    held_ = 0;
    cursor_ = std::max<std::int64_t>(cursor_ - kBurst, 0);
    unit_start_ -= kBurst;
    return out;
}

std::expected<std::vector<std::vector<std::byte>>, MatError> MatPacker::push(
    std::span<const std::byte> access_unit) {
    if (access_unit.size() < kMinAccessUnitBytes || (access_unit.size() & 1U) != 0 ||
        length_of(access_unit) != access_unit.size()) {
        return std::unexpected(MatError::kNotAnAccessUnit);
    }
    const auto timing = static_cast<std::uint16_t>((u8(access_unit[2]) << 8U) | u8(access_unit[3]));

    if (const int samples = samples_of(access_unit); samples != 0) {
        unit_samples_ = samples;
    }

    // Where the timing puts the unit. The time of a stream counts from its first burst's start
    // code.
    std::int64_t start = kPayloadAt;
    if (started_) {
        std::int64_t period = static_cast<std::int64_t>(kMatUnitPeriodBytes);
        if (unit_samples_ != 0) {
            const auto samples = static_cast<std::uint16_t>(timing - input_timing_);
            const std::int64_t apart = samples * (period / unit_samples_);
            if (apart <= kLongestStepBytes) {
                period = apart;
            }
        }
        // A unit that its timing puts on top of the one before follows it directly.
        start = std::max(unit_start_ + period, cursor_);
    }
    started_ = true;
    unit_start_ = start;
    input_timing_ = timing;

    // The bursts before the one the unit ends in are done. Those that lie in a gap whole hold
    // padding only.
    std::vector<std::vector<std::byte>> done;
    cursor_ = start;
    std::span<const std::byte> rest = access_unit;
    bool counted = false;
    while (!rest.empty()) {
        if (cursor_ < kBurst) {
            cursor_ = next_free(cursor_);
        }
        if (cursor_ >= kBurst) {
            done.push_back(take_burst());
            counted = false;
            continue;
        }
        const auto take = std::min(static_cast<std::size_t>(room_at(cursor_)), rest.size());
        std::copy_n(rest.begin(), take, burst_.begin() + static_cast<std::ptrdiff_t>(cursor_));
        cursor_ += static_cast<std::int64_t>(take);
        rest = rest.subspan(take);
        held_ += counted ? 0U : 1U;
        counted = true;
    }
    // A code word that the unit's end meets is counted with the unit and not with the gap after it.
    cursor_ = next_free(cursor_);
    if (cursor_ >= kBurst) {
        cursor_ = kBurst + next_free(0);
    }
    return done;
}

std::optional<std::vector<std::byte>> MatPacker::flush() {
    if (held_ == 0) {
        return std::nullopt;
    }
    std::vector<std::byte> burst = take_burst();
    cursor_ = 0;
    started_ = false;
    return burst;
}

std::expected<std::vector<std::byte>, MatError> wrap_mat_stream(
    std::span<const std::span<const std::byte>> access_units) {
    MatPacker packer;
    std::vector<std::byte> carrier;
    for (const auto& unit : access_units) {
        auto pushed = packer.push(unit);
        if (!pushed) {
            return std::unexpected(pushed.error());
        }
        for (const std::vector<std::byte>& burst : *pushed) {
            carrier.insert(carrier.end(), burst.begin(), burst.end());
        }
    }
    if (auto last = packer.flush()) {
        carrier.insert(carrier.end(), last->begin(), last->end());
    }
    return carrier;
}

std::expected<std::vector<std::vector<std::byte>>, MatError> unwrap_mat_stream(
    std::span<const std::byte> carrier) {
    std::vector<std::vector<std::byte>> out;
    if (carrier.empty()) {
        return out;
    }
    // The first burst's Pa and Pb give the word order: F872 4E1F as bytes F8 72 4E 1F is
    // big-endian, as 72 F8 1F 4E little-endian (the order FFmpeg's muxer writes).
    if (carrier.size() < 4) {
        return std::unexpected(MatError::kNoSync);
    }
    const auto head = [&](std::size_t i) { return u8(carrier[i]); };
    bool little_endian = false;
    if (head(0) == 0x72 && head(1) == 0xF8 && head(2) == 0x1F && head(3) == 0x4E) {
        little_endian = true;
    } else if (!(head(0) == 0xF8 && head(1) == 0x72 && head(2) == 0x4E && head(3) == 0x1F)) {
        return std::unexpected(MatError::kNoSync);
    }

    UnitReader reader(out);
    std::vector<std::byte> burst(kMatBurstBytes);
    for (std::size_t pos = 0; pos < carrier.size(); pos += kMatBurstBytes) {
        if (carrier.size() - pos < kMatBurstBytes) {
            return std::unexpected(MatError::kTruncatedBurst);
        }
        std::copy_n(carrier.begin() + static_cast<std::ptrdiff_t>(pos), kMatBurstBytes,
                    burst.begin());
        if (little_endian) {
            swap_words(burst);
        }
        if (u8(burst[0]) != 0xF8 || u8(burst[1]) != 0x72 || u8(burst[2]) != 0x4E ||
            u8(burst[3]) != 0x1F) {
            return std::unexpected(MatError::kNoSync);
        }
        const std::uint16_t pc = static_cast<std::uint16_t>((u8(burst[4]) << 8U) | u8(burst[5]));
        if ((pc & 0x1FU) != (kMatPc & 0x1FU)) {
            return std::unexpected(MatError::kNotMat);
        }
        const std::span<const std::byte> payload{burst.data() + kMatPreambleBytes,
                                                 kMatPayloadBytes};
        if (!matches(payload, 0, kStartCode) ||
            !matches(payload, kMatMiddleCodeOffset, kMiddleCode) ||
            !matches(payload, kMatEndCodeOffset, kEndCode)) {
            return std::unexpected(MatError::kBadCode);
        }
        constexpr std::size_t kSecondHalf = kMatMiddleCodeOffset + kMatMiddleCodeBytes;
        if (!reader.feed(
                payload.subspan(kMatStartCodeBytes, kMatMiddleCodeOffset - kMatStartCodeBytes)) ||
            !reader.feed(payload.subspan(kSecondHalf, kMatEndCodeOffset - kSecondHalf))) {
            return std::unexpected(MatError::kBadAccessUnit);
        }
    }
    if (!reader.finish()) {
        return std::unexpected(MatError::kBadAccessUnit);
    }
    return out;
}

}  // namespace iclforge::containers::iec61937
