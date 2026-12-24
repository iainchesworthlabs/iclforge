#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/meta/bsi.hpp"
#include "iclforge/dsp/resampler.hpp"
#include "iclforge/lyrics/lyrics.hpp"
#include "item_loader.hpp"
#include "performance_stream.hpp"
#include "take_recorder.hpp"

// apps/hearth/engine/src/performance_stream.*: a take and the song it was sung to, as one karaoke
// stream. The song is the repository's own karaoke example, and the take is its lead vocal, sung
// quietly: what comes back can then be held against the example itself.

namespace {

namespace fs = std::filesystem;
namespace ac3 = iclforge::ac3;
using iclforge::hearth::PerformanceStreamRequest;
using iclforge::hearth::save_performance_stream;
using iclforge::hearth::SungPart;

const fs::path kSong = fs::path{ICLFORGE_KARAOKE_EXAMPLE_DIR} / "auld-lang-syne.ac3";
constexpr std::uint32_t kRate = 48000;

class Folder {
   public:
    Folder() {
        static int n = 0;
        path_ = fs::temp_directory_path() /
                ("iclforge-performance-test-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
                 std::to_string(n++));
        fs::create_directories(path_);
    }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    [[nodiscard]] fs::path operator/(const char* name) const { return path_ / name; }
    [[nodiscard]] std::size_t files() const {
        return static_cast<std::size_t>(
            std::distance(fs::directory_iterator(path_), fs::directory_iterator{}));
    }

   private:
    fs::path path_;
};

struct Coded {
    ac3::Acmod acmod = ac3::Acmod::k2_0;
    bool karaoke = false;
    int dialnorm = 0;
    std::uint32_t rate = 0;
    std::vector<std::vector<float>> channels;
};

// A stream's channels as they are coded.
Coded decode(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> chars((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto frames = ac3::split_frames(std::as_bytes(std::span(chars)));
    REQUIRE(frames.has_value());
    REQUIRE_FALSE(frames->empty());
    Coded out;
    ac3::FrameDecoder decoder{ac3::DecoderConfig{}};
    for (const auto& frame : *frames) {
        const auto decoded = decoder.decode_frame(frame);
        REQUIRE(decoded.has_value());
        out.acmod = decoded->acmod;
        out.karaoke = ac3::meta::is_karaoke(decoded->info.bsmod, decoded->acmod);
        out.dialnorm = decoded->dialnorm;
        out.rate = ac3::sample_rate_hz(decoded->sample_rate);
        out.channels.resize(decoded->channels.size());
        for (std::size_t c = 0; c < out.channels.size(); ++c) {
            out.channels[c].insert(out.channels[c].end(), decoded->channels[c].begin(),
                                   decoded->channels[c].end());
        }
    }
    return out;
}

// A take of `samples`, as Hearth records one.
fs::path record(const fs::path& file, std::span<const float> samples, std::uint32_t rate = kRate) {
    iclforge::hearth::TakeRecorder recorder;
    REQUIRE(recorder.begin(file, rate).has_value());
    REQUIRE(recorder.write(samples));
    REQUIRE(recorder.finish({}).has_value());
    return file;
}

double power(std::span<const float> samples) {
    double sum = 0.0;
    for (const float sample : samples) {
        sum += static_cast<double>(sample) * static_cast<double>(sample);
    }
    return samples.empty() ? 0.0 : sum / static_cast<double>(samples.size());
}

// How far `made` is from `gain` times `wanted`, in dB under it.
double snr_db(std::span<const float> made, std::span<const float> wanted, double gain = 1.0) {
    double error = 0.0;
    double signal = 0.0;
    const std::size_t count = std::min(made.size(), wanted.size());
    for (std::size_t i = 0; i < count; ++i) {
        const double w = static_cast<double>(wanted[i]) * gain;
        const double d = static_cast<double>(made[i]) - w;
        error += d * d;
        signal += w * w;
    }
    return 10.0 * std::log10(signal / std::max(error, 1e-30));
}

std::span<const float> part(const std::vector<float>& samples, double from, double to,
                            std::uint32_t rate = kRate) {
    const auto a = static_cast<std::size_t>(from * rate);
    const auto b = std::min(static_cast<std::size_t>(to * rate), samples.size());
    return std::span<const float>(samples).subspan(a, b - a);
}

}  // namespace

TEST_CASE("performance stream: a take replaces the vocal it was sung for, where it was sung",
          "[hearth][performance-stream]") {
    const Coded song = decode(kSong);
    REQUIRE(song.acmod == ac3::Acmod::k3_2);
    // The lead vocal from 2 s to 9 s, 20 dB down.
    std::vector<float> sung;
    for (const float sample : part(song.channels[3], 2.0, 9.0)) {
        sung.push_back(sample * 0.1F);
    }
    const Folder folder;
    PerformanceStreamRequest request;
    request.item_path = kSong.string();
    request.take = record(folder / "take.flac", sung);
    request.item_start_ms = 2000;
    request.out = folder / "mine.ac3";
    double last = 0.0;
    const auto saved = save_performance_stream(
        request, iclforge::hearth::ui::make_file_item_loader(), nullptr, [&](double progress) {
            CHECK(progress >= last);
            CHECK(progress <= 1.0);
            last = progress;
        });
    REQUIRE(saved.has_value());
    CHECK(last == Catch::Approx(1.0));
    CHECK(saved->mode == "3/2");

    const Coded made = decode(request.out);
    CHECK(made.acmod == ac3::Acmod::k3_2);
    CHECK(made.karaoke);
    CHECK(made.dialnorm == song.dialnorm);
    REQUIRE(made.channels.size() == song.channels.size());
    // The backing, the guide and the other vocal are the song's, in the same place to the sample.
    for (const std::size_t channel : {0U, 1U, 2U, 4U}) {
        INFO("channel " << channel);
        CHECK(snr_db(part(made.channels[channel], 0.5, 15.0), part(song.channels[channel], 0.5, 15.0)) > 15.0);
    }
    // The voice is there from 2 s to 9 s alone, and brought back to about the level of the vocal it
    // replaces.
    CHECK(power(part(made.channels[3], 0.0, 1.95)) < 1e-9);
    CHECK(power(part(made.channels[3], 9.1, 15.0)) < 1e-9);
    const double gain = std::pow(10.0, saved->voice_gain_db / 20.0) * 0.1;
    CHECK(20.0 * std::log10(gain) == Catch::Approx(0.0).margin(2.0));
    CHECK(snr_db(part(made.channels[3], 2.1, 8.9), part(song.channels[3], 2.1, 8.9), gain) > 15.0);

    // The song's words are the performance's.
    CHECK(saved->lyrics == folder / "mine.lrc");
    const auto words = iclforge::lyrics::read_lyrics(saved->lyrics);
    REQUIRE(words.has_value());
    CHECK(words->title == "Auld Lang Syne");
    // The take, its description, the stream and the words, and nothing else.
    CHECK(folder.files() == 4);
}

TEST_CASE("performance stream: a take scored against vocal 2 replaces vocal 2",
          "[hearth][performance-stream]") {
    CHECK(iclforge::hearth::sung_part("vocal 2 (V2)") == SungPart::kVocal2);
    CHECK(iclforge::hearth::sung_part("vocal 1 (V1)") == SungPart::kVocal1);
    CHECK(iclforge::hearth::sung_part("the melody guide (M)") == SungPart::kVocal1);

    const Coded song = decode(kSong);
    const Folder folder;
    PerformanceStreamRequest request;
    request.item_path = kSong.string();
    // Begun a second before the song did: the first second is not in it.
    std::vector<float> sung(kRate, 0.25F);
    sung.insert(sung.end(), song.channels[3].begin(), song.channels[3].begin() + (4 * kRate));
    request.take = record(folder / "take.flac", sung);
    request.item_start_ms = -1000;
    request.part = SungPart::kVocal2;
    request.out = folder / "mine.ac3";
    const auto saved = save_performance_stream(request, iclforge::hearth::ui::make_file_item_loader());
    REQUIRE(saved.has_value());
    const Coded made = decode(request.out);
    CHECK(snr_db(part(made.channels[3], 0.5, 15.0), part(song.channels[3], 0.5, 15.0)) > 15.0);
    const double gain = std::pow(10.0, saved->voice_gain_db / 20.0);
    CHECK(snr_db(part(made.channels[4], 0.5, 3.9), part(song.channels[3], 0.5, 3.9), gain) > 15.0);
}

TEST_CASE("performance stream: a song that is not karaoke is the backing, and the take is its vocal",
          "[hearth][performance-stream]") {
    // The example's backing alone as a stereo programme at 44.1 kHz, and the voice recorded at 48.
    const Coded song = decode(kSong);
    const std::array<std::vector<float>, 2> backing = {
        iclforge::dsp::resample(song.channels[0], kRate, 44100),
        iclforge::dsp::resample(song.channels[2], kRate, 44100)};
    const Folder folder;
    const fs::path stereo = folder / "song.ac3";
    {
        ac3::EncoderConfig config;
        config.sample_rate = ac3::SampleRate::k44100;
        config.bitrate_kbps = 384;
        ac3::FrameEncoder encoder(config);
        std::ofstream out(stereo, std::ios::binary);
        for (std::size_t at = 0; at + 1536 <= backing[0].size(); at += 1536) {
            const std::array<std::span<const float>, 2> frame = {
                std::span<const float>(backing[0]).subspan(at, 1536),
                std::span<const float>(backing[1]).subspan(at, 1536)};
            const auto bytes = encoder.encode_frame(frame);
            REQUIRE(bytes.has_value());
            out.write(reinterpret_cast<const char*>(bytes->data()),
                      static_cast<std::streamsize>(bytes->size()));
        }
    }
    const Coded original = decode(stereo);
    const auto voice = part(song.channels[3], 0.0, 6.0);
    PerformanceStreamRequest request;
    request.item_path = stereo.string();
    request.take = record(folder / "take.flac", voice);
    request.item_start_ms = 1000;
    request.out = folder / "mine.ac3";
    const auto saved = save_performance_stream(request, iclforge::hearth::ui::make_file_item_loader());
    REQUIRE(saved.has_value());
    CHECK(saved->mode == "2/1");
    CHECK(saved->lyrics.empty());
    const Coded made = decode(request.out);
    CHECK(made.acmod == ac3::Acmod::k2_1);
    CHECK(made.karaoke);
    CHECK(made.rate == 44100);
    REQUIRE(made.channels.size() == 3);
    CHECK(snr_db(part(made.channels[0], 0.5, 14.0, 44100), part(original.channels[0], 0.5, 14.0, 44100)) > 15.0);
    CHECK(snr_db(part(made.channels[1], 0.5, 14.0, 44100), part(original.channels[1], 0.5, 14.0, 44100)) > 15.0);
    const std::vector<float> wanted =
        iclforge::dsp::resample(std::vector<float>(voice.begin(), voice.end()), kRate, 44100);
    const double gain = std::pow(10.0, saved->voice_gain_db / 20.0);
    CHECK(snr_db(part(made.channels[2], 1.1, 6.9, 44100), part(wanted, 0.1, 5.9, 44100), gain) > 15.0);
}

TEST_CASE("performance stream: what cannot be made says why and leaves nothing behind",
          "[hearth][performance-stream]") {
    const Folder folder;
    const auto loader = iclforge::hearth::ui::make_file_item_loader();
    PerformanceStreamRequest request;
    request.item_path = kSong.string();
    request.take = folder / "none.flac";
    request.out = folder / "mine.ac3";
    CHECK_FALSE(save_performance_stream(request, loader).has_value());
    std::ofstream(folder / "other.flac") << std::string(100, 'x');
    request.take = folder / "other.flac";
    CHECK_FALSE(save_performance_stream(request, loader).has_value());

    request.take = record(folder / "take.flac", std::vector<float>(kRate, 0.1F));
    request.item_path = (folder / "gone.ac3").string();
    const auto gone = save_performance_stream(request, loader);
    REQUIRE_FALSE(gone.has_value());
    CHECK(gone.error().find("cannot be opened") != std::string::npos);

    // Cancelled part of the way through writing.
    request.item_path = kSong.string();
    std::atomic<bool> cancel{false};
    const auto stopped = save_performance_stream(request, loader, &cancel, [&](double progress) {
        if (progress > 0.5) {
            cancel = true;
        }
    });
    REQUIRE_FALSE(stopped.has_value());
    CHECK(folder.files() == 3);
}
