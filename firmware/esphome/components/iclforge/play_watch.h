#pragma once

// The two rules that end a play that cannot go on. No ESPHome and no FreeRTOS in here:
// firmware/esphome/tests/play_watch_test.cpp has the compiler check them on a computer.

#include <cstdint>

namespace esphome {
namespace iclforge::inline v1 {

// Whether the decode keeps up with the sound it makes.
//
// It counts how far the decode has fallen behind: up by the time it worked, down by the sound that
// came out, and never under zero, because time saved earlier is not kept (the speaker's buffer is
// full by then). A burst of other work passes. A stream that is always too slow reaches the limit,
// after 1 s of sound when it takes twice the time it has and after 10 s when it takes 1.1 times.
class DecodeLag {
 public:
  // More than the speaker's buffer (500 ms by default) can hide.
  static constexpr int64_t LIMIT_US = 1000000;

  // `work_us` is the time spent on decoding and `audio_us` the sound decoded, both since the start
  // of the play. True when the decode is too far behind.
  constexpr bool update(int64_t work_us, int64_t audio_us) {
    this->lag_us_ += (work_us - this->work_us_) - (audio_us - this->audio_us_);
    this->work_us_ = work_us;
    this->audio_us_ = audio_us;
    if (this->lag_us_ < 0) {
      this->lag_us_ = 0;
    }
    return this->lag_us_ >= LIMIT_US;
  }

 private:
  int64_t work_us_{0};
  int64_t audio_us_{0};
  int64_t lag_us_{0};
};

// Whether the speaker takes sound. One that runs does so all the time, since it plays what it has.
// One that cannot start (no memory for its buffer, a format it does not have) takes nothing and says
// nothing to the source, so a play would wait for it without end. ESPHome's I2S speaker tries again
// about once a second, and a speaker on a shared bus waits for the other to finish.
class SpeakerWait {
 public:
  static constexpr uint32_t LIMIT_MS = 10000;

  // The speaker took something, or the play is paused.
  constexpr void reset() { this->waiting_ = false; }

  // The speaker took nothing. True when that has gone on for too long. `now_ms` may wrap.
  constexpr bool refused(uint32_t now_ms) {
    if (!this->waiting_) {
      this->waiting_ = true;
      this->since_ms_ = now_ms;
    }
    return now_ms - this->since_ms_ >= LIMIT_MS;
  }

 private:
  bool waiting_{false};
  uint32_t since_ms_{0};
};

}  // namespace iclforge
}  // namespace esphome
