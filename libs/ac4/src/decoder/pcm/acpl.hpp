#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

#include "iclforge/ac4/decoder/decoder.hpp"
#include "core/acpl/acpl.hpp"
#include "decoder/pcm/aspx.hpp"
#include "decoder/syntax/channel_elements.hpp"
#include "decoder/syntax/context.hpp"

// The A-CPL codec modes' last QMF-domain step, ETSI TS 103 190-1 V1.4.1
// clause 5.7.7, after A-SPX (6.2.11, Table 214). A frame's parameters are
// differentially decoded and dequantised when the frame is read (5.7.7.7), so
// that a value outside its table refuses the frame before anything moves on,
// and are applied d_ctrl frames later, with the signal they belong to, by:
//
//   the channel pair element    one module on L and R (5.7.7.5, Pseudocodes
//                               115 and 116);
//   the 5.X element             two modules, on (L, Ls) and (R, Rs), in
//                               ASPX_ACPL_1 and 2 (5.7.7.6.1, Pseudocode 117);
//                               three, making all five channels of L and R,
//                               in ASPX_ACPL_3 (5.7.7.6.2, Pseudocodes 118
//                               and 119);
//   the 7.X element             two modules on the pairs Table 202 names by
//                               channel mode and add_ch_base (5.7.7.6.3,
//                               Pseudocode 120);
//   the immersive element       four modules, on (Ls, Lb), (Rs, Rb), (Tfl,
//                               Tbl) and (Tfr, Tbr), in full decoding (ETSI
//                               TS 103 190-2 V1.3.1 clause 5.5.2, Table 25
//                               and Pseudocode 2), and with b_5fronts (the
//                               9.X.4 modes) two more, on (L, Lscr) and (R,
//                               Rscr).
//
// The core (acpl/acpl.hpp) holds the decorrelators, the transient ducker and
// interpolation. libs/ac4/ERRATA.md records the readings taken, under
// "A-CPL".

namespace iclforge::ac4::detail {

// The scalar Pseudocode 109 runs at in this stage: float at the float tier, where the chip's FPU is
// single precision and a double operation is a call into software (the interpolations were a fifth
// of a 5.1 A-CPL mode 3 frame on the ESP32-P4); double at the double tier,
// which is the pseudocode's, and at Fixed32, whose pins it leaves where they are.
using InterpReal = std::conditional_t<std::is_same_v<Real, float>, float, double>;

// The most acpl_data_1ch() one element carries: the immersive element's four, six
// with b_5fronts.
inline constexpr std::size_t kMaxAcplModules = 6;

// One acpl_data_1ch(), dequantised: the parameters of one module.
struct AcplModuleValues {
    acpl::Framing framing;
    int num_bands = acpl::kMaxParamBands;
    int qmf_band = 0;  // acpl_qmf_band: 0 in FULL mode
    acpl::ParamSets alpha{};
    acpl::ParamSets beta{};
};

// acpl_data_2ch(), dequantised.
struct AcplCouplingValues {
    acpl::Framing framing;
    int num_bands = acpl::kMaxParamBands;
    std::array<acpl::ParamSets, 2> alpha{};
    std::array<acpl::ParamSets, 2> beta{};
    acpl::ParamSets beta3{};
    std::array<acpl::ParamSets, 6> gamma{};
};

// A frame's A-CPL data as the QMF domain takes it: one, two or four modules'
// parameters, or acpl_data_2ch()'s.
struct AcplFrameValues {
    std::array<AcplModuleValues, kMaxAcplModules> modules{};
    std::size_t module_count = 0;
    std::optional<AcplCouplingValues> coupling;
};

// Pseudocode 121's acpl_SET_q_prev: each parameter's quantised values in the
// last parameter set decoded, which DIFF_TIME adds to.
struct AcplQuantHistory {
    // [acpl_data_1ch() in syntax order][acpl_alpha1, acpl_beta1][band].
    std::array<std::array<std::array<int, acpl::kMaxParamBands>, 2>, kMaxAcplModules> modules{};
    // acpl_data_2ch()'s eleven parameters in Table 62's order: alpha1,
    // alpha2, beta1, beta2, beta3, gamma1 to gamma6.
    std::array<std::array<int, acpl::kMaxParamBands>, 11> coupling{};
};

// 5.7.7.7 for the A-CPL data of `element`, whose codec mode uses A-CPL,
// moving `history` on. Fails when a value leaves its quantisation table, or
// the element lacks the data its mode carries; `history` is then partly moved
// on, so the caller passes a copy and keeps it only when the frame is kept.
[[nodiscard]] ParseResult acpl_values(const ChannelElement& element, AcplQuantHistory& history,
                                      AcplFrameValues& out);

// The QMF matrices A-CPL reads and writes, num_qmf_timeslots slots of 64
// subbands each, by the decoder's channels (speakers_of()).
struct AcplChannels {
    std::span<const Speaker> speakers;
    std::span<const QmfMatrix> matrices;
};

// What A-CPL carries from frame to frame: the decorrelators with their
// transient duckers, and acpl_param_prev of every parameter its modules
// interpolate.
class AcplStage {
   public:
    AcplStage();

    // The state of the first frame: silence in the decorrelators and duckers,
    // and every acpl_param_prev 0 (5.7.7.3).
    void reset();

    // The immersive element's A-CPL in parts, each on channels of its own, which a caller runs in
    // any order and on any lane (Part 2 Pseudocode 2): a module on `channel` and `partner`, or,
    // where `partner` is -1, a gain on `channel`. Both are places in AcplChannels.
    struct ImmersiveTask {
        int channel = -1;
        int partner = -1;
    };
    // The parts of a frame with these values: none where a channel is missing or has fewer than
    // `length` values, and then the frame has no A-CPL.
    [[nodiscard]] std::span<const ImmersiveTask> begin_immersive(const AcplFrameValues& values,
                                                                 const AcplChannels& channels,
                                                                 std::size_t length);
    // Runs part `index` of them. The partner's channel holds its residual where `residuals` is set,
    // and is only written otherwise.
    void run_immersive(const AcplFrameValues& values, std::size_t index, bool residuals, int num_ts,
                       const AcplChannels& channels, std::size_t lane);

    // Applies one frame's parameters for an element of `kind` in
    // `codec_mode` under channel mode `ch_mode` and, for the 7.X modes that send it, add_ch_base.
    void apply(int ch_mode, bool add_ch_base, ElementKind kind, int codec_mode, const AcplFrameValues& values,
               int num_ts, const AcplChannels& channels);

    // Where a frame's slots, and the three decorrelators of ASPX_ACPL_3, may run on another thread
    // (iclforge/ac4/decoder/executor.hpp); null, the default, runs them on the caller's. Each
    // slot's interpolation and mixing, each decorrelator, and each of an element's modules, reads
    // and writes what no other does.
    void set_executor(Executor* executor) noexcept { executor_ = executor; }

   private:
    Executor* executor_ = nullptr;
    std::array<ImmersiveTask, kMaxAcplModules + 3> immersive_{};
    std::size_t immersive_count_ = 0;

    // One interpolated parameter: its values in this frame and acpl_param_prev.
    struct Param {
        acpl::ParamSets values{};
        acpl::ParamPrev prev{};
    };

    // What a module needs while it runs: a lane has one.
    struct ModuleScratch {
        std::vector<QmfValue> decorrelated;  // the decorrelator's output, beside a residual
        // One interpolation column for each run of subbands and parameter.
        std::vector<acpl::BasicInterpolator<InterpReal>::Column> columns;
    };
    // Makes one ModuleScratch for each lane of executor_.
    void reserve_lanes();

    // One module: `index` counts the element's acpl_data_1ch(), whose
    // acpl_param_prev it keeps, and `decorrelator` is one of decorrelators_. z0 and z1 hold the
    // inputs x0 and x1 when it starts, and the outputs times `gain` when it returns; without
    // `residual`, x1 is 0 and z1 is not read. Its slots run through `executor`, which is null
    // where the module is itself a lane's task.
    void module(const AcplModuleValues& values, int index, int decorrelator, bool residual,
                double gain, std::span<QmfValue> z0, std::span<QmfValue> z1, int num_ts,
                ModuleScratch& scratch, Executor* executor);
    void coupling(const AcplCouplingValues& values, std::span<const QmfValue> x0, std::span<const QmfValue> x1,
                  std::span<std::span<QmfValue>, 5> z, int num_ts);
    // Pseudocode 109 is the core's acpl::BasicInterpolator (acpl/acpl.hpp) at InterpReal: its
    // ParamSets/ParamPrev stay double, a handful of values per band rather than per-sample QMF
    // data, narrowed to InterpReal once for each column. module() and coupling() evaluate it
    // once for each run of subbands that shares a parameter band and its acpl_param_prev, which
    // is the same value to the bit in each, and the sums of its values that a coefficient takes
    // are formed at InterpReal and narrowed to Real there, once, where a coefficient multiplies
    // a QmfValue.
    void decorrelate(int decorrelator, std::span<const QmfValue> in, std::span<QmfValue> out,
                     int num_ts, Real gain = Real{1});

    // D0, D1 and D2, then the second instances of D0 and D1 the immersive
    // element's four modules take and of D2 its two more take with b_5fronts
    // (Pseudocode 2): kDecorrelatorSlots.
    static constexpr std::size_t kDecorrelatorSlots = acpl::kDecorrelators + 3;
    // Each made when a module first takes it, 11 KB at the float and fixed tiers: a channel
    // pair takes one of the five. A new one is in reset()'s state.
    std::array<std::unique_ptr<acpl::Decorrelator<Real>>, kDecorrelatorSlots> decorrelators_;
    std::array<acpl::TransientDucker<Real>, kDecorrelatorSlots> duckers_{};
    // acpl_param_prev: alpha and beta of each module, and acpl_data_2ch()'s
    // eleven parameters in AcplQuantHistory's order.
    std::array<std::array<acpl::ParamPrev, 2>, kMaxAcplModules> module_prev_{};
    std::array<acpl::ParamPrev, 11> coupling_prev_{};

    // Pseudocodes 118 and 119's coefficients at one slot of one run of subbands, as the products
    // of the pseudocode narrow them to Real: coupling() has the expressions.
    struct CouplingCoefficients {
        // Transform(), the three decorrelators' inputs.
        Real ig1{}, ig2{}, ig3{}, ig4{}, ig135{}, ig246{};
        // ACplModule2() on (z0, z1), (z2, z3) and (z4, z5): the weights of L, R and the
        // decorrelator's output; z1 and z3 take the output's of z0 and z2.
        Real z0_l{}, z0_r{}, z0_y{}, z1_l{}, z1_r{};
        Real z2_l{}, z2_r{}, z2_y{}, z3_l{}, z3_r{};
        Real z4_l{}, z4_r{};
        // ACplModule3()'s weights of D2's output in z0 to z4.
        Real y2_z0{}, y2_z1{}, y2_z2{}, y2_z3{}, y2_z4{};
    };

    // Scratch, kept to save allocations per frame.
    std::vector<ModuleScratch> module_scratch_;
    // coupling()'s inputs with their gain, and its three decorrelators' inputs and outputs.
    std::array<std::vector<QmfValue>, 2> in_{};
    std::array<std::vector<QmfValue>, acpl::kDecorrelators> transformed_{};
    std::array<std::vector<QmfValue>, acpl::kDecorrelators> decorrelated_{};
    // coupling()'s six gamma parameters with their acpl_param_prev, and the eight sums and
    // products of parameters it interpolates besides: 750 bytes each, too much for locals.
    std::array<Param, 6> coupling_g_{};
    std::array<Param, 8> coupling_derived_{};
    // One interpolation column for each run of subbands and parameter, and the coefficients at
    // each slot of each run.
    std::vector<acpl::BasicInterpolator<InterpReal>::Column> columns_;
    std::vector<CouplingCoefficients> coupling_coefficients_;
};

}  // namespace iclforge::ac4::detail
