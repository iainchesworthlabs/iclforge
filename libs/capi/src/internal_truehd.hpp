#pragma once

// TrueHD's own slice of internal.hpp: the iclforge::truehd:: includes, the enum-ordinal contract
// with iclforge_c/iclforge.h's TrueHD section, the opaque handle definitions behind
// iclforge_truehd_decoder_t and its neighbours, and the ErrorKind-to-status translation. Included
// only from truehd.cpp, which CMake compiles when ICLFORGE_BUILD_TRUEHD is on; truehd_absent.cpp
// never includes it and names no iclforge::truehd:: type (libs/capi/CMakeLists.txt).

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "truehd_atmos_metadata.hpp"

#include "iclforge/truehd/core/error.hpp"
#include "iclforge/truehd/core/format.hpp"
#include "iclforge/truehd/decoder/decoder.hpp"
#include "iclforge/truehd/encoder/encoder.hpp"
#include "iclforge/truehd/io/elementary.hpp"
#include "iclforge/truehd/io/major_sync.hpp"
#include "iclforge/truehd/io/metadata_edit.hpp"
#include "iclforge/truehd/io/scan.hpp"

static_assert(static_cast<int>(iclforge::truehd::Presentation::kBest) ==
              ICLFORGE_TRUEHD_PRESENTATION_BEST);
static_assert(static_cast<int>(iclforge::truehd::Presentation::k2ch) ==
              ICLFORGE_TRUEHD_PRESENTATION_2CH);
static_assert(static_cast<int>(iclforge::truehd::Presentation::k6ch) ==
              ICLFORGE_TRUEHD_PRESENTATION_6CH);
static_assert(static_cast<int>(iclforge::truehd::Presentation::k8ch) ==
              ICLFORGE_TRUEHD_PRESENTATION_8CH);
static_assert(static_cast<int>(iclforge::truehd::Presentation::kAll) ==
              ICLFORGE_TRUEHD_PRESENTATION_ALL);

static_assert(static_cast<int>(iclforge::truehd::StreamKind::kTrueHd) ==
              ICLFORGE_TRUEHD_STREAM_TRUEHD);
static_assert(static_cast<int>(iclforge::truehd::StreamKind::kMlp) == ICLFORGE_TRUEHD_STREAM_MLP);
static_assert(static_cast<int>(iclforge::truehd::ObjectLayout::kIndependent) ==
              ICLFORGE_TRUEHD_OBJECTS_INDEPENDENT);
static_assert(static_cast<int>(iclforge::truehd::ObjectLayout::kBedMatrices) ==
              ICLFORGE_TRUEHD_OBJECTS_BED_MATRICES);

static_assert(iclforge::truehd::kMaxSubstreams == 4);  // iclforge_truehd_stream_info_t::channels

struct iclforge_truehd_decoder {
    explicit iclforge_truehd_decoder(const iclforge::truehd::DecoderConfig& config)
        : impl(config) {}
    iclforge::truehd::Decoder impl;
    // A string literal's view (iclforge::truehd::Error::detail), so data() is NUL-terminated.
    std::string_view last_detail;
};

// A decode's views end at the decoder's next call, so the handle keeps copies.
struct iclforge_truehd_decoded {
    std::uint32_t sample_rate = 0;
    int channels = 0;
    int samples = 0;
    int substream = 0;
    bool restarted = false;
    int padding_samples = 0;
    std::vector<std::int32_t> pcm;
    std::vector<iclforge::truehd::Channel> layout;
    std::vector<std::uint8_t> extra_data;
    std::optional<iclforge_c::truehd_objects::Metadata> metadata;
};

struct iclforge_truehd_encoder {
    iclforge_truehd_encoder(iclforge::truehd::Encoder encoder, int channel_count,
                            std::shared_ptr<iclforge_c::truehd_objects::Timeline> placements)
        : impl(std::move(encoder)), channels(channel_count), timeline(std::move(placements)) {}
    iclforge::truehd::Encoder impl;
    int channels;  // the values in a frame of the input, the object channels included
    // Shared with the encoder's extra data source; null when no metadata is written.
    std::shared_ptr<iclforge_c::truehd_objects::Timeline> timeline;
    std::uint64_t coded_units = 0;  // the access units of this stream so far, for the timeline
    // A string literal's view (iclforge::truehd::EncodeError::detail), so data() is NUL-terminated.
    std::string_view last_detail;
};

// The access units of one encode() or flush(), which own their bytes.
struct iclforge_truehd_encoded {
    std::vector<iclforge::truehd::EncodedAccessUnit> units;
};

struct iclforge_truehd_units {
    struct Unit {
        std::size_t offset = 0;
        std::size_t size = 0;
    };
    std::vector<Unit> units;
    std::size_t skipped_bytes = 0;
};

struct iclforge_truehd_scanned_stream {
    iclforge::truehd::ScannedStream scan;
};

namespace iclforge_c {

[[nodiscard]] inline iclforge_truehd_channel_meaning_t from_cpp(
    const iclforge::truehd::ChannelMeaning& meaning) {
    return iclforge_truehd_channel_meaning_t{
        .heavy_drc_start_up_gain = meaning.heavy_drc_start_up_gain,
        .drc_start_up_gain = meaning.drc_start_up_gain,
        .twoch_control_enabled = meaning.twoch_control_enabled ? 1 : 0,
        .sixch_control_enabled = meaning.sixch_control_enabled ? 1 : 0,
        .eightch_control_enabled = meaning.eightch_control_enabled ? 1 : 0,
        .twoch_dialogue_norm = meaning.twoch_dialogue_norm,
        .twoch_mix_level = meaning.twoch_mix_level,
        .sixch_dialogue_norm = meaning.sixch_dialogue_norm,
        .sixch_mix_level = meaning.sixch_mix_level,
        .sixch_source_format = meaning.sixch_source_format,
        .eightch_dialogue_norm = meaning.eightch_dialogue_norm,
        .eightch_mix_level = meaning.eightch_mix_level,
        .eightch_source_format = meaning.eightch_source_format};
}

// The fields of `values` that `fields` (iclforge_truehd_meaning_field_t) names. The C++ edit checks
// each against its width as an int, so nothing is narrowed before the check.
inline constexpr std::uint32_t kAllMeaningFields = (1U << 13U) - 1U;
[[nodiscard]] inline iclforge::truehd::ChannelMeaningEdit edit_of(
    std::uint32_t fields, const iclforge_truehd_channel_meaning_t& values) {
    const auto number = [fields](iclforge_truehd_meaning_field_t field, int value) {
        return (fields & static_cast<std::uint32_t>(field)) != 0 ? std::optional<int>(value)
                                                                 : std::nullopt;
    };
    const auto flag = [fields](iclforge_truehd_meaning_field_t field, int value) {
        return (fields & static_cast<std::uint32_t>(field)) != 0 ? std::optional<bool>(value != 0)
                                                                 : std::nullopt;
    };
    return iclforge::truehd::ChannelMeaningEdit{
        .heavy_drc_start_up_gain =
            number(ICLFORGE_TRUEHD_MEANING_HEAVY_DRC_START_UP_GAIN, values.heavy_drc_start_up_gain),
        .drc_start_up_gain =
            number(ICLFORGE_TRUEHD_MEANING_DRC_START_UP_GAIN, values.drc_start_up_gain),
        .twoch_control_enabled =
            flag(ICLFORGE_TRUEHD_MEANING_TWOCH_CONTROL_ENABLED, values.twoch_control_enabled),
        .sixch_control_enabled =
            flag(ICLFORGE_TRUEHD_MEANING_SIXCH_CONTROL_ENABLED, values.sixch_control_enabled),
        .eightch_control_enabled =
            flag(ICLFORGE_TRUEHD_MEANING_EIGHTCH_CONTROL_ENABLED, values.eightch_control_enabled),
        .twoch_dialogue_norm =
            number(ICLFORGE_TRUEHD_MEANING_TWOCH_DIALOGUE_NORM, values.twoch_dialogue_norm),
        .twoch_mix_level = number(ICLFORGE_TRUEHD_MEANING_TWOCH_MIX_LEVEL, values.twoch_mix_level),
        .sixch_dialogue_norm =
            number(ICLFORGE_TRUEHD_MEANING_SIXCH_DIALOGUE_NORM, values.sixch_dialogue_norm),
        .sixch_mix_level = number(ICLFORGE_TRUEHD_MEANING_SIXCH_MIX_LEVEL, values.sixch_mix_level),
        .sixch_source_format =
            number(ICLFORGE_TRUEHD_MEANING_SIXCH_SOURCE_FORMAT, values.sixch_source_format),
        .eightch_dialogue_norm =
            number(ICLFORGE_TRUEHD_MEANING_EIGHTCH_DIALOGUE_NORM, values.eightch_dialogue_norm),
        .eightch_mix_level =
            number(ICLFORGE_TRUEHD_MEANING_EIGHTCH_MIX_LEVEL, values.eightch_mix_level),
        .eightch_source_format =
            number(ICLFORGE_TRUEHD_MEANING_EIGHTCH_SOURCE_FORMAT, values.eightch_source_format)};
}

// A string_view of a string literal as a C string; the empty view's data() may be NULL, so it is
// normalised to "".
[[nodiscard]] inline const char* c_string(std::string_view literal) {
    return literal.empty() ? "" : literal.data();
}

[[nodiscard]] inline iclforge_status_t from_cpp(iclforge::truehd::EncodeErrorKind kind) {
    using iclforge::truehd::EncodeErrorKind;
    switch (kind) {
        case EncodeErrorKind::kInvalidConfig:
            return ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG;
        case EncodeErrorKind::kBadInput:
            return ICLFORGE_ERROR_TRUEHD_ENCODE_BAD_INPUT;
        case EncodeErrorKind::kUnsupported:
            return ICLFORGE_ERROR_TRUEHD_ENCODE_UNSUPPORTED;
        case EncodeErrorKind::kRateExceeded:
            return ICLFORGE_ERROR_TRUEHD_ENCODE_RATE_EXCEEDED;
        case EncodeErrorKind::kVerifyFailed:
            return ICLFORGE_ERROR_TRUEHD_ENCODE_VERIFY_FAILED;
        case EncodeErrorKind::kInternal:
            return ICLFORGE_ERROR_TRUEHD_ENCODE_INTERNAL;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

// The ErrorKind ordinals are the status codes' order from ICLFORGE_ERROR_TRUEHD_TRUNCATED; a switch
// rather than arithmetic so a new kind has to be placed here by hand.
[[nodiscard]] inline iclforge_status_t from_cpp(iclforge::truehd::ErrorKind kind) {
    using iclforge::truehd::ErrorKind;
    switch (kind) {
        case ErrorKind::kTruncated:
            return ICLFORGE_ERROR_TRUEHD_TRUNCATED;
        case ErrorKind::kBadSync:
            return ICLFORGE_ERROR_TRUEHD_BAD_SYNC;
        case ErrorKind::kBadCheckNibble:
            return ICLFORGE_ERROR_TRUEHD_BAD_CHECK_NIBBLE;
        case ErrorKind::kBadLength:
            return ICLFORGE_ERROR_TRUEHD_BAD_LENGTH;
        case ErrorKind::kBadSignature:
            return ICLFORGE_ERROR_TRUEHD_BAD_SIGNATURE;
        case ErrorKind::kBadMajorSyncCrc:
            return ICLFORGE_ERROR_TRUEHD_BAD_MAJOR_SYNC_CRC;
        case ErrorKind::kBadRestartSync:
            return ICLFORGE_ERROR_TRUEHD_BAD_RESTART_SYNC;
        case ErrorKind::kBadRestartCrc:
            return ICLFORGE_ERROR_TRUEHD_BAD_RESTART_CRC;
        case ErrorKind::kBadParity:
            return ICLFORGE_ERROR_TRUEHD_BAD_PARITY;
        case ErrorKind::kBadSubstreamCrc:
            return ICLFORGE_ERROR_TRUEHD_BAD_SUBSTREAM_CRC;
        case ErrorKind::kBadParameter:
            return ICLFORGE_ERROR_TRUEHD_BAD_PARAMETER;
        case ErrorKind::kBadBlockData:
            return ICLFORGE_ERROR_TRUEHD_BAD_BLOCK_DATA;
        case ErrorKind::kBadLosslessCheck:
            return ICLFORGE_ERROR_TRUEHD_BAD_LOSSLESS_CHECK;
        case ErrorKind::kNeedsRestart:
            return ICLFORGE_ERROR_TRUEHD_NEEDS_RESTART;
        case ErrorKind::kUnsupported:
            return ICLFORGE_ERROR_TRUEHD_UNSUPPORTED;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

}  // namespace iclforge_c
