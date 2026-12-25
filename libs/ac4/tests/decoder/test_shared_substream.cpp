// One substream that two substream groups name with different channel modes. The case writes its
// streams with assemble_frame(), which is internal: ../CMakeLists.txt adds this file only where the
// tests link the static library.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "encoder/frame/toc_writer.hpp"

namespace {

namespace fs = std::filesystem;

std::vector<std::byte> read_stream(const std::string& leg) {
    const fs::path path = fs::path{ICLFORGE_GOLDEN_EXTERNAL_BASELINE_DIR} / leg / "dee.ac4";
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        bytes[i] = static_cast<std::byte>(raw[i]);
    }
    return bytes;
}

// Each sync frame's raw_ac4_frame, copied so a test can alter it.
std::vector<std::vector<std::byte>> raw_frames(const std::vector<std::byte>& stream) {
    std::vector<std::vector<std::byte>> frames;
    const auto scanned = iclforge::ac4::scan(stream);
    for (const iclforge::ac4::SyncFrame& frame : scanned.frames) {
        frames.emplace_back(frame.raw_ac4_frame.begin(), frame.raw_ac4_frame.end());
    }
    return frames;
}

// Whether the frame's single channel-coded substream is an I-frame
// (b_audio_ndot).
bool is_iframe(const std::vector<std::byte>& frame) {
    const auto parsed = iclforge::ac4::parse_raw_frame(frame);
    REQUIRE(parsed.has_value());
    const auto& chan = parsed->toc.substream_groups.at(0).substreams.at(0).chan;
    REQUIRE(chan.has_value());
    return !chan->b_iframe.empty() && chan->b_iframe.front();
}

struct Decoded {
    std::vector<std::vector<float>> channels;
    std::vector<std::size_t> lengths;
    std::size_t nothing = 0;  // frames that returned no output
};

Decoded decode_frames(iclforge::ac4::Decoder& decoder,
                      std::span<const std::vector<std::byte>> frames) {
    Decoded out;
    for (const std::vector<std::byte>& frame : frames) {
        const auto decoded = decoder.decode(frame);
        INFO(decoder.refusal_reason());
        REQUIRE(decoded.has_value());
        if (!decoded->has_value()) {
            ++out.nothing;
            continue;
        }
        const iclforge::ac4::DecodedFrame& pcm = **decoded;
        if (out.channels.empty()) {
            out.channels.resize(pcm.channels.size());
        }
        REQUIRE(pcm.channels.size() == out.channels.size());
        for (std::size_t c = 0; c < pcm.channels.size(); ++c) {
            out.channels[c].insert(out.channels[c].end(), pcm.channels[c].begin(),
                                   pcm.channels[c].end());
        }
        out.lengths.push_back(pcm.channels.front().size());
    }
    return out;
}

// The largest difference between two decodes over `count` samples of every
// channel, `a` from sample `a_first` and `b` from `b_first`.
float peak_difference(const std::vector<std::vector<float>>& a, std::size_t a_first,
                      const std::vector<std::vector<float>>& b, std::size_t b_first,
                      std::size_t count) {
    REQUIRE(a.size() == b.size());
    float peak = 0.0F;
    for (std::size_t c = 0; c < a.size(); ++c) {
        REQUIRE(a_first + count <= a[c].size());
        REQUIRE(b_first + count <= b[c].size());
        for (std::size_t n = 0; n < count; ++n) {
            peak = std::max(peak, std::abs(a[c][a_first + n] - b[c][b_first + n]));
        }
    }
    return peak;
}

}  // namespace

TEST_CASE("a substream one group names as stereo is stereo in a group that names it 0b1111001",
          "[ac4][decoder][pcm]") {
    // FFmpeg's FATE sample ac4/presentations.ac4 has a stereo presentation and a second one, not of
    // presentation_version 2, whose group gives the same substream channel_mode 0b1111001 (7.1:
    // 3/4/0.1 in Table 56). The substream holds one channel element, so one of the codes is immersive
    // stereo's (libs/ac4/ERRATA.md). Here DEE's stereo substream is named by two groups that way, in
    // both orders, and each presentation decodes to the samples of the stream DEE wrote.
    const auto frames = raw_frames(read_stream("ac4-20-music-192"));
    constexpr std::size_t kFrames = 30;
    REQUIRE(frames.size() > kFrames);
    const bool stereo_first = GENERATE(true, false);
    CAPTURE(stereo_first);
    std::vector<std::vector<std::byte>> shared;
    for (const std::vector<std::byte>& frame : std::span(frames).first(kFrames)) {
        const auto parsed = iclforge::ac4::parse_raw_frame(frame);
        REQUIRE(parsed.has_value());
        const auto& presentation = parsed->toc.presentations_v1.at(0);
        const auto& chan = parsed->toc.substream_groups.at(0).substreams.at(0).chan;
        REQUIRE(presentation.presentation_substream_index.has_value());
        REQUIRE(chan.has_value());
        REQUIRE(chan->substream_index.has_value());
        const auto bytes_of = [&](int index) {
            const auto& located = parsed->substreams.at(static_cast<std::size_t>(index));
            const auto held = std::span(frame).subspan(located.offset, located.size);
            return std::vector<std::byte>(held.begin(), held.end());
        };
        const std::vector<std::byte> own = bytes_of(*presentation.presentation_substream_index);
        const std::vector<std::vector<std::byte>> substreams{own, own, bytes_of(*chan->substream_index)};
        iclforge::ac4::detail::TocLayout toc;
        toc.sequence_counter = parsed->toc.sequence_counter;
        toc.wait_frames = 7;
        toc.br_code = 3;
        toc.frame_rate_index = parsed->toc.frame_rate_index;
        toc.iframe_global = is_iframe(frame);
        for (int i = 0; i < 2; ++i) {
            iclforge::ac4::detail::TocPresentation named;
            named.groups = {i};
            named.presentation_id = i + 1;
            named.pres_ndot = presentation.b_pres_ndot;
            named.presentation_substream = i;
            toc.presentations.push_back(std::move(named));
            iclforge::ac4::detail::TocSubstream audio;
            audio.ch_mode = (i == 0) == stereo_first ? 1 : 6;
            audio.iframe = is_iframe(frame);
            audio.substream_index = 2;
            iclforge::ac4::detail::TocGroup group;
            group.substreams.push_back(audio);
            toc.groups.push_back(std::move(group));
        }
        auto written = iclforge::ac4::detail::assemble_frame(toc, substreams);
        REQUIRE(written.has_value());
        shared.push_back(std::move(*written));
    }
    const auto reread = iclforge::ac4::parse_raw_frame(shared.front());
    REQUIRE(reread.has_value());
    REQUIRE(reread->toc.substream_groups.at(stereo_first ? 1 : 0).substreams.at(0).chan->channel_mode ==
            0b1111001);

    iclforge::ac4::Decoder plain;
    const Decoded expected = decode_frames(plain, std::span(frames).first(kFrames));
    for (const int id : {1, 2}) {
        CAPTURE(id);
        iclforge::ac4::DecoderConfig config;
        config.presentation.presentation_id = id;
        iclforge::ac4::Decoder decoder(config);
        const Decoded actual = decode_frames(decoder, shared);
        REQUIRE(actual.lengths == expected.lengths);
        CHECK(actual.nothing == expected.nothing);
        REQUIRE(actual.channels.size() == 2);
        CHECK(peak_difference(actual.channels, 0, expected.channels, 0,
                              expected.channels.front().size()) == 0.0F);
    }
}
