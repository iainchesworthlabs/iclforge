#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#include <unistd.h>

#include "device_events.hpp"

// The ALSA backend's device events, with a temporary directory standing in
// for /dev/snd and a list of the test's own for the card walk: the kernel's
// inotify is real, and no sound card is needed. test_audio_backend.cpp starts
// the watcher over the real directory.

using iclforge::alsa::device_changes;
using iclforge::alsa::DeviceEvents;
using iclforge::alsa::DeviceSet;
using iclforge::audio::DeviceChange;
using iclforge::audio::DeviceChangeEvent;

namespace {

using namespace std::chrono_literals;

// A directory of its own for one case, removed with it.
class TemporaryDevices {
   public:
    TemporaryDevices() {
        static int count = 0;
        root_ = std::filesystem::temp_directory_path() /
                ("iclforge-device-events-" + std::to_string(::getpid()) + "-" +
                 std::to_string(count++));
        std::filesystem::create_directories(root_);
    }
    ~TemporaryDevices() {
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
    }
    TemporaryDevices(const TemporaryDevices&) = delete;
    TemporaryDevices& operator=(const TemporaryDevices&) = delete;

    [[nodiscard]] std::filesystem::path sound() const { return root_ / "snd"; }
    void make_directory() const { std::filesystem::create_directory(sound()); }
    void add_node(const std::string& name) const { std::ofstream{sound() / name}.put('x'); }
    void remove_node(const std::string& name) const { std::filesystem::remove(sound() / name); }
    void add_beside(const std::string& name) const { std::ofstream{root_ / name}.put('x'); }

   private:
    std::filesystem::path root_;
};

// What the card walk would find, and what the watcher said.
class Machine {
   public:
    void set(DeviceSet devices) {
        const std::lock_guard lock(mutex_);
        devices_ = std::move(devices);
    }
    [[nodiscard]] DeviceEvents::List list() {
        return [this] {
            const std::lock_guard lock(mutex_);
            ++lists_;
            changed_.notify_all();
            return devices_;
        };
    }
    [[nodiscard]] DeviceEvents::Deliver deliver() {
        return [this](const DeviceChangeEvent& event) {
            const std::lock_guard lock(mutex_);
            events_.push_back(event);
            changed_.notify_all();
        };
    }
    [[nodiscard]] bool wait_for_events(std::size_t count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 10s, [&] { return events_.size() >= count; });
    }
    [[nodiscard]] bool wait_for_lists(int count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 10s, [&] { return lists_ >= count; });
    }
    [[nodiscard]] std::vector<DeviceChangeEvent> events() {
        const std::lock_guard lock(mutex_);
        return events_;
    }
    [[nodiscard]] int lists() {
        const std::lock_guard lock(mutex_);
        return lists_;
    }

   private:
    std::mutex mutex_;
    std::condition_variable changed_;
    DeviceSet devices_;
    std::vector<DeviceChangeEvent> events_;
    int lists_ = 0;
};

const DeviceSet kDac{
    .render = {"plughw:CARD=DAC,DEV=0"}, .capture = {}, .default_render = "plughw:CARD=DAC,DEV=0"};

}  // namespace

TEST_CASE("alsa device events: two equal lists have no change between them",
          "[audio-backend][alsa]") {
    CHECK(device_changes({}, {}).empty());
    CHECK(device_changes(kDac, kDac).empty());
}

TEST_CASE("alsa device events: departures, then arrivals, then the default",
          "[audio-backend][alsa]") {
    const DeviceSet before{.render = {"hdmi:CARD=PCH,DEV=0", "plughw:CARD=PCH,DEV=0"},
                           .capture = {"hw:CARD=PCH,DEV=0"},
                           .default_render = "hdmi:CARD=PCH,DEV=0"};
    const DeviceSet after{.render = {"plughw:CARD=PCH,DEV=0", "plughw:CARD=USB,DEV=0"},
                          .capture = {"hw:CARD=USB,DEV=0"},
                          .default_render = "plughw:CARD=PCH,DEV=0"};
    const auto events = device_changes(before, after);
    REQUIRE(events.size() == 5);
    CHECK(events[0].change == DeviceChange::kRemoved);
    CHECK(events[0].device_id == "hdmi:CARD=PCH,DEV=0");
    CHECK(events[1].change == DeviceChange::kRemoved);
    CHECK(events[1].device_id == "hw:CARD=PCH,DEV=0");
    CHECK(events[2].change == DeviceChange::kAdded);
    CHECK(events[2].device_id == "plughw:CARD=USB,DEV=0");
    CHECK(events[3].change == DeviceChange::kAdded);
    CHECK(events[3].device_id == "hw:CARD=USB,DEV=0");
    CHECK(events[4].change == DeviceChange::kDefaultRenderChanged);
    CHECK(events[4].device_id == "plughw:CARD=PCH,DEV=0");
}

TEST_CASE("alsa device events: the last device leaving reports an empty default",
          "[audio-backend][alsa]") {
    const auto events = device_changes(kDac, {});
    REQUIRE(events.size() == 2);
    CHECK(events[1].change == DeviceChange::kDefaultRenderChanged);
    CHECK(events[1].device_id.empty());
}

TEST_CASE("alsa device events: a card's nodes arriving and leaving are reported",
          "[audio-backend][alsa][concurrency]") {
    const TemporaryDevices devices;
    devices.make_directory();
    Machine machine;
    DeviceEvents events;
    REQUIRE(events.start(devices.sound(), machine.list(), machine.deliver()));

    machine.set(kDac);
    devices.add_node("controlC1");
    devices.add_node("pcmC1D0p");
    REQUIRE(machine.wait_for_events(2));
    CHECK(machine.events()[0].change == DeviceChange::kAdded);
    CHECK(machine.events()[0].device_id == "plughw:CARD=DAC,DEV=0");
    CHECK(machine.events()[1].change == DeviceChange::kDefaultRenderChanged);

    machine.set({});
    devices.remove_node("pcmC1D0p");
    devices.remove_node("controlC1");
    REQUIRE(machine.wait_for_events(4));
    CHECK(machine.events()[2].change == DeviceChange::kRemoved);
    CHECK(machine.events()[2].device_id == "plughw:CARD=DAC,DEV=0");
    events.stop();
    CHECK(machine.events().size() == 4);
}

TEST_CASE("alsa device events: a node that becomes readable later is a change",
          "[audio-backend][alsa][concurrency]") {
    // udev makes the node first and gives the user access to it second. The
    // card cannot be opened in between, so the first list is still empty.
    const TemporaryDevices devices;
    devices.make_directory();
    Machine machine;
    DeviceEvents events;
    REQUIRE(events.start(devices.sound(), machine.list(), machine.deliver()));
    devices.add_node("controlC1");
    REQUIRE(machine.wait_for_lists(2));
    CHECK(machine.events().empty());

    machine.set(kDac);
    std::filesystem::permissions(devices.sound() / "controlC1", std::filesystem::perms::owner_read);
    REQUIRE(machine.wait_for_events(2));
    CHECK(machine.events()[0].change == DeviceChange::kAdded);
}

TEST_CASE("alsa device events: the first card on a machine brings the directory with it",
          "[audio-backend][alsa][concurrency]") {
    const TemporaryDevices devices;
    Machine machine;
    DeviceEvents events;
    REQUIRE(events.start(devices.sound(), machine.list(), machine.deliver()));

    // Something else in the parent directory is not a sound device.
    devices.add_beside("ttyUSB0");

    machine.set(kDac);
    devices.make_directory();
    REQUIRE(machine.wait_for_events(2));

    // The new directory is itself watched, and again after it has gone and
    // come back.
    machine.set({});
    std::filesystem::remove_all(devices.sound());
    REQUIRE(machine.wait_for_events(4));
    machine.set(kDac);
    devices.make_directory();
    REQUIRE(machine.wait_for_events(6));
    machine.set({});
    devices.add_node("controlC1");
    REQUIRE(machine.wait_for_events(8));
}

TEST_CASE("alsa device events: a file that is not a sound device causes no list",
          "[audio-backend][alsa][concurrency]") {
    const TemporaryDevices devices;
    devices.make_directory();
    Machine machine;
    DeviceEvents events;
    REQUIRE(events.start(devices.sound(), machine.list(), machine.deliver()));
    devices.add_beside("ttyUSB0");
    devices.add_node("controlC1");
    // The node's list is the second; had the first file caused one, there
    // would have been time for a third.
    REQUIRE(machine.wait_for_lists(2));
    events.stop();
    CHECK(machine.lists() == 2);
}

TEST_CASE("alsa device events: a parent directory that does not exist is refused",
          "[audio-backend][alsa]") {
    DeviceEvents events;
    CHECK_FALSE(events.start(
        "/nonexistent-iclforge/snd", [] { return DeviceSet{}; }, [](const DeviceChangeEvent&) {}));
    events.stop();
}
