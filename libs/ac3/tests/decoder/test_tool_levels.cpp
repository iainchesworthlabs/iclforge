#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"

// The level each E-AC-3 tool leaves a band at, channel by channel. A round trip through this
// project's own encoder and decoder cannot show an error the two share, so each check here has a
// reference from outside the pair: the source, FFmpeg's decode, or Dolby's encoder.

namespace {

using iclforge::ac3::kSamplesPerFrame;

constexpr double kRate = 48000.0;

// Mean power of x between two frequencies, in decibels: Hann-windowed DFTs of 1024 samples.
double band_db(std::span<const float> x, double low_hz, double high_hz) {
    constexpr std::size_t kSize = 1024;
    const auto first = static_cast<std::size_t>(std::ceil(low_hz * kSize / kRate));
    const auto last = static_cast<std::size_t>(std::floor(high_hz * kSize / kRate));
    double power = 0.0;
    std::size_t blocks = 0;
    for (std::size_t at = 0; at + kSize <= x.size(); at += kSize, ++blocks) {
        for (std::size_t bin = first; bin <= last; ++bin) {
            const double step = 2.0 * std::numbers::pi * static_cast<double>(bin) / kSize;
            double re = 0.0;
            double im = 0.0;
            for (std::size_t n = 0; n < kSize; ++n) {
                const double phase = static_cast<double>(n);
                const double window =
                    0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * phase / kSize);
                const double value = window * static_cast<double>(x[at + n]);
                re += value * std::cos(step * phase);
                im += value * std::sin(step * phase);
            }
            power += re * re + im * im;
        }
    }
    REQUIRE(blocks > 0);
    return 10.0 * std::log10(power / static_cast<double>(blocks) + 1e-20);
}

// White noise, the same on every platform.
class Noise {
   public:
    double next() {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(state_ >> 32) / 2147483648.0 - 1.0;
    }

   private:
    std::uint64_t state_ = 1;
};

using Stereo = std::array<std::vector<float>, 2>;

Stereo decode_stereo(iclforge::ac3::Eac3Decoder& decoder,
                     const std::vector<std::vector<std::byte>>& frames) {
    Stereo out;
    for (const auto& frame : frames) {
        const auto decoded = decoder.decode_substream(frame);
        REQUIRE(decoded.has_value());
        if (!decoded->has_value()) {
            continue;
        }
        for (std::size_t ch = 0; ch < out.size(); ++ch) {
            const auto& channel = (*decoded)->channels[ch];
            out[ch].insert(out[ch].end(), channel.begin(), channel.end());
        }
    }
    return out;
}

std::vector<std::vector<std::byte>> encode_stereo(const iclforge::ac3::eac3::FrameConfig& config,
                                                  const Stereo& source) {
    iclforge::ac3::eac3::FrameEncoder encoder{config};
    std::vector<std::vector<std::byte>> frames;
    for (std::size_t at = 0; at + kSamplesPerFrame <= source[0].size(); at += kSamplesPerFrame) {
        const std::array<std::span<const float>, 2> views = {
            std::span{source[0]}.subspan(at, kSamplesPerFrame),
            std::span{source[1]}.subspan(at, kSamplesPerFrame)};
        auto frame = encoder.encode_frame(views);
        REQUIRE(frame.has_value());
        frames.push_back(std::move(*frame));
    }
    return frames;
}

}  // namespace

TEST_CASE("spectral extension copies L and R, not their sum and difference",
          "[eac3][decoder][spx]") {
    // A 96 kbps stereo stream from Dolby's encoder, with rematrixing below the extension region.
    // §7.5.4 undoes the rematrixing before §E3.6 copies the band up. In the other order the region
    // is made from L' and R', and here that leaves R 8.6 dB low from 10 to 13.5 kHz. The expected
    // level of each channel is FFmpeg 9.1's decode of the same stream (-drc_scale 0).
    std::ifstream in{ICLFORGE_GOLDEN_EXTERNAL_BASELINE_DIR "/eac3-stereo-96/dee.ec3",
                     std::ios::binary};
    REQUIRE(in.good());
    const std::string bytes{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    std::vector<std::byte> stream(bytes.size());
    std::ranges::transform(bytes, stream.begin(), [](char c) { return static_cast<std::byte>(c); });
    const auto units = iclforge::ac3::split_access_units(stream);
    REQUIRE(units.has_value());

    std::vector<std::vector<std::byte>> frames;
    for (const auto& unit : *units) {
        frames.emplace_back(unit.begin(), unit.end());
    }
    iclforge::ac3::Eac3Decoder decoder{{.drc_scale = 0.0}};
    const Stereo decoded = decode_stereo(decoder, frames);
    CHECK(band_db(decoded[0], 4000.0, 8000.0) == Catch::Approx(30.63).margin(0.1));
    CHECK(band_db(decoded[1], 4000.0, 8000.0) == Catch::Approx(30.71).margin(0.1));
    CHECK(band_db(decoded[0], 10000.0, 13500.0) == Catch::Approx(0.96).margin(1.5));
    CHECK(band_db(decoded[1], 10000.0, 13500.0) == Catch::Approx(0.19).margin(1.5));
}

TEST_CASE("spectral extension keeps each channel's level in near-mono audio",
          "[eac3][encoder][decoder][spx]") {
    // Two channels that differ little are rematrixed, and their difference is far below either of
    // them. The encoder has to measure its coordinates against the L and R the decoder copies.
    constexpr std::size_t kFrames = 12;
    Noise noise;
    Stereo source;
    for (std::size_t n = 0; n < kFrames * kSamplesPerFrame; ++n) {
        const double shared = 0.1 * noise.next();
        source[0].push_back(static_cast<float>(shared + 0.0005 * noise.next()));
        source[1].push_back(static_cast<float>(shared + 0.0005 * noise.next()));
    }
    const auto frames = encode_stereo({.bitrate_kbps = 96, .spx = true}, source);
    iclforge::ac3::Eac3Decoder decoder;
    const Stereo decoded = decode_stereo(decoder, frames);
    for (std::size_t ch = 0; ch < decoded.size(); ++ch) {
        INFO("channel " << ch);
        CHECK(band_db(decoded[ch], 10000.0, 13500.0) ==
              Catch::Approx(band_db(source[ch], 10000.0, 13500.0)).margin(1.5));
    }
}

TEST_CASE("an adaptive hybrid transform channel is dithered where it has no bits",
          "[eac3][encoder][decoder][aht][dither]") {
    // §7.3.4 applies to hebap 0 as it does to bap 0. Without it the bins the allocation leaves out
    // decode to silence. At this rate that is nearly all of white noise above 8 kHz, which came
    // back 29 dB below the source and comes back 10 dB below it with dither.
    constexpr std::size_t kFrames = 12;
    Noise noise;
    Stereo source;
    for (std::size_t n = 0; n < kFrames * kSamplesPerFrame; ++n) {
        source[0].push_back(static_cast<float>(0.1 * noise.next()));
        source[1].push_back(static_cast<float>(0.1 * noise.next()));
    }
    const auto level = [&](bool dither) {
        const auto frames =
            encode_stereo({.bitrate_kbps = 32, .aht = true, .dither = dither}, source);
        iclforge::ac3::Eac3Decoder decoder;
        return band_db(decode_stereo(decoder, frames)[0], 8000.0, 16000.0);
    };
    const double dithered = level(true);
    CHECK(dithered > level(false) + 10.0);
    CHECK(dithered < band_db(source[0], 8000.0, 16000.0));
}

TEST_CASE("enhanced coupling keeps the level of a loud tone in both channels",
          "[eac3][encoder][decoder][enhanced_coupling]") {
    // The coupling channel is the sum of the two, so near full scale it has no room for the 6 dB
    // the encoder otherwise puts on top of it.
    constexpr std::size_t kFrames = 12;
    for (const double level : {0.1, 0.9}) {
        INFO("level " << level);
        Stereo source;
        for (std::size_t n = 0; n < kFrames * kSamplesPerFrame; ++n) {
            const double phase = 2.0 * std::numbers::pi * 12000.3 * static_cast<double>(n) / kRate;
            source[0].push_back(static_cast<float>(level * std::sin(phase)));
        }
        source[1] = source[0];
        const auto frames =
            encode_stereo({.bitrate_kbps = 192, .coupling = true, .enhanced = true}, source);
        iclforge::ac3::Eac3Decoder decoder;
        const Stereo decoded = decode_stereo(decoder, frames);
        for (std::size_t ch = 0; ch < decoded.size(); ++ch) {
            INFO("channel " << ch);
            const auto settled = std::span{decoded[ch]}.subspan(kSamplesPerFrame);
            const auto expected = std::span{source[ch]}.subspan(kSamplesPerFrame);
            CHECK(band_db(settled, 11500.0, 12500.0) ==
                  Catch::Approx(band_db(expected, 11500.0, 12500.0)).margin(0.5));
        }
    }
}
