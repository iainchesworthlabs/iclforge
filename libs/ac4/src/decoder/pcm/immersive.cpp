#include "decoder/pcm/immersive.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <numbers>

#include "tiered/qmf.hpp"
#include "decoder/syntax/channel_elements.hpp"

namespace iclforge::inline v1::ac4::detail {
namespace {

using S = Speaker;

constexpr double kSqrt2 = std::numbers::sqrt2;

// Pseudocode 1: -1.5 dB, as printed.
constexpr double kPostProcessing = 0.841395;
constexpr Real kSqrt2Real = static_cast<Real>(kSqrt2);

// Table 23's coupled pairs: the channel holding D'', E'', F'' or G'' and the
// one holding H'', I'', J'' or K''.
constexpr std::array<std::array<S, 2>, 4> kCoupled = {{{S::kLeftSurround, S::kLeftBack},
                                                       {S::kRightSurround, S::kRightBack},
                                                       {S::kTopFrontLeft, S::kTopBackLeft},
                                                       {S::kTopFrontRight, S::kTopBackRight}}};

}  // namespace

bool couples_in_time(int codec_mode) noexcept {
    return codec_mode == immersive_mode::kScpl || codec_mode == immersive_mode::kAspxScpl;
}

std::vector<ScplPart> scpl_parts(int codec_mode, DecodingMode decoding, bool fronts,
                                 std::span<const Speaker> speakers) {
    std::vector<ScplPart> parts;
    if (!couples_in_time(codec_mode)) {
        return parts;
    }
    const bool scpl = codec_mode == immersive_mode::kScpl;
    const Real c_gain = scpl ? Real{2} : Real{1};
    const Real m_gain = scpl ? kSqrt2Real : Real{1};
    const auto place = [&](Speaker speaker) {
        const auto it = std::ranges::find(speakers, speaker);
        return it == speakers.end() ? -1 : static_cast<int>(it - speakers.begin());
    };
    std::vector<bool> paired(speakers.size(), false);
    // gain x 2 x (1/2, 1/2; 1/2, -1/2).
    const auto couple = [&](Speaker first, Speaker second, Real gain) {
        const ScplPart part{.first = place(first), .second = place(second), .gain = gain};
        if (part.first >= 0 && part.second >= 0) {
            parts.push_back(part);
            paired[static_cast<std::size_t>(part.first)] = true;
            paired[static_cast<std::size_t>(part.second)] = true;
        }
    };
    const bool full = decoding == DecodingMode::kFull;
    if (full) {
        if (fronts) {
            couple(S::kLeft, S::kLeftScreen, Real{1});
            couple(S::kRight, S::kRightScreen, Real{1});
        }
        for (const auto& [first, second] : kCoupled) {
            couple(first, second, m_gain);
        }
    }
    for (std::size_t c = 0; c < speakers.size(); ++c) {
        if (paired[c]) {
            continue;
        }
        // Table 23, b_5fronts 0: L and R are c_gain times A'' and B''; with b_5fronts only C is
        // c_gain times its signal, and the pairs above carry no c_gain. Table 24: all but the LFE.
        const Speaker speaker = speakers[c];
        const bool front =
            speaker == S::kCentre || (!fronts && (speaker == S::kLeft || speaker == S::kRight));
        const bool gained = full ? front : speaker != S::kLfe;
        parts.push_back({.first = static_cast<int>(c), .gain = gained ? c_gain : Real{1}});
    }
    return parts;
}

void apply_scpl(const ScplPart& part, std::span<Real> first, std::span<Real> second) noexcept {
    if (part.second < 0) {
        if (part.gain != Real{1}) {
            for (Real& x : first) {
                x *= part.gain;
            }
        }
        return;
    }
    const std::size_t n = std::min(first.size(), second.size());
    for (std::size_t i = 0; i < n; ++i) {
        const Real sum = first[i] + second[i];
        const Real difference = first[i] - second[i];
        first[i] = part.gain * sum;
        second[i] = part.gain * difference;
    }
}

BandGains immersive_gains(int codec_mode, DecodingMode decoding, bool fronts,
                          Speaker speaker) noexcept {
    if (speaker == S::kLfe) {
        return {};
    }
    const bool core = decoding == DecodingMode::kCore;
    switch (codec_mode) {
        case immersive_mode::kAspxScpl: {
            if (core) {
                // Table 9: Ls, Rs, Tfl and Tfr (here Tsl and Tsr), and with b_5fronts L and R.
                const bool processed = speaker == S::kLeftSurround ||
                                       speaker == S::kRightSurround || speaker == S::kTopSideLeft ||
                                       speaker == S::kTopSideRight ||
                                       (fronts && (speaker == S::kLeft || speaker == S::kRight));
                return {.low = 2.0, .high = processed ? 2.0 * kPostProcessing : 2.0};
            }
            // Tables 10 and 11: 2 for C (and for L and R without b_5fronts), 1 for L, Lscr, R and
            // Rscr with it, and the square root of 2 for the coupled pairs.
            double g = kSqrt2;
            if (speaker == S::kCentre) {
                g = 2.0;
            } else if (speaker == S::kLeft || speaker == S::kRight) {
                g = fronts ? 1.0 : 2.0;
            } else if (speaker == S::kLeftScreen || speaker == S::kRightScreen) {
                g = 1.0;
            }
            return {.low = g, .high = g};
        }
        case immersive_mode::kAspxAcpl1:
        case immersive_mode::kAspxAcpl2:
            if (core) {
                return {.low = 2.0, .high = 2.0};
            }
            return {};
        default:
            return {};
    }
}

void apply_band_gains(std::span<QmfValue> matrix, int num_ts, int sbx, BandGains gains) noexcept {
    constexpr auto kSubbands = static_cast<std::size_t>(dsp::tiered::kQmfSubbands);
    const auto split = static_cast<std::size_t>(std::clamp(sbx, 0, dsp::tiered::kQmfSubbands));
    const std::size_t slots =
        std::min(static_cast<std::size_t>(std::max(num_ts, 0)), matrix.size() / kSubbands);
    // BandGains stays double: two values set once per element per frame, not
    // per QMF sample, the same shape a downmix or DRC gain matrix keeps.
    const auto low = static_cast<Real>(gains.low);
    const auto high = static_cast<Real>(gains.high);
    for (std::size_t ts = 0; ts < slots; ++ts) {
        const std::span<QmfValue> slot = matrix.subspan(ts * kSubbands, kSubbands);
        for (std::size_t sb = 0; sb < kSubbands; ++sb) {
            slot[sb] *= sb < split ? low : high;
        }
    }
}

}  // namespace iclforge::ac4::detail
