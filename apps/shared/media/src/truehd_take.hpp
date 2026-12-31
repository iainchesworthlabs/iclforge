#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "iclforge/truehd/decoder/decoder.hpp"
#include "iclforge/truehd/encoder/encoder.hpp"
#include "recording_sink.hpp"
#include "take_encoder.hpp"

// A TrueHD take from a capture device, coded as the audio arrives: what `forge live codec=truehd`
// and the Forge window's sessions share. It is the device's channels without a change, so there is
// no layout to choose and nothing is routed or folded.
//
// The encoder holds one restart interval (107 ms at 48 kHz) and then hands over all its access
// units, so most calls to encode() return none. The stream is the one that
// truehd_encode::encode_wav makes of the same samples.
//
// Compiled into each application that uses it, like the rest of apps/shared/media/src.

namespace iclforge::inline v1::apps {

// The WAVE_FORMAT_EXTENSIBLE mask a device of `channels` channels is taken to have. Eight are
// L R C LFE, the back pair and the side pair, as in every other take and in a WAV file; TrueHD has
// them the other way round. 0 where TrueHD's default order for the count is the device's.
[[nodiscard]] constexpr std::uint32_t truehd_take_mask(std::size_t channels) {
    return channels == 8 ? 0x63FU : 0U;
}

// The restart interval the encoder fills before it hands over a unit: 128 units of 40 samples.
inline constexpr std::uint32_t kTruehdTakeHeldSamples = 5120;

class TruehdTake {
   public:
    // Empty where a take of `channels` channels at `sample_rate_hz` opens, else why not.
    [[nodiscard]] std::string open(std::uint32_t sample_rate_hz, std::size_t channels);

    // Whole frames of the device's channels, interleaved. The access units they complete; `sync` is
    // true for one that opens with a major sync.
    [[nodiscard]] std::expected<std::vector<TakeEncoder::Unit>, std::string> encode(
        std::span<const float> interleaved);
    // The rest of the stream, its last access unit filled up with samples that a decoder drops.
    [[nodiscard]] std::expected<std::vector<TakeEncoder::Unit>, std::string> flush();

    // What a container needs to know of the stream.
    [[nodiscard]] RecordingSink::TruehdCarriage carriage() const;

   private:
    std::optional<iclforge::truehd::Encoder> encoder_;
    std::vector<std::size_t> device_index_;  // of stream channel k
    std::vector<std::int32_t> pcm_;
};

// Decodes a take back to the device's channels in the device's order, for the monitor.
class TruehdTakeMonitor {
   public:
    explicit TruehdTakeMonitor(std::size_t channels);

    // An access unit's PCM, interleaved; nothing where it does not decode.
    [[nodiscard]] std::optional<std::vector<float>> decode(std::span<const std::byte> unit);

   private:
    iclforge::truehd::Decoder decoder_;
    std::vector<std::size_t> device_index_;
};

}  // namespace iclforge::apps
