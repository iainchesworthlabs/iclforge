#include <algorithm>
#include <string_view>

#include "iclforge/containers/mp4/mp4.hpp"
#include "iclforge/containers/mp4/reader.hpp"

#include "internal_containers.hpp"

// The MP4 half of the C API's containers, whole files and fragmented ones. See
// internal_containers.hpp.

namespace iclforge_c::containers {

namespace {

namespace mp4 = iclforge::containers::mp4;

[[nodiscard]] Failure failure(mp4::MuxError error) {
    const auto status = [error] {
        switch (error) {
            case mp4::MuxError::kNoFrames:
                return ICLFORGE_ERROR_MUX_NO_FRAMES;
            case mp4::MuxError::kInvalidTrack:
                return ICLFORGE_ERROR_MUX_INVALID_TRACK;
            case mp4::MuxError::kFileTooLarge:
                return ICLFORGE_ERROR_MUX_FILE_TOO_LARGE;
            case mp4::MuxError::kInvalidOptions:
                return ICLFORGE_ERROR_MUX_INVALID_OPTIONS;
        }
        return ICLFORGE_ERROR_INTERNAL;
    }();
    return {.status = status, .detail = std::string{mp4::describe(error)}};
}

[[nodiscard]] iclforge_status_t status_of(mp4::DemuxError error) {
    switch (error) {
        case mp4::DemuxError::kNotIsobmff:
            return ICLFORGE_ERROR_DEMUX_WRONG_FORMAT;
        case mp4::DemuxError::kTruncated:
            return ICLFORGE_ERROR_DEMUX_TRUNCATED;
        case mp4::DemuxError::kMalformed:
            return ICLFORGE_ERROR_DEMUX_MALFORMED;
        case mp4::DemuxError::kNoAudioTrack:
            return ICLFORGE_ERROR_DEMUX_NO_AUDIO;
        case mp4::DemuxError::kLimitExceeded:
            return ICLFORGE_ERROR_DEMUX_LIMIT_EXCEEDED;
        case mp4::DemuxError::kMoovAfterMdat:
            return ICLFORGE_ERROR_DEMUX_INDEX_AT_END;
        case mp4::DemuxError::kProtectedTrack:
            return ICLFORGE_ERROR_DEMUX_ENCRYPTED;
        case mp4::DemuxError::kMissingKey:
            return ICLFORGE_ERROR_DEMUX_MISSING_KEY;
        case mp4::DemuxError::kWrongKey:
            return ICLFORGE_ERROR_DEMUX_WRONG_KEY;
        case mp4::DemuxError::kUnsupportedProtection:
            return ICLFORGE_ERROR_DEMUX_UNSUPPORTED_ENCRYPTION;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

[[nodiscard]] Failure failure(mp4::DemuxError error, std::span<const mp4::SkippedTrack> refused) {
    return {.status = status_of(error),
            .detail = mp4::is_protection_error(error) && !refused.empty()
                          ? mp4::describe_refusal(refused)
                          : std::string{mp4::describe(error)}};
}

[[nodiscard]] std::string_view codec_id_of(iclforge_container_codec_t codec) {
    switch (codec) {
        case ICLFORGE_CONTAINER_CODEC_AC3:
            return mp4::kCodecAc3;
        case ICLFORGE_CONTAINER_CODEC_EAC3:
            return mp4::kCodecEac3;
        case ICLFORGE_CONTAINER_CODEC_AC4:
            return mp4::kCodecAc4;
        case ICLFORGE_CONTAINER_CODEC_TRUEHD:
            return mp4::kCodecTruehd;
        case ICLFORGE_CONTAINER_CODEC_MLP:
        case ICLFORGE_CONTAINER_CODEC_OTHER:
            break;
    }
    return {};
}

[[nodiscard]] iclforge_container_codec_t codec_of(std::string_view codec_id) {
    for (const auto codec : {ICLFORGE_CONTAINER_CODEC_AC3, ICLFORGE_CONTAINER_CODEC_EAC3,
                             ICLFORGE_CONTAINER_CODEC_AC4, ICLFORGE_CONTAINER_CODEC_TRUEHD}) {
        if (codec_id == codec_id_of(codec)) {
            return codec;
        }
    }
    return ICLFORGE_CONTAINER_CODEC_OTHER;
}

[[nodiscard]] mp4::AudioTrack to_cpp(const iclforge_container_track_t& track) {
    mp4::AudioTrack out{.codec_id = std::string{codec_id_of(track.codec)},
                        .sample_rate = track.sample_rate,
                        .channels = track.channels,
                        .samples_per_frame = track.samples_per_frame,
                        .codec_config = {},
                        .language = text_or(track.language, "und"),
                        .timescale = track.timescale};
    const auto config = std::as_bytes(std::span{track.codec_config, track.codec_config_size});
    out.codec_config.assign(config.begin(), config.end());
    return out;
}

[[nodiscard]] mp4::FragmentOptions fragment_options(const iclforge_mux_options_t& options) {
    mp4::FragmentOptions out;
    out.writing_app = text_or(options.writing_app, "iclforge");
    out.frames_per_fragment = options.frames_per_fragment;
    out.object_audio_brand = options.object_audio_brand != 0;
    out.playlist_window_segments = 1;  // nothing here reads the window, so it keeps the least
    // An empty name between two commas is refused with the other names that are not four
    // characters.
    for (std::string_view rest = options.brands != nullptr ? options.brands : ""; !rest.empty();) {
        const auto comma = rest.find(',');
        out.brands.emplace_back(rest.substr(0, comma));
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
    }
    return out;
}

[[nodiscard]] mp4::ReadOptions to_cpp(const ReadRequest& request) {
    mp4::ReadOptions options;
    options.track_id = static_cast<std::uint32_t>(request.options.track);
    options.auto_select = {.ac3 = request.wants(ICLFORGE_CONTAINER_CODEC_AC3),
                           .eac3 = request.wants(ICLFORGE_CONTAINER_CODEC_EAC3),
                           .ac4 = request.wants(ICLFORGE_CONTAINER_CODEC_AC4),
                           .truehd = request.wants_truehd()};
    options.keys = request.keys;
    return options;
}

[[nodiscard]] Contents contents_of(const mp4::ReadTrack& track,
                                   std::span<const mp4::SkippedTrack> skipped) {
    Contents out;
    out.info.codec = codec_of(track.codec_id);
    out.info.track = track.track_id;
    out.info.sample_rate = track.sample_rate;
    out.info.channels = track.channels;
    out.info.timescale = track.timescale;
    out.info.movie_timescale = track.movie_timescale;
    out.info.encrypted = track.protection.has_value() ? 1 : 0;
    out.codec_id = track.codec_id;
    out.language = track.language;
    out.codec_config = track.codec_config.payload;
    for (const auto& edit : track.edits) {
        out.edits.push_back({.duration = edit.segment_duration,
                             .media_time = edit.media_time,
                             .media_rate = static_cast<double>(edit.media_rate) / 65536.0});
    }
    for (const auto& other : skipped) {
        out.others.push_back(
            {.info = {.track = other.track_id,
                      .kind = static_cast<iclforge_container_track_kind_t>(other.kind),
                      .codec = codec_of(other.codec_id),
                      .encrypted = other.protection.has_value() ? 1 : 0},
             .codec_id = other.codec_id,
             .language = other.language});
    }
    return out;
}
static_assert(static_cast<int>(mp4::TrackKind::kAudio) == ICLFORGE_CONTAINER_TRACK_AUDIO);
static_assert(static_cast<int>(mp4::TrackKind::kVideo) == ICLFORGE_CONTAINER_TRACK_VIDEO);
static_assert(static_cast<int>(mp4::TrackKind::kText) == ICLFORGE_CONTAINER_TRACK_TEXT);
static_assert(static_cast<int>(mp4::TrackKind::kOther) == ICLFORGE_CONTAINER_TRACK_OTHER);

class Writer final : public FileWriter {
   public:
    explicit Writer(mp4::FragmentWriter impl) : impl_(std::move(impl)) {}

    Bytes header() const override { return impl_.init_segment(); }
    Result<Bytes> push(std::span<const std::byte> frame, bool key) override {
        return bytes_of(impl_.push(frame, key));
    }
    Result<Bytes> finish() override { return bytes_of(impl_.finalize()); }

   private:
    [[nodiscard]] static Result<Bytes> bytes_of(
        std::expected<std::optional<mp4::MediaSegment>, mp4::MuxError> segment) {
        if (!segment) {
            return std::unexpected(failure(segment.error()));
        }
        return segment->has_value() ? std::move((*segment)->bytes) : Bytes{};
    }

    mp4::FragmentWriter impl_;
};

class Reader final : public FileReader {
   public:
    explicit Reader(const mp4::ReadOptions& options) : impl_(options) {}

    Result<void> push(std::span<const std::byte> chunk, FrameSink& sink) override {
        return checked(impl_.push(chunk, [&sink](std::span<const std::byte> f) { sink.add(f); }));
    }
    Result<void> finish(FrameSink&) override { return checked(impl_.finish()); }
    std::optional<Contents> contents() const override {
        if (!impl_.track_found()) {
            return std::nullopt;
        }
        return contents_of(impl_.track(), impl_.refused_tracks());
    }

   private:
    [[nodiscard]] Result<void> checked(const std::expected<void, mp4::DemuxError>& result) const {
        if (!result) {
            return std::unexpected(failure(result.error(), impl_.refused_tracks()));
        }
        return {};
    }

    mp4::Reader impl_;
};

[[nodiscard]] Result<Bytes> mux(iclforge_container_t container,
                                const iclforge_container_track_t& track,
                                const iclforge_mux_options_t& options, const Frames& frames) {
    if (container == ICLFORGE_CONTAINER_FRAGMENTED_MP4) {
        auto cpp_options = fragment_options(options);
        cpp_options.sync_samples = frames.key;
        auto output = mp4::fragment(to_cpp(track), frames.data, cpp_options);
        if (!output) {
            return std::unexpected(failure(output.error()));
        }
        Bytes file = std::move(output->init_segment);
        for (const auto& segment : output->media_segments) {
            file.insert(file.end(), segment.bytes.begin(), segment.bytes.end());
        }
        return file;
    }
    mp4::MuxOptions cpp_options;
    cpp_options.writing_app = text_or(options.writing_app, "iclforge");
    cpp_options.sync_samples = frames.key;
    if (options.has_edit != 0) {
        cpp_options.edit = mp4::MuxOptions::Edit{.start_samples = options.edit_start,
                                                 .duration_samples = options.edit_duration};
    }
    auto file = mp4::mux(to_cpp(track), frames.data, cpp_options);
    if (!file) {
        return std::unexpected(failure(file.error()));
    }
    return *std::move(file);
}

[[nodiscard]] Result<std::unique_ptr<FileWriter>> make_writer(
    iclforge_container_t container, const iclforge_container_track_t& track,
    const iclforge_mux_options_t& options) {
    if (container != ICLFORGE_CONTAINER_FRAGMENTED_MP4) {
        return fail(ICLFORGE_ERROR_MUX_INVALID_OPTIONS);
    }
    auto writer = mp4::FragmentWriter::create(to_cpp(track), fragment_options(options));
    if (!writer) {
        return std::unexpected(failure(writer.error()));
    }
    return std::make_unique<Writer>(*std::move(writer));
}

[[nodiscard]] Result<ReadFile> demux(std::span<const std::byte> file, const ReadRequest& request) {
    const auto options = to_cpp(request);
    auto read = mp4::demux(file, options);
    if (!read) {
        std::vector<mp4::SkippedTrack> refused;
        if (mp4::is_protection_error(read.error())) {
            refused = mp4::list_refused_tracks(file, options).value_or(std::move(refused));
        }
        return std::unexpected(failure(read.error(), refused));
    }
    ReadFile out{.contents = contents_of(read->track, read->skipped),
                 .frames = std::move(read->samples)};
    out.storage.push_back(std::move(read->storage));
    return out;
}

[[nodiscard]] std::unique_ptr<FileReader> make_reader(const ReadRequest& request) {
    return std::make_unique<Reader>(to_cpp(request));
}

constexpr Format kFormat{
    .mux = &mux, .make_writer = &make_writer, .demux = &demux, .make_reader = &make_reader};

}  // namespace

const Format* mp4_format() {
    return &kFormat;
}

}  // namespace iclforge_c::containers
