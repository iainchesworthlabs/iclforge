#pragma once

// Private to the C API's own implementation: the opaque handle definitions,
// the enum-ordinal contract this whole translation layer leans on, and the
// exception-to-status_t boundary every entry point in iclforge.h crosses
// through. Never installed - a consumer only ever sees the opaque forward
// declarations in iclforge_c/iclforge.h.

#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

#include "iclforge/ac3/analysis/levels.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/output.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac3/latency.hpp"
#include "iclforge/ac3/meta/bsi.hpp"
#include "iclforge/ac3/meta/loudness.hpp"
#include "iclforge/ac3/meta/mixing.hpp"
#include "iclforge/ac3/meta/qc.hpp"
#include "iclforge/ac3/oba/atmos.hpp"
#include "iclforge/ac3/quality/distortion.hpp"
#include "iclforge_c/iclforge.h"


// --- enum-ordinal contract ---------------------------------------------
// iclforge_c's enums are declared with the same ordinals as their C++
// counterparts on purpose, so translation is a bare static_cast rather than
// a switch - see e.g. encoder.cpp's to_cpp()/from_cpp() pairs. These
// static_asserts are what makes that safe: a future change to either side's
// enumerator order fails the build here rather than silently mistranslating.
static_assert(static_cast<int>(iclforge::ac3::SampleRate::k48000) == ICLFORGE_SAMPLE_RATE_48000);
static_assert(static_cast<int>(iclforge::ac3::SampleRate::k44100) == ICLFORGE_SAMPLE_RATE_44100);
static_assert(static_cast<int>(iclforge::ac3::SampleRate::k32000) == ICLFORGE_SAMPLE_RATE_32000);
static_assert(static_cast<int>(iclforge::ac3::SampleRate::k24000) == ICLFORGE_SAMPLE_RATE_24000);
static_assert(static_cast<int>(iclforge::ac3::SampleRate::k22050) == ICLFORGE_SAMPLE_RATE_22050);
static_assert(static_cast<int>(iclforge::ac3::SampleRate::k16000) == ICLFORGE_SAMPLE_RATE_16000);

static_assert(static_cast<int>(iclforge::ac3::Acmod::kDualMono) == ICLFORGE_ACMOD_DUAL_MONO);
static_assert(static_cast<int>(iclforge::ac3::Acmod::k1_0) == ICLFORGE_ACMOD_1_0);
static_assert(static_cast<int>(iclforge::ac3::Acmod::k2_0) == ICLFORGE_ACMOD_2_0);
static_assert(static_cast<int>(iclforge::ac3::Acmod::k3_0) == ICLFORGE_ACMOD_3_0);
static_assert(static_cast<int>(iclforge::ac3::Acmod::k2_1) == ICLFORGE_ACMOD_2_1);
static_assert(static_cast<int>(iclforge::ac3::Acmod::k3_1) == ICLFORGE_ACMOD_3_1);
static_assert(static_cast<int>(iclforge::ac3::Acmod::k2_2) == ICLFORGE_ACMOD_2_2);
static_assert(static_cast<int>(iclforge::ac3::Acmod::k3_2) == ICLFORGE_ACMOD_3_2);

static_assert(static_cast<int>(iclforge::ac3::KaraokeReproduction::kOff) == ICLFORGE_KARAOKE_OFF);
static_assert(static_cast<int>(iclforge::ac3::KaraokeReproduction::kAware) == ICLFORGE_KARAOKE_AWARE);
static_assert(static_cast<int>(iclforge::ac3::KaraokeReproduction::kCapable) ==
              ICLFORGE_KARAOKE_CAPABLE);
static_assert(static_cast<int>(iclforge::ac3::KaraokeVocals::kNone) == ICLFORGE_KARAOKE_VOCALS_NONE);
static_assert(static_cast<int>(iclforge::ac3::KaraokeVocals::kV1) == ICLFORGE_KARAOKE_VOCALS_V1);
static_assert(static_cast<int>(iclforge::ac3::KaraokeVocals::kV2) == ICLFORGE_KARAOKE_VOCALS_V2);
static_assert(static_cast<int>(iclforge::ac3::KaraokeVocals::kBoth) == ICLFORGE_KARAOKE_VOCALS_BOTH);
static_assert(ICLFORGE_KARAOKE_MIN_LEVEL_DB == iclforge::ac3::kKaraokeMinLevelDb);
static_assert(ICLFORGE_KARAOKE_MAX_LEVEL_DB == iclforge::ac3::kKaraokeMaxLevelDb);

static_assert(static_cast<int>(iclforge::ac3::meta::CentreMixLevel::kMinus3dB) ==
              ICLFORGE_CMIXLEV_MINUS_3DB);
static_assert(static_cast<int>(iclforge::ac3::meta::CentreMixLevel::kMinus4_5dB) ==
              ICLFORGE_CMIXLEV_MINUS_4_5DB);
static_assert(static_cast<int>(iclforge::ac3::meta::CentreMixLevel::kMinus6dB) ==
              ICLFORGE_CMIXLEV_MINUS_6DB);

static_assert(static_cast<int>(iclforge::ac3::meta::SurroundMixLevel::kMinus3dB) ==
              ICLFORGE_SURMIXLEV_MINUS_3DB);
static_assert(static_cast<int>(iclforge::ac3::meta::SurroundMixLevel::kMinus6dB) ==
              ICLFORGE_SURMIXLEV_MINUS_6DB);
static_assert(static_cast<int>(iclforge::ac3::meta::SurroundMixLevel::kSilent) ==
              ICLFORGE_SURMIXLEV_SILENT);

static_assert(static_cast<int>(iclforge::ac3::meta::ProfileId::kFilmStandard) ==
              ICLFORGE_DRC_FILM_STANDARD);
static_assert(static_cast<int>(iclforge::ac3::meta::ProfileId::kFilmLight) ==
              ICLFORGE_DRC_FILM_LIGHT);
static_assert(static_cast<int>(iclforge::ac3::meta::ProfileId::kMusicStandard) ==
              ICLFORGE_DRC_MUSIC_STANDARD);
static_assert(static_cast<int>(iclforge::ac3::meta::ProfileId::kMusicLight) ==
              ICLFORGE_DRC_MUSIC_LIGHT);
static_assert(static_cast<int>(iclforge::ac3::meta::ProfileId::kSpeech) == ICLFORGE_DRC_SPEECH);

static_assert(static_cast<int>(iclforge::ac3::eac3::StreamType::kIndependent) ==
              ICLFORGE_STREAM_TYPE_INDEPENDENT);
static_assert(static_cast<int>(iclforge::ac3::eac3::StreamType::kDependent) == ICLFORGE_STREAM_TYPE_DEPENDENT);
static_assert(static_cast<int>(iclforge::ac3::eac3::StreamType::kConvertible) ==
              ICLFORGE_STREAM_TYPE_CONVERTIBLE);
static_assert(static_cast<int>(iclforge::ac3::eac3::StreamType::kReserved) ==
              ICLFORGE_STREAM_TYPE_RESERVED);

static_assert(static_cast<int>(iclforge::ac3::quality::Criterion::kNone) ==
              ICLFORGE_ENCODER_SEARCH_NONE);
static_assert(static_cast<int>(iclforge::ac3::quality::Criterion::kDistortion) ==
              ICLFORGE_ENCODER_SEARCH_DISTORTION);
static_assert(static_cast<int>(iclforge::ac3::quality::Criterion::kPerceptual) ==
              ICLFORGE_ENCODER_SEARCH_PERCEPTUAL);

static_assert(static_cast<int>(iclforge::ac3::meta::BitstreamMode::kCompleteMain) ==
              ICLFORGE_BITSTREAM_MODE_COMPLETE_MAIN);
static_assert(static_cast<int>(iclforge::ac3::meta::BitstreamMode::kMusicAndEffects) ==
              ICLFORGE_BITSTREAM_MODE_MUSIC_AND_EFFECTS);
static_assert(static_cast<int>(iclforge::ac3::meta::BitstreamMode::kVisuallyImpaired) ==
              ICLFORGE_BITSTREAM_MODE_VISUALLY_IMPAIRED);
static_assert(static_cast<int>(iclforge::ac3::meta::BitstreamMode::kHearingImpaired) ==
              ICLFORGE_BITSTREAM_MODE_HEARING_IMPAIRED);
static_assert(static_cast<int>(iclforge::ac3::meta::BitstreamMode::kDialogue) ==
              ICLFORGE_BITSTREAM_MODE_DIALOGUE);
static_assert(static_cast<int>(iclforge::ac3::meta::BitstreamMode::kCommentary) ==
              ICLFORGE_BITSTREAM_MODE_COMMENTARY);
static_assert(static_cast<int>(iclforge::ac3::meta::BitstreamMode::kEmergency) ==
              ICLFORGE_BITSTREAM_MODE_EMERGENCY);
static_assert(static_cast<int>(iclforge::ac3::meta::BitstreamMode::kVoiceOverOrKaraoke) ==
              ICLFORGE_BITSTREAM_MODE_VOICE_OVER_OR_KARAOKE);

static_assert(static_cast<int>(iclforge::ac3::meta::SurroundMode::kNotIndicated) ==
              ICLFORGE_SURROUND_MODE_NOT_INDICATED);
static_assert(static_cast<int>(iclforge::ac3::meta::SurroundMode::kNotDolbySurround) ==
              ICLFORGE_SURROUND_MODE_NOT_DOLBY_SURROUND);
static_assert(static_cast<int>(iclforge::ac3::meta::SurroundMode::kDolbySurround) ==
              ICLFORGE_SURROUND_MODE_DOLBY_SURROUND);

static_assert(static_cast<int>(iclforge::ac3::meta::SurroundExMode::kNotIndicated) ==
              ICLFORGE_SURROUND_EX_MODE_NOT_INDICATED);
static_assert(static_cast<int>(iclforge::ac3::meta::SurroundExMode::kNotSurroundEx) ==
              ICLFORGE_SURROUND_EX_MODE_NOT_SURROUND_EX);
static_assert(static_cast<int>(iclforge::ac3::meta::SurroundExMode::kSurroundEx) ==
              ICLFORGE_SURROUND_EX_MODE_SURROUND_EX);
static_assert(static_cast<int>(iclforge::ac3::meta::SurroundExMode::kProLogicIIz) ==
              ICLFORGE_SURROUND_EX_MODE_PRO_LOGIC_IIZ);

static_assert(static_cast<int>(iclforge::ac3::meta::HeadphoneMode::kNotIndicated) ==
              ICLFORGE_HEADPHONE_MODE_NOT_INDICATED);
static_assert(static_cast<int>(iclforge::ac3::meta::HeadphoneMode::kNotDolbyHeadphone) ==
              ICLFORGE_HEADPHONE_MODE_NOT_DOLBY_HEADPHONE);
static_assert(static_cast<int>(iclforge::ac3::meta::HeadphoneMode::kDolbyHeadphone) ==
              ICLFORGE_HEADPHONE_MODE_DOLBY_HEADPHONE);

static_assert(static_cast<int>(iclforge::ac3::meta::AdConverterType::kStandard) ==
              ICLFORGE_AD_CONVERTER_STANDARD);
static_assert(static_cast<int>(iclforge::ac3::meta::AdConverterType::kHdcd) ==
              ICLFORGE_AD_CONVERTER_HDCD);

static_assert(static_cast<int>(iclforge::ac3::meta::RoomType::kNotIndicated) ==
              ICLFORGE_ROOM_TYPE_NOT_INDICATED);
static_assert(static_cast<int>(iclforge::ac3::meta::RoomType::kLargeRoomXCurve) ==
              ICLFORGE_ROOM_TYPE_LARGE_X_CURVE);
static_assert(static_cast<int>(iclforge::ac3::meta::RoomType::kSmallRoomFlat) ==
              ICLFORGE_ROOM_TYPE_SMALL_FLAT);

static_assert(static_cast<int>(iclforge::ac3::meta::MixLevel::kPlus3dB) ==
              ICLFORGE_MIX_LEVEL_PLUS_3DB);
static_assert(static_cast<int>(iclforge::ac3::meta::MixLevel::kPlus1_5dB) ==
              ICLFORGE_MIX_LEVEL_PLUS_1_5DB);
static_assert(static_cast<int>(iclforge::ac3::meta::MixLevel::kUnity) ==
              ICLFORGE_MIX_LEVEL_UNITY);
static_assert(static_cast<int>(iclforge::ac3::meta::MixLevel::kMinus1_5dB) ==
              ICLFORGE_MIX_LEVEL_MINUS_1_5DB);
static_assert(static_cast<int>(iclforge::ac3::meta::MixLevel::kMinus3dB) ==
              ICLFORGE_MIX_LEVEL_MINUS_3DB);
static_assert(static_cast<int>(iclforge::ac3::meta::MixLevel::kMinus4_5dB) ==
              ICLFORGE_MIX_LEVEL_MINUS_4_5DB);
static_assert(static_cast<int>(iclforge::ac3::meta::MixLevel::kMinus6dB) ==
              ICLFORGE_MIX_LEVEL_MINUS_6DB);
static_assert(static_cast<int>(iclforge::ac3::meta::MixLevel::kSilent) ==
              ICLFORGE_MIX_LEVEL_SILENT);

static_assert(static_cast<int>(iclforge::ac3::meta::DownmixMode::kNotIndicated) ==
              ICLFORGE_DOWNMIX_MODE_NOT_INDICATED);
static_assert(static_cast<int>(iclforge::ac3::meta::DownmixMode::kLtRt) ==
              ICLFORGE_DOWNMIX_MODE_LTRT);
static_assert(static_cast<int>(iclforge::ac3::meta::DownmixMode::kLoRo) ==
              ICLFORGE_DOWNMIX_MODE_LORO);
static_assert(static_cast<int>(iclforge::ac3::meta::DownmixMode::kReserved) ==
              ICLFORGE_DOWNMIX_MODE_RESERVED);

static_assert(static_cast<int>(iclforge::ac3::meta::PremixCompressionSource::kDynrng) ==
              ICLFORGE_PREMIX_COMPRESSION_DYNRNG);
static_assert(static_cast<int>(iclforge::ac3::meta::PremixCompressionSource::kCompr) ==
              ICLFORGE_PREMIX_COMPRESSION_COMPR);

static_assert(static_cast<int>(iclforge::ac3::meta::DrcSource::kExternal) ==
              ICLFORGE_MIX_DRC_SOURCE_EXTERNAL);
static_assert(static_cast<int>(iclforge::ac3::meta::DrcSource::kThisSubstream) ==
              ICLFORGE_MIX_DRC_SOURCE_THIS_SUBSTREAM);

static_assert(static_cast<int>(iclforge::ac3::meta::MixDefinition::kNone) ==
              ICLFORGE_MIX_DEFINITION_NONE);
static_assert(static_cast<int>(iclforge::ac3::meta::MixDefinition::kPremix) ==
              ICLFORGE_MIX_DEFINITION_PREMIX);
static_assert(static_cast<int>(iclforge::ac3::meta::MixDefinition::kReserved) ==
              ICLFORGE_MIX_DEFINITION_RESERVED);
static_assert(static_cast<int>(iclforge::ac3::meta::MixDefinition::kExtended) ==
              ICLFORGE_MIX_DEFINITION_EXTENDED);

static_assert(ICLFORGE_SAMPLES_PER_FRAME == iclforge::ac3::kSamplesPerFrame);
static_assert(ICLFORGE_BLOCKS_PER_FRAME == iclforge::ac3::kBlocksPerFrame);
static_assert(ICLFORGE_SAMPLES_PER_BLOCK == iclforge::ac3::kSamplesPerBlock);

static_assert(static_cast<int>(iclforge::ac3::io::StreamKind::kAc3) == ICLFORGE_STREAM_KIND_AC3);
static_assert(static_cast<int>(iclforge::ac3::io::StreamKind::kEac3) == ICLFORGE_STREAM_KIND_EAC3);
static_assert(static_cast<int>(iclforge::ac3::io::StreamKind::kAc3CoreEac3Extension) ==
              ICLFORGE_STREAM_KIND_AC3_CORE_EAC3_EXTENSION);

static_assert(static_cast<int>(iclforge::ac3::meta::QcLoudnessLimit::kBand) ==
              ICLFORGE_QC_LOUDNESS_BAND);
static_assert(static_cast<int>(iclforge::ac3::meta::QcLoudnessLimit::kCeiling) ==
              ICLFORGE_QC_LOUDNESS_CEILING);
static_assert(static_cast<int>(iclforge::ac3::meta::QcPresetId::kEbuR128S2) == ICLFORGE_QC_PRESET_EBU_R128_S2);
static_assert(static_cast<int>(iclforge::ac3::meta::QcPresetId::kAtscA85) ==
              ICLFORGE_QC_PRESET_ATSC_A85);
static_assert(static_cast<int>(iclforge::ac3::meta::QcPresetId::kAtscA85Streaming) ==
              ICLFORGE_QC_PRESET_ATSC_A85_STREAMING);
static_assert(static_cast<int>(iclforge::ac3::meta::QcPresetId::kNetflix) ==
              ICLFORGE_QC_PRESET_NETFLIX);
static_assert(static_cast<int>(iclforge::ac3::meta::QcPresetId::kAppleMusicAtmos) ==
              ICLFORGE_QC_PRESET_APPLE_MUSIC_ATMOS);
static_assert(iclforge::ac3::meta::kQcPresetIds.size() == 5);


namespace iclforge_c {

[[nodiscard]] inline iclforge_sample_rate_t from_cpp(iclforge::ac3::SampleRate rate) {
    return static_cast<iclforge_sample_rate_t>(rate);
}
[[nodiscard]] inline iclforge::ac3::SampleRate to_cpp(iclforge_sample_rate_t rate) {
    return static_cast<iclforge::ac3::SampleRate>(rate);
}
[[nodiscard]] inline iclforge_acmod_t from_cpp(iclforge::ac3::Acmod acmod) {
    return static_cast<iclforge_acmod_t>(acmod);
}
[[nodiscard]] inline iclforge::ac3::Acmod to_cpp(iclforge_acmod_t acmod) {
    return static_cast<iclforge::ac3::Acmod>(acmod);
}
[[nodiscard]] inline iclforge::ac3::meta::CentreMixLevel to_cpp(iclforge_centre_mix_level_t level) {
    return static_cast<iclforge::ac3::meta::CentreMixLevel>(level);
}
[[nodiscard]] inline iclforge_centre_mix_level_t from_cpp(
    iclforge::ac3::meta::CentreMixLevel level) {
    return static_cast<iclforge_centre_mix_level_t>(level);
}
[[nodiscard]] inline iclforge::ac3::meta::SurroundMixLevel to_cpp(
    iclforge_surround_mix_level_t level) {
    return static_cast<iclforge::ac3::meta::SurroundMixLevel>(level);
}
[[nodiscard]] inline iclforge_surround_mix_level_t from_cpp(
    iclforge::ac3::meta::SurroundMixLevel level) {
    return static_cast<iclforge_surround_mix_level_t>(level);
}
[[nodiscard]] inline iclforge::ac3::meta::ProfileId to_cpp(iclforge_drc_profile_t profile) {
    return static_cast<iclforge::ac3::meta::ProfileId>(profile);
}
[[nodiscard]] inline iclforge_stream_type_t from_cpp(iclforge::ac3::eac3::StreamType type) {
    return static_cast<iclforge_stream_type_t>(type);
}
[[nodiscard]] inline iclforge::ac3::eac3::StreamType to_cpp(iclforge_stream_type_t type) {
    return static_cast<iclforge::ac3::eac3::StreamType>(type);
}
[[nodiscard]] inline iclforge::ac3::meta::HeavyConfig to_cpp(
    const iclforge_heavy_config_t& config) {
    return iclforge::ac3::meta::HeavyConfig{.dialogue_target_dbfs = config.dialogue_target_dbfs,
                                   .peak_ceiling_dbfs = config.peak_ceiling_dbfs,
                                   .release_db_per_second = config.release_db_per_second};
}

[[nodiscard]] inline iclforge_latency_t from_cpp(const iclforge::ac3::LatencyBudget& budget) {
    return iclforge_latency_t{.frame_samples = budget.frame_samples,
                              .transform_samples = budget.transform_samples,
                              .lookahead_samples = budget.lookahead_samples,
                              .holdback_samples = budget.holdback_samples};
}

[[nodiscard]] inline iclforge_status_t from_cpp(iclforge::ac3::FrameError error) {
    switch (error) {
        case iclforge::ac3::FrameError::kInvalidBitrate:
            return ICLFORGE_ERROR_ENCODE_INVALID_BITRATE;
        case iclforge::ac3::FrameError::kInvalidDialnorm:
            return ICLFORGE_ERROR_ENCODE_INVALID_DIALNORM;
        case iclforge::ac3::FrameError::kInvalidSubstream:
            return ICLFORGE_ERROR_ENCODE_INVALID_SUBSTREAM;
        case iclforge::ac3::FrameError::kInvalidChannelMap:
            return ICLFORGE_ERROR_ENCODE_INVALID_CHANNEL_MAP;
        case iclforge::ac3::FrameError::kTooManyChannels:
            return ICLFORGE_ERROR_ENCODE_TOO_MANY_CHANNELS;
        case iclforge::ac3::FrameError::kInvalidMixLevel:
            return ICLFORGE_ERROR_ENCODE_INVALID_MIX_LEVEL;
        case iclforge::ac3::FrameError::kInvalidBsi: return ICLFORGE_ERROR_ENCODE_INVALID_BSI;
        case iclforge::ac3::FrameError::kInvalidObjectAudio:
            return ICLFORGE_ERROR_ENCODE_INVALID_OBJECT_AUDIO;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

[[nodiscard]] inline iclforge_status_t from_cpp(iclforge::ac3::DecodeError error) {
    switch (error) {
        case iclforge::ac3::DecodeError::kTruncated: return ICLFORGE_ERROR_DECODE_TRUNCATED;
        case iclforge::ac3::DecodeError::kBadSyncWord: return ICLFORGE_ERROR_DECODE_BAD_SYNC_WORD;
        case iclforge::ac3::DecodeError::kBadCrc: return ICLFORGE_ERROR_DECODE_BAD_CRC;
        case iclforge::ac3::DecodeError::kReservedValue:
            return ICLFORGE_ERROR_DECODE_RESERVED_VALUE;
        case iclforge::ac3::DecodeError::kUnsupported: return ICLFORGE_ERROR_DECODE_UNSUPPORTED;
        case iclforge::ac3::DecodeError::kInvalidStream:
            return ICLFORGE_ERROR_DECODE_INVALID_STREAM;
        // Never reaches this API: it has no fast_imdct switch, so its decoders
        // always run the fast transform every build carries. Mapped to the
        // nearest code rather than left to the INTERNAL fallback all the same.
        case iclforge::ac3::DecodeError::kNoReferenceTransform:
            return ICLFORGE_ERROR_DECODE_UNSUPPORTED;
    }
    return ICLFORGE_ERROR_INTERNAL;
}

[[nodiscard]] inline iclforge_status_t from_cpp(iclforge::ac3::io::ScanError error) {
    switch (error) {
        case iclforge::ac3::io::ScanError::kEmpty: return ICLFORGE_ERROR_SCAN_EMPTY;
        case iclforge::ac3::io::ScanError::kLostSync: return ICLFORGE_ERROR_SCAN_LOST_SYNC;
        case iclforge::ac3::io::ScanError::kUnsupportedBsid:
            return ICLFORGE_ERROR_SCAN_UNSUPPORTED_BSID;
        case iclforge::ac3::io::ScanError::kReservedValue:
            return ICLFORGE_ERROR_SCAN_RESERVED_VALUE;
        case iclforge::ac3::io::ScanError::kTruncated: return ICLFORGE_ERROR_SCAN_TRUNCATED;
        case iclforge::ac3::io::ScanError::kUnsupportedStructure:
            return ICLFORGE_ERROR_SCAN_UNSUPPORTED_STRUCTURE;
    }
    return ICLFORGE_ERROR_INTERNAL;
}


// Every entry point in iclforge.h that can fail funnels through this: `body`
// returns iclforge_status_t on its own successful path (ICLFORGE_OK or an
// error this layer chose deliberately), and any C++ exception that escapes
// it - std::bad_alloc from an allocation this layer or the codec core makes,
// or anything else - is caught here instead of crossing into the caller's
// (possibly non-C++) frame, which is undefined behaviour. The codec core
// itself never throws (see iclforge::ac3::FrameError/DecodeError's std::expected
// convention), and every entry point validates its pointers and counts
// BEFORE calling guard() - in particular any count a body sizes a container
// from (reserve(n) throws std::length_error past max_size()) - so in practice
// only allocation failure should reach the catch clauses; the catch-all is
// the backstop that turns a missed check into ICLFORGE_ERROR_INTERNAL rather
// than into an exception crossing the C boundary.
// The int an enumeration-typed C field stores. A C caller can store any int
// there, and loading a value the enumeration does not name is undefined in C++
// (Clang's -fsanitize=enum reports it), so a check on what a caller handed in
// reads the bytes and never the enumeration. The underlying type of these
// enumerations is unsigned on some compilers, where `>= 0` on it is a
// -Wtype-limits finding: the int is compared instead.
template <typename E>
[[nodiscard]] inline int stored_value(const E& value) {
    static_assert(sizeof(E) == sizeof(int));
    int out = 0;
    std::memcpy(&out, &value, sizeof out);
    return out;
}

// Whether an enumeration-typed C field stores a code from 0 to `last`, the enumeration's
// last. Every conversion to a C++ enumeration needs it first: the encoders write such a code
// in a field of its own width, and a wider value would change the bits beside it.
template <typename E>
[[nodiscard]] inline bool code_in_range(const E& value, E last) {
    const int code = stored_value(value);
    return code >= 0 && code <= static_cast<int>(last);
}

// A configuration's reserved words are 0 (ICLFORGE_CONFIG_RESERVED_WORDS).
template <typename Config>
[[nodiscard]] inline bool reserved_words_clear(const Config& config) {
    for (const std::uint64_t word : config.reserved) {
        if (word != 0) {
            return false;
        }
    }
    return true;
}

// metadata.cpp: the service metadata structures. codes_in_range() is code_in_range() for
// every enumeration in the structure that its flags put in use.
[[nodiscard]] bool codes_in_range(const iclforge_bsi_info_t& info);
[[nodiscard]] bool codes_in_range(const iclforge_mix_metadata_t& mixing);
[[nodiscard]] bool codes_in_range(const iclforge_alternate_bsi_t& alternate);
[[nodiscard]] iclforge::ac3::meta::BsiInfo to_cpp(const iclforge_bsi_info_t& info);
[[nodiscard]] iclforge::ac3::meta::MixMetadata to_cpp(const iclforge_mix_metadata_t& mixing);
[[nodiscard]] iclforge::ac3::meta::AlternateBsi to_cpp(const iclforge_alternate_bsi_t& alternate);
[[nodiscard]] iclforge_bsi_info_t from_cpp(const iclforge::ac3::meta::BsiInfo& info);
[[nodiscard]] iclforge_mix_metadata_t from_cpp(const iclforge::ac3::meta::MixMetadata& mixing);
[[nodiscard]] iclforge_alternate_bsi_t from_cpp(const iclforge::ac3::meta::AlternateBsi& alternate);

// The fields iclforge_encoder_config_t and iclforge_eac3_frame_config_t have in common that the
// C++ encoders only assert, or do not check at all because no C++ value can be wrong.
template <typename Config>
[[nodiscard]] inline bool encoder_codes_in_range(const Config& config) {
    return code_in_range(config.sample_rate, ICLFORGE_SAMPLE_RATE_16000) &&
           code_in_range(config.acmod, ICLFORGE_ACMOD_3_2) &&
           code_in_range(config.search, ICLFORGE_ENCODER_SEARCH_PERCEPTUAL) &&
           // §5.4.3.24: 61 to 63 fit chbwcod's six bits but are reserved. Negative is "auto".
           config.chbwcod <= 60 && config.fgaincod <= 7 &&
           (config.has_drc == 0 || code_in_range(config.drc_profile, ICLFORGE_DRC_SPEECH)) &&
           (config.has_drc2 == 0 || code_in_range(config.drc2_profile, ICLFORGE_DRC_SPEECH)) &&
           (config.info == nullptr || codes_in_range(*config.info)) &&
           reserved_words_clear(config);
}

// The DRC and heavy compression fields, which the two structures also share.
template <typename Out, typename Config>
void range_control_to_cpp(const Config& config, Out& out) {
    if (config.has_drc != 0) {
        out.drc = iclforge::ac3::meta::profile(to_cpp(config.drc_profile));
    }
    if (config.has_heavy != 0) {
        out.heavy = to_cpp(config.heavy);
    }
    if (config.has_drc2 != 0) {
        out.drc2 = iclforge::ac3::meta::profile(to_cpp(config.drc2_profile));
    }
    if (config.has_heavy2 != 0) {
        out.heavy2 = to_cpp(config.heavy2);
    }
}

template <class F>
[[nodiscard]] iclforge_status_t guard(F&& body) noexcept {
    try {
        return body();
    } catch (const std::bad_alloc&) {
        return ICLFORGE_ERROR_OUT_OF_MEMORY;
    } catch (...) {
        return ICLFORGE_ERROR_INTERNAL;
    }
}

}  // namespace iclforge_c

// --- opaque handle definitions ------------------------------------------
// Each wraps exactly one C++ value; construction only ever happens inside
// this library (via std::make_unique/new, released as a raw pointer through
// an out-parameter), so a handle's lifetime is entirely caller-driven from
// the matching _create/_destroy pair - the same convention every handle in
// iclforge.h documents.

struct iclforge_bytes {
    std::vector<std::byte> data;
};

struct iclforge_encoder {
    explicit iclforge_encoder(const iclforge::ac3::EncoderConfig& config) : impl(config) {}
    iclforge::ac3::FrameEncoder impl;
};

struct iclforge_decoder {
    explicit iclforge_decoder(const iclforge::ac3::DecoderConfig& config)
        : impl(config), output(config.output) {}
    iclforge::ac3::FrameDecoder impl;
    // What the frame decoder was told to reproduce, kept so that each frame can say what its
    // channels came out as (iclforge::ac3::output_mode() is a function of this and the frame).
    iclforge::ac3::OutputConfig output;
};

struct iclforge_decoded_frame {
    iclforge::ac3::DecodedFrame data;
    // The layout `data.channels` is in: the coded one unless a karaoke reproduction replaced it.
    // Set by the decoder that made the frame; the coded layout for a default-made one.
    iclforge::ac3::OutputMode output{};
    bool karaoke = false;
    bool karaoke_reproduced = false;
};

struct iclforge_eac3_decoder {
    explicit iclforge_eac3_decoder(const iclforge::ac3::DecoderConfig& config) : impl(config) {}
    iclforge::ac3::Eac3Decoder impl;
};

struct iclforge_decoded_substream {
    iclforge::ac3::DecodedSubstream data;
};

struct iclforge_decoded_access_unit {
    iclforge::ac3::DecodedAccessUnit data;
};

struct iclforge_atmos_encoder {
    iclforge_atmos_encoder(const iclforge::ac3::oba::AtmosConfig& config, int objects) : impl(config, objects) {}
    iclforge::ac3::oba::AtmosEncoder impl;
};

struct iclforge_eac3_encoder {
    explicit iclforge_eac3_encoder(const iclforge::ac3::eac3::FrameConfig& config) : impl(config) {}
    iclforge::ac3::eac3::FrameEncoder impl;
};

struct iclforge_eac3_access_unit_encoder {
    explicit iclforge_eac3_access_unit_encoder(const iclforge::ac3::eac3::AccessUnitConfig& config)
        : impl(config) {}
    iclforge::ac3::eac3::AccessUnitEncoder impl;
};

struct iclforge_eac3_access_unit {
    iclforge::ac3::eac3::AccessUnit data;
};

struct iclforge_spans {
    std::vector<iclforge_span_t> items;
};

struct iclforge_scanned_stream {
    iclforge::ac3::io::ScannedStream data;
    // ScannedStream::access_units/ScannedProgramme::access_units point into
    // the caller's own buffer (std::span<const std::byte>), exactly as
    // iclforge::ac3::split_frames()'s result does - see iclforge_spans above. Rather
    // than expose that pointer directly (which would tie this handle to a
    // std::byte* the header never otherwise names), iclforge_scan() converts
    // every one of them to an offset/length iclforge_span_t once, at scan
    // time, the same way split_into_spans() (eac3.cpp) already does for
    // iclforge_split_frames()/iclforge_split_access_units(). Parallel to
    // data.access_units and to each of data.programmes[i].access_units.
    std::vector<iclforge_span_t> access_units;
    std::vector<std::vector<iclforge_span_t>> programme_access_units;
};

struct iclforge_loudness_meter {
    // Neither iclforge::ac3::meta::LoudnessMeter constructor is default-constructible
    // (both need rate/acmod/lfe or rate/layout up front), so this holds one
    // built at create() time rather than embedding it by value the way
    // iclforge_encoder/iclforge_decoder do - matches iclforge::ac3::io::WavStreamReader's
    // own reason for the same shape (elementary.hpp).
    std::unique_ptr<iclforge::ac3::meta::LoudnessMeter> impl;
};

struct iclforge_level_meter {
    // Same reasoning as iclforge_loudness_meter above - LevelMeter is not
    // default-constructible either.
    std::unique_ptr<iclforge::ac3::analysis::LevelMeter> impl;
};

