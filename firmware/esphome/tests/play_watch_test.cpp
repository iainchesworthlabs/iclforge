// When the ESPHome media source gives a play up, checked by the compiler:
//   g++ -std=c++20 -fsyntax-only firmware/esphome/tests/play_watch_test.cpp
#include "../components/iclforge/play_watch.h"

using esphome::iclforge::DecodeLag;
using esphome::iclforge::SpeakerWait;

namespace {

constexpr int64_t FRAME_US = 32000;

// Plays `frames` frames that take `percent` of their own length to decode, looking after each.
// Returns the frame at which the play is given up, or 0.
constexpr int given_up(int percent, int frames, int64_t burst_us = 0, int burst_every = 0) {
  DecodeLag lag;
  int64_t work = 0;
  int64_t audio = 0;
  for (int frame = 1; frame <= frames; ++frame) {
    work += FRAME_US * percent / 100;
    if (burst_every != 0 && frame % burst_every == 0) {
      work += burst_us;
    }
    audio += FRAME_US;
    if (lag.update(work, audio)) {
      return frame;
    }
  }
  return 0;
}

// An hour of a stream that just fits, and of one that does not need half of the chip.
static_assert(given_up(100, 112500) == 0);
static_assert(given_up(40, 112500) == 0);
// Twice the time: given up after 1 s of sound. 1.1 times: after 10 s.
static_assert(given_up(200, 1000) == 32);
static_assert(given_up(110, 1000) == 313);
// A stall of 600 ms every 100 frames is made up again at 60 %.
static_assert(given_up(60, 10000, 600000, 100) == 0);
// Time saved before does not hide a decode that has become too slow.
constexpr bool late_change() {
  DecodeLag lag;
  int64_t work = 0;
  int64_t audio = 0;
  for (int frame = 0; frame < 10000; ++frame) {
    work += FRAME_US / 5;
    audio += FRAME_US;
    if (lag.update(work, audio)) {
      return false;
    }
  }
  for (int frame = 0; frame < 32; ++frame) {
    work += FRAME_US * 2;
    audio += FRAME_US;
    if (lag.update(work, audio)) {
      return frame == 31;
    }
  }
  return false;
}
static_assert(late_change());
// The player adds the speaker's time at each block and the frame's at its end, so a look inside a
// frame sees less work than there was, even less than none. The look after it puts that right, to
// within a frame.
constexpr int looks_inside_a_frame(int64_t decode_us, int64_t speaker_us, int frames) {
  DecodeLag lag;
  int64_t work = 0;
  int64_t audio = 0;
  for (int frame = 1; frame <= frames; ++frame) {
    for (int block = 0; block < 6; ++block) {
      audio += FRAME_US / 6;
      work -= speaker_us / 6;
      if (lag.update(work, audio)) {
        return frame;
      }
    }
    work += decode_us + speaker_us / 6 * 6;
    if (lag.update(work, audio)) {
      return frame;
    }
  }
  return 0;
}
static_assert(looks_inside_a_frame(12000, 20000, 10000) == 0);
static_assert(looks_inside_a_frame(31000, 1000, 10000) == 0);
static_assert(looks_inside_a_frame(64000, 0, 1000) == 31);

// A speaker that never starts: asked every 50 ms, given up at 10 s and not before.
constexpr uint32_t speaker_given_up(uint32_t start_ms, uint32_t taken_at_ms) {
  SpeakerWait wait;
  for (uint32_t t = 0; t <= 60000; t += 50) {
    if (t == taken_at_ms) {
      wait.reset();
      continue;
    }
    if (wait.refused(start_ms + t)) {
      return t;
    }
  }
  return 0;
}
static_assert(speaker_given_up(0, 1) == 10000);
// It starts again at each block that is taken, and at each pause.
static_assert(speaker_given_up(0, 9000) == 19050);
// Over the wrap of the millisecond counter, 49.7 days after the start.
static_assert(speaker_given_up(0xFFFFFFFFU - 3000U, 1) == 10000);

}  // namespace
