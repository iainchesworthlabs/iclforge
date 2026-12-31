#pragma once

#include <cstddef>
#include <span>
#include <string>

// What the app's outputs play while the person at the TV has a pairing window open.
//
// The app's own sink (NativeSink) runs over models of the box's devices, and a stream is played to
// the outputs it gives a connection, in real time, each way the app plays one: PCM, a coded stream
// handed to the receiver and a coded stream decoded here. During each stream the window is open, is
// closed (cancel_pairing()) and is opened again (allow_pairing()). It is a few seconds a way.

namespace iclforge::inline v1::hearth_android::harness {

// `ac3` is an AC-3 elementary stream at 48 kHz with sound in it, repeated for as long as is needed.
//
// One line, "error=...;" and for each WAY of pcm, passthrough and decoded:
// "WAY_output=passthrough|pcm;WAY_open_units=N;WAY_open_sound=N;WAY_closed_units=N;WAY_closed_sound=N;
// WAY_reopened_units=N;WAY_reopened_sound=N;". The units are what the device was handed in that
// part of the stream (samples, or bursts for the receiver) and the sound is those that were not
// silence (samples that are not zero, or bursts that are not null bursts).
[[nodiscard]] std::string play_through_pairing(std::span<const std::byte> ac3,
                                               const std::string& state_directory);

}  // namespace iclforge::hearth_android::harness
