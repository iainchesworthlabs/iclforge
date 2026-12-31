#include "truehd_take.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include "truehd_encode_core.hpp"

namespace iclforge::apps {

namespace th = iclforge::truehd;

namespace {

constexpr double kFullScale = 8388608.0;  // 2^23: 24-bit PCM against a capture's [-1, 1)

// The layout truehd_encode::layout_of gives a WAV of these channels with truehd_take_mask()'s mask.
std::expected<truehd_encode::Layout, std::string> layout_for(std::size_t channels) {
    iclforge::ac3::io::WavData wav;
    wav.channels.resize(channels);
    wav.channel_mask = truehd_take_mask(channels);
    return truehd_encode::layout_of(wav);
}

std::string sentence(const th::EncodeError& error) {
    return error.detail.empty()
               ? fmt::format("the TrueHD encoder: {}", th::to_string(error.kind))
               : fmt::format("the TrueHD encoder: {}: {}", th::to_string(error.kind), error.detail);
}

std::vector<TakeEncoder::Unit> units_of(std::vector<th::EncodedAccessUnit> coded) {
    std::vector<TakeEncoder::Unit> out;
    out.reserve(coded.size());
    for (th::EncodedAccessUnit& unit : coded) {
        out.push_back({.bytes = std::move(unit.bytes), .sync = unit.has_major_sync});
    }
    return out;
}

}  // namespace

std::string TruehdTake::open(std::uint32_t sample_rate_hz, std::size_t channels) {
    encoder_.reset();
    if (channels < 1 || channels > 8) {
        return fmt::format("TrueHD takes one to eight channels, and there are {}", channels);
    }
    auto layout = layout_for(channels);
    if (!layout) {
        return std::move(layout.error());
    }
    th::EncoderConfig config;
    config.sample_rate = sample_rate_hz;
    config.channels = static_cast<int>(channels);
    config.channel_assignment = layout->assignment;
    auto encoder = th::Encoder::create(config);
    if (!encoder) {
        return sentence(encoder.error());
    }
    encoder_.emplace(std::move(*encoder));
    device_index_ = std::move(layout->wav_index);
    return {};
}

std::expected<std::vector<TakeEncoder::Unit>, std::string> TruehdTake::encode(
    std::span<const float> interleaved) {
    if (!encoder_ || interleaved.size() % device_index_.size() != 0) {
        return std::unexpected(std::string{"no TrueHD encoder is open for these channels"});
    }
    const std::size_t channels = device_index_.size();
    pcm_.resize(interleaved.size());
    for (std::size_t frame = 0; frame < interleaved.size(); frame += channels) {
        for (std::size_t k = 0; k < channels; ++k) {
            // A float holds a 24-bit sample exactly, so a device's own samples come back as they
            // were.
            const double scaled = std::nearbyint(
                static_cast<double>(interleaved[frame + device_index_[k]]) * kFullScale);
            // The comparison is false for a NaN, which has no integer.
            pcm_[frame + k] = scaled >= -kFullScale ? static_cast<std::int32_t>(
                                                          std::min(scaled, kFullScale - 1.0))
                              : scaled < 0.0 ? static_cast<std::int32_t>(-kFullScale)
                                             : 0;
        }
    }
    auto coded = encoder_->encode(pcm_);
    if (!coded) {
        return std::unexpected(sentence(coded.error()));
    }
    return units_of(std::move(*coded));
}

std::expected<std::vector<TakeEncoder::Unit>, std::string> TruehdTake::flush() {
    if (!encoder_) {
        return std::vector<TakeEncoder::Unit>{};
    }
    auto coded = encoder_->flush();
    if (!coded) {
        return std::unexpected(sentence(coded.error()));
    }
    return units_of(std::move(*coded));
}

RecordingSink::TruehdCarriage TruehdTake::carriage() const {
    return {.samples_per_unit =
                encoder_ ? static_cast<std::uint32_t>(encoder_->samples_per_access_unit()) : 0U};
}

TruehdTakeMonitor::TruehdTakeMonitor(std::size_t channels) {
    if (auto layout = layout_for(channels)) {
        device_index_ = std::move(layout->wav_index);
    }
}

std::optional<std::vector<float>> TruehdTakeMonitor::decode(std::span<const std::byte> unit) {
    const auto decoded = decoder_.decode(unit);
    const std::size_t channels = device_index_.size();
    if (!decoded || !*decoded || static_cast<std::size_t>((*decoded)->channels) != channels) {
        return std::nullopt;
    }
    const std::span<const std::int32_t> pcm = (*decoded)->pcm;
    std::vector<float> out(pcm.size());
    for (std::size_t frame = 0; frame + channels <= pcm.size(); frame += channels) {
        for (std::size_t k = 0; k < channels; ++k) {
            out[frame + device_index_[k]] =
                static_cast<float>(static_cast<double>(pcm[frame + k]) / kFullScale);
        }
    }
    return out;
}

}  // namespace iclforge::apps
