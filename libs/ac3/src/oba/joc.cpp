#include "iclforge/ac3/oba/joc.hpp"
#include "../decoder/lanes.hpp"
#include "joc_qmf_mix.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "iclforge/ac3/core/types.hpp"
#include "iclforge/base/bitreader.hpp"
#include "iclforge/base/bitwriter.hpp"
#include "iclforge/ac3/core/mdct.hpp"
#include "iclforge/dsp/qmf.hpp"
#include "iclforge/ac3/detail/decode_scalar.hpp"
#include "iclforge/ac3/detail/profile.hpp"
#include "iclforge/base/detail/profiling.hpp"
#include "iclforge/ac3/oba/joc_tables.hpp"
#include "iclforge/objects/joc_domain.hpp"

namespace iclforge::inline v1::ac3::oba::joc {

namespace {

// §6.6.4: joc_mix_mtx_dq = (q - nquant/2) * 820 / (4096 * (1 + quant_idx)).
[[nodiscard]] constexpr int quant_steps(bool fine) { return fine ? 192 : 96; }
[[nodiscard]] constexpr double quant_scale(bool fine) {
    return 820.0 / (4096.0 * (fine ? 2.0 : 1.0));
}

void put_code(BitWriter& w, const HuffCode& code) {
    w.put(code.code, code.bits);
}

// §6.6.3 Pseudocode 4, decoding by longest match rather than walking a tree:
// a prefix code is uniquely determined by its (code, length) pairs, so this
// is equivalent to the normative tree and was how libs/ac3/tests/oba/test_oba.cpp
// originally validated the generated encode tables (kMtxCoarse/kMtxFine were
// inverted FROM those trees, so agreeing with an independent forward walk of
// them, not with build_payload's own logic, is what that test proved). This
// promotes the same algorithm to production decode.
[[nodiscard]] int huff_decode(std::span<const HuffCode> table, BitReader& r) {
    std::uint32_t accumulated = 0;
    for (int bits = 1; bits <= 32; ++bits) {
        accumulated = (accumulated << 1) | r.read_bit();
        if (r.overflowed()) {
            return -1;
        }
        for (std::size_t value = 0; value < table.size(); ++value) {
            if (table[value].bits == bits && table[value].code == accumulated) {
                return static_cast<int>(value);
            }
        }
    }
    return -1;
}

}  // namespace

int quantize(double coefficient, bool fine_quant) {
    const int steps = quant_steps(fine_quant);
    const long code = std::lround(coefficient / quant_scale(fine_quant)) + steps / 2;
    return static_cast<int>(std::clamp(code, 0L, static_cast<long>(steps) - 1));
}

double dequantize(int code, bool fine_quant) {
    // Both step counts are even, so the origin is exact and the subtraction
    // stays in integers until the scale is applied.
    const int origin = quant_steps(fine_quant) / 2;
    return static_cast<double>(code - origin) * quant_scale(fine_quant);
}

std::vector<std::byte> build_payload(const FrameParameters& params) {
    assert(params.objects >= 1 && params.objects <= kMaxObjects);
    // The true encode-side inverse of parse_payload's own dmx_channel_count()
    // check, covering every configuration Table 47 defines - not just
    // kDmxConfig5X. This project's own AtmosEncoder only ever builds a
    // kDmxConfig5X FrameParameters (joc.hpp's own comment on that), so this
    // assert never narrowed what AtmosEncoder itself could produce; it only
    // ever blocked a caller building one of the other four configurations by
    // hand, which is exactly what a test exercising them needs to do.
    assert(params.channels == dmx_channel_count(params.dmx_config_idx));
    assert(params.matrix.size() == params.coefficient_count());

    const int bands = params.bands();
    const int steps = quant_steps(params.fine_quant);
    // The two tables differ in length, so they only meet as a span.
    const std::span<const HuffCode> table =
        params.fine_quant ? std::span<const HuffCode>{kMtxFine}
                          : std::span<const HuffCode>{kMtxCoarse};

    BitWriter w;

    // --- joc_header (§6.2.2) ---
    w.put(static_cast<std::uint32_t>(params.dmx_config_idx), 3);
    w.put(static_cast<std::uint32_t>(params.objects - 1), 6);  // joc_num_objects_bits
    w.put(0, 3);  // joc_ext_config_idx: no extensional configuration data

    // --- joc_info (§6.2.3) ---
    // §6.3.3.2: joc_clipgain = 1 + (y/32) * 2^(x-4) (see parse_payload for
    // how that reading was pinned down) is 1 for y=0 regardless of x. This
    // encoder applies no clip protection, so unity is the honest value.
    w.put(0, 3);  // joc_clipgain_x_bits
    w.put(0, 5);  // joc_clipgain_y_bits
    w.put(static_cast<std::uint32_t>(params.seq_count), 10);

    for (int object = 0; object < params.objects; ++object) {
        w.put(1, 1);  // b_joc_obj_present: every object is coded every frame
        w.put(static_cast<std::uint32_t>(params.num_bands_idx), 3);
        // Sparse mode codes one channel per band and gives every other channel
        // a fixed value - and that value is joc_num_quant/2 + 2 (§6.6.2), not
        // the quantizer's zero, so the channels it does not name still leak
        // about 0,4 into the object. The whole-matrix mode says what it means
        // for every channel, which for a downmix this encoder built itself is
        // both cheap enough and exactly right.
        w.put(0, 1);  // b_joc_sparse
        w.put(params.fine_quant ? 1u : 0u, 1);  // joc_num_quant_idx

        // --- joc_data_point_info (§6.2.4) ---
        // Smooth interpolation with a single data point: §6.6.5 then ramps the
        // matrix linearly from the previous frame's values across all the
        // frame's QMF timeslots. A steep slope would step at the frame edge,
        // which is audible on a moving object; two data points would let the
        // ramp bend mid-frame, which one OAMD update per frame cannot use.
        w.put(0, 1);  // joc_slope_idx: smooth
        w.put(0, 1);  // joc_num_dpoints_bits => one data point
    }

    // --- joc_data (§6.2.5) ---
    // §6.6.2 Pseudocode 3 runs the differential the other way: the decoder
    // accumulates modulo nquant along the bands, starting from nquant/2 - the
    // quantizer's zero - so the first band's codeword is the coefficient
    // itself and every later one is a step. Working modulo nquant means the
    // difference always fits the alphabet, however far apart two bands are.
    for (int object = 0; object < params.objects; ++object) {
        // One offset walk per object, not one per coefficient encoded - see
        // FrameParameters::ObjectMatrixView.
        const auto view = params.object_view(object);
        for (int channel = 0; channel < params.channels; ++channel) {
            int previous = steps / 2;
            for (int band = 0; band < bands; ++band) {
                const int code = quantize(view.at(0, channel, band), params.fine_quant);
                const int difference = ((code - previous) % steps + steps) % steps;
                put_code(w, table[static_cast<std::size_t>(difference)]);
                previous = code;
            }
        }
    }

    return w.take();  // padding_bits (§6.2.1) to the byte boundary
}

std::optional<FrameParameters> parse_payload(std::span<const std::byte> payload) {
    BitReader r{payload};

    // --- joc_header (§6.2.2) ---
    const int dmx_config_idx = static_cast<int>(r.read(3));
    const int channels = dmx_channel_count(dmx_config_idx);
    if (channels == 0) {
        // Table 48 gives indices 5..7 no channel count, so joc_data has no
        // loop bound and nothing after this point can be located.
        return std::nullopt;
    }
    const int objects = static_cast<int>(r.read(6)) + 1;  // joc_num_objects_bits
    if (objects > kMaxObjects) {
        return std::nullopt;
    }
    if (r.read(3) != 0) {
        // joc_ext_config_idx. Table 49 reserves every nonzero value and
        // §6.2.1 gives joc_ext_data() no syntax and no length, so there is
        // nothing to read and nothing to skip.
        return std::nullopt;
    }

    // --- joc_info (§6.2.3) ---
    // §6.3.3.2's equation LOOKS ambiguous through a text extraction of the
    // published PDF - copy-pasted or machine-read text drops the exponent's
    // "-4" bias entirely, leaving what reads like (1 + y/32) * 2^x, which
    // does not agree with the clause's own stated range of [1; 8,75]: a real
    // DEE stream sends x = 4, y = 0, which that reading makes 16. Rendering
    // the actual page as an image (both V1.1.1 2016-07 and V1.2.1 2018-10,
    // identical in both) shows the real typesetting: the exponent is
    // (joc_clipgain_x_bits - 4), and the "1 +" is NOT distributed over the
    // multiplication. That reading matches the stated [1; 8,75] range
    // exactly at both ends (y=0 -> 1 for any x; x=7,y=31 -> 1+(31/32)*8 =
    // 8,75) and was confirmed empirically 2026-09-22 against the Dolby
    // Reference Player (dlbac3dec+dlboar) on DEE-produced streams carrying a
    // genuine non-unity clip gain: the player's reconstructed object PCM
    // matched this formula's prediction to within ~0.03 dB (limiter
    // disabled; 7 of 9 directly-comparable objects, the other two - Lb/Rb -
    // confounded by the OAR folding them into Ls/Rs at a 5.1.4 render
    // target), while the player's own BED output matched this project's
    // unscaled bed decode to bit-exact correlation (1.0000) regardless of
    // clip gain - i.e. the gain is applied to reconstructed OBJECT PCM only,
    // never to the bed. See docs/library/decoding.md for the full writeup.
    // Applied ONCE in reconstruct()'s own dispatcher, on the per-object PCM
    // it gets back from whichever of reconstruct_qmf/reconstruct_mdct_band it
    // calls - both of reconstruct()'s callers (decode_substream_core and, for
    // the 7-channel configs, decode_access_unit_core) already pass
    // FrameParameters through unchanged, so a single post-multiply there
    // covers everything with no duplication.
    const auto clipgain_x = r.read(3);
    const auto clipgain_y = r.read(5);
    const double clip_gain = 1.0 + (static_cast<double>(clipgain_y) / 32.0) *
                                        std::exp2(static_cast<double>(clipgain_x) - 4.0);
    const int seq_count = static_cast<int>(r.read(10));

    FrameParameters params;
    params.objects = objects;
    params.channels = channels;
    params.dmx_config_idx = dmx_config_idx;
    params.clip_gain = clip_gain;
    params.seq_count = seq_count;
    params.shapes.assign(static_cast<std::size_t>(objects), ObjectShape{});

    // Object 0's own fields, captured as scalars rather than read back from
    // `shapes` afterward - `objects` is always >= 1 (joc_num_objects_bits + 1)
    // so params.shapes is never empty, but a read through it later is exactly
    // the shape GCC's -Wnull-dereference cannot see through at -O3.
    int first_num_bands_idx = params.num_bands_idx;
    bool first_fine_quant = params.fine_quant;

    for (int object = 0; object < objects; ++object) {
        auto& shape = params.shapes[static_cast<std::size_t>(object)];
        shape.present = r.read(1) != 0;  // b_joc_obj_present
        if (!shape.present) {
            shape.data_points = 0;
            continue;
        }
        shape.num_bands_idx = static_cast<int>(r.read(3));
        shape.sparse = r.read(1) != 0;             // b_joc_sparse
        shape.fine_quant = r.read(1) != 0;         // joc_num_quant_idx
        // --- joc_data_point_info (§6.2.4) ---
        shape.steep = r.read(1) != 0;              // joc_slope_idx, Table 52
        shape.data_points = static_cast<int>(r.read(1)) + 1;
        if (shape.steep) {
            for (int dp = 0; dp < shape.data_points; ++dp) {
                // §6.3.4.4: joc_offset_ts = joc_offset_ts_bits + 1.
                shape.offset_ts[static_cast<std::size_t>(dp)] = static_cast<int>(r.read(5)) + 1;
            }
        }
        if (object == 0) {
            first_num_bands_idx = shape.num_bands_idx;
            first_fine_quant = shape.fine_quant;
        }
    }

    // The frame-wide fields stay meaningful for the uniform case every
    // in-repo caller works with; `shapes` is authoritative regardless.
    params.num_bands_idx = first_num_bands_idx;
    params.fine_quant = first_fine_quant;
    params.matrix.assign(params.coefficient_count(), 0.0);

    // --- joc_data (§6.2.5) ---
    for (int object = 0; object < objects; ++object) {
        const auto& shape = params.shapes[static_cast<std::size_t>(object)];
        if (!shape.present) {
            continue;
        }
        const int steps = quant_steps(shape.fine_quant);
        const int bands = shape.bands();
        // One offset walk per object rather than one per coefficient written
        // - parse fills channels * bands * data_points of them, and at()
        // re-walks every earlier object's sizes on each call. See
        // FrameParameters::ObjectMatrixView.
        const auto wview = params.object_view_mut(object);
        for (int dp = 0; dp < shape.data_points; ++dp) {
            if (shape.sparse) {
                // §6.2.5: one raw 3-bit channel index for band 0, then a
                // Huffman codeword per remaining band, then one coefficient
                // codeword per band. §6.6.2 Pseudocode 2 turns the pair into
                // a single named channel per band, every other channel
                // holding the sparse offset.
                const std::span<const HuffCode> idx_table =
                    channels == kNumChannels5X ? std::span<const HuffCode>{kIdx5ch}
                                               : std::span<const HuffCode>{kIdx7ch};
                std::array<int, 23> channel_idx{};  // kNumBands caps at 23
                channel_idx[0] = static_cast<int>(r.read(3));
                if (channel_idx[0] >= channels) {
                    return std::nullopt;
                }
                for (int band = 1; band < bands; ++band) {
                    const int value = huff_decode(idx_table, r);
                    if (value < 0) {
                        return std::nullopt;
                    }
                    channel_idx[static_cast<std::size_t>(band)] = value;
                }
                // §6.6.2 offset: 50 coarse / 100 fine, which is NOT the
                // quantizer's zero - both dequantize to about +0,4, so the
                // channels a band does not name still leak into the object.
                const int sparse_offset = shape.fine_quant ? 100 : 50;
                const std::span<const HuffCode> vec_table =
                    shape.fine_quant ? std::span<const HuffCode>{kVecFine}
                                     : std::span<const HuffCode>{kVecCoarse};
                for (int channel = 0; channel < channels; ++channel) {
                    for (int band = 0; band < bands; ++band) {
                        wview.at(dp, channel, band) =
                            dequantize(sparse_offset, shape.fine_quant);
                    }
                }
                // Pseudocode 2's coefficient differential is against
                // joc_mix_mtx_q[ch][pb-1] for the channel THIS band names -
                // which is the previous band's decoded value only if that
                // band named the same channel, and the sparse offset
                // otherwise, since that is what every unnamed channel holds.
                // A single running "previous" would carry a value across a
                // channel change that the clause never puts there.
                std::array<int, kMaxChannels> previous{};
                previous.fill(sparse_offset);
                for (int band = 0; band < bands; ++band) {
                    const int value = huff_decode(vec_table, r);
                    if (value < 0) {
                        return std::nullopt;
                    }
                    // Pseudocode 2 names the RAW transmitted index of the
                    // previous band here, not the reconstructed one - and
                    // joc_channel_idx_mod is a scalar recomputed each band,
                    // with no array of reconstructed values to accumulate
                    // from, so that is deliberate rather than a typo.
                    const int raw = channel_idx[static_cast<std::size_t>(band)];
                    const int named =
                        band == 0 ? raw
                                  : (channel_idx[static_cast<std::size_t>(band - 1)] + raw) %
                                        channels;
                    const int code =
                        (previous[static_cast<std::size_t>(named)] + value) % steps;
                    previous.fill(sparse_offset);
                    previous[static_cast<std::size_t>(named)] = code;
                    wview.at(dp, named, band) = dequantize(code, shape.fine_quant);
                }
            } else {
                // §6.6.2 Pseudocode 3 runs the differential the other way:
                // the decoder accumulates modulo nquant along the bands,
                // starting from nquant/2 - the quantizer's zero - so the
                // first band's codeword is the coefficient itself and every
                // later one is a step.
                const std::span<const HuffCode> table =
                    shape.fine_quant ? std::span<const HuffCode>{kMtxFine}
                                     : std::span<const HuffCode>{kMtxCoarse};
                for (int channel = 0; channel < channels; ++channel) {
                    int previous = steps / 2;
                    for (int band = 0; band < bands; ++band) {
                        const int difference = huff_decode(table, r);
                        if (difference < 0) {
                            return std::nullopt;
                        }
                        const int code = (previous + difference) % steps;
                        previous = code;
                        wview.at(dp, channel, band) = dequantize(code, shape.fine_quant);
                    }
                }
            }
        }
    }

    // At most a byte of padding_bits should remain (§6.2.1), same bound
    // libs/ac3/tests/oba/test_oba.cpp's own encode-side test holds build_payload to - a
    // corrupt object/band count that made this decode stop short leaves
    // more than that unaccounted for.
    if (r.overflowed() || payload.size() * 8 - r.bit_position() >= 8) {
        return std::nullopt;
    }
    return params;
}

namespace {

// The float32 transforms have no direct form: the direct evaluation is the
// spec's own statement of the transform and the oracle the fast path is
// validated against, so it stays double (ac3/core/mdct.hpp).
//
// reconstruct() still offers fast_mdct/fast_imdct = false, and
// libs/ac3/tests/oba/test_atmos.cpp passes exactly that - it is how this reconstruction
// is checked against the arithmetic the spec writes down. Dropping the option
// when the state went float32 would have made that test unable to ask its
// question, so the direct path widens into a local double buffer, transforms,
// and narrows back.
//
// The temporaries are on the DIRECT path only. DecoderConfig defaults both
// flags to true, so a real decode never takes this branch and never pays for
// them; a validation run does, and does not care.
void forward_512(std::span<const recon_scalar_t, 512> windowed,
                 std::span<recon_scalar_t, 256> coeffs, bool fast) {
    if (fast) {
        mdct512_forward(windowed, coeffs);
        return;
    }
    if constexpr (internal::kReferenceTransformAvailable) {
        std::array<double, 512> wide{};
        std::array<double, 256> narrow{};
        std::ranges::copy(windowed, wide.begin());
        mdct512_forward(wide, narrow, /*fast=*/false);
        for (std::size_t i = 0; i < narrow.size(); ++i) {
            coeffs[i] = static_cast<recon_scalar_t>(narrow[i]);
        }
    } else {
        // A profile with no direct form (profile.hpp) cannot be asked for it: the transform
        // the double entry point would have run here is the stub's, which asserts and fills
        // zeros, and that is what this does without naming the double transform. Naming it
        // kept 8,928 bytes of its tables (mdct.cpp's fast_mdct_tables<512, double> and
        // twiddles<double>) in the minimum-footprint image's .bss, for a branch that
        // cannot run there and a stream (Atmos object reconstruction in the MDCT domain)
        // that a part which plays the bed never takes.
        assert(false && "direct-form MDCT is absent from this build (ICLFORGE_MINIMAL_DECODER)");
        std::ranges::fill(coeffs, recon_scalar_t{0});
    }
}

void inverse_512(std::span<const recon_scalar_t, 256> coeffs,
                 std::span<recon_scalar_t, 512> x, bool fast) {
    if (fast) {
        imdct512_windowed(coeffs, x);
        return;
    }
    if constexpr (internal::kReferenceTransformAvailable) {
        std::array<double, 256> wide{};
        std::array<double, 512> out{};
        std::ranges::copy(coeffs, wide.begin());
        imdct512_windowed(wide, out, /*fast=*/false);
        for (std::size_t i = 0; i < out.size(); ++i) {
            x[i] = static_cast<recon_scalar_t>(out[i]);
        }
    } else {
        // As forward_512's: a decode refuses fast_imdct == false in this profile
        // (DecodeError::kNoReferenceTransform) long before it gets here.
        assert(false && "direct-form IMDCT is absent from this build (ICLFORGE_MINIMAL_DECODER)");
        std::ranges::fill(x, recon_scalar_t{0});
    }
}


// §6.6.5 Pseudocode 6, for one (object, channel, subband) at one timeslot,
// within a smooth-interpolation segment whose two endpoints are `previous`
// (joc_mix_mtx_prev) and this object's own `dq` (its one or two transmitted
// data points). `ts` is this object's own position in ITS frame's 24-
// timeslot window - see each caller for how it maps its own loop variable
// onto that window.
// `slots` is the frame's own QMF-timeslot count - kQmfTimeslots (24) for an
// ordinary six-block frame, 4/8/12 for a short syncframe (§E2.3.1.4, four
// timeslots to a 256-sample block). §6.6.5's windows scale with it: a
// one-data-point smooth ramp runs the whole frame, a two-point one splits it
// in half, and a steep shape's offset_ts values (§6.3.4.4, coded in
// timeslots) compare against ts unchanged - an offset at or past the frame's
// end simply never arrives inside it, so `previous` (or dq[0]) holds to the
// edge, which is the only reading a shortened window leaves.
// A template over the scalar so the MDCT-band path can run it in the
// decoder's own type: at double this is what it always was, operation for
// operation; at float (the minimum-footprint profile) it is the same ramp
// without a software divide per (object, channel, subband) per block on the
// single-precision FPU that profile targets.
template <typename Scalar>
[[nodiscard]] Scalar interpolate(const ObjectShape& shape, Scalar previous,
                                 const std::array<Scalar, kMaxDataPoints>& dq, int ts, int slots) {
    if (!shape.steep) {
        if (shape.data_points == 1) {
            return previous + static_cast<Scalar>(ts + 1) * (dq[0] - previous) /
                                  static_cast<Scalar>(slots);
        }
        const int half = slots / 2;
        if (ts < half) {
            return previous +
                   static_cast<Scalar>(ts + 1) * (dq[0] - previous) / static_cast<Scalar>(half);
        }
        return dq[0] + static_cast<Scalar>(ts - half + 1) * (dq[1] - dq[0]) /
                           static_cast<Scalar>(slots - half);
    }
    if (ts < shape.offset_ts[0]) {
        return previous;
    }
    if (shape.data_points == 1 || ts < shape.offset_ts[1]) {
        return dq[0];
    }
    return dq[1];
}

// §6.6.5's ramp with its per-block fractions resolved once. interpolate()
// above divides on every call - (ts + 1) / slots, or the half-frame
// equivalents - and the MDCT-band mixing calls it once per (object, channel,
// subband) per block, some eleven thousand times a frame; on the
// single-precision FPU the minimum-footprint profile targets each divide is a
// short software sequence. At float the three fractions are formed once per
// block and the ramp is a multiply-add, which is the same ramp to float
// rounding. At double this is interpolate() itself, so a double
// reconstruction is unchanged to the bit.
template <typename Scalar>
struct RampFractions {
    Scalar whole{0};        // (ts + 1) / slots, the single-data-point ramp
    Scalar first_half{0};   // (ts + 1) / half
    Scalar second_half{0};  // (ts - half + 1) / (slots - half)
};

template <typename Scalar>
[[nodiscard]] RampFractions<Scalar> ramp_fractions(int ts, int slots) {
    const int half = slots / 2;
    return RampFractions<Scalar>{
        .whole = static_cast<Scalar>(ts + 1) / static_cast<Scalar>(slots),
        .first_half = static_cast<Scalar>(ts + 1) / static_cast<Scalar>(half),
        .second_half = static_cast<Scalar>(ts - half + 1) / static_cast<Scalar>(slots - half)};
}

template <typename Scalar>
[[nodiscard]] Scalar interpolate_ramp(const ObjectShape& shape, Scalar previous, Scalar dq0,
                                      Scalar dq1, const RampFractions<Scalar>& fraction, int ts,
                                      int slots) {
    if constexpr (std::is_same_v<Scalar, float>) {
        if (!shape.steep) {
            if (shape.data_points == 1) {
                return previous + fraction.whole * (dq0 - previous);
            }
            if (ts < slots / 2) {
                return previous + fraction.first_half * (dq0 - previous);
            }
            return dq0 + fraction.second_half * (dq1 - dq0);
        }
        if (ts < shape.offset_ts[0]) {
            return previous;
        }
        if (shape.data_points == 1 || ts < shape.offset_ts[1]) {
            return dq0;
        }
        return dq1;
    } else {
        const std::array<Scalar, kMaxDataPoints> dq = {dq0, dq1};
        return interpolate<Scalar>(shape, previous, dq, ts, slots);
    }
}

// The widest parameter-band count Table 50 allows, for the per-object
// coefficient scratch the mixing loop below fills once per block.
constexpr std::size_t kMaxParameterBands = static_cast<std::size_t>(kNumBands.back());

// The frame's shapes, for the six-block QMF frame that may come after it. `ramped` says whether
// this one had a frame to ramp from; only keep_frame below says so, because only that keeps what
// it ramped from. After any other, the next frame holds this one's last data point.
void keep_shapes(const FrameParameters& params, bool ramped, ReconstructionState& state) {
    state.previous_shapes.resize(static_cast<std::size_t>(params.objects));
    for (int object = 0; object < params.objects; ++object) {
        state.previous_shapes[static_cast<std::size_t>(object)] = params.shape(object);
    }
    state.previous_ramped = ramped;
}

// Domain::kMdctBand. Per-object band count, quantizer, sparse mode,
// interpolation slope and data-point count - everything parse_payload can
// now produce - applied inside the same block-granular MDCT reconstruction
// this domain has always used. `previous_matrix` is kept per QMF SUBBAND
// rather than per parameter band (objects * channels * kQmfSubbands), which
// is what lets an object change its band count from one frame to the next
// and still have something meaningful to ramp from.
[[nodiscard]] std::vector<std::vector<float>> reconstruct_mdct_band(
    std::span<const std::span<const float>> bed, const FrameParameters& params,
    ReconstructionState& state, bool fast_mdct, bool fast_imdct) {
    const int objects = params.objects;
    const int channels = params.channels;
    // The frame's own length, from the bed itself: an ordinary frame is six
    // 256-sample blocks, a short syncframe (§E2.3.1.4) one, two or three.
    // Everything below that used to count to kBlocksPerFrame/kSamplesPerFrame
    // counts to these instead; at six blocks every value is identical to what
    // the fixed constants produced, so the ordinary path is unchanged.
    const int frame_samples = static_cast<int>(bed[0].size());
    const int nblocks = frame_samples / kSamplesPerBlock;
    const int slots = nblocks * (kQmfTimeslots / kBlocksPerFrame);

    // §6.3.3.3: no ramp on the first frame or right after a splice, and
    // equally none if the previous frame's matrix does not even have the
    // same shape to ramp from (an object or channel count change this
    // project's own AtmosEncoder never makes mid-stream, but a general JOC
    // stream could in principle) - both collapse to "this frame's matrix
    // applies to the whole frame outright", the same as ReconstructionState's
    // own default-constructed (never-reconstructed-before) state.
    const std::size_t previous_size = static_cast<std::size_t>(objects) *
                                      static_cast<std::size_t>(channels) *
                                      static_cast<std::size_t>(kQmfSubbands);
    const bool has_ramp = params.seq_count != 0 && state.previous_objects == objects &&
                          state.previous_channels == channels &&
                          state.previous_matrix.size() == previous_size;
    if (state.previous_matrix.size() != previous_size) {
        state.previous_matrix.assign(previous_size, 0.0);
    }

    if (static_cast<int>(state.object_history.size()) != objects) {
        // A changed object count invalidates any old per-object history
        // anyway (index i no longer names the same object), so this also
        // covers the very first call, where object_history starts empty.
        state.object_history.assign(static_cast<std::size_t>(objects), {});
    }

    // The per-object scratches follow the same count. They hold nothing
    // between calls - every entry is written before it is read within one
    // reconstruct() - so unlike the history above this is purely about not
    // provisioning for objects the stream does not carry.
    if (static_cast<int>(state.object_mdct_scratch.size()) != objects) {
        state.object_mdct_scratch.assign(static_cast<std::size_t>(objects), {});
        state.synth_scratch.assign(static_cast<std::size_t>(objects), {});
    }

    std::vector<std::vector<float>> out(
        static_cast<std::size_t>(objects),
        std::vector<float>(static_cast<std::size_t>(frame_samples)));

    auto& bed_mdct = state.bed_mdct_scratch;
    auto& time = state.time_scratch;
    auto& windowed = state.windowed_scratch;
    auto& object_mdct = state.object_mdct_scratch;
    auto& x = state.synth_scratch;

    // The mixing below runs in the decoder's own scalar. params.matrix is
    // double whatever the build - it is the parsed, dequantised matrix, part
    // of the public FrameParameters - so a float decoder narrows it ONCE per
    // frame here rather than once per read: at 2 reads per (object, channel,
    // subband) per block that is 23,000 narrowings a frame, each a software
    // routine on the FPU the minimum-footprint profile targets. A double
    // decoder reads the matrix directly, as it always did.
    using Scalar = internal::decode_scalar_t;
    // Every scalar but double reads the narrowed copy; the fixed-point tier
    // converts each read from it.
    constexpr bool kNarrowed = !std::is_same_v<Scalar, double>;
    if constexpr (kNarrowed) {
        state.matrix_scratch.resize(params.matrix.size());
        for (std::size_t i = 0; i < params.matrix.size(); ++i) {
            state.matrix_scratch[i] = static_cast<float>(params.matrix[i]);
        }
    }
    // One object's coefficient, from whichever copy this build reads.
    // `base` is the object's offset into the matrix and `nbands` its band
    // count - the same index arithmetic as FrameParameters::ObjectMatrixView,
    // which the double branch simply is.
    const auto coefficient = [&](FrameParameters::ObjectMatrixView view, std::size_t base,
                                 int nbands, int data_point, int ch, int band) -> Scalar {
        if constexpr (kNarrowed) {
            // The cast is a no-op here and exists for the OTHER build: this
            // lambda is not a template, so a double decoder still checks this
            // branch, where a float would otherwise promote implicitly and
            // -Wdouble-promotion (clang, -Werror) refuses it.
            return static_cast<Scalar>(
                state.matrix_scratch[base + ((static_cast<std::size_t>(data_point) *
                                                  static_cast<std::size_t>(channels) +
                                              static_cast<std::size_t>(ch)) *
                                             static_cast<std::size_t>(nbands)) +
                                     static_cast<std::size_t>(band)]);
        } else {
            // Explicit for the same reason as the cast above: the fixed-point
            // tier's Scalar converts from double only by name, and this
            // branch is checked in that build too.
            return static_cast<Scalar>(view.at(data_point, ch, band));
        }
    };

    for (int block = 0; block < nblocks; ++block) {
        ICLFORGE_ZONE_SCOPED_N("joc_block");
        // --- analyze this block of the downmix, one MDCT per bed channel ---
        // Only block 0 ever reads negative indices (into the previous
        // frame's tail); every later block's window sits entirely inside
        // THIS frame's own already-decoded samples.
        // Gather-and-window one channel into lane `lane` of the windowed
        // scratch. Split out so the batched and one-at-a-time paths below
        // share it verbatim rather than restating the §7.9.4 window walk.
        const auto gather_and_window = [&](int ch, std::size_t lane) {
            for (int n = 0; n < 512; ++n) {
                const int index = block * kSamplesPerBlock + n - 256;
                time[static_cast<std::size_t>(n)] =
                    index >= 0
                        ? static_cast<recon_scalar_t>(
                              bed[static_cast<std::size_t>(ch)][static_cast<std::size_t>(index)])
                        : state.bed_history[static_cast<std::size_t>(ch)]
                                           [static_cast<std::size_t>(256 + index)];
            }
            apply_analysis_window(time, windowed[lane]);
        };
        // Four channels' forward transforms at a time (SIMD batched MDCT
        // 4c), the forward twin of the object loop's batching below:
        // mdct512_forward_batch4 checks has_avx2() internally and falls
        // back to four ordinary calls, so this is bit-identical either
        // way. channels is kNumChannels5X = 5, so this is one batch of
        // four plus one ordinary call; mode=reference (fast_mdct false)
        // never batches, exactly as the object loop does not.
        int bed_ch = 0;
        ICLFORGE_ZONE_BEGIN(analysis_zone, "joc_bed_analysis");
        while (bed_ch < channels) {
            if (fast_mdct && bed_ch + 4 <= channels) {
                for (std::size_t lane = 0; lane < 4; ++lane) {
                    gather_and_window(bed_ch + static_cast<int>(lane), lane);
                }
                mdct512_forward_batch4(windowed[0], windowed[1], windowed[2], windowed[3],
                                       bed_mdct[static_cast<std::size_t>(bed_ch)],
                                       bed_mdct[static_cast<std::size_t>(bed_ch + 1)],
                                       bed_mdct[static_cast<std::size_t>(bed_ch + 2)],
                                       bed_mdct[static_cast<std::size_t>(bed_ch + 3)]);
                bed_ch += 4;
                continue;
            }
            gather_and_window(bed_ch, 0);
            forward_512(windowed[0], bed_mdct[static_cast<std::size_t>(bed_ch)], fast_mdct);
            ++bed_ch;
        }
        ICLFORGE_ZONE_END(analysis_zone);

        // §6.6.5 counts in QMF timeslots, four to a 256-sample block. Taking
        // each block's LAST timeslot keeps the smooth single-data-point case
        // exactly the (block + 1) / nblocks ramp this used to compute, and
        // atmos.cpp's own bed ramp still agrees with it - at any nblocks,
        // since both sides scale off the same frame length.
        const int ts = (block + 1) * slots / nblocks - 1;

        // §6.6.6 spectrum accumulation, unchanged, but into
        // object_mdct[object] rather than a single shared scratch: every
        // present object's spectrum now coexists once this pass finishes,
        // which is what lets the synthesis pass below batch four at a time
        // instead of one at a time (batched SIMD kernels).
        // Absent objects drain their overlap tail immediately here, same as
        // before, and never enter `present` below - synthesis only ever
        // runs on objects that actually have a spectrum to transform.
        std::array<int, kMaxObjects> present{};
        int n_present = 0;
        ICLFORGE_ZONE_BEGIN(mix_zone, "joc_mix");
        for (int object = 0; object < objects; ++object) {
            const auto shape = params.shape(object);
            if (!shape.present) {
                // Nothing was coded for this object this frame. Its overlap
                // tail still has to drain, or the next frame it reappears in
                // would start from a stale one.
                auto& pcm = out[static_cast<std::size_t>(object)];
                auto& history = state.object_history[static_cast<std::size_t>(object)];
                for (int n = 0; n < kSamplesPerBlock; ++n) {
                    pcm[static_cast<std::size_t>(block * kSamplesPerBlock + n)] =
                        static_cast<float>(2.0F * history[static_cast<std::size_t>(n)]);
                    history[static_cast<std::size_t>(n)] = 0.0;
                }
                continue;
            }
            present[static_cast<std::size_t>(n_present++)] = object;
            // One offset walk per object per block instead of one per
            // coefficient read - see FrameParameters::ObjectMatrixView.
            const auto view = params.object_view(object);
            const std::size_t base = params.object_offset(object);
            const int nbands = shape.bands();
            const auto& mapping = kSubbandToBand[static_cast<std::size_t>(shape.num_bands_idx)];

            // --- §6.6.6: this object's spectrum is a per-band linear
            // combination of the downmix's ---
            //
            // band (and therefore each channel's mixing coefficient m) is
            // constant across the 4 MDCT bins one QMF subband covers - the
            // interpolation/ramp state a bin's own coefficient depends on is
            // keyed by (object, channel, subband), never by bin. The loop
            // below computes each channel's m once per subband and reuses
            // it across those 4 bins instead of recomputing an identical
            // value 4 times; the per-bin summation itself (order, operands)
            // is untouched, so this is the same arithmetic, done less often.
            // The two data points of every (channel, band), read once per
            // object per block rather than once per subband: a band spans
            // several subbands, and the index arithmetic behind each read
            // cost more than the ramp it fed. The values are the same reads.
            std::array<std::array<Scalar, kMaxChannels>, kMaxParameterBands> dq0{};
            std::array<std::array<Scalar, kMaxChannels>, kMaxParameterBands> dq1{};
            for (int band = 0; band < nbands; ++band) {
                const auto ub = static_cast<std::size_t>(band);
                for (int ch = 0; ch < channels; ++ch) {
                    const auto uc = static_cast<std::size_t>(ch);
                    dq0[ub][uc] = coefficient(view, base, nbands, 0, ch, band);
                    dq1[ub][uc] = shape.data_points > 1
                                      ? coefficient(view, base, nbands, 1, ch, band)
                                      : dq0[ub][uc];
                }
            }
            const RampFractions<Scalar> fraction = ramp_fractions<Scalar>(ts, slots);
            const std::size_t previous_base =
                static_cast<std::size_t>(object) * static_cast<std::size_t>(channels) *
                static_cast<std::size_t>(kQmfSubbands);
            std::array<Scalar, kMaxChannels> m{};
            for (int subband = 0; subband < kQmfSubbands; ++subband) {
                const auto band = static_cast<std::size_t>(mapping[static_cast<std::size_t>(subband)]);
                for (int ch = 0; ch < channels; ++ch) {
                    const auto uc = static_cast<std::size_t>(ch);
                    if (!has_ramp) {
                        m[uc] = shape.data_points > 1 ? dq1[band][uc] : dq0[band][uc];
                        continue;
                    }
                    const std::size_t previous_index =
                        previous_base + uc * static_cast<std::size_t>(kQmfSubbands) +
                        static_cast<std::size_t>(subband);
                    const Scalar previous =
                        static_cast<Scalar>(state.previous_matrix[previous_index]);
                    m[uc] = interpolate_ramp<Scalar>(shape, previous, dq0[band][uc], dq1[band][uc],
                                                     fraction, ts, slots);
                }
                for (int bin = subband * 4; bin < subband * 4 + 4; ++bin) {
                    Scalar sum{0};
                    for (int ch = 0; ch < channels; ++ch) {
                        sum += m[static_cast<std::size_t>(ch)] *
                               static_cast<Scalar>(bed_mdct[static_cast<std::size_t>(ch)]
                                                           [static_cast<std::size_t>(bin)]);
                    }
                    object_mdct[static_cast<std::size_t>(object)][static_cast<std::size_t>(bin)] =
                        static_cast<recon_scalar_t>(sum);
                }
            }
        }
        ICLFORGE_ZONE_END(mix_zone);

        // --- synthesize, same overlap-add eac3_decoder.cpp's own channel
        // reconstruction uses --- four present objects at a time via
        // imdct512_windowed_batch4 (batched SIMD kernels: it
        // internally checks has_avx2() and falls back to four ordinary
        // calls when there is no AVX2 tier, so this is bit-identical to the
        // scalar loop either way, just potentially slower without AVX2),
        // batching only ever applies to the fast fold - fast_imdct==false
        // (mode=reference) always takes the one-at-a-time branch below, at
        // every present object, exactly as it always has.
        int idx = 0;
        ICLFORGE_ZONE_BEGIN(synthesis_zone, "joc_synthesis");
        while (idx < n_present) {
            if (fast_imdct && idx + 4 <= n_present) {
                const int o0 = present[static_cast<std::size_t>(idx)];
                const int o1 = present[static_cast<std::size_t>(idx + 1)];
                const int o2 = present[static_cast<std::size_t>(idx + 2)];
                const int o3 = present[static_cast<std::size_t>(idx + 3)];
                imdct512_windowed_batch4(object_mdct[static_cast<std::size_t>(o0)],
                                         object_mdct[static_cast<std::size_t>(o1)],
                                         object_mdct[static_cast<std::size_t>(o2)],
                                         object_mdct[static_cast<std::size_t>(o3)],
                                         x[static_cast<std::size_t>(o0)],
                                         x[static_cast<std::size_t>(o1)],
                                         x[static_cast<std::size_t>(o2)],
                                         x[static_cast<std::size_t>(o3)]);
                idx += 4;
                continue;
            }
            const int o = present[static_cast<std::size_t>(idx)];
            inverse_512(object_mdct[static_cast<std::size_t>(o)],
                        x[static_cast<std::size_t>(o)], fast_imdct);
            ++idx;
        }

        for (int i = 0; i < n_present; ++i) {
            const int object = present[static_cast<std::size_t>(i)];
            auto& pcm = out[static_cast<std::size_t>(object)];
            auto& history = state.object_history[static_cast<std::size_t>(object)];
            const auto& xo = x[static_cast<std::size_t>(object)];
            for (int n = 0; n < kSamplesPerBlock; ++n) {
                pcm[static_cast<std::size_t>(block * kSamplesPerBlock + n)] = static_cast<float>(
                    2.0F * (xo[static_cast<std::size_t>(n)] + history[static_cast<std::size_t>(n)]));
                history[static_cast<std::size_t>(n)] = xo[static_cast<std::size_t>(256 + n)];
            }
        }
        ICLFORGE_ZONE_END(synthesis_zone);
    }

    for (int ch = 0; ch < channels; ++ch) {
        for (int n = 0; n < 256; ++n) {
            state.bed_history[static_cast<std::size_t>(ch)][static_cast<std::size_t>(n)] =
                static_cast<recon_scalar_t>(
                    bed[static_cast<std::size_t>(ch)]
                       [static_cast<std::size_t>(frame_samples - 256 + n)]);
        }
    }
    // §6.6.5's own tail: joc_mix_mtx_prev takes the LAST data point, per
    // subband rather than per parameter band, so a band-count change next
    // frame still has something to ramp from.
    for (int object = 0; object < objects; ++object) {
        const auto shape = params.shape(object);
        const auto& mapping = kSubbandToBand[static_cast<std::size_t>(shape.num_bands_idx)];
        // One offset walk per object, not one per (channel, subband) -
        // see FrameParameters::ObjectMatrixView.
        const auto wb_view = params.object_view(object);
        const std::size_t wb_base = params.object_offset(object);
        const int wb_bands = shape.bands();
        for (int ch = 0; ch < channels; ++ch) {
            for (int subband = 0; subband < kQmfSubbands; ++subband) {
                const std::size_t index =
                    (static_cast<std::size_t>(object) * static_cast<std::size_t>(channels) +
                     static_cast<std::size_t>(ch)) *
                        static_cast<std::size_t>(kQmfSubbands) +
                    static_cast<std::size_t>(subband);
                state.previous_matrix[index] = static_cast<recon_scalar_t>(
                    shape.present ? coefficient(wb_view, wb_base, wb_bands, shape.data_points - 1,
                                                ch, mapping[static_cast<std::size_t>(subband)])
                                  : Scalar{0});
            }
        }
    }
    state.previous_objects = objects;
    state.previous_channels = channels;
    keep_shapes(params, false, state);

    return out;
}

// Domain::kQmf. §6.6.6 as written: analyse the downmix into §7.1's 64
// complex subbands, take the per-band linear combination there, synthesise
// each object back. Always kNumChannels5X channels: QmfState::bed is sized
// to it, matching the one downmix width a licensed decoder ever runs this
// domain against (Table 47's 7-channel configurations need Lb/Rb from a
// dependent substream no caller of this function has in hand).
//
// One timeslot at a time rather than a frame at a time. The frame's worth
// of subband values would be 5 channels x 24 timeslots x 64 bins x 2 -
// 123 KB of scratch to hold something each object consumes immediately, so
// nothing here is buffered that does not have to be.
//
// `previous_matrix`/`older_matrix` are kept per QMF SUBBAND, the same
// reasoning reconstruct_mdct_band's own comment gives: a per-object band
// count or data-point count is free to change frame to frame, and
// subband-resolution storage never has to reinterpret what an old value
// meant under a band layout that no longer applies.
// Short syncframes (§E2.3.1.4). The 24-slot path below splits its emitted
// timeslots into "this frame's" and "the previous frame's tail" around
// kQmfDelaySlots - a split that stops describing anything once the frame's
// own slot count (4, 8 or 12 here) no longer exceeds the delay: a one-block
// frame's every emitted slot belongs to audio from TWO OR MORE frames back.
// So this path makes the delay explicit instead of approximating around it:
// each frame SCHEDULES its per-timeslot mixing coefficients - the same
// §6.6.5 interpolation, over its own slot count - into a FIFO, and each
// emitted timeslot applies the coefficients scheduled kQmfDelaySlots
// earlier, so the matrix rides the same delay line as the audio it applies
// to. The 24-slot path needs no schedule: only the previous frame is ever in
// its delay line, and that frame's shapes and data points say what every one
// of its timeslots was mixed with.
[[nodiscard]] std::vector<std::vector<float>> reconstruct_qmf_short(
    std::span<const std::span<const float>> bed, const FrameParameters& params,
    ReconstructionState& state, const int slots) {
    const int objects = params.objects;

    if (!state.qmf) {
        state.qmf = std::make_unique<ReconstructionState::QmfState>();
    }
    auto& qmf = *state.qmf;
    if (static_cast<int>(qmf.objects.size()) != objects) {
        // A changed object count means index i no longer names the same
        // object: neither a filterbank tail nor a scheduled coefficient set
        // is worth keeping (see reconstruct_mdct_band's own reasoning).
        qmf.objects.assign(static_cast<std::size_t>(objects), dsp::QmfSynthesis{});
        qmf.pending.clear();
    }

    const std::size_t coeffs = static_cast<std::size_t>(objects) *
                               static_cast<std::size_t>(kNumChannels5X) *
                               static_cast<std::size_t>(kQmfSubbands);
    const bool has_ramp = params.seq_count != 0 && state.previous_objects == objects &&
                          state.previous_channels == kNumChannels5X &&
                          state.previous_matrix.size() == coeffs;
    if (state.previous_matrix.size() != coeffs) {
        state.previous_matrix.assign(coeffs, 0.0);
    }

    // --- schedule this frame's per-timeslot coefficients --------------------
    for (int ts = 0; ts < slots; ++ts) {
        std::vector<double> mix(coeffs, 0.0);
        for (int object = 0; object < objects; ++object) {
            const auto shape = params.shape(object);
            if (!shape.present) {
                continue;  // silent contribution - the zeros stand
            }
            const auto view = params.object_view(object);
            const auto& mapping = kSubbandToBand[static_cast<std::size_t>(shape.num_bands_idx)];
            // §6.6.5's rule for this object at this timeslot - `interpolate` above says it
            // for one coefficient; nothing in it depends on the channel or the subband, so
            // it is settled once here and each channel's 64 coefficients are one loop of
            // qmf_mix (the same rows reconstruct_qmf uses) with nothing to decide inside it.
            // Each loop performs the operations `interpolate` performs, in its order, so the
            // coefficients are bit-identical.
            const qmf_mix::ShortRamp ramp = qmf_mix::short_ramp(has_ramp, shape, ts, slots);
            const auto bands = static_cast<std::size_t>(view.bands);
            for (int ch = 0; ch < kNumChannels5X; ++ch) {
                const auto c = static_cast<std::size_t>(ch);
                const std::size_t row = (static_cast<std::size_t>(object) *
                                             static_cast<std::size_t>(kNumChannels5X) +
                                         c) *
                                        static_cast<std::size_t>(kQmfSubbands);
                const double* const dq0 = view.base + c * bands;
                const double* const dq1 =
                    shape.data_points > 1
                        ? view.base + (static_cast<std::size_t>(view.channels) + c) * bands
                        : nullptr;
                qmf_mix::short_row(ramp, mix.data() + row, dq0, dq1, view.bands, mapping.data(),
                                   state.previous_matrix.data() + row);
            }
        }
        qmf.pending.push_back(std::move(mix));
    }
    // First frame: nothing was scheduled kQmfDelaySlots ago, so the delay
    // line primes with this frame's own first coefficients - "the first
    // matrix applies from the start", which is what the 24-slot path's
    // no-ramp first frame does too.
    while (qmf.pending.size() < static_cast<std::size_t>(slots + dsp::kQmfDelaySlots)) {
        qmf.pending.push_front(std::vector<double>(qmf.pending.front()));
    }

    // --- emit ---------------------------------------------------------------
    std::vector<std::vector<float>> out(
        static_cast<std::size_t>(objects),
        std::vector<float>(static_cast<std::size_t>(slots) * dsp::kQmfHop));

    for (int slot = 0; slot < slots; ++slot) {
        for (int ch = 0; ch < kNumChannels5X; ++ch) {
            const std::span<const float, dsp::kQmfHop> hop{
                bed[static_cast<std::size_t>(ch)].data() + slot * dsp::kQmfHop,
                static_cast<std::size_t>(dsp::kQmfHop)};
            qmf.bed[static_cast<std::size_t>(ch)].push(hop,
                                                       qmf.bed_real[static_cast<std::size_t>(ch)],
                                                       qmf.bed_imag[static_cast<std::size_t>(ch)]);
        }
        const std::vector<double>& mix = qmf.pending.front();
        for (int object = 0; object < objects; ++object) {
            auto& synth = qmf.objects[static_cast<std::size_t>(object)];
            // §6.6.6's sum over the five bed channels, from zero and in channel order, a
            // pair of subbands at a time (qmf_mix::combine_rows, as reconstruct_qmf's).
            std::array<const double*, kNumChannels5X> rows{};
            for (int ch = 0; ch < kNumChannels5X; ++ch) {
                rows[static_cast<std::size_t>(ch)] =
                    mix.data() + ((static_cast<std::size_t>(object) *
                                       static_cast<std::size_t>(kNumChannels5X) +
                                   static_cast<std::size_t>(ch)) *
                                  static_cast<std::size_t>(kQmfSubbands));
            }
            qmf_mix::combine_rows(rows, qmf.bed_real, qmf.bed_imag, qmf.object_real.data(),
                                  qmf.object_imag.data());
            const std::span<float, dsp::kQmfHop> emitted{
                out[static_cast<std::size_t>(object)].data() + slot * dsp::kQmfHop,
                static_cast<std::size_t>(dsp::kQmfHop)};
            synth.pull(qmf.object_real, qmf.object_imag, emitted);
        }
        qmf.pending.pop_front();
    }

    // §6.6.5's own tail, same as both other paths: joc_mix_mtx_prev takes
    // the LAST data point, per subband.
    for (int object = 0; object < objects; ++object) {
        const auto shape = params.shape(object);
        const auto& mapping = kSubbandToBand[static_cast<std::size_t>(shape.num_bands_idx)];
        const auto tail_view = params.object_view(object);
        for (int ch = 0; ch < kNumChannels5X; ++ch) {
            for (int subband = 0; subband < kQmfSubbands; ++subband) {
                const std::size_t index =
                    (static_cast<std::size_t>(object) * static_cast<std::size_t>(kNumChannels5X) +
                     static_cast<std::size_t>(ch)) *
                        static_cast<std::size_t>(kQmfSubbands) +
                    static_cast<std::size_t>(subband);
                state.previous_matrix[index] =
                    static_cast<recon_scalar_t>(shape.present ? tail_view.at(shape.data_points - 1, ch,
                                                 mapping[static_cast<std::size_t>(subband)])
                                  : 0.0);
            }
        }
    }
    state.previous_objects = objects;
    state.previous_channels = kNumChannels5X;
    keep_shapes(params, false, state);

    return out;
}

using qmf_mix::MixRule;
using qmf_mix::TailSource;

// One data point of every object as ReconstructionState keeps it: a value for each (object,
// channel, subband), so that a later frame can use it whatever bands that frame has. `matrix` is
// params.matrix, or that matrix narrowed.
template <typename Scalar>
void keep_data_point(const FrameParameters& params, const Scalar* matrix, bool last,
                     std::vector<recon_scalar_t>& into) {
    constexpr auto kChannels = static_cast<std::size_t>(kNumChannels5X);
    constexpr auto kWidth = static_cast<std::size_t>(kQmfSubbands);
    into.assign(static_cast<std::size_t>(params.objects) * kChannels * kWidth, 0.0F);
    for (int object = 0; object < params.objects; ++object) {
        const auto shape = params.shape(object);
        if (!shape.present) {
            continue;
        }
        const auto& mapping = kSubbandToBand[static_cast<std::size_t>(shape.num_bands_idx)];
        const auto bands = static_cast<std::size_t>(shape.bands());
        const std::size_t point = last ? static_cast<std::size_t>(shape.data_points - 1) : 0;
        const Scalar* row = matrix + params.object_offset(object) + point * kChannels * bands;
        recon_scalar_t* kept = into.data() + static_cast<std::size_t>(object) * kChannels * kWidth;
        for (std::size_t ch = 0; ch < kChannels; ++ch, row += bands, kept += kWidth) {
            for (std::size_t k = 0; k < kWidth; ++k) {
                kept[k] = static_cast<recon_scalar_t>(row[mapping[k]]);
            }
        }
    }
}

// What the next six-block frame needs of this one: what it ramped from, its shapes, and its data
// points. `ramped` is whether it had a frame to ramp from.
template <typename Scalar>
void keep_frame(const FrameParameters& params, const Scalar* matrix, bool ramped,
                ReconstructionState& state) {
    std::swap(state.older_matrix, state.previous_matrix);
    std::swap(state.older_shapes, state.previous_shapes);
    keep_data_point(params, matrix, true, state.previous_matrix);
    keep_shapes(params, ramped, state);
    if (std::ranges::any_of(state.previous_shapes,
                            [](const ObjectShape& shape) { return shape.data_points > 1; })) {
        keep_data_point(params, matrix, false, state.previous_first);
    } else {
        state.previous_first.clear();
    }
    state.previous_objects = params.objects;
    state.previous_channels = kNumChannels5X;
}

// Which of the matrices keep_frame left a tail_ramp source is.
[[nodiscard]] const recon_scalar_t* tail_matrix(const ReconstructionState& state,
                                                TailSource source) {
    switch (source) {
        case TailSource::kOlder:
            return state.older_matrix.data();
        case TailSource::kFirst:
            return state.previous_first.data();
        case TailSource::kNothing:
        case TailSource::kLast:
            break;
    }
    return state.previous_matrix.data();
}

// Whether the frame before this one is known, so that its delayed tail can be finished as it
// was sent: the same objects, by the same downmix.
[[nodiscard]] bool tail_known(const FrameParameters& params, const ReconstructionState& state) {
    return state.previous_objects == params.objects &&
           state.previous_channels == kNumChannels5X &&
           state.previous_shapes.size() == static_cast<std::size_t>(params.objects);
}

[[nodiscard]] std::vector<std::vector<float>> reconstruct_qmf(
    std::span<const std::span<const float>> bed, const FrameParameters& params,
    ReconstructionState& state) {
    static_assert(dsp::kQmfSlotsPerFrame * dsp::kQmfHop == kSamplesPerFrame,
                  "the QMF hop has to divide the frame exactly");

    // A short syncframe takes the explicit-delay path above.
    if (const int slots = static_cast<int>(bed[0].size()) / dsp::kQmfHop;
        slots != dsp::kQmfSlotsPerFrame) {
        return reconstruct_qmf_short(bed, params, state, slots);
    }

    const int objects = params.objects;

    if (!state.qmf) {
        state.qmf = std::make_unique<ReconstructionState::QmfState>();
    }
    auto& qmf = *state.qmf;
    if (static_cast<int>(qmf.objects.size()) != objects) {
        // Same reasoning as object_history above: a changed object count
        // means index i no longer names the same object, so its filterbank
        // tail is not worth keeping either.
        qmf.objects.assign(static_cast<std::size_t>(objects), dsp::QmfSynthesis{});
    }

    const std::size_t previous_size = static_cast<std::size_t>(objects) *
                                      static_cast<std::size_t>(kNumChannels5X) *
                                      static_cast<std::size_t>(kQmfSubbands);
    const bool has_previous = params.seq_count != 0 && state.previous_objects == objects &&
                              state.previous_channels == kNumChannels5X &&
                              state.previous_matrix.size() == previous_size;
    const bool has_tail = tail_known(params, state);
    if (state.previous_matrix.size() != previous_size) {
        state.previous_matrix.assign(previous_size, 0.0);
    }

    std::vector<std::vector<float>> out(
        static_cast<std::size_t>(objects),
        std::vector<float>(static_cast<std::size_t>(kSamplesPerFrame)));

    for (int slot = 0; slot < dsp::kQmfSlotsPerFrame; ++slot) {
        for (int ch = 0; ch < kNumChannels5X; ++ch) {
            const std::span<const float, dsp::kQmfHop> hop{
                bed[static_cast<std::size_t>(ch)].data() + slot * dsp::kQmfHop,
                static_cast<std::size_t>(dsp::kQmfHop)};
            qmf.bed[static_cast<std::size_t>(ch)].push(hop,
                                                       qmf.bed_real[static_cast<std::size_t>(ch)],
                                                       qmf.bed_imag[static_cast<std::size_t>(ch)]);
        }

        // §6.6.5's ramp, but over the timeslots this call actually EMITS
        // rather than the ones it analyses. The pair's kQmfDelay means the
        // first kQmfDelaySlots of them carry the previous frame's audio, so
        // they finish out THAT frame's own ramp, by that frame's shapes; only
        // the rest belong to the frame just parsed. Getting this wrong is
        // silent - it just applies every matrix 576 samples early on 37% of
        // the audio - which is why the two cases are spelled out.
        const bool previous_frame = slot < dsp::kQmfDelaySlots;
        const int ts = previous_frame ? dsp::kQmfSlotsPerFrame - dsp::kQmfDelaySlots + slot
                                      : slot - dsp::kQmfDelaySlots;

        for (int object = 0; object < objects; ++object) {
            const auto shape = params.shape(object);
            auto& synth = qmf.objects[static_cast<std::size_t>(object)];
            const auto object_base = (static_cast<std::size_t>(object) *
                                      static_cast<std::size_t>(kNumChannels5X)) *
                                     static_cast<std::size_t>(kQmfSubbands);
            if (previous_frame && has_tail) {
                const qmf_mix::TailRamp tail = qmf_mix::tail_ramp(
                    state.previous_ramped, state.previous_shapes[static_cast<std::size_t>(object)],
                    ts);
                std::ranges::fill(qmf.object_real, 0.0);
                std::ranges::fill(qmf.object_imag, 0.0);
                if (tail.from != TailSource::kNothing) {
                    const recon_scalar_t* const from = tail_matrix(state, tail.from) + object_base;
                    const recon_scalar_t* const to = tail_matrix(state, tail.to) + object_base;
                    for (std::size_t c = 0; c < qmf.mix.size(); ++c) {
                        const std::size_t row = c * static_cast<std::size_t>(kQmfSubbands);
                        if (from == to) {
                            qmf_mix::copy_previous(qmf.mix[c].data(), from + row);
                        } else {
                            qmf_mix::tail_blend(qmf.mix[c].data(), from + row, to + row,
                                                tail.fraction);
                        }
                    }
                    qmf_mix::combine(qmf.mix, qmf.bed_real, qmf.bed_imag, qmf.object_real.data(),
                                     qmf.object_imag.data());
                }
                const std::span<float, dsp::kQmfHop> emitted{
                    out[static_cast<std::size_t>(object)].data() + slot * dsp::kQmfHop,
                    static_cast<std::size_t>(dsp::kQmfHop)};
                synth.pull(qmf.object_real, qmf.object_imag, emitted);
                continue;
            }
            if (!shape.present) {
                // Nothing coded this frame: still pull every slot, with a
                // silent contribution, so the filter's own internal state
                // drains through its natural zero-input response instead of
                // being cut off - the QMF-domain equivalent of
                // reconstruct_mdct_band's explicit history[] drain.
                std::ranges::fill(qmf.object_real, 0.0);
                std::ranges::fill(qmf.object_imag, 0.0);
                const std::span<float, dsp::kQmfHop> emitted{
                    out[static_cast<std::size_t>(object)].data() + slot * dsp::kQmfHop,
                    static_cast<std::size_t>(dsp::kQmfHop)};
                synth.pull(qmf.object_real, qmf.object_imag, emitted);
                continue;
            }
            // One offset walk per object per block instead of one per
            // coefficient read - see FrameParameters::ObjectMatrixView.
            const auto view = params.object_view(object);
            const auto& mapping = kSubbandToBand[static_cast<std::size_t>(shape.num_bands_idx)];

            // --- pass 1: this timeslot's mixing coefficients -------------
            //
            // Every branch that decides WHICH formula §6.6.5 applies depends
            // only on the object's shape and on `ts` - never on the channel
            // or the subband - so it resolves once here, and each rule is a
            // loop of its own over a channel's 64 subbands (qmf_mix above)
            // with nothing to decide inside it. `interpolate` above is the
            // readable statement of the same rules and stays the reference
            // this agrees with; each loop is one of its branches with the
            // operands written in the identical order, so the coefficients
            // are bit-identical rather than merely equivalent.
            constexpr int kHalfWindow = kQmfTimeslots / 2;
            const MixRule rule = [&] {
                if (previous_frame) {
                    // Decoding starts at this frame, so nothing says what the
                    // delayed audio was mixed with: this frame's first data
                    // point stands in for it.
                    return MixRule::kSteepFirst;
                }
                if (!has_previous) {
                    return MixRule::kFlat;
                }
                if (!shape.steep) {
                    if (shape.data_points == 1) {
                        return MixRule::kSmoothWhole;
                    }
                    return ts < kHalfWindow ? MixRule::kSmoothFirst : MixRule::kSmoothSecond;
                }
                if (ts < shape.offset_ts[0]) {
                    return MixRule::kSteepPrevious;
                }
                if (shape.data_points == 1 || ts < shape.offset_ts[1]) {
                    return MixRule::kSteepFirst;
                }
                return MixRule::kSteepSecond;
            }();

            const std::uint8_t* const band_of = mapping.data();
            const auto bands = static_cast<std::size_t>(view.bands);
            for (int ch = 0; ch < kNumChannels5X; ++ch) {
                const auto c = static_cast<std::size_t>(ch);
                double* const m = qmf.mix[c].data();
                const std::size_t row =
                    object_base + (c * static_cast<std::size_t>(kQmfSubbands));
                const recon_scalar_t* const previous = state.previous_matrix.data() + row;
                // This channel's coefficients by parameter band, for the first data point and
                // (a pointer formed only where the rule reads it) the second: ObjectMatrixView::at
                // without the index arithmetic on every read.
                const double* const dq0 = view.base + c * bands;
                const auto second_point = [&] {
                    return view.base + (static_cast<std::size_t>(view.channels) + c) * bands;
                };
                switch (rule) {
                    case MixRule::kFlat:
                        qmf_mix::spread(m, shape.data_points > 1 ? second_point() : dq0, band_of);
                        break;
                    case MixRule::kSmoothWhole:
                        qmf_mix::smooth_from_previous(m, dq0, band_of, previous,
                                                      static_cast<double>(ts + 1),
                                                      static_cast<double>(kQmfTimeslots));
                        break;
                    case MixRule::kSmoothFirst:
                        qmf_mix::smooth_from_previous(m, dq0, band_of, previous,
                                                      static_cast<double>(ts + 1),
                                                      static_cast<double>(kHalfWindow));
                        break;
                    case MixRule::kSmoothSecond:
                        qmf_mix::smooth_between(m, dq0, second_point(), view.bands, band_of,
                                                static_cast<double>(ts - kHalfWindow + 1),
                                                static_cast<double>(kQmfTimeslots - kHalfWindow));
                        break;
                    case MixRule::kSteepPrevious:
                        qmf_mix::copy_previous(m, previous);
                        break;
                    case MixRule::kSteepFirst:
                        qmf_mix::spread(m, dq0, band_of);
                        break;
                    case MixRule::kSteepSecond:
                        qmf_mix::spread(m, second_point(), band_of);
                        break;
                }
            }

            // --- pass 2: §6.6.6's per-subband linear combination ----------
            //
            // Nothing conditional left: a contiguous walk over subbands,
            // accumulating each one over the five bed channels in the same
            // order the fused loop did, so every sum is bit-identical.
            qmf_mix::combine(qmf.mix, qmf.bed_real, qmf.bed_imag, qmf.object_real.data(),
                             qmf.object_imag.data());

            const std::span<float, dsp::kQmfHop> emitted{
                out[static_cast<std::size_t>(object)].data() + slot * dsp::kQmfHop,
                static_cast<std::size_t>(dsp::kQmfHop)};
            synth.pull(qmf.object_real, qmf.object_imag, emitted);
        }
    }

    keep_frame(params, params.matrix.data(), has_previous, state);
    return out;
}

// reconstruct_qmf's twenty-four-slot frame in single precision - the same §6.6.5 ramp, the
// same §6.6.6 sum over the five bed channels in the same order, over dsp::QmfAnalysisF and
// QmfSynthesisF - for the parts whose FPU is single precision, where reconstruct_qmf's double
// arithmetic is a software routine per operation. It differs from the double result by
// float rounding, about 140 dB below the signal (libs/ac3/tests/oba/test_joc_single.cpp).
//
// Two things are done once that the double form does a slot at a time: the frame's matrix is
// narrowed once (state.matrix_scratch), and each slot's coefficient is worked out per band and
// not per subband - it is a function of the object, channel and band only, and a band is
// several subbands.
[[nodiscard]] std::vector<std::vector<float>> reconstruct_qmf_single(
    std::span<const std::span<const float>> bed, const FrameParameters& params,
    ReconstructionState& state) {
    using qmf_mix::single::Coefficients;
    using qmf_mix::single::Ramp;
    static_assert(dsp::kQmfSlotsPerFrame * dsp::kQmfHop == kSamplesPerFrame,
                  "the QMF hop has to divide the frame exactly");

    if (const int slots = static_cast<int>(bed[0].size()) / dsp::kQmfHop;
        slots != dsp::kQmfSlotsPerFrame) {
        return reconstruct_qmf_short(bed, params, state, slots);
    }

    const int objects = params.objects;
    if (!state.qmf_single) {
        state.qmf_single = std::make_unique<ReconstructionState::QmfStateSingle>();
    }
    auto& qmf = *state.qmf_single;
    if (static_cast<int>(qmf.objects.size()) != objects) {
        qmf.objects.assign(static_cast<std::size_t>(objects), dsp::QmfSynthesisF{});
        qmf.silent_slots.assign(static_cast<std::size_t>(objects), std::uint8_t{10});
    }

    const std::size_t previous_size = static_cast<std::size_t>(objects) *
                                      static_cast<std::size_t>(kNumChannels5X) *
                                      static_cast<std::size_t>(kQmfSubbands);
    const bool has_previous = params.seq_count != 0 && state.previous_objects == objects &&
                              state.previous_channels == kNumChannels5X &&
                              state.previous_matrix.size() == previous_size;
    const bool has_tail = tail_known(params, state);
    if (state.previous_matrix.size() != previous_size) {
        state.previous_matrix.assign(previous_size, 0.0F);
    }

    // The matrix narrowed once, and each object's slice of it found once.
    auto& matrix = state.matrix_scratch;
    matrix.resize(params.matrix.size());
    for (std::size_t i = 0; i < matrix.size(); ++i) {
        matrix[i] = static_cast<float>(params.matrix[i]);
    }
    std::array<const float*, kMaxObjects> object_base{};
    std::array<int, kMaxObjects> object_bands{};
    for (int object = 0; object < objects && object < kMaxObjects; ++object) {
        object_base[static_cast<std::size_t>(object)] =
            matrix.data() + params.object_offset(object);
        object_bands[static_cast<std::size_t>(object)] = params.shape(object).bands();
    }

    std::vector<std::vector<float>> out(
        static_cast<std::size_t>(objects),
        std::vector<float>(static_cast<std::size_t>(kSamplesPerFrame)));

    constexpr int kHalfWindow = kQmfTimeslots / 2;
    // Bank by bank, not slot by slot: a bank's state (2.5 KB analysis, 5 KB synthesis) and the
    // window it reads (2.5 KB) are what a slot touches, and going round fifteen banks a slot
    // keeps none of them in a 32 KB data cache. So every bed channel's twenty-four slots are
    // analysed first, into one array of subband values laid out [slot][channel][real, imag],
    // and then each object runs its twenty-four slots from it. The arithmetic of every value is
    // the same operations in the same order as the slot-major form's.
    constexpr std::size_t kSlotStride = static_cast<std::size_t>(kNumChannels5X) * 2U * dsp::kQmfSubbands;
    auto& spectra = qmf.spectra;
    spectra.resize(static_cast<std::size_t>(dsp::kQmfSlotsPerFrame) * kSlotStride);
    // The bed's five channels, one task each: a channel's bank and its slots of `spectra` are its
    // own.
    internal::run_lanes(
        state.executor, static_cast<std::size_t>(kNumChannels5X),
        [&](std::size_t channel, std::size_t /*lane*/) {
            auto& analysis = qmf.bed[channel];
            for (int slot = 0; slot < dsp::kQmfSlotsPerFrame; ++slot) {
                const std::span<const float, dsp::kQmfHop> hop{
                    bed[channel].data() + slot * dsp::kQmfHop,
                    static_cast<std::size_t>(dsp::kQmfHop)};
                float* const at = spectra.data() + static_cast<std::size_t>(slot) * kSlotStride +
                                  channel * 2U * dsp::kQmfSubbands;
                analysis.push(hop, std::span<float, dsp::kQmfSubbands>{at, dsp::kQmfSubbands},
                              std::span<float, dsp::kQmfSubbands>{at + dsp::kQmfSubbands,
                                                                  dsp::kQmfSubbands});
            }
        });

    // The objects, one task each: an object's bank, its previous_matrix rows (read) and its
    // `out` vector are its own, and what it mixes in is the lane's.
    const auto object_task = [&](std::size_t object_index, std::size_t lane) {
        const int object = static_cast<int>(object_index);
        auto& scratch = qmf.lanes[lane];
        const auto shape = params.shape(object);
        auto& synth = qmf.objects[static_cast<std::size_t>(object)];
        float* const out_object = out[static_cast<std::size_t>(object)].data();
        const float* const base = object_base[static_cast<std::size_t>(object)];
        // The object's data points are rows of `bands` coefficients: [data point][channel][band].
        const std::uint8_t* const band_of =
            kSubbandToBand[static_cast<std::size_t>(shape.num_bands_idx)].data();
        const auto bands = static_cast<std::size_t>(object_bands[object_index]);
        const Coefficients first{.rows = base, .stride = bands, .bands = bands, .map = band_of};
        const Coefficients second{
            .rows = shape.data_points > 1 ? base + static_cast<std::size_t>(kNumChannels5X) * bands
                                          : nullptr,
            .stride = bands,
            .bands = bands,
            .map = band_of};
        // The matrices kept from earlier frames hold a value per subband, and the subbands of a
        // band share one, so the band's first subband stands for it - by the bands that matrix
        // was sent in, which are not always this frame's. They are the same for all twenty-four
        // slots, so they are read once here and not once a slot. 5 x 24 floats each (480 bytes,
        // on the stack).
        qmf_mix::single::BandRows older_rows{};
        qmf_mix::single::BandRows previous_first_rows{};
        qmf_mix::single::BandRows previous_rows{};
        const auto kept = [&](const std::vector<recon_scalar_t>& stored,
                              const std::vector<ObjectShape>& shapes,
                              qmf_mix::single::BandRows& rows) {
            constexpr std::size_t kObjectSize =
                static_cast<std::size_t>(kNumChannels5X) * static_cast<std::size_t>(kQmfSubbands);
            // An object that was absent left zeros, whatever the bands, and so does a frame that
            // had other objects.
            const bool sent = object_index < shapes.size() &&
                              stored.size() == shapes.size() * kObjectSize &&
                              shapes[object_index].present;
            const ObjectShape& bands_of = sent ? shapes[object_index] : shape;
            const auto& map = kSubbandToBand[static_cast<std::size_t>(bands_of.num_bands_idx)];
            if (sent) {
                const float* const matrix_rows = stored.data() + object_index * kObjectSize;
                for (std::size_t c = 0; c < rows.size(); ++c) {
                    for (std::size_t k = map.size(); k-- > 0;) {
                        rows[c][map[k]] = matrix_rows[c * map.size() + k];
                    }
                }
            }
            return Coefficients{.rows = rows[0].data(),
                                .stride = rows[0].size(),
                                .bands = static_cast<std::size_t>(bands_of.bands()),
                                .map = map.data()};
        };
        const bool tail_of_two = has_tail && state.previous_shapes[object_index].data_points > 1;
        const Coefficients older = kept(state.older_matrix, state.older_shapes, older_rows);
        const Coefficients previous =
            kept(state.previous_matrix, state.previous_shapes, previous_rows);
        // With one data point, the first is also the last.
        const Coefficients previous_first =
            tail_of_two ? kept(state.previous_first, state.previous_shapes, previous_first_rows)
                        : previous;

        for (int slot = 0; slot < dsp::kQmfSlotsPerFrame; ++slot) {
            const std::span<float, dsp::kQmfHop> emitted{
                out_object + slot * dsp::kQmfHop, static_cast<std::size_t>(dsp::kQmfHop)};
            // Which of them this slot is mixed with, by the rule reconstruct_qmf spells out: the
            // first kQmfDelaySlots slots this call emits finish the previous frame's own ramp,
            // and the rest belong to the frame just parsed. No `from` is an object that frame
            // did not code.
            const Ramp ramp = [&]() -> Ramp {
                if (slot < dsp::kQmfDelaySlots) {
                    if (!has_tail) {
                        return shape.present ? Ramp{&first, &first} : Ramp{};
                    }
                    const qmf_mix::TailRamp tail = qmf_mix::tail_ramp(
                        state.previous_ramped, state.previous_shapes[object_index],
                        dsp::kQmfSlotsPerFrame - dsp::kQmfDelaySlots + slot);
                    const auto source = [&](TailSource which) -> const Coefficients* {
                        switch (which) {
                            case TailSource::kOlder:
                                return &older;
                            case TailSource::kFirst:
                                return &previous_first;
                            case TailSource::kLast:
                                return &previous;
                            case TailSource::kNothing:
                                break;
                        }
                        return nullptr;
                    };
                    return {source(tail.from), source(tail.to), static_cast<float>(tail.fraction)};
                }
                if (!shape.present) {
                    return {};
                }
                const Coefficients& last = shape.data_points > 1 ? second : first;
                if (!has_previous) {
                    return {&last, &last};
                }
                const int ts = slot - dsp::kQmfDelaySlots;
                if (!shape.steep) {
                    if (shape.data_points == 1) {
                        return {&previous, &first,
                                static_cast<float>(ts + 1) / static_cast<float>(kQmfTimeslots)};
                    }
                    if (ts < kHalfWindow) {
                        return {&previous, &first,
                                static_cast<float>(ts + 1) / static_cast<float>(kHalfWindow)};
                    }
                    return {&first, &second,
                            static_cast<float>(ts - kHalfWindow + 1) /
                                static_cast<float>(kQmfTimeslots - kHalfWindow)};
                }
                if (ts < shape.offset_ts[0]) {
                    return {&previous, &previous};
                }
                if (shape.data_points == 1 || ts < shape.offset_ts[1]) {
                    return {&first, &first};
                }
                return {&second, &second};
            }();
            if (ramp.from == nullptr) {
                // Nothing coded: the filter still runs on silence, so its state drains
                // through its own zero-input response as reconstruct_qmf has it - for the ten
                // slots it takes to empty. After that its state is zero and so is its output,
                // which `out` already holds.
                std::uint8_t& silent = qmf.silent_slots[object_index];
                if (silent >= 10) {
                    continue;
                }
                ++silent;
                scratch.object_real.fill(0.0F);
                scratch.object_imag.fill(0.0F);
                synth.pull(scratch.object_real, scratch.object_imag, emitted);
                continue;
            }
            qmf.silent_slots[object_index] = 0;

            // pass 1: each channel's coefficients by band, formed here or, where the rule holds a
            // value, read where they are; pass 2 spreads them through the band mapping. Two
            // matrices sent in different bands have no band in common to form them by, and take a
            // coefficient per subband.
            std::array<const float*, kNumChannels5X> rows{};
            const std::uint8_t* map = ramp.from->map;
            for (std::size_t c = 0; c < static_cast<std::size_t>(kNumChannels5X); ++c) {
                const float* const from = ramp.from->row(c);
                const float* const to = ramp.to->row(c);
                if (ramp.from == ramp.to) {
                    rows[c] = from;
                } else if (ramp.from->map == ramp.to->map) {
                    qmf_mix::single::blend(scratch.mix[c].data(), from, to, ramp.fraction,
                                           ramp.from->bands);
                    rows[c] = scratch.mix[c].data();
                } else {
                    qmf_mix::single::blend_subbands(scratch.mix[c].data(), from, ramp.from->map, to,
                                                    ramp.to->map, ramp.fraction);
                    rows[c] = scratch.mix[c].data();
                    map = qmf_mix::single::kEverySubband.data();
                }
            }

            // pass 2: §6.6.6's sum, subband by subband, over the five bed channels in order.
            qmf_mix::single::combine_banded(
                rows, map, spectra.data() + static_cast<std::size_t>(slot) * kSlotStride,
                scratch.object_real.data(), scratch.object_imag.data());
            synth.pull(scratch.object_real, scratch.object_imag, emitted);
        }
    };
    internal::run_lanes(state.executor, static_cast<std::size_t>(objects), object_task);

    keep_frame(params, matrix.data(), has_previous, state);
    return out;
}

}  // namespace

std::vector<std::vector<float>> reconstruct(std::span<const std::span<const float>> bed,
                                            const FrameParameters& params,
                                            ReconstructionState& state, bool fast_mdct,
                                            bool fast_imdct,
                                            iclforge::objects::oba::joc::Domain domain) {
    assert(bed.size() == static_cast<std::size_t>(params.channels));
    assert(params.channels >= 1 && params.channels <= kMaxChannels);
    assert(domain != iclforge::objects::oba::joc::Domain::kQmf ||
           params.channels == kNumChannels5X);
    assert(params.matrix.size() == params.coefficient_count());

    // Each domain function maintains its own previous_matrix/older_matrix/
    // previous_objects/previous_channels internally, at the subband
    // resolution its own comment explains, so there is no generic
    // post-processing step here - unlike params.matrix itself, that state
    // cannot be copied verbatim between calls once band counts and data
    // points are allowed to vary per object.
    auto objects = domain == iclforge::objects::oba::joc::Domain::kQmf
                       ? (state.qmf_single_precision ? reconstruct_qmf_single(bed, params, state)
                                                     : reconstruct_qmf(bed, params, state))
                       : reconstruct_mdct_band(bed, params, state, fast_mdct, fast_imdct);

    // §6.3.3.2: a flat per-frame post-multiply on the final object PCM only,
    // never the bed - see parse_payload's comment for the formula and
    // application-point evidence. No ramp: unlike joc_mix_mtx, clip_gain
    // carries no steep/smooth flag or data points to interpolate between.
    // y_bits == 0 makes clip_gain exactly 1.0 (no floating-point drift, see
    // parse_payload), so this skips a no-op pass over every object's PCM for
    // what is expected to be the overwhelmingly common case.
    if (params.clip_gain != 1.0) {
        const auto gain = static_cast<float>(params.clip_gain);
        for (auto& object : objects) {
            for (auto& sample : object) {
                sample *= gain;
            }
        }
    }
    return objects;
}

}  // namespace iclforge::ac3::oba::joc
