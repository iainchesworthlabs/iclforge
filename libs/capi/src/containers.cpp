#include <algorithm>
#include <array>
#include <limits>
#include <string_view>

#include "iclforge/containers/iec61937/iec61937.hpp"
#include "iclforge/containers/iec61937/mat.hpp"

#include "internal.hpp"
#include "internal_containers.hpp"

// The C API's container functions and its IEC 61937 bursts. The containers themselves are in
// containers_matroska.cpp, containers_mp4.cpp and containers_mpegts.cpp: see
// internal_containers.hpp.

namespace {

namespace cc = iclforge_c::containers;
namespace burst = iclforge::containers::iec61937;
using iclforge_c::guard;
using iclforge_c::stored_value;

// A C string or buffer as bytes.
[[nodiscard]] std::span<const std::byte> bytes_of(const uint8_t* data, size_t size) {
    return std::as_bytes(std::span<const uint8_t>{data, size});
}

[[nodiscard]] const uint8_t* bytes_to_c(std::span<const std::byte> bytes, size_t* out_size) {
    if (out_size != nullptr) {
        *out_size = bytes.size();
    }
    return bytes.empty() ? nullptr
                         : static_cast<const uint8_t*>(static_cast<const void*>(bytes.data()));
}

[[nodiscard]] iclforge_bytes_t* make_bytes(cc::Bytes data) {
    return std::make_unique<iclforge_bytes>(iclforge_bytes{.data = std::move(data)}).release();
}

[[nodiscard]] bool known_container(iclforge_container_t container) {
    const int value = stored_value(container);
    return value >= ICLFORGE_CONTAINER_MATROSKA && value <= ICLFORGE_CONTAINER_M2TS;
}

// Null for one that is not in this build.
[[nodiscard]] const cc::Format* format_of(iclforge_container_t container) {
    switch (container) {
        case ICLFORGE_CONTAINER_MATROSKA:
            return cc::matroska_format();
        case ICLFORGE_CONTAINER_MP4:
        case ICLFORGE_CONTAINER_FRAGMENTED_MP4:
            return cc::mp4_format();
        case ICLFORGE_CONTAINER_MPEGTS:
        case ICLFORGE_CONTAINER_M2TS:
            return cc::mpegts_format();
    }
    return nullptr;
}

[[nodiscard]] bool valid(const iclforge_container_track_t& track) {
    const int codec = stored_value(track.codec);
    return codec >= ICLFORGE_CONTAINER_CODEC_AC3 && codec <= ICLFORGE_CONTAINER_CODEC_OTHER &&
           (track.codec_config != nullptr || track.codec_config_size == 0) &&
           iclforge_c::reserved_words_clear(track);
}

[[nodiscard]] bool valid(const iclforge_mux_options_t& options) {
    const int profile = stored_value(options.ts_profile);
    return profile >= ICLFORGE_TS_PROFILE_DVB && profile <= ICLFORGE_TS_PROFILE_BLURAY &&
           iclforge_c::reserved_words_clear(options);
}

// A decoder can start at each AC-3 and E-AC-3 frame, and at a TrueHD or MLP unit that has a major
// sync: format_sync after the unit's 4-byte header (TH spec section 5), 0xF8726FBA for TrueHD and
// 0xF8726FBB for MLP.
[[nodiscard]] bool starts_decoder(iclforge_container_codec_t codec,
                                  std::span<const std::byte> frame) {
    if (codec != ICLFORGE_CONTAINER_CODEC_TRUEHD && codec != ICLFORGE_CONTAINER_CODEC_MLP) {
        return true;
    }
    return frame.size() >= 8 && frame[4] == std::byte{0xF8} && frame[5] == std::byte{0x72} &&
           frame[6] == std::byte{0x6F} &&
           (frame[7] == std::byte{0xBA} || frame[7] == std::byte{0xBB});
}

[[nodiscard]] iclforge_status_t read_request(iclforge_container_t container,
                                             const iclforge_demux_options_t* options,
                                             cc::ReadRequest& out, std::string& detail) {
    if (options == nullptr) {
        return ICLFORGE_OK;
    }
    out.options = *options;
    const bool transport =
        container == ICLFORGE_CONTAINER_MPEGTS || container == ICLFORGE_CONTAINER_M2TS;
    const std::uint64_t largest_track = transport ? 0x1FFFU
                                        : container == ICLFORGE_CONTAINER_MATROSKA
                                            ? std::numeric_limits<std::uint64_t>::max()
                                            : std::numeric_limits<std::uint32_t>::max();
    if (!iclforge_c::reserved_words_clear(*options) || options->track > largest_track ||
        (options->keys == nullptr && options->keys_size != 0)) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    if (options->keys != nullptr) {
        auto keys = iclforge::base::crypto::parse_decryption_keys(
            std::as_bytes(std::span<const char>{options->keys, options->keys_size}), "keys");
        if (!keys) {
            detail = keys.error().message;
            return ICLFORGE_ERROR_DEMUX_BAD_KEYS;
        }
        out.keys = std::make_shared<const iclforge::base::crypto::DecryptionKeys>(*std::move(keys));
    }
    return ICLFORGE_OK;
}

[[nodiscard]] iclforge_status_t from_cpp(burst::WrapError error) {
    switch (error) {
        case burst::WrapError::kNotAFrame:
            return ICLFORGE_ERROR_BURST_NOT_A_FRAME;
        case burst::WrapError::kFrameTooLarge:
            return ICLFORGE_ERROR_BURST_FRAME_TOO_LARGE;
        case burst::WrapError::kUnsupportedRate:
            return ICLFORGE_ERROR_BURST_UNSUPPORTED_RATE;
        case burst::WrapError::kRateChanged:
            return ICLFORGE_ERROR_BURST_RATE_CHANGED;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

[[nodiscard]] iclforge_status_t from_cpp(burst::UnwrapError error) {
    switch (error) {
        case burst::UnwrapError::kNoSync:
            return ICLFORGE_ERROR_BURST_NO_SYNC;
        case burst::UnwrapError::kTruncatedBurst:
            return ICLFORGE_ERROR_BURST_TRUNCATED;
        case burst::UnwrapError::kPayloadTooLarge:
            return ICLFORGE_ERROR_BURST_INVALID;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

[[nodiscard]] iclforge_status_t from_cpp(burst::MatError error) {
    switch (error) {
        case burst::MatError::kNotAnAccessUnit:
            return ICLFORGE_ERROR_BURST_NOT_A_FRAME;
        case burst::MatError::kNoSync:
            return ICLFORGE_ERROR_BURST_NO_SYNC;
        case burst::MatError::kTruncatedBurst:
            return ICLFORGE_ERROR_BURST_TRUNCATED;
        case burst::MatError::kNotMat:
        case burst::MatError::kBadCode:
        case burst::MatError::kBadAccessUnit:
            return ICLFORGE_ERROR_BURST_INVALID;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

static_assert(static_cast<int>(burst::BurstDataType::kAc3) == ICLFORGE_BURST_AC3);
static_assert(static_cast<int>(burst::BurstDataType::kEac3) == ICLFORGE_BURST_EAC3);
static_assert(static_cast<int>(burst::BurstDataType::kAc4) == ICLFORGE_BURST_AC4);
static_assert(static_cast<int>(burst::BurstDataType::kAc4Hbr4) == ICLFORGE_BURST_AC4_HBR4);
static_assert(static_cast<int>(burst::BurstDataType::kAc4Hbr16) == ICLFORGE_BURST_AC4_HBR16);
static_assert(static_cast<int>(burst::BurstDataType::kAc4Ld) == ICLFORGE_BURST_AC4_LD);
static_assert(burst::kMatPc == ICLFORGE_BURST_TRUEHD);

// The preamble's Pa and Pb in one byte order or the other, and Pc naming MAT.
[[nodiscard]] bool starts_with_mat(std::span<const std::byte> carrier) {
    if (carrier.size() < 6) {
        return false;
    }
    const auto at = [carrier](std::size_t i) { return std::to_integer<unsigned>(carrier[i]); };
    const bool big = at(0) == 0xF8 && at(1) == 0x72 && at(2) == 0x4E && at(3) == 0x1F;
    const bool little = at(0) == 0x72 && at(1) == 0xF8 && at(2) == 0x1F && at(3) == 0x4E;
    return (big && (at(5) & 0x1FU) == ICLFORGE_BURST_TRUEHD) ||
           (little && (at(4) & 0x1FU) == ICLFORGE_BURST_TRUEHD);
}

// iclforge::containers::mpegts::ServiceInfo{}'s defaults, as the test of this file checks. One
// constant that iclforge_ts_service_init() copies: MSVC 14.52 for Arm64 loses some of the stores
// when a function sets the structure to {} and then its members, and left channels and bsid at 0.
constexpr iclforge_ts_service_t kServiceDefaults = [] {
    iclforge_ts_service_t service{};
    service.bsmod_present = 1;
    service.acmod = 2;
    service.channels = 2;
    service.bsid = 8;
    service.independent_substreams = 1;
    for (auto& substream : service.associated_substreams) {
        substream.bsmod_present = 1;
        substream.acmod = 2;
    }
    service.full_service = -1;
    service.mainid = -1;
    service.priority = 3;
    service.asvc = -1;
    return service;
}();

// The defaults of each container's own options, and those of an .m2ts file, whose two PIDs are
// those of iclforge::containers::mpegts::m2ts_options(). Constants for the same reason.
constexpr iclforge_mux_options_t mux_defaults(bool m2ts) {
    iclforge_mux_options_t options{};
    options.cluster_ms = 1000;
    options.frames_per_fragment = 48;
    options.ts_profile = m2ts ? ICLFORGE_TS_PROFILE_BLURAY : ICLFORGE_TS_PROFILE_DVB;
    options.ts_program_number = 1;
    options.ts_transport_stream_id = 1;
    options.ts_pmt_pid = m2ts ? 0x0100 : 0x1000;
    options.ts_audio_pid = m2ts ? 0x1100 : 0x0100;
    return options;
}
constexpr iclforge_mux_options_t kMuxDefaults = mux_defaults(false);
constexpr iclforge_mux_options_t kM2tsMuxDefaults = mux_defaults(true);

}  // namespace

struct iclforge_muxer {
    std::unique_ptr<cc::FileWriter> impl;
    iclforge_container_codec_t codec = ICLFORGE_CONTAINER_CODEC_EAC3;
    bool finished = false;
};

struct iclforge_demuxed {
    cc::ReadFile file;
};

struct iclforge_demuxer {
    std::unique_ptr<cc::FileReader> impl;
    cc::FrameSink frames;
    std::optional<cc::Contents> contents;
    std::string detail;
    bool finished = false;

    // What every call ends with: the contents as they are now, and the words of an error.
    [[nodiscard]] iclforge_status_t settle(const cc::Result<void>& result) {
        contents = impl->contents();
        if (!result) {
            detail = result.error().detail;
            if (detail.empty()) {
                detail = iclforge_status_message(result.error().status);
            }
            return result.error().status;
        }
        return ICLFORGE_OK;
    }
};

struct iclforge_burst_packer {
    iclforge_burst_type_t type = ICLFORGE_BURST_AC3;
    burst::Eac3BurstPacker eac3;
    burst::MatPacker mat;
    std::optional<burst::Ac4BurstPacker> ac4;
};

extern "C" {

void iclforge_container_track_init(iclforge_container_track_t* track) {
    if (track == nullptr) {
        return;
    }
    *track = iclforge_container_track_t{.codec = ICLFORGE_CONTAINER_CODEC_EAC3,
                                        .codec_id = nullptr,
                                        .sample_rate = 48000,
                                        .channels = 2,
                                        .samples_per_frame = ICLFORGE_SAMPLES_PER_FRAME,
                                        .timescale = 0,
                                        .bit_depth = 0,
                                        .language = nullptr,
                                        .codec_config = nullptr,
                                        .codec_config_size = 0,
                                        .reserved = {}};
}

void iclforge_ts_service_init(iclforge_ts_service_t* service) {
    if (service == nullptr) {
        return;
    }
    *service = kServiceDefaults;
}

iclforge_status_t iclforge_ts_service_from_scan(const iclforge_scanned_stream_t* stream,
                                                iclforge_ts_service_t* service) {
    if (stream == nullptr || service == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    iclforge_ts_service_init(service);
    const auto& scanned = stream->data;
    service->bsmod = scanned.bsmod;
    service->bsmod_present = scanned.bsmod_present ? 1 : 0;
    service->acmod = static_cast<int>(scanned.acmod);
    service->lfe = scanned.lfe ? 1 : 0;
    service->channels = scanned.channels;
    service->bsid = scanned.bsid;
    service->dsurmod = scanned.dsurmod;
    service->bit_rate_code = scanned.bit_rate_code;
    service->sample_rate_code = static_cast<int>(scanned.sample_rate);
    service->mix_metadata = scanned.mix_metadata ? 1 : 0;
    service->independent_substreams = scanned.independent_substreams;
    for (std::size_t i = 0; i < scanned.associated_substreams.size(); ++i) {
        const auto& from = scanned.associated_substreams[i];
        auto& to = service->associated_substreams[i];
        to.present = from.present ? 1 : 0;
        to.bsmod = from.bsmod;
        to.bsmod_present = from.bsmod_present ? 1 : 0;
        to.acmod = static_cast<int>(from.acmod);
        to.lfe = from.lfe ? 1 : 0;
        to.mix_metadata = from.mix_metadata ? 1 : 0;
    }
    return ICLFORGE_OK;
}

void iclforge_mux_options_init(iclforge_mux_options_t* options, iclforge_container_t container) {
    if (options == nullptr) {
        return;
    }
    *options = stored_value(container) == ICLFORGE_CONTAINER_M2TS ? kM2tsMuxDefaults : kMuxDefaults;
}

iclforge_status_t iclforge_mux(iclforge_container_t container,
                               const iclforge_container_track_t* track,
                               const iclforge_mux_options_t* options, const uint8_t* const* frames,
                               const size_t* frame_sizes, size_t frame_count,
                               const uint8_t* key_frames, iclforge_bytes_t** out_file) {
    if (!known_container(container) || track == nullptr || !valid(*track) ||
        (options != nullptr && !valid(*options)) || out_file == nullptr ||
        (frame_count != 0 && (frames == nullptr || frame_sizes == nullptr))) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    for (std::size_t i = 0; i < frame_count; ++i) {
        if (frames[i] == nullptr && frame_sizes[i] != 0) {
            return ICLFORGE_ERROR_INVALID_ARGUMENT;
        }
    }
    const auto* format = format_of(container);
    if (format == nullptr) {
        return ICLFORGE_ERROR_UNSUPPORTED;
    }
    return guard([&]() -> iclforge_status_t {
        iclforge_mux_options_t defaults;
        iclforge_mux_options_init(&defaults, container);
        cc::Frames list;
        list.data.reserve(frame_count);
        list.key.reserve(frame_count);
        for (std::size_t i = 0; i < frame_count; ++i) {
            const auto frame = bytes_of(frames[i], frame_sizes[i]);
            list.data.push_back(frame);
            list.key.push_back(key_frames != nullptr ? key_frames[i] != 0
                                                     : starts_decoder(track->codec, frame));
        }
        auto file = format->mux(container, *track, options != nullptr ? *options : defaults, list);
        if (!file) {
            return file.error().status;
        }
        *out_file = make_bytes(*std::move(file));
        return ICLFORGE_OK;
    });
}

iclforge_status_t iclforge_muxer_create(iclforge_container_t container,
                                        const iclforge_container_track_t* track,
                                        const iclforge_mux_options_t* options,
                                        iclforge_muxer_t** out_muxer) {
    if (!known_container(container) || track == nullptr || !valid(*track) ||
        (options != nullptr && !valid(*options)) || out_muxer == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    const auto* format = format_of(container);
    if (format == nullptr) {
        return ICLFORGE_ERROR_UNSUPPORTED;
    }
    return guard([&]() -> iclforge_status_t {
        iclforge_mux_options_t defaults;
        iclforge_mux_options_init(&defaults, container);
        auto writer =
            format->make_writer(container, *track, options != nullptr ? *options : defaults);
        if (!writer) {
            return writer.error().status;
        }
        *out_muxer = std::make_unique<iclforge_muxer>(
                         iclforge_muxer{.impl = *std::move(writer), .codec = track->codec})
                         .release();
        return ICLFORGE_OK;
    });
}

void iclforge_muxer_destroy(iclforge_muxer_t* muxer) {
    delete muxer;
}

iclforge_status_t iclforge_muxer_header(const iclforge_muxer_t* muxer,
                                        iclforge_bytes_t** out_bytes) {
    if (muxer == nullptr || out_bytes == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        *out_bytes = make_bytes(muxer->impl->header());
        return ICLFORGE_OK;
    });
}

iclforge_status_t iclforge_muxer_push(iclforge_muxer_t* muxer, const uint8_t* frame,
                                      size_t frame_size, int key_frame,
                                      iclforge_bytes_t** out_bytes) {
    if (muxer == nullptr || frame == nullptr || out_bytes == nullptr || muxer->finished ||
        key_frame < -1 || key_frame > 1) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        const auto data = bytes_of(frame, frame_size);
        auto bytes = muxer->impl->push(
            data, key_frame < 0 ? starts_decoder(muxer->codec, data) : key_frame != 0);
        if (!bytes) {
            return bytes.error().status;
        }
        *out_bytes = make_bytes(*std::move(bytes));
        return ICLFORGE_OK;
    });
}

iclforge_status_t iclforge_muxer_push_core(iclforge_muxer_t* muxer, const uint8_t* frame,
                                           size_t frame_size) {
    if (muxer == nullptr || frame == nullptr || muxer->finished) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        const auto pushed = muxer->impl->push_core(bytes_of(frame, frame_size));
        return pushed ? ICLFORGE_OK : pushed.error().status;
    });
}

iclforge_status_t iclforge_muxer_finish(iclforge_muxer_t* muxer, iclforge_bytes_t** out_bytes) {
    if (muxer == nullptr || out_bytes == nullptr || muxer->finished) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        auto bytes = muxer->impl->finish();
        muxer->finished = true;
        if (!bytes) {
            return bytes.error().status;
        }
        *out_bytes = make_bytes(*std::move(bytes));
        return ICLFORGE_OK;
    });
}

void iclforge_demux_options_init(iclforge_demux_options_t* options) {
    if (options != nullptr) {
        *options = iclforge_demux_options_t{};
    }
}

iclforge_status_t iclforge_container_contents_track(const iclforge_container_contents_t* contents,
                                                    iclforge_container_track_info_t* info) {
    if (contents == nullptr || info == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    *info = contents->info;
    return ICLFORGE_OK;
}

const char* iclforge_container_contents_codec_id(const iclforge_container_contents_t* contents) {
    return contents == nullptr ? "" : contents->codec_id.c_str();
}

const char* iclforge_container_contents_language(const iclforge_container_contents_t* contents) {
    return contents == nullptr ? "" : contents->language.c_str();
}

const uint8_t* iclforge_container_contents_codec_config(
    const iclforge_container_contents_t* contents, size_t* out_size) {
    return bytes_to_c(contents == nullptr ? std::span<const std::byte>{}
                                          : std::span<const std::byte>{contents->codec_config},
                      out_size);
}

size_t iclforge_container_contents_edit_count(const iclforge_container_contents_t* contents) {
    return contents == nullptr ? 0 : contents->edits.size();
}

iclforge_status_t iclforge_container_contents_edit(const iclforge_container_contents_t* contents,
                                                   size_t index, iclforge_container_edit_t* edit) {
    if (contents == nullptr || edit == nullptr || index >= contents->edits.size()) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    *edit = contents->edits[index];
    return ICLFORGE_OK;
}

int iclforge_container_contents_service(const iclforge_container_contents_t* contents,
                                        iclforge_ts_service_t* service) {
    if (contents == nullptr || service == nullptr || !contents->service) {
        return 0;
    }
    *service = *contents->service;
    return 1;
}

size_t iclforge_container_contents_other_count(const iclforge_container_contents_t* contents) {
    return contents == nullptr ? 0 : contents->others.size();
}

iclforge_status_t iclforge_container_contents_other(const iclforge_container_contents_t* contents,
                                                    size_t index,
                                                    iclforge_container_other_track_t* other) {
    if (contents == nullptr || other == nullptr || index >= contents->others.size()) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    *other = contents->others[index].info;
    return ICLFORGE_OK;
}

const char* iclforge_container_contents_other_codec_id(
    const iclforge_container_contents_t* contents, size_t index) {
    return contents == nullptr || index >= contents->others.size()
               ? ""
               : contents->others[index].codec_id.c_str();
}

const char* iclforge_container_contents_other_language(
    const iclforge_container_contents_t* contents, size_t index) {
    return contents == nullptr || index >= contents->others.size()
               ? ""
               : contents->others[index].language.c_str();
}

iclforge_status_t iclforge_demux(iclforge_container_t container, const uint8_t* file,
                                 size_t file_size, const iclforge_demux_options_t* options,
                                 iclforge_demuxed_t** out_demuxed, iclforge_bytes_t** out_detail) {
    if (!known_container(container) || file == nullptr || out_demuxed == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    const auto* format = format_of(container);
    if (format == nullptr) {
        return ICLFORGE_ERROR_UNSUPPORTED;
    }
    return guard([&]() -> iclforge_status_t {
        const auto refuse = [out_detail](iclforge_status_t status, std::string_view detail) {
            if (out_detail != nullptr && status != ICLFORGE_ERROR_INVALID_ARGUMENT) {
                const auto text = std::as_bytes(std::span<const char>{detail});
                *out_detail = make_bytes(cc::Bytes(text.begin(), text.end()));
            }
            return status;
        };
        cc::ReadRequest request;
        std::string detail;
        if (const auto status = read_request(container, options, request, detail);
            status != ICLFORGE_OK) {
            return refuse(status, detail);
        }
        auto read = format->demux(bytes_of(file, file_size), request);
        if (!read) {
            return refuse(read.error().status, read.error().detail);
        }
        *out_demuxed =
            std::make_unique<iclforge_demuxed>(iclforge_demuxed{.file = *std::move(read)})
                .release();
        return ICLFORGE_OK;
    });
}

void iclforge_demuxed_destroy(iclforge_demuxed_t* demuxed) {
    delete demuxed;
}

size_t iclforge_demuxed_frame_count(const iclforge_demuxed_t* demuxed) {
    return demuxed == nullptr ? 0 : demuxed->file.frames.size();
}

const uint8_t* iclforge_demuxed_frame(const iclforge_demuxed_t* demuxed, size_t index,
                                      size_t* out_size) {
    return bytes_to_c(demuxed == nullptr || index >= demuxed->file.frames.size()
                          ? std::span<const std::byte>{}
                          : demuxed->file.frames[index],
                      out_size);
}

const iclforge_container_contents_t* iclforge_demuxed_contents(const iclforge_demuxed_t* demuxed) {
    return demuxed == nullptr ? nullptr : &demuxed->file.contents;
}

iclforge_status_t iclforge_demuxer_create(iclforge_container_t container,
                                          const iclforge_demux_options_t* options,
                                          iclforge_demuxer_t** out_demuxer) {
    if (!known_container(container) || out_demuxer == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    const auto* format = format_of(container);
    if (format == nullptr) {
        return ICLFORGE_ERROR_UNSUPPORTED;
    }
    return guard([&]() -> iclforge_status_t {
        cc::ReadRequest request;
        std::string detail;
        if (const auto status = read_request(container, options, request, detail);
            status != ICLFORGE_OK) {
            return status;
        }
        auto demuxer = std::make_unique<iclforge_demuxer>();
        demuxer->impl = format->make_reader(request);
        *out_demuxer = demuxer.release();
        return ICLFORGE_OK;
    });
}

void iclforge_demuxer_destroy(iclforge_demuxer_t* demuxer) {
    delete demuxer;
}

iclforge_status_t iclforge_demuxer_push(iclforge_demuxer_t* demuxer, const uint8_t* data,
                                        size_t size) {
    if (demuxer == nullptr || (data == nullptr && size != 0) || demuxer->finished) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        demuxer->frames.clear();
        demuxer->detail.clear();
        return demuxer->settle(demuxer->impl->push(bytes_of(data, size), demuxer->frames));
    });
}

iclforge_status_t iclforge_demuxer_finish(iclforge_demuxer_t* demuxer) {
    if (demuxer == nullptr || demuxer->finished) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        demuxer->finished = true;
        demuxer->frames.clear();
        demuxer->detail.clear();
        return demuxer->settle(demuxer->impl->finish(demuxer->frames));
    });
}

size_t iclforge_demuxer_frame_count(const iclforge_demuxer_t* demuxer) {
    return demuxer == nullptr ? 0 : demuxer->frames.ends.size();
}

const uint8_t* iclforge_demuxer_frame(const iclforge_demuxer_t* demuxer, size_t index,
                                      size_t* out_size) {
    if (demuxer == nullptr || index >= demuxer->frames.ends.size()) {
        return bytes_to_c({}, out_size);
    }
    const auto& frames = demuxer->frames;
    const std::size_t begin = index == 0 ? 0 : frames.ends[index - 1];
    return bytes_to_c(std::span{frames.bytes}.subspan(begin, frames.ends[index] - begin), out_size);
}

const iclforge_container_contents_t* iclforge_demuxer_contents(const iclforge_demuxer_t* demuxer) {
    return demuxer == nullptr || !demuxer->contents ? nullptr : &*demuxer->contents;
}

const char* iclforge_demuxer_detail(const iclforge_demuxer_t* demuxer) {
    return demuxer == nullptr ? "" : demuxer->detail.c_str();
}

iclforge_status_t iclforge_burst_packer_create(iclforge_burst_type_t type,
                                               iclforge_burst_packer_t** out_packer) {
    if (out_packer == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    constexpr std::array kTypes{ICLFORGE_BURST_AC3,      ICLFORGE_BURST_EAC3,
                                ICLFORGE_BURST_TRUEHD,   ICLFORGE_BURST_AC4,
                                ICLFORGE_BURST_AC4_HBR4, ICLFORGE_BURST_AC4_HBR16,
                                ICLFORGE_BURST_AC4_LD};
    const int value = stored_value(type);
    if (std::ranges::none_of(kTypes, [value](auto known) { return known == value; })) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        auto packer = std::make_unique<iclforge_burst_packer>();
        packer->type = type;
        const auto data_type = static_cast<burst::BurstDataType>(value);
        if (type != ICLFORGE_BURST_TRUEHD && burst::is_ac4(data_type)) {
            packer->ac4.emplace(data_type);
        }
        *out_packer = packer.release();
        return ICLFORGE_OK;
    });
}

void iclforge_burst_packer_destroy(iclforge_burst_packer_t* packer) {
    delete packer;
}

iclforge_status_t iclforge_burst_packer_push(iclforge_burst_packer_t* packer, const uint8_t* unit,
                                             size_t unit_size, iclforge_bytes_t** out_bytes) {
    if (packer == nullptr || unit == nullptr || out_bytes == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        const auto data = bytes_of(unit, unit_size);
        cc::Bytes out;
        if (packer->type == ICLFORGE_BURST_TRUEHD) {
            const auto bursts = packer->mat.push(data);
            if (!bursts) {
                return from_cpp(bursts.error());
            }
            for (const auto& one : *bursts) {
                out.insert(out.end(), one.begin(), one.end());
            }
        } else if (packer->type == ICLFORGE_BURST_EAC3) {
            auto bytes = packer->eac3.push(data);
            if (!bytes) {
                return from_cpp(bytes.error());
            }
            out = std::move(*bytes).value_or(cc::Bytes{});
        } else {
            auto bytes = packer->ac4 ? packer->ac4->push(data) : burst::wrap_frame(data);
            if (!bytes) {
                return from_cpp(bytes.error());
            }
            out = std::move(*bytes);
        }
        *out_bytes = make_bytes(std::move(out));
        return ICLFORGE_OK;
    });
}

iclforge_status_t iclforge_burst_packer_finish(iclforge_burst_packer_t* packer,
                                               iclforge_bytes_t** out_bytes) {
    if (packer == nullptr || out_bytes == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        *out_bytes = make_bytes(packer->type == ICLFORGE_BURST_TRUEHD
                                    ? packer->mat.flush().value_or(cc::Bytes{})
                                    : cc::Bytes{});
        return ICLFORGE_OK;
    });
}

iclforge_status_t iclforge_burst_unwrap(const uint8_t* carrier, size_t carrier_size,
                                        iclforge_burst_type_t* out_type,
                                        iclforge_bytes_t** out_stream) {
    if (carrier == nullptr || out_stream == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        const auto data = bytes_of(carrier, carrier_size);
        cc::Bytes stream;
        auto type = ICLFORGE_BURST_TRUEHD;
        if (starts_with_mat(data)) {
            const auto units = burst::unwrap_mat_stream(data);
            if (!units) {
                return from_cpp(units.error());
            }
            for (const auto& unit : *units) {
                stream.insert(stream.end(), unit.begin(), unit.end());
            }
        } else {
            burst::BurstReader reader;
            auto read = reader.push(data, stream);
            if (read) {
                read = reader.finish();
            }
            if (!read) {
                return from_cpp(read.error());
            }
            if (reader.bursts() == 0 || !reader.data_type()) {
                return ICLFORGE_ERROR_BURST_NO_SYNC;
            }
            type = static_cast<iclforge_burst_type_t>(*reader.data_type());
        }
        if (out_type != nullptr) {
            *out_type = type;
        }
        *out_stream = make_bytes(std::move(stream));
        return ICLFORGE_OK;
    });
}

}  // extern "C"
