#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "iclforge/base/bitreader.hpp"
#include "iclforge/base/bitwriter.hpp"
#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/objects/emdf.hpp"
#include "iclforge/ac3/oba/joc.hpp"
#include "iclforge/objects/oamd.hpp"

namespace {

// The decoder side of §6.6.3 Pseudocode 4, walking the normative trees. The
// encoder was generated from those same trees, so this is not a round trip
// against itself: the generator inverted them and this walks them forwards. A
// disagreement means the inversion is wrong.
struct HuffTree {
    std::span<const std::array<int, 2>> nodes;
};

// Rebuilt from the encode tables rather than duplicating the trees: a prefix
// code is uniquely determined by its (code, length) pairs, so decoding by
// longest-match over them is equivalent to walking the tree.
// §5.5.1 variable_bits_max(n, max_num_groups), as the decoder. Same shape as
// EMDF's variable_bits with a ceiling on the group count.
std::uint32_t read_variable_bits_max(iclforge::BitReader& r, int group_bits, int max_groups) {
    std::uint32_t value = 0;
    for (int group = 1;; ++group) {
        value += r.read(group_bits);
        const bool read_more = r.read_bit() != 0;
        if (!read_more || group >= max_groups) {
            return value;
        }
        value <<= group_bits;
        value += 1u << group_bits;
    }
}

int huff_decode(std::span<const iclforge::ac3::oba::joc::HuffCode> table, iclforge::BitReader& r) {
    std::uint32_t accumulated = 0;
    for (int bits = 1; bits <= 32; ++bits) {
        accumulated = (accumulated << 1) | r.read_bit();
        for (std::size_t value = 0; value < table.size(); ++value) {
            if (table[value].bits == bits && table[value].code == accumulated) {
                return static_cast<int>(value);
            }
        }
    }
    return -1;
}

}  // namespace

TEST_CASE("JOC quantization round-trips through the spec's own scale", "[oba][joc]") {
    // §6.6.4's note pins the reachable range exactly, which is the cheapest
    // check that the 820/4096 scale and the nquant/2 origin are both right.
    CHECK_THAT(iclforge::ac3::oba::joc::dequantize(0, false),
               Catch::Matchers::WithinAbs(-9.609, 0.001));
    CHECK_THAT(iclforge::ac3::oba::joc::dequantize(95, false),
               Catch::Matchers::WithinAbs(9.410, 0.001));
    CHECK_THAT(iclforge::ac3::oba::joc::dequantize(0, true),
               Catch::Matchers::WithinAbs(-9.609, 0.001));
    CHECK_THAT(iclforge::ac3::oba::joc::dequantize(191, true),
               Catch::Matchers::WithinAbs(9.509, 0.001));

    // Zero gain is a code, not an approximation - it is the origin.
    CHECK(iclforge::ac3::oba::joc::quantize(0.0, false) == 48);
    CHECK(iclforge::ac3::oba::joc::quantize(0.0, true) == 96);
    CHECK(iclforge::ac3::oba::joc::dequantize(48, false) == 0.0);

    // Fine quantization must actually halve the step.
    const double coarse_step = iclforge::ac3::oba::joc::dequantize(49, false);
    const double fine_step = iclforge::ac3::oba::joc::dequantize(97, true);
    CHECK_THAT(coarse_step, Catch::Matchers::WithinAbs(2.0 * fine_step, 1e-12));

    for (const bool fine : {false, true}) {
        for (const double value : {-9.0, -1.0, -0.2, 0.0, 0.5, 1.0, 3.3, 9.0}) {
            const double back = iclforge::ac3::oba::joc::dequantize(iclforge::ac3::oba::joc::quantize(value, fine), fine);
            CHECK_THAT(back, Catch::Matchers::WithinAbs(value, fine ? 0.051 : 0.101));
        }
    }
}

TEST_CASE("Table 54 matches the standard's worked example", "[oba][joc]") {
    // §6.6.5: "If joc_num_bands = 15 and the input to sb_to_pb(subband) is the
    // subband value 24, sb_to_pb(24) returns the value 13."
    STATIC_CHECK(iclforge::ac3::oba::joc::kNumBands[6] == 15);
    STATIC_CHECK(iclforge::ac3::oba::joc::kSubbandToBand[6][24] == 13);
    // Every mapping has to reach its last band, or the top of the spectrum
    // would be coded with parameters nothing ever reads.
    for (std::size_t idx = 0; idx < iclforge::ac3::oba::joc::kNumBands.size(); ++idx) {
        CHECK(iclforge::ac3::oba::joc::kSubbandToBand[idx][0] == 0);
        CHECK(iclforge::ac3::oba::joc::kSubbandToBand[idx][63] ==
              iclforge::ac3::oba::joc::kNumBands[idx] - 1);
    }
}

TEST_CASE("JOC payload decodes back to the matrix it was given", "[oba][joc]") {
    iclforge::ac3::oba::joc::FrameParameters params{
        .objects = 4, .num_bands_idx = 4, .seq_count = 7};
    params.matrix.resize(params.coefficient_count());
    // A matrix with structure rather than noise: each object leans on a
    // different channel, and the lean varies across bands. Constant values
    // would make every differential zero and hide a broken predictor.
    for (int object = 0; object < params.objects; ++object) {
        for (int channel = 0; channel < params.channels; ++channel) {
            for (int band = 0; band < params.bands(); ++band) {
                params.at(object, channel, band) =
                    (object == channel ? 1.0 : -0.3) + 0.1 * band - 0.05 * channel;
            }
        }
    }

    const auto payload = iclforge::ac3::oba::joc::build_payload(params);
    iclforge::BitReader r{payload};

    // --- joc_header ---
    CHECK(r.read(3) == 0);  // joc_dmx_config_idx: 5.X
    CHECK(r.read(6) == 3);  // joc_num_objects_bits = objects - 1
    CHECK(r.read(3) == 0);  // joc_ext_config_idx

    // --- joc_info ---
    CHECK(r.read(3) == 0);   // joc_clipgain_x_bits
    CHECK(r.read(5) == 0);   // joc_clipgain_y_bits
    CHECK(r.read(10) == 7);  // joc_seq_count_bits
    for (int object = 0; object < params.objects; ++object) {
        CHECK(r.read(1) == 1);  // b_joc_obj_present
        CHECK(r.read(3) == 4);  // joc_num_bands_idx
        CHECK(r.read(1) == 0);  // b_joc_sparse
        CHECK(r.read(1) == 0);  // joc_num_quant_idx
        CHECK(r.read(1) == 0);  // joc_slope_idx
        CHECK(r.read(1) == 0);  // joc_num_dpoints_bits
    }

    // --- joc_data, undone exactly as §6.6.2 Pseudocode 3 specifies ---
    constexpr int kNquant = 96;
    const std::span<const iclforge::ac3::oba::joc::HuffCode> table{
        iclforge::ac3::oba::joc::kMtxCoarse};
    for (int object = 0; object < params.objects; ++object) {
        for (int channel = 0; channel < params.channels; ++channel) {
            int previous = kNquant / 2;  // the offset Pseudocode 3 starts from
            for (int band = 0; band < params.bands(); ++band) {
                const int difference = huff_decode(table, r);
                REQUIRE(difference >= 0);
                const int code = (previous + difference) % kNquant;
                previous = code;
                CHECK_THAT(iclforge::ac3::oba::joc::dequantize(code, false),
                           Catch::Matchers::WithinAbs(
                               params.at(object, channel, band), 0.101));
            }
        }
    }
    CHECK_FALSE(r.overflowed());
    // Only padding may remain, and §6.2.1 caps it at seven bits.
    CHECK(payload.size() * 8 - r.bit_position() < 8);
}

TEST_CASE("reconstruct is a delayed identity when the matrix is a pure passthrough",
         "[oba][joc]") {
    // A degenerate but exact check on the transform pair itself, decoupled
    // from any panning/mixing math: M[0][0][*] = 1, every other entry 0,
    // should hand channel 0 straight back through - modulo the algorithmic
    // delay of whichever pair the domain runs. Both are checked, because
    // both ship: the MDCT pair's own 256 samples (the same one-block delay
    // libs/ac3/tests/decoder/test_eac3_decoder.cpp's snr_db helper documents), and
    // the filterbank's 576 (its 640-tap window less one 64-sample hop).
    // oba::joc::reconstruction_delay() is the single place either number is
    // written down, so a test that used the wrong one could not silently
    // pass by measuring a shifted signal against itself.
    for (const auto domain : {iclforge::objects::oba::joc::Domain::kMdctBand,
                              iclforge::objects::oba::joc::Domain::kQmf}) {
        CAPTURE(domain == iclforge::objects::oba::joc::Domain::kQmf);
        iclforge::ac3::oba::joc::FrameParameters params{.objects = 1, .num_bands_idx = 4};
        params.matrix.assign(params.coefficient_count(), 0.0);
        for (int band = 0; band < params.bands(); ++band) {
            params.at(0, 0, band) = 1.0;
        }

        std::vector<std::vector<float>> bed(
            5, std::vector<float>(iclforge::ac3::kSamplesPerFrame, 0.0f));
        for (int n = 0; n < iclforge::ac3::kSamplesPerFrame; ++n) {
            bed[0][static_cast<std::size_t>(n)] = static_cast<float>(
                0.3 * std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(n) / 48000.0));
        }

        iclforge::ac3::oba::joc::ReconstructionState state;
        const std::vector<std::span<const float>> bed_views(bed.begin(), bed.end());
        std::vector<std::vector<float>> out;
        for (int frame = 0; frame < 3; ++frame) {
            out =
                iclforge::ac3::oba::joc::reconstruct(bed_views, params, state, /*fast_mdct=*/false,
                                                     /*fast_imdct=*/false, domain);
        }
        REQUIRE(out.size() == 1);

        const int delay = iclforge::objects::oba::joc::reconstruction_delay(domain);
        double signal = 0.0;
        double error = 0.0;
        for (int n = delay; n < iclforge::ac3::kSamplesPerFrame; ++n) {
            const double s = static_cast<double>(bed[0][static_cast<std::size_t>(n - delay)]);
            const double r = static_cast<double>(out[0][static_cast<std::size_t>(n)]);
            signal += s * s;
            error += (s - r) * (s - r);
        }
        CHECK(10.0 * std::log10(signal / std::max(error, 1e-30)) > 100.0);
    }
}

TEST_CASE("clip_gain scales reconstructed object PCM by exactly that factor", "[oba][joc]") {
    // Sec 6.3.3.2: joc_clipgain is a flat per-frame post-multiply applied once in
    // reconstruct()'s own dispatcher, on reconstructed OBJECT PCM only - see its
    // comment for the Dolby Reference Player evidence behind both the formula and
    // the application point. Runs the identical bed/matrix through two independent
    // ReconstructionStates that differ ONLY in clip_gain - nothing upstream of the
    // multiply reads it, so the two runs' pre-multiply PCM is identical and any
    // deviation from an exact `* clip_gain` relationship means the multiply landed
    // in the wrong place, or not at all.
    for (const auto domain : {iclforge::objects::oba::joc::Domain::kMdctBand,
                              iclforge::objects::oba::joc::Domain::kQmf}) {
        CAPTURE(domain == iclforge::objects::oba::joc::Domain::kQmf);

        iclforge::ac3::oba::joc::FrameParameters unity{.objects = 1, .num_bands_idx = 4};
        unity.matrix.assign(unity.coefficient_count(), 0.0);
        for (int band = 0; band < unity.bands(); ++band) {
            unity.at(0, 0, band) = 1.0;  // pass bed channel 0 straight through
        }
        iclforge::ac3::oba::joc::FrameParameters scaled = unity;
        // x=4, y=25 -> 1 + (25/32) * 2^(4-4) = 1.78125, the exact clip_gain
        // measured from a real DEE stream during the oracle comparison this
        // multiply is based on.
        scaled.clip_gain = 1.0 + (25.0 / 32.0) * std::exp2(4.0 - 4.0);

        std::vector<std::vector<float>> bed(
            5, std::vector<float>(iclforge::ac3::kSamplesPerFrame, 0.0f));
        for (int n = 0; n < iclforge::ac3::kSamplesPerFrame; ++n) {
            bed[0][static_cast<std::size_t>(n)] = static_cast<float>(
                0.3 * std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(n) / 48000.0));
        }
        const std::vector<std::span<const float>> bed_views(bed.begin(), bed.end());

        iclforge::ac3::oba::joc::ReconstructionState unity_state;
        iclforge::ac3::oba::joc::ReconstructionState scaled_state;
        std::vector<std::vector<float>> unity_out;
        std::vector<std::vector<float>> scaled_out;
        // A few frames so both states are past their initial warmup, same as the
        // pure-passthrough delayed-identity test above - both states evolve in
        // lockstep since only clip_gain differs and nothing upstream reads it.
        for (int frame = 0; frame < 3; ++frame) {
            unity_out = iclforge::ac3::oba::joc::reconstruct(bed_views, unity, unity_state,
                                                   /*fast_mdct=*/false, /*fast_imdct=*/false,
                                                   domain);
            scaled_out = iclforge::ac3::oba::joc::reconstruct(bed_views, scaled, scaled_state,
                                                    /*fast_mdct=*/false, /*fast_imdct=*/false,
                                                    domain);
        }
        REQUIRE(unity_out.size() == 1);
        REQUIRE(scaled_out.size() == 1);
        REQUIRE(unity_out[0].size() == scaled_out[0].size());

        double signal = 0.0;
        double max_diff = 0.0;
        for (std::size_t n = 0; n < unity_out[0].size(); ++n) {
            const double expected = static_cast<double>(unity_out[0][n]) * scaled.clip_gain;
            const double actual = static_cast<double>(scaled_out[0][n]);
            signal += expected * expected;
            max_diff = std::max(max_diff, std::abs(actual - expected));
        }
        REQUIRE(signal > 0.0);  // the passthrough must have produced real content
        CHECK(max_diff < 1e-5);
    }
}

TEST_CASE("an object's overlap tail drains while absent instead of staying stale for its return",
          "[oba][joc]") {
    // reconstruct_mdct_band's own comment: an object with shape.present == false still has to
    // drain whatever overlap tail its LAST present frame left behind, immediately - or the next
    // frame it reappears in starts its overlap-add from a stale one instead of a clean state. No
    // existing test ever sets ObjectShape::present = false at all.
    iclforge::ac3::oba::joc::FrameParameters present_params{.objects = 1, .num_bands_idx = 4};
    present_params.matrix.assign(present_params.coefficient_count(), 0.0);
    for (int band = 0; band < present_params.bands(); ++band) {
        present_params.at(0, 0, band) = 1.0;  // pass bed channel 0 straight through into object 0
    }

    iclforge::ac3::oba::joc::FrameParameters absent_params{.objects = 1, .num_bands_idx = 4};
    absent_params.shapes = {iclforge::ac3::oba::joc::ObjectShape{.present = false}};
    absent_params.matrix.clear();  // the one object is absent, so coefficient_count() == 0

    iclforge::ac3::oba::joc::FrameParameters silent_present_params{.objects = 1,
                                                                   .num_bands_idx = 4};
    silent_present_params.matrix.assign(silent_present_params.coefficient_count(), 0.0);

    std::vector<std::vector<float>> loud_bed(
        5, std::vector<float>(iclforge::ac3::kSamplesPerFrame, 0.0f));
    for (int n = 0; n < iclforge::ac3::kSamplesPerFrame; ++n) {
        loud_bed[0][static_cast<std::size_t>(n)] = static_cast<float>(
            0.5 * std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(n) / 48000.0));
    }
    const std::vector<float> silence(iclforge::ac3::kSamplesPerFrame, 0.0f);
    std::vector<std::vector<float>> silent_bed(5, silence);
    const std::vector<std::span<const float>> loud_views(loud_bed.begin(), loud_bed.end());
    const std::vector<std::span<const float>> silent_views(silent_bed.begin(), silent_bed.end());

    iclforge::ac3::oba::joc::ReconstructionState state;

    // Frame 1: object present, real signal - builds a real, nonzero overlap tail.
    const auto out1 =
        iclforge::ac3::oba::joc::reconstruct(loud_views, present_params, state, false, false,
                                             iclforge::objects::oba::joc::Domain::kMdctBand);
    double energy1 = 0.0;
    for (const float v : out1[0]) {
        const double d = static_cast<double>(v);
        energy1 += d * d;
    }
    REQUIRE(energy1 > 0.0);

    // Frame 2: object absent - its tail must drain now, not carry forward.
    (void)iclforge::ac3::oba::joc::reconstruct(silent_views, absent_params, state, false, false,
                                     iclforge::objects::oba::joc::Domain::kMdctBand);

    // Frames 3-4: object present again, but with silent input and a zero matrix. If frame 2
    // failed to drain the tail, frame 1's energy leaks back in here via a stale overlap-add.
    std::vector<std::vector<float>> out;
    for (int f = 0; f < 2; ++f) {
        out = iclforge::ac3::oba::joc::reconstruct(silent_views, silent_present_params, state,
                                                   false, false,
                                                   iclforge::objects::oba::joc::Domain::kMdctBand);
    }
    double energy_after = 0.0;
    for (const float v : out[0]) {
        const double d = static_cast<double>(v);
        energy_after += d * d;
    }
    CAPTURE(energy1, energy_after);
    CHECK(energy_after < 1e-12);
}

TEST_CASE("a smooth two-data-point object ramps from the first coefficient toward the second",
          "[oba][joc]") {
    // interpolate()'s own non-steep, data_points == 2 branch (joc.cpp's MDCT-band reference
    // path, taken whenever the reconstruction runs in double): no existing test ever sets
    // ObjectShape::data_points to anything but the default 1 - every FrameParameters elsewhere
    // in this suite either leaves `shapes` empty (always one smooth data point) or does not
    // touch JOC's interpolation math at all. Object band coefficients are an all-ones
    // passthrough of bed channel 0 at the first data point and all-zero (silence) at the second,
    // so the object's own output energy should ramp from "the tone, unattenuated" down toward
    // "silence" - a strong, sample-independent property rather than a formula this test would
    // just be restating.
    //
    // Domain::kQmf is deliberately not exercised here too: its 24-timeslot ramp is sliced across
    // frame boundaries by the QMF pair's own kQmfDelaySlots (only ts 0..14 of each frame's 24
    // are visible in the call that "owns" them, the rest surfacing in the NEXT call's plain
    // tail-blend rather than through this same interpolation), so a single-frame energy-ramp
    // assertion like this one does not carry over cleanly to it.
    iclforge::ac3::oba::joc::FrameParameters warmup{.objects = 1, .num_bands_idx = 4};
    warmup.matrix.assign(warmup.coefficient_count(), 0.0);
    for (int band = 0; band < warmup.bands(); ++band) {
        warmup.at(0, 0, band) = 1.0;
    }

    iclforge::ac3::oba::joc::FrameParameters ramp{.objects = 1, .num_bands_idx = 4, .seq_count = 1};
    ramp.shapes = {
        iclforge::ac3::oba::joc::ObjectShape{.num_bands_idx = 4, .steep = false, .data_points = 2}};
    ramp.matrix.assign(static_cast<std::size_t>(2 * ramp.channels * ramp.bands()), 0.0);
    for (int band = 0; band < ramp.bands(); ++band) {
        ramp.at(0, 0, 0, band) = 1.0;  // data point 0: unity, matching the warmup frame
        ramp.at(0, 1, 0, band) = 0.0;  // data point 1: silence
    }

    std::vector<std::vector<float>> bed(5,
                                        std::vector<float>(iclforge::ac3::kSamplesPerFrame, 0.0f));
    for (int n = 0; n < iclforge::ac3::kSamplesPerFrame; ++n) {
        bed[0][static_cast<std::size_t>(n)] = static_cast<float>(
            0.4 * std::sin(2.0 * std::numbers::pi * 600.0 * static_cast<double>(n) / 48000.0));
    }
    const std::vector<std::span<const float>> bed_views(bed.begin(), bed.end());

    iclforge::ac3::oba::joc::ReconstructionState state;
    (void)iclforge::ac3::oba::joc::reconstruct(bed_views, warmup, state, false, false,
                                      iclforge::objects::oba::joc::Domain::kMdctBand);
    const auto out = iclforge::ac3::oba::joc::reconstruct(bed_views, ramp, state, false, false,
                                                 iclforge::objects::oba::joc::Domain::kMdctBand);
    REQUIRE(out.size() == 1);

    const int delay = iclforge::objects::oba::joc::reconstruction_delay(
        iclforge::objects::oba::joc::Domain::kMdctBand);
    const int usable = iclforge::ac3::kSamplesPerFrame - delay;
    const int quarter = usable / 4;
    double first_quarter = 0.0;
    double last_quarter = 0.0;
    for (int i = 0; i < quarter; ++i) {
        const double first = static_cast<double>(out[0][static_cast<std::size_t>(delay + i)]);
        const double last = static_cast<double>(
            out[0][static_cast<std::size_t>(delay + usable - quarter + i)]);
        first_quarter += first * first;
        last_quarter += last * last;
    }
    CAPTURE(first_quarter, last_quarter);
    // The first quarter still tracks the (near-)unattenuated tone; the last quarter has ramped
    // most of the way to silence. Not an exact ratio - the frame-to-block alignment is an
    // implementation detail - just a decisive, unmistakable downward slope.
    CHECK(first_quarter > 10.0 * last_quarter);
}

TEST_CASE("JOC parse_payload decodes back to the matrix it was given", "[oba][joc]") {
    for (const bool fine : {false, true}) {
        CAPTURE(fine);
        iclforge::ac3::oba::joc::FrameParameters params{
            .objects = 4, .num_bands_idx = 4, .fine_quant = fine, .seq_count = 7};
        params.matrix.resize(params.coefficient_count());
        for (int object = 0; object < params.objects; ++object) {
            for (int channel = 0; channel < params.channels; ++channel) {
                for (int band = 0; band < params.bands(); ++band) {
                    params.at(object, channel, band) =
                        (object == channel ? 1.0 : -0.3) + 0.1 * band - 0.05 * channel;
                }
            }
        }

        const auto payload = iclforge::ac3::oba::joc::build_payload(params);
        const auto decoded = iclforge::ac3::oba::joc::parse_payload(payload);
        REQUIRE(decoded.has_value());
        CHECK(decoded->objects == params.objects);
        CHECK(decoded->channels == params.channels);
        CHECK(decoded->num_bands_idx == params.num_bands_idx);
        CHECK(decoded->fine_quant == params.fine_quant);
        CHECK(decoded->seq_count == params.seq_count);
        REQUIRE(decoded->matrix.size() == params.matrix.size());
        for (int object = 0; object < params.objects; ++object) {
            for (int channel = 0; channel < params.channels; ++channel) {
                for (int band = 0; band < params.bands(); ++band) {
                    CAPTURE(object, channel, band);
                    CHECK_THAT(decoded->at(object, channel, band),
                              Catch::Matchers::WithinAbs(params.at(object, channel, band),
                                                          fine ? 0.051 : 0.101));
                }
            }
        }
    }
}

TEST_CASE("JOC parse_payload covers every band count and the object-count boundary", "[oba][joc]") {
    for (const int num_bands_idx : {0, 1, 2, 3, 4, 5, 6, 7}) {
        CAPTURE(num_bands_idx);
        for (const int objects : {1, iclforge::ac3::oba::joc::kMaxObjects}) {
            CAPTURE(objects);
            iclforge::ac3::oba::joc::FrameParameters params{.objects = objects, .num_bands_idx = num_bands_idx};
            params.matrix.assign(params.coefficient_count(), 0.0);
            for (int object = 0; object < objects; ++object) {
                for (int channel = 0; channel < params.channels; ++channel) {
                    for (int band = 0; band < params.bands(); ++band) {
                        params.at(object, channel, band) = 0.2 * static_cast<double>(band + 1);
                    }
                }
            }
            const auto payload = iclforge::ac3::oba::joc::build_payload(params);
            const auto decoded = iclforge::ac3::oba::joc::parse_payload(payload);
            REQUIRE(decoded.has_value());
            CHECK(decoded->objects == objects);
            CHECK(decoded->bands() == params.bands());
        }
    }
}

TEST_CASE("JOC parse_payload rejects what it cannot cleanly interpret", "[oba][joc]") {
    iclforge::ac3::oba::joc::FrameParameters params{.objects = 2, .num_bands_idx = 3};
    params.matrix.assign(params.coefficient_count(), 0.5);
    const auto payload = iclforge::ac3::oba::joc::build_payload(params);
    REQUIRE(iclforge::ac3::oba::joc::parse_payload(payload).has_value());

    SECTION("truncated payload") {
        for (const std::size_t cut : {std::size_t{1}, payload.size() / 2, payload.size() - 1}) {
            CAPTURE(cut);
            const std::vector<std::byte> truncated(payload.begin(),
                                                   payload.begin() + static_cast<std::ptrdiff_t>(cut));
            CHECK_FALSE(iclforge::ac3::oba::joc::parse_payload(truncated).has_value());
        }
    }

    SECTION("a non-5.X downmix config") {
        // joc_dmx_config_idx occupies the payload's top 3 bits; forcing them
        // to a nonzero value is the cheapest way to name a 7.X config this
        // parser does not implement.
        auto corrupt = payload;
        corrupt[0] |= std::byte{0b001'00000};
        CHECK_FALSE(iclforge::ac3::oba::joc::parse_payload(corrupt).has_value());
    }

    SECTION("an empty payload") {
        CHECK_FALSE(iclforge::ac3::oba::joc::parse_payload({}).has_value());
    }
}

TEST_CASE("JOC codes an unchanged band in a single bit", "[oba][joc]") {
    // Value 0 has a one-bit codeword in every generic table, which is the
    // whole reason the matrix is differentially coded along the bands: a
    // coefficient that does not move across the spectrum is nearly free.
    iclforge::ac3::oba::joc::FrameParameters flat{.objects = 1, .num_bands_idx = 7};  // 23 bands
    flat.matrix.assign(flat.coefficient_count(), 0.0);
    const auto payload = iclforge::ac3::oba::joc::build_payload(flat);
    // joc_header 12 + joc_info's fixed 18 + 8 per object (presence, bands,
    // sparse, quant, slope, data points) = 38 bits, then 5 channels x 23 bands
    // of zero-difference codewords at one bit each.
    CHECK(payload.size() == (38 + 5 * 23 + 7) / 8);
}

TEST_CASE("OAMD describes a dynamic-object program and its LFE", "[oba][oamd]") {
    // The shape Dolby's own DD+ JOC reference streams use: object_count 16,
    // b_dyn_object_only_program 1, b_lfe_present 1, and joc_num_objects 15 -
    // one fewer, because the LFE is bypassed rather than matrixed.
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = true, .dynamic_objects = 3};
    CHECK(iclforge::objects::oba::object_count(program) == 4);
    CHECK(iclforge::objects::oba::joc_object_count(program) == 3);

    const std::array<iclforge::objects::oba::DynamicObject, 3> objects{{
        {.position = {.x = 0.0, .y = 0.0, .z = 0.0}, .gain_db = 0.0},
        {.position = {.x = 1.0, .y = 1.0, .z = 1.0}, .gain_db = -6.0},
        {.position = {.x = 0.5, .y = 0.5, .z = -1.0}, .gain_db = 3.0},
    }};
    const auto payload = iclforge::objects::oba::build_payload(program, objects);
    iclforge::BitReader r{payload};

    CHECK(r.read(2) == 0);  // oa_md_version_bits
    CHECK(r.read(5) == 3);  // object_count_bits = object_count - 1

    // --- program_assignment ---
    // The whole branch is two bits: object_count above already covers the
    // program, so the dynamic-object count is what is left after the LFE.
    CHECK(r.read(1) == 1);  // b_dyn_object_only_program
    CHECK(r.read(1) == 1);  // b_lfe_present

    CHECK(r.read(1) == 0);  // b_alternate_object_data_present
    CHECK(r.read(4) == 1);  // oa_element_count_bits

    // --- oa_element_md ---
    CHECK(r.read(4) == 1);  // oa_element_id_idx: object_element
    const auto size_bits = read_variable_bits_max(r, 4, 4);
    CHECK(r.read(1) == 0);  // b_discard_unknown_element
    const std::size_t element_start = r.bit_position();

    // --- object_element ---
    CHECK(r.read(2) == 0);     // sample_offset_code
    CHECK(r.read(3) == 0);     // num_obj_info_blocks_bits => one block
    CHECK(r.read(6) == 0);     // block_offset_factor_bits
    CHECK(r.read(2) == 0b10);  // ramp_duration_code: 1 536 samples, one frame
    CHECK(r.read(1) == 1);     // b_reserved_data_not_present

    // Object 0 is the bed's LFE: basic info only, no render info, because
    // §5.5.9 forces object_render_info_status_idx to 0 for a bed object.
    CHECK(r.read(1) == 0);     // b_object_not_active
    CHECK(r.read(2) == 0b00);  // object_gain_idx: 0 dB
    CHECK(r.read(1) == 1);     // b_default_object_priority
    CHECK(r.read(1) == 0);     // b_additional_table_data_exists

    const std::array<std::uint32_t, 3> expect_x{0, 62, 31};
    const std::array<std::uint32_t, 3> expect_y{0, 62, 31};
    const std::array<std::uint32_t, 3> expect_z_sign{1, 1, 0};
    const std::array<std::uint32_t, 3> expect_z{0, 15, 15};
    // Table 19: +3 dB is code 15-3 = 12; -6 dB is code 14-(-6) = 20.
    const std::array<std::uint32_t, 3> expect_gain_idx{0b00, 0b10, 0b10};
    const std::array<std::uint32_t, 3> expect_gain_bits{0, 20, 12};

    for (std::size_t object = 0; object < objects.size(); ++object) {
        CAPTURE(object);
        CHECK(r.read(1) == 0);  // b_object_not_active
        CHECK(r.read(2) == expect_gain_idx[object]);
        if (expect_gain_idx[object] == 0b10) {
            CHECK(r.read(6) == expect_gain_bits[object]);
        }
        CHECK(r.read(1) == 1);  // b_default_object_priority

        CHECK(r.read(6) == expect_x[object]);
        CHECK(r.read(6) == expect_y[object]);
        CHECK(r.read(1) == expect_z_sign[object]);
        CHECK(r.read(4) == expect_z[object]);
        CHECK(r.read(1) == 0);     // b_object_distance_specified
        CHECK(r.read(3) == 0);     // zone_constraints_idx
        CHECK(r.read(1) == 1);     // b_enable_elevation
        CHECK(r.read(2) == 0b00);  // object_size_idx: a point source
        CHECK(r.read(1) == 0);     // b_object_use_screen_ref
        CHECK(r.read(1) == 0);     // b_object_snap
        CHECK(r.read(1) == 0);     // b_additional_table_data_exists
    }
    CHECK_FALSE(r.overflowed());

    // §5.6.4.3: oa_element_size covers b_discard_unknown_element, the element
    // and its padding. The reader is at the end of the element now, so the
    // measured content is exactly known and the declared size must be the
    // fewest whole bytes that holds it - stated as an equality, because "the
    // region covers the content" alone is satisfied by a size that is one byte
    // too big and only fails when the content happens to fill its last byte.
    const std::size_t content_bits = r.bit_position() - (element_start - 1);
    CHECK((size_bits + 1) * 8 == (content_bits + 7) / 8 * 8);

    // That boundary is a byte measured from the ELEMENT's start, which is not
    // the payload's - so §5.5.2's own trailing padding still has bits to add.
    const std::size_t element_end = element_start - 1 + (size_bits + 1) * 8;
    CHECK(element_end <= payload.size() * 8);
    CHECK(payload.size() * 8 - element_end < 8);
}

TEST_CASE("oa_element_size holds whatever the object count makes it", "[oba][oamd]") {
    // The element's length moves by 31 bits per object, so it lands on every
    // residue mod 8 as the count climbs - including the one where the content
    // exactly fills its last byte, which is the only count that catches a size
    // computed from the element without the flag bit that precedes it.
    for (int count = 1; count <= 8; ++count) {
        CAPTURE(count);
        const iclforge::objects::oba::Program program{
            .dynamic_only = true, .lfe = true, .dynamic_objects = count};
        const std::vector<iclforge::objects::oba::DynamicObject> objects(
            static_cast<std::size_t>(count));
        const auto payload = iclforge::objects::oba::build_payload(program, objects);

        iclforge::BitReader r{payload};
        r.skip(2 + 5);  // version, object_count
        r.skip(1 + 1);  // b_dyn_object_only_program, b_lfe_present
        r.skip(1 + 4);  // alternate data, oa_element_count
        r.skip(4);                  // oa_element_id_idx
        const auto size_bits = read_variable_bits_max(r, 4, 4);
        const std::size_t flag_at = r.bit_position();

        r.skip(1);                  // b_discard_unknown_element
        r.skip(2 + 3 + 6 + 2 + 1);  // md_update_info, block_update_info, reserved
        r.skip(1 + 2 + 1 + 1);      // the bed's LFE object_info_block
        for (int object = 0; object < count; ++object) {
            r.skip(1 + 2 + 1);                     // not_active, gain (0 dB), priority
            r.skip(6 + 6 + 1 + 4 + 1);             // position and distance
            r.skip(3 + 1 + 2 + 1 + 1);             // zone, size, screen ref, snap
            r.skip(1);                             // b_additional_table_data_exists
        }
        REQUIRE_FALSE(r.overflowed());

        const std::size_t content_bits = r.bit_position() - flag_at;
        CHECK((size_bits + 1) * 8 == (content_bits + 7) / 8 * 8);
    }
}

TEST_CASE("OAMD carries a full 5.1 bed when asked", "[oba][oamd]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = false, .bed = iclforge::objects::oba::bed::k51, .dynamic_objects = 0};
    CHECK(iclforge::objects::oba::object_count(program) == 6);
    CHECK(iclforge::objects::oba::joc_object_count(program) == 5);

    const auto payload = iclforge::objects::oba::build_payload(program, {});
    iclforge::BitReader r{payload};
    CHECK(r.read(2) == 0);       // oa_md_version_bits
    CHECK(r.read(5) == 5);       // object_count_bits
    CHECK(r.read(1) == 0);  // b_dyn_object_only_program
    // content_description written index 0 first, so the bed flag (element 3)
    // is the LAST of the four bits, not the first.
    CHECK(r.read(4) == 0b0001);  // a bed, no dynamic objects
    CHECK(r.read(1) == 0);       // b_bed_chan_distribute
    CHECK(r.read(1) == 0);       // b_multiple_bed_instances_present
    CHECK(r.read(1) == 0);       // b_lfe_only
    CHECK(r.read(1) == 1);       // b_standard_chan_assign
    // Table 12 with index 0 first: L/R (9), C (8), LFE (7), Ls/Rs (6) become
    // the four LEAST significant bits of the 10. Same order Dolby's own
    // encoder writes for a 7.1.4 bed.
    CHECK(r.read(10) == 0b0000001111);
}

TEST_CASE("OAMD payload decodes back to the program and objects it described", "[oba][oamd]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = true, .dynamic_objects = 3};
    const std::array<iclforge::objects::oba::DynamicObject, 3> objects{{
        {.position = {.x = 0.0, .y = 0.0, .z = 0.0}, .gain_db = 0.0},
        {.position = {.x = 1.0, .y = 1.0, .z = 1.0}, .gain_db = -6.0},
        {.position = {.x = 0.5, .y = 0.5, .z = -1.0}, .gain_db = 3.0},
    }};
    const auto payload = iclforge::objects::oba::build_payload(program, objects);

    const auto decoded = iclforge::objects::oba::parse_payload(payload);
    REQUIRE(decoded.has_value());
    CHECK(decoded->program.dynamic_only == program.dynamic_only);
    CHECK(decoded->program.lfe == program.lfe);
    CHECK(decoded->program.dynamic_objects == program.dynamic_objects);
    REQUIRE(decoded->objects.size() == objects.size());
    for (std::size_t i = 0; i < objects.size(); ++i) {
        CAPTURE(i);
        // Positions/z round-trip exactly here because every input value sits
        // exactly on the quantizer's grid (0, 0.5, 1 over 62nds; -1, 0, 1
        // over 15ths) - the same reason test_oba's encode-side test above can
        // assert exact codes rather than tolerances.
        CHECK(decoded->objects[i].position.x == objects[i].position.x);
        CHECK(decoded->objects[i].position.y == objects[i].position.y);
        CHECK(decoded->objects[i].position.z == objects[i].position.z);
        CHECK(decoded->objects[i].gain_db == objects[i].gain_db);
    }
}

TEST_CASE("OAMD payload decodes a full 5.1 bed with no dynamic objects", "[oba][oamd]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = false, .bed = iclforge::objects::oba::bed::k51, .dynamic_objects = 0};
    const auto payload = iclforge::objects::oba::build_payload(program, {});

    const auto decoded = iclforge::objects::oba::parse_payload(payload);
    REQUIRE(decoded.has_value());
    CHECK_FALSE(decoded->program.dynamic_only);
    CHECK(decoded->program.bed == iclforge::objects::oba::bed::k51);
    CHECK(decoded->program.dynamic_objects == 0);
    CHECK(decoded->objects.empty());
}

TEST_CASE("OAMD payload decodes a bed plus dynamic objects together", "[oba][oamd]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = false, .bed = iclforge::objects::oba::bed::kLfe, .dynamic_objects = 2};
    const std::array<iclforge::objects::oba::DynamicObject, 2> objects{{
        {.position = {.x = 0.25, .y = 0.75, .z = 0.5}, .gain_db = -20.0},
        {.position = {.x = 1.0, .y = 0.0, .z = -0.5}, .gain_db = 10.0},
    }};
    const auto payload = iclforge::objects::oba::build_payload(program, objects);

    const auto decoded = iclforge::objects::oba::parse_payload(payload);
    REQUIRE(decoded.has_value());
    CHECK_FALSE(decoded->program.dynamic_only);
    CHECK(decoded->program.bed == iclforge::objects::oba::bed::kLfe);
    REQUIRE(decoded->objects.size() == 2);
    CHECK(decoded->objects[0].gain_db == -20.0);
    CHECK(decoded->objects[1].gain_db == 10.0);
}

TEST_CASE("OAMD gain decodes at its boundary and mid-range values", "[oba][oamd]") {
    // Table 19's two ends (+15, -49) plus a value from each range, and the
    // unreachable-through-object_gain_bits 0 dB that forces the other index.
    for (const double gain : {0.0, 15.0, -49.0, 7.0, -12.0, 1.0, -1.0}) {
        CAPTURE(gain);
        const iclforge::objects::oba::Program program{
            .dynamic_only = true, .lfe = false, .dynamic_objects = 1};
        const std::array<iclforge::objects::oba::DynamicObject, 1> objects{
            {{.position = {.x = 0.5, .y = 0.5, .z = 0.0}, .gain_db = gain}}};
        const auto payload = iclforge::objects::oba::build_payload(program, objects);
        const auto decoded = iclforge::objects::oba::parse_payload(payload);
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->objects.size() == 1);
        CHECK(decoded->objects[0].gain_db == gain);
    }
}

TEST_CASE("OAMD parse_payload rejects what it cannot cleanly interpret", "[oba][oamd]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = true, .dynamic_objects = 2};
    const std::array<iclforge::objects::oba::DynamicObject, 2> objects{{
        {.position = {.x = 0.2, .y = 0.3, .z = 0.1}, .gain_db = 0.0},
        {.position = {.x = 0.8, .y = 0.7, .z = -0.2}, .gain_db = -4.0},
    }};
    const auto payload = iclforge::objects::oba::build_payload(program, objects);
    REQUIRE(iclforge::objects::oba::parse_payload(payload).has_value());  // the payload under test genuinely parses

    SECTION("truncated payload") {
        for (std::size_t cut : {std::size_t{1}, payload.size() / 2, payload.size() - 1}) {
            CAPTURE(cut);
            const std::vector<std::byte> truncated(payload.begin(),
                                                   payload.begin() + static_cast<std::ptrdiff_t>(cut));
            CHECK_FALSE(iclforge::objects::oba::parse_payload(truncated).has_value());
        }
    }

    SECTION("object_count contradicts the program it describes") {
        // Flip one bit of object_count_bits (bits 2..6 of byte 0): a
        // consistency check this parser makes that a byte-for-byte inverse
        // of build_payload alone would never exercise.
        auto corrupt = payload;
        corrupt[0] ^= std::byte{0b0000'0100};
        CHECK_FALSE(iclforge::objects::oba::parse_payload(corrupt).has_value());
    }

    SECTION("an empty payload") {
        CHECK_FALSE(iclforge::objects::oba::parse_payload({}).has_value());
    }
}

// --- the syntax the parsers used to refuse ----------------

TEST_CASE("OAMD round-trips object size, snap and zone constraints", "[oba][oamd]") {
    // Table 17's three shapes, plus the two rendering flags §5.6.1.5/§5.6.1.6
    // put beside them. Every size value here sits on the 31-step grid so the
    // comparison can be exact rather than a tolerance.
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 3};
    const std::array<iclforge::objects::oba::DynamicObject, 3> objects{{
        {.position = {.x = 0.5, .y = 0.5, .z = 0.0},
         .size = {},  // object_size_idx 0b00, a point source
         .zone = iclforge::objects::oba::ZoneConstraint::kNone,
         .enable_elevation = true,
         .snap = false},
        {.position = {.x = 0.0, .y = 1.0, .z = 1.0},
         // isotropic: one object_size_bits for all three axes
         .size = {.width = 16.0 / 31.0, .depth = 16.0 / 31.0, .height = 16.0 / 31.0},
         .zone = iclforge::objects::oba::ZoneConstraint::kScreenOnly,
         .enable_elevation = false,
         .snap = true},
        {.position = {.x = 1.0, .y = 0.0, .z = -1.0},
         // three separate axes: object_width/depth/height_bits
         .size = {.width = 5.0 / 31.0, .depth = 20.0 / 31.0, .height = 31.0 / 31.0},
         .zone = iclforge::objects::oba::ZoneConstraint::kSurroundOnly,
         .enable_elevation = true,
         .snap = true},
    }};

    const auto payload = iclforge::objects::oba::build_payload(program, objects);
    const auto decoded = iclforge::objects::oba::parse_payload(payload);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->objects.size() == objects.size());
    for (std::size_t i = 0; i < objects.size(); ++i) {
        CAPTURE(i);
        CHECK(decoded->objects[i].size.width == objects[i].size.width);
        CHECK(decoded->objects[i].size.depth == objects[i].size.depth);
        CHECK(decoded->objects[i].size.height == objects[i].size.height);
        CHECK(decoded->objects[i].snap == objects[i].snap);
        CHECK(decoded->objects[i].zone == objects[i].zone);
        CHECK(decoded->objects[i].enable_elevation == objects[i].enable_elevation);
    }
}

TEST_CASE("OAMD round-trips a non-default object priority", "[oba][oamd]") {
    // §5.6.1.3.2: the 5-bit field spans [0; 1) in 32nds, and 1,0 is reachable
    // only through b_default_object_priority - so 1,0 and 31/32 have to come
    // back distinguishable.
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 3};
    const std::array<iclforge::objects::oba::DynamicObject, 3> objects{{
        {.priority = 1.0},
        {.priority = 31.0 / 32.0},
        {.priority = 0.0},
    }};
    const auto payload = iclforge::objects::oba::build_payload(program, objects);
    const auto decoded = iclforge::objects::oba::parse_payload(payload);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->objects.size() == 3);
    CHECK(decoded->objects[0].priority == 1.0);
    CHECK(decoded->objects[1].priority == 31.0 / 32.0);
    CHECK(decoded->objects[2].priority == 0.0);
}

TEST_CASE("OAMD reads a program shape build_payload never writes", "[oba][oamd]") {
    // Hand-built rather than round-tripped, because the point is syntax the
    // writer has no way to produce: two md_update blocks, a second one coding
    // its object differentially, an explicit priority, a distance, a screen
    // reference and Table 18's "reuse the previous object's gain".
    iclforge::BitWriter w;
    // §5.6's flag arrays go out index 0 first, so element n lands at bit
    // (width - 1 - n) - the same transform oamd.cpp's flags_msb_first makes.
    const auto flags_index0_first = [](iclforge::BitWriter& into, std::uint32_t flags, int width) {
        std::uint32_t out = 0;
        for (int i = 0; i < width; ++i) {
            if ((flags & (1u << i)) != 0) {
                out |= 1u << (width - 1 - i);
            }
        }
        into.put(out, width);
    };

    w.put(0, 2);  // oa_md_version_bits
    w.put(1, 5);  // object_count_bits => 2 objects
    w.put(1, 1);  // b_dyn_object_only_program
    w.put(0, 1);  // b_lfe_present => both objects are dynamic
    w.put(0, 1);  // b_alternate_object_data_present
    w.put(1, 4);  // oa_element_count_bits

    // The object_element is measured after the fact, so it is built into its
    // own writer first and its size then prefixed - exactly what
    // build_payload's own probe pass does.
    iclforge::BitWriter e;
    e.put(0b10, 2);  // sample_offset_code: an explicit sample_offset_bits
    e.put(9, 5);     // sample_offset = 9 samples
    e.put(1, 3);     // num_obj_info_blocks_bits => 2 blocks
    e.put(0, 6);     // block[0] block_offset_factor
    e.put(0b10, 2);  // block[0] ramp_duration_code => 1536
    e.put(24, 6);    // block[1] block_offset_factor
    e.put(0b01, 2);  // block[1] ramp_duration_code => 512
    e.put(1, 1);     // b_reserved_data_not_present

    // --- object 0 -----------------------------------------------------------
    // block 0: status indices are implied, so this is the ordinary shape.
    e.put(0, 1);     // b_object_not_active
    e.put(0b10, 2);  // object_gain_idx: explicit
    e.put(9, 6);     // object_gain_bits 9 => +6 dB (Table 19's first range)
    e.put(0, 1);     // b_default_object_priority == 0
    e.put(8, 5);     // object_priority_bits => 8/32
    e.put(31, 6);    // pos3D_X_bits
    e.put(31, 6);    // pos3D_Y_bits
    e.put(1, 1);     // pos3D_Z_sign_bits: positive
    e.put(15, 4);    // pos3D_Z_bits => +1
    e.put(1, 1);     // b_object_distance_specified
    e.put(0, 1);     // b_object_at_infinity == 0
    e.put(3, 4);     // distance_factor_idx 3 => 2,0
    e.put(0, 3);     // zone_constraints_idx
    e.put(1, 1);     // b_enable_elevation
    e.put(0b00, 2);  // object_size_idx: point source
    e.put(1, 1);     // b_object_use_screen_ref
    e.put(5, 3);     // screen_factor_bits => (5 + 1) / 8
    e.put(3, 2);     // depth_factor_idx 3 => 2,0
    e.put(0, 1);     // b_object_snap
    e.put(0, 1);     // b_additional_table_data_exists
    // block 1: explicit status indices, a differential position, and a
    // "mixed" render info that names only the position group.
    e.put(0, 1);     // b_object_not_active
    e.put(0b10, 2);  // object_basic_info_status_idx: full REUSE, nothing coded
    e.put(0b11, 2);  // object_render_info_status_idx: mixed
    flags_index0_first(e, 1u << 3, 4);  // obj_render_info: position only (Table 31 index 3)
    e.put(1, 1);                     // b_differential_position_specified
    e.put(0b111, 3);                 // diff_pos3D_X_bits = -1
    e.put(0b000, 3);                 // diff_pos3D_Y_bits = 0
    e.put(0b110, 3);                 // diff_pos3D_Z_bits = -2
    e.put(0, 1);                     // b_object_distance_specified
    e.put(0, 1);                     // b_object_snap
    e.put(0, 1);                     // b_additional_table_data_exists

    // --- object 1 -----------------------------------------------------------
    e.put(0, 1);     // b_object_not_active
    e.put(0b11, 2);  // object_gain_idx: the previous object's gain in this block
    e.put(1, 1);     // b_default_object_priority
    e.put(0, 6);     // pos3D_X_bits
    e.put(0, 6);     // pos3D_Y_bits
    e.put(0, 1);     // pos3D_Z_sign_bits: negative
    e.put(15, 4);    // pos3D_Z_bits => -1
    e.put(0, 1);     // b_object_distance_specified
    e.put(4, 3);     // zone_constraints_idx 4 => screen only
    e.put(0, 1);     // b_enable_elevation
    e.put(0b01, 2);  // object_size_idx: isotropic
    e.put(31, 5);    // object_size_bits => 1,0 on all three axes
    e.put(0, 1);     // b_object_use_screen_ref
    e.put(1, 1);     // b_object_snap
    e.put(1, 1);     // b_additional_table_data_exists
    e.put(0, 4);     // additional_table_data_size_bits => 1 byte
    e.put(0xA5, 8);  // a byte this parser must skip, not interpret
    // block 1: inactive, so §5.5.9 codes nothing else for it at all.
    e.put(1, 1);     // b_object_not_active
    e.put(0, 1);     // b_additional_table_data_exists

    // bit_count() BEFORE take(), which empties the writer.
    const std::size_t element_bits = e.bit_count() + 1;  // + b_discard_unknown_element
    const auto element = e.take();
    const auto element_bytes = static_cast<std::uint32_t>((element_bits + 7) / 8);

    w.put(1, 4);  // oa_element_id_idx: object_element
    // oa_element_size_bits, variable_bits_max(4, 4). One group covers 0..15;
    // this element needs two, which is exactly the shape build_payload's own
    // put_variable_bits_max writes.
    const std::uint32_t size_value = element_bytes - 1;
    if (size_value < 16) {
        w.put(size_value, 4);
        w.put(0, 1);  // read_more
    } else {
        REQUIRE(size_value < 16 + 256);
        const std::uint32_t encoded = size_value - 16;
        w.put((encoded >> 4) & 0xFu, 4);
        w.put(1, 1);  // read_more
        w.put(encoded & 0xFu, 4);
        w.put(0, 1);  // read_more
    }
    w.put(0, 1);  // b_discard_unknown_element
    iclforge::BitReader replay{element};
    for (std::size_t bit = 0; bit + 1 < element_bits; ++bit) {
        w.put(replay.read_bit(), 1);
    }
    for (std::size_t bit = element_bits; bit < element_bytes * 8; ++bit) {
        w.put(0, 1);  // §5.6.4.14 padding
    }

    const auto payload = w.take();
    const auto decoded = iclforge::objects::oba::parse_payload(payload);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->blocks.size() == 2);
    CHECK(decoded->blocks[0].sample_offset == 9);
    CHECK(decoded->blocks[0].ramp_duration == 1536);
    CHECK(decoded->blocks[1].block_offset_factor == 24);
    CHECK(decoded->blocks[1].ramp_duration == 512);
    REQUIRE(decoded->objects.size() == 2);

    const auto& first = decoded->blocks[0].objects[0];
    CHECK(first.gain_db == 6.0);
    CHECK(first.priority == 8.0 / 32.0);
    CHECK(first.position.x == 31.0 / 62.0);
    CHECK(first.position.z == 1.0);
    REQUIRE(first.distance.has_value());
    CHECK_FALSE(first.distance->at_infinity);
    CHECK(first.distance->factor == 2.0);
    CHECK(first.screen_reference);
    CHECK(first.screen_factor == 6.0 / 8.0);
    CHECK(first.depth_factor == 2.0);

    // Block 1 reused the basic info and stepped the position; the distance
    // it did NOT re-send is gone, because §5.6.1.1.15's flag was re-read as 0.
    const auto& stepped = decoded->blocks[1].objects[0];
    CHECK(stepped.gain_db == 6.0);
    CHECK(stepped.priority == 8.0 / 32.0);
    CHECK(stepped.position.x == 30.0 / 62.0);
    CHECK(stepped.position.z == 1.0 - 2.0 / 15.0);
    CHECK_FALSE(stepped.distance.has_value());

    // Table 18's gain_idx 3 takes the PREVIOUS OBJECT's gain in the same block.
    const auto& second = decoded->blocks[0].objects[1];
    CHECK(second.gain_db == 6.0);
    CHECK(second.priority == 1.0);
    CHECK(second.zone == iclforge::objects::oba::ZoneConstraint::kScreenOnly);
    CHECK_FALSE(second.enable_elevation);
    CHECK(second.size.width == 1.0);
    CHECK(second.size.is_isotropic());
    CHECK(second.snap);
    CHECK(decoded->blocks[1].objects[1].active == false);
}

namespace {

// A payload of `objects` dynamic objects (no bed, no LFE) whose oa_elements have
// the given ids and contents. Each writer holds one element from after its
// b_discard_unknown_element.
std::vector<std::byte> payload_of_elements(
    int objects, std::vector<std::pair<std::uint32_t, iclforge::BitWriter>> elements) {
    iclforge::BitWriter w;
    w.put(0, 2);                                            // oa_md_version_bits
    w.put(static_cast<std::uint32_t>(objects - 1), 5);      // object_count_bits
    w.put(1, 1);                                            // b_dyn_object_only_program
    w.put(0, 1);                                            // b_lfe_present
    w.put(0, 1);                                            // b_alternate_object_data_present
    w.put(static_cast<std::uint32_t>(elements.size()), 4);  // oa_element_count_bits
    for (auto& [id, contents] : elements) {
        const std::size_t bits = contents.bit_count();
        const std::size_t bytes = (bits + 1 + 7) / 8;  // + b_discard_unknown_element
        REQUIRE(bytes <= 16);                          // oa_element_size_bits is a single group
        const auto element = contents.take();
        w.put(id, 4);                                     // oa_element_id_idx
        w.put(static_cast<std::uint32_t>(bytes - 1), 4);  // oa_element_size_bits
        w.put(0, 1);                                      // read_more
        w.put(0, 1);                                      // b_discard_unknown_element
        iclforge::BitReader r{element};
        for (std::size_t bit = 0; bit < bits; ++bit) {
            w.put(r.read_bit(), 1);
        }
        w.put(0, static_cast<int>(bytes * 8 - bits - 1));  // padding
    }
    return w.take();
}

// §5.5.5 up to the first object: `blocks` updates, 256 samples apart.
void put_update_blocks(iclforge::BitWriter& e, int blocks) {
    e.put(0, 2);                                       // sample_offset_code: 0
    e.put(static_cast<std::uint32_t>(blocks - 1), 3);  // num_obj_info_blocks_bits
    for (int blk = 0; blk < blocks; ++blk) {
        e.put(static_cast<std::uint32_t>(blk * 8), 6);  // block_offset_factor
        e.put(0, 2);                                    // ramp_duration_code
    }
    e.put(1, 1);  // b_reserved_data_not_present
}

// A block 0 for an active object in the middle of the room, with the given
// object_gain_idx and the default priority.
void put_first_block(iclforge::BitWriter& e, std::uint32_t gain_idx, std::uint32_t gain_bits = 0) {
    e.put(0, 1);  // b_object_not_active
    e.put(gain_idx, 2);
    if (gain_idx == 2) {
        e.put(gain_bits, 6);
    }
    e.put(1, 1);   // b_default_object_priority
    e.put(31, 6);  // pos3D_X_bits
    e.put(31, 6);  // pos3D_Y_bits
    e.put(1, 1);   // pos3D_Z_sign_bits
    e.put(0, 4);   // pos3D_Z_bits
    e.put(0, 1);   // b_object_distance_specified
    e.put(0, 3);   // zone_constraints_idx
    e.put(1, 1);   // b_enable_elevation
    e.put(0, 2);   // object_size_idx
    e.put(0, 1);   // b_object_use_screen_ref
    e.put(0, 1);   // b_object_snap
    e.put(0, 1);   // b_additional_table_data_exists
}

// A later block that keeps its render info and states only its basic info's
// status: 0 is Table 28's default, 2 its full reuse.
void put_later_block(iclforge::BitWriter& e, std::uint32_t basic_status) {
    e.put(0, 1);  // b_object_not_active
    e.put(basic_status, 2);
    e.put(2, 2);  // object_render_info_status_idx: reuse
    e.put(0, 1);  // b_additional_table_data_exists
}

void put_inactive_block(iclforge::BitWriter& e) {
    e.put(1, 1);  // b_object_not_active
    e.put(0, 1);  // b_additional_table_data_exists
}

}  // namespace

TEST_CASE("OAMD reads Table 28's default basic info as a silent object", "[oba][oamd]") {
    iclforge::BitWriter e;
    put_update_blocks(e, 3);
    put_first_block(e, 0);
    put_later_block(e, 0);  // -inf dB at priority 0
    put_later_block(e, 2);  // and the same again
    const auto decoded =
        iclforge::objects::oba::parse_payload(payload_of_elements(1, {{1, std::move(e)}}));
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->blocks.size() == 3);
    CHECK(decoded->blocks[0].objects[0].active);
    CHECK(decoded->blocks[0].objects[0].gain_db == 0.0);
    CHECK(decoded->blocks[0].objects[0].priority == 1.0);
    for (const std::size_t blk : {std::size_t{1}, std::size_t{2}}) {
        CAPTURE(blk);
        const auto& object = decoded->blocks[blk].objects[0];
        CHECK_FALSE(object.active);
        CHECK(object.gain_db == -49.0);
        CHECK(object.priority == 0.0);
        CHECK(object.position.x == 31.0 / 62.0);  // its render info is a separate matter
    }
}

TEST_CASE("OAMD keeps an object silent for as long as its -inf dB gain is reused", "[oba][oamd]") {
    // Object 0 goes silent by gain code, object 1 takes the previous object's gain, and object 2
    // is not active at first, which leaves it Table 28's default to reuse.
    iclforge::BitWriter e;
    put_update_blocks(e, 2);
    put_first_block(e, 1);
    put_later_block(e, 2);
    put_first_block(e, 3);
    put_later_block(e, 2);
    put_inactive_block(e);
    put_later_block(e, 2);
    const auto decoded =
        iclforge::objects::oba::parse_payload(payload_of_elements(3, {{1, std::move(e)}}));
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->blocks.size() == 2);
    for (std::size_t blk = 0; blk < 2; ++blk) {
        for (std::size_t object = 0; object < 3; ++object) {
            CAPTURE(blk, object);
            CHECK_FALSE(decoded->blocks[blk].objects[object].active);
        }
    }
}

TEST_CASE("OAMD's previous object gain is the previous object's own, sent or reused",
          "[oba][oamd]") {
    // In block 1 object 0 reuses its +6 dB without sending it, and object 1 asks for the gain of
    // the object before it.
    iclforge::BitWriter e;
    put_update_blocks(e, 2);
    put_first_block(e, 2, 9);  // +6 dB
    put_later_block(e, 2);
    put_first_block(e, 0);
    e.put(0, 1);     // b_object_not_active
    e.put(3, 2);     // object_basic_info_status_idx: mixed
    e.put(0b01, 2);  // obj_basic_info, index 0 first: the gain alone
    e.put(3, 2);     // object_gain_idx: the previous object's
    e.put(2, 2);     // object_render_info_status_idx: reuse
    e.put(0, 1);     // b_additional_table_data_exists
    const auto decoded =
        iclforge::objects::oba::parse_payload(payload_of_elements(2, {{1, std::move(e)}}));
    REQUIRE(decoded.has_value());
    CHECK(decoded->blocks[0].objects[1].gain_db == 0.0);
    CHECK(decoded->blocks[1].objects[0].gain_db == 6.0);
    CHECK(decoded->blocks[1].objects[1].gain_db == 6.0);
    CHECK(decoded->blocks[1].objects[1].active);
}

TEST_CASE("OAMD reads the extended element of an object at -inf dB", "[oba][oamd]") {
    // §5.5.14 and §5.5.15 leave out an object that is not active, and an object at -inf dB is
    // active: it sends its bits, and the object after it is read from the right place.
    iclforge::BitWriter e;
    put_update_blocks(e, 1);
    put_first_block(e, 1);
    put_first_block(e, 0);
    iclforge::BitWriter x;
    x.put(1, 1);  // b_obj_div_block
    x.put(1, 1);  // object 0: b_object_divergence
    x.put(0, 2);  // object_div_mode
    x.put(1, 2);  // object_div_table => 0.608529
    x.put(1, 1);  // object 1
    x.put(0, 2);
    x.put(2, 2);  // => 0.704833
    x.put(0, 1);  // b_ext_prec_pos_block
    const auto decoded = iclforge::objects::oba::parse_payload(
        payload_of_elements(2, {{1, std::move(e)}, {5, std::move(x)}}));
    REQUIRE(decoded.has_value());
    CHECK_FALSE(decoded->objects[0].active);
    CHECK(decoded->objects[0].divergence == 0.608529);
    CHECK(decoded->objects[1].active);
    CHECK(decoded->objects[1].divergence == 0.704833);
}

TEST_CASE("OAMD skips an oa_element it does not recognise", "[oba][oamd]") {
    // §5.6.4.3's whole purpose: an unknown element costs a decoder a seek,
    // not the payload. Built by splicing a reserved-id element in front of a
    // real one produced by build_payload.
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = true, .dynamic_objects = 1};
    const std::array<iclforge::objects::oba::DynamicObject, 1> objects{
        {{.position = {.x = 0.5, .y = 0.5, .z = 0.0}}}};
    const auto original = iclforge::objects::oba::build_payload(program, objects);
    REQUIRE(iclforge::objects::oba::parse_payload(original).has_value());

    // Re-emit the payload with oa_element_count 2 and a 2-byte element of
    // reserved id 7 ahead of the real one.
    iclforge::BitReader r{original};
    iclforge::BitWriter w;
    for (int bit = 0; bit < 2 + 5 + 1 + 1 + 1; ++bit) {  // through b_alternate_object_data_present
        w.put(r.read_bit(), 1);
    }
    CHECK(r.read(4) == 1);  // oa_element_count_bits
    w.put(2, 4);
    w.put(7, 4);     // oa_element_id_idx 7: reserved (Table 26)
    w.put(1, 4);     // oa_element_size_bits => 2 bytes
    w.put(0, 1);     // read_more
    w.put(0, 1);     // b_discard_unknown_element
    w.put(0x5A, 8);  // contents this parser must not try to interpret
    w.put(0x7F, 7);
    const std::size_t remaining = original.size() * 8 - r.bit_position();
    for (std::size_t bit = 0; bit < remaining; ++bit) {
        w.put(r.read_bit(), 1);
    }

    const auto spliced = w.take();
    const auto decoded = iclforge::objects::oba::parse_payload(spliced);
    REQUIRE(decoded.has_value());
    CHECK(decoded->skipped_elements == std::vector<int>{7});
    REQUIRE(decoded->objects.size() == 1);
    CHECK(decoded->objects[0].position.x == 31.0 / 62.0);
}

// --- extended_object_element: obj_div_block ---------------------------------

namespace {

// One object's obj_div_block entry for one update block (§5.5.14).
struct DivEntry {
    bool present = true;      // b_object_divergence
    std::uint32_t mode = 0;   // object_div_mode
    std::uint32_t value = 0;  // object_div_table (2 bits) or object_div_code (6 bits)
};

constexpr DivEntry kAbsent{.present = false};

// Builds a payload with `entries.size()` dynamic objects and
// `entries[0].size()` update blocks, splices an extended_object_element
// (oa_element_id_idx 5) in behind its object_element, and returns every
// block's decoded divergence as [object][block].
std::vector<std::vector<double>> decode_divergence(
    const std::vector<std::vector<DivEntry>>& entries) {
    const int objects = static_cast<int>(entries.size());
    const int blocks = static_cast<int>(entries.front().size());

    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = true, .dynamic_objects = objects};
    const std::vector<iclforge::objects::oba::DynamicObject> state(
        static_cast<std::size_t>(objects));
    std::vector<iclforge::objects::oba::ObjectUpdate> updates;
    for (int blk = 0; blk < blocks; ++blk) {
        updates.push_back({.block_offset_factor = blk * 4, .ramp_duration = 512, .objects = state});
    }
    const auto original = iclforge::objects::oba::build_payload_updates(program, updates);

    // The extended element's own contents, §5.5.13: b_obj_div_block, then
    // each object's blocks in turn, then b_ext_prec_pos_block.
    iclforge::BitWriter e;
    e.put(0, 1);  // b_discard_unknown_element
    e.put(1, 1);  // b_obj_div_block
    for (const auto& per_object : entries) {
        for (const auto& entry : per_object) {
            e.put(entry.present ? 1 : 0, 1);  // b_object_divergence
            if (!entry.present) {
                continue;
            }
            e.put(entry.mode, 2);  // object_div_mode
            if (entry.mode == 0) {
                e.put(entry.value, 2);  // object_div_table
            } else if (entry.mode >= 2) {
                e.put(entry.value, 6);  // object_div_code
            }
        }
    }
    e.put(0, 1);  // b_ext_prec_pos_block
    const std::size_t element_bits = e.bit_count();
    const std::size_t element_bytes = (element_bits + 7) / 8;
    REQUIRE(element_bytes <= 16);  // oa_element_size_bits below is a single group
    e.align();
    const auto element = e.take();

    // Re-emit the payload: header, the object_element as it was, the new
    // element, then whatever followed.
    iclforge::BitReader r{original};
    iclforge::BitWriter w;
    for (int bit = 0; bit < 2 + 5 + 1 + 1 + 1; ++bit) {  // through b_alternate_object_data_present
        w.put(r.read_bit(), 1);
    }
    REQUIRE(r.read(4) == 1);  // oa_element_count_bits
    w.put(2, 4);
    const std::size_t object_element_begin = r.bit_position();
    r.skip(4);  // oa_element_id_idx
    const std::size_t object_element_bytes = read_variable_bits_max(r, 4, 4) + 1;
    const std::size_t object_element_end = r.bit_position() + object_element_bytes * 8;
    {
        iclforge::BitReader copy{original};
        copy.skip(object_element_begin);
        for (std::size_t bit = object_element_begin; bit < object_element_end; ++bit) {
            w.put(copy.read_bit(), 1);
        }
    }
    r.skip(object_element_bytes * 8);

    w.put(5, 4);  // oa_element_id_idx: extended_object_element
    w.put(static_cast<std::uint32_t>(element_bytes - 1), 4);  // oa_element_size_bits
    w.put(0, 1);                                              // read_more
    {
        iclforge::BitReader copy{element};
        for (std::size_t bit = 0; bit < element_bytes * 8; ++bit) {
            w.put(copy.read_bit(), 1);
        }
    }
    const std::size_t remaining = original.size() * 8 - r.bit_position();
    for (std::size_t bit = 0; bit < remaining; ++bit) {
        w.put(r.read_bit(), 1);
    }

    const auto decoded = iclforge::objects::oba::parse_payload(w.take());
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->blocks.size() == static_cast<std::size_t>(blocks));
    std::vector<std::vector<double>> out(static_cast<std::size_t>(objects));
    for (int object = 0; object < objects; ++object) {
        for (int blk = 0; blk < blocks; ++blk) {
            out[static_cast<std::size_t>(object)].push_back(
                decoded->blocks[static_cast<std::size_t>(blk)]
                    .objects[static_cast<std::size_t>(object)]
                    .divergence);
        }
        // `objects` is the first block's state, so it follows block 0.
        CHECK(decoded->objects[static_cast<std::size_t>(object)].divergence ==
              out[static_cast<std::size_t>(object)].front());
    }
    return out;
}

}  // namespace

TEST_CASE("OAMD obj_div_block mode 0 reads TS 103 420 Table 41", "[oba][oamd]") {
    // §5.6.6.3.3 Table 41, all four indices, one per update block.
    const auto divergence = decode_divergence({{
        {.mode = 0, .value = 0},
        {.mode = 0, .value = 1},
        {.mode = 0, .value = 2},
        {.mode = 0, .value = 3},
    }});
    REQUIRE(divergence.size() == 1);
    CHECK(divergence[0] == std::vector<double>{0.500755, 0.608529, 0.704833, 1.0});
}

TEST_CASE("OAMD obj_div_block mode 2 reads TS 103 420 Table 42", "[oba][oamd]") {
    // The values the standard prints at the ends and at three interior codes.
    // Codes 26, 29 and 32 hold the same values as Table 41's indices 0 to 2,
    // which is a second check on the table against the standard itself.
    const auto spot = decode_divergence({{
        {.mode = 2, .value = 1},
        {.mode = 2, .value = 2},
        {.mode = 2, .value = 26},
        {.mode = 2, .value = 29},
        {.mode = 2, .value = 32},
        {.mode = 2, .value = 63},
    }});
    CHECK(spot[0] == std::vector<double>{0.0, 0.004026, 0.500755, 0.608529, 0.704833, 1.0});

    // Every code, eight update blocks at a time: each step is a larger
    // divergence than the one before, from 0 to 1.
    std::vector<double> all;
    for (std::uint32_t first = 1; first <= 63; first += 8) {
        std::vector<DivEntry> blocks;
        for (std::uint32_t code = first; code < first + 8 && code <= 63; ++code) {
            blocks.push_back({.mode = 2, .value = code});
        }
        const auto divergence = decode_divergence({blocks});
        all.insert(all.end(), divergence[0].begin(), divergence[0].end());
    }
    REQUIRE(all.size() == 63);
    CHECK(all.front() == 0.0);
    CHECK(all.back() == 1.0);
    for (std::size_t i = 1; i < all.size(); ++i) {
        CHECK(all[i] > all[i - 1]);
    }
}

TEST_CASE("OAMD obj_div_block mode 1 reuses the previous block's divergence", "[oba][oamd]") {
    // Table 40: "reuse object_divergence as transmitted in the previous
    // obj_info_block", kept per object. Entries run object by object on the
    // wire, so the second object's differing history shows the two do not mix.
    const auto divergence = decode_divergence({
        {
            {.mode = 1},               // no previous block in this payload: 0
            {.mode = 0, .value = 1},   // 0.608529
            {.mode = 1},               // reuse: 0.608529
            {.mode = 1},               // reuse again, from the reused one
            kAbsent,                   // nothing sent: 0
            {.mode = 1},               // reuse of a block that sent nothing: 0
            {.mode = 2, .value = 63},  // 1
            {.mode = 1},               // 1
        },
        {
            {.mode = 2, .value = 26},  // 0.500755
            {.mode = 1},               // 0.500755
            {.mode = 0, .value = 3},   // 1
            {.mode = 1},               // 1
            {.mode = 1},               // 1
            kAbsent,                   // 0
            {.mode = 0, .value = 0},   // 0.500755
            {.mode = 1},               // 0.500755
        },
    });
    REQUIRE(divergence.size() == 2);
    CHECK(divergence[0] ==
          std::vector<double>{0.0, 0.608529, 0.608529, 0.608529, 0.0, 0.0, 1.0, 1.0});
    CHECK(divergence[1] ==
          std::vector<double>{0.500755, 0.500755, 1.0, 1.0, 1.0, 0.0, 0.500755, 0.500755});
}

TEST_CASE("OAMD obj_div_block reads the reserved mode 3 and code 0 as the decoder defines them",
          "[oba][oamd]") {
    // Table 40 reserves object_div_mode 3 and Table 42 reserves object_div_code 0, yet §5.5.14
    // reads a 6-bit object_div_code for mode 3. The decoder takes code 0 as no divergence and
    // reads mode 3's code like mode 2's. What matters most here is that the bits are consumed, so
    // each entry after a reserved one is checked too.
    const auto divergence = decode_divergence({{
        {.mode = 0, .value = 2},   // 0.704833
        {.mode = 2, .value = 0},   // reserved code: no divergence
        {.mode = 1},               // reuse of that: 0
        {.mode = 3, .value = 63},  // reserved mode, code 63
        {.mode = 1},               // reuse: 1
        {.mode = 0, .value = 1},   // 0.608529
    }});
    CHECK(divergence[0] == std::vector<double>{0.704833, 0.0, 0.0, 1.0, 1.0, 0.608529});
}

// --- Encoder breadth: syntax build_payload used to hardcode away -----------

TEST_CASE("OAMD writes b_object_not_active and nothing else for a silent object",
         "[oba][oamd]") {
    // §5.5.9's short-circuit on the WRITE side: object 1 gets exactly two
    // bits (not_active, then b_additional_table_data_exists), none of the
    // basic/render info object 0 gets right beside it.
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 2};
    const std::array<iclforge::objects::oba::DynamicObject, 2> objects{{
        {.position = {.x = 0.5, .y = 0.5, .z = 0.0}, .gain_db = 0.0},
        {.position = {.x = 1.0, .y = 0.0, .z = -1.0}, .gain_db = 9.0, .active = false},
    }};
    const auto payload = iclforge::objects::oba::build_payload(program, objects);
    iclforge::BitReader r{payload};

    r.skip(2 + 5);  // version, object_count
    r.skip(1 + 1);  // b_dyn_object_only_program, b_lfe_present
    r.skip(1 + 4);  // alternate data, oa_element_count
    r.skip(4);      // oa_element_id_idx
    read_variable_bits_max(r, 4, 4);  // oa_element_size_bits
    r.skip(1);      // b_discard_unknown_element
    r.skip(2 + 3 + 6 + 2 + 1);  // md_update_info, block_update_info, reserved

    // Object 0: active, the ordinary shape - skipped over, not checked here.
    r.skip(1 + 2 + 1);          // not_active, gain (0 dB), priority
    r.skip(6 + 6 + 1 + 4 + 1);  // position and distance
    r.skip(3 + 1 + 2 + 1 + 1);  // zone, size, screen ref, snap
    r.skip(1);                  // b_additional_table_data_exists

    // Object 1: not active. Exactly two bits, nothing else before the
    // element's own trailing padding.
    CHECK(r.read(1) == 1);  // b_object_not_active
    CHECK(r.read(1) == 0);  // b_additional_table_data_exists
    CHECK_FALSE(r.overflowed());
    CHECK(payload.size() * 8 - r.bit_position() < 8);
}

TEST_CASE("OAMD round-trips an inactive object back to its defaults", "[oba][oamd]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 2};
    // Object 0's position sits exactly on the quantizer's grid (0, 1 over
    // 62nds/15ths), the same reason the very first OAMD test in this file can
    // assert exact codes rather than tolerances - a mid-scale value like 0.25
    // does not survive round-tripping exactly and would be the wrong thing to
    // compare with ==. Object 1's fields do not need that care: nothing about
    // it is transmitted at all, so what it held going in is never compared.
    const std::array<iclforge::objects::oba::DynamicObject, 2> objects{{
        {.position = {.x = 0.0, .y = 1.0, .z = -1.0}, .gain_db = -6.0},
        // Every field below is a value build_payload would ordinarily
        // transmit - active = false is what has to suppress all of them.
        {.position = {.x = 1.0, .y = 0.0, .z = -1.0},
         .gain_db = 9.0,
         .size = {.width = 0.5, .depth = 0.5, .height = 0.5},
         .priority = 0.5,
         .zone = iclforge::objects::oba::ZoneConstraint::kScreenOnly,
         .snap = true,
         .active = false},
    }};
    const auto payload = iclforge::objects::oba::build_payload(program, objects);
    const auto decoded = iclforge::objects::oba::parse_payload(payload);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->objects.size() == 2);

    CHECK(decoded->objects[0].active);
    CHECK(decoded->objects[0].position.x == 0.0);
    CHECK(decoded->objects[0].position.y == 1.0);
    CHECK(decoded->objects[0].gain_db == -6.0);

    const auto& inactive = decoded->objects[1];
    CHECK_FALSE(inactive.active);
    // Nothing was transmitted for it, so it comes back as a fresh
    // DynamicObject{.active = false} - not the values it was given.
    CHECK(inactive.position.x == iclforge::objects::oba::DynamicObject{}.position.x);
    CHECK(inactive.position.y == iclforge::objects::oba::DynamicObject{}.position.y);
    CHECK(inactive.gain_db == 0.0);
    CHECK(inactive.priority == 1.0);
    CHECK(inactive.size.is_point());
    CHECK(inactive.zone == iclforge::objects::oba::ZoneConstraint::kNone);
    CHECK_FALSE(inactive.snap);
}

TEST_CASE("OAMD writes every representable sample_offset_code shape", "[oba][oamd]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 1};
    const std::array<iclforge::objects::oba::DynamicObject, 1> objects{
        {{.position = {.x = 0.5, .y = 0.5, .z = 0.0}}}};

    const auto skip_to_sample_offset = [](iclforge::BitReader& r) {
        r.skip(2 + 5);  // version, object_count
        r.skip(1 + 1);  // b_dyn_object_only_program, b_lfe_present
        r.skip(1 + 4);  // alternate data, oa_element_count
        r.skip(4);      // oa_element_id_idx
        read_variable_bits_max(r, 4, 4);  // oa_element_size_bits
        r.skip(1);      // b_discard_unknown_element
    };

    SECTION("zero takes the one-code-word shape") {
        const iclforge::objects::oba::ObjectUpdate update{.sample_offset = 0, .objects = objects};
        const auto payload =
            iclforge::objects::oba::build_payload_updates(program, std::span{&update, 1});
        iclforge::BitReader r{payload};
        skip_to_sample_offset(r);
        CHECK(r.read(2) == 0b00);
    }
    SECTION("a Table 23 value takes the two-bit index shape") {
        constexpr std::array<int, 4> kOffsets{8, 16, 18, 24};
        for (std::size_t i = 0; i < kOffsets.size(); ++i) {
            CAPTURE(kOffsets[i]);
            const iclforge::objects::oba::ObjectUpdate update{.sample_offset = kOffsets[i],
                                                     .objects = objects};
            const auto payload =
                iclforge::objects::oba::build_payload_updates(program, std::span{&update, 1});
            iclforge::BitReader r{payload};
            skip_to_sample_offset(r);
            CHECK(r.read(2) == 0b01);
            CHECK(r.read(2) == i);
        }
    }
    SECTION("any other in-range value takes the 5-bit literal") {
        for (const int offset : {1, 5, 30, 31}) {
            CAPTURE(offset);
            const iclforge::objects::oba::ObjectUpdate update{.sample_offset = offset,
                                                              .objects = objects};
            const auto payload =
                iclforge::objects::oba::build_payload_updates(program, std::span{&update, 1});
            iclforge::BitReader r{payload};
            skip_to_sample_offset(r);
            CHECK(r.read(2) == 0b10);
            CHECK(r.read(5) == static_cast<std::uint32_t>(offset));
        }
    }
}

TEST_CASE("OAMD round-trips every representable sample_offset value", "[oba][oamd]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 1};
    const std::array<iclforge::objects::oba::DynamicObject, 1> objects{
        {{.position = {.x = 0.5, .y = 0.5, .z = 0.0}}}};
    for (const int offset : {0, 8, 16, 18, 24, 1, 5, 30, 31}) {
        CAPTURE(offset);
        const iclforge::objects::oba::ObjectUpdate update{.sample_offset = offset,
                                                          .objects = objects};
        const auto payload =
            iclforge::objects::oba::build_payload_updates(program, std::span{&update, 1});
        const auto decoded = iclforge::objects::oba::parse_payload(payload);
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->blocks.size() == 1);
        CHECK(decoded->blocks[0].sample_offset == offset);
    }
}

TEST_CASE("OAMD writes several metadata updates within one frame", "[oba][oamd]") {
    // A bed's LFE plus two dynamic objects, one of which goes quiet in the
    // second update - exercises the anchored object's "reuse" path, the
    // dynamic objects' "full, absolute" path, and the not_active
    // short-circuit together, all at blk != 0.
    const iclforge::objects::oba::Program program{
        .dynamic_only = false, .bed = iclforge::objects::oba::bed::kLfe, .dynamic_objects = 2};

    const std::array<iclforge::objects::oba::DynamicObject, 2> first_block{{
        {.position = {.x = 0.0, .y = 0.0, .z = 0.0}, .gain_db = 0.0},
        {.position = {.x = 1.0, .y = 1.0, .z = 1.0}, .gain_db = -6.0},
    }};
    const std::array<iclforge::objects::oba::DynamicObject, 2> second_block{{
        {.position = {.x = 0.5, .y = 0.5, .z = 0.0}, .gain_db = 3.0},
        {.active = false},
    }};
    const std::array<iclforge::objects::oba::ObjectUpdate, 2> updates{{
        {.block_offset_factor = 0, .ramp_duration = 768, .objects = first_block},
        {.block_offset_factor = 40, .ramp_duration = 512, .objects = second_block},
    }};

    const auto payload = iclforge::objects::oba::build_payload_updates(program, updates);
    const auto decoded = iclforge::objects::oba::parse_payload(payload);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->blocks.size() == 2);

    CHECK(decoded->blocks[0].block_offset_factor == 0);
    CHECK(decoded->blocks[0].ramp_duration == 768);
    CHECK(decoded->blocks[1].block_offset_factor == 40);
    CHECK(decoded->blocks[1].ramp_duration == 512);

    REQUIRE(decoded->blocks[0].objects.size() == 2);
    CHECK(decoded->blocks[0].objects[0].position.x == 0.0);
    CHECK(decoded->blocks[0].objects[1].gain_db == -6.0);
    CHECK(decoded->blocks[0].objects[0].active);
    CHECK(decoded->blocks[0].objects[1].active);

    REQUIRE(decoded->blocks[1].objects.size() == 2);
    CHECK(decoded->blocks[1].objects[0].position.x == 0.5);
    CHECK(decoded->blocks[1].objects[0].gain_db == 3.0);
    CHECK(decoded->blocks[1].objects[0].active);
    CHECK_FALSE(decoded->blocks[1].objects[1].active);

    // objects/program still describe the FIRST block, matching every other
    // overload's contract - a caller that does not care about intra-frame
    // motion reads these two exactly as it always could.
    CHECK(decoded->objects[0].position.x == 0.0);
    CHECK(decoded->objects[1].gain_db == -6.0);
}

TEST_CASE("JOC parses every Table 47 downmix configuration it can", "[oba][joc]") {
    CHECK(iclforge::ac3::oba::joc::dmx_channel_count(iclforge::ac3::oba::joc::kDmxConfig5X) == 5);
    CHECK(iclforge::ac3::oba::joc::dmx_channel_count(iclforge::ac3::oba::joc::kDmxConfig7X) == 7);
    CHECK(iclforge::ac3::oba::joc::dmx_channel_count(iclforge::ac3::oba::joc::kDmxConfig5XPlus2) ==
          7);
    CHECK(iclforge::ac3::oba::joc::dmx_channel_count(
              iclforge::ac3::oba::joc::kDmxConfig5XPhaseShift) == 5);
    CHECK(iclforge::ac3::oba::joc::dmx_channel_count(
              iclforge::ac3::oba::joc::kDmxConfig5XPlus2PhaseShift) == 7);
    // Table 48 reserves 5..7 and gives them no channel count, which is what
    // parse_payload keys its refusal off.
    CHECK(iclforge::ac3::oba::joc::dmx_channel_count(5) == 0);
    CHECK(iclforge::ac3::oba::joc::dmx_channel_count(7) == 0);

    for (const int config :
         {iclforge::ac3::oba::joc::kDmxConfig5XPhaseShift, iclforge::ac3::oba::joc::kDmxConfig7X}) {
        CAPTURE(config);
        const int channels = iclforge::ac3::oba::joc::dmx_channel_count(config);
        iclforge::BitWriter w;
        w.put(static_cast<std::uint32_t>(config), 3);
        w.put(1, 6);  // joc_num_objects_bits => 2 objects
        w.put(0, 3);  // joc_ext_config_idx
        w.put(3, 3);  // joc_clipgain_x_bits
        w.put(4, 5);  // joc_clipgain_y_bits
        w.put(7, 10);  // joc_seq_count_bits
        // Two objects with DIFFERENT band counts and quantizers - the case
        // FrameParameters used to have no room to represent.
        w.put(1, 1);  // b_joc_obj_present
        w.put(0, 3);  // joc_num_bands_idx 0 => 1 band
        w.put(0, 1);  // b_joc_sparse
        w.put(0, 1);  // joc_num_quant_idx: coarse
        w.put(0, 1);  // joc_slope_idx: smooth
        w.put(0, 1);  // joc_num_dpoints_bits => 1
        w.put(1, 1);  // b_joc_obj_present
        w.put(1, 3);  // joc_num_bands_idx 1 => 3 bands
        w.put(0, 1);  // b_joc_sparse
        w.put(1, 1);  // joc_num_quant_idx: fine
        w.put(0, 1);  // joc_slope_idx
        w.put(0, 1);  // joc_num_dpoints_bits
        // joc_data: the shortest codeword in each table is value 0, one bit.
        for (int object = 0; object < 2; ++object) {
            const int bands = object == 0 ? 1 : 3;
            for (int ch = 0; ch < channels; ++ch) {
                for (int band = 0; band < bands; ++band) {
                    w.put(0, 1);
                }
            }
        }
        const auto payload = w.take();

        const auto decoded = iclforge::ac3::oba::joc::parse_payload(payload);
        REQUIRE(decoded.has_value());
        CHECK(decoded->dmx_config_idx == config);
        CHECK(decoded->channels == channels);
        CHECK(decoded->objects == 2);
        REQUIRE(decoded->shapes.size() == 2);
        CHECK(decoded->shapes[0].num_bands_idx == 0);
        CHECK_FALSE(decoded->shapes[0].fine_quant);
        CHECK(decoded->shapes[1].num_bands_idx == 1);
        CHECK(decoded->shapes[1].fine_quant);
        // §6.3.3.2: joc_clipgain = 1 + (y/32) * 2^(x-4).
        CHECK(decoded->clip_gain == Catch::Approx(1.0 + (4.0 / 32.0) * std::exp2(3.0 - 4.0)));
        CHECK(decoded->seq_count == 7);
        // Value 0 in each table is the largest negative step; what matters
        // here is that the matrix is sized per object, not per frame.
        CHECK(decoded->matrix.size() == decoded->coefficient_count());
        CHECK(decoded->coefficient_count() ==
              static_cast<std::size_t>(channels) * (1 + 3));
    }
}

TEST_CASE("JOC refuses the two headers that carry no length", "[oba][joc]") {
    const auto header = [](int dmx_config, int ext_config) {
        iclforge::BitWriter w;
        w.put(static_cast<std::uint32_t>(dmx_config), 3);
        w.put(0, 6);
        w.put(static_cast<std::uint32_t>(ext_config), 3);
        w.put(0, 3);
        w.put(0, 5);
        w.put(0, 10);
        w.put(1, 1);
        w.put(0, 3);
        w.put(0, 1);
        w.put(0, 1);
        w.put(0, 1);
        w.put(0, 1);
        for (int ch = 0; ch < 5; ++ch) {
            w.put(0, 1);
        }
        return w.take();
    };
    // A reserved joc_dmx_config_idx: Table 48 names no channel count, so
    // joc_data has no loop bound.
    CHECK_FALSE(iclforge::ac3::oba::joc::parse_payload(header(6, 0)).has_value());
    // A nonzero joc_ext_config_idx: §6.2.1 gives joc_ext_data() no syntax at
    // all, so there is nothing to skip past either.
    CHECK_FALSE(iclforge::ac3::oba::joc::parse_payload(header(0, 1)).has_value());
}

TEST_CASE("EMDF reports a payload configuration outside Table 56's shape", "[emdf]") {
    // Real Dolby streams mix configurations inside one container - the DD+
    // JOC fixture sends OAMD with payload_frame_aligned 0 beside JOC with it
    // set. This builds the same asymmetry by hand.
    iclforge::BitWriter w;
    w.put(0, 2);  // emdf_version
    w.put(0, 3);  // key_id
    // payload 1: a sample offset and a duration, so the alignment branch is
    // never entered but priority/proc_allowed still are.
    w.put(11, 5);   // emdf_payload_id: OAMD
    w.put(1, 1);    // smploffste
    w.put(640, 11); // smploffst
    w.put(0, 1);    // reserved
    w.put(1, 1);    // duratione
    w.put(5, 11);   // duration, one variable_bits group
    w.put(0, 1);    // read_more
    w.put(0, 1);    // groupide
    w.put(0, 1);    // codecdatae
    w.put(0, 1);    // discard_unknown_payload
    w.put(9, 5);    // priority
    w.put(2, 2);    // proc_allowed
    w.put(1, 8);    // emdf_payload_size: 1 byte
    w.put(0, 1);    // read_more
    w.put(0xC3, 8);
    // payload 2: the id-extension escape (§H.2.2.2.2), and discard_unknown
    // set so the whole alignment/priority tail is absent.
    w.put(0x1F, 5);  // emdf_payload_id escape
    w.put(4, 5);     // + variable_bits(5) => id 35
    w.put(0, 1);     // read_more
    w.put(0, 1);     // smploffste
    w.put(0, 1);     // duratione
    w.put(0, 1);     // groupide
    w.put(0, 1);     // codecdatae
    w.put(1, 1);     // discard_unknown_payload
    w.put(2, 8);     // emdf_payload_size: 2 bytes
    w.put(0, 1);     // read_more
    w.put(0x11, 8);
    w.put(0x22, 8);
    w.put(0, 5);     // terminating emdf_payload_id
    w.put(0b11, 2);  // protection_length_primary: 128 bits
    w.put(0b00, 2);  // protection_length_secondary: none
    for (int i = 0; i < 4; ++i) {
        w.put(0, 32);
    }
    const auto body = w.take();

    iclforge::BitWriter framed;
    framed.put(iclforge::objects::emdf::kSyncWord, 16);
    framed.put(static_cast<std::uint32_t>(body.size()), 16);
    for (const auto byte : body) {
        framed.put(std::to_integer<std::uint32_t>(byte), 8);
    }
    const auto data = framed.take();

    const auto result = iclforge::objects::emdf::parse_container(data);
    REQUIRE(result.has_value());
    REQUIRE(result->has_value());
    const auto& payloads = **result;
    REQUIRE(payloads.size() == 2);

    CHECK(payloads[0].id == iclforge::objects::emdf::kPayloadIdOamd);
    CHECK(payloads[0].config.sample_offset == 640);
    CHECK(payloads[0].config.duration == 5);
    CHECK(payloads[0].config.group_id == -1);
    CHECK_FALSE(payloads[0].config.frame_aligned);
    CHECK(payloads[0].config.priority == 9);
    CHECK(payloads[0].config.proc_allowed == 2);
    CHECK(payloads[0].bytes.size() == 1);

    CHECK(payloads[1].id == 35);
    CHECK(payloads[1].config.discard_unknown);
    CHECK(payloads[1].config.sample_offset == -1);
    CHECK(payloads[1].bytes.size() == 2);
}

TEST_CASE("EMDF still refuses a reserved primary protection length", "[emdf]") {
    // Table H.2.5 leaves 0b00 reserved, so it names no field width and the
    // container cannot be walked past it - the one shape parse_container has
    // to keep refusing now that every payload configuration is readable.
    iclforge::BitWriter w;
    w.put(0, 2);     // emdf_version
    w.put(0, 3);     // key_id
    w.put(0, 5);     // terminating emdf_payload_id
    w.put(0b00, 2);  // protection_length_primary: reserved
    w.put(0b01, 2);  // protection_length_secondary
    const auto body = w.take();

    iclforge::BitWriter framed;
    framed.put(iclforge::objects::emdf::kSyncWord, 16);
    framed.put(static_cast<std::uint32_t>(body.size()), 16);
    for (const auto byte : body) {
        framed.put(std::to_integer<std::uint32_t>(byte), 8);
    }
    const auto data = framed.take();

    const auto result = iclforge::objects::emdf::parse_container(data);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == iclforge::objects::emdf::ParseError::kUnsupportedConfig);
}

// --- Object divergence and screen reference (TS 103 420 §5.5.13-14, §5.6.6.3, §5.5.11) ----------

namespace {

// Table 42, as printed in ETSI TS 103 420 V1.2.1 §5.6.6.3.4 (generated from the text of the
// standard; the encoder's own copy is typed separately and checked against this one here).
constexpr std::array<double, 64> kTable42 = {
    0.0, 0.0, 0.004026, 0.00716, 0.012731, 0.020173, 0.028485, 0.04021,
    0.050582, 0.063601, 0.079914, 0.100299, 0.125666, 0.140532, 0.157027, 0.175282,
    0.195417, 0.217536, 0.241718, 0.268002, 0.296377, 0.326766, 0.359017, 0.392895,
    0.428081, 0.464184, 0.500755, 0.537316, 0.573389, 0.608529, 0.642346, 0.674524,
    0.704833, 0.733123, 0.75932, 0.783416, 0.805451, 0.825506, 0.843686, 0.860112,
    0.874914, 0.888222, 0.900168, 0.910875, 0.920461, 0.929035, 0.936698, 0.943544,
    0.949656, 0.955112, 0.95998, 0.964322, 0.968195, 0.974729, 0.979923, 0.98405,
    0.98733, 0.989935, 0.992874, 0.994955, 0.996817, 0.99821, 0.998993, 1.0,
};

// The entry of Table 42 nearest `target`: what a divergence of `target` is coded as.
double nearest_in_table_42(double target) {
    return *std::ranges::min_element(kTable42, {},
                                     [target](double v) { return std::abs(v - target); });
}

iclforge::objects::oba::DynamicObject with_divergence(double divergence) {
    return {.position = {.x = 0.5, .y = 0.5, .z = 0.0}, .divergence = divergence};
}

}  // namespace

TEST_CASE("OAMD round-trips every value of Table 42", "[oba][oamd][divergence]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 1};
    // Code 0 is reserved and code 1 is no divergence, so both read as 0; every other code comes
    // back as the value the table prints, exactly.
    for (std::size_t code = 2; code < kTable42.size(); ++code) {
        CAPTURE(code);
        const std::array<iclforge::objects::oba::DynamicObject, 1> objects{
            with_divergence(kTable42[code])};
        const auto decoded = iclforge::objects::oba::parse_payload(
            iclforge::objects::oba::build_payload(program, objects));
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->objects.size() == 1);
        CHECK(decoded->objects[0].divergence == kTable42[code]);
    }
}

TEST_CASE("OAMD quantizes divergence to the nearest Table 42 value", "[oba][oamd][divergence]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 1};
    const auto round_trip = [&](double divergence) {
        const std::array<iclforge::objects::oba::DynamicObject, 1> objects{
            with_divergence(divergence)};
        const auto decoded = iclforge::objects::oba::parse_payload(
            iclforge::objects::oba::build_payload(program, objects));
        REQUIRE(decoded.has_value());
        return decoded->objects.at(0).divergence;
    };
    CHECK(round_trip(0.0) == 0.0);
    CHECK(round_trip(0.0005) == 0.0);  // nearer 0 than Table 42's first non-zero entry
    CHECK(round_trip(0.1) == kTable42[11]);  // 0.100299
    CHECK(round_trip(0.6) == kTable42[29]);  // 0.608529
    CHECK(round_trip(0.9999) == 1.0);
    CHECK(round_trip(1.0) == 1.0);
    CHECK(round_trip(7.0) == 1.0);   // clamped
    CHECK(round_trip(-3.0) == 0.0);  // clamped
}

TEST_CASE("OAMD writes the extended_object_element only when an object diverges", "[oba][oamd][divergence]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 2};
    const std::array<iclforge::objects::oba::DynamicObject, 2> none{{with_divergence(0.0), with_divergence(0.0)}};
    const std::array<iclforge::objects::oba::DynamicObject, 2> some{
        {with_divergence(0.0), with_divergence(0.5)}};
    const auto plain = iclforge::objects::oba::build_payload(program, none);
    const auto extended = iclforge::objects::oba::build_payload(program, some);
    // oa_element_count_bits is the four bits after oa_md_version (2), object_count (5), the two
    // program_assignment bits and b_alternate_object_data_present: bit 10.
    const auto element_count = [](const std::vector<std::byte>& payload) {
        iclforge::BitReader r(payload);
        r.skip(2 + 5 + 2 + 1);
        return r.read(4);
    };
    CHECK(element_count(plain) == 1);
    CHECK(element_count(extended) == 2);
    CHECK(extended.size() > plain.size());
}

TEST_CASE("OAMD codes divergence as Table 40 says: table, reuse or code", "[oba][oamd][divergence]") {
    // The extended_object_element's bits, read back by hand from the payload: skip the
    // object_element by its size, then walk §5.5.13 and §5.5.14 field by field.
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 1};

    struct Elements {
        std::uint32_t extended_id = 0;
        std::vector<int> bits;  // the extended element's bits after b_discard_unknown_element
    };
    const auto walk = [&](std::span<const iclforge::objects::oba::ObjectUpdate> updates, std::size_t extended_bits) {
        const auto payload = iclforge::objects::oba::build_payload_updates(program, updates);
        iclforge::BitReader r(payload);
        r.skip(2 + 5 + 2 + 1);
        REQUIRE(r.read(4) == 2);
        REQUIRE(r.read(4) == 1);  // object_element
        const auto object_bytes = static_cast<std::size_t>(read_variable_bits_max(r, 4, 4)) + 1;
        r.skip(object_bytes * 8);  // b_discard_unknown_element, the element, its padding
        Elements out;
        out.extended_id = r.read(4);
        const auto extended_bytes = static_cast<std::size_t>(read_variable_bits_max(r, 4, 4)) + 1;
        REQUIRE(extended_bytes * 8 >= extended_bits + 1);
        r.skip(1);  // b_discard_unknown_element
        for (std::size_t i = 0; i < extended_bits; ++i) {
            out.bits.push_back(static_cast<int>(r.read_bit()));
        }
        return out;
    };
    const auto one_block = [&](double divergence) {
        const std::array<iclforge::objects::oba::DynamicObject, 1> objects{
            with_divergence(divergence)};
        return std::array<iclforge::objects::oba::ObjectUpdate, 1>{{{.objects = objects}}};
    };

    SECTION("a value Table 41 holds uses object_div_mode 0 and its 2-bit index") {
        // b_obj_div_block 1; b_object_divergence 1, mode 00, table index 01 (0,608529); b_ext_prec_pos_block 0.
        const auto objects = std::array{with_divergence(0.608529)};
        const std::array<iclforge::objects::oba::ObjectUpdate, 1> updates{{{.objects = objects}}};
        const auto e = walk(updates, 7);
        CHECK(e.extended_id == 5);
        CHECK(e.bits == std::vector<int>{1, 1, 0, 0, 0, 1, 0});
    }
    SECTION("any other value uses object_div_mode 2 and its 6-bit code") {
        // 0,100299 is code 11 = 001011.
        const auto objects = std::array{with_divergence(0.1)};
        const std::array<iclforge::objects::oba::ObjectUpdate, 1> updates{{{.objects = objects}}};
        const auto e = walk(updates, 11);
        CHECK(e.bits == std::vector<int>{1, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0});
    }
    SECTION("an unchanged value in the next block uses object_div_mode 1") {
        const auto first = std::array{with_divergence(0.1)};
        const auto second = std::array{with_divergence(0.1)};
        const std::array<iclforge::objects::oba::ObjectUpdate, 2> updates{
            {{.block_offset_factor = 0, .objects = first}, {.block_offset_factor = 8, .objects = second}}};
        // block 0: 1, 10, 001011; block 1: 1, 01; then b_ext_prec_pos_block 0.
        const auto e = walk(updates, 1 + 9 + 3 + 1);
        CHECK(e.bits == std::vector<int>{1, 1, 1, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1, 0});
    }
    SECTION("a block with no divergence sends only b_object_divergence 0") {
        const auto first = std::array{with_divergence(0.1)};
        const auto second = std::array{with_divergence(0.0)};
        const std::array<iclforge::objects::oba::ObjectUpdate, 2> updates{
            {{.block_offset_factor = 0, .objects = first}, {.block_offset_factor = 8, .objects = second}}};
        const auto e = walk(updates, 1 + 9 + 1 + 1);
        CHECK(e.bits == std::vector<int>{1, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0});
    }
    (void)one_block;
}

TEST_CASE("OAMD reads divergence modes and carries a repeated value across blocks", "[oba][oamd][divergence]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 2};
    const auto a0 = std::array{with_divergence(0.608529), with_divergence(0.0)};
    const auto a1 = std::array{with_divergence(0.608529), with_divergence(0.3)};
    const auto a2 = std::array{with_divergence(0.0), with_divergence(0.3)};
    const std::array<iclforge::objects::oba::ObjectUpdate, 3> updates{{{.block_offset_factor = 0, .objects = a0},
                                                              {.block_offset_factor = 4, .objects = a1},
                                                              {.block_offset_factor = 8, .objects = a2}}};
    const auto decoded = iclforge::objects::oba::parse_payload(iclforge::objects::oba::build_payload_updates(program, updates));
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->blocks.size() == 3);
    CHECK(decoded->blocks[0].objects[0].divergence == 0.608529);
    CHECK(decoded->blocks[1].objects[0].divergence == 0.608529);  // mode 1
    CHECK(decoded->blocks[2].objects[0].divergence == 0.0);
    CHECK(decoded->blocks[0].objects[1].divergence == 0.0);
    CHECK(decoded->blocks[1].objects[1].divergence == nearest_in_table_42(0.3));
    CHECK(decoded->blocks[2].objects[1].divergence == decoded->blocks[1].objects[1].divergence);
}

TEST_CASE("OAMD sends no divergence for an inactive object", "[oba][oamd][divergence]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 2};
    iclforge::objects::oba::DynamicObject silent = with_divergence(0.9);
    silent.active = false;
    const std::array<iclforge::objects::oba::DynamicObject, 2> objects{
        {silent, with_divergence(0.5)}};
    const auto decoded = iclforge::objects::oba::parse_payload(
        iclforge::objects::oba::build_payload(program, objects));
    REQUIRE(decoded.has_value());
    CHECK_FALSE(decoded->objects[0].active);
    CHECK(decoded->objects[0].divergence == 0.0);
    CHECK(decoded->objects[1].divergence == nearest_in_table_42(0.5));
}

// §5.6.6.4 / §5.6.1.1.8-.14: a position is the standard 1/62 (x, y) or 1/15 (z) code plus
// ext_prec_pos / (62 x 5) or / (15 x 5), the refinement coming from Tables 44-46's
// {+1, +2, -1, -2}. The values below are chosen ON that grid, so a decoder that applies the
// refinement returns them exactly and one that walks past it returns the standard code.
namespace {

iclforge::objects::oba::DynamicObject at_position(double x, double y, double z) {
    iclforge::objects::oba::DynamicObject object;
    object.position = {.x = x, .y = y, .z = z};
    return object;
}

}  // namespace

TEST_CASE("OAMD reads extended precision positions and sends them when asked",
          "[oba][oamd][extprec]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 3};
    constexpr double kXy = 1.0 / 310.0;  // a fifth of 1/62
    constexpr double kZ = 1.0 / 75.0;    // a fifth of 1/15
    const std::array<iclforge::objects::oba::DynamicObject, 3> objects{{
        at_position(19.0 / 62.0 + 1 * kXy, 10.0 / 62.0 - 2 * kXy, 5.0 / 15.0 + 2 * kZ),
        at_position(40.0 / 62.0 - 1 * kXy, 30.0 / 62.0 + 2 * kXy, -4.0 / 15.0 - 1 * kZ),
        at_position(0.5, 0.25, 0.0),  // 0.25 is between codes 15 and 16 of 62: refined too
    }};
    // The standard code of each, which is what the same objects decode to without the option.
    const std::array<iclforge::objects::oba::DynamicObject, 3> standard{{
        at_position(19.0 / 62.0, 10.0 / 62.0, 5.0 / 15.0),
        at_position(40.0 / 62.0, 30.0 / 62.0, -4.0 / 15.0),
        at_position(31.0 / 62.0, 16.0 / 62.0, 0.0),
    }};

    const auto decode = [&](bool extended) {
        const std::array<iclforge::objects::oba::ObjectUpdate, 1> updates{
            {{.objects = objects, .extended_position_precision = extended}}};
        const auto decoded = iclforge::objects::oba::parse_payload(
            iclforge::objects::oba::build_payload_updates(program, updates));
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->objects.size() == 3);
        return *decoded;
    };

    SECTION("without the option the standard code is all that is sent") {
        const auto decoded = decode(false);
        for (std::size_t i = 0; i < 3; ++i) {
            CAPTURE(i);
            CHECK(decoded.objects[i].position.x ==
                  Catch::Approx(standard[i].position.x).margin(1e-12));
            CHECK(decoded.objects[i].position.y ==
                  Catch::Approx(standard[i].position.y).margin(1e-12));
            CHECK(decoded.objects[i].position.z ==
                  Catch::Approx(standard[i].position.z).margin(1e-12));
        }
    }

    SECTION("with it the first two objects come back exactly as they were given") {
        const auto decoded = decode(true);
        for (std::size_t i = 0; i < 2; ++i) {
            CAPTURE(i);
            CHECK(decoded.objects[i].position.x ==
                  Catch::Approx(objects[i].position.x).margin(1e-9));
            CHECK(decoded.objects[i].position.y ==
                  Catch::Approx(objects[i].position.y).margin(1e-9));
            CHECK(decoded.objects[i].position.z ==
                  Catch::Approx(objects[i].position.z).margin(1e-9));
        }
    }

    SECTION("an arbitrary position lands within half a fifth-step instead of half a step") {
        const std::array<iclforge::objects::oba::DynamicObject, 3> any{{
            at_position(0.3, 0.7, 0.45), at_position(0.123, 0.987, -0.61), at_position(0.5, 0.5, 0.1)}};
        const std::array<iclforge::objects::oba::ObjectUpdate, 1> updates{
            {{.objects = any, .extended_position_precision = true}}};
        const auto decoded = iclforge::objects::oba::parse_payload(
            iclforge::objects::oba::build_payload_updates(program, updates));
        REQUIRE(decoded.has_value());
        for (std::size_t i = 0; i < 3; ++i) {
            CAPTURE(i);
            CHECK(std::abs(decoded->objects[i].position.x - any[i].position.x) <= 0.5 * kXy + 1e-9);
            CHECK(std::abs(decoded->objects[i].position.y - any[i].position.y) <= 0.5 * kXy + 1e-9);
            CHECK(std::abs(decoded->objects[i].position.z - any[i].position.z) <= 0.5 * kZ + 1e-9);
        }
    }

    SECTION("an inactive object sends no refinement and the active ones after it still read") {
        // §5.5.15: b_obj_not_active sends nothing, so a reader that took a
        // b_ext_prec_pos for it would be a bit out for everything behind.
        auto with_silent = objects;
        with_silent[0].active = false;
        const std::array<iclforge::objects::oba::ObjectUpdate, 1> updates{
            {{.objects = with_silent, .extended_position_precision = true}}};
        const auto decoded = iclforge::objects::oba::parse_payload(
            iclforge::objects::oba::build_payload_updates(program, updates));
        REQUIRE(decoded.has_value());
        CHECK_FALSE(decoded->objects[0].active);
        CHECK(decoded->objects[1].position.x == Catch::Approx(objects[1].position.x).margin(1e-9));
        CHECK(decoded->objects[1].position.z == Catch::Approx(objects[1].position.z).margin(1e-9));
    }

    SECTION("each block carries its own refinement") {
        const std::array<iclforge::objects::oba::DynamicObject, 1> first{
            {at_position(19.0 / 62.0 + 1 * kXy, 0.5, 0.0)}};
        const std::array<iclforge::objects::oba::DynamicObject, 1> second{
            {at_position(19.0 / 62.0 - 2 * kXy, 0.5, 0.0)}};
        const iclforge::objects::oba::Program one{
            .dynamic_only = true, .lfe = false, .dynamic_objects = 1};
        const std::array<iclforge::objects::oba::ObjectUpdate, 2> updates{
            {{.block_offset_factor = 0, .objects = first, .extended_position_precision = true},
             {.block_offset_factor = 8, .objects = second, .extended_position_precision = true}}};
        const auto decoded = iclforge::objects::oba::parse_payload(
            iclforge::objects::oba::build_payload_updates(one, updates));
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->blocks.size() == 2);
        CHECK(decoded->blocks[0].objects[0].position.x ==
              Catch::Approx(19.0 / 62.0 + 1 * kXy).margin(1e-9));
        CHECK(decoded->blocks[1].objects[0].position.x ==
              Catch::Approx(19.0 / 62.0 - 2 * kXy).margin(1e-9));
    }
}

TEST_CASE("OAMD codes extended precision as Tables 43 to 46 say", "[oba][oamd][extprec]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 1};
    constexpr double kXy = 1.0 / 310.0;
    constexpr double kZ = 1.0 / 75.0;
    // The extended element's bits, read back by hand: skip the object_element
    // by its size, then walk §5.5.13 and §5.5.15 field by field.
    const auto bits_of = [&](const iclforge::objects::oba::DynamicObject& object,
                             std::size_t extended_bits) {
        const std::array<iclforge::objects::oba::DynamicObject, 1> objects{object};
        const std::array<iclforge::objects::oba::ObjectUpdate, 1> updates{
            {{.objects = objects, .extended_position_precision = true}}};
        const auto payload = iclforge::objects::oba::build_payload_updates(program, updates);
        iclforge::BitReader r(payload);
        r.skip(2 + 5 + 2 + 1);
        REQUIRE(r.read(4) == 2);  // oa_element_count_bits: object_element, extended_object_element
        REQUIRE(r.read(4) == 1);
        const auto object_bytes = static_cast<std::size_t>(read_variable_bits_max(r, 4, 4)) + 1;
        r.skip(object_bytes * 8);
        REQUIRE(r.read(4) == 5);  // oa_element_id_idx: extended_object_element
        const auto extended_bytes = static_cast<std::size_t>(read_variable_bits_max(r, 4, 4)) + 1;
        REQUIRE(extended_bytes * 8 >= extended_bits + 1);
        r.skip(1);  // b_discard_unknown_element
        std::vector<int> bits;
        for (std::size_t i = 0; i < extended_bits; ++i) {
            bits.push_back(static_cast<int>(r.read_bit()));
        }
        return bits;
    };

    SECTION("x +1 and z -2: Z leads the presence array, the codes follow X, Y, Z") {
        // b_obj_div_block 0; b_ext_prec_pos_block 1; b_ext_prec_pos 1;
        // presence[0], [1], [2] = Z, Y, X = 1 0 1; ext_prec_pos3D_X 00 (Table 44: +1);
        // ext_prec_pos3D_Z 11 (Table 46: -2).
        const auto bits = bits_of(at_position(31.0 / 62.0 + 1 * kXy, 31.0 / 62.0, -2 * kZ), 10);
        CHECK(bits == std::vector<int>{0, 1, 1, 1, 0, 1, 0, 0, 1, 1});
    }

    SECTION("x +2 and y -1 take codes 01 and 10") {
        // presence Z Y X = 0 1 1; X 01 (+2), Y 10 (-1).
        const auto bits =
            bits_of(at_position(31.0 / 62.0 + 2 * kXy, 31.0 / 62.0 - 1 * kXy, 0.0), 10);
        CHECK(bits == std::vector<int>{0, 1, 1, 0, 1, 1, 0, 1, 1, 0});
    }

    SECTION("a position already on the grid sends no extended element at all") {
        const std::array<iclforge::objects::oba::DynamicObject, 1> objects{
            {at_position(31.0 / 62.0, 31.0 / 62.0, 0.0)}};
        const std::array<iclforge::objects::oba::ObjectUpdate, 1> updates{
            {{.objects = objects, .extended_position_precision = true}}};
        const auto payload = iclforge::objects::oba::build_payload_updates(program, updates);
        iclforge::BitReader r(payload);
        r.skip(2 + 5 + 2 + 1);
        CHECK(r.read(4) == 1);  // the object_element alone
    }
}

TEST_CASE("OAMD round-trips the screen reference and its two factors", "[oba][oamd][screen]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 4};
    const auto object = [](bool screen, double screen_factor, double depth_factor) {
        iclforge::objects::oba::DynamicObject o;
        o.position = {.x = 0.5, .y = 0.0, .z = 0.0};
        o.screen_reference = screen;
        o.screen_factor = screen_factor;
        o.depth_factor = depth_factor;
        return o;
    };
    const std::array<iclforge::objects::oba::DynamicObject, 4> objects{{
        object(false, 0.0, 1.0),
        object(true, 1.0, 1.0),
        object(true, 3.0 / 8.0, 0.25),
        object(true, 1.0 / 8.0, 2.0),
    }};
    const auto decoded = iclforge::objects::oba::parse_payload(iclforge::objects::oba::build_payload(program, objects));
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->objects.size() == 4);
    CHECK_FALSE(decoded->objects[0].screen_reference);
    CHECK(decoded->objects[0].screen_factor == 0.0);
    CHECK(decoded->objects[0].depth_factor == 1.0);
    // §5.6.1.1.19: screen_factor = (screen_factor_bits + 1) / 8; Table 16 for the depth factor.
    CHECK(decoded->objects[1].screen_reference);
    CHECK(decoded->objects[1].screen_factor == 1.0);
    CHECK(decoded->objects[1].depth_factor == 1.0);
    CHECK(decoded->objects[2].screen_factor == 3.0 / 8.0);
    CHECK(decoded->objects[2].depth_factor == 0.25);
    CHECK(decoded->objects[3].screen_factor == 1.0 / 8.0);
    CHECK(decoded->objects[3].depth_factor == 2.0);
    // The position survives the extra bits.
    for (const auto& o : decoded->objects) {
        CHECK(o.position.x == 0.5);
    }
}

TEST_CASE("OAMD quantizes the screen and depth factors to the nearest code", "[oba][oamd][screen]") {
    const iclforge::objects::oba::Program program{
        .dynamic_only = true, .lfe = false, .dynamic_objects = 1};
    iclforge::objects::oba::DynamicObject o;
    o.screen_reference = true;
    o.screen_factor = 0.52;  // nearer 4/8 than 5/8
    o.depth_factor = 0.7;    // nearer 0.5 than 1
    const std::array<iclforge::objects::oba::DynamicObject, 1> objects{o};
    const auto decoded = iclforge::objects::oba::parse_payload(iclforge::objects::oba::build_payload(program, objects));
    REQUIRE(decoded.has_value());
    CHECK(decoded->objects[0].screen_factor == 4.0 / 8.0);
    CHECK(decoded->objects[0].depth_factor == 0.5);
}

TEST_CASE("OAMD reads a trim element of six or of nine configurations", "[oba][oamd][trim]") {
    // NUM_TRIM_CONFIGS is not fixed on the wire: Dolby's reference stream
    // carries six, a commercial 15-object music release nine. The element's
    // own declared size is what tells them apart.
    const iclforge::objects::oba::Program program{.dynamic_only = true, .dynamic_objects = 1};
    const std::array<iclforge::objects::oba::DynamicObject, 1> objects{{{}}};
    const auto base = iclforge::objects::oba::build_payload(program, objects);

    // version 2 + object_count_bits 5 + dyn_only 1 + lfe 1 + alternate 1 = the
    // first ten bits; then oa_element_count_bits (4), then the object element.
    iclforge::BitReader in{base};
    in.seek(14);
    (void)in.read(4);  // oa_element_id_idx
    const auto object_bytes = static_cast<std::size_t>(in.variable_bits(4, {}, 4)) + 1;
    const std::size_t object_end = in.bit_position() + object_bytes * 8;

    for (const int configs : {6, 9}) {
        iclforge::BitWriter w;
        in.seek(0);
        for (int i = 0; i < 10; ++i) {
            w.put(in.read(1), 1);
        }
        w.put(2, 4);  // oa_element_count_bits: the object element and a trim element
        in.seek(14);
        while (in.bit_position() < object_end) {
            w.put(in.read(1), 1);
        }
        // trim_element: discard flag, warp_mode 0, reserved, custom_trim, the
        // first configuration default and every other one disabled, and no
        // per-object disable.
        const int body_bits = 1 + 2 + 2 + 2 + 1 + 2 * (configs - 1) + 1;
        w.put(2, 4);  // oa_element_id_idx
        w.write_variable_bits(4, static_cast<std::uint64_t>((body_bits + 7) / 8 - 1), {}, 4);
        w.put(0, 1);
        w.put(0, 2);
        w.put(0, 2);
        w.put(0b10, 2);
        w.put(1, 1);
        for (int i = 1; i < configs; ++i) {
            w.put(0, 1);  // b_default_trim
            w.put(1, 1);  // b_disable_trim
        }
        w.put(0, 1);  // b_disable_trim_per_obj
        w.align();

        const auto decoded = iclforge::objects::oba::parse_payload(w.bytes());
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->trim.has_value());
        CHECK(decoded->trim->configs.size() == static_cast<std::size_t>(configs));
        CHECK(decoded->objects.size() == 1);
    }
}
