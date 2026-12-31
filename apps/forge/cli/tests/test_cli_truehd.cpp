#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/base/crypto/sha256.hpp"
#include "iclforge/base/crypto/thrift_binary.hpp"
#include "iclforge/base/loudness.hpp"
#include "iclforge/base/speaker.hpp"
#include "iclforge/containers/mpegts/reader.hpp"
#include "iclforge/objects/emdf.hpp"
#include "iclforge/objects/oamd.hpp"
#include "iclforge/truehd/core/crc.hpp"
#include "iclforge/truehd/encoder/encoder.hpp"
#include "iclforge/truehd/io/access_unit.hpp"
#include "iclforge/truehd/io/elementary.hpp"
#include "iclforge/truehd/io/major_sync.hpp"
#include "multi_track_files.hpp"
#include "platform/process.hpp"

// `forge decode` and `forge probe` on TrueHD and MLP streams: the real binary, run as a subprocess,
// over the FFmpeg fixtures of testdata/truehd/ (tools/generators/gen_truehd_ffmpeg.py). What is
// held here is what a library test cannot see: the WAV the command writes, the exit codes, and the
// status and JSON text. The decoder itself is held to FFmpeg in libs/truehd/tests/decoder.
//
// ICLFORGE_CLI_EXE and ICLFORGE_TRUEHD_FIXTURE_DIR come from apps/forge/cli/tests/CMakeLists.txt.

namespace fs = std::filesystem;

namespace {

constexpr int kExitUsage = 1;
constexpr int kExitInput = 2;

fs::path scratch_dir() {
    auto dir = fs::path{ICLFORGE_TEST_SCRATCH_DIR} /
               ("cli_truehd_" + iclforge::test::platform::process_id());
    fs::create_directories(dir);
    return dir;
}

int run_cli(const std::string& args, const fs::path& log) {
    const std::string command =
        "\"" + std::string(ICLFORGE_CLI_EXE) + "\" " + args + " > \"" + log.string() + "\" 2>&1";
    return iclforge::test::platform::run_shell(command);
}

std::vector<std::byte> read_bytes(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    std::vector<char> raw{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    std::vector<std::byte> bytes(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        bytes[i] = static_cast<std::byte>(raw[i]);
    }
    return bytes;
}

// The log of a run, with each line end as LF: a run that writes stdout text on Windows writes CR LF,
// and one that reads stdin writes LF (platform/windows/stdio_binary.cpp).
std::string read_text(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    const std::string raw{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    std::string text;
    text.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n') {
            continue;
        }
        text.push_back(raw[i]);
    }
    return text;
}

fs::path fixture(const std::string& file) {
    return fs::path{ICLFORGE_TRUEHD_FIXTURE_DIR} / file;
}

std::string hex(const std::array<std::byte, 32>& digest) {
    constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    for (const std::byte b : digest) {
        out.push_back(kDigits[std::to_integer<unsigned>(b) >> 4U]);
        out.push_back(kDigits[std::to_integer<unsigned>(b) & 15U]);
    }
    return out;
}

std::uint32_t le(const std::vector<std::byte>& bytes, std::size_t at, int width) {
    std::uint32_t value = 0;
    for (int i = width - 1; i >= 0; --i) {
        value =
            (value << 8U) | std::to_integer<std::uint32_t>(bytes[at + static_cast<std::size_t>(i)]);
    }
    return value;
}

// What the 68-byte header of forge's WAV says, and the samples as FFmpeg's `-f s32le` gives them.
struct Wav {
    std::uint32_t channels = 0;
    std::uint32_t rate = 0;
    std::uint32_t bits = 0;
    std::uint32_t mask = 0;
    std::uint32_t data_bytes = 0;
    std::vector<std::byte> s32le;
};

Wav read_wav(const fs::path& path) {
    const std::vector<std::byte> bytes = read_bytes(path);
    REQUIRE(bytes.size() >= 68);
    CHECK(le(bytes, 20, 2) == 0xFFFE);
    Wav wav;
    wav.channels = le(bytes, 22, 2);
    wav.rate = le(bytes, 24, 4);
    wav.bits = le(bytes, 34, 2);
    wav.mask = le(bytes, 40, 4);
    wav.data_bytes = le(bytes, 64, 4);
    CHECK(le(bytes, 4, 4) == bytes.size() - 8);
    CHECK(wav.data_bytes == bytes.size() - 68);
    REQUIRE(wav.bits == 24);
    for (std::size_t at = 68; at + 3 <= bytes.size(); at += 3) {
        wav.s32le.push_back(std::byte{0});
        wav.s32le.insert(wav.s32le.end(), bytes.begin() + static_cast<std::ptrdiff_t>(at),
                         bytes.begin() + static_cast<std::ptrdiff_t>(at + 3));
    }
    return wav;
}

nlohmann::json manifest() {
    std::ifstream in{fixture("manifest.json")};
    return nlohmann::json::parse(in);
}

// The manifest's fixtures, by value: a range-for over `manifest()["fixtures"]` iterates a reference
// into a temporary that is already gone when the first pass starts.
nlohmann::json fixture_list() {
    return manifest()["fixtures"];
}

// The fixture with one byte of its eleventh access unit's payload flipped.
fs::path damaged_copy(const std::string& file, const fs::path& dir) {
    std::vector<std::byte> bytes = read_bytes(fixture(file));
    std::size_t offset = 0;
    for (int unit = 0; unit < 10; ++unit) {
        // The length is the low 12 bits of the first two bytes, big-endian, in 16-bit words.
        offset += (((std::to_integer<std::size_t>(bytes[offset]) & 0xFU) << 8U) |
                   std::to_integer<std::size_t>(bytes[offset + 1])) *
                  2;
    }
    bytes[offset + 60] ^= std::byte{0x04};
    const fs::path path = dir / ("damaged_" + file);
    std::ofstream out{path, std::ios::binary};
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return path;
}

}  // namespace

TEST_CASE("forge decode gives every fixture's PCM as a 24-bit WAV", "[forge-cli][truehd]") {
    const fs::path dir = scratch_dir();
    for (const auto& item : fixture_list()) {
        const std::string name = item["name"];
        DYNAMIC_SECTION(name) {
            const fs::path wav_path = dir / (name + ".wav");
            const fs::path log = dir / (name + ".log");
            const std::string input = fixture(item["file"]).string();
            REQUIRE(run_cli("decode \"" + input + "\" \"" + wav_path.string() + "\"", log) == 0);
            const Wav wav = read_wav(wav_path);
            CHECK(wav.channels == item["channels"].get<std::uint32_t>());
            CHECK(wav.rate == item["sample_rate"].get<std::uint32_t>());
            CHECK(hex(iclforge::base::crypto::sha256(wav.s32le)) ==
                  item["pcm_sha256"].get<std::string>());
            const std::string status = read_text(log);
            CHECK(status.find("failed: 0") != std::string::npos);
            CHECK(status.find("lossless check") != std::string::npos);
        }
    }
}

TEST_CASE("bytes ahead of the first access unit are a warning, not an error",
          "[forge-cli][truehd]") {
    // A packet some muxers put in front of the stream (a timecode, say): forge skips it to the
    // first access unit with a major sync that reads and is followed by one that reads, says how
    // many bytes it passed, and the PCM is the stream's.
    const fs::path dir = scratch_dir();
    const std::vector<std::byte> stream = read_bytes(fixture("truehd_st48_s24.thd"));
    const fs::path clean_wav = dir / "junk_clean.wav";
    REQUIRE(run_cli("decode \"" + fixture("truehd_st48_s24.thd").string() + "\" \"" +
                        clean_wav.string() + "\"",
                    dir / "junk_clean.log") == 0);
    const Wav clean = read_wav(clean_wav);

    for (const std::size_t junk : {1U, 28U, 4096U}) {
        for (const unsigned fill : {0x00U, 0x5AU, 0xF8U}) {
            CAPTURE(junk, fill);
            std::vector<std::byte> bytes(junk, static_cast<std::byte>(fill));
            bytes.insert(bytes.end(), stream.begin(), stream.end());
            const fs::path path = dir / ("junk_" + std::to_string(junk) + ".thd");
            {
                std::ofstream out{path, std::ios::binary};
                out.write(reinterpret_cast<const char*>(bytes.data()),
                          static_cast<std::streamsize>(bytes.size()));
            }
            const fs::path wav_path = dir / ("junk_" + std::to_string(junk) + ".wav");
            const fs::path log = dir / ("junk_" + std::to_string(junk) + ".log");
            REQUIRE(run_cli("decode \"" + path.string() + "\" \"" + wav_path.string() + "\"",
                            log) == 0);
            const std::string text = read_text(log);
            CHECK(text.find("warning: ") != std::string::npos);
            CHECK(text.find(std::to_string(junk) +
                            " byte(s) ahead of the first access unit are not part of the stream") !=
                  std::string::npos);
            CHECK(text.find("error") == std::string::npos);
            CHECK(read_wav(wav_path).s32le == clean.s32le);

            const fs::path probe_log = dir / ("junk_probe_" + std::to_string(junk) + ".json");
            REQUIRE(run_cli("probe \"" + path.string() + "\" json=1", probe_log) == 0);
            // The warning is on stderr, in the same file: the JSON follows it.
            const std::string probe_text = read_text(probe_log);
            const auto document = nlohmann::json::parse(probe_text.substr(probe_text.find('{')));
            CHECK(document["truehd"]["leading_bytes"] == junk);
            CHECK(document["truehd"]["skipped_bytes"] == 0);
            CHECK(document["truehd"]["access_units"] == 300);
        }
    }

    // Bytes that only look like a stream are still not one.
    std::vector<std::byte> noise(5000, std::byte{0x5A});
    const fs::path noise_path = dir / "junk_noise.bin";
    {
        std::ofstream out{noise_path, std::ios::binary};
        out.write(reinterpret_cast<const char*>(noise.data()),
                  static_cast<std::streamsize>(noise.size()));
    }
    CHECK(run_cli("decode \"" + noise_path.string() + "\" \"" + (dir / "noise.wav").string() + "\"",
                  dir / "noise.log") != 0);
}

TEST_CASE("forge decode names the 5.1 layout in the WAV and the status", "[forge-cli][truehd]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "layout.log";
    const fs::path out = dir / "layout.wav";
    REQUIRE(run_cli("decode \"" + fixture("truehd_m51_s24.thd").string() + "\" \"" + out.string() +
                        "\"",
                    log) == 0);
    const Wav wav = read_wav(out);
    CHECK(wav.mask ==
          0x60F);  // L R C LFE Ls Rs as FL FR FC LFE SL SR, in the order the stream has them
    const std::string status = read_text(log);
    CHECK(status.find("(L R C LFE Ls Rs)") != std::string::npos);
    CHECK(status.find("substream 1") != std::string::npos);
}

TEST_CASE("truehd-presentation= picks the substreams read", "[forge-cli][truehd]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "presentation.log";
    const fs::path out = dir / "presentation.wav";
    REQUIRE(run_cli("decode \"" + fixture("truehd_m51_s24.thd").string() + "\" \"" + out.string() +
                        "\" truehd-presentation=2ch",
                    log) == 0);
    const Wav stereo = read_wav(out);
    CHECK(stereo.channels == 2);
    CHECK(stereo.mask == 0x3);
    CHECK(stereo.data_bytes == 12000 * 2 * 3);
    CHECK(read_text(log).find("substream 0") != std::string::npos);

    CHECK(run_cli("decode \"" + fixture("truehd_m51_s24.thd").string() + "\" \"" + out.string() +
                      "\" truehd-presentation=7ch",
                  log) == kExitUsage);
}

TEST_CASE("a damaged stream fails a strict decode and is counted by a lenient one",
          "[forge-cli][truehd]") {
    const fs::path dir = scratch_dir();
    const fs::path bad = damaged_copy("truehd_st48_s24.thd", dir);
    const fs::path log = dir / "damaged.log";
    const fs::path out = dir / "damaged.wav";
    CHECK(run_cli("decode \"" + bad.string() + "\" \"" + out.string() + "\"", log) == kExitInput);
    const std::string strict = read_text(log);
    CHECK(strict.find("error:") != std::string::npos);
    CHECK(strict.find("access unit 10") != std::string::npos);

    REQUIRE(run_cli("decode \"" + bad.string() + "\" \"" + out.string() + "\" truehd-check=lenient",
                    log) == 0);
    const std::string lenient = read_text(log);
    CHECK(lenient.find("(access unit, CRC, parity) failed: 0") == std::string::npos);
    CHECK(read_wav(out).channels == 2);
}

TEST_CASE("decode takes truehd-reading= by name and the other reading changes what depends on it",
          "[forge-cli][truehd]") {
    // ERRATA.md question 101. hb_filters filters from the first sample after each restart, so
    // decoding it with the histories zeroed at a restart gives other samples; a stream that does not
    // depend on the reading decodes to the same WAV.
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "reading.log";
    const fs::path filters = fs::path{ICLFORGE_TRUEHD_FIXTURE_DIR} / "handbuilt" / "hb_filters.thd";
    const fs::path base = dir / "reading_base.wav";
    const fs::path zeroed = dir / "reading_zeroed.wav";
    REQUIRE(run_cli("decode \"" + filters.string() + "\" \"" + base.string() + "\"", log) == 0);
    REQUIRE(run_cli("decode \"" + filters.string() + "\" \"" + zeroed.string() +
                        "\" truehd-reading=zero-histories truehd-check=lenient",
                    log) == 0);
    CHECK(read_bytes(base) != read_bytes(zeroed));
    // Strict, the zeroed decode stops at the lossless check that the unzeroed histories satisfy.
    CHECK(run_cli("decode \"" + filters.string() + "\" \"" + zeroed.string() +
                      "\" truehd-reading=zero-histories",
                  log) == kExitInput);

    const fs::path plain = fixture("truehd_st48_s24.thd");
    const fs::path plain_base = dir / "reading_plain_base.wav";
    const fs::path plain_alt = dir / "reading_plain_alt.wav";
    REQUIRE(run_cli("decode \"" + plain.string() + "\" \"" + plain_base.string() + "\"", log) == 0);
    for (const char* reading : {"seed-shr7-32", "zero-histories"}) {
        CAPTURE(reading);
        REQUIRE(run_cli("decode \"" + plain.string() + "\" \"" + plain_alt.string() +
                            "\" truehd-reading=" + reading,
                        log) == 0);
        CHECK(read_bytes(plain_base) == read_bytes(plain_alt));
    }

    CHECK(run_cli("decode \"" + plain.string() + "\" \"" + plain_alt.string() +
                      "\" truehd-reading=elsewhere",
                  log) == kExitUsage);
    // Only decode takes it.
    CHECK(run_cli("levels \"" + plain.string() + "\" truehd-reading=zero-histories", log) ==
          kExitUsage);
}

TEST_CASE("forge probe describes a TrueHD and an MLP stream", "[forge-cli][truehd]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "probe.log";
    REQUIRE(run_cli("probe \"" + fixture("truehd_m51_s24.thd").string() + "\"", log) == 0);
    const std::string text = read_text(log);
    CHECK(text.find("TrueHD") != std::string::npos);
    CHECK(text.find("300 (40 sample(s) each)") != std::string::npos);
    CHECK(text.find("48000 Hz") != std::string::npos);
    CHECK(text.find("2, 6 channel(s)") != std::string::npos);
    // TH spec §4.4 (v3.9): the peak data rate is (raw * rate + 8) >> 4 bits per second.
    CHECK(text.find("peak data rate 9597000 bit/s (field 3199)") != std::string::npos);

    REQUIRE(run_cli("probe \"" + fixture("mlp_st96_s24.mlp").string() + "\" json=1", log) == 0);
    const auto document = nlohmann::json::parse(read_text(log));
    CHECK(document["schema"] == "iclforge.probe/1");
    const auto& stream = document["truehd"];
    CHECK(stream["codec"] == "mlp");
    CHECK(stream["sample_rate"] == 96000);
    CHECK(stream["substreams"] == 1);
    CHECK(stream["channels"][0] == 2);
    CHECK(stream["access_units"] == 300);
    CHECK(stream["samples_per_access_unit"] == 80);
    CHECK(stream["peak_data_rate"] == 1599);
    CHECK(stream["peak_data_rate_bps"] == 9594000);
    CHECK(stream["segment_failures"] == 0);
    CHECK(stream["skipped_bytes"] == 0);
}

// --- the evolution frame in probe --------------------------------------------------------------
// PROVISIONAL, owner to confirm (libs/truehd/ERRATA.md, "Atmos, spec v3.6", question 22): no real
// stream carries an evolution frame, so the stream here is the encoder's, with the extra data
// framing it writes around the E-AC-3 container's body holding an OAMD payload from
// iclforge::objects.

namespace {

// The access units that carry extra data in the streams below: six of twelve, at gaps of 2, 1, 3, 2
// and 2 units.
bool carries_extra_data(std::uint64_t index) {
    return index == 0 || index == 2 || index == 3 || index == 6 || index == 8 || index == 10;
}

// Writes the stream a payload source makes: twelve access units of stereo whose extra data is
// `payload(index)` in the units that `carries_extra_data` names.
template <typename Payload>
fs::path write_stream_with(const fs::path& dir, const std::string& name, Payload&& payload) {
    iclforge::truehd::EncoderConfig config;
    config.restart_interval_units = 8;
    config.extra_data = [&payload](std::uint64_t index) {
        return carries_extra_data(index) ? payload(index) : std::vector<std::byte>{};
    };
    auto encoder = iclforge::truehd::Encoder::create(config);
    REQUIRE(encoder.has_value());
    std::vector<std::int32_t> pcm(40 * 12 * 2);
    for (std::size_t i = 0; i < pcm.size(); ++i) {
        pcm[i] = static_cast<std::int32_t>((i * 7919U) % 20000U) - 10000;
    }
    std::vector<std::byte> stream;
    auto units = encoder->encode(pcm);
    REQUIRE(units.has_value());
    auto tail = encoder->flush();
    REQUIRE(tail.has_value());
    for (const auto* batch : {&*units, &*tail}) {
        for (const auto& unit : *batch) {
            stream.insert(stream.end(), unit.bytes.begin(), unit.bytes.end());
        }
    }
    const fs::path path = dir / name;
    std::ofstream out{path, std::ios::binary};
    out.write(reinterpret_cast<const char*>(stream.data()),
              static_cast<std::streamsize>(stream.size()));
    return path;
}

// Six access units carrying an OAMD payload of three dynamic objects in the EMDF container's body.
fs::path write_atmos_like_stream(const fs::path& dir) {
    namespace oba = iclforge::objects::oba;
    namespace emdf = iclforge::objects::emdf;
    oba::Program program;
    program.dynamic_only = true;
    program.lfe = true;
    program.dynamic_objects = 3;
    const std::vector<oba::DynamicObject> objects(3);
    const std::vector<std::byte> oamd = oba::build_payload(program, objects);
    const std::array<emdf::Payload, 1> payloads{{{.id = emdf::kPayloadIdOamd, .bytes = oamd}}};
    const std::vector<std::byte> container = emdf::build_container(payloads, 0);
    const std::vector<std::byte> body(container.begin() + 4, container.end());

    return write_stream_with(dir, "atmos_like.thd", [&body](std::uint64_t) {
        return std::vector<std::byte>(body.begin(), body.end());
    });
}

}  // namespace

TEST_CASE("forge probe reports the evolution frames and the object metadata in them",
          "[forge-cli][truehd][evolution]") {
    const fs::path dir = scratch_dir();
    const fs::path stream = write_atmos_like_stream(dir);
    const fs::path log = dir / "probe_evolution.log";

    SECTION("text") {
        REQUIRE(run_cli("probe \"" + stream.string() + "\"", log) == 0);
        const std::string text = read_text(log);
        CHECK(
            text.find("evolution       6 unit(s) carry extra data, 6 read as an evolution frame") !=
            std::string::npos);
        CHECK(text.find("frames at units 0 to 10, 1 to 3 unit(s) apart") != std::string::npos);
        CHECK(text.find("check nibble 6/6, framing 6/6, parity 6/6") != std::string::npos);
        CHECK(text.find("read as the EMDF container: 6/6 (6 clean)") != std::string::npos);
        CHECK(text.find("payload ids: 11 (x6)") != std::string::npos);
        CHECK(text.find("4 object(s), dynamic-only program with LFE") != std::string::npos);
        CHECK(text.find("3 dynamic") != std::string::npos);
        CHECK(text.find("not verified: the protection bytes and any signature") !=
              std::string::npos);
    }
    SECTION("json") {
        REQUIRE(run_cli("probe \"" + stream.string() + "\" json=1", log) == 0);
        const auto document = nlohmann::json::parse(read_text(log));
        const auto& evolution = document["truehd"]["evolution"];
        CHECK(evolution["provisional"] == true);
        CHECK(evolution["regions"] == 6);
        CHECK(evolution["check_nibble_ok"] == 6);
        CHECK(evolution["framing_ok"] == 6);
        CHECK(evolution["parity_ok"] == 6);
        CHECK(evolution["frames_read"] == 6);
        CHECK(evolution["readings"]["emdf"]["frames"] == 6);
        CHECK(evolution["readings"]["emdf"]["clean_frames"] == 6);
        CHECK(evolution["payload_ids"].size() == 1);
        CHECK(evolution["payload_ids"][0]["id"] == 11);
        CHECK(evolution["payload_ids"][0]["frames"] == 6);
        CHECK(evolution["protection"]["verified"] == false);
        CHECK(evolution["signature_verified"] == false);
        CHECK(evolution["oamd"]["payloads"] == 6);
        CHECK(evolution["oamd"]["unread"] == 0);
        REQUIRE(evolution["oamd"]["programs"].size() == 1);
        const auto& program = evolution["oamd"]["programs"][0];
        CHECK(program["frames"] == 6);
        CHECK(program["object_count"] == 4);
        CHECK(program["dynamic_only"] == true);
        CHECK(program["dynamic_objects"] == 3);
        CHECK(program["bed_channels"][0] == "LFE");
        CHECK(evolution["cadence"]["first_unit"] == 0);
        CHECK(evolution["cadence"]["last_unit"] == 10);
        CHECK(evolution["cadence"]["min_gap_units"] == 1);
        CHECK(evolution["cadence"]["max_gap_units"] == 3);
    }
}

TEST_CASE("forge probe counts a wrong check nibble and a wrong parity byte",
          "[forge-cli][truehd][evolution]") {
    const fs::path dir = scratch_dir();
    const fs::path stream = write_atmos_like_stream(dir);
    std::vector<std::byte> bytes = read_bytes(stream);
    // Unit 0's extra data starts with the check nibble; unit 3's ends the unit with the parity
    // byte.
    iclforge::truehd::ElementaryReader reader(bytes);
    int index = 0;
    while (const auto unit = reader.next()) {
        const auto parsed = iclforge::truehd::parse_access_unit(*unit, 1, true);
        REQUIRE(parsed.has_value());
        if (index == 0) {
            REQUIRE(parsed->extra_data.has_value());
            bytes[static_cast<std::size_t>(parsed->extra_data->bytes.data() - bytes.data())] ^=
                std::byte{0x10};
        }
        if (index == 3) {
            REQUIRE(parsed->extra_data.has_value());
            bytes[static_cast<std::size_t>(parsed->extra_data->bytes.data() - bytes.data()) +
                  parsed->extra_data->bytes.size() - 1] ^= std::byte{0x5A};
        }
        ++index;
    }
    const fs::path damaged = dir / "atmos_like_damaged.thd";
    {
        std::ofstream out{damaged, std::ios::binary};
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    const fs::path log = dir / "probe_damaged_evolution.log";
    REQUIRE(run_cli("probe \"" + damaged.string() + "\" json=1", log) == 0);
    const auto document = nlohmann::json::parse(read_text(log));
    const auto& evolution = document["truehd"]["evolution"];
    CHECK(evolution["regions"] == 6);
    CHECK(evolution["check_nibble_ok"] == 5);
    CHECK(evolution["parity_ok"] == 5);
    CHECK(evolution["framing_ok"] == 6);
    // The checks are reported, not enforced: every frame still reads and the exit status is 0.
    CHECK(evolution["frames_read"] == 6);
}

TEST_CASE("forge probe tells the two readings of the container apart",
          "[forge-cli][truehd][evolution]") {
    // A frame written in the coding of the letter of TH spec v3.6 section 15.4
    // (tools/references/truehd_evolution.py): the EMDF coding does not read it cleanly, the other
    // does.
    const fs::path dir = scratch_dir();
    std::ifstream vectors_file{fs::path{ICLFORGE_TRUEHD_FIXTURE_DIR} / "evolution" /
                               "vectors.json"};
    REQUIRE(vectors_file.good());
    const auto vectors = nlohmann::json::parse(vectors_file);
    std::vector<std::byte> payload;
    for (const auto& vector : vectors["vectors"]) {
        if (vector["name"] == "spec36_one_oamd_payload") {
            const std::string text = vector["extra_data"];
            std::vector<std::byte> region;
            for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
                region.push_back(
                    static_cast<std::byte>(std::stoul(text.substr(i, 2), nullptr, 16)));
            }
            const auto extra = iclforge::truehd::read_extra_data(region);
            REQUIRE(extra.has_value());
            REQUIRE(extra->framing_ok);
            payload.assign(extra->evolution_payload.begin(), extra->evolution_payload.end());
        }
    }
    REQUIRE_FALSE(payload.empty());
    const fs::path stream =
        write_stream_with(dir, "letter_of_15_4.thd", [&payload](std::uint64_t) { return payload; });
    const fs::path log = dir / "probe_letter.log";
    REQUIRE(run_cli("probe \"" + stream.string() + "\" json=1", log) == 0);
    const auto document = nlohmann::json::parse(read_text(log));
    const auto& evolution = document["truehd"]["evolution"];
    CHECK(evolution["regions"] == 6);
    CHECK(evolution["readings"]["spec36"]["clean_frames"] == 6);
    CHECK(evolution["readings"]["emdf"]["clean_frames"] == 0);
    REQUIRE(evolution["payload_ids"].size() == 1);
    CHECK(evolution["payload_ids"][0]["id"] == 11);
    CHECK(evolution["payload_ids"][0]["frames"] == 6);
    // 23 bytes that are not object audio metadata: counted, not read.
    CHECK(evolution["oamd"]["payloads"] == 6);
    CHECK(evolution["oamd"]["unread"] == 6);
}

TEST_CASE("forge probe says so when there is no extra data and when it is not a frame",
          "[forge-cli][truehd][evolution]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "probe_no_evolution.log";
    REQUIRE(run_cli("probe \"" + fixture("truehd_m51_s24.thd").string() + "\" json=1", log) == 0);
    const auto none = nlohmann::json::parse(read_text(log));
    CHECK(none["truehd"]["evolution"]["regions"] == 0);
    CHECK(none["truehd"]["evolution"]["provisional"] == true);
    REQUIRE(run_cli("probe \"" + fixture("truehd_m51_s24.thd").string() + "\"", log) == 0);
    CHECK(read_text(log).find("evolution") == std::string::npos);

    // Opaque bytes in the extra data (the hand-built hb_extra_data): framed and checked, no frame.
    const fs::path opaque =
        fs::path{ICLFORGE_TRUEHD_FIXTURE_DIR} / "handbuilt" / "hb_extra_data.thd";
    REQUIRE(run_cli("probe \"" + opaque.string() + "\" json=1", log) == 0);
    const auto document = nlohmann::json::parse(read_text(log));
    const auto& evolution = document["truehd"]["evolution"];
    CHECK(evolution["regions"] == 20);
    CHECK(evolution["check_nibble_ok"] == 20);
    CHECK(evolution["parity_ok"] == 20);
    CHECK(evolution["readings"]["emdf"]["clean_frames"] == 0);
    CHECK(evolution["oamd"]["payloads"] == 0);
    CHECK(evolution["signature_verified"] == false);
}

// --- detail=evolution, detail=structure, detail=format -----------------------------------------
// The owner's check on a disc's stream (libs/truehd/ERRATA.md, "Atmos, spec v3.6"): what the
// evolution frames are made of, shape by shape, with any Thrift payload walked by field id, type
// and length.

namespace {

// A Thrift Binary struct shaped like a signature envelope, with values that must never be printed:
// field 1 a struct { 1: list<byte> (32), 2: string, 3: i32, 4: list<struct> (2) }, field 2 a struct
// { 1: map<string, list<byte>> (1) }.
constexpr std::string_view kSecretString = "do-not-print-this-string";

std::vector<std::byte> secret_thrift() {
    namespace thrift = iclforge::base::crypto::thrift;
    thrift::Writer w;
    w.field_struct(1);
    const std::vector<std::byte> digest(32, std::byte{0xC3});
    w.field_byte_list(1, digest);
    w.field_string(2, kSecretString);
    w.field_i32(3, 0x5EC12E7);
    w.field(thrift::Type::kList, 4);
    w.list_header(thrift::Type::kStruct, 2);
    for (int i = 0; i < 2; ++i) {
        w.field_i32(1, i);
        w.stop();
    }
    w.stop();
    w.field_struct(2);
    w.field(thrift::Type::kMap, 1);
    w.map_header(thrift::Type::kString, thrift::Type::kList, 1);
    w.string("r");
    w.byte_list(digest);
    w.stop();
    w.stop();
    return w.take();
}

// Six access units: the first carries an OAMD payload (id 11) and a second payload (id 15) that is
// the Thrift struct above; the others carry the OAMD payload alone.
fs::path write_signed_like_stream(const fs::path& dir) {
    namespace oba = iclforge::objects::oba;
    namespace emdf = iclforge::objects::emdf;
    oba::Program program;
    program.dynamic_only = true;
    program.lfe = true;
    program.dynamic_objects = 3;
    const std::vector<oba::DynamicObject> objects(3);
    const std::vector<std::byte> oamd = oba::build_payload(program, objects);
    const std::vector<std::byte> thrift = secret_thrift();
    const std::array<emdf::Payload, 2> both{
        {{.id = emdf::kPayloadIdOamd, .bytes = oamd}, {.id = 15, .bytes = thrift}}};
    const std::array<emdf::Payload, 1> alone{{{.id = emdf::kPayloadIdOamd, .bytes = oamd}}};
    const std::vector<std::byte> first = emdf::build_container(both, 0);
    const std::vector<std::byte> rest = emdf::build_container(alone, 0);
    // Every other frame after the first carries one object more, so a shape's payloads differ in
    // size.
    oba::Program bigger = program;
    bigger.dynamic_objects = 4;
    const std::vector<oba::DynamicObject> more_objects(4);
    const std::vector<std::byte> larger_oamd = oba::build_payload(bigger, more_objects);
    const std::array<emdf::Payload, 1> alone_larger{
        {{.id = emdf::kPayloadIdOamd, .bytes = larger_oamd}}};
    const std::vector<std::byte> rest_larger = emdf::build_container(alone_larger, 0);
    return write_stream_with(dir, "signed_like.thd", [&](std::uint64_t index) {
        const auto& container = index == 0 ? first : (index % 3 == 0 ? rest_larger : rest);
        return std::vector<std::byte>(container.begin() + 4, container.end());
    });
}

}  // namespace

TEST_CASE("forge probe detail=evolution walks the evolution frames and the Thrift payload",
          "[forge-cli][truehd][evolution]") {
    const fs::path dir = scratch_dir();
    const fs::path stream = write_signed_like_stream(dir);
    const fs::path log = dir / "probe_detail_evolution.log";

    SECTION("json") {
        REQUIRE(run_cli("probe \"" + stream.string() + "\" detail=evolution json=1", log) == 0);
        const std::string text = read_text(log);
        // Structure only: not one value of the Thrift struct, the digest or the string is printed.
        CHECK(text.find("do-not-print") == std::string::npos);
        CHECK(text.find("c3c3c3") == std::string::npos);
        CHECK(text.find("5ec12e7") == std::string::npos);
        const auto document = nlohmann::json::parse(text);
        const auto& detail = document["truehd"]["evolution"]["detail"];
        CHECK(detail["frames_total"] == 6);
        REQUIRE(detail["frames"].size() == 6);
        const auto& first = detail["frames"][0];
        CHECK(first["unit"] == 0);
        CHECK(first["check_nibble_ok"] == true);
        CHECK(first["parity_ok"] == true);
        CHECK(first["reading"] == "emdf");
        CHECK(first["version"] == 0);
        CHECK(first["key_id"] == 0);
        REQUIRE(first["payloads"].size() == 2);
        CHECK(first["payloads"][0]["id"] == 11);
        CHECK(first["payloads"][1]["id"] == 15);
        CHECK(first["payloads"][1]["config"]["frame_aligned"] == true);
        CHECK(first["payloads"][1]["config"]["group_id"] == 0);
        CHECK(first["primary_protection_code"] == 2);
        CHECK(first["secondary_protection_code"] == 1);
        CHECK(detail["frames"][1]["payloads"].size() == 1);

        // Two shapes: the first frame (a signature once), and the other five (OAMD alone).
        REQUIRE(detail["shapes"].size() == 2);
        const auto& once = detail["shapes"][0];
        CHECK(once["frames"] == 1);
        CHECK(once["payload_ids"] == nlohmann::json::array({11, 15}));
        const auto& alone = detail["shapes"][1];
        CHECK(alone["frames"] == 5);
        CHECK(alone["payload_ids"] == nlohmann::json::array({11}));
        CHECK(alone["thrift_walks"].empty());
        CHECK(alone["payload_bytes"][0]["min"].get<int>() <
              alone["payload_bytes"][0]["max"].get<int>());

        REQUIRE(once["thrift_walks"].size() == 1);
        const auto& walk = once["thrift_walks"][0];
        CHECK(walk["payload_id"] == 15);
        CHECK(walk["walk"]["found"] == true);
        CHECK(walk["walk"]["offset"] == 0);
        CHECK(walk["walk"]["consumed"] == walk["walk"]["payload_bytes"]);
        const auto& fields = walk["walk"]["fields"];
        REQUIRE(fields.size() == 2);
        CHECK(fields[0]["id"] == 1);
        CHECK(fields[0]["type"] == "struct");
        const auto& inner = fields[0]["fields"];
        REQUIRE(inner.size() == 4);
        CHECK(inner[0]["type"] == "list");
        CHECK(inner[0]["element"] == "byte");
        CHECK(inner[0]["count"] == 32);
        CHECK(inner[1]["type"] == "string");
        CHECK(inner[1]["count"] == kSecretString.size());
        CHECK(inner[2]["type"] == "i32");
        CHECK(inner[2].contains("count") == false);
        CHECK(inner[3]["element"] == "struct");
        CHECK(inner[3]["count"] == 2);
        CHECK(fields[1]["fields"][0]["type"] == "map");
        CHECK(fields[1]["fields"][0]["key"] == "string");
        CHECK(fields[1]["fields"][0]["count"] == 1);
        // detail=evolution adds no structure section.
        CHECK_FALSE(document["truehd"].contains("structure"));
    }
    SECTION("text") {
        REQUIRE(run_cli("probe \"" + stream.string() + "\" detail=evolution", log) == 0);
        const std::string text = read_text(log);
        CHECK(text.find("frames in detail (the first 6 of 6)") != std::string::npos);
        CHECK(text.find("shape 1: 1 frame(s), units 0 to 0, emdf, payload ids [11,15]") !=
              std::string::npos);
        CHECK(text.find("shape 2: 5 frame(s)") != std::string::npos);
        CHECK(text.find("a Thrift struct reads at offset 0") != std::string::npos);
        CHECK(text.find("field 4 list of struct x2") != std::string::npos);
        CHECK(text.find("do-not-print") == std::string::npos);
        CHECK(text.find("shape 1") != std::string::npos);
        CHECK(text.find("stream syntax") == std::string::npos);
    }
}

TEST_CASE("forge probe detail=structure reports the headers, the decode check and the tails",
          "[forge-cli][truehd][evolution]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "probe_detail_structure.log";
    REQUIRE(
        run_cli("probe \"" + fixture("truehd_m51_s24.thd").string() + "\" detail=structure json=1",
                log) == 0);
    const auto document = nlohmann::json::parse(read_text(log));
    const auto& structure = document["truehd"]["structure"];
    REQUIRE(structure["major_syncs"].size() >= 1);
    CHECK(structure["major_syncs"][0]["size_bytes"] == 28);
    CHECK(structure["major_syncs"][0]["substreams"] == 2);
    CHECK(structure["major_syncs"][0]["extra_channel_meaning"] == false);
    REQUIRE(structure["restart_headers"].size() == 2);
    CHECK(structure["restart_headers"][0]["substream"] == 0);
    CHECK(structure["restart_headers"][0]["syncs"][0]["sync"] == "0x31EA");
    CHECK(structure["restart_headers"][0]["tail_16_bits"][0]["value"] == "0x0000");
    CHECK(structure["restart_headers"][0]["failures"].empty());
    const auto& decode = structure["decode"];
    CHECK(decode["units"] == 300);
    CHECK(decode["lossless_check_failures"] == 0);
    CHECK(decode["lossless_checks_ok"].get<int>() >= 1);
    CHECK(decode["errors"].empty());
    CHECK(decode["matrices"]["matrices_with_lsb_bypass"] == 0);
    REQUIRE(decode["segment_tails"].size() == 2);
    CHECK(decode["segment_tails"][0]["segments"] == 300);
    CHECK(decode["segment_tails"][0]["terminator_b_at_once"] == 0);
    CHECK_FALSE(document["truehd"]["evolution"].contains("detail"));

    // The hand-built 16-channel stream: terminatorB after substream 3, restart sync 0x31EC.
    const fs::path sixteen =
        fs::path{ICLFORGE_TRUEHD_FIXTURE_DIR} / "handbuilt" / "hb_sixteen_channels.thd";
    REQUIRE(run_cli("probe \"" + sixteen.string() + "\" detail=structure json=1", log) == 0);
    const auto wide = nlohmann::json::parse(read_text(log))["truehd"]["structure"];
    REQUIRE(wide["restart_headers"].size() == 4);
    CHECK(wide["restart_headers"][3]["syncs"][0]["sync"] == "0x31EC");
    const auto& tails = wide["decode"]["segment_tails"];
    REQUIRE(tails.size() == 4);
    CHECK(tails[3]["terminator_b_at_once"] == tails[3]["segments"]);
    CHECK(tails[0]["terminator_b_at_once"] == 0);

    // The hand-built stream with LSB bypass, and the text form.
    const fs::path bypass =
        fs::path{ICLFORGE_TRUEHD_FIXTURE_DIR} / "handbuilt" / "hb_lsb_bypass.thd";
    REQUIRE(run_cli("probe \"" + bypass.string() + "\" detail=structure", log) == 0);
    const std::string text = read_text(log);
    CHECK(text.find("stream syntax") != std::string::npos);
    CHECK(text.find("matrices with lsb_bypass: ") != std::string::npos);
    CHECK(text.find("matrices with lsb_bypass: 0") == std::string::npos);
    CHECK(text.find("lossless check ") != std::string::npos);
    CHECK(text.find("terminatorB at once 0") != std::string::npos);
}

TEST_CASE("forge probe detail=format is both, and the TrueHD details are refused for other streams",
          "[forge-cli][truehd][evolution]") {
    const fs::path dir = scratch_dir();
    const fs::path stream = write_signed_like_stream(dir);
    const fs::path log = dir / "probe_detail_format.log";
    REQUIRE(run_cli("probe \"" + stream.string() + "\" detail=format json=1", log) == 0);
    const auto document = nlohmann::json::parse(read_text(log));
    CHECK(document["truehd"]["evolution"].contains("detail"));
    CHECK(document["truehd"].contains("structure"));
    REQUIRE(run_cli("probe \"" + stream.string() + "\" detail=format", log) == 0);
    const std::string text = read_text(log);
    CHECK(text.find("frames in detail") != std::string::npos);
    CHECK(text.find("stream syntax") != std::string::npos);

    // Not a TrueHD stream: refused by name, exit 1. And a value probe does not know.
    const fs::path ec3 =
        fs::path{ICLFORGE_GOLDEN_AUDIO_DIR} / "reference_51_eac3_448k_cplbndstrce0.ec3";
    CHECK(run_cli("probe \"" + ec3.string() + "\" detail=evolution", log) == 1);
    CHECK(read_text(log).find("describes TrueHD and MLP streams") != std::string::npos);
    CHECK(run_cli("probe \"" + stream.string() + "\" detail=everything", log) == 1);
    CHECK(read_text(log).find("detail must be frames, blocks, evolution, structure, format, checks, rate or matrix") !=
          std::string::npos);
}

TEST_CASE("forge probe exits 1 on a damaged TrueHD stream", "[forge-cli][truehd]") {
    const fs::path dir = scratch_dir();
    const fs::path bad = damaged_copy("truehd_m51_s16.thd", dir);
    const fs::path log = dir / "probe_damaged.log";
    CHECK(run_cli("probe \"" + bad.string() + "\" json=1", log) == 1);
    const auto document = nlohmann::json::parse(read_text(log));
    CHECK(document["truehd"]["segment_failures"].get<int>() >= 1);
}

TEST_CASE("forge probe json=1 of a TrueHD or MLP stream is valid JSON in every container",
          "[forge-cli][truehd]") {
    // The TrueHD report wrote the key "container" itself and then called the writer that writes it
    // again, so a stream in Matroska, MP4 or a transport stream gave a document no parser reads.
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "container_json.log";
    for (const auto& item : fixture_list()) {
        const std::string name = item["name"];
        const std::string input = fixture(item["file"]).string();
        DYNAMIC_SECTION(name + " bare") {
            REQUIRE(run_cli("probe \"" + input + "\" json=1", log) == 0);
            const auto document = nlohmann::json::parse(read_text(log));
            CHECK(document["container"].is_null());
            CHECK(document["truehd"]["codec"] == item["codec"]);
        }
        for (const std::string container : {"mkv", "mp4", "ts"}) {
            DYNAMIC_SECTION(name + " in " + container) {
                const fs::path file = dir / (name + "_json." + container);
                REQUIRE(run_cli(container + " \"" + input + "\" \"" + file.string() + "\"", log) ==
                        0);
                REQUIRE(run_cli("probe \"" + file.string() + "\" json=1", log) == 0);
                const auto document = nlohmann::json::parse(read_text(log));
                CHECK(document["schema"] == "iclforge.probe/1");
                REQUIRE(document["container"].is_object());
                CHECK(document["container"]["format"].is_string());
                CHECK(document["truehd"]["codec"] == item["codec"]);
                CHECK(document["truehd"]["access_units"] == item["access_units"]);
                CHECK(document["truehd"]["sample_rate"] == item["sample_rate"]);
            }
        }
    }
}

namespace {

// Whether any object of the document names a key twice. nlohmann::json keeps the last of two and
// says nothing, so the parser's callback watches the keys of each object as they arrive.
bool repeats_a_key(const std::string& text) {
    std::vector<std::set<std::string>> keys;
    bool repeated = false;
    const nlohmann::json::parser_callback_t callback =
        [&keys, &repeated](int, nlohmann::json::parse_event_t event, nlohmann::json& parsed) {
            switch (event) {
                case nlohmann::json::parse_event_t::object_start:
                    keys.emplace_back();
                    break;
                case nlohmann::json::parse_event_t::key:
                    repeated = !keys.back().insert(parsed.get<std::string>()).second || repeated;
                    break;
                case nlohmann::json::parse_event_t::object_end:
                    keys.pop_back();
                    break;
                default:
                    break;
            }
            return true;
        };
    const nlohmann::json parsed = nlohmann::json::parse(text, callback);
    return repeated || parsed.is_discarded();
}

}  // namespace

TEST_CASE("forge probe json=1 of a stream with evolution frames is valid JSON in every container",
          "[forge-cli][truehd][evolution]") {
    // The container member is written by the probe's container writer and the evolution report by
    // the TrueHD report; detail=evolution, structure and format add members of their own. Each
    // document has to parse, name no key twice, and carry both objects.
    REQUIRE(repeats_a_key(R"({"container": null, "container": {"format": "mp4"}})"));
    REQUIRE_FALSE(repeats_a_key(R"({"a": {"a": 1}, "b": [{"a": 1}, {"a": 2}], "c": {"a": 3}})"));
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "container_evolution_json.log";
    const std::array<std::pair<std::string, fs::path>, 2> streams{
        {{"atmos_like", write_atmos_like_stream(dir)},
         {"signed_like", write_signed_like_stream(dir)}}};
    for (const auto& [name, stream] : streams) {
        for (const std::string container : {"thd", "mkv", "mp4", "ts"}) {
            fs::path input = stream;
            if (container != "thd") {
                input = dir / (name + "_evolution." + container);
                REQUIRE(run_cli(container + " \"" + stream.string() + "\" \"" + input.string() +
                                    "\"",
                                log) == 0);
            }
            for (const std::string detail : {"", " detail=evolution", " detail=structure",
                                             " detail=format"}) {
                DYNAMIC_SECTION(name + " in " + container + detail) {
                    REQUIRE(run_cli("probe \"" + input.string() + "\" json=1" + detail, log) == 0);
                    const std::string text = read_text(log);
                    CHECK_FALSE(repeats_a_key(text));
                    const auto document = nlohmann::json::parse(text);
                    CHECK(document["container"].is_object() == (container != "thd"));
                    REQUIRE(document["truehd"]["evolution"].is_object());
                    CHECK(document["truehd"]["evolution"]["regions"] == 6);
                    CHECK(document["truehd"]["evolution"]["provisional"] == true);
                }
            }
        }
    }
}

// --- truehd-encode -----------------------------------------------------------------------------
// The encoder is held to FFmpeg's strict decode in libs/truehd/tests and
// tools/ci/run_codec_matrix.sh; what is held here is the command: the WAV it reads (its channel
// mask above all), its options, its containers and its refusals, through the real binary.

namespace {

void put_le(std::vector<std::byte>& out, std::uint32_t value, int width) {
    for (int i = 0; i < width; ++i) {
        out.push_back(static_cast<std::byte>((value >> (8U * static_cast<unsigned>(i))) & 0xFFU));
    }
}

// A 24-bit WAVE_FORMAT_EXTENSIBLE file with `mask` as its dwChannelMask, as `forge decode` writes.
void write_wav(const fs::path& path, std::uint32_t rate, std::uint32_t channels, std::uint32_t mask,
               const std::vector<std::int32_t>& samples) {
    std::vector<std::byte> out;
    const auto text = [&out](const char* s) {
        for (; *s != '\0'; ++s) {
            out.push_back(static_cast<std::byte>(*s));
        }
    };
    const auto data_bytes = static_cast<std::uint32_t>(samples.size() * 3);
    text("RIFF");
    put_le(out, 60 + data_bytes, 4);
    text("WAVEfmt ");
    put_le(out, 40, 4);
    put_le(out, 0xFFFE, 2);
    put_le(out, channels, 2);
    put_le(out, rate, 4);
    put_le(out, rate * channels * 3, 4);
    put_le(out, channels * 3, 2);
    put_le(out, 24, 2);
    put_le(out, 22, 2);
    put_le(out, 24, 2);
    put_le(out, mask, 4);
    constexpr std::array<std::uint8_t, 16> kPcmSubformat{0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                         0x10, 0x00, 0x80, 0x00, 0x00, 0xAA,
                                                         0x00, 0x38, 0x9B, 0x71};
    for (const std::uint8_t b : kPcmSubformat) {
        out.push_back(static_cast<std::byte>(b));
    }
    text("data");
    put_le(out, data_bytes, 4);
    for (const std::int32_t sample : samples) {
        put_le(out, static_cast<std::uint32_t>(sample) & 0xFFFFFFU, 3);
    }
    std::ofstream file{path, std::ios::binary};
    file.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
}

// The WAV at `path` with its channel mask replaced.
void patch_mask(const fs::path& path, std::uint32_t mask) {
    std::vector<std::byte> bytes = read_bytes(path);
    for (std::size_t i = 0; i < 4; ++i) {
        bytes[40 + i] = static_cast<std::byte>((mask >> (8U * i)) & 0xFFU);
    }
    std::ofstream out{path, std::ios::binary};
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

// The channel mask a WAVE_FORMAT_EXTENSIBLE file states.
std::uint32_t channel_mask_of(const fs::path& path) {
    return static_cast<std::uint32_t>(le(read_bytes(path), 40, 4));
}

std::string digest_of(const Wav& wav) {
    return hex(iclforge::base::crypto::sha256(wav.s32le));
}

}  // namespace

TEST_CASE("a TrueHD stream decoded, encoded and decoded again gives the same PCM",
          "[forge-cli][truehd][truehd-encode]") {
    const fs::path dir = scratch_dir();
    for (const auto& item : fixture_list()) {
        if (item["codec"] != "truehd") {
            continue;  // this case is about TrueHD
        }
        const std::string name = item["name"];
        DYNAMIC_SECTION(name) {
            const fs::path first = dir / (name + "_first.wav");
            const fs::path stream = dir / (name + "_loop.thd");
            const fs::path second = dir / (name + "_second.wav");
            const fs::path log = dir / (name + "_loop.log");
            REQUIRE(run_cli("decode \"" + fixture(item["file"]).string() + "\" \"" +
                                first.string() + "\"",
                            log) == 0);
            REQUIRE(run_cli("truehd-encode \"" + first.string() + "\" \"" + stream.string() +
                                "\" verify",
                            log) == 0);
            CHECK(read_text(log).find("verified: ") != std::string::npos);
            REQUIRE(run_cli("decode \"" + stream.string() + "\" \"" + second.string() + "\"",
                            log) == 0);
            const Wav wav = read_wav(second);
            CHECK(wav.channels == item["channels"].get<std::uint32_t>());
            CHECK(wav.rate == item["sample_rate"].get<std::uint32_t>());
            CHECK(wav.mask == read_wav(first).mask);
            CHECK(digest_of(wav) == item["pcm_sha256"].get<std::string>());
        }
    }
}

TEST_CASE("truehd-encode reads the speakers of the WAV's channel mask",
          "[forge-cli][truehd][truehd-encode]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "mask.log";
    const fs::path source = dir / "mask_51.wav";
    REQUIRE(run_cli("decode \"" + fixture("truehd_m51_s24.thd").string() + "\" \"" +
                        source.string() + "\"",
                    log) == 0);
    const std::string expected = digest_of(read_wav(source));

    SECTION("a 5.1 file whose surrounds are the back pair is coded as L R C LFE Ls Rs") {
        patch_mask(source, 0x3F);  // FL FR FC LFE BL BR
        const fs::path stream = dir / "mask_51_back.thd";
        const fs::path out = dir / "mask_51_back.wav";
        REQUIRE(run_cli("truehd-encode \"" + source.string() + "\" \"" + stream.string() + "\"",
                        log) == 0);
        REQUIRE(run_cli("decode \"" + stream.string() + "\" \"" + out.string() + "\"", log) == 0);
        CHECK(read_text(log).find("(L R C LFE Ls Rs)") != std::string::npos);
        CHECK(digest_of(read_wav(out)) == expected);
    }

    SECTION("a mask that names a different number of speakers than the file has is a warning") {
        patch_mask(source, 0x7);
        const fs::path stream = dir / "mask_51_warn.thd";
        REQUIRE(run_cli("truehd-encode \"" + source.string() + "\" \"" + stream.string() + "\"",
                        log) == 0);
        CHECK(read_text(log).find(
                  "warning: the WAV's channel mask names 3 speakers for 6 channels") !=
              std::string::npos);
    }

    SECTION("a speaker TrueHD has no channel for is refused") {
        patch_mask(source, 0x1F | (1U << 15));  // top back left in place of the right surround
        const fs::path stream = dir / "mask_51_top.thd";
        CHECK(run_cli("truehd-encode \"" + source.string() + "\" \"" + stream.string() + "\"",
                      log) == kExitInput);
        CHECK(read_text(log).find("has no channel for") != std::string::npos);
    }

    SECTION(
        "a 7.1 file in WAV order (back pair, then side pair) is coded with the sides as Ls Rs") {
        constexpr std::size_t kFrames = 4800;
        std::vector<std::int32_t> samples;
        std::uint32_t state = 12345;
        for (std::size_t n = 0; n < kFrames; ++n) {
            for (std::int32_t c = 0; c < 8; ++c) {
                state = state * 1664525U + 1013904223U;
                samples.push_back(static_cast<std::int32_t>(state >> 9U) - (1 << 22) + c * 1000);
            }
        }
        const fs::path wav = dir / "mask_71.wav";
        write_wav(wav, 48000, 8, 0x63F, samples);  // FL FR FC LFE BL BR SL SR
        const fs::path stream = dir / "mask_71.thd";
        const fs::path out = dir / "mask_71_out.wav";
        REQUIRE(run_cli("truehd-encode \"" + wav.string() + "\" \"" + stream.string() + "\" verify",
                        log) == 0);
        REQUIRE(run_cli("decode \"" + stream.string() + "\" \"" + out.string() + "\"", log) == 0);
        // The stream has L R C LFE Ls Rs Lrs Rrs; decode writes the WAV's own order and states it.
        CHECK(read_text(log).find("(L R C LFE Lrs Rrs Ls Rs)") != std::string::npos);
        const Wav decoded = read_wav(out);
        REQUIRE(decoded.channels == 8);
        CHECK(channel_mask_of(out) == 0x63F);
        REQUIRE(decoded.s32le.size() == samples.size() * 4);
        bool equal = true;
        for (std::size_t n = 0; n < kFrames && equal; ++n) {
            for (std::size_t c = 0; c < 8 && equal; ++c) {
                const auto got =
                    static_cast<std::int32_t>(le(decoded.s32le, (n * 8 + c) * 4, 4)) >> 8;
                equal = got == samples[n * 8 + c];
            }
        }
        CHECK(equal);
    }
}

TEST_CASE("truehd-encode options, containers and refusals", "[forge-cli][truehd][truehd-encode]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "options.log";
    const fs::path source = dir / "options_51.wav";
    REQUIRE(run_cli("decode \"" + fixture("truehd_m51_s24.thd").string() + "\" \"" +
                        source.string() + "\"",
                    log) == 0);
    const std::string expected = digest_of(read_wav(source));
    const std::string in = "\"" + source.string() + "\" ";

    SECTION("every option still gives the samples back") {
        const fs::path stream = dir / "options.thd";
        const fs::path out = dir / "options_out.wav";
        REQUIRE(run_cli("truehd-encode " + in + "\"" + stream.string() +
                            "\" truehd-downmix=standard truehd-downmix-gains=-6,-6,off,-6 "
                            "truehd-restart=8 truehd-fir-order=2 truehd-matrix=off "
                            "truehd-stereo-mode=ltrt truehd-peak-rate=18000 "
                            "truehd-rate-check=lenient verify",
                        log) == 0);
        REQUIRE(run_cli("decode \"" + stream.string() + "\" \"" + out.string() + "\"", log) == 0);
        CHECK(digest_of(read_wav(out)) == expected);
        REQUIRE(run_cli("decode \"" + stream.string() + "\" \"" + out.string() +
                            "\" truehd-presentation=2ch",
                        log) == 0);
        CHECK(read_wav(out).channels == 2);
    }

    SECTION("Matroska, MP4 and a Blu-ray transport stream carry the stream") {
        for (const std::string container : {"mkv", "mp4", "ts"}) {
            const fs::path file = dir / ("options." + container);
            const fs::path out = dir / ("options_" + container + ".wav");
            REQUIRE(run_cli("truehd-encode " + in + "\"" + file.string() + "\"", log) == 0);
            REQUIRE(run_cli("decode \"" + file.string() + "\" \"" + out.string() + "\"", log) == 0);
            CHECK(digest_of(read_wav(out)) == expected);
        }
    }

    SECTION("a .mlp name gives an MLP stream that decodes to the same samples") {
        const fs::path stream = dir / "options.mlp";
        const fs::path out = dir / "options_mlp.wav";
        REQUIRE(run_cli("truehd-encode " + in + "\"" + stream.string() + "\" verify", log) == 0);
        const std::vector<std::byte> bytes = read_bytes(stream);
        REQUIRE(bytes.size() > 24);
        CHECK(bytes[7] == std::byte{0xBB});  // 0xF8726FBB after the unit's four byte header
        CHECK(bytes[8] == std::byte{0x2F});  // 24 bit words, one group
        REQUIRE(run_cli("decode \"" + stream.string() + "\" \"" + out.string() + "\"", log) == 0);
        CHECK(digest_of(read_wav(out)) == expected);

        // A 16 bit source is declared as 16 bit words.
        const fs::path narrow = dir / "options_16.wav";
        REQUIRE(run_cli("decode \"" + fixture("mlp_quad_s16.mlp").string() + "\" \"" +
                            narrow.string() + "\"",
                        log) == 0);
        REQUIRE(run_cli("truehd-encode \"" + narrow.string() + "\" \"" + stream.string() + "\"",
                        log) == 0);
        CHECK(read_bytes(stream)[8] == std::byte{0x0F});
        REQUIRE(run_cli("decode \"" + stream.string() + "\" \"" + out.string() + "\"", log) == 0);
        CHECK(digest_of(read_wav(out)) == digest_of(read_wav(narrow)));
    }

    SECTION("the bare stream on stdout is the file") {
        const fs::path stream = dir / "options_file.thd";
        const fs::path piped = dir / "options_stdout.thd";
        REQUIRE(run_cli("truehd-encode " + in + "\"" + stream.string() + "\"", log) == 0);
        const std::string command = "\"" + std::string(ICLFORGE_CLI_EXE) + "\" truehd-encode " +
                                    in + "- quiet > \"" + piped.string() + "\"";
        REQUIRE(iclforge::test::platform::run_shell(command) == 0);
        CHECK(read_bytes(piped) == read_bytes(stream));
    }

    SECTION("a name, an option or a rate the encoder cannot write is a usage error") {
        // MLP has no downmix presentation and no channel meaning to write.
        CHECK(run_cli("truehd-encode " + in + "\"" + (dir / "refused.mlp").string() +
                          "\" truehd-downmix=standard",
                      log) == kExitUsage);
        CHECK(read_text(log).find("without the downmix") != std::string::npos);
        CHECK(run_cli("truehd-encode " + in + "\"" + (dir / "refused.mlp").string() +
                          "\" truehd-dialnorm-2ch=31",
                      log) == kExitUsage);
        CHECK(read_text(log).find("no channel meaning") != std::string::npos);
        CHECK(run_cli("truehd-encode " + in + "\"" + (dir / "refused.wav").string() + "\"", log) ==
              kExitUsage);
        const std::string out = "\"" + (dir / "refused.thd").string() + "\" ";
        CHECK(run_cli("truehd-encode " + in + out + "truehd-restart=7", log) == kExitUsage);
        CHECK(run_cli("truehd-encode " + in + out + "truehd-downmix=full", log) == kExitUsage);
        CHECK(run_cli("truehd-encode " + in + out + "truehd-downmix-gains=-3,-3,off", log) ==
              kExitUsage);
        CHECK(run_cli("truehd-encode " + in + out + "truehd-fir-order=9", log) == kExitUsage);
        CHECK(run_cli("decode " + in + out + "truehd-restart=8", log) == kExitUsage);
    }
}

// A Blu-ray remux has its TrueHD track first. The commands that read TrueHD take it, as the first
// track of the file; the commands that do not (qc, transcode and the rest) take the AC-3 or E-AC-3
// track after it, where they played it before TrueHD tracks were read, and refuse a file with
// TrueHD alone by name.
TEST_CASE("a command that does not read TrueHD takes the track after a TrueHD one",
          "[forge-cli][truehd]") {
    namespace mt = iclforge::test::multi_track;
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "remux.log";
    const std::vector<std::byte> truehd = read_bytes(fixture("truehd_m51_s24.thd"));
    const std::vector<std::byte> eac3 = read_bytes(
        fs::path{ICLFORGE_GOLDEN_AUDIO_DIR} / "reference_51_eac3_448k_cplbndstrce0.ec3");
    const auto scanned = iclforge::ac3::io::scan(eac3);
    REQUIRE(scanned.has_value());
    const auto truehd_units = mt::split_truehd(truehd);
    REQUIRE(truehd_units.size() > 3);

    const auto write = [&dir](const std::string& name, const std::vector<std::byte>& bytes) {
        const fs::path path = dir / name;
        std::ofstream out{path, std::ios::binary};
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        REQUIRE(out.good());
        return path;
    };
    const std::array<mt::Track, 2> both{
        mt::Track{.codec = mt::Codec::kTruehd, .units = truehd_units},
        mt::Track{.codec = mt::Codec::kEac3, .units = scanned->access_units}};
    const std::array<mt::Track, 1> alone{
        mt::Track{.codec = mt::Codec::kTruehd, .units = truehd_units}};
    const fs::path remux = write("remux.mkv", mt::matroska_file(both));
    const fs::path truehd_only = write("truehd_only.mkv", mt::matroska_file(alone));

    SECTION("probe reads the first track, TrueHD") {
        REQUIRE(run_cli("probe \"" + remux.string() + "\"", log) == 0);
        const std::string text = read_text(log);
        CHECK(text.find("codec           TrueHD") != std::string::npos);
        CHECK(text.find("other tracks    audio track 2 'A_EAC3'") != std::string::npos);
    }

    SECTION("qc measures the E-AC-3 track") {
        REQUIRE(run_cli("qc \"" + remux.string() + "\"", log) == 0);
        const std::string text = read_text(log);
        CHECK(text.find("(E-AC-3,") != std::string::npos);
        CHECK(text.find("does not read") == std::string::npos);
    }

    SECTION("transcode reads the E-AC-3 track") {
        const fs::path out = dir / "transcoded.ac3";
        REQUIRE(run_cli("transcode \"" + remux.string() + "\" \"" + out.string() + "\"", log) == 0);
        const std::vector<std::byte> written = read_bytes(out);
        REQUIRE(written.size() > 2);
        CHECK(written[0] == std::byte{0x0B});
        CHECK(written[1] == std::byte{0x77});
    }

    SECTION("a file with TrueHD alone is checked by qc and read by transcode") {
        CHECK(run_cli("qc \"" + truehd_only.string() + "\"", log) == 0);
        CHECK(read_text(log).find("(TrueHD,") != std::string::npos);
        CHECK(read_text(log).find("integrity verdict: PASS") != std::string::npos);
        const fs::path transcoded = dir / "from_truehd.ac3";
        CHECK(run_cli("transcode \"" + truehd_only.string() + "\" \"" + transcoded.string() + "\"",
                      log) == 0);
        const std::vector<std::byte> written = read_bytes(transcoded);
        REQUIRE(written.size() > 2);
        CHECK(written[0] == std::byte{0x0B});
        CHECK(written[1] == std::byte{0x77});
    }
}

// --- the commands around a stream ---------------------------------------------------------------

namespace {

std::string cli_arg(const fs::path& path) {
    return "\"" + path.string() + "\" ";
}

// The report of a run without its first line, which names the file.
std::string after_first_line(const std::string& text) {
    return text.substr(text.find('\n') + 1);
}

}  // namespace

TEST_CASE("forge probe reads a TrueHD or MLP stream from stdin", "[forge-cli][truehd]") {
    // The TrueHD test opened the file by name, which a pipe has not got, and a pipe skipped it.
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "stdin_probe.log";
    for (const auto& item : fixture_list()) {
        const std::string name = item["name"];
        DYNAMIC_SECTION(name) {
            const std::string input = cli_arg(fixture(item["file"]));
            REQUIRE(run_cli("probe - < " + input, log) == 0);
            const std::string piped = read_text(log);
            REQUIRE(run_cli("probe " + input, log) == 0);
            const std::string named = read_text(log);
            CHECK(after_first_line(piped) == after_first_line(named));
            CHECK(piped.find("codec") != std::string::npos);

            REQUIRE(run_cli("probe - json=1 < " + input, log) == 0);
            const auto document = nlohmann::json::parse(read_text(log));
            CHECK(document["truehd"]["access_units"] == item["access_units"]);
            CHECK(document["file"] == "-");
        }
    }
    SECTION("an AC-3 family stream on stdin still reads as it did") {
        const fs::path ec3 = fixture("../audio/reference_51_eac3_448k_cplbndstrce0.ec3");
        REQUIRE(run_cli("probe - < " + cli_arg(ec3), log) == 0);
        const std::string piped = read_text(log);
        REQUIRE(run_cli("probe " + cli_arg(ec3), log) == 0);
        CHECK(after_first_line(piped) == after_first_line(read_text(log)));
        CHECK(piped.find("E-AC-3") != std::string::npos);
    }
    SECTION("an empty pipe is an error, not a TrueHD stream") {
        const fs::path empty = dir / "empty.bin";
        std::ofstream{empty, std::ios::binary};
        CHECK(run_cli("probe - < " + cli_arg(empty), log) == kExitUsage);
    }
}

namespace {

constexpr std::size_t kToneFrames = 48000;  // a second: loudness needs more than one 400 ms block
// Each channel of the tone is a 1 kHz sine at this share of full scale. 48 samples make a cycle and
// sample 12 is its peak, so every channel's peak, and its RMS (the peak less 3.01 dB), are known
// without measuring them.
constexpr std::array<double, 6> kToneShare{0.5, 0.25, 0.125, 0.0625, 0.03125, 0.015625};
constexpr double kPi = 3.14159265358979323846;

std::vector<std::int32_t> tone_samples() {
    std::vector<std::int32_t> samples;
    for (std::size_t n = 0; n < kToneFrames; ++n) {
        for (const double share : kToneShare) {
            samples.push_back(static_cast<std::int32_t>(std::lround(
                share * 8388608.0 * std::sin(2.0 * kPi * static_cast<double>(n % 48) / 48.0))));
        }
    }
    return samples;
}

struct ToneFiles {
    fs::path dir;
    fs::path wav;  // L R C LFE Ls Rs, with the mask `decode` writes
    fs::path thd;  // truehd-encode of it
};

// The tone as a WAV and as a TrueHD stream, made once.
const ToneFiles& tone_files() {
    static const ToneFiles files = [] {
        ToneFiles made;
        made.dir = scratch_dir() / "commands";
        fs::create_directories(made.dir);
        made.wav = made.dir / "tone.wav";
        made.thd = made.dir / "tone.thd";
        write_wav(made.wav, 48000, 6, 0x60F, tone_samples());
        REQUIRE(run_cli("truehd-encode \"" + made.wav.string() + "\" \"" + made.thd.string() +
                            "\" verify",
                        made.dir / "make.log") == 0);
        return made;
    }();
    return files;
}

}  // namespace

TEST_CASE("an option a TrueHD run does not apply is refused by name, never dropped",
          "[forge-cli][truehd][options]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "refused_options.log";
    const fs::path out_wav = tone.dir / "refused_options.wav";
    const std::string in = cli_arg(tone.thd);
    const std::string out = cli_arg(out_wav);

    SECTION("decode") {
        // Each of these was accepted, exit 0, and left the output as it would have been.
        for (const std::string option :
             {"downmix=loro", "drc=0.5", "drcmode=rf", "karaoke", "conceal=mute",
              "mix-lfe", "programme=3", "bed-only", "sign-objects",
              "dialnorm=27", "syntax-trace=trace.txt", "verify-content", "check-content",
              "heavy"}) {
            DYNAMIC_SECTION(option) {
                fs::remove(out_wav);
                CHECK(run_cli("decode " + in + out + "\"" + option + "\"", log) == kExitUsage);
                const std::string text = read_text(log);
                CHECK(text.find("does not apply") != std::string::npos);
                CHECK(text.find(option) != std::string::npos);
                CHECK(text.find("refused, not dropped") != std::string::npos);
                CHECK_FALSE(fs::exists(out_wav));
            }
        }
        SECTION("a verification flag says that nothing was verified") {
            CHECK(run_cli("decode " + in + out + "verify-content", log) == kExitUsage);
            CHECK(read_text(log).find("Nothing was verified") != std::string::npos);
        }
        SECTION("every option the line carries is named") {
            CHECK(run_cli("decode " + in + out + "drc=0.5 truehd-check=lenient mix-lfe", log) ==
                  kExitUsage);
            const std::string text = read_text(log);
            CHECK(text.find("drc=0.5, mix-lfe") != std::string::npos);
            CHECK(text.find("truehd-check=lenient, ") == std::string::npos);
        }
        SECTION("the objects directory is not dropped either") {
            const fs::path objects = tone.dir / "objects_dir";
            // Objects are the channels of substream 3, which truehd-presentation=all decodes.
            CHECK(run_cli("decode " + in + out + cli_arg(objects), log) == kExitUsage);
            CHECK(read_text(log).find("only truehd-presentation=all decodes") !=
                  std::string::npos);
            CHECK_FALSE(fs::exists(out_wav));
        }
        SECTION("the options it does apply, and a transform choice it warns about") {
            CHECK(run_cli("decode " + in + out + "truehd-presentation=2ch truehd-check=strict quiet",
                          log) == 0);
            CHECK(run_cli("decode " + in + out + "verbose", log) == 0);
            REQUIRE(run_cli("decode " + in + out + "fast-imdct", log) == 0);
            const std::string text = read_text(log);
            CHECK(text.find("warning: fast-imdct has no effect on TrueHD or MLP") !=
                  std::string::npos);
        }
    }
    SECTION("truehd-encode") {
        const fs::path stream = tone.dir / "refused_options.thd";
        const fs::path other = tone.dir / "refused_other.wav";  // programme2= names it; src= and map= are applied now (the map= cases)
        fs::copy_file(tone.wav, other, fs::copy_options::overwrite_existing);
        const std::vector<std::string> options{
            "layout=stereo", "dialnorm=27",
            "drc=film-standard", "bsmod=0", "programme2=" + other.string(), "lfemix=off",
            "heavy", "couple", "annexd"};
        for (const std::string& option : options) {
            DYNAMIC_SECTION(option) {
                fs::remove(stream);
                CHECK(run_cli("truehd-encode " + cli_arg(tone.wav) + cli_arg(stream) + "\"" +
                                  option + "\"",
                              log) == kExitUsage);
                const std::string text = read_text(log);
                CHECK(text.find("does not apply") != std::string::npos);
                CHECK(text.find(option) != std::string::npos);
                CHECK_FALSE(fs::exists(stream));
            }
        }
        SECTION("its own options, quiet and a transform choice") {
            REQUIRE(run_cli("truehd-encode " + cli_arg(tone.wav) + cli_arg(stream) +
                                "truehd-restart=8 truehd-matrix=off verify quiet fast-mdct",
                            log) == 0);
            CHECK(read_text(log).find("warning: fast-mdct has no effect") != std::string::npos);
            CHECK(fs::exists(stream));
        }
    }
    SECTION("mkv, mp4, ts and spdif") {
        // mainid=, asvc= and programme= describe a service of the AC-3 family.
        const std::array<std::pair<std::string, std::string>, 4> commands{
            std::pair{"mkv", "refused_options.mkv"}, std::pair{"mp4", "refused_options.mp4"},
            std::pair{"ts", "refused_options.ts"}, std::pair{"spdif", "refused_options_mat.wav"}};
        for (const auto& [command, file] : commands) {
            for (const std::string option : {"mainid=1", "asvc=1", "programme=1", "dialnorm=27"}) {
                DYNAMIC_SECTION(command + " " + option) {
                    const fs::path target = tone.dir / file;
                    fs::remove(target);
                    CHECK(run_cli(command + " " + in + cli_arg(target) + option, log) == kExitUsage);
                    CHECK(read_text(log).find("does not apply " + option) != std::string::npos);
                    CHECK_FALSE(fs::exists(target));
                }
            }
        }
        SECTION("remux names itself") {
            const fs::path mkv = tone.dir / "refused_remux_in.mkv";
            REQUIRE(run_cli("mkv " + in + cli_arg(mkv), log) == 0);
            CHECK(run_cli("remux " + cli_arg(mkv) + cli_arg(tone.dir / "refused_remux.ts") +
                              "mainid=1",
                          log) == kExitUsage);
            CHECK(read_text(log).find("remux does not apply mainid=1") != std::string::npos);
        }
    }
    SECTION("probe") {
        CHECK(run_cli("probe " + in + "detail=blocks", log) == kExitUsage);
        CHECK(read_text(log).find("probe does not apply detail=blocks") != std::string::npos);
        CHECK(run_cli("probe " + in + "json=1", log) == 0);
    }
}

TEST_CASE("levels and loudness take truehd-presentation= and truehd-check=",
          "[forge-cli][truehd][levels][loudness]") {
    // Both accepted truehd-presentation= for decode alone, and refused it as an unknown option.
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "presentation_options.log";
    const std::string in = cli_arg(tone.thd);

    SECTION("a 5.1 stream's 2ch presentation is a stereo measurement") {
        // The tone is coded with the default downmix=none: substream 0 is its first two channels.
        REQUIRE(run_cli("levels " + in + "truehd-presentation=2ch", log) == 0);
        CHECK(read_text(log).find("TrueHD/MLP, 2 channel(s), 48000 Hz") != std::string::npos);
        REQUIRE(run_cli("loudness " + in + "truehd-presentation=2ch", log) == 0);
        CHECK(read_text(log).find("L R (48000 Hz)") != std::string::npos);
        REQUIRE(run_cli("levels " + in + "truehd-presentation=best", log) == 0);
        CHECK(read_text(log).find("6 channel(s)") != std::string::npos);
    }
    SECTION("truehd-check=lenient is taken, and a bad value is a usage error") {
        CHECK(run_cli("levels " + in + "truehd-check=lenient", log) == 0);
        CHECK(run_cli("loudness " + in + "truehd-check=lenient", log) == 0);
        CHECK(run_cli("levels " + in + "truehd-presentation=7ch", log) == kExitUsage);
        CHECK(run_cli("loudness " + in + "truehd-check=sometimes", log) == kExitUsage);
    }
    SECTION("a lenient levels counts a damaged stream where a strict one stops") {
        const fs::path bad = damaged_copy("truehd_st48_s24.thd", tone.dir);
        CHECK(run_cli("levels " + cli_arg(bad), log) == kExitInput);
        CHECK(run_cli("levels " + cli_arg(bad) + "truehd-check=lenient", log) == 0);
    }
    SECTION("anything else is refused by name") {
        for (const std::string command : {"levels", "loudness"}) {
            CHECK(run_cli(command + " " + in + "programme=1", log) == kExitUsage);
            CHECK(read_text(log).find(command + " does not apply programme=1") !=
                  std::string::npos);
        }
    }
    SECTION("on a stream that is not TrueHD they are warned about and change nothing") {
        REQUIRE(run_cli("levels " + cli_arg(tone.wav) + "truehd-presentation=2ch", log) == 0);
        const std::string text = read_text(log);
        CHECK(text.find("warning:") != std::string::npos);
        CHECK(text.find("is not TrueHD or MLP") != std::string::npos);
    }
}

TEST_CASE("cat names a TrueHD stream behind an AC-3 family one, and does not call it a sync error",
          "[forge-cli][truehd][refusals]") {
    // cut and cat of TrueHD are in test_cli_truehd_cut.cpp. A join whose first input is E-AC-3 read
    // the later TrueHD one as E-AC-3 and stopped with a frame-sync error, exit 2.
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "tools.log";
    const fs::path out = tone.dir / "tools_out.thd";
    const std::string in = cli_arg(tone.thd);
    SECTION("a TrueHD stream anywhere in cat's inputs") {
        const fs::path ec3 = fixture("../audio/reference_51_eac3_448k_cplbndstrce0.ec3");
        REQUIRE(fs::exists(ec3));
        CHECK(run_cli("cat " + cli_arg(out) + cli_arg(ec3) + in, log) == kExitUsage);
        CHECK(read_text(log).find("is TrueHD or MLP") != std::string::npos);
        CHECK_FALSE(fs::exists(out));
    }
}

TEST_CASE("a TrueHD transport stream is Blu-ray's, and remux defaults to it",
          "[forge-cli][truehd][containers]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "profile.log";
    const std::vector<std::byte> stream = read_bytes(tone.thd);
    const fs::path mkv = tone.dir / "profile.mkv";
    REQUIRE(run_cli("mkv " + cli_arg(tone.thd) + cli_arg(mkv), log) == 0);

    SECTION("ts takes bluray or no profile") {
        const fs::path plain = tone.dir / "profile_plain.ts";
        const fs::path named = tone.dir / "profile_named.ts";
        REQUIRE(run_cli("ts " + cli_arg(tone.thd) + cli_arg(plain), log) == 0);
        CHECK(read_text(log).find("Blu-ray profile") != std::string::npos);
        REQUIRE(run_cli("ts " + cli_arg(tone.thd) + cli_arg(named) + "bluray", log) == 0);
        CHECK(read_bytes(plain) == read_bytes(named));
    }
    SECTION("remux to a transport stream without a profile writes the Blu-ray one") {
        // remux used to pass dvb when no profile was named, and ts refuses dvb for TrueHD with
        // advice (leave the profile out) that remux could not follow.
        const fs::path out = tone.dir / "profile_remux.ts";
        const fs::path back = tone.dir / "profile_remux.thd";
        REQUIRE(run_cli("remux " + cli_arg(mkv) + cli_arg(out), log) == 0);
        REQUIRE(run_cli("demux " + cli_arg(out) + cli_arg(back), log) == 0);
        CHECK(read_bytes(back) == stream);
        const fs::path named = tone.dir / "profile_remux_named.ts";
        REQUIRE(run_cli("remux " + cli_arg(mkv) + cli_arg(named) + "bluray", log) == 0);
        CHECK(read_bytes(named) == read_bytes(out));
    }
    SECTION("dvb and atsc are refused, naming Blu-ray") {
        for (const std::string profile : {"dvb", "atsc"}) {
            DYNAMIC_SECTION(profile) {
                const fs::path out = tone.dir / ("profile_" + profile + ".ts");
                fs::remove(out);
                CHECK(run_cli("ts " + cli_arg(tone.thd) + cli_arg(out) + profile, log) == kExitUsage);
                CHECK(read_text(log).find("leave the profile out or use bluray") !=
                      std::string::npos);
                CHECK(run_cli("remux " + cli_arg(mkv) + cli_arg(out) + profile, log) == kExitUsage);
                CHECK(read_text(log).find("leave the profile out or use bluray") !=
                      std::string::npos);
                CHECK_FALSE(fs::exists(out));
            }
        }
    }
}

TEST_CASE("an .m2ts output is Blu-ray's source packets, with the AC-3 core truehd-core= names",
          "[forge-cli][truehd][containers][m2ts]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "m2ts.log";
    const std::vector<std::byte> stream = read_bytes(tone.thd);
    const auto demuxed = [&](const fs::path& file) {
        const auto bytes = read_bytes(file);
        CHECK(bytes.size() % 6144 == 0);
        auto out = iclforge::containers::mpegts::demux(bytes);
        REQUIRE(out.has_value());
        CHECK(out->stream.packet_size == 192);
        CHECK(out->stream.truehd);
        return std::move(*out);  // its payloads are views into its storage
    };
    const auto core_frames = [](const iclforge::containers::mpegts::Demuxed& file) {
        std::vector<std::byte> core;
        std::vector<std::byte> units;
        for (const auto& payload : file.payloads) {
            const bool ac3 = payload[0] == std::byte{0x0B} && payload[1] == std::byte{0x77};
            auto& part = ac3 ? core : units;
            part.insert(part.end(), payload.begin(), payload.end());
        }
        return std::pair{core, units};
    };

    SECTION("without one") {
        const fs::path out = tone.dir / "plain.m2ts";
        REQUIRE(run_cli("ts " + cli_arg(tone.thd) + cli_arg(out), log) == 0);
        const auto [core, units] = core_frames(demuxed(out));
        CHECK(core.empty());
        CHECK(units == stream);
        // truehd-encode writes the same file from the WAV.
        const fs::path direct = tone.dir / "direct.m2ts";
        REQUIRE(run_cli("truehd-encode " + cli_arg(tone.wav) + cli_arg(direct), log) == 0);
        CHECK(read_bytes(direct) == read_bytes(out));
    }

    SECTION("a file's frames and an encoded core") {
        const fs::path ac3 = tone.dir / "core.ac3";
        REQUIRE(run_cli("transcode " + cli_arg(tone.thd) + cli_arg(ac3) + "448", log) == 0);
        const std::vector<std::byte> source = read_bytes(ac3);
        const fs::path from_file = tone.dir / "from_file.m2ts";
        REQUIRE(
            run_cli("ts " + cli_arg(tone.thd) + cli_arg(from_file) + "truehd-core=" + cli_arg(ac3),
                    log) == 0);
        CHECK(read_text(log).find("AC-3 core: ") != std::string::npos);
        const auto [core, units] = core_frames(demuxed(from_file));
        CHECK(units == stream);
        // As many frames as start while the TrueHD plays, from the first.
        REQUIRE_FALSE(core.empty());
        REQUIRE(core.size() <= source.size());
        CHECK(std::equal(core.begin(), core.end(), source.begin()));
        CHECK(source.size() - core.size() <= 2 * 1792);

        const fs::path encoded = tone.dir / "encoded.m2ts";
        REQUIRE(run_cli("ts " + cli_arg(tone.thd) + cli_arg(encoded) + "truehd-core=448", log) ==
                0);
        CHECK(read_bytes(encoded) == read_bytes(from_file));

        // decode and demux see the TrueHD alone.
        const fs::path wav = tone.dir / "from_core.wav";
        REQUIRE(run_cli("decode " + cli_arg(from_file) + cli_arg(wav), log) == 0);
        const fs::path reference = tone.dir / "from_thd.wav";
        REQUIRE(run_cli("decode " + cli_arg(tone.thd) + cli_arg(reference), log) == 0);
        CHECK(read_bytes(wav) == read_bytes(reference));
    }

    SECTION("what is refused writes nothing") {
        const fs::path eac3 = tone.dir / "core.ec3";
        REQUIRE(run_cli("eac3-sine " + cli_arg(eac3) + "1", log) == 0);
        const fs::path refused = tone.dir / "refused.m2ts";
        struct Case {
            std::string args;
            std::string message;
        };
        const fs::path ts = tone.dir / "refused.ts";
        for (const Case& c :
             {Case{"ts " + cli_arg(tone.thd) + cli_arg(ts) + "truehd-core=448", "an .m2ts file"},
              Case{"truehd-encode " + cli_arg(tone.wav) + cli_arg(ts) + "truehd-core=448",
                   "an .m2ts file"},
              Case{"ts " + cli_arg(tone.thd) + cli_arg(refused) + "truehd-core=" + cli_arg(eac3),
                   "AC-3 at 48 kHz"},
              Case{"ts " + cli_arg(eac3) + cli_arg(refused) + "truehd-core=448", "is not TrueHD"},
              Case{"ts " + cli_arg(tone.thd) + cli_arg(refused) + "truehd-core=none.ac3",
                   "cannot read"}}) {
            CAPTURE(c.args);
            CHECK(run_cli(c.args, log) != 0);
            CHECK(read_text(log).find(c.message) != std::string::npos);
            CHECK_FALSE(fs::exists(refused));
            CHECK_FALSE(fs::exists(ts));
        }
    }
}

TEST_CASE("transcode of TrueHD at 96 and 192 kHz gives AC-3 at 48 kHz",
          "[forge-cli][truehd][transcode]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "resampled.log";
    for (const std::string rate : {"96", "192", "88", "176"}) {
        CAPTURE(rate);
        const fs::path source =
            fs::path{ICLFORGE_TRUEHD_FIXTURE_DIR} / ("truehd_st" + rate + "_s24.thd");
        const fs::path out = dir / ("resampled_" + rate + ".ac3");
        REQUIRE(run_cli("transcode " + cli_arg(source) + cli_arg(out) + "192", log) == 0);
        const auto bytes = read_bytes(out);
        const auto scanned = iclforge::ac3::io::scan(bytes);
        REQUIRE(scanned.has_value());
        const bool family_44 = rate == "88" || rate == "176";
        CHECK(iclforge::ac3::sample_rate_hz(scanned->sample_rate) == (family_44 ? 44100U : 48000U));
        CHECK(read_text(log).find("resampled to") != std::string::npos);
        // As long as the source, to a frame at each end.
        const auto info = iclforge::truehd::probe_stream(read_bytes(source));
        REQUIRE(info.has_value());
        std::size_t units = 0;
        const auto thd = read_bytes(source);
        iclforge::truehd::ElementaryReader reader(thd);
        while (reader.next()) {
            ++units;
        }
        const double seconds = static_cast<double>(units) * info->samples_per_access_unit /
                               static_cast<double>(info->sample_rate);
        const double coded = static_cast<double>(scanned->access_units.size()) * 1536.0 /
                             (family_44 ? 44100.0 : 48000.0);
        CHECK(coded >= seconds - 0.001);
        CHECK(coded <= seconds + 0.07);
    }
}

TEST_CASE("a transport stream whose programme goes to another codec or language is warned about",
          "[forge-cli][containers]") {
    namespace mt = iclforge::test::multi_track;
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "programme.log";
    const fs::path ec3 = dir / "programme.ec3";
    REQUIRE(run_cli("eac3-sine " + cli_arg(ec3) + "1", log) == 0);
    const std::vector<std::byte> stream = read_bytes(ec3);
    const auto scanned = iclforge::ac3::io::scan(stream);
    REQUIRE(scanned.has_value());
    const mt::Track english{
        .codec = mt::Codec::kEac3, .units = scanned->access_units, .language = "eng"};
    const mt::Track french{
        .codec = mt::Codec::kEac3, .units = scanned->access_units, .language = "fra"};
    const std::vector<std::byte> unit(100);
    const mt::Track truehd{.codec = mt::Codec::kTruehd, .units = {unit}};
    const auto first = mt::mpegts_file(std::array{english});
    struct Case {
        std::vector<std::byte> second;
        std::string message;
    };
    for (const Case& c :
         {Case{mt::mpegts_file(std::array{truehd, french}),
               "goes on in another language after its eng audio"},
          Case{mt::mpegts_file(std::array{truehd}), "goes on in another codec after its E-AC-3"}}) {
        CAPTURE(c.message);
        const fs::path ts = dir / "programme.ts";
        std::ofstream file(ts, std::ios::binary);
        for (const auto* part : {&first, &c.second}) {
            file.write(reinterpret_cast<const char*>(part->data()),
                       static_cast<std::streamsize>(part->size()));
        }
        file.close();
        const fs::path out = dir / "programme_out.ec3";
        REQUIRE(run_cli("demux " + cli_arg(ts) + cli_arg(out), log) == 0);
        CHECK(read_text(log).find(c.message) != std::string::npos);
        CHECK(read_bytes(out) == stream);
        REQUIRE(run_cli("decode " + cli_arg(ts) + cli_arg(dir / "programme.wav"), log) == 0);
        CHECK(read_text(log).find(c.message) != std::string::npos);
    }
}

TEST_CASE("an MLP stream in MP4 reports its own rate, not 192 kHz", "[forge-cli][truehd][containers]") {
    // dmlp's word is the major sync's, which for MLP opens with the bit depths: the depth code 2
    // (24 bit) is the code for 192 kHz in TrueHD's layout, and probe and demux said 192000.
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "mlp_rate.log";
    for (const auto& item : fixture_list()) {
        if (item["codec"] != "mlp") {
            continue;
        }
        const std::string name = item["name"];
        const std::string rate = std::to_string(item["sample_rate"].get<int>());
        DYNAMIC_SECTION(name) {
            const fs::path file = dir / (name + "_rate.mp4");
            const fs::path back = dir / (name + "_rate.mlp");
            REQUIRE(run_cli("mp4 " + cli_arg(fixture(item["file"])) + cli_arg(file), log) == 0);
            REQUIRE(run_cli("probe " + cli_arg(file), log) == 0);
            std::string text = read_text(log);
            CHECK(text.find(fmt::format("'mlpa', {} samples, {} Hz",
                                        item["access_units"].get<int>(), rate)) !=
                  std::string::npos);
            CHECK(text.find("sample rate     " + rate + " Hz") != std::string::npos);
            REQUIRE(run_cli("probe " + cli_arg(file) + "json=1", log) == 0);
            const auto document = nlohmann::json::parse(read_text(log));
            CHECK(document["container"]["sample_rate_hz"] == item["sample_rate"]);
            REQUIRE(run_cli("demux " + cli_arg(file) + cli_arg(back), log) == 0);
            text = read_text(log);
            CHECK(text.find("(mlpa, " + rate + " Hz,") != std::string::npos);
            CHECK(read_bytes(back) == read_bytes(fixture(item["file"])));
        }
    }
}

TEST_CASE("forge help names TrueHD and prints the options of the commands that take it",
          "[forge-cli][truehd][help]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "help.log";
    SECTION("truehd-encode prints its options") {
        REQUIRE(run_cli("help truehd-encode", log) == 0);
        const std::string text = read_text(log);
        for (const std::string option :
             {"truehd-downmix=", "truehd-downmix-gains=", "truehd-restart=", "truehd-peak-rate=",
              "truehd-rate-check=", "truehd-fir-order=", "truehd-matrix=", "truehd-stereo-mode=",
              "verify"}) {
            CHECK(text.find(option) != std::string::npos);
        }
    }
    SECTION("decode, levels and loudness print truehd-presentation= and truehd-check=") {
        for (const std::string command : {"decode", "levels", "loudness"}) {
            DYNAMIC_SECTION(command) {
                REQUIRE(run_cli("help " + command, log) == 0);
                const std::string text = read_text(log);
                CHECK(text.find("truehd-presentation=") != std::string::npos);
                CHECK(text.find("truehd-check=") != std::string::npos);
            }
        }
    }
    SECTION("probe's row takes .thd and .mlp") {
        REQUIRE(run_cli("help probe", log) == 0);
        const std::string text = read_text(log);
        CHECK(text.find("in.thd|in.mlp") != std::string::npos);
    }
    SECTION("the banner, the man page and the exit codes name TrueHD") {
        REQUIRE(run_cli("help", log) == 0);
        const std::string banner = read_text(log);
        CHECK(banner.substr(0, banner.find('\n')).find("TrueHD") != std::string::npos);
        REQUIRE(run_cli("man", log) == 0);
        CHECK(read_text(log).find("TrueHD") != std::string::npos);
        REQUIRE(run_cli("help exit-codes", log) == 0);
        CHECK(read_text(log).find("TrueHD") != std::string::npos);
    }
    SECTION("remux lists bluray") {
        REQUIRE(run_cli("help remux", log) == 0);
        CHECK(read_text(log).find("[dvb|atsc|bluray]") != std::string::npos);
    }
}

// --- the containers, MAT, levels and loudness of a TrueHD stream ---------------------------------
// One case a command (or a group of them), over a stream that truehd-encode makes here from a tone,
// so that none of it needs FFmpeg. The containers and MAT are held to FFmpeg's reading in
// tools/ci/run_codec_matrix.sh; what is held here is the command: that it runs, gives the stream
// back, and reports what is in it.

TEST_CASE("mkv, mp4 and ts wrap a TrueHD stream, and demux and remux give it back",
          "[forge-cli][truehd][containers]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "wrap.log";
    const std::vector<std::byte> stream = read_bytes(tone.thd);
    const std::array<std::string, 3> kinds{"mkv", "mp4", "ts"};
    for (const std::string& kind : kinds) {
        DYNAMIC_SECTION(kind) {
            const fs::path file = tone.dir / ("wrap." + kind);
            REQUIRE(run_cli(kind + " " + cli_arg(tone.thd) + cli_arg(file), log) == 0);
            CHECK(read_text(log).find("TrueHD access units") != std::string::npos);

            // truehd-encode writes the same container in one step.
            const fs::path direct = tone.dir / ("direct." + kind);
            REQUIRE(run_cli("truehd-encode " + cli_arg(tone.wav) + cli_arg(direct), log) == 0);
            CHECK(read_bytes(direct) == read_bytes(file));

            const fs::path back = tone.dir / ("back_" + kind + ".thd");
            REQUIRE(run_cli("demux " + cli_arg(file) + cli_arg(back), log) == 0);
            CHECK(read_bytes(back) == stream);

            // ... and every other container, one remux away.
            for (const std::string& other : kinds) {
                if (other == kind) {
                    continue;
                }
                const fs::path moved = tone.dir / ("moved_" + kind + "_to." + other);
                const fs::path unwrapped = tone.dir / ("moved_" + kind + "_to_" + other + ".thd");
                REQUIRE(run_cli("remux " + cli_arg(file) + cli_arg(moved), log) == 0);
                REQUIRE(run_cli("demux " + cli_arg(moved) + cli_arg(unwrapped), log) == 0);
                CHECK(read_bytes(unwrapped) == stream);
            }

            // A decode of the container is the decode of the bare stream.
            const fs::path bare_wav = tone.dir / "bare_decode.wav";
            const fs::path wrapped_wav = tone.dir / ("decode_" + kind + ".wav");
            REQUIRE(run_cli("decode " + cli_arg(tone.thd) + cli_arg(bare_wav), log) == 0);
            REQUIRE(run_cli("decode " + cli_arg(file) + cli_arg(wrapped_wav), log) == 0);
            CHECK(read_bytes(wrapped_wav) == read_bytes(bare_wav));
        }
    }
}

TEST_CASE("spdif wraps a TrueHD stream in MAT bursts and unspdif gives it back",
          "[forge-cli][truehd][containers]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "mat.log";
    const std::vector<std::byte> stream = read_bytes(tone.thd);

    SECTION("an eight-channel PCM16 WAV") {
        const fs::path wav = tone.dir / "mat.wav";
        const fs::path back = tone.dir / "mat_wav.thd";
        REQUIRE(run_cli("spdif " + cli_arg(tone.thd) + cli_arg(wav), log) == 0);
        CHECK(read_text(log).find("MAT burst(s)") != std::string::npos);
        const std::vector<std::byte> bytes = read_bytes(wav);
        REQUIRE(bytes.size() > 44);
        CHECK(le(bytes, 22, 2) == 8);        // channels
        CHECK(le(bytes, 24, 4) == 192000);   // four times the 48 kHz family
        CHECK(le(bytes, 34, 2) == 16);       // bits
        REQUIRE(run_cli("unspdif " + cli_arg(wav) + cli_arg(back), log) == 0);
        CHECK(read_bytes(back) == stream);
    }
    SECTION("raw bursts when the output is not a WAV") {
        const fs::path raw = tone.dir / "mat.raw";
        const fs::path back = tone.dir / "mat_raw.thd";
        REQUIRE(run_cli("spdif " + cli_arg(tone.thd) + cli_arg(raw), log) == 0);
        const std::vector<std::byte> bursts = read_bytes(raw);
        CHECK(!bursts.empty());
        CHECK(bursts.size() % 61440 == 0);  // a MAT burst is 61,440 bytes
        REQUIRE(run_cli("unspdif " + cli_arg(raw) + cli_arg(back), log) == 0);
        CHECK(read_bytes(back) == stream);
    }
}

TEST_CASE("levels reports each channel of a TrueHD stream, bare or in a container",
          "[forge-cli][truehd][levels]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "levels.log";
    REQUIRE(run_cli("levels " + cli_arg(tone.thd), log) == 0);
    const std::string report = read_text(log);
    CHECK(report.find("TrueHD/MLP, 6 channel(s), 48000 Hz, 1.00 s") != std::string::npos);
    // The tone's channels are at 1/2, 1/4, ... of full scale: -6.02, -12.04, ... dBFS peak and
    // 3.01 dB less RMS, under the names the stream gives them.
    const std::array<std::string, 6> names{"L", "R", "C", "LFE", "Ls", "Rs"};
    for (std::size_t c = 0; c < names.size(); ++c) {
        const double peak = 20.0 * std::log10(kToneShare[c]);
        const std::string line = fmt::format("  {:<6} {:>10.2f} {:>10.2f}", names[c], peak,
                                             peak - 3.0103);
        CHECK(report.find(line) != std::string::npos);
    }
    for (const std::string kind : {"mkv", "mp4", "ts"}) {
        DYNAMIC_SECTION(kind) {
            const fs::path file = tone.dir / ("levels." + kind);
            REQUIRE(run_cli(kind + " " + cli_arg(tone.thd) + cli_arg(file), log) == 0);
            REQUIRE(run_cli("levels " + cli_arg(file), log) == 0);
            CHECK(after_first_line(read_text(log)) == after_first_line(report));
        }
    }
}

TEST_CASE("loudness measures a TrueHD stream as the meter measures its samples",
          "[forge-cli][truehd][loudness]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "loudness.log";

    // What the library's meter says of the tone itself, with the speakers the stream names.
    using iclforge::base::Speaker;
    const std::array<Speaker, 6> speakers{Speaker::kLeft,         Speaker::kRight,
                                          Speaker::kCentre,       Speaker::kLfe,
                                          Speaker::kLeftSurround, Speaker::kRightSurround};
    iclforge::base::LoudnessMeter meter(48000, speakers);
    const std::vector<std::int32_t> samples = tone_samples();
    constexpr std::size_t kBlock = 480;
    for (std::size_t at = 0; at < kToneFrames; at += kBlock) {
        std::vector<std::vector<float>> planes(6, std::vector<float>(kBlock));
        for (std::size_t n = 0; n < kBlock; ++n) {
            for (std::size_t c = 0; c < 6; ++c) {
                planes[c][n] = static_cast<float>(samples[((at + n) * 6) + c]) / 8388608.0F;
            }
        }
        const std::array<std::span<const float>, 6> views{planes[0], planes[1], planes[2],
                                                          planes[3], planes[4], planes[5]};
        meter.push(views);
    }
    const auto expected_lkfs = meter.integrated_lkfs();
    const auto expected_peak = meter.true_peak_dbtp();
    REQUIRE(expected_lkfs.has_value());
    REQUIRE(expected_peak.has_value());

    REQUIRE(run_cli("loudness " + cli_arg(tone.thd), log) == 0);
    const std::string report = read_text(log);
    CHECK(report.find("L R C LFE Ls Rs (48000 Hz)") != std::string::npos);
    CHECK(report.find(fmt::format("integrated loudness {:.1f} LKFS", *expected_lkfs)) !=
          std::string::npos);
    CHECK(report.find(fmt::format("true peak {:.1f} dBTP", *expected_peak)) != std::string::npos);

    for (const std::string kind : {"mkv", "mp4", "ts"}) {
        DYNAMIC_SECTION(kind) {
            const fs::path file = tone.dir / ("loudness." + kind);
            REQUIRE(run_cli(kind + " " + cli_arg(tone.thd) + cli_arg(file), log) == 0);
            REQUIRE(run_cli("loudness " + cli_arg(file), log) == 0);
            CHECK(after_first_line(read_text(log)) == after_first_line(report));
        }
    }
}

namespace {

// The BS.1770 integrated loudness of `samples` (interleaved, `channels` of them, 48 kHz, 24 bit)
// with the given speakers, through the library's meter.
double meter_lkfs(const std::vector<std::int32_t>& samples,
                  std::span<const iclforge::base::Speaker> speakers, std::size_t channels) {
    iclforge::base::LoudnessMeter meter(48000, speakers);
    constexpr std::size_t kBlock = 480;
    const std::size_t frames = samples.size() / channels;
    for (std::size_t at = 0; at + kBlock <= frames; at += kBlock) {
        std::vector<std::vector<float>> planes(channels, std::vector<float>(kBlock));
        std::vector<std::span<const float>> views;
        for (std::size_t c = 0; c < channels; ++c) {
            for (std::size_t n = 0; n < kBlock; ++n) {
                planes[c][n] = static_cast<float>(samples[((at + n) * channels) + c]) / 8388608.0F;
            }
            views.emplace_back(planes[c]);
        }
        meter.push(views);
    }
    const auto lkfs = meter.integrated_lkfs();
    REQUIRE(lkfs.has_value());
    return *lkfs;
}

// The major syncs' channel meanings of a stream, each read with its CRC checked.
std::vector<iclforge::truehd::ChannelMeaning> channel_meanings(const fs::path& stream) {
    const std::vector<std::byte> bytes = read_bytes(stream);
    std::vector<iclforge::truehd::ChannelMeaning> out;
    iclforge::truehd::ElementaryReader reader(bytes);
    while (const auto unit = reader.next()) {
        if (unit->size() >= 8 && iclforge::truehd::starts_with_major_sync(unit->subspan(4))) {
            const auto sync = iclforge::truehd::parse_major_sync(unit->subspan(4), true);
            REQUIRE(sync.has_value());
            out.push_back(sync->channel_meaning);
        }
    }
    return out;
}

// What ATSC A/85 section 8 makes of a loudness, as E-AC-3's normalize writes it: -LKFS rounded, 1
// to 31.
int dialnorm_of(double lkfs) {
    return std::clamp(static_cast<int>(std::lround(-lkfs)), 1, 31);
}

}  // namespace

TEST_CASE("normalize measures each presentation of a TrueHD stream and writes its dialogue norm",
          "[forge-cli][truehd][normalize]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "normalize.log";
    const fs::path out = tone.dir / "normalized.thd";
    using iclforge::base::Speaker;
    // The first tone channel (a 1 kHz sine at 0.5 of full scale) halved and repeated in all six
    // channels: the 2 channel presentation (the first two, the stream is coded with the default
    // downmix=none) and the 6 channel one (all of them, the surrounds weighted +1.5 dB) measure
    // differently, so the two fields are told apart.
    const std::vector<std::int32_t> tone_all = tone_samples();
    std::vector<std::int32_t> samples;
    std::vector<std::int32_t> stereo;
    for (std::size_t n = 0; n < kToneFrames; ++n) {
        const std::int32_t value = tone_all[n * 6] / 2;
        for (std::size_t c = 0; c < 6; ++c) {
            samples.push_back(value);
        }
        stereo.push_back(value);
        stereo.push_back(value);
    }
    const fs::path wav = tone.dir / "normalize_levels.wav";
    const fs::path thd = tone.dir / "normalize_levels.thd";
    write_wav(wav, 48000, 6, 0x60F, samples);
    REQUIRE(run_cli("truehd-encode " + cli_arg(wav) + cli_arg(thd), log) == 0);
    const std::array<Speaker, 6> bed{Speaker::kLeft,         Speaker::kRight,
                                     Speaker::kCentre,       Speaker::kLfe,
                                     Speaker::kLeftSurround, Speaker::kRightSurround};
    const std::array<Speaker, 2> pair{Speaker::kLeft, Speaker::kRight};
    const double lkfs_2ch = meter_lkfs(stereo, pair, 2);
    const double lkfs_6ch = meter_lkfs(samples, bed, 6);
    REQUIRE(dialnorm_of(lkfs_2ch) != dialnorm_of(lkfs_6ch));  // the two fields are told apart

    fs::remove(out);
    REQUIRE(run_cli("normalize " + cli_arg(thd) + cli_arg(out), log) == 0);
    const std::string text = read_text(log);
    CHECK(text.find("normalised ") != std::string::npos);
    CHECK(text.find("audio untouched") != std::string::npos);
    CHECK(text.find(fmt::format("2ch  measured {:+.2f} LKFS", lkfs_2ch)) != std::string::npos);
    CHECK(text.find(fmt::format("6ch  measured {:+.2f} LKFS", lkfs_6ch)) != std::string::npos);
    // The 2 channel field is 6 above the norm the measurement gives, and its control bit is on, as
    // DEE writes them (ERRATA.md questions 51 and 54).
    CHECK(text.find(fmt::format("2ch  dialogue norm 0 -> {} (ATSC A/85 section 8, plus 6 in the 2 "
                                "channel field, control bit on, as DEE writes it)",
                                dialnorm_of(lkfs_2ch) + 6)) != std::string::npos);
    CHECK(text.find(fmt::format("6ch  dialogue norm 0 -> {} (ATSC A/85 section 8)",
                                dialnorm_of(lkfs_6ch))) != std::string::npos);
    CHECK(text.find("no gain is applied") != std::string::npos);
    CHECK(text.find("control-enabled bit is off") != std::string::npos);
    CHECK(text.find("provisional, no oracle until the DEE set") != std::string::npos);

    // Every major sync carries the two dialogue norms, with a good CRC, the 2 channel control bit,
    // and nothing else is set.
    const auto meanings = channel_meanings(out);
    REQUIRE_FALSE(meanings.empty());
    iclforge::truehd::ChannelMeaning expected;
    expected.twoch_dialogue_norm = static_cast<std::uint8_t>(dialnorm_of(lkfs_2ch) + 6);
    expected.twoch_control_enabled = true;
    expected.sixch_dialogue_norm = static_cast<std::uint8_t>(dialnorm_of(lkfs_6ch));
    for (const auto& meaning : meanings) {
        CHECK(meaning == expected);  // no 8 channel presentation: its field is left alone
    }
    // The audio is the same, sample for sample.
    const fs::path a = tone.dir / "normalize_a.wav";
    const fs::path b = tone.dir / "normalize_b.wav";
    REQUIRE(run_cli("decode " + cli_arg(thd) + cli_arg(a), log) == 0);
    REQUIRE(run_cli("decode " + cli_arg(out) + cli_arg(b), log) == 0);
    CHECK(read_bytes(a) == read_bytes(b));
    // The probe gives them back, and the stream normalised again does not change.
    REQUIRE(run_cli("probe " + cli_arg(out) + "json=1", log) == 0);
    const auto presentations =
        nlohmann::json::parse(read_text(log))["truehd"]["channel_meaning"]["presentations"];
    CHECK(presentations["2ch"]["dialogue_norm"] == dialnorm_of(lkfs_2ch) + 6);
    CHECK(presentations["2ch"]["control_enabled"] == true);
    CHECK(presentations["6ch"]["control_enabled"] == false);
    CHECK(presentations["6ch"]["dialogue_norm"] == dialnorm_of(lkfs_6ch));
    const fs::path again = tone.dir / "normalized_again.thd";
    REQUIRE(run_cli("normalize " + cli_arg(out) + cli_arg(again), log) == 0);
    CHECK(read_bytes(again) == read_bytes(out));
    CHECK(read_text(log).find("6ch  dialogue norm " + std::to_string(dialnorm_of(lkfs_6ch)) +
                              " -> " + std::to_string(dialnorm_of(lkfs_6ch))) != std::string::npos);
}

TEST_CASE(
    "normalize keeps the mix level and the rest, clamps to 1..31 and refuses what it cannot do",
    "[forge-cli][truehd][normalize]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "normalize_more.log";

    SECTION(
        "only the dialogue norms change: the mix level, source format, controls and gains stay") {
        const fs::path set = tone.dir / "normalize_set.thd";
        const fs::path out = tone.dir / "normalize_set_out.thd";
        REQUIRE(
            run_cli("metadata " + cli_arg(tone.thd) + cli_arg(set) +
                        "truehd-mix-level-6ch=17 truehd-source-format-6ch=5 truehd-control-6ch=on "
                        "truehd-control-2ch=on truehd-drc-start-up-gain=21 "
                        "truehd-heavy-drc-start-up-gain=-9 truehd-dialnorm-6ch=31",
                    log) == 0);
        REQUIRE(run_cli("normalize " + cli_arg(set) + cli_arg(out), log) == 0);
        CHECK(read_text(log).find("control-enabled bit is off") == std::string::npos);
        const auto before = channel_meanings(set);
        const auto after = channel_meanings(out);
        REQUIRE(after.size() == before.size());
        for (std::size_t i = 0; i < after.size(); ++i) {
            iclforge::truehd::ChannelMeaning expected = before[i];
            expected.twoch_dialogue_norm = after[i].twoch_dialogue_norm;
            expected.sixch_dialogue_norm = after[i].sixch_dialogue_norm;
            CHECK(after[i] == expected);
            CHECK(after[i].sixch_dialogue_norm != 31);
            CHECK(after[i].sixch_mix_level == 17);
            CHECK(after[i].sixch_control_enabled);
        }
    }
    SECTION("a quiet stream is clamped to 31, and a silent one has nothing to normalise against") {
        std::vector<std::int32_t> quiet;
        for (const std::int32_t sample : tone_samples()) {
            quiet.push_back(sample / 1024);  // 60 dB down
        }
        const fs::path wav = tone.dir / "normalize_quiet.wav";
        const fs::path thd = tone.dir / "normalize_quiet.thd";
        const fs::path out = tone.dir / "normalize_quiet_out.thd";
        write_wav(wav, 48000, 6, 0x60F, quiet);
        REQUIRE(run_cli("truehd-encode " + cli_arg(wav) + cli_arg(thd), log) == 0);
        REQUIRE(run_cli("normalize " + cli_arg(thd) + cli_arg(out), log) == 0);
        for (const auto& meaning : channel_meanings(out)) {
            CHECK(meaning.sixch_dialogue_norm == 31);
            CHECK(meaning.twoch_dialogue_norm == 37);  // 31 and the 2 channel field's 6
        }

        const fs::path silent_wav = tone.dir / "normalize_silent.wav";
        const fs::path silent = tone.dir / "normalize_silent.thd";
        const fs::path silent_out = tone.dir / "normalize_silent_out.thd";
        write_wav(silent_wav, 48000, 6, 0x60F, std::vector<std::int32_t>(6 * kToneFrames, 0));
        REQUIRE(run_cli("truehd-encode " + cli_arg(silent_wav) + cli_arg(silent), log) == 0);
        fs::remove(silent_out);
        CHECK(run_cli("normalize " + cli_arg(silent) + cli_arg(silent_out), log) == 5);
        CHECK(read_text(log).find("nothing to normalise against") != std::string::npos);
        CHECK_FALSE(fs::exists(silent_out));
    }
    SECTION("a mono stream has only a 2 channel presentation, an MLP stream is refused") {
        const fs::path out = tone.dir / "normalize_mono_out.thd";
        const fs::path mono_wav = tone.dir / "normalize_mono.wav";
        const fs::path mono = tone.dir / "normalize_mono.thd";
        const std::vector<std::int32_t> all_channels = tone_samples();
        std::vector<std::int32_t> first_channel;
        for (std::size_t n = 0; n < kToneFrames; ++n) {
            first_channel.push_back(all_channels[n * 6]);
        }
        write_wav(mono_wav, 48000, 1, 0x4, first_channel);
        REQUIRE(run_cli("truehd-encode " + cli_arg(mono_wav) + cli_arg(mono), log) == 0);
        REQUIRE(run_cli("normalize " + cli_arg(mono) + cli_arg(out), log) == 0);
        CHECK(read_text(log).find("2ch  measured") != std::string::npos);
        CHECK(read_text(log).find("6ch") == std::string::npos);
        CHECK(channel_meanings(out).front().sixch_dialogue_norm == 0);
        fs::remove(out);
        CHECK(run_cli("normalize " + cli_arg(fixture("mlp_st48_s24.mlp")) + cli_arg(out), log) ==
              kExitUsage);
        CHECK(read_text(log).find("MLP") != std::string::npos);
        CHECK_FALSE(fs::exists(out));
    }
    SECTION("options it does not apply are refused by name; E-AC-3 still normalises") {
        const fs::path out = tone.dir / "normalize_refused.thd";
        CHECK(run_cli("normalize " + cli_arg(tone.thd) + cli_arg(out) + "dialnorm=27", log) ==
              kExitUsage);
        CHECK(read_text(log).find("normalize does not apply dialnorm=27") != std::string::npos);
        CHECK_FALSE(fs::exists(out));
        CHECK(run_cli("normalize " + cli_arg(tone.thd) + cli_arg(out) + "truehd-dialnorm-6ch=3",
                      log) == kExitUsage);
        CHECK_FALSE(fs::exists(out));
        const fs::path ec3 = fixture("../audio/reference_51_eac3_448k_cplbndstrce0.ec3");
        REQUIRE(run_cli("normalize " + cli_arg(ec3) + cli_arg(tone.dir / "normalized.ec3"), log) ==
                0);
        CHECK(read_text(log).find("normalised ") != std::string::npos);
    }
    SECTION("a damaged stream fails the measurement, strict, and writes nothing") {
        const fs::path bad = damaged_copy("truehd_st48_s24.thd", tone.dir);
        const fs::path out = tone.dir / "normalize_damaged_out.thd";
        fs::remove(out);
        CHECK(run_cli("normalize " + cli_arg(bad) + cli_arg(out), log) == kExitInput);
        CHECK_FALSE(fs::exists(out));
    }
}

namespace {

// The tone scaled so that its 6 channel integrated loudness is `target` LKFS, as 24-bit samples.
std::vector<std::int32_t> tone_at(double target) {
    using iclforge::base::Speaker;
    const std::array<Speaker, 6> bed{Speaker::kLeft,         Speaker::kRight,
                                     Speaker::kCentre,       Speaker::kLfe,
                                     Speaker::kLeftSurround, Speaker::kRightSurround};
    const std::vector<std::int32_t> tone = tone_samples();
    const double gain = std::pow(10.0, (target - meter_lkfs(tone, bed, 6)) / 20.0);
    std::vector<std::int32_t> scaled;
    for (const std::int32_t sample : tone) {
        scaled.push_back(
            static_cast<std::int32_t>(std::lround(static_cast<double>(sample) * gain)));
    }
    return scaled;
}

// White noise at full scale, six channels, a second of it: more bits than a rate of a few Mbit/s.
std::vector<std::int32_t> noise_samples() {
    std::vector<std::int32_t> samples;
    std::uint32_t state = 12345;
    for (std::size_t i = 0; i < kToneFrames * 6; ++i) {
        state = (state * 1664525U) + 1013904223U;
        samples.push_back(static_cast<std::int32_t>(state >> 8U) - 8388608);
    }
    return samples;
}

}  // namespace

TEST_CASE(
    "qc of a TrueHD stream holds its integrity, measures each presentation and compares the "
    "dialogue norm",
    "[forge-cli][truehd][qc]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "qc.log";
    using iclforge::base::Speaker;
    const std::array<Speaker, 6> bed{Speaker::kLeft,         Speaker::kRight,
                                     Speaker::kCentre,       Speaker::kLfe,
                                     Speaker::kLeftSurround, Speaker::kRightSurround};
    const double lkfs_6ch = meter_lkfs(tone_samples(), bed, 6);

    SECTION("a sound stream passes, and the report names every check and presentation") {
        REQUIRE(run_cli("qc " + cli_arg(tone.thd), log) == 0);
        const std::string text = read_text(log);
        CHECK(text.find("qc: ") != std::string::npos);
        CHECK(text.find("(TrueHD, L R C LFE Ls Rs, 48000 Hz, 1200 access unit(s)") !=
              std::string::npos);
        CHECK(text.find("integrity (TH spec 6.2 parity and CRC, 7.3 lossless check, 18 data "
                        "rate):") != std::string::npos);
        CHECK(text.find("access units         1200 read, 0 byte(s) skipped, 0 unreadable  PASS") !=
              std::string::npos);
        CHECK(text.find(" 0 failed (check nibble, major sync, restart header, parity, segment "
                        "CRC)  PASS") != std::string::npos);
        CHECK(text.find("interval(s) ok, 0 failed  PASS") != std::string::npos);
        CHECK(text.find("data rate            18.00 Mbit/s declared") != std::string::npos);
        CHECK(text.find("provisional") != std::string::npos);
        CHECK(text.find("integrity verdict: PASS") != std::string::npos);
        CHECK(text.find("2ch (L R):") != std::string::npos);
        CHECK(text.find("6ch (L R C LFE Ls Rs), the presentation the gates are judged on:") !=
              std::string::npos);
        CHECK(text.find(fmt::format("integrated loudness  {:>+8.2f} LKFS", lkfs_6ch)) !=
              std::string::npos);
        // Nothing is gated without a preset.
        CHECK(text.find("gates:") == std::string::npos);
        // A container carries the same stream and gives the same report.
        const fs::path mkv = tone.dir / "qc_tone.mkv";
        REQUIRE(run_cli("mkv " + cli_arg(tone.thd) + cli_arg(mkv), log) == 0);
        REQUIRE(run_cli("qc " + cli_arg(mkv), log) == 0);
        CHECK(after_first_line(read_text(log)) == after_first_line(text));
    }
    SECTION("the dialogue norm it carries is compared with the measurement") {
        // The stream as it was written: no norm, so the claim is far from the measurement.
        REQUIRE(run_cli("qc " + cli_arg(tone.thd), log) == 0);
        const std::string before = read_text(log);
        CHECK(before.find("measurement-derived dialogue norm would be " +
                          std::to_string(dialnorm_of(lkfs_6ch)) + ", not 0") != std::string::npos);
        CHECK(before.find("control-enabled bit is off, so a decoder may not apply it") !=
              std::string::npos);
        CHECK(before.find("embedded metadata (provisional, no oracle until the DEE set") !=
              std::string::npos);
        // Normalised, with the control bit on: the same value, and the claim matches.
        const fs::path set = tone.dir / "qc_normalized.thd";
        REQUIRE(run_cli("normalize " + cli_arg(tone.thd) + cli_arg(set), log) == 0);
        const fs::path on = tone.dir / "qc_normalized_on.thd";
        REQUIRE(run_cli("metadata " + cli_arg(set) + cli_arg(on) + "truehd-control-6ch=on", log) ==
                0);
        REQUIRE(run_cli("qc " + cli_arg(on), log) == 0);
        const std::string after = read_text(log);
        // Both presentations match: the 2 channel field holds the norm plus 6 and qc takes the 6
        // off before it compares (ERRATA.md question 51).
        const auto matches = [&after]() {
            std::size_t count = 0;
            for (auto at = after.find("(matches)"); at != std::string::npos;
                 at = after.find("(matches)", at + 1)) {
                ++count;
            }
            return count;
        };
        CHECK(matches() == 2);
        CHECK(after.find(", the field's ") != std::string::npos);
        CHECK(after.find("control on, dialogue norm " + std::to_string(dialnorm_of(lkfs_6ch))) !=
              std::string::npos);
        CHECK(after.find("claimed              " +
                         fmt::format("{:>+8.2f}", 0.0 - dialnorm_of(lkfs_6ch))) !=
              std::string::npos);
        // The delta is the measurement less the claim.
        CHECK(after.find(fmt::format("delta                {:>+8.2f} dB",
                                     lkfs_6ch + dialnorm_of(lkfs_6ch))) != std::string::npos);
    }
    SECTION(
        "the preset gates judge the largest presentation, or the one truehd-presentation= "
        "names") {
        // The tone is far above -23 LKFS: EBU R 128 s2 fails and the exit status says a gate
        // failed.
        CHECK(run_cli("qc " + cli_arg(tone.thd) + "preset=ebu-r128-s2", log) == 6);
        const std::string failing = read_text(log);
        CHECK(failing.find("gates:") != std::string::npos);
        CHECK(failing.find("ebu-r128-s2") != std::string::npos);
        CHECK(failing.find("verdict: FAIL") != std::string::npos);
        CHECK(failing.find("integrity verdict: PASS") != std::string::npos);
        // The report of a run whose gate failed is written all the same.
        const fs::path json = tone.dir / "qc_report.json";
        const fs::path html = tone.dir / "qc_report.html";
        CHECK(run_cli("qc " + cli_arg(tone.thd) + "preset=ebu-r128-s2 \"report=" + json.string() +
                          "\" \"report=" + html.string() + "\"",
                      log) == 6);
        const std::string report = read_text(json);
        CHECK(report.find("\"codec\": \"TrueHD\"") != std::string::npos);
        CHECK(report.find("\"result\": \"fail\"") != std::string::npos);
        CHECK(report.find("\"check\": \"Lossless check\"") != std::string::npos);
        CHECK(report.find("\"preset\": \"ebu-r128-s2\"") != std::string::npos);
        // Judged on one presentation: the other's gates are an empty list.
        CHECK(report.find("\"gates\": []") != std::string::npos);
        CHECK(read_text(html).find("Measured only") != std::string::npos);
        // Scaled to -23.0 LKFS and clear of -1 dBTP, the 6 channel presentation passes.
        const fs::path wav = tone.dir / "qc_minus23.wav";
        const fs::path thd = tone.dir / "qc_minus23.thd";
        write_wav(wav, 48000, 6, 0x60F, tone_at(-23.0));
        REQUIRE(run_cli("truehd-encode " + cli_arg(wav) + cli_arg(thd), log) == 0);
        CHECK(run_cli("qc " + cli_arg(thd) + "preset=ebu-r128-s2", log) == 0);
        CHECK(read_text(log).find("verdict: PASS") != std::string::npos);
        // The 2 channel presentation of that stream measures differently (its first two channels
        // only), and the same preset judged on it is a different verdict.
        run_cli("qc " + cli_arg(thd) + "preset=ebu-r128-s2 truehd-presentation=2ch", log);
        const std::string two = read_text(log);
        CHECK(two.find("2ch (L R), the presentation the gates are judged on:") !=
              std::string::npos);
        CHECK(two.find("6ch (L R C LFE Ls Rs):") != std::string::npos);
    }
    SECTION("what it is not asked to judge, or cannot, is refused by name") {
        for (const std::string option : {"layout=rendered", "objects=514", "programme=1",
                                         "truehd-check=lenient", "dialnorm=27"}) {
            DYNAMIC_SECTION(option) {
                CHECK(run_cli("qc " + cli_arg(tone.thd) + option, log) == kExitUsage);
                CHECK(read_text(log).find("qc does not apply " + option) != std::string::npos);
            }
        }
        CHECK(run_cli("qc " + cli_arg(tone.thd) + "verify-content", log) == kExitUsage);
        CHECK(run_cli("qc " + cli_arg(tone.thd) + "truehd-presentation=all", log) == kExitUsage);
        CHECK(run_cli("qc " + cli_arg(tone.thd) + "truehd-presentation=8ch", log) == kExitUsage);
        CHECK(read_text(log).find("has no 8ch presentation") != std::string::npos);
    }
    SECTION("E-AC-3 and AC-3 are judged as before, and the TrueHD option is warned about there") {
        const fs::path ec3 = fixture("../audio/reference_51_eac3_448k_cplbndstrce0.ec3");
        REQUIRE(run_cli("qc " + cli_arg(ec3) + "truehd-presentation=2ch", log) == 0);
        CHECK(read_text(log).find("is not TrueHD or MLP") != std::string::npos);
        CHECK(read_text(log).find("dialnorm check:") != std::string::npos);
    }
    SECTION("an MLP stream is checked, and says it has no channel meaning") {
        REQUIRE(run_cli("qc " + cli_arg(fixture("mlp_st48_s24.mlp")), log) == 0);
        const std::string text = read_text(log);
        CHECK(text.find("(MLP, ") != std::string::npos);
        CHECK(text.find("integrity verdict: PASS") != std::string::npos);
        CHECK(text.find("embedded metadata: none described for MLP") != std::string::npos);
    }
}

TEST_CASE("qc of a TrueHD stream fails, exit 6, on a damaged stream, a join, and a rate it breaks",
          "[forge-cli][truehd][qc]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "qc_fail.log";

    SECTION("a flipped bit is counted, not a reason to stop") {
        const fs::path bad = damaged_copy("truehd_st48_s24.thd", tone.dir);
        CHECK(run_cli("qc " + cli_arg(bad), log) == 6);
        const std::string text = read_text(log);
        CHECK(text.find("integrity verdict: FAIL") != std::string::npos);
        CHECK(text.find("(check nibble, major sync, restart header, parity, segment CRC)  FAIL") !=
              std::string::npos);
    }
    SECTION("bytes between units that are not a unit are counted") {
        std::vector<std::byte> bytes = read_bytes(fixture("truehd_st48_s24.thd"));
        std::size_t offset = 0;
        for (int unit = 0; unit < 10; ++unit) {
            offset += (((std::to_integer<std::size_t>(bytes[offset]) & 0xFU) << 8U) |
                       std::to_integer<std::size_t>(bytes[offset + 1])) *
                      2;
        }
        bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(offset), 9, std::byte{0x5A});
        const fs::path junk = tone.dir / "qc_junk.thd";
        {
            std::ofstream out{junk, std::ios::binary};
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
        }
        CHECK(run_cli("qc " + cli_arg(junk), log) == 6);
        CHECK(read_text(log).find("byte(s) skipped") != std::string::npos);
        CHECK(read_text(log).find("0 byte(s) skipped") == std::string::npos);
    }
    SECTION("two streams joined end to end fail the lossless check at the join") {
        // ERRATA.md question 20: the second stream's first restart header checks nothing.
        CHECK(run_cli("qc " + cli_arg(fixture("truehd_cat_st48_s24.thd")), log) == 6);
        CHECK(read_text(log).find("interval(s) ok, 1 failed  FAIL") != std::string::npos);
    }
    SECTION("a stream that cannot be sent within its declared peak rate") {
        const fs::path wav = tone.dir / "qc_noise.wav";
        const fs::path fits = tone.dir / "qc_noise_fits.thd";
        const fs::path late = tone.dir / "qc_noise_late.thd";
        write_wav(wav, 48000, 6, 0x60F, noise_samples());
        REQUIRE(run_cli("truehd-encode " + cli_arg(wav) + cli_arg(fits), log) == 0);
        REQUIRE(run_cli("truehd-encode " + cli_arg(wav) + cli_arg(late) +
                            "truehd-peak-rate=2000 truehd-rate-check=lenient",
                        log) == 0);
        CHECK(run_cli("qc " + cli_arg(fits), log) == 0);
        CHECK(run_cli("qc " + cli_arg(late), log) == 6);
        const std::string text = read_text(log);
        CHECK(text.find("data rate            2.00 Mbit/s declared") != std::string::npos);
        CHECK(text.find("ms short)  FAIL") != std::string::npos);
        CHECK(text.find(", 0 unit(s) start before") == std::string::npos);
        // Everything else about that stream is sound.
        CHECK(text.find("interval(s) ok, 0 failed  PASS") != std::string::npos);
    }
    SECTION("nothing to read is an input error, not a failed gate") {
        const fs::path empty = tone.dir / "qc_empty.thd";
        { std::ofstream{empty, std::ios::binary}; }
        const int status = run_cli("qc " + cli_arg(empty), log);
        CHECK(status != 0);
        CHECK(status != 6);
    }
}

TEST_CASE("qc of a TrueHD stream holds the word that ends it to the rules of the player",
          "[forge-cli][truehd][qc][terminators]") {
    // TH spec 16.5 and the DEE findings report spec-answers-2026-11-04 D10: a stream may end in
    // terminatorA and a count (0xD234E000 | zero_samples) or in 0xD234D234, or in neither; the word
    // belongs in the last access unit only; nothing else may follow the last block; the count is
    // below 4096. The decoder takes all of it; qc counts it.
    namespace th = iclforge::truehd;
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "qc_end.log";
    // 47,987 frames are not a whole number of access units, so the encoder ends the stream with
    // terminatorA and the count of the samples that pad the last unit.
    std::vector<std::int32_t> samples = tone_samples();
    samples.resize(47987 * 6);
    const fs::path wav = tone.dir / "qc_end.wav";
    const fs::path stream = tone.dir / "qc_end.thd";
    write_wav(wav, 48000, 6, 0x60F, samples);
    REQUIRE(run_cli("truehd-encode " + cli_arg(wav) + cli_arg(stream), log) == 0);
    const std::vector<std::byte> good = read_bytes(stream);
    const auto write = [&tone](const std::string& name, const std::vector<std::byte>& bytes) {
        const fs::path path = tone.dir / name;
        std::ofstream out{path, std::ios::binary};
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        return path;
    };
    // The stream with `word` as the last 32 bits of the payload of every substream of its last
    // unit, and the parity and CRC bytes that cover them made again, so that nothing else is wrong.
    const auto with_word = [&good](std::uint32_t word) {
        std::vector<std::byte> bytes = good;
        const auto info = th::probe_stream(bytes);
        REQUIRE(info.has_value());
        th::ElementaryReader reader{std::span<const std::byte>{bytes}};
        std::span<const std::byte> last;
        while (const auto unit = reader.next()) {
            last = *unit;
        }
        const auto parsed = th::parse_access_unit(last, info->num_substreams, true);
        REQUIRE(parsed.has_value());
        for (int i = 0; i < parsed->num_substreams; ++i) {
            const auto index = static_cast<std::size_t>(i);
            const auto segment = parsed->segments[index];
            REQUIRE(parsed->entries[index].crc_present);
            std::byte* base = bytes.data() + (segment.data() - bytes.data());
            const std::size_t payload = segment.size() - 2;
            for (unsigned b = 0; b < 4; ++b) {
                base[payload - 4 + b] = static_cast<std::byte>((word >> (24U - (8U * b))) & 0xFFU);
            }
            const std::span<const std::byte> covered{base, payload};
            base[payload] = static_cast<std::byte>(th::substream_parity(covered));
            base[payload + 1] = static_cast<std::byte>(th::substream_crc(covered));
        }
        return bytes;
    };

    SECTION("a stream with no word, and one that ends on one, pass") {
        CHECK(run_cli("qc " + cli_arg(tone.thd), log) == 0);
        CHECK(read_text(log).find(
                  "stream end           0 terminator word(s) at most in a substream, 0 not in the "
                  "last unit, 0 illegal word(s) after the last block, 0 zero_samples count(s) of "
                  "4096 or more  PASS") != std::string::npos);
        CHECK(run_cli("qc " + cli_arg(stream), log) == 0);
        CHECK(read_text(log).find(
                  "stream end           1 terminator word(s) at most in a substream, 0 not in the "
                  "last unit, 0 illegal word(s) after the last block, 0 zero_samples count(s) of "
                  "4096 or more  PASS") != std::string::npos);
    }
    SECTION("the end-of-stream marker, and a count of none or of a few samples, pass") {
        // A count above the unit's samples is a unit the decoder cannot read, not a word to judge.
        for (const std::uint32_t word : {0xD234D234U, 0xD234E000U, 0xD234E01CU}) {
            CHECK(run_cli("qc " + cli_arg(write("qc_end_legal.thd", with_word(word))), log) == 0);
            CHECK(read_text(log).find("0 zero_samples count(s) of 4096 or more  PASS") !=
                  std::string::npos);
        }
    }
    SECTION("the word in a unit that is not the last fails") {
        std::vector<std::byte> twice = good;
        twice.insert(twice.end(), good.begin(), good.end());
        CHECK(run_cli("qc " + cli_arg(write("qc_end_twice.thd", twice)), log) == 6);
        const std::string text = read_text(log);
        CHECK(text.find("2 terminator word(s) at most in a substream, 1 not in the last unit") !=
              std::string::npos);
        CHECK(text.find("of 4096 or more  FAIL") != std::string::npos);
        CHECK(text.find("integrity verdict: FAIL") != std::string::npos);
    }
    SECTION("a word that begins 0xD234 and is neither form fails") {
        for (const std::uint32_t word : {0xD234A000U, 0xD234D233U, 0xD2340000U}) {
            CHECK(run_cli("qc " + cli_arg(write("qc_end_illegal.thd", with_word(word))), log) == 6);
            const std::string text = read_text(log);
            CHECK(text.find("0 not in the last unit, 1 illegal word(s) after the last block, 0 "
                            "zero_samples count(s) of 4096 or more  FAIL") != std::string::npos);
            // Everything else about the stream is sound: the checks were made again.
            CHECK(text.find("restart header, parity, segment CRC)  PASS") != std::string::npos);
            CHECK(text.find("interval(s) ok, 0 failed  PASS") != std::string::npos);
        }
    }
    SECTION("a zero_samples of 4096 or more fails, by itself") {
        for (const std::uint32_t count : {0x1000U, 0x100DU, 0x1FFFU}) {
            CHECK(run_cli("qc " + cli_arg(write("qc_end_big.thd", with_word(0xD234E000U | count))),
                          log) == 6);
            CHECK(read_text(log).find("0 illegal word(s) after the last block, 1 zero_samples "
                                      "count(s) of 4096 or more  FAIL") != std::string::npos);
        }
    }
}

TEST_CASE("fmp4 and transcode refuse by name what they do not do with a TrueHD stream",
          "[forge-cli][truehd][refusals]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "refusals.log";
    const fs::path out = tone.dir / "refused_out";
    SECTION("fmp4") {
        CHECK(run_cli("fmp4 " + cli_arg(tone.thd) + cli_arg(out), log) == kExitUsage);
        const std::string text = read_text(log);
        CHECK(text.find("is TrueHD or MLP") != std::string::npos);
        CHECK(text.find("CMAF, HLS or DASH") != std::string::npos);
        CHECK(text.find("lost sync") == std::string::npos);
    }
    SECTION("transcode to an AC-4 layout no presentation has") {
        const fs::path ac4 = tone.dir / "refused_out.ac4";
        CHECK(run_cli("transcode " + cli_arg(tone.thd) + cli_arg(ac4) + "192 714", log) ==
              kExitUsage);
        CHECK(read_text(log).find("714") != std::string::npos);
        CHECK_FALSE(fs::exists(ac4));
    }
    SECTION("transcode applies few options, and says which") {
        const fs::path ac3 = tone.dir / "refused_out.ac3";
        CHECK(run_cli("transcode " + cli_arg(tone.thd) + cli_arg(ac3) + "programme=2", log) == kExitUsage);
        CHECK(read_text(log).find("refused, not dropped") != std::string::npos);
        CHECK_FALSE(fs::exists(ac3));
    }
}

namespace {

// The RMS of channel `channel` of a 24-bit WAV (forge's, 68-byte header) or a 16-bit one, over the
// middle half of the samples, so that the encoder's delay and tail are out of it.
double channel_rms(const fs::path& wav_path, std::uint32_t channel, std::uint32_t& channels_out) {
    const std::vector<std::byte> bytes = read_bytes(wav_path);
    REQUIRE(bytes.size() > 44);
    // Walk the chunks to the format and the data.
    std::size_t at = 12;
    std::uint32_t channels = 0;
    std::uint32_t bits = 0;
    std::size_t data = 0;
    std::size_t data_size = 0;
    while (at + 8 <= bytes.size()) {
        const std::string id{reinterpret_cast<const char*>(bytes.data() + at), 4};
        const std::size_t size = le(bytes, at + 4, 4);
        if (id == "fmt ") {
            channels = le(bytes, at + 10, 2);
            bits = le(bytes, at + 22, 2);
        } else if (id == "data") {
            data = at + 8;
            data_size = std::min<std::size_t>(size, bytes.size() - data);
            break;
        }
        at += 8 + size + (size & 1U);
    }
    REQUIRE(channels > channel);
    REQUIRE((bits == 16 || bits == 24 || bits == 32));  // 32 bits: IEEE float, as a DD+ decode writes
    channels_out = channels;
    const std::size_t width = bits / 8;
    const std::size_t frames = data_size / (width * channels);
    double sum = 0.0;
    std::size_t counted = 0;
    for (std::size_t frame = frames / 4; frame < frames * 3 / 4; ++frame) {
        const std::size_t offset = data + (frame * channels + channel) * width;
        double sample = 0.0;
        if (bits == 32) {
            std::uint32_t raw = 0;
            for (std::size_t i = 0; i < width; ++i) {
                raw |= std::to_integer<std::uint32_t>(bytes[offset + i]) << (8U * i);
            }
            float value = 0.0F;
            std::memcpy(&value, &raw, sizeof value);
            sample = static_cast<double>(value);
        } else {
            std::int32_t value = 0;
            for (std::size_t i = 0; i < width; ++i) {
                value |= static_cast<std::int32_t>(std::to_integer<std::uint32_t>(bytes[offset + i])
                                                   << (8U * i + (32U - bits)));
            }
            sample = static_cast<double>(value) / 2147483648.0;
        }
        sum += sample * sample;
        ++counted;
    }
    return std::sqrt(sum / static_cast<double>(counted));
}

}  // namespace

TEST_CASE("transcode of a TrueHD stream to AC-3, E-AC-3 and AC-4 keeps the programme",
          "[forge-cli][truehd][transcode]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "transcode.log";
    const std::string in = cli_arg(tone.thd);
    // The tone's channels are sines of known size (kToneShare); a lossy encode keeps each within a
    // dB or so of its RMS, and the channel they are in.
    for (const std::string suffix : {"ac3", "ec3", "ac4"}) {
        DYNAMIC_SECTION(suffix) {
            const fs::path coded = tone.dir / ("transcoded." + suffix);
            const fs::path decoded = tone.dir / ("transcoded_" + suffix + ".wav");
            fs::remove(coded);
            REQUIRE(run_cli("transcode " + in + cli_arg(coded) + "448", log) == 0);
            CHECK(read_text(log).find("dialogue norm") != std::string::npos);
            REQUIRE(fs::exists(coded));
            REQUIRE(run_cli("decode " + cli_arg(coded) + cli_arg(decoded), log) == 0);
            std::uint32_t channels = 0;
            for (std::uint32_t channel = 0; channel < 6; ++channel) {
                // The WAV of a 5.1 decode lists L R C LFE Ls Rs; the LFE is band-limited and a
                // 1 kHz tone is out of its range, so only the full-range channels are compared.
                if (channel == 3) {
                    continue;
                }
                const double rms = channel_rms(decoded, channel, channels);
                const double wanted = kToneShare[channel] / std::sqrt(2.0);
                CHECK(channels == 6);
                CHECK(std::abs(20.0 * std::log10(rms / wanted)) < 1.5);
            }
        }
    }
    SECTION("the 2ch presentation is a stereo programme") {
        const fs::path coded = tone.dir / "transcoded_2ch.ac3";
        const fs::path decoded = tone.dir / "transcoded_2ch.wav";
        REQUIRE(run_cli("transcode " + in + cli_arg(coded) + "192 truehd-presentation=2ch", log) == 0);
        REQUIRE(run_cli("decode " + cli_arg(coded) + cli_arg(decoded), log) == 0);
        std::uint32_t channels = 0;
        const double left = channel_rms(decoded, 0, channels);
        CHECK(channels == 2);
        CHECK(std::abs(20.0 * std::log10(left / (kToneShare[0] / std::sqrt(2.0)))) < 1.5);
    }
    SECTION("a stereo AC-4 is the 2ch presentation") {
        const fs::path coded = tone.dir / "transcoded_2ch.ac4";
        const fs::path decoded = tone.dir / "transcoded_2ch_ac4.wav";
        REQUIRE(run_cli("transcode " + in + cli_arg(coded) + "128 stereo", log) == 0);
        REQUIRE(run_cli("decode " + cli_arg(coded) + cli_arg(decoded), log) == 0);
        std::uint32_t channels = 0;
        const double left = channel_rms(decoded, 0, channels);
        CHECK(channels == 2);
        CHECK(std::abs(20.0 * std::log10(left / (kToneShare[0] / std::sqrt(2.0)))) < 1.5);
    }
    SECTION("the dialogue norm the stream stores is carried as the dialnorm") {
        // The 6 channel field is the dialnorm; the 2 channel field is the dialnorm plus 6.
        const fs::path coded = tone.dir / "stored_dialnorm.thd";
        REQUIRE(run_cli("truehd-encode " + cli_arg(tone.wav) + cli_arg(coded) +
                            "truehd-dialnorm-6ch=27 truehd-dialnorm-2ch=33",
                        log) == 0);
        const auto dialnorm_of = [&](const std::string& options) {
            const fs::path ac3 = tone.dir / "stored_dialnorm.ac3";
            const fs::path wav = tone.dir / "stored_dialnorm.wav";
            fs::remove(ac3);
            REQUIRE(run_cli("transcode " + cli_arg(coded) + cli_arg(ac3) + "448 " + options, log) ==
                    0);
            REQUIRE(run_cli("decode " + cli_arg(ac3) + cli_arg(wav), log) == 0);
            return read_text(log);
        };
        CHECK(dialnorm_of("").find("metadata: dialnorm 27 ") != std::string::npos);
        CHECK(dialnorm_of("truehd-presentation=6ch").find("metadata: dialnorm 27 ") !=
              std::string::npos);
        CHECK(dialnorm_of("truehd-presentation=2ch").find("metadata: dialnorm 27 ") !=
              std::string::npos);
        // AC-4's dialnorm is the same level, in dBFS.
        const fs::path ac4 = tone.dir / "stored_dialnorm.ac4";
        REQUIRE(run_cli("transcode " + cli_arg(coded) + cli_arg(ac4) + "192", log) == 0);
        REQUIRE(run_cli("probe " + cli_arg(ac4), log) == 0);
        CHECK(read_text(log).find("-27") != std::string::npos);
        // The operator's word beats the stream's.
        CHECK(dialnorm_of("dialnorm=20").find("metadata: dialnorm 20 ") != std::string::npos);
    }
    SECTION("a stream that stores no dialogue norm keeps the encoder's default, and says so") {
        REQUIRE(run_cli("transcode " + in + cli_arg(tone.dir / "no_dialnorm.ac3") + "448", log) == 0);
        CHECK(read_text(log).find("stores no dialogue norm") != std::string::npos);
    }
    SECTION("to stdout, nothing but the stream is written there") {
        const fs::path piped = tone.dir / "transcoded_stdout.ac3";
        const std::string command = "\"" + std::string(ICLFORGE_CLI_EXE) + "\" transcode " + in + "- 448 codec=ac3 > " +
                                    cli_arg(piped) + "2> " + cli_arg(tone.dir / "stderr.log");
        REQUIRE(iclforge::test::platform::run_shell(command) == 0);
        CHECK(fs::file_size(piped) > 1000);
        const std::vector<std::byte> bytes = read_bytes(piped);
        REQUIRE(bytes.size() > 2);
        CHECK(bytes[0] == std::byte{0x0B});
        CHECK(bytes[1] == std::byte{0x77});
    }
}

// --- a write that fails ------------------------------------------------------------------------
// The streams are buffered, and a TrueHD file this small is still in the buffer when the last write
// call returns: the kernel sees it only when the stream is flushed or closed. A command that checks
// the write calls and not the flush reports success for a file that was never written.

TEST_CASE("truehd-encode reports an output that could not be written", "[forge-cli][truehd][truehd-encode]") {
    std::error_code ec;
    if (!fs::is_character_file("/dev/full", ec)) {
        SKIP("no /dev/full character device here");
    }
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "full.log";
    const fs::path source = dir / "full_source.wav";
    std::vector<std::int32_t> samples;
    for (std::int32_t i = 0; i < 2 * 2400; ++i) {
        samples.push_back((i * 37) % 64 - 32);
    }
    write_wav(source, 48000, 2, 0x3, samples);

    // The same encode to a file of its own: small enough for one buffer, and a good one.
    const fs::path good = dir / "full_good.thd";
    REQUIRE(run_cli("truehd-encode \"" + source.string() + "\" \"" + good.string() + "\"", log) == 0);
    REQUIRE(fs::file_size(good) < 4096);

    // A link of this test's own to /dev/full for each name the encode writes: the open succeeds and
    // every write the kernel sees fails with ENOSPC.
    for (const std::string container : {"thd", "mkv", "mp4", "ts"}) {
        CAPTURE(container);
        const fs::path link = dir / ("full_device." + container);
        fs::remove(link, ec);
        fs::create_symlink("/dev/full", link, ec);
        if (ec) {
            SKIP("cannot create a symlink here");
        }
        CHECK(run_cli("truehd-encode \"" + source.string() + "\" \"" + link.string() + "\"", log) !=
              0);
        CHECK(read_text(log).find("write failed") != std::string::npos);
        fs::remove(link, ec);
    }

    // The container commands, from the stream that was just written.
    for (const std::string command : {"mkv", "mp4", "ts"}) {
        CAPTURE(command);
        const fs::path link = dir / ("full_convert." + command);
        fs::remove(link, ec);
        fs::create_symlink("/dev/full", link, ec);
        if (ec) {
            SKIP("cannot create a symlink here");
        }
        CHECK(run_cli(command + " \"" + good.string() + "\" \"" + link.string() + "\"", log) != 0);
        CHECK(read_text(log).find("write failed") != std::string::npos);
        fs::remove(link, ec);
    }
}

TEST_CASE("decode channels=2 is the stream's own 2 channel presentation", "[forge-cli][truehd][options]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "channels.log";
    const std::string in = cli_arg(tone.thd);
    const fs::path two = tone.dir / "channels_two.wav";
    const fs::path named = tone.dir / "channels_named.wav";
    const fs::path coded = tone.dir / "channels_coded.wav";
    const fs::path best = tone.dir / "channels_best.wav";
    REQUIRE(run_cli("decode " + in + cli_arg(two) + "channels=2", log) == 0);
    REQUIRE(run_cli("decode " + in + cli_arg(named) + "truehd-presentation=2ch", log) == 0);
    CHECK(read_wav(two).channels == 2);
    CHECK(read_wav(two).s32le == read_wav(named).s32le);  // the same substream, not a fold
    SECTION("as-coded is what a decode does, and an option that disagrees is refused") {
        REQUIRE(run_cli("decode " + in + cli_arg(coded) + "channels=as-coded", log) == 0);
        REQUIRE(run_cli("decode " + in + cli_arg(best), log) == 0);
        CHECK(read_wav(coded).s32le == read_wav(best).s32le);
        CHECK(run_cli("decode " + in + cli_arg(tone.dir / "channels_bad.wav") +
                          "channels=2 truehd-presentation=6ch",
                      log) == kExitUsage);
        CHECK(read_text(log).find("asks for another") != std::string::npos);
    }
    SECTION("loudness says the dialnorm it implies beside the stream's own") {
        const fs::path stored = tone.dir / "loudness_dialnorm.thd";
        REQUIRE(run_cli("truehd-encode " + cli_arg(tone.wav) + cli_arg(stored) +
                            "truehd-dialnorm-6ch=11",
                        log) == 0);
        REQUIRE(run_cli("loudness " + cli_arg(stored), log) == 0);
        const std::string text = read_text(log);
        CHECK(text.find("dialnorm ") != std::string::npos);
        CHECK(text.find("the stream's own dialnorm 11") != std::string::npos);
        REQUIRE(run_cli("loudness " + in, log) == 0);
        CHECK(read_text(log).find("the stream stores no dialogue norm") != std::string::npos);
    }
}

TEST_CASE("silence and sine with a .thd output make TrueHD streams", "[forge-cli][truehd][generators]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "generators.log";
    const fs::path stream = tone.dir / "generated.thd";
    const fs::path wav = tone.dir / "generated.wav";

    SECTION("sine is the signal the formula gives, sample for sample") {
        // 1 s, 1000 Hz at 50%, stereo: a tone in each channel, the second a quarter higher.
        REQUIRE(run_cli("sine " + cli_arg(stream) + "1 192 1000 50 stereo", log) == 0);
        REQUIRE(run_cli("decode " + cli_arg(stream) + cli_arg(wav), log) == 0);
        const Wav decoded = read_wav(wav);
        CHECK(decoded.channels == 2);
        CHECK(decoded.rate == 48000);
        REQUIRE(decoded.s32le.size() == 48000U * 2U * 4U);
        for (const std::size_t n : {std::size_t{0}, std::size_t{1}, std::size_t{12}, std::size_t{4801}, std::size_t{47999}}) {
            for (std::size_t c = 0; c < 2; ++c) {
                const double hz = 1000.0 * (1.0 + 0.25 * static_cast<double>(c));
                const float sample = static_cast<float>(
                    0.5 * std::sin(2.0 * 3.14159265358979323846 * hz * static_cast<double>(n) / 48000.0));
                const auto expected = static_cast<std::int32_t>(
                    std::clamp(std::nearbyint(static_cast<double>(sample) * 8388608.0), -8388608.0, 8388607.0));
                const std::size_t at = (n * 2 + c) * 4;
                const auto got = static_cast<std::int32_t>(
                    le(std::vector<std::byte>(decoded.s32le.begin() + static_cast<std::ptrdiff_t>(at),
                                              decoded.s32le.begin() + static_cast<std::ptrdiff_t>(at + 4)),
                       0, 4)) >> 8;
                CHECK(got == expected);
            }
        }
    }
    SECTION("silence decodes to zeros, and is small") {
        REQUIRE(run_cli("silence " + cli_arg(stream) + "1", log) == 0);
        CHECK(fs::file_size(stream) < 20000);
        REQUIRE(run_cli("decode " + cli_arg(stream) + cli_arg(wav), log) == 0);
        const Wav decoded = read_wav(wav);
        CHECK(decoded.channels == 2);
        CHECK(std::ranges::all_of(decoded.s32le, [](std::byte b) { return b == std::byte{0}; }));
    }
    SECTION("a 5.1 layout names its speakers as decode writes them") {
        REQUIRE(run_cli("sine " + cli_arg(stream) + "1 192 440 25 51", log) == 0);
        REQUIRE(run_cli("decode " + cli_arg(stream) + cli_arg(wav), log) == 0);
        const Wav decoded = read_wav(wav);
        CHECK(decoded.channels == 6);
        CHECK(decoded.mask == 0x60F);
    }
    SECTION("what a lossless generator does not have is refused") {
        CHECK(run_cli("sine " + cli_arg(stream) + "1 192 440 25 5.0c", log) == kExitUsage);
        CHECK(read_text(log).find("mono, stereo, 51 or 71") != std::string::npos);
        CHECK(run_cli("sine " + cli_arg(stream) + "1 192 440 25 stereo dialnorm=27", log) ==
              kExitUsage);
        CHECK(read_text(log).find("does not apply dialnorm=27") != std::string::npos);
    }
}

namespace {

// A build with no audio backend (the ALSA-less and ADM legs) refuses monitor, record and live
// before their handlers run (main.cpp's Needs check), with this sentence and kExitUnavailable. The
// option refusals the cases below look for come from the handlers, so there they are not reachable.
bool refused_for_want_of_audio(const std::string& text) {
    return text.find("is unavailable on this platform") != std::string::npos;
}

}  // namespace

TEST_CASE("monitor reads a TrueHD stream: it plays it, or says why the output cannot",
          "[forge-cli][truehd][monitor]") {
    // On a machine with speakers this plays the second of tone; with none (a CI leg, this one) the
    // device is what is missing, and the run says so with the exit status of a missing output.
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "monitor.log";
    const std::string in = cli_arg(tone.thd);
    SECTION("the stream is read, not refused") {
        // By default a stereo output gets the stream's own 2 channel presentation; best asks for
        // all of the channels on any output.
        const int code = run_cli("monitor " + in + "truehd-presentation=best", log);
        const std::string text = read_text(log);
        CHECK(code != kExitUsage);
        CHECK(text.find("does not read") == std::string::npos);
        if (code == 0) {
            CHECK(text.find("monitoring ") != std::string::npos);
            CHECK(text.find("(TrueHD, 6 channels (L R C LFE Ls Rs), 48000 Hz)") !=
                  std::string::npos);
            CHECK(text.find("played ") != std::string::npos);
        }
    }
    SECTION("with no presentation asked for, a stereo output gets the 2 channel one") {
        const int code = run_cli("monitor " + in, log);
        const std::string text = read_text(log);
        CHECK(code != kExitUsage);
        if (code == 0) {
            const bool stereo = text.find("the output renders 2 channels: playing the stream's "
                                          "2ch presentation") != std::string::npos;
            CHECK((text.find("(TrueHD, 2 channels (L R), 48000 Hz)") != std::string::npos) ==
                  stereo);
        }
    }
    SECTION("the presentation is chosen as decode chooses it, and what monitor does not apply is refused") {
        CHECK(run_cli("monitor " + in + "truehd-presentation=2ch", log) != kExitUsage);
        if (refused_for_want_of_audio(read_text(log))) {
            return;
        }
        CHECK(run_cli("monitor " + in + "dialnorm=27", log) == kExitUsage);
        CHECK(read_text(log).find("does not apply dialnorm=27") != std::string::npos);
        CHECK(run_cli("monitor " + in + "truehd-presentation=7ch", log) == kExitUsage);
    }
}

TEST_CASE("record codec=truehd takes a lossless stream, or says why the device cannot",
          "[forge-cli][truehd][record]") {
    const ToneFiles& tone = tone_files();
    const fs::path log = tone.dir / "record.log";
    const fs::path stream = tone.dir / "recorded.thd";
    SECTION("a take, or the missing device named") {
        fs::remove(stream);
        const int code = run_cli("record " + cli_arg(stream) + "1 192 0 codec=truehd", log);
        const std::string text = read_text(log);
        CHECK(text.find("codec must be ac3, eac3 or ac4") == std::string::npos);
        if (code == 0) {
            // A machine with a capture device: what it heard is a TrueHD stream that decodes.
            REQUIRE(fs::exists(stream));
            CHECK(text.find("recorded 1 s from ") != std::string::npos);
            CHECK(run_cli("decode " + cli_arg(stream) + cli_arg(tone.dir / "recorded.wav"), log) == 0);
        } else {
            CHECK(code != kExitUsage);  // not a refusal of the option: the device is what is missing
            CHECK_FALSE(fs::exists(stream));
        }
    }
    SECTION("what it does not do is refused by name") {
        run_cli("record " + cli_arg(stream) + "1 192 0 codec=truehd", log);
        if (refused_for_want_of_audio(read_text(log))) {
            return;
        }
        CHECK(run_cli("record " + cli_arg(tone.dir / "recorded.ac3") + "1 192 0 codec=truehd", log) ==
              kExitUsage);
        CHECK(read_text(log).find("name the output .thd") != std::string::npos);
        CHECK(run_cli("record " + cli_arg(stream) + "1 192 0 codec=truehd dialnorm=27", log) == kExitUsage);
        CHECK(read_text(log).find("does not apply dialnorm=27") != std::string::npos);
        CHECK(run_cli("encode " + cli_arg(stream) + cli_arg(tone.dir / "x.thd") + "codec=truehd",
                      log) == kExitUsage);
        CHECK(read_text(log).find("does not code TrueHD") != std::string::npos);
    }
}

// ---- truehd-encode: several sources, named places (map=, src=, offset=) ---------------------------

namespace {

// `frames` interleaved samples of `channels` channels, each a different but fixed sequence: the value
// says which source it is (`seed`), which channel and which frame, so that a mix-up shows.
std::vector<std::int32_t> marked_samples(std::size_t frames, std::uint32_t channels, std::uint32_t seed) {
    std::vector<std::int32_t> samples;
    for (std::size_t n = 0; n < frames; ++n) {
        for (std::uint32_t c = 0; c < channels; ++c) {
            const std::uint32_t mixed =
                static_cast<std::uint32_t>(n) * 2654435761U + c * 40503U + seed * 977U;
            samples.push_back(static_cast<std::int32_t>((mixed >> 11U) & 0x7FFFFU) - 0x40000);
        }
    }
    return samples;
}

std::int32_t sample_of(const std::vector<std::int32_t>& interleaved, std::uint32_t channels,
                       std::size_t frame, std::uint32_t channel) {
    return interleaved[frame * channels + channel];
}

std::int32_t decoded_sample(const Wav& wav, std::size_t frame, std::uint32_t channel) {
    return static_cast<std::int32_t>(le(wav.s32le, (frame * wav.channels + channel) * 4, 4)) >> 8;
}

}  // namespace

TEST_CASE("truehd-encode places the channels of several sources by name with map=",
          "[forge-cli][truehd][truehd-encode][map]") {
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "map.log";
    constexpr std::size_t kFrames = 4800;
    const std::vector<std::int32_t> a = marked_samples(kFrames, 2, 1);  // L R
    const std::vector<std::int32_t> b = marked_samples(kFrames, 1, 2);  // C
    const std::vector<std::int32_t> c = marked_samples(kFrames, 3, 3);  // LFE Ls Rs
    const fs::path a_wav = dir / "map_a.wav";
    const fs::path b_wav = dir / "map_b.wav";
    const fs::path c_wav = dir / "map_c.wav";
    write_wav(a_wav, 48000, 2, 0x3, a);
    write_wav(b_wav, 48000, 1, 0x4, b);
    write_wav(c_wav, 48000, 3, 0, c);  // no mask: map= names the places
    const auto encode = [&](const std::string& tail, const fs::path& stream) {
        return run_cli("truehd-encode " + cli_arg(a_wav) + cli_arg(stream) + tail, log);
    };
    const auto decode = [&](const fs::path& stream, const fs::path& wav) {
        REQUIRE(run_cli("decode " + cli_arg(stream) + cli_arg(wav), log) == 0);
        return read_wav(wav);
    };

    SECTION("channels from three sources land in the stream's order, whatever the map's") {
        const fs::path stream = dir / "map_six.thd";
        REQUIRE(encode("src=" + b_wav.string() + " src=" + c_wav.string() +
                           " map=2.2:Rs,2.1:Ls,2.0:LFE,1.0:C,0.1:R,0.0:L verify",
                       stream) == 0);
        CHECK(read_text(log).find("placed ") != std::string::npos);
        const Wav out = decode(stream, dir / "map_six.wav");
        REQUIRE(out.channels == 6);
        CHECK(read_text(log).find("(L R C LFE Ls Rs)") != std::string::npos);
        REQUIRE(out.s32le.size() == kFrames * 6 * 4);
        bool equal = true;
        for (std::size_t n = 0; n < kFrames && equal; ++n) {
            equal = decoded_sample(out, n, 0) == sample_of(a, 2, n, 0) &&
                    decoded_sample(out, n, 1) == sample_of(a, 2, n, 1) &&
                    decoded_sample(out, n, 2) == sample_of(b, 1, n, 0) &&
                    decoded_sample(out, n, 3) == sample_of(c, 3, n, 0) &&
                    decoded_sample(out, n, 4) == sample_of(c, 3, n, 1) &&
                    decoded_sample(out, n, 5) == sample_of(c, 3, n, 2);
        }
        CHECK(equal);
    }

    SECTION("offset= puts silence ahead of a source, and a shorter source is padded with silence") {
        const fs::path short_wav = dir / "map_short.wav";
        write_wav(short_wav, 48000, 1, 0x4, marked_samples(1200, 1, 2));
        const fs::path stream = dir / "map_offset.thd";
        REQUIRE(encode("src=" + short_wav.string() + " map=0.0:L,0.1:R,1.0:C offset=1:0.025",
                       stream) == 0);
        const Wav out = decode(stream, dir / "map_offset.wav");
        REQUIRE(out.channels == 3);
        constexpr std::size_t kLead = 1200;  // 0.025 s at 48 kHz
        REQUIRE(out.s32le.size() / (4 * 3) == kFrames);  // the longest: source 0
        const std::vector<std::int32_t> shorter = marked_samples(1200, 1, 2);
        bool equal = true;
        for (std::size_t n = 0; n < kFrames && equal; ++n) {
            const std::int32_t want_c =
                n >= kLead && n < kLead + 1200 ? sample_of(shorter, 1, n - kLead, 0) : 0;
            equal = decoded_sample(out, n, 0) == sample_of(a, 2, n, 0) &&
                    decoded_sample(out, n, 2) == want_c;
        }
        CHECK(equal);
    }

    SECTION("offset= on a single file with no map= delays the whole file") {
        const fs::path stream = dir / "map_lead.thd";
        REQUIRE(encode("offset=0:0.025", stream) == 0);
        const Wav out = decode(stream, dir / "map_lead.wav");
        REQUIRE(out.channels == 2);
        REQUIRE(out.s32le.size() / (4 * 2) == kFrames + 1200);
        CHECK(decoded_sample(out, 0, 0) == 0);
        CHECK(decoded_sample(out, 1199, 1) == 0);
        CHECK(decoded_sample(out, 1200, 0) == sample_of(a, 2, 0, 0));
        CHECK(decoded_sample(out, 1200 + 77, 1) == sample_of(a, 2, 77, 1));
    }

    SECTION("map= on one file names its places over its channel mask") {
        const fs::path stream = dir / "map_swap.thd";
        REQUIRE(encode("map=0.1:L,0.0:R", stream) == 0);
        const Wav out = decode(stream, dir / "map_swap.wav");
        REQUIRE(out.channels == 2);
        CHECK(decoded_sample(out, 5, 0) == sample_of(a, 2, 5, 1));
        CHECK(decoded_sample(out, 5, 1) == sample_of(a, 2, 5, 0));
    }

    SECTION("LFE2 is a place, and the case of a name does not matter") {
        const fs::path stream = dir / "map_lfe2.thd";
        REQUIRE(encode("src=" + b_wav.string() + " map=0.0:l,0.1:r,1.0:lfe2", stream) == 0);
        const Wav out = decode(stream, dir / "map_lfe2.wav");
        REQUIRE(out.channels == 3);
        CHECK(read_text(log).find("(L R LFE2)") != std::string::npos);
        CHECK(decoded_sample(out, 9, 2) == sample_of(b, 1, 9, 0));
    }

    SECTION("what cannot be placed is refused with a sentence, and nothing is written") {
        const fs::path stream = dir / "map_refused.thd";
        fs::remove(stream);
        const auto refused = [&](const std::string& tail, const char* sentence) {
            CHECK(encode(tail, stream) == kExitUsage);
            CHECK(read_text(log).find(sentence) != std::string::npos);
            CHECK_FALSE(fs::exists(stream));
        };
        refused("map=0.0:L,0.1:L", "map= places L twice");
        refused("map=0.0:L,0.1:Q", "'Q' is not a TrueHD channel");
        refused("map=0.0:L,0.5:R", "map= names channel 5 of source 0, which has 2");
        refused("map=0.0:L,3.0:R", "map= names source 3, but there is 1");
        refused("map=0.0:L,0.1", "needs a source, a channel and a place");
        refused("map=x.0:L", "the source and the channel are numbers from 0");
        refused("src=" + b_wav.string(), "src= needs map=");
        refused("offset=2:1.5", "offset=2:1.5 names source 2, but there is 1");
        refused("src=" + c_wav.string() + " map=0.0:L,0.1:R", "source 1 has no channel in map=");
        // A pair needs its partner: the sentence names the sets either side.
        refused("src=" + b_wav.string() + " src=" + c_wav.string() +
                    " map=0.0:L,0.1:R,1.0:C,2.0:LFE,2.1:Ls",
                "Ls needs Rs. The nearest sets are L R C LFE Ls Rs or L R C LFE");
    }

    SECTION("sources of two sample rates are refused") {
        const fs::path slow = dir / "map_44k.wav";
        write_wav(slow, 44100, 1, 0x4, marked_samples(1000, 1, 5));
        const fs::path stream = dir / "map_rates.thd";
        CHECK(encode("src=" + slow.string() + " map=0.0:L,0.1:R,1.0:C", stream) == kExitUsage);
        CHECK(read_text(log).find("every source must share a sample rate") != std::string::npos);
        CHECK_FALSE(fs::exists(stream));
    }
}

TEST_CASE("monitor takes eight channels and the high rates, or names the one the output refused",
          "[forge-cli][truehd][monitor]") {
    // Like the case above: a machine with speakers plays a short burst (and sends the channels in
    // the output's own speaker order, so no note that they are left in the stream's); one with
    // none says why, and the sentence names the channel count and the rate that were asked for.
    const fs::path dir = scratch_dir();
    const fs::path log = dir / "monitor_wide.log";
    // Eight channels at 96 kHz, and the six that 192 kHz allows (TH spec 9.6, 21.6).
    for (const std::uint32_t rate : {96000U, 192000U}) {
        const std::uint32_t channels = rate > 96000U ? 6U : 8U;
        const std::string layout_names = channels == 8U ? "L R C LFE Ls Rs Lrs Rrs" : "L R C LFE Ls Rs";
        const std::string name = "monitor_wide_" + std::to_string(rate);
        const fs::path wav = dir / (name + ".wav");
        const fs::path stream = dir / (name + ".thd");
        write_wav(wav, rate, channels, channels == 8U ? 0x63F : 0x60F, marked_samples(rate / 20, channels, 7));
        // Noise at 8 channels and these rates is past the peak rate; the stream is what is wanted here.
        const int encoded = run_cli("truehd-encode " + cli_arg(wav) + cli_arg(stream) + "truehd-rate-check=lenient", log);
        INFO(read_text(log));
        REQUIRE(encoded == 0);
        const int code = run_cli("monitor " + cli_arg(stream) + "truehd-presentation=best", log);
        const std::string text = read_text(log);
        INFO("rate " << rate << ": " << text);
        CHECK(code != kExitUsage);
        CHECK(text.find("does not read") == std::string::npos);
        if (code == 0) {
            CHECK(text.find("(TrueHD, " + std::to_string(channels) + " channels (" + layout_names + "), " +
                            std::to_string(rate) + " Hz)") != std::string::npos);
            CHECK(text.find("sent in the stream's order") == std::string::npos);
        } else if (!refused_for_want_of_audio(text)) {
            CHECK(text.find("(" + std::to_string(channels) + " channel(s) at " + std::to_string(rate) +
                            " Hz)") != std::string::npos);
        }
    }
}
