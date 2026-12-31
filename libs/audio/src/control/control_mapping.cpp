#include "control_mapping.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace iclforge::inline v1::audio::control {

using iclforge::objects::oba::Position;
using iclforge::objects::oba::SceneOscUpdate;

std::optional<ControlChange> MidiParser::push(std::uint8_t byte) {
    if (byte >= 0xF8) {
        return std::nullopt;  // System Real-Time: no effect on the message around it
    }
    if (byte >= 0x80) {
        // System Exclusive and System Common (0xF0-0xF7) end running status; their data bytes are
        // then skipped below for want of one.
        status_ = byte < 0xF0 ? byte : std::uint8_t{0};
        have_first_ = false;
        return std::nullopt;
    }
    if (status_ == 0) {
        return std::nullopt;
    }
    const auto kind = static_cast<std::uint8_t>(status_ & 0xF0);
    if (kind == 0xC0 || kind == 0xD0) {
        return std::nullopt;  // Program Change and Channel Pressure carry one data byte
    }
    if (!have_first_) {
        first_ = byte;
        have_first_ = true;
        return std::nullopt;
    }
    have_first_ = false;
    if (kind != 0xB0) {
        return std::nullopt;
    }
    return ControlChange{
        .channel = static_cast<std::uint8_t>(status_ & 0x0F), .controller = first_, .value = byte};
}

namespace {

// 0 to 1 with the MIDI centre (64, or 8192 in 14 bits) at exactly 0.5. The range is uneven about
// its centre, so each half has a scale of its own: without that, a centred control would put an
// object slightly to one side and full scale would stop short of the wall.
double unit_value(int value, int centre, int top) {
    return value <= centre ? 0.5 * static_cast<double>(value) / static_cast<double>(centre)
                           : 0.5 + 0.5 * static_cast<double>(value - centre) /
                                       static_cast<double>(top - centre);
}

}  // namespace

MidiPositionMap::MidiPositionMap(std::vector<Position> initial)
    : initial_(std::move(initial)), objects_(initial_.size()) {
    for (std::size_t i = 0; i < initial_.size(); ++i) {
        objects_[i].position = initial_[i];
    }
}

std::optional<SceneOscUpdate> MidiPositionMap::apply(const ControlChange& change) {
    if (change.channel >= objects_.size()) {
        return std::nullopt;
    }
    auto& object = objects_[change.channel];
    if (change.controller == kMidiRelease) {
        object = Object{.position = initial_[change.channel]};
        return SceneOscUpdate{.object = change.channel, .release = true};
    }
    SceneOscUpdate update{.object = change.channel, .position = object.position};
    if (change.controller == kMidiGain) {
        update.gain = static_cast<double>(change.value) / 127.0;
        return update;
    }
    const bool lsb = change.controller >= kMidiX + kMidiLsbOffset;
    const int index = change.controller - kMidiX - (lsb ? kMidiLsbOffset : 0);
    if (index < 0 || index >= 4) {
        return std::nullopt;
    }
    auto& axis = object.axes[static_cast<std::size_t>(index)];
    if (lsb) {
        axis.lsb = change.value;
        axis.fine = true;
    } else {
        // MIDI 1.0: a new most significant half resets the least significant one to zero.
        axis.msb = change.value;
        axis.lsb = 0;
    }
    const int fine_value = axis.msb * 128 + axis.lsb;
    if (index == 3) {
        update.lfe_send = axis.fine ? fine_value / 16383.0 : axis.msb / 127.0;
        return update;
    }
    const double unit =
        axis.fine ? unit_value(fine_value, 8192, 16383) : unit_value(axis.msb, 64, 127);
    switch (index) {
        case 0:
            object.position.x = unit;
            break;
        case 1:
            object.position.y = unit;
            break;
        default:
            object.position.z = 2.0 * unit - 1.0;
            break;
    }
    update.position = object.position;
    return update;
}

GamepadPositionMap::GamepadPositionMap(std::vector<Position> initial)
    : initial_(std::move(initial)), positions_(initial_) {}

std::optional<SceneOscUpdate> GamepadPositionMap::step(const GamepadState& state, double seconds) {
    if (positions_.empty()) {
        return std::nullopt;
    }
    const std::size_t count = positions_.size();
    const std::size_t forward = (state.next - last_.next) % count;
    const std::size_t back = (state.previous - last_.previous) % count;
    selected_ = (selected_ + forward + count - back) % count;
    const bool release = state.release != last_.release;
    last_ = state;

    if (release) {
        positions_[selected_] = initial_[selected_];
        return SceneOscUpdate{.object = selected_, .release = true};
    }
    // Speed rises from nothing at the edge of the dead zone, so an object does not jump as the
    // stick leaves it.
    const auto speed = [](double axis) {
        const double magnitude = std::min(std::abs(axis), 1.0);
        return magnitude <= kDeadZone
                   ? 0.0
                   : std::copysign((magnitude - kDeadZone) / (1.0 - kDeadZone), axis);
    };
    const double step = seconds / kCrossingSeconds;
    auto& position = positions_[selected_];
    const Position before = position;
    // y runs from the front of the room to the back, so pushing the stick up is a smaller y; z runs
    // over a range twice as long as the other two.
    position.x = std::clamp(position.x + speed(state.left_x) * step, 0.0, 1.0);
    position.y = std::clamp(position.y - speed(state.left_y) * step, 0.0, 1.0);
    position.z = std::clamp(position.z + 2.0 * speed(state.right_y) * step, -1.0, 1.0);
    if (position.x == before.x && position.y == before.y && position.z == before.z) {
        return std::nullopt;
    }
    return SceneOscUpdate{.object = selected_, .position = position};
}

}  // namespace iclforge::audio::control
