#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "encoder_support.hpp"
#include "iclforge/truehd/core/format.hpp"
#include "iclforge/truehd/encoder/encoder.hpp"
#include "iclforge/truehd/io/access_unit.hpp"

// EncoderConfig::kind = kMlp: the MLP streams the encoder writes (ERRATA.md entry 103). The oracle
// outside this library is FFmpeg's decoder: tools/checks/verify_truehd_encode_interop.py.

using namespace iclforge::truehd;
using iclforge::truehd::testing::decode_all;
using iclforge::truehd::testing::encode_all;
using iclforge::truehd::testing::Encoded;
using iclforge::truehd::testing::make_pcm;

namespace {

EncoderConfig mlp_config(int channels, std::uint32_t rate, int bits) {
    EncoderConfig config;
    config.kind = StreamKind::kMlp;
    config.channels = channels;
    config.sample_rate = rate;
    config.bits = bits;
    config.restart_interval_units = 8;
    return config;
}

MajorSync first_major_sync(const Encoded& encoded) {
    REQUIRE(!encoded.units.empty());
    const auto parsed = parse_access_unit(encoded.units[0].bytes, 1, true);
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->major_sync.has_value());
    return *parsed->major_sync;
}

}  // namespace

TEST_CASE("an MLP stream comes back sample for sample at every rate, channel count and width",
          "[truehd][encoder][mlp]") {
    for (const std::uint32_t rate : {44100U, 48000U, 88200U, 96000U, 176400U, 192000U}) {
        for (int channels = 1; channels <= 6; ++channels) {
            for (const int bits : {16, 20, 24}) {
                CAPTURE(rate, channels, bits);
                const std::vector<std::int32_t> pcm = make_pcm(channels, 40 * 45, bits, 7);
                EncoderConfig config = mlp_config(channels, rate, bits);
                config.allow_rate_violations = true;
                const Encoded encoded = encode_all(config, pcm);
                std::vector<std::int32_t> back = decode_all(encoded.units, bits, channels);
                REQUIRE(back.size() >= pcm.size());
                back.resize(pcm.size());
                CHECK(back == pcm);
                const MajorSync sync = first_major_sync(encoded);
                CHECK(sync.kind == StreamKind::kMlp);
                CHECK(sync.num_substreams == 1);
                CHECK(sync.sample_rate() == rate);
                CHECK(mlp_word_bits(sync.group1_bits_code()) == bits);
                CHECK(channel_count_of_mlp_arrangement(sync.mlp_channel_arrangement()) == channels);
            }
        }
    }
}

TEST_CASE("an MLP stream whose source ends inside a unit keeps the zero samples and has no marker",
          "[truehd][encoder][mlp]") {
    // FFmpeg's MLP decoder refuses a unit that ends with the end-of-stream marker of a TrueHD
    // stream (ERRATA.md entries 14 and 103).
    constexpr std::size_t kSource = 40 * 9 + 17;
    constexpr std::size_t kUnits = 40 * 10;
    EncoderConfig config = mlp_config(2, 48000, 16);
    config.verify = true;
    const std::vector<std::int32_t> pcm = make_pcm(2, kSource, 16, 5);
    const Encoded encoded = encode_all(config, pcm);
    REQUIRE(encoded.units.size() == 10);
    CHECK(encoded.units.back().padding_samples == 23);
    std::vector<std::int32_t> expected = pcm;
    expected.resize(kUnits * 2, 0);
    CHECK(decode_all(encoded.units, 16, 2) == expected);
    const std::vector<std::byte>& last = encoded.units.back().bytes;
    REQUIRE(last.size() > 6);
    // The marker, 0xD234E and the count, would be the last four bytes before the check bytes.
    CHECK_FALSE(
        (last[last.size() - 6] == std::byte{0xD2} && last[last.size() - 5] == std::byte{0x34}));
}

TEST_CASE("an MLP major sync is the one FFmpeg's streams have", "[truehd][encoder][mlp]") {
    // The fields after the sync word of testdata/truehd/mlp_*.mlp and of FFmpeg 6.1.1's streams of
    // the other layouts and rates.
    struct Case {
        std::uint32_t assignment;
        int channels;
        std::uint32_t rate;
        int bits;
        std::uint32_t format_info;
        std::uint8_t substream_info;
        std::array<std::uint8_t, 8> bytes;
    };
    const std::array<Case, 15> cases{{
        {0x02, 1, 48000, 24, 0x2F0F0000, 0x05, {0x56, 0x01, 0, 0, 0x80, 0x80, 0, 0x1F}},
        {0x01, 2, 44100, 16, 0x0F8F0001, 0x05, {0x4C, 0x03, 0, 0, 0x80, 0x80, 0, 0x1B}},
        {0x01, 2, 96000, 24, 0x2F1F0001, 0x05, {0x76, 0x03, 0, 0, 0x80, 0x80, 0, 0x1B}},
        {0x01, 2, 192000, 24, 0x2F2F0001, 0x07, {0x96, 0x03, 0, 0, 0x80, 0x80, 0, 0x1B}},
        {0x81, 3, 48000, 16, 0x0F0F0002, 0x04, {0x54, 0x07, 0, 0, 0x80, 0x80, 0, 0x1F}},
        {0x09, 4, 48000, 16, 0x0F0F0003, 0x04, {0x54, 0x0F, 0, 0, 0x80, 0x80, 0, 0x19}},
        {0x05, 3, 48000, 24, 0x2F0F0004, 0x04, {0x56, 0x07, 0, 0, 0x80, 0x80, 0, 0x03}},
        {0x03, 3, 48000, 24, 0x2F0F0007, 0x04, {0x56, 0x07, 0, 0, 0x80, 0x80, 0, 0x1A}},
        {0x83, 4, 48000, 24, 0x2F0F0008, 0x04, {0x56, 0x0F, 0, 0, 0x80, 0x80, 0, 0x1F}},
        {0x0B, 5, 48000, 24, 0x2F0F0009, 0x04, {0x56, 0x1F, 0, 0, 0x80, 0x80, 0, 0x18}},
        {0x07, 4, 48000, 24, 0x2F0F000A, 0x04, {0x56, 0x0F, 0, 0, 0x80, 0x80, 0, 0x02}},
        {0x87, 5, 48000, 24, 0x2F0F000B, 0x04, {0x56, 0x1F, 0, 0, 0x80, 0x80, 0, 0x1F}},
        {0x0F, 6, 48000, 24, 0x2F0F000C, 0x04, {0x56, 0x3F, 0, 0, 0x80, 0x80, 0, 0x00}},
        {0x0F, 6, 88200, 16, 0x0F9F000C, 0x04, {0x6C, 0x3F, 0, 0, 0x80, 0x80, 0, 0x00}},
        {0x0F, 6, 176400, 24, 0x2FAF000C, 0x06, {0x8E, 0x3F, 0, 0, 0x80, 0x80, 0, 0x00}},
    }};
    for (const Case& c : cases) {
        CAPTURE(c.assignment, c.rate, c.bits);
        EncoderConfig config = mlp_config(c.channels, c.rate, c.bits);
        config.channel_assignment = c.assignment;
        config.peak_data_rate_bps = 9'600'000;
        config.allow_rate_violations = true;
        const MajorSync sync =
            first_major_sync(encode_all(config, make_pcm(c.channels, 40 * 20, c.bits, 3)));
        CHECK(sync.format_info == c.format_info);
        CHECK(sync.flags == 0x4000);
        CHECK(sync.substream_info == c.substream_info);
        CHECK(sync.channel_meaning_bytes == c.bytes);
        if (c.rate == 48000) {
            CHECK(sync.is_vbr);
            CHECK(sync.peak_data_rate == 3200);  // FFmpeg writes 3199
        }
    }
}

TEST_CASE("an MLP configuration the format has no place for is refused with a reason",
          "[truehd][encoder][mlp][config]") {
    REQUIRE(Encoder::refusal_reason(mlp_config(6, 48000, 24)).empty());
    const auto refused = [](auto change) {
        EncoderConfig config = mlp_config(6, 48000, 24);
        change(config);
        REQUIRE(!Encoder::create(config).has_value());
        REQUIRE(!Encoder::refusal_reason(config).empty());
    };
    refused([](EncoderConfig& c) { c.channels = 7; });
    refused([](EncoderConfig& c) { c.channels = 8; });
    refused([](EncoderConfig& c) { c.downmix = DownmixMode::kStandard; });
    refused([](EncoderConfig& c) { c.stereo_mode = 1; });
    refused([](EncoderConfig& c) { c.channel_meaning.twoch_dialogue_norm = 31; });
    refused([](EncoderConfig& c) {
        c.channels = 8;
        c.atmos.emplace().object_channels = 12;
    });
    refused([](EncoderConfig& c) {
        c.channels = 4;
        c.channel_assignment = 0x11;  // L R Lvh Rvh: App. D has no such arrangement
    });
}
