#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "iclforge/sendspin/chunks.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sink/route_output.hpp"

// Which of its two outputs a stream takes, and what each is told, with outputs that write down what
// they were given.

namespace {

namespace ac = iclforge::sendspin::player;
namespace sink = iclforge::sink;

struct Journal {
    std::vector<std::string> events;
    std::vector<std::int64_t> bursts;
    std::vector<std::uint8_t> payloads;
    bool takes = true;
    std::int32_t volume = 100;
    bool muted = false;
    std::uint32_t karaoke = 0;
};

class FakeOutput final : public sink::BurstStreamOutput {
   public:
    FakeOutput(Journal& journal, ac::Output way) : journal_(&journal), way_(way) {}

    bool start(const ac::StreamStart& /*stream*/) override {
        journal_->events.emplace_back("start");
        return journal_->takes;
    }
    void clear() override { journal_->events.emplace_back("clear"); }
    void end() override { journal_->events.emplace_back("end"); }
    void write(const iclforge::sendspin::BurstChunk& chunk, std::int64_t local_time) override {
        journal_->bursts.push_back(local_time);
        journal_->payloads.push_back(chunk.chunk.data.front());
    }
    void set_karaoke(ac::Karaoke, ac::KaraokeVocals, const std::array<double, 3>&) override {
        ++journal_->karaoke;
    }
    void set_volume(std::int32_t volume, bool muted) override {
        journal_->volume = volume;
        journal_->muted = muted;
    }
    [[nodiscard]] sink::OutputCounts counts() const override {
        return {.streams = 9, .units = journal_->bursts.size(), .frames = 0};
    }
    [[nodiscard]] const std::filesystem::path& file() const override { return file_; }
    [[nodiscard]] const std::optional<ac::DecoderReport>& decoder() const override {
        return decoder_;
    }
    [[nodiscard]] std::optional<ac::Output> output() const override { return way_; }

   private:
    Journal* journal_;
    ac::Output way_;
    std::filesystem::path file_;
    std::optional<ac::DecoderReport> decoder_;
};

struct Rig {
    Journal coded;
    Journal decoded;
    bool route = true;
    std::int64_t now_us = 1'000'000;
    sink::RouteOutput output{std::make_unique<FakeOutput>(coded, ac::Output::kPassthrough),
                             std::make_unique<FakeOutput>(decoded, ac::Output::kPcm),
                             [this](const ac::StreamStart&) { return route; },
                             [this] { return now_us; }};

    void burst(std::uint8_t number, std::int64_t due_us) {
        // The payload goes as soon as the call returns, as the session's does.
        const std::vector<std::uint8_t> payload(16, number);
        iclforge::sendspin::BurstChunk chunk;
        chunk.chunk.data = payload;
        output.write(chunk, due_us);
    }
    void karaoke(ac::Karaoke reproduction) {
        output.set_karaoke(reproduction, ac::KaraokeVocals::kNone, {0.0, 0.0, 0.0});
    }
};

using Events = std::vector<std::string>;

}  // namespace

TEST_CASE("route output: a format the receiver takes is handed on, and one it refuses is decoded",
          "[sink][passthrough]") {
    Rig rig;
    REQUIRE(rig.output.start({.data_type = ac::DataType::kEac3}));
    CHECK(rig.output.output() == ac::Output::kPassthrough);
    rig.burst(1, 2'000'000);
    rig.output.end();
    CHECK(rig.coded.bursts.size() == 1);
    CHECK(rig.decoded.events.empty());

    rig.route = false;
    REQUIRE(rig.output.start({.data_type = ac::DataType::kAc4}));
    CHECK(rig.output.output() == ac::Output::kPcm);
    rig.burst(2, 2'032'000);
    CHECK(rig.coded.bursts.size() == 1);
    CHECK(rig.decoded.bursts.size() == 1);
    CHECK(rig.output.counts().streams == 2);
    CHECK(rig.output.counts().units == 2);
}

TEST_CASE("route output: a link that does not open leaves the stream to the decoder",
          "[sink][passthrough]") {
    Rig rig;
    rig.coded.takes = false;
    REQUIRE(rig.output.start({.data_type = ac::DataType::kAc3}));
    CHECK(rig.output.output() == ac::Output::kPcm);
    CHECK(rig.coded.events == Events{"start", "end"});
    CHECK(rig.decoded.events == Events{"start"});

    rig.output.end();
    rig.decoded.takes = false;
    CHECK_FALSE(rig.output.start({.data_type = ac::DataType::kAc3}));
    // Nothing has the stream, so nothing is given its bursts.
    rig.burst(1, 2'000'000);
    CHECK(rig.coded.bursts.empty());
    CHECK(rig.decoded.bursts.empty());
}

TEST_CASE(
    "route output: a karaoke setting moves a stream to the decoder with what is still to be heard, "
    "and back",
    "[sink][passthrough][karaoke]") {
    Rig rig;
    REQUIRE(rig.output.start({.data_type = ac::DataType::kAc3}));
    for (std::uint8_t number = 0; number < 4; ++number) {
        rig.burst(number, 1'100'000 + (std::int64_t{number} * 32'000));
    }
    rig.now_us = 1'140'000;
    rig.karaoke(ac::Karaoke::kCapable);
    CHECK(rig.output.output() == ac::Output::kPcm);
    // The output that is left drops what it holds and lets the device go before the other opens it.
    CHECK(rig.coded.events == Events{"start", "clear", "end"});
    // The bursts due at 1.100 and 1.132 s have been heard.
    CHECK(rig.decoded.bursts == std::vector<std::int64_t>{1'164'000, 1'196'000});
    CHECK(rig.decoded.payloads == std::vector<std::uint8_t>{2, 3});
    CHECK(rig.output.counts().streams == 1);

    // Another choice of vocals is the decoder's to apply, and moves nothing.
    rig.karaoke(ac::Karaoke::kAware);
    CHECK(rig.decoded.events == Events{"start"});
    CHECK(rig.decoded.karaoke == 2);

    rig.karaoke(ac::Karaoke::kOff);
    CHECK(rig.output.output() == ac::Output::kPassthrough);
    CHECK(rig.decoded.events == Events{"start", "clear", "end"});
    CHECK(rig.coded.payloads == std::vector<std::uint8_t>{0, 1, 2, 3, 2, 3});
}

TEST_CASE(
    "route output: a karaoke setting leaves a format with no karaoke alone, and a clear forgets "
    "what was held",
    "[sink][passthrough][karaoke]") {
    Rig rig;
    REQUIRE(rig.output.start({.data_type = ac::DataType::kTruehd}));
    rig.karaoke(ac::Karaoke::kCapable);
    CHECK(rig.output.output() == ac::Output::kPassthrough);

    // The setting is the sink's until it changes: the next stream is decoded from its start.
    rig.output.end();
    REQUIRE(rig.output.start({.data_type = ac::DataType::kAc3}));
    CHECK(rig.output.output() == ac::Output::kPcm);
    rig.burst(1, 2'000'000);
    rig.output.clear();
    rig.karaoke(ac::Karaoke::kOff);
    CHECK(rig.output.output() == ac::Output::kPassthrough);
    CHECK(rig.coded.bursts.empty());
}

TEST_CASE("route output: a stream that changes in place goes to the output it is now for",
          "[sink][passthrough]") {
    Rig rig;
    REQUIRE(rig.output.start({.data_type = ac::DataType::kEac3}));
    rig.route = false;
    REQUIRE(rig.output.start({.data_type = ac::DataType::kAc4}));
    CHECK(rig.coded.events == Events{"start", "clear", "end"});
    CHECK(rig.decoded.events == Events{"start"});
    CHECK(rig.output.counts().streams == 2);
}

TEST_CASE("route output: the volume and the mute reach both outputs", "[sink][passthrough]") {
    Rig rig;
    rig.output.set_volume(40, true);
    CHECK(rig.coded.muted);
    CHECK(rig.decoded.volume == 40);
    CHECK(rig.decoded.muted);
}
