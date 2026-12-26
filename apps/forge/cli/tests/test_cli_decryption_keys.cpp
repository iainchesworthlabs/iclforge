#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "platform/process.hpp"

// decryption-keys=, decryption-key= and the two environment variables: what a person gives forge to
// read a protected input with. The files are Shaka Packager's and the keys are in keys.txt beside
// them (testdata/protected); what is in each container is the readers' own tests' business
// (libs/containers/tests).

namespace fs = std::filesystem;
namespace platform = iclforge::test::platform;

namespace {

constexpr std::string_view kKeyId = "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90";
constexpr std::string_view kKey = "00112233445566778899aabbccddeeff";
constexpr std::string_view kWrongKey = "0f0e0d0c0b0a09080706050403020100";

struct Run {
    int exit_code = -1;
    std::string report;
};

// A scratch directory for one test case, and forge run in it.
struct Scratch {
    explicit Scratch(std::string_view name)
        : dir(fs::path{ICLFORGE_TEST_SCRATCH_DIR} /
              ("cli_decryption_keys_" + std::string{name} + "_" + platform::process_id())) {
        fs::remove_all(dir);
        fs::create_directories(dir);
    }

    [[nodiscard]] Run forge(const std::string& arguments) const {
        const auto log = dir / "forge.log";
        const int exit_code = platform::run_shell("\"" + std::string{ICLFORGE_CLI_EXE} + "\" " +
                                                  arguments + " > \"" + log.string() + "\" 2>&1");
        std::ifstream in{log, std::ios::binary};
        return {exit_code, {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}}};
    }

    fs::path dir;
};

// Sets a variable for the length of a block.
struct Environment {
    Environment(std::string_view variable, std::string_view value) : name(variable) {
        platform::set_environment(name, value);
    }
    ~Environment() { platform::unset_environment(name); }
    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;

    std::string name;
};

[[nodiscard]] fs::path protected_file(std::string_view name) {
    return fs::path{ICLFORGE_PROTECTED_DIR} / name;
}

[[nodiscard]] std::string quoted(const fs::path& path) {
    return "\"" + path.string() + "\"";
}

[[nodiscard]] std::string contents(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    REQUIRE(in.good());
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

[[nodiscard]] std::string entry(std::string_view key_id, std::string_view key) {
    return std::string{key_id} + ":" + std::string{key};
}

// Every byte of a key is a secret, also where a tool writes it in capitals.
[[nodiscard]] bool names_a_key(std::string_view text) {
    return text.find(kKey) != std::string_view::npos ||
           text.find("00112233445566778899AABBCCDDEEFF") != std::string_view::npos ||
           text.find(kWrongKey) != std::string_view::npos;
}

}  // namespace

TEST_CASE("forge reads a protected MP4 with keys from a file, an option or the environment",
          "[cli][decryption-keys]") {
    const Scratch scratch{"sources"};
    const auto input = quoted(protected_file("shaka-cenc.mp4"));
    const auto clear = contents(protected_file("clear-eac3.ec3"));
    const auto key_file = protected_file("keys.txt");
    const auto out = scratch.dir / "out.ec3";

    const auto reads = [&](const std::string& options) {
        fs::remove(out);
        const auto run = scratch.forge("demux " + input + " " + quoted(out) + " " + options);
        INFO(run.report);
        CHECK(run.exit_code == 0);
        CHECK_FALSE(names_a_key(run.report));
        CHECK(contents(out) == clear);
    };

    SECTION("a key file") {
        reads("decryption-keys=" + quoted(key_file));
    }
    SECTION("an entry") {
        reads("decryption-key=" + entry(kKeyId, kKey));
    }
    SECTION("entries, of which one is for this file") {
        reads("decryption-key=" + entry("0f1e2d3c4b5a69788796a5b4c3d2e1f0", kWrongKey) +
              " decryption-key=" + entry(kKeyId, kKey));
    }
    SECTION("the file that the environment names") {
        const Environment file{"ICLFORGE_DECRYPTION_KEYS_FILE", key_file.string()};
        reads("");
    }
    SECTION("the list in the environment") {
        const Environment list{"ICLFORGE_DECRYPTION_KEYS", entry(kKeyId, kKey)};
        reads("");
    }
    SECTION("an entry goes before the environment") {
        const Environment list{"ICLFORGE_DECRYPTION_KEYS", entry(kKeyId, kWrongKey)};
        reads("decryption-key=" + entry(kKeyId, kKey));
    }
}

TEST_CASE("decode, probe, qc and levels read protected input as its clear stream",
          "[cli][decryption-keys]") {
    const Scratch scratch{"commands"};
    const std::string keys = " decryption-keys=" + quoted(protected_file("keys.txt"));
    struct Pair {
        std::string_view locked;
        std::string_view clear;
    };
    for (const Pair& pair : {Pair{"shaka-cbcs.mp4", "clear-eac3.ec3"},
                             Pair{"shaka-sample-aes-ac3.ts", "clear-ac3.ac3"},
                             Pair{"shaka-sample-aes-eac3.ts", "clear-eac3-71.ec3"}}) {
        CAPTURE(pair.locked);
        const auto locked = quoted(protected_file(pair.locked));
        const auto wav = scratch.dir / "locked.wav";
        const auto clear_wav = scratch.dir / "clear.wav";
        const auto decoded = scratch.forge("decode " + locked + " " + quoted(wav) + keys);
        INFO(decoded.report);
        REQUIRE(decoded.exit_code == 0);
        REQUIRE(
            scratch.forge("decode " + quoted(protected_file(pair.clear)) + " " + quoted(clear_wav))
                .exit_code == 0);
        CHECK(contents(wav) == contents(clear_wav));

        for (const std::string_view command : {"probe", "qc", "levels"}) {
            CAPTURE(command);
            const auto run = scratch.forge(std::string{command} + " " + locked + keys);
            INFO(run.report);
            CHECK(run.exit_code == 0);
            CHECK_FALSE(names_a_key(run.report));
        }
    }

    // probe says that the file is protected, as what it reports was read from its clear samples.
    const auto locked = quoted(protected_file("shaka-cbcs.mp4"));
    const auto text = scratch.forge("probe " + locked + keys).report;
    CHECK(text.find("cbcs, original format ec-3, default KID " + std::string{kKeyId} +
                    "; read with your decryption key") != std::string::npos);
    const auto json = scratch.forge("probe " + locked + " json=1" + keys);
    INFO(json.report);
    CHECK(json.exit_code == 0);
    CHECK_FALSE(names_a_key(json.report));
}

TEST_CASE("forge says which key is absent or wrong and writes nothing", "[cli][decryption-keys]") {
    const Scratch scratch{"refusals"};
    const auto out = scratch.dir / "out.bin";
    const auto refuses = [&](std::string_view file, const std::string& options, int exit_code,
                             std::string_view reason) {
        for (const std::string_view command : {"demux", "decode"}) {
            CAPTURE(command, file, options);
            const auto run =
                scratch.forge(std::string{command} + " " + quoted(protected_file(file)) + " " +
                              quoted(out) + " " + options);
            INFO(run.report);
            CHECK(run.exit_code == exit_code);
            CHECK(run.report.find(reason) != std::string::npos);
            CHECK_FALSE(names_a_key(run.report));
            CHECK_FALSE(fs::exists(out));
        }
    };

    const std::string other = "decryption-key=" + entry("0f1e2d3c4b5a69788796a5b4c3d2e1f0", kKey);
    const std::string wrong = "decryption-key=" + entry(kKeyId, kWrongKey);
    refuses("shaka-cenc.mp4", "", 2, "no decryption key was given");
    refuses("shaka-cenc.mp4", other, 2,
            "no decryption key was given for key ID " + std::string{kKeyId});
    refuses("shaka-cenc.mp4", wrong, 2,
            "the decryption key given for key ID " + std::string{kKeyId} + " is not the right one");
    refuses("shaka-sample-aes-ac3.ts", "", 2, "no key and initialisation vector were given");
    refuses(
        "shaka-sample-aes-ac3.ts",
        "decryption-key=sample-aes:" + std::string{kWrongKey} + ":0102030405060708090a0b0c0d0e0f10",
        2, "not the right one");

    // An entry or a file that is no key list stops the run, and is not repeated.
    refuses("shaka-cenc.mp4", "decryption-key=" + std::string{kKey}, 1, "not a decryption key");
    refuses("shaka-cenc.mp4", "decryption-key=" + entry(kKeyId, std::string{kKey} + "00"), 1,
            "not a decryption key");
    refuses("shaka-cenc.mp4", "decryption-keys=" + quoted(protected_file("clear-ac3.ac3")), 2,
            "not a decryption key");
    refuses("shaka-cenc.mp4", "decryption-keys=" + quoted(scratch.dir / "absent.txt"), 2,
            "cannot read decryption key file");
}

TEST_CASE("a bad key list in the environment is only a warning for a file that needs none",
          "[cli][decryption-keys]") {
    const Scratch scratch{"environment"};
    const Environment list{"ICLFORGE_DECRYPTION_KEYS", std::string{kKey}};
    const auto run = scratch.forge("probe " + quoted(protected_file("clear-ac3.ac3")));
    INFO(run.report);
    CHECK(run.exit_code == 0);
    CHECK(run.report.find("warning: ICLFORGE_DECRYPTION_KEYS, line 1") != std::string::npos);
    CHECK_FALSE(names_a_key(run.report));
}
