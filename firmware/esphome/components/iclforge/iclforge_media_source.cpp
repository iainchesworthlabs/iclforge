#include "iclforge_media_source.h"

#if defined(USE_ESP32) && defined(USE_MEDIA_SOURCE)

#include "uri_match.h"

#include "esphome/core/log.h"

#include "iclforge/interleave.hpp"

#include <esp_crt_bundle.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstring>

namespace esphome {
namespace iclforge {

static const char *const TAG = "iclforge.media_source";

static constexpr int HTTP_TIMEOUT_MS = 5000;
static constexpr int MAX_REDIRECTS = 5;
static constexpr uint32_t WRITE_TIMEOUT_MS = 50;
static constexpr uint32_t PAUSE_POLL_MS = 20;
// Below the network's tasks and above the main loop.
static constexpr UBaseType_t FETCH_PRIORITY = 2;
static constexpr UBaseType_t DECODE_PRIORITY = 3;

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
  if ((!stopped && !this->player_->finished()) || this->fetching_) {
    return;
  }

  const ::iclforge::PlayerStats stats = this->player_->stats();
  this->end_();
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
  if (other_rate || stats.failed || this->fetch_failed_ || stats.frames_played == 0) {
    ESP_LOGE(TAG, "'%s' did not play: %s (%d)", this->uri_.c_str(),
             stats.failed ? stats.failure : "no AC-3 or E-AC-3 frames", stats.error);
    this->set_state_(media_source::MediaSourceState::ERROR);
    return;
  }
  this->set_state_(media_source::MediaSourceState::IDLE);
}

bool IclForgeMediaSource::start_() {
  this->fetch_failed_ = false;
  ::iclforge::PlayerConfig config;
  if (this->channels_ == 1) {
    config.layout = *::iclforge::render::OutputLayout::named("1.0");
  }
  config.objects = ::iclforge::PlayerConfig::Objects::kNever;
  config.ring_bytes = this->buffer_size_;
  config.fetch_core = tskNO_AFFINITY;
  config.decode_core = tskNO_AFFINITY;
  config.fetch_priority = FETCH_PRIORITY;
  config.decode_priority = DECODE_PRIORITY;
  config.decode_stack_in_psram = this->task_stack_in_psram_;
  config.sample_rate_hz = this->sample_rate_;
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

  const audio::AudioStreamInfo info(16, static_cast<uint8_t>(channels), this->sample_rate_);
  const auto *data = reinterpret_cast<const uint8_t *>(this->pcm_.data());
  std::size_t left = frames * channels * sizeof(int16_t);
  while (left > 0 && !this->stop_) {
    if (this->pause_) {
      vTaskDelay(pdMS_TO_TICKS(PAUSE_POLL_MS));
      continue;
    }
    const std::size_t taken = std::min(left, this->write_output(data, left, WRITE_TIMEOUT_MS, info));
    data += taken;
    left -= taken;
  }
}

}  // namespace iclforge
}  // namespace esphome

#endif  // USE_ESP32 && USE_MEDIA_SOURCE
