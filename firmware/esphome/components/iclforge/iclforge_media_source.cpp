#include "iclforge_media_source.h"

#if defined(USE_ESP32) && defined(USE_MEDIA_SOURCE)

#include "uri_match.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include "iclforge/decode_heap.hpp"
#include "iclforge/interleave.hpp"

#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstring>

namespace esphome {
namespace iclforge::inline v1 {

static const char *const TAG = "iclforge.media_source";

static constexpr int HTTP_TIMEOUT_MS = 5000;
static constexpr int MAX_REDIRECTS = 5;
static constexpr uint32_t WRITE_TIMEOUT_MS = 50;
static constexpr uint32_t PAUSE_POLL_MS = 20;
// Below the network's tasks and above the main loop. It waits for the network or for room in its
// buffer nearly all the time.
static constexpr UBaseType_t FETCH_PRIORITY = 2;
static constexpr size_t DECODE_STACK_BYTES = 32768;

void IclForgeMediaSource::dump_config() {
  ESP_LOGCONFIG(TAG,
                "iclforge Media Source:\n"
                "  Buffer Size: %u bytes\n"
                "  Channels: %u\n"
                "  Decode Task Stack in PSRAM: %s",
                static_cast<unsigned>(this->buffer_size_), static_cast<unsigned>(this->channels_),
                YESNO(this->task_stack_in_psram_));
}

bool IclForgeMediaSource::can_handle(const std::string &uri) const { return is_dolby_uri(uri); }

bool IclForgeMediaSource::play_uri(const std::string &uri) {
  if (this->is_failed() || !this->has_listener()) {
    return false;
  }
  if (this->player_ != nullptr) {
    ESP_LOGE(TAG, "Cannot play '%s': source is busy", uri.c_str());
    return false;
  }
  if (!this->can_handle(uri)) {
    ESP_LOGE(TAG, "Not an AC-3 or E-AC-3 URL: '%s'", uri.c_str());
    return false;
  }
  this->uri_ = uri;
  this->stop_ = false;
  this->pause_ = false;
  this->gave_up_ = false;
  if (!this->start_()) {
    return false;
  }
  this->enable_loop();
  // Before the first sample: the media player takes audio from its active source alone, and this is
  // what makes this one active.
  this->set_state_(media_source::MediaSourceState::PLAYING);
  return true;
}

void IclForgeMediaSource::handle_command(media_source::MediaSourceCommand command) {
  switch (command) {
    case media_source::MediaSourceCommand::STOP:
      this->stop_ = true;
      break;
    case media_source::MediaSourceCommand::PAUSE:
      if (this->get_state() == media_source::MediaSourceState::PLAYING) {
        this->pause_ = true;
        this->set_state_(media_source::MediaSourceState::PAUSED);
      }
      break;
    case media_source::MediaSourceCommand::PLAY:
      if (this->get_state() == media_source::MediaSourceState::PAUSED) {
        this->pause_ = false;
        this->set_state_(media_source::MediaSourceState::PLAYING);
      }
      break;
    default:
      break;
  }
}

void IclForgeMediaSource::loop() {
  if (this->player_ == nullptr) {
    // The loop after an error: ready for the next URI.
    this->set_state_(media_source::MediaSourceState::IDLE);
    this->disable_loop();
    return;
  }
  const bool stopped = this->stop_;
  const ::iclforge::PlayerStats stats = this->player_->stats();
  if (!stopped && !stats.finished) {
    // The blocks reach the speaker from inside the decode call, so its time is in the decode's.
    const int64_t work_us = static_cast<int64_t>(stats.decode_us) - static_cast<int64_t>(stats.sink_us);
    const int64_t audio_us = static_cast<int64_t>(this->decoded_frames_ * 1000000 / this->sample_rate_);
    if (this->decode_lag_.update(work_us, audio_us)) {
      ESP_LOGE(TAG, "This chip cannot decode '%s' in time: %u ms of work for %u ms of sound", this->uri_.c_str(),
               static_cast<unsigned>(work_us / 1000), static_cast<unsigned>(audio_us / 1000));
      this->give_up_();
    } else if (this->speaker_failed_) {
      ESP_LOGE(TAG,
               "The speaker took no sound for %u s, so '%s' ends. If it has no memory for its buffer, set a shorter "
               "buffer_duration (largest free block: %u bytes)",
               static_cast<unsigned>(SpeakerWait::LIMIT_MS / 1000), this->uri_.c_str(),
               static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
      this->give_up_();
    }
    return;
  }
  if (this->fetching_) {
    return;
  }

  this->end_();
  if (this->gave_up_) {
    this->set_state_(media_source::MediaSourceState::ERROR);
    return;
  }
  if (stopped) {
    this->set_state_(media_source::MediaSourceState::IDLE);
    return;
  }

  // The player refuses a stream at another rate than the one it was started for, and says what the
  // rate is: it is started again for that one.
  const bool other_rate = stats.failed && std::strcmp(stats.failure, "sample rate") == 0 && stats.error > 0 &&
                          static_cast<uint32_t>(stats.error) != this->sample_rate_;
  if (other_rate) {
    this->sample_rate_ = static_cast<uint32_t>(stats.error);
    if (this->start_()) {
      return;
    }
  }
  if (stats.failed && std::strcmp(stats.failure, "memory") == 0) {
    ESP_LOGE(TAG, "Not enough memory to decode '%s': %d bytes free", this->uri_.c_str(), stats.error);
    this->set_state_(media_source::MediaSourceState::ERROR);
    return;
  }
  if (other_rate || stats.failed || this->fetch_failed_ || stats.frames_played == 0) {
    ESP_LOGE(TAG, "'%s' did not play: %s (%d)", this->uri_.c_str(),
             stats.failed ? stats.failure : "no AC-3 or E-AC-3 frames", stats.error);
    this->set_state_(media_source::MediaSourceState::ERROR);
    return;
  }
  this->set_state_(media_source::MediaSourceState::IDLE);
}

void IclForgeMediaSource::give_up_() {
  this->gave_up_ = true;
  this->stop_ = true;
}

bool IclForgeMediaSource::start_() {
  this->fetch_failed_ = false;
  this->speaker_failed_ = false;
  this->speaker_wait_.reset();
  this->decoded_frames_ = 0;
  this->decode_lag_ = {};
  // Room for the least that a play takes. The player measures again once it knows the stream.
  const bool psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
  const size_t needed =
      ::iclforge::kAc3DecodeHeapBytes + (this->task_stack_in_psram_ ? 0 : DECODE_STACK_BYTES) + (psram ? 0 : this->buffer_size_);
  if (const size_t room = esp_get_free_heap_size(); room < needed) {
    ESP_LOGE(TAG, "Not enough memory to play: %u bytes free, at least %u needed", static_cast<unsigned>(room),
             static_cast<unsigned>(needed));
    return false;
  }
  ::iclforge::PlayerConfig config;
  if (this->channels_ == 1) {
    config.layout = *::iclforge::render::OutputLayout::named("1.0");
  }
  config.objects = ::iclforge::PlayerConfig::Objects::kNever;
  config.ring_bytes = this->buffer_size_;
  config.fetch_core = tskNO_AFFINITY;
  config.decode_core = tskNO_AFFINITY;
  config.fetch_priority = FETCH_PRIORITY;
  // The main loop's own (this runs on it), so that the two share a core. Above it, a stream that the
  // chip cannot decode in time never let the loop run, and the watchdog restarted the board.
  config.decode_priority = uxTaskPriorityGet(nullptr);
  config.decode_stack_bytes = DECODE_STACK_BYTES;
  config.decode_stack_in_psram = this->task_stack_in_psram_;
  config.sample_rate_hz = this->sample_rate_;
  config.check_decode_heap = true;
  // Not std::make_unique, which cannot see the protected bases.
  this->player_.reset(new ::iclforge::Player(config, *this, *this));
  if (!this->player_->start()) {
    ESP_LOGE(TAG, "Not enough memory to play");
    this->stop_ = true;
    this->end_();
    return false;
  }
  return true;
}

void IclForgeMediaSource::end_() {
  // Deleting the player ends both of its tasks and waits for them.
  this->player_.reset();
  this->close_();
}

std::size_t IclForgeMediaSource::read(std::span<std::byte> dst) {
  this->fetching_ = true;
  std::size_t taken = 0;
  if (!this->stop_ && !this->fetch_failed_ && (this->client_ != nullptr || this->open_())) {
    const int got = esp_http_client_read(this->client_, reinterpret_cast<char *>(dst.data()),
                                         static_cast<int>(dst.size()));
    if (got < 0 || (got == 0 && !esp_http_client_is_complete_data_received(this->client_))) {
      ESP_LOGE(TAG, "The connection ended before the stream did");
      this->fetch_failed_ = true;
    }
    taken = got > 0 ? static_cast<std::size_t>(got) : 0;
  }
  this->fetching_ = false;
  return taken;
}

bool IclForgeMediaSource::open_() {
  esp_http_client_config_t config = {};
  config.url = this->uri_.c_str();
  config.timeout_ms = HTTP_TIMEOUT_MS;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  this->client_ = esp_http_client_init(&config);
  int status = 0;
  for (int hop = 0; this->client_ != nullptr && hop <= MAX_REDIRECTS && !this->stop_; ++hop) {
    if (esp_http_client_open(this->client_, 0) != ESP_OK || esp_http_client_fetch_headers(this->client_) < 0) {
      break;
    }
    status = esp_http_client_get_status_code(this->client_);
    if (status == 200) {
      return true;
    }
    if (status < 300 || status >= 400 || esp_http_client_set_redirection(this->client_) != ESP_OK) {
      break;
    }
    esp_http_client_close(this->client_);
  }
  if (!this->stop_) {
    ESP_LOGE(TAG, "Could not open '%s' (HTTP status %d)", this->uri_.c_str(), status);
  }
  this->fetch_failed_ = true;
  return false;
}

void IclForgeMediaSource::close_() {
  if (this->client_ != nullptr) {
    esp_http_client_cleanup(this->client_);
    this->client_ = nullptr;
  }
}

void IclForgeMediaSource::write(std::span<const std::span<const float>> slots) {
  if (slots.empty()) {
    return;
  }
  const std::size_t channels = std::min<std::size_t>(slots.size(), 2);
  const std::size_t frames = std::min<std::size_t>(slots[0].size(), ::iclforge::ac3::kSamplesPerBlock);
  ::iclforge::interleave_16in16(slots.first(channels), channels, frames,
                                std::span<int16_t>(this->pcm_).first(frames * channels));
  this->decoded_frames_ += frames;

  const audio::AudioStreamInfo info(16, static_cast<uint8_t>(channels), this->sample_rate_);
  const auto *data = reinterpret_cast<const uint8_t *>(this->pcm_.data());
  std::size_t left = frames * channels * sizeof(int16_t);
  while (left > 0 && !this->stop_) {
    if (this->pause_) {
      this->speaker_wait_.reset();
      vTaskDelay(pdMS_TO_TICKS(PAUSE_POLL_MS));
      continue;
    }
    const std::size_t taken = std::min(left, this->write_output(data, left, WRITE_TIMEOUT_MS, info));
    if (taken > 0) {
      this->speaker_wait_.reset();
    } else if (this->speaker_wait_.refused(millis())) {
      this->speaker_failed_ = true;
    }
    data += taken;
    left -= taken;
  }
}

}  // namespace iclforge
}  // namespace esphome

#endif  // USE_ESP32 && USE_MEDIA_SOURCE
