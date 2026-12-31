#include "ac4_stream.hpp"
#include "coded_stream.hpp"
#include "iclforge/ac4/io/carriage.hpp"
#include "iclforge/ac4/io/elementary.hpp"

#include <fmt/format.h>

#include <utility>

// See ac4_stream.hpp.

namespace iclforge::inline v1::hearth {

namespace {

// Part 2 clause 5.11's cycle.
constexpr int kPhases = 5;

}  // namespace

bool starts_ac4(std::span<const std::byte> bytes) {
    return bytes.size() >= 2 && bytes[0] == std::byte{0xAC} &&
           (bytes[1] == std::byte{0x40} || bytes[1] == std::byte{0x41});
}

std::uint32_t ac4_frame_samples(const iclforge::ac4::Toc& toc, int phase) {
    const std::optional<iclforge::ac4::MediaTiming> timing = iclforge::ac4::media_timing(toc);
    if (!timing || timing->timescale == 0 || toc.sample_rate_hz <= 0) {
        return 0;
    }
    // A frame is sample_delta / timescale seconds; `span` is its length in
    // output samples times the time scale, so each count below is whole.
    const std::uint64_t span = static_cast<std::uint64_t>(timing->sample_delta) *
                               static_cast<std::uint64_t>(toc.sample_rate_hz);
    const auto at = static_cast<std::uint64_t>(phase % kPhases);
    const std::uint64_t scale = timing->timescale;
    return static_cast<std::uint32_t>((((at + 1) * span) / scale) - ((at * span) / scale));
}

std::span<const std::byte> raw_frame_of(std::span<const std::byte> sync_frame) {
    const iclforge::ac4::ScanResult scanned = iclforge::ac4::scan(sync_frame);
    if (scanned.frames.size() != 1 || scanned.frames.front().offset != 0) {
        return {};
    }
    return scanned.frames.front().raw_ac4_frame;
}

std::expected<Ac4Units, std::string> read_ac4_units(apps::StreamWindow& stream) {
    Ac4Units units;
    std::optional<int> phase;
    std::optional<iclforge::ac4::Toc> last_toc;
    std::string undefined;
    const auto take = [&](const apps::CodedUnit& unit, std::span<const std::byte>,
                          const iclforge::ac4::SyncFrame& frame) {
        const std::size_t i = units.frames.size();
        // The whole frame: its raw_ac4_frame, and the CRC word after it.
        units.frames.push_back(unit);
        units.iframes.push_back(false);

        const std::expected<iclforge::ac4::RawFrame, iclforge::ac4::Error> parsed =
            iclforge::ac4::parse_raw_frame(frame.raw_ac4_frame);
        if (!parsed) {
            // The frame the stream expected, as the decoder takes it.
            ++units.unread;
            phase = phase ? (*phase + 1) % kPhases : 0;
            units.samples.push_back(last_toc ? ac4_frame_samples(*last_toc, *phase) : 0);
            return;
        }
        const iclforge::ac4::Toc& toc = parsed->toc;
        const int counter = toc.sequence_counter;
        phase = counter != 0 ? counter % kPhases : (phase ? (*phase + 1) % kPhases : 0);
        const std::uint32_t samples = ac4_frame_samples(toc, *phase);
        if (samples == 0 && undefined.empty()) {
            undefined = fmt::format(
                "Frame {} has a frame rate this decoder does not define (frame_rate_index "
                "{} at {} Hz).",
                i, toc.frame_rate_index, toc.sample_rate_hz);
        }
        if (units.sample_rate == 0) {
            units.sample_rate = static_cast<std::uint32_t>(toc.sample_rate_hz);
            units.first = *parsed;
        }
        units.samples.push_back(samples);
        units.iframes[i] = toc.b_iframe_global;
        last_toc = toc;
    };
    const apps::Ac4Walk walk = apps::walk_ac4(stream, take);
    if (units.frames.empty()) {
        return std::unexpected(walk.stopped_at
                                   ? fmt::format("No AC-4 sync frame could be read: {}.",
                                                 iclforge::ac4::describe(*walk.stopped_at))
                                   : std::string{"It holds no AC-4 sync frame."});
    }
    if (!undefined.empty()) {
        return std::unexpected(std::move(undefined));
    }
    if (units.sample_rate == 0) {
        return std::unexpected(std::string{"No AC-4 frame's table of contents could be read."});
    }
    // Frames before the first that read take its length.
    for (std::size_t i = 0; i < units.samples.size() && units.samples[i] == 0; ++i) {
        units.samples[i] = ac4_frame_samples(units.first.toc, 0);
    }
    return units;
}

}  // namespace iclforge::hearth
