#include "iclforge/containers/mpegts/mpegts.hpp"
#include "iclforge/containers/mpegts/reader.hpp"

#include "internal_containers.hpp"

// The MPEG-2 transport stream half of the C API's containers, Blu-ray's .m2ts form with it. See
// internal_containers.hpp.

namespace iclforge_c::containers {

namespace {

namespace ts = iclforge::containers::mpegts;

static_assert(static_cast<int>(ts::BroadcastProfile::kDvb) == ICLFORGE_TS_PROFILE_DVB);
static_assert(static_cast<int>(ts::BroadcastProfile::kAtsc) == ICLFORGE_TS_PROFILE_ATSC);
static_assert(static_cast<int>(ts::BroadcastProfile::kBluray) == ICLFORGE_TS_PROFILE_BLURAY);

[[nodiscard]] Failure failure(ts::MuxError error) {
    const auto status = [error] {
        switch (error) {
            case ts::MuxError::kNoFrames:
                return ICLFORGE_ERROR_MUX_NO_FRAMES;
            case ts::MuxError::kInvalidTrack:
                return ICLFORGE_ERROR_MUX_INVALID_TRACK;
            case ts::MuxError::kInvalidOptions:
                return ICLFORGE_ERROR_MUX_INVALID_OPTIONS;
            case ts::MuxError::kFrameTooLarge:
                return ICLFORGE_ERROR_MUX_FRAME_TOO_LARGE;
            case ts::MuxError::kNoCoreHere:
                return ICLFORGE_ERROR_MUX_NO_CORE;
        }
        return ICLFORGE_ERROR_INTERNAL;
    }();
    return {.status = status, .detail = std::string{ts::describe(error)}};
}

[[nodiscard]] Failure failure(ts::DemuxError error) {
    const auto status = [error] {
        switch (error) {
            case ts::DemuxError::kNotTransportStream:
                return ICLFORGE_ERROR_DEMUX_WRONG_FORMAT;
            case ts::DemuxError::kNoProgramme:
            case ts::DemuxError::kNoAudioStream:
                return ICLFORGE_ERROR_DEMUX_NO_AUDIO;
            case ts::DemuxError::kMalformed:
                return ICLFORGE_ERROR_DEMUX_MALFORMED;
            case ts::DemuxError::kLimitExceeded:
                return ICLFORGE_ERROR_DEMUX_LIMIT_EXCEEDED;
            case ts::DemuxError::kScrambled:
            case ts::DemuxError::kSampleAes:
                return ICLFORGE_ERROR_DEMUX_ENCRYPTED;
            case ts::DemuxError::kMissingKey:
                return ICLFORGE_ERROR_DEMUX_MISSING_KEY;
            case ts::DemuxError::kWrongKey:
                return ICLFORGE_ERROR_DEMUX_WRONG_KEY;
            case ts::DemuxError::kUnsupportedScrambling:
                return ICLFORGE_ERROR_DEMUX_UNSUPPORTED_ENCRYPTION;
        }
        return ICLFORGE_ERROR_INTERNAL;
    }();
    return {.status = status, .detail = std::string{ts::describe(error)}};
}

[[nodiscard]] ts::ServiceInfo to_cpp(const iclforge_ts_service_t& service) {
    ts::ServiceInfo out{
        .bsmod = service.bsmod,
        .bsmod_present = service.bsmod_present != 0,
        .acmod = service.acmod,
        .lfe = service.lfe != 0,
        .channels = service.channels,
        .bsid = service.bsid,
        .dsurmod = service.dsurmod,
        .bit_rate_code = service.bit_rate_code,
        .sample_rate_code = service.sample_rate_code,
        .mix_metadata = service.mix_metadata != 0,
        .independent_substreams = static_cast<std::uint8_t>(service.independent_substreams)};
    for (std::size_t i = 0; i < out.associated_substreams.size(); ++i) {
        const auto& from = service.associated_substreams[i];
        out.associated_substreams[i] = {.present = from.present != 0,
                                        .bsmod = from.bsmod,
                                        .bsmod_present = from.bsmod_present != 0,
                                        .acmod = from.acmod,
                                        .lfe = from.lfe != 0,
                                        .dsurmod = from.dsurmod,
                                        .mix_metadata = from.mix_metadata != 0,
                                        .substream_priority = from.substream_priority != 0};
    }
    if (service.full_service >= 0) {
        out.full_service = service.full_service != 0;
    }
    if (service.mainid >= 0) {
        out.mainid = service.mainid;
    }
    out.priority = service.priority;
    if (service.asvc >= 0) {
        out.asvc = static_cast<std::uint8_t>(service.asvc);
    }
    return out;
}

[[nodiscard]] iclforge_ts_service_t from_cpp(const ts::ServiceInfo& service) {
    iclforge_ts_service_t out{};
    out.bsmod = service.bsmod;
    out.bsmod_present = service.bsmod_present ? 1 : 0;
    out.acmod = service.acmod;
    out.lfe = service.lfe ? 1 : 0;
    out.channels = service.channels;
    out.bsid = service.bsid;
    out.dsurmod = service.dsurmod;
    out.bit_rate_code = service.bit_rate_code;
    out.sample_rate_code = service.sample_rate_code;
    out.mix_metadata = service.mix_metadata ? 1 : 0;
    out.independent_substreams = service.independent_substreams;
    for (std::size_t i = 0; i < service.associated_substreams.size(); ++i) {
        const auto& from = service.associated_substreams[i];
        out.associated_substreams[i] = {.present = from.present ? 1 : 0,
                                        .bsmod = from.bsmod,
                                        .bsmod_present = from.bsmod_present ? 1 : 0,
                                        .acmod = from.acmod,
                                        .lfe = from.lfe ? 1 : 0,
                                        .dsurmod = from.dsurmod,
                                        .mix_metadata = from.mix_metadata ? 1 : 0,
                                        .substream_priority = from.substream_priority ? 1 : 0};
    }
    out.full_service = service.full_service ? (*service.full_service ? 1 : 0) : -1;
    out.mainid = service.mainid.value_or(-1);
    out.priority = service.priority;
    out.asvc = service.asvc ? static_cast<int>(*service.asvc) : -1;
    return out;
}

[[nodiscard]] Result<ts::AudioTrack> to_cpp(const iclforge_container_track_t& track,
                                            const iclforge_mux_options_t& options) {
    ts::AudioTrack out{.sample_rate = track.sample_rate,
                       .channels = track.channels,
                       .samples_per_frame = track.samples_per_frame};
    switch (track.codec) {
        case ICLFORGE_CONTAINER_CODEC_AC3:
            out.codec = ts::AudioCodec::kAc3;
            break;
        case ICLFORGE_CONTAINER_CODEC_EAC3:
            out.codec = ts::AudioCodec::kEac3;
            break;
        case ICLFORGE_CONTAINER_CODEC_AC4:
            out.codec = ts::AudioCodec::kAc4;
            break;
        case ICLFORGE_CONTAINER_CODEC_TRUEHD:
            out.codec = ts::AudioCodec::kTruehd;
            break;
        case ICLFORGE_CONTAINER_CODEC_MLP:
        case ICLFORGE_CONTAINER_CODEC_OTHER:
            return fail(ICLFORGE_ERROR_MUX_INVALID_TRACK);
    }
    if (options.service != nullptr) {
        out.service = to_cpp(*options.service);
    }
    return out;
}

[[nodiscard]] ts::MuxOptions to_cpp(iclforge_container_t container,
                                    const iclforge_mux_options_t& options) {
    return {.profile = static_cast<ts::BroadcastProfile>(options.ts_profile),
            .program_number = options.ts_program_number,
            .transport_stream_id = options.ts_transport_stream_id,
            .pmt_pid = options.ts_pmt_pid,
            .audio_pid = options.ts_audio_pid,
            .psi_repeat_every_au = options.ts_psi_repeat,
            .source_packets = container == ICLFORGE_CONTAINER_M2TS};
}

[[nodiscard]] ts::ReadOptions to_cpp(const ReadRequest& request) {
    ts::ReadOptions options;
    options.program_number = request.options.program_number;
    options.auto_select = {.ac3 = request.wants(ICLFORGE_CONTAINER_CODEC_AC3),
                           .eac3 = request.wants(ICLFORGE_CONTAINER_CODEC_EAC3),
                           .ac4 = request.wants(ICLFORGE_CONTAINER_CODEC_AC4),
                           .truehd = request.wants_truehd()};
    options.elementary_pid = static_cast<std::uint16_t>(request.options.track);
    options.keys = request.keys;
    return options;
}

[[nodiscard]] iclforge_container_codec_t codec_of(const ts::ReadStream& stream) {
    if (stream.truehd) {
        return ICLFORGE_CONTAINER_CODEC_TRUEHD;
    }
    if (stream.ac4) {
        return ICLFORGE_CONTAINER_CODEC_AC4;
    }
    return stream.eac3 ? ICLFORGE_CONTAINER_CODEC_EAC3 : ICLFORGE_CONTAINER_CODEC_AC3;
}

[[nodiscard]] Contents contents_of(const ts::ReadStream& stream,
                                   std::span<const ts::ReadStream> others) {
    Contents out;
    out.info.codec = codec_of(stream);
    out.info.track = stream.elementary_pid;
    out.info.encrypted = stream.sample_aes || stream.descrambled ? 1 : 0;
    out.info.program_number = stream.program_number;
    out.info.pmt_pid = stream.pmt_pid;
    out.info.stream_type = stream.stream_type;
    out.info.packet_size = static_cast<int>(stream.packet_size);
    out.info.codec_changed = stream.codec_changed ? 1 : 0;
    out.info.language_changed = stream.language_changed ? 1 : 0;
    out.language = stream.language;
    if (stream.service) {
        out.service = from_cpp(*stream.service);
    }
    for (const auto& other : others) {
        out.others.push_back({.info = {.track = other.elementary_pid,
                                       .kind = ICLFORGE_CONTAINER_TRACK_AUDIO,
                                       .codec = codec_of(other),
                                       .encrypted = other.sample_aes || other.descrambled ? 1 : 0},
                              .language = other.language});
    }
    return out;
}

class Writer final : public FileWriter {
   public:
    explicit Writer(ts::Writer impl) : impl_(std::move(impl)) {}

    Result<Bytes> push(std::span<const std::byte> frame, bool) override {
        auto bytes = impl_.push(frame);
        if (!bytes) {
            return std::unexpected(failure(bytes.error()));
        }
        return *std::move(bytes);
    }
    Result<void> push_core(std::span<const std::byte> frame) override {
        if (const auto pushed = impl_.push_core(frame); !pushed) {
            return std::unexpected(failure(pushed.error()));
        }
        return {};
    }
    Result<Bytes> finish() override { return impl_.finalize(); }

   private:
    ts::Writer impl_;
};

class Reader final : public FileReader {
   public:
    explicit Reader(const ts::ReadOptions& options) : impl_(options) {}

    Result<void> push(std::span<const std::byte> chunk, FrameSink& sink) override {
        return checked(impl_.push(chunk, [&sink](std::span<const std::byte> f) { sink.add(f); }));
    }
    Result<void> finish(FrameSink& sink) override {
        return checked(impl_.finish([&sink](std::span<const std::byte> f) { sink.add(f); }));
    }
    std::optional<Contents> contents() const override {
        if (!impl_.stream_found()) {
            return std::nullopt;
        }
        return contents_of(impl_.stream(), impl_.others());
    }

   private:
    [[nodiscard]] static Result<void> checked(const std::expected<void, ts::DemuxError>& result) {
        if (!result) {
            return std::unexpected(failure(result.error()));
        }
        return {};
    }

    ts::Reader impl_;
};

[[nodiscard]] Result<Bytes> mux(iclforge_container_t container,
                                const iclforge_container_track_t& track,
                                const iclforge_mux_options_t& options, const Frames& frames) {
    const auto cpp_track = to_cpp(track, options);
    if (!cpp_track) {
        return std::unexpected(cpp_track.error());
    }
    auto file = ts::mux(*cpp_track, frames.data, to_cpp(container, options));
    if (!file) {
        return std::unexpected(failure(file.error()));
    }
    return *std::move(file);
}

[[nodiscard]] Result<std::unique_ptr<FileWriter>> make_writer(
    iclforge_container_t container, const iclforge_container_track_t& track,
    const iclforge_mux_options_t& options) {
    const auto cpp_track = to_cpp(track, options);
    if (!cpp_track) {
        return std::unexpected(cpp_track.error());
    }
    auto writer = ts::Writer::create(*cpp_track, to_cpp(container, options));
    if (!writer) {
        return std::unexpected(failure(writer.error()));
    }
    return std::make_unique<Writer>(*std::move(writer));
}

[[nodiscard]] Result<ReadFile> demux(std::span<const std::byte> file, const ReadRequest& request) {
    auto read = ts::demux(file, to_cpp(request));
    if (!read) {
        return std::unexpected(failure(read.error()));
    }
    return ReadFile{.contents = contents_of(read->stream, read->others),
                    .frames = std::move(read->payloads),
                    .storage = std::move(read->storage)};
}

[[nodiscard]] std::unique_ptr<FileReader> make_reader(const ReadRequest& request) {
    return std::make_unique<Reader>(to_cpp(request));
}

constexpr Format kFormat{
    .mux = &mux, .make_writer = &make_writer, .demux = &demux, .make_reader = &make_reader};

}  // namespace

const Format* mpegts_format() {
    return &kFormat;
}

}  // namespace iclforge_c::containers
