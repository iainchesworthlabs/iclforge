#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "iclforge/audio/device_watcher.hpp"

// How the ALSA backend hears that a sound card arrived or left.
//
// libasound has no event for that. The kernel does say so, by making and
// removing the card's nodes in /dev/snd, and inotify reports a directory's
// changes with no library beyond libc - which is why this is not a udev
// listener. Which devices changed is then a question for the same card walk
// the enumerations do: list again, and compare with the list from before.
//
// What it cannot hear is a display or a receiver being plugged into an HDMI
// output: the card and its nodes stay where they are. RenderDeviceWatch's
// timer covers that.
//
// Nothing here includes <alsa/asoundlib.h>. The directory and the list are
// arguments, so the whole of it is tested on a machine with no sound card
// (libs/audio/tests/backend/alsa/test_alsa_device_events.cpp).

namespace iclforge::inline v1::alsa {

// The device ids enumerate_render_devices() and enumerate_devices() report.
struct DeviceSet {
    std::vector<std::string> render;
    std::vector<std::string> capture;
    std::string default_render;  // empty when there is no render device

    friend bool operator==(const DeviceSet&, const DeviceSet&) = default;
};

// The events that lead from one list to the next: departures, then arrivals,
// then a default that moved, so that a receiver never hears of a default it
// has not been told about.
[[nodiscard]] inline std::vector<audio::DeviceChangeEvent> device_changes(const DeviceSet& before,
                                                                          const DeviceSet& after) {
    std::vector<audio::DeviceChangeEvent> events;
    const auto missing = [&events](const std::vector<std::string>& from,
                                   const std::vector<std::string>& in, audio::DeviceChange change) {
        for (const auto& id : from) {
            if (!std::ranges::contains(in, id)) {
                events.push_back({.change = change, .device_id = id});
            }
        }
    };
    missing(before.render, after.render, audio::DeviceChange::kRemoved);
    missing(before.capture, after.capture, audio::DeviceChange::kRemoved);
    missing(after.render, before.render, audio::DeviceChange::kAdded);
    missing(after.capture, before.capture, audio::DeviceChange::kAdded);
    if (before.default_render != after.default_render) {
        events.push_back({.change = audio::DeviceChange::kDefaultRenderChanged,
                          .device_id = after.default_render});
    }
    return events;
}

class DeviceEvents {
   public:
    using List = std::function<DeviceSet()>;
    using Deliver = std::function<void(const audio::DeviceChangeEvent&)>;

    DeviceEvents() = default;
    ~DeviceEvents() { stop(); }
    DeviceEvents(const DeviceEvents&) = delete;
    DeviceEvents& operator=(const DeviceEvents&) = delete;

    // Watches `directory`, which need not exist yet but whose parent must.
    // `list` is called here once, then on the watching thread after each
    // change; `deliver` is called on that thread. False when the kernel
    // refuses the watch.
    [[nodiscard]] bool start(const std::filesystem::path& directory, List list, Deliver deliver);

    // Returns once no call to `deliver` can be in flight. Safe when not
    // running.
    void stop();

   private:
    class Descriptor {
       public:
        Descriptor() = default;
        explicit Descriptor(int fd) : fd_(fd) {}
        ~Descriptor() { reset(); }
        Descriptor(const Descriptor&) = delete;
        Descriptor& operator=(const Descriptor&) = delete;
        Descriptor& operator=(Descriptor&& other) noexcept {
            if (this != &other) {
                reset();
                fd_ = std::exchange(other.fd_, -1);
            }
            return *this;
        }
        void reset();
        [[nodiscard]] int get() const { return fd_; }

       private:
        int fd_ = -1;
    };

    void watch_directory();
    // Reads what inotify has queued. True when any of it concerns a sound
    // device.
    [[nodiscard]] bool drain();
    void run();

    std::filesystem::path directory_;
    List list_;
    Deliver deliver_;
    DeviceSet known_;
    Descriptor notify_;
    Descriptor wake_;
    int parent_watch_ = -1;
    std::thread thread_;
};

}  // namespace iclforge::alsa
