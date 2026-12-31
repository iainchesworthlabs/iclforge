#include "core/aspx/hf_generator.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

#include "iclforge/base/arithmetic/scalar_math.hpp"
#include "tiered/scalar_traits.hpp"

namespace iclforge::inline v1::ac4::detail::aspx {
namespace {

// Pseudocode 85's two dB conversions, power-referenced (10, not 20): a power
// ratio's decibels are 10 log10(x), and its inverse is 10^(y / 20). At
// Real = double this calls std::log10/std::pow exactly as the code always
// did (bit-identical: the default build's tests and hashes hold unchanged).
// At Real = float it instead takes the equal forms
// (10 / log2 10) log2(x) and 2^(y log2(10) / 20) through iclforge::internal's
// scalar_log2/scalar_exp2, never std::log10f/std::powf directly: two
// platforms' libm can disagree in the last bit on the same float input,
// which would break decision 26's promise of identical output on the host,
// the Cortex-M3 leg, the S3 and the P4 (this PR's report, "hf_generator.cpp's
// dB gains are not yet cross-platform-safe at float" - #1096 flagged this as
// a known gap, closed here before pcm/ retemplating gives it a float caller).
// The two forms are mathematically equal but not bit-identical to each
// other, so the branch is on Real, not just a shared formula.
constexpr double kTenOverLog2Of10 = 3.010299956639812;   // 10 / log2(10), for 10*log10(x)
constexpr double kLog2Of10Over20 = 0.16609640474436812;  // log2(10) / 20, for 10^(y/20)

//
// At Real = Fixed32 the values are energies and gains (dsp::tiered::Energy, a mantissa and a power
// of two) and the two forms are the float ones on that type's own integer log2 and exp2.
template <typename Value>
[[nodiscard]] Value power_db(Value x) noexcept {
    if constexpr (std::is_same_v<Value, double>) {
        return Value{10} * std::log10(x);
    } else {
        return static_cast<Value>(kTenOverLog2Of10) * iclforge::internal::scalar_log2(x);
    }
}

template <typename Value>
[[nodiscard]] Value from_power_db(Value db) noexcept {
    if constexpr (std::is_same_v<Value, double>) {
        return std::pow(Value{10}, db / Value{20});
    } else {
        return iclforge::internal::scalar_exp2(static_cast<Value>(kLog2Of10Over20) * db);
    }
}

// Pseudocode 87's limit on a prediction coefficient, |alpha| >= 4. At Real =
// double it takes the complex magnitude, std::hypot, as it always did. At
// Real = float it compares the squared magnitude with 16, which is float
// multiplies and an add: hypotf differs in the last bit between C libraries, and
// a coefficient that one platform finds just under the limit and another at it
// zeroes a subband's prediction on the second only.
//
// At Real = Fixed32 the coefficient is solved as a dsp::tiered::Energy (MantExp) and compared as at
// float.
template <typename Value>
[[nodiscard]] bool reaches_limit(dsp::tiered::Complex<Value> alpha) noexcept {
    if constexpr (std::is_same_v<Value, double>) {
        return abs(alpha) >= Value{4};
    } else {
        return norm(alpha) >= Value{16};
    }
}

constexpr std::size_t kSubbands = 64;

[[nodiscard]] std::size_t at(int index) noexcept {
    return static_cast<std::size_t>(index);
}

// Table 195, new_chirp by [aspx_tna_mode_prev][aspx_tna_mode]: None, Light,
// Moderate, Heavy.
constexpr std::array<std::array<double, 4>, 4> kNewChirp = {{
    {0.0, 0.6, 0.9, 0.98},
    {0.6, 0.75, 0.9, 0.98},
    {0.0, 0.75, 0.9, 0.98},
    {0.0, 0.75, 0.9, 0.98},
}};

// The least squares cubic through (i, y[i]) for i < y.size(), evaluated at
// every i. The fit is made against 1, t, t^2 and t^3 with t = i scaled to
// [-1, 1], orthonormalised by modified Gram-Schmidt: the same cubics as
// powers of i, without their conditioning. The values are what
// polynomial_fit()'s coefficients give back (Pseudocode 85).
//
// The orthonormal vectors depend on the number of points alone, so they are made once
// for a count (build_cubic_basis: the front half of what this function was, step for
// step, so the doubles are the same) and each frame projects on them (fit_cubic).
//
// With `by_products`, the fixed-point tier's, t^k is t times itself and not std::pow: that
// tier's output is the same on every machine, and a C library's pow need not be.
void build_cubic_basis(std::size_t n, CubicBasis& cubic, bool by_products) {
    cubic.n = n;
    cubic.empty = {};
    cubic.basis.assign(CubicBasis::kVectors * n, 0.0);
    for (std::size_t k = 0; k < CubicBasis::kVectors; ++k) {
        const std::span<double> basis_k = cubic.basis_of(k);
        for (std::size_t i = 0; i < n; ++i) {
            const double t = n > 1 ? (2.0 * static_cast<double>(i) - static_cast<double>(n - 1)) /
                                         static_cast<double>(n - 1)
                                   : 0.0;
            if (by_products) {
                double power = 1.0;
                for (std::size_t j = 0; j < k; ++j) {
                    power *= t;
                }
                basis_k[i] = power;
            } else {
                basis_k[i] = std::pow(t, static_cast<double>(k));
            }
        }
    }
    for (std::size_t k = 0; k < CubicBasis::kVectors; ++k) {
        const std::span<double> basis_k = cubic.basis_of(k);
        for (std::size_t m = 0; m < k; ++m) {
            const std::span<const double> basis_m = cubic.basis_of(m);
            double dot = 0.0;
            for (std::size_t i = 0; i < n; ++i) {
                dot += basis_k[i] * basis_m[i];
            }
            for (std::size_t i = 0; i < n; ++i) {
                basis_k[i] -= dot * basis_m[i];
            }
        }
        double norm = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            norm += basis_k[i] * basis_k[i];
        }
        // Fewer points than coefficients: this power adds nothing new.
        if (norm < 1e-18) {
            std::fill_n(basis_k.begin(), n, 0.0);
            cubic.empty[k] = true;
            continue;
        }
        norm = std::sqrt(norm);
        for (std::size_t i = 0; i < n; ++i) {
            basis_k[i] /= norm;
        }
    }
}

// fit_cubic() at float. Its sums are doubles, which a part with a single-precision FPU takes from
// the compiler's library, one call for each multiply, add and conversion: 4 % to 6 % of an A-SPX
// frame on the P4. Those of unpacked_double.hpp give the same values. Only a build whose energies
// are floats uses these two.

[[maybe_unused]] void unpack_cubic_basis(CubicBasis& cubic) {
    cubic.parts.resize(cubic.basis.size());
    std::ranges::transform(cubic.basis, cubic.parts.begin(), unpack);
}

[[maybe_unused]] void fit_cubic_unpacked(std::span<const float> y, std::span<float> fitted,
                                         const CubicBasis& cubic) {
    std::ranges::fill(fitted, 0.0F);
    for (std::size_t k = 0; k < CubicBasis::kVectors; ++k) {
        if (cubic.empty[k]) {
            continue;
        }
        const std::span<const UnpackedDouble> parts = cubic.parts_of(k);
        UnpackedDouble projection;
        for (std::size_t i = 0; i < y.size(); ++i) {
            if (y[i] != 0.0F) {
                projection = plus(projection, times(parts[i], std::bit_cast<std::uint32_t>(y[i])));
            }
        }
        for (std::size_t i = 0; i < y.size(); ++i) {
            fitted[i] += float_product(projection, parts[i]);
        }
    }
}

// Value is Real at double and float and dsp::tiered::Energy (MantExp) at Fixed32.
template <typename Value>
void fit_cubic(std::span<const Value> y, std::span<Value> fitted, const CubicBasis& cubic) {
    const std::size_t n = y.size();
    std::ranges::fill(fitted, Value{});
    for (std::size_t k = 0; k < CubicBasis::kVectors; ++k) {
        if (cubic.empty[k]) {
            continue;
        }
        const std::span<const double> basis_k = cubic.basis_of(k);
        double projection = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            projection += basis_k[i] * static_cast<double>(y[i]);
        }
        for (std::size_t i = 0; i < n; ++i) {
            fitted[i] += static_cast<Value>(projection * basis_k[i]);
        }
    }
}

// At Fixed32 the energies are the fixed tier's QMF domain's (dsp/scalar_traits.hpp), whose
// decibels are the double decoder's less a constant; the mean and the cubic, which has a
// constant term, move by it alike, and the gains do not.
template <typename Real>
void flattening_gains(std::span<const dsp::tiered::Complex<Real>> q_low, int sbx, int ts_begin,
                      int ts_end, std::span<dsp::tiered::Energy<Real>> gain_vec,
                      const CubicBasis& cubic) {
    using Energy = dsp::tiered::Energy<Real>;
    const auto n = at(sbx);
    if (ts_end <= ts_begin || n == 0) {
        std::ranges::fill(gain_vec.first(n), Energy{1});
        return;
    }
    // Pseudocode 85: each subband's mean energy over the interval in dB, and
    // their mean.
    std::vector<Energy> pow_env(n);
    Energy mean_energy{};
    for (std::size_t sb = 0; sb < n; ++sb) {
        Energy energy{};
        for (int ts = ts_begin; ts < ts_end; ++ts) {
            energy += dsp::tiered::energy_of(q_low[at(ts) * kSubbands + sb]);
        }
        energy /= static_cast<Energy>(ts_end - ts_begin);
        pow_env[sb] = power_db(energy + dsp::tiered::qmf_energy<Real>(Energy{1}));
        mean_energy += pow_env[sb];
    }
    mean_energy /= static_cast<Energy>(n);
    std::vector<Energy> slope(n);
    bool fitted = false;
    if constexpr (std::is_same_v<Energy, float>) {
        const auto plain = [](float x) { return x == 0.0F || std::isnormal(x); };
        if (std::ranges::all_of(pow_env, plain)) {
            fit_cubic_unpacked(pow_env, slope, cubic);
            fitted = true;
        }
    }
    if (!fitted) {
        fit_cubic<Energy>(pow_env, slope, cubic);
    }
    for (std::size_t sb = 0; sb < n; ++sb) {
        gain_vec[sb] = from_power_db(mean_energy - slope[sb]);
    }
}

}  // namespace

template <typename Real>
void prepare_cubic_basis(int sbx, CubicBasis& cubic) {
    const std::size_t n = at(sbx);
    if (cubic.n == n) {
        return;
    }
    build_cubic_basis(n, cubic, dsp::tiered::kFixed<Real>);
    if constexpr (std::is_same_v<dsp::tiered::Energy<Real>, float>) {
        unpack_cubic_basis(cubic);
    }
}

template <typename Real>
void preflattening_gains(std::span<const dsp::tiered::Complex<Real>> q_low, int sbx, int ts_begin,
                         int ts_end, std::span<dsp::tiered::Energy<Real>> gain_vec) {
    CubicBasis cubic;
    preflattening_gains<Real>(q_low, sbx, ts_begin, ts_end, gain_vec, cubic);
}

template <typename Real>
void preflattening_gains(std::span<const dsp::tiered::Complex<Real>> q_low, int sbx, int ts_begin,
                         int ts_end, std::span<dsp::tiered::Energy<Real>> gain_vec,
                         CubicBasis& cubic) {
    prepare_cubic_basis<Real>(sbx, cubic);
    flattening_gains<Real>(q_low, sbx, ts_begin, ts_end, gain_vec, cubic);
}

// Pseudocode 86's sum at Fixed32: the products of the values' raw parts, each below 2^62,
// summed exactly in 64 bits (unsigned, so that a stream that is not audio wraps rather than
// overflowing), then as a dsp::tiered::Energy. Audio's values are below 2^27, and forty of their
// products below 2^60.
[[nodiscard]] dsp::tiered::Complex<dsp::tiered::MantExp> covariance(std::span<const dsp::tiered::Complex<dsp::tiered::Fixed32>> q, int sb,
                                                    int i, int j, int num_ts_ext) noexcept {
    std::uint64_t re = 0;
    std::uint64_t im = 0;
    for (int ts = kTsOffsetHfadj; ts < num_ts_ext; ts += 2) {
        const dsp::tiered::Complex<dsp::tiered::Fixed32> a = q[at(ts - 2 * i) * kSubbands + at(sb)];
        const dsp::tiered::Complex<dsp::tiered::Fixed32> b = q[at(ts - 2 * j) * kSubbands + at(sb)];
        // a conj(b)
        re += static_cast<std::uint64_t>(static_cast<std::int64_t>(a.re.raw) * b.re.raw) +
              static_cast<std::uint64_t>(static_cast<std::int64_t>(a.im.raw) * b.im.raw);
        im += static_cast<std::uint64_t>(static_cast<std::int64_t>(a.im.raw) * b.re.raw) -
              static_cast<std::uint64_t>(static_cast<std::int64_t>(a.re.raw) * b.im.raw);
    }
    constexpr int kProductPower = -2 * dsp::tiered::Fixed32::kFractionBits;
    return {dsp::tiered::MantExp::make(static_cast<std::int64_t>(re), kProductPower),
            dsp::tiered::MantExp::make(static_cast<std::int64_t>(im), kProductPower)};
}

// At Fixed32 the covariances and the coefficients are solved as dsp::tiered::Energy, a mantissa and
// a power of two, and a coefficient that passes the limit is brought to Fixed32 for the generator,
// where |alpha| < 4.
template <typename Real>
void prediction_coefficients(std::span<const dsp::tiered::Complex<Real>> q_low_ext, int num_ts_ext,
                             int sba, std::span<dsp::tiered::Complex<Real>> alpha0,
                             std::span<dsp::tiered::Complex<Real>> alpha1) {
    using Value = dsp::tiered::Energy<Real>;
    using Complex = dsp::tiered::Complex<Value>;
    // EPSILON_INV of Pseudocode 87.
    const Value regularise = [] {
        if constexpr (std::is_floating_point_v<Value>) {
            return Value{1} / (Value{1} + std::ldexp(Value{1}, -20));
        } else {
            return Value{1} / (Value{1} + Value{1}.scaled_by_pow2(-20));
        }
    }();
    for (int sb = 0; sb < sba; ++sb) {
        // Pseudocode 86: cov[i][j] for i < 3 and 0 < j < 3, over every second
        // slot, at lags of two slots.
        std::array<std::array<Complex, 3>, 3> cov{};
        if constexpr (dsp::tiered::kFixed<Real>) {
            for (int i = 0; i < 3; ++i) {
                for (int j = 1; j < 3; ++j) {
                    cov[at(i)][at(j)] = covariance(q_low_ext, sb, i, j, num_ts_ext);
                }
            }
        } else {
            // The five that Pseudocode 87 takes, in one pass; the two at i = j are real.
            const Complex* q = q_low_ext.data() + at(sb);
            constexpr std::size_t kLag = 2 * kSubbands;
            Complex two_back = q[0];
            Complex one_back = q[kLag];
            q += 2 * kLag;
            static_assert(kTsOffsetHfadj == 4);
            Complex c01{};
            Complex c02{};
            Complex c12{};
            Value c11{};
            Value c22{};
            for (int ts = kTsOffsetHfadj; ts < num_ts_ext; ts += 2, q += kLag) {
                const Complex now = *q;
                c01 += now * conj(one_back);
                c02 += now * conj(two_back);
                c12 += one_back * conj(two_back);
                c11 += norm(one_back);
                c22 += norm(two_back);
                two_back = one_back;
                one_back = now;
            }
            cov[0][1] = c01;
            cov[0][2] = c02;
            cov[1][1] = Complex{c11, Value{}};
            cov[1][2] = c12;
            cov[2][2] = Complex{c22, Value{}};
        }
        // Pseudocode 87. alpha0 is -(cov01 + alpha1 conj(cov12)) / cov11, the
        // solution of the normal equations that give alpha1 as printed
        // (libs/ac4/ERRATA.md, "alpha0's parentheses").
        // Both divisors are real. In floating point they are taken as such: a division by a complex
        // number whose imaginary part is the constant 0 has a branch, never run, that divides by
        // it.
        const auto real_valued = [](const Complex& value) {
            if constexpr (std::is_floating_point_v<Value>) {
                return value.re;
            } else {
                return value;
            }
        };
        const auto cov11 = real_valued(cov[1][1]);
        const auto denom = real_valued(cov[2][2]) * cov11 - norm(cov[1][2]) * regularise;
        Complex a1{};
        if (denom != decltype(denom){}) {
            a1 = (cov[0][1] * cov[1][2] - cov[0][2] * cov11) / denom;
        }
        Complex a0{};
        if (cov11 != decltype(cov11){}) {
            a0 = -(cov[0][1] + a1 * conj(cov[1][2])) / cov11;
        }
        if (reaches_limit(a0) || reaches_limit(a1)) {
            a0 = Complex{};
            a1 = Complex{};
        }
        if constexpr (dsp::tiered::kFixed<Real>) {
            alpha0[at(sb)] = {a0.re.to_fixed(), a0.im.to_fixed()};
            alpha1[at(sb)] = {a1.re.to_fixed(), a1.im.to_fixed()};
        } else {
            alpha0[at(sb)] = a0;
            alpha1[at(sb)] = a1;
        }
    }
}

template <typename Real>
void generate_high_band(const SubbandGroups& groups, const PatchTables& patches,
                        const HfGeneratorInput<Real>& in, HfGeneratorState<Real>& state,
                        std::span<dsp::tiered::Complex<Real>> q_high, int stride, int first) {
    using Complex = dsp::tiered::Complex<Real>;
    const int sbx = groups.sbx;
    const int sbz = groups.sbx + groups.num_sb_aspx;
    const int num_ts_ext = in.num_qmf_timeslots + in.ts_offset_hfgen + kTsOffsetHfadj;
    const std::span<const Complex> q_low = in.q_low_ext.subspan(at(kTsOffsetHfadj) * kSubbands);

    std::array<dsp::tiered::Energy<Real>, kSubbands> gain_vec{};
    if (in.preflat) {
        CubicBasis own;
        if (in.cubic == nullptr) {
            prepare_cubic_basis<Real>(sbx, own);
        }
        flattening_gains<Real>(q_low, sbx, in.ts_begin, in.ts_end, gain_vec,
                               in.cubic != nullptr ? *in.cubic : own);
    }
    std::array<Complex, kSubbands> alpha0{};
    std::array<Complex, kSubbands> alpha1{};
    prediction_coefficients<Real>(in.q_low_ext, num_ts_ext, groups.sba, alpha0, alpha1);

    // Pseudocode 88.
    std::array<Real, kMaxSbgNoise> chirp{};
    for (int sbg = 0; sbg < groups.num_sbg_noise; ++sbg) {
        const auto mode = static_cast<std::size_t>(in.tna_mode[at(sbg)] & 3U);
        const auto prev = static_cast<std::size_t>(state.tna_mode_prev[at(sbg)] & 3U);
        auto new_chirp = static_cast<Real>(kNewChirp[prev][mode]);
        const Real prev_chirp = state.chirp_prev[at(sbg)];
        if (new_chirp < prev_chirp) {
            new_chirp = Real(0.75) * new_chirp + Real(0.25) * prev_chirp;
        } else {
            new_chirp = Real(0.90625) * new_chirp + Real(0.09375) * prev_chirp;
        }
        chirp[at(sbg)] = new_chirp < Real(0.015625) ? Real{} : new_chirp;
    }
    for (int sbg = 0; sbg < kMaxSbgNoise; ++sbg) {
        const bool used = sbg < groups.num_sbg_noise;
        state.chirp_prev[at(sbg)] = used ? chirp[at(sbg)] : Real{};
        state.tna_mode_prev[at(sbg)] = used ? in.tna_mode[at(sbg)] : std::uint8_t{0};
    }

    // Pseudocode 89, whose coefficients a slot does not change. A subband no patch reaches (the
    // last patch dropped for being under three subbands wide) stays at zero.
    struct Source {
        std::size_t subband = 0;
        Complex one_back{};  // chirp alpha0
        Complex two_back{};  // chirp^2 alpha1
    };
    std::array<Source, kSubbands> sources{};
    std::size_t reached = 0;
    int g = 0;
    for (int i = 0; i < patches.num_sbg_patches; ++i) {
        for (int sb = 0; sb < patches.sbg_patch_num_sb[at(i)]; ++sb) {
            // The noise group the subband is in; with borders that strictly
            // increase, the pseudocode's "if (sbg_noise[g+1] == sb_high)".
            const int sb_high = sbx + static_cast<int>(reached);
            while (g + 1 < groups.num_sbg_noise && groups.sbg_noise[at(g + 1)] <= sb_high) {
                ++g;
            }
            const std::size_t p = at(patches.sbg_patch_start_sb[at(i)] + sb);
            const Real c = chirp[at(g)];
            sources[reached++] = {
                .subband = p, .one_back = c * alpha0[p], .two_back = c * c * alpha1[p]};
        }
    }
    for (int ts = in.ts_begin; ts < in.ts_end; ++ts) {
        const std::span<Complex> slot =
            q_high.subspan(at(ts * stride + sbx - first), at(sbz - sbx));
        const Complex* const now = in.q_low_ext.data() + at(ts + kTsOffsetHfadj) * kSubbands;
        const Complex* const one_back = now - 2 * kSubbands;
        const Complex* const two_back = now - 4 * kSubbands;
        for (std::size_t k = 0; k < reached; ++k) {
            const Source& from = sources[k];
            const std::size_t p = from.subband;
            Complex value = now[p] + from.one_back * one_back[p] + from.two_back * two_back[p];
            // Pre-flattening: the gain that flattens the low band's
            // fitted slope, where the text prints its inverse
            // (libs/ac4/ERRATA.md, "Pre-flattening's direction").
            if (in.preflat) {
                value = dsp::tiered::apply_gain<Real>(gain_vec[p], value);
            }
            slot[k] = value;
        }
        std::fill(slot.begin() + static_cast<std::ptrdiff_t>(reached), slot.end(), Complex{});
    }
}

template void prepare_cubic_basis<Real>(int, CubicBasis&);
template void generate_high_band<Real>(const SubbandGroups&, const PatchTables&,
                                       const HfGeneratorInput<Real>&, HfGeneratorState<Real>&,
                                       std::span<dsp::tiered::Complex<Real>>, int, int);
template void preflattening_gains<Real>(std::span<const dsp::tiered::Complex<Real>>, int, int, int,
                                        std::span<dsp::tiered::Energy<Real>>);
template void preflattening_gains<Real>(std::span<const dsp::tiered::Complex<Real>>, int, int, int,
                                        std::span<dsp::tiered::Energy<Real>>, CubicBasis&);
template void prediction_coefficients<Real>(std::span<const dsp::tiered::Complex<Real>>, int, int,
                                            std::span<dsp::tiered::Complex<Real>>,
                                            std::span<dsp::tiered::Complex<Real>>);
// The A-SPX encoder (libs/ac4/src/encoder/aspx/aspx_encoder.cpp) calls
// generate_high_band at double regardless of the decoder's scalar, to choose
// its interleaving as a decoder will reconstruct it (see this target's
// CMakeLists.txt, ICLFORGE_AC4_ALSO_AT_DOUBLE), with the cubic fit's vectors made
// once by prepare_cubic_basis at double, and libs/ac4/tests/core/test_aspx.cpp
// calls the other two at double: a call inlined into generate_high_band<double>
// leaves no symbol for GCC to link a test against, where MSVC emits one anyway.
ICLFORGE_AC4_ALSO_AT_DOUBLE(
    template void prepare_cubic_basis<double>(int, CubicBasis&);
    template void generate_high_band<double>(const SubbandGroups&, const PatchTables&,
                                             const HfGeneratorInput<double>&,
                                             HfGeneratorState<double>&,
                                             std::span<dsp::tiered::Complex<double>>, int, int);
    template void preflattening_gains<double>(std::span<const dsp::tiered::Complex<double>>, int,
                                              int, int, std::span<double>);
    template void preflattening_gains<double>(std::span<const dsp::tiered::Complex<double>>, int,
                                              int, int, std::span<double>, CubicBasis&);
    template void prediction_coefficients<double>(std::span<const dsp::tiered::Complex<double>>,
                                                  int, int, std::span<dsp::tiered::Complex<double>>,
                                                  std::span<dsp::tiered::Complex<double>>);)

}  // namespace iclforge::ac4::detail::aspx
