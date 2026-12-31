// The container functions of the C API (iclforge_mux, iclforge_muxer_*, iclforge_demux,
// iclforge_demuxer_*, iclforge_burst_*) and its metadata edits of a finished stream. The bytes are
// compared with the C++ library's own, and each file is read back to the frames that went in. The
// encrypted files are those of testdata/protected.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/ac3/io/dec3.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac3/io/metadata_edit.hpp"
#include "iclforge/containers/iec61937/iec61937.hpp"
#include "iclforge/containers/iec61937/mat.hpp"
#include "iclforge/containers/matroska/matroska.hpp"
#include "iclforge/containers/mp4/mp4.hpp"
#include "iclforge/containers/mpegts/mpegts.hpp"
#include "iclforge_c/iclforge.h"

namespace {

namespace mkv = iclforge::containers::matroska;
namespace mp4 = iclforge::containers::mp4;
namespace ts = iclforge::containers::mpegts;
namespace burst = iclforge::containers::iec61937;

using Bytes = std::vector<std::uint8_t>;

Bytes from_std(std::span<const std::byte> in) {
    Bytes out(in.size());
    std::ranges::transform(in, out.begin(),
                           [](std::byte b) { return std::to_integer<std::uint8_t>(b); });
    return out;
}

Bytes take(iclforge_bytes_t* bytes) {
    REQUIRE(bytes != nullptr);
    const auto* data = iclforge_bytes_data(bytes);
    Bytes out(data, data + iclforge_bytes_size(bytes));
    iclforge_bytes_destroy(bytes);
    return out;
}

void append(Bytes& to, const Bytes& from) {
    to.insert(to.end(), from.begin(), from.end());
}

Bytes read_file(const std::string& path) {
    INFO(path);
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)),
                                std::istreambuf_iterator<char>());
    Bytes out(raw.size());
    std::ranges::transform(raw, out.begin(), [](char c) { return static_cast<std::uint8_t>(c); });
    return out;
}

// Frames in the two forms the tests need: the C API's arrays and the C++ library's views.
struct FrameList {
    std::vector<Bytes> owned;

    [[nodiscard]] std::vector<const std::uint8_t*> pointers() const {
        std::vector<const std::uint8_t*> out;
        for (const auto& frame : owned) {
            out.push_back(frame.data());
        }
        return out;
    }
    [[nodiscard]] std::vector<std::size_t> sizes() const {
        std::vector<std::size_t> out;
        for (const auto& frame : owned) {
            out.push_back(frame.size());
        }
        return out;
    }
    [[nodiscard]] std::vector<std::span<const std::byte>> views() const {
        std::vector<std::span<const std::byte>> out;
        for (const auto& frame : owned) {
            out.push_back(std::as_bytes(std::span{frame}));
        }
        return out;
    }
    [[nodiscard]] Bytes joined() const {
        Bytes out;
        for (const auto& frame : owned) {
            append(out, frame);
        }
        return out;
    }
};

std::vector<std::vector<float>> tone(std::size_t channels, std::size_t samples, std::size_t from) {
    std::vector<std::vector<float>> out(channels, std::vector<float>(samples));
    for (std::size_t c = 0; c < channels; ++c) {
        for (std::size_t i = 0; i < samples; ++i) {
            out[c][i] = static_cast<float>(
                0.25 * std::sin(2.0 * std::numbers::pi * (220.0 * static_cast<double>(c + 1)) *
                                static_cast<double>(from + i) / 48000.0));
        }
    }
    return out;
}

FrameList ac3_frames(std::size_t count) {
    iclforge_encoder_config_t config;
    iclforge_encoder_config_init(&config);
    config.bitrate_kbps = 192;
    config.acmod = ICLFORGE_ACMOD_2_0;
    config.lfe = 0;
    iclforge_encoder_t* encoder = nullptr;
    REQUIRE(iclforge_encoder_create(&config, &encoder) == ICLFORGE_OK);
    FrameList out;
    for (std::size_t f = 0; f < count; ++f) {
        const auto pcm = tone(2, ICLFORGE_SAMPLES_PER_FRAME, f * ICLFORGE_SAMPLES_PER_FRAME);
        const std::vector<const float*> channels{pcm[0].data(), pcm[1].data()};
        iclforge_bytes_t* frame = nullptr;
        REQUIRE(iclforge_encoder_encode_frame(encoder, channels.data(), 2,
                                              ICLFORGE_SAMPLES_PER_FRAME, &frame) == ICLFORGE_OK);
        out.owned.push_back(take(frame));
    }
    iclforge_encoder_destroy(encoder);
    return out;
}

FrameList eac3_frames(std::size_t count) {
    iclforge_eac3_frame_config_t config;
    iclforge_eac3_frame_config_init(&config);
    config.bitrate_kbps = 192;
    config.acmod = ICLFORGE_ACMOD_2_0;
    config.lfe = 0;
    iclforge_eac3_encoder_t* encoder = nullptr;
    REQUIRE(iclforge_eac3_encoder_create(&config, &encoder) == ICLFORGE_OK);
    FrameList out;
    for (std::size_t f = 0; f < count; ++f) {
        const auto pcm = tone(2, ICLFORGE_SAMPLES_PER_FRAME, f * ICLFORGE_SAMPLES_PER_FRAME);
        const std::vector<const float*> channels{pcm[0].data(), pcm[1].data()};
        iclforge_bytes_t* frame = nullptr;
        REQUIRE(iclforge_eac3_encoder_encode_frame(encoder, channels.data(), 2,
                                                   ICLFORGE_SAMPLES_PER_FRAME, nullptr, nullptr, 0,
                                                   &frame) == ICLFORGE_OK);
        out.owned.push_back(take(frame));
    }
    iclforge_eac3_encoder_destroy(encoder);
    return out;
}

iclforge_scanned_stream_t* scan(const Bytes& stream) {
    iclforge_scanned_stream_t* scanned = nullptr;
    REQUIRE(iclforge_scan(stream.data(), stream.size(), &scanned) == ICLFORGE_OK);
    return scanned;
}

Bytes mux_c(iclforge_container_t container, const iclforge_container_track_t& track,
            const iclforge_mux_options_t* options, const FrameList& frames) {
    const auto pointers = frames.pointers();
    const auto sizes = frames.sizes();
    iclforge_bytes_t* file = nullptr;
    const auto status = iclforge_mux(container, &track, options, pointers.data(), sizes.data(),
                                     pointers.size(), nullptr, &file);
    INFO(iclforge_status_message(status));
    REQUIRE(status == ICLFORGE_OK);
    return take(file);
}

// The whole of a muxer's output.
Bytes mux_piecewise(iclforge_container_t container, const iclforge_container_track_t& track,
                    const iclforge_mux_options_t* options, const FrameList& frames) {
    iclforge_muxer_t* muxer = nullptr;
    REQUIRE(iclforge_muxer_create(container, &track, options, &muxer) == ICLFORGE_OK);
    iclforge_bytes_t* piece = nullptr;
    REQUIRE(iclforge_muxer_header(muxer, &piece) == ICLFORGE_OK);
    Bytes out = take(piece);
    for (const auto& frame : frames.owned) {
        REQUIRE(iclforge_muxer_push(muxer, frame.data(), frame.size(), -1, &piece) == ICLFORGE_OK);
        append(out, take(piece));
    }
    REQUIRE(iclforge_muxer_finish(muxer, &piece) == ICLFORGE_OK);
    append(out, take(piece));
    CHECK(iclforge_muxer_finish(muxer, &piece) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_muxer_push(muxer, frames.owned[0].data(), frames.owned[0].size(), 1, &piece) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    iclforge_muxer_destroy(muxer);
    return out;
}

struct ReadBack {
    iclforge_container_track_info_t info{};
    std::string codec_id;
    std::string language;
    Bytes codec_config;
    std::vector<Bytes> frames;

    [[nodiscard]] Bytes joined() const { return FrameList{.owned = frames}.joined(); }
};

void describe(const iclforge_container_contents_t* contents, ReadBack& out) {
    REQUIRE(contents != nullptr);
    REQUIRE(iclforge_container_contents_track(contents, &out.info) == ICLFORGE_OK);
    out.codec_id = iclforge_container_contents_codec_id(contents);
    out.language = iclforge_container_contents_language(contents);
    std::size_t size = 0;
    const auto* config = iclforge_container_contents_codec_config(contents, &size);
    out.codec_config.assign(config, config + size);
}

ReadBack demux_c(iclforge_container_t container, const Bytes& file,
                 const iclforge_demux_options_t* options = nullptr) {
    iclforge_demuxed_t* demuxed = nullptr;
    iclforge_bytes_t* detail = nullptr;
    const auto status =
        iclforge_demux(container, file.data(), file.size(), options, &demuxed, &detail);
    INFO(iclforge_status_message(status));
    REQUIRE(status == ICLFORGE_OK);
    CHECK(detail == nullptr);
    ReadBack out;
    describe(iclforge_demuxed_contents(demuxed), out);
    for (std::size_t i = 0; i < iclforge_demuxed_frame_count(demuxed); ++i) {
        std::size_t size = 0;
        const auto* frame = iclforge_demuxed_frame(demuxed, i, &size);
        out.frames.emplace_back(frame, frame + size);
    }
    std::size_t size = 1;
    CHECK(iclforge_demuxed_frame(demuxed, out.frames.size(), &size) == nullptr);
    CHECK(size == 0);
    iclforge_demuxed_destroy(demuxed);
    return out;
}

ReadBack demux_piecewise(iclforge_container_t container, const Bytes& file, std::size_t step,
                         const iclforge_demux_options_t* options = nullptr) {
    iclforge_demuxer_t* demuxer = nullptr;
    REQUIRE(iclforge_demuxer_create(container, options, &demuxer) == ICLFORGE_OK);
    CHECK(iclforge_demuxer_contents(demuxer) == nullptr);
    ReadBack out;
    const auto collect = [&] {
        for (std::size_t i = 0; i < iclforge_demuxer_frame_count(demuxer); ++i) {
            std::size_t size = 0;
            const auto* frame = iclforge_demuxer_frame(demuxer, i, &size);
            out.frames.emplace_back(frame, frame + size);
        }
    };
    for (std::size_t at = 0; at < file.size(); at += step) {
        REQUIRE(iclforge_demuxer_push(demuxer, file.data() + at,
                                      std::min(step, file.size() - at)) == ICLFORGE_OK);
        collect();
    }
    REQUIRE(iclforge_demuxer_finish(demuxer) == ICLFORGE_OK);
    collect();
    CHECK(std::string{iclforge_demuxer_detail(demuxer)}.empty());
    describe(iclforge_demuxer_contents(demuxer), out);
    CHECK(iclforge_demuxer_push(demuxer, file.data(), 1) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_demuxer_finish(demuxer) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    iclforge_demuxer_destroy(demuxer);
    return out;
}

Bytes protected_file(std::string_view name) {
    return read_file(std::string{ICLFORGE_PROTECTED_DIR} + "/" + std::string{name});
}

constexpr std::string_view kKey = "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90:00112233445566778899aabbccddeeff";
constexpr std::string_view kWrongKey =
    "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90:00112233445566778899aabbccddeefe";
constexpr std::string_view kSampleAes =
    "sample-aes:00112233445566778899aabbccddeeff:0102030405060708090a0b0c0d0e0f10";
constexpr std::string_view kWrongSampleAes =
    "sample-aes:00112233445566778899aabbccddeefe:0102030405060708090a0b0c0d0e0f10";

}  // namespace

TEST_CASE("the defaults of the container structures are the C++ library's", "[capi][containers]") {
    iclforge_container_track_t track;
    iclforge_container_track_init(&track);
    CHECK(track.codec == ICLFORGE_CONTAINER_CODEC_EAC3);
    CHECK(track.sample_rate == mkv::AudioTrack{}.sample_rate);
    CHECK(track.channels == mkv::AudioTrack{}.channels);
    CHECK(track.samples_per_frame == mkv::AudioTrack{}.samples_per_frame);
    CHECK(track.timescale == mp4::AudioTrack{}.timescale);
    CHECK(track.bit_depth == mkv::AudioTrack{}.bit_depth);

    iclforge_mux_options_t options;
    iclforge_mux_options_init(&options, ICLFORGE_CONTAINER_MPEGTS);
    CHECK(options.cluster_ms == mkv::MuxOptions{}.cluster_ms);
    CHECK(options.frames_per_fragment == mp4::FragmentOptions{}.frames_per_fragment);
    const auto same = [&options](const ts::MuxOptions& cpp) {
        CHECK(static_cast<int>(options.ts_profile) == static_cast<int>(cpp.profile));
        CHECK(options.ts_program_number == cpp.program_number);
        CHECK(options.ts_transport_stream_id == cpp.transport_stream_id);
        CHECK(options.ts_pmt_pid == cpp.pmt_pid);
        CHECK(options.ts_audio_pid == cpp.audio_pid);
        CHECK(options.ts_psi_repeat == cpp.psi_repeat_every_au);
    };
    same(ts::MuxOptions{});
    iclforge_mux_options_init(&options, ICLFORGE_CONTAINER_M2TS);
    same(ts::m2ts_options());

    iclforge_ts_service_t service;
    iclforge_ts_service_init(&service);
    const ts::ServiceInfo cpp{};
    CHECK(service.bsmod == cpp.bsmod);
    CHECK((service.bsmod_present != 0) == cpp.bsmod_present);
    CHECK(service.acmod == cpp.acmod);
    CHECK((service.lfe != 0) == cpp.lfe);
    CHECK(service.channels == cpp.channels);
    CHECK(service.bsid == cpp.bsid);
    CHECK(service.dsurmod == cpp.dsurmod);
    CHECK(service.bit_rate_code == cpp.bit_rate_code);
    CHECK(service.sample_rate_code == cpp.sample_rate_code);
    CHECK((service.mix_metadata != 0) == cpp.mix_metadata);
    CHECK(service.independent_substreams == cpp.independent_substreams);
    CHECK(service.priority == cpp.priority);
    CHECK(service.full_service == -1);
    CHECK(service.mainid == -1);
    CHECK(service.asvc == -1);
    CHECK((service.associated_substreams[2].bsmod_present != 0) ==
          cpp.associated_substreams[2].bsmod_present);
    CHECK(service.associated_substreams[2].acmod == cpp.associated_substreams[2].acmod);
}

TEST_CASE("a Matroska file from C is the C++ library's, and reads back", "[capi][containers]") {
    const auto frames = eac3_frames(80);  // more than two clusters
    iclforge_container_track_t track;
    iclforge_container_track_init(&track);
    track.language = "eng";
    const auto file = mux_c(ICLFORGE_CONTAINER_MATROSKA, track, nullptr, frames);
    const auto expected = mkv::mux(mkv::AudioTrack{.language = "eng"}, frames.views());
    REQUIRE(expected.has_value());
    CHECK(file == from_std(*expected));

    for (const auto& read : {demux_c(ICLFORGE_CONTAINER_MATROSKA, file),
                             demux_piecewise(ICLFORGE_CONTAINER_MATROSKA, file, 777)}) {
        CHECK(read.frames == frames.owned);
        CHECK(read.info.codec == ICLFORGE_CONTAINER_CODEC_EAC3);
        CHECK(read.info.sample_rate == 48000);
        CHECK(read.info.channels == 2);
        CHECK(read.info.encrypted == 0);
        CHECK(read.codec_id == "A_EAC3");
        CHECK(read.language == "eng");
    }

    // The written-as-it-comes form has other sizes in its header, and the same frames.
    const auto live = mux_piecewise(ICLFORGE_CONTAINER_MATROSKA, track, nullptr, frames);
    CHECK(demux_c(ICLFORGE_CONTAINER_MATROSKA, live).frames == frames.owned);

    // A codec that Matroska does not name needs the caller's own identifier.
    track.codec = ICLFORGE_CONTAINER_CODEC_OTHER;
    track.codec_id = "A_MINE";
    const auto other = mux_c(ICLFORGE_CONTAINER_MATROSKA, track, nullptr, frames);
    iclforge_demux_options_t options;
    iclforge_demux_options_init(&options);
    options.track = 1;
    const auto read = demux_c(ICLFORGE_CONTAINER_MATROSKA, other, &options);
    CHECK(read.info.codec == ICLFORGE_CONTAINER_CODEC_OTHER);
    CHECK(read.codec_id == "A_MINE");
}

TEST_CASE("an MP4 from C is the C++ library's, whole and in fragments", "[capi][containers]") {
    const auto frames = eac3_frames(100);
    const auto stream = frames.joined();
    auto* scanned = scan(stream);
    iclforge_bytes_t* box = nullptr;
    REQUIRE(iclforge_scanned_stream_codec_config(scanned, &box) == ICLFORGE_OK);
    const auto config = take(box);
    iclforge_scanned_stream_destroy(scanned);
    const auto cpp_scan = iclforge::ac3::io::scan(std::as_bytes(std::span{stream}));
    REQUIRE(cpp_scan.has_value());
    const auto cpp_config = iclforge::ac3::io::build_codec_config_box(*cpp_scan);
    CHECK(config == from_std(cpp_config));

    iclforge_container_track_t track;
    iclforge_container_track_init(&track);
    track.codec_config = config.data();
    track.codec_config_size = config.size();
    const mp4::AudioTrack cpp_track{.codec_config = cpp_config};

    iclforge_mux_options_t options;
    iclforge_mux_options_init(&options, ICLFORGE_CONTAINER_MP4);
    options.has_edit = 1;
    options.edit_start = 256;
    options.edit_duration = 1000;
    const auto file = mux_c(ICLFORGE_CONTAINER_MP4, track, &options, frames);
    mp4::MuxOptions cpp_options;
    cpp_options.edit = mp4::MuxOptions::Edit{.start_samples = 256, .duration_samples = 1000};
    const auto expected = mp4::mux(cpp_track, frames.views(), cpp_options);
    REQUIRE(expected.has_value());
    CHECK(file == from_std(*expected));

    iclforge_demuxed_t* demuxed = nullptr;
    REQUIRE(iclforge_demux(ICLFORGE_CONTAINER_MP4, file.data(), file.size(), nullptr, &demuxed,
                           nullptr) == ICLFORGE_OK);
    const auto* contents = iclforge_demuxed_contents(demuxed);
    REQUIRE(iclforge_container_contents_edit_count(contents) == 1);
    iclforge_container_edit_t edit{};
    REQUIRE(iclforge_container_contents_edit(contents, 0, &edit) == ICLFORGE_OK);
    CHECK(edit.duration == 1000);
    CHECK(edit.media_time == 256);
    CHECK(edit.media_rate == 1.0);
    CHECK(iclforge_container_contents_edit(contents, 1, &edit) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    iclforge_demuxed_destroy(demuxed);

    options.object_audio_brand = 1;
    options.brands = "cmfs,test";
    options.frames_per_fragment = 40;
    const auto fragmented = mux_c(ICLFORGE_CONTAINER_FRAGMENTED_MP4, track, &options, frames);
    mp4::FragmentOptions cpp_fragments;
    cpp_fragments.frames_per_fragment = 40;
    cpp_fragments.object_audio_brand = true;
    cpp_fragments.brands = {"cmfs", "test"};
    const auto output = mp4::fragment(cpp_track, frames.views(), cpp_fragments);
    REQUIRE(output.has_value());
    REQUIRE(output->media_segments.size() == 3);
    Bytes joined = from_std(output->init_segment);
    for (const auto& segment : output->media_segments) {
        append(joined, from_std(segment.bytes));
    }
    CHECK(fragmented == joined);

    const auto live = mux_piecewise(ICLFORGE_CONTAINER_FRAGMENTED_MP4, track, &options, frames);
    CHECK(live.size() == fragmented.size());
    for (const auto* one : {&file, &fragmented, &live}) {
        for (const auto& read : {demux_c(ICLFORGE_CONTAINER_MP4, *one),
                                 demux_piecewise(ICLFORGE_CONTAINER_FRAGMENTED_MP4, *one, 1001)}) {
            CHECK(read.frames == frames.owned);
            CHECK(read.info.codec == ICLFORGE_CONTAINER_CODEC_EAC3);
            CHECK(read.info.timescale == 48000);
            CHECK(read.codec_id == "ec-3");
            CHECK(read.codec_config == config);
        }
    }

    // A whole MP4 needs all of its frames first.
    iclforge_muxer_t* muxer = nullptr;
    CHECK(iclforge_muxer_create(ICLFORGE_CONTAINER_MP4, &track, nullptr, &muxer) ==
          ICLFORGE_ERROR_MUX_INVALID_OPTIONS);
    CHECK(muxer == nullptr);
    options.brands = "cmfs,,test";
    CHECK(iclforge_muxer_create(ICLFORGE_CONTAINER_FRAGMENTED_MP4, &track, &options, &muxer) ==
          ICLFORGE_ERROR_MUX_INVALID_OPTIONS);
}

TEST_CASE("a transport stream from C is the C++ library's, with the stream's own service",
          "[capi][containers]") {
    const auto frames = ac3_frames(20);
    const auto stream = frames.joined();
    auto* scanned = scan(stream);
    iclforge_ts_service_t service;
    REQUIRE(iclforge_ts_service_from_scan(scanned, &service) == ICLFORGE_OK);
    iclforge_scanned_stream_destroy(scanned);
    service.mainid = 3;
    service.priority = 1;

    iclforge_container_track_t track;
    iclforge_container_track_init(&track);
    track.codec = ICLFORGE_CONTAINER_CODEC_AC3;
    for (const auto container : {ICLFORGE_CONTAINER_MPEGTS, ICLFORGE_CONTAINER_M2TS}) {
        iclforge_mux_options_t options;
        iclforge_mux_options_init(&options, container);
        options.service = &service;
        if (container == ICLFORGE_CONTAINER_MPEGTS) {
            options.ts_profile = ICLFORGE_TS_PROFILE_ATSC;
        }
        const auto file = mux_c(container, track, &options, frames);

        const auto cpp_scan = iclforge::ac3::io::scan(std::as_bytes(std::span{stream}));
        REQUIRE(cpp_scan.has_value());
        const ts::ServiceInfo cpp_service{.bsmod = cpp_scan->bsmod,
                                          .bsmod_present = cpp_scan->bsmod_present,
                                          .acmod = static_cast<int>(cpp_scan->acmod),
                                          .lfe = cpp_scan->lfe,
                                          .channels = cpp_scan->channels,
                                          .bsid = cpp_scan->bsid,
                                          .dsurmod = cpp_scan->dsurmod,
                                          .bit_rate_code = cpp_scan->bit_rate_code,
                                          .sample_rate_code =
                                              static_cast<int>(cpp_scan->sample_rate),
                                          .mainid = 3,
                                          .priority = 1};
        const auto expected =
            ts::mux(ts::AudioTrack{.codec = ts::AudioCodec::kAc3, .service = cpp_service},
                    frames.views(),
                    container == ICLFORGE_CONTAINER_M2TS
                        ? ts::m2ts_options()
                        : ts::MuxOptions{.profile = ts::BroadcastProfile::kAtsc});
        REQUIRE(expected.has_value());
        CHECK(file == from_std(*expected));
        CHECK(file == mux_piecewise(container, track, &options, frames));

        for (const auto& read : {demux_c(ICLFORGE_CONTAINER_MPEGTS, file),
                                 demux_piecewise(ICLFORGE_CONTAINER_M2TS, file, 500)}) {
            CHECK(read.joined() == stream);
            CHECK(read.info.codec == ICLFORGE_CONTAINER_CODEC_AC3);
            CHECK(read.info.track == options.ts_audio_pid);
            CHECK(read.info.pmt_pid == options.ts_pmt_pid);
            CHECK(read.info.stream_type == 0x81);
            CHECK(read.info.packet_size == (container == ICLFORGE_CONTAINER_M2TS ? 192 : 188));
        }

        iclforge_demuxed_t* demuxed = nullptr;
        REQUIRE(iclforge_demux(container, file.data(), file.size(), nullptr, &demuxed, nullptr) ==
                ICLFORGE_OK);
        iclforge_ts_service_t read_service{};
        const int has =
            iclforge_container_contents_service(iclforge_demuxed_contents(demuxed), &read_service);
        if (container == ICLFORGE_CONTAINER_MPEGTS) {
            REQUIRE(has == 1);
            CHECK(read_service.mainid == 3);
            CHECK(read_service.priority == 1);
            CHECK(read_service.bsid == service.bsid);
            CHECK(read_service.bit_rate_code == service.bit_rate_code);
        }
        iclforge_demuxed_destroy(demuxed);

        // The demuxer reads the PID that it is told to, and no other.
        iclforge_demux_options_t read_options;
        iclforge_demux_options_init(&read_options);
        read_options.track = 0x123;
        CHECK(iclforge_demux(container, file.data(), file.size(), &read_options, &demuxed,
                             nullptr) == ICLFORGE_ERROR_DEMUX_NO_AUDIO);
        read_options.track = 0;
        read_options.codecs = 1U << ICLFORGE_CONTAINER_CODEC_EAC3;
        CHECK(iclforge_demux(container, file.data(), file.size(), &read_options, &demuxed,
                             nullptr) == ICLFORGE_ERROR_DEMUX_NO_AUDIO);
    }
}

TEST_CASE("an encrypted track is read with its key, and refused with a reason without",
          "[capi][containers]") {
    struct File {
        iclforge_container_t container;
        const char* name;
        std::string_view key;
        std::string_view wrong;
        const char* clear;
    };
    for (const auto& [container, name, key, wrong, clear] :
         {File{ICLFORGE_CONTAINER_MP4, "shaka-cenc.mp4", kKey, kWrongKey, "clear-eac3.ec3"},
          File{ICLFORGE_CONTAINER_MPEGTS, "shaka-sample-aes-eac3.ts", kSampleAes, kWrongSampleAes,
               "clear-eac3-71.ec3"}}) {
        INFO(name);
        const auto file = protected_file(name);
        iclforge_demuxed_t* demuxed = nullptr;
        iclforge_bytes_t* detail = nullptr;
        CHECK(iclforge_demux(container, file.data(), file.size(), nullptr, &demuxed, &detail) ==
              ICLFORGE_ERROR_DEMUX_ENCRYPTED);
        CHECK(demuxed == nullptr);
        const auto text = take(detail);
        if (container == ICLFORGE_CONTAINER_MP4) {
            CHECK(std::string(text.begin(), text.end()).find("cenc") != std::string::npos);
        }

        iclforge_demux_options_t options;
        iclforge_demux_options_init(&options);
        options.keys = wrong.data();
        options.keys_size = wrong.size();
        CHECK(iclforge_demux(container, file.data(), file.size(), &options, &demuxed, nullptr) ==
              ICLFORGE_ERROR_DEMUX_WRONG_KEY);

        iclforge_demuxer_t* demuxer = nullptr;
        REQUIRE(iclforge_demuxer_create(container, nullptr, &demuxer) == ICLFORGE_OK);
        auto status = iclforge_demuxer_push(demuxer, file.data(), file.size());
        if (status == ICLFORGE_OK) {
            status = iclforge_demuxer_finish(demuxer);
        }
        CHECK(status == ICLFORGE_ERROR_DEMUX_ENCRYPTED);
        CHECK(std::string{iclforge_demuxer_detail(demuxer)} ==
              std::string(text.begin(), text.end()));
        iclforge_demuxer_destroy(demuxer);

        options.keys = key.data();
        options.keys_size = key.size();
        const auto read = demux_c(container, file, &options);
        CHECK(read.info.encrypted == 1);
        CHECK(read.joined() == protected_file(clear));

        const std::string_view nonsense = "not a key";
        options.keys = nonsense.data();
        options.keys_size = nonsense.size();
        CHECK(iclforge_demux(container, file.data(), file.size(), &options, &demuxed, &detail) ==
              ICLFORGE_ERROR_DEMUX_BAD_KEYS);
        CHECK_FALSE(take(detail).empty());
        CHECK(iclforge_demuxer_create(container, &options, &demuxer) ==
              ICLFORGE_ERROR_DEMUX_BAD_KEYS);
    }
}

TEST_CASE("the container functions refuse what they cannot use", "[capi][containers]") {
    const auto frames = ac3_frames(2);
    const auto pointers = frames.pointers();
    const auto sizes = frames.sizes();
    iclforge_container_track_t track;
    iclforge_container_track_init(&track);
    iclforge_bytes_t* out = nullptr;
    const auto mux = [&](iclforge_container_t container, const iclforge_mux_options_t* options) {
        return iclforge_mux(container, &track, options, pointers.data(), sizes.data(), 2, nullptr,
                            &out);
    };

    CHECK(iclforge_mux(ICLFORGE_CONTAINER_MATROSKA, nullptr, nullptr, pointers.data(),
                       sizes.data(), 2, nullptr, &out) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_mux(ICLFORGE_CONTAINER_MATROSKA, &track, nullptr, nullptr, sizes.data(), 2,
                       nullptr, &out) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_mux(ICLFORGE_CONTAINER_MATROSKA, &track, nullptr, pointers.data(), sizes.data(),
                       2, nullptr, nullptr) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_mux(ICLFORGE_CONTAINER_MATROSKA, &track, nullptr, nullptr, nullptr, 0, nullptr,
                       &out) == ICLFORGE_ERROR_MUX_NO_FRAMES);
    CHECK(mux(ICLFORGE_CONTAINER_MP4, nullptr) == ICLFORGE_ERROR_MUX_INVALID_TRACK);  // no box
    track.codec = ICLFORGE_CONTAINER_CODEC_AC4;
    CHECK(mux(ICLFORGE_CONTAINER_MATROSKA, nullptr) == ICLFORGE_ERROR_MUX_INVALID_TRACK);
    CHECK(mux(ICLFORGE_CONTAINER_M2TS, nullptr) == ICLFORGE_ERROR_MUX_INVALID_OPTIONS);
    track.codec = ICLFORGE_CONTAINER_CODEC_MLP;
    CHECK(mux(ICLFORGE_CONTAINER_MPEGTS, nullptr) == ICLFORGE_ERROR_MUX_INVALID_TRACK);
    track.codec = ICLFORGE_CONTAINER_CODEC_AC3;
    iclforge_mux_options_t options;
    iclforge_mux_options_init(&options, ICLFORGE_CONTAINER_MPEGTS);
    options.ts_audio_pid = options.ts_pmt_pid;
    CHECK(mux(ICLFORGE_CONTAINER_MPEGTS, &options) == ICLFORGE_ERROR_MUX_INVALID_OPTIONS);
    CHECK(out == nullptr);

    iclforge_muxer_t* muxer = nullptr;
    REQUIRE(iclforge_muxer_create(ICLFORGE_CONTAINER_MATROSKA, &track, nullptr, &muxer) ==
            ICLFORGE_OK);
    CHECK(iclforge_muxer_push_core(muxer, pointers[0], sizes[0]) == ICLFORGE_ERROR_MUX_NO_CORE);
    CHECK(iclforge_muxer_push(muxer, nullptr, 1, 1, &out) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_muxer_push(muxer, pointers[0], sizes[0], 2, &out) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    iclforge_muxer_destroy(muxer);
    iclforge_muxer_destroy(nullptr);

    const Bytes junk(4096, 0x55);
    iclforge_demuxed_t* demuxed = nullptr;
    for (const auto container : {ICLFORGE_CONTAINER_MATROSKA, ICLFORGE_CONTAINER_MP4,
                                 ICLFORGE_CONTAINER_MPEGTS}) {
        INFO(static_cast<int>(container));
        CHECK(iclforge_demux(container, junk.data(), junk.size(), nullptr, &demuxed, &out) ==
              ICLFORGE_ERROR_DEMUX_WRONG_FORMAT);
        CHECK_FALSE(take(out).empty());
        out = nullptr;
    }
    iclforge_demux_options_t read_options;
    iclforge_demux_options_init(&read_options);
    read_options.track = 0x2000;  // not a PID
    CHECK(iclforge_demux(ICLFORGE_CONTAINER_MPEGTS, junk.data(), junk.size(), &read_options,
                         &demuxed, nullptr) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    read_options.track = std::uint64_t{1} << 32U;  // not a track ID
    CHECK(iclforge_demux(ICLFORGE_CONTAINER_MP4, junk.data(), junk.size(), &read_options, &demuxed,
                         nullptr) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(demuxed == nullptr);

    CHECK(iclforge_demuxed_frame_count(nullptr) == 0);
    CHECK(iclforge_demuxed_frame(nullptr, 0, nullptr) == nullptr);
    CHECK(iclforge_demuxed_contents(nullptr) == nullptr);
    CHECK(iclforge_demuxer_frame_count(nullptr) == 0);
    CHECK(iclforge_demuxer_frame(nullptr, 0, nullptr) == nullptr);
    CHECK(iclforge_demuxer_contents(nullptr) == nullptr);
    CHECK(std::string{iclforge_demuxer_detail(nullptr)}.empty());
    CHECK(iclforge_container_contents_other_count(nullptr) == 0);
    CHECK(std::string{iclforge_container_contents_other_codec_id(nullptr, 0)}.empty());
    CHECK(std::string{iclforge_container_contents_other_language(nullptr, 0)}.empty());
    CHECK(iclforge_container_contents_service(nullptr, nullptr) == 0);
    iclforge_demuxed_destroy(nullptr);
    iclforge_demuxer_destroy(nullptr);
}

TEST_CASE("AC-3 and E-AC-3 go into IEC 61937 bursts and come out", "[capi][containers]") {
    for (const bool eac3 : {false, true}) {
        const auto frames = eac3 ? eac3_frames(5) : ac3_frames(5);
        const auto type = eac3 ? ICLFORGE_BURST_EAC3 : ICLFORGE_BURST_AC3;
        iclforge_burst_packer_t* packer = nullptr;
        REQUIRE(iclforge_burst_packer_create(type, &packer) == ICLFORGE_OK);
        Bytes carrier;
        iclforge_bytes_t* piece = nullptr;
        for (const auto& frame : frames.owned) {
            REQUIRE(iclforge_burst_packer_push(packer, frame.data(), frame.size(), &piece) ==
                    ICLFORGE_OK);
            append(carrier, take(piece));
        }
        REQUIRE(iclforge_burst_packer_finish(packer, &piece) == ICLFORGE_OK);
        CHECK(take(piece).empty());
        const Bytes junk(64, 1);
        CHECK(iclforge_burst_packer_push(packer, junk.data(), junk.size(), &piece) ==
              ICLFORGE_ERROR_BURST_NOT_A_FRAME);
        iclforge_burst_packer_destroy(packer);

        const auto expected = burst::wrap_stream(frames.views(), eac3);
        REQUIRE(expected.has_value());
        CHECK(carrier == from_std(*expected));

        auto read_type = ICLFORGE_BURST_TRUEHD;
        REQUIRE(iclforge_burst_unwrap(carrier.data(), carrier.size(), &read_type, &piece) ==
                ICLFORGE_OK);
        CHECK(read_type == type);
        CHECK(take(piece) == frames.joined());
        CHECK(iclforge_burst_unwrap(junk.data(), junk.size(), nullptr, &piece) ==
              ICLFORGE_ERROR_BURST_NO_SYNC);
    }
    iclforge_burst_packer_t* packer = nullptr;
    CHECK(iclforge_burst_packer_create(static_cast<iclforge_burst_type_t>(0x02), &packer) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(packer == nullptr);
}

TEST_CASE("metadata of a finished stream is edited in place", "[capi][metadata]") {
    for (const bool eac3 : {false, true}) {
        const auto original = (eac3 ? eac3_frames(4) : ac3_frames(4)).joined();
        iclforge_metadata_edit_t edit{};
        edit.has_dialnorm = 1;
        edit.dialnorm = 24;
        auto edited = original;
        iclforge_metadata_edit_summary_t summary{};
        REQUIRE(iclforge_metadata_edit_stream(edited.data(), edited.size(), &edit, &summary) ==
                ICLFORGE_OK);
        CHECK(summary.syncframes == 4);
        CHECK(summary.changed == 4);
        CHECK(summary.added_bytes == 0);

        auto expected = original;
        REQUIRE(iclforge::ac3::io::edit_stream_metadata(
                    std::as_writable_bytes(std::span{expected}), {.dialnorm = 24})
                    .has_value());
        CHECK(edited == expected);

        iclforge_frame_metadata_t frame{};
        REQUIRE(iclforge_read_frame_metadata(edited.data(), edited.size(), &frame) == ICLFORGE_OK);
        CHECK(frame.is_eac3 == (eac3 ? 1 : 0));
        CHECK(frame.bytes == original.size() / 4);
        CHECK(frame.blocks == 6);
        CHECK(frame.sample_rate == ICLFORGE_SAMPLE_RATE_48000);
        CHECK(frame.acmod == ICLFORGE_ACMOD_2_0);
        CHECK(frame.lfe == 0);
        CHECK(frame.fields.has_dialnorm == 1);
        CHECK(frame.fields.dialnorm == 24);
        CHECK(frame.fields.has_dialnorm2 == 0);
        CHECK(frame.has_centre_mix_level == 0);

        // A failed edit leaves the stream as it was.
        edit.dialnorm = 32;
        CHECK(iclforge_metadata_edit_stream(edited.data(), edited.size(), &edit, nullptr) ==
              ICLFORGE_ERROR_EDIT_OUT_OF_RANGE);
        edit.dialnorm = 20;
        edit.has_dialnorm2 = 1;  // this is not dual mono
        edit.dialnorm2 = 20;
        CHECK(iclforge_metadata_edit_stream(edited.data(), edited.size(), &edit, nullptr) ==
              ICLFORGE_ERROR_EDIT_FIELD_ABSENT);
        CHECK(edited == expected);
    }
}

TEST_CASE("a metadata field that a stream lacks is inserted", "[capi][metadata]") {
    iclforge_metadata_edit_t edit{};
    edit.has_compr = 1;
    edit.compr = 0x40;
    for (const bool eac3 : {false, true}) {
        const auto original = (eac3 ? eac3_frames(4) : ac3_frames(4)).joined();
        iclforge_frame_metadata_t frame{};
        REQUIRE(iclforge_read_frame_metadata(original.data(), original.size(), &frame) ==
                ICLFORGE_OK);
        iclforge_bytes_t* out = nullptr;
        iclforge_metadata_edit_summary_t summary{};
        REQUIRE(iclforge_metadata_insert_stream(original.data(), original.size(), &edit, 1, &out,
                                                &summary) == ICLFORGE_OK);
        const auto inserted = take(out);
        const auto expected = iclforge::ac3::io::insert_stream_metadata(
            std::as_bytes(std::span{original}), {.compr = std::uint8_t{0x40}},
            iclforge::ac3::io::Ac3InsertSize::kNextBitRate);
        REQUIRE(expected.has_value());
        CHECK(inserted == from_std(expected->bytes));
        CHECK(summary.syncframes == 4);
        CHECK(summary.grown == expected->grown);
        CHECK(summary.added_bytes == inserted.size() - original.size());
        REQUIRE(iclforge_read_frame_metadata(inserted.data(), inserted.size(), &frame) ==
                ICLFORGE_OK);
        CHECK(frame.fields.has_compr == 1);
        CHECK(frame.fields.compr == 0x40);
    }
    // The byte that compr is cannot say 256 to the C++ library.
    edit.compr = 256;
    const auto original = ac3_frames(1).joined();
    iclforge_bytes_t* out = nullptr;
    CHECK(iclforge_metadata_insert_stream(original.data(), original.size(), &edit, 0, &out,
                                          nullptr) == ICLFORGE_ERROR_EDIT_OUT_OF_RANGE);
    CHECK(out == nullptr);
}

TEST_CASE("the metadata functions refuse what is not a stream, and a NULL", "[capi][metadata]") {
    Bytes junk(256, 0x11);
    iclforge_metadata_edit_t edit{};
    iclforge_frame_metadata_t frame{};
    iclforge_bytes_t* out = nullptr;
    CHECK(iclforge_metadata_edit_stream(junk.data(), junk.size(), &edit, nullptr) ==
          ICLFORGE_ERROR_EDIT_BAD_SYNC_WORD);
    CHECK(iclforge_read_frame_metadata(junk.data(), junk.size(), &frame) ==
          ICLFORGE_ERROR_EDIT_BAD_SYNC_WORD);
    CHECK(iclforge_metadata_edit_stream(nullptr, 0, &edit, nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_metadata_edit_stream(junk.data(), junk.size(), nullptr, nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_metadata_insert_stream(junk.data(), junk.size(), &edit, 0, nullptr, nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_metadata_insert_stream(nullptr, 0, &edit, 0, &out, nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_read_frame_metadata(junk.data(), junk.size(), nullptr) ==
          ICLFORGE_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("every status of the containers, bursts and edits has its own message",
          "[capi][containers]") {
    std::vector<std::string> seen;
    for (const auto& [first, last] :
         std::initializer_list<std::pair<int, int>>{{40, 47}, {140, 145}, {150, 161}, {170, 176}}) {
        for (int value = first; value <= last; ++value) {
            const std::string message =
                iclforge_status_message(static_cast<iclforge_status_t>(value));
            INFO(value << ": " << message);
            CHECK(message != "unknown status");
            // "reserved value" and "truncated" are shared with the older groups, not in these ones.
            CHECK(std::ranges::find(seen, message) == seen.end());
            seen.push_back(message);
        }
    }
}
