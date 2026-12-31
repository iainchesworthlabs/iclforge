#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "control_mapping.hpp"
#include "iclforge/audio/live_positions.hpp"

// The device half of a MIDI or game-controller position source: find a device, open it, wait for
// what it sends. What a control change or a stick means is control_mapping.hpp's business, so no
// platform directory repeats it.
//
// The axis is the operating system, as src/net/'s is, and not the audio backend: a Linux build has
// the same raw MIDI and joystick nodes whether its audio is ALSA, PipeWire or none. CMake compiles
// one directory: linux/ (device nodes), windows/ (WinMM and XInput), macos/ (CoreMIDI and IOKit
// HID), android/ (what the app passes on, iclforge/audio/android_controls.hpp) or none/ (any system
// not named here), which finds nothing and opens nothing.

namespace iclforge::inline v1::audio::control {

// The devices present now, in an order that holds while nothing is plugged in or removed.
[[nodiscard]] std::vector<ControlInput> midi_devices();
[[nodiscard]] std::vector<ControlInput> gamepad_devices();

// Whether this build has a device layer at all, so a refusal can say "not on this platform" and
// not "no such device".
[[nodiscard]] bool supported();

class MidiDevice {
   public:
    MidiDevice();
    ~MidiDevice();
    MidiDevice(const MidiDevice&) = delete;
    MidiDevice& operator=(const MidiDevice&) = delete;
    MidiDevice(MidiDevice&&) = delete;
    MidiDevice& operator=(MidiDevice&&) = delete;

    // `id` is a ControlInput::id.
    [[nodiscard]] std::expected<void, PositionSourceError> open(const std::string& id);
    void close();

    // Waits up to `timeout_ms` for MIDI 1.0 bytes. 0 is a timeout; an error means the device has
    // gone and must be opened again.
    [[nodiscard]] std::expected<std::size_t, PositionSourceError> read(std::span<std::uint8_t> out,
                                                                       std::uint32_t timeout_ms);

   private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class GamepadDevice {
   public:
    GamepadDevice();
    ~GamepadDevice();
    GamepadDevice(const GamepadDevice&) = delete;
    GamepadDevice& operator=(const GamepadDevice&) = delete;
    GamepadDevice(GamepadDevice&&) = delete;
    GamepadDevice& operator=(GamepadDevice&&) = delete;

    [[nodiscard]] std::expected<void, PositionSourceError> open(const std::string& id);
    void close();

    // Waits up to `timeout_ms` and brings `state` up to date: axes to their present position, press
    // counters up by the presses seen. An error means the controller has gone.
    [[nodiscard]] std::expected<void, PositionSourceError> read(GamepadState& state,
                                                                std::uint32_t timeout_ms);

   private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace iclforge::audio::control
