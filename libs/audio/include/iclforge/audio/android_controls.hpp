#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "iclforge/audio/live_positions.hpp"

// How an Android app gives its MIDI ports and game controllers to LivePositionSource. An app there
// has no access to device nodes: android.media.midi and the Activity's input events are the only
// way to them, so the app says what is connected and passes on what arrives. midi_inputs(),
// game_controllers(), start_midi() and start_game_controller() then work as on the other systems.
//
// These functions exist in an Android build of this library only. Any thread may call them, and
// none of them blocks. What arrives for an id that is not connected, or that no LivePositionSource
// has open, is dropped.
//
// `id` is the app's choice. It must be the same when a device comes back after it was unplugged,
// because LivePositionSource opens it again by that id. Android's own numbers for devices are not:
// use InputDevice.getDescriptor(), or the properties of a MidiDeviceInfo with the port number.

namespace iclforge::inline v1::audio::android {

// A MidiDeviceInfo output port that the app has open. Adding an id again changes its name.
void add_midi_input(const ControlInput& input);
void remove_midi_input(std::string_view id);
// MidiReceiver.onSend's bytes. A message may be split between two calls.
void receive_midi(std::string_view id, std::span<const std::uint8_t> bytes);

// An InputDevice with SOURCE_GAMEPAD or SOURCE_JOYSTICK.
void add_game_controller(const ControlInput& input);
void remove_game_controller(std::string_view id);

// The sticks of a MotionEvent, as it reports them: -1 to 1, and down is positive. `right_y` is
// AXIS_RZ on most controllers. A value outside the range, or that is not a number, is brought into
// it.
void move_sticks(std::string_view id, float left_x, float left_y, float right_y);

enum class ControllerButton : std::uint8_t {
    kLeftShoulder,   // KEYCODE_BUTTON_L1: the object before
    kRightShoulder,  // KEYCODE_BUTTON_R1: the next object
    kRightFace,      // KEYCODE_BUTTON_B: hands the object back
};
// One press: a KeyEvent.ACTION_DOWN whose repeat count is 0.
void press_button(std::string_view id, ControllerButton button);

}  // namespace iclforge::audio::android
