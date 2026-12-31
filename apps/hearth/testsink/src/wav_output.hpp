#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "file_writer.hpp"
#include "iclforge/sendspin/codec.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sink/sink.hpp"

// A test sink's output for player@v1: each stream decoded (PCM, FLAC or Opus) to a float WAV file
// in the output directory, with a play-time log beside it. The log's lines are
// `local_time_us,first_frame,frames` for each chunk, and `clear,<frames>` where stream/clear
// dropped what was buffered, so a group's alignment reads straight off two sinks' logs.
// With no directory it decodes and counts. The counts are of what came: the files, written on a
// thread of their own (file_writer.hpp), can be behind them.
//
// Not thread-safe: the sink calls it from the session's callbacks, under the session's lock.

namespace iclforge::inline v1::hearth::testsink {

class WavOutput final : public sink::StreamOutput {
   public:
    // `prefix` starts every file's name.
    WavOutput(std::filesystem::path directory, std::string prefix);
    ~WavOutput() override;
    WavOutput(const WavOutput&) = delete;
    WavOutput& operator=(const WavOutput&) = delete;
    WavOutput(WavOutput&&) = delete;
    WavOutput& operator=(WavOutput&&) = delete;

    // A stream began, or changed format: a new decoder and file. False for a stream this output
    // cannot decode, whose audio is then counted and dropped.
    bool start(const sendspin::messages::PlayerStream& stream) override;
    void clear() override;
    void clear_from(std::int64_t local_time) override;
    void end() override;
    // One chunk to be played from `local_time`.
    void write(std::span<const std::uint8_t> frame, std::int64_t local_time) override;

    [[nodiscard]] std::uint64_t chunks() const { return chunks_; }
    [[nodiscard]] std::uint64_t frames() const { return frames_; }
    [[nodiscard]] std::uint64_t undecodable() const { return undecodable_; }
    [[nodiscard]] std::uint32_t streams() const { return streams_; }
    // The file the current or last stream went to; empty without a directory.
    [[nodiscard]] const std::filesystem::path& file() const override { return file_; }
    [[nodiscard]] sink::OutputCounts counts() const override { return {streams_, chunks_, frames_}; }

   private:
    std::filesystem::path directory_;
    std::string prefix_;
    std::optional<sendspin::messages::AudioFormat> format_;
    std::unique_ptr<sendspin::codec::Decoder> decoder_;
    StreamFiles files_;
    std::filesystem::path file_;
    std::uint64_t chunks_ = 0;
    std::uint64_t frames_ = 0;
    std::uint64_t undecodable_ = 0;
    std::uint64_t stream_frames_ = 0;
    std::uint32_t streams_ = 0;
};

}  // namespace iclforge::hearth::testsink
