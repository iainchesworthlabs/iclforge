#pragma once

// Runs an AC-4 stream through the component's own BurstPlayer, a sync frame a chunk, as harness.hpp
// does a TrueHD stream.

#include <catch2/catch_test_macros.hpp>

#include <chrono>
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
#include "iclforge/render/speaker_trim.hpp"
#include "iclforge/sendspin/chunks.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"

namespace fwhost {

namespace ss = iclforge::sendspin;
namespace ac = iclforge::sendspin::player;

inline constexpr std::uint32_t kAc4Rate = 48000;
inline constexpr std::int64_t kAc4FrameSamples = 2048;
inline constexpr std::int64_t kAc4Origin = 10'000'000;
inline constexpr std::int64_t kAc4Lead = 400'000;

// The sync frames of a stream under testdata/, one a chunk.
[[nodiscard]] inline std::vector<std::vector<std::uint8_t>> ac4_chunks(const std::string& path) {
    const std::vector<std::uint8_t> bytes =
        read_file(std::string(ICLFORGE_TESTDATA_DIR) + "/" + path);
    const auto scanned = iclforge::ac4::scan(std::as_bytes(std::span(bytes)));
    std::vector<std::vector<std::uint8_t>> chunks;
    for (const auto& frame : scanned.frames) {
        const std::size_t size = frame.raw_ac4_frame.size();
        std::vector<std::uint8_t> chunk{0xAC,
                                        0x40,
                                        0xFF,
                                        0xFF,
                                        static_cast<std::uint8_t>(size >> 16U),
                                        static_cast<std::uint8_t>(size >> 8U),
                                        static_cast<std::uint8_t>(size)};
        for (const std::byte b : frame.raw_ac4_frame) {
            chunk.push_back(std::to_integer<std::uint8_t>(b));
        }
        chunks.push_back(std::move(chunk));
    }
    return chunks;
}

struct Ac4Play {
    bool lane = true;
    bool psram = true;
    // The chunks sent before the test waits for the player.
    std::size_t together = 1;
    // The chunk that a clear follows at once, with the ones before it still in the ring; the stream
    // then starts again from its first chunk.
    std::size_t clear_after = 0;
    std::string layout = "5.1";
    // BurstPlayerConfig::max_ac4_objects and ::objects.
    std::size_t max_objects = 0;
    iclforge::ac3::render::ObjectsPolicy objects = iclforge::ac3::render::ObjectsPolicy::kAuto;
    // The volume's percentages, one a group of `together` chunks, from the first again after the
    // last; the player is idle when each is set.
    std::vector<int> volume{};
    // BurstPlayerConfig::report_every_chunks: the lines are printed between two groups.
    std::uint32_t report_every = 0;
    // Counts them, if it is there.
    std::size_t* reports = nullptr;
    iclforge::render::speaker_trim::SpeakerTrimTable trim{};
};

[[nodiscard]] inline Outcome play_ac4(const std::vector<std::vector<std::uint8_t>>& chunks,
                                      const Ac4Play& how) {
    set_psram_present(how.psram);
    iclforge::BurstPlayerConfig config;
    config.sample_rate = kAc4Rate;
    config.tuning.sample_rate = kAc4Rate;
    config.decode_lane = how.lane;
    config.layout = *iclforge::render::OutputLayout::parse(how.layout);
    config.max_ac4_objects = how.max_objects;
    config.objects = how.objects;
    config.speaker_trim = how.trim;
    config.report_every_chunks = how.report_every;
    use_virtual_clock(kAc4Origin - kAc4Lead);
    CaptureSink sink(kAc4Rate, true);
    sink.set_origin(kAc4Origin - 30'000);
    Outcome out;
    {
        iclforge::BurstPlayer player(config, sink);
        REQUIRE(player.start());
        player.start_bursts(ac::StreamStart{.data_type = ac::DataType::kAc4,
                                            .sample_rate = static_cast<std::int32_t>(kAc4Rate)});
        wait_idle();
        std::int64_t at = 0;
        const auto send = [&](std::size_t index) {
            ss::BurstChunk chunk;
            chunk.chunk.timestamp_us = at * 1'000'000 / kAc4Rate;
            chunk.chunk.data = chunks[index];
            chunk.pc = static_cast<std::uint16_t>(ss::BurstDataType::kAc4);
            chunk.pd = static_cast<std::uint16_t>(chunks[index].size());
            player.burst(chunk, kAc4Origin + chunk.chunk.timestamp_us);
            at += kAc4FrameSamples;
        };
        for (std::size_t i = 0; how.clear_after != 0 && i <= how.clear_after; ++i) {
            send(i);
        }
        if (how.clear_after != 0) {
            player.clear();
            wait_idle();
        }
        for (std::size_t i = 0, group = 0; i < chunks.size(); ++group) {
            set_virtual_now(kAc4Origin - kAc4Lead + (at * 1'000'000 / kAc4Rate));
            if (!how.volume.empty()) {
                player.set_volume(how.volume[group % how.volume.size()], false);
            }
            for (std::size_t k = 0; k < how.together && i < chunks.size(); ++k, ++i) {
                send(i);
            }
            wait_idle();
            if (player.print_progress() && how.reports != nullptr) {
                ++*how.reports;
            }
        }
        // The status is published when the clock has moved 100 ms, at the top of the task's loop.
        set_virtual_now(kAc4Origin + (at * 1'000'000 / kAc4Rate));
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        out.status = player.status();
        player.stop();
    }
    set_psram_present(true);
    out.samples = sink.samples();
    out.play_us = sink.play_us();
    return out;
}

}  // namespace fwhost
