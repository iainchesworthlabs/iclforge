#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "platform/process.hpp"

#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/io/wav.hpp"
#include "iclforge/adm/ac3adm.hpp"
#include "iclforge/adm/bridge.hpp"
#include "iclforge/iab/model.hpp"
#include "iclforge/iab/writer.hpp"
#include "iclforge/objects/motion.hpp"

// forge's 'atmos-iab' command (IAB reader phase 3 of 3 - 's "IAB (SMPTE ST 2098-2)
// reader" entry; apps/forge/cli/src/commands/atmos.cpp's run_atmos_iab). Real, subprocess-level
// integration tests, the same shape test_cli_atmos_adm.cpp already uses for 'atmos-adm' and for the
// identical reason - main.cpp compiles everything into one binary with no library surface
// run_atmos_iab's own logic could be linked into this test binary and called directly.
//
// A separate file rather than folded into test_cli.cpp, gated the same two-part way
// test_cli_atmos_adm.cpp is (ICLFORGE_BUILD_ADM AND forge actually built) - see
// apps/forge/cli/tests/CMakeLists.txt's own comment.
//
// The byte-level IAB fixture below is a copy of libs/adm/tests/test_iab_bridge.cpp's own flagship
// fixture (same Bed Center channel + hard-right-then-hard-left Object, same 300/800 Hz tones) -
// duplicated per this project's own established per-file test-helper convention (see that file's
// own comment) rather than shared: this file's own job is checking that the real forge binary
// wires parse_iabitstream -> adm::build_iab -> AtmosEncoder together correctly end to end,
// not re-proving the ADM bridge's own Table 19 mapping or coordinate conversion, which
// libs/adm/tests/test_iab_bridge.cpp already does directly against the library API.

namespace fs = std::filesystem;

namespace {

// See apps/forge/cli/tests/test_cli.cpp's own scratch_dir for the reasoning this copy
// shares, including the PID fold; the leaf name below is this file's own.
std::string scratch_pid_suffix() { return iclforge::test::platform::process_id(); }

fs::path scratch_dir() {
    auto dir = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("cli_iab_" + scratch_pid_suffix());
    fs::create_directories(dir);
    return dir;
}

int run_cli(const std::string& args, const fs::path& log) {
    const std::string command =
        "\"" + std::string(ICLFORGE_CLI_EXE) + "\" " + args + " > \"" + log.string() + "\" 2>&1";
    return iclforge::test::platform::run_shell(command);
}

std::string read_log(const fs::path& log) {
    std::ifstream in{log, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

class BitWriter {
   public:
    void push_bits(std::uint64_t value, unsigned width) {
        for (unsigned i = 0; i < width; ++i) {
            push_bit(static_cast<unsigned>((value >> (width - 1 - i)) & 0x1u));
        }
    }

    void push_plex(std::uint64_t value, unsigned initial_width) {
        unsigned width = initial_width;
        // §5.2 guarantees a Plex symbol is at most 0xFFFFFFFE, so the escape
        // chain always ends at or before a 32-bit field - exactly the bound
        // BitReader::read_plex enforces on the way back in, where a longer
        // chain is kBadEscape. Stopping the loop there is what keeps
        // `1 << width` defined: one more doubling reaches 64, and a shift that
        // wide is undefined for std::uint64_t.
        while (width <= 32) {
            const std::uint64_t escape = (std::uint64_t{1} << width) - 1;
            if (value < escape) {
                push_bits(value, width);
                return;
            }
            push_bits(escape, width);
            width *= 2;
        }
        assert(false && "Plex value exceeds the 0xFFFFFFFE maximum section 5.2 allows");
    }

    void align_to_byte() {
        while (bit_count_ % 8 != 0) {
            push_bit(0);
        }
    }

    void push_raw_byte(unsigned char byte) {
        align_to_byte();
        bytes_.push_back(static_cast<std::byte>(byte));
        bit_count_ += 8;
    }

    [[nodiscard]] const std::vector<std::byte>& bytes() const { return bytes_; }

   private:
    void push_bit(unsigned bit) {
        if (bit_count_ % 8 == 0) {
            bytes_.push_back(std::byte{0});
        }
        if (bit) {
            bytes_.back() |= static_cast<std::byte>(1u << (7 - (bit_count_ % 8)));
        }
        ++bit_count_;
    }

    std::vector<std::byte> bytes_;
    std::size_t bit_count_ = 0;
};

void append(std::vector<std::byte>& out, const std::vector<std::byte>& more) {
    out.insert(out.end(), more.begin(), more.end());
}

std::vector<std::byte> wrap_element(std::uint32_t id, const std::vector<std::byte>& payload) {
    BitWriter bw;
    bw.push_plex(id, 8);
    bw.push_plex(payload.size(), 8);
    auto bytes = bw.bytes();
    append(bytes, payload);
    return bytes;
}

constexpr std::uint8_t kFrameRateCode = 0x8;  // 120 fps -> 2 pan sub blocks
constexpr std::uint32_t kSamplesPerIabFrame = 400;
constexpr unsigned kTotalIabFrames = 20;
constexpr std::uint16_t kPosMin = 0x8000;  // §5.4's own valid domain floor - see
constexpr std::uint16_t kPosMax = 0xFFFF;  // examples/encode_iab.cpp's identical comment

// The bed: its Center channel and, with `with_lfe`, an LFE (Table 19's ChannelID 0xD) after it - each
// channel a ChannelID, the AudioDataID of its audio, a unity gain prefix and no decorrelation.
std::vector<std::byte> build_bed_payload(bool with_lfe = false) {
    BitWriter bw;
    bw.push_plex(1, 8);
    bw.push_bits(0, 1);
    bw.push_plex(with_lfe ? 2 : 1, 4);
    bw.push_plex(0x2, 4);  // Center
    bw.push_plex(1, 8);
    bw.push_bits(0, 2);
    bw.push_bits(0, 1);
    if (with_lfe) {
        bw.push_plex(0xD, 4);  // LFE
        bw.push_plex(3, 8);
        bw.push_bits(0, 2);
        bw.push_bits(0, 1);
    }
    bw.push_bits(0x180, 10);
    bw.align_to_byte();
    bw.push_bits(0x01, 8);
    bw.push_plex(0, 8);
    return bw.bytes();
}

std::vector<std::byte> build_object_payload(std::uint16_t pos_x, std::uint16_t pos_y) {
    BitWriter bw;
    bw.push_plex(2, 8);
    bw.push_plex(2, 8);
    bw.push_bits(0, 1);
    bw.push_bits(0, 1);

    bw.push_bits(0, 2);
    bw.push_bits(0b001, 3);
    bw.push_bits(pos_x, 16);
    bw.push_bits(pos_y, 16);
    bw.push_bits(0, 16);
    bw.push_bits(0, 1);
    bw.push_bits(0, 1);
    bw.push_bits(0x1, 2);
    bw.push_bits(0, 4);
    bw.push_bits(0, 2);

    bw.push_bits(0, 1);  // sub block 1: carried forward

    bw.align_to_byte();
    bw.push_bits(0x01, 8);
    bw.push_plex(0, 8);
    return bw.bytes();
}

std::vector<std::byte> build_pcm_payload(std::uint32_t audio_data_id,
                                         const std::vector<std::int16_t>& samples) {
    BitWriter bw;
    bw.push_plex(audio_data_id, 8);
    for (const auto sample : samples) {
        bw.push_raw_byte(static_cast<unsigned char>(static_cast<std::uint16_t>(sample) & 0xFFu));
        bw.push_raw_byte(
            static_cast<unsigned char>((static_cast<std::uint16_t>(sample) >> 8) & 0xFFu));
    }
    return bw.bytes();
}

constexpr double kLfeHz = 55.0;

std::vector<std::byte> build_iaframe(unsigned index, bool with_lfe = false) {
    const bool right_half = index < kTotalIabFrames / 2;
    const std::uint16_t pos_x = right_half ? kPosMax : kPosMin;
    constexpr std::uint16_t kPosYMid = 0xC000;

    std::vector<std::int16_t> bed_samples(kSamplesPerIabFrame);
    std::vector<std::int16_t> object_samples(kSamplesPerIabFrame);
    std::vector<std::int16_t> lfe_samples(kSamplesPerIabFrame);
    for (std::uint32_t i = 0; i < kSamplesPerIabFrame; ++i) {
        const double t = static_cast<double>(index * kSamplesPerIabFrame + i) / 48000.0;
        bed_samples[i] =
            static_cast<std::int16_t>(0.3 * 32767.0 * std::sin(2.0 * std::numbers::pi * 300.0 * t));
        object_samples[i] =
            static_cast<std::int16_t>(0.3 * 32767.0 * std::sin(2.0 * std::numbers::pi * 800.0 * t));
        lfe_samples[i] = static_cast<std::int16_t>(
            0.3 * 32767.0 * std::sin(2.0 * std::numbers::pi * kLfeHz * t));
    }

    BitWriter header;
    header.push_bits(1, 8);
    header.push_bits(0, 2);
    header.push_bits(0, 2);
    header.push_bits(kFrameRateCode, 4);
    header.push_plex(0, 8);
    header.align_to_byte();
    header.push_plex(with_lfe ? 5 : 4, 8);

    std::vector<std::byte> iaframe_payload = header.bytes();
    append(iaframe_payload, wrap_element(0x10, build_bed_payload(with_lfe)));
    append(iaframe_payload, wrap_element(0x40, build_object_payload(pos_x, kPosYMid)));
    append(iaframe_payload, wrap_element(0x400, build_pcm_payload(1, bed_samples)));
    append(iaframe_payload, wrap_element(0x400, build_pcm_payload(2, object_samples)));
    if (with_lfe) {
        append(iaframe_payload, wrap_element(0x400, build_pcm_payload(3, lfe_samples)));
    }

    std::vector<std::byte> segment;
    segment.push_back(std::byte{0x01});
    for (int shift : {24, 16, 8, 0}) {
        segment.push_back(static_cast<std::byte>((0u >> shift) & 0xFFu));
    }
    segment.push_back(std::byte{0x02});
    const auto element = wrap_element(0x08, iaframe_payload);
    const auto frame_length = static_cast<std::uint32_t>(element.size());
    for (int shift : {24, 16, 8, 0}) {
        segment.push_back(static_cast<std::byte>((frame_length >> shift) & 0xFFu));
    }
    append(segment, element);
    return segment;
}

bool write_fixture(const fs::path& path, bool with_lfe = false) {
    std::vector<std::byte> file;
    for (unsigned i = 0; i < kTotalIabFrames; ++i) {
        append(file, build_iaframe(i, with_lfe));
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(file.data()),
              static_cast<std::streamsize>(file.size()));
    return static_cast<bool>(out);
}

double channel_energy(std::span<const float> samples) {
    double energy = 0.0;
    for (const auto v : samples) {
        const double sd = static_cast<double>(v);
        energy += sd * sd;
    }
    return energy;
}

// How much of `frequency` a signal holds: 0 for silence, 0.15 for a tone of amplitude 0.3.
double tone_magnitude(std::span<const float> signal, double frequency) {
    double real = 0.0;
    double imag = 0.0;
    for (std::size_t n = 0; n < signal.size(); ++n) {
        const double phase = 2.0 * std::numbers::pi * frequency * static_cast<double>(n) / 48000.0;
        real += static_cast<double>(signal[n]) * std::cos(phase);
        imag += static_cast<double>(signal[n]) * std::sin(phase);
    }
    return std::hypot(real, imag) / static_cast<double>(signal.size());
}

}  // namespace

TEST_CASE("forge atmos-iab parses, bridges and encodes a real IAB fixture end to end",
          "[cli][atmos-iab]") {
    const auto dir = scratch_dir();
    const auto fixture_path = dir / "atmos_iab_fixture.iab";
    REQUIRE(write_fixture(fixture_path));

    const auto out_path = dir / "atmos_iab_out.ec3";
    const auto log_path = dir / "atmos_iab.log";
    const auto rc = run_cli(
        "atmos-iab \"" + fixture_path.string() + "\" \"" + out_path.string() + "\" 448", log_path);
    INFO(read_log(log_path));
    CHECK(rc == 0);
    REQUIRE(fs::exists(out_path));
    CHECK(fs::file_size(out_path) > 0);

    // Decode what the CLI actually wrote - proves the real binary's argument parsing, the MXF/
    // elementary sniff, iclforge::adm::build_iab call and per-frame AtmosEncoder loop are all
    // wired together correctly, not just that each piece works in isolation
    // (libs/adm/tests/test_iab_bridge.cpp's own flagship test already covers that).
    std::ifstream stream_in{out_path, std::ios::binary};
    const std::vector<char> raw{std::istreambuf_iterator<char>{stream_in},
                                std::istreambuf_iterator<char>{}};
    std::vector<std::byte> stream_bytes(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        stream_bytes[i] = static_cast<std::byte>(raw[i]);
    }

    const auto units = iclforge::ac3::split_access_units(stream_bytes);
    REQUIRE(units.has_value());
    REQUIRE(units->size() >= 3);  // real content, more than one AC-3 frame

    iclforge::ac3::Eac3Decoder decoder;
    constexpr int kCCh = 1;  // AC-3 3/2 coded order (Table 5.8): L, C, R, Ls, Rs.

    bool saw_center_energy = false;
    for (const auto& unit : *units) {
        const auto decoded = decoder.decode_access_unit(unit);
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->has_value());
        if (channel_energy((*decoded)->channels[kCCh]) > 1.0) {
            saw_center_energy = true;
        }
    }
    // The bed (Center) is static throughout every frame.
    CHECK(saw_center_energy);
}

// Issue 1627 for IAB. An LFE bed channel (ChannelID 0xD) used to be bridged as an object at gain 0,
// which an object reaches the LFE with as lfe_send * gain: silent, and one more object counted beside
// the bed's own LFE. It is the encoder's LFE now.
TEST_CASE("forge atmos-iab carries a bed's LFE through, and counts it once",
          "[cli][atmos-iab][lfe]") {
    const auto dir = scratch_dir();
    const auto fixture_path = dir / "atmos_iab_lfe_fixture.iab";
    REQUIRE(write_fixture(fixture_path, /*with_lfe=*/true));

    const auto out_path = dir / "atmos_iab_lfe_out.ec3";
    const auto log_path = dir / "atmos_iab_lfe.log";
    const auto rc = run_cli(
        "atmos-iab \"" + fixture_path.string() + "\" \"" + out_path.string() + "\" 448", log_path);
    const auto text = read_log(log_path);
    INFO(text);
    REQUIRE(rc == 0);
    // The Center and the object take a slot each, and the LFE is the bed's own: three objects, not four.
    CHECK(text.find("1 bed channel(s) + 1 dynamic object(s) + the bed's LFE = 3 objects") !=
          std::string::npos);

    std::ifstream stream_in{out_path, std::ios::binary};
    const std::vector<char> raw{std::istreambuf_iterator<char>{stream_in},
                                std::istreambuf_iterator<char>{}};
    std::vector<std::byte> stream_bytes(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        stream_bytes[i] = static_cast<std::byte>(raw[i]);
    }
    const auto units = iclforge::ac3::split_access_units(stream_bytes);
    REQUIRE(units.has_value());

    iclforge::ac3::Eac3Decoder decoder;
    constexpr std::size_t kLfeCh = 5;  // AC-3 3/2 coded order (Table 5.8): L, C, R, Ls, Rs, LFE.
    std::vector<float> lfe;
    for (const auto& unit : *units) {
        const auto decoded = decoder.decode_access_unit(unit);
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->has_value());
        const auto& channel = (*decoded)->channels[kLfeCh];
        lfe.insert(lfe.end(), channel.begin(), channel.end());
    }
    // The 55 Hz of the fixture's LFE is in what was decoded; it was silence before.
    CHECK(tone_magnitude(lfe, kLfeHz) > 0.05);
}

TEST_CASE("forge atmos-iab reports a clear diagnosis for a file with no IAB essence",
          "[cli][atmos-iab]") {
    const auto dir = scratch_dir();
    const auto bad_path = dir / "atmos_iab_not_iab.iab";
    {
        std::ofstream out(bad_path, std::ios::binary);
        REQUIRE(out.is_open());
        out << "not an IAB file at all";
    }

    const auto out_path = dir / "atmos_iab_not_iab_out.ec3";
    const auto log_path = dir / "atmos_iab_not_iab.log";
    const auto rc =
        run_cli("atmos-iab \"" + bad_path.string() + "\" \"" + out_path.string() + "\"", log_path);
    CHECK(rc != 0);
    const auto log = read_log(log_path);
    // iclforge::iab::describe(IabError::...) - never a silent crash or an unlabeled non-zero exit.
    CHECK(log.find("error:") != std::string::npos);
    CHECK_FALSE(fs::exists(out_path));
}

TEST_CASE("forge atmos-iab warns about IAB metadata the Atmos encode carries only approximately",
          "[cli][atmos-iab]") {
    // Written with the library's own IAB writer: an object whose zone control is screen left alone,
    // which none of TS 103 420 Table 20's presets says, so it is carried as screen only and the
    // CLI says so on stderr.
    constexpr std::uint8_t kFrameRate24 = 0x0;  // 8 pan sub blocks, 2000 samples at 48 kHz
    constexpr std::size_t kSamples = 2000;
    constexpr unsigned kFrames = 6;

    std::vector<iclforge::iab::IABitstreamFrame> frames(kFrames);
    for (unsigned n = 0; n < kFrames; ++n) {
        auto& frame = frames[n].frame;
        frame.version = 1;
        frame.sample_rate = 48000;
        frame.bit_depth = 24;
        frame.frame_rate_code = kFrameRate24;

        iclforge::iab::AudioDataPcm pcm;
        pcm.audio_data_id = 1;
        pcm.samples.resize(kSamples);
        for (std::size_t i = 0; i < kSamples; ++i) {
            pcm.samples[i] = 0.25F * static_cast<float>(
                                         std::sin(2.0 * std::numbers::pi * 440.0 *
                                                  static_cast<double>(n * kSamples + i) / 48000.0));
        }
        frame.audio_pcm.push_back(std::move(pcm));

        iclforge::iab::ObjectDefinition object;
        object.meta_id = 5;
        object.audio_data_id = 1;
        object.sub_blocks.resize(8);
        object.sub_blocks[0].position = {.x = 0.25, .y = 0.5, .z = 0.0};
        object.sub_blocks[0].zone_gains = std::array<double, iclforge::iab::kZoneCount>{
            1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
        for (std::size_t sb = 1; sb < object.sub_blocks.size(); ++sb) {
            object.sub_blocks[sb].has_pan_info = false;
        }
        frame.objects.push_back(std::move(object));
    }

    const auto dir = scratch_dir();
    const auto fixture_path = dir / "atmos_iab_zone_warning.iab";
    const auto written = iclforge::iab::write_iabitstream(fixture_path.string(), frames);
    REQUIRE(written.has_value());

    const auto out_path = dir / "atmos_iab_zone_warning.ec3";
    const auto log_path = dir / "atmos_iab_zone_warning.log";
    const auto rc = run_cli(
        "atmos-iab \"" + fixture_path.string() + "\" \"" + out_path.string() + "\" 448", log_path);
    const auto log = read_log(log_path);
    INFO(log);
    CHECK(rc == 0);
    CHECK(log.find("warning:") != std::string::npos);
    CHECK(log.find("object:5") != std::string::npos);
    CHECK(log.find("zone control (matches no Table 20 preset; carried as screen only)") !=
          std::string::npos);
}

TEST_CASE("forge truehd-atmos reads an IAB master: its LFE first, bit for bit, on its own paths",
          "[cli][atmos-iab][truehd]") {
    const auto dir = scratch_dir();
    const auto quoted = [](const fs::path& path) { return "\"" + path.string() + "\""; };
    const auto master = dir / "truehd_master.iab";
    REQUIRE(write_fixture(master, /*with_lfe=*/true));
    const auto stream = dir / "truehd_master.thd";
    const auto log = dir / "truehd_master.log";
    const auto encoded =
        run_cli("truehd-atmos " + quoted(master) + " " + quoted(stream) + " verify", log);
    INFO(read_log(log));
    REQUIRE(encoded == 0);
    CHECK(read_log(log).find("3 object channel(s)") != std::string::npos);

    const auto objects = dir / "truehd_master_objects";
    const auto adm = dir / "truehd_master_adm.wav";
    fs::remove_all(objects);
    REQUIRE(run_cli("decode " + quoted(stream) + " " + quoted(dir / "truehd_master_out.wav") + " " +
                        quoted(objects) + " " + quoted(adm) + " truehd-presentation=all",
                    log) == 0);
    // The LFE, the bed's Center, then the object: the master's 16-bit samples as they were.
    constexpr std::array<double, 3> kTones = {kLfeHz, 300.0, 800.0};
    for (std::size_t c = 0; c < kTones.size(); ++c) {
        INFO("channel " << c);
        const auto wav = iclforge::ac3::io::read_wav(
            (objects / ("object_0" + std::to_string(c) + ".wav")).string());
        REQUIRE(wav.has_value());
        REQUIRE(wav->frame_count() >= std::size_t{kTotalIabFrames} * kSamplesPerIabFrame);
        std::size_t wrong = 0;
        for (std::size_t i = 0; i < std::size_t{kTotalIabFrames} * kSamplesPerIabFrame; ++i) {
            const auto sample = static_cast<std::int16_t>(
                0.3 * 32767.0 *
                std::sin(2.0 * std::numbers::pi * kTones[c] * static_cast<double>(i) / 48000.0));
            wrong += wav->channels[0][i] != static_cast<float>(sample) / 32768.0F ? 1U : 0U;
        }
        CHECK(wrong == 0);
    }

    // The object goes from the right wall to the left one half way; the Center stays in the middle
    // of the front wall.
    const auto parsed = iclforge::adm::parse_bw64(adm.string());
    REQUIRE(parsed.has_value());
    const auto bridged = iclforge::adm::build(*parsed);
    REQUIRE(bridged.has_value());
    REQUIRE(bridged->channel_count() == 3);
    CHECK(bridged->is_lfe[0]);
    const auto start = iclforge::objects::oba::evaluate_placements(bridged->paths, 0.03);
    const auto end = iclforge::objects::oba::evaluate_placements(bridged->paths, 0.16);
    CHECK(std::abs(start[1].position.x - 0.5) < 0.02);
    CHECK(std::abs(start[1].position.y - 0.0) < 0.02);
    CHECK(std::abs(end[1].position.x - 0.5) < 0.02);
    CHECK(start[2].position.x > 0.98);
    CHECK(end[2].position.x < 0.02);
}

TEST_CASE("forge truehd-atmos refuses a scene file and a broken essence with an IAB master",
          "[cli][atmos-iab][truehd]") {
    const auto dir = scratch_dir();
    const auto master = dir / "truehd_refused.iab";
    REQUIRE(write_fixture(master));
    const auto log = dir / "truehd_refused.log";
    const std::string out = " \"" + (dir / "truehd_refused.thd").string() + "\"";
    const auto scene = dir / "truehd_refused.txt";
    std::ofstream{scene} << "0 0.0 0.5 0.5 0.0 1.0 0.0\n";
    CHECK(run_cli("truehd-atmos \"" + master.string() + "\"" + out + " \"" + scene.string() + "\"",
                  log) == 1);
    CHECK(read_log(log).find("is an IAB master, which carries its own positions") !=
          std::string::npos);

    // An MXF file with no IAB in it is told from a WAV by its first key.
    const auto mxf = dir / "truehd_refused.mxf";
    {
        std::ofstream file{mxf, std::ios::binary};
        const std::array<char, 17> key = {0x06, 0x0E, 0x2B, 0x34, 0x02, 0x05, 0x01, 0x01, 0x0D,
                                          0x01, 0x02, 0x01, 0x01, 0x02, 0x04, 0x00, 0x00};
        file.write(key.data(), key.size());
    }
    CHECK(run_cli("truehd-atmos \"" + mxf.string() + "\"" + out, log) == 2);
    CHECK(read_log(log).find("registered IAB Essence Element Key") != std::string::npos);
}
