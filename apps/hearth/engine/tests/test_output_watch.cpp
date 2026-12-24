#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <expected>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "output_watch.hpp"

// iclforge::hearth::OutputWatch over descriptors and events of the test's own.

namespace {

using iclforge::audio::EdidError;
using iclforge::audio::SinkAudioCapabilities;
using iclforge::hearth::OutputWatch;
using namespace std::chrono_literals;

class Outputs {
public:
    void set(const std::string& id, OutputWatch::Descriptor descriptor) {
        const std::scoped_lock lock(mutex_);
        outputs_.insert_or_assign(id, std::move(descriptor));
    }
    [[nodiscard]] OutputWatch::Sources sources() {
        return {.descriptor =
                    [this](const std::string& id) {
                        ++reads;
                        const std::scoped_lock lock(mutex_);
                        const auto found = outputs_.find(id);
                        return found == outputs_.end()
                                   ? OutputWatch::Descriptor{std::unexpected(EdidError::kDeviceNotFound)}
                                   : found->second;
                    },
                .platform_events = false};
    }
    std::atomic<int> reads = 0;

private:
    std::mutex mutex_;
    std::map<std::string, OutputWatch::Descriptor> outputs_;
};

template <typename Condition>
bool within(std::chrono::milliseconds limit, Condition condition) {
    const auto until = std::chrono::steady_clock::now() + limit;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > until) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

// Waits until the watch has read its outputs `more` times since now.
void let_it_read(const Outputs& outputs, int more) {
    const int from = outputs.reads;
    REQUIRE(within(10s, [&] { return outputs.reads >= from + more; }));
}

constexpr OutputWatch::Options kQuick{.poll = 2ms, .settle = 5ms};

}  // namespace

TEST_CASE("output watch: a receiver switched on behind an output is one change",
          "[hearth][output-watch][concurrency]") {
    Outputs outputs;
    outputs.set("hdmi", std::unexpected(EdidError::kNoEdid));
    outputs.set("speakers", std::unexpected(EdidError::kNoEdid));
    std::atomic<int> changes = 0;
    OutputWatch watch{kQuick, outputs.sources(), [&changes] { ++changes; }};
    watch.watch({"hdmi"});
    // Reading what is there is not a change, and nor is an output nobody asked about.
    let_it_read(outputs, 5);
    outputs.set("speakers", SinkAudioCapabilities{.pcm = true, .pcm_sample_rates_hz = {}});
    let_it_read(outputs, 5);
    CHECK(changes == 0);

    outputs.set("hdmi", SinkAudioCapabilities{.pcm = true, .ac3 = true, .eac3 = true, .pcm_sample_rates_hz = {}});
    REQUIRE(within(10s, [&] { return changes > 0; }));
    let_it_read(outputs, 10);
    CHECK(changes == 1);

    // Switched off again.
    outputs.set("hdmi", std::unexpected(EdidError::kNoEdid));
    REQUIRE(within(10s, [&] { return changes == 2; }));
    // An output added to the watch is not a change of it.
    watch.watch({"hdmi", "speakers"});
    let_it_read(outputs, 10);
    CHECK(changes == 2);
}

TEST_CASE("output watch: a receiver that arrives before its first reading is a change",
          "[hearth][output-watch][concurrency]") {
    Outputs outputs;
    outputs.set("hdmi", SinkAudioCapabilities{.pcm = true, .ac3 = true, .pcm_sample_rates_hz = {}});
    std::atomic<int> changes = 0;
    OutputWatch watch{kQuick, outputs.sources(), [&changes] { ++changes; }};
    // The caller did not find it when it listed the outputs, and it is there now.
    watch.watch({"hdmi"}, "hdmi");
    REQUIRE(within(10s, [&] { return changes > 0; }));
    // Said once, also to a caller that names it again.
    watch.watch({"hdmi"}, "hdmi");
    let_it_read(outputs, 10);
    CHECK(changes == 1);
}

TEST_CASE("output watch: a receiver that is still not there is not a change until it arrives",
          "[hearth][output-watch][concurrency]") {
    Outputs outputs;
    std::atomic<int> changes = 0;
    OutputWatch watch{kQuick, outputs.sources(), [&changes] { ++changes; }};
    watch.watch({"hdmi"}, "hdmi");
    let_it_read(outputs, 10);
    CHECK(changes == 0);
    outputs.set("hdmi", SinkAudioCapabilities{.pcm = true, .ac3 = true, .pcm_sample_rates_hz = {}});
    REQUIRE(within(10s, [&] { return changes > 0; }));
    let_it_read(outputs, 10);
    CHECK(changes == 1);
}

TEST_CASE("output watch: a burst of events is one change, once they stop",
          "[hearth][output-watch][concurrency]") {
    Outputs outputs;
    std::atomic<int> changes = 0;
    // No poll of its own within the test: what is reported is the events'.
    OutputWatch watch{{.poll = 60s, .settle = 200ms}, outputs.sources(), [&changes] { ++changes; }};
    for (int i = 0; i < 10; ++i) {
        watch.notify();
        std::this_thread::sleep_for(1ms);
    }
    CHECK(changes == 0);
    REQUIRE(within(10s, [&] { return changes > 0; }));
    std::this_thread::sleep_for(300ms);
    CHECK(changes == 1);
    watch.notify();
    REQUIRE(within(10s, [&] { return changes == 2; }));
}

TEST_CASE("output watch: it stops at once, whatever it waits for", "[hearth][output-watch][concurrency]") {
    Outputs outputs;
    std::atomic<int> changes = 0;
    const auto began = std::chrono::steady_clock::now();
    {
        OutputWatch watch{{.poll = 60s, .settle = 60s}, outputs.sources(), [&changes] { ++changes; }};
        watch.notify();
        std::this_thread::sleep_for(5ms);
    }
    CHECK(std::chrono::steady_clock::now() - began < 30s);
    CHECK(changes == 0);
}
