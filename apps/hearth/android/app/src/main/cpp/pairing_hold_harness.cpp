#include "pairing_hold_harness.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "iclforge/render/layout.hpp"
#include "iclforge/sendspin/chunks.hpp"
#include "iclforge/sendspin/codec.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/session_driver.hpp"
#include "iclforge/sink/frame_device.hpp"
#include "iclforge/sink/loopback_harness.hpp"
#include "iclforge/sink/passthrough.hpp"
#include "iclforge/sink/sink.hpp"
#include "native_sink.hpp"

namespace iclforge::inline v1::hearth_android::harness {

namespace {

namespace player = sendspin::player;
namespace messages = sendspin::messages;
using namespace std::chrono_literals;

constexpr std::int64_t kSampleRate = 48000;
constexpr std::int64_t kFramesPerBurst = 1536;
// How far ahead of its time each chunk is written.
constexpr std::int64_t kLeadUs = 2'000'000;
// How long each part of a stream lasts, and the most that is waited for a device to be handed
// something in it: an emulator can be far slower than a box.
constexpr std::int64_t kPartUs = 1'000'000;
constexpr std::int64_t kPartLimitUs = 15'000'000;
// How long after the window changes a device may still be handed what was made before it did.
constexpr auto kSettle = 300ms;

[[nodiscard]] std::int64_t now_us() {
    static const sendspin::SteadyClock clock;
    return clock.now_us();
}

enum class Part : std::uint8_t { kOpen, kClosed, kReopened, kNone };

struct Handed {
    std::uint64_t units = 0;
    std::uint64_t sound = 0;
};

// What the devices were handed in each part of a stream.
class Record {
   public:
    void enter(Part part) {
        const std::lock_guard lock(mutex_);
        part_ = part;
    }
    void add(std::uint64_t units, std::uint64_t sound) {
        const std::lock_guard lock(mutex_);
        if (part_ != Part::kNone) {
            Handed& handed = parts_.at(static_cast<std::size_t>(part_));
            handed.units += units;
            handed.sound += sound;
        }
    }
    [[nodiscard]] Handed of(Part part) const {
        const std::lock_guard lock(mutex_);
        return parts_.at(static_cast<std::size_t>(part));
    }

   private:
    mutable std::mutex mutex_;
    Part part_ = Part::kNone;
    std::array<Handed, 3> parts_{};
};

// The device that decoded sound plays to: it takes frames at the stream's rate.
class ModelDevice final : public sink::FrameDevice {
   public:
    explicit ModelDevice(std::shared_ptr<Record> record) : record_(std::move(record)) {}

    [[nodiscard]] bool open(std::uint32_t sample_rate,
                            const render::OutputLayout& layout) override {
        return device_.open(sample_rate, layout);
    }
    void close() override { device_.close(); }
    [[nodiscard]] bool submit(std::span<const float> interleaved) override {
        if (!device_.submit(interleaved)) {
            return false;
        }
        const auto sound = std::ranges::count_if(interleaved, [](float s) { return s != 0.0F; });
        record_->add(interleaved.size(), static_cast<std::uint64_t>(sound));
        return true;
    }
    [[nodiscard]] std::uint64_t pending_frames() const override { return device_.pending_frames(); }
    void flush() override { device_.flush(); }
    [[nodiscard]] std::uint64_t underruns() const override { return device_.underruns(); }
    [[nodiscard]] bool running() const override { return device_.running(); }

   private:
    std::shared_ptr<Record> record_;
    sink::NullDevice device_;
};

// The receiver: it takes bursts at the stream's rate, from the first one on. Its output calls it
// from one thread at a time, under the output's own lock.
class ModelLink final : public sink::BurstLink {
   public:
    explicit ModelLink(std::shared_ptr<Record> record) : record_(std::move(record)) {}

    [[nodiscard]] std::expected<void, std::string> open(const sink::LinkFormat& format) override {
        format_ = format;
        handed_ = 0;
        return {};
    }
    void close() override { format_.reset(); }
    [[nodiscard]] bool is_open() const override { return format_.has_value(); }
    [[nodiscard]] bool submit(std::span<const std::byte> burst) override {
        if (!format_ || handed_ - (played() / format_->frames_per_burst) >= kCapacity) {
            return false;
        }
        if (handed_++ == 0) {
            started_us_ = now_us();
        }
        record_->add(1, is_null(burst) ? 0 : 1);
        return true;
    }
    [[nodiscard]] std::optional<sink::LinkPosition> position() const override {
        if (!format_) {
            return std::nullopt;
        }
        const std::uint64_t taken = played();
        return sink::LinkPosition{.frames_played = taken,
                                  .frames_queued = (handed_ * format_->frames_per_burst) - taken};
    }
    void flush() override { handed_ = 0; }
    void pause(bool /*paused*/) override {}
    [[nodiscard]] std::uint64_t underruns() const override { return 0; }

   private:
    static constexpr std::uint64_t kCapacity = 16;

    // IEC 61937: the low five bits of Pc, the third word, are the data type, and 0 is a null burst.
    [[nodiscard]] static bool is_null(std::span<const std::byte> burst) {
        return burst.size() > 4 && (burst[4] & std::byte{0x1F}) == std::byte{0};
    }

    [[nodiscard]] std::uint64_t played() const {
        if (handed_ == 0) {
            return 0;
        }
        const auto since = static_cast<std::uint64_t>(now_us() - started_us_);
        return std::min(since * format_->sample_rate / 1'000'000,
                        handed_ * format_->frames_per_burst);
    }

    std::shared_ptr<Record> record_;
    std::optional<sink::LinkFormat> format_;
    std::uint64_t handed_ = 0;
    std::int64_t started_us_ = 0;
};

// Writes a stream's chunks, each kLeadUs before its time, until it is told to stop.
class Feeder {
   public:
    // `write` writes chunk `index`, which is due at `due_us`.
    Feeder(std::int64_t chunk_us, std::function<void(std::size_t index, std::int64_t due_us)> write)
        : first_due_us_(now_us() + kLeadUs), thread_([this, chunk_us, write = std::move(write)] {
              for (std::size_t index = 0; !stop_; ++index) {
                  const std::int64_t due =
                      first_due_us_ + (static_cast<std::int64_t>(index) * chunk_us);
                  while (!stop_ && due - now_us() > kLeadUs) {
                      std::this_thread::sleep_for(5ms);
                  }
                  write(index, due);
              }
          }) {}
    ~Feeder() {
        stop_ = true;
        thread_.join();
    }
    Feeder(const Feeder&) = delete;
    Feeder& operator=(const Feeder&) = delete;
    Feeder(Feeder&&) = delete;
    Feeder& operator=(Feeder&&) = delete;

    [[nodiscard]] std::int64_t first_due_us() const { return first_due_us_; }

   private:
    std::int64_t first_due_us_;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

// The three parts of one stream. The window is open when it is called, and when it returns.
void play_parts(NativeSink& native, Record& record, std::int64_t first_due_us) {
    const auto wait = [&](Part part, std::int64_t from_us, bool for_sound) {
        record.enter(part);
        const auto done = [&] {
            const Handed handed = record.of(part);
            return now_us() >= from_us + kPartUs && (for_sound ? handed.sound : handed.units) > 0;
        };
        while (!done() && now_us() < from_us + kPartLimitUs) {
            std::this_thread::sleep_for(10ms);
        }
        record.enter(Part::kNone);
    };
    // Silence before the stream is due says nothing, so the first part lasts until it has been due
    // for some time.
    wait(Part::kOpen, first_due_us, false);
    native.cancel_pairing();
    std::this_thread::sleep_for(kSettle);
    wait(Part::kClosed, now_us(), true);
    native.allow_pairing();
    std::this_thread::sleep_for(kSettle);
    wait(Part::kReopened, now_us(), false);
}

[[nodiscard]] std::string describe(std::string_view way, std::string_view output,
                                   const Record& record) {
    const Handed open = record.of(Part::kOpen);
    const Handed closed = record.of(Part::kClosed);
    const Handed reopened = record.of(Part::kReopened);
    return fmt::format(
        "{0}_output={1};{0}_open_units={2};{0}_open_sound={3};{0}_closed_units={4};"
        "{0}_closed_sound={5};{0}_reopened_units={6};{0}_reopened_sound={7};",
        way, output, open.units, open.sound, closed.units, closed.sound, reopened.units,
        reopened.sound);
}

[[nodiscard]] std::expected<void, std::string> play_pcm(NativeSink& native, Record& record) {
    const messages::AudioFormat format{.codec = messages::Codec::kPcm,
                                       .channels = 2,
                                       .sample_rate = static_cast<std::int32_t>(kSampleRate),
                                       .bit_depth = 16};
    const std::unique_ptr<sink::StreamOutput> output = native.outputs().stream(1);
    if (!output->start({.format = format, .codec_header = {}})) {
        return std::unexpected("the PCM stream was refused");
    }
    // 20 ms of 0x1010 in every sample.
    const std::vector<std::uint8_t> chunk(static_cast<std::size_t>(kSampleRate / 50) * 4, 0x10);
    {
        const Feeder feeder(20'000, [&](std::size_t /*index*/, std::int64_t due_us) {
            output->write(chunk, due_us);
        });
        play_parts(native, record, feeder.first_due_us());
    }
    output->end();
    return {};
}

// `way` is filled in with the output the stream took.
[[nodiscard]] std::expected<void, std::string> play_coded(NativeSink& native, Record& record,
                                                          std::span<const std::byte> ac3,
                                                          std::string& way) {
    player::DataType type = player::DataType::kEac3;
    const auto bursts = sink::harness::pack_bursts(ac3, 1, 0, type);
    if (!bursts) {
        return std::unexpected(bursts.error());
    }
    if (type != player::DataType::kAc3 || bursts->empty()) {
        return std::unexpected("the stream is not AC-3");
    }

    const std::unique_ptr<sink::BurstStreamOutput> output = native.outputs().bursts(1);
    if (!output->start({.data_type = type, .sample_rate = kSampleRate})) {
        return std::unexpected("the AC-3 stream was refused");
    }
    way = output->output() == player::Output::kPassthrough ? "passthrough" : "pcm";
    {
        const Feeder feeder(
            kFramesPerBurst * 1'000'000 / kSampleRate, [&](std::size_t index, std::int64_t due_us) {
                const sink::harness::HostBurst& burst = (*bursts)[index % bursts->size()];
                sendspin::BurstChunk chunk;
                chunk.chunk.data = burst.payload;
                chunk.pc = burst.pc;
                chunk.pd = burst.pd;
                output->write(chunk, due_us);
            });
        play_parts(native, record, feeder.first_due_us());
    }
    output->end();
    return {};
}

}  // namespace

std::string play_through_pairing(std::span<const std::byte> ac3,
                                 const std::string& state_directory) {
    std::string line;
    for (const std::string_view way : {"pcm", "passthrough", "decoded"}) {
        const auto record = std::make_shared<Record>();
        NativeSink native({.make_link = [record] { return std::make_unique<ModelLink>(record); },
                           .routes =
                               [way] {
                                   return way == "passthrough" ? std::vector{player::DataType::kAc3}
                                                               : std::vector<player::DataType>{};
                               },
                           .device = [record] { return std::make_unique<ModelDevice>(record); }});
        if (const std::string error = native.start(state_directory, "Pairing hold test", 0);
            !error.empty()) {
            return fmt::format("error={};{}", error, line);
        }
        native.allow_pairing();
        std::string output = "pcm";
        const std::expected<void, std::string> played =
            way == "pcm" ? play_pcm(native, *record) : play_coded(native, *record, ac3, output);
        if (!played) {
            return fmt::format("error={};{}", played.error(), line);
        }
        line += describe(way, output, *record);
    }
    return "error=;" + line;
}

}  // namespace iclforge::hearth_android::harness
