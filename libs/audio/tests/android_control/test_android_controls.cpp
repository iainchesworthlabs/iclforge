#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "control_input.hpp"
#include "iclforge/audio/android_controls.hpp"
#include "iclforge/audio/live_positions.hpp"

// LivePositionSource with the devices an Android app passes to it. The implementation makes no
// system call, so this program compiles it in place of the host's own and runs on every host.

using Catch::Matchers::WithinAbs;
using iclforge::audio::ControlInput;
using iclforge::audio::LivePositionSource;
using iclforge::audio::PositionSourceError;
using iclforge::objects::oba::Position;
namespace android = iclforge::audio::android;
namespace control = iclforge::audio::control;

namespace {

constexpr std::array<Position, 2> kStart{{{.x = 0.1}, {.x = 0.9, .y = 0.5, .z = 0.0}}};

iclforge::objects::oba::SceneCursor cursor_at_start() {
    auto scene = iclforge::objects::oba::ObjectScene::create({
        {.name = "a", .automation = {{.time_s = 0.0, .position = kStart[0], .gain = 0.5}}},
        {.name = "b", .automation = {{.time_s = 0.0, .position = kStart[1], .gain = 0.6}}},
    });
    REQUIRE(scene.has_value());
    return iclforge::objects::oba::SceneCursor{std::move(*scene)};
}

bool wait_for(auto&& predicate) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!predicate()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

void midi(const std::string& id, std::initializer_list<int> values) {
    std::vector<std::uint8_t> bytes;
    for (const int value : values) {
        bytes.push_back(static_cast<std::uint8_t>(value));
    }
    android::receive_midi(id, bytes);
}

}  // namespace

TEST_CASE("the devices an app adds are the ones that are listed", "[audio][android_controls]") {
    CHECK(control::supported());
    CHECK(iclforge::audio::midi_inputs().empty());
    CHECK(iclforge::audio::game_controllers().empty());

    android::add_midi_input({.id = "keys", .name = "Keys"});
    android::add_midi_input({.id = "faders", .name = "Faders"});
    android::add_midi_input({.id = "keys", .name = "Keys, renamed"});
    android::add_game_controller({.id = "pad", .name = "Pad"});
    const auto inputs = iclforge::audio::midi_inputs();
    REQUIRE(inputs.size() == 2);
    CHECK(inputs[0].id == "keys");
    CHECK(inputs[0].name == "Keys, renamed");
    CHECK(inputs[1].id == "faders");
    REQUIRE(iclforge::audio::game_controllers().size() == 1);
    CHECK(iclforge::audio::game_controllers()[0].name == "Pad");

    android::remove_midi_input("keys");
    android::remove_midi_input("keys");
    android::remove_midi_input("pad");  // not a MIDI input
    CHECK(iclforge::audio::midi_inputs().size() == 1);
    CHECK(iclforge::audio::game_controllers().size() == 1);
    android::remove_midi_input("faders");
    android::remove_game_controller("pad");
    CHECK(iclforge::audio::midi_inputs().empty());
    CHECK(iclforge::audio::game_controllers().empty());
}

TEST_CASE("MIDI from an app moves an object, and does again after an unplug",
          "[audio][android_controls][midi][concurrency]") {
    const ControlInput input{.id = "midi", .name = "Faders"};
    LivePositionSource source{2};
    CHECK(source.start_midi(input.id, kStart).error() == PositionSourceError::kNoDevice);
    android::add_midi_input(input);
    midi(input.id, {0xB0, 16, 127});  // before anything has it open: dropped
    REQUIRE(source.start_midi(input.id, kStart).has_value());
    auto cursor = cursor_at_start();
    const auto reach = [&](std::size_t object, bool live) {
        return wait_for([&] {
            source.drain_into(cursor, 0.0);
            return cursor.is_live(object) == live;
        });
    };

    // One message in two calls.
    midi(input.id, {0xB1, 17});
    midi(input.id, {0});
    REQUIRE(reach(1, true));
    const auto placed = cursor.sample(0.0)[1];
    CHECK(placed.position.x == 0.9);
    CHECK(placed.position.y == 0.0);
    CHECK(placed.gain == 0.6);
    CHECK_FALSE(cursor.is_live(0));

    android::remove_midi_input(input.id);
    REQUIRE(wait_for([&] { return !source.stats().connected; }));
    source.drain_into(cursor, 0.0);
    CHECK(cursor.is_live(1));  // it stays where it was put
    android::add_midi_input(input);
    REQUIRE(wait_for([&] { return source.stats().connected; }));

    midi(input.id, {0xB1, 121, 0, 1, 64});
    REQUIRE(reach(1, false));
    const auto stats = source.stats();
    CHECK(stats.datagrams == 3);
    CHECK(stats.messages_dropped == 1);
    source.stop();
    android::remove_midi_input(input.id);
}

TEST_CASE("a game controller of an app moves the object its shoulder buttons choose",
          "[audio][android_controls][gamepad][concurrency]") {
    const ControlInput input{.id = "pad", .name = "Pad"};
    android::add_game_controller(input);
    android::press_button(input.id, android::ControllerButton::kRightShoulder);  // before the open
    LivePositionSource source{2};
    REQUIRE(source.start_game_controller(input.id, kStart).has_value());
    auto cursor = cursor_at_start();
    const auto position = [&](std::size_t object) { return cursor.sample(0.0)[object].position; };

    android::move_sticks(input.id, 0.0F, 0.0F, -1.0F);  // right stick up
    REQUIRE(wait_for([&] {
        source.drain_into(cursor, 0.0);
        return cursor.is_live(0) && position(0).z > 0.0;
    }));
    CHECK(position(0).x == kStart[0].x);
    CHECK(source.stats().selected_object == 0U);

    android::move_sticks(input.id, 0.0F, 0.0F, 0.0F);
    android::press_button(input.id, android::ControllerButton::kRightShoulder);
    REQUIRE(wait_for([&] { return source.stats().selected_object == 1U; }));
    // Left, and towards the player, which is the back of the room.
    android::move_sticks(input.id, -1.0F, 1.0F, 0.0F);
    REQUIRE(wait_for([&] {
        source.drain_into(cursor, 0.0);
        return cursor.is_live(1) && position(1).x < 0.9 && position(1).y > 0.5;
    }));
    CHECK_THAT(position(1).z, WithinAbs(0.0, 1e-9));
    android::move_sticks(input.id, 0.0F, 0.0F, 0.0F);

    android::press_button(input.id, android::ControllerButton::kRightFace);
    REQUIRE(wait_for([&] {
        source.drain_into(cursor, 0.0);
        return !cursor.is_live(1);
    }));
    CHECK(cursor.is_live(0));

    // It comes back with its press counts at nothing, and that is not a press.
    android::remove_game_controller(input.id);
    REQUIRE(wait_for([&] { return !source.stats().connected; }));
    android::add_game_controller(input);
    REQUIRE(wait_for([&] { return source.stats().connected; }));
    android::press_button(input.id, android::ControllerButton::kLeftShoulder);
    REQUIRE(wait_for([&] { return source.stats().selected_object == 0U; }));
    source.drain_into(cursor, 0.0);
    CHECK(cursor.is_live(0));
    source.stop();
    android::remove_game_controller(input.id);
}

TEST_CASE("one source at a time has a device of an app open", "[audio][android_controls]") {
    android::add_midi_input({.id = "midi", .name = "Faders"});
    LivePositionSource first{1};
    LivePositionSource second{1};
    REQUIRE(first.start_midi("midi", {}).has_value());
    CHECK(second.start_midi("midi", {}).error() == PositionSourceError::kDeviceFailed);
    first.stop();
    CHECK(second.start_midi("midi", {}).has_value());
    CHECK(second.start_game_controller("midi", {}).error() == PositionSourceError::kAlreadyRunning);
    second.stop();
    android::remove_midi_input("midi");
}

TEST_CASE("what a device of an app holds has a limit", "[audio][android_controls]") {
    android::add_midi_input({.id = "midi", .name = "Faders"});
    control::MidiDevice device;
    std::array<std::uint8_t, 8> out{};
    CHECK(device.read(out, 0).error() == PositionSourceError::kNoDevice);
    REQUIRE(device.open("midi").has_value());
    CHECK(device.read(out, 0) == std::size_t{0});

    const std::vector<std::uint8_t> much(4090, std::uint8_t{7});
    android::receive_midi("midi", much);
    midi("midi", {1, 2, 3, 4, 5, 6, 7, 8});  // two more than there is room for: none of it
    midi("midi", {1, 2, 3, 4, 5, 6});
    std::size_t total = 0;
    std::uint8_t last = 0;
    for (;;) {
        const auto got = device.read(out, 0);
        REQUIRE(got.has_value());
        if (*got == 0) {
            break;
        }
        total += *got;
        last = out[*got - 1];
    }
    CHECK(total == 4096);
    CHECK(last == 6);

    // What arrived before the device went is still read.
    midi("midi", {9});
    android::remove_midi_input("midi");
    CHECK(device.read(out, 0) == std::size_t{1});
    CHECK(device.read(out, 0).error() == PositionSourceError::kNoDevice);
}

TEST_CASE("the sticks of an app stay in their range, and its presses are counted",
          "[audio][android_controls]") {
    android::add_game_controller({.id = "pad", .name = "Pad"});
    control::GamepadDevice device;
    control::GamepadState state;
    CHECK(device.read(state, 0).error() == PositionSourceError::kNoDevice);
    REQUIRE(device.open("pad").has_value());
    android::move_sticks("pad", 5.0F, -5.0F, std::numeric_limits<float>::quiet_NaN());
    REQUIRE(device.read(state, 0).has_value());
    CHECK(state.left_x == 1.0);
    CHECK(state.left_y == 1.0);
    CHECK(state.right_y == 0.0);
    android::move_sticks("other", 0.0F, 0.0F, 0.0F);
    android::press_button("other", android::ControllerButton::kRightFace);
    REQUIRE(device.read(state, 0).has_value());
    CHECK(state.left_x == 1.0);
    CHECK(state.release == 0);
    // Each button has its own count, and presses between two reads add up.
    android::press_button("pad", android::ControllerButton::kLeftShoulder);
    android::press_button("pad", android::ControllerButton::kRightShoulder);
    android::press_button("pad", android::ControllerButton::kRightShoulder);
    android::press_button("pad", android::ControllerButton::kRightFace);
    android::press_button("pad", android::ControllerButton::kRightFace);
    android::press_button("pad", android::ControllerButton::kRightFace);
    REQUIRE(device.read(state, 0).has_value());
    CHECK(state.previous == 1);
    CHECK(state.next == 2);
    CHECK(state.release == 3);
    android::remove_game_controller("pad");
}
