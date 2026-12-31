#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/render/layout.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sink/frame_device.hpp"
#include "iclforge/sink/scheduled_sink.hpp"

// The scheduler that plays each burst when the server said, on a device that is a model and a clock
// that is a variable.

namespace {

namespace sink = iclforge::sink;
using iclforge::render::OutputLayout;

constexpr std::uint32_t kRate = 48000;
constexpr std::uint16_t kChannels = 2;

// A device that keeps what it was given and plays it at the time the test sets.
class ModelDevice final : public sink::FrameDevice {
   public:
    bool open(std::uint32_t /*sample_rate*/, const OutputLayout& /*layout*/) override {
        ++opens;
        is_open = !refuse;
        return is_open;
    }
    void close() override { is_open = false; }
    bool submit(std::span<const float> interleaved) override {
        if (full) {
            return false;
        }
        frames += interleaved.size() / kChannels;
        last = interleaved.back();
        for (std::size_t at = kChannels; at < interleaved.size(); at += kChannels) {
            step = std::max(step, std::fabs(interleaved[at] - interleaved[at - kChannels]));
        }
        for (const float sample : interleaved) {
            if (sample == 0.0F) {
                ++zero_samples;
            }
        }
        return true;
    }
    [[nodiscard]] std::uint64_t pending_frames() const override {
        return frames > played ? frames - played : 0;
    }
    void flush() override {
        played = frames;
        ++flushes;
    }
    [[nodiscard]] std::uint64_t underruns() const override { return 0; }
    [[nodiscard]] bool running() const override { return is_open; }

    bool is_open = false;
    bool full = false;
    bool refuse = false;
    // The last sample taken, and the largest step between two frames of one submission.
    float last = 0.0F;
    float step = 0.0F;
    int opens = 0;
    int flushes = 0;
    std::uint64_t frames = 0;
    std::uint64_t played = 0;
    std::uint64_t zero_samples = 0;
};

struct Rig {
    Rig() {
        auto owned = std::make_unique<ModelDevice>();
        device = owned.get();
        sink::ScheduledPcmSink::Options options;
        options.thread = false;
        options.settle_bursts = 1;
        options.hold = &hold;
        sink = std::make_unique<sink::ScheduledPcmSink>(
            std::move(owned), [this] { return now_us; }, options);
        REQUIRE(sink->open(kRate, kChannels));
    }

    // One burst of 1536 frames of 0.5, due at `due_us`.
    void burst(std::int64_t due_us, std::uint64_t first_frame) {
        sink->burst(due_us, first_frame, 1536);
        sink->write(std::vector<float>(1536 * kChannels, 0.5F));
    }
    // The device plays what it holds until now, as a clock would.
    void advance(std::int64_t to_us) {
        owed += static_cast<double>(to_us - now_us) * skew * kRate / 1'000'000.0;
        const auto whole = static_cast<std::uint64_t>(owed);
        owed -= static_cast<double>(whole);
        device->played = std::min(device->frames, device->played + whole);
        now_us = to_us;
    }

    // The device's clock against the sink's: below 1 it is slow, as a sound card's crystal can be.
    double skew = 1.0;
    double owed = 0.0;
    std::int64_t now_us = 1'000'000;
    iclforge::sendspin::pairing_flow::OutputHold hold;
    ModelDevice* device = nullptr;
    std::unique_ptr<sink::ScheduledPcmSink> sink;
};

}  // namespace

TEST_CASE("scheduled sink: nothing reaches the device before its horizon", "[sink][play]") {
    Rig rig;
    rig.burst(rig.now_us + 1'000'000, 0);
    CHECK_FALSE(rig.sink->pump());
    CHECK(rig.device->frames == 0);
    CHECK(rig.sink->stats().pending_frames == 1536);
    rig.advance(rig.now_us + 900'000);
    CHECK(rig.sink->pump());
    CHECK(rig.sink->idle());
}

TEST_CASE("scheduled sink: a stream is silent, in its own time, while the outputs are held for pairing",
          "[sink][play]") {
    Rig rig;
    iclforge::sendspin::pairing_flow::ClientPairingState pairing;
    pairing.hold = &rig.hold;
    pairing.open_window(rig.now_us);
    const std::int64_t due = rig.now_us;
    rig.burst(due, 0);
    CHECK(rig.sink->pump());
    CHECK(rig.device->frames == 1536);
    CHECK(rig.device->zero_samples == 1536 * kChannels);

    pairing.close_window();
    rig.burst(due + 32'000, 1536);
    CHECK(rig.sink->pump());
    CHECK(rig.device->frames == 2 * 1536);
    CHECK(rig.device->zero_samples == 1536 * kChannels);
    CHECK(rig.sink->stats().corrected == 0);
    CHECK(rig.sink->stats().silence_frames == 0);
}

TEST_CASE("scheduled sink: the first burst is placed by silence and later bursts need none",
          "[sink][play]") {
    Rig rig;
    const std::int64_t due = rig.now_us + 20'000;
    rig.burst(due, 0);
    rig.burst(due + 32'000, 1536);
    rig.burst(due + 64'000, 3072);
    CHECK(rig.sink->pump());
    const sink::PlayStats stats = rig.sink->stats();
    CHECK(stats.measured == 3);
    CHECK(stats.corrected == 0);
    CHECK(stats.silence_frames == 20 * kRate / 1000);
    CHECK(stats.dropped_frames == 0);
    CHECK(stats.worst_sync_error_us == 0);
    CHECK(rig.device->frames == (20 * kRate / 1000) + (3 * 1536));
    CHECK(rig.device->zero_samples == static_cast<std::uint64_t>(stats.silence_frames) * kChannels);
}

TEST_CASE("scheduled sink: a burst that is late is trimmed to its time and counted",
          "[sink][play]") {
    Rig rig;
    const std::int64_t due = rig.now_us + 50'000;
    rig.burst(due, 0);
    REQUIRE(rig.sink->pump());
    // The second burst is sent for 32 ms after the first, but arrives 28 ms after it should have
    // been playing: the device holds nothing, so it would be heard at "now".
    rig.advance(due + 60'000);
    rig.burst(due + 32'000, 1536);
    REQUIRE(rig.sink->pump());
    const sink::PlayStats stats = rig.sink->stats();
    CHECK(stats.corrected == 1);
    CHECK(stats.dropped_frames > 0);
    CHECK(stats.sync_error_us > 25'000);
}

TEST_CASE("scheduled sink: clear drops what is waiting and flushes the device", "[sink][play]") {
    Rig rig;
    rig.burst(rig.now_us + 80'000, 0);
    REQUIRE(rig.sink->pump());
    rig.burst(rig.now_us + 5'000'000, 1536);
    rig.sink->clear(3072);
    CHECK(rig.device->flushes == 1);
    CHECK(rig.sink->idle());
    // The stream carries on from the next burst, placed afresh.
    rig.burst(rig.now_us + 100'000, 3072);
    CHECK(rig.sink->pump());
    CHECK(rig.sink->stats().corrected == 0);
}

TEST_CASE("scheduled sink: clear from a time keeps what plays before it", "[sink][play]") {
    Rig rig;
    const std::int64_t due = rig.now_us + 1'000'000;
    rig.burst(due, 0);
    rig.burst(due + 32'000, 1536);
    rig.burst(due + 64'000, 3072);

    SECTION("a time inside the second burst") {
        rig.sink->clear_from(due + 48'000);
        CHECK(rig.sink->stats().pending_frames == 1536 + 768);
        CHECK(rig.device->flushes == 0);
        // The next burst follows on from what is kept, under the stream's own count of frames.
        rig.burst(due + 48'000, 3 * 1536);
        rig.advance(due - 20'000);
        CHECK(rig.sink->pump());
        const sink::PlayStats stats = rig.sink->stats();
        CHECK(stats.corrected == 0);
        CHECK(stats.dropped_frames == 0);
        CHECK(rig.device->frames ==
              static_cast<std::uint64_t>(stats.silence_frames) + (2 * 1536) + 768);
    }
    SECTION("a time before everything waiting") {
        rig.sink->clear_from(due - 1);
        CHECK(rig.sink->stats().pending_frames == 0);
    }
    SECTION("a time after everything waiting") {
        rig.sink->clear_from(due + 96'000);
        CHECK(rig.sink->stats().pending_frames == 3 * 1536);
    }
}

namespace {

// A device with a delay of its own after its queue, as a television's output or a Bluetooth one
// has: that stage always holds `delay` frames, and takes silence where the queue is short.
class DelayedDevice final : public sink::FrameDevice {
   public:
    explicit DelayedDevice(std::uint64_t delay) : delay_(delay) {}

    bool open(std::uint32_t /*sample_rate*/, const OutputLayout& /*layout*/) override {
        queue_.clear();
        is_open_ = true;
        return true;
    }
    void close() override { is_open_ = false; }
    bool submit(std::span<const float> interleaved) override {
        for (std::size_t at = 0; at < interleaved.size(); at += kChannels) {
            queue_.push_back(interleaved[at]);
        }
        return true;
    }
    [[nodiscard]] std::uint64_t pending_frames() const override { return queue_.size() + delay_; }
    [[nodiscard]] std::uint64_t delay_frames() const override { return delay_; }
    void flush() override { queue_.clear(); }
    [[nodiscard]] std::uint64_t underruns() const override { return underruns_; }
    [[nodiscard]] bool running() const override { return is_open_; }

    // One write of `frames` to the stage, which is what it has played since the one before.
    void render(std::uint64_t frames) {
        if (!is_open_) {
            return;
        }
        if (queue_.size() < frames) {
            ++underruns_;
        }
        for (std::uint64_t at = 0; at < frames; ++at) {
            heard.push_back(queue_.empty() ? 0.0F : queue_.front());
            if (!queue_.empty()) {
                queue_.pop_front();
            }
        }
    }

    // What the stage took, a sample for each frame.
    std::vector<float> heard;

   private:
    std::uint64_t delay_;
    std::deque<float> queue_;
    bool is_open_ = false;
    std::uint64_t underruns_ = 0;
};

}  // namespace

TEST_CASE("scheduled sink: a device with a long delay of its own is fed in time", "[sink][play]") {
    // In milliseconds. 200 is more than the horizon, and 120 leaves little of it for the queue.
    for (const std::uint64_t delay_ms : {0U, 20U, 120U, 200U, 400U}) {
        CAPTURE(delay_ms);
        auto owned = std::make_unique<DelayedDevice>(delay_ms * kRate / 1000);
        DelayedDevice* const device = owned.get();
        std::int64_t now_us = 1'000'000;
        sink::ScheduledPcmSink::Options options;
        options.thread = false;
        sink::ScheduledPcmSink scheduled(std::move(owned), [&now_us] { return now_us; }, options);
        REQUIRE(scheduled.open(kRate, kChannels));

        // Ten seconds of bursts of 32 ms, the server a second ahead, and a device that takes 10 ms
        // at a time.
        constexpr std::uint64_t kBursts = 312;
        const std::int64_t start = now_us + 1'000'000;
        std::uint64_t given = 0;
        std::size_t settled = 0;
        while (now_us < start + 9'000'000) {
            while (given < kBursts &&
                   start + (static_cast<std::int64_t>(given) * 32'000) - now_us <= 1'000'000) {
                scheduled.burst(start + (static_cast<std::int64_t>(given) * 32'000), given * 1536,
                                1536);
                scheduled.write(std::vector<float>(1536 * kChannels, 0.5F));
                ++given;
            }
            (void)scheduled.pump();
            now_us += 5'000;
            if (now_us % 10'000 == 0) {
                device->render(480);
            }
            if (settled == 0 && now_us >= start + 1'000'000) {
                settled = device->heard.size();
            }
        }
        const sink::PlayStats stats = scheduled.stats();
        CHECK(stats.measured > 250);
        CHECK(stats.corrected == 0);
        CHECK(std::llabs(stats.worst_sync_error_us) <= 25'000);
        // From a second into the stream on, every frame that is heard is the stream's.
        CHECK(std::count(device->heard.begin() + static_cast<std::ptrdiff_t>(settled),
                         device->heard.end(), 0.0F) == 0);
    }
}

TEST_CASE("scheduled sink: the next stream is opened in time for the delay of the one before",
          "[sink][play]") {
    auto owned = std::make_unique<DelayedDevice>(300 * kRate / 1000);
    std::int64_t now_us = 1'000'000;
    sink::ScheduledPcmSink::Options options;
    options.thread = false;
    sink::ScheduledPcmSink scheduled(std::move(owned), [&now_us] { return now_us; }, options);
    const auto play = [&] {
        REQUIRE(scheduled.open(kRate, kChannels));
        const std::uint64_t before = scheduled.stats().dropped_frames;
        const std::int64_t due = now_us + 600'000;
        scheduled.burst(due, 0, 48'000);
        scheduled.write(std::vector<float>(std::size_t{48'000} * kChannels, 0.5F));
        for (; now_us < due; now_us += 5'000) {
            (void)scheduled.pump();
        }
        return scheduled.stats().dropped_frames - before;
    };
    // The first stream learns the delay: what is 150 ms late already is dropped.
    CHECK(play() == 150 * kRate / 1000);
    CHECK(play() == 0);
}

TEST_CASE("scheduled sink: a full device is waited on, not dropped", "[sink][play]") {
    Rig rig;
    rig.burst(rig.now_us + 20'000, 0);
    rig.device->full = true;
    CHECK_FALSE(rig.sink->pump());
    CHECK_FALSE(rig.sink->idle());
    rig.device->full = false;
    CHECK(rig.sink->pump());
    CHECK(rig.sink->idle());
}

TEST_CASE("scheduled sink: the null device refuses frames past its capacity and reports its queue",
          "[sink][play]") {
    sink::NullDevice device(4800);
    REQUIRE(device.open(kRate, OutputLayout::stereo()));
    CHECK(device.submit(std::vector<float>(4000 * kChannels, 0.0F)));
    CHECK_FALSE(device.submit(std::vector<float>(2000 * kChannels, 0.0F)));
    CHECK(device.pending_frames() <= 4000);
    device.flush();
    CHECK(device.pending_frames() == 0);
    CHECK(device.underruns() == 0);
}

TEST_CASE("scheduled sink: a stream that ended lets the device go once it has played out",
          "[sink][play]") {
    Rig rig;
    rig.burst(rig.now_us + 20'000, 0);
    REQUIRE(rig.sink->pump());
    rig.sink->close();
    rig.sink->pump();
    CHECK(rig.device->is_open);  // the last frames are still queued in it
    rig.advance(rig.now_us + 200'000);
    rig.sink->pump();
    CHECK_FALSE(rig.device->is_open);
}

TEST_CASE("scheduled sink: a device clock that runs slow is followed, not left to drift",
          "[sink][play]") {
    // 300 ppm slow: over two minutes the queue grows by 36 ms, more than the coarse correction's
    // tolerance, and the drift must be taken up in small steps well before that.
    Rig rig;
    rig.skew = 1.0 - 300e-6;
    const std::int64_t first = rig.now_us + 20'000;
    const std::int64_t end = first + 120'000'000;
    std::uint64_t next = 0;
    while (rig.now_us < end) {
        while (first + static_cast<std::int64_t>(next) * 32'000 - rig.now_us < 500'000) {
            rig.burst(first + static_cast<std::int64_t>(next) * 32'000, next * 1536);
            ++next;
        }
        rig.advance(rig.now_us + 4'000);
        rig.sink->pump();
    }
    const sink::PlayStats stats = rig.sink->stats();
    CHECK(stats.measured > 3000);
    CHECK(std::llabs(stats.worst_sync_error_us) < 8'000);
    CHECK(stats.trimmed_frames > 0);
}

TEST_CASE("scheduled sink: a volume is the specification's gain, reached by a ramp",
          "[sink][play]") {
    Rig rig;
    const std::int64_t due = rig.now_us + 20'000;
    rig.burst(due, 0);
    REQUIRE(rig.sink->pump());
    CHECK(rig.device->last == 0.5F);
    rig.device->step = 0.0F;

    rig.sink->set_volume(25, false);
    rig.burst(due + 32'000, 1536);
    REQUIRE(rig.sink->pump());
    // (25 / 100)^1.5 is an eighth.
    CHECK(std::fabs(rig.device->last - 0.0625F) < 1e-6F);
    // 20 ms from silence to full is 960 frames, so no step is more than a 960th of the sample.
    CHECK(rig.device->step > 0.0F);
    CHECK(rig.device->step < 0.5F / 900.0F);

    rig.sink->set_volume(25, true);
    rig.burst(due + 64'000, 3072);
    REQUIRE(rig.sink->pump());
    CHECK(rig.device->last == 0.0F);

    // The volume is kept under the mute.
    rig.sink->set_volume(25, false);
    rig.burst(due + 96'000, 4608);
    REQUIRE(rig.sink->pump());
    CHECK(std::fabs(rig.device->last - 0.0625F) < 1e-6F);
}

TEST_CASE("scheduled sink: a volume set before a stream is the stream's from its first frame",
          "[sink][play]") {
    Rig rig;
    rig.sink->set_volume(0, false);
    REQUIRE(rig.sink->open(kRate, kChannels));
    rig.burst(rig.now_us + 20'000, 0);
    REQUIRE(rig.sink->pump());
    CHECK(rig.device->zero_samples == rig.device->frames * kChannels);
}

TEST_CASE(
    "scheduled sink: a device that goes away is opened again and the stream takes up where it is",
    "[sink][play]") {
    Rig rig;
    const std::int64_t due = rig.now_us + 20'000;
    for (std::uint64_t burst = 0; burst < 100; ++burst) {
        rig.burst(due + static_cast<std::int64_t>(burst) * 32'000, burst * 1536);
    }
    REQUIRE(rig.sink->pump());
    REQUIRE(rig.device->opens == 1);

    rig.device->is_open = false;
    rig.device->refuse = true;
    rig.device->played = rig.device->frames;
    // Tried once a second, not at every step.
    for (int step = 0; step < 300; ++step) {
        rig.now_us += 4'000;
        rig.sink->pump();
    }
    CHECK(rig.device->opens == 2);

    rig.device->refuse = false;
    for (int step = 0; step < 250; ++step) {
        rig.advance(rig.now_us + 4'000);
        rig.sink->pump();
    }
    CHECK(rig.device->opens == 3);
    CHECK(rig.device->is_open);
    // What came due meanwhile was dropped, and the first burst played after was placed at its time.
    CHECK(rig.sink->stats().corrected == 0);
    CHECK(rig.sink->stats().pending_frames < 40 * 1536);
}

TEST_CASE("scheduled sink: a pause lets the device go, and what is due when it is over plays",
          "[sink][play]") {
    Rig rig;
    const std::int64_t due = rig.now_us + 20'000;
    for (std::uint64_t burst = 0; burst < 50; ++burst) {
        rig.burst(due + static_cast<std::int64_t>(burst) * 32'000, burst * 1536);
    }
    REQUIRE(rig.sink->pump());
    rig.sink->set_paused(true);
    CHECK_FALSE(rig.device->is_open);
    rig.now_us += 800'000;
    CHECK_FALSE(rig.sink->pump());
    CHECK_FALSE(rig.device->is_open);

    rig.device->played = rig.device->frames;
    rig.sink->set_paused(false);
    CHECK(rig.sink->pump());
    CHECK(rig.device->is_open);
    // 820 ms of 1600 have gone: 24 whole bursts or so are left to play.
    CHECK(rig.sink->stats().pending_frames <= 25 * 1536);
    CHECK(rig.sink->stats().corrected == 0);
}

TEST_CASE("scheduled sink: a stream of another width than the layout's is refused",
          "[sink][play]") {
    Rig rig;
    CHECK_FALSE(rig.sink->open(kRate, 6));
    CHECK(rig.sink->open(kRate, *OutputLayout::parse("5.1")));
}
