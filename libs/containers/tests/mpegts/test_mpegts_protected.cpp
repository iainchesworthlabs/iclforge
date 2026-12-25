#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "encrypted_files.hpp"
#include "iclforge/containers/mpegts/mpegts.hpp"
#include "iclforge/containers/mpegts/reader.hpp"
#include "mpegts/cissa.hpp"

// Protected transport streams, read with their keys: HLS SAMPLE-AES, in files that Shaka Packager
// made, and DVB-CISSA (ETSI TS 103 127), against the vectors of its Annex B.

namespace {

using namespace iclforge::containers::encrypted_files;
namespace mpegts = iclforge::containers::mpegts;
using mpegts::DemuxError;

struct Outcome {
    Bytes audio;
    std::optional<DemuxError> error;
    mpegts::ReadStream stream;
};

void append(Bytes& out, std::span<const std::byte> in) { out.insert(out.end(), in.begin(), in.end()); }

Outcome read_whole(std::span<const std::byte> file, const Keys& keys) {
    Outcome out;
    const auto read = mpegts::demux(file, {.keys = keys});
    if (!read.has_value()) {
        out.error = read.error();
        return out;
    }
    for (const auto payload : read->payloads) {
        append(out.audio, payload);
    }
    out.stream = read->stream;
    return out;
}

Outcome read_streamed(std::span<const std::byte> file, const Keys& keys, std::size_t chunk) {
    mpegts::Reader reader{mpegts::ReadOptions{.keys = keys}};
    Outcome out;
    const auto sink = [&out](std::span<const std::byte> payload) { append(out.audio, payload); };
    for (std::size_t at = 0; at < file.size() && !out.error; at += chunk) {
        const auto pushed = reader.push(file.subspan(at, std::min(chunk, file.size() - at)), sink);
        if (!pushed.has_value()) {
            out.error = pushed.error();
        }
    }
    if (!out.error) {
        const auto done = reader.finish(sink);
        if (!done.has_value()) {
            out.error = done.error();
        }
    }
    out.stream = reader.stream();
    return out;
}

void check_refuses(std::span<const std::byte> file, const Keys& keys, DemuxError error) {
    for (const Outcome& out : {read_whole(file, keys), read_streamed(file, keys, 100)}) {
        CHECK(out.error == error);
        CHECK(out.audio.empty());
    }
}

std::string sample_aes(std::string_view key, std::string_view iv) {
    return "sample-aes:" + std::string{key} + ":" + std::string{iv};
}

// --- DVB-CISSA ----------------------------------------------------------------------------------

constexpr std::string_view kEven = "00112233445566778899aabbccddeeff";
constexpr std::string_view kOdd = "ffeeddccbbaa99887766554433221100";

iclforge::base::crypto::Aes128 cipher(std::string_view word) {
    const auto keys = keys_of("cissa:" + std::string{word});
    REQUIRE(keys->cissa_even().has_value());
    return *keys->cissa_even();
}

void scramble(std::string_view word, std::span<std::byte> payload) {
    constexpr std::string_view kIv = "DVBTMCPTAESCISSA";
    cbc_encrypt(cipher(word), block_of(std::as_bytes(std::span{kIv})), payload);
}

// Eight frames that start as AC-3 frames do, in a stream with one PES packet for each.
std::vector<Bytes> frames() {
    std::vector<Bytes> out;
    for (unsigned n = 0; n < 8; ++n) {
        Bytes frame(500 + n);
        for (std::size_t i = 0; i < frame.size(); ++i) {
            frame[i] = static_cast<std::byte>(i * 5 + n);
        }
        frame[0] = std::byte{0x0B};
        frame[1] = std::byte{0x77};
        out.push_back(std::move(frame));
    }
    return out;
}

Bytes joined(const std::vector<Bytes>& parts) {
    Bytes out;
    for (const Bytes& part : parts) {
        append(out, part);
    }
    return out;
}

Bytes stream_of(const std::vector<Bytes>& parts) {
    const std::vector<std::span<const std::byte>> views{parts.begin(), parts.end()};
    const auto file = mpegts::mux({.codec = mpegts::AudioCodec::kAc3}, views);
    REQUIRE(file.has_value());
    return *file;
}

enum class Level { kPacket, kPes };

// Scrambles the audio of `ts`: every packet, or every PES packet's payload, with the even control
// word up to the fourth PES packet and the odd one after it.
Bytes scrambled(Bytes ts, Level level) {
    constexpr std::size_t kPacket = 188;
    constexpr unsigned kEvenControl = 2;
    constexpr unsigned kOddControl = 3;
    int pes = 0;
    for (std::size_t at = 0; at + kPacket <= ts.size(); at += kPacket) {
        const auto packet = std::span<std::byte>{ts}.subspan(at, kPacket);
        const auto value = [&packet](std::size_t i) { return std::to_integer<unsigned>(packet[i]); };
        if ((((value(1) & 0x1FU) << 8U) | value(2)) != 0x0100U || (value(3) & 0x10U) == 0) {
            continue;
        }
        const bool starts = (value(1) & 0x40U) != 0;
        pes += starts ? 1 : 0;
        const bool even = pes <= 4;
        const unsigned control = even ? kEvenControl : kOddControl;
        const std::size_t payload_at = 4 + ((value(3) & 0x20U) != 0 ? 1 + value(4) : 0U);
        auto payload = packet.subspan(payload_at);
        if (level == Level::kPacket) {
            packet[3] |= static_cast<std::byte>(control << 6U);
        } else if (starts) {
            // The header is clear, and the flags after its length say how the rest is.
            payload[6] |= static_cast<std::byte>(control << 4U);
            payload = payload.subspan(9 + std::to_integer<std::size_t>(payload[8]));
        }
        scramble(even ? kEven : kOdd, payload);
    }
    return ts;
}

struct Vector {
    std::size_t header;  // of the packet: 4 bytes, and the adaptation field in cases 2 to 4
    std::string_view scrambled;
};

// ETSI TS 103 127 V1.1.1 Annex B. The clear payload of each packet is as much of kText as fits.
constexpr std::string_view kText =
    "This is the payload used for creating the test vectors for the DVB IPTV scramble"
    "r/descrambler. This is the payload used for creating the test vectors for the DV"
    "B IPTV scrambler/descram";
constexpr std::array<Vector, 4> kAnnexB{{
    {.header = 4,
     .scrambled =
         "15ce67e0cb01b53ce76054e57a4ad120a0dfa4eaaae932c6783f51ae19faee108bdb78f3113ec2b5"
         "72cc208500a52ceca114126c58244df563e7a9b4e041cbc3fbfffbd83c8fbffb10e83ea38204bad7"
         "02fb01a27b622c4f85aab6aa75559720d65ab844cea28cf2e1fe5e7ac19d44818919c23249f14075"
         "7b5d16c0af45b25f509b9da0619712c59f0b39b06f1fbe90123f212983936a95317fcb62f4346a1b"
         "1e164840303aff838a019bf810a8e0b22f6465736372616d"},
    {.header = 11,
     .scrambled =
         "15ce67e0cb01b53ce76054e57a4ad120a0dfa4eaaae932c6783f51ae19faee108bdb78f3113ec2b5"
         "72cc208500a52ceca114126c58244df563e7a9b4e041cbc3fbfffbd83c8fbffb10e83ea38204bad7"
         "02fb01a27b622c4f85aab6aa75559720d65ab844cea28cf2e1fe5e7ac19d44818919c23249f14075"
         "7b5d16c0af45b25f509b9da0619712c59f0b39b06f1fbe90123f212983936a95317fcb62f4346a1b"
         "1e164840303aff838a019bf810a8e0b22f"},
    {.header = 12,
     .scrambled =
         "15ce67e0cb01b53ce76054e57a4ad120a0dfa4eaaae932c6783f51ae19faee108bdb78f3113ec2b5"
         "72cc208500a52ceca114126c58244df563e7a9b4e041cbc3fbfffbd83c8fbffb10e83ea38204bad7"
         "02fb01a27b622c4f85aab6aa75559720d65ab844cea28cf2e1fe5e7ac19d44818919c23249f14075"
         "7b5d16c0af45b25f509b9da0619712c59f0b39b06f1fbe90123f212983936a95317fcb62f4346a1b"
         "1e164840303aff838a019bf810a8e0b2"},
    {.header = 13,
     .scrambled =
         "15ce67e0cb01b53ce76054e57a4ad120a0dfa4eaaae932c6783f51ae19faee108bdb78f3113ec2b5"
         "72cc208500a52ceca114126c58244df563e7a9b4e041cbc3fbfffbd83c8fbffb10e83ea38204bad7"
         "02fb01a27b622c4f85aab6aa75559720d65ab844cea28cf2e1fe5e7ac19d44818919c23249f14075"
         "7b5d16c0af45b25f509b9da0619712c59f0b39b06f1fbe90123f212983936a95317fcb62f4346a1b"
         "42204950545620736372616d626c65"},
}};

Bytes from_hex(std::string_view hex) {
    const auto digit = [](char c) {
        return static_cast<unsigned>(c <= '9' ? c - '0' : c - 'a' + 10);
    };
    Bytes out;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        out.push_back(static_cast<std::byte>((digit(hex[i]) << 4U) | digit(hex[i + 1])));
    }
    return out;
}

}  // namespace

TEST_CASE("MPEG-TS reads HLS SAMPLE-AES with its key and IV", "[mpegts][reader][scrambled][keys]") {
    struct File {
        std::string_view name;
        std::string_view clear;
        bool eac3;
    };
    // The first E-AC-3 is 7.1: a dependent substream follows the first one in each access unit. The
    // second has two programmes, each an independent substream. The cipher goes on through both
    // substreams.
    const File file =
        GENERATE(File{"shaka-sample-aes-ac3.ts", "clear-ac3.ac3", false},
                 File{"shaka-sample-aes-eac3.ts", "clear-eac3-71.ec3", true},
                 File{"shaka-sample-aes-eac3-programmes.ts", "clear-eac3-programmes.ec3", true});
    CAPTURE(file.name);
    const Bytes ts = protected_file(file.name);
    const Bytes clear = protected_file(file.clear);
    const auto keys = keys_of(sample_aes(kKey, kSampleAesIv));
    for (const Outcome& out : {read_whole(ts, keys), read_streamed(ts, keys, 1),
                               read_streamed(ts, keys, 1000)}) {
        CHECK_FALSE(out.error.has_value());
        CHECK(out.audio == clear);
        CHECK(out.stream.sample_aes);
        CHECK(out.stream.eac3 == file.eac3);
        CHECK(out.stream.signalling == mpegts::CodecSignalling::kSampleAesStreamType);
    }

    check_refuses(ts, nullptr, DemuxError::kSampleAes);
    // A key for something else is not a key for this.
    check_refuses(ts, key_for(kKeyId, kKey), DemuxError::kSampleAes);
    check_refuses(ts, keys_of(sample_aes(kWrongKey, kSampleAesIv)), DemuxError::kWrongKey);
    check_refuses(ts, keys_of(sample_aes(kKey, "0102030405060708090a0b0c0d0e0f11")),
                  DemuxError::kWrongKey);
}

TEST_CASE("MPEG-TS stops at a wrong SAMPLE-AES key and does not wait for the end",
          "[mpegts][reader][scrambled][keys]") {
    const Bytes ts = protected_file("shaka-sample-aes-ac3.ts");
    mpegts::Reader reader{{.keys = keys_of(sample_aes(kWrongKey, kSampleAesIv))}};
    std::size_t given = 0;
    const auto pushed =
        reader.push(ts, [&given](std::span<const std::byte> bytes) { given += bytes.size(); });
    REQUIRE_FALSE(pushed.has_value());
    CHECK(pushed.error() == DemuxError::kWrongKey);
    CHECK(given == 0);
}

TEST_CASE("DVB-CISSA descrambles the vectors of TS 103 127 Annex B",
          "[mpegts][reader][scrambled][keys]") {
    const auto word = cipher(kEven);
    for (const Vector& vector : kAnnexB) {
        CAPTURE(vector.header);
        Bytes payload = from_hex(vector.scrambled);
        REQUIRE(payload.size() == 188 - vector.header);
        const auto clear = std::as_bytes(std::span{kText}).first(payload.size());
        mpegts::detail::cissa_descramble(word, payload);
        CHECK(std::ranges::equal(payload, clear));
        // The other direction, which the streams of the test below are made with.
        scramble(kEven, payload);
        CHECK(payload == from_hex(vector.scrambled));
    }
}

TEST_CASE("MPEG-TS reads a DVB-CISSA stream with its control words",
          "[mpegts][reader][scrambled][keys]") {
    const Level level = GENERATE(Level::kPacket, Level::kPes);
    CAPTURE(level == Level::kPes);
    const std::vector<Bytes> parts = frames();
    const Bytes clear = joined(parts);
    const Bytes ts = scrambled(stream_of(parts), level);
    const std::string even = "cissa-even:" + std::string{kEven};
    const std::string odd = "cissa-odd:" + std::string{kOdd};
    const auto keys = keys_of(even + " " + odd);
    for (const Outcome& out :
         {read_whole(ts, keys), read_streamed(ts, keys, 1), read_streamed(ts, keys, 1000)}) {
        CHECK_FALSE(out.error.has_value());
        CHECK(out.audio == clear);
        CHECK(out.stream.descrambled);
    }

    check_refuses(ts, nullptr, DemuxError::kScrambled);
    check_refuses(ts, key_for(kKeyId, kKey), DemuxError::kScrambled);
    check_refuses(ts, keys_of(odd), DemuxError::kMissingKey);
    check_refuses(ts, keys_of("cissa:" + std::string{kWrongKey}), DemuxError::kWrongKey);
    // The even word alone reads as far as the odd one is needed.
    const Outcome half = read_streamed(ts, keys_of(even), 188);
    CHECK(half.error == DemuxError::kMissingKey);
    CHECK_FALSE(half.audio.empty());
    CHECK(half.audio.size() < clear.size());
    CHECK(std::ranges::equal(half.audio, std::span{clear}.first(half.audio.size())));
}
