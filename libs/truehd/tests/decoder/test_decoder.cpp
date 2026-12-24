#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "iclforge/base/bitwriter.hpp"
#include "iclforge/truehd/core/crc.hpp"
#include "iclforge/truehd/core/syntax.hpp"
#include "iclforge/truehd/decoder/decoder.hpp"
#include "iclforge/truehd/io/access_unit.hpp"
#include "iclforge/truehd/io/elementary.hpp"
#include "iclforge/truehd/io/major_sync.hpp"
#include "support/stream_builder.hpp"

using namespace iclforge::truehd;
using namespace iclforge::truehd::testing;

namespace {

void check_built_samples(const DecodedAccessUnit& unit) {
    REQUIRE(unit.channels == 2);
    REQUIRE(unit.samples == kBuiltBlockSize);
    REQUIRE(unit.pcm.size() == static_cast<std::size_t>(2 * kBuiltBlockSize));
    for (int i = 0; i < unit.samples; ++i) {
        for (int ch = 0; ch < 2; ++ch) {
            CHECK(unit.pcm[static_cast<std::size_t>(i * 2 + ch)] == expected_sample(ch, i));
        }
    }
}

}  // namespace

TEST_CASE("the decoder gives back the samples of a built stream", "[truehd][decoder]") {
    Decoder decoder;
    auto first = decoder.decode(stereo_unit(true));
    REQUIRE(first.has_value());
    REQUIRE(first->has_value());
    CHECK((*first)->sample_rate == 48000);
    CHECK((*first)->restarted);
    CHECK((*first)->substream == 0);
    check_built_samples(**first);
    REQUIRE((*first)->layout.size() == 2);
    CHECK((*first)->layout[0] == Channel::kL);
    CHECK((*first)->layout[1] == Channel::kR);

    // A unit that carries no header keeps the parameters of the one before.
    for (int n = 0; n < 3; ++n) {
        auto next = decoder.decode(stereo_unit(false));
        REQUIRE(next.has_value());
        REQUIRE(next->has_value());
        CHECK_FALSE((*next)->restarted);
        check_built_samples(**next);
    }
    CHECK(decoder.counters().units == 4);
    CHECK(decoder.counters().units_decoded == 4);
    CHECK(decoder.counters().restarts == 1);
    REQUIRE(decoder.major_sync().has_value());
    CHECK(decoder.major_sync()->num_substreams == 1);
}

TEST_CASE("a second substream with no channel of its own gives a mono presentation",
          "[truehd][decoder]") {
    // As a mono stream from a Dolby encoder is written (FATE's truehd/ticket-1726-monocut.thd,
    // ERRATA.md entry 102): substream 0 codes two channels, and substream 1 codes none and has one
    // matrix channel, its restart header's min_chan 2, max_chan 1 and max_matrix_chan 0.
    iclforge::BitWriter writer;
    writer.put(1, 1);  // block_header_exists
    writer.put(1, 1);  // restart_header_exists
    RestartHeader header;
    header.sync = kRestartSyncNoise;
    header.min_chan = 2;
    header.max_chan = 1;
    header.max_matrix_chan = 0;
    header.ch_assign[0] = 0;
    write_restart_header(writer, header);
    BlockContext context;
    context.min_chan = 2;
    context.max_chan = 1;
    context.max_matrix_chan = 0;
    context.noise_type = true;
    BlockHeaderSpec block;
    block.block_size = kBuiltBlockSize;
    write_block_header(writer, context, block);
    writer.put(1, 1);  // last_block_in_segment
    std::vector<std::byte> second = writer.take();
    if (second.size() % 2 != 0) {
        second.push_back(std::byte{0});
    }
    const std::uint8_t parity = substream_parity(second);
    const std::uint8_t crc = substream_crc(second);
    second.push_back(static_cast<std::byte>(parity));
    second.push_back(static_cast<std::byte>(crc));

    const std::vector<std::byte> first = stereo_segment(true);
    std::array<SubstreamEntry, 2> entries{};
    entries[0].crc_present = true;
    entries[0].end_ptr = static_cast<std::uint16_t>(first.size() / 2);
    entries[1].crc_present = true;
    entries[1].end_ptr = static_cast<std::uint16_t>((first.size() + second.size()) / 2);
    MajorSync major_sync = stereo_major_sync();
    major_sync.num_substreams = 2;
    const std::size_t prefix_bytes = 4 + kMajorSyncBaseBytes + 4;
    auto unit = write_access_unit_prefix(major_sync, entries, 0,
                                         prefix_bytes + first.size() + second.size());
    REQUIRE(unit.has_value());
    unit->insert(unit->end(), first.begin(), first.end());
    unit->insert(unit->end(), second.begin(), second.end());

    Decoder decoder;
    const auto decoded = decoder.decode(*unit);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->has_value());
    CHECK((*decoded)->substream == 1);
    REQUIRE((*decoded)->channels == 1);
    REQUIRE((*decoded)->samples == kBuiltBlockSize);
    for (int i = 0; i < kBuiltBlockSize; ++i) {
        CHECK((*decoded)->pcm[static_cast<std::size_t>(i)] == expected_sample(0, i));
    }
}

TEST_CASE("a unit before the first major sync gives nothing and no error", "[truehd][decoder]") {
    Decoder decoder;
    auto waiting = decoder.decode(stereo_unit(false));
    REQUIRE(waiting.has_value());
    CHECK_FALSE(waiting->has_value());
    CHECK(decoder.counters().units_waiting == 1);

    // After the major sync it decodes; reset() forgets the stream again.
    auto started = decoder.decode(stereo_unit(true));
    REQUIRE(started.has_value());
    CHECK(started->has_value());
    decoder.reset();
    auto again = decoder.decode(stereo_unit(false));
    REQUIRE(again.has_value());
    CHECK_FALSE(again->has_value());
}

TEST_CASE("reset() keeps the decoder's buffers and forgets everything else", "[truehd][decoder]") {
    Decoder decoder;
    auto first = decoder.decode(stereo_unit(true));
    REQUIRE(first.has_value());
    REQUIRE(first->has_value());
    const std::int32_t* const buffer = (*first)->pcm.data();
    const std::vector<std::int32_t> samples((*first)->pcm.begin(), (*first)->pcm.end());

    decoder.reset();
    CHECK(decoder.counters().units == 0);
    CHECK_FALSE(decoder.major_sync().has_value());

    // The same unit decodes to the same samples, in the same memory: nothing was allocated.
    auto again = decoder.decode(stereo_unit(true));
    REQUIRE(again.has_value());
    REQUIRE(again->has_value());
    CHECK((*again)->pcm.data() == buffer);
    CHECK(std::vector<std::int32_t>((*again)->pcm.begin(), (*again)->pcm.end()) == samples);
    CHECK(decoder.counters().units == 1);
    CHECK(decoder.counters().restarts == 1);
}

TEST_CASE("strict decoding refuses a corrupt substream, lenient counts it", "[truehd][decoder]") {
    std::vector<std::byte> bad = stereo_unit(true);
    bad[bad.size() - 5] ^= std::byte{0x01};  // a payload bit: the parity and the CRC no longer fit

    Decoder strict;
    auto refused = strict.decode(bad);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().kind == ErrorKind::kBadParity);

    DecoderConfig config;
    config.strictness = Strictness::kLenient;
    Decoder lenient(config);
    auto counted = lenient.decode(bad);
    REQUIRE(counted.has_value());
    CHECK(counted->has_value());
    CHECK(lenient.counters().check_failures == 2);  // the parity byte and the CRC byte
}

TEST_CASE("a failed substream waits for its next restart header", "[truehd][decoder]") {
    Decoder decoder;
    REQUIRE(decoder.decode(stereo_unit(true)).has_value());
    std::vector<std::byte> bad = stereo_unit(false);
    bad[bad.size() - 1] ^= std::byte{0x40};
    CHECK_FALSE(decoder.decode(bad).has_value());
    auto waiting = decoder.decode(stereo_unit(false));
    REQUIRE(waiting.has_value());
    CHECK_FALSE(waiting->has_value());
    auto restarted = decoder.decode(stereo_unit(true));
    REQUIRE(restarted.has_value());
    CHECK(restarted->has_value());
}

TEST_CASE("the restart header's lossless check is that of the interval before it",
          "[truehd][decoder]") {
    // The built restart headers carry lossless_check 0, which is not the fold of the samples before
    // them.
    Decoder decoder;
    REQUIRE(decoder.decode(stereo_unit(true)).has_value());
    auto second = decoder.decode(stereo_unit(true));
    REQUIRE_FALSE(second.has_value());
    CHECK(second.error().kind == ErrorKind::kBadLosslessCheck);
    CHECK(decoder.counters().lossless_check_failures == 1);

    DecoderConfig config;
    config.strictness = Strictness::kLenient;
    Decoder lenient(config);
    REQUIRE(lenient.decode(stereo_unit(true)).has_value());
    auto passed = lenient.decode(stereo_unit(true));
    REQUIRE(passed.has_value());
    CHECK(passed->has_value());
    CHECK(lenient.counters().lossless_check_failures == 1);
}

TEST_CASE("a whole built stream decodes through the elementary reader", "[truehd][decoder]") {
    std::vector<std::byte> stream;
    for (int n = 0; n < 8; ++n) {
        const std::vector<std::byte> unit = stereo_unit(n == 0);
        stream.insert(stream.end(), unit.begin(), unit.end());
    }
    ElementaryReader reader(stream);
    Decoder decoder;
    int decoded = 0;
    while (const auto unit = reader.next()) {
        auto result = decoder.decode(*unit);
        REQUIRE(result.has_value());
        REQUIRE(result->has_value());
        ++decoded;
    }
    CHECK(decoded == 8);
}

TEST_CASE("restart sync 0x31EB decodes, with LSB bypass as with 0x31EA", "[truehd][decoder]") {
    // FFmpeg's streams of more than 6 channels use 0x31EB without any noise (ERRATA entry 32): the
    // matrices of such a restart have no noise coefficients, so nothing draws on the generator.
    // LSB bypass is one explicit bit per sample from the block data and has nothing to do with the
    // noise generators (TH spec §10.2.1, §17.5): the same bits decode to the same samples under
    // either sync. The generators themselves are held by the hand-built streams
    // hb_noise_generator_0 and hb_noise_generator_1 and test_handbuilt.cpp.
    Decoder decoder;
    auto plain = decoder.decode(stereo_unit(true, 0, kRestartSyncNoise));
    REQUIRE(plain.has_value());
    REQUIRE(plain->has_value());
    check_built_samples(**plain);

    Decoder bypassing;
    auto noise_type = bypassing.decode(stereo_unit(true, 0, kRestartSyncNoise, true));
    if (!noise_type) {
        UNSCOPED_INFO(std::string(noise_type.error().detail));
    }
    REQUIRE(noise_type.has_value());
    REQUIRE(noise_type->has_value());
    CHECK(bypassing.counters().lsb_bypass_matrices == 1);
    Decoder standard;
    auto reference = standard.decode(stereo_unit(true, 0, kRestartSyncStandard, true));
    REQUIRE(reference.has_value());
    REQUIRE(reference->has_value());
    REQUIRE((*noise_type)->pcm.size() == (*reference)->pcm.size());
    for (std::size_t i = 0; i < (*reference)->pcm.size(); ++i) {
        CHECK((*noise_type)->pcm[i] == (*reference)->pcm[i]);
    }
    // The matrix passes channel 0 through (coefficient 1 at frac_bits 0, no step): its output is
    // the channel's own value and the stream's explicit bit, added at the bottom (TH spec §10.2.1).
    for (int i = 0; i < kBuiltBlockSize; ++i) {
        CHECK((*noise_type)->pcm[static_cast<std::size_t>(2 * i)] ==
              expected_sample(0, i) +
                  static_cast<std::int32_t>(kBuiltBypassBit[static_cast<std::size_t>(i)]));
        CHECK((*noise_type)->pcm[static_cast<std::size_t>(2 * i + 1)] == expected_sample(1, i));
    }
}

TEST_CASE("the sixteen-channel restart sync decodes like the others", "[truehd][decoder]") {
    Decoder decoder;
    auto atmos = decoder.decode(stereo_unit(true, 0, kRestartSyncAtmos));
    REQUIRE(atmos.has_value());
    REQUIRE(atmos->has_value());
    check_built_samples(**atmos);
}
