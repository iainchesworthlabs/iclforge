#include "wav_output.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/ac3/io/wav.hpp"
#include "iclforge/sendspin/codec.hpp"
#include "iclforge/sendspin/messages.hpp"

namespace iclforge::inline v1::hearth::testsink {

WavOutput::WavOutput(std::filesystem::path directory, std::string prefix)
    : directory_(std::move(directory)), prefix_(std::move(prefix)) {}

// files_'s own destructor finishes and closes both files as end() does.
WavOutput::~WavOutput() = default;

bool WavOutput::start(const sendspin::messages::PlayerStream& stream) {
    end();
    ++streams_;
    stream_frames_ = 0;
    decoder_ = sendspin::codec::make_decoder(stream);
    if (!decoder_ || stream.format.channels < 1 || stream.format.sample_rate < 1) {
        decoder_.reset();
        format_.reset();
        return false;
    }
    format_ = stream.format;
    if (directory_.empty()) {
        return true;
    }
    file_ = directory_ / (prefix_ + "-" + std::to_string(streams_) + ".wav");
    files_.open(file_, static_cast<std::uint32_t>(stream.format.sample_rate),
                static_cast<std::uint16_t>(stream.format.channels));
    return true;
}

void WavOutput::clear() {
    files_.log("clear," + std::to_string(stream_frames_));
}

// The file is written as the audio comes, so what the clear drops is in it: the log says from when.
void WavOutput::clear_from(std::int64_t local_time) {
    files_.log("clear_from," + std::to_string(stream_frames_) + "," + std::to_string(local_time));
}

void WavOutput::end() {
    files_.close();
}

void WavOutput::write(std::span<const std::uint8_t> frame, std::int64_t local_time) {
    ++chunks_;
    if (!decoder_ || !format_) {
        return;
    }
    const std::optional<std::vector<std::int32_t>> decoded = decoder_->decode(frame);
    if (!decoded) {
        ++undecodable_;
        return;
    }
    const auto channels = static_cast<std::size_t>(format_->channels);
    const std::size_t frame_count = decoded->size() / channels;
    frames_ += frame_count;
    files_.log(std::to_string(local_time) + "," + std::to_string(stream_frames_) + "," + std::to_string(frame_count));
    stream_frames_ += frame_count;
    if (!files_.is_open()) {
        return;
    }
    const double scale = std::ldexp(1.0, decoder_->bit_depth() - 1);
    std::vector<float> samples(frame_count * channels);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        samples[i] = static_cast<float>(static_cast<double>((*decoded)[i]) / scale);
    }
    files_.write(std::move(samples));
}

}  // namespace iclforge::hearth::testsink
