#pragma once

#include "esphome/core/defines.h"

#if defined(USE_ESP32) && defined(USE_MEDIA_SOURCE)

#include "esphome/components/audio/audio.h"
#include "esphome/components/media_source/media_source.h"
#include "esphome/core/component.h"

#include "iclforge/player.hpp"

#include "play_watch.h"

#include <esp_http_client.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace esphome {
namespace iclforge::inline v1 {

// AC-3 and E-AC-3 over HTTP, for the speaker_source media player.
//
// ::iclforge::Player does the work: its fetch task reads the URL through read(), its decode task
// folds the stream to one or two channels and hands each block to write(), which passes it to the
// media player's speaker as 16-bit PCM. write() blocks until the speaker has taken the block, and
// that paces the decode. Everything else here runs on the main loop, which the decode shares its
// priority with, and which ends a play that cannot go on (play_watch.h).
class IclForgeMediaSource final : public Component,
                                  public media_source::MediaSource,
                                  protected ::iclforge::ByteSource,
                                  protected ::iclforge::PcmSink {
 public:
  void setup() override { this->disable_loop(); }
  void loop() override;
  void dump_config() override;

  void set_buffer_size(size_t buffer_size) { this->buffer_size_ = buffer_size; }
  void set_channels(uint8_t channels) { this->channels_ = channels; }
  void set_task_stack_in_psram(bool in_psram) { this->task_stack_in_psram_ = in_psram; }

  // MediaSource
  bool play_uri(const std::string &uri) override;
  void handle_command(media_source::MediaSourceCommand command) override;
  bool can_handle(const std::string &uri) const override;

 protected:
  // ByteSource, on the player's fetch task
  std::size_t read(std::span<std::byte> dst) override;
  bool rewind() override { return false; }
  // PcmSink, on the player's decode task
  void write(std::span<const std::span<const float>> slots) override;

  bool start_();
  // Deletes the player. Only when its fetch task is not inside a socket call, which would hold the
  // main loop for the length of the HTTP timeout.
  void end_();
  // Ends a play that cannot go on, with the reason in the log.
  void give_up_();
  bool open_();
  void close_();

  std::unique_ptr<::iclforge::Player> player_;
  std::string uri_;
  size_t buffer_size_{32768};
  uint32_t sample_rate_{48000};
  uint8_t channels_{2};
  bool task_stack_in_psram_{false};

  // The fetch task's.
  esp_http_client_handle_t client_{nullptr};
  // The decode task's: one block of 16-bit samples, and how long the speaker has taken none.
  std::array<int16_t, ::iclforge::ac3::kSamplesPerBlock * 2> pcm_{};
  SpeakerWait speaker_wait_;
  // The main loop's.
  DecodeLag decode_lag_;
  bool gave_up_{false};

  // Written on one task and read on another.
  std::atomic<bool> stop_{false};
  std::atomic<bool> pause_{false};
  std::atomic<bool> fetching_{false};
  std::atomic<bool> fetch_failed_{false};
  std::atomic<bool> speaker_failed_{false};
  std::atomic<uint64_t> decoded_frames_{0};
};

}  // namespace iclforge
}  // namespace esphome

#endif  // USE_ESP32 && USE_MEDIA_SOURCE
