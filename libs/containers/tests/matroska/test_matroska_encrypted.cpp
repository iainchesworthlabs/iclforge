#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "encrypted_files.hpp"
#include "iclforge/containers/matroska/reader.hpp"

// Encrypted Matroska and WebM tracks, read with their key: "WebM Encryption" (webmproject.org) and
// ContentEncryption in RFC 9559. One file is Shaka Packager's. The others are built here, for the
// layouts that it does not write.

namespace {

using namespace iclforge::containers::encrypted_files;
namespace matroska = iclforge::containers::matroska;
namespace crypto = iclforge::base::crypto;
using matroska::DemuxError;

// --- a small EBML writer ------------------------------------------------------------------------

void append(Bytes& out, std::span<const std::byte> in) { out.insert(out.end(), in.begin(), in.end()); }

Bytes bytes_of(std::initializer_list<unsigned> values) {
    Bytes out;
    for (const unsigned value : values) {
        out.push_back(static_cast<std::byte>(value));
    }
    return out;
}

Bytes text(std::string_view value) {
    const auto view = std::as_bytes(std::span{value});
    return {view.begin(), view.end()};
}

// The size is always four bytes wide.
Bytes element(std::uint32_t id, std::span<const std::byte> body) {
    Bytes out;
    for (int shift = 24; shift >= 0; shift -= 8) {
        if ((id >> shift) != 0) {
            out.push_back(static_cast<std::byte>((id >> shift) & 0xFFU));
        }
    }
    const std::uint32_t size = static_cast<std::uint32_t>(body.size()) | 0x1000'0000U;
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<std::byte>((size >> shift) & 0xFFU));
    }
    append(out, body);
    return out;
}

Bytes element(std::uint32_t id, std::initializer_list<Bytes> children) {
    Bytes body;
    for (const Bytes& child : children) {
        append(body, child);
    }
    return element(id, body);
}

Bytes number(std::uint32_t id, unsigned value) { return element(id, bytes_of({value})); }

// --- encryption ---------------------------------------------------------------------------------

constexpr unsigned kAes = 5;
constexpr unsigned kCtr = 1;
constexpr unsigned kCbc = 2;

const Bytes& key_id() {
    static const Bytes id = text("operator-1");
    return id;
}

// The key ID above as a list entry: Matroska key IDs have any length.
constexpr std::string_view kKeyIdHex = "6f70657261746f722d31";

Bytes encryption(unsigned order, unsigned algorithm = kAes, unsigned mode = kCtr) {
    return element(0x6240, {number(0x5031, order), number(0x5032, 1), number(0x5033, 1),
                            element(0x5035, {number(0x47E1, algorithm), element(0x47E2, key_id()),
                                             element(0x47E7, {number(0x47E8, mode)})})});
}

// Header stripping of `header`.
Bytes stripping(unsigned order, const Bytes& header) {
    return element(0x6240, {number(0x5031, order), number(0x5032, 1), number(0x5033, 0),
                            element(0x5034, {number(0x4254, 3), element(0x4255, header)})});
}

// One track of `codec`, with `encodings`, and one block for each of `frames`.
Bytes file_of(std::string_view codec, std::initializer_list<Bytes> encodings,
              const std::vector<Bytes>& frames) {
    const Bytes track = element(
        0xAE, {number(0xD7, 1), number(0x83, 2), element(0x86, text(codec)),
               element(0xE1, {number(0x9F, 2)}), element(0x6D80, encodings)});
    Bytes blocks = number(0xE7, 0);
    for (const Bytes& frame : frames) {
        Bytes block = bytes_of({0x81, 0, 0, 0x80});
        append(block, frame);
        append(blocks, element(0xA3, block));
    }
    Bytes out = element(0x1A45DFA3, {element(0x4282, text("matroska"))});
    append(out, element(0x18538067, {element(0x1654AE6B, track), element(0x1F43B675, blocks)}));
    return out;
}

const crypto::Aes128& cipher() {
    static const Keys keys = key_for(kKeyIdHex, kKey);
    return *keys->find(key_id());
}

Bytes iv(unsigned frame) { return bytes_of({0xF0, 0, 0, 0, 0, 0, 0, frame}); }

crypto::Aes128Ctr key_stream(unsigned frame) {
    Bytes counter = iv(frame);
    counter.resize(16);
    return crypto::Aes128Ctr{cipher(), block_of(counter)};
}

// A frame as it is stored: the signal byte, the IV and the ciphertext.
Bytes stored(unsigned frame, Bytes clear) {
    key_stream(frame).apply(clear);
    Bytes out = bytes_of({0x01});
    append(out, iv(frame));
    append(out, clear);
    return out;
}

// An E-AC-3 frame as far as this reader looks: the syncword, then bytes that all differ.
Bytes audio(unsigned frame) {
    Bytes out = bytes_of({0x0B, 0x77});
    for (unsigned i = 0; i < 90; ++i) {
        out.push_back(static_cast<std::byte>(i * 7 + frame));
    }
    return out;
}

std::vector<Bytes> clear_frames() { return {audio(1), audio(2), audio(3), audio(4)}; }

// --- reading ------------------------------------------------------------------------------------

struct Outcome {
    std::vector<Bytes> frames;
    std::optional<DemuxError> error;
    std::string refusal;
};

Outcome read_whole(std::span<const std::byte> file, const Keys& keys) {
    const matroska::ReadOptions options{.keys = keys};
    Outcome out;
    const auto read = matroska::demux(file, options);
    if (!read.has_value()) {
        out.error = read.error();
        const auto refused = matroska::list_refused_tracks(file, options);
        REQUIRE(refused.has_value());
        out.refusal = matroska::describe_refusal(*refused);
        return out;
    }
    for (const auto frame : read->frames) {
        out.frames.emplace_back(frame.begin(), frame.end());
    }
    CHECK(matroska::stored_as_is(read->track) != read->track.encryption.has_value());
    return out;
}

Outcome read_streamed(std::span<const std::byte> file, const Keys& keys, std::size_t chunk) {
    matroska::Reader reader{matroska::ReadOptions{.keys = keys}};
    Outcome out;
    const auto sink = [&out](std::span<const std::byte> frame) {
        out.frames.emplace_back(frame.begin(), frame.end());
    };
    for (std::size_t at = 0; at < file.size() && !out.error; at += chunk) {
        const auto pushed = reader.push(file.subspan(at, std::min(chunk, file.size() - at)), sink);
        if (!pushed.has_value()) {
            out.error = pushed.error();
        }
    }
    if (!out.error) {
        const auto done = reader.finish();
        if (!done.has_value()) {
            out.error = done.error();
        }
    }
    if (out.error) {
        out.refusal = matroska::describe_refusal(reader.skipped());
    }
    return out;
}

void check_reads(std::span<const std::byte> file, const Keys& keys,
                 const std::vector<Bytes>& clear) {
    for (const Outcome& out : {read_whole(file, keys), read_streamed(file, keys, 1),
                               read_streamed(file, keys, file.size())}) {
        INFO(out.refusal);
        CHECK_FALSE(out.error.has_value());
        CHECK(out.frames == clear);
    }
}

void check_refuses(std::span<const std::byte> file, const Keys& keys, DemuxError error,
                   std::string_view text) {
    for (const Outcome& out : {read_whole(file, keys), read_streamed(file, keys, 7)}) {
        CHECK(out.error == error);
        CHECK(out.refusal == text);
        CHECK(out.frames.empty());
    }
}

}  // namespace

TEST_CASE("Matroska reads Shaka Packager's encrypted WebM with its key",
          "[matroska][reader][encrypted][keys]") {
    // Opus is not a codec that the reader takes by itself, so the track is asked for by number.
    const Bytes file = protected_file("shaka-opus.webm");
    const Bytes original = protected_file("clear-opus.webm");
    const auto clear = matroska::demux(original, {.track_number = 1});
    REQUIRE(clear.has_value());
    const auto read =
        matroska::demux(file, {.track_number = 1, .keys = key_for(kKeyId, kKey)});
    REQUIRE(read.has_value());
    REQUIRE(read->track.encryption.has_value());
    CHECK(read->frames.size() > 10);
    CHECK(std::ranges::equal(read->frames, clear->frames, [](const auto& a, const auto& b) {
        return std::ranges::equal(a, b);
    }));

    const auto none = matroska::demux(file, {.track_number = 1});
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error() == DemuxError::kEncryptedTrack);
    const auto other = matroska::demux(
        file, {.track_number = 1, .keys = key_for("00000000000000000000000000000001", kKey)});
    REQUIRE_FALSE(other.has_value());
    CHECK(other.error() == DemuxError::kMissingKey);
}

TEST_CASE("Matroska reads an encrypted E-AC-3 track with its key",
          "[matroska][reader][encrypted][keys]") {
    const std::vector<Bytes> clear = clear_frames();
    Bytes lead = bytes_of({0x00});  // a frame of a clear lead has a signal byte too
    append(lead, clear[0]);
    const std::vector<Bytes> frames{lead, stored(2, clear[1]), stored(3, clear[2]),
                                    stored(4, clear[3])};
    const Bytes file = file_of("A_EAC3", {encryption(0)}, frames);
    check_reads(file, key_for(kKeyIdHex, kKey), clear);

    const std::string id{kKeyIdHex};
    check_refuses(file, nullptr, DemuxError::kEncryptedTrack,
                  "track 1 is encrypted (key ID " + id + "): no decryption key was given");
    check_refuses(file, key_for(kKeyId, kKey), DemuxError::kMissingKey,
                  "track 1 is encrypted: no decryption key was given for key ID " + id);

    const Bytes no_lead =
        file_of("A_EAC3", {encryption(0)}, {stored(1, clear[0]), stored(2, clear[1])});
    check_refuses(no_lead, key_for(kKeyIdHex, kWrongKey), DemuxError::kWrongKey,
                  "track 1 is encrypted: the decryption key given for key ID " + id +
                      " is not the right one");
}

TEST_CASE("Matroska reads frames with clear and encrypted parts",
          "[matroska][reader][encrypted][keys]") {
    // Clear bytes 0 to 9, encrypted to 46, clear to 60, encrypted to the end. The key stream goes
    // on from one encrypted part into the next, here in the middle of a block.
    const Bytes clear = audio(1);
    REQUIRE(clear.size() == 92);
    auto stream = key_stream(1);
    Bytes body = clear;
    stream.apply(std::span{body}.subspan(10, 37));
    stream.apply(std::span{body}.subspan(61));
    Bytes frame = bytes_of({0x03});
    append(frame, iv(1));
    append(frame, bytes_of({3, 0, 0, 0, 10, 0, 0, 0, 47, 0, 0, 0, 61}));
    append(frame, body);
    const auto keys = key_for(kKeyIdHex, kKey);
    check_reads(file_of("A_EAC3", {encryption(0)}, {frame}), keys, {clear});

    // The second offset before the first, and one past the end.
    for (const unsigned offset : {9U, 200U}) {
        CAPTURE(offset);
        Bytes bad = frame;
        bad.at(1 + 8 + 1 + 4 + 3) = static_cast<std::byte>(offset);
        const auto read = matroska::demux(file_of("A_EAC3", {encryption(0)}, {bad}), {.keys = keys});
        REQUIRE_FALSE(read.has_value());
        CHECK(read.error() == DemuxError::kMalformed);
    }
}

TEST_CASE("Matroska undoes compression and encryption in the order the file gives",
          "[matroska][reader][encrypted][keys]") {
    const Bytes clear = audio(1);
    const Bytes header(clear.begin(), clear.begin() + 4);
    const Bytes stripped(clear.begin() + 4, clear.end());
    const auto keys = key_for(kKeyIdHex, kKey);

    SECTION("compressed, then encrypted") {
        const Bytes file =
            file_of("A_EAC3", {encryption(1), stripping(0, header)}, {stored(1, stripped)});
        check_reads(file, keys, {clear});
    }
    SECTION("encrypted, then compressed") {
        // What is stripped is the start of the encrypted frame: its signal byte and part of its IV.
        const Bytes whole = stored(1, clear);
        const Bytes start(whole.begin(), whole.begin() + 3);
        const Bytes rest(whole.begin() + 3, whole.end());
        check_reads(file_of("A_EAC3", {encryption(0), stripping(1, start)}, {rest}), keys, {clear});
    }
}

TEST_CASE("Matroska refuses an encryption that it does not know, whatever the key",
          "[matroska][reader][encrypted][keys]") {
    const std::string text = "track 1 is encrypted (key ID " + std::string{kKeyIdHex} +
                             "): only AES in counter mode, once over the frames, is supported";
    const auto keys = key_for(kKeyIdHex, kKey);
    const std::vector<Bytes> frames{stored(1, audio(1))};
    constexpr unsigned kTwofish = 3;
    check_refuses(file_of("A_EAC3", {encryption(0, kTwofish)}, frames), keys,
                  DemuxError::kUnsupportedEncryption, text);
    check_refuses(file_of("A_EAC3", {encryption(0, kAes, kCbc)}, frames), keys,
                  DemuxError::kUnsupportedEncryption, text);
    check_refuses(file_of("A_EAC3", {encryption(0), encryption(1)}, frames), keys,
                  DemuxError::kUnsupportedEncryption, text);
}
