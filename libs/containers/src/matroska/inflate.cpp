#include "matroska/inflate.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace iclforge::inline v1::containers::matroska::detail {

namespace {

// RFC 1951 section 3.2.7: the longest code of the literal/length and distance alphabets.
constexpr std::size_t kMaxCodeBits = 15;
constexpr std::size_t kMaxSymbols = 288;
constexpr std::uint16_t kEndOfBlock = 256;

// Section 3.2.5: the first length and the extra bits of the codes 257 to 285, and the first
// distance and the extra bits of the codes 0 to 29.
struct Range {
    std::uint16_t base = 0;
    std::uint8_t extra_bits = 0;
};
constexpr std::array<Range, 29> kLengths{
    {{3, 0},  {4, 0},  {5, 0},  {6, 0},   {7, 0},   {8, 0},   {9, 0},   {10, 0},  {11, 1}, {13, 1},
     {15, 1}, {17, 1}, {19, 2}, {23, 2},  {27, 2},  {31, 2},  {35, 3},  {43, 3},  {51, 3}, {59, 3},
     {67, 4}, {83, 4}, {99, 4}, {115, 4}, {131, 5}, {163, 5}, {195, 5}, {227, 5}, {258, 0}}};
constexpr std::array<Range, 30> kDistances{
    {{1, 0},     {2, 0},     {3, 0},     {4, 0},      {5, 1},      {7, 1},
     {9, 2},     {13, 2},    {17, 3},    {25, 3},     {33, 4},     {49, 4},
     {65, 5},    {97, 5},    {129, 6},   {193, 6},    {257, 7},    {385, 7},
     {513, 8},   {769, 8},   {1025, 9},  {1537, 9},   {2049, 10},  {3073, 10},
     {4097, 11}, {6145, 11}, {8193, 12}, {12289, 12}, {16385, 13}, {24577, 13}}};

// Section 3.2.7: the order in which the lengths of the code length codes are stored.
constexpr std::array<std::uint8_t, 19> kCodeLengthOrder{16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                        11, 4,  12, 3, 13, 2, 14, 1, 15};

// Section 3.1.1: bits are taken from the least significant end of each byte.
class BitReader {
   public:
    explicit BitReader(std::span<const std::byte> bytes) : bytes_(bytes) {}

    [[nodiscard]] std::optional<std::uint32_t> bits(std::size_t count) {
        while (held_ < count) {
            if (next_ == bytes_.size()) {
                return std::nullopt;
            }
            window_ |= std::to_integer<std::uint32_t>(bytes_[next_++]) << held_;
            held_ += 8;
        }
        const std::uint32_t value = window_ & ((std::uint32_t{1} << count) - 1U);
        window_ >>= count;
        held_ -= count;
        return value;
    }

    // Leaves what is left of the byte being read.
    void align() {
        window_ = 0;
        held_ = 0;
    }

    // `count` whole bytes, once aligned.
    [[nodiscard]] std::optional<std::span<const std::byte>> bytes(std::size_t count) {
        if (count > bytes_.size() - next_) {
            return std::nullopt;
        }
        const auto taken = bytes_.subspan(next_, count);
        next_ += count;
        return taken;
    }

   private:
    std::span<const std::byte> bytes_;
    std::size_t next_ = 0;
    // At most 7 bits stay behind a read, and no read is longer than 16, so 32 bits hold them.
    std::uint32_t window_ = 0;
    std::size_t held_ = 0;
};

// A prefix code given by the length of each symbol's code (section 3.2.2): codes of one length are
// consecutive values in symbol order, and shorter codes come before longer ones.
class PrefixCode {
   public:
    // False when more codes are asked for than their lengths leave room for. A code that leaves
    // some patterns unused is taken, and one of those patterns is refused where it is met.
    [[nodiscard]] bool assign(std::span<const std::uint8_t> lengths) {
        count_.fill(0);
        for (const std::uint8_t length : lengths) {
            ++count_[length];
        }
        count_[0] = 0;
        std::uint32_t code = 0;
        std::uint16_t index = 0;
        for (std::size_t bits = 1; bits <= kMaxCodeBits; ++bits) {
            code = (code + count_[bits - 1]) << 1U;
            if (code + count_[bits] > (std::uint32_t{1} << bits)) {
                return false;
            }
            first_code_[bits] = code;
            first_index_[bits] = index;
            index = static_cast<std::uint16_t>(index + count_[bits]);
        }
        auto next = first_index_;
        for (std::size_t symbol = 0; symbol < lengths.size(); ++symbol) {
            if (lengths[symbol] != 0) {
                symbols_[next[lengths[symbol]]++] = static_cast<std::uint16_t>(symbol);
            }
        }
        return true;
    }

    // Section 3.1.1: a code is packed starting with its most significant bit.
    [[nodiscard]] std::optional<std::uint16_t> read(BitReader& in) const {
        std::uint32_t code = 0;
        for (std::size_t bits = 1; bits <= kMaxCodeBits; ++bits) {
            const auto bit = in.bits(1);
            if (!bit) {
                return std::nullopt;
            }
            code = (code << 1U) | *bit;
            if (code < first_code_[bits] + count_[bits]) {
                return symbols_[first_index_[bits] + (code - first_code_[bits])];
            }
        }
        return std::nullopt;
    }

   private:
    std::array<std::uint16_t, kMaxCodeBits + 1> count_{};
    std::array<std::uint32_t, kMaxCodeBits + 1> first_code_{};
    std::array<std::uint16_t, kMaxCodeBits + 1> first_index_{};
    std::array<std::uint16_t, kMaxSymbols> symbols_{};
};

struct BlockCodes {
    PrefixCode literals;
    PrefixCode distances;
};

// Section 3.2.6.
[[nodiscard]] bool fixed_codes(BlockCodes& out) {
    std::array<std::uint8_t, kMaxSymbols> literals{};
    std::fill(literals.begin(), literals.begin() + 144, std::uint8_t{8});
    std::fill(literals.begin() + 144, literals.begin() + 256, std::uint8_t{9});
    std::fill(literals.begin() + 256, literals.begin() + 280, std::uint8_t{7});
    std::fill(literals.begin() + 280, literals.end(), std::uint8_t{8});
    std::array<std::uint8_t, 32> distances{};
    distances.fill(5);
    return out.literals.assign(literals) && out.distances.assign(distances);
}

// Section 3.2.7: the two codes of the block, their lengths themselves coded.
[[nodiscard]] bool read_dynamic_codes(BitReader& in, BlockCodes& out) {
    const auto hlit = in.bits(5);
    const auto hdist = in.bits(5);
    const auto hclen = in.bits(4);
    if (!hlit || !hdist || !hclen || *hlit > 29) {
        return false;
    }
    const std::size_t literal_count = *hlit + 257;
    const std::size_t total = literal_count + *hdist + 1;

    std::array<std::uint8_t, kCodeLengthOrder.size()> code_lengths{};
    for (std::size_t i = 0; i < *hclen + 4; ++i) {
        const auto length = in.bits(3);
        if (!length) {
            return false;
        }
        code_lengths[kCodeLengthOrder[i]] = static_cast<std::uint8_t>(*length);
    }
    PrefixCode lengths_code;
    if (!lengths_code.assign(code_lengths)) {
        return false;
    }

    // One sequence for both alphabets: a repeat may run from one into the other.
    std::array<std::uint8_t, 286 + 32> lengths{};
    for (std::size_t at = 0; at < total;) {
        const auto symbol = lengths_code.read(in);
        if (!symbol) {
            return false;
        }
        if (*symbol < 16) {
            lengths[at++] = static_cast<std::uint8_t>(*symbol);
            continue;
        }
        if (*symbol == 16 && at == 0) {
            return false;  // there is no length before the first to copy
        }
        const std::uint8_t value = *symbol == 16 ? lengths[at - 1] : std::uint8_t{0};
        const auto more = in.bits(*symbol == 16 ? 2 : *symbol == 17 ? 3 : 7);
        const std::size_t repeat = more.value_or(0) + (*symbol == 18 ? 11U : 3U);
        if (!more || repeat > total - at) {
            return false;
        }
        std::fill_n(lengths.begin() + static_cast<std::ptrdiff_t>(at), repeat, value);
        at += repeat;
    }
    const std::span<const std::uint8_t> all{lengths};
    return out.literals.assign(all.first(literal_count)) &&
           out.distances.assign(all.subspan(literal_count, total - literal_count));
}

// Section 3.2.4: a block of bytes as they are, with its length stored twice.
[[nodiscard]] InflateStatus stored_block(BitReader& in, std::uint64_t max_bytes, std::size_t start,
                                         std::vector<std::byte>& out) {
    in.align();
    const auto length = in.bits(16);
    const auto complement = in.bits(16);
    if (!length || !complement || (*length ^ *complement) != 0xFFFFU) {
        return InflateStatus::kMalformed;
    }
    const auto bytes = in.bytes(*length);
    if (!bytes) {
        return InflateStatus::kMalformed;
    }
    if (bytes->size() > max_bytes - (out.size() - start)) {
        return InflateStatus::kTooLong;
    }
    out.insert(out.end(), bytes->begin(), bytes->end());
    return InflateStatus::kOk;
}

// Section 3.2.3: the symbols of a compressed block, to its end-of-block code. `start` is where the
// data begins in `out`: no distance reaches further back.
[[nodiscard]] InflateStatus coded_block(BitReader& in, const BlockCodes& codes,
                                        std::uint64_t max_bytes, std::size_t start,
                                        std::vector<std::byte>& out) {
    for (;;) {
        const auto symbol = codes.literals.read(in);
        if (!symbol) {
            return InflateStatus::kMalformed;
        }
        if (*symbol == kEndOfBlock) {
            return InflateStatus::kOk;
        }
        const std::uint64_t made = out.size() - start;
        if (*symbol < kEndOfBlock) {
            if (made == max_bytes) {
                return InflateStatus::kTooLong;
            }
            out.push_back(static_cast<std::byte>(*symbol));
            continue;
        }
        const std::size_t length_code = *symbol - kEndOfBlock - 1U;
        if (length_code >= kLengths.size()) {
            return InflateStatus::kMalformed;
        }
        const auto more_length = in.bits(kLengths[length_code].extra_bits);
        const auto distance_code = codes.distances.read(in);
        if (!more_length || !distance_code || *distance_code >= kDistances.size()) {
            return InflateStatus::kMalformed;
        }
        const auto more_distance = in.bits(kDistances[*distance_code].extra_bits);
        if (!more_distance) {
            return InflateStatus::kMalformed;
        }
        const std::size_t length = kLengths[length_code].base + *more_length;
        const std::size_t distance = kDistances[*distance_code].base + *more_distance;
        if (distance > made) {
            return InflateStatus::kMalformed;
        }
        if (length > max_bytes - made) {
            return InflateStatus::kTooLong;
        }
        // A byte at a time: the copied string may overlap the place it is copied to.
        for (std::size_t i = 0; i < length; ++i) {
            out.push_back(out[out.size() - distance]);
        }
    }
}

// RFC 1950 section 2.2: the check value of the decompressed data.
[[nodiscard]] std::uint32_t adler32(std::span<const std::byte> data) {
    constexpr std::uint32_t kModulus = 65521;
    // Neither sum can pass 32 bits in this many bytes.
    constexpr std::size_t kRun = 4096;
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    while (!data.empty()) {
        const auto run = data.first(std::min(kRun, data.size()));
        for (const std::byte byte : run) {
            a += std::to_integer<std::uint32_t>(byte);
            b += a;
        }
        a %= kModulus;
        b %= kModulus;
        data = data.subspan(run.size());
    }
    return (b << 16U) | a;
}

}  // namespace

InflateStatus inflate_zlib(std::span<const std::byte> in, std::uint64_t max_bytes,
                           std::vector<std::byte>& out) {
    // RFC 1950 section 2.2: CMF (CM in the low 4 bits, 8 is deflate; CINFO in the high 4, a window
    // of 2^(CINFO + 8) bytes, 7 at most) and FLG, together a multiple of 31. FDICT (0x20) names a
    // preset dictionary, which Matroska has no place for.
    if (in.size() < 2) {
        return InflateStatus::kMalformed;
    }
    const auto cmf = std::to_integer<std::uint32_t>(in[0]);
    const auto flg = std::to_integer<std::uint32_t>(in[1]);
    if ((cmf & 0x0FU) != 8 || (cmf >> 4U) > 7 || ((cmf << 8U) | flg) % 31 != 0 ||
        (flg & 0x20U) != 0) {
        return InflateStatus::kMalformed;
    }

    BitReader reader{in.subspan(2)};
    const std::size_t start = out.size();
    BlockCodes codes;
    for (bool last = false; !last;) {
        const auto final_block = reader.bits(1);
        const auto type = reader.bits(2);
        if (!final_block || !type) {
            return InflateStatus::kMalformed;
        }
        last = *final_block == 1;
        InflateStatus status = InflateStatus::kMalformed;
        if (*type == 0) {
            status = stored_block(reader, max_bytes, start, out);
        } else if ((*type == 1 && fixed_codes(codes)) ||
                   (*type == 2 && read_dynamic_codes(reader, codes))) {
            status = coded_block(reader, codes, max_bytes, start, out);
        }
        if (status != InflateStatus::kOk) {
            return status;
        }
    }

    reader.align();
    const auto check = reader.bytes(4);
    if (!check) {
        return InflateStatus::kMalformed;
    }
    std::uint32_t stored = 0;
    for (const std::byte byte : *check) {
        stored = (stored << 8U) | std::to_integer<std::uint32_t>(byte);
    }
    return stored == adler32(std::span<const std::byte>{out}.subspan(start))
               ? InflateStatus::kOk
               : InflateStatus::kMalformed;
}

}  // namespace iclforge::containers::matroska::detail
