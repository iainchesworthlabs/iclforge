#include "coded_bits_avx2.hpp"

#include <immintrin.h>

#include <array>
#include <cstddef>

// See coded_bits_avx2.hpp. Eight residuals a step in 32-bit lanes; the tail of fewer than eight is
// the scalar body's own arithmetic in 64 bits.

namespace iclforge::inline v1::truehd::internal::avx2 {

namespace {

constexpr std::int32_t kDomain = 1 << 30;

[[nodiscard]] bool any(__m256i mask) { return _mm256_movemask_epi8(mask) != 0; }

[[nodiscard]] std::int64_t horizontal_sum(__m256i v) {
    alignas(32) std::array<std::int32_t, 8> lanes{};
    _mm256_store_si256(reinterpret_cast<__m256i*>(lanes.data()), v);
    std::int64_t total = 0;
    for (const std::int32_t lane : lanes) {
        total += lane;
    }
    return total;
}

// True if a residual of the vector is outside +-2^30.
[[nodiscard]] __m256i outside_domain(__m256i x) {
    return _mm256_or_si256(_mm256_cmpgt_epi32(x, _mm256_set1_epi32(kDomain)),
                           _mm256_cmpgt_epi32(_mm256_set1_epi32(-kDomain), x));
}

}  // namespace

int huffman_bits(std::span<const std::int32_t> residuals, std::int32_t centre, int lb,
                 int min_symbol, int max_symbol, const std::uint8_t* lengths, int max_sample_bits,
                 int infeasible) {
    const int symbols = max_symbol - min_symbol + 1;
    // The lengths, one byte each, in two 16-byte halves that a byte shuffle reads: a gather costs
    // tens of cycles on several CPUs, and on others a security microcode update made it so.
    std::array<std::uint8_t, 32> table{};
    for (int i = 0; i < symbols; ++i) {
        table[static_cast<std::size_t>(i)] = lengths[i];
    }
    const auto half = [&table](std::size_t first) {
        return _mm256_broadcastsi128_si256(
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(table.data() + first)));
    };
    const __m256i v_low = half(0);
    const __m256i v_high = half(16);
    // A shuffle index with its top bit set reads 0: the three upper bytes of each lane.
    const __m256i v_byte0 = _mm256_set1_epi32(static_cast<std::int32_t>(0x80808000U));
    const __m256i v_15 = _mm256_set1_epi32(15);
    const __m256i v_centre = _mm256_set1_epi32(centre);
    const __m128i v_shift = _mm_cvtsi32_si128(lb);
    const __m256i v_min = _mm256_set1_epi32(min_symbol);
    const __m256i v_max = _mm256_set1_epi32(max_symbol);
    const __m256i v_last = _mm256_set1_epi32(symbols - 1);
    const __m256i v_zero = _mm256_setzero_si256();
    const __m256i v_lb = _mm256_set1_epi32(lb);
    const __m256i v_length_limit = _mm256_set1_epi32(max_sample_bits - lb);

    __m256i outside = v_zero;
    __m256i bad = v_zero;
    __m256i total = v_zero;
    const std::size_t n = residuals.size();
    std::size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        const __m256i x = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(residuals.data() + i));
        outside = _mm256_or_si256(outside, outside_domain(x));
        const __m256i symbol = _mm256_sra_epi32(_mm256_add_epi32(x, v_centre), v_shift);
        bad = _mm256_or_si256(bad, _mm256_or_si256(_mm256_cmpgt_epi32(v_min, symbol),
                                                   _mm256_cmpgt_epi32(symbol, v_max)));
        // A lane out of range reads a clamped slot, so the gather stays inside the table; the lane
        // has marked the block infeasible and its length is not used.
        const __m256i slot =
            _mm256_min_epi32(_mm256_max_epi32(_mm256_sub_epi32(symbol, v_min), v_zero), v_last);
        // Only the low four bits of an index select a byte, so one index serves both halves.
        const __m256i index = _mm256_or_si256(slot, v_byte0);
        const __m256i length =
            _mm256_blendv_epi8(_mm256_shuffle_epi8(v_low, index),
                               _mm256_shuffle_epi8(v_high, index), _mm256_cmpgt_epi32(slot, v_15));
        bad = _mm256_or_si256(bad, _mm256_cmpgt_epi32(length, v_length_limit));
        total = _mm256_add_epi32(total, _mm256_add_epi32(length, v_lb));
    }
    if (any(outside)) {
        return kUnhandled;
    }
    std::int64_t bits = horizontal_sum(total);
    bool infeasible_tail = false;
    for (; i < n; ++i) {
        const std::int64_t symbol = (std::int64_t{residuals[i]} + centre) >> lb;
        if (symbol < min_symbol || symbol > max_symbol) {
            infeasible_tail = true;
            break;
        }
        const int length = lengths[symbol - min_symbol];
        if (length + lb > max_sample_bits) {
            infeasible_tail = true;
            break;
        }
        bits += length + lb;
    }
    return (any(bad) || infeasible_tail) ? infeasible : static_cast<int>(bits);
}

int raw_bits(std::span<const std::int32_t> residuals, std::int32_t centre, int lb,
             int infeasible) {
    const __m256i v_centre = _mm256_set1_epi32(centre);
    const __m256i v_zero = _mm256_setzero_si256();
    const __m256i v_top = _mm256_set1_epi32((std::int32_t{1} << lb) - 1);
    __m256i outside = v_zero;
    __m256i bad = v_zero;
    const std::size_t n = residuals.size();
    std::size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        const __m256i x = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(residuals.data() + i));
        outside = _mm256_or_si256(outside, outside_domain(x));
        const __m256i t = _mm256_add_epi32(x, v_centre);
        bad = _mm256_or_si256(bad, _mm256_or_si256(_mm256_cmpgt_epi32(v_zero, t),
                                                   _mm256_cmpgt_epi32(t, v_top)));
    }
    if (any(outside)) {
        return kUnhandled;
    }
    bool infeasible_tail = false;
    const std::int64_t span = std::int64_t{1} << lb;
    for (; i < n; ++i) {
        const std::int64_t t = std::int64_t{residuals[i]} + centre;
        if (t < 0 || t >= span) {
            infeasible_tail = true;
            break;
        }
    }
    return (any(bad) || infeasible_tail)
               ? infeasible
               : static_cast<int>(static_cast<std::int64_t>(n) * lb);
}

namespace {

// v >> count in 64-bit lanes, rounding down, for |v| < 2^62: AVX2 has the logical shift alone.
[[nodiscard]] __m256i shift_right(__m256i v, __m128i count, __m256i bias, __m256i shifted_bias) {
    return _mm256_sub_epi64(_mm256_srl_epi64(_mm256_add_epi64(v, bias), count), shifted_bias);
}

}  // namespace

bool fir_residual(std::span<const std::int32_t> samples, std::span<const std::int32_t> coeff,
                  int shift, int quant, std::size_t first, std::span<std::int32_t> out) {
    const std::int64_t bias = std::int64_t{1} << 62;
    const __m256i v_bias = _mm256_set1_epi64x(bias);
    const __m128i v_shift = _mm_cvtsi32_si128(shift);
    const __m256i v_shifted = _mm256_set1_epi64x(bias >> shift);
    const __m128i v_quant = _mm_cvtsi32_si128(quant);
    const __m256i v_quantised = _mm256_set1_epi64x(bias >> quant);
    const std::int64_t keep = ~((std::int64_t{1} << quant) - 1);
    const __m256i v_keep = _mm256_set1_epi64x(keep);
    const __m256i v_top = _mm256_set1_epi64x(std::int64_t{1} << 30);
    const __m256i v_bottom = _mm256_set1_epi64x(-(std::int64_t{1} << 30));
    const __m256i v_even = _mm256_setr_epi32(0, 2, 4, 6, 0, 2, 4, 6);
    // A vector as a template argument loses its attributes, which GCC 16 refuses.
    struct Vector {
        __m256i lanes;
    };
    std::array<Vector, 8> v_coeff{};
    const std::size_t taps = coeff.size();
    for (std::size_t k = 0; k < taps; ++k) {
        v_coeff[k].lanes = _mm256_set1_epi64x(coeff[k]);
    }
    const auto load = [](const std::int32_t* from) {
        return _mm256_cvtepi32_epi64(_mm_loadu_si128(reinterpret_cast<const __m128i*>(from)));
    };
    __m256i outside = _mm256_setzero_si256();
    std::size_t t = first;
    for (; t + 4 <= samples.size(); t += 4) {
        const std::int32_t* const at = samples.data() + t;
        __m256i sum = _mm256_setzero_si256();
        for (std::size_t k = 0; k < taps; ++k) {
            sum = _mm256_add_epi64(sum, _mm256_mul_epi32(load(at - 1 - k), v_coeff[k].lanes));
        }
        const __m256i prediction =
            _mm256_and_si256(shift_right(sum, v_shift, v_bias, v_shifted), v_keep);
        const __m256i e = _mm256_sub_epi64(load(at), prediction);
        outside = _mm256_or_si256(outside, _mm256_or_si256(_mm256_cmpgt_epi64(e, v_top),
                                                           _mm256_cmpgt_epi64(v_bottom, e)));
        const __m256i units = shift_right(e, v_quant, v_bias, v_quantised);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(out.data() + t),
                         _mm256_castsi256_si128(_mm256_permutevar8x32_epi32(units, v_even)));
    }
    if (any(outside)) {
        return false;
    }
    for (; t < samples.size(); ++t) {
        std::int64_t sum = 0;
        for (std::size_t k = 0; k < taps; ++k) {
            sum += std::int64_t{samples[t - 1 - k]} * coeff[k];
        }
        const std::int64_t e = std::int64_t{samples[t]} - ((sum >> shift) & keep);
        if (e > (std::int64_t{1} << 30) || e < -(std::int64_t{1} << 30)) {
            return false;
        }
        out[t] = static_cast<std::int32_t>(e >> quant);
    }
    return true;
}

}  // namespace iclforge::truehd::internal::avx2
