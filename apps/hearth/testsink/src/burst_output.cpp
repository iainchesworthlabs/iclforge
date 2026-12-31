#include "burst_output.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace iclforge::inline v1::hearth::testsink {

WavPcmSink::WavPcmSink(std::filesystem::path directory, std::string prefix)
    : directory_(std::move(directory)), prefix_(std::move(prefix)) {}

// files_'s own destructor finishes and closes both files as close() does.
WavPcmSink::~WavPcmSink() = default;

bool WavPcmSink::open(std::uint32_t sample_rate, std::uint16_t channels) {
    close();
    ++streams_;
    if (directory_.empty()) {
        return true;
    }
    file_ = directory_ / (prefix_ + "-" + std::to_string(streams_) + ".wav");
    files_.open(file_, sample_rate, channels);
    return true;
}

void WavPcmSink::burst(std::int64_t local_time_us, std::uint64_t first_frame, std::uint64_t frames) {
    files_.log(std::to_string(local_time_us) + "," + std::to_string(first_frame) + "," + std::to_string(frames));
}

void WavPcmSink::write(std::span<const float> interleaved) {
    files_.write({interleaved.begin(), interleaved.end()});
}

void WavPcmSink::clear(std::uint64_t frames) {
    files_.log("clear," + std::to_string(frames));
}

void WavPcmSink::close() {
    files_.close();
}

BurstOutput::BurstOutput(std::filesystem::path directory, std::string prefix, const render::OutputLayout& layout)
    : sink::DecodingBurstOutput(layout, std::make_unique<WavPcmSink>(std::move(directory), std::move(prefix))) {}

}  // namespace iclforge::hearth::testsink
