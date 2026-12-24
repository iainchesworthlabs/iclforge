#include "wav_output.hpp"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/ac3/io/wav.hpp"
#include "iclforge/sendspin/codec.hpp"
#include "iclforge/sendspin/messages.hpp"

namespace iclforge::hearth::testsink {

namespace {
// A write that takes this long is recorded: the session waits for it, and so does every reader of
// the sink's totals.
constexpr std::chrono::milliseconds kSlowWrite{1000};
}  // namespace

WavOutput::WavOutput(std::filesystem::path directory, std::string prefix)
    : directory_(std::move(directory)), prefix_(std::move(prefix)) {}

// writer_'s own destructor finalizes and closes the WAV file as end() does, and log_'s closes the
// log, so there is nothing left for this one to do - and nothing that can throw runs in it.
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
    if (!writer_.open(file_.string(), static_cast<std::uint32_t>(stream.format.sample_rate),
                      static_cast<std::uint16_t>(stream.format.channels))) {
        decoder_.reset();
        format_.reset();
        return false;
    }
    log_.open(std::filesystem::path(file_).replace_extension(".times.csv"), std::ios::trunc);
    log_ << "local_time_us,first_frame,frames\n";
    return true;
}

void WavOutput::clear() {
    if (log_.is_open()) {
        log_ << "clear," << stream_frames_ << "\n";
    }
}

// The file is written as the audio comes, so what the clear drops is in it: the log says from when.
void WavOutput::clear_from(std::int64_t local_time) {
    if (log_.is_open()) {
        log_ << "clear_from," << stream_frames_ << "," << local_time << "\n";
    }
}

void WavOutput::end() {
    writer_.close();
    if (log_.is_open()) {
        log_.close();
    }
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
    if (log_.is_open()) {
        log_ << local_time << "," << stream_frames_ << "," << frame_count << "\n";
    }
    stream_frames_ += frame_count;
    if (!writer_.is_open()) {
        return;
    }
    const double scale = std::ldexp(1.0, decoder_->bit_depth() - 1);
    samples_.resize(frame_count * channels);
    for (std::size_t i = 0; i < samples_.size(); ++i) {
        samples_[i] = static_cast<float>(static_cast<double>((*decoded)[i]) / scale);
    }
    const auto begun = std::chrono::steady_clock::now();
    (void)writer_.write(samples_);
    const auto taken =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begun);
    if (taken >= kSlowWrite) {
        std::ofstream slow(std::filesystem::path(file_).replace_extension(".slow.csv"), std::ios::app);
        slow << stream_frames_ - frame_count << "," << taken.count() << "\n";
    }
}

}  // namespace iclforge::hearth::testsink
