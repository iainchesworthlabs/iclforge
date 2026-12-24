#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "iclforge/base/crypto/sha256.hpp"
#include "iclforge/containers/iec61937/mat.hpp"
#include "truehd/truehd_stream.hpp"

// TrueHD MAT (libs/containers/ERRATA.md, entries M1 to M7). The layout is read off FFmpeg's `spdif`
// muxer, so the strongest check is its bytes: the digests below are SHA-256 of what FFmpeg 6.1.1
// wrote for each fixture (tools/checks/verify_truehd_containers.py compares live against whatever
// FFmpeg is installed). The rest is the layout stated independently of the packer, and the ways a
// burst can be wrong.

namespace {

namespace mat = iclforge::containers::iec61937;
using iclforge::containers::testing::load_truehd;
using iclforge::containers::testing::TruehdStream;

std::string fixture(const std::string& name) {
    return std::string(ICLFORGE_GOLDEN_TRUEHD_DIR) + "/" + name;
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

TruehdStream load(const std::string& name) {
    auto stream = load_truehd(fixture(name));
    REQUIRE(stream.has_value());
    return std::move(*stream);
}

std::vector<std::byte> wrap(const TruehdStream& stream) {
    const auto wrapped = mat::wrap_mat_stream(stream.units);
    REQUIRE(wrapped.has_value());
    return *wrapped;
}

// The burst in the order the layout is written in: the carrier's 16-bit words swapped back.
std::vector<std::byte> natural(std::span<const std::byte> burst) {
    std::vector<std::byte> out(burst.begin(), burst.end());
    for (std::size_t i = 0; i + 1 < out.size(); i += 2) {
        std::swap(out[i], out[i + 1]);
    }
    return out;
}

// An access unit of `size` bytes with `timing` as its input_timing, filled with `fill`; with a
// major sync's first six bytes, for 48 kHz, when `sync`.
std::vector<std::byte> unit_of(std::size_t size, std::uint16_t timing, std::uint8_t fill,
                               bool sync = false) {
    std::vector<std::byte> out(size, static_cast<std::byte>(fill));
    out[0] = static_cast<std::byte>(0xA0U | (size / 2) >> 8U);
    out[1] = static_cast<std::byte>((size / 2) & 0xFFU);
    out[2] = static_cast<std::byte>(timing >> 8U);
    out[3] = static_cast<std::byte>(timing & 0xFFU);
    if (sync) {
        constexpr std::array<int, 6> kSync{0xF8, 0x72, 0x6F, 0xBA, 0x00, 0x00};
        for (std::size_t i = 0; i < kSync.size(); ++i) {
            out[4 + i] = static_cast<std::byte>(kSync[i]);
        }
    }
    return out;
}

std::vector<std::byte> make(std::initializer_list<int> values) {
    std::vector<std::byte> out;
    for (const int v : values) {
        out.push_back(static_cast<std::byte>(v));
    }
    return out;
}

}  // namespace

TEST_CASE("MAT frames equal the bursts of FFmpeg's spdif muxer", "[truehd][mat][ffmpeg]") {
    struct Case {
        const char* file;
        std::size_t whole_frames;  // what FFmpeg wrote: it drops a last frame that is not full
        const char* sha256;
    };
    const Case cases[] = {
        {"truehd_st48_s24.thd", 12,
         "c20a5ff99de7d4a4484c3de7e6dbe0dd35084bc08510077583935cde26ccd891"},
        {"truehd_m51_s24.thd", 12,
         "1ada58264dd8f15cf2b7c72c26e4982994285985d78f7964058c574092eb2f5d"},
        {"truehd_st96_s24.thd", 12,
         "4c1a8080759a4aacc4e92d218a0abe1927d0fb6db269ff1958177690e71fc0e5"},
        {"truehd_st44_s24.thd", 11,
         "f3427a6df4c6978a9b7ae154d007649e9414b8d4ab6f4ef5fb91e102b8bbcec4"},
        {"truehd_st192_s24.thd", 12,
         "c44757dce20038c45b2b8c65e36c6d78306380142d11cde10800df48fc268399"},
        {"truehd_mono48_s24.thd", 12,
         "76a81c83a3be456482e87ae87874c82ef36ec3bf13506d3e980457dd2677f82b"},
        // The others have a unit every 40, 80 or 160 samples. This one's units are 2 to 248 samples
        // apart and up to 2,904 bytes long, which is what a stream near its peak rate looks like.
        {"uneven/truehd_m51_s24_192k_uneven.thd", 5,
         "faa4870e16b569569bfd8deace1592ba11fc83ce0a4343cc7b0c310c943fd228"},
        // Two units 2,974 samples apart, 1.5 bursts, as FFmpeg 9.1 places them (6.1.1 does not).
        {"timing-gap/truehd_m51_s24_192k_gap.thd", 6,
         "1fd4e0b31531b69281256ebc56a72c81a9dea65d9a27f4edae54e45253ab62b7"},
    };
    for (const Case& c : cases) {
        SECTION(c.file) {
            const TruehdStream stream = load(c.file);
            const std::vector<std::byte> carrier = wrap(stream);
            REQUIRE(carrier.size() % mat::kMatBurstBytes == 0);
            REQUIRE(carrier.size() / mat::kMatBurstBytes >= c.whole_frames);
            const std::span<const std::byte> whole{carrier.data(),
                                                   c.whole_frames * mat::kMatBurstBytes};
            CHECK(hex(iclforge::base::crypto::sha256(whole)) == c.sha256);
        }
    }
}

TEST_CASE("a MAT burst has the layout ERRATA M1 to M6 record", "[truehd][mat]") {
    const TruehdStream stream = load("truehd_m51_s24.thd");
    const std::vector<std::byte> carrier = wrap(stream);
    REQUIRE(carrier.size() >= mat::kMatBurstBytes);
    // Pa Pb Pc Pd as 16-bit little-endian words: F872 4E1F 0016 EFF0.
    CHECK(std::equal(carrier.begin(), carrier.begin() + 8,
                     make({0x72, 0xF8, 0x1F, 0x4E, 0x16, 0x00, 0xF0, 0xEF}).begin()));

    const std::vector<std::byte> burst = natural({carrier.data(), mat::kMatBurstBytes});
    const std::span<const std::byte> payload{burst.data() + 8, mat::kMatPayloadBytes};
    CHECK(std::equal(payload.begin(), payload.begin() + 20,
                     make({0x07, 0x9E, 0x00, 0x03, 0x84, 0x01, 0x01, 0x01, 0x80, 0x00,
                           0x56, 0xA5, 0x3B, 0xF4, 0x81, 0x83, 0x49, 0x80, 0x77, 0xE0})
                         .begin()));
    CHECK(std::equal(
        payload.begin() + 30708, payload.begin() + 30720,
        make({0xC3, 0xC1, 0x42, 0x49, 0x3B, 0xFA, 0x82, 0x83, 0x49, 0x80, 0x77, 0xE0}).begin()));
    CHECK(std::equal(
        payload.begin() + 61408, payload.begin() + 61424,
        make({0xC3, 0xC2, 0xC0, 0xC4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x97, 0x11}).begin()));
    // The 8 bytes Pd does not count.
    CHECK(std::all_of(payload.begin() + 61424, payload.end(),
                      [](std::byte b) { return b == std::byte{0}; }));

    // In a stream of even timing access unit 0 opens at 20 and access unit k at 2560 * k, whole and
    // followed by zeros up to the next unit or code word.
    for (std::size_t k = 0; k < mat::kMatAccessUnitsPerFrame; ++k) {
        const std::size_t at = k == 0 ? 20 : 2560 * k;
        const auto& unit = stream.units[k];
        INFO("access unit " << k);
        REQUIRE(std::equal(unit.begin(), unit.end(),
                           payload.begin() + static_cast<std::ptrdiff_t>(at)));
        const std::size_t limit = k == 11 ? 30708 : k == 23 ? 61408 : 2560 * (k + 1);
        CHECK(std::all_of(payload.begin() + static_cast<std::ptrdiff_t>(at + unit.size()),
                          payload.begin() + static_cast<std::ptrdiff_t>(limit),
                          [](std::byte b) { return b == std::byte{0}; }));
    }
}

TEST_CASE("MAT unwraps to the access units it was given, in either word order", "[truehd][mat]") {
    const TruehdStream stream = load("truehd_st96_s24.thd");
    const std::vector<std::byte> carrier = wrap(stream);

    const auto units = mat::unwrap_mat_stream(carrier);
    REQUIRE(units.has_value());
    REQUIRE(units->size() == stream.units.size());
    for (std::size_t i = 0; i < units->size(); ++i) {
        CHECK(std::equal((*units)[i].begin(), (*units)[i].end(), stream.units[i].begin(),
                         stream.units[i].end()));
    }

    // The same bursts with every 16-bit word swapped, the big-endian carrier.
    const std::vector<std::byte> big_endian = natural(carrier);
    const auto swapped = mat::unwrap_mat_stream(big_endian);
    REQUIRE(swapped.has_value());
    CHECK(*swapped == *units);
}

TEST_CASE("MAT places an access unit by its input_timing", "[truehd][mat]") {
    // At 48 kHz a unit lasts 40 samples and 2,560 bytes of carrier, so a sample is 64 bytes. The
    // places are payload offsets counted from the first burst's, 61,440 to a burst, worked out by
    // hand from the timing.
    const struct {
        std::vector<std::byte> unit;
        std::size_t at;
    } kUnits[] = {
        {unit_of(1000, 100, 0x11, true), 20},  // the first: after the start code
        {unit_of(3000, 140, 0x22), 2560},      // + 40 samples, and longer than 2,560 bytes
        {unit_of(1000, 187, 0x33), 5568},      // + 47
        {unit_of(1000, 580, 0x44), 30720},     // + 393: 30,720, just after the middle code
        {unit_of(1000, 1055, 0x55), 61120},    // + 475: 288 bytes in this burst, 712 in the next
        {unit_of(1000, 1070, 0x66), 62172},  // + 15 is 62,080, where the last still is: follows it
        {unit_of(1000, 7, 0x77), 64732},     // the timing starts again: 2,560 on
    };
    std::vector<std::span<const std::byte>> units;
    for (const auto& one : kUnits) {
        units.emplace_back(one.unit);
    }
    const auto carrier = mat::wrap_mat_stream(units);
    REQUIRE(carrier.has_value());
    REQUIRE(carrier->size() == 2 * mat::kMatBurstBytes);
    const std::vector<std::byte> stream = natural(*carrier);

    std::vector<std::byte> expected(stream.size());
    const auto put = [&expected](std::size_t payload_at, std::span<const std::byte> bytes) {
        std::copy(bytes.begin(), bytes.end(),
                  expected.begin() + static_cast<std::ptrdiff_t>(payload_at + 8));
    };
    for (std::size_t burst = 0; burst < 2; ++burst) {
        const std::size_t base = burst * mat::kMatBurstBytes;
        std::copy_n(stream.begin(), 8, expected.begin() + static_cast<std::ptrdiff_t>(base));
        put(base, make({0x07, 0x9E, 0x00, 0x03, 0x84, 0x01, 0x01, 0x01, 0x80, 0x00,
                        0x56, 0xA5, 0x3B, 0xF4, 0x81, 0x83, 0x49, 0x80, 0x77, 0xE0}));
        put(base + 30708,
            make({0xC3, 0xC1, 0x42, 0x49, 0x3B, 0xFA, 0x82, 0x83, 0x49, 0x80, 0x77, 0xE0}));
        put(base + 61408, make({0xC3, 0xC2, 0xC0, 0xC4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x97, 0x11}));
    }
    for (const auto& one : kUnits) {
        const std::span<const std::byte> bytes{one.unit};
        if (one.at < 61408 && one.at + bytes.size() > 61408) {
            const std::size_t here = 61408 - one.at;
            put(one.at, bytes.first(here));
            put(61440 + 20, bytes.subspan(here));
        } else {
            put(one.at, bytes);
        }
    }
    CHECK(stream == expected);

    const auto back = mat::unwrap_mat_stream(*carrier);
    REQUIRE(back.has_value());
    REQUIRE(back->size() == std::size(kUnits));
    for (std::size_t i = 0; i < back->size(); ++i) {
        CHECK((*back)[i] == kUnits[i].unit);
    }
}

TEST_CASE("the MAT packer returns a burst when a unit reaches its end", "[truehd][mat]") {
    mat::MatPacker packer;
    std::uint16_t timing = 0;
    for (int i = 0; i < 24; ++i) {
        const auto burst = packer.push(unit_of(100, timing, 0x11, i == 0));
        REQUIRE(burst.has_value());
        CHECK(burst->empty());
        timing = static_cast<std::uint16_t>(timing + 40);
    }
    CHECK(packer.pending() == 24);
    // The 25th starts in the next burst.
    auto burst = packer.push(unit_of(100, timing, 0x22));
    REQUIRE(burst.has_value());
    CHECK(burst->size() == 1);
    CHECK(packer.pending() == 1);
    // One that crosses into the burst after is held there, and in the one it completes.
    burst = packer.push(unit_of(4000, static_cast<std::uint16_t>(timing + 470), 0x33));
    REQUIRE(burst.has_value());
    CHECK(burst->empty());
    burst = packer.push(unit_of(4000, static_cast<std::uint16_t>(timing + 930), 0x44));
    REQUIRE(burst.has_value());
    REQUIRE(burst->size() == 1);
    CHECK(burst->front().size() == mat::kMatBurstBytes);
    CHECK(packer.pending() == 1);
    CHECK(packer.flush().has_value());
    CHECK(packer.pending() == 0);
}

TEST_CASE("the MAT packer keeps a gap in the timing of up to 75 ms", "[truehd][mat]") {
    // A unit that a low peak rate takes long to send starts early, and the one after it may start
    // 75 ms later (TH spec §18.1): 3,600 samples at 48 kHz, 90 units, 3.75 bursts.
    struct Case {
        int step;               // samples from the start of the first unit to that of the second
        std::size_t completed;  // bursts the second completes
        std::size_t at;         // where it starts in the burst after them: 8 + 64 bytes a sample
    };
    for (const Case& c :
         {Case{480, 0, 30728}, Case{481, 0, 30792}, Case{1000, 1, 2568}, Case{3600, 3, 46088}}) {
        CAPTURE(c.step);
        mat::MatPacker packer;
        const std::uint16_t first = 65000;  // the field wraps between the two
        REQUIRE(packer.push(unit_of(100, first, 0x11, true)).has_value());
        const auto second = unit_of(100, static_cast<std::uint16_t>(first + c.step), 0x22);
        const auto done = packer.push(second);
        REQUIRE(done.has_value());
        CHECK(done->size() == c.completed);
        CHECK(packer.pending() == (c.completed == 0 ? 2U : 1U));
        const auto last = packer.flush();
        REQUIRE(last.has_value());
        const std::vector<std::byte> bytes = natural(*last);
        const auto found = std::search(bytes.begin(), bytes.end(), second.begin(), second.end());
        REQUIRE(found != bytes.end());
        CHECK(static_cast<std::size_t>(found - bytes.begin()) == c.at);

        std::vector<std::byte> carrier;
        for (const auto& burst : *done) {
            carrier.insert(carrier.end(), burst.begin(), burst.end());
        }
        carrier.insert(carrier.end(), last->begin(), last->end());
        const auto units = mat::unwrap_mat_stream(carrier);
        REQUIRE(units.has_value());
        REQUIRE(units->size() == 2);
        CHECK(units->back() == second);
    }

    // A step that no stream has is a join: the unit follows one unit's time after the last.
    mat::MatPacker packer;
    REQUIRE(packer.push(unit_of(100, 0, 0x11, true)).has_value());
    const auto joined = packer.push(unit_of(100, 3601, 0x22));
    REQUIRE(joined.has_value());
    CHECK(joined->empty());
    CHECK(packer.pending() == 2);
}

TEST_CASE("a MAT carrier that starts part-way through a stream reads from the next major sync",
          "[truehd][mat]") {
    const TruehdStream stream = load("uneven/truehd_m51_s24_192k_uneven.thd");
    const std::vector<std::byte> carrier = wrap(stream);
    const std::size_t bursts = carrier.size() / mat::kMatBurstBytes;
    REQUIRE(bursts >= 5);
    for (std::size_t first = 1; first + 1 < bursts; ++first) {
        INFO("from burst " << first);
        const auto units = mat::unwrap_mat_stream(
            std::span<const std::byte>{carrier}.subspan(first * mat::kMatBurstBytes));
        REQUIRE(units.has_value());
        REQUIRE_FALSE(units->empty());
        REQUIRE(units->size() < stream.units.size());
        // They are the last units of the stream, whole and in order.
        const std::size_t skipped = stream.units.size() - units->size();
        for (std::size_t i = 0; i < units->size(); ++i) {
            const auto& expect = stream.units[skipped + i];
            CHECK(std::equal((*units)[i].begin(), (*units)[i].end(), expect.begin(), expect.end()));
        }
        CHECK(stream.major[skipped]);
    }
}

TEST_CASE("a last MAT frame that is not full is padded, and its empty part reads as nothing",
          "[truehd][mat]") {
    const TruehdStream stream =
        load("truehd_st48_s24.thd");  // 300 access units: 12 frames and 12 over
    mat::MatPacker packer;
    std::size_t bursts = 0;
    for (const auto& unit : stream.units) {
        const auto burst = packer.push(unit);
        REQUIRE(burst.has_value());
        bursts += burst->size();
    }
    CHECK(bursts == 12);
    CHECK(packer.pending() == 12);
    const auto last = packer.flush();
    REQUIRE(last.has_value());
    CHECK(last->size() == mat::kMatBurstBytes);
    CHECK(packer.pending() == 0);
    CHECK_FALSE(packer.flush().has_value());

    const auto units = mat::unwrap_mat_stream(*last);
    REQUIRE(units.has_value());
    CHECK(units->size() == 12);
}

TEST_CASE("the MAT packer refuses what is not an access unit", "[truehd][mat]") {
    mat::MatPacker packer;
    CHECK(packer.push(make({0x12, 0x34})).error() == mat::MatError::kNotAnAccessUnit);
    // Four bytes whose length field (0x004 words) says eight. (0x002 words is four bytes, a unit
    // the packer takes: push() then holds a value, and .error() of that is undefined.)
    CHECK(packer.push(make({0x00, 0x04, 0, 0})).error() == mat::MatError::kNotAnAccessUnit);
    CHECK(packer.pending() == 0);
    // The longest the length field states, 4,095 words, is carried.
    const std::vector<std::byte> longest = unit_of(8190, 0, 0x11, true);
    CHECK(packer.push(longest).has_value());
    const auto burst = packer.flush();
    REQUIRE(burst.has_value());
    const auto units = mat::unwrap_mat_stream(*burst);
    REQUIRE(units.has_value());
    CHECK(*units == std::vector<std::vector<std::byte>>{longest});
}

TEST_CASE("a damaged MAT carrier is refused, not misread", "[truehd][mat]") {
    const TruehdStream stream = load("truehd_st48_s24.thd");
    const std::vector<std::byte> carrier = wrap(stream);

    SECTION("a carrier that does not open with a preamble") {
        std::vector<std::byte> bad = carrier;
        bad[0] = std::byte{0};
        CHECK(mat::unwrap_mat_stream(bad).error() == mat::MatError::kNoSync);
    }
    SECTION("a burst cut short") {
        const std::span<const std::byte> cut{carrier.data(), mat::kMatBurstBytes - 2};
        CHECK(mat::unwrap_mat_stream(cut).error() == mat::MatError::kTruncatedBurst);
    }
    SECTION("another data type") {
        std::vector<std::byte> bad = carrier;
        bad[4] = std::byte{0x15};  // Pc low byte: E-AC-3's data type
        CHECK(mat::unwrap_mat_stream(bad).error() == mat::MatError::kNotMat);
    }
    SECTION("each code word is checked") {
        for (const std::size_t at :
             {std::size_t{8 + 5}, std::size_t{8 + 30708 + 3}, std::size_t{8 + 61408 + 1}}) {
            std::vector<std::byte> bad = carrier;
            // Flip a byte; the carrier is in swapped word order, so index the byte whose partner
            // stays put.
            bad[at ^ 1U] ^= std::byte{0x40};
            INFO("code byte at payload offset " << at - 8);
            CHECK(mat::unwrap_mat_stream(bad).error() == mat::MatError::kBadCode);
        }
    }
    SECTION("a length no access unit has") {
        // Access unit 1 opens at payload offset 2560 (burst offset 2568): a check nibble and a
        // length of one word.
        std::vector<std::byte> bad = natural({carrier.data(), mat::kMatBurstBytes});
        bad[2568] = std::byte{0x20};
        bad[2569] = std::byte{0x01};
        bad = natural(bad);
        CHECK(mat::unwrap_mat_stream(bad).error() == mat::MatError::kBadAccessUnit);
    }
}
