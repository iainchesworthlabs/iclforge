#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/io/stream_accumulator.hpp"

// The plumbing, not a player.
//
// This owns the two things any ESPHome integration of iclforge needs and that
// are awkward to own from a media_player: a decoder, and the streaming framer
// that turns arriving bytes into whole access units. Another component feeds it
// bytes and takes PCM back; nothing here touches an output device, because
// which device is not this component's business.
//
// iclforge_media_source.h is the player.

// The component's namespace is esphome::iclforge, so the library's is written ::iclforge:: here.
namespace esphome {
namespace iclforge::inline v1 {

class IclForgeComponent : public Component {
 public:
  explicit IclForgeComponent(std::size_t buffer_size) : buffer_size_(buffer_size) {}

  void setup() override;
  void dump_config() override;
  // After the sinks it might feed, before nothing in particular - it has no
  // hardware to bring up, only memory to reserve.
  float get_setup_priority() const override { return setup_priority::DATA; }

  // Hand over however many bytes have arrived. Returns how many were taken:
  // less than offered means the framer's buffer is full and decode() has to be
  // drained before the rest will fit.
  std::size_t feed(std::span<const std::byte> bytes);

  // No more bytes are coming. Without this the last access unit never comes
  // out - a unit's end is found by reading the start of the next one.
  void finish();

  // The next decoded access unit of an AC-3 or E-AC-3 stream, or nullptr when
  // more input is needed. The returned
  // channels stay valid until the next call.
  //
  // Planar, in the decoder's own coded order, exactly as
  // DecodedAccessUnit::channels holds it - the caller decides what to do about layout, because a component
  // that folded to stereo here would be imposing a choice on every consumer.
  const std::vector<std::vector<float>> *decode();

  // Set when decode() returns nullptr for a reason that is not "feed me".
  bool failed() const { return failed_; }

  std::uint64_t frames_decoded() const { return frames_; }

 protected:
  std::size_t buffer_size_;
  std::vector<std::byte> storage_;
  std::unique_ptr<::iclforge::ac3::io::AccessUnitAccumulator> accumulator_;
  // Reads a plain AC-3 syncframe too. The object layer of an Atmos stream is not
  // reconstructed: the channels are its bed, which is the complete mix.
  ::iclforge::ac3::Eac3Decoder decoder_{
      ::iclforge::ac3::DecoderConfig{.skip_object_reconstruction = true}};
  std::vector<std::vector<float>> channels_;
  std::uint64_t frames_{0};
  bool failed_{false};
};

}  // namespace iclforge
}  // namespace esphome
