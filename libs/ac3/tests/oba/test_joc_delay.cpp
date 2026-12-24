#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "iclforge/ac3/oba/joc.hpp"
#include "iclforge/ac3/oba/joc_tables.hpp"
#include "iclforge/dsp/qmf.hpp"
#include "iclforge/objects/joc_domain.hpp"

// The QMF pair delays its audio by kQmfDelaySlots timeslots, so a frame's matrix has to be applied
// that many timeslots after the frame it came in. This is that said directly: §6.6.5 gives every
// timeslot of the run its coefficients, and the bed's subbands meet the ones from kQmfDelaySlots
// earlier. reconstruct() has only the previous frame's last nine timeslots to finish at the start
// of each call, and gets there another way; the two have to agree over every shape a frame can
// have, not only the smooth single data point that most streams use.

namespace {

namespace joc = iclforge::ac3::oba::joc;
namespace dsp = iclforge::dsp;

constexpr int kSlots = dsp::kQmfSlotsPerFrame;
constexpr std::size_t kFrameSamples = static_cast<std::size_t>(kSlots * dsp::kQmfHop);
constexpr int kFrames = 12;

struct Noise {
    std::uint32_t state;
    double next() {
        state = (state * 1664525U) + 1013904223U;
        return static_cast<double>(state >> 8) / 8388608.0 - 1.0;
    }
};

struct Case {
    std::string_view name;
    joc::ObjectShape even;  // the object's shape in even frames
    joc::ObjectShape odd;   // and in odd ones
    int splice = 0;         // a frame whose seq_count is 0, besides the first
};

// §6.6.5's coefficient at timeslot `ts` of frame `f`, from the frames as they were sent.
double coefficient(const std::vector<joc::FrameParameters>& frames, int f, int ts, int ch,
                   int subband) {
    const auto point = [&](const joc::FrameParameters& frame, int which) {
        const auto shape = frame.shape(0);
        const auto& map = joc::kSubbandToBand[static_cast<std::size_t>(shape.num_bands_idx)];
        return frame.at(0, which, ch, map[static_cast<std::size_t>(subband)]);
    };
    const auto last = [&](const joc::FrameParameters& frame) {
        const auto shape = frame.shape(0);
        return shape.present ? point(frame, shape.data_points - 1) : 0.0;
    };
    const auto& frame = frames[static_cast<std::size_t>(f)];
    const auto shape = frame.shape(0);
    if (!shape.present) {
        return 0.0;
    }
    if (frame.seq_count == 0) {
        return last(frame);
    }
    const double before = last(frames[static_cast<std::size_t>(f - 1)]);
    const double first = point(frame, 0);
    if (shape.steep) {
        if (ts < shape.offset_ts[0]) {
            return before;
        }
        return shape.data_points > 1 && ts < shape.offset_ts[1] ? first : last(frame);
    }
    if (shape.data_points == 1) {
        return before + (ts + 1) * (first - before) / kSlots;
    }
    constexpr int kHalf = kSlots / 2;
    return ts < kHalf ? before + (ts + 1) * (first - before) / kHalf
                      : first + (ts - kHalf + 1) * (last(frame) - first) / (kSlots - kHalf);
}

}  // namespace

TEST_CASE("every timeslot of an object is mixed by the frame its audio came in",
          "[atmos][joc][qmf]") {
    const joc::ObjectShape smooth{.num_bands_idx = 4, .data_points = 1};
    const joc::ObjectShape smooth_two{.num_bands_idx = 5, .data_points = 2};
    const joc::ObjectShape absent{.present = false, .data_points = 0};
    const auto steep = [](int bands, int points, int first, int second) {
        return joc::ObjectShape{.num_bands_idx = bands,
                                .steep = true,
                                .data_points = points,
                                .offset_ts = {first, second}};
    };
    const std::vector<Case> cases = {
        {"smooth, one data point", smooth, smooth},
        {"smooth, two data points", smooth_two, smooth_two},
        {"steep, a step in the frame's own slots", steep(3, 1, 5, 0), steep(3, 1, 5, 0)},
        {"steep, a step in the delayed slots", steep(3, 1, 20, 0), steep(3, 1, 20, 0)},
        {"steep, two steps", steep(7, 2, 8, 20), steep(7, 2, 17, 22)},
        {"an object that comes and goes", smooth, absent},
        {"another shape and other bands each frame", smooth_two, steep(0, 2, 16, 19)},
        {"a splice", smooth_two, smooth, 5},
    };
    for (const bool single : {false, true}) {
        for (const Case& c : cases) {
            CAPTURE(c.name, single);
            Noise noise{0x5EEDU};
            std::vector<joc::FrameParameters> frames;
            for (int f = 0; f < kFrames; ++f) {
                joc::FrameParameters params;
                params.objects = 1;
                params.channels = joc::kNumChannels5X;
                params.seq_count = f == c.splice ? 0 : f;
                params.shapes = {f % 2 == 0 ? c.even : c.odd};
                params.matrix.assign(params.coefficient_count(), 0.0);
                for (auto& value : params.matrix) {
                    value = noise.next();
                }
                frames.push_back(std::move(params));
            }

            joc::ReconstructionState state;
            state.qmf_single_precision = single;
            std::array<dsp::QmfAnalysis, joc::kNumChannels5X> analysis{};
            dsp::QmfSynthesis synthesis;
            double signal = 0.0;
            double error = 0.0;
            for (int f = 0; f < kFrames; ++f) {
                std::array<std::vector<float>, joc::kNumChannels5X> samples;
                std::array<std::span<const float>, joc::kNumChannels5X> bed{};
                for (std::size_t ch = 0; ch < samples.size(); ++ch) {
                    samples[ch].resize(kFrameSamples);
                    std::ranges::generate(samples[ch],
                                          [&] { return static_cast<float>(noise.next() * 0.5); });
                    bed[ch] = samples[ch];
                }
                const auto got = joc::reconstruct(bed, frames[static_cast<std::size_t>(f)], state,
                                                  true, true,
                                                  iclforge::objects::oba::joc::Domain::kQmf);
                REQUIRE(got.size() == 1);
                REQUIRE(got[0].size() == kFrameSamples);

                for (int slot = 0; slot < kSlots; ++slot) {
                    const auto at = static_cast<std::size_t>(slot * dsp::kQmfHop);
                    // The timeslot of the run whose audio comes out here. Before the first there is
                    // none, and the bank is still empty.
                    const int from = f * kSlots + slot - dsp::kQmfDelaySlots;
                    std::array<double, dsp::kQmfSubbands> real{};
                    std::array<double, dsp::kQmfSubbands> imag{};
                    for (int ch = 0; ch < joc::kNumChannels5X; ++ch) {
                        const auto uch = static_cast<std::size_t>(ch);
                        std::array<double, dsp::kQmfSubbands> bed_real{};
                        std::array<double, dsp::kQmfSubbands> bed_imag{};
                        analysis[uch].push(
                            std::span<const float, dsp::kQmfHop>{samples[uch].data() + at,
                                                                 dsp::kQmfHop},
                            bed_real, bed_imag);
                        for (int k = 0; k < dsp::kQmfSubbands && from >= 0; ++k) {
                            const auto uk = static_cast<std::size_t>(k);
                            const double m =
                                coefficient(frames, from / kSlots, from % kSlots, ch, k);
                            real[uk] += m * bed_real[uk];
                            imag[uk] += m * bed_imag[uk];
                        }
                    }
                    std::array<float, dsp::kQmfHop> want{};
                    synthesis.pull(real, imag, want);
                    // The first frame's opening is the banks filling, which no matrix is right for.
                    for (std::size_t i = 0; i < want.size() && f > 0; ++i) {
                        const double w = static_cast<double>(want[i]);
                        const double e = w - static_cast<double>(got[0][at + i]);
                        signal += w * w;
                        error += e * e;
                    }
                }
            }
            REQUIRE(signal > 0.0);
            CHECK(10.0 * std::log10(signal / std::max(error, 1e-30)) > 110.0);
        }
    }
}
