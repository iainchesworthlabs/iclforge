#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "encrypted_files.hpp"
#include "iclforge/containers/mp4/reader.hpp"

// MP4 tracks protected with Common Encryption (ISO/IEC 23001-7), read with their keys. The files
// come from other programs, or from a generator that has its own implementation of the schemes, so
// that nothing here decrypts what the library itself encrypted.

namespace {

using namespace iclforge::containers::encrypted_files;
namespace mp4 = iclforge::containers::mp4;
using mp4::DemuxError;

// What the protected files of testdata and of the fuzz seeds are under.
constexpr std::string_view kBothKeys =
    "a1b2c3d4e5f60718293a4b5c6d7e8f90:00112233445566778899aabbccddeeff\n"
    "0f1e2d3c4b5a69788796a5b4c3d2e1f0:ffeeddccbbaa99887766554433221100\n";

struct Outcome {
    Bytes audio;
    std::size_t samples = 0;
    std::optional<DemuxError> error;
    std::string refusal;
};

Outcome read_whole(std::span<const std::byte> file, const Keys& keys) {
    const mp4::ReadOptions options{.keys = keys};
    Outcome out;
    const auto read = mp4::demux(file, options);
    if (!read.has_value()) {
        out.error = read.error();
        const auto refused = mp4::list_refused_tracks(file, options);
        REQUIRE(refused.has_value());
        out.refusal = mp4::describe_refusal(*refused);
        return out;
    }
    CHECK(read->track.protection.has_value());
    for (const auto sample : read->samples) {
        out.audio.insert(out.audio.end(), sample.begin(), sample.end());
    }
    out.samples = read->samples.size();
    return out;
}

Outcome read_streamed(std::span<const std::byte> file, const Keys& keys, std::size_t chunk) {
    mp4::Reader reader{mp4::ReadOptions{.keys = keys}};
    Outcome out;
    const auto sink = [&out](std::span<const std::byte> sample) {
        out.audio.insert(out.audio.end(), sample.begin(), sample.end());
        ++out.samples;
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
        out.refusal = mp4::describe_refusal(reader.refused_tracks());
    }
    return out;
}

// Both ways in give `clear`.
void check_reads(std::span<const std::byte> file, const Keys& keys, const Bytes& clear,
                 std::size_t samples) {
    const Outcome whole = read_whole(file, keys);
    INFO(whole.refusal);
    CHECK_FALSE(whole.error.has_value());
    CHECK(whole.samples == samples);
    CHECK(whole.audio == clear);
    for (const std::size_t chunk : {std::size_t{1}, std::size_t{61}, file.size()}) {
        CAPTURE(chunk);
        const Outcome streamed = read_streamed(file, keys, chunk);
        CHECK_FALSE(streamed.error.has_value());
        CHECK(streamed.samples == samples);
        CHECK(streamed.audio == clear);
    }
}

// Both ways in refuse, for the same reason.
void check_refuses(std::span<const std::byte> file, const Keys& keys, DemuxError error,
                   std::string_view reason) {
    for (const Outcome& out :
         {read_whole(file, keys), read_streamed(file, keys, 61), read_streamed(file, keys, 1)}) {
        INFO(out.refusal);
        CHECK(out.error == error);
        CHECK(out.refusal.find(reason) != std::string::npos);
        // A refusal is text that a person or a log gets: no key in it, whole or in part.
        CHECK(out.refusal.find("ccddee") == std::string::npos);
    }
}

Bytes seed(std::string_view name) {
    return read_file(std::string{ICLFORGE_MP4_SEED_DIR} + "/" + std::string{name});
}

}  // namespace

TEST_CASE("MP4 reads the protected files of Shaka Packager and GPAC with their key",
          "[mp4][reader][protected][keys]") {
    const Bytes clear = protected_file("clear-eac3.ec3");
    const std::string_view name =
        GENERATE(as<std::string_view>{}, "shaka-cenc.mp4", "shaka-cbc1.mp4", "shaka-cens.mp4",
                 "shaka-cbcs.mp4", "gpac-cenc.mp4");
    CAPTURE(name);
    const Bytes file = protected_file(name);
    check_reads(file, key_for(kKeyId, kKey), clear, 6);

    check_refuses(file, nullptr, DemuxError::kProtectedTrack, "no decryption key was given");
    check_refuses(file, key_for("00000000000000000000000000000001", kKey), DemuxError::kMissingKey,
                  "no decryption key was given for key ID " + std::string{kKeyId});
    check_refuses(file, key_for(kKeyId, kWrongKey), DemuxError::kWrongKey,
                  "the decryption key given for key ID " + std::string{kKeyId} +
                      " is not the right one");
}

TEST_CASE("MP4 follows a protected track from one key to the next", "[mp4][reader][protected][keys]") {
    // Shaka Packager makes the key ID and the key of each period from the first ones, one byte
    // further round, and names the key ID in a 'seig' group of the fragment.
    constexpr std::string_view kSecondId = "b2c3d4e5-f607-1829-3a4b-5c6d7e8f90a1";
    constexpr std::string_view kSecondKey = "112233445566778899aabbccddeeff00";
    const Bytes file = protected_file("shaka-cbcs-rotate.mp4");
    const std::string first = std::string{kKeyId} + ":" + std::string{kKey};
    const std::string second = std::string{kSecondId} + ":" + std::string{kSecondKey};
    check_reads(file, keys_of(first + " " + second), protected_file("clear-eac3-mono.ec3"), 40);

    // Each key alone. The first gives the first period and then the refusal.
    check_refuses(file, keys_of(first), DemuxError::kMissingKey,
                  "no decryption key was given for key ID " + std::string{kSecondId});
    check_refuses(file, keys_of(second), DemuxError::kMissingKey,
                  "no decryption key was given for key ID " + std::string{kKeyId});
    const Bytes clear = protected_file("clear-eac3-mono.ec3");
    const Outcome cut = read_streamed(file, keys_of(first), file.size());
    REQUIRE(cut.audio.size() < clear.size());
    CHECK(cut.samples > 0);
    CHECK(std::ranges::equal(cut.audio, std::span{clear}.first(cut.audio.size())));
}

TEST_CASE("MP4 reads samples with several clear and protected ranges",
          "[mp4][reader][protected][keys]") {
    // 10 clear and 37 protected bytes, 3 clear, 5 clear and the rest protected: ranges that end
    // inside a block, which is where the schemes differ (libs/containers/ERRATA.md).
    const std::string_view name =
        GENERATE(as<std::string_view>{}, "subsample-cenc.mp4", "subsample-cbc1.mp4",
                 "subsample-cens.mp4", "subsample-cbcs.mp4");
    CAPTURE(name);
    check_reads(protected_file(name), key_for(kKeyId, kKey), protected_file("clear-eac3.ec3"), 6);
}

TEST_CASE("MP4 reads every layout of the protected seeds with their keys",
          "[mp4][reader][protected][keys]") {
    struct File {
        std::string_view name;
        std::string_view clear;
    };
    constexpr std::string_view kEac3 = "clear-eac3.ec3";
    constexpr std::string_view kAc4 = "clear-ac4.bin";
    const File file = GENERATE_COPY(
        File{"cbcs-enca-only.mp4", kEac3}, File{"cenc-clear-entry-then-enca.mp4", kEac3},
        File{"cenc-enca-only.mp4", kEac3}, File{"dolby-ddp-cbcs-const-iv-empty-senc.mp4", kEac3},
        File{"dolby-ddp-cenc-iv8-piff.mp4", kEac3}, File{"protected-ec3-cbc1-iv16.mp4", kEac3},
        File{"protected-ec3-cenc-leader-entry-reversed.mp4", kEac3},
        File{"protected-ec3-cenc-leader-seig.mp4", kEac3},
        File{"protected-ec3-cens-rotate.mp4", kEac3},
        File{"dolby-ac4-cbcs-1-9-subsample.mp4", kAc4},
        File{"dolby-ac4-cenc-subsample-piff.mp4", kAc4}, File{"protected-ac4-cens-iv16.mp4", kAc4},
        File{"protected-ac4-cbcs-rotate.mp4", kAc4});
    CAPTURE(file.name);
    check_reads(seed(file.name), keys_of(kBothKeys), protected_file(file.clear), 6);
}

TEST_CASE("MP4 finds a wrong key for AC-4 from the start of its frames",
          "[mp4][reader][protected][keys]") {
    // An AC-4 sample has no sync word. Its first fields have to be those of the 'dac4' box.
    for (const std::string_view key :
         {kWrongKey, std::string_view{"ffeeddccbbaa99887766554433221100"},
          std::string_view{"0123456789abcdef0123456789abcdef"}}) {
        CAPTURE(key);
        check_refuses(seed("protected-ac4-cens-iv16.mp4"), key_for(kKeyId, key),
                      DemuxError::kWrongKey, "is not the right one");
    }
}

TEST_CASE("MP4 reads protected TrueHD with its keys", "[mp4][reader][protected][keys]") {
    const std::string_view name =
        GENERATE(as<std::string_view>{}, "protected-mlpa-cenc.mp4", "protected-mlpa-cbcs.mp4",
                 "protected-mlpa-cbc1-leader-seig.mp4", "protected-mlpa-cens-rotate.mp4");
    CAPTURE(name);
    const Bytes file = seed(name);
    // The seeds hold the start of this stream.
    Bytes clear = read_file(std::string{ICLFORGE_GOLDEN_TRUEHD_DIR} + "/truehd_m51_s16.thd");
    clear.resize(1332);
    check_reads(file, keys_of(kBothKeys), clear, 6);
    check_refuses(file, key_for(kKeyId, kWrongKey), DemuxError::kWrongKey,
                  "is not the right one");
}

TEST_CASE("MP4 bounds what a protected track decrypts to", "[mp4][reader][protected][keys]") {
    const Bytes file = protected_file("gpac-cenc.mp4");
    const auto read = [&file](std::uint64_t limit) {
        return mp4::demux(file, {.keys = key_for(kKeyId, kKey), .max_decrypted_bytes = limit});
    };
    CHECK(read(6 * 384).has_value());
    const auto over = read(6 * 384 - 1);
    REQUIRE_FALSE(over.has_value());
    CHECK(over.error() == DemuxError::kLimitExceeded);
}

TEST_CASE("MP4 names a protection it does not know, whatever the keys",
          "[mp4][reader][protected][keys]") {
    // Four characters that no scheme of ISO/IEC 23001-7 has.
    Bytes file = protected_file("shaka-cenc.mp4");
    const std::string_view scheme = "schm";
    const auto at = std::ranges::search(file, std::as_bytes(std::span{scheme}));
    REQUIRE(at.begin() != file.end());
    const auto type = at.end() + 4;  // past the version and flags
    *type = std::byte{'x'};
    check_refuses(file, key_for(kKeyId, kKey), DemuxError::kUnsupportedProtection,
                  "this protection is not supported");
}
