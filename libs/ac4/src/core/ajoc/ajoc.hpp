#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "iclforge/ac4/decoder/executor.hpp"
#include "iclforge/ac4/detail/real.hpp"
#include "core/acpl/acpl.hpp"
#include "iclforge/dsp/detail/complex.hpp"

// Advanced joint object coding's signal processing, ETSI TS 103 190-2 V1.3.1
// clause 5.7: the parameter band mapping (5.7.3.1, Table 28), differential
// decoding (Pseudocode 16), dequantisation (Tables 29 to 32), the
// interpolation (Pseudocode 17), the decorrelators and transient duckers
// (5.7.3.5, A-CPL's of Part 1 clause 5.7.7.4), the reconstruction with its
// decorrelation input matrix (Pseudocode 18 and 5.7.3.6.2), and dialogue
// enhancement in full and core decoding (clauses 5.8.2.3 and 5.8.2.4,
// Pseudocodes 22 to 24).
//
// The decoder runs these on the QMF matrices of the downmix after A-SPX; a
// matrix of slots is laid out as the QMF banks' (dsp/qmf.hpp): value
// [ts * 64 + sb]. libs/ac4/ERRATA.md, "A-JOC", records the readings: the
// ramp's counter, its comparison, the decorrelation input matrix of objects of
// different band counts, and the rest.

namespace iclforge::inline v1::ac4::detail::ajoc {

inline constexpr int kSubbands = acpl::kSubbands;
inline constexpr int kMaxSlots = acpl::kMaxSlots;
inline constexpr int kMaxBands = 23;
inline constexpr int kMaxDataPoints = 2;
inline constexpr int kMaxDecorrelators = 7;
// Table 28's rows: the runs of subbands that share a parameter band at every band count.
inline constexpr int kRows = 23;

// Table 78: the parameter bands ajoc_num_bands_code gives, 23 down to 1.
[[nodiscard]] int num_bands(int num_bands_code) noexcept;

// Table 28: the parameter band of QMF subband `sb` (0 to 63) for
// `num_bands` bands (one of Table 78's); 0 for another count.
[[nodiscard]] int sb_to_pb(int num_bands, int sb) noexcept;

// Pseudocode 16's nquant: dry 51 coarse (ajoc_quant_select 1) or 101 fine,
// wet 21 or 41.
[[nodiscard]] int nquant(bool wet, int quant_select) noexcept;

// Tables 29 to 32: a quantised value's coefficient, uniform about the range's
// centre in steps of 0.2001953125 (coarse) or 0.10009765625 (fine).
[[nodiscard]] double dequantise(bool wet, int quant_select, int q) noexcept;

// Pseudocode 16 for one coefficient at one data point: `values` are what
// ajoc_huff_data() returned for bands 0 to num_bands - 1. DIFF_FREQ takes the
// first as it is and adds each next one to the band below, modulo nquant;
// DIFF_TIME adds each to `previous`, the same band's value at the data point
// before. False, with `out` undefined, where a DIFF_TIME value leaves 0 to
// nquant - 1.
[[nodiscard]] bool differential_decode(bool diff_time, int nquant, int num_bands,
                                       std::span<const int> values,
                                       std::span<const int, kMaxBands> previous,
                                       std::span<int, kMaxBands> out) noexcept;

// 5.7.3.5: decorrelator de (0 to 6) is A-CPL's D0, D2, D1, D0, D2, D1, D0.
[[nodiscard]] int decorrelator_of(int de) noexcept;

// One frame's parameters, dequantised (clause 5.7.3.3), at the scalar Value: double for the encoder
// and the core's tests, which give any value, and float for the decoder. Tables 29 to 32's values
// are whole multiples of 2^-11 and at most 10.01 in size, which float holds exactly.
template <typename Value>
struct ParameterSet {
    int num_dmx = 0;
    int num_umx = 0;
    int num_decorr = 0;
    std::array<bool, kMaxDecorrelators> decorr_enable{};
    int num_dpoints = 0;
    std::array<int, kMaxDataPoints> start_pos{};
    std::array<int, kMaxDataPoints> ramp_len{};
    // Per object, its parameter bands; an object not present has 1 and every
    // coefficient 0 (5.7.3.3).
    std::vector<int> num_bands;
    // dry[((o * kMaxDataPoints + dp) * num_dmx + ch) * kMaxBands + pb] and
    // wet[((o * kMaxDataPoints + dp) * kMaxDecorrelators + de) * kMaxBands + pb].
    std::vector<Value> dry;
    std::vector<Value> wet;

    void resize(int dmx, int umx);
    [[nodiscard]] Value& dry_at(int o, int dp, int ch, int pb) {
        return dry[dry_index(o, dp, ch) + static_cast<std::size_t>(pb)];
    }
    [[nodiscard]] Value& wet_at(int o, int dp, int de, int pb) {
        return wet[wet_index(o, dp, de) + static_cast<std::size_t>(pb)];
    }
    [[nodiscard]] Value dry_at(int o, int dp, int ch, int pb) const {
        return dry[dry_index(o, dp, ch) + static_cast<std::size_t>(pb)];
    }
    [[nodiscard]] Value wet_at(int o, int dp, int de, int pb) const {
        return wet[wet_index(o, dp, de) + static_cast<std::size_t>(pb)];
    }

   private:
    [[nodiscard]] std::size_t dry_index(int o, int dp, int ch) const noexcept {
        return static_cast<std::size_t>(((o * kMaxDataPoints + dp) * num_dmx + ch) * kMaxBands);
    }
    [[nodiscard]] static std::size_t wet_index(int o, int dp, int de) noexcept {
        return static_cast<std::size_t>(((o * kMaxDataPoints + dp) * kMaxDecorrelators + de) *
                                        kMaxBands);
    }
};
using FrameParameters = ParameterSet<double>;
using DecodedParameters = ParameterSet<float>;

// Takes the objects as they are made, in any order and several at once: one to a lane at a time.
template <typename Real>
class ObjectSink {
   public:
    virtual void object(std::size_t index, std::span<const dsp::tiered::Complex<Real>> matrix,
                        std::size_t lane) = 0;

   protected:
    ~ObjectSink() = default;
};

// The reconstruction of one A-JOC substream, frame after frame: the
// interpolation state of every coefficient in every subband, the ramp's
// counter, and the decorrelators' and duckers' history.
template <typename Real>
class Reconstruction {
   public:
    using Complex = dsp::tiered::Complex<Real>;

    Reconstruction();

    // Every coefficient 0 and no ramp under way, as before the first frame;
    // silence in the decorrelators.
    void reset();

    // Pseudocode 18 over `num_ts` slots: `z` (num_umx matrices) from `x`
    // (num_dmx, the downmix in QinAJOC's order). Where `de_gain` is above 1,
    // the coefficients of the objects `dialogue` flags are scaled by it first
    // (Pseudocode 22, clause 5.8.2.3), after the decorrelation input matrix
    // is taken from them. The decorrelators and the objects may run on `executor`'s lanes. With a
    // `sink`, `z` is empty: each object's matrix is made in its lane's space and is the sink's for
    // the length of the call, so that what follows takes it from the cache and no frame holds all
    // of them.
    template <typename Value>
    void reconstruct(const ParameterSet<Value>& p, int num_ts,
                     std::span<const std::span<Complex>> x,
                     std::span<std::vector<Complex>* const> z, double de_gain,
                     std::span<const std::uint8_t> dialogue, Executor* executor = nullptr,
                     ObjectSink<Real>* sink = nullptr);

    // Core decoding's dialogue enhancement (clause 5.8.2.4) on the downmix
    // in place: y = H_M H_A x + x, H_A the interpolated dry coefficients of
    // the dialogue objects scaled by `de_gain` (10^(G/20) - 1), and H_M the
    // dialogue objects' downmix coefficients `coeff` ([dialogue object][ch],
    // the objects `dialogue` flags in order), ramped from the last frame's
    // over the frame. The interpolation runs for every object, so its state
    // is ready whichever objects later carry dialogue.
    template <typename Value>
    void enhance_core(const ParameterSet<Value>& p, int num_ts,
                      std::span<const std::span<Complex>> x, double de_gain,
                      std::span<const std::uint8_t> dialogue, std::span<const double> coeff);

   private:
    // One interpolated coefficient: Pseudocode 18's mtx_*_prev and delta_inc_*.
    struct Ramp {
        Real value{};
        Real delta{};
        friend bool operator==(const Ramp&, const Ramp&) = default;
    };

    // What each slot of the frame does: whether the ramp moves (Pseudocode
    // 17's comparison, on the counter as the slot starts), and which data
    // point, if any, starts at it.
    struct Schedule {
        std::array<bool, kMaxSlots> moves{};
        std::array<int, kMaxSlots> starts{};
    };
    template <typename Value>
    [[nodiscard]] Schedule schedule(const ParameterSet<Value>& p, int num_ts);
    void configure(int num_dmx, int num_umx);
    // The coefficients of a row of the objects' state: the downmix signals', then the
    // decorrelators'.
    [[nodiscard]] std::size_t row_coefficients() const noexcept {
        return static_cast<std::size_t>(num_dmx_ + kMaxDecorrelators);
    }
    template <typename Value>
    void decorrelation_targets(const ParameterSet<Value>& p, int decorr);
    template <typename Target>
    static void step(std::span<Ramp> row, bool moves, int start, int ramp_len,
                     const Target& target);
    // out = coefficients times inputs over the frame, for the kRows rows of `state`, `width`
    // coefficients in each: the ramps move by `s`, towards target(start, row, k). Rows that hold
    // the same coefficients and for which same_target(row) says that the row before has the same
    // targets are worked as one.
    template <typename Value, typename SameTarget, typename Target>
    static void mix(const ParameterSet<Value>& p, const Schedule& s, int num_ts,
                    std::span<Ramp> state, std::size_t width,
                    std::span<const Complex* const> inputs, const SameTarget& same_target,
                    const Target& target, std::span<Complex> out);

    int num_dmx_ = -1;
    int num_umx_ = -1;
    int curr_ramp_len_ = 0;
    int target_ramp_len_ = 0;
    // The state of a row serves each of its subbands: every band count's bands are runs of rows, so
    // no frame can part them.
    std::vector<Ramp> objects_;  // [(o * kRows + row) * row_coefficients() + ch or m + de]
    std::vector<Ramp> pre_;      // [(de * kRows + row) * num_dmx + ch]
    std::vector<Real>
        pre_target_;  // [((dp * kMaxDecorrelators + de) * kRows + row) * num_dmx + ch]
    std::array<acpl::Decorrelator<Real>, kMaxDecorrelators> decorrelators_;
    std::array<acpl::TransientDucker<Real>, kMaxDecorrelators> duckers_;
    std::array<bool, kMaxDecorrelators> ran_{};
    std::vector<std::vector<Complex>> u_;  // per lane, a decorrelator's input or a sink's object
    std::array<std::vector<Complex>, kMaxDecorrelators> y_;
    std::vector<Real> h_m_prev_;  // [o * num_dmx + ch], H'_M of the last frame by upmix object
    std::vector<Real> h_m_;
};

extern template struct ParameterSet<double>;
extern template struct ParameterSet<float>;
extern template class Reconstruction<Real>;

}  // namespace iclforge::ac4::detail::ajoc
