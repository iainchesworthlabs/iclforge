#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "iclforge/audio/device_watcher.hpp"
#include "iclforge/audio/sink_capabilities.hpp"

// Says when this machine's outputs have changed, so that a receiver switched on or plugged in while
// Hearth runs is found without a person opening the output picker.
//
// Two sources, since no one of them is enough:
//   * the platform's own events (iclforge::audio::DeviceWatcher): an output added, removed or
//     changed, on Windows, PipeWire and macOS;
//   * the descriptors (read_sink_capabilities()) of the outputs asked for with watch(), read on a
//     timer. ALSA has no events, and there a receiver switched on behind an HDMI output changes
//     nothing but the output's descriptor. PipeWire's descriptor can follow its event.
//
// It opens no device. iclforge::audio::RenderDeviceWatch, which does the same job by enumerating on
// a timer, opens every output on ALSA each time, and an output opened by that at the moment the
// player wants it reads as busy. Enumerating is the caller's, once, when told of a change.

namespace iclforge::inline v1::hearth {

class OutputWatch {
public:
    using Descriptor = std::expected<audio::SinkAudioCapabilities, audio::EdidError>;

    struct Options {
        // How often the watched outputs' descriptors are read.
        std::chrono::milliseconds poll{std::chrono::seconds{2}};
        // How long the outputs must have been quiet before a change is reported: one receiver
        // switched on is several events, and its descriptor can come after its output.
        std::chrono::milliseconds settle{500};
    };

    // What it listens to, for a test: the machine's own by default.
    struct Sources {
        // Reads one output's descriptor; empty is audio::read_sink_capabilities().
        std::function<Descriptor(const std::string& id)> descriptor{};
        bool platform_events = true;
    };

    // `changed` is called on a thread of this class's own, with no lock held. It must not destroy
    // the watch.
    OutputWatch(Options options, Sources sources, std::function<void()> changed);
    ~OutputWatch();
    OutputWatch(const OutputWatch&) = delete;
    OutputWatch& operator=(const OutputWatch&) = delete;
    OutputWatch(OutputWatch&&) = delete;
    OutputWatch& operator=(OutputWatch&&) = delete;

    // The outputs whose descriptors are read, in place of those before. An output added here is
    // compared from its first reading on: adding one is not a change. `absent` is one of them that
    // the caller has found not to be there: a descriptor at its first reading is a change, since it
    // was plugged in between the two.
    void watch(std::vector<std::string> ids, std::string absent = {});

    // An output changed: what a platform event does.
    void notify();

private:
    void run();
    // Reads every watched output, and says whether any reading differs from the last.
    [[nodiscard]] bool read_descriptors();

    const Options options_;
    const std::function<Descriptor(const std::string&)> descriptor_;
    const std::function<void()> changed_;

    std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false;
    std::vector<std::string> ids_;
    std::string absent_;
    std::uint64_t events_ = 0;

    // The worker's own: the last reading of each output.
    std::map<std::string, Descriptor> read_;

    audio::DeviceWatcher watcher_;
    std::thread worker_;
};

}  // namespace iclforge::hearth
