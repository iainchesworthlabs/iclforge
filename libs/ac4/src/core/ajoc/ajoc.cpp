#include "core/ajoc/ajoc.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>

#include "decoder/pcm/lanes.hpp"

namespace iclforge::inline v1::ac4::detail::ajoc {
namespace {

[[nodiscard]] constexpr std::size_t at(int index) noexcept {
    return static_cast<std::size_t>(index);
}

constexpr std::array<int, 8> kNumBands = {23, 15, 12, 9, 7, 5, 3, 1};

// Table 28 by rows: each row's last subband and its band for 23, 15, 12, 9,
// 7, 5, 3 and 1 bands.
struct MappingRow {
    int last_subband;
    std::array<std::uint8_t, 8> band;
};
// clang-format off
constexpr std::array<MappingRow, kRows> kMapping = {{
    {0, {0, 0, 0, 0, 0, 0, 0, 0}},
    {1, {1, 1, 1, 1, 1, 1, 0, 0}},
    {2, {2, 2, 2, 2, 2, 1, 0, 0}},
    {3, {3, 3, 3, 3, 2, 2, 1, 0}},
    {4, {4, 4, 4, 3, 3, 2, 1, 0}},
    {5, {5, 5, 4, 4, 3, 2, 1, 0}},
    {6, {6, 6, 5, 4, 3, 2, 1, 0}},
    {7, {7, 7, 5, 5, 3, 2, 1, 0}},
    {8, {8, 8, 6, 5, 4, 2, 1, 0}},
    {9, {9, 9, 6, 6, 4, 3, 1, 0}},
    {10, {10, 9, 6, 6, 4, 3, 1, 0}},
    {11, {11, 10, 7, 6, 4, 3, 1, 0}},
    {13, {12, 10, 7, 6, 4, 3, 1, 0}},
    {15, {13, 11, 8, 7, 5, 3, 2, 0}},
    {17, {14, 11, 8, 7, 5, 3, 2, 0}},
    {19, {15, 12, 9, 7, 5, 3, 2, 0}},
    {22, {16, 12, 9, 7, 5, 3, 2, 0}},
    {25, {17, 13, 10, 8, 6, 4, 2, 0}},
    {29, {18, 13, 10, 8, 6, 4, 2, 0}},
    {34, {19, 13, 10, 8, 6, 4, 2, 0}},
    {40, {20, 14, 11, 8, 6, 4, 2, 0}},
    {47, {21, 14, 11, 8, 6, 4, 2, 0}},
    {63, {22, 14, 11, 8, 6, 4, 2, 0}},
}};
// clang-format on

// Tables 29 to 32's steps.
constexpr double kCoarseStep = 0.2001953125;
constexpr double kFineStep = 0.10009765625;

// 5.7.3.5's cyclic use of A-CPL's three decorrelators.
constexpr std::array<int, kMaxDecorrelators> kDecorrelatorOf = {0, 2, 1, 0, 2, 1, 0};

// The objects a task of an executor takes: each task reads every input once, and the inputs of
// twelve signals are more than a small target's cache holds.
constexpr std::size_t kObjectsPerTask = 4;

// The inputs of an object's row, the downmix signals (16 at most) and the
// decorrelators.
constexpr std::size_t kMaxInputs = 32;

// The first subband of `row`, and of the row after the last, the number of subbands.
[[nodiscard]] constexpr int row_begin(int row) noexcept {
    return row == 0 ? 0 : kMapping[at(row - 1)].last_subband + 1;
}

// Table 28's column for `num_bands` bands: each row's band, 0 for a count that it does not have.
[[nodiscard]] std::array<std::uint8_t, kRows> row_bands(int num_bands) noexcept {
    std::array<std::uint8_t, kRows> bands{};
    const auto column = std::ranges::find(kNumBands, num_bands);
    if (column != kNumBands.end()) {
        const auto c = static_cast<std::size_t>(column - kNumBands.begin());
        for (std::size_t row = 0; row < kMapping.size(); ++row) {
            bands[row] = kMapping[row].band[c];
        }
    }
    return bands;
}

// A coefficient that Tables 29 to 32 give, in units of 2^-11: 410 a coarse step and 205 a fine one.
[[nodiscard]] std::int64_t units_of(float value) noexcept {
    return static_cast<std::int32_t>(value * 2048.0F);
}

// `sum` in units of 2^-22, rounded once.
template <typename Real>
[[nodiscard]] Real from_units(std::int64_t sum) noexcept {
    if constexpr (std::is_same_v<Real, float>) {
        return static_cast<float>(sum) * 0x1p-22F;
    } else {
        return static_cast<Real>(static_cast<double>(sum) * 0x1p-22);
    }
}

// A coefficient that is not 0, and its input at the slot in hand.
template <typename Real>
struct Term {
    Real coefficient{};
    const dsp::tiered::Complex<Real>* input = nullptr;
};

// out[sb] = the sum of the terms at each subband from `begin` to `end`, added in their order. Two
// subbands at a time: their four sums are independent, which gives an in-order FPU something to do
// while one of them waits for its last addition.
template <typename Real>
void sum_terms(std::span<const Term<Real>> terms, int begin, int end,
               dsp::tiered::Complex<Real>* out) noexcept {
    int sb = begin;
    for (; sb + 1 < end; sb += 2) {
        Real re0{};
        Real im0{};
        Real re1{};
        Real im1{};
        for (const Term<Real>& term : terms) {
            const Real c = term.coefficient;
            const dsp::tiered::Complex<Real>* const in = term.input + sb;
            re0 += c * in[0].re;
            im0 += c * in[0].im;
            re1 += c * in[1].re;
            im1 += c * in[1].im;
        }
        out[sb] = {re0, im0};
        out[sb + 1] = {re1, im1};
    }
    if (sb < end) {
        Real re{};
        Real im{};
        for (const Term<Real>& term : terms) {
            re += term.coefficient * term.input[sb].re;
            im += term.coefficient * term.input[sb].im;
        }
        out[sb] = {re, im};
    }
}

}  // namespace

int num_bands(int num_bands_code) noexcept {
    return num_bands_code >= 0 && num_bands_code < 8 ? kNumBands[at(num_bands_code)] : 0;
}

int sb_to_pb(int num_bands, int sb) noexcept {
    const auto column = std::ranges::find(kNumBands, num_bands);
    if (column == kNumBands.end()) {
        return 0;
    }
    const auto c = static_cast<std::size_t>(column - kNumBands.begin());
    for (const MappingRow& row : kMapping) {
        if (sb <= row.last_subband) {
            return row.band[c];
        }
    }
    return 0;
}

int nquant(bool wet, int quant_select) noexcept {
    if (wet) {
        return quant_select == 1 ? 21 : 41;
    }
    return quant_select == 1 ? 51 : 101;
}

double dequantise(bool wet, int quant_select, int q) noexcept {
    const int centre = (nquant(wet, quant_select) - 1) / 2;
    return static_cast<double>(q - centre) * (quant_select == 1 ? kCoarseStep : kFineStep);
}

bool differential_decode(bool diff_time, int nquant, int num_bands, std::span<const int> values,
                         std::span<const int, kMaxBands> previous,
                         std::span<int, kMaxBands> out) noexcept {
    if (num_bands <= 0 || num_bands > kMaxBands || values.size() < at(num_bands) || nquant <= 0) {
        return false;
    }
    for (int pb = 0; pb < num_bands; ++pb) {
        const int v = values[at(pb)];
        int q = 0;
        if (diff_time) {
            q = previous[at(pb)] + v;
            if (q < 0 || q >= nquant) {
                return false;
            }
        } else if (pb == 0) {
            q = v;
            if (q < 0 || q >= nquant) {
                return false;
            }
        } else {
            q = ((out[at(pb - 1)] + v) % nquant + nquant) % nquant;
        }
        out[at(pb)] = q;
    }
    return true;
}

int decorrelator_of(int de) noexcept {
    return de >= 0 && de < kMaxDecorrelators ? kDecorrelatorOf[at(de)] : 0;
}

template <typename Value>
void ParameterSet<Value>::resize(int dmx, int umx) {
    num_dmx = dmx;
    num_umx = umx;
    num_bands.assign(at(umx), 1);
    dry.assign(at(umx) * kMaxDataPoints * at(dmx) * kMaxBands, Value{});
    wet.assign(at(umx) * kMaxDataPoints * kMaxDecorrelators * kMaxBands, Value{});
}

template <typename Real>
Reconstruction<Real>::Reconstruction()
    : decorrelators_{acpl::Decorrelator<Real>(kDecorrelatorOf[0]),
                     acpl::Decorrelator<Real>(kDecorrelatorOf[1]),
                     acpl::Decorrelator<Real>(kDecorrelatorOf[2]),
                     acpl::Decorrelator<Real>(kDecorrelatorOf[3]),
                     acpl::Decorrelator<Real>(kDecorrelatorOf[4]),
                     acpl::Decorrelator<Real>(kDecorrelatorOf[5]),
                     acpl::Decorrelator<Real>(kDecorrelatorOf[6])} {}

template <typename Real>
void Reconstruction<Real>::reset() {
    num_dmx_ = -1;
    num_umx_ = -1;
    curr_ramp_len_ = 0;
    target_ramp_len_ = 0;
    for (std::size_t de = 0; de < decorrelators_.size(); ++de) {
        decorrelators_[de].reset();
        duckers_[de].reset();
        ran_[de] = false;
    }
    h_m_prev_.clear();
}

template <typename Real>
void Reconstruction<Real>::configure(int num_dmx, int num_umx) {
    if (num_dmx == num_dmx_ && num_umx == num_umx_) {
        return;
    }
    reset();
    num_dmx_ = num_dmx;
    num_umx_ = num_umx;
    const std::size_t m = at(num_dmx_);
    const std::size_t n = at(num_umx_);
    objects_.assign(n * kRows * row_coefficients(), Ramp{});
    pre_.assign(at(kMaxDecorrelators) * kRows * m, Ramp{});
    h_m_prev_.assign(n * m, Real{0});
    h_m_.assign(n * m, Real{0});
}

template <typename Real>
template <typename Value>
typename Reconstruction<Real>::Schedule Reconstruction<Real>::schedule(const ParameterSet<Value>& p,
                                                                       int num_ts) {
    // Pseudocode 18's counter, once per slot (libs/ac4/ERRATA.md, "A-JOC's
    // ramp"): the ramp moves while the counter is below its length, and a data
    // point starting at the slot restarts it after the slot.
    Schedule s;
    int curr = curr_ramp_len_;
    int target = target_ramp_len_;
    for (int ts = 0; ts < num_ts && ts < kMaxSlots; ++ts) {
        s.moves[at(ts)] = curr < target;
        int start = -1;
        for (int dp = 0; dp < p.num_dpoints; ++dp) {
            if (ts == p.start_pos[at(dp)]) {
                start = dp;
            }
        }
        s.starts[at(ts)] = start;
        if (s.moves[at(ts)]) {
            ++curr;
        }
        if (start >= 0) {
            curr = 0;
            target = p.ramp_len[at(start)];
        }
    }
    curr_ramp_len_ = curr;
    target_ramp_len_ = target;
    return s;
}

// The decorrelation input matrix's parameters, D = |C_wet^T| C_dry per data point, from the
// coefficients before dialogue enhancement; row by row, each object's coefficients at its own band
// (libs/ac4/ERRATA.md, "The decorrelation input matrix").
template <typename Real>
template <typename Value>
void Reconstruction<Real>::decorrelation_targets(const ParameterSet<Value>& p, int decorr) {
    // The decoder's coefficients are whole numbers of 2^-11, so that their products and the sums of
    // those are exact in integers, as they are in double.
    constexpr bool kDecoded = std::is_same_v<Value, float>;
    using Sum = std::conditional_t<kDecoded, std::int64_t, double>;
    const std::size_t m = at(num_dmx_);
    std::vector<std::array<std::uint8_t, kRows>> bands;
    bands.reserve(at(num_umx_));
    for (int o = 0; o < num_umx_; ++o) {
        bands.push_back(row_bands(p.num_bands[at(o)]));
    }
    std::vector<Sum> sums(at(kRows) * m);
    pre_target_.resize(at(p.num_dpoints) * kMaxDecorrelators * kRows * m);
    for (int dp = 0; dp < p.num_dpoints; ++dp) {
        for (int de = 0; de < decorr; ++de) {
            std::ranges::fill(sums, Sum{});
            for (int o = 0; o < num_umx_; ++o) {
                std::array<Sum, kMaxBands> product{};
                for (int ch = 0; ch < num_dmx_; ++ch) {
                    const int count = bands[at(o)].back() + 1;
                    for (int pb = 0; pb < count; ++pb) {
                        const Value wet = p.wet_at(o, dp, de, pb);
                        const Value dry = p.dry_at(o, dp, ch, pb);
                        if constexpr (kDecoded) {
                            product[at(pb)] = wet == Value{} || dry == Value{}
                                                  ? Sum{}
                                                  : units_of(std::abs(wet)) * units_of(dry);
                        } else {
                            product[at(pb)] = std::abs(wet) * dry;
                        }
                    }
                    for (std::size_t row = 0; row < at(kRows); ++row) {
                        sums[row * m + at(ch)] += product[bands[at(o)][row]];
                    }
                }
            }
            Real* const target = &pre_target_[(at(dp) * kMaxDecorrelators + at(de)) * kRows * m];
            for (std::size_t k = 0; k < sums.size(); ++k) {
                if constexpr (kDecoded) {
                    target[k] = from_units<Real>(sums[k]);
                } else {
                    target[k] = static_cast<Real>(sums[k]);
                }
            }
        }
    }
}

// A row's coefficients at a slot: Pseudocode 18's move along the ramp, then the ramp of the data
// point `start` that begins at the slot, if one does, towards target(k).
template <typename Real>
template <typename Target>
void Reconstruction<Real>::step(std::span<Ramp> row, bool moves, int start, int ramp_len,
                                const Target& target) {
    if (moves) {
        for (Ramp& ramp : row) {
            ramp.value = ramp.value + ramp.delta;
        }
    }
    if (start >= 0) {
        const auto length = static_cast<Real>(ramp_len);
        for (std::size_t k = 0; k < row.size(); ++k) {
            row[k].delta = (target(k) - row[k].value) / length;
        }
    }
}

template <typename Real>
template <typename Value, typename SameTarget, typename Target>
void Reconstruction<Real>::mix(const ParameterSet<Value>& p, const Schedule& s, int num_ts,
                               std::span<Ramp> state, std::size_t width,
                               std::span<const Complex* const> inputs,
                               const SameTarget& same_target, const Target& target,
                               std::span<Complex> out) {
    // A run of rows with the same coefficients: its first row and its terms.
    struct Run {
        int row = 0;
        std::size_t first_term = 0;
        std::size_t terms = 0;
    };
    const auto row_of = [&](int row) { return state.subspan(at(row) * width, width); };
    std::array<Run, kRows> runs{};
    std::size_t count = 0;
    for (int row = 0; row < kRows; ++row) {
        if (row == 0 || !same_target(row) || !std::ranges::equal(row_of(row), row_of(row - 1))) {
            runs[count++].row = row;
        }
    }
    const auto end_row = [&](std::size_t run) {
        return run + 1 < count ? runs[run + 1].row : kRows;
    };
    // The coefficients that are not 0, run after run, made again only where the ramps move.
    std::array<std::uint8_t, at(kRows) * kMaxInputs> index{};
    std::array<Term<Real>, kMaxInputs> terms{};
    for (int ts = 0; ts < num_ts && ts < kMaxSlots; ++ts) {
        const bool moves = s.moves[at(ts)];
        const int start = s.starts[at(ts)];
        const std::size_t slot = at(ts) * kSubbands;
        std::size_t next = 0;
        for (std::size_t r = 0; r < count; ++r) {
            Run& run = runs[r];
            const std::span<Ramp> row = row_of(run.row);
            if (moves || start >= 0) {
                step(row, moves, start, start >= 0 ? p.ramp_len[at(start)] : 1,
                     [&](std::size_t k) { return target(start, run.row, k); });
            }
            if (moves || ts == 0) {
                run.first_term = next;
                for (std::size_t k = 0; k < width; ++k) {
                    if (inputs[k] != nullptr && row[k].value != Real{}) {
                        index[next++] = static_cast<std::uint8_t>(k);
                    }
                }
                run.terms = next - run.first_term;
            }
            for (std::size_t t = 0; t < run.terms; ++t) {
                const std::size_t k = index[run.first_term + t];
                terms[t] = {row[k].value, inputs[k] + slot};
            }
            sum_terms<Real>(std::span<const Term<Real>>(terms).first(run.terms), row_begin(run.row),
                            row_begin(end_row(r)), &out[slot]);
        }
    }
    for (std::size_t r = 0; r < count; ++r) {
        for (int row = runs[r].row + 1; row < end_row(r); ++row) {
            std::ranges::copy(row_of(runs[r].row), row_of(row).begin());
        }
    }
}

template <typename Real>
template <typename Value>
void Reconstruction<Real>::reconstruct(const ParameterSet<Value>& p, int num_ts,
                                       std::span<const std::span<Complex>> x,
                                       std::span<std::vector<Complex>* const> z, double de_gain,
                                       std::span<const std::uint8_t> dialogue, Executor* executor,
                                       ObjectSink<Real>* sink) {
    configure(p.num_dmx, p.num_umx);
    const std::size_t m = at(num_dmx_);
    const std::size_t n = at(num_umx_);
    const std::size_t slots = at(std::clamp(num_ts, 0, kMaxSlots)) * at(kSubbands);
    if (x.size() < m || (sink == nullptr && z.size() < n) || row_coefficients() > kMaxInputs) {
        return;
    }
    const int decorr = std::clamp(p.num_decorr, 0, kMaxDecorrelators);
    decorrelation_targets(p, decorr);
    const Schedule s = schedule(p, num_ts);

    // The downmix signals, then the decorrelators that are in use: the others give silence.
    std::array<const Complex*, kMaxInputs> inputs{};
    for (std::size_t ch = 0; ch < m; ++ch) {
        inputs[ch] = x[ch].data();
    }
    // The decorrelators, each on its row of u = D x, and their duckers (5.7.3.5); one not enabled,
    // or not used this frame, gives silence and starts afresh when next used. Its row of D moves
    // on whether or not it is enabled.
    u_.resize(executor != nullptr ? std::max<std::size_t>(executor->lanes(), 1) : 1);
    run_lanes(executor, at(decorr), [&](std::size_t de, std::size_t lane) {
        std::vector<Complex>& u = u_[lane];
        u.resize(slots);
        const Real* const targets = pre_target_.data();
        const auto target_row = [&](int dp, int row) {
            return targets + ((at(dp) * kMaxDecorrelators + de) * kRows + at(row)) * m;
        };
        mix(
            p, s, num_ts, std::span<Ramp>(pre_).subspan(de * kRows * m, kRows * m), m,
            std::span<const Complex* const>(inputs).first(m),
            [&](int row) {
                for (int dp = 0; dp < p.num_dpoints; ++dp) {
                    if (!std::equal(target_row(dp, row), target_row(dp, row) + m,
                                    target_row(dp, row - 1))) {
                        return false;
                    }
                }
                return true;
            },
            [&](int dp, int row, std::size_t ch) { return target_row(dp, row)[ch]; }, u);
        if (p.decorr_enable[de]) {
            std::vector<Complex>& y = y_[de];
            y.resize(slots);
            decorrelators_[de].process(u, y, num_ts);
            duckers_[de].process(y, num_ts);
        }
    });
    for (std::size_t de = 0; de < at(kMaxDecorrelators); ++de) {
        const bool used = de < at(decorr) && p.decorr_enable[de];
        if (!used && ran_[de]) {
            decorrelators_[de].reset();
            duckers_[de].reset();
        }
        ran_[de] = used;
        inputs[m + de] = used ? y_[de].data() : nullptr;
    }

    // z = C_dry x + C_wet y, the coefficients interpolated slot by slot, those of the dialogue
    // objects times de_gain (Pseudocode 22).
    const std::size_t width = row_coefficients();
    const auto object = [&](std::size_t o, std::size_t lane) {
        const std::array<std::uint8_t, kRows> bands = row_bands(p.num_bands[o]);
        const bool scaled = de_gain > 1.0 && o < dialogue.size() && dialogue[o] != 0;
        std::vector<Complex>& out = sink != nullptr ? u_[lane] : *z[o];
        out.resize(slots);
        mix(
            p, s, num_ts, std::span<Ramp>(objects_).subspan(o * kRows * width, kRows * width),
            width, std::span<const Complex* const>(inputs).first(width),
            [&](int row) { return bands[at(row)] == bands[at(row - 1)]; },
            [&](int dp, int row, std::size_t k) {
                const int pb = bands[at(row)];
                const int index = static_cast<int>(k);
                Value value{};
                if (k < m) {
                    value = p.dry_at(static_cast<int>(o), dp, index, pb);
                } else if (k - m < at(decorr)) {
                    value = p.wet_at(static_cast<int>(o), dp, index - num_dmx_, pb);
                }
                return scaled ? static_cast<Real>(static_cast<double>(value) * de_gain)
                              : static_cast<Real>(value);
            },
            out);
        if (sink != nullptr) {
            sink->object(o, out, lane);
        }
    };
    run_lanes(executor, (n + kObjectsPerTask - 1) / kObjectsPerTask,
              [&](std::size_t task, std::size_t lane) {
                  const std::size_t first = task * kObjectsPerTask;
                  for (std::size_t o = first; o < std::min(first + kObjectsPerTask, n); ++o) {
                      object(o, lane);
                  }
              });
}

template <typename Real>
template <typename Value>
void Reconstruction<Real>::enhance_core(const ParameterSet<Value>& p, int num_ts,
                                        std::span<const std::span<Complex>> x, double de_gain,
                                        std::span<const std::uint8_t> dialogue,
                                        std::span<const double> coeff) {
    configure(p.num_dmx, p.num_umx);
    const int m = num_dmx_;
    const int n = num_umx_;
    if (x.size() < at(m)) {
        return;
    }
    // H'_M by upmix object: the dialogue objects' downmix coefficients, 0
    // for the others (libs/ac4/ERRATA.md, "Core decoding's H_M").
    std::ranges::fill(h_m_, Real{0});
    std::vector<std::size_t> spoken;
    for (std::size_t o = 0; o < at(n) && o < dialogue.size(); ++o) {
        if (dialogue[o] == 0) {
            continue;
        }
        for (std::size_t ch = 0; ch < at(m); ++ch) {
            const std::size_t c = spoken.size() * at(m) + ch;
            h_m_[o * at(m) + ch] = c < coeff.size() ? static_cast<Real>(coeff[c]) : Real{0};
        }
        spoken.push_back(o);
    }
    std::vector<std::array<std::uint8_t, kRows>> bands;
    bands.reserve(at(n));
    for (int o = 0; o < n; ++o) {
        bands.push_back(row_bands(p.num_bands[at(o)]));
    }
    const Schedule s = schedule(p, num_ts);
    const std::size_t width = row_coefficients();
    std::vector<Real> h(spoken.size() * at(m));
    std::vector<Complex> a(spoken.size());  // H_A x per dialogue object
    for (int ts = 0; ts < num_ts && ts < kMaxSlots; ++ts) {
        const bool moves = s.moves[at(ts)];
        const int start = s.starts[at(ts)];
        if (moves || start >= 0) {
            // Every object's ramp moves on, the dialogue objects' towards Pseudocode 22's
            // coefficients with core decoding's de_gain.
            for (int o = 0; o < n; ++o) {
                const bool is_dialogue = at(o) < dialogue.size() && dialogue[at(o)] != 0;
                const double gain = is_dialogue ? de_gain : 1.0;
                for (int row = 0; row < kRows; ++row) {
                    step(
                        std::span<Ramp>(objects_).subspan((at(o) * kRows + at(row)) * width, at(m)),
                        moves, start, start >= 0 ? p.ramp_len[at(start)] : 1, [&](std::size_t ch) {
                            return static_cast<Real>(
                                gain * static_cast<double>(p.dry_at(o, start, static_cast<int>(ch),
                                                                    bands[at(o)][at(row)])));
                        });
                }
            }
        }
        const Real alpha = static_cast<Real>(ts + 1) / static_cast<Real>(num_ts);
        for (std::size_t d = 0; d < spoken.size(); ++d) {
            for (std::size_t ch = 0; ch < at(m); ++ch) {
                const std::size_t i = spoken[d] * at(m) + ch;
                h[d * at(m) + ch] = (Real{1} - alpha) * h_m_prev_[i] + alpha * h_m_[i];
            }
        }
        for (int row = 0; row < kRows; ++row) {
            for (int sb = row_begin(row); sb < row_begin(row + 1); ++sb) {
                const std::size_t k = at(ts) * kSubbands + at(sb);
                for (std::size_t d = 0; d < spoken.size(); ++d) {
                    const Ramp* const c = &objects_[(spoken[d] * kRows + at(row)) * width];
                    Complex acc{};
                    for (std::size_t ch = 0; ch < at(m); ++ch) {
                        acc += c[ch].value * x[ch][k];
                    }
                    a[d] = acc;
                }
                for (std::size_t ch = 0; ch < at(m); ++ch) {
                    Complex add{};
                    for (std::size_t d = 0; d < spoken.size(); ++d) {
                        add += h[d * at(m) + ch] * a[d];
                    }
                    x[ch][k] += add;
                }
            }
        }
    }
    h_m_prev_ = h_m_;
}

template struct ParameterSet<double>;
template struct ParameterSet<float>;

template class Reconstruction<Real>;
// The decoder's coefficients, and any for the core's tests and the encoder.
template void Reconstruction<Real>::reconstruct(const DecodedParameters&, int,
                                                std::span<const std::span<Complex>>,
                                                std::span<std::vector<Complex>* const>, double,
                                                std::span<const std::uint8_t>, Executor*,
                                                ObjectSink<Real>*);
template void Reconstruction<Real>::reconstruct(const FrameParameters&, int,
                                                std::span<const std::span<Complex>>,
                                                std::span<std::vector<Complex>* const>, double,
                                                std::span<const std::uint8_t>, Executor*,
                                                ObjectSink<Real>*);
template void Reconstruction<Real>::enhance_core(const DecodedParameters&, int,
                                                 std::span<const std::span<Complex>>, double,
                                                 std::span<const std::uint8_t>,
                                                 std::span<const double>);
template void Reconstruction<Real>::enhance_core(const FrameParameters&, int,
                                                 std::span<const std::span<Complex>>, double,
                                                 std::span<const std::uint8_t>,
                                                 std::span<const double>);
// The A-JOC encoder (libs/ac4/src/encoder/ajoc/ajoc_encoder.cpp) drives this at
// double regardless of the decoder's scalar, to measure its candidate
// parameters as a decoder will reconstruct them (see this target's
// CMakeLists.txt, ICLFORGE_AC4_ALSO_AT_DOUBLE).
ICLFORGE_AC4_ALSO_AT_DOUBLE(template class Reconstruction<double>;
                            template void Reconstruction<double>::reconstruct(
                                const FrameParameters&, int, std::span<const std::span<Complex>>,
                                std::span<std::vector<Complex>* const>, double,
                                std::span<const std::uint8_t>, Executor*, ObjectSink<double>*);
                            template void Reconstruction<double>::enhance_core(
                                const FrameParameters&, int, std::span<const std::span<Complex>>,
                                double, std::span<const std::uint8_t>, std::span<const double>);)

}  // namespace iclforge::ac4::detail::ajoc
