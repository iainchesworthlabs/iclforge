#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "iclforge/ac3/oba/joc.hpp"
#include "iclforge/base/detail/simd.hpp"
#include "iclforge/dsp/qmf.hpp"

// reconstruct_qmf's mixing coefficients and their sum, in the seam's two-lane double vector.
// Kept in a header of its own so libs/ac3/tests can hold each loop to the per-element
// expression it stands for, bit for bit on the doubles, which the decoded float samples
// cannot do: a last-bit difference in a coefficient seldom survives the rounding to float.

namespace iclforge::inline v1::ac3::oba::joc::qmf_mix {

// §6.6.5's rule for ONE object at ONE timeslot of the ordinary six-block frame. Which formula
// applies depends only on the object's shape, on whether there is a previous frame to ramp
// from, and on the timeslot - never on the channel or the subband - so reconstruct_qmf picks it
// once per (object, timeslot) and the row loops below carry no branch on it.
enum class MixRule : std::uint8_t {
    kFlat,           // no history to ramp from: this frame outright
    kSmoothWhole,    // one data point: one ramp across the window
    kSmoothFirst,    // two data points, first half
    kSmoothSecond,   // two data points, second half
    kSteepPrevious,  // steep, before the step
    kSteepFirst,     // steep, at or after the first step
    kSteepSecond,    // steep, at or after the second
};

// The mixing coefficient rows of reconstruct_qmf, one channel's 64 subbands a call, in the
// seam's two-lane double vector (libs/base/variants: f64x2). Each loop body performs, in each
// lane, the IEEE operations the scalar expression it stands for performs, in the same order:
// no reciprocal in place of a division, no reassociation, no fused multiply-add (the tree
// builds with contraction off). The coefficients, and so every decoded sample, are therefore
// bit for bit what the loop with a switch inside it produced.
using Lane2 = iclforge::internal::arch::f64x2;
constexpr std::size_t kSubbands = static_cast<std::size_t>(dsp::kQmfSubbands);
// kNumBands' largest entry (Table 50) is 23.
constexpr std::size_t kMaxBands = 24;
// One row of subbands for each of the five bed channels.
using Rows = std::array<std::array<double, dsp::kQmfSubbands>, kNumChannels5X>;

// Two stored coefficients (float) as two doubles, exactly as static_cast<double> converts them.
[[nodiscard]] inline Lane2 widen(const recon_scalar_t* p) noexcept {
    return Lane2::set(static_cast<double>(p[0]), static_cast<double>(p[1]));
}

// The coefficients of the parameter bands two subbands belong to.
[[nodiscard]] inline Lane2 by_band(const double* band_row, const std::uint8_t* map) noexcept {
    return Lane2::set(band_row[map[0]], band_row[map[1]]);
}

// x / divisor in each lane: a division, not a multiplication by the reciprocal, which rounds
// differently.
[[nodiscard]] inline Lane2 divide(Lane2 x, double divisor) noexcept {
    return x / Lane2::broadcast(divisor);
}

// The delayed tail: the timeslots a six-block frame emits before its own, which are the
// previous frame's last kQmfDelaySlots. Which of that frame's coefficients one of them is mixed
// with, and how far it is from one to the next; `from` as it stands where they are the same.
enum class TailSource : std::uint8_t {
    kNothing,  // the object was absent from it
    kOlder,    // what the previous frame ramped from
    kFirst,    // its first data point
    kLast,     // its last one
};
struct TailRamp {
    TailSource from;
    TailSource to;
    double fraction;
};

// §6.6.5's rule for the previous frame's timeslot `ts`, from that frame's shape. `ramped` is
// whether that frame had one before it to ramp from.
[[nodiscard]] inline TailRamp tail_ramp(bool ramped, const ObjectShape& shape, int ts) noexcept {
    const auto hold = [](TailSource source) { return TailRamp{source, source, 0.0}; };
    if (!shape.present) {
        return hold(TailSource::kNothing);
    }
    if (!ramped) {
        return hold(TailSource::kLast);
    }
    if (!shape.steep) {
        if (shape.data_points == 1) {
            return {TailSource::kOlder, TailSource::kLast,
                    static_cast<double>(ts + 1) / static_cast<double>(kQmfTimeslots)};
        }
        constexpr int kHalf = kQmfTimeslots / 2;
        if (ts < kHalf) {
            return {TailSource::kOlder, TailSource::kFirst,
                    static_cast<double>(ts + 1) / static_cast<double>(kHalf)};
        }
        return {TailSource::kFirst, TailSource::kLast,
                static_cast<double>(ts - kHalf + 1) / static_cast<double>(kQmfTimeslots - kHalf)};
    }
    if (ts < shape.offset_ts[0]) {
        return hold(TailSource::kOlder);
    }
    const bool second_step = shape.data_points > 1 && ts >= shape.offset_ts[1];
    return hold(shape.data_points == 1 || second_step ? TailSource::kLast : TailSource::kFirst);
}

// from + fraction * (to - from), over two stored rows.
inline void tail_blend(double* m, const recon_scalar_t* from, const recon_scalar_t* to,
                       double fraction) noexcept {
    const Lane2 factor = Lane2::broadcast(fraction);
    for (std::size_t k = 0; k < kSubbands; k += 2) {
        const Lane2 start = widen(from + k);
        (start + factor * (widen(to + k) - start)).store(m + k);
    }
}

// previous + step * (dq0 - previous) / divisor, with step = ts + 1.
inline void smooth_from_previous(double* m, const double* dq0, const std::uint8_t* map,
                                 const recon_scalar_t* previous, double step,
                                 double divisor) noexcept {
    const Lane2 factor = Lane2::broadcast(step);
    for (std::size_t k = 0; k < kSubbands; k += 2) {
        const Lane2 previous_val = widen(previous + k);
        const Lane2 delta = factor * (by_band(dq0, map + k) - previous_val);
        (previous_val + divide(delta, divisor)).store(m + k);
    }
}

// previous itself, one value per subband.
inline void copy_previous(double* m, const recon_scalar_t* previous) noexcept {
    for (std::size_t k = 0; k < kSubbands; ++k) {
        m[k] = static_cast<double>(previous[k]);
    }
}

// A value per parameter band spread over its subbands.
inline void spread(double* m, const double* band_row, const std::uint8_t* map) noexcept {
    for (std::size_t k = 0; k < kSubbands; ++k) {
        m[k] = band_row[map[k]];
    }
}

// dq0 + step * (dq1 - dq0) / divisor, for the bands: it depends on the band and not on the
// subband, so it is worked out once for each band and spread, and every subband of a band
// gets the value the per-subband expression would have given it.
inline void smooth_between(double* m, const double* dq0, const double* dq1, int bands,
                           const std::uint8_t* map, double step, double divisor) noexcept {
    std::array<double, kMaxBands> per_band;
    for (std::size_t b = 0; b < static_cast<std::size_t>(bands); ++b) {
        per_band[b] = dq0[b] + step * (dq1[b] - dq0[b]) / divisor;
    }
    spread(m, per_band.data(), map);
}

// §6.6.6: for each subband, the sum over the five bed channels of the coefficient times the
// bed's real and imaginary parts, from zero and in channel order, as the loop it replaces.
inline void combine(const Rows& mix, const Rows& bed_real, const Rows& bed_imag,
                    double* object_real, double* object_imag) noexcept {
    for (std::size_t k = 0; k < kSubbands; k += 2) {
        Lane2 real = Lane2::broadcast(0.0);
        Lane2 imag = Lane2::broadcast(0.0);
        for (std::size_t c = 0; c < static_cast<std::size_t>(kNumChannels5X); ++c) {
            const Lane2 m = Lane2::load(mix[c].data() + k);
            real = real + m * Lane2::load(bed_real[c].data() + k);
            imag = imag + m * Lane2::load(bed_imag[c].data() + k);
        }
        real.store(object_real + k);
        imag.store(object_imag + k);
    }
}

// --- Short syncframes (reconstruct_qmf_short) -----------------------------------------------
//
// The same rows, the same arithmetic in double, over a frame of `slots` timeslots (4, 8 or 12)
// instead of the ordinary 24: the delayed tail does not exist there (the schedule is a FIFO of
// whole timeslots), and `step` and `divisor` are passed in
// because the ramp's window is the frame's own.

// The rule of one object at one timeslot of a short frame, with the numerator and denominator
// its ramp uses. §6.6.5 as `interpolate` (joc.cpp) states it: nothing depends on the channel or
// the subband.
struct ShortRamp {
    MixRule rule;
    double step;
    double divisor;
};

[[nodiscard]] inline ShortRamp short_ramp(bool has_ramp, const ObjectShape& shape, int ts,
                                          int slots) noexcept {
    if (!has_ramp) {
        return {MixRule::kFlat, 0.0, 1.0};
    }
    if (!shape.steep) {
        if (shape.data_points == 1) {
            return {MixRule::kSmoothWhole, static_cast<double>(ts + 1),
                    static_cast<double>(slots)};
        }
        const int half = slots / 2;
        if (ts < half) {
            return {MixRule::kSmoothFirst, static_cast<double>(ts + 1),
                    static_cast<double>(half)};
        }
        return {MixRule::kSmoothSecond, static_cast<double>(ts - half + 1),
                static_cast<double>(slots - half)};
    }
    if (ts < shape.offset_ts[0]) {
        return {MixRule::kSteepPrevious, 0.0, 1.0};
    }
    if (shape.data_points == 1 || ts < shape.offset_ts[1]) {
        return {MixRule::kSteepFirst, 0.0, 1.0};
    }
    return {MixRule::kSteepSecond, 0.0, 1.0};
}

// One channel's 64 coefficients for `ramp`. `dq1` is the second data point's row for this
// channel, null where the object has only one; the rules that read it (kSmoothSecond and
// kSteepSecond) are only chosen for an object that has it. `previous` is read only by the
// rules that ramp from, or hold, the previous frame's coefficients.
inline void short_row(const ShortRamp& ramp, double* m, const double* dq0, const double* dq1,
                      int bands, const std::uint8_t* map, const recon_scalar_t* previous) noexcept {
    switch (ramp.rule) {
        case MixRule::kFlat:
            spread(m, dq1 != nullptr ? dq1 : dq0, map);
            break;
        case MixRule::kSmoothWhole:
        case MixRule::kSmoothFirst:
            smooth_from_previous(m, dq0, map, previous, ramp.step, ramp.divisor);
            break;
        case MixRule::kSmoothSecond:
            smooth_between(m, dq0, dq1, bands, map, ramp.step, ramp.divisor);
            break;
        case MixRule::kSteepPrevious:
            copy_previous(m, previous);
            break;
        case MixRule::kSteepFirst:
            spread(m, dq0, map);
            break;
        case MixRule::kSteepSecond:
            spread(m, dq1, map);
            break;
    }
}

// combine() over coefficient rows that are not a Rows: the five channels' 64 coefficients,
// one pointer a channel.
inline void combine_rows(const std::array<const double*, kNumChannels5X>& mix,
                         const Rows& bed_real, const Rows& bed_imag, double* object_real,
                         double* object_imag) noexcept {
    for (std::size_t k = 0; k < kSubbands; k += 2) {
        Lane2 real = Lane2::broadcast(0.0);
        Lane2 imag = Lane2::broadcast(0.0);
        for (std::size_t c = 0; c < static_cast<std::size_t>(kNumChannels5X); ++c) {
            const Lane2 m = Lane2::load(mix[c] + k);
            real = real + m * Lane2::load(bed_real[c].data() + k);
            imag = imag + m * Lane2::load(bed_imag[c].data() + k);
        }
        real.store(object_real + k);
        imag.store(object_imag + k);
    }
}

// --- The single-precision path (reconstruct_qmf_single) -------------------------------------
//
// The mixing coefficients of the decoder built with a float decode scalar, in the seam's
// four-lane float vector: every operand and every operation is a float, as the loops these
// replace had them (the coefficient of a parameter band is worked out once for the band and
// then spread over its subbands). The ramp's fractions are formed once for a timeslot by the
// caller - a division apiece, in float - so no loop here divides.
namespace single {

using Lane = iclforge::internal::arch::f32x4;
constexpr std::size_t kLaneWidth = 4;
// The coefficient of each parameter band, for each of the five bed channels.
using BandRows = std::array<std::array<float, kMaxBands>, kNumChannels5X>;

// out[b] for b below `bands`: four bands a step through `vec` (the lanes' expression), and the
// remainder one at a time through `scalar` (the same expression on floats).
template <typename Vec, typename Scalar>
inline void per_band(float* out, std::size_t bands, Vec&& vec, Scalar&& scalar) noexcept {
    std::size_t b = 0;
    for (; b + kLaneWidth <= bands; b += kLaneWidth) {
        vec(b).store(out + b);
    }
    for (; b < bands; ++b) {
        out[b] = scalar(b);
    }
}

// Coefficients by parameter band, and the mapping that says which band a subband is in: one row
// of `stride` a channel. A matrix keeps the mapping it was sent with, so one stored from an
// earlier frame may not have the bands of the frame being decoded.
struct Coefficients {
    const float* rows = nullptr;
    std::size_t stride = 0;
    std::size_t bands = 0;
    const std::uint8_t* map = nullptr;

    [[nodiscard]] const float* row(std::size_t channel) const noexcept {
        return rows + channel * stride;
    }
};

// Every rule of §6.6.5 at one timeslot is one of these: from + fraction * (to - from), or
// `from` as it stands where `to` is the same coefficients.
struct Ramp {
    const Coefficients* from = nullptr;
    const Coefficients* to = nullptr;
    float fraction = 0.0F;
};

// from + fraction * (to - from), by band.
inline void blend(float* out, const float* from, const float* to, float fraction,
                  std::size_t bands) noexcept {
    const Lane factor = Lane::broadcast(fraction);
    per_band(
        out, bands,
        [&](std::size_t b) {
            const Lane start = Lane::load(from + b);
            return start + factor * (Lane::load(to + b) - start);
        },
        [&](std::size_t b) { return from[b] + fraction * (to[b] - from[b]); });
}

// The same between two rows that do not share their bands, by subband.
inline void blend_subbands(float* out, const float* from, const std::uint8_t* from_map,
                           const float* to, const std::uint8_t* to_map, float fraction) noexcept {
    for (std::size_t k = 0; k < kSubbands; ++k) {
        const float start = from[from_map[k]];
        out[k] = start + fraction * (to[to_map[k]] - start);
    }
}

// A subband is its own band.
inline constexpr std::array<std::uint8_t, kSubbands> kEverySubband = [] {
    std::array<std::uint8_t, kSubbands> map{};
    for (std::size_t k = 0; k < kSubbands; ++k) {
        map[k] = static_cast<std::uint8_t>(k);
    }
    return map;
}();

// §6.6.6 in float: for each subband, the sum over the five bed channels of the coefficient times
// the bed's real and imaginary parts, from zero and in channel order. A channel's coefficient for
// subband k is the value of its parameter band, band_rows[c][map[k]] (the value a copy of the band
// over its subbands would hold). slot_spectra is one timeslot of the bed's subband values,
// [channel][real, imag][subband].
inline void combine_banded(const std::array<const float*, kNumChannels5X>& band_rows,
                           const std::uint8_t* map, const float* slot_spectra,
                           float* object_real, float* object_imag) noexcept {
    for (std::size_t k = 0; k < kSubbands; k += kLaneWidth) {
        Lane real = Lane::broadcast(0.0F);
        Lane imag = Lane::broadcast(0.0F);
        for (std::size_t c = 0; c < static_cast<std::size_t>(kNumChannels5X); ++c) {
            const float* const row = band_rows[c];
            const Lane m = Lane::set(row[map[k]], row[map[k + 1]], row[map[k + 2]],
                                     row[map[k + 3]]);
            const float* const channel = slot_spectra + (c * 2U * kSubbands);
            real = real + m * Lane::load(channel + k);
            imag = imag + m * Lane::load(channel + kSubbands + k);
        }
        real.store(object_real + k);
        imag.store(object_imag + k);
    }
}

}  // namespace single

}  // namespace iclforge::ac3::oba::joc::qmf_mix
