// The BurstPlayer's AC-4 path, on the host: where the ring holds the next chunk already, the decode
// lane reads its syntax while the player decodes this one, and what the sink is given stays the same.

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "harness.hpp"
#include "host_control.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/burst_player.hpp"
#include "iclforge/render/layout.hpp"
#include "iclforge/sendspin/chunks.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"

namespace {

namespace ss = iclforge::sendspin;
namespace ac = iclforge::sendspin::player;

constexpr std::uint32_t kRate = 48000;
constexpr std::int64_t kFrameSamples = 2048;
constexpr std::int64_t kOrigin = 10'000'000;
constexpr std::int64_t kLead = 400'000;

// The stream's sync frames, one a chunk.
[[nodiscard]] std::vector<std::vector<std::uint8_t>> chunks_of(const std::string& name) {
    const std::vector<std::uint8_t> bytes = fwhost::read_file(
        std::string(ICLFORGE_TESTDATA_DIR) + "/external-baseline/" + name + "/dee.ac4");
    const auto scanned = iclforge::ac4::scan(std::as_bytes(std::span(bytes)));
    std::vector<std::vector<std::uint8_t>> chunks;
    for (const auto& frame : scanned.frames) {
        const std::size_t size = frame.raw_ac4_frame.size();
        std::vector<std::uint8_t> chunk{0xAC, 0x40, 0xFF, 0xFF, static_cast<std::uint8_t>(size >> 16U),
                                        static_cast<std::uint8_t>(size >> 8U), static_cast<std::uint8_t>(size)};
        for (const std::byte b : frame.raw_ac4_frame) {
            chunk.push_back(std::to_integer<std::uint8_t>(b));
        }
        chunks.push_back(std::move(chunk));
    }
    return chunks;
}

struct Play {
    bool lane = true;
    bool psram = true;
    // The chunks sent before the test waits for the player.
    std::size_t together = 1;
    // The chunk that a clear follows at once, with the ones before it still in the ring; the stream
    // then starts again from its first chunk.
    std::size_t clear_after = 0;
};

[[nodiscard]] fwhost::Outcome play(const std::vector<std::vector<std::uint8_t>>& chunks, const Play& how) {
    fwhost::set_psram_present(how.psram);
    iclforge::BurstPlayerConfig config;
    config.sample_rate = kRate;
    config.tuning.sample_rate = kRate;
    config.decode_lane = how.lane;
    config.layout = *iclforge::render::OutputLayout::parse("5.1");
    fwhost::use_virtual_clock(kOrigin - kLead);
    fwhost::CaptureSink sink(kRate, true);
    sink.set_origin(kOrigin - 30'000);
    fwhost::Outcome out;
    {
        iclforge::BurstPlayer player(config, sink);
        REQUIRE(player.start());
        player.start_bursts(ac::StreamStart{.data_type = ac::DataType::kAc4,
                                            .sample_rate = static_cast<std::int32_t>(kRate)});
        fwhost::wait_idle();
        std::int64_t at = 0;
        const auto send = [&](std::size_t index) {
            ss::BurstChunk chunk;
            chunk.chunk.timestamp_us = at * 1'000'000 / kRate;
            chunk.chunk.data = chunks[index];
            chunk.pc = static_cast<std::uint16_t>(ss::BurstDataType::kAc4);
            chunk.pd = static_cast<std::uint16_t>(chunks[index].size());
            player.burst(chunk, kOrigin + chunk.chunk.timestamp_us);
            at += kFrameSamples;
        };
        for (std::size_t i = 0; how.clear_after != 0 && i <= how.clear_after; ++i) {
            send(i);
        }
        if (how.clear_after != 0) {
            player.clear();
            fwhost::wait_idle();
        }
        for (std::size_t i = 0; i < chunks.size();) {
            fwhost::set_virtual_now(kOrigin - kLead + (at * 1'000'000 / kRate));
            for (std::size_t k = 0; k < how.together && i < chunks.size(); ++k, ++i) {
                send(i);
            }
            fwhost::wait_idle();
        }
        // The status is published when the clock has moved 100 ms, at the top of the task's loop.
        fwhost::set_virtual_now(kOrigin + (at * 1'000'000 / kRate));
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        out.status = player.status();
        player.stop();
    }
    fwhost::set_psram_present(true);
    out.samples = sink.samples();
    out.play_us = sink.play_us();
    return out;
}

}  // namespace

TEST_CASE("an AC-4 chunk that is in the ring early is read ahead, and the output stays the same",
          "[burst-player][ac4]") {
    for (const char* name : {"ac4-51-music-192", "ac4-51-music-128"}) {
        CAPTURE(name);
        std::vector<std::vector<std::uint8_t>> chunks = chunks_of(name);
        REQUIRE(chunks.size() > 40);
        chunks.resize(40);
        const fwhost::Outcome alone = play(chunks, {.lane = false, .together = 4});
        const fwhost::Outcome one = play(chunks, {.together = 1});
        const fwhost::Outcome four = play(chunks, {.together = 4});
        REQUIRE(alone.samples.size() == 6);
        REQUIRE(alone.samples[0].size() > 30 * 2048U);
        CHECK(alone.status.read_ahead == 0);
        CHECK(one.status.read_ahead == 0);
        // Three of each four chunks have the next one behind them. A chunk that the task takes
        // before the next one is sent does not.
        CHECK(four.status.read_ahead > 15);
        for (const fwhost::Outcome* o : {&alone, &one, &four}) {
            CHECK(o->status.counters.bursts_played == 40);
            CHECK(o->status.counters.invalid_chunks == 0);
            CHECK(o->status.counters.late_chunks == 0);
            CHECK(fwhost::samples_digest(*o) == fwhost::samples_digest(alone));
        }
    }
}

TEST_CASE("without PSRAM there is no buffer to read an AC-4 chunk ahead into", "[burst-player][ac4]") {
    std::vector<std::vector<std::uint8_t>> chunks = chunks_of("ac4-51-music-192");
    chunks.resize(12);
    const fwhost::Outcome out = play(chunks, {.psram = false, .together = 4});
    CHECK(out.status.read_ahead == 0);
    CHECK(out.status.counters.bursts_played == 12);
    CHECK(out.status.counters.invalid_chunks == 0);
}

TEST_CASE("a clear with an AC-4 chunk read ahead starts the decoder again", "[burst-player][ac4]") {
    std::vector<std::vector<std::uint8_t>> chunks = chunks_of("ac4-51-music-192");
    chunks.resize(12);
    const fwhost::Outcome plain = play(chunks, {.together = 1});
    const fwhost::Outcome out = play(chunks, {.together = 1, .clear_after = 5});
    CHECK(out.status.counters.invalid_chunks == 0);
    REQUIRE(out.samples.size() == 6);
    // What the play has after the clear is the stream from its start.
    REQUIRE(plain.samples[0].size() > 4096);
    REQUIRE(out.samples[0].size() >= plain.samples[0].size());
    for (std::size_t o = 0; o < 6; ++o) {
        const std::vector<float>& a = plain.samples[o];
        const std::vector<float>& b = out.samples[o];
        CHECK(std::equal(a.end() - 4096, a.end(), b.end() - 4096));
    }
}
