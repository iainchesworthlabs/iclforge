#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <linux/joystick.h>
#include <sys/stat.h>
#include <unistd.h>

#include "iclforge/audio/live_positions.hpp"

// LivePositionSource reading MIDI and joystick device nodes. A FIFO stands in for the node: it is a
// path that open(), poll() and read() treat as they treat the device, and closing its writing end
// is what an unplugged device looks like. It cannot answer the joystick ioctls, so the button and
// axis order here is the xpad driver's.

using Catch::Matchers::WithinAbs;
using iclforge::audio::LivePositionSource;
using iclforge::audio::PositionSourceError;
using iclforge::objects::oba::Position;

namespace {

class FakeNode {
   public:
    FakeNode()
        : path_((std::filesystem::temp_directory_path() /
                 ("iclforge-node-" + std::to_string(::getpid()) + "-" + std::to_string(++count_)))
                    .string()) {
        REQUIRE(::mkfifo(path_.c_str(), 0600) == 0);
    }
    ~FakeNode() {
        unplug();
        std::filesystem::remove(path_);
    }
    FakeNode(const FakeNode&) = delete;
    FakeNode& operator=(const FakeNode&) = delete;

    // Needs a reader, so call it after the source has started.
    bool plug() {
        fd_ = ::open(path_.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        return fd_ >= 0;
    }
    void unplug() {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }
    void midi(std::initializer_list<int> bytes) {
        std::vector<std::uint8_t> out;
        for (const int byte : bytes) {
            out.push_back(static_cast<std::uint8_t>(byte));
        }
        REQUIRE(::write(fd_, out.data(), out.size()) == static_cast<ssize_t>(out.size()));
    }
    void joystick(int type, int number, int value) {
        const js_event event{.time = 0,
                             .value = static_cast<__s16>(value),
                             .type = static_cast<__u8>(type),
                             .number = static_cast<__u8>(number)};
        REQUIRE(::write(fd_, &event, sizeof(event)) == static_cast<ssize_t>(sizeof(event)));
    }
    [[nodiscard]] const std::string& path() const { return path_; }

   private:
    static inline int count_ = 0;
    std::string path_;
    int fd_ = -1;
};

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

}  // namespace

TEST_CASE("a MIDI control change reaches the cursor, and so does the next after an unplug",
          "[audio][live_positions][midi][concurrency]") {
    FakeNode node;
    LivePositionSource source{2};
    REQUIRE(source.start_midi(node.path(), kStart).has_value());
    CHECK(source.start_midi(node.path(), kStart).error() == PositionSourceError::kAlreadyRunning);
    REQUIRE(node.plug());
    auto cursor = cursor_at_start();
    const auto reach = [&](std::size_t object, bool live) {
        return wait_for([&] {
            source.drain_into(cursor, 0.0);
            return cursor.is_live(object) == live;
        });
    };

    node.midi({0xB1, 17, 0});
    REQUIRE(reach(1, true));
    const auto placed = cursor.sample(0.0)[1];
    CHECK(placed.position.x == 0.9);
    CHECK(placed.position.y == 0.0);
    CHECK(placed.gain == 0.6);  // the session's own gain, untouched
    CHECK_FALSE(cursor.is_live(0));

    node.unplug();
    REQUIRE(wait_for([&] { return !source.stats().connected; }));
    source.drain_into(cursor, 0.0);
    CHECK(cursor.is_live(1));                        // it stays where it was put
    REQUIRE(wait_for([&] { return node.plug(); }));  // succeeds once the source reads again
    REQUIRE(wait_for([&] { return source.stats().connected; }));

    node.midi({0xB1, 121, 0, 1, 64});
    REQUIRE(reach(1, false));
    const auto stats = source.stats();
    CHECK(stats.datagrams == 3);
    CHECK(stats.messages_dropped == 1);  // controller 1 means nothing here
    CHECK(stats.updates_applied == 1);
    CHECK_FALSE(stats.selected_object.has_value());
}

TEST_CASE("a game controller moves the object its shoulder buttons choose",
          "[audio][live_positions][gamepad][concurrency]") {
    FakeNode node;
    LivePositionSource source{2};
    REQUIRE(source.start_game_controller(node.path(), kStart).has_value());
    REQUIRE(node.plug());
    auto cursor = cursor_at_start();

    // Held as the node opens: not a press.
    node.joystick(JS_EVENT_BUTTON | JS_EVENT_INIT, 5, 1);
    node.joystick(JS_EVENT_AXIS, 4, -32767);  // right stick up
    REQUIRE(wait_for([&] {
        source.drain_into(cursor, 0.0);
        return cursor.is_live(0) && cursor.sample(0.0)[0].position.z > 0.0;
    }));
    CHECK(cursor.sample(0.0)[0].position.x == kStart[0].x);
    CHECK(source.stats().selected_object == 0U);
    node.joystick(JS_EVENT_AXIS, 4, 0);

    // Pressed and let go between two reads still counts.
    node.joystick(JS_EVENT_BUTTON, 5, 1);
    node.joystick(JS_EVENT_BUTTON, 5, 0);
    REQUIRE(wait_for([&] { return source.stats().selected_object == 1U; }));
    node.joystick(JS_EVENT_AXIS, 0, -32767);  // left stick left
    REQUIRE(wait_for([&] {
        source.drain_into(cursor, 0.0);
        return cursor.is_live(1) && cursor.sample(0.0)[1].position.x < 0.9;
    }));
    CHECK_THAT(cursor.sample(0.0)[1].position.y, WithinAbs(0.5, 1e-9));
    node.joystick(JS_EVENT_AXIS, 0, 0);

    node.joystick(JS_EVENT_BUTTON, 1, 1);
    REQUIRE(wait_for([&] {
        source.drain_into(cursor, 0.0);
        return !cursor.is_live(1);
    }));
    CHECK(cursor.is_live(0));
}

TEST_CASE("a device that is not there is refused", "[audio][live_positions]") {
    LivePositionSource source{1};
    CHECK(source.start_midi("/dev/snd/midiC999D0", {}).error() == PositionSourceError::kNoDevice);
    CHECK(source.start_game_controller("/dev/input/js999", {}).error() ==
          PositionSourceError::kNoDevice);
    CHECK_FALSE(source.running());
}
