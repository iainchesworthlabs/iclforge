#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <numbers>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "iclforge/ac3/io/wav.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/decoder/config.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/ac4/decoder/frame.hpp"
#include "iclforge/ac4/decoder/presentation.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "platform/process.hpp"

// `forge cut`, `cat`, `metadata` and `normalize` of AC-4 streams: this project's encodes, and the
// streams of the Dolby encoder (DEE) in testdata/external-baseline, which send syntax ours does
// not. The proof for the audio is the frames themselves or their decode: a cut's bytes are the
// input's, a metadata edit decodes to the input's samples. ICLFORGE_CLI_EXE and
// ICLFORGE_EXTERNAL_BASELINE_DIR come from apps/forge/cli/tests/CMakeLists.txt.

namespace fs = std::filesystem;
namespace ac4 = iclforge::ac4;

namespace {

constexpr int kExitUsage = 1;
constexpr int kExitInput = 2;

fs::path scratch_dir() {
    auto dir = fs::path{ICLFORGE_TEST_SCRATCH_DIR} /
               ("cli_ac4_tools_" + iclforge::test::platform::process_id());
    fs::create_directories(dir);
    return dir;
}

std::string quoted(const fs::path& path) {
    return "\"" + path.string() + "\"";
}

std::string read_text(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

struct Run {
    int code = 0;
    std::string log;
};

Run run_cli(const std::string& args) {
    const fs::path log = scratch_dir() / "log.txt";
    const std::string command =
        "\"" + std::string(ICLFORGE_CLI_EXE) + "\" " + args + " > " + quoted(log) + " 2>&1";
    const int code = iclforge::test::platform::run_shell(command);
    return {.code = code, .log = read_text(log)};
}

std::vector<std::byte> read_bytes(const fs::path& path) {
    const std::string raw = read_text(path);
    std::vector<std::byte> bytes(raw.size());
    std::ranges::transform(raw, bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
    return bytes;
}

void write_bytes(const fs::path& path, std::span<const std::byte> bytes) {
    std::ofstream out{path, std::ios::binary};
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

// Tones with noise under them, `gain` full scale at most.
fs::path make_wav(const std::string& name, int channels, double seconds, double gain) {
    const fs::path path = scratch_dir() / (name + ".wav");
    std::mt19937 random(17);
    std::uniform_real_distribution<double> noise(-0.3, 0.3);
    const auto frames = static_cast<std::size_t>(48000.0 * seconds);
    std::vector<std::vector<float>> pcm(static_cast<std::size_t>(channels));
    for (std::size_t c = 0; c < pcm.size(); ++c) {
        pcm[c].resize(frames);
        for (std::size_t i = 0; i < frames; ++i) {
            const double tone = 0.6 * std::sin(2.0 * std::numbers::pi * 200.0 *
                                               static_cast<double>((c + 1) * i) / 48000.0);
            pcm[c][i] = static_cast<float>(gain * (tone + noise(random)));
        }
    }
    REQUIRE(iclforge::ac3::io::write_wav_f32(path.string(), pcm, 48000));
    return path;
}

fs::path encode(const std::string& name, const fs::path& wav, const std::string& options) {
    const fs::path out = scratch_dir() / (name + ".ac4");
    const Run run = run_cli("ac4-encode " + quoted(wav) + " " + quoted(out) + " " + options);
    INFO(run.log);
    REQUIRE(run.code == 0);
    return out;
}

ac4::ScanResult scan_whole(const std::vector<std::byte>& stream) {
    auto scan = ac4::scan(stream);
    REQUIRE_FALSE(scan.stopped_at.has_value());
    REQUIRE_FALSE(scan.frames.empty());
    for (const ac4::SyncFrame& frame : scan.frames) {
        REQUIRE(frame.crc_ok.value_or(true));
    }
    return scan;
}

int counter_of(const ac4::SyncFrame& frame) {
    return ac4::parse_raw_frame(frame.raw_ac4_frame)->toc.sequence_counter;
}

struct Decoded {
    std::vector<std::vector<float>> channels;
    std::vector<ac4::PresentationMetadata> metadata;  // after each frame
    std::size_t frames_out = 0;
};

Decoded decode(const std::vector<std::byte>& stream, std::size_t presentation = 0) {
    ac4::DecoderConfig config;
    config.presentation.index = presentation;
    ac4::Decoder decoder(config);
    Decoded out;
    for (const ac4::SyncFrame& frame : scan_whole(stream).frames) {
        const auto pcm = decoder.decode(frame.raw_ac4_frame);
        INFO(decoder.refusal_reason());
        REQUIRE(pcm.has_value());
        out.metadata.push_back(decoder.metadata());
        if (!pcm->has_value()) {
            continue;
        }
        ++out.frames_out;
        out.channels.resize((*pcm)->channels.size());
        for (std::size_t c = 0; c < out.channels.size(); ++c) {
            const auto& from = (*pcm)->channels[c];
            out.channels[c].insert(out.channels[c].end(), from.begin(), from.end());
        }
    }
    return out;
}

// The start of a content signature, which is all that tells one from junk after the frames.
std::vector<std::byte> with_signature(std::vector<std::byte> stream) {
    for (const int b : {0x08, 0x00, 0x01, 0, 0, 0, 1, 0x08, 0x00, 0x02, 0, 0, 0, 1, 0, 0}) {
        stream.push_back(static_cast<std::byte>(b));
    }
    return stream;
}

const fs::path kDee = fs::path{ICLFORGE_EXTERNAL_BASELINE_DIR};

}  // namespace

TEST_CASE("an AC-4 cut starts at an I-frame and is the input's frames",
          "[cli][ac4][stream-tools]") {
    const fs::path in = encode("cut_in", make_wav("cut_in", 2, 5.0, 0.5), "128");
    const fs::path out = scratch_dir() / "cut_out.ac4";
    const Run run = run_cli("cut " + quoted(in) + " " + quoted(out) + " 1.3 2");
    INFO(run.log);
    REQUIRE(run.code == 0);
    CHECK(
        run.log.contains("started at the first I-frame at or after 1.300 s: frame 48 at 2.048 s"));

    const auto whole = read_bytes(in);
    const auto part = read_bytes(out);
    const auto frames = scan_whole(whole).frames;
    // 2 s is 46.9 frames of 2 048 samples.
    REQUIRE(scan_whole(part).frames.size() == 47);
    const auto from = static_cast<std::ptrdiff_t>(frames[48].offset);
    CHECK(std::ranges::equal(
        part, std::span(whole).subspan(static_cast<std::size_t>(from), part.size())));

    // It decodes from its first frame, and once the overlap of that frame is past, to the input's
    // own samples.
    const Decoded all = decode(whole);
    const Decoded cut = decode(part);
    CHECK(cut.frames_out == 47);
    const std::size_t skip = 4 * 2048;
    const std::size_t at = 48 * 2048;
    REQUIRE(cut.channels.size() == 2);
    for (std::size_t c = 0; c < 2; ++c) {
        double worst = 0.0;
        for (std::size_t i = skip; i < cut.channels[c].size(); ++i) {
            worst = std::max(worst, std::abs(static_cast<double>(cut.channels[c][i]) -
                                             static_cast<double>(all.channels[c][at + i])));
        }
        CHECK(worst < 1e-4);
    }

    CHECK(run_cli("cut " + quoted(in) + " " + quoted(out) + " 4.99")
              .log.contains("a cut can start only at one (the last is at 4.096 s)"));
    CHECK(run_cli("cut " + quoted(in) + " " + quoted(out) + " 60").code == kExitUsage);
    const Run option = run_cli("cut " + quoted(in) + " " + quoted(out) + " 0 1 dialnorm=20");
    CHECK(option.code == kExitUsage);
    CHECK(option.log.contains("does not apply dialnorm=20 to AC-4"));
}

TEST_CASE("cut reads its stream from standard input", "[cli][ac4][stream-tools]") {
    // The codec is told from the same bytes that are cut: a second read would find none.
    const fs::path wav = make_wav("stdin", 2, 1.0, 0.4);
    const fs::path ac3 = scratch_dir() / "stdin.ac3";
    REQUIRE(run_cli("encode " + quoted(wav) + " " + quoted(ac3)).code == 0);
    for (const fs::path& in : {ac3, encode("stdin", wav, "128")}) {
        const fs::path out = scratch_dir() / "stdin_out";
        const Run run = run_cli("cut - " + quoted(out) + " < " + quoted(in));
        INFO(run.log);
        REQUIRE(run.code == 0);
        CHECK(read_bytes(out) == read_bytes(in));
    }
}

TEST_CASE("an AC-4 join marks each later input as a splice", "[cli][ac4][stream-tools]") {
    const fs::path a = encode("cat_a", make_wav("cat_a", 2, 2.0, 0.5), "128");
    const fs::path whole = encode("cat_b", make_wav("cat_b", 2, 4.0, 0.2), "128");
    // An extract, whose first frame's counter is not 0 already.
    const fs::path b = scratch_dir() / "cat_b_part.ac4";
    REQUIRE(run_cli("cut " + quoted(whole) + " " + quoted(b) + " 1").code == 0);
    const fs::path out = scratch_dir() / "cat_out.ac4";
    const Run run = run_cli("cat " + quoted(out) + " " + quoted(a) + " " + quoted(b));
    INFO(run.log);
    REQUIRE(run.code == 0);

    const auto first = read_bytes(a);
    const auto second = read_bytes(b);
    const auto joined = read_bytes(out);
    const auto a_frames = scan_whole(first).frames;
    const auto b_frames = scan_whole(second).frames;
    const auto frames = scan_whole(joined).frames;  // every CRC, the seam's among them
    REQUIRE(frames.size() == a_frames.size() + b_frames.size());
    REQUIRE(counter_of(b_frames.front()) != 0);
    CHECK(counter_of(frames[a_frames.size()]) == 0);
    CHECK(counter_of(frames[a_frames.size() + 1]) == counter_of(b_frames[1]));
    // Only the seam's frame differs, in its counter and its CRC.
    REQUIRE(joined.size() == first.size() + second.size());
    std::size_t differ = 0;
    for (std::size_t i = 0; i < joined.size(); ++i) {
        differ += joined[i] != (i < first.size() ? first[i] : second[i - first.size()]) ? 1U : 0U;
    }
    CHECK(differ >= 1);
    CHECK(differ <= 4);
    CHECK(decode(joined).frames_out == frames.size());

    const fs::path surround = encode("cat_51", make_wav("cat_51", 6, 1.0, 0.5), "256");
    const Run mismatch = run_cli("cat " + quoted(out) + " " + quoted(a) + " " + quoted(surround));
    CHECK(mismatch.code == kExitUsage);
    CHECK(mismatch.log.contains("channel_mode"));
    // Frames from the middle of a stream, which no decoder can start at.
    const fs::path middle = scratch_dir() / "cat_middle.ac4";
    write_bytes(middle, std::span(first).subspan(a_frames[1].offset));
    const Run headless = run_cli("cat " + quoted(out) + " " + quoted(a) + " " + quoted(middle));
    CHECK(headless.code == kExitUsage);
    CHECK(headless.log.contains("does not open with an I-frame"));
    // Either way round, one codec to a join.
    const fs::path ac3 = scratch_dir() / "cat.ac3";
    REQUIRE(run_cli("encode " + quoted(scratch_dir() / "cat_a.wav") + " " + quoted(ac3)).code == 0);
    CHECK(run_cli("cat " + quoted(out) + " " + quoted(a) + " " + quoted(ac3))
              .log.contains("is not an AC-4 stream"));
    CHECK(run_cli("cat " + quoted(out) + " " + quoted(ac3) + " " + quoted(a))
              .log.contains("the first input is not AC-4"));
}

TEST_CASE("AC-4 metadata edits write over what the stream sends and nothing else",
          "[cli][ac4][stream-tools]") {
    const fs::path in = encode("meta_in", make_wav("meta_in", 6, 2.0, 0.4),
                               "256 dialnorm=20 drc=film-light lorocmixlev=-3 lorosurmixlev=-3 "
                               "ltrtcmixlev=-3 ltrtsurmixlev=-6 lfemix=0.5 dmixmod=ltrt "
                               "loro-correction=1 ltrt-correction=0.5");
    const fs::path out = scratch_dir() / "meta_out.ac4";
    const Run run = run_cli("metadata " + quoted(in) + " " + quoted(out) +
                            " dialnorm=17.25 drc=speech lorocmixlev=0 lorosurmixlev=-1.5 "
                            "ltrtcmixlev=+1.5 ltrtsurmixlev=off lfemix=-3.5 dmixmod=loro "
                            "loro-correction=-2 ltrt-correction=7.5");
    INFO(run.log);
    REQUIRE(run.code == 0);
    CHECK(run.log.contains("dialnorm  -20 dBFS -> -17.25 dBFS"));
    CHECK(run.log.contains("drc  film-light -> speech"));

    const auto before = read_bytes(in);
    const auto after = read_bytes(out);
    CHECK(after.size() == before.size());
    const Decoded was = decode(before);
    const Decoded is = decode(after);
    CHECK(is.channels == was.channels);
    for (const ac4::PresentationMetadata& m : is.metadata) {
        REQUIRE(m.loudness.dialnorm_dbfs == -17.25);
    }
    REQUIRE(is.metadata.back().downmix.has_value());
    const ac4::DownmixInfo& d = *is.metadata.back().downmix;
    CHECK(d.preferred == ac4::DownmixInfo::Preferred::kLoRo);
    CHECK(d.lfe_db == -3.5);

    // Back again, and the stream is the one it was: no other bit moved.
    const fs::path back = scratch_dir() / "meta_back.ac4";
    REQUIRE(run_cli("metadata " + quoted(out) + " " + quoted(back) +
                    " dialnorm=20 drc=film-light lorocmixlev=-3 lorosurmixlev=-3 ltrtcmixlev=-3 "
                    "ltrtsurmixlev=-6 lfemix=0.5 dmixmod=ltrt loro-correction=1 "
                    "ltrt-correction=0.5")
                .code == 0);
    CHECK(read_bytes(back) == before);
}

TEST_CASE("AC-4 metadata refuses what it cannot write", "[cli][ac4][stream-tools]") {
    const fs::path in = encode("refuse_in", make_wav("refuse_in", 2, 1.0, 0.4), "128");
    const fs::path out = scratch_dir() / "refuse_out.ac4";
    const std::string files = "metadata " + quoted(in) + " " + quoted(out);
    const auto refused = [&](const std::string& options, const std::string& says) {
        const Run run = run_cli(files + " " + options);
        INFO(options << ": " << run.log);
        CHECK(run.code == kExitUsage);
        CHECK(run.log.contains(says));
        CHECK_FALSE(fs::exists(out));
    };
    refused("", "nothing to change");
    refused("dialnorm=20 compr=3", "does not apply compr=3 to AC-4");
    refused("dialnorm=20 insert", "does not apply insert to AC-4");
    refused("dialnorm=20.1", "in steps of 0.25");
    refused("dialnorm=auto", "forge normalize");
    // A stereo programme sends no downmix.
    refused("dialnorm=20 lorocmixlev=0", "sends no loro_centre_mixgain");
    refused("lfemix=off", "cannot take it out");

    // The second presentation is only in the later frames, and sends no downmix either.
    const fs::path surround = make_wav("refuse_surround", 6, 1.0, 0.4);
    auto joined = read_bytes(encode("refuse_one", surround, "256 lorocmixlev=-3"));
    const auto two = read_bytes(
        encode("refuse_two", surround,
               "384 lorocmixlev=-3 substream1-content=music-and-effects substream2=" +
                   quoted(scratch_dir() / "refuse_in.wav") +
                   " substream2-content=dialogue presentation1=1 presentation2=2"));
    joined.insert(joined.end(), two.begin(), two.end());
    const fs::path gains = scratch_dir() / "refuse_gains.ac4";
    write_bytes(gains, joined);
    const Run gained = run_cli("metadata " + quoted(gains) + " " + quoted(out) +
                               " dialnorm=20 lorocmixlev=0");
    INFO(gained.log);
    CHECK(gained.code == kExitUsage);
    CHECK(gained.log.contains("presentation 1 sends no loro_centre_mixgain"));
    CHECK_FALSE(fs::exists(out));

    // AC-4's own values on an AC-3 stream, which would otherwise be dropped.
    const fs::path ac3 = scratch_dir() / "refuse.ac3";
    const fs::path ac3_out = scratch_dir() / "refuse_out.ac3";
    REQUIRE(run_cli("encode " + quoted(scratch_dir() / "refuse_in.wav") + " " + quoted(ac3)).code ==
            0);
    const std::string ac3_files = "metadata " + quoted(ac3) + " " + quoted(ac3_out);
    CHECK(run_cli(ac3_files + " dialnorm=20").code == 0);
    CHECK(run_cli(ac3_files + " dialnorm=20.25").log.contains("a whole number from 1 to 31"));
    const Run drc = run_cli(ac3_files + " dialnorm=20 drc=speech");
    CHECK(drc.code == kExitUsage);
    CHECK(drc.log.contains("in an AC-4 stream only"));

    // A damaged frame would get a CRC that says it is sound.
    auto damaged = read_bytes(in);
    damaged[damaged.size() / 2] ^= std::byte{0x10};
    const fs::path bad = scratch_dir() / "refuse_bad.ac4";
    write_bytes(bad, damaged);
    const Run crc = run_cli("metadata " + quoted(bad) + " " + quoted(out) + " dialnorm=20");
    CHECK(crc.code == kExitInput);
    CHECK_FALSE(fs::exists(out));
}

TEST_CASE("each AC-4 presentation is normalised to its own loudness", "[cli][ac4][stream-tools]") {
    const fs::path bed = make_wav("norm_bed", 2, 2.0, 0.05);
    const fs::path speech = make_wav("norm_speech", 2, 2.0, 0.5);
    const fs::path in =
        encode("norm_in", bed,
               "256 substream1-content=music-and-effects substream2=" + quoted(speech) +
                   " substream2-content=dialogue presentation1=1,2 presentation1-config=0 "
                   "presentation2=1");
    const fs::path out = scratch_dir() / "norm_out.ac4";
    const Run run = run_cli("normalize " + quoted(in) + " " + quoted(out));
    INFO(run.log);
    REQUIRE(run.code == 0);
    const auto before = read_bytes(in);
    const auto after = read_bytes(out);
    std::vector<double> levels;
    for (const std::size_t p : {std::size_t{0}, std::size_t{1}}) {
        const Decoded is = decode(after, p);
        CHECK(is.channels == decode(before, p).channels);
        levels.push_back(is.metadata.back().loudness.dialnorm_dbfs.value());
        const Run loudness =
            run_cli("loudness " + quoted(out) + " presentation=" + std::to_string(p));
        INFO(loudness.log);
        CHECK(loudness.code == 0);
    }
    // The bed alone is 20 dB under the speech, and quieter than the mix by about that.
    CHECK(levels[0] - levels[1] == Catch::Approx(20.0).margin(1.5));
}

TEST_CASE("the Dolby encoder's AC-4 streams are cut, joined and edited",
          "[cli][ac4][stream-tools]") {
    const fs::path out = scratch_dir() / "dee_out.ac4";
    std::size_t streams = 0;
    for (const auto& entry : fs::directory_iterator(kDee)) {
        const fs::path in = entry.path() / "dee.ac4";
        if (!fs::exists(in)) {
            continue;
        }
        ++streams;
        INFO(in.string());
        const auto before = read_bytes(in);
        Run run = run_cli("metadata " + quoted(in) + " " + quoted(out) + " dialnorm=10.5");
        INFO(run.log);
        REQUIRE(run.code == 0);
        const Decoded is = decode(read_bytes(out));
        CHECK(is.channels == decode(before).channels);
        CHECK(std::ranges::all_of(is.metadata, [](const ac4::PresentationMetadata& m) {
            return m.loudness.dialnorm_dbfs == -10.5;
        }));
        run = run_cli("cat " + quoted(out) + " " + quoted(in) + " " + quoted(in));
        INFO(run.log);
        REQUIRE(run.code == 0);
        CHECK(scan_whole(read_bytes(out)).frames.size() == 2 * scan_whole(before).frames.size());
    }
    CHECK(streams >= 16);
}

TEST_CASE("a cut in the efficient high frame rate mode keeps whole units",
          "[cli][ac4][stream-tools]") {
    const fs::path in =
        encode("hfr_in", make_wav("hfr_in", 2, 2.0, 0.4), "128 frame-rate=100 experimental=hfr-4");
    const fs::path out = scratch_dir() / "hfr_out.ac4";
    const Run run = run_cli("cut " + quoted(in) + " " + quoted(out) + " 0.5 0.05");
    INFO(run.log);
    REQUIRE(run.code == 0);
    const auto part = read_bytes(out);
    const auto frames = scan_whole(part).frames;
    CHECK(frames.size() == 8);  // 0.05 s is 5 frames, and a unit is 4
    CHECK(counter_of(frames.front()) % 4 == 0);
    CHECK(decode(part).frames_out == 2);

    const fs::path joined = scratch_dir() / "hfr_joined.ac4";
    REQUIRE(run_cli("cat " + quoted(joined) + " " + quoted(in) + " " + quoted(out)).code == 0);
    const auto all = read_bytes(joined);
    CHECK(decode(all).frames_out == scan_whole(all).frames.size() / 4);

    const Run edit = run_cli("metadata " + quoted(in) + " " + quoted(out) + " dialnorm=20");
    CHECK(edit.code == kExitUsage);
    CHECK(edit.log.contains("efficient high frame rate mode"));
}

TEST_CASE("a content signature is not copied to a stream it does not cover",
          "[cli][ac4][stream-tools]") {
    const fs::path plain = encode("sig_in", make_wav("sig_in", 2, 1.0, 0.4), "128");
    const auto frames = read_bytes(plain);
    const fs::path in = scratch_dir() / "sig_signed.ac4";
    write_bytes(in, with_signature(frames));
    const fs::path out = scratch_dir() / "sig_out.ac4";
    for (const std::string& args : {"cut " + quoted(in) + " " + quoted(out),
                                    "cat " + quoted(out) + " " + quoted(in) + " " + quoted(in),
                                    "metadata " + quoted(in) + " " + quoted(out) + " dialnorm=20",
                                    "normalize " + quoted(in) + " " + quoted(out)}) {
        const Run run = run_cli(args);
        INFO(args << "\n" << run.log);
        REQUIRE(run.code == 0);
        CHECK(run.log.contains("is not copied"));
        const auto written = read_bytes(out);
        CHECK(written.size() == (args.starts_with("cat") ? 2 : 1) * frames.size());
        (void)scan_whole(written);
    }
    // Anything else after the frames is not part of a stream.
    auto junk = frames;
    junk.insert(junk.end(), 20, std::byte{0x55});
    write_bytes(in, junk);
    CHECK(run_cli("cut " + quoted(in) + " " + quoted(out)).code == kExitInput);
}
