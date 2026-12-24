#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/output.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/render/pcm_block.hpp"

// A stereo fold is the one output that leaves more channels than the programme codes, when that
// programme is 1/0. Every other fold writes over its own inputs, so each decoder form has to find
// the second channel somewhere. These tests hold all of them to the same samples.

namespace ac3 = iclforge::ac3;

namespace {

using Pcm = std::vector<std::vector<float>>;  // [channel][sample]
using Units = std::vector<std::vector<std::byte>>;

constexpr int kFrames = 4;
constexpr auto kFrameSamples = static_cast<std::size_t>(ac3::kSamplesPerFrame);

// A different tone for each channel, with an optional short burst that makes an E-AC-3 encoder
// signal a transient correction.
Units encode(std::size_t channels, bool burst,
             const std::function<std::vector<std::byte>(std::span<const std::span<const float>>)>&
                 encode_frame) {
    Units units;
    for (int f = 0; f < kFrames; ++f) {
        Pcm pcm(channels, std::vector<float>(kFrameSamples));
        for (std::size_t ch = 0; ch < channels; ++ch) {
            for (std::size_t i = 0; i < kFrameSamples; ++i) {
                const auto n = static_cast<double>(static_cast<std::size_t>(f) * kFrameSamples + i);
                const double hz = ch == 0 ? 1000.0 : 60.0 + 300.0 * static_cast<double>(ch - 1);
                double v = 0.3 * std::sin(2.0 * std::numbers::pi * hz * n / 48000.0);
                const double k = n - static_cast<double>(kFrameSamples + 900);
                if (burst && ch == 0 && k >= 0.0 && k < 384.0) {
                    v += 0.6 * std::sin(2.0 * std::numbers::pi * 5000.0 * k / 48000.0) *
                         std::exp(-k / 96.0);
                }
                pcm[ch][i] = static_cast<float>(v);
            }
        }
        const std::vector<std::span<const float>> views(pcm.begin(), pcm.end());
        units.push_back(encode_frame(views));
    }
    return units;
}

Units encode_ac3(ac3::Acmod acmod, bool lfe, int dialnorm = 31) {
    ac3::FrameEncoder encoder{
        {.bitrate_kbps = 192, .dialnorm = dialnorm, .acmod = acmod, .lfe = lfe}};
    const auto channels =
        static_cast<std::size_t>(ac3::fullbw_channel_count(acmod)) + (lfe ? 1U : 0U);
    return encode(channels, false, [&](std::span<const std::span<const float>> pcm) {
        auto frame = encoder.encode_frame(pcm);
        REQUIRE(frame.has_value());
        return std::move(*frame);
    });
}

Units encode_eac3(ac3::Acmod acmod, bool lfe, bool transient = false, int dialnorm = 31,
                  std::optional<int> dialnorm2 = std::nullopt) {
    ac3::eac3::AccessUnitEncoder encoder{{.independent = {.bitrate_kbps = 192,
                                                          .acmod = acmod,
                                                          .lfe = lfe,
                                                          .dialnorm = dialnorm,
                                                          .dialnorm2 = dialnorm2,
                                                          .transient_prenoise = transient}}};
    return encode(static_cast<std::size_t>(encoder.channel_count()), transient,
                  [&](std::span<const std::span<const float>> pcm) {
                      const auto unit = encoder.encode_access_unit(pcm);
                      REQUIRE(unit.has_value());
                      return std::vector<std::byte>(unit->bytes.begin(), unit->bytes.end());
                  });
}

void append(Pcm& to, std::span<const std::span<const float>> channels) {
    to.resize(std::max(to.size(), channels.size()));
    for (std::size_t ch = 0; ch < channels.size(); ++ch) {
        to[ch].insert(to[ch].end(), channels[ch].begin(), channels[ch].end());
    }
}

void append(Pcm& to, const Pcm& channels) {
    append(to, std::vector<std::span<const float>>(channels.begin(), channels.end()));
}

// What a caller's storage holds before the first unit: nothing a fold may read.
Pcm caller_storage() {
    return Pcm(ac3::eac3::chanmap::kMaxChannels,
               std::vector<float>(kFrameSamples, std::numeric_limits<float>::quiet_NaN()));
}

enum class Form : std::uint8_t { kValue, kInto, kByBlock };

// `outputs` is how many of the caller's spans the _into form reads back.
Pcm decode_ac3(const Units& units, const ac3::OutputConfig& output, Form form,
               std::size_t outputs) {
    ac3::FrameDecoder decoder{{.output = output}};
    Pcm out;
    for (const auto& unit : units) {
        if (form == Form::kValue) {
            const auto frame = decoder.decode_frame(unit);
            REQUIRE(frame.has_value());
            append(out, frame->channels);
        } else if (form == Form::kInto) {
            auto storage = caller_storage();
            const std::vector<std::span<float>> spans(storage.begin(), storage.begin() + 6);
            REQUIRE(decoder.decode_frame_into(unit, spans).has_value());
            storage.resize(outputs);
            append(out, storage);
        } else {
            const auto sink = [&](const iclforge::render::PcmBlock& block) {
                append(out, block.channels);
            };
            REQUIRE(decoder.decode_frame_by_block(unit, sink).has_value());
        }
    }
    return out;
}

Pcm decode_eac3(const Units& units, const ac3::OutputConfig& output, Form form,
                std::size_t outputs) {
    ac3::Eac3Decoder decoder{{.output = output}};
    Pcm out;
    for (const auto& unit : units) {
        if (form == Form::kValue) {
            const auto decoded = decoder.decode_access_unit(unit);
            REQUIRE(decoded.has_value());
            REQUIRE(decoded->has_value());
            append(out, (*decoded)->channels);
        } else if (form == Form::kInto) {
            auto storage = caller_storage();
            const std::vector<std::span<float>> spans(storage.begin(), storage.end());
            const auto decoded = decoder.decode_access_unit_into(unit, spans);
            REQUIRE(decoded.has_value());
            storage.resize(outputs);
            append(out, storage);
        } else {
            const auto sink = [&](const iclforge::render::PcmBlock& block) {
                append(out, block.channels);
            };
            REQUIRE(decoder.decode_access_unit_by_block(unit, sink).has_value());
        }
    }
    return out;
}

// The largest difference between `x` and `gain` times `y`; infinite when the lengths differ or a
// sample is not a number.
double worst_difference(const std::vector<float>& x, const std::vector<float>& y, double gain) {
    if (x.size() != y.size()) {
        return std::numeric_limits<double>::infinity();
    }
    double worst = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double d = std::abs(static_cast<double>(x[i]) - gain * static_cast<double>(y[i]));
        if (!(d <= worst)) {
            worst = std::isnan(d) ? std::numeric_limits<double>::infinity() : d;
        }
    }
    return worst;
}

constexpr double kMinus3dB = 0.70710678118654752;

struct Codec {
    std::string_view name;
    Units units;
    std::function<Pcm(const Units&, const ac3::OutputConfig&, Form, std::size_t)> decode;
};

}  // namespace

TEST_CASE("a stereo fold of a mono programme fills both channels in every decoder form",
          "[decoder][output][mono]") {
    const bool lfe = GENERATE(false, true);
    CAPTURE(lfe);
    for (const Codec& codec : {Codec{"AC-3", encode_ac3(ac3::Acmod::k1_0, lfe), decode_ac3},
                               Codec{"E-AC-3", encode_eac3(ac3::Acmod::k1_0, lfe), decode_eac3}}) {
        CAPTURE(codec.name);
        const Pcm coded = codec.decode(codec.units, {}, Form::kValue, lfe ? 2 : 1);
        REQUIRE(coded.size() == (lfe ? 2U : 1U));
        REQUIRE(coded[0].size() == static_cast<std::size_t>(kFrames) * kFrameSamples);

        for (const Form form : {Form::kValue, Form::kInto, Form::kByBlock}) {
            CAPTURE(static_cast<int>(form));
            // §7.8.2: the centre of a 1/0 programme goes to both sides at -3 dB. The LFE stays
            // out of the fold here, so that the centre is all there is to compare.
            const Pcm stereo = codec.decode(
                codec.units, {.target = ac3::DownmixTarget::kLoRo, .mix_lfe = false}, form, 2);
            REQUIRE(stereo.size() == 2);
            CHECK(worst_difference(stereo[0], coded[0], kMinus3dB) < 1e-6);
            CHECK(worst_difference(stereo[1], coded[0], kMinus3dB) < 1e-6);

            // Lt/Rt delays the direct path by its phase shifter, so its two sides are held to
            // each other.
            const Pcm matrixed = codec.decode(
                codec.units, {.target = ac3::DownmixTarget::kLtRt, .mix_lfe = false}, form, 2);
            REQUIRE(matrixed.size() == 2);
            CHECK(std::ranges::any_of(matrixed[0], [](float v) { return std::abs(v) > 0.1F; }));
            CHECK(worst_difference(matrixed[1], matrixed[0], 1.0) == 0.0);

            const Pcm mono = codec.decode(
                codec.units, {.target = ac3::DownmixTarget::kMono, .mix_lfe = false}, form, 1);
            REQUIRE(mono.size() == 1);
            CHECK(worst_difference(mono[0], coded[0], 1.0) < 1e-6);
        }
    }
}

TEST_CASE("a mono programme's stereo fold takes dialogue normalisation once",
          "[decoder][output][mono]") {
    // dialnorm 21 is 10 dB of attenuation, and line mode is the one a receiver uses.
    const ac3::OutputConfig output{.target = ac3::DownmixTarget::kLoRo, .apply_dialnorm = true};
    const double gain = kMinus3dB * std::pow(10.0, -10.0 / 20.0);
    for (const Codec& codec :
         {Codec{"AC-3", encode_ac3(ac3::Acmod::k1_0, false, 21), decode_ac3},
          Codec{"E-AC-3", encode_eac3(ac3::Acmod::k1_0, false, false, 21), decode_eac3}}) {
        CAPTURE(codec.name);
        const Pcm coded = codec.decode(codec.units, {}, Form::kValue, 1);
        for (const Form form : {Form::kValue, Form::kInto, Form::kByBlock}) {
            CAPTURE(static_cast<int>(form));
            const Pcm stereo = codec.decode(codec.units, output, form, 2);
            REQUIRE(stereo.size() == 2);
            CHECK(worst_difference(stereo[0], coded[0], gain) < 1e-6);
            CHECK(worst_difference(stereo[1], coded[0], gain) < 1e-6);
        }
    }
}

TEST_CASE("a caller with one span for a mono programme's stereo fold gets the left alone",
          "[decoder][output][mono]") {
    const Units units = encode_eac3(ac3::Acmod::k1_0, false);
    ac3::Eac3Decoder coded{{}};
    ac3::Eac3Decoder folded{{.output = {.target = ac3::DownmixTarget::kLoRo}}};
    for (const auto& unit : units) {
        const auto reference = coded.decode_access_unit(unit);
        REQUIRE(reference.has_value());
        REQUIRE(reference->has_value());
        std::vector<float> left(kFrameSamples);
        const std::vector<std::span<float>> spans{left};
        REQUIRE(folded.decode_access_unit_into(unit, spans).has_value());
        CHECK(worst_difference(left, (*reference)->channels[0], kMinus3dB) < 1e-6);
    }
}

TEST_CASE("the units flush() returns from a mono stream are stereo too",
          "[decoder][output][mono]") {
    // The burst makes the encoder send a transient correction, and the decoder then holds frames
    // back that only flush() returns.
    const Units units = encode_eac3(ac3::Acmod::k1_0, false, true);
    const auto decode = [&](const ac3::OutputConfig& output) {
        ac3::Eac3Decoder decoder{{.output = output}};
        for (const auto& unit : units) {
            REQUIRE(decoder.decode_access_unit(unit).has_value());
        }
        return decoder.flush();
    };
    const auto coded = decode({});
    const auto stereo = decode({.target = ac3::DownmixTarget::kLoRo});
    REQUIRE_FALSE(coded.empty());
    REQUIRE(stereo.size() == coded.size());
    for (std::size_t i = 0; i < coded.size(); ++i) {
        REQUIRE(coded[i].channels.size() == 1);
        REQUIRE(stereo[i].channels.size() == 2);
        CHECK(worst_difference(stereo[i].channels[0], coded[i].channels[0], kMinus3dB) < 1e-6);
        CHECK(worst_difference(stereo[i].channels[1], coded[i].channels[0], kMinus3dB) < 1e-6);
    }
}

TEST_CASE("E-AC-3 dual mono is normalised in every decoder form", "[decoder][output][mono]") {
    // 1+1 has no layout to count channels by, and no fold, but each of its programmes has a
    // dialnorm of its own: 10 dB and 5 dB of attenuation here.
    const Units units = encode_eac3(ac3::Acmod::kDualMono, false, false, 21, 26);
    const Pcm coded = decode_eac3(units, {}, Form::kValue, 2);
    REQUIRE(coded.size() == 2);
    for (const Form form : {Form::kValue, Form::kInto, Form::kByBlock}) {
        CAPTURE(static_cast<int>(form));
        const Pcm levelled = decode_eac3(units, {.apply_dialnorm = true}, form, 2);
        REQUIRE(levelled.size() == 2);
        CHECK(worst_difference(levelled[0], coded[0], std::pow(10.0, -10.0 / 20.0)) < 1e-6);
        CHECK(worst_difference(levelled[1], coded[1], std::pow(10.0, -5.0 / 20.0)) < 1e-6);
    }
}
