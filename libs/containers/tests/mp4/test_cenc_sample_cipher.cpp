#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>

#include "cenc/plausible.hpp"
#include "cenc/sample_cipher.hpp"
#include "encrypted_files.hpp"

// The readings of Common Encryption that no committed file shows, and the subsample map's bounds
// (libs/containers/src/cenc/sample_cipher.hpp). The files are in test_mp4_protected.cpp.

namespace {

using namespace iclforge::containers::encrypted_files;
namespace cenc = iclforge::containers::detail::cenc;
using iclforge::base::crypto::Aes128;
using iclforge::base::crypto::AesBlock;

constexpr std::size_t kSampleBytes = 200;

Aes128 test_key() {
    AesBlock key{};
    for (std::size_t i = 0; i < key.size(); ++i) {
        key[i] = static_cast<std::byte>(0x11 * i);
    }
    return Aes128{key};
}

Bytes test_sample() {
    Bytes sample(kSampleBytes);
    for (std::size_t i = 0; i < sample.size(); ++i) {
        sample[i] = static_cast<std::byte>(7 * i + 3);
    }
    return sample;
}

struct Entry {
    unsigned clear;
    unsigned encrypted;
};

// A subsample map as `senc` has it: 16 bits of clear length and 32 bits of protected length.
Bytes map_of(std::initializer_list<Entry> entries) {
    Bytes map;
    for (const Entry& entry : entries) {
        for (const unsigned shift : {8U, 0U}) {
            map.push_back(static_cast<std::byte>(entry.clear >> shift));
        }
        for (const unsigned shift : {24U, 16U, 8U, 0U}) {
            map.push_back(static_cast<std::byte>(entry.encrypted >> shift));
        }
    }
    return map;
}

}  // namespace

TEST_CASE("a pattern does not apply to a sample with no subsample map", "[mp4][protected][keys]") {
    const Aes128 key = test_key();
    const AesBlock iv{std::byte{1}, std::byte{2}, std::byte{3}};
    for (const cenc::Scheme scheme : {cenc::Scheme::kCens, cenc::Scheme::kCbcs}) {
        Bytes with_pattern = test_sample();
        Bytes without = test_sample();
        REQUIRE(cenc::decrypt_sample(scheme, key, iv, {.crypt = 1, .skip = 9}, {}, with_pattern));
        REQUIRE(cenc::decrypt_sample(scheme, key, iv, {}, {}, without));
        CHECK(with_pattern == without);
        CHECK(with_pattern != test_sample());

        // With a map of one range that is the whole sample, it does.
        Bytes mapped = test_sample();
        REQUIRE(cenc::decrypt_sample(scheme, key, iv, {.crypt = 1, .skip = 9},
                                     map_of({{0, kSampleBytes}}), mapped));
        CHECK(mapped != without);
        CHECK(mapped[16] == test_sample()[16]);
    }
}

TEST_CASE("a subsample map that goes past the end of its sample is refused",
          "[mp4][protected][keys]") {
    const Aes128 key = test_key();
    const auto takes = [&key](const Bytes& map) {
        Bytes sample = test_sample();
        const bool taken = cenc::decrypt_sample(cenc::Scheme::kCenc, key, {}, {}, map, sample);
        CHECK((taken || sample == test_sample()));  // refused before anything was changed
        return taken;
    };
    CHECK(takes(map_of({{40, 60}, {40, 60}})));
    CHECK_FALSE(takes(map_of({{40, 60}, {40, 61}})));
    CHECK_FALSE(takes(map_of({{40, 60}, {101, 0}})));
    CHECK_FALSE(takes(map_of({{0, 0xFFFFFFFFU}})));
    CHECK_FALSE(takes(map_of({{1, 0xFFFFFFFFU}, {0, 0}})));
    CHECK(takes(map_of({{200, 0}})));
}

TEST_CASE("the start of an AC-4 frame is compared with its dac4 box", "[mp4][protected][keys]") {
    using iclforge::containers::detail::agrees_with_dac4;
    const auto bytes = [](std::initializer_list<unsigned> values) {
        Bytes out;
        for (const unsigned value : values) {
            out.push_back(static_cast<std::byte>(value));
        }
        return out;
    };
    // ac4_dsi_version 1, bitstream_version 2, fs_index 1 (48 kHz), frame_rate_index 13.
    const Bytes box = bytes({0b0010'0000, 0b1011'1010, 0});
    // bitstream_version 2, sequence_counter 5, b_wait_frames 0, then the two fields.
    CHECK(agrees_with_dac4(bytes({0b1000'0000, 0b0101'0111, 0b0100'0000}), box));
    // b_wait_frames 1 with wait_frames 0, and with wait_frames 2 and the 2 bits after it.
    CHECK(agrees_with_dac4(bytes({0b1000'0000, 0b0101'1000, 0b1110'1000}), box));
    CHECK(agrees_with_dac4(bytes({0b1000'0000, 0b0101'1010, 0b0011'1010}), box));
    // Another version, sampling frequency and frame rate.
    CHECK_FALSE(agrees_with_dac4(bytes({0b0000'0000, 0b0101'0111, 0b0100'0000}), box));
    CHECK_FALSE(agrees_with_dac4(bytes({0b1000'0000, 0b0101'0011, 0b0100'0000}), box));
    CHECK_FALSE(agrees_with_dac4(bytes({0b1000'0000, 0b0101'0111, 0b0000'0000}), box));
    // Nothing to compare: a short frame, and a later version of the box.
    CHECK(agrees_with_dac4(bytes({0, 0}), box));
    CHECK(agrees_with_dac4(bytes({0, 0, 0}), bytes({0b0100'0000, 0b1011'1010, 0})));
}
