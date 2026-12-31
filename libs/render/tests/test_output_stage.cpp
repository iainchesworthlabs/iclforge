#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>

#include "iclforge/base/executor.hpp"
#include "iclforge/base/layout.hpp"
#include "iclforge/render/layout.hpp"
#include "iclforge/render/output_stage.hpp"
#include "iclforge/render/output_trim.hpp"
#include "iclforge/render/render.hpp"
#include "iclforge/render/routing.hpp"

// process_outputs() does in one go what a player did in four: the patch, the trims and delays, the
// volume and the meter. These hold it to the samples of those steps, bit for bit, on one thread, on
// one thread in the wrong order, and on two threads that share the outputs as an ESP32-P4's two
// cores do. A build with the thread sanitizer runs the last as its check that no output touches
// another's state.

namespace {

using iclforge::base::Executor;
using iclforge::render::LayoutRenderer;
using iclforge::render::OutputLayout;
using iclforge::render::OutputLevel;
using iclforge::render::OutputTrim;
using iclforge::render::Routing;
using Location = iclforge::base::Location;

constexpr std::size_t kFrames = 256;
constexpr std::size_t kOutputs = 10;
constexpr std::size_t kMaxDelay = 480;

class Reversed final : public Executor {
   public:
    [[nodiscard]] std::size_t lanes() const noexcept override { return 2; }
    void run(std::size_t count, Task task, void* context) override {
        for (std::size_t i = count; i-- > 0;) {
            task(context, i, i % 2);
        }
        ++runs;
    }
    std::size_t runs = 0;
};

// A worker thread that takes tasks from the cursor the caller takes them from.
class Threaded final : public Executor {
   public:
    Threaded() : worker_([this] { loop(); }) {}
    ~Threaded() override {
        {
            const std::lock_guard lock(mutex_);
            quit_ = true;
        }
        wake_.notify_all();
        worker_.join();
    }
    [[nodiscard]] std::size_t lanes() const noexcept override { return 2; }
    void run(std::size_t count, Task task, void* context) override {
        {
            const std::lock_guard lock(mutex_);
            task_ = task;
            context_ = context;
            count_ = count;
            next_.store(0);
            busy_ = true;
            ++generation_;
        }
        wake_.notify_all();
        take(0);
        std::unique_lock lock(mutex_);
        idle_.wait(lock, [this] { return !busy_; });
    }
    [[nodiscard]] std::size_t taken_by_worker() const { return by_worker_.load(); }

   private:
    void take(std::size_t lane) {
        for (std::size_t i = next_.fetch_add(1); i < count_; i = next_.fetch_add(1)) {
            task_(context_, i, lane);
            by_worker_.fetch_add(lane);
            std::this_thread::yield();
        }
    }
    void loop() {
        std::uint64_t seen = 0;
        std::unique_lock lock(mutex_);
        for (;;) {
            wake_.wait(lock, [&] { return quit_ || generation_ != seen; });
            if (quit_) {
                return;
            }
            seen = generation_;
            lock.unlock();
            take(1);
            lock.lock();
            busy_ = false;
            idle_.notify_all();
        }
    }
    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable idle_;
    Task task_ = nullptr;
    void* context_ = nullptr;
    std::size_t count_ = 0;
    std::atomic<std::size_t> next_{0};
    std::atomic<std::size_t> by_worker_{0};
    std::uint64_t generation_ = 0;
    bool busy_ = false;
    bool quit_ = false;
    std::thread worker_;
};

struct Planes {
    explicit Planes(std::size_t count) : samples(count * kFrames) {}
    [[nodiscard]] std::vector<std::span<float>> spans() {
        std::vector<std::span<float>> out;
        for (std::size_t at = 0; at < samples.size(); at += kFrames) {
            out.push_back(std::span<float>(samples).subspan(at, kFrames));
        }
        return out;
    }
    std::vector<float> samples;
};

void noise(std::span<float> out, std::uint32_t& state) {
    for (float& x : out) {
        state = (state * 1664525U) + 1013904223U;
        x = static_cast<float>(static_cast<std::int32_t>(state)) / 2147483648.0F;
    }
}

struct Trims {
    explicit Trims(bool on)
        : lines(iclforge::render::TrimDelay::storage_floats(kOutputs, kMaxDelay)) {
        trim.setup(lines, kOutputs, kMaxDelay, 48000);
        if (on) {
            const std::array<double, 4> level{-3.0, 0.0, 2.0, 0.0};
            const std::array<double, 4> delay{0.0, 5.0, 7.5, 0.0};
            trim.set_server(std::span<const double>(level), std::span<const double>(delay));
        }
    }
    std::vector<float> lines;
    OutputTrim trim;
};

// The steps as a player took them one after another.
void steps(std::span<const std::span<const float>> slots, std::span<const std::span<float>> out,
           std::uint32_t live, float from, float to, const Routing& routing, OutputTrim& trim) {
    routing.apply(slots, out, live);
    trim.process(out, live);
    if (from == 1.0F && to == 1.0F) {
        return;
    }
    const float step = (to - from) / static_cast<float>(kFrames);
    for (std::size_t o = 0; o < out.size(); ++o) {
        if (((live >> o) & 1U) == 0) {
            continue;
        }
        float g = from;
        for (float& x : out[o]) {
            g += step;
            x *= g;
        }
    }
}

[[nodiscard]] bool same_bits(std::span<const float> a, std::span<const float> b) {
    return std::ranges::equal(a, b, [](float x, float y) {
        return std::bit_cast<std::uint32_t>(x) == std::bit_cast<std::uint32_t>(y);
    });
}

void compare(Executor* executor, bool trims, std::size_t blocks) {
    // Outputs in another order than the slots, output 4 with nothing patched to it.
    const std::array<int, kOutputs> patch{3, 1, 0, 2, 5, 6, 9, 8, 7, Routing::kUnassigned};
    const auto routing = Routing::from_outputs(patch, kOutputs);
    REQUIRE(routing.has_value());
    const auto layout = OutputLayout::parse("5.1.4");
    REQUIRE(layout.has_value());
    Trims expected_trims(trims);
    Trims trimmed(trims);
    expected_trims.trim.configure(*layout, *routing, kOutputs);
    trimmed.trim.configure(*layout, *routing, kOutputs);
    REQUIRE(trimmed.trim.active() == trims);

    Planes slots(kOutputs);
    Planes expected(kOutputs);
    Planes got(kOutputs);
    const auto slot_spans = slots.spans();
    const std::vector<std::span<const float>> slot_views(slot_spans.begin(), slot_spans.end());
    const auto expected_out = expected.spans();
    const auto out = got.spans();
    std::uint32_t state = 1;
    const std::array<float, 4> volume{1.0F, 1.0F, 0.5F, 0.25F};
    float from = 1.0F;
    for (std::size_t b = 0; b < blocks; ++b) {
        noise(slots.samples, state);
        const float to = volume[(b / 3) % volume.size()];
        const std::uint32_t live = b % 5 == 4 ? 0x2B7U : 0x3FFU;
        steps(slot_views, expected_out, live, from, to, *routing, expected_trims.trim);
        std::array<OutputLevel, kOutputs> levels{};
        iclforge::render::process_outputs(executor,
                                          {.slots = slot_views,
                                           .outputs = out,
                                           .frames = kFrames,
                                           .live = live,
                                           .gain_from = from,
                                           .gain_to = to},
                                          *routing, trimmed.trim, levels);
        from = to;
        REQUIRE(same_bits(expected.samples, got.samples));
        for (std::size_t o = 0; o < kOutputs; ++o) {
            const OutputLevel want =
                ((live >> o) & 1U) != 0 ? iclforge::render::measure(expected_out[o].data(), kFrames)
                                        : OutputLevel{};
            REQUIRE(want.peak == levels[o].peak);
            REQUIRE(want.sum == levels[o].sum);
        }
    }
}

}  // namespace

TEST_CASE("the output stage writes what its steps write one after another",
          "[render][output_stage]") {
    for (const bool trims : {false, true}) {
        CAPTURE(trims);
        compare(nullptr, trims, 60);
    }
}

TEST_CASE("the outputs of a block may be done in any order", "[render][output_stage]") {
    Reversed reversed;
    for (const bool trims : {false, true}) {
        CAPTURE(trims);
        compare(&reversed, trims, 60);
    }
    CHECK(reversed.runs == 120);
}

TEST_CASE("two threads share the outputs of a block", "[render][output_stage][threads]") {
    Threaded threaded;
    for (const bool trims : {false, true}) {
        CAPTURE(trims);
        compare(&threaded, trims, 2000);
    }
    CHECK(threaded.taken_by_worker() > 0);
}

TEST_CASE("the meter's level is the peak and the sum of squares", "[render][output_stage]") {
    // 37 samples: two sixteens and five over.
    std::vector<float> samples(37);
    std::uint32_t state = 7;
    noise(samples, state);
    samples[35] = -1.5F;
    double sum = 0.0;
    for (const float x : samples) {
        sum += static_cast<double>(x) * static_cast<double>(x);
    }
    const OutputLevel level = iclforge::render::measure(samples.data(), samples.size());
    CHECK(level.peak == 1.5F);
    CHECK(std::abs(level.sum - sum) < 1e-5);
    CHECK(iclforge::render::measure(samples.data(), 0).peak == 0.0F);

    // The two ways to find the peak agree, and neither takes a NaN for it.
    samples[4] = std::numeric_limits<float>::quiet_NaN();
    samples[36] = samples[4];
    CHECK(iclforge::render::measure<iclforge::render::PeakByComparison>(samples.data(),
                                                                        samples.size())
              .peak == 1.5F);
    CHECK(iclforge::render::measure<iclforge::render::PeakByMaximum>(samples.data(), samples.size())
              .peak == 1.5F);
}

TEST_CASE("a bed that the renderer only copies is read where it is", "[render][output_stage]") {
    iclforge::base::Layout bed;
    for (const Location at : {Location::kLeft, Location::kCentre, Location::kRight,
                              Location::kLeftSurround, Location::kRightSurround, Location::kLfe}) {
        bed.items[static_cast<std::size_t>(bed.count++)] = at;
    }
    Planes coded(6);
    std::uint32_t state = 3;
    noise(coded.samples, state);
    const auto spans = coded.spans();
    const std::vector<std::span<const float>> channels(spans.begin(), spans.end());
    iclforge::render::PcmBlock block{};
    block.channels = channels;

    const auto run = [&](const char* text, bool direct) {
        CAPTURE(text);
        const auto layout = OutputLayout::parse(text);
        REQUIRE(layout.has_value());
        LayoutRenderer renderer(*layout, 48000);
        renderer.set_bed(bed);
        Planes slots(layout->slots());
        const auto out = slots.spans();
        std::array<std::span<const float>, OutputLayout::kMaxSlots> from{};
        const std::optional<std::uint32_t> copied = renderer.direct_slots(block, kFrames, from);
        REQUIRE(copied.has_value() == direct);
        if (!copied) {
            CHECK(std::ranges::all_of(from, [](const auto& span) { return span.empty(); }));
            return;
        }
        CHECK(*copied == renderer.render_reached(block, false, 1.0F, out));
        for (std::size_t slot = 0; slot < layout->slots(); ++slot) {
            if (((*copied >> slot) & 1U) != 0) {
                CHECK(std::ranges::equal(from[slot], out[slot]));
            } else {
                CHECK(from[slot].empty());
            }
        }
    };
    run("5.1", true);
    run("5.1.4", true);
    // The surrounds go to two pairs, or the centre to two speakers: a render, not a copy.
    run("2.0", false);
}
