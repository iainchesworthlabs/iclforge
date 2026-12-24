#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstdint>
#include <initializer_list>
#include <tuple>
#include <vector>

#include "control_mapping.hpp"
#include "iclforge/audio/live_positions.hpp"

using Catch::Matchers::WithinAbs;
using iclforge::audio::ControlInput;
using iclforge::audio::find_control_input;
using namespace iclforge::audio::control;

namespace {

std::vector<ControlChange> parse(std::initializer_list<int> bytes) {
    MidiParser parser;
    std::vector<ControlChange> out;
    for (const int byte : bytes) {
        if (const auto change = parser.push(static_cast<std::uint8_t>(byte))) {
            out.push_back(*change);
        }
    }
    return out;
}

}  // namespace

TEST_CASE("control changes are read out of a MIDI stream", "[audio][live_positions][midi]") {
    SECTION("running status carries over") {
        const auto got = parse({0xB2, 16, 100, 17, 5});
        REQUIRE(got.size() == 2);
        CHECK(got[0].channel == 2);
        CHECK(got[0].controller == 16);
        CHECK(got[0].value == 100);
        CHECK(got[1].channel == 2);
        CHECK(got[1].controller == 17);
        CHECK(got[1].value == 5);
    }
    SECTION("a clock byte inside a message changes nothing") {
        const auto got = parse({0xB0, 0xF8, 16, 0xFE, 100});
        REQUIRE(got.size() == 1);
        CHECK(got[0].value == 100);
    }
    SECTION("System Exclusive ends running status, and its data is not a message") {
        CHECK(parse({0xB0, 16, 1, 0xF0, 16, 100, 17, 5, 0xF7, 18, 9}).size() == 1);
    }
    SECTION("notes, pitch bend and one-byte messages are passed over in step") {
        const auto got = parse({0x90, 16, 100, 0xC0, 16, 17, 0xE0, 16, 100, 0xB0, 18, 9});
        REQUIRE(got.size() == 1);
        CHECK(got[0].controller == 18);
    }
    SECTION("data before any status is skipped") {
        CHECK(parse({16, 100, 17}).empty());
    }
}

TEST_CASE("a control change moves one axis of its channel's object",
          "[audio][live_positions][midi]") {
    MidiPositionMap map{{{.x = 0.2, .y = 0.3, .z = 0.4}, {.x = 0.6, .y = 0.7, .z = -0.8}}};

    const auto x = map.apply({.channel = 1, .controller = kMidiX, .value = 127});
    REQUIRE(x.has_value());
    CHECK(x->object == 1);
    REQUIRE(x->position.has_value());
    CHECK(x->position->x == 1.0);
    CHECK(x->position->y == 0.7);  // from where the object started
    CHECK(x->position->z == -0.8);

    const auto z = map.apply({.channel = 1, .controller = kMidiZ, .value = 0});
    REQUIRE((z && z->position));
    CHECK(z->position->x == 1.0);  // as moved above
    CHECK(z->position->z == -1.0);

    // The MIDI centre is the middle of the room.
    CHECK(map.apply({.channel = 0, .controller = kMidiY, .value = 64})->position->y == 0.5);
    CHECK(map.apply({.channel = 0, .controller = kMidiZ, .value = 64})->position->z == 0.0);

    const auto gain = map.apply({.channel = 0, .controller = kMidiGain, .value = 127});
    REQUIRE(gain.has_value());
    CHECK(gain->gain == 1.0);
    CHECK_FALSE(gain->lfe_send.has_value());
    CHECK(gain->position.has_value());  // so it applies without waiting for a move
    CHECK(map.apply({.channel = 0, .controller = kMidiLfe, .value = 127})->lfe_send == 1.0);

    const auto release = map.apply({.channel = 1, .controller = kMidiRelease, .value = 0});
    REQUIRE(release.has_value());
    CHECK(release->release);
    // The next move starts from where the object started again, not from where it was let go.
    CHECK(map.apply({.channel = 1, .controller = kMidiY, .value = 0})->position->x == 0.6);

    CHECK_FALSE(map.apply({.channel = 2, .controller = kMidiX, .value = 1}).has_value());
    CHECK_FALSE(map.apply({.channel = 0, .controller = 1, .value = 1}).has_value());
    CHECK_FALSE(map.apply({.channel = 0, .controller = 20, .value = 1}).has_value());
    CHECK_FALSE(map.apply({.channel = 0, .controller = 52, .value = 1}).has_value());
}

TEST_CASE("a least significant half gives a 14-bit position", "[audio][live_positions][midi]") {
    MidiPositionMap map{{{.x = 0.5, .y = 0.5, .z = 0.0}}};
    const auto send = [&](std::uint8_t controller, std::uint8_t value) {
        return map.apply({.channel = 0, .controller = controller, .value = value})->position->x;
    };
    CHECK(send(kMidiX, 127) == 1.0);
    CHECK(send(kMidiX + kMidiLsbOffset, 127) == 1.0);
    CHECK(send(kMidiX, 64) == 0.5);
    CHECK_THAT(send(kMidiX + kMidiLsbOffset, 1), WithinAbs(0.5 + 0.5 / 8191.0, 1e-9));
    // A new most significant half clears the least significant one.
    CHECK_THAT(send(kMidiX, 32), WithinAbs(0.25, 1e-9));
}

TEST_CASE("the sticks move the chosen object at a speed", "[audio][live_positions][gamepad]") {
    GamepadPositionMap map{{{.x = 0.5, .y = 0.5, .z = 0.0}, {.x = 0.1, .y = 0.1, .z = 0.5}}};
    GamepadState state;

    CHECK_FALSE(map.step(state, 0.1).has_value());
    state.left_x = GamepadPositionMap::kDeadZone;  // rest, not a slow drift
    CHECK_FALSE(map.step(state, 0.1).has_value());

    state = {.left_x = 1.0, .left_y = 1.0, .right_y = 1.0};
    const auto moved = map.step(state, 0.2);
    REQUIRE((moved && moved->position));
    CHECK(moved->object == 0);
    CHECK_THAT(moved->position->x, WithinAbs(0.6, 1e-9));
    CHECK_THAT(moved->position->y, WithinAbs(0.4, 1e-9));  // up is toward the front
    CHECK_THAT(moved->position->z, WithinAbs(0.2, 1e-9));  // a range twice as long, in equal time

    // Against the walls it stops, and stops sending.
    for (int i = 0; i < 100; ++i) {
        std::ignore = map.step(state, 0.1);
    }
    CHECK_FALSE(map.step(state, 0.1).has_value());

    state = {.next = 1};
    CHECK_FALSE(map.step(state, 0.1).has_value());
    CHECK(map.selected() == 1);
    state.left_x = -1.0;
    CHECK(map.step(state, 10.0)->position->x == 0.0);
    state.left_x = 0.0;
    state.next = 2;
    std::ignore = map.step(state, 0.1);
    CHECK(map.selected() == 0);  // round again
    state.previous = 1;
    std::ignore = map.step(state, 0.1);
    CHECK(map.selected() == 1);

    state.release = 1;
    const auto released = map.step(state, 0.1);
    REQUIRE(released.has_value());
    CHECK(released->release);
    CHECK(released->object == 1);
    CHECK_FALSE(map.step(state, 0.1).has_value());  // once per press
    state.right_y = 1.0;
    CHECK_THAT(map.step(state, 0.1)->position->x, WithinAbs(0.1, 1e-9));
}

TEST_CASE("a device is found by its place, its id or part of its name", "[audio][live_positions]") {
    const std::vector<ControlInput> inputs{{.id = "winmm:1", .name = "Launch Control XL"},
                                           {.id = "winmm:2", .name = "nanoKONTROL2 MIDI 1"}};
    CHECK(find_control_input(inputs, "1")->id == "winmm:2");
    CHECK(find_control_input(inputs, "winmm:1")->id == "winmm:1");
    CHECK(find_control_input(inputs, "nanokontrol")->id == "winmm:2");
    CHECK(find_control_input(inputs, "/dev/snd/midiC3D0")->id == "/dev/snd/midiC3D0");
    CHECK_FALSE(find_control_input(inputs, "2").has_value());
    CHECK_FALSE(find_control_input(inputs, "fader").has_value());
    CHECK_FALSE(find_control_input(inputs, "").has_value());
}
