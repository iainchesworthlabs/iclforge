#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "iclforge/ac3/io/wav.hpp"
#include "iclforge/containers/iec61937/mat.hpp"
#include "iclforge/containers/matroska/reader.hpp"
#include "recording_sink.hpp"
#include "truehd_encode_core.hpp"
#include "truehd_take.hpp"
#include "truehd_wrap.hpp"

// apps/shared/media/src/truehd_take.hpp, which `forge live codec=truehd` and the Forge window feed
// as the capture arrives.

using iclforge::apps::TakeEncoder;
using iclforge::apps::TruehdTake;
using iclforge::apps::TruehdTakeMonitor;

namespace {

constexpr std::uint32_t kRate = 48000;
constexpr std::size_t kBlock = 1536;

// 24-bit noise at a different level in each channel, so a channel in the wrong place shows.
std::vector<float> capture_of(std::size_t channels, std::size_t frames) {
    std::vector<float> out(channels * frames);
    std::uint32_t state = 0x12345678U;
    for (std::size_t i = 0; i < out.size(); ++i) {
        state = state * 1664525U + 1013904223U;
        const auto sample =
            static_cast<std::int32_t>(state >> (9U + i % channels)) - (1 << (22U - i % channels));
        out[i] = static_cast<float>(sample) / 8388608.0F;
    }
    return out;
}

std::vector<TakeEncoder::Unit> take_of(TruehdTake& take, std::span<const float> capture,
                                       std::size_t channels) {
    std::vector<TakeEncoder::Unit> units;
    const auto keep = [&units](auto result) {
        REQUIRE(result.has_value());
        std::ranges::move(*result, std::back_inserter(units));
    };
    for (std::size_t at = 0; at < capture.size(); at += kBlock * channels) {
        keep(take.encode(capture.subspan(at, kBlock * channels)));
    }
    keep(take.flush());
    return units;
}

std::vector<std::byte> joined(const std::vector<TakeEncoder::Unit>& units) {
    std::vector<std::byte> out;
    for (const auto& unit : units) {
        out.insert(out.end(), unit.bytes.begin(), unit.bytes.end());
    }
    return out;
}

std::vector<std::byte> read_file(const std::filesystem::path& path) {
    std::ifstream in{path, std::ios::binary};
    const std::vector<char> chars{std::istreambuf_iterator<char>{in}, {}};
    const auto bytes = std::as_bytes(std::span{chars});
    return {bytes.begin(), bytes.end()};
}

}  // namespace

TEST_CASE("a TrueHD take is the stream of the whole programme, and plays back as captured",
          "[truehd][take]") {
    const std::size_t channels = GENERATE(1U, 2U, 6U, 8U);
    INFO(channels << " channels");
    // 24 blocks are 7.2 restart intervals of 128 units, so the last is a short one.
    const std::size_t frames = 24 * kBlock;
    const std::vector<float> capture = capture_of(channels, frames);

    iclforge::ac3::io::WavData wav;
    wav.sample_rate = kRate;
    wav.channel_mask = channels == 8 ? 0x63FU : 0U;
    wav.channels = std::vector<std::vector<float>>(channels, std::vector<float>(frames));
    for (std::size_t i = 0; i < capture.size(); ++i) {
        wav.channels[i % channels][i / channels] = capture[i];
    }
    const auto layout = iclforge::apps::truehd_encode::layout_of(wav);
    REQUIRE(layout.has_value());
    const auto whole = iclforge::apps::truehd_encode::encode_wav(wav, *layout, {});
    REQUIRE(whole.has_value());

    TruehdTake take;
    REQUIRE(take.open(kRate, channels) == "");
    CHECK(take.carriage().samples_per_unit == 40);
    const auto units = take_of(take, capture, channels);
    CHECK(joined(units) == whole->stream);

    TruehdTakeMonitor monitor(channels);
    std::vector<float> played;
    for (const auto& unit : units) {
        const auto pcm = monitor.decode(unit.bytes);
        REQUIRE(pcm.has_value());
        played.insert(played.end(), pcm->begin(), pcm->end());
    }
    REQUIRE(played.size() == capture.size());
    CHECK(played == capture);
}

TEST_CASE("a TrueHD take says why it cannot open", "[truehd][take]") {
    TruehdTake take;
    CHECK_FALSE(take.open(kRate, 0).empty());
    CHECK_FALSE(take.open(kRate, 9).empty());
    CHECK_FALSE(take.open(32000, 2).empty());
    CHECK_FALSE(take.encode(std::vector<float>(8)).has_value());
    CHECK(take.flush().has_value());
}

TEST_CASE("a TrueHD take holds a sample that 24 bits cannot", "[truehd][take]") {
    TruehdTake take;
    REQUIRE(take.open(kRate, 2) == "");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    std::vector<float> capture(2 * 40);
    capture[0] = 1.5F;
    capture[1] = -inf;
    capture[2] = nan;
    capture[3] = inf;
    REQUIRE(take.encode(capture).has_value());
    const auto units = take.flush();
    REQUIRE(units.has_value());
    REQUIRE(units->size() == 1);
    TruehdTakeMonitor monitor(2);
    const auto pcm = monitor.decode(units->front().bytes);
    REQUIRE(pcm.has_value());
    CHECK((*pcm)[0] == 8388607.0F / 8388608.0F);
    CHECK((*pcm)[1] == -1.0F);
    CHECK((*pcm)[2] == 0.0F);
    CHECK((*pcm)[3] == 8388607.0F / 8388608.0F);
}

TEST_CASE("RecordingSink writes a TrueHD take to the containers that have it",
          "[truehd][take][recording-sink]") {
    const auto dir = std::filesystem::temp_directory_path() / "iclforge-truehd-take";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    TruehdTake take;
    REQUIRE(take.open(kRate, 2) == "");
    const auto units = take_of(take, capture_of(2, 48 * kBlock), 2);
    const auto stream = joined(units);
    const auto write = [&](RecordingSink::Container container, const std::string& name) {
        RecordingSink sink;
        const std::string why = sink.open((dir / name).string(), {.container = container,
                                                                  .sample_rate = kRate,
                                                                  .channels = 2,
                                                                  .truehd = take.carriage()});
        if (!why.empty()) {
            return why;
        }
        for (const auto& unit : units) {
            REQUIRE(sink.push(unit.bytes, unit.sync) == "");
        }
        CHECK(sink.frames() == units.size());
        return sink.close();
    };
    REQUIRE(write(RecordingSink::Container::kElementary, "take.thd") == "");
    CHECK(read_file(dir / "take.thd") == stream);

    // The transport stream is the one `forge ts` makes of the finished file.
    REQUIRE(write(RecordingSink::Container::kMpegts, "take.ts") == "");
    const auto scan = iclforge::apps::truehd_wrap::scan_stream(stream, "take");
    REQUIRE(scan.has_value());
    const auto ts =
        iclforge::apps::truehd_wrap::mux(iclforge::apps::truehd_wrap::Container::kTransport, *scan);
    REQUIRE(ts.has_value());
    CHECK(read_file(dir / "take.ts") == *ts);

    REQUIRE(write(RecordingSink::Container::kMatroska, "take.mkv") == "");
    const auto file = read_file(dir / "take.mkv");
    const auto mkv = iclforge::containers::matroska::demux(file);
    REQUIRE(mkv.has_value());
    CHECK(mkv->track.codec_id == iclforge::containers::matroska::kCodecTruehd);
    std::vector<std::byte> carried;
    for (const auto& frame : mkv->frames) {
        carried.insert(carried.end(), frame.begin(), frame.end());
    }
    CHECK(carried == stream);

    // The bursts of `forge spdif`, past the WAV's header.
    REQUIRE(write(RecordingSink::Container::kSpdif, "take.wav") == "");
    const auto bursts = iclforge::containers::iec61937::wrap_mat_stream(scan->units);
    REQUIRE(bursts.has_value());
    const auto carrier = read_file(dir / "take.wav");
    REQUIRE(carrier.size() > bursts->size());
    CHECK(std::ranges::equal(std::span{carrier}.last(bursts->size()), *bursts));
    // Eight channels at 192 kHz (the fields of a WAV's fmt chunk).
    CHECK(std::to_integer<int>(carrier[22]) == 8);
    CHECK((std::to_integer<int>(carrier[24]) | (std::to_integer<int>(carrier[25]) << 8) |
           (std::to_integer<int>(carrier[26]) << 16)) == 192000);

    CHECK(write(RecordingSink::Container::kFmp4, "take").find("CMAF") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(dir / "take"));
}
