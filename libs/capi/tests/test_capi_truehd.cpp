// The TrueHD and MLP C entry points (iclforge_truehd_*): the committed FFmpeg fixtures decoded
// through them, held to the SHA-256 of what FFmpeg's strict decode of the same file gives (the
// codec is lossless, so the digests are equal or the decode is wrong), and what a NULL argument, an
// index past the end, a stream that is not TrueHD and a unit that does not decode leave each call
// to answer. The build here has ICLFORGE_BUILD_TRUEHD on; test_capi_truehd_absent.cpp is the other
// build's.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/base/crypto/sha256.hpp"
#include "iclforge_c/iclforge.h"
#include "iclforge_c/version.h"

// The text a macro expands to, or the macro's own name when it is not defined: how a test reads
// whether version.h #cmakedefine'd ICLFORGE_HAS_TRUEHD without a preprocessor conditional
// (tools/checks/check_platform_macros.ps1 allows none in tests). #cmakedefine writes a macro with
// no value, which would be an empty argument (MSVC warns, C4003), so the text carries a "|" after it;
// a test looks for the name in the text, not for the whole text, as MSVC keeps a space before the "|".
#define ICLFORGE_TEST_STRINGIFY_VALUE(x) #x
#define ICLFORGE_TEST_STRINGIFY(x) ICLFORGE_TEST_STRINGIFY_VALUE(x |)

namespace {

// A pointer no decode returns, to tell "left untouched" from "set to NULL".
iclforge_truehd_decoded_t* sentinel() {
    static char marker;
    return reinterpret_cast<iclforge_truehd_decoded_t*>(&marker);
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<std::uint8_t> bytes(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        bytes[i] = static_cast<std::uint8_t>(raw[i]);
    }
    return bytes;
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

nlohmann::json manifest() {
    std::ifstream in(std::string(ICLFORGE_GOLDEN_TRUEHD_DIR) + "/manifest.json");
    REQUIRE(in.good());
    return nlohmann::json::parse(in);
}

std::vector<std::uint8_t> fixture_bytes(const std::string& file) {
    return read_file(std::string(ICLFORGE_GOLDEN_TRUEHD_DIR) + "/" + file);
}

// What FFmpeg's `-f s32le` writes for 24-bit samples: each shifted left by 8, little-endian.
void append_s32le(std::vector<std::byte>& out, const std::int32_t* pcm, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        const auto word = static_cast<std::uint32_t>(pcm[i]) << 8U;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            out.push_back(static_cast<std::byte>((word >> shift) & 0xFFU));
        }
    }
}

struct Units {
    iclforge_truehd_units_t* handle = nullptr;
    Units() = default;
    Units(const Units&) = delete;
    Units& operator=(const Units&) = delete;
    ~Units() { iclforge_truehd_units_destroy(handle); }
};

struct Decoder {
    iclforge_truehd_decoder_t* handle = nullptr;
    explicit Decoder(const iclforge_truehd_decoder_config_t& config) {
        REQUIRE(iclforge_truehd_decoder_create(&config, &handle) == ICLFORGE_OK);
        REQUIRE(handle != nullptr);
    }
    Decoder() : Decoder(default_config()) {}
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;
    ~Decoder() { iclforge_truehd_decoder_destroy(handle); }

    static iclforge_truehd_decoder_config_t default_config() {
        iclforge_truehd_decoder_config_t config;
        iclforge_truehd_decoder_config_init(&config);
        return config;
    }
};

struct Decoded {
    iclforge_truehd_decoded_t* handle = nullptr;
    Decoded() = default;
    Decoded(const Decoded&) = delete;
    Decoded& operator=(const Decoded&) = delete;
    ~Decoded() { iclforge_truehd_decoded_destroy(handle); }
};

iclforge_truehd_decoder_config_t config_for(iclforge_truehd_presentation_t presentation,
                                            bool lenient = false) {
    iclforge_truehd_decoder_config_t config;
    iclforge_truehd_decoder_config_init(&config);
    config.presentation = presentation;
    config.lenient = lenient ? 1 : 0;
    return config;
}

}  // namespace

TEST_CASE("version.h says the TrueHD surface is built into this library", "[capi][truehd]") {
    CHECK(std::string_view(ICLFORGE_TEST_STRINGIFY(ICLFORGE_HAS_TRUEHD)).find("ICLFORGE_HAS_TRUEHD") ==
          std::string_view::npos);
}

TEST_CASE("iclforge_truehd_decoder_config_init gives the C++ defaults", "[capi][truehd]") {
    iclforge_truehd_decoder_config_t config;
    std::memset(&config, 0xAB, sizeof config);
    iclforge_truehd_decoder_config_init(&config);
    CHECK(config.presentation == ICLFORGE_TRUEHD_PRESENTATION_BEST);
    CHECK(config.lenient == 0);

    iclforge_truehd_decoder_config_init(nullptr);  // documented no-op
}

TEST_CASE("every FFmpeg fixture decodes through the C API to FFmpeg's samples", "[capi][truehd]") {
    const nlohmann::json fixtures = manifest()["fixtures"];
    REQUIRE(fixtures.size() >= 12);
    for (const nlohmann::json& fixture : fixtures) {
        const std::string name = fixture["name"];
        DYNAMIC_SECTION(name) {
            const std::vector<std::uint8_t> stream = fixture_bytes(fixture["file"]);

            iclforge_truehd_stream_info_t info;
            REQUIRE(iclforge_truehd_probe(stream.data(), stream.size(), &info) == ICLFORGE_OK);
            CHECK(info.is_mlp == (fixture["codec"].get<std::string>() == "mlp" ? 1 : 0));
            CHECK(info.sample_rate == fixture["sample_rate"].get<std::uint32_t>());
            CHECK(info.access_units == fixture["access_units"].get<std::size_t>());
            REQUIRE(info.substreams >= 1);
            REQUIRE(info.substreams <= 4);
            // The last substream is the one a best-presentation decode delivers.
            const auto last = static_cast<std::size_t>(info.substreams - 1);
            CHECK(info.channels[last] == fixture["channels"].get<int>());
            CHECK(info.samples_per_access_unit > 0);
            CHECK(info.has_object_substream == 0);

            Units units;
            REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) ==
                    ICLFORGE_OK);
            const std::size_t count = iclforge_truehd_units_count(units.handle);
            CHECK(count == fixture["access_units"].get<std::size_t>());
            CHECK(iclforge_truehd_units_skipped_bytes(units.handle) == 0);
            std::size_t covered = 0;
            for (std::size_t i = 0; i < count; ++i) {
                CHECK(iclforge_truehd_units_offset(units.handle, i) == covered);
                covered += iclforge_truehd_units_size(units.handle, i);
            }
            CHECK(covered == stream.size());

            Decoder decoder;
            std::vector<std::byte> pcm;
            std::size_t samples = 0;
            std::size_t restarted_units = 0;
            int padding = 0;
            for (std::size_t i = 0; i < count; ++i) {
                Decoded decoded;
                REQUIRE(iclforge_truehd_decoder_decode(
                            decoder.handle,
                            stream.data() + iclforge_truehd_units_offset(units.handle, i),
                            iclforge_truehd_units_size(units.handle, i),
                            &decoded.handle) == ICLFORGE_OK);
                REQUIRE(decoded.handle != nullptr);
                CHECK(iclforge_truehd_decoded_sample_rate(decoded.handle) ==
                      fixture["sample_rate"].get<std::uint32_t>());
                CHECK(iclforge_truehd_decoded_channels(decoded.handle) ==
                      fixture["channels"].get<int>());
                const auto per_channel =
                    static_cast<std::size_t>(iclforge_truehd_decoded_samples(decoded.handle));
                const auto channels =
                    static_cast<std::size_t>(iclforge_truehd_decoded_channels(decoded.handle));
                CHECK(iclforge_truehd_decoded_substream(decoded.handle) == info.substreams - 1);
                const int restarted = iclforge_truehd_decoded_restarted(decoded.handle);
                CHECK((i != 0 || restarted == 1));  // the first unit opens with a restart header
                restarted_units += static_cast<std::size_t>(restarted);
                samples += per_channel;
                padding += iclforge_truehd_decoded_padding_samples(decoded.handle);
                append_s32le(pcm, iclforge_truehd_decoded_pcm(decoded.handle),
                             per_channel * channels);
            }
            CHECK(restarted_units >= 1);
            CHECK(samples == fixture["pcm_samples"].get<std::size_t>());
            CHECK(samples + static_cast<std::size_t>(padding) ==
                  count * static_cast<std::size_t>(info.samples_per_access_unit));
            CHECK(hex(iclforge::base::crypto::sha256(pcm)) ==
                  fixture["pcm_sha256"].get<std::string>());

            iclforge_truehd_counters_t counters;
            iclforge_truehd_decoder_counters(decoder.handle, &counters);
            CHECK(counters.units == count);
            CHECK(counters.units_decoded == count);
            CHECK(counters.units_waiting == 0);
            CHECK(counters.check_failures == 0);
            CHECK(counters.lossless_check_failures == 0);
            CHECK(counters.lossless_checks_ok > 0);
        }
    }
}

TEST_CASE("a decoded unit outlives the next decode and names its speakers", "[capi][truehd]") {
    const std::vector<std::uint8_t> stream = fixture_bytes("truehd_m51_s24.thd");
    Units units;
    REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);
    REQUIRE(iclforge_truehd_units_count(units.handle) > 1);

    Decoder decoder;
    Decoded first;
    Decoded second;
    REQUIRE(iclforge_truehd_decoder_decode(
                decoder.handle, stream.data() + iclforge_truehd_units_offset(units.handle, 0),
                iclforge_truehd_units_size(units.handle, 0), &first.handle) == ICLFORGE_OK);
    REQUIRE(first.handle != nullptr);
    const std::size_t values =
        static_cast<std::size_t>(iclforge_truehd_decoded_samples(first.handle)) *
        static_cast<std::size_t>(iclforge_truehd_decoded_channels(first.handle));
    const std::vector<std::int32_t> before(iclforge_truehd_decoded_pcm(first.handle),
                                           iclforge_truehd_decoded_pcm(first.handle) + values);
    REQUIRE(iclforge_truehd_decoder_decode(
                decoder.handle, stream.data() + iclforge_truehd_units_offset(units.handle, 1),
                iclforge_truehd_units_size(units.handle, 1), &second.handle) == ICLFORGE_OK);
    CHECK(std::vector<std::int32_t>(iclforge_truehd_decoded_pcm(first.handle),
                                    iclforge_truehd_decoded_pcm(first.handle) + values) == before);

    CHECK(iclforge_truehd_decoded_channels(first.handle) == 6);
    const std::array<std::string_view, 6> expected{"L", "R", "C", "LFE", "Ls", "Rs"};
    for (std::size_t c = 0; c < expected.size(); ++c) {
        CHECK(std::string_view(iclforge_truehd_decoded_channel_name(first.handle, c)) ==
              expected[c]);
    }
    CHECK(std::string_view(iclforge_truehd_decoded_channel_name(first.handle, 6)).empty());

    // The extra data is what follows the last segment: none in a stream FFmpeg's encoder wrote.
    std::size_t extra = 99;
    CHECK(iclforge_truehd_decoded_extra_data(first.handle, &extra) == nullptr);
    CHECK(extra == 0);
}

TEST_CASE("a presentation reads the substreams it names", "[capi][truehd]") {
    const std::vector<std::uint8_t> stream = fixture_bytes("truehd_m51_s24.thd");
    Units units;
    REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);

    iclforge_truehd_stream_info_t info;
    REQUIRE(iclforge_truehd_probe(stream.data(), stream.size(), &info) == ICLFORGE_OK);
    CHECK(info.channels[0] == 2);
    CHECK(info.channels[1] == 6);

    const std::array<std::pair<iclforge_truehd_presentation_t, int>, 3> cases{{
        {ICLFORGE_TRUEHD_PRESENTATION_2CH, 2},
        {ICLFORGE_TRUEHD_PRESENTATION_6CH, 6},
        {ICLFORGE_TRUEHD_PRESENTATION_BEST, 6},
    }};
    for (const auto& [presentation, channels] : cases) {
        DYNAMIC_SECTION("presentation " << static_cast<int>(presentation)) {
            Decoder decoder(config_for(presentation));
            Decoded decoded;
            REQUIRE(
                iclforge_truehd_decoder_decode(
                    decoder.handle, stream.data() + iclforge_truehd_units_offset(units.handle, 0),
                    iclforge_truehd_units_size(units.handle, 0), &decoded.handle) == ICLFORGE_OK);
            REQUIRE(decoded.handle != nullptr);
            CHECK(iclforge_truehd_decoded_channels(decoded.handle) == channels);
        }
    }
}

TEST_CASE("a unit before any major sync gives no samples, and a corrupt one is refused",
          "[capi][truehd]") {
    const std::vector<std::uint8_t> stream = fixture_bytes("truehd_st48_s24.thd");
    Units units;
    REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);
    REQUIRE(iclforge_truehd_units_count(units.handle) > 2);
    const auto unit = [&](std::size_t i) {
        const std::size_t offset = iclforge_truehd_units_offset(units.handle, i);
        return std::vector<std::uint8_t>(
            stream.begin() + static_cast<std::ptrdiff_t>(offset),
            stream.begin() +
                static_cast<std::ptrdiff_t>(offset + iclforge_truehd_units_size(units.handle, i)));
    };

    SECTION("joined part way") {
        Decoder decoder;
        const std::vector<std::uint8_t> later = unit(1);
        Decoded decoded;
        decoded.handle = sentinel();
        CHECK(iclforge_truehd_decoder_decode(decoder.handle, later.data(), later.size(),
                                             &decoded.handle) == ICLFORGE_OK);
        CHECK(decoded.handle == nullptr);
        iclforge_truehd_counters_t counters;
        iclforge_truehd_decoder_counters(decoder.handle, &counters);
        CHECK(counters.units == 1);
        CHECK(counters.units_decoded == 0);
    }

    SECTION("lost data makes the decoder wait for the next restart") {
        Decoder decoder;
        Decoded first;
        const std::vector<std::uint8_t> opening = unit(0);
        REQUIRE(iclforge_truehd_decoder_decode(decoder.handle, opening.data(), opening.size(),
                                               &first.handle) == ICLFORGE_OK);
        REQUIRE(first.handle != nullptr);
        iclforge_truehd_decoder_lost_data(decoder.handle);
        // Unit 1 carries no restart header: with the data between lost it gives nothing.
        const std::vector<std::uint8_t> next = unit(1);
        Decoded none;
        none.handle = sentinel();
        CHECK(iclforge_truehd_decoder_decode(decoder.handle, next.data(), next.size(),
                                             &none.handle) == ICLFORGE_OK);
        CHECK(none.handle == nullptr);
        iclforge_truehd_counters_t counters;
        iclforge_truehd_decoder_counters(decoder.handle, &counters);
        CHECK(counters.units_waiting == 1);
    }

    SECTION("strict refuses a flipped payload bit and says why") {
        Decoder decoder;
        std::vector<std::uint8_t> bad = unit(0);
        bad[bad.size() - 5] ^= 0x01U;
        iclforge_truehd_decoded_t* out = sentinel();
        const iclforge_status_t status =
            iclforge_truehd_decoder_decode(decoder.handle, bad.data(), bad.size(), &out);
        CHECK(status == ICLFORGE_ERROR_TRUEHD_BAD_PARITY);
        CHECK(out == sentinel());  // untouched
        CHECK(std::string_view(iclforge_truehd_decoder_last_error_detail(decoder.handle)).size() >
              0);
        CHECK(std::string_view(iclforge_status_message(status)) == "bad TrueHD substream parity");

        iclforge_truehd_counters_t counters;
        iclforge_truehd_decoder_counters(decoder.handle, &counters);
        CHECK(counters.check_failures >= 1);

        // The sentence belongs to the decode that made it: the next, which fails differently or
        // not at all, replaces it. A reset forgets the stream and the sentence.
        iclforge_truehd_decoder_reset(decoder.handle);
        CHECK(std::string_view(iclforge_truehd_decoder_last_error_detail(decoder.handle)).empty());
        Decoded good;
        const std::vector<std::uint8_t> first = unit(0);
        CHECK(iclforge_truehd_decoder_decode(decoder.handle, first.data(), first.size(),
                                             &good.handle) == ICLFORGE_OK);
        CHECK(good.handle != nullptr);
    }

    SECTION("lenient counts the failed checks and decodes on") {
        Decoder decoder(config_for(ICLFORGE_TRUEHD_PRESENTATION_BEST, true));
        std::vector<std::uint8_t> bad = unit(0);
        bad[bad.size() - 5] ^= 0x01U;
        Decoded decoded;
        (void)iclforge_truehd_decoder_decode(decoder.handle, bad.data(), bad.size(),
                                             &decoded.handle);
        iclforge_truehd_counters_t counters;
        iclforge_truehd_decoder_counters(decoder.handle, &counters);
        CHECK(counters.check_failures == 2);  // the parity byte and the CRC byte
    }

    SECTION("a truncated unit") {
        Decoder decoder;
        std::vector<std::uint8_t> cut = unit(0);
        cut.resize(cut.size() / 2);
        iclforge_truehd_decoded_t* out = sentinel();
        const iclforge_status_t status =
            iclforge_truehd_decoder_decode(decoder.handle, cut.data(), cut.size(), &out);
        CHECK(status >= ICLFORGE_ERROR_TRUEHD_TRUNCATED);
        CHECK(status <= ICLFORGE_ERROR_TRUEHD_UNSUPPORTED);
        CHECK(out == sentinel());
    }
}

TEST_CASE("data that is not TrueHD is refused", "[capi][truehd]") {
    const std::array<std::uint8_t, 64> noise{};  // zeros: no major sync anywhere

    iclforge_truehd_stream_info_t info;
    info.sample_rate = 1234;
    CHECK(iclforge_truehd_probe(noise.data(), noise.size(), &info) ==
          ICLFORGE_ERROR_TRUEHD_BAD_SYNC);
    CHECK(info.sample_rate == 1234);  // untouched on an error

    Units units;
    CHECK(iclforge_truehd_scan(noise.data(), noise.size(), &units.handle) ==
          ICLFORGE_ERROR_TRUEHD_BAD_SYNC);
    CHECK(units.handle == nullptr);

    // An AC-3 syncframe header is not a TrueHD major sync either.
    const std::array<std::uint8_t, 8> ac3{0x0B, 0x77, 0, 0, 0x1E, 0x40, 0xE1, 0};
    CHECK(iclforge_truehd_probe(ac3.data(), ac3.size(), &info) == ICLFORGE_ERROR_TRUEHD_BAD_SYNC);
}

TEST_CASE(
    "the TrueHD entry points answer a NULL, an index past the end and an enumerator that is "
    "not one",
    "[capi][truehd]") {
    iclforge_truehd_stream_info_t info;
    iclforge_truehd_units_t* units = nullptr;
    iclforge_truehd_decoder_t* decoder = nullptr;
    iclforge_truehd_decoded_t* decoded = nullptr;
    const std::array<std::uint8_t, 8> bytes{};

    CHECK(iclforge_truehd_probe(nullptr, 0, &info) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_truehd_probe(bytes.data(), bytes.size(), nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_truehd_scan(nullptr, 0, &units) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_truehd_scan(bytes.data(), bytes.size(), nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);

    CHECK(iclforge_truehd_units_count(nullptr) == 0);
    CHECK(iclforge_truehd_units_offset(nullptr, 0) == 0);
    CHECK(iclforge_truehd_units_size(nullptr, 0) == 0);
    CHECK(iclforge_truehd_units_skipped_bytes(nullptr) == 0);
    iclforge_truehd_units_destroy(nullptr);

    const iclforge_truehd_decoder_config_t config = config_for(ICLFORGE_TRUEHD_PRESENTATION_BEST);
    CHECK(iclforge_truehd_decoder_create(nullptr, &decoder) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_truehd_decoder_create(&config, nullptr) == ICLFORGE_ERROR_INVALID_ARGUMENT);

    iclforge_truehd_decoder_config_t odd = config;
    const int out_of_range = 99;
    std::memcpy(&odd.presentation, &out_of_range, sizeof out_of_range);
    CHECK(iclforge_truehd_decoder_create(&odd, &decoder) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(decoder == nullptr);

    CHECK(iclforge_truehd_decoder_decode(nullptr, bytes.data(), bytes.size(), &decoded) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    {
        Decoder live;
        CHECK(iclforge_truehd_decoder_decode(live.handle, nullptr, 0, &decoded) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
        CHECK(iclforge_truehd_decoder_decode(live.handle, bytes.data(), bytes.size(), nullptr) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
    }
    iclforge_truehd_decoder_reset(nullptr);
    iclforge_truehd_decoder_lost_data(nullptr);
    iclforge_truehd_decoder_destroy(nullptr);
    CHECK(std::string_view(iclforge_truehd_decoder_last_error_detail(nullptr)).empty());
    iclforge_truehd_counters_t counters;
    iclforge_truehd_decoder_counters(nullptr, &counters);  // documented no-ops
    iclforge_truehd_decoder_counters(nullptr, nullptr);

    CHECK(iclforge_truehd_decoded_sample_rate(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_channels(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_samples(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_substream(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_restarted(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_padding_samples(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_pcm(nullptr) == nullptr);
    std::size_t extra = 7;
    CHECK(iclforge_truehd_decoded_extra_data(nullptr, &extra) == nullptr);
    CHECK(extra == 0);
    CHECK(iclforge_truehd_decoded_extra_data(nullptr, nullptr) == nullptr);
    CHECK(std::string_view(iclforge_truehd_decoded_channel_name(nullptr, 0)).empty());
    iclforge_truehd_decoded_destroy(nullptr);
}

TEST_CASE("an index past the last unit is 0", "[capi][truehd]") {
    const std::vector<std::uint8_t> stream = fixture_bytes("truehd_st48_s24.thd");
    Units units;
    REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);
    const std::size_t count = iclforge_truehd_units_count(units.handle);
    CHECK(iclforge_truehd_units_offset(units.handle, count) == 0);
    CHECK(iclforge_truehd_units_size(units.handle, count) == 0);
    CHECK(iclforge_truehd_units_size(units.handle, count - 1) > 0);
}

TEST_CASE("a scan skips the bytes before the first major sync and counts them", "[capi][truehd]") {
    const std::vector<std::uint8_t> stream = fixture_bytes("truehd_st48_s24.thd");
    std::vector<std::uint8_t> padded(13, 0x00);
    padded.insert(padded.end(), stream.begin(), stream.end());

    Units units;
    REQUIRE(iclforge_truehd_scan(padded.data(), padded.size(), &units.handle) == ICLFORGE_OK);
    CHECK(iclforge_truehd_units_offset(units.handle, 0) == 13);
    CHECK(iclforge_truehd_units_count(units.handle) > 0);

    iclforge_truehd_stream_info_t info;
    REQUIRE(iclforge_truehd_probe(padded.data(), padded.size(), &info) == ICLFORGE_OK);
    CHECK(info.first_unit_offset == 13);
}

TEST_CASE("every TrueHD status has its own message", "[capi][truehd]") {
    std::vector<std::string> seen;
    for (int status = ICLFORGE_ERROR_TRUEHD_TRUNCATED; status <= ICLFORGE_ERROR_TRUEHD_UNSUPPORTED;
         ++status) {
        const std::string message = iclforge_status_message(static_cast<iclforge_status_t>(status));
        INFO(status);
        CHECK_FALSE(message.empty());
        CHECK(message != "unknown status");
        for (const std::string& earlier : seen) {
            CHECK(message != earlier);
        }
        seen.push_back(message);
    }
}

// --- The encoder (iclforge_truehd_encoder_*) -----------------------------------------------------

namespace {

struct Encoder {
    iclforge_truehd_encoder_t* handle = nullptr;
    explicit Encoder(const iclforge_truehd_encoder_config_t& config) {
        REQUIRE(iclforge_truehd_encoder_create(&config, &handle) == ICLFORGE_OK);
        REQUIRE(handle != nullptr);
    }
    Encoder(const Encoder&) = delete;
    Encoder& operator=(const Encoder&) = delete;
    ~Encoder() { iclforge_truehd_encoder_destroy(handle); }
};

struct Encoded {
    iclforge_truehd_encoded_t* handle = nullptr;
    Encoded() = default;
    Encoded(const Encoded&) = delete;
    Encoded& operator=(const Encoded&) = delete;
    ~Encoded() { iclforge_truehd_encoded_destroy(handle); }
};

// Appends the units of one encode() or flush() to the stream; the number of units it held.
std::size_t take(const Encoded& encoded, std::vector<std::uint8_t>& stream) {
    const std::size_t count = iclforge_truehd_encoded_count(encoded.handle);
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* data = iclforge_truehd_encoded_data(encoded.handle, i);
        stream.insert(stream.end(), data, data + iclforge_truehd_encoded_size(encoded.handle, i));
    }
    return count;
}

struct DecodedStream {
    std::vector<std::int32_t> pcm;  // interleaved
    std::vector<std::byte> s32le;   // as FFmpeg's -f s32le gives it
    std::size_t units = 0;
    int channels = 0;
    std::size_t frames = 0;
};

// Every unit of `stream` through the C API's decoder, strict.
DecodedStream decode_all(const std::vector<std::uint8_t>& stream) {
    DecodedStream out;
    Units units;
    REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);
    out.units = iclforge_truehd_units_count(units.handle);
    Decoder decoder;
    for (std::size_t i = 0; i < out.units; ++i) {
        Decoded decoded;
        REQUIRE(iclforge_truehd_decoder_decode(
                    decoder.handle, stream.data() + iclforge_truehd_units_offset(units.handle, i),
                    iclforge_truehd_units_size(units.handle, i), &decoded.handle) == ICLFORGE_OK);
        REQUIRE(decoded.handle != nullptr);
        out.channels = iclforge_truehd_decoded_channels(decoded.handle);
        const auto samples =
            static_cast<std::size_t>(iclforge_truehd_decoded_samples(decoded.handle));
        out.frames += samples;
        const std::int32_t* pcm = iclforge_truehd_decoded_pcm(decoded.handle);
        const std::size_t values = samples * static_cast<std::size_t>(out.channels);
        out.pcm.insert(out.pcm.end(), pcm, pcm + values);
        append_s32le(out.s32le, pcm, values);
    }
    return out;
}

}  // namespace

TEST_CASE("iclforge_truehd_encoder_config_init gives the C++ defaults", "[capi][truehd]") {
    iclforge_truehd_encoder_config_t config;
    std::memset(&config, 0xAB, sizeof config);
    iclforge_truehd_encoder_config_init(&config);
    CHECK(config.kind == ICLFORGE_TRUEHD_STREAM_TRUEHD);
    CHECK(config.sample_rate == 48000);
    CHECK(config.channels == 2);
    CHECK(config.bits == 24);
    CHECK(config.major_sync_interval_units == 0);
    CHECK(config.target_bitrate_bps == 0);
    CHECK(config.channel_meaning.sixch_dialogue_norm == 0);
    CHECK(config.atmos == nullptr);
    CHECK(config.channel_assignment == 0);
    CHECK(config.restart_interval_units == 128);
    CHECK(config.peak_data_rate_bps == 18'000'000);
    CHECK(config.allow_rate_violations == 0);
    CHECK(config.downmix == ICLFORGE_TRUEHD_DOWNMIX_NONE);
    CHECK(config.downmix_centre == 0.7071067811865476);
    CHECK(config.downmix_surround == 0.7071067811865476);
    CHECK(config.downmix_lfe == 0.0);
    CHECK(config.downmix_rear_to_surround == 0.7071067811865476);
    CHECK(config.stereo_mode == 0);
    CHECK(config.max_fir_order == 8);
    CHECK(config.matrix_search == 1);
    CHECK(config.verify == 0);
    CHECK(std::string_view(iclforge_truehd_encoder_refusal_reason(&config)).empty());

    iclforge_truehd_encoder_config_init(nullptr);  // documented no-op
    CHECK(iclforge_truehd_default_channel_assignment(2) != 0);
    CHECK(iclforge_truehd_default_channel_assignment(8) != 0);
    CHECK(iclforge_truehd_default_channel_assignment(9) == 0);
}

TEST_CASE("every TrueHD fixture decoded, encoded and decoded again through the C API gives its PCM",
          "[capi][truehd]") {
    const nlohmann::json fixtures = manifest()["fixtures"];
    for (const nlohmann::json& fixture : fixtures) {
        if (fixture["codec"] != "truehd") {
            continue;  // this case is about TrueHD
        }
        const std::string name = fixture["name"];
        DYNAMIC_SECTION(name) {
            const DecodedStream source = decode_all(fixture_bytes(fixture["file"]));
            REQUIRE(source.channels == fixture["channels"].get<int>());

            iclforge_truehd_encoder_config_t config;
            iclforge_truehd_encoder_config_init(&config);
            config.sample_rate = fixture["sample_rate"].get<std::uint32_t>();
            config.channels = source.channels;
            config.verify = 1;
            Encoder encoder(config);
            const unsigned family = config.sample_rate % 44100U == 0 ? 44100U : 48000U;
            CHECK(iclforge_truehd_encoder_samples_per_access_unit(encoder.handle) ==
                  40 * static_cast<int>(config.sample_rate / family));

            std::vector<std::uint8_t> stream;
            std::size_t units = 0;
            const std::size_t chunk = 1000;
            for (std::size_t at = 0; at < source.frames; at += chunk) {
                const std::size_t frames = std::min(chunk, source.frames - at);
                Encoded encoded;
                REQUIRE(iclforge_truehd_encoder_encode(
                            encoder.handle,
                            source.pcm.data() + at * static_cast<std::size_t>(source.channels),
                            frames, &encoded.handle) == ICLFORGE_OK);
                units += take(encoded, stream);
            }
            Encoded last;
            REQUIRE(iclforge_truehd_encoder_flush(encoder.handle, &last.handle) == ICLFORGE_OK);
            REQUIRE(last.handle != nullptr);
            const std::size_t last_count = iclforge_truehd_encoded_count(last.handle);
            units += take(last, stream);
            // The end-of-stream marker counts the zero samples the last unit was filled up with:
            // whole units less the padding are the frames that went in.
            const int per_unit = iclforge_truehd_encoded_samples(last.handle, last_count - 1);
            CHECK(source.frames + static_cast<std::size_t>(iclforge_truehd_encoded_padding_samples(
                                      last.handle, last_count - 1)) ==
                  units * static_cast<std::size_t>(per_unit));

            iclforge_truehd_encoder_stats_t stats;
            iclforge_truehd_encoder_stats(encoder.handle, &stats);
            CHECK(stats.access_units == units);
            CHECK(stats.bytes == stream.size());
            CHECK(stats.input_samples == source.frames);
            CHECK(stats.verified_units == stats.access_units);
            CHECK(stats.rate_violations == 0);
            CHECK(stats.min_headroom_us > 0);

            // Decoded again, the stream is the PCM that went in, and the PCM FFmpeg's strict decode
            // gives the fixture.
            const DecodedStream again = decode_all(stream);
            CHECK(again.units == units);
            CHECK(again.channels == source.channels);
            CHECK(again.frames == source.frames);
            CHECK(again.pcm == source.pcm);
            CHECK(hex(iclforge::base::crypto::sha256(again.s32le)) ==
                  fixture["pcm_sha256"].get<std::string>());
        }
    }
}

TEST_CASE("the encoder says which substreams and access unit length a configuration has",
          "[capi][truehd]") {
    const std::array<std::array<int, 4>, 4> cases{{
        // channels, rate, substreams, samples per access unit
        {{2, 48000, 1, 40}},
        {{6, 96000, 2, 80}},
        {{8, 48000, 3, 40}},
        {{2, 192000, 1, 160}},
    }};
    for (const auto& item : cases) {
        iclforge_truehd_encoder_config_t config;
        iclforge_truehd_encoder_config_init(&config);
        config.channels = item[0];
        config.sample_rate = static_cast<std::uint32_t>(item[1]);
        Encoder encoder(config);
        CHECK(iclforge_truehd_encoder_substreams(encoder.handle) == item[2]);
        CHECK(iclforge_truehd_encoder_samples_per_access_unit(encoder.handle) == item[3]);
    }
}

TEST_CASE("the encoder refuses what it does not write, and a stream it cannot send in time",
          "[capi][truehd]") {
    iclforge_truehd_encoder_config_t config;
    iclforge_truehd_encoder_config_init(&config);

    SECTION("a configuration is refused with a reason, and nothing is made") {
        config.channels = 9;
        iclforge_truehd_encoder_t* encoder = nullptr;
        CHECK_FALSE(std::string_view(iclforge_truehd_encoder_refusal_reason(&config)).empty());
        CHECK(iclforge_truehd_encoder_create(&config, &encoder) ==
              ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG);
        CHECK(encoder == nullptr);
        config.channels = 2;
        config.sample_rate = 32000;
        CHECK(iclforge_truehd_encoder_create(&config, &encoder) ==
              ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG);
        config.sample_rate = 48000;
        config.restart_interval_units = 5;  // 1, or at least 8
        CHECK(iclforge_truehd_encoder_create(&config, &encoder) ==
              ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG);
    }

    SECTION("a downmix that is not one of the two is an invalid argument, read as the int stored") {
        const int odd = 7;
        std::memcpy(&config.downmix, &odd, sizeof odd);
        iclforge_truehd_encoder_t* encoder = nullptr;
        CHECK(iclforge_truehd_encoder_create(&config, &encoder) == ICLFORGE_ERROR_INVALID_ARGUMENT);
        CHECK(std::string_view(iclforge_truehd_encoder_refusal_reason(&config)).find("downmix") !=
              std::string_view::npos);
    }

    SECTION("PCM outside the declared width is bad input, with a sentence") {
        config.bits = 16;
        Encoder encoder(config);
        const std::array<std::int32_t, 4> pcm{40000, -40000, 0, 0};
        Encoded encoded;
        iclforge_truehd_encoded_t* sentinel = reinterpret_cast<iclforge_truehd_encoded_t*>(&config);
        encoded.handle = sentinel;
        const iclforge_status_t status =
            iclforge_truehd_encoder_encode(encoder.handle, pcm.data(), 2, &encoded.handle);
        CHECK(status == ICLFORGE_ERROR_TRUEHD_ENCODE_BAD_INPUT);
        CHECK(encoded.handle == sentinel);  // untouched on an error
        encoded.handle = nullptr;
        CHECK_FALSE(
            std::string_view(iclforge_truehd_encoder_last_error_detail(encoder.handle)).empty());
        CHECK(std::string_view(iclforge_status_message(status)) == "invalid TrueHD encoder input");
    }

    SECTION(
        "noise cannot be sent at 1 Mbit/s, the least a peak rate can be: an error, or counted") {
        config.peak_data_rate_bps = 1'000'000;
        config.restart_interval_units = 8;
        std::vector<std::int32_t> noise;
        std::uint32_t state = 99;
        for (std::size_t i = 0; i < 48000 * 2; ++i) {
            state = state * 1664525U + 1013904223U;
            noise.push_back(static_cast<std::int32_t>(state >> 9U) - (1 << 22));
        }
        {
            Encoder encoder(config);
            iclforge_status_t status = ICLFORGE_OK;
            Encoded encoded;
            status = iclforge_truehd_encoder_encode(encoder.handle, noise.data(), 48000,
                                                    &encoded.handle);
            if (status == ICLFORGE_OK) {
                Encoded last;
                status = iclforge_truehd_encoder_flush(encoder.handle, &last.handle);
            }
            CHECK(status == ICLFORGE_ERROR_TRUEHD_ENCODE_RATE_EXCEEDED);
        }
        config.allow_rate_violations = 1;
        Encoder lenient(config);
        Encoded encoded;
        REQUIRE(iclforge_truehd_encoder_encode(lenient.handle, noise.data(), 48000,
                                               &encoded.handle) == ICLFORGE_OK);
        Encoded last;
        REQUIRE(iclforge_truehd_encoder_flush(lenient.handle, &last.handle) == ICLFORGE_OK);
        iclforge_truehd_encoder_stats_t stats;
        iclforge_truehd_encoder_stats(lenient.handle, &stats);
        CHECK(stats.rate_violations > 0);
    }
}

TEST_CASE("the TrueHD encoder entry points answer a NULL and an index past the end",
          "[capi][truehd]") {
    iclforge_truehd_encoder_config_t config;
    iclforge_truehd_encoder_config_init(&config);
    iclforge_truehd_encoder_t* encoder = nullptr;
    iclforge_truehd_encoded_t* encoded = nullptr;
    const std::array<std::int32_t, 2> pcm{};

    CHECK(iclforge_truehd_encoder_create(nullptr, &encoder) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_truehd_encoder_create(&config, nullptr) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(std::string_view(iclforge_truehd_encoder_refusal_reason(nullptr)).empty());
    CHECK(iclforge_truehd_encoder_encode(nullptr, pcm.data(), 1, &encoded) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_truehd_encoder_flush(nullptr, &encoded) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(std::string_view(iclforge_truehd_encoder_last_error_detail(nullptr)).empty());
    CHECK(iclforge_truehd_encoder_samples_per_access_unit(nullptr) == 0);
    CHECK(iclforge_truehd_encoder_substreams(nullptr) == 0);
    iclforge_truehd_encoder_stats_t stats;
    iclforge_truehd_encoder_stats(nullptr, &stats);  // documented no-ops
    iclforge_truehd_encoder_destroy(nullptr);

    {
        Encoder live(config);
        CHECK(iclforge_truehd_encoder_encode(live.handle, nullptr, 1, &encoded) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
        CHECK(iclforge_truehd_encoder_encode(live.handle, pcm.data(), 1, nullptr) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
        CHECK(iclforge_truehd_encoder_flush(live.handle, nullptr) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
        // No frames is a call that completes nothing, and takes no PCM pointer.
        CHECK(iclforge_truehd_encoder_encode(live.handle, nullptr, 0, &encoded) == ICLFORGE_OK);
        CHECK(encoded == nullptr);
        // A flush with nothing held gives no unit either.
        CHECK(iclforge_truehd_encoder_flush(live.handle, &encoded) == ICLFORGE_OK);
        CHECK(encoded == nullptr);
    }

    CHECK(iclforge_truehd_encoded_count(nullptr) == 0);
    CHECK(iclforge_truehd_encoded_data(nullptr, 0) == nullptr);
    CHECK(iclforge_truehd_encoded_size(nullptr, 0) == 0);
    CHECK(iclforge_truehd_encoded_samples(nullptr, 0) == 0);
    CHECK(iclforge_truehd_encoded_padding_samples(nullptr, 0) == 0);
    CHECK(iclforge_truehd_encoded_has_major_sync(nullptr, 0) == 0);
    iclforge_truehd_encoded_destroy(nullptr);
}

TEST_CASE("an index past the last encoded unit is 0 or NULL", "[capi][truehd]") {
    iclforge_truehd_encoder_config_t config;
    iclforge_truehd_encoder_config_init(&config);
    config.restart_interval_units = 8;
    Encoder encoder(config);
    const std::vector<std::int32_t> silence(2 * 4000, 0);
    Encoded encoded;
    REQUIRE(iclforge_truehd_encoder_encode(encoder.handle, silence.data(), 4000, &encoded.handle) ==
            ICLFORGE_OK);
    Encoded last;
    REQUIRE(iclforge_truehd_encoder_flush(encoder.handle, &last.handle) == ICLFORGE_OK);
    REQUIRE(last.handle != nullptr);
    const std::size_t count = iclforge_truehd_encoded_count(last.handle);
    CHECK(iclforge_truehd_encoded_data(last.handle, count) == nullptr);
    CHECK(iclforge_truehd_encoded_size(last.handle, count) == 0);
    CHECK(iclforge_truehd_encoded_size(last.handle, count - 1) > 0);
    CHECK(iclforge_truehd_encoded_samples(last.handle, 0) == 40);
}

TEST_CASE("every TrueHD encoder status has its own message", "[capi][truehd]") {
    std::vector<std::string> seen;
    for (int status = ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG;
         status <= ICLFORGE_ERROR_TRUEHD_ENCODE_INTERNAL; ++status) {
        const std::string message = iclforge_status_message(static_cast<iclforge_status_t>(status));
        INFO(status);
        CHECK_FALSE(message.empty());
        CHECK(message != "unknown status");
        CHECK(std::find(seen.begin(), seen.end(), message) == seen.end());
        seen.push_back(message);
    }
}

struct ScannedStream {
    iclforge_truehd_scanned_stream_t* handle = nullptr;
    ScannedStream() = default;
    ScannedStream(const ScannedStream&) = delete;
    ScannedStream& operator=(const ScannedStream&) = delete;
    ~ScannedStream() { iclforge_truehd_scanned_stream_destroy(handle); }
};

TEST_CASE("a scanned stream states what the manifest states and lists the restarts of the units",
          "[capi][truehd]") {
    for (const nlohmann::json& fixture : manifest()["fixtures"]) {
        DYNAMIC_SECTION(fixture["name"].get<std::string>()) {
            const std::vector<std::uint8_t> stream = fixture_bytes(fixture["file"]);
            ScannedStream scanned;
            REQUIRE(iclforge_truehd_scanned_stream_create(stream.data(), stream.size(), 1,
                                                          &scanned.handle) == ICLFORGE_OK);
            REQUIRE(scanned.handle != nullptr);
            const auto* s = scanned.handle;
            CHECK(iclforge_truehd_scanned_stream_sample_rate(s) ==
                  fixture["sample_rate"].get<std::uint32_t>());
            CHECK(iclforge_truehd_scanned_stream_units(s) ==
                  fixture["access_units"].get<std::uint64_t>());
            CHECK(iclforge_truehd_scanned_stream_samples(s) ==
                  fixture["pcm_samples"].get<std::uint64_t>());
            CHECK(iclforge_truehd_scanned_stream_samples(s) +
                      static_cast<std::uint64_t>(iclforge_truehd_scanned_stream_padding_samples(s)) ==
                  iclforge_truehd_scanned_stream_units(s) *
                      static_cast<std::uint64_t>(iclforge_truehd_scanned_stream_samples_per_unit(s)));
            CHECK(iclforge_truehd_scanned_stream_skipped_bytes(s) == 0);
            CHECK(iclforge_truehd_scanned_stream_leading_bytes(s) == 0);
            CHECK(iclforge_truehd_scanned_stream_duration_seconds(s) ==
                  Catch::Approx(static_cast<double>(fixture["pcm_samples"].get<std::uint64_t>()) /
                                fixture["sample_rate"].get<double>()));

            // Each restart is a unit the units list also holds, at the offset it gives.
            Units units;
            REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);
            const std::size_t restarts = iclforge_truehd_scanned_stream_restart_count(s);
            REQUIRE(restarts >= 1);
            CHECK(iclforge_truehd_scanned_stream_restart_unit(s, 0) == 0);
            CHECK(iclforge_truehd_scanned_stream_restart_offset(s, 0) == 0);
            for (std::size_t i = 0; i < restarts; ++i) {
                const auto unit =
                    static_cast<std::size_t>(iclforge_truehd_scanned_stream_restart_unit(s, i));
                CHECK(iclforge_truehd_scanned_stream_restart_offset(s, i) ==
                      iclforge_truehd_units_offset(units.handle, unit));
            }
            // Past the last restart there is none to read.
            CHECK(iclforge_truehd_scanned_stream_restart_unit(s, restarts) == 0);
            CHECK(iclforge_truehd_scanned_stream_restart_offset(s, restarts) == 0);
        }
    }
}

TEST_CASE("a scanned stream answers where to start decoding for a sample", "[capi][truehd]") {
    const std::vector<std::uint8_t> stream = fixture_bytes("truehd_st48_s24.thd");
    ScannedStream thin;
    REQUIRE(iclforge_truehd_scanned_stream_create(stream.data(), stream.size(), 64, &thin.handle) ==
            ICLFORGE_OK);
    // 300 units of 40 samples with a major sync every 16, kept at least 64 apart: 0, 64, 128, 192, 256.
    REQUIRE(iclforge_truehd_scanned_stream_restart_count(thin.handle) == 5);
    CHECK(iclforge_truehd_scanned_stream_samples_per_unit(thin.handle) == 40);

    std::uint64_t unit = 99;
    std::uint64_t offset = 99;
    REQUIRE(iclforge_truehd_scanned_stream_restart_for_sample(thin.handle, 0, &unit, &offset) ==
            ICLFORGE_OK);
    CHECK(unit == 0);
    CHECK(offset == 0);
    REQUIRE(iclforge_truehd_scanned_stream_restart_for_sample(thin.handle, 64 * 40, &unit, &offset) ==
            ICLFORGE_OK);
    CHECK(unit == 64);
    CHECK(offset == iclforge_truehd_scanned_stream_restart_offset(thin.handle, 1));
    REQUIRE(iclforge_truehd_scanned_stream_restart_for_sample(
                thin.handle, iclforge_truehd_scanned_stream_samples(thin.handle) - 1, &unit,
                &offset) == ICLFORGE_OK);
    CHECK(unit == 256);

    // A sample past the end has no restart, and the outputs are left as they were.
    unit = 7;
    offset = 8;
    CHECK(iclforge_truehd_scanned_stream_restart_for_sample(
              thin.handle, iclforge_truehd_scanned_stream_samples(thin.handle), &unit, &offset) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(unit == 7);
    CHECK(offset == 8);

    CHECK(iclforge_truehd_scanned_stream_sample_at_seconds(thin.handle, 0.125) == 6000);
    CHECK(iclforge_truehd_scanned_stream_sample_at_seconds(thin.handle, -1.0) == 0);

    // A spacing of 0 lists every unit that carries a major sync, as 1 does.
    ScannedStream all;
    REQUIRE(iclforge_truehd_scanned_stream_create(stream.data(), stream.size(), 0, &all.handle) ==
            ICLFORGE_OK);
    CHECK(iclforge_truehd_scanned_stream_restart_count(all.handle) == 19);
}

TEST_CASE("a scanned stream refuses what is not a stream and answers a NULL handle with zeros",
          "[capi][truehd]") {
    const std::vector<std::uint8_t> junk(4096, 0x5A);
    iclforge_truehd_scanned_stream_t* made = nullptr;
    CHECK(iclforge_truehd_scanned_stream_create(junk.data(), junk.size(), 1, &made) ==
          ICLFORGE_ERROR_TRUEHD_BAD_SYNC);
    CHECK(made == nullptr);
    CHECK(iclforge_truehd_scanned_stream_create(nullptr, 0, 1, &made) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_truehd_scanned_stream_create(junk.data(), junk.size(), 1, nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);

    CHECK(iclforge_truehd_scanned_stream_sample_rate(nullptr) == 0);
    CHECK(iclforge_truehd_scanned_stream_samples_per_unit(nullptr) == 0);
    CHECK(iclforge_truehd_scanned_stream_units(nullptr) == 0);
    CHECK(iclforge_truehd_scanned_stream_samples(nullptr) == 0);
    CHECK(iclforge_truehd_scanned_stream_padding_samples(nullptr) == 0);
    CHECK(iclforge_truehd_scanned_stream_duration_seconds(nullptr) == 0.0);
    CHECK(iclforge_truehd_scanned_stream_skipped_bytes(nullptr) == 0);
    CHECK(iclforge_truehd_scanned_stream_leading_bytes(nullptr) == 0);
    CHECK(iclforge_truehd_scanned_stream_restart_count(nullptr) == 0);
    CHECK(iclforge_truehd_scanned_stream_restart_unit(nullptr, 0) == 0);
    CHECK(iclforge_truehd_scanned_stream_restart_offset(nullptr, 0) == 0);
    CHECK(iclforge_truehd_scanned_stream_sample_at_seconds(nullptr, 1.0) == 0);
    std::uint64_t unit = 0;
    std::uint64_t offset = 0;
    CHECK(iclforge_truehd_scanned_stream_restart_for_sample(nullptr, 0, &unit, &offset) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    iclforge_truehd_scanned_stream_destroy(nullptr);  // a no-op
}

// --- MLP, TrueHD Atmos, the channel meaning and its edits
// -----------------------------------------

namespace {

// Deterministic 24 bit PCM that prediction can work on: a slow triangle with a little noise.
std::vector<std::int32_t> test_pcm(std::size_t frames, std::size_t channels) {
    std::vector<std::int32_t> pcm;
    pcm.reserve(frames * channels);
    std::uint32_t state = 7;
    for (std::size_t i = 0; i < frames; ++i) {
        for (std::size_t ch = 0; ch < channels; ++ch) {
            state = state * 1664525U + 1013904223U;
            const auto phase = static_cast<std::int32_t>((i * (ch + 3)) % 400);
            pcm.push_back((phase < 200 ? phase : 400 - phase) * 2000 +
                          static_cast<std::int32_t>(state >> 26U));
        }
    }
    return pcm;
}

// The whole of `pcm` in one encode() and a flush().
std::vector<std::uint8_t> encode_all(const Encoder& encoder, const std::vector<std::int32_t>& pcm) {
    const auto width =
        static_cast<std::size_t>(iclforge_truehd_encoder_input_channels(encoder.handle));
    REQUIRE(width != 0);
    std::vector<std::uint8_t> stream;
    Encoded some;
    REQUIRE(iclforge_truehd_encoder_encode(encoder.handle, pcm.data(), pcm.size() / width,
                                           &some.handle) == ICLFORGE_OK);
    take(some, stream);
    Encoded last;
    REQUIRE(iclforge_truehd_encoder_flush(encoder.handle, &last.handle) == ICLFORGE_OK);
    take(last, stream);
    return stream;
}

// One update of one object, at a sample of the stream.
struct Seen {
    std::uint64_t sample = 0;
    int ramp = 0;
    std::vector<iclforge_truehd_object_state_t> objects;
};

struct DecodedObjects {
    std::vector<std::int32_t> pcm;
    int channels = 0;
    std::vector<Seen> updates;
};

DecodedObjects decode_objects(const std::vector<std::uint8_t>& stream,
                              iclforge_truehd_presentation_t presentation) {
    DecodedObjects out;
    Units units;
    REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);
    Decoder decoder(config_for(presentation));
    std::uint64_t position = 0;
    for (std::size_t i = 0; i < iclforge_truehd_units_count(units.handle); ++i) {
        Decoded decoded;
        REQUIRE(iclforge_truehd_decoder_decode(
                    decoder.handle, stream.data() + iclforge_truehd_units_offset(units.handle, i),
                    iclforge_truehd_units_size(units.handle, i), &decoded.handle) == ICLFORGE_OK);
        REQUIRE(decoded.handle != nullptr);
        out.channels = iclforge_truehd_decoded_channels(decoded.handle);
        const auto samples =
            static_cast<std::size_t>(iclforge_truehd_decoded_samples(decoded.handle));
        const std::int32_t* pcm = iclforge_truehd_decoded_pcm(decoded.handle);
        out.pcm.insert(out.pcm.end(), pcm, pcm + samples * static_cast<std::size_t>(out.channels));
        if (iclforge_truehd_decoded_has_object_metadata(decoded.handle) != 0) {
            const std::size_t count = iclforge_truehd_decoded_object_update_count(decoded.handle);
            for (std::size_t u = 0; u < count; ++u) {
                Seen seen;
                seen.sample =
                    position + iclforge_truehd_decoded_object_update_sample(decoded.handle, u);
                seen.ramp = iclforge_truehd_decoded_object_update_ramp(decoded.handle, u);
                const auto objects = static_cast<std::size_t>(
                    iclforge_truehd_decoded_dynamic_object_count(decoded.handle));
                for (std::size_t o = 0; o < objects; ++o) {
                    seen.objects.push_back(
                        iclforge_truehd_decoded_object_state(decoded.handle, u, o));
                }
                out.updates.push_back(std::move(seen));
            }
        }
        position += samples;
    }
    return out;
}

iclforge_truehd_encoder_config_t atmos_config(const iclforge_truehd_atmos_config_t& objects) {
    iclforge_truehd_encoder_config_t config;
    iclforge_truehd_encoder_config_init(&config);
    config.channels = 8;
    config.restart_interval_units = 16;
    config.atmos = &objects;
    config.verify = 1;
    return config;
}

}  // namespace

TEST_CASE("an MLP stream decodes to the PCM that went in, with zeros to the end of its last unit",
          "[capi][truehd]") {
    for (const int channels : {1, 2, 6}) {
        DYNAMIC_SECTION(channels << " channels") {
            iclforge_truehd_encoder_config_t config;
            iclforge_truehd_encoder_config_init(&config);
            config.kind = ICLFORGE_TRUEHD_STREAM_MLP;
            config.channels = channels;
            config.peak_data_rate_bps = 9'600'000;
            config.verify = 1;
            Encoder encoder(config);
            CHECK(iclforge_truehd_encoder_substreams(encoder.handle) == 1);
            const std::vector<std::int32_t> pcm =
                test_pcm(5005, static_cast<std::size_t>(channels));
            const std::vector<std::uint8_t> stream = encode_all(encoder, pcm);

            iclforge_truehd_stream_info_t info;
            REQUIRE(iclforge_truehd_probe(stream.data(), stream.size(), &info) == ICLFORGE_OK);
            CHECK(info.is_mlp == 1);
            CHECK(info.channels[0] == channels);

            const DecodedStream decoded = decode_all(stream);
            CHECK(decoded.frames == 5040);
            std::vector<std::int32_t> expected = pcm;
            expected.resize(std::size_t{5040} * static_cast<std::size_t>(channels), 0);
            CHECK(decoded.pcm == expected);

            // Its header has no channel meaning to edit.
            std::vector<std::uint8_t> copy = stream;
            const iclforge_truehd_channel_meaning_t none{};
            CHECK(
                iclforge_truehd_edit_channel_meaning(copy.data(), copy.size(), 0, &none, nullptr) ==
                ICLFORGE_ERROR_TRUEHD_UNSUPPORTED);
            CHECK(copy == stream);
        }
    }

    iclforge_truehd_encoder_config_t config;
    iclforge_truehd_encoder_config_init(&config);
    config.kind = ICLFORGE_TRUEHD_STREAM_MLP;
    config.channels = 8;
    CHECK_FALSE(std::string_view(iclforge_truehd_encoder_refusal_reason(&config)).empty());
}

TEST_CASE("objects and their placements go into a TrueHD Atmos stream and come out of it",
          "[capi][truehd]") {
    iclforge_truehd_atmos_config_t objects;
    iclforge_truehd_atmos_config_init(&objects);
    CHECK(objects.channels == 12);
    CHECK(objects.lfe == 1);
    CHECK(objects.emit_object_metadata == 1);
    objects.channels = 4;
    objects.dialogue_norm = 5;
    Encoder encoder(atmos_config(objects));
    CHECK(iclforge_truehd_encoder_substreams(encoder.handle) == 4);
    REQUIRE(iclforge_truehd_encoder_input_channels(encoder.handle) == 12);

    std::array<iclforge_object_placement_t, 3> placements;
    for (iclforge_object_placement_t& placement : placements) {
        iclforge_object_placement_init(&placement);
    }
    placements[0].x = 0.0;
    placements[1].x = 1.0;
    placements[1].z = 1.0;
    placements[2].gain = 0.0;
    REQUIRE(iclforge_truehd_encoder_place_objects(encoder.handle, placements.data(), 3) ==
            ICLFORGE_OK);

    // Four metadata frames; the first object crosses the room before the third.
    constexpr std::size_t kFrame = 1536;
    const std::vector<std::int32_t> pcm = test_pcm(kFrame * 4, 12);
    std::vector<std::uint8_t> stream;
    Encoded first;
    REQUIRE(iclforge_truehd_encoder_encode(encoder.handle, pcm.data(), kFrame * 2, &first.handle) ==
            ICLFORGE_OK);
    take(first, stream);
    placements[0].x = 1.0;
    REQUIRE(iclforge_truehd_encoder_place_objects(encoder.handle, placements.data(), 3) ==
            ICLFORGE_OK);
    Encoded second;
    REQUIRE(iclforge_truehd_encoder_encode(encoder.handle, pcm.data() + kFrame * 2 * 12, kFrame * 2,
                                           &second.handle) == ICLFORGE_OK);
    take(second, stream);
    Encoded last;
    REQUIRE(iclforge_truehd_encoder_flush(encoder.handle, &last.handle) == ICLFORGE_OK);
    take(last, stream);

    const DecodedObjects all = decode_objects(stream, ICLFORGE_TRUEHD_PRESENTATION_ALL);
    REQUIRE(all.channels == 4);
    const DecodedObjects bed = decode_objects(stream, ICLFORGE_TRUEHD_PRESENTATION_BEST);
    REQUIRE(bed.channels == 8);
    std::vector<std::int32_t> joined;
    REQUIRE(all.pcm.size() == kFrame * 4 * 4);
    for (std::size_t i = 0; i < kFrame * 4; ++i) {
        joined.insert(joined.end(), bed.pcm.begin() + static_cast<std::ptrdiff_t>(i * 8),
                      bed.pcm.begin() + static_cast<std::ptrdiff_t>(i * 8 + 8));
        joined.insert(joined.end(), all.pcm.begin() + static_cast<std::ptrdiff_t>(i * 4),
                      all.pcm.begin() + static_cast<std::ptrdiff_t>(i * 4 + 4));
    }
    CHECK(joined == pcm);

    // The metadata is the same whichever presentation is decoded. The fifth frame starts in the
    // zeros the last unit was filled up with.
    REQUIRE(all.updates.size() == 5);
    CHECK(bed.updates.size() == 5);
    for (std::size_t k = 0; k < 4; ++k) {
        INFO("metadata frame " << k);
        const Seen& seen = all.updates[k];
        CHECK(seen.sample == k * kFrame);
        CHECK(seen.ramp == 1536);
        REQUIRE(seen.objects.size() == 3);
        CHECK(seen.objects[0].x == Catch::Approx(k < 2 ? 0.0 : 1.0).margin(0.02));
        CHECK(seen.objects[1].x == Catch::Approx(1.0).margin(0.02));
        CHECK(seen.objects[1].z == Catch::Approx(1.0).margin(0.07));
        CHECK(seen.objects[1].active == 1);
        CHECK(seen.objects[1].gain_db == Catch::Approx(0.0).margin(0.01));
        CHECK(seen.objects[2].active == 0);
    }

    iclforge_truehd_stream_info_t info;
    REQUIRE(iclforge_truehd_probe(stream.data(), stream.size(), &info) == ICLFORGE_OK);
    CHECK(info.has_object_substream == 1);

    Units units;
    REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);
    Decoder decoder;
    Decoded unit;
    REQUIRE(iclforge_truehd_decoder_decode(decoder.handle, stream.data(),
                                           iclforge_truehd_units_size(units.handle, 0),
                                           &unit.handle) == ICLFORGE_OK);
    CHECK(iclforge_truehd_decoded_object_bed_channels(unit.handle) == 1);
    CHECK(std::string_view(iclforge_truehd_decoded_object_bed_name(unit.handle, 0)) == "LFE");
    CHECK(std::string_view(iclforge_truehd_decoded_object_bed_name(unit.handle, 1)).empty());
    CHECK(iclforge_truehd_decoded_object_state(unit.handle, 1, 0).active == 0);
    CHECK(iclforge_truehd_decoded_object_state(unit.handle, 0, 3).active == 0);
    CHECK(iclforge_truehd_decoded_object_update_sample(unit.handle, 1) == 0);
}

TEST_CASE("placements that arrive in small steps are the ones a whole encode would give",
          "[capi][truehd]") {
    iclforge_truehd_atmos_config_t objects;
    iclforge_truehd_atmos_config_init(&objects);
    objects.channels = 2;
    objects.lfe = 0;
    Encoder encoder(atmos_config(objects));
    const std::vector<std::int32_t> pcm = test_pcm(1536 * 6, 10);
    // Two streams from one encoder: the second starts its samples at 0 again.
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<std::uint8_t> stream;
        for (std::size_t block = 0; block < 6 * 6; ++block) {
            std::array<iclforge_object_placement_t, 2> placements;
            iclforge_object_placement_init(&placements[0]);
            iclforge_object_placement_init(&placements[1]);
            placements[0].x = static_cast<double>(block) / 36.0;
            REQUIRE(iclforge_truehd_encoder_place_objects(encoder.handle, placements.data(), 2) ==
                    ICLFORGE_OK);
            Encoded some;
            REQUIRE(iclforge_truehd_encoder_encode(encoder.handle, pcm.data() + block * 256 * 10,
                                                   256, &some.handle) == ICLFORGE_OK);
            take(some, stream);
        }
        Encoded last;
        REQUIRE(iclforge_truehd_encoder_flush(encoder.handle, &last.handle) == ICLFORGE_OK);
        take(last, stream);
        const DecodedObjects seen = decode_objects(stream, ICLFORGE_TRUEHD_PRESENTATION_ALL);
        REQUIRE(seen.updates.size() == 7);  // the last in the padding
        for (std::size_t k = 0; k < 6; ++k) {
            INFO("pass " << pass << ", metadata frame " << k);
            CHECK(seen.updates[k].sample == k * 1536);
            CHECK(seen.updates[k].objects.at(0).x ==
                  Catch::Approx(static_cast<double>(k * 6) / 36.0).margin(0.02));
        }
    }
}

TEST_CASE("the encoder makes the bed from the objects when it is asked to", "[capi][truehd]") {
    iclforge_truehd_atmos_config_t objects;
    iclforge_truehd_atmos_config_init(&objects);
    objects.layout = ICLFORGE_TRUEHD_OBJECTS_BED_MATRICES;
    Encoder encoder(atmos_config(objects));
    REQUIRE(iclforge_truehd_encoder_input_channels(encoder.handle) == 12);
    const std::vector<std::int32_t> pcm = test_pcm(4000, 12);
    const DecodedObjects decoded =
        decode_objects(encode_all(encoder, pcm), ICLFORGE_TRUEHD_PRESENTATION_ALL);
    CHECK(decoded.channels == 12);
    CHECK(decoded.pcm == pcm);
}

TEST_CASE("objects give up low bits to fit a rate when they are allowed to", "[capi][truehd]") {
    iclforge_truehd_atmos_config_t objects;
    iclforge_truehd_atmos_config_init(&objects);
    objects.channels = 4;
    objects.max_shape_bits = 16;
    iclforge_truehd_encoder_config_t config = atmos_config(objects);
    config.target_bitrate_bps = 5'000'000;
    config.verify = 0;
    const std::vector<std::int32_t> pcm = test_pcm(9600, 12);
    Encoder encoder(config);
    const std::vector<std::uint8_t> stream = encode_all(encoder, pcm);
    iclforge_truehd_atmos_stats_t stats;
    iclforge_truehd_encoder_atmos_stats(encoder.handle, &stats);
    CHECK(stats.shaped_intervals > 0);
    CHECK(stats.shaped_bits > 0);
    // The bed is still the input's.
    const DecodedObjects bed = decode_objects(stream, ICLFORGE_TRUEHD_PRESENTATION_BEST);
    REQUIRE(bed.pcm.size() == std::size_t{9600} * 8);
    bool same = true;
    for (std::size_t i = 0; i < 9600; ++i) {
        same = same && std::equal(pcm.begin() + static_cast<std::ptrdiff_t>(i * 12),
                                  pcm.begin() + static_cast<std::ptrdiff_t>(i * 12 + 8),
                                  bed.pcm.begin() + static_cast<std::ptrdiff_t>(i * 8));
    }
    CHECK(same);
}

TEST_CASE("the encoder refuses objects and settings it does not write", "[capi][truehd]") {
    iclforge_truehd_atmos_config_t objects;
    iclforge_truehd_atmos_config_init(&objects);
    iclforge_truehd_encoder_config_t config = atmos_config(objects);
    CHECK(std::string_view(iclforge_truehd_encoder_refusal_reason(&config)).empty());
    iclforge_truehd_encoder_t* encoder = nullptr;
    const auto refused = [&] {
        CHECK_FALSE(std::string_view(iclforge_truehd_encoder_refusal_reason(&config)).empty());
        CHECK(iclforge_truehd_encoder_create(&config, &encoder) ==
              ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG);
        CHECK(encoder == nullptr);
    };
    SECTION("a bed that is not 7.1") {
        config.channels = 6;
        refused();
    }
    SECTION("a rate with no object substream") {
        config.sample_rate = 44100;
        refused();
    }
    SECTION("an LFE and nothing else") {
        objects.channels = 1;
        refused();
    }
    SECTION("more than 16 channels") {
        objects.channels = 17;
        refused();
    }
    SECTION("a dialogue norm and a mix level past their fields") {
        objects.dialogue_norm = 32;
        refused();
        objects.dialogue_norm = 0;
        objects.mix_level = -1;
        refused();
    }
    SECTION("a channel meaning past its field, wider than the C++ type included") {
        config.channel_meaning.sixch_dialogue_norm = 32;
        refused();
        config.channel_meaning.sixch_dialogue_norm = 256;
        refused();
    }
    SECTION("more shaping than 16 bits") {
        objects.max_shape_bits = 17;
        refused();
        objects.max_shape_bits = -1;
        refused();
    }
    SECTION("an enumerator nobody named is an invalid argument") {
        const int odd = 2;
        const auto invalid = [&] {
            CHECK(iclforge_truehd_encoder_create(&config, &encoder) ==
                  ICLFORGE_ERROR_INVALID_ARGUMENT);
            CHECK_FALSE(std::string_view(iclforge_truehd_encoder_refusal_reason(&config)).empty());
        };
        std::memcpy(&config.kind, &odd, sizeof odd);
        invalid();
        config.kind = ICLFORGE_TRUEHD_STREAM_TRUEHD;
        std::memcpy(&objects.layout, &odd, sizeof odd);
        invalid();
    }
    SECTION("placements") {
        Encoder live(config);
        std::vector<iclforge_object_placement_t> placements(11);
        for (iclforge_object_placement_t& placement : placements) {
            iclforge_object_placement_init(&placement);
        }
        const auto place = [&](const Encoder& to) {
            return iclforge_truehd_encoder_place_objects(to.handle, placements.data(),
                                                         placements.size());
        };
        CHECK(place(live) == ICLFORGE_OK);
        placements[3].lfe_send = 0.5;
        CHECK(place(live) == ICLFORGE_ERROR_INVALID_ARGUMENT);
        placements[3].lfe_send = 0.0;
        placements[3].gain = -1.0;
        CHECK(place(live) == ICLFORGE_ERROR_INVALID_ARGUMENT);
        placements[3].gain = 1.0;
        placements[3].y = std::numeric_limits<double>::quiet_NaN();
        CHECK(place(live) == ICLFORGE_ERROR_INVALID_ARGUMENT);
        placements[3].y = 0.0;
        CHECK(iclforge_truehd_encoder_place_objects(live.handle, nullptr, 11) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
        CHECK(iclforge_truehd_encoder_place_objects(nullptr, placements.data(), 11) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
        objects.emit_object_metadata = 0;
        Encoder silent(config);
        CHECK(place(silent) == ICLFORGE_ERROR_INVALID_ARGUMENT);
        placements.pop_back();
        CHECK(place(live) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    }
}

TEST_CASE("the channel meaning is written, read back and edited without a change to the samples",
          "[capi][truehd]") {
    iclforge_truehd_encoder_config_t config;
    iclforge_truehd_encoder_config_init(&config);
    config.channels = 6;
    config.restart_interval_units = 8;
    config.channel_meaning.sixch_dialogue_norm = 27;
    config.channel_meaning.drc_start_up_gain = -12;
    config.channel_meaning.twoch_control_enabled = 1;
    Encoder encoder(config);
    const std::vector<std::int32_t> pcm = test_pcm(4000, 6);
    const std::vector<std::uint8_t> stream = encode_all(encoder, pcm);

    iclforge_truehd_stream_info_t info;
    REQUIRE(iclforge_truehd_probe(stream.data(), stream.size(), &info) == ICLFORGE_OK);
    CHECK(info.channel_meaning.sixch_dialogue_norm == 27);
    CHECK(info.channel_meaning.drc_start_up_gain == -12);
    CHECK(info.channel_meaning.twoch_control_enabled == 1);

    std::vector<std::uint8_t> edited = stream;
    iclforge_truehd_channel_meaning_t values{};
    values.sixch_dialogue_norm = 24;
    values.eightch_mix_level = 40;
    const std::uint32_t fields = ICLFORGE_TRUEHD_MEANING_SIXCH_DIALOGUE_NORM;
    iclforge_truehd_edit_summary_t summary;
    REQUIRE(iclforge_truehd_edit_channel_meaning(edited.data(), edited.size(), fields, &values,
                                                 &summary) == ICLFORGE_OK);
    CHECK(summary.units == 100);
    CHECK(summary.major_syncs > 1);
    CHECK(summary.changed == summary.major_syncs);
    CHECK(summary.distinct_before == 1);
    CHECK(summary.before.sixch_dialogue_norm == 27);
    CHECK(summary.after.sixch_dialogue_norm == 24);
    CHECK(summary.after.drc_start_up_gain == -12);  // not named, so left
    CHECK(summary.after.eightch_mix_level == 0);
    CHECK(edited != stream);
    CHECK(decode_all(edited).pcm == pcm);

    const std::vector<std::uint8_t> before = edited;
    values.sixch_dialogue_norm = 32;
    CHECK(iclforge_truehd_edit_channel_meaning(edited.data(), edited.size(), fields, &values,
                                               nullptr) == ICLFORGE_ERROR_TRUEHD_BAD_PARAMETER);
    CHECK_FALSE(std::string_view(iclforge_truehd_channel_meaning_problem(fields, &values)).empty());
    CHECK(std::string_view(iclforge_truehd_channel_meaning_problem(0, &values)).empty());
    CHECK(iclforge_truehd_edit_channel_meaning(edited.data(), edited.size(), 1U << 13U, &values,
                                               nullptr) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_truehd_edit_channel_meaning(nullptr, 0, 0, &values, nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(edited == before);
    std::array<std::uint8_t, 64> nothing{};
    CHECK(iclforge_truehd_edit_channel_meaning(nothing.data(), nothing.size(), 0, &values,
                                               nullptr) == ICLFORGE_ERROR_TRUEHD_BAD_SYNC);
}

TEST_CASE("the object and edit entry points answer a NULL", "[capi][truehd]") {
    iclforge_truehd_atmos_config_init(nullptr);  // documented no-op
    CHECK(iclforge_truehd_encoder_input_channels(nullptr) == 0);
    iclforge_truehd_encoder_atmos_stats(nullptr, nullptr);
    CHECK(iclforge_truehd_decoded_has_object_metadata(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_object_bed_channels(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_dynamic_object_count(nullptr) == 0);
    CHECK(std::string_view(iclforge_truehd_decoded_object_bed_name(nullptr, 0)).empty());
    CHECK(iclforge_truehd_decoded_object_update_count(nullptr) == 0);
    CHECK(iclforge_truehd_decoded_object_update_sample(nullptr, 0) == 0);
    CHECK(iclforge_truehd_decoded_object_update_ramp(nullptr, 0) == 0);
    CHECK(iclforge_truehd_decoded_object_state(nullptr, 0, 0).active == 0);
    CHECK(std::string_view(iclforge_truehd_channel_meaning_problem(0, nullptr)).empty());
}

TEST_CASE("TrueHD units go into each container that carries them, and into MAT bursts",
          "[capi][truehd][containers]") {
    const auto stream = fixture_bytes("truehd_m51_s24.thd");
    Units units;
    REQUIRE(iclforge_truehd_scan(stream.data(), stream.size(), &units.handle) == ICLFORGE_OK);
    iclforge_truehd_stream_info_t info{};
    REQUIRE(iclforge_truehd_probe(stream.data(), stream.size(), &info) == ICLFORGE_OK);
    std::vector<const std::uint8_t*> pointers;
    std::vector<std::size_t> sizes;
    std::vector<std::uint8_t> whole;
    for (std::size_t i = 0; i < iclforge_truehd_units_count(units.handle); ++i) {
        pointers.push_back(stream.data() + iclforge_truehd_units_offset(units.handle, i));
        sizes.push_back(iclforge_truehd_units_size(units.handle, i));
        whole.insert(whole.end(), pointers.back(), pointers.back() + sizes.back());
    }

    iclforge_bytes_t* box = nullptr;
    REQUIRE(iclforge_truehd_codec_config(stream.data(), stream.size(), &box) == ICLFORGE_OK);
    REQUIRE(iclforge_bytes_size(box) == 10);
    // format_info follows format_sync in the major sync, behind the unit's 4-byte header.
    const auto* major = stream.data() + info.first_unit_offset + 4;
    const auto* config = iclforge_bytes_data(box);
    CHECK(std::equal(config, config + 4, major + 4));
    CHECK(((config[4] << 8 | config[5]) >> 1) == info.peak_data_rate_field);
    CHECK(std::all_of(config + 6, config + 10, [](std::uint8_t b) { return b == 0; }));

    iclforge_container_track_t track;
    iclforge_container_track_init(&track);
    track.codec = ICLFORGE_CONTAINER_CODEC_TRUEHD;
    track.sample_rate = info.sample_rate;
    track.channels = info.channels[1];
    track.samples_per_frame = static_cast<std::uint32_t>(info.samples_per_access_unit);
    track.codec_config = config;
    track.codec_config_size = 10;
    // One byte for each unit, as the library finds them for a caller that has no list.
    std::vector<std::uint8_t> keys;
    for (std::size_t i = 0; i < pointers.size(); ++i) {
        keys.push_back(sizes[i] >= 8 && pointers[i][4] == 0xF8 && pointers[i][5] == 0x72 ? 1 : 0);
    }
    CHECK(std::ranges::count(keys, 1) > 0);
    CHECK(std::ranges::count(keys, 0) > 0);

    for (const auto container :
         {ICLFORGE_CONTAINER_MATROSKA, ICLFORGE_CONTAINER_MP4, ICLFORGE_CONTAINER_M2TS}) {
        INFO("container " << static_cast<int>(container));
        iclforge_bytes_t* file = nullptr;
        REQUIRE(iclforge_mux(container, &track, nullptr, pointers.data(), sizes.data(),
                             pointers.size(), nullptr, &file) == ICLFORGE_OK);
        iclforge_bytes_t* keyed = nullptr;
        REQUIRE(iclforge_mux(container, &track, nullptr, pointers.data(), sizes.data(),
                             pointers.size(), keys.data(), &keyed) == ICLFORGE_OK);
        REQUIRE(iclforge_bytes_size(file) == iclforge_bytes_size(keyed));
        CHECK(std::equal(iclforge_bytes_data(file),
                         iclforge_bytes_data(file) + iclforge_bytes_size(file),
                         iclforge_bytes_data(keyed)));
        iclforge_bytes_destroy(keyed);

        iclforge_demuxed_t* demuxed = nullptr;
        REQUIRE(iclforge_demux(container, iclforge_bytes_data(file), iclforge_bytes_size(file),
                               nullptr, &demuxed, nullptr) == ICLFORGE_OK);
        iclforge_container_track_info_t read{};
        REQUIRE(iclforge_container_contents_track(iclforge_demuxed_contents(demuxed), &read) ==
                ICLFORGE_OK);
        CHECK(read.codec == ICLFORGE_CONTAINER_CODEC_TRUEHD);
        std::vector<std::uint8_t> joined;
        for (std::size_t i = 0; i < iclforge_demuxed_frame_count(demuxed); ++i) {
            std::size_t size = 0;
            const auto* frame = iclforge_demuxed_frame(demuxed, i, &size);
            joined.insert(joined.end(), frame, frame + size);
        }
        CHECK(joined == whole);
        iclforge_demuxed_destroy(demuxed);
        iclforge_bytes_destroy(file);
    }
    iclforge_bytes_destroy(box);

    // A disc's AC-3 core goes between the units, on the PID of the TrueHD stream.
    iclforge_muxer_t* muxer = nullptr;
    REQUIRE(iclforge_muxer_create(ICLFORGE_CONTAINER_M2TS, &track, nullptr, &muxer) ==
            ICLFORGE_OK);
    const std::vector<std::uint8_t> core(768, 0x0B);
    CHECK(iclforge_muxer_push_core(muxer, core.data(), core.size()) == ICLFORGE_OK);
    iclforge_bytes_t* piece = nullptr;
    REQUIRE(iclforge_muxer_push(muxer, pointers[0], sizes[0], -1, &piece) == ICLFORGE_OK);
    CHECK(iclforge_bytes_size(piece) >= 192 * (2 + core.size() / 184));
    iclforge_bytes_destroy(piece);
    iclforge_muxer_destroy(muxer);

    iclforge_burst_packer_t* packer = nullptr;
    REQUIRE(iclforge_burst_packer_create(ICLFORGE_BURST_TRUEHD, &packer) == ICLFORGE_OK);
    std::vector<std::uint8_t> carrier;
    for (std::size_t i = 0; i < pointers.size(); ++i) {
        REQUIRE(iclforge_burst_packer_push(packer, pointers[i], sizes[i], &piece) == ICLFORGE_OK);
        carrier.insert(carrier.end(), iclforge_bytes_data(piece),
                       iclforge_bytes_data(piece) + iclforge_bytes_size(piece));
        iclforge_bytes_destroy(piece);
    }
    REQUIRE(iclforge_burst_packer_finish(packer, &piece) == ICLFORGE_OK);
    carrier.insert(carrier.end(), iclforge_bytes_data(piece),
                   iclforge_bytes_data(piece) + iclforge_bytes_size(piece));
    iclforge_bytes_destroy(piece);
    iclforge_burst_packer_destroy(packer);
    auto type = ICLFORGE_BURST_AC3;
    REQUIRE(iclforge_burst_unwrap(carrier.data(), carrier.size(), &type, &piece) == ICLFORGE_OK);
    CHECK(type == ICLFORGE_BURST_TRUEHD);
    CHECK(std::vector<std::uint8_t>(iclforge_bytes_data(piece),
                                    iclforge_bytes_data(piece) + iclforge_bytes_size(piece)) ==
          whole);
    iclforge_bytes_destroy(piece);
}

TEST_CASE("a TrueHD configuration with a reserved word set is refused", "[capi][truehd]") {
    iclforge_truehd_decoder_config_t decoder_config;
    iclforge_truehd_decoder_config_init(&decoder_config);
    decoder_config.reserved[7] = 1;
    iclforge_truehd_decoder_t* decoder = nullptr;
    CHECK(iclforge_truehd_decoder_create(&decoder_config, &decoder) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);

    iclforge_truehd_encoder_config_t config;
    iclforge_truehd_encoder_config_init(&config);
    iclforge_truehd_atmos_config_t atmos;
    iclforge_truehd_atmos_config_init(&atmos);
    iclforge_truehd_encoder_t* encoder = nullptr;
    config.reserved[0] = 1;
    CHECK(iclforge_truehd_encoder_create(&config, &encoder) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK_FALSE(std::string{iclforge_truehd_encoder_refusal_reason(&config)}.empty());
    config.reserved[0] = 0;
    config.atmos = &atmos;
    atmos.reserved[3] = 1;
    CHECK(iclforge_truehd_encoder_create(&config, &encoder) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(encoder == nullptr);
}
