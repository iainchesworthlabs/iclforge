#include <string_view>

#include "iclforge/containers/matroska/matroska.hpp"
#include "iclforge/containers/matroska/reader.hpp"

#include "internal_containers.hpp"

// The Matroska half of the C API's containers. See internal_containers.hpp.

namespace iclforge_c::containers {

namespace {

namespace mkv = iclforge::containers::matroska;

[[nodiscard]] Failure failure(mkv::MuxError error) {
    const auto status = [error] {
        switch (error) {
            case mkv::MuxError::kNoFrames:
                return ICLFORGE_ERROR_MUX_NO_FRAMES;
            case mkv::MuxError::kInvalidTrack:
                return ICLFORGE_ERROR_MUX_INVALID_TRACK;
            case mkv::MuxError::kFrameTooLarge:
                return ICLFORGE_ERROR_MUX_FRAME_TOO_LARGE;
            case mkv::MuxError::kInvalidOptions:
                return ICLFORGE_ERROR_MUX_INVALID_OPTIONS;
        }
        return ICLFORGE_ERROR_INTERNAL;
    }();
    return {.status = status, .detail = std::string{mkv::describe(error)}};
}

[[nodiscard]] iclforge_status_t status_of(mkv::DemuxError error) {
    switch (error) {
        case mkv::DemuxError::kNotMatroska:
            return ICLFORGE_ERROR_DEMUX_WRONG_FORMAT;
        case mkv::DemuxError::kTruncated:
            return ICLFORGE_ERROR_DEMUX_TRUNCATED;
        case mkv::DemuxError::kMalformed:
            return ICLFORGE_ERROR_DEMUX_MALFORMED;
        case mkv::DemuxError::kNoAudioTrack:
            return ICLFORGE_ERROR_DEMUX_NO_AUDIO;
        case mkv::DemuxError::kLimitExceeded:
            return ICLFORGE_ERROR_DEMUX_LIMIT_EXCEEDED;
        case mkv::DemuxError::kEncryptedTrack:
            return ICLFORGE_ERROR_DEMUX_ENCRYPTED;
        case mkv::DemuxError::kCompressedTrack:
            return ICLFORGE_ERROR_DEMUX_UNSUPPORTED_COMPRESSION;
        case mkv::DemuxError::kMissingKey:
            return ICLFORGE_ERROR_DEMUX_MISSING_KEY;
        case mkv::DemuxError::kWrongKey:
            return ICLFORGE_ERROR_DEMUX_WRONG_KEY;
        case mkv::DemuxError::kUnsupportedEncryption:
            return ICLFORGE_ERROR_DEMUX_UNSUPPORTED_ENCRYPTION;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

[[nodiscard]] Failure failure(mkv::DemuxError error, std::span<const mkv::SkippedTrack> skipped) {
    std::string detail;
    if (mkv::is_encryption_error(error)) {
        detail = mkv::describe_refusal(skipped);
    }
    if (detail.empty()) {
        detail = mkv::describe(error);
    }
    return {.status = status_of(error), .detail = std::move(detail)};
}

[[nodiscard]] std::string_view codec_id_of(iclforge_container_codec_t codec) {
    switch (codec) {
        case ICLFORGE_CONTAINER_CODEC_AC3:
            return mkv::kCodecAc3;
        case ICLFORGE_CONTAINER_CODEC_EAC3:
            return mkv::kCodecEac3;
        case ICLFORGE_CONTAINER_CODEC_TRUEHD:
            return mkv::kCodecTruehd;
        case ICLFORGE_CONTAINER_CODEC_MLP:
            return mkv::kCodecMlp;
        case ICLFORGE_CONTAINER_CODEC_AC4:
        case ICLFORGE_CONTAINER_CODEC_OTHER:
            break;
    }
    return {};
}

[[nodiscard]] iclforge_container_codec_t codec_of(std::string_view codec_id) {
    if (codec_id == mkv::kCodecAc3 || codec_id == mkv::kCodecAc3Bsid9 ||
        codec_id == mkv::kCodecAc3Bsid10) {
        return ICLFORGE_CONTAINER_CODEC_AC3;
    }
    if (codec_id == mkv::kCodecEac3) {
        return ICLFORGE_CONTAINER_CODEC_EAC3;
    }
    if (codec_id == mkv::kCodecTruehd) {
        return ICLFORGE_CONTAINER_CODEC_TRUEHD;
    }
    if (codec_id == mkv::kCodecMlp) {
        return ICLFORGE_CONTAINER_CODEC_MLP;
    }
    return ICLFORGE_CONTAINER_CODEC_OTHER;
}

// An empty codec_id, from a codec Matroska has no identifier for, is the library's kInvalidTrack.
[[nodiscard]] mkv::AudioTrack to_cpp(const iclforge_container_track_t& track) {
    return {.codec_id = track.codec_id != nullptr ? std::string{track.codec_id}
                                                  : std::string{codec_id_of(track.codec)},
            .sample_rate = track.sample_rate,
            .channels = track.channels,
            .samples_per_frame = track.samples_per_frame,
            .language = text_or(track.language, "und"),
            .bit_depth = track.bit_depth};
}

[[nodiscard]] mkv::MuxOptions to_cpp(const iclforge_mux_options_t& options) {
    return {.cluster_ms = options.cluster_ms,
            .writing_app = text_or(options.writing_app, "iclforge")};
}

[[nodiscard]] mkv::ReadOptions to_cpp(const ReadRequest& request) {
    mkv::ReadOptions options;
    options.track_number = request.options.track;
    options.auto_select = {.ac3 = request.wants(ICLFORGE_CONTAINER_CODEC_AC3),
                           .eac3 = request.wants(ICLFORGE_CONTAINER_CODEC_EAC3),
                           .truehd = request.wants_truehd()};
    options.keys = request.keys;
    return options;
}

[[nodiscard]] Contents contents_of(const mkv::ReadTrack& track,
                                   std::span<const mkv::SkippedTrack> skipped) {
    Contents out;
    out.info.codec = codec_of(track.codec_id);
    out.info.track = track.track_number;
    out.info.sample_rate = track.sample_rate;
    out.info.channels = track.channels;
    out.info.encrypted = track.encryption.has_value() ? 1 : 0;
    out.codec_id = track.codec_id;
    out.language = track.language;
    for (const auto& other : skipped) {
        out.others.push_back(
            {.info = {.track = other.track_number,
                      .kind = static_cast<iclforge_container_track_kind_t>(other.kind),
                      .codec = codec_of(other.codec_id),
                      .encrypted = other.encryption.has_value() ? 1 : 0},
             .codec_id = other.codec_id,
             .language = other.language});
    }
    return out;
}
static_assert(static_cast<int>(mkv::TrackKind::kAudio) == ICLFORGE_CONTAINER_TRACK_AUDIO);
static_assert(static_cast<int>(mkv::TrackKind::kVideo) == ICLFORGE_CONTAINER_TRACK_VIDEO);
static_assert(static_cast<int>(mkv::TrackKind::kText) == ICLFORGE_CONTAINER_TRACK_TEXT);
static_assert(static_cast<int>(mkv::TrackKind::kOther) == ICLFORGE_CONTAINER_TRACK_OTHER);

class Writer final : public FileWriter {
   public:
    explicit Writer(mkv::Writer impl) : impl_(std::move(impl)) {}

    Bytes header() const override { return impl_.header(); }
    Result<Bytes> push(std::span<const std::byte> frame, bool key) override {
        auto bytes = impl_.push(frame, key);
        if (!bytes) {
            return std::unexpected(failure(bytes.error()));
        }
        return *std::move(bytes);
    }
    Result<Bytes> finish() override { return impl_.finalize(); }

   private:
    mkv::Writer impl_;
};

class Reader final : public FileReader {
   public:
    explicit Reader(const mkv::ReadOptions& options) : impl_(options) {}

    Result<void> push(std::span<const std::byte> chunk, FrameSink& sink) override {
        return checked(impl_.push(chunk, [&sink](std::span<const std::byte> f) { sink.add(f); }));
    }
    Result<void> finish(FrameSink&) override { return checked(impl_.finish()); }
    std::optional<Contents> contents() const override {
        if (!impl_.track_found()) {
            return std::nullopt;
        }
        return contents_of(impl_.track(), impl_.skipped());
    }

   private:
    [[nodiscard]] Result<void> checked(const std::expected<void, mkv::DemuxError>& result) const {
        if (!result) {
            return std::unexpected(failure(result.error(), impl_.skipped()));
        }
        return {};
    }

    mkv::Reader impl_;
};

[[nodiscard]] Result<Bytes> mux(iclforge_container_t, const iclforge_container_track_t& track,
                                const iclforge_mux_options_t& options, const Frames& frames) {
    auto cpp_options = to_cpp(options);
    cpp_options.key_frames = frames.key;
    auto file = mkv::mux(to_cpp(track), frames.data, cpp_options);
    if (!file) {
        return std::unexpected(failure(file.error()));
    }
    return *std::move(file);
}

[[nodiscard]] Result<std::unique_ptr<FileWriter>> make_writer(
    iclforge_container_t, const iclforge_container_track_t& track,
    const iclforge_mux_options_t& options) {
    auto writer = mkv::Writer::create(to_cpp(track), to_cpp(options));
    if (!writer) {
        return std::unexpected(failure(writer.error()));
    }
    return std::make_unique<Writer>(*std::move(writer));
}

[[nodiscard]] Result<ReadFile> demux(std::span<const std::byte> file, const ReadRequest& request) {
    const auto options = to_cpp(request);
    auto read = mkv::demux(file, options);
    if (!read) {
        const auto refused = mkv::is_encryption_error(read.error())
                                 ? mkv::list_refused_tracks(file, options)
                                 : std::expected<std::vector<mkv::SkippedTrack>, mkv::DemuxError>{};
        return std::unexpected(
            failure(read.error(), refused ? std::span<const mkv::SkippedTrack>{*refused}
                                          : std::span<const mkv::SkippedTrack>{}));
    }
    return ReadFile{.contents = contents_of(read->track, read->skipped),
                    .frames = std::move(read->frames),
                    .storage = std::move(read->storage)};
}

[[nodiscard]] std::unique_ptr<FileReader> make_reader(const ReadRequest& request) {
    return std::make_unique<Reader>(to_cpp(request));
}

constexpr Format kFormat{
    .mux = &mux, .make_writer = &make_writer, .demux = &demux, .make_reader = &make_reader};

}  // namespace

const Format* matroska_format() {
    return &kFormat;
}

}  // namespace iclforge_c::containers
