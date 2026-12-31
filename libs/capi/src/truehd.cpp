// iclforge_truehd_* - see iclforge.h's TrueHD section and iclforge::truehd::Decoder
// (libs/truehd/include/iclforge/truehd/decoder/decoder.hpp).

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

#include "internal.hpp"
#include "internal_truehd.hpp"

using iclforge_c::c_string;
using iclforge_c::from_cpp;
using iclforge_c::guard;

namespace {

std::span<const std::byte> bytes_of(const std::uint8_t* data, std::size_t size) {
    return std::as_bytes(std::span<const std::uint8_t>(data, size));
}

const iclforge_c::truehd_objects::Metadata* metadata_of(const iclforge_truehd_decoded_t* decoded) {
    return decoded == nullptr || !decoded->metadata ? nullptr : &*decoded->metadata;
}

const iclforge_c::truehd_objects::Update* update_at(const iclforge_truehd_decoded_t* decoded,
                                                    size_t index) {
    const auto* metadata = metadata_of(decoded);
    return metadata == nullptr || index >= metadata->updates.size() ? nullptr
                                                                    : &metadata->updates[index];
}

}  // namespace

extern "C" {

void iclforge_truehd_decoder_config_init(iclforge_truehd_decoder_config_t* config) {
    if (config == nullptr) {
        return;
    }
    const iclforge::truehd::DecoderConfig defaults{};
    *config = iclforge_truehd_decoder_config_t{
        .presentation = static_cast<iclforge_truehd_presentation_t>(defaults.presentation),
        .lenient = defaults.strictness == iclforge::truehd::Strictness::kLenient ? 1 : 0,
        .reserved = {}};
}

iclforge_status_t iclforge_truehd_probe(const uint8_t* data, size_t size,
                                        iclforge_truehd_stream_info_t* info) {
    if (data == nullptr || info == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&data, &size, &info]() -> iclforge_status_t {
        const auto result = iclforge::truehd::probe_stream(bytes_of(data, size));
        if (!result.has_value()) {
            return from_cpp(result.error().kind);
        }
        const iclforge::truehd::StreamInfo& found = *result;
        *info = iclforge_truehd_stream_info_t{};
        info->is_mlp = found.major_sync.kind == iclforge::truehd::StreamKind::kMlp ? 1 : 0;
        info->sample_rate = found.sample_rate;
        info->substreams = found.num_substreams;
        for (std::size_t i = 0; i < found.channels.size(); ++i) {
            info->channels[i] = found.channels[i];
        }
        info->samples_per_access_unit = found.samples_per_access_unit;
        info->access_units = found.access_units;
        info->variable_rate = found.major_sync.is_vbr ? 1 : 0;
        info->peak_data_rate_field = found.major_sync.peak_data_rate;
        info->has_object_substream = found.has_object_substream ? 1 : 0;
        info->first_unit_offset = found.first_unit_offset;
        if (found.major_sync.kind == iclforge::truehd::StreamKind::kTrueHd) {
            info->channel_meaning = from_cpp(found.major_sync.channel_meaning);
        }
        return ICLFORGE_OK;
    });
}

// The 'dmlp' box of an MP4's 'mlpa' sample entry, 10 bytes: format_info, the 15-bit peak_data_rate
// with a reserved bit after it, and 32 reserved bits (libs/containers/ERRATA.md, C3). It is written
// here and not with iclforge::containers::mp4, which a build of this library can leave out.
iclforge_status_t iclforge_truehd_codec_config(const uint8_t* data, size_t size,
                                               iclforge_bytes_t** out_payload) {
    if (data == nullptr || out_payload == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        const auto info = iclforge::truehd::probe_stream(bytes_of(data, size));
        if (!info) {
            return from_cpp(info.error().kind);
        }
        if (info->major_sync.kind != iclforge::truehd::StreamKind::kTrueHd) {
            return ICLFORGE_ERROR_TRUEHD_UNSUPPORTED;
        }
        const std::uint32_t format_info = info->major_sync.format_info;
        const std::uint32_t rate = std::uint32_t{info->major_sync.peak_data_rate} << 1U;
        auto payload = std::make_unique<iclforge_bytes>();
        for (const std::uint32_t byte :
             {format_info >> 24U, format_info >> 16U, format_info >> 8U, format_info, rate >> 8U,
              rate, 0U, 0U, 0U, 0U}) {
            payload->data.push_back(static_cast<std::byte>(byte & 0xFFU));
        }
        *out_payload = payload.release();
        return ICLFORGE_OK;
    });
}

iclforge_status_t iclforge_truehd_scan(const uint8_t* data, size_t size,
                                       iclforge_truehd_units_t** out_units) {
    if (data == nullptr || out_units == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&data, &size, &out_units]() -> iclforge_status_t {
        const std::span<const std::byte> all = bytes_of(data, size);
        iclforge::truehd::ElementaryReader reader(all);
        auto owned = std::make_unique<iclforge_truehd_units>();
        while (const auto unit = reader.next()) {
            owned->units.push_back(iclforge_truehd_units::Unit{
                .offset = static_cast<std::size_t>(unit->data() - all.data()),
                .size = unit->size()});
        }
        if (owned->units.empty()) {
            return ICLFORGE_ERROR_TRUEHD_BAD_SYNC;
        }
        owned->skipped_bytes = reader.skipped_bytes();
        *out_units = owned.release();
        return ICLFORGE_OK;
    });
}

void iclforge_truehd_units_destroy(iclforge_truehd_units_t* units) {
    delete units;
}

size_t iclforge_truehd_units_count(const iclforge_truehd_units_t* units) {
    return units == nullptr ? 0 : units->units.size();
}

size_t iclforge_truehd_units_offset(const iclforge_truehd_units_t* units, size_t index) {
    return units == nullptr || index >= units->units.size() ? 0 : units->units[index].offset;
}

size_t iclforge_truehd_units_size(const iclforge_truehd_units_t* units, size_t index) {
    return units == nullptr || index >= units->units.size() ? 0 : units->units[index].size;
}

size_t iclforge_truehd_units_skipped_bytes(const iclforge_truehd_units_t* units) {
    return units == nullptr ? 0 : units->skipped_bytes;
}

iclforge_status_t iclforge_truehd_scanned_stream_create(
    const uint8_t* data, size_t size, uint64_t restart_spacing,
    iclforge_truehd_scanned_stream_t** out_stream) {
    if (data == nullptr || out_stream == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        auto scan = iclforge::truehd::scan_stream(
            bytes_of(data, size), iclforge::truehd::ScanOptions{.restart_spacing = restart_spacing});
        if (!scan.has_value()) {
            return from_cpp(scan.error().kind);
        }
        auto owned = std::make_unique<iclforge_truehd_scanned_stream>();
        owned->scan = std::move(*scan);
        *out_stream = owned.release();
        return ICLFORGE_OK;
    });
}

void iclforge_truehd_scanned_stream_destroy(iclforge_truehd_scanned_stream_t* stream) {
    delete stream;
}

uint32_t iclforge_truehd_scanned_stream_sample_rate(const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0 : stream->scan.sample_rate;
}

int iclforge_truehd_scanned_stream_samples_per_unit(const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0 : static_cast<int>(stream->scan.samples_per_unit);
}

uint64_t iclforge_truehd_scanned_stream_units(const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0 : stream->scan.units;
}

uint64_t iclforge_truehd_scanned_stream_samples(const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0 : stream->scan.samples();
}

int iclforge_truehd_scanned_stream_padding_samples(const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0 : static_cast<int>(stream->scan.padding_samples);
}

double iclforge_truehd_scanned_stream_duration_seconds(
    const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0.0 : stream->scan.duration_seconds();
}

uint64_t iclforge_truehd_scanned_stream_skipped_bytes(
    const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0 : stream->scan.skipped_bytes;
}

uint64_t iclforge_truehd_scanned_stream_leading_bytes(
    const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0 : stream->scan.leading_bytes;
}

size_t iclforge_truehd_scanned_stream_restart_count(
    const iclforge_truehd_scanned_stream_t* stream) {
    return stream == nullptr ? 0 : stream->scan.restarts.size();
}

uint64_t iclforge_truehd_scanned_stream_restart_unit(const iclforge_truehd_scanned_stream_t* stream,
                                                     size_t index) {
    return stream == nullptr || index >= stream->scan.restarts.size()
               ? 0
               : stream->scan.restarts[index].unit;
}

uint64_t iclforge_truehd_scanned_stream_restart_offset(
    const iclforge_truehd_scanned_stream_t* stream, size_t index) {
    return stream == nullptr || index >= stream->scan.restarts.size()
               ? 0
               : stream->scan.restarts[index].offset;
}

uint64_t iclforge_truehd_scanned_stream_sample_at_seconds(
    const iclforge_truehd_scanned_stream_t* stream, double seconds) {
    return stream == nullptr ? 0 : stream->scan.sample_at_seconds(seconds);
}

iclforge_status_t iclforge_truehd_scanned_stream_restart_for_sample(
    const iclforge_truehd_scanned_stream_t* stream, uint64_t sample, uint64_t* out_unit,
    uint64_t* out_offset) {
    if (stream == nullptr || out_unit == nullptr || out_offset == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    const auto restart = stream->scan.restart_for_sample(sample);
    if (!restart) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    *out_unit = restart->unit;
    *out_offset = restart->offset;
    return ICLFORGE_OK;
}

iclforge_status_t iclforge_truehd_decoder_create(const iclforge_truehd_decoder_config_t* config,
                                                 iclforge_truehd_decoder_t** out_decoder) {
    if (config == nullptr || out_decoder == nullptr || !iclforge_c::reserved_words_clear(*config)) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    const int presentation = iclforge_c::stored_value(config->presentation);
    if (!iclforge_c::reserved_words_clear(*config) ||
        presentation < ICLFORGE_TRUEHD_PRESENTATION_BEST ||
        presentation > ICLFORGE_TRUEHD_PRESENTATION_ALL) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&config, &out_decoder, presentation] {
        *out_decoder = new iclforge_truehd_decoder(iclforge::truehd::DecoderConfig{
            .presentation = static_cast<iclforge::truehd::Presentation>(presentation),
            .strictness = config->lenient != 0 ? iclforge::truehd::Strictness::kLenient
                                               : iclforge::truehd::Strictness::kStrict});
        return ICLFORGE_OK;
    });
}

void iclforge_truehd_decoder_destroy(iclforge_truehd_decoder_t* decoder) {
    delete decoder;
}

void iclforge_truehd_decoder_reset(iclforge_truehd_decoder_t* decoder) {
    if (decoder == nullptr) {
        return;
    }
    decoder->impl.reset();
    decoder->last_detail = {};
}

void iclforge_truehd_decoder_lost_data(iclforge_truehd_decoder_t* decoder) {
    if (decoder == nullptr) {
        return;
    }
    decoder->impl.lost_data();
}

iclforge_status_t iclforge_truehd_decoder_decode(iclforge_truehd_decoder_t* decoder,
                                                 const uint8_t* access_unit, size_t size,
                                                 iclforge_truehd_decoded_t** out_decoded) {
    if (decoder == nullptr || access_unit == nullptr || out_decoded == nullptr) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    decoder->last_detail = {};
    return guard([&decoder, &access_unit, &size, &out_decoded]() -> iclforge_status_t {
        const auto result = decoder->impl.decode(bytes_of(access_unit, size));
        if (!result.has_value()) {
            decoder->last_detail = result.error().detail;
            return from_cpp(result.error().kind);
        }
        if (!result->has_value()) {
            *out_decoded = nullptr;
            return ICLFORGE_OK;
        }
        const iclforge::truehd::DecodedAccessUnit& unit = **result;
        auto owned = std::make_unique<iclforge_truehd_decoded>();
        owned->sample_rate = unit.sample_rate;
        owned->channels = unit.channels;
        owned->samples = unit.samples;
        owned->substream = unit.substream;
        owned->restarted = unit.restarted;
        owned->padding_samples = unit.padding_samples;
        owned->pcm.assign(unit.pcm.begin(), unit.pcm.end());
        owned->layout.assign(unit.layout.begin(), unit.layout.end());
        owned->extra_data.reserve(unit.extra_data.size());
        for (const std::byte b : unit.extra_data) {
            owned->extra_data.push_back(std::to_integer<std::uint8_t>(b));
        }
        owned->metadata = iclforge_c::truehd_objects::read_metadata(unit.extra_data);
        *out_decoded = owned.release();
        return ICLFORGE_OK;
    });
}

const char* iclforge_truehd_decoder_last_error_detail(const iclforge_truehd_decoder_t* decoder) {
    return decoder == nullptr ? "" : c_string(decoder->last_detail);
}

void iclforge_truehd_decoder_counters(const iclforge_truehd_decoder_t* decoder,
                                      iclforge_truehd_counters_t* out) {
    if (decoder == nullptr || out == nullptr) {
        return;
    }
    const iclforge::truehd::DecoderCounters& counters = decoder->impl.counters();
    *out = iclforge_truehd_counters_t{.units = counters.units,
                                      .units_decoded = counters.units_decoded,
                                      .units_waiting = counters.units_waiting,
                                      .restarts = counters.restarts,
                                      .lossless_checks_ok = counters.lossless_checks_ok,
                                      .lossless_check_failures = counters.lossless_check_failures,
                                      .check_failures = counters.check_failures};
}

void iclforge_truehd_decoded_destroy(iclforge_truehd_decoded_t* decoded) {
    delete decoded;
}

uint32_t iclforge_truehd_decoded_sample_rate(const iclforge_truehd_decoded_t* decoded) {
    return decoded == nullptr ? 0 : decoded->sample_rate;
}

int iclforge_truehd_decoded_channels(const iclforge_truehd_decoded_t* decoded) {
    return decoded == nullptr ? 0 : decoded->channels;
}

int iclforge_truehd_decoded_samples(const iclforge_truehd_decoded_t* decoded) {
    return decoded == nullptr ? 0 : decoded->samples;
}

int iclforge_truehd_decoded_substream(const iclforge_truehd_decoded_t* decoded) {
    return decoded == nullptr ? 0 : decoded->substream;
}

int iclforge_truehd_decoded_restarted(const iclforge_truehd_decoded_t* decoded) {
    return decoded != nullptr && decoded->restarted ? 1 : 0;
}

int iclforge_truehd_decoded_padding_samples(const iclforge_truehd_decoded_t* decoded) {
    return decoded == nullptr ? 0 : decoded->padding_samples;
}

const int32_t* iclforge_truehd_decoded_pcm(const iclforge_truehd_decoded_t* decoded) {
    return decoded == nullptr ? nullptr : decoded->pcm.data();
}

const uint8_t* iclforge_truehd_decoded_extra_data(const iclforge_truehd_decoded_t* decoded,
                                                  size_t* out_size) {
    if (out_size != nullptr) {
        *out_size = decoded == nullptr ? 0 : decoded->extra_data.size();
    }
    return decoded == nullptr || decoded->extra_data.empty() ? nullptr : decoded->extra_data.data();
}

const char* iclforge_truehd_decoded_channel_name(const iclforge_truehd_decoded_t* decoded,
                                                 size_t index) {
    if (decoded == nullptr || index >= decoded->layout.size()) {
        return "";
    }
    return c_string(iclforge::truehd::channel_name(decoded->layout[index]));
}

int iclforge_truehd_decoded_has_object_metadata(const iclforge_truehd_decoded_t* decoded) {
    return metadata_of(decoded) != nullptr ? 1 : 0;
}

int iclforge_truehd_decoded_object_bed_channels(const iclforge_truehd_decoded_t* decoded) {
    const auto* metadata = metadata_of(decoded);
    return metadata == nullptr ? 0 : metadata->bed_channels;
}

int iclforge_truehd_decoded_dynamic_object_count(const iclforge_truehd_decoded_t* decoded) {
    const auto* metadata = metadata_of(decoded);
    return metadata == nullptr ? 0 : metadata->dynamic_objects;
}

const char* iclforge_truehd_decoded_object_bed_name(const iclforge_truehd_decoded_t* decoded,
                                                    size_t index) {
    const auto* metadata = metadata_of(decoded);
    return metadata == nullptr || index >= metadata->bed_labels.size()
               ? ""
               : c_string(iclforge::objects::oba::describe(metadata->bed_labels[index]));
}

size_t iclforge_truehd_decoded_object_update_count(const iclforge_truehd_decoded_t* decoded) {
    const auto* metadata = metadata_of(decoded);
    return metadata == nullptr ? 0 : metadata->updates.size();
}

uint64_t iclforge_truehd_decoded_object_update_sample(const iclforge_truehd_decoded_t* decoded,
                                                      size_t update) {
    const auto* found = update_at(decoded, update);
    return found == nullptr ? 0 : found->sample;
}

int iclforge_truehd_decoded_object_update_ramp(const iclforge_truehd_decoded_t* decoded,
                                               size_t update) {
    const auto* found = update_at(decoded, update);
    return found == nullptr ? 0 : found->ramp;
}

iclforge_truehd_object_state_t iclforge_truehd_decoded_object_state(
    const iclforge_truehd_decoded_t* decoded, size_t update, size_t object) {
    const auto* found = update_at(decoded, update);
    if (found == nullptr || object >= found->objects.size()) {
        return iclforge_truehd_object_state_t{};
    }
    const iclforge::objects::oba::DynamicObject& state = found->objects[object];
    return iclforge_truehd_object_state_t{.active = state.active ? 1 : 0,
                                          .x = state.position.x,
                                          .y = state.position.y,
                                          .z = state.position.z,
                                          .gain_db = state.gain_db,
                                          .width = state.size.width,
                                          .depth = state.size.depth,
                                          .height = state.size.height,
                                          .snap = state.snap ? 1 : 0};
}

iclforge_status_t iclforge_truehd_edit_channel_meaning(
    uint8_t* stream, size_t size, uint32_t fields, const iclforge_truehd_channel_meaning_t* values,
    iclforge_truehd_edit_summary_t* summary) {
    if (stream == nullptr || values == nullptr || (fields & ~iclforge_c::kAllMeaningFields) != 0) {
        return ICLFORGE_ERROR_INVALID_ARGUMENT;
    }
    return guard([&]() -> iclforge_status_t {
        const auto result = iclforge::truehd::edit_channel_meaning(
            std::as_writable_bytes(std::span<std::uint8_t>(stream, size)),
            iclforge_c::edit_of(fields, *values));
        if (!result.has_value()) {
            return from_cpp(result.error().kind);
        }
        if (summary != nullptr) {
            *summary = iclforge_truehd_edit_summary_t{.units = result->units,
                                                      .major_syncs = result->major_syncs,
                                                      .changed = result->changed,
                                                      .distinct_before = result->distinct_before,
                                                      .skipped_bytes = result->skipped_bytes,
                                                      .before = from_cpp(result->before),
                                                      .after = from_cpp(result->after)};
        }
        return ICLFORGE_OK;
    });
}

const char* iclforge_truehd_channel_meaning_problem(
    uint32_t fields, const iclforge_truehd_channel_meaning_t* values) {
    if (values == nullptr) {
        return "";
    }
    iclforge::truehd::ChannelMeaning scratch;
    return c_string(iclforge::truehd::apply_edit(iclforge_c::edit_of(fields, *values), scratch));
}

}  // extern "C"
