#include "iclforge/truehd/encoder/encoder.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "core/noise.hpp"
#include "encoder/coding.hpp"
#include "encoder/object_bed.hpp"
#include "encoder/ratectl_shape.hpp"
#include "encoder/verify.hpp"
#include "iclforge/base/bitwriter.hpp"
#include "iclforge/truehd/core/crc.hpp"
#include "iclforge/truehd/core/format.hpp"
#include "iclforge/truehd/core/syntax.hpp"
#include "iclforge/truehd/decoder/decoder.hpp"
#include "iclforge/truehd/encoder/layout.hpp"
#include "iclforge/truehd/encoder/object_paths.hpp"
#include "iclforge/truehd/encoder/ratectl.hpp"
#include "iclforge/truehd/io/access_unit.hpp"
#include "iclforge/truehd/io/major_sync.hpp"

namespace iclforge::truehd {

namespace {

using detail::ChannelCoding;
using Plane = std::vector<std::int32_t>;

// TH spec §8.4 and ERRATA.md entry 19: the block size after a restart is 8 until a header says
// otherwise. FFmpeg's streams start each restart interval with a block of 8 that is not filtered
// and then use blocks of a whole access unit. The decoder keeps the filter histories across a
// restart (ERRATA.md entry 13), but those 8 samples fill the longest history a filter has (8
// entries) before the first filtered sample, so the encoder's prediction never reaches back past
// the restart and does not depend on which reading of the specification is right.
constexpr int kFirstBlock = 8;
constexpr int kMatrixShift = 14;    // ERRATA.md entry 8: coefficients are scaled to 2^-14
constexpr int kMatrixFracBits = 4;  // a coefficient is sent in 1/16 steps, 6 bits
constexpr int kMaxOutputShift = 7;  // TH spec §8.2: output_shift is a signed 4 bit field
constexpr int kMaxQuantStep = 15;
constexpr std::uint32_t kTerminatorA = 0xD234E;  // TH spec §16.5; ERRATA.md entry 14
constexpr int kMaxUnitWords = 4095;              // the 12 bit lengths of TH spec §3.1, §6.1
constexpr int kFixedUnitBytes = 4;
constexpr int kMaxShapeBits = 16;  // the most a retry loop can cost
// RateMode::kShape: an interval ends with at least 1/2 of the buffer free (see code_interval).
constexpr std::int64_t kShapeReserveDivisor = 2;

[[nodiscard]] constexpr EncodeError make_error(EncodeErrorKind kind, std::string_view detail) {
    return EncodeError{kind, detail};
}

// The matrix channel output channel `c` of a stage takes: the encoder writes the identity ch_assign
// (restart header and fold both read it here).
[[nodiscard]] constexpr std::uint8_t stage_ch_assign(int c) noexcept {
    return static_cast<std::uint8_t>(c);
}

[[nodiscard]] bool is_sample_rate(std::uint32_t rate) noexcept {
    return rate == 44100 || rate == 48000 || rate == 88200 || rate == 96000 || rate == 176400 ||
           rate == 192000;
}

[[nodiscard]] unsigned ratebits_of(std::uint32_t rate) noexcept {
    switch (rate) {
        case 48000:
            return 0;
        case 96000:
            return 1;
        case 192000:
            return 2;
        case 44100:
            return 8;
        case 88200:
            return 9;
        default:
            return 10;
    }
}

struct StageSpec {
    int first_row = 0;
    int last_row = 0;
    [[nodiscard]] int out_rows() const noexcept { return last_row + 1; }
    [[nodiscard]] int coded() const noexcept { return last_row - first_row + 1; }
};

// How the channels are spread over substreams (ERRATA.md entry 31): FFmpeg's TrueHD encoder puts
// two channels in substream 0 and the rest in substream 1; a third substream takes the last two of
// an eight channel stream. At 176.4 and 192 kHz the text of TH spec §9.6 says a second substream
// SHALL NOT be present, yet FFmpeg's encoder writes 2 + the rest there and its decoder refuses a
// single substream of 3 or more channels, so the stream is laid out as at 48 kHz (ERRATA.md
// entry 90, provisional); the rate caps the stream at 6 channels, so no third substream.
[[nodiscard]] std::vector<StageSpec> stage_layout(int channels, unsigned /*ratebits*/,
                                                  std::uint32_t assignment) {
    if (channels <= 2) {
        return {StageSpec{0, channels - 1}};
    }
    if (channels <= 6) {
        return {StageSpec{0, 1}, StageSpec{2, channels - 1}};
    }
    // The 6 channel presentation is the channels of the major sync's six channel field, the low
    // four bits of the assignment (L R, C, LFE, Ls Rs): its substream must hold exactly that many
    // rows, or FFmpeg's decoder rejects the stream (ERRATA.md entry 33).
    int six = channel_count_of_assignment(assignment & 0xFU);
    if (six < 3 || six >= channels) {
        six = 6;
    }
    return {StageSpec{0, 1}, StageSpec{2, six - 1}, StageSpec{six, channels - 1}};
}

// What an MLP major sync says about a channel assignment (TH spec §5.2, App. D): the arrangement of
// format_info's low five bits, and the last of the 8 bytes after substream_info. The specification
// does not describe those bytes. Their values are the ones FFmpeg's MLP streams of each layout,
// rate and word length have (ERRATA.md entry 103).
struct MlpArrangement {
    std::uint32_t assignment = 0;
    std::uint8_t arrangement = 0;
    std::uint8_t last_byte = 0;
};

constexpr std::array<MlpArrangement, 11> kMlpArrangements{{
    {0x02, 0x00, 0x1F},  // C
    {0x01, 0x01, 0x1B},  // L R
    {0x81, 0x02, 0x1F},  // L R Cs
    {0x09, 0x03, 0x19},  // L R Ls Rs
    {0x05, 0x04, 0x03},  // L R LFE
    {0x03, 0x07, 0x1A},  // L R C
    {0x83, 0x08, 0x1F},  // L R C Cs
    {0x0B, 0x09, 0x18},  // L R C Ls Rs
    {0x07, 0x0A, 0x02},  // L R C LFE
    {0x87, 0x0B, 0x1F},  // L R C LFE Cs
    {0x0F, 0x0C, 0x00},  // L R C LFE Ls Rs
}};

[[nodiscard]] const MlpArrangement* mlp_arrangement_of(std::uint32_t assignment) noexcept {
    for (const MlpArrangement& entry : kMlpArrangements) {
        if (entry.assignment == assignment) {
            return &entry;
        }
    }
    return nullptr;
}

// TH spec §1.4: the code of a word length, the inverse of mlp_word_bits().
[[nodiscard]] unsigned mlp_word_code(int bits) noexcept {
    return bits == 16 ? 0U : bits == 20 ? 1U : 2U;
}

// EncoderConfig with the fields of its AtmosConfig beside its own, the defaults (no object
// channels) where it has none, so that the encoder reads every setting from one place.
struct FlatConfig : EncoderConfig, AtmosConfig {
    explicit FlatConfig(const EncoderConfig& given)
        : EncoderConfig(given), AtmosConfig(given.atmos ? *given.atmos : AtmosConfig{}) {}
};

// The substreams of the bed. An MLP stream is one substream of up to six channels, as FFmpeg's
// encoder writes it (ERRATA.md entry 103).
[[nodiscard]] std::vector<StageSpec> stages_of(const EncoderConfig& config, unsigned ratebits,
                                               std::uint32_t assignment) {
    if (config.kind == StreamKind::kMlp) {
        return {StageSpec{0, config.channels - 1}};
    }
    return stage_layout(config.channels, ratebits, assignment);
}

// Why the encoder does not write this configuration as MLP; empty if it does.
[[nodiscard]] std::string_view mlp_problem(const FlatConfig& config) noexcept {
    if (config.channels > 6) {
        return "an MLP stream has 1 to 6 channels (TH spec §10.3)";
    }
    if (config.object_channels > 0) {
        return "an MLP stream has no object channels: object_channels must be 0";
    }
    if (config.downmix != DownmixMode::kNone) {
        return "MLP is written as one substream, without the downmix presentations";
    }
    if (config.stereo_mode != 0 || config.channel_meaning != ChannelMeaning{}) {
        return "an MLP major sync has no 2 channel mode and no channel meaning (TH spec §5.2)";
    }
    const std::uint32_t assignment = config.channel_assignment != 0
                                         ? config.channel_assignment
                                         : default_channel_assignment(config.channels);
    if (mlp_arrangement_of(assignment) == nullptr) {
        return "MLP is written for C, L R, L R Cs, L R Ls Rs, L R LFE, L R C, L R C Cs, "
               "L R C Ls Rs, L R C LFE, L R C LFE Cs and L R C LFE Ls Rs only (TH spec App. D)";
    }
    return {};
}

// The restart sync of a substream (TH spec §7.2, v3.9): 0x31EA, or 0x31EB (noise_type set).
// FFmpeg's decoder takes a substream of more than 6 channels (a channel above 5) only with
// noise_type set, whether or not the stream uses noise (ERRATA.md entry 32). §7.2 says substream 1
// SHALL carry 0x31EB unless it is the last substream of a 6 channel presentation, but every retail
// stream seen has it in substream 1 whatever follows (the owner's 7.1 Blu-rays in substreams 1 and
// 2, the 48 and 192 kHz 5.1 tracks of a UHD Blu-ray in substream 1 of two), and FFmpeg's strict
// decode takes either, so substream 1 of any stream of several substreams carries it (ERRATA.md
// entries 48 and 97). The noise shift and seed are zero and no matrix draws on a noise channel.
[[nodiscard]] bool noise_flag(const StageSpec& stage, std::size_t index,
                              std::size_t stage_count) noexcept {
    return stage.last_row > 5 || (index == 1 && stage_count > 1);
}

[[nodiscard]] bool is_pair(Channel left, Channel right) noexcept {
    switch (left) {
        case Channel::kL:
            return right == Channel::kR;
        case Channel::kLs:
            return right == Channel::kRs;
        case Channel::kLvh:
            return right == Channel::kRvh;
        case Channel::kLc:
            return right == Channel::kRc;
        case Channel::kLrs:
            return right == Channel::kRrs;
        case Channel::kLsd:
            return right == Channel::kRsd;
        case Channel::kLw:
            return right == Channel::kRw;
        default:
            return false;
    }
}

// --- the primitive matrices (TH spec §10) -------------------------------------------------

// Applies the inverse of `matrix` to `rows`: the decoder computes
//   row[out] = ((sum over c of g[c] * row[c]) >> 14) & keep
// with g[out] = 1.0, so the row before the matrix is row[out] - (F & keep) with F the sum without
// the out row's own term. The other rows are the same before and after.
void invert_matrix(const MatrixSpec& matrix, std::vector<Plane>& rows, int quant) {
    Plane& out = rows[matrix.out_ch];
    const std::size_t n = out.size();
    const std::int64_t keep = ~((std::int64_t{1} << quant) - 1);
    const int scale = kMatrixShift - matrix.frac_bits;
    for (std::size_t t = 0; t < n; ++t) {
        std::int64_t sum = 0;
        for (std::size_t c = 0; c < rows.size(); ++c) {
            if (c != matrix.out_ch && matrix.present[c] && matrix.coeff[c] != 0) {
                sum += std::int64_t{rows[c][t]} * (std::int64_t{matrix.coeff[c]} << scale);
            }
        }
        out[t] = static_cast<std::int32_t>(out[t] - ((sum >> kMatrixShift) & keep));
    }
}

// The decoder's side of a matrix, applied to `rows` in place (TH spec §10.2).
void apply_matrix(const MatrixSpec& matrix, std::vector<Plane>& rows, int quant) {
    Plane& out = rows[matrix.out_ch];
    const std::size_t n = out.size();
    const std::int64_t keep = ~((std::int64_t{1} << quant) - 1);
    const int scale = kMatrixShift - matrix.frac_bits;
    for (std::size_t t = 0; t < n; ++t) {
        std::int64_t sum = 0;
        for (std::size_t c = 0; c < rows.size(); ++c) {
            if (matrix.present[c] && matrix.coeff[c] != 0) {
                sum += std::int64_t{rows[c][t]} * (std::int64_t{matrix.coeff[c]} << scale);
            }
        }
        out[t] = static_cast<std::int32_t>((sum >> kMatrixShift) & keep);
    }
}

// --- the downmix presentations (TH spec §2.2, §10.5) ---------------------------------------
//
// Substream 0 carries a stereo downmix instead of L and R, and the matrices of the later
// substreams take the folded-in channels out of it again, exactly. An 8 channel stream is a
// cascade: substream 1's 5.1 has the rear surrounds folded into its surrounds, and substream 2's
// matrices take them out. Which gains the standard downmix uses is the encoder's choice (the
// specification gives none; ERRATA.md entry 38): no decoder here checks the downmix itself, only
// that the full presentation comes back as it went in.

struct DownmixTerm {
    int source = 0;
    double gain = 0.0;
};

struct DownmixStep {
    int out_row = 0;
    std::vector<DownmixTerm> terms;
};

struct DownmixPlan {
    bool active = false;
    std::vector<DownmixStep> stereo;  // L and R, from the rows of substream 1
    std::vector<DownmixStep> rear;    // Ls and Rs, from the rows of substream 2
};

// The sentence for a layout the downmix cannot be built for, empty if it can.
[[nodiscard]] std::string_view downmix_problem(const std::vector<Channel>& layout,
                                               const std::vector<StageSpec>& stages) {
    if (stages.size() < 2) {
        return "a downmix presentation needs a second substream, and a stream of 176.4 or 192 kHz "
               "has one (TH spec §9.6)";
    }
    if (layout.size() < 3 || layout[0] != Channel::kL || layout[1] != Channel::kR) {
        return "the downmix needs the first two channels to be L and R";
    }
    for (int row = stages[1].first_row; row <= stages[1].last_row; ++row) {
        switch (layout[static_cast<std::size_t>(row)]) {
            case Channel::kC:
            case Channel::kLfe:
            case Channel::kLs:
            case Channel::kRs:
            case Channel::kLrs:
            case Channel::kRrs:
                break;
            default:
                return "the downmix is written for the channels L R C LFE Ls Rs Lrs Rrs only";
        }
    }
    if (stages.size() == 3) {
        bool has_ls = false;
        bool has_rs = false;
        for (int row = stages[1].first_row; row <= stages[1].last_row; ++row) {
            has_ls = has_ls || layout[static_cast<std::size_t>(row)] == Channel::kLs;
            has_rs = has_rs || layout[static_cast<std::size_t>(row)] == Channel::kRs;
        }
        const auto first = static_cast<std::size_t>(stages[2].first_row);
        if (stages[2].coded() != 2 || layout[first] != Channel::kLrs ||
            layout[first + 1] != Channel::kRrs || !has_ls || !has_rs) {
            return "an 8 channel downmix needs Lrs and Rrs last, after an Ls and Rs";
        }
    }
    return {};
}

[[nodiscard]] DownmixPlan make_downmix_plan(const std::vector<Channel>& layout,
                                            const std::vector<StageSpec>& stages,
                                            const DownmixGains& gains) {
    DownmixPlan plan;
    plan.active = true;
    DownmixStep left;
    DownmixStep right;
    left.out_row = 0;
    right.out_row = 1;
    for (int row = stages[1].first_row; row <= stages[1].last_row; ++row) {
        switch (layout[static_cast<std::size_t>(row)]) {
            case Channel::kC:
                left.terms.push_back({row, gains.centre});
                right.terms.push_back({row, gains.centre});
                break;
            case Channel::kLfe:
                left.terms.push_back({row, gains.lfe});
                right.terms.push_back({row, gains.lfe});
                break;
            case Channel::kLs:
            case Channel::kLrs:
                left.terms.push_back({row, gains.surround});
                break;
            default:  // Rs and Rrs
                right.terms.push_back({row, gains.surround});
                break;
        }
    }
    plan.stereo = {left, right};
    if (stages.size() == 3) {
        for (int row = stages[1].first_row; row <= stages[1].last_row; ++row) {
            const Channel channel = layout[static_cast<std::size_t>(row)];
            if (channel == Channel::kLs) {
                DownmixStep step;
                step.out_row = row;
                step.terms.push_back({stages[2].first_row, gains.rear_to_surround});
                plan.rear.push_back(step);
            } else if (channel == Channel::kRs) {
                DownmixStep step;
                step.out_row = row;
                step.terms.push_back({stages[2].first_row + 1, gains.rear_to_surround});
                plan.rear.push_back(step);
            }
        }
    }
    return plan;
}

// The matrices of `steps` with every gain multiplied by `scale`: a coefficient of -gain on each
// source and 1.0 on the row itself (the decoder takes the sources out). A step none of whose
// gains survive the quantisation to 2^-14 is left out.
[[nodiscard]] std::vector<MatrixSpec> make_fold_matrices(const std::vector<DownmixStep>& steps,
                                                         double scale) {
    constexpr int kUnity = 1 << kMatrixShift;
    std::vector<MatrixSpec> matrices;
    for (const DownmixStep& step : steps) {
        MatrixSpec matrix;
        matrix.out_ch = static_cast<std::uint8_t>(step.out_row);
        matrix.frac_bits = kMatrixShift;
        matrix.present[static_cast<std::size_t>(step.out_row)] = true;
        matrix.coeff[static_cast<std::size_t>(step.out_row)] = kUnity;
        bool any = false;
        for (const DownmixTerm& term : step.terms) {
            const long q = std::lround(-term.gain * scale * kUnity);
            if (q == 0) {
                continue;
            }
            matrix.present[static_cast<std::size_t>(term.source)] = true;
            matrix.coeff[static_cast<std::size_t>(term.source)] =
                static_cast<std::int32_t>(std::clamp<long>(q, -2 * kUnity, 2 * kUnity - 1));
            any = true;
        }
        if (any) {
            matrices.push_back(matrix);
        }
    }
    return matrices;
}

[[nodiscard]] bool within_24_bits(const Plane& plane, int shift) {
    const std::int64_t limit = std::int64_t{1} << (23 - shift);
    return std::all_of(plane.begin(), plane.end(),
                       [limit](std::int32_t v) { return v >= -limit && v < limit; });
}

// Folds the channels into `rows` (the encoder's side of the downmix matrices) and returns the
// matrices the decoder undoes it with, stereo steps first. Each fold uses the largest of a few
// gain scales whose downmix rows stay within the 24 bit range of a presentation (TH spec §10.5);
// with none left the rows stay as they are. True if a fold was weakened or dropped.
[[nodiscard]] bool fold_downmix(const DownmixPlan& plan, int quant, int shift,
                                std::vector<Plane>& rows, std::vector<MatrixSpec>& matrices) {
    constexpr std::array<double, 5> kScales{1.0, 0.75, 0.5, 0.25, 0.0};
    bool reduced = false;
    const auto fold = [&](const std::vector<DownmixStep>& steps, std::vector<MatrixSpec>& chosen) {
        const bool wanted = !make_fold_matrices(steps, 1.0).empty();
        for (const double scale : kScales) {
            std::vector<MatrixSpec> candidate = make_fold_matrices(steps, scale);
            std::vector<Plane> trial = rows;
            for (auto it = candidate.rbegin(); it != candidate.rend(); ++it) {
                invert_matrix(*it, trial, quant);
            }
            const bool fits = std::all_of(
                candidate.begin(), candidate.end(),
                [&](const MatrixSpec& m) { return within_24_bits(trial[m.out_ch], shift); });
            if (fits) {
                rows = std::move(trial);
                chosen = std::move(candidate);
                reduced = reduced || (wanted && scale < 1.0);
                return;
            }
        }
    };
    std::vector<MatrixSpec> rear;
    std::vector<MatrixSpec> stereo;
    fold(plan.rear, rear);  // the decoder undoes the stereo steps first, so they are folded last
    fold(plan.stereo, stereo);
    matrices = std::move(stereo);
    matrices.insert(matrices.end(), rear.begin(), rear.end());
    return reduced;
}

// The bit cost, up to a constant, of coding `x` with an order 8 predictor: half the log of the
// prediction error power per sample, for comparing two ways of presenting the same channel.
[[nodiscard]] double prediction_cost(const Plane& x) {
    if (x.size() < 16) {
        return 0.0;
    }
    const std::vector<double> r = detail::autocorrelation(x, kMaxFirOrder);
    if (r[0] < 1.0) {
        return 0.0;
    }
    const detail::Predictors p = detail::levinson(r, kMaxFirOrder);
    const auto n = static_cast<double>(x.size());
    return 0.5 * n * std::log2(p.error[kMaxFirOrder] / n + 0.25);
}

struct PairMatrix {
    MatrixSpec spec;
    double saving = 0.0;  // bits
};

// A matrix that takes `source` out of `target` (out = target) if that makes the pair smaller by
// more than the matrix costs.
[[nodiscard]] std::optional<PairMatrix> try_pair(const std::vector<Plane>& rows, int source,
                                                 int target, int quant, double baseline) {
    const Plane& s = rows[static_cast<std::size_t>(source)];
    const Plane& t = rows[static_cast<std::size_t>(target)];
    double dot = 0.0;
    double power = 0.0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        dot += static_cast<double>(s[i]) * static_cast<double>(t[i]);
        power += static_cast<double>(s[i]) * static_cast<double>(s[i]);
    }
    if (power < 1.0) {
        return std::nullopt;
    }
    const int ideal = static_cast<int>(std::lround(dot / power * (1 << kMatrixFracBits)));
    const std::array<int, 5> candidates{ideal, ideal - 1, ideal + 1, 1 << kMatrixFracBits,
                                        1 << (kMatrixFracBits - 1)};
    const std::int64_t keep = ~((std::int64_t{1} << quant) - 1);
    constexpr int kLimit = (1 << (kMatrixFracBits + 1)) - 1;
    const double source_cost = prediction_cost(s);
    std::optional<PairMatrix> best;
    double best_cost = baseline;
    Plane trial(t.size());
    for (const int q : candidates) {
        if (q == 0 || q > kLimit || q < -kLimit - 1) {
            continue;
        }
        bool in_range = true;
        for (std::size_t i = 0; i < t.size(); ++i) {
            const std::int64_t folded = ((std::int64_t{q} * s[i]) >> kMatrixFracBits) & keep;
            const std::int64_t value = t[i] - folded;
            if (value > (std::int64_t{1} << 30) || value < -(std::int64_t{1} << 30)) {
                in_range = false;
                break;
            }
            trial[i] = static_cast<std::int32_t>(value);
        }
        if (!in_range) {
            continue;
        }
        const double cost = source_cost + prediction_cost(trial);
        if (cost < best_cost) {
            best_cost = cost;
            PairMatrix found;
            found.spec.out_ch = static_cast<std::uint8_t>(target);
            found.spec.frac_bits = kMatrixFracBits;
            found.spec.present[static_cast<std::size_t>(source)] = true;
            found.spec.coeff[static_cast<std::size_t>(source)] = q;
            found.spec.present[static_cast<std::size_t>(target)] = true;
            found.spec.coeff[static_cast<std::size_t>(target)] = 1 << kMatrixFracBits;
            found.saving = baseline - cost;
            best = found;
        }
    }
    constexpr double kMatrixOverheadBits = 64.0;
    if (best && best->saving > kMatrixOverheadBits) {
        return best;
    }
    return std::nullopt;
}

// --- prediction and residuals --------------------------------------------------------------

// The residual of `u` under `fir`, in units of 2^quant, with the first block unfiltered. False if
// a residual does not fit the 31 bits the block coder works in.
[[nodiscard]] bool compute_residual(const Plane& u, const FilterSpec& fir, int quant, Plane& out) {
    const std::size_t n = u.size();
    out.assign(n, 0);
    const std::int64_t keep = ~((std::int64_t{1} << quant) - 1);
    for (std::size_t t = 0; t < n; ++t) {
        std::int64_t prediction = 0;
        if (fir.order > 0 && t >= static_cast<std::size_t>(kFirstBlock)) {
            prediction = detail::fir_prediction(fir, u, t) & keep;
        }
        const std::int64_t e = std::int64_t{u[t]} - prediction;
        if (e > (std::int64_t{1} << 30) || e < -(std::int64_t{1} << 30)) {
            return false;
        }
        out[t] = static_cast<std::int32_t>(e >> quant);
    }
    return true;
}

[[nodiscard]] FilterSpec choose_fir(const Plane& u, int quant, int max_order, int nominal) {
    if (max_order <= 0 || u.size() <= static_cast<std::size_t>(2 * kFirstBlock)) {
        return {};
    }
    const std::vector<double> r = detail::autocorrelation(u, max_order);
    if (r[0] < 1.0) {
        return {};
    }
    const detail::Predictors predictors = detail::levinson(r, max_order);
    FilterSpec best;
    double best_cost = -1.0;
    Plane residual;
    for (int order = 0; order <= max_order; ++order) {
        FilterSpec candidate;
        if (order > 0) {
            candidate = detail::quantise_fir(
                std::span<const double>(predictors.coeff[static_cast<std::size_t>(order)].data(),
                                        static_cast<std::size_t>(order)));
        }
        if (!compute_residual(u, candidate, quant, residual)) {
            continue;
        }
        double cost = detail::filter_header_bits(candidate);
        for (std::size_t start = static_cast<std::size_t>(kFirstBlock); start < residual.size();
             start += static_cast<std::size_t>(nominal)) {
            const std::size_t size =
                std::min<std::size_t>(static_cast<std::size_t>(nominal), residual.size() - start);
            cost += detail::estimated_bits(
                std::span<const std::int32_t>(residual).subspan(start, size));
        }
        if (best_cost < 0.0 || cost < best_cost) {
            best_cost = cost;
            best = candidate;
        }
    }
    return best;
}

// --- one block, planned ---------------------------------------------------------------------

struct BlockPlan {
    std::size_t start = 0;
    int size = 0;
    bool has_header = false;
    BlockHeaderSpec header;
};

struct StageWork {
    StageSpec spec;
    // What the stage's program (the bed, or the object channels of substream 3) shares: the low
    // bits its samples leave clear (TH spec §8.2), the restart sync and whether the matrices send a
    // noise shift.
    int output_shift = 0;  // the largest of `shifts`
    int quant = 0;         // the largest of `quants`
    // Each row has its own output shift and quantiser step (TH spec §8.2), indexed by the row of
    // the program the stage belongs to (ERRATA.md entry 96).
    std::vector<int> shifts;
    std::vector<int> quants;
    std::uint16_t sync = kRestartSyncStandard;
    bool noise = false;
    std::uint32_t noise_seed = 0;      // the restart header's, which generator 1 starts from
    std::vector<MatrixSpec> matrices;  // in the order the decoder applies them
    // ch_assign of the stage: ch_assign[m] is the output channel matrix channel m becomes. Empty: the
    // identity, which every stage but the object stage of a general downmix writes.
    std::vector<std::uint8_t> ch_assign;
    // The matrix channel output channel `output` takes (the lossless check folds by it).
    [[nodiscard]] std::uint8_t matrix_channel_of_output(int output) const noexcept {
        if (ch_assign.empty()) {
            return static_cast<std::uint8_t>(output);
        }
        for (std::size_t m = 0; m < ch_assign.size(); ++m) {
            if (ch_assign[m] == output) {
                return static_cast<std::uint8_t>(m);
            }
        }
        return static_cast<std::uint8_t>(output);
    }
    // The object stage's matrices block by block (object_bed.hpp), and for each matrix with the
    // LSB bypass the bits it sends for every sample of the interval (ahead of the residuals).
    bool object_plan = false;
    detail::ObjectTimeline timeline;
    detail::ObjectBypass bypass;
    std::vector<Plane> coded;     // the rows this stage codes, before its matrices
    std::vector<Plane> outputs;   // the stage's output rows, in the 24 bit domain
    std::vector<FilterSpec> fir;  // per coded row
    std::vector<Plane> residual;  // per coded row, in units of 2^quant
    std::vector<BlockPlan> blocks;
    int max_lsbs = 0;
    int max_bits = 0;        // the restart header's bound on the output samples (TH spec §19.3)
    std::uint8_t check = 0;  // the fold of this interval's output
};

struct IntervalShape {
    int units = 0;
    int nominal = 0;
    [[nodiscard]] std::size_t samples() const noexcept {
        return static_cast<std::size_t>(units) * static_cast<std::size_t>(nominal);
    }
};

// The blocks of an interval: the first access unit is cut after 8 samples, the rest are whole.
[[nodiscard]] std::vector<std::pair<std::size_t, int>> block_bounds(const IntervalShape& shape) {
    std::vector<std::pair<std::size_t, int>> bounds;
    for (int au = 0; au < shape.units; ++au) {
        const auto start = static_cast<std::size_t>(au) * static_cast<std::size_t>(shape.nominal);
        if (au == 0) {
            bounds.emplace_back(start, kFirstBlock);
            bounds.emplace_back(start + kFirstBlock, shape.nominal - kFirstBlock);
        } else {
            bounds.emplace_back(start, shape.nominal);
        }
    }
    return bounds;
}

[[nodiscard]] std::size_t round_up_even(std::size_t value) noexcept {
    return value + (value & 1U);
}

}  // namespace

std::string_view to_string(EncodeErrorKind kind) noexcept {
    switch (kind) {
        case EncodeErrorKind::kInvalidConfig:
            return "invalid configuration";
        case EncodeErrorKind::kBadInput:
            return "bad input";
        case EncodeErrorKind::kUnsupported:
            return "unsupported";
        case EncodeErrorKind::kRateExceeded:
            return "rate exceeded";
        case EncodeErrorKind::kVerifyFailed:
            return "verification failed";
        case EncodeErrorKind::kInternal:
            return "internal error";
    }
    return "unknown";
}

std::uint32_t default_channel_assignment(int channels) noexcept {
    switch (channels) {
        case 1:
            return 0x2;  // C
        case 2:
            return 0x1;  // L R
        case 3:
            return 0x3;  // L R C
        case 4:
            return 0x9;  // L R Ls Rs
        case 5:
            return 0xB;  // L R C Ls Rs
        case 6:
            return 0xF;  // L R C LFE Ls Rs
        case 7:
            return 0x4B;  // L R C Ls Rs Lrs Rrs
        case 8:
            return 0x4F;  // L R C LFE Ls Rs Lrs Rrs
        default:
            return 0;
    }
}

namespace {

// The rate of the budget model: the bitrate the caller chose, held to the declared peak rate.
[[nodiscard]] std::uint64_t budget_rate_of(const EncoderConfig& config) noexcept {
    const std::uint64_t peak = declared_peak_rate_bps(config.peak_data_rate_bps, config.sample_rate);
    const std::uint64_t chosen = config.rate_control.target_bitrate_bps;
    return chosen == 0 ? peak : std::min<std::uint64_t>(chosen, peak);
}

}  // namespace
// A written access unit whose input timing is not set yet: it waits for the units after it, whose
// sizes decide how early it has to start to arrive (see Encoder::Impl::schedule).
struct HeldUnit {
    EncodedAccessUnit unit;
    std::optional<MajorSync> major_sync;
    std::array<SubstreamEntry, kMaxSubstreams> entries{};
    std::size_t total = 0;         // bytes of the unit
    std::size_t substreams = 0;    // the entries of its directory (an Atmos stream has one more)
    std::size_t prefix_bytes = 0;  // bytes of its prefix, which carries the input timing
    std::int64_t decode_time = 0;  // the sample the unit's first sample is decoded at
    std::int64_t need = 0;         // samples of channel time the unit takes at the peak data rate
};

struct Encoder::Impl {
    explicit Impl(const EncoderConfig& configuration)
        : config(configuration),
          assignment(configuration.channel_assignment != 0
                         ? configuration.channel_assignment
                         : default_channel_assignment(configuration.channels)),
          layout(channels_of_assignment(assignment)),
          ratebits(ratebits_of(configuration.sample_rate)),
          nominal(nominal_samples_per_access_unit(ratebits)),
          interval_units(configuration.restart_interval_units),
          stages(stages_of(configuration, ratebits, assignment)),
          cadence{configuration.restart_interval_units, configuration.major_sync_interval_units},
          peak_model(configuration.sample_rate, nominal,
                     declared_peak_rate_bps(configuration.peak_data_rate_bps,
                                            configuration.sample_rate)),
          budget_model(configuration.sample_rate, nominal, budget_rate_of(configuration)) {
        previous_check.assign(stages.size() + (config.object_channels > 0 ? 1U : 0U), 0);
        // One restart interval of input is what the encoder holds before it writes anything: take
        // the room once, so that a caller giving it an access unit a call allocates nothing
        // after this and the buffer is not a figure that grows over a stream's first interval.
        pending.reserve(interval_frames() * static_cast<std::size_t>(frame_width()));
        if (config.downmix == DownmixMode::kStandard && config.channels > 2) {
            downmix_plan = make_downmix_plan(layout, stages, config.downmix_gains);
        }
        if (!config.object_downmix.empty()) {
            auto built = detail::build_downmix_chain(config.object_downmix, config.object_channels,
                                                     config.object_noise_shift,
                                                     config.object_downmix_scaling);
            if (built) {
                downmix_chain = std::move(*built);
            }
        }
        if (config.verify) {
            DecoderConfig decoder_config;
            decoder_config.presentation = Presentation::kBest;
            decoder_config.strictness = Strictness::kStrict;
            verifier = std::make_unique<Decoder>(decoder_config);
            if (config.object_channels > 0) {
                decoder_config.presentation = Presentation::kAll;
                object_verifier = std::make_unique<Decoder>(decoder_config);
            }
        }
    }

    FlatConfig config;
    std::uint32_t assignment;
    std::vector<Channel> layout;
    unsigned ratebits;
    int nominal;
    int interval_units;
    std::vector<StageSpec> stages;
    DownmixPlan downmix_plan;
    LayoutCadence cadence;
    // The arrival model at the declared peak data rate, and at the bitrate the caller chose (the
    // same model when none was chosen), TH spec §3.4 and §18 (libs/truehd/ratectl.hpp).
    RateModel peak_model;
    RateModel budget_model;

    std::vector<std::int32_t> pending;  // interleaved, in the 24 bit domain
    std::size_t pending_start = 0;      // index of the first unread value
    std::uint64_t unit_index = 0;       // access units written in this stream
    std::uint64_t sample_position = 0;  // samples per channel written in this stream
    std::uint64_t interval_index = 0;   // restart intervals written in this stream
    std::vector<std::uint8_t> previous_check;
    std::vector<HeldUnit> held;  // written, waiting for the next interval's sizes
    // When the last released unit finishes arriving; far in the past before the first.
    std::int64_t last_arrival_end = std::numeric_limits<std::int64_t>::min() / 4;
    EncoderStats stats;
    std::vector<IntervalRate> interval_log;
    std::unique_ptr<Decoder> verifier;
    std::unique_ptr<Decoder> object_verifier;  // Presentation::kAll, for substream 3
    std::optional<detail::DownmixChain> downmix_chain;  // AtmosConfig::object_downmix

    // The values in a frame of the PCM the caller gives: the bed, then the object channels (the
    // object channels alone when the bed is made from them, ObjectLayout::kBedMatrices).
    [[nodiscard]] bool bed_matrices() const noexcept {
        return config.object_channels > 0 && config.object_layout == ObjectLayout::kBedMatrices;
    }
    [[nodiscard]] int frame_width() const noexcept {
        return bed_matrices() ? config.object_channels : config.channels + config.object_channels;
    }
    [[nodiscard]] std::size_t pending_frames() const noexcept {
        return (pending.size() - pending_start) / static_cast<std::size_t>(frame_width());
    }
    [[nodiscard]] std::size_t interval_frames() const noexcept {
        return static_cast<std::size_t>(interval_units) * static_cast<std::size_t>(nominal);
    }

    // What one try at an interval learned (the rate loop in process_interval()).
    struct IntervalAttempt {
        bool retry_possible = false;  // giving up more bits of the objects could still help
        int dropped_bits = 0;         // the low bits the objects gave up, over what they had clear
    };

    [[nodiscard]] std::expected<std::vector<HeldUnit>, EncodeError> process_interval(
        std::size_t valid_frames, int units);
    [[nodiscard]] std::expected<std::vector<HeldUnit>, EncodeError> code_interval(
        std::size_t valid_frames, int units, int drop_bits, IntervalAttempt& attempt);
    // Sets the input timing of the held units and releases the ones that are settled: all of them
    // at the end of the stream, otherwise those written before `fresh`.
    [[nodiscard]] std::expected<std::vector<EncodedAccessUnit>, EncodeError> schedule(
        std::vector<HeldUnit> fresh, bool final);
    [[nodiscard]] MajorSync make_major_sync() const;
    void make_mlp_fields(MajorSync& sync) const;
    void reset_stream();
};

std::string_view Encoder::refusal_reason(const EncoderConfig& given) {
    const FlatConfig config(given);
    if (!is_sample_rate(config.sample_rate)) {
        return "the sample rate is not 44.1, 48, 88.2, 96, 176.4 or 192 kHz (TH spec §1.4)";
    }
    if (config.channels < 1 || config.channels > 8) {
        return "1 to 8 channels are written";
    }
    if (config.object_channels < 0 || config.object_channels > kMaxChannels) {
        return "object_channels must be 0..16 (TH spec §15.3)";
    }
    if (config.object_channels > 0) {
        if (config.channels != 8) {
            return "an Atmos stream carries a 7.1 bed: channels must be 8 (TH spec §20.2)";
        }
        // Substream 3 is legal at 48, 96 and 192 kHz (spec-answers A3, which supersedes the
        // 48 kHz rule of §15.2); no 44.1 kHz family rate carries it. The ramp step, rate model,
        // OAMD cadence and the fine-sum width at 96 and 192 kHz are PROVISIONAL: see
        // libs/truehd/notes/feature-truehd-atmos-96-192.md.
        if (config.sample_rate != 48000 && config.sample_rate != 96000 &&
            config.sample_rate != 192000) {
            return "Atmos is written at 48, 96 or 192 kHz only (TH spec §15.2, spec-answers A3)";
        }
        if (const std::string_view field = extra_channel_meaning_problem(config.object_meaning);
            !field.empty()) {
            return field;
        }
        if (config.object_layout == ObjectLayout::kBedMatrices) {
            if (config.object_channels <= detail::kBedChannels) {
                return "ObjectLayout::kBedMatrices needs 9 to 16 object channels: substream 3 "
                       "codes the channels above the 7.1 bed";
            }
            if (config.downmix != DownmixMode::kNone) {
                return "ObjectLayout::kBedMatrices is written without the downmix presentations: "
                       "the object matrices read the bed's coded rows";
            }
            if (config.object_noise_shift < 0 || config.object_noise_shift > 15) {
                return "object_noise_shift must be 0..15 (a 4 bit field)";
            }
            if (config.object_bypass_bits < 1 || config.object_bypass_bits > 3) {
                return "object_bypass_bits must be 1..3 (the 2 bits of field_2b)";
            }
            if (config.object_update_units < 1) {
                return "object_update_units must be at least 1";
            }
            if (config.object_extension != ObjectExtension::kNone &&
                config.object_update_units != 1) {
                return "the object slopes need an update at every unit: object_update_units 1";
            }
            for (const ObjectPath& path : config.object_paths) {
                if (const std::string_view problem =
                        detail::object_path_problem(path, config.object_channels);
                    !problem.empty()) {
                    return problem;
                }
            }
        }
    }
    if (!config.object_downmix.empty()) {
        if (config.object_channels == 0 || config.object_layout != ObjectLayout::kBedMatrices) {
            return "object_downmix needs object_channels and ObjectLayout::kBedMatrices";
        }
        if (!config.object_paths.empty() || config.object_extension != ObjectExtension::kNone ||
            config.object_lsb_bypass || config.object_split_mixes ||
            config.object_drop_idle_matrices || config.object_update_units != 1) {
            return "object_downmix replaces the render: it takes no object_paths, slopes, LSB "
                   "bypass, split mixes or update interval";
        }
        const auto chain = detail::build_downmix_chain(config.object_downmix, config.object_channels,
                                                       config.object_noise_shift,
                                                       config.object_downmix_scaling);
        if (!chain) {
            return chain.error();
        }
    }
    if (config.bits != 16 && config.bits != 20 && config.bits != 24) {
        return "bits must be 16, 20 or 24 (TH spec §1.4)";
    }
    if (config.channel_assignment != 0 &&
        channel_count_of_assignment(config.channel_assignment) != config.channels) {
        return "channel_assignment names a different number of channels";
    }
    if (config.channel_assignment >= (1U << kChannelAssignmentBits)) {
        return "channel_assignment is wider than 13 bits (TH spec §13.1)";
    }
    if (const std::string_view problem = layout_cadence_problem(
            LayoutCadence{config.restart_interval_units, config.major_sync_interval_units});
        !problem.empty()) {
        return problem;
    }
    if (config.rate_control.target_bitrate_bps != 0 &&
        config.rate_control.target_bitrate_bps < 1'000'000) {
        return "rate_control.target_bitrate_bps below 1 Mbps";
    }
    if (config.object_max_shape_bits < 0 || config.object_max_shape_bits > kMaxShapeBits) {
        return "object_max_shape_bits must be 0..16";
    }
    if (config.object_rate_mode == RateMode::kShape && config.object_channels == 0) {
        return "RateMode::kShape gives up bits of the object channels: it needs object_channels";
    }
    if (config.max_fir_order < 0 || config.max_fir_order > kMaxFirOrder) {
        return "max_fir_order must be 0..8 (TH spec §9.3)";
    }
    if (config.peak_data_rate_bps < 1'000'000) {
        return "peak_data_rate_bps below 1 Mbps";
    }
    if (config.stereo_mode > 3) {
        return "stereo_mode must be 0..3 (TH spec §5.4)";
    }
    if (const std::string_view field = channel_meaning_problem(config.channel_meaning);
        !field.empty()) {
        return field;
    }
    if (config.channel_meaning.extra_present) {
        return "channel_meaning.extra_present is set by object_channels, not by the caller";
    }
    if (config.kind == StreamKind::kMlp) {
        if (const std::string_view problem = mlp_problem(config); !problem.empty()) {
            return problem;
        }
    }
    if (config.downmix == DownmixMode::kStandard) {
        for (const double gain :
             {config.downmix_gains.centre, config.downmix_gains.surround, config.downmix_gains.lfe,
              config.downmix_gains.rear_to_surround}) {
            if (!(gain >= 0.0 && gain <= 1.99)) {
                return "downmix gains must be between 0 and 1.99";
            }
        }
    }
    const unsigned bits = ratebits_of(config.sample_rate);
    // The 6 channel limit is not applied to an Atmos stream, whose 7.1 bed is mandatory (TH spec
    // §20.2): its 8 channel bed at 192 kHz is outside §9.6 and §21.6 as this encoder reads them,
    // and the Dolby Reference Player plays it. PROVISIONAL (feature-truehd-atmos-96-192.md).
    if (rate_factor(bits) >= 2 && config.channels > 6 && config.object_channels == 0) {
        return "at 176.4 and 192 kHz at most 6 channels are written (TH spec §9.6, §21.6)";
    }
    if (config.downmix == DownmixMode::kStandard && config.channels > 2) {
        const std::uint32_t used = config.channel_assignment != 0
                                       ? config.channel_assignment
                                       : default_channel_assignment(config.channels);
        return downmix_problem(channels_of_assignment(used),
                               stage_layout(config.channels, bits, used));
    }
    return {};
}

std::expected<Encoder, EncodeError> Encoder::create(const EncoderConfig& config) {
    if (const std::string_view reason = refusal_reason(config); !reason.empty()) {
        return std::unexpected(make_error(EncodeErrorKind::kInvalidConfig, reason));
    }
    return Encoder(std::make_unique<Impl>(config));
}

Encoder::Encoder(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Encoder::Encoder(Encoder&&) noexcept = default;
Encoder& Encoder::operator=(Encoder&&) noexcept = default;
Encoder::~Encoder() = default;

const EncoderStats& Encoder::stats() const noexcept {
    return impl_->stats;
}

std::span<const IntervalRate> Encoder::interval_rates() const noexcept {
    return impl_->interval_log;
}

int Encoder::samples_per_access_unit() const noexcept {
    return impl_->nominal;
}

int Encoder::substreams() const noexcept {
    return static_cast<int>(impl_->stages.size()) + (impl_->config.object_channels > 0 ? 1 : 0);
}

void Encoder::Impl::reset_stream() {
    unit_index = 0;
    sample_position = 0;
    interval_index = 0;
    std::fill(previous_check.begin(), previous_check.end(), std::uint8_t{0});
    peak_model.reset();
    budget_model.reset();
    held.clear();
    last_arrival_end = std::numeric_limits<std::int64_t>::min() / 4;
    if (verifier) {
        verifier->reset();
    }
    if (object_verifier) {
        object_verifier->reset();
    }
}

// The fields of an MLP major sync that are not a TrueHD one's (TH spec §5.2). The flags,
// substream_info and the 8 bytes after it have no description in the specification: they are what
// FFmpeg's MLP streams have for the same rate, word length and channels (ERRATA.md entry 103).
void Encoder::Impl::make_mlp_fields(MajorSync& sync) const {
    const MlpArrangement& entry = *mlp_arrangement_of(assignment);  // create() checked it
    const unsigned word = mlp_word_code(config.bits);
    constexpr std::uint32_t kNoGroup2 = 0x0F0F'0000U;
    sync.format_info = (std::uint32_t{word} << 28U) | (std::uint32_t{ratebits} << 20U) | kNoGroup2 |
                       entry.arrangement;
    sync.flags = kMajorSyncFlagsMlp;
    const bool quad_rate = rate_factor(ratebits) >= 2;
    // 9, 13 and 17 at 44.1, 88.2 and 176.4 kHz; 10, 14 and 18 at 48, 96 and 192.
    const unsigned rate_code = ((ratebits & 8U) != 0 ? 9U : 10U) + 4U * (ratebits & 7U);
    sync.substream_info =
        static_cast<std::uint8_t>(0x04U | (quad_rate ? 2U : 0U) | (config.channels <= 2 ? 1U : 0U));
    sync.channel_meaning_bytes = {static_cast<std::uint8_t>((rate_code << 3U) | 4U | word),
                                  static_cast<std::uint8_t>((1U << config.channels) - 1U),
                                  0,
                                  0,
                                  0x80,
                                  0x80,
                                  0,
                                  entry.last_byte};
    sync.size_bytes = kMajorSyncBaseBytes;
}

MajorSync Encoder::Impl::make_major_sync() const {
    MajorSync sync;
    sync.kind = config.kind;
    // TH spec §5.1. FFmpeg's streams put the same channel assignment in the six channel field (as
    // far as 6 channels fit) and in the eight channel field; the modifiers are 0 except that a
    // mono stream has 3 in all three ("not used") and a stereo one the 2 channel mode.
    const int channels = config.channels;
    std::uint32_t six = assignment;
    if (channels > 6) {
        six = assignment & 0xFU;
    }
    unsigned two_mod = 0;
    unsigned six_mod = 0;
    unsigned eight_mod = 0;
    if (channels == 1) {
        two_mod = six_mod = eight_mod = 3;
    } else if (channels == 2) {
        two_mod = six_mod = eight_mod = config.stereo_mode;
    } else {
        two_mod = config.stereo_mode;
    }
    sync.format_info = (ratebits << 28U) | (two_mod << 22U) | (six_mod << 20U) |
                       ((six & 0x1FU) << 15U) | (eight_mod << 13U) | (assignment & 0x1FFFU);
    sync.signature = kSignature;
    sync.is_vbr = true;
    // TH spec §4.4 says raw * 200 * a rate factor; FFmpeg's streams hold 3199 at 48 kHz, 1599 at
    // 96, 799 at 192 and 3482 at 44.1: raw * rate / 16 is 9.6 Mbps in all four (ERRATA.md entry
    // 30). Provisional, owner to confirm.
    const std::uint64_t raw = std::min<std::uint64_t>(
        0x7FFF, (std::uint64_t{config.peak_data_rate_bps} * 16U) / config.sample_rate);
    sync.peak_data_rate = static_cast<std::uint16_t>(raw);
    sync.num_substreams = static_cast<std::uint8_t>(stages.size());
    sync.extended_substream_info = 0;
    if (config.kind == StreamKind::kMlp) {
        make_mlp_fields(sync);
        return sync;
    }
    // TH spec §6.4's bit table does not fit the streams (ERRATA.md entry 17): 0x14 with one
    // substream, 0x3C with two, 0x7C with three (Dolby's own 2, 6 and 8 channel streams; the Dolby
    // Reference Player refuses the 8 channel presentation of a three substream stream that has
    // 0x3C, ERRATA.md entry 98) and 0xFC with four.
    sync.substream_info = stages.size() == 1 ? 0x14 : stages.size() == 2 ? 0x3C : 0x7C;
    sync.channel_meaning = config.channel_meaning;
    if (config.object_channels > 0) {
        // TH spec §4.1.1: an Atmos stream carries exactly 0x1000; the Dolby decoder offers the
        // 16-channel presentation for no other value.
        sync.flags = kMajorSyncFlagsAtmos;
        // The fourth substream (ERRATA.md entry 63). The owner's discs have 0xFC in substream_info
        // for four substreams (entry 17) and 3 in extended_substream_info, which §4.5 lists as 0, 1
        // and 2 (question 46); the extension is the 16-channel fields of §14.2.
        sync.num_substreams = static_cast<std::uint8_t>(stages.size() + 1);
        sync.extended_substream_info = 3;
        sync.substream_info = 0xFC;
        sync.channel_meaning.extra_present = true;
        ExtraChannelMeaning extra = config.object_meaning;
        extra.sixteench_channel_count = static_cast<std::uint8_t>(
            config.object_channels - (extra.dyn_object_only && extra.lfe_present ? 1 : 0));
        sync.extra = extra;
    }
    sync.size_bytes = kMajorSyncBaseBytes;
    return sync;
}

std::expected<std::vector<EncodedAccessUnit>, EncodeError> Encoder::encode(
    std::span<const std::int32_t> pcm) {
    Impl& impl = *impl_;
    const auto channels = static_cast<std::size_t>(impl.frame_width());
    if (pcm.size() % channels != 0) {
        return std::unexpected(
            make_error(EncodeErrorKind::kBadInput, "the PCM is not a whole number of frames"));
    }
    const int bits = impl.config.bits;
    const std::int32_t lowest = -(std::int32_t{1} << (bits - 1));
    const std::int32_t highest = (std::int32_t{1} << (bits - 1)) - 1;
    const int up = 24 - bits;
    // The whole call is checked before any of it is kept, so that a refused call leaves the
    // encoder as it was.
    for (const std::int32_t sample : pcm) {
        if (sample < lowest || sample > highest) {
            return std::unexpected(
                make_error(EncodeErrorKind::kBadInput,
                           "a sample is outside the range of EncoderConfig::bits"));
        }
    }
    // Geometric growth, not an exact reserve on every call: libstdc++ reserves exactly what it is
    // asked for, so a caller that gives less than an interval a call (one access unit at a time, as
    // a live caller does) would copy the whole of the pending input 128 times an interval, which
    // measured 7.5 times the time of one call with the lot (tests/performance, truehd_51_encode).
    if (const std::size_t needed = impl.pending.size() + pcm.size();
        needed > impl.pending.capacity()) {
        impl.pending.reserve(std::max(needed, 2 * impl.pending.capacity()));
    }
    for (const std::int32_t sample : pcm) {
        impl.pending.push_back(static_cast<std::int32_t>(static_cast<std::uint32_t>(sample) << up));
    }
    impl.stats.input_samples += pcm.size() / channels;

    std::vector<EncodedAccessUnit> out;
    while (impl.pending_frames() >= impl.interval_frames()) {
        auto fresh = impl.process_interval(impl.interval_frames(), impl.interval_units);
        if (!fresh) {
            return std::unexpected(fresh.error());
        }
        impl.pending_start += impl.interval_frames() * channels;
        auto settled = impl.schedule(std::move(*fresh), false);
        if (!settled) {
            return std::unexpected(settled.error());
        }
        for (EncodedAccessUnit& unit : *settled) {
            out.push_back(std::move(unit));
        }
    }
    // What the intervals just written consumed leaves with them: the input held is then never more
    // than the interval being filled, where it used to keep up to a mebibyte of PCM it had coded.
    if (impl.pending_start > 0) {
        impl.pending.erase(impl.pending.begin(),
                           impl.pending.begin() + static_cast<std::ptrdiff_t>(impl.pending_start));
        impl.pending_start = 0;
    }
    return out;
}

std::expected<std::vector<EncodedAccessUnit>, EncodeError> Encoder::flush() {
    Impl& impl = *impl_;
    std::vector<HeldUnit> fresh;
    const std::size_t frames = impl.pending_frames();
    if (frames > 0) {
        const int units = static_cast<int>((frames + static_cast<std::size_t>(impl.nominal) - 1) /
                                           static_cast<std::size_t>(impl.nominal));
        auto encoded = impl.process_interval(frames, units);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        fresh = std::move(*encoded);
    }
    auto settled = impl.schedule(std::move(fresh), true);
    if (!settled) {
        return std::unexpected(settled.error());
    }
    std::vector<EncodedAccessUnit> out = std::move(*settled);
    impl.pending.clear();
    impl.pending_start = 0;
    impl.reset_stream();
    return out;
}

// The input timing of an access unit is when it starts to arrive over the channel, which carries

// the stream at no more than its peak data rate and is decoded `lead` samples later: the unit has

// to have arrived by its decode time (the lead is at least the channel time it takes, `need`), it

// starts no sooner than one unit ahead of it unless it takes longer than that (the lead is at least

// one unit: a Dolby encoder's units are stamped `max(one unit, need)` ahead, ERRATA.md entry 98),

// and no earlier than 75 ms ahead (TH spec §3.4, §18.1). A unit that needs more than one unit of

// channel time therefore starts earlier, and so do the units before it that the channel would still

// be busy with: the starts are found from the end backwards, over the units written and not yet

// released, so a burst is met by the quiet units before it and not by the ones after. A unit is

// released when the 75 ms after it are written: a unit further on cannot move it, for it would

// have to start more than 75 ms ahead.

std::expected<std::vector<EncodedAccessUnit>, EncodeError> Encoder::Impl::schedule(

    std::vector<HeldUnit> fresh, bool final) {

    for (HeldUnit& unit : fresh) {

        held.push_back(std::move(unit));

    }

    const std::int64_t latency_limit =

        static_cast<std::int64_t>(config.sample_rate) * kRateLatencyMs / 1000;

    const std::size_t count = held.size();

    const auto lookahead = static_cast<std::size_t>((latency_limit + nominal - 1) / nominal);

    const std::size_t settled = final ? count : (count > lookahead ? count - lookahead : 0);

    std::vector<std::int64_t> start(count);

    for (std::size_t i = count; i-- > 0;) {

        const std::int64_t deadline = i + 1 < count ? start[i + 1] : held[i].decode_time;

        start[i] = std::min<std::int64_t>(held[i].decode_time - nominal, deadline - held[i].need);

    }

    // Forward again: nothing starts before the unit released last has arrived.

    std::int64_t channel_free = last_arrival_end;

    bool late = false;

    for (std::size_t i = 0; i < count; ++i) {

        start[i] = std::max(start[i], channel_free);

        channel_free = start[i] + held[i].need;

        if (i < settled && (channel_free > held[i].decode_time ||

                            held[i].decode_time - start[i] > latency_limit)) {

            late = true;

        }

    }

    if (late) {

        ++stats.rate_violations;

        if (!config.allow_rate_violations) {

            return std::unexpected(make_error(

                EncodeErrorKind::kRateExceeded,

                "the stream cannot be sent within the peak data rate and 75 ms (TH spec §18)"));

        }

    }

    std::vector<EncodedAccessUnit> out;

    out.reserve(settled);

    for (std::size_t i = 0; i < settled; ++i) {

        HeldUnit& h = held[i];

        const auto input_timing =

            static_cast<std::uint16_t>(static_cast<std::uint64_t>(start[i]) & 0xFFFFU);

        auto prefix = write_access_unit_prefix(

            h.major_sync, std::span<const SubstreamEntry>(h.entries.data(), h.substreams),

            input_timing, h.total);

        if (!prefix || prefix->size() != h.prefix_bytes) {

            return std::unexpected(

                make_error(EncodeErrorKind::kInternal, "the access unit prefix does not write"));

        }

        std::copy(prefix->begin(), prefix->end(), h.unit.bytes.begin());

        last_arrival_end = start[i] + h.need;

        out.push_back(std::move(h.unit));

    }

    held.erase(held.begin(), held.begin() + static_cast<std::ptrdiff_t>(settled));

    return out;

}




// Rate control (libs/truehd/ratectl.hpp). The interval is coded as it is; if some unit of it would

// arrive late under the declared peak rate or the chosen bitrate, and RateMode::kShape allows it, the

// object channels give up one more low bit and the interval is coded again, until it fits or there is

// nothing left to give. The stream's state (the counters, the arrival models, the clock) goes back to

// what it was before each try, so that a try that is thrown away leaves nothing behind.

std::expected<std::vector<HeldUnit>, EncodeError> Encoder::Impl::process_interval(
    std::size_t valid_frames, int units) {
    for (int drop = 0;; ++drop) {
        const EncoderStats saved_stats = stats;
        const std::uint64_t saved_unit = unit_index;
        const std::uint64_t saved_sample = sample_position;
        const RateModel saved_peak = peak_model;
        const RateModel saved_budget = budget_model;
        IntervalAttempt attempt;
        auto coded = code_interval(valid_frames, units, drop, attempt);
        if (coded) {
            if (drop > 0) {
                ++stats.shaped_intervals;
                stats.max_shape_bits = std::max(stats.max_shape_bits, attempt.dropped_bits);
            }
            return coded;
        }
        if (coded.error().kind != EncodeErrorKind::kRateExceeded || !attempt.retry_possible) {
            return std::unexpected(coded.error());
        }
        stats = saved_stats;
        unit_index = saved_unit;
        sample_position = saved_sample;
        peak_model = saved_peak;
        budget_model = saved_budget;
        ++stats.shape_retries;
    }
}

std::expected<std::vector<HeldUnit>, EncodeError> Encoder::Impl::code_interval(
    std::size_t valid_frames, int units, int drop_bits, IntervalAttempt& attempt) {
    const int channels = config.channels;
    const int objects = config.object_channels;
    const auto width = static_cast<std::size_t>(frame_width());
    const bool bed_chain = bed_matrices();
    IntervalShape shape;
    shape.units = units;
    shape.nominal = nominal;
    const std::size_t n = shape.samples();
    const int padding = static_cast<int>(n - valid_frames);
    // The end-of-stream marker counts the padding. An MLP stream has none, so its last unit keeps
    // the zero samples (ERRATA.md entries 14 and 103).
    const bool marked_padding = padding > 0 && config.kind != StreamKind::kMlp;

    // The planes of the input, one per channel: the bed's first, then the objects' (TH spec §15).
    // When the bed is made from the objects the caller gives the objects alone and the bed's planes
    // are filled in below.
    std::vector<Plane> input(static_cast<std::size_t>(channels + objects), Plane(n, 0));
    const std::size_t first_given = bed_chain ? static_cast<std::size_t>(channels) : 0;
    for (std::size_t t = 0; t < valid_frames; ++t) {
        for (std::size_t c = 0; c < width; ++c) {
            input[first_given + c][t] = pending[pending_start + t * width + c];
        }
    }
    // Rate control's one lever: the object channels give up `drop_bits` low bits (ratectl_shape.hpp).
    // Whether another bit could still shrink them is what lets the caller try again.
    if (config.object_rate_mode == RateMode::kShape && objects > 0) {
        const std::span<Plane> object_planes(input.data() + channels,
                                             static_cast<std::size_t>(objects));
        const int limit = bed_chain && config.object_lsb_bypass
                              ? kMaxOutputShift
                              : kMaxOutputShift + kMaxQuantStep;
        const int clear = detail::common_zero_bits(object_planes);
        if (drop_bits > 0) {
            const int step = detail::shape_planes(object_planes, drop_bits, limit);
            attempt.dropped_bits = step - clear;
        }
        attempt.retry_possible = clear < 24 && drop_bits < config.object_max_shape_bits &&
                                 clear + drop_bits < limit;
    }
    const std::size_t stage_count = stages.size() + (objects > 0 ? 1U : 0U);
    std::vector<StageWork> work;
    work.reserve(stage_count);

    // --- one program's rows: the output shift and quantiser step found, the matrices, the rows
    // each stage codes. The bed is the program of substreams 0 to 2 and the object channels of an
    // Atmos stream are the program of substream 3, which has the channels to itself (TH spec
    // §15.3).
    struct Program {
        std::size_t first_channel = 0;
        int channels = 0;
        const std::vector<StageSpec>* stages = nullptr;
        const std::vector<Channel>* layout = nullptr;
        const DownmixPlan* downmix = nullptr;
        bool pairs = false;
        bool atmos = false;
        // The low bits every sample leaves clear, when the caller knows them (-1: found here).
        int zero_bits = -1;
    };
    const std::vector<StageSpec> object_stages{StageSpec{0, objects - 1}};
    const std::vector<Channel> no_layout;
    const DownmixPlan no_downmix;
    // The bed rows of a general downmix that the lower substreams change after decoding them. A row
    // that is exactly zero: the chain leaves the object in the row (TH spec 10.2.1d) and one matrix
    // with no coefficients in each substream that decodes the row sets it to 0. A row coded above
    // its downmix gain (ObjectDownmixScaling::kBedSubstreams): the matrix has the scale as the
    // row's own coefficient. The matrices of a substream do not reach the rows the object substream
    // reads.
    std::vector<int> bed_zero_rows;
    std::vector<MatrixSpec> zero_matrices;
    if (bed_chain && downmix_chain) {
        zero_matrices = downmix_chain->bed_matrices;
        for (const MatrixSpec& matrix : zero_matrices) {
            bed_zero_rows.push_back(matrix.out_ch);
        }
    }
    const auto prepare = [&](const Program& program) -> std::expected<void, EncodeError> {
        const auto count = static_cast<std::size_t>(program.channels);
        // The rows, planar, with the output shift and quantiser step found. The low bits every
        // sample leaves clear are sent as the output shift (at most 7: the field is 4 bits signed)
        // and the quantiser step (TH spec §8.2). FFmpeg's stream of a 16 bit source has shift 7 and
        // step 1.
        std::vector<Plane> original(
            input.begin() + static_cast<std::ptrdiff_t>(program.first_channel),
            input.begin() + static_cast<std::ptrdiff_t>(program.first_channel + count));
        std::uint32_t seen = 0;
        for (const Plane& plane : original) {
            for (const std::int32_t v : plane) {
                seen |= static_cast<std::uint32_t>(v);
            }
        }
        const int zero_bits =
            program.zero_bits >= 0
                ? program.zero_bits
                : (seen == 0 ? 0
                             : std::min(std::countr_zero(seen), kMaxOutputShift + kMaxQuantStep));
        // Each channel has its own output shift and quantiser step (TH spec §8.2): a 5.1 programme
        // whose front and surround channels come from 16 bit sources and whose centre and LFE do
        // not sends the low 8 bits of four channels for nothing if one step serves all six. The
        // downmix presentations fold channels into each other with one step, so they keep the
        // common one, and so does a program whose caller knows the bits (the object matrices).
        std::vector<int> shifts(count);
        std::vector<int> quants(count);
        for (std::size_t c = 0; c < count; ++c) {
            int bits = zero_bits;
            if (!program.downmix->active && program.zero_bits < 0) {
                std::uint32_t used = 0;
                for (const std::int32_t v : original[c]) {
                    used |= static_cast<std::uint32_t>(v);
                }
                bits = used == 0
                           ? zero_bits
                           : std::min(std::countr_zero(used), kMaxOutputShift + kMaxQuantStep);
            }
            shifts[c] = std::min(bits, kMaxOutputShift);
            quants[c] = bits - shifts[c];
        }
        int output_shift = 0;
        int quant_most = 0;
        for (std::size_t c = 0; c < count; ++c) {
            output_shift = std::max(output_shift, shifts[c]);
            quant_most = std::max(quant_most, quants[c]);
        }
        std::vector<Plane> rows = original;
        for (std::size_t c = 0; c < count; ++c) {
            if (shifts[c] > 0) {
                for (std::int32_t& v : rows[c]) {
                    v >>= shifts[c];
                }
            }
        }

        // Matrices, then the rows each stage codes. FFmpeg's decoder gives a later substream the
        // rows an earlier one decoded as they were before that earlier substream's matrices
        // (ERRATA.md entry 34): a matrix of substream 0 shapes substream 0's own output and is
        // invisible to substream 1. So a pair decorrelated by a matrix has the matrix in every
        // substream that decodes both its rows, and each substream's own decode (a 2 channel decode
        // reads substream 0 alone) still gets the source channels.
        std::vector<Plane> coded_rows =
            rows;  // becomes the rows as they are coded, before matrices
        std::vector<MatrixSpec> fold_matrices;
        if (program.downmix->active &&
            fold_downmix(*program.downmix, quants[0], output_shift, coded_rows, fold_matrices)) {
            ++stats.downmix_reduced_intervals;
        }
        std::vector<MatrixSpec> pair_matrices;
        const std::vector<Channel>& names = *program.layout;
        if (config.matrix_search && program.pairs) {
            for (const StageSpec& stage : *program.stages) {
                for (int a = stage.first_row; a < stage.last_row; ++a) {
                    if (static_cast<std::size_t>(a + 1) >= names.size() ||
                        !is_pair(names[static_cast<std::size_t>(a)],
                                 names[static_cast<std::size_t>(a + 1)])) {
                        continue;
                    }
                    if (shifts[static_cast<std::size_t>(a)] !=
                            shifts[static_cast<std::size_t>(a + 1)] ||
                        quants[static_cast<std::size_t>(a)] !=
                            quants[static_cast<std::size_t>(a + 1)]) {
                        continue;
                    }
                    const int quant = quants[static_cast<std::size_t>(a)];
                    const double baseline =
                        prediction_cost(coded_rows[static_cast<std::size_t>(a)]) +
                        prediction_cost(coded_rows[static_cast<std::size_t>(a + 1)]);
                    const auto forward = try_pair(coded_rows, a, a + 1, quant, baseline);
                    const auto backward = try_pair(coded_rows, a + 1, a, quant, baseline);
                    const std::optional<PairMatrix>* chosen = nullptr;
                    if (forward && (!backward || forward->saving >= backward->saving)) {
                        chosen = &forward;
                    } else if (backward) {
                        chosen = &backward;
                    }
                    if (chosen != nullptr) {
                        invert_matrix((*chosen)->spec, coded_rows, quant);
                        pair_matrices.push_back((*chosen)->spec);
                    }
                }
            }
        }
        for (std::size_t s = 0; s < program.stages->size(); ++s) {
            work.emplace_back();
            StageWork& stage = work.back();
            stage.spec = (*program.stages)[s];
            stage.output_shift = output_shift;
            stage.quant = quant_most;
            stage.shifts = shifts;
            stage.quants = quants;
            stage.noise = !program.atmos && noise_flag(stage.spec, s, program.stages->size());
            stage.sync = program.atmos ? kRestartSyncAtmos
                                       : (stage.noise ? kRestartSyncNoise : kRestartSyncStandard);
            stage.outputs.assign(coded_rows.begin(), coded_rows.begin() + stage.spec.out_rows());
            // The decoder applies the pair matrices first, then the downmix (stereo steps, rear
            // steps).
            const auto inside = [&stage](const MatrixSpec& matrix) {
                if (matrix.out_ch >= stage.spec.out_rows()) {
                    return false;
                }
                for (int c = stage.spec.out_rows(); c < static_cast<int>(matrix.present.size());
                     ++c) {
                    if (matrix.present[static_cast<std::size_t>(c)]) {
                        return false;
                    }
                }
                return true;
            };
            for (const MatrixSpec& matrix : pair_matrices) {
                if (inside(matrix)) {
                    stage.matrices.push_back(matrix);
                }
            }
            for (const MatrixSpec& matrix : fold_matrices) {
                if (inside(matrix)) {
                    stage.matrices.push_back(matrix);
                }
            }
            for (const MatrixSpec& matrix : zero_matrices) {
                if (inside(matrix)) {
                    stage.matrices.push_back(matrix);
                }
            }
            for (const MatrixSpec& matrix : stage.matrices) {
                apply_matrix(matrix, stage.outputs, quants[static_cast<std::size_t>(matrix.out_ch)]);
            }
            stats.matrices_used += stage.matrices.size();
            stage.coded.assign(coded_rows.begin() + stage.spec.first_row,
                               coded_rows.begin() + stage.spec.out_rows());
        }
        // The last substream's decode is the source, whatever the matrices before it did; a row
        // a general downmix zeroes or scales is the source row through its one matrix.
        std::vector<Plane> wanted_rows = rows;
        for (const MatrixSpec& matrix : zero_matrices) {
            apply_matrix(matrix, wanted_rows, quants[static_cast<std::size_t>(matrix.out_ch)]);
            if (!within_24_bits(wanted_rows[matrix.out_ch],
                                shifts[static_cast<std::size_t>(matrix.out_ch)])) {
                return std::unexpected(make_error(
                    EncodeErrorKind::kUnsupported,
                    "object_downmix: the bed or a coded row does not fit 24 bits for this audio "
                    "(lower the objects' levels or the downmix gains)"));
            }
        }
        for (std::size_t k = 0; k < work.back().outputs.size(); ++k) {
            if (work.back().outputs[k] != wanted_rows[k]) {
                return std::unexpected(
                    make_error(EncodeErrorKind::kInternal,
                               "the matrices do not give back the source channels"));
            }
        }
        return {};
    };

    // --- the object substream with matrices (ObjectLayout::kBedMatrices; ERRATA.md entry 70). The
    // object signals are what substream 3 has to output. The matrices run backwards over them give
    // the rows the decoder starts from: the 7.1 bed's rows, which substreams 0 to 2 code as they
    // are, and the channels from 8 up that substream 3 codes. The matrices are primitive, so the
    // run is exact; it includes the matrices' noise and LSB bypass, and the self-check below
    // applies the matrices the way the decoder does and requires the objects back.
    int bed_zero_bits = -1;
    int chain_shift = 0;
    detail::ObjectChainShape chain_shape;
    detail::ObjectTimeline timeline;
    std::vector<Plane> chain_rows;      // the rows before the matrices
    std::vector<Plane> object_outputs;  // the rows after them: the objects, in units of 2^quant
    detail::ObjectBypass chain_bypass;
    const auto bounds = block_bounds(shape);
    if (bed_chain) {
        std::uint32_t seen = 0;
        for (std::size_t k = 0; k < static_cast<std::size_t>(objects); ++k) {
            for (const std::int32_t v : input[static_cast<std::size_t>(channels) + k]) {
                seen |= static_cast<std::uint32_t>(v);
            }
        }
        const int zero_bits =
            seen == 0 ? 0 : std::min(std::countr_zero(seen), kMaxOutputShift + kMaxQuantStep);
        chain_shift = std::min(zero_bits, kMaxOutputShift);
        // The doubled bypass matrix cannot keep a quantiser step's cleared bits (see
        // invert_object_timeline).
        chain_shape.quant = config.object_lsb_bypass ? 0 : zero_bits - chain_shift;
        chain_shape.units = units;
        chain_shape.nominal = nominal;
        chain_shape.noise_size = static_cast<int>(detail::noise_buffer_size(rate_factor(ratebits)));
        bed_zero_bits = chain_shift + chain_shape.quant;
        for (std::size_t k = 0; k < static_cast<std::size_t>(objects); ++k) {
            object_outputs.push_back(input[static_cast<std::size_t>(channels) + k]);
            for (std::int32_t& v : object_outputs.back()) {
                v >>= chain_shift;
            }
        }
        // The largest mix of the objects into the bed whose bed stays within 24 bits (the last
        // step mixes nothing, which always does).
        bool fitted = false;
        // The rows the matrices have to give back, in matrix channel order: the objects, which a
        // general downmix's ch_assign puts in other matrix channels than their own.
        std::vector<Plane> positioned;
        const std::vector<Plane>* chain_target = &object_outputs;
        if (downmix_chain) {
            for (std::size_t m = 0; m < object_outputs.size(); ++m) {
                positioned.push_back(object_outputs[downmix_chain->assign[m]]);
            }
            chain_target = &positioned;
            timeline = detail::fixed_chain_timeline(downmix_chain->matrices, bounds);
            chain_rows = positioned;
            if (!detail::invert_object_timeline(timeline, chain_shape, chain_rows, chain_bypass)) {
                return std::unexpected(make_error(EncodeErrorKind::kInternal,
                                                  "the object matrices cannot be run backwards"));
            }
            // The bed rows and the rows substream 3 codes are all held to 24 bits.
            fitted = std::ranges::all_of(chain_rows, [&](const Plane& row) {
                return within_24_bits(row, chain_shift);
            });
            if (!fitted) {
                return std::unexpected(make_error(
                    EncodeErrorKind::kUnsupported,
                    "object_downmix: the bed or a coded row does not fit 24 bits for this audio "
                    "(lower the objects' levels or the downmix gains)"));
            }
        }
        for (int step = 0; step < detail::kObjectMixSteps && !fitted && !downmix_chain; ++step) {
            detail::ObjectTimelineRequest request;
            request.objects = objects;
            request.noise_shift = config.object_noise_shift;
            request.bypass_bits = config.object_lsb_bypass ? config.object_bypass_bits : 0;
            request.mix_step = step;
            // Copy-constructed and moved in: GCC 16 reads the element-wise copy assignment of a
            // vector of ObjectPath as a possible null dereference (-Werror=null-dereference).
            request.paths = std::vector<ObjectPath>(config.object_paths);
            request.extension = config.object_extension;
            request.update_units = config.object_update_units;
            request.drop_idle = config.object_drop_idle_matrices;
            request.split_mixes = config.object_split_mixes;
            request.first_sample = static_cast<std::int64_t>(sample_position);
            request.nominal = nominal;
            request.blocks = bounds;
            auto planned = detail::build_object_timeline(request);
            if (!planned) {
                return std::unexpected(
                    make_error(EncodeErrorKind::kInvalidConfig, planned.error()));
            }
            timeline = std::move(*planned);
            chain_rows = object_outputs;
            if (!detail::invert_object_timeline(timeline, chain_shape, chain_rows, chain_bypass)) {
                return std::unexpected(make_error(EncodeErrorKind::kInternal,
                                                  "the object matrices cannot be run backwards"));
            }
            fitted = true;
            for (std::size_t row = 0; row < static_cast<std::size_t>(detail::kBedChannels); ++row) {
                fitted = fitted && within_24_bits(chain_rows[row], chain_shift);
            }
            if (fitted && step > 0) {
                ++stats.object_mix_reduced_intervals;
            }
        }
        std::vector<Plane> forward = chain_rows;
        detail::apply_object_timeline(timeline, chain_shape, chain_bypass, forward);
        if (!fitted || forward != *chain_target) {
            return std::unexpected(make_error(EncodeErrorKind::kInternal,
                                              "the object matrices do not give back the objects"));
        }
        for (std::size_t row = 0; row < static_cast<std::size_t>(detail::kBedChannels); ++row) {
            for (std::size_t t = 0; t < n; ++t) {
                input[row][t] = static_cast<std::int32_t>(
                    static_cast<std::uint32_t>(chain_rows[row][t]) << chain_shift);
            }
        }
    }
    // The pair and downmix matrices of the bed would change the rows the object matrices read.
    if (auto bed = prepare({0, channels, &stages, &layout, bed_chain ? &no_downmix : &downmix_plan,
                            !bed_chain, false, bed_zero_bits});
        !bed) {
        return std::unexpected(bed.error());
    }
    if (bed_chain) {
        work.emplace_back();
        StageWork& stage = work.back();
        stage.spec = StageSpec{detail::kBedChannels, objects - 1};
        stage.output_shift = chain_shift;
        stage.quant = chain_shape.quant;
        stage.shifts.assign(static_cast<std::size_t>(objects), chain_shift);
        stage.quants.assign(static_cast<std::size_t>(objects), chain_shape.quant);
        stage.sync = kRestartSyncAtmos;
        stage.noise_seed = chain_shape.noise_seed;
        stage.object_plan = true;
        stage.timeline = std::move(timeline);
        stage.bypass = std::move(chain_bypass);
        stage.outputs = object_outputs;
        if (downmix_chain) {
            stage.ch_assign.assign(downmix_chain->assign.begin(),
                                   downmix_chain->assign.begin() + objects);
        }
        stage.coded.assign(chain_rows.begin() + detail::kBedChannels, chain_rows.end());
        stats.matrices_used += detail::object_matrices_used(stage.timeline);
    } else if (objects > 0) {
        if (auto atmos = prepare({static_cast<std::size_t>(channels), objects, &object_stages,
                                  &no_layout, &no_downmix, false, true});
            !atmos) {
            return std::unexpected(atmos.error());
        }
    }

    // --- prediction filters and residuals ----------------------------------------------------
    const int max_order =
        rate_factor(ratebits) >= 2 ? std::min(config.max_fir_order, 4) : config.max_fir_order;
    for (StageWork& stage : work) {
        const auto coded = static_cast<std::size_t>(stage.spec.coded());
        stage.fir.assign(coded, FilterSpec{});
        stage.residual.assign(coded, Plane());
        for (std::size_t k = 0; k < coded; ++k) {
            const int quant = stage.quants[static_cast<std::size_t>(stage.spec.first_row) + k];
            stage.fir[k] = choose_fir(stage.coded[k], quant, max_order, nominal);
            if (!compute_residual(stage.coded[k], stage.fir[k], quant, stage.residual[k])) {
                stage.fir[k] = FilterSpec{};
                if (!compute_residual(stage.coded[k], stage.fir[k], quant, stage.residual[k])) {
                    return std::unexpected(make_error(EncodeErrorKind::kInternal,
                                                      "a channel row does not fit 31 bits"));
                }
            }
        }
    }

    // --- the blocks of each stage: coding choices and headers --------------------------------
    for (StageWork& stage : work) {
        const auto coded = static_cast<std::size_t>(stage.spec.coded());
        bool retry = true;
        while (retry) {
            retry = false;
            std::vector<ChannelCoding> previous(coded);
            stage.blocks.clear();
            stage.max_lsbs = 0;
            int current_size = kFirstBlock;
            for (std::size_t b = 0; b < bounds.size() && !retry; ++b) {
                BlockPlan plan;
                plan.start = bounds[b].first;
                plan.size = bounds[b].second;
                BlockHeaderSpec& header = plan.header;
                bool any = false;
                if (plan.size != current_size) {
                    header.block_size = static_cast<std::uint16_t>(plan.size);
                    current_size = plan.size;
                    any = true;
                }
                if (stage.object_plan && stage.timeline.blocks[b].send) {
                    header.matrices = stage.timeline.blocks[b].section;
                    any = true;
                }
                if (b == 0) {
                    if (!stage.matrices.empty()) {
                        MatrixSet set;
                        set.count = static_cast<std::uint8_t>(stage.matrices.size());
                        for (std::size_t m = 0; m < stage.matrices.size(); ++m) {
                            set.items[m] = stage.matrices[m];
                        }
                        header.matrices = set;
                        any = true;
                    }
                    if (stage.output_shift != 0) {
                        std::array<std::int8_t, kMaxChannels> sent{};
                        for (int c = 0; c < stage.spec.out_rows(); ++c) {
                            sent[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(
                                stage.shifts[static_cast<std::size_t>(c)]);
                        }
                        header.output_shift = sent;
                        any = true;
                    }
                    if (stage.quant != 0) {
                        std::array<std::uint8_t, kMaxChannels> steps{};
                        for (int c = 0; c <= stage.spec.last_row; ++c) {
                            steps[static_cast<std::size_t>(c)] =
                                static_cast<std::uint8_t>(stage.quants[static_cast<std::size_t>(c)]);
                        }
                        header.quant_step = steps;
                        any = true;
                    }
                }
                for (std::size_t k = 0; k < coded && !retry; ++k) {
                    const int fir_bits = (b == 1 && stage.fir[k].order > 0)
                                             ? detail::filter_header_bits(stage.fir[k])
                                             : 0;
                    const std::span<const std::int32_t> block =
                        std::span<const std::int32_t>(stage.residual[k])
                            .subspan(plan.start, static_cast<std::size_t>(plan.size));
                    const int quant = stage.quants[static_cast<std::size_t>(stage.spec.first_row) + k];
                    const detail::CodingChoice choice =
                        detail::choose_coding(block, quant, previous[k], fir_bits);
                    if (choice.data_bits >= detail::kInfeasible) {
                        // The filter's residual does not fit any coding: drop the filter. A row
                        // that does not fit without one has nothing left to drop.
                        if (stage.fir[k].order == 0) {
                            return std::unexpected(make_error(EncodeErrorKind::kInternal,
                                                              "a channel row fits no coding"));
                        }
                        stage.fir[k] = FilterSpec{};
                        if (!compute_residual(stage.coded[k], stage.fir[k], quant,
                                              stage.residual[k])) {
                            return std::unexpected(make_error(
                                EncodeErrorKind::kInternal, "a channel row does not fit 31 bits"));
                        }
                        retry = true;
                        break;
                    }
                    stage.max_lsbs = std::max<int>(stage.max_lsbs, choice.coding.lsbs);
                    const bool changed = choice.header_bits > 1 || fir_bits > 0;
                    if (changed) {
                        ChannelUpdate& update =
                            header.channels[static_cast<std::size_t>(stage.spec.first_row) + k];
                        update.present = true;
                        if (fir_bits > 0) {
                            update.fir = stage.fir[k];
                        }
                        if (choice.coding.offset != previous[k].offset) {
                            update.huff_offset = choice.coding.offset;
                        }
                        update.huff_type = choice.coding.type;
                        update.huff_lsbs = choice.coding.lsbs;
                        any = true;
                    }
                    previous[k] = choice.coding;
                }
                plan.has_header = any;
                stage.blocks.push_back(plan);
            }
        }
    }

    // --- the lossless check of this interval, per stage --------------------------------------
    for (StageWork& stage : work) {
        std::uint32_t fold = 0;
        std::uint64_t peak = 0;  // the largest output sample after the output shift
        for (std::size_t t = 0; t < n; ++t) {
            for (int k = 0; k < stage.spec.out_rows(); ++k) {
                const auto sample = stage.outputs[static_cast<std::size_t>(k)][t];
                const auto value = static_cast<std::uint32_t>(sample)
                                   << stage.shifts[static_cast<std::size_t>(k)];
                fold = lossless_fold_step(fold, value, stage.matrix_channel_of_output(k));
                const std::int64_t shifted = static_cast<std::int64_t>(sample)
                                             * (std::int64_t{1} << stage.shifts[static_cast<std::size_t>(k)]);
                peak = std::max(peak, static_cast<std::uint64_t>(shifted < 0 ? -shifted : shifted));
            }
        }
        stage.check = lossless_check_of(fold);
        // The Dolby decoder refuses a stream whose samples exceed max_bits (TH spec §19.3): the bit
        // length of the largest magnitude, plus the sign, and 0 for a silent interval.
        stage.max_bits = peak == 0 ? 0 : std::min(std::bit_width(peak) + 1, 31);
    }

    // --- the access units --------------------------------------------------------------------
    std::vector<HeldUnit> units_out;
    units_out.reserve(static_cast<std::size_t>(units));
    IntervalMeter meter(config.sample_rate, nominal);
    meter.begin(unit_index);
    for (int au = 0; au < units; ++au) {
        const bool first = au == 0;
        const bool last = au == units - 1;
        const std::uint64_t this_unit = unit_index;
        const std::uint64_t first_sample = sample_position;
        std::vector<std::vector<std::byte>> segments;
        std::array<SubstreamEntry, kMaxSubstreams> entries{};
        std::size_t words = 0;
        for (std::size_t s = 0; s < stage_count; ++s) {
            StageWork& stage = work[s];
            BitWriter w;
            // The blocks that belong to this access unit.
            std::size_t first_block = 0;
            std::size_t block_count = 0;
            const std::size_t au_start =
                static_cast<std::size_t>(au) * static_cast<std::size_t>(nominal);
            for (std::size_t b = 0; b < stage.blocks.size(); ++b) {
                if (stage.blocks[b].start >= au_start &&
                    stage.blocks[b].start < au_start + static_cast<std::size_t>(nominal)) {
                    if (block_count == 0) {
                        first_block = b;
                    }
                    ++block_count;
                }
            }
            BlockContext context;
            context.min_chan = stage.spec.first_row;
            context.max_chan = stage.spec.last_row;
            context.max_matrix_chan = stage.spec.last_row;
            context.noise_type = stage.noise;
            context.object_matrices = stage.sync == kRestartSyncAtmos;
            context.presence_flags = presence::kAll;

            // The coding in force at the start of this access unit's first block is rebuilt by the
            // writer from the headers of all blocks before it.
            std::vector<ChannelCoding> in_force(static_cast<std::size_t>(stage.spec.coded()));
            for (std::size_t b = 0; b < first_block; ++b) {
                for (std::size_t k = 0; k < in_force.size(); ++k) {
                    const ChannelUpdate& u =
                        stage.blocks[b]
                            .header.channels[static_cast<std::size_t>(stage.spec.first_row) + k];
                    if (u.present) {
                        in_force[k].type = u.huff_type;
                        in_force[k].lsbs = u.huff_lsbs;
                        if (u.huff_offset) {
                            in_force[k].offset = *u.huff_offset;
                        }
                    }
                }
            }
            for (std::size_t bi = 0; bi < block_count; ++bi) {
                const BlockPlan& plan = stage.blocks[first_block + bi];
                const bool restart_here = first && bi == 0;
                if (plan.has_header || restart_here) {
                    w.put(1, 1);
                    w.put(restart_here ? 1U : 0U, 1);
                    if (restart_here) {
                        RestartHeader restart;
                        restart.sync = stage.sync;
                        restart.output_timing = static_cast<std::uint16_t>(first_sample & 0xFFFFU);
                        restart.min_chan = static_cast<std::uint8_t>(stage.spec.first_row);
                        restart.max_chan = static_cast<std::uint8_t>(stage.spec.last_row);
                        restart.max_matrix_chan = static_cast<std::uint8_t>(stage.spec.last_row);
                        restart.noisegen_seed = stage.noise_seed;
                        restart.max_shift = static_cast<std::uint8_t>(stage.output_shift);
                        restart.max_lsbs = static_cast<std::uint8_t>(std::min(stage.max_lsbs, 31));
                        restart.max_bits = static_cast<std::uint8_t>(stage.max_bits);
                        restart.max_bits_repeat = restart.max_bits;
                        restart.data_check_present = false;
                        restart.lossless_check = previous_check[s];
                        for (int c = 0; c <= stage.spec.last_row; ++c) {
                            restart.ch_assign[static_cast<std::size_t>(c)] =
                                stage.ch_assign.empty() ? stage_ch_assign(c)
                                                        : stage.ch_assign[static_cast<std::size_t>(c)];
                        }
                        write_restart_header(w, restart);
                    }
                    write_block_header(w, context, plan.header);
                } else {
                    w.put(0, 1);
                }
                for (std::size_t k = 0; k < in_force.size(); ++k) {
                    const ChannelUpdate& u =
                        plan.header.channels[static_cast<std::size_t>(stage.spec.first_row) + k];
                    if (u.present) {
                        in_force[k].type = u.huff_type;
                        in_force[k].lsbs = u.huff_lsbs;
                        if (u.huff_offset) {
                            in_force[k].offset = *u.huff_offset;
                        }
                    }
                }
                for (int i = 0; i < plan.size; ++i) {
                    const std::size_t t = plan.start + static_cast<std::size_t>(i);
                    // The bits that put back what the LSB bypass matrices drop come first
                    // (TH spec §10.2.1, kernels::read_residuals).
                    if (stage.object_plan) {
                        detail::put_object_bypass(w, stage.timeline, stage.bypass, first_block + bi,
                                                  i);
                    }
                    for (std::size_t k = 0; k < in_force.size(); ++k) {
                        detail::put_residual(
                            w, stage.residual[k][t],
                            stage.quants[static_cast<std::size_t>(stage.spec.first_row) + k],
                            in_force[k]);
                    }
                }
                w.put(bi + 1 == block_count ? 1U : 0U, 1);
            }
            // The segment ends with zero padding to an even size, and in the last unit of a
            // stream that does not end on a unit boundary with the end-of-stream marker
            // (ERRATA.md entry 14).
            const std::size_t used = w.bit_count();
            const bool marker = last && marked_padding;
            std::size_t payload_bytes = round_up_even((used + (marker ? 32U : 0U) + 7U) / 8U);
            std::size_t fill = payload_bytes * 8U - used - (marker ? 32U : 0U);
            while (fill > 0) {
                const std::size_t step = std::min<std::size_t>(fill, 32);
                w.put(0, static_cast<int>(step));
                fill -= step;
            }
            if (marker) {
                w.put(kTerminatorA, 20);
                w.put(static_cast<std::uint32_t>(padding), 12);
            }
            std::vector<std::byte> payload = w.take();
            layout_seal_segment(payload);
            words += payload.size() / 2;
            const auto entry = layout_directory_entry(first, words);
            if (!entry) {
                return std::unexpected(make_error(EncodeErrorKind::kRateExceeded,
                                                  "an access unit longer than 4095 words"));
            }
            entries[s] = *entry;
            segments.push_back(std::move(payload));
        }
        std::vector<std::byte> extra;
        if (config.extra_data) {
            const std::vector<std::byte> payload = config.extra_data(this_unit);
            if (!payload.empty()) {
                extra = layout_frame_extra_data(payload);
            }
        }
        const bool major_here = first && layout_has_major_sync(cadence, interval_index);
        const std::optional<MajorSync> major_sync =
            major_here ? std::optional<MajorSync>(make_major_sync()) : std::nullopt;
        std::size_t sync_bytes = 0;
        if (major_sync) {
            const auto written = write_major_sync(*major_sync);
            if (!written) {
                return std::unexpected(
                    make_error(EncodeErrorKind::kInternal, "the major sync does not write"));
            }
            sync_bytes = written->size();
        }
        const std::size_t prefix_bytes = kFixedUnitBytes + sync_bytes + 2U * stage_count;
        const std::size_t total = prefix_bytes + words * 2U + extra.size();
        if (total / 2U > static_cast<std::size_t>(kMaxUnitWords)) {
            return std::unexpected(make_error(EncodeErrorKind::kRateExceeded,
                                              "an access unit longer than 4095 words"));
        }

        // The channel time the unit takes at the peak data rate, in samples; when it starts to
        // arrive is decided later, with the units after it (Encoder::Impl::schedule).
        const std::int64_t need =
            static_cast<std::int64_t>((static_cast<std::uint64_t>(total) * 8U * config.sample_rate +
                                       config.peak_data_rate_bps - 1U) /
                                      config.peak_data_rate_bps);

        // The rate model (ratectl.hpp), unit by unit, at the declared peak rate and at the chosen
        // bitrate when there is one: the same feasibility as schedule() finds with the units after
        // it, known here at once. If the caller lets the objects give up bits
        // (attempt.retry_possible) a late unit is a reason to try again, not yet an error. A unit
        // late at the peak rate is counted by schedule(); one late only at the chosen bitrate is
        // counted here.
        const RateStep step = peak_model.admit(static_cast<std::int64_t>(first_sample), total);
        const RateStep budget_step =
            budget_model.admit(static_cast<std::int64_t>(first_sample), total);
        if (step.late() || budget_step.late()) {
            if (attempt.retry_possible || !config.allow_rate_violations) {
                return std::unexpected(make_error(
                    EncodeErrorKind::kRateExceeded,
                    "the stream cannot be sent within the peak data rate and 75 ms (TH spec §18)"));
            }
            if (!step.late()) {
                ++stats.rate_violations;
            }
        } else if (attempt.retry_possible && last &&
                   budget_step.headroom < budget_model.latency_limit() / kShapeReserveDivisor) {
            // An interval that only just fits leaves the buffer nearly full, and the next one is late
            // in its first units however many bits it gives up: it takes longer to drain 75 ms of
            // backlog than an interval lasts. So while the objects can still give up bits, an interval
            // has to end with a part of the buffer free. Not a violation, a reason to try again.
            return std::unexpected(make_error(EncodeErrorKind::kRateExceeded,
                                              "the interval ends with the buffer nearly full"));
        }
        meter.add(total, nominal, step);
        stats.min_headroom_us =
            stats.access_units == 0
                ? samples_to_us(step.headroom, config.sample_rate)
                : std::min(stats.min_headroom_us, samples_to_us(step.headroom, config.sample_rate));
        stats.max_unit_bytes =
            std::max<std::uint32_t>(stats.max_unit_bytes, static_cast<std::uint32_t>(total));
        stats.max_unit_rate_bps = std::max<std::uint64_t>(
            stats.max_unit_rate_bps, static_cast<std::uint64_t>(total) * 8U * config.sample_rate /
                                         static_cast<std::uint64_t>(nominal));

        auto prefix = write_access_unit_prefix(
            major_sync, std::span<const SubstreamEntry>(entries.data(), stage_count), 0, total);
        if (!prefix || prefix->size() != prefix_bytes) {
            return std::unexpected(
                make_error(EncodeErrorKind::kInternal, "the access unit prefix does not write"));
        }
        EncodedAccessUnit unit;
        unit.bytes = std::move(*prefix);
        for (const auto& segment : segments) {
            unit.bytes.insert(unit.bytes.end(), segment.begin(), segment.end());
        }
        unit.bytes.insert(unit.bytes.end(), extra.begin(), extra.end());
        unit.samples = nominal;
        unit.padding_samples = last ? padding : 0;
        unit.has_major_sync = major_here;
        stats.bytes += unit.bytes.size();
        ++stats.access_units;
        ++unit_index;
        sample_position += static_cast<std::uint64_t>(nominal);
        HeldUnit held_unit;
        held_unit.unit = std::move(unit);
        held_unit.major_sync = major_sync;
        held_unit.entries = entries;
        held_unit.total = total;
        held_unit.substreams = stage_count;
        held_unit.prefix_bytes = prefix_bytes;
        held_unit.decode_time = static_cast<std::int64_t>(first_sample);
        held_unit.need = need;
        units_out.push_back(std::move(held_unit));
    }

    // The interval fits (or may be written as it is): the decoder sees it now, and not before, so
    // that a try that was thrown away never reached it.
    // The bed the decoder gives back: the rows as coded, except the rows a general downmix zeroes
    // or scales, which are what the last bed substream's matrices make of them.
    std::vector<Plane> expected_bed;
    if (verifier && !bed_zero_rows.empty()) {
        expected_bed.assign(input.begin(), input.begin() + channels);
        const StageWork& last_bed = work[stages.size() - 1];
        for (const int row : bed_zero_rows) {
            const auto k = static_cast<std::size_t>(row);
            for (std::size_t t = 0; t < expected_bed[k].size(); ++t) {
                expected_bed[k][t] = static_cast<std::int32_t>(
                    static_cast<std::uint32_t>(last_bed.outputs[k][t]) << last_bed.shifts[k]);
            }
        }
    }
    const std::span<const Plane> bed_expected =
        expected_bed.empty() ? std::span<const Plane>(input).first(static_cast<std::size_t>(channels))
                             : std::span<const Plane>(expected_bed);
    if (verifier) {
        for (int au = 0; au < units; ++au) {
            const EncodedAccessUnit& unit = units_out[static_cast<std::size_t>(au)].unit;
            auto decoded = verifier->decode(unit.bytes);
            if (!decoded || !*decoded) {
                return std::unexpected(make_error(EncodeErrorKind::kVerifyFailed,
                                                  "the decoder refused the unit it was given"));
            }
            const DecodedAccessUnit& got = **decoded;
            const int expected_samples = nominal - (marked_padding ? unit.padding_samples : 0);
            const std::size_t base =
                static_cast<std::size_t>(au) * static_cast<std::size_t>(nominal);
            if (const auto mismatch = detail::verify_mismatch(
                    got, channels, expected_samples, bed_expected, base);
                !mismatch.empty()) {
                return std::unexpected(make_error(EncodeErrorKind::kVerifyFailed, mismatch));
            }
            if (object_verifier) {
                auto object_decoded = object_verifier->decode(unit.bytes);
                if (!object_decoded || !*object_decoded) {
                    return std::unexpected(
                        make_error(EncodeErrorKind::kVerifyFailed,
                                   "the decoder refused the unit it was given (substream 3)"));
                }
                if (const auto mismatch = detail::verify_mismatch(
                        **object_decoded, objects, expected_samples,
                        std::span<const Plane>(input).subspan(static_cast<std::size_t>(channels)),
                        base);
                    !mismatch.empty()) {
                    return std::unexpected(make_error(EncodeErrorKind::kVerifyFailed, mismatch));
                }
            }
            ++stats.verified_units;
        }
    }
    for (std::size_t s = 0; s < stage_count; ++s) {
        previous_check[s] = work[s].check;
    }
    ++stats.restart_intervals;
    ++interval_index;
    interval_log.push_back(meter.finish());
    return units_out;
}

}  // namespace iclforge::truehd
