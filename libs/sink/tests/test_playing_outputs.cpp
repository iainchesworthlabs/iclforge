#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "iclforge/render/layout.hpp"
#include "iclforge/sendspin/codec.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/session_driver.hpp"
#include "iclforge/sink/frame_device.hpp"
#include "iclforge/sink/playing_outputs.hpp"

// The outputs that play, over a device that keeps what it was given: which speaker each channel of
// a player@v1 stream is played on, for every form of it a server sends, and what the board of them
// says.

namespace {

namespace m = iclforge::sendspin::messages;
namespace codec = iclforge::sendspin::codec;
namespace sink = iclforge::sink;
using iclforge::render::OutputLayout;
using Location = iclforge::base::Location;
using namespace std::chrono_literals;

struct Heard {
    std::mutex mutex;
    std::string layout;
    std::uint32_t rate = 0;
    std::vector<float> samples;
    int opens = 0;
    bool open = false;
};

class KeepingDevice final : public sink::FrameDevice {
   public:
    explicit KeepingDevice(Heard& heard) : heard_(&heard) {}

    bool open(std::uint32_t sample_rate, const OutputLayout& layout) override {
        const std::lock_guard lock(heard_->mutex);
        heard_->layout = layout.text();
        heard_->rate = sample_rate;
        heard_->open = true;
        ++heard_->opens;
        return null_.open(sample_rate, layout);
    }
    void close() override {
        const std::lock_guard lock(heard_->mutex);
        heard_->open = false;
        null_.close();
    }
    bool submit(std::span<const float> interleaved) override {
        if (!null_.submit(interleaved)) {
            return false;
        }
        const std::lock_guard lock(heard_->mutex);
        heard_->samples.insert(heard_->samples.end(), interleaved.begin(), interleaved.end());
        return true;
    }
    [[nodiscard]] std::uint64_t pending_frames() const override { return null_.pending_frames(); }
    void flush() override { null_.flush(); }
    [[nodiscard]] std::uint64_t underruns() const override { return null_.underruns(); }
    [[nodiscard]] bool running() const override { return null_.running(); }

   private:
    Heard* heard_;
    sink::NullDevice null_;
};

[[nodiscard]] bool wait_for(const std::function<bool()>& done) {
    for (int step = 0; step < 1000; ++step) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return false;
}

struct Rig {
    explicit Rig(const std::string& layout)
        : outputs({.device = [this] { return std::make_unique<KeepingDevice>(heard); },
                   .layout = *OutputLayout::parse(layout)}) {}

    // Plays 100 ms of a stream whose channel n holds (n + 1) / 16 all through, and returns the
    // level each of the device's channels settled at.
    std::vector<float> play(m::Codec codec, std::int32_t channels) {
        const m::AudioFormat format{
            .codec = codec, .channels = channels, .sample_rate = 48000, .bit_depth = 16};
        const std::unique_ptr<codec::Encoder> encoder =
            codec::make_encoder(format, {.frames = 960});
        REQUIRE(encoder);
        const std::unique_ptr<sink::StreamOutput> output = outputs.stream(1);
        if (!output->start({.format = format, .codec_header = encoder->codec_header()})) {
            return {};
        }
        std::vector<std::int32_t> samples(static_cast<std::size_t>(4800 * channels));
        for (std::size_t i = 0; i < samples.size(); ++i) {
            samples[i] =
                static_cast<std::int32_t>((i % static_cast<std::size_t>(channels)) + 1) * 2048;
        }
        std::vector<codec::Unit> units = *encoder->encode(samples);
        std::vector<codec::Unit> last = *encoder->finish();
        std::ranges::move(last, std::back_inserter(units));
        const std::int64_t due = iclforge::sendspin::SteadyClock{}.now_us() + 50'000;
        for (const codec::Unit& unit : units) {
            output->write(unit.bytes, due + (unit.first_frame * 1'000'000 / 48000));
        }
        CHECK(outputs.streaming());
        output->end();
        CHECK_FALSE(outputs.streaming());
        // The end lets what was sent play out, and then the device go.
        CHECK(wait_for([&] {
            const std::lock_guard lock(heard.mutex);
            return heard.opens > 0 && !heard.open;
        }));
        CHECK(output->counts().frames == 4800);
        const std::lock_guard lock(heard.mutex);
        const std::size_t slots = OutputLayout::parse(heard.layout)->slots();
        REQUIRE(heard.samples.size() >= 4800 * slots);
        return {heard.samples.end() - static_cast<std::ptrdiff_t>(slots), heard.samples.end()};
    }

    // Declared first: the device refers to it until the outputs have gone.
    Heard heard;
    sink::PlayingOutputs outputs;
};

[[nodiscard]] float level(int channel) {
    return static_cast<float>(channel) / 16.0F;
}

[[nodiscard]] bool near(const std::vector<float>& got, const std::vector<float>& wanted) {
    return got.size() == wanted.size() && std::ranges::equal(got, wanted, [](float a, float b) {
               return std::fabs(a - b) < 1e-3F;
           });
}

}  // namespace

TEST_CASE("playing outputs: one and two channels are the front speakers", "[sink][play]") {
    Rig mono("5.1");
    CHECK(near(mono.play(m::Codec::kPcm, 1), {level(1), level(1)}));
    CHECK(mono.heard.layout == "2.0");
    Rig stereo("5.1");
    CHECK(near(stereo.play(m::Codec::kFlac, 2), {level(1), level(2)}));
    CHECK(stereo.heard.layout == "2.0");
    CHECK(stereo.outputs.status().codec == "flac");
}

TEST_CASE("playing outputs: PCM as wide as the layout is the layout's own slots", "[sink][play]") {
    Rig rig("5.1.2");
    CHECK(near(rig.play(m::Codec::kPcm, 8),
               {level(1), level(2), level(3), level(4), level(5), level(6), level(7), level(8)}));
    CHECK(rig.heard.layout == "5.1.2");
}

TEST_CASE("playing outputs: FLAC is put on the speakers its own order names", "[sink][play]") {
    // FL FR FC LFE BL BR into L C R Ls Rs LFE.
    Rig rig("5.1");
    CHECK(near(rig.play(m::Codec::kFlac, 6),
               {level(1), level(3), level(2), level(5), level(6), level(4)}));
    // FL FR FC LFE BL BR SL SR into L C R Ls Rs Lrs Rrs LFE.
    Rig wide("7.1");
    CHECK(near(wide.play(m::Codec::kFlac, 8),
               {level(1), level(3), level(2), level(7), level(8), level(5), level(6), level(4)}));
}

TEST_CASE("playing outputs: a 5.1 fold plays on a wider layout's 5.1 speakers", "[sink][play]") {
    Rig rig("5.1.4");
    const std::vector<float> levels = rig.play(m::Codec::kPcm, 6);
    const OutputLayout layout = *OutputLayout::parse("5.1.4");
    REQUIRE(levels.size() == layout.slots());
    // 5.1's slots are L C R Ls Rs LFE.
    const std::array<std::pair<Location, float>, 6> wanted{{{Location::kLeft, level(1)},
                                                            {Location::kCentre, level(2)},
                                                            {Location::kRight, level(3)},
                                                            {Location::kLeftSurround, level(4)},
                                                            {Location::kRightSurround, level(5)},
                                                            {Location::kLfe, level(6)}}};
    std::vector<float> expected(layout.slots(), 0.0F);
    for (const auto& [location, at] : wanted) {
        expected[static_cast<std::size_t>(layout.index_of(location))] = at;
    }
    CHECK(near(levels, expected));
}

TEST_CASE("playing outputs: a width nobody has named the speakers of is refused", "[sink][play]") {
    Rig rig("5.1");
    CHECK(rig.play(m::Codec::kPcm, 5).empty());
    CHECK(rig.outputs.status().state == "refused");
    CHECK_FALSE(rig.outputs.streaming());
}

TEST_CASE("playing outputs: the widths listed are the ones a server can fold to", "[sink][play]") {
    using Widths = std::vector<std::int32_t>;
    const auto widths = [](const char* layout) {
        return sink::pcm_widths(*OutputLayout::parse(layout));
    };
    CHECK(widths("2.0") == Widths{2});
    CHECK(widths("1.0") == Widths{2});
    CHECK(widths("5.1") == Widths{2, 6});
    CHECK(widths("5.1.2") == Widths{2, 8, 6});
    CHECK(widths("7.1.4") == Widths{2, 8, 6});
    CHECK(widths("3.1") == Widths{2, 4});
}

TEST_CASE("playing outputs: a device's speakers name its layout", "[sink][play]") {
    // WAVEFORMATEXTENSIBLE's masks: 5.1 with its surrounds behind and at the sides, and 7.1.
    CHECK(sink::layout_of_speakers(0x3F, 6) == "5.1");
    CHECK(sink::layout_of_speakers(0x60F, 6) == "5.1");
    CHECK(sink::layout_of_speakers(0x63F, 8) == "7.1");
    CHECK(sink::layout_of_speakers(0x3, 2) == "2.0");
    // A width alone is the usual layout of it, and a mask of another width than the device's is
    // none.
    CHECK(sink::layout_of_speakers(0, 8) == "7.1");
    CHECK(sink::layout_of_speakers(0x3, 6) == "5.1");
    CHECK(sink::layout_of_speakers(0, 10).empty());
    CHECK(sink::layout_of_speakers(0, 0).empty());
}
