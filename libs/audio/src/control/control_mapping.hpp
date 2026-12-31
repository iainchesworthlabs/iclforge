#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "iclforge/objects/scene_osc.hpp"

// What MIDI control changes and a game controller's sticks do to an object. Both produce the
// SceneOscUpdate an OSC message produces, so LivePositionSource merges and applies all three the
// same way. No device call is made here.

namespace iclforge::inline v1::audio::control {

struct ControlChange {
    std::uint8_t channel = 0;  // 0-15
    std::uint8_t controller = 0;
    std::uint8_t value = 0;
};

// Reads control changes out of a MIDI 1.0 byte stream a byte at a time: running status is kept, a
// System Real-Time byte (0xF8-0xFF) may fall inside another message without disturbing it, and
// System Exclusive data is passed over. Every other message is read and ignored.
class MidiParser {
   public:
    [[nodiscard]] std::optional<ControlChange> push(std::uint8_t byte);

   private:
    std::uint8_t status_ = 0;  // 0: no status in force, so data bytes are skipped
    std::uint8_t first_ = 0;
    bool have_first_ = false;
};

// MIDI channel n (1-based) is object n - 1. The controllers are the ones MIDI 1.0 leaves for
// general use (General Purpose Controllers 1 to 4), its Channel Volume, and Reset All Controllers.
// Controllers 48 to 51 are the least significant halves of 16 to 19, as MIDI 1.0 pairs 32-63 with
// 0-31; a sender that uses them gets 14-bit positions.
inline constexpr std::uint8_t kMidiX = 16;
inline constexpr std::uint8_t kMidiY = 17;
inline constexpr std::uint8_t kMidiZ = 18;
inline constexpr std::uint8_t kMidiLfe = 19;
inline constexpr std::uint8_t kMidiGain = 7;
inline constexpr std::uint8_t kMidiRelease = 121;
inline constexpr std::uint8_t kMidiLsbOffset = 32;

class MidiPositionMap {
   public:
    // One start position per object. A control change moves one axis, and an update carries a whole
    // position, so the other two axes come from here until they have been moved.
    explicit MidiPositionMap(std::vector<iclforge::objects::oba::Position> initial);

    // nullopt for a controller or a channel that means nothing here.
    [[nodiscard]] std::optional<iclforge::objects::oba::SceneOscUpdate> apply(
        const ControlChange& change);

   private:
    struct Axis {
        std::uint8_t msb = 0;
        std::uint8_t lsb = 0;
        bool fine = false;  // this sender uses the least significant half
    };
    struct Object {
        iclforge::objects::oba::Position position{};
        std::array<Axis, 4> axes{};  // x, y, z, lfe
    };
    std::vector<iclforge::objects::oba::Position> initial_;
    std::vector<Object> objects_;
};

// A controller with the layout of a dual-stick gamepad. Axes are -1 to 1 with right and up
// positive. Buttons are counts of presses, not levels, so a press shorter than one read is not
// lost.
struct GamepadState {
    double left_x = 0.0;
    double left_y = 0.0;
    double right_y = 0.0;
    std::uint32_t next = 0;      // right shoulder button
    std::uint32_t previous = 0;  // left shoulder button
    std::uint32_t release = 0;   // the right-hand face button (B, or circle)
};

// The sticks set a speed, not a position: a stick springs back to its centre, so a stick that set a
// position could not leave an object anywhere else.
class GamepadPositionMap {
   public:
    // Movement of a stick from its rest that still counts as rest.
    static constexpr double kDeadZone = 0.15;
    // Time to cross the room, wall to wall or floor to ceiling, with the stick hard over.
    static constexpr double kCrossingSeconds = 2.0;

    explicit GamepadPositionMap(std::vector<iclforge::objects::oba::Position> initial);

    // One step of `seconds`. nullopt when nothing moved.
    [[nodiscard]] std::optional<iclforge::objects::oba::SceneOscUpdate> step(
        const GamepadState& state, double seconds);

    [[nodiscard]] std::size_t selected() const { return selected_; }

   private:
    std::vector<iclforge::objects::oba::Position> initial_;
    std::vector<iclforge::objects::oba::Position> positions_;
    std::size_t selected_ = 0;
    GamepadState last_{};
};

}  // namespace iclforge::audio::control
