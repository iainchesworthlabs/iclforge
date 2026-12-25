#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "byte_source.hpp"
#include "container_input.hpp"
#include "container_stream.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"
#include "operator_keys.hpp"

// operator_keys.hpp: every way the applications open a container reads a protected track with the
// keys that the program was given, and refuses it without. The files are Shaka Packager's
// (testdata/protected).

namespace {

using Bytes = std::vector<std::byte>;

constexpr std::string_view kKey =
    "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90:00112233445566778899aabbccddeeff";
constexpr std::string_view kWrongKey =
    "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90:0f0e0d0c0b0a09080706050403020100";

Bytes read_protected(const std::string& name) {
    std::ifstream in{std::string{ICLFORGE_PROTECTED_DIR} + "/" + name, std::ios::binary};
    REQUIRE(in.good());
    const std::vector<char> raw{std::istreambuf_iterator<char>{in},
                                std::istreambuf_iterator<char>{}};
    Bytes bytes(raw.size());
    std::ranges::transform(raw, bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
    return bytes;
}

// Gives the process a key list for the length of a block, and takes it back.
struct GivenKeys {
    explicit GivenKeys(std::string_view list) {
        auto parsed =
            iclforge::base::crypto::parse_decryption_keys(std::as_bytes(std::span{list}), "test");
        REQUIRE(parsed.has_value());
        iclforge::apps::set_operator_keys(
            std::make_shared<const iclforge::base::crypto::DecryptionKeys>(*std::move(parsed)));
    }
    ~GivenKeys() { iclforge::apps::set_operator_keys(nullptr); }
    GivenKeys(const GivenKeys&) = delete;
    GivenKeys& operator=(const GivenKeys&) = delete;
};

}  // namespace

TEST_CASE("a protected MP4 is its clear stream with the program's keys, whole or in windows",
          "[containers][protected][keys]") {
    const Bytes clear = read_protected("clear-eac3.ec3");
    for (const std::string name : {"shaka-cenc.mp4", "shaka-cbcs.mp4", "gpac-cenc.mp4"}) {
        CAPTURE(name);
        const Bytes file = read_protected(name);
        const GivenKeys keys{kKey};

        const auto whole = iclforge::apps::elementary_stream_from_bytes(file);
        CHECK(whole.error.empty());
        CHECK(whole.bytes == clear);

        for (const std::size_t window : {std::size_t{512}, std::size_t{1} << 20}) {
            CAPTURE(window);
            auto source = std::make_shared<iclforge::apps::MemoryByteSource>(Bytes{file});
            auto streamed =
                iclforge::apps::index_container_track(*source, {}, {.window_bytes = window});
            CHECK(streamed.error.empty());
            const auto track = iclforge::apps::track_source(source, std::move(streamed));
            Bytes read(static_cast<std::size_t>(track->size()));
            CHECK(track->read(0, read) == read.size());
            CHECK(read == clear);
        }
    }
}

TEST_CASE("a protected file is refused by the same words, whole or in windows",
          "[containers][protected][keys]") {
    const Bytes file = read_protected("gpac-cenc.mp4");
    const auto refused = [&](std::string_view reason) {
        const auto whole = iclforge::apps::elementary_stream_from_bytes(file);
        INFO(whole.error);
        CHECK(whole.bytes.empty());
        CHECK(whole.error.find(reason) != std::string::npos);
        iclforge::apps::MemoryByteSource source{Bytes{file}};
        CHECK(iclforge::apps::index_container_track(source).error == whole.error);
    };
    refused("no decryption key was given");
    {
        const GivenKeys keys{kWrongKey};
        refused("is not the right one");
    }
    // The keys were taken back.
    refused("no decryption key was given");
}

TEST_CASE("a SAMPLE-AES transport stream is its clear stream with the program's keys",
          "[containers][protected][keys]") {
    const Bytes file = read_protected("shaka-sample-aes-eac3.ts");
    CHECK_FALSE(iclforge::apps::elementary_stream_from_bytes(file).error.empty());
    const GivenKeys keys{
        "sample-aes:00112233445566778899aabbccddeeff:0102030405060708090a0b0c0d0e0f10"};
    const auto whole = iclforge::apps::elementary_stream_from_bytes(file);
    CHECK(whole.error.empty());
    CHECK(whole.bytes == read_protected("clear-eac3-71.ec3"));
}
