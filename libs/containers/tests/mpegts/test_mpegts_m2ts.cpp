#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "iclforge/containers/mpegts/mpegts.hpp"
#include "iclforge/containers/mpegts/reader.hpp"

// Blu-ray's .m2ts form (libs/containers/ERRATA.md, C8 and C9): 192-byte source packets with arrival
// times, whole aligned units, and an AC-3 core between the access units of a TrueHD track. The
// packets are taken apart by hand here, from the field layouts of ISO/IEC 13818-1, so that the
// writer is not checked by its own reader alone. FFmpeg's reading of the same files is
// tools/checks/verify_m2ts.py's.

namespace {

namespace ts = iclforge::containers::mpegts;
using Bytes = std::vector<std::byte>;

constexpr std::size_t kSourcePacket = 192;
constexpr std::uint64_t kSystemClock = 27'000'000;

unsigned at(std::span<const std::byte> data, std::size_t i) {
    return std::to_integer<unsigned>(data[i]);
}

struct Packet {
    unsigned copy_bits = 0;
    std::uint64_t arrival = 0;
    std::uint16_t pid = 0;
    bool unit_start = false;
    std::optional<std::uint64_t> pcr;  // 27 MHz
    bool random_access = false;
    std::span<const std::byte> payload;
};

std::vector<Packet> packets_of(const Bytes& file) {
    REQUIRE(file.size() % kSourcePacket == 0);
    std::vector<Packet> out;
    for (std::size_t i = 0; i < file.size(); i += kSourcePacket) {
        const auto p = std::span{file}.subspan(i, kSourcePacket);
        REQUIRE(at(p, 4) == 0x47);
        Packet packet;
        packet.copy_bits = at(p, 0) >> 6U;
        packet.arrival =
            ((at(p, 0) & 0x3FU) << 24U) | (at(p, 1) << 16U) | (at(p, 2) << 8U) | at(p, 3);
        packet.pid = static_cast<std::uint16_t>(((at(p, 5) & 0x1FU) << 8U) | at(p, 6));
        packet.unit_start = (at(p, 5) & 0x40U) != 0;
        std::size_t payload = 8;
        if ((at(p, 7) & 0x20U) != 0) {
            const std::size_t length = at(p, 8);
            if (length > 0) {
                packet.random_access = (at(p, 9) & 0x40U) != 0;
                if ((at(p, 9) & 0x10U) != 0) {
                    std::uint64_t field = 0;
                    for (std::size_t b = 10; b < 16; ++b) {
                        field = (field << 8U) | at(p, b);
                    }
                    packet.pcr = (field >> 15U) * 300 + (field & 0x1FFU);
                }
            }
            payload += 1 + length;
        }
        packet.payload = p.subspan(payload);
        out.push_back(packet);
    }
    return out;
}

struct Pes {
    unsigned stream_id = 0;
    std::optional<unsigned> extension;
    std::uint64_t pts = 0;  // 90 kHz
    std::uint64_t first_arrival = 0;
    std::uint64_t last_arrival = 0;
    Bytes payload;
};

std::vector<Pes> pes_of(const std::vector<Packet>& packets, std::uint16_t pid) {
    std::vector<Pes> out;
    std::vector<Bytes> raw;
    for (const Packet& packet : packets) {
        if (packet.pid != pid) {
            continue;
        }
        if (packet.unit_start) {
            out.emplace_back().first_arrival = packet.arrival;
            raw.emplace_back();
        }
        REQUIRE_FALSE(out.empty());
        out.back().last_arrival = packet.arrival;
        raw.back().insert(raw.back().end(), packet.payload.begin(), packet.payload.end());
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
        const Bytes& pes = raw[i];
        REQUIRE(pes.size() > 14);
        REQUIRE((at(pes, 0) == 0 && at(pes, 1) == 0 && at(pes, 2) == 1));
        REQUIRE(((at(pes, 4) << 8U) | at(pes, 5)) + 6 == pes.size());
        out[i].stream_id = at(pes, 3);
        REQUIRE((at(pes, 7) & 0xC0U) == 0x80);  // a PTS and no DTS
        out[i].pts = (std::uint64_t{(at(pes, 9) >> 1U) & 7U} << 30U) | (at(pes, 10) << 22U) |
                     ((at(pes, 11) >> 1U) << 15U) | (at(pes, 12) << 7U) | (at(pes, 13) >> 1U);
        if ((at(pes, 7) & 1U) != 0) {
            REQUIRE(at(pes, 14) == 0x0F);  // PES_extension_flag_2 alone, reserved bits set
            REQUIRE(at(pes, 15) == 0x81);  // a field of one byte
            out[i].extension = at(pes, 16);
        }
        const std::size_t start = 9 + at(pes, 8);
        out[i].payload.assign(pes.begin() + static_cast<std::ptrdiff_t>(start), pes.end());
    }
    return out;
}

Bytes unit_of(std::size_t size, std::size_t seed) {
    Bytes unit(size);
    for (std::size_t i = 0; i < size; ++i) {
        unit[i] = static_cast<std::byte>((seed * 31 + i * 7) & 0xFFU);
    }
    return unit;
}

std::vector<Bytes> units_of(std::size_t count, std::size_t size) {
    std::vector<Bytes> units;
    for (std::size_t i = 0; i < count; ++i) {
        units.push_back(unit_of(size + i % 90, i));
    }
    return units;
}

std::vector<std::span<const std::byte>> views(const std::vector<Bytes>& list) {
    return {list.begin(), list.end()};
}

ts::AudioTrack truehd(std::uint32_t rate = 48'000, std::uint32_t samples = 40) {
    return {.codec = ts::AudioCodec::kTruehd,
            .sample_rate = rate,
            .channels = 8,
            .samples_per_frame = samples};
}

}  // namespace

TEST_CASE("an .m2ts file is source packets on Blu-ray's PIDs in whole aligned units",
          "[mpegts][m2ts]") {
    const auto units = units_of(101, 700);
    const auto file = ts::mux(truehd(), units, ts::m2ts_options());
    REQUIRE(file.has_value());
    CHECK(file->size() % 6144 == 0);

    const auto packets = packets_of(*file);
    std::map<std::uint16_t, std::size_t> pids;
    for (const Packet& packet : packets) {
        ++pids[packet.pid];
        CHECK(packet.copy_bits == 0);
    }
    REQUIRE(pids.size() == 4);
    CHECK(pids.contains(0x0000));
    CHECK(pids.contains(0x0100));
    CHECK(pids.contains(0x1100));
    CHECK(pids.at(0x1FFF) < 32);  // the padding of the last aligned unit and nothing more
    CHECK(packets.back().pid == 0x1FFF);

    const auto out = ts::demux(*file);
    REQUIRE(out.has_value());
    CHECK(out->stream.packet_size == 192);
    CHECK(out->stream.truehd);
    REQUIRE(out->payloads.size() == units.size());
    for (std::size_t i = 0; i < units.size(); ++i) {
        CHECK(std::ranges::equal(out->payloads[i], units[i]));
    }
}

TEST_CASE("arrival times run on, a PCR is its packet's, and a unit arrives before it is played",
          "[mpegts][m2ts]") {
    // 44.1 kHz: a unit is not a whole number of ticks of either clock.
    for (const std::uint32_t rate : {48'000U, 44'100U}) {
        CAPTURE(rate);
        const auto units = units_of(200, 900);
        const auto file = ts::mux(truehd(rate), units, ts::m2ts_options());
        REQUIRE(file.has_value());
        const auto packets = packets_of(*file);

        std::size_t clocks = 0;
        for (std::size_t i = 0; i < packets.size(); ++i) {
            if (i > 0) {
                CHECK(packets[i].arrival > packets[i - 1].arrival);
            }
            if (packets[i].pcr) {
                ++clocks;
                CHECK(*packets[i].pcr == packets[i].arrival);
            }
        }
        CHECK(clocks == units.size());

        const auto pes = pes_of(packets, 0x1100);
        REQUIRE(pes.size() == units.size());
        for (std::size_t i = 0; i < pes.size(); ++i) {
            CAPTURE(i);
            const std::uint64_t unit_start = i * 40 * kSystemClock / rate;
            const std::uint64_t unit_end = (i + 1) * 40 * kSystemClock / rate;
            CHECK(pes[i].first_arrival >= unit_start);
            CHECK(pes[i].last_arrival < unit_end);
            CHECK(pes[i].pts == (i + 1) * 40 * 90'000 / rate);
            CHECK(pes[i].stream_id == 0xFD);
            CHECK(pes[i].extension == 0x72U);
        }
    }
}

TEST_CASE("the arrival time wraps at 30 bits and the PCR does not", "[mpegts][m2ts]") {
    // 2^30 ticks of 27 MHz are 39.8 s, so units of one second pass it soon.
    ts::AudioTrack track{.codec = ts::AudioCodec::kAc3,
                         .sample_rate = 48'000,
                         .channels = 2,
                         .samples_per_frame = 48'000};
    const auto units = units_of(45, 300);
    const auto file = ts::mux(track, units, ts::m2ts_options());
    REQUIRE(file.has_value());
    std::size_t second = 0;
    bool wrapped = false;
    for (const Packet& packet : packets_of(*file)) {
        if (packet.pcr) {
            CHECK(*packet.pcr / kSystemClock == second++);
            CHECK(packet.arrival == (*packet.pcr & 0x3FFF'FFFFU));
            wrapped = wrapped || packet.arrival != *packet.pcr;
        }
    }
    CHECK(second == units.size());
    CHECK(wrapped);
}

TEST_CASE("an AC-3 core lies between the access units, one frame every 38 or 39",
          "[mpegts][m2ts][truehd]") {
    struct Rate {
        std::uint32_t rate;
        std::uint32_t samples;
    };
    for (const Rate r : {Rate{48'000, 40}, Rate{96'000, 80}, Rate{192'000, 160}}) {
        CAPTURE(r.rate);
        const auto units = units_of(400, 500);
        std::vector<Bytes> core;
        for (std::size_t i = 0; i < 20; ++i) {  // twice what 400 units last
            core.push_back(unit_of(1792, 1000 + i));
        }
        const auto file = ts::mux_with_core(truehd(r.rate, r.samples), views(units), views(core));
        REQUIRE(file.has_value());

        std::vector<std::size_t> before;  // the units that stand ahead of each core frame
        std::size_t unit = 0;
        const auto packets = packets_of(*file);
        // The clock goes with the access units: a core frame's packets have none.
        CHECK(std::ranges::count_if(packets, [](const Packet& p) { return p.pcr.has_value(); }) ==
              std::ssize(units));
        for (const Pes& pes : pes_of(packets, 0x1100)) {
            REQUIRE(pes.stream_id == 0xFD);
            if (pes.extension == 0x76U) {
                const std::size_t frame = before.size();
                REQUIRE(frame < core.size());
                CHECK(pes.payload == core[frame]);
                CHECK(pes.pts == frame * 2880 + 75);
                CHECK(pes.last_arrival < pes.pts * 300);
                before.push_back(unit);
            } else {
                REQUIRE(pes.extension == 0x72U);
                REQUIRE(unit < units.size());
                CHECK(pes.payload == units[unit++]);
            }
        }
        CHECK(unit == units.size());
        // Frame n starts at 38.4 n units, and stands ahead of the unit that is playing then.
        CHECK(before ==
              std::vector<std::size_t>{0, 38, 76, 115, 153, 192, 230, 268, 307, 345, 384});
    }
}

TEST_CASE("the writer's bytes with a core are mux_with_core()'s", "[mpegts][m2ts][truehd]") {
    const auto units = units_of(120, 500);
    const std::vector<Bytes> core{unit_of(1792, 1), unit_of(1792, 2), unit_of(1792, 3),
                                  unit_of(1792, 4)};
    const auto batch = ts::mux_with_core(truehd(), views(units), views(core));
    REQUIRE(batch.has_value());

    auto writer = ts::Writer::create(truehd(), ts::m2ts_options());
    REQUIRE(writer.has_value());
    Bytes streamed;
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (i % 38 == 0) {  // each just ahead of the unit it belongs to
            REQUIRE(writer->push_core(core[i / 38]).has_value());
        }
        const auto bytes = writer->push(units[i]);
        REQUIRE(bytes.has_value());
        streamed.insert(streamed.end(), bytes->begin(), bytes->end());
    }
    const auto tail = writer->finalize();
    streamed.insert(streamed.end(), tail.begin(), tail.end());
    CHECK(streamed == *batch);
}

TEST_CASE("AC-3 and E-AC-3 go into an .m2ts file with Blu-ray's stream types", "[mpegts][m2ts]") {
    const auto units = units_of(10, 1500);
    for (const bool eac3 : {false, true}) {
        CAPTURE(eac3);
        const ts::AudioTrack track{.codec = eac3 ? ts::AudioCodec::kEac3 : ts::AudioCodec::kAc3,
                                   .sample_rate = 48'000,
                                   .channels = 6,
                                   .samples_per_frame = 1536};
        const auto file = ts::mux(track, units, ts::m2ts_options());
        REQUIRE(file.has_value());
        const auto pes = pes_of(packets_of(*file), 0x1100);
        REQUIRE(pes.size() == units.size());
        CHECK(pes.front().stream_id == (eac3 ? 0xBDU : 0xFDU));
        CHECK(pes.front().extension == (eac3 ? std::nullopt : std::optional<unsigned>{0x71}));

        const auto out = ts::demux(*file);
        REQUIRE(out.has_value());
        CHECK(out->stream.stream_type == (eac3 ? 0x84 : 0x81));
        CHECK(out->stream.eac3 == eac3);
        CHECK_FALSE(out->stream.truehd);
        CHECK(out->payloads.size() == units.size());
    }
}

TEST_CASE("the .m2ts writer refuses what Blu-ray does not carry", "[mpegts][m2ts]") {
    using ts::MuxError;
    const auto units = units_of(2, 300);
    const std::vector<Bytes> core{unit_of(1792, 1)};

    ts::AudioTrack ac4 = truehd();
    ac4.codec = ts::AudioCodec::kAc4;
    CHECK(ts::mux(ac4, units, ts::m2ts_options()).error() == MuxError::kInvalidOptions);

    ts::AudioTrack eac3 = truehd();
    eac3.codec = ts::AudioCodec::kEac3;
    ts::MuxOptions dvb = ts::m2ts_options();
    dvb.profile = ts::BroadcastProfile::kDvb;
    CHECK(ts::mux(eac3, units, dvb).error() == MuxError::kInvalidOptions);

    CHECK(ts::mux_with_core(eac3, views(units), views(core)).error() == MuxError::kNoCoreHere);
    CHECK(ts::mux_with_core(truehd(44'100), views(units), views(core)).error() ==
          MuxError::kNoCoreHere);
    ts::MuxOptions plain;
    plain.profile = ts::BroadcastProfile::kBluray;
    CHECK(ts::mux_with_core(truehd(), views(units), views(core), plain).error() ==
          MuxError::kNoCoreHere);
    CHECK_FALSE(ts::describe(MuxError::kNoCoreHere).empty());
}
