#include "../control_input.hpp"

// No MIDI or game-controller layer. Android lands here: an app there has no access to device nodes,
// and MIDI and controllers reach it through its Java activity.

namespace iclforge::audio::control {

struct MidiDevice::Impl {};
struct GamepadDevice::Impl {};

std::vector<ControlInput> midi_devices() {
    return {};
}
std::vector<ControlInput> gamepad_devices() {
    return {};
}
bool supported() {
    return false;
}

MidiDevice::MidiDevice() = default;
MidiDevice::~MidiDevice() = default;
std::expected<void, PositionSourceError> MidiDevice::open(const std::string& /*id*/) {
    return std::unexpected(PositionSourceError::kUnsupported);
}
void MidiDevice::close() {}
std::expected<std::size_t, PositionSourceError> MidiDevice::read(std::span<std::uint8_t> /*out*/,
                                                                 std::uint32_t /*timeout_ms*/) {
    return std::unexpected(PositionSourceError::kUnsupported);
}

GamepadDevice::GamepadDevice() = default;
GamepadDevice::~GamepadDevice() = default;
std::expected<void, PositionSourceError> GamepadDevice::open(const std::string& /*id*/) {
    return std::unexpected(PositionSourceError::kUnsupported);
}
void GamepadDevice::close() {}
std::expected<void, PositionSourceError> GamepadDevice::read(GamepadState& /*state*/,
                                                             std::uint32_t /*timeout_ms*/) {
    return std::unexpected(PositionSourceError::kUnsupported);
}

}  // namespace iclforge::audio::control
