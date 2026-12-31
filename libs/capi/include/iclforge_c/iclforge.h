#pragma once

#include <stddef.h>
#include <stdint.h>

#include "iclforge_c/export.h"
#include "iclforge_c/version.h"

/* iclforge's C API: a stable, minimal C-callable surface
 * over the encode/decode core, for bindings and embedding by callers that
 * cannot or do not want to link C++23. It covers AC-3, E-AC-3 and Atmos
 * (OAMD + JOC), AC-4 and TrueHD/MLP, each in its own section below, and the
 * lyrics reader. The Rust crates wrap this header; the Python and WebAssembly
 * bindings reach the C++ libraries directly. No binding wraps the TrueHD
 * section yet.
 *
 * Conventions used throughout:
 *   - Every handle type (iclforge_encoder_t, iclforge_decoded_frame_t, ...)
 *     is opaque; only pointers to it ever cross this header. Each has a
 *     matching _destroy function. Passing NULL to a _destroy function is a
 *     no-op, matching free()'s own convention.
 *   - Every fallible function returns iclforge_status_t. ICLFORGE_OK is
 *     always zero, so `if (iclforge_xxx(...) != ICLFORGE_OK)` and
 *     `if (status)` are equally correct.
 *   - A function that produces a variable-length or structured result writes
 *     an owned handle through an out-parameter (the pointee is left
 *     untouched on failure); the caller reads it through accessor functions
 *     and then destroys it. Nothing is returned through raw caller-supplied
 *     buffers, so no accessor here requires the caller to predict a size in
 *     advance.
 *   - This library has no ABI-compatibility promise before v1.0 (see
 *     docs/library/api-stability.md): a rebuild against a newer iclforge may require a
 *     recompile, not merely a relink. iclforge_version() reports what was
 *     actually linked at runtime.
 *
 * See docs/library/c-api.md for a worked example and the full ownership
 * discussion; examples/capi_encode_decode.c is the same walkthrough as a
 * buildable program.
 */

#ifdef __cplusplus
extern "C" {
#endif

/* --------------------------------------------------------------------- *
 * Status / error codes
 * --------------------------------------------------------------------- */

/* Mirrors iclforge::ac3::FrameError (encode side) and iclforge::ac3::DecodeError (decode side)
 * one-for-one, plus a handful of codes this layer itself can raise. Grouped
 * with gaps between groups so a future addition to either C++ enum gets its
 * own number without renumbering anything already shipped. */
typedef enum iclforge_status {
    ICLFORGE_OK = 0,

    ICLFORGE_ERROR_INVALID_ARGUMENT = 1,
    ICLFORGE_ERROR_OUT_OF_MEMORY = 2,
    ICLFORGE_ERROR_INTERNAL =
        3, /* an exception crossed the C boundary; see docs/library/c-api.md */
    /* A call this library was not built to answer - a codec or a container this
     * build left out (ICLFORGE_BUILD_AC4 off, for example), not a bad argument or a bad stream. Every
     * fallible entry point of that codec's section returns it, including
     * *_create() (the created-object out-parameter is left NULL); a function
     * that returns something else directly returns a NULL pointer, 0, or a
     * zero-initialized struct as its type allows. */
    ICLFORGE_ERROR_UNSUPPORTED = 4,

    /* iclforge::ac3::FrameError — FrameEncoder::encode_frame(), AtmosEncoder::encode_frame() */
    ICLFORGE_ERROR_ENCODE_INVALID_BITRATE = 10,
    ICLFORGE_ERROR_ENCODE_INVALID_DIALNORM = 11,
    ICLFORGE_ERROR_ENCODE_INVALID_SUBSTREAM = 12,
    ICLFORGE_ERROR_ENCODE_INVALID_CHANNEL_MAP = 13,
    ICLFORGE_ERROR_ENCODE_TOO_MANY_CHANNELS = 14,
    ICLFORGE_ERROR_ENCODE_INVALID_MIX_LEVEL = 15,
    ICLFORGE_ERROR_ENCODE_INVALID_OBJECT_AUDIO = 16,
    ICLFORGE_ERROR_ENCODE_INVALID_BSI = 17,

    /* iclforge::ac3::DecodeError — FrameDecoder::decode_frame(),
       Eac3Decoder::decode_substream()/decode_access_unit() */
    ICLFORGE_ERROR_DECODE_TRUNCATED = 30,
    ICLFORGE_ERROR_DECODE_BAD_SYNC_WORD = 31,
    ICLFORGE_ERROR_DECODE_BAD_CRC = 32,
    ICLFORGE_ERROR_DECODE_RESERVED_VALUE = 33,
    ICLFORGE_ERROR_DECODE_UNSUPPORTED = 34,
    ICLFORGE_ERROR_DECODE_INVALID_STREAM = 35,

    /* iclforge::ac3::io::EditError - iclforge_metadata_*() and iclforge_read_frame_metadata(). */
    ICLFORGE_ERROR_EDIT_BAD_SYNC_WORD = 40,
    ICLFORGE_ERROR_EDIT_TRUNCATED = 41,
    ICLFORGE_ERROR_EDIT_UNSUPPORTED_BSID = 42,
    ICLFORGE_ERROR_EDIT_RESERVED_VALUE = 43,
    ICLFORGE_ERROR_EDIT_FIELD_ABSENT = 44, /* no syncframe carries the field, or can */
    ICLFORGE_ERROR_EDIT_OUT_OF_RANGE = 45,
    ICLFORGE_ERROR_EDIT_CANNOT_INSERT = 46, /* a frame cannot take the field */
    ICLFORGE_ERROR_EDIT_NO_SPARE_BITS = 47, /* an AC-3 frame has too little padding for it */

    /* iclforge::ac3::io::ScanError — iclforge_scan() only; split_frames()/split_access_units()/
     * stream_bsid() stay on iclforge::ac3::DecodeError above, since iclforge::ac3::io::scan() is
     * the only entry point in this header built on iclforge::ac3::io's own error type. */
    ICLFORGE_ERROR_SCAN_EMPTY = 50,
    ICLFORGE_ERROR_SCAN_LOST_SYNC = 51,
    ICLFORGE_ERROR_SCAN_UNSUPPORTED_BSID = 52,
    ICLFORGE_ERROR_SCAN_RESERVED_VALUE = 53,
    ICLFORGE_ERROR_SCAN_TRUNCATED = 54,
    ICLFORGE_ERROR_SCAN_UNSUPPORTED_STRUCTURE = 55,

    /* iclforge::ac4::DecodeError - iclforge::ac4::Decoder::parse()/decode() */
    ICLFORGE_ERROR_AC4_DECODE_TRUNCATED = 60,
    ICLFORGE_ERROR_AC4_DECODE_INVALID_TOC = 61,
    ICLFORGE_ERROR_AC4_DECODE_INVALID_STREAM = 62,
    ICLFORGE_ERROR_AC4_DECODE_UNSUPPORTED = 63,
    ICLFORGE_ERROR_AC4_DECODE_MISSING_IFRAME = 64,

    /* iclforge::ac4::EncodeError - iclforge::ac4::Encoder::create()/encode()/flush() */
    ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG = 80,
    ICLFORGE_ERROR_AC4_ENCODE_INVALID_INPUT = 81,
    /* iclforge_ac4_sign_stream(): the stream could not be signed - not a raw AC-4 stream, already
     * signed, or the key does not match its chain. iclforge_bytes_t detail names which. */
    ICLFORGE_ERROR_AC4_SIGNING = 82,

    /* iclforge_lyrics_parse(): the bytes are not lyrics - empty, in an encoding that is not read,
     * or with no lyrics in them. iclforge_lyrics_error_message() says which. */
    ICLFORGE_ERROR_LYRICS_UNREADABLE = 90,

    /* iclforge::truehd::ErrorKind, one for one, in its order - iclforge_truehd_probe(),
     * iclforge_truehd_scan() and iclforge_truehd_decoder_decode() */
    ICLFORGE_ERROR_TRUEHD_TRUNCATED = 100,
    ICLFORGE_ERROR_TRUEHD_BAD_SYNC = 101,
    ICLFORGE_ERROR_TRUEHD_BAD_CHECK_NIBBLE = 102,
    ICLFORGE_ERROR_TRUEHD_BAD_LENGTH = 103,
    ICLFORGE_ERROR_TRUEHD_BAD_SIGNATURE = 104,
    ICLFORGE_ERROR_TRUEHD_BAD_MAJOR_SYNC_CRC = 105,
    ICLFORGE_ERROR_TRUEHD_BAD_RESTART_SYNC = 106,
    ICLFORGE_ERROR_TRUEHD_BAD_RESTART_CRC = 107,
    ICLFORGE_ERROR_TRUEHD_BAD_PARITY = 108,
    ICLFORGE_ERROR_TRUEHD_BAD_SUBSTREAM_CRC = 109,
    ICLFORGE_ERROR_TRUEHD_BAD_PARAMETER = 110,
    ICLFORGE_ERROR_TRUEHD_BAD_BLOCK_DATA = 111,
    ICLFORGE_ERROR_TRUEHD_BAD_LOSSLESS_CHECK = 112,
    ICLFORGE_ERROR_TRUEHD_NEEDS_RESTART = 113,
    ICLFORGE_ERROR_TRUEHD_UNSUPPORTED = 114,

    /* iclforge::truehd::EncodeErrorKind - iclforge_truehd_encoder_create(), _encode() and _flush() */
    ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG = 120,
    ICLFORGE_ERROR_TRUEHD_ENCODE_BAD_INPUT = 121,
    ICLFORGE_ERROR_TRUEHD_ENCODE_UNSUPPORTED = 122,
    ICLFORGE_ERROR_TRUEHD_ENCODE_RATE_EXCEEDED = 123,
    ICLFORGE_ERROR_TRUEHD_ENCODE_VERIFY_FAILED = 124,
    ICLFORGE_ERROR_TRUEHD_ENCODE_INTERNAL = 125,

    /* iclforge_mux() and iclforge_muxer_*(). */
    ICLFORGE_ERROR_MUX_NO_FRAMES = 140,
    ICLFORGE_ERROR_MUX_INVALID_TRACK = 141, /* or a codec that the container cannot carry */
    ICLFORGE_ERROR_MUX_INVALID_OPTIONS = 142,
    ICLFORGE_ERROR_MUX_FRAME_TOO_LARGE = 143,
    ICLFORGE_ERROR_MUX_FILE_TOO_LARGE = 144,
    ICLFORGE_ERROR_MUX_NO_CORE = 145, /* iclforge_muxer_push_core() on another stream */

    /* iclforge_demux() and iclforge_demuxer_*(). */
    ICLFORGE_ERROR_DEMUX_WRONG_FORMAT = 150, /* not a file of this container */
    ICLFORGE_ERROR_DEMUX_TRUNCATED = 151,    /* the file ends before its audio track */
    ICLFORGE_ERROR_DEMUX_MALFORMED = 152,
    ICLFORGE_ERROR_DEMUX_NO_AUDIO = 153, /* no audio track that can be read */
    ICLFORGE_ERROR_DEMUX_LIMIT_EXCEEDED = 154,
    ICLFORGE_ERROR_DEMUX_INDEX_AT_END = 155, /* iclforge_demuxer_*(): use iclforge_demux() */
    ICLFORGE_ERROR_DEMUX_ENCRYPTED = 156,    /* the track is encrypted, and no key was given */
    ICLFORGE_ERROR_DEMUX_MISSING_KEY = 157,  /* there is no key for its key ID */
    ICLFORGE_ERROR_DEMUX_WRONG_KEY = 158,
    ICLFORGE_ERROR_DEMUX_UNSUPPORTED_ENCRYPTION = 159,
    ICLFORGE_ERROR_DEMUX_UNSUPPORTED_COMPRESSION = 160,
    ICLFORGE_ERROR_DEMUX_BAD_KEYS = 161, /* iclforge_demux_options_t::keys is not a key file */

    /* iclforge_burst_*(). */
    ICLFORGE_ERROR_BURST_NOT_A_FRAME = 170,
    ICLFORGE_ERROR_BURST_FRAME_TOO_LARGE = 171,
    ICLFORGE_ERROR_BURST_UNSUPPORTED_RATE = 172,
    ICLFORGE_ERROR_BURST_RATE_CHANGED = 173,
    ICLFORGE_ERROR_BURST_NO_SYNC = 174,
    ICLFORGE_ERROR_BURST_TRUNCATED = 175,
    ICLFORGE_ERROR_BURST_INVALID = 176
} iclforge_status_t;

/* A short, static, human-readable description of `status` — e.g. for a log
 * line. The returned pointer is to library-owned storage valid for the
 * process lifetime; never free() it. */
ICLFORGE_C_EXPORT const char* iclforge_status_message(iclforge_status_t status);

/* --------------------------------------------------------------------- *
 * Version
 * --------------------------------------------------------------------- */

/* ICLFORGE_C_VERSION_MAJOR/MINOR/PATCH and ICLFORGE_C_VERSION (iclforge_c/version.h,
 * included above) are the SDK version this translation unit compiled against, available
 * to #if. iclforge_version() below is the complementary runtime check: what actually got
 * linked, which before v1.0 can differ from what a caller built against. */

/* Tagged iclforge_version_info rather than iclforge_version: GCC's -Wshadow
 * (built C++) treats a struct tag and a same-named free function as the
 * function "hiding" the tag's implicit constructor-like name. The typedef
 * name below is what callers actually use. */
typedef struct iclforge_version_info {
    int major;
    int minor;
    int patch;
    /* Semver plus prerelease suffix (e.g. "0.8.0-beta.1"), library-owned
     * storage valid for the process lifetime — mirrors iclforge::ac3::version_full. */
    const char* full;
} iclforge_version_t;

ICLFORGE_C_EXPORT iclforge_version_t iclforge_version(void);

/* --------------------------------------------------------------------- *
 * Shared enums (iclforge::ac3::SampleRate, iclforge::ac3::Acmod)
 * --------------------------------------------------------------------- */

/* Ordinals match iclforge::ac3::SampleRate exactly (A/52 Table 5.6 fscod, plus the
 * three Annex E fscod2 reduced rates). */
typedef enum iclforge_sample_rate {
    ICLFORGE_SAMPLE_RATE_48000 = 0,
    ICLFORGE_SAMPLE_RATE_44100 = 1,
    ICLFORGE_SAMPLE_RATE_32000 = 2,
    ICLFORGE_SAMPLE_RATE_24000 = 3, /* E-AC-3 only */
    ICLFORGE_SAMPLE_RATE_22050 = 4, /* E-AC-3 only */
    ICLFORGE_SAMPLE_RATE_16000 = 5  /* E-AC-3 only */
} iclforge_sample_rate_t;

/* Ordinals match iclforge::ac3::Acmod exactly (A/52 Table 5.8). kDualMono (0) is 1+1:
 * two independent programmes sharing one syncframe, not a channel count. */
typedef enum iclforge_acmod {
    ICLFORGE_ACMOD_DUAL_MONO = 0, /* 1+1: Ch1, Ch2 */
    ICLFORGE_ACMOD_1_0 = 1,       /* C */
    ICLFORGE_ACMOD_2_0 = 2,       /* L, R */
    ICLFORGE_ACMOD_3_0 = 3,       /* L, C, R */
    ICLFORGE_ACMOD_2_1 = 4,       /* L, R, S */
    ICLFORGE_ACMOD_3_1 = 5,       /* L, C, R, S */
    ICLFORGE_ACMOD_2_2 = 6,       /* L, R, SL, SR */
    ICLFORGE_ACMOD_3_2 = 7        /* L, C, R, SL, SR */
} iclforge_acmod_t;

/* One audio block is always 256 samples (A/52 §4.1); one syncframe is always
 * six blocks. Exposed as constants because encode_frame()'s channel spans
 * and decoded-frame accessors are both sized against them. */
#define ICLFORGE_SAMPLES_PER_BLOCK 256
#define ICLFORGE_BLOCKS_PER_FRAME 6
#define ICLFORGE_SAMPLES_PER_FRAME 1536

/* Every AC-3 layout codes at most 5 full-bandwidth channels plus LFE - the
 * span count iclforge_decoder_decode_frame_into() always requires,
 * regardless of what a given frame actually codes, since that is not known
 * until the frame's own header is parsed. */
#define ICLFORGE_DECODER_MAX_CHANNELS 6

/* --------------------------------------------------------------------- *
 * Latency (bare-metal probe harness)
 * --------------------------------------------------------------------- */

/* Mirrors iclforge::ac3::LatencyBudget: the ALGORITHMIC delay of an encode -> decode
 * chain, in samples at the coded sample rate. Compute time is a separate
 * question (docs/performance-trend.md); transport, device buffers and
 * resampling are the integrator's own to add.
 *
 *   frame_samples      Input granularity. Nothing leaves the encoder until a
 *                      whole frame has gone in.
 *   transform_samples  The MDCT/IMDCT overlap. This is the one term that is a
 *                      sample-domain SHIFT: decoded output sample k is input
 *                      sample k - transform_samples. ICLFORGE_SAMPLES_PER_BLOCK
 *                      for AC-3 and E-AC-3; twice that for an Atmos OBJECT
 *                      waveform, whose reconstruction re-transforms the
 *                      already-decoded bed.
 *   lookahead_samples  Input the encoder needs beyond the frame it is coding.
 *                      Zero throughout this library.
 *   holdback_samples   The E-AC-3 §3.7 transient-pre-noise hold-back: a
 *                      decoder returns frame N-1's PCM from the call that
 *                      supplies frame N. One frame period, or zero.
 *
 * See docs/library/encoding-ac3.md's Latency section for the measured
 * numbers and libs/ac3/tests/decoder/test_latency.cpp for how they were measured. */
typedef struct iclforge_latency {
    int frame_samples;
    int transform_samples;
    int lookahead_samples;
    int holdback_samples;
} iclforge_latency_t;

/* The figure to budget with: the sum of the four terms above. No sample
 * entering the encoder is delayed by more than this many samples before the
 * matching decoded sample leaves the decoder. NULL returns 0. */
ICLFORGE_C_EXPORT int iclforge_latency_total_samples(const iclforge_latency_t* latency);

/* Milliseconds for a sample count at a coded rate — e.g. 1792 samples at
 * ICLFORGE_SAMPLE_RATE_48000 is 37.33 ms. */
ICLFORGE_C_EXPORT double iclforge_latency_ms(int samples, iclforge_sample_rate_t sample_rate);

/* Table 5.9 (§5.4.2.4) / Table 5.10 (§5.4.2.5). */
typedef enum iclforge_centre_mix_level {
    ICLFORGE_CMIXLEV_MINUS_3DB = 0,
    ICLFORGE_CMIXLEV_MINUS_4_5DB = 1,
    ICLFORGE_CMIXLEV_MINUS_6DB = 2
} iclforge_centre_mix_level_t;

typedef enum iclforge_surround_mix_level {
    ICLFORGE_SURMIXLEV_MINUS_3DB = 0,
    ICLFORGE_SURMIXLEV_MINUS_6DB = 1,
    ICLFORGE_SURMIXLEV_SILENT = 2
} iclforge_surround_mix_level_t;

/* The five conventional Dolby DRC curves (iclforge::ac3::meta::ProfileId) — the same
 * named presets forge's own --drc flag accepts. The full custom
 * iclforge::ac3::meta::Profile curve (attack/release timing, boost ratios, ...) is an
 * internal tuning knob, not part of this minimal stable surface. */
typedef enum iclforge_drc_profile {
    ICLFORGE_DRC_FILM_STANDARD = 0,
    ICLFORGE_DRC_FILM_LIGHT = 1,
    ICLFORGE_DRC_MUSIC_STANDARD = 2,
    ICLFORGE_DRC_MUSIC_LIGHT = 3,
    ICLFORGE_DRC_SPEECH = 4
} iclforge_drc_profile_t;

/* iclforge::ac3::meta::HeavyConfig verbatim (§7.7.2) — small enough, and specific
 * enough per-field, to expose directly rather than behind a preset. */
typedef struct iclforge_heavy_config {
    double dialogue_target_dbfs; /* default -20.0 */
    double peak_ceiling_dbfs;    /* default -0.5 */
    double release_db_per_second; /* default 20.0 */
} iclforge_heavy_config_t;

ICLFORGE_C_EXPORT void iclforge_heavy_config_init(iclforge_heavy_config_t* config);

/* Which measure the encoder's per-frame parameter search minimises
 * (iclforge::ac3::quality::Criterion). NONE keeps the parameters the encoder's fixed
 * rules choose; the other two code each frame several times and cost time. */
typedef enum iclforge_encoder_search {
    ICLFORGE_ENCODER_SEARCH_NONE = 0,
    ICLFORGE_ENCODER_SEARCH_DISTORTION = 1, /* the power of the reconstruction noise */
    ICLFORGE_ENCODER_SEARCH_PERCEPTUAL = 2  /* the noise-to-mask ratio */
} iclforge_encoder_search_t;

/* --------------------------------------------------------------------- *
 * Service metadata (iclforge::ac3::meta::BsiInfo, MixMetadata, AlternateBsi)
 *
 * What a stream says about itself. The encoders write these fields and the decoders
 * report them in the same structures. Each structure is self-contained: an optional
 * part is a `has_*` flag beside its value, and the value is read only when the flag is
 * non-zero. Call the matching _init() first, because all bits zero is not the default.
 * --------------------------------------------------------------------- */

/* bsmod (A/52 Table 5.7): the kind of service. */
typedef enum iclforge_bitstream_mode {
    ICLFORGE_BITSTREAM_MODE_COMPLETE_MAIN = 0,
    ICLFORGE_BITSTREAM_MODE_MUSIC_AND_EFFECTS = 1,
    ICLFORGE_BITSTREAM_MODE_VISUALLY_IMPAIRED = 2,
    ICLFORGE_BITSTREAM_MODE_HEARING_IMPAIRED = 3,
    ICLFORGE_BITSTREAM_MODE_DIALOGUE = 4,
    ICLFORGE_BITSTREAM_MODE_COMMENTARY = 5,
    ICLFORGE_BITSTREAM_MODE_EMERGENCY = 6,
    ICLFORGE_BITSTREAM_MODE_VOICE_OVER_OR_KARAOKE = 7 /* karaoke when acmod is above 1/0 */
} iclforge_bitstream_mode_t;

/* dsurmod (Table 5.11). */
typedef enum iclforge_surround_mode {
    ICLFORGE_SURROUND_MODE_NOT_INDICATED = 0,
    ICLFORGE_SURROUND_MODE_NOT_DOLBY_SURROUND = 1,
    ICLFORGE_SURROUND_MODE_DOLBY_SURROUND = 2
} iclforge_surround_mode_t;

/* dsurexmod (Table D2.7). */
typedef enum iclforge_surround_ex_mode {
    ICLFORGE_SURROUND_EX_MODE_NOT_INDICATED = 0,
    ICLFORGE_SURROUND_EX_MODE_NOT_SURROUND_EX = 1,
    ICLFORGE_SURROUND_EX_MODE_SURROUND_EX = 2, /* or Pro Logic IIx */
    ICLFORGE_SURROUND_EX_MODE_PRO_LOGIC_IIZ = 3
} iclforge_surround_ex_mode_t;

/* dheadphonmod (Table D2.8). */
typedef enum iclforge_headphone_mode {
    ICLFORGE_HEADPHONE_MODE_NOT_INDICATED = 0,
    ICLFORGE_HEADPHONE_MODE_NOT_DOLBY_HEADPHONE = 1,
    ICLFORGE_HEADPHONE_MODE_DOLBY_HEADPHONE = 2
} iclforge_headphone_mode_t;

/* adconvtyp (Table D2.9). */
typedef enum iclforge_ad_converter_type {
    ICLFORGE_AD_CONVERTER_STANDARD = 0,
    ICLFORGE_AD_CONVERTER_HDCD = 1
} iclforge_ad_converter_type_t;

/* roomtyp (§5.4.2.15). */
typedef enum iclforge_room_type {
    ICLFORGE_ROOM_TYPE_NOT_INDICATED = 0,
    ICLFORGE_ROOM_TYPE_LARGE_X_CURVE = 1,
    ICLFORGE_ROOM_TYPE_SMALL_FLAT = 2
} iclforge_room_type_t;

/* The mixing room (audprodie): one per programme. */
typedef struct iclforge_audio_production {
    int mixlevel; /* 0..31, for 80..111 dB SPL */
    iclforge_room_type_t roomtyp;
    iclforge_ad_converter_type_t adconvtyp; /* E-AC-3 only; AC-3 has it in Annex D */
} iclforge_audio_production_t;

/* bsi's informational fields. A field that the format or the layout has no room for is
 * not written: AC-3 carries dheadphonmod and dsurexmod in Annex D's syntax only
 * (iclforge_alternate_bsi_t), E-AC-3 carries no language or time code, dsurmod and
 * dheadphonmod need a 2/0 layout, and dsurexmod needs 2/2 or 3/2. */
typedef struct iclforge_bsi_info {
    iclforge_bitstream_mode_t bsmod;
    iclforge_surround_mode_t dsurmod;
    iclforge_headphone_mode_t dheadphonmod;
    iclforge_surround_ex_mode_t dsurexmod;
    int langcod;  /* AC-3: writes the reserved language code 0xFF */
    int langcod2; /* the same for Ch2; dual mono only */
    int has_audprod;
    iclforge_audio_production_t audprod;
    int has_audprod2; /* Ch2's; dual mono only */
    iclforge_audio_production_t audprod2;
    int copyrightb; /* default 0 */
    int origbs;     /* default 1: the original stream, not a copy */
    /* AC-3's time code (§5.4.2.26), in two halves that may go out separately. */
    int has_timecod1;
    int timecod1_hours;         /* 0..23 */
    int timecod1_minutes;       /* 0..59 */
    int timecod1_eight_seconds; /* 0..7: 0, 8 ... 56 seconds */
    int has_timecod2;
    int timecod2_seconds;       /* 0..7, added to the first half's */
    int timecod2_frames;        /* 0..29 */
    int timecod2_sixty_fourths; /* 0..63 of a frame */
    int sourcefscod; /* E-AC-3: the source had twice this sample rate */
} iclforge_bsi_info_t;

/* The defaults of iclforge::ac3::meta::BsiInfo{}. */
ICLFORGE_C_EXPORT void iclforge_bsi_info_init(iclforge_bsi_info_t* info);

/* Tables D2.3 to D2.6. A surround level takes only MINUS_1_5DB and below; the three
 * louder codes are reserved there. */
typedef enum iclforge_mix_level {
    ICLFORGE_MIX_LEVEL_PLUS_3DB = 0,
    ICLFORGE_MIX_LEVEL_PLUS_1_5DB = 1,
    ICLFORGE_MIX_LEVEL_UNITY = 2,
    ICLFORGE_MIX_LEVEL_MINUS_1_5DB = 3,
    ICLFORGE_MIX_LEVEL_MINUS_3DB = 4,
    ICLFORGE_MIX_LEVEL_MINUS_4_5DB = 5,
    ICLFORGE_MIX_LEVEL_MINUS_6DB = 6,
    ICLFORGE_MIX_LEVEL_SILENT = 7
} iclforge_mix_level_t;

/* dmixmod (Table D2.2): the stereo downmix the programme prefers. */
typedef enum iclforge_downmix_mode {
    ICLFORGE_DOWNMIX_MODE_NOT_INDICATED = 0,
    ICLFORGE_DOWNMIX_MODE_LTRT = 1,
    ICLFORGE_DOWNMIX_MODE_LORO = 2,
    ICLFORGE_DOWNMIX_MODE_RESERVED = 3 /* a decoder can report it; the encoder refuses it */
} iclforge_downmix_mode_t;

typedef enum iclforge_premix_compression_source {
    ICLFORGE_PREMIX_COMPRESSION_DYNRNG = 0,
    ICLFORGE_PREMIX_COMPRESSION_COMPR = 1
} iclforge_premix_compression_source_t;

typedef enum iclforge_mix_drc_source {
    ICLFORGE_MIX_DRC_SOURCE_EXTERNAL = 0,
    ICLFORGE_MIX_DRC_SOURCE_THIS_SUBSTREAM = 1
} iclforge_mix_drc_source_t;

typedef struct iclforge_premix_compression {
    iclforge_premix_compression_source_t premixcmpsel;
    iclforge_mix_drc_source_t drcsrc;
    int premixcmpscl; /* 0..7, Table E2.7: 0 % to 100 % */
} iclforge_premix_compression_t;

/* Scale factors for another stream's channels. Each value is a code of Table E2.8,
 * 0..15: -1 dB down to -28 dB, and 15 for silence. */
typedef struct iclforge_external_scales {
    iclforge_premix_compression_t premix;
    int has_left;
    int left;
    int has_centre;
    int centre;
    int has_right;
    int right;
    int has_left_surround;
    int left_surround;
    int has_right_surround;
    int right_surround;
    int has_lfe;
    int lfe;
    int has_dmixscl;
    int dmixscl;
    /* The auxiliary group (addche), and its two scales, each optional in it. */
    int has_auxiliary;
    int has_auxiliary1;
    int auxiliary1;
    int has_auxiliary2;
    int auxiliary2;
} iclforge_external_scales_t;

/* Speech enhancement data (addspchdate and the parts below it). */
typedef struct iclforge_speech_enhancement {
    int spchdat; /* 0..31 */
    int has_additional;
    int spchdat1;   /* 0..31 */
    int spchan1att; /* 0..3 */
    int has_more;   /* read only with has_additional */
    int spchdat2;   /* 0..31 */
    int spchan2att; /* 0..7 */
} iclforge_speech_enhancement_t;

/* mixdef (Table E2.6): which of the fields after it iclforge_mix_metadata_t uses. */
typedef enum iclforge_mix_definition {
    ICLFORGE_MIX_DEFINITION_NONE = 0,
    ICLFORGE_MIX_DEFINITION_PREMIX = 1,   /* premix */
    ICLFORGE_MIX_DEFINITION_RESERVED = 2, /* mixdef_reserved */
    ICLFORGE_MIX_DEFINITION_EXTENDED = 3  /* external and speech */
} iclforge_mix_definition_t;

typedef struct iclforge_pan_info {
    int panmean; /* 0..239, in steps of 1.5 degrees */
    int paninfo; /* 0..63, reserved bits */
} iclforge_pan_info_t;

/* Table E1.2's mixmdate group. The fields from pgmscl on go out in an independent
 * substream only. In iclforge_alternate_bsi_t only the first five are used. */
typedef struct iclforge_mix_metadata {
    iclforge_downmix_mode_t dmixmod;
    iclforge_mix_level_t ltrtcmixlev;
    iclforge_mix_level_t lorocmixlev;
    iclforge_mix_level_t ltrtsurmixlev;
    iclforge_mix_level_t lorosurmixlev;
    int has_lfemixlevcod;
    int lfemixlevcod; /* 0..31, for +10 dB down to -21 dB */

    int has_pgmscl; /* the programme's own gain: 0 mutes, 1..63 is -50..+12 dB */
    int pgmscl;
    int has_pgmscl2; /* Ch2's; dual mono only */
    int pgmscl2;
    int has_extpgmscl; /* the gain for an external programme, same codes */
    int extpgmscl;

    iclforge_mix_definition_t mixdef;
    iclforge_premix_compression_t premix;
    uint16_t mixdef_reserved; /* 12 bits */
    int has_external;
    iclforge_external_scales_t external;
    int has_speech;
    iclforge_speech_enhancement_t speech;

    int has_pan; /* mono, and Ch1 of dual mono */
    iclforge_pan_info_t pan;
    int has_pan2; /* Ch2's; dual mono only */
    iclforge_pan_info_t pan2;

    /* A mixing word for each block, 0..31, or -1 for a block without one. */
    int has_blkmixcfginfo;
    int blkmixcfginfo[ICLFORGE_BLOCKS_PER_FRAME];
} iclforge_mix_metadata_t;

/* The defaults of iclforge::ac3::meta::MixMetadata{}: every level -3 dB, no optional part. */
ICLFORGE_C_EXPORT void iclforge_mix_metadata_init(iclforge_mix_metadata_t* mixing);

/* AC-3's alternate syntax (Annex D, bsid 6), which uses the bits of the time code. */
typedef struct iclforge_alternate_bsi {
    int has_mix; /* xbsi1: dmixmod and the four levels of `mix` */
    iclforge_mix_metadata_t mix;
    int has_extended; /* xbsi2: the fields below */
    iclforge_surround_ex_mode_t dsurexmod;
    iclforge_headphone_mode_t dheadphonmod;
    iclforge_ad_converter_type_t adconvtyp;
    uint8_t xbsi2; /* reserved bits, reported by the decoder; the encoder always writes 0 */
    int encinfo;   /* a bit for the encoder's own use */
} iclforge_alternate_bsi_t;

ICLFORGE_C_EXPORT void iclforge_alternate_bsi_init(iclforge_alternate_bsi_t* alternate_bsi);

/* 64-bit words at the end of the configurations and options, for fields of a later
 * version. The _init() functions set them to 0. The functions that take a configuration
 * refuse one with another value, which is a configuration that _init() did not fill or
 * that uses a field this version of the library does not have. */
#define ICLFORGE_CONFIG_RESERVED_WORDS 8

/* --------------------------------------------------------------------- *
 * AC-3 encoder (iclforge::ac3::FrameEncoder)
 * --------------------------------------------------------------------- */

typedef struct iclforge_encoder iclforge_encoder_t;

/* Mirrors iclforge::ac3::EncoderConfig. `has_*` flags stand in for std::optional<T>,
 * since C has no direct equivalent — the paired field is read only when its
 * flag is non-zero. Call iclforge_encoder_config_init() first so every field
 * this struct doesn't set explicitly carries the same default EncoderConfig{}
 * does; a zero-initialized struct is NOT equivalent (e.g. dialnorm 0 is
 * invalid — §5.4.2.8 reserves it — where EncoderConfig's real default is 31). */
typedef struct iclforge_encoder_config {
    iclforge_sample_rate_t sample_rate;
    uint32_t bitrate_kbps;
    int dialnorm; /* 1..31, §5.4.2.8 */

    int has_dialnorm2; /* dual mono (acmod == ICLFORGE_ACMOD_DUAL_MONO) only */
    int dialnorm2;

    int chbwcod; /* 0..60, or -1 for auto-from-bitrate; above 60 fails _create */
    iclforge_acmod_t acmod;
    int lfe;
    int coupling;
    int cplbegf; /* -1 = auto */
    int cplendf; /* -1 = auto */
    int fast_mdct;

    int has_drc;
    iclforge_drc_profile_t drc_profile;
    int has_heavy;
    iclforge_heavy_config_t heavy;

    /* Ch2's own DRC/heavy — dual mono only, no fallback to the above. */
    int has_drc2;
    iclforge_drc_profile_t drc2_profile;
    int has_heavy2;
    iclforge_heavy_config_t heavy2;

    iclforge_centre_mix_level_t cmixlev;
    iclforge_surround_mix_level_t surmixlev;

    int fgaincod;         /* 0..7, Table 7.11's fast gain; -1 = auto-from-bitrate */
    int dither;           /* default 1 */
    int delta_allocation; /* default 1: §7.2.2.6 where it saves bits */
    iclforge_encoder_search_t search;

    /* Both are read only while _create() runs. NULL for `info` is
     * iclforge_bsi_info_init()'s defaults; NULL for `alternate_bsi` is the ordinary
     * syntax. `alternate_bsi` together with a time code in `info` is
     * ICLFORGE_ERROR_ENCODE_INVALID_BSI: they use the same bits. */
    const iclforge_bsi_info_t* info;
    const iclforge_alternate_bsi_t* alternate_bsi;

    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_encoder_config_t;

/* Fills `config` with the same defaults as iclforge::ac3::EncoderConfig{}. */
ICLFORGE_C_EXPORT void iclforge_encoder_config_init(iclforge_encoder_config_t* config);

/* A value that no code of its field has (an enumeration out of its range, chbwcod above
 * 60, fgaincod above 7) or a reserved word that is not 0 fails with
 * ICLFORGE_ERROR_INVALID_ARGUMENT. A value that is wrong for the stream as a whole, such
 * as a bit rate the format does not have, is reported by encode_frame(). */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_encoder_create(const iclforge_encoder_config_t* config,
                                                         iclforge_encoder_t** out_encoder);
ICLFORGE_C_EXPORT void iclforge_encoder_destroy(iclforge_encoder_t* encoder);

/* Full-bandwidth channels (per config.acmod) plus, when config.lfe is set,
 * the LFE channel last — the same count encode_frame() below expects. */
ICLFORGE_C_EXPORT size_t iclforge_encoder_channel_count(const iclforge_encoder_t* encoder);

/* This encoder's latency budget. Constant for the encoder's whole life: no
 * field of iclforge_encoder_config_t moves any term. `out_latency` is left
 * untouched when either pointer is NULL. */
ICLFORGE_C_EXPORT void iclforge_encoder_latency(const iclforge_encoder_t* encoder,
                                              iclforge_latency_t* out_latency);

/* The same budget's total — the single number an engine or conferencing
 * integrator asks for. 1792 samples (37.33 ms at 48 kHz) for every AC-3
 * configuration. NULL returns 0. */
ICLFORGE_C_EXPORT int iclforge_encoder_latency_samples(const iclforge_encoder_t* encoder);

/* An owned, immutable byte buffer — the result type for every function here
 * that produces one encoded frame's worth of bytes. */
typedef struct iclforge_bytes iclforge_bytes_t;

ICLFORGE_C_EXPORT const uint8_t* iclforge_bytes_data(const iclforge_bytes_t* bytes);
ICLFORGE_C_EXPORT size_t iclforge_bytes_size(const iclforge_bytes_t* bytes);
ICLFORGE_C_EXPORT void iclforge_bytes_destroy(iclforge_bytes_t* bytes);

/* channels: `channel_count` pointers (must equal
 * iclforge_encoder_channel_count(encoder)), each to exactly
 * ICLFORGE_SAMPLES_PER_FRAME samples nominally in [-1, 1), in AC-3 channel
 * order (Table 5.8) with LFE last. On success, *out_frame receives one
 * complete syncframe; the caller must destroy it. *out_frame is left
 * untouched on failure. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_encoder_encode_frame(iclforge_encoder_t* encoder,
                                                               const float* const* channels,
                                                               size_t channel_count,
                                                               size_t samples_per_channel,
                                                               iclforge_bytes_t** out_frame);

/* --------------------------------------------------------------------- *
 * AC-3 decoder (iclforge::ac3::FrameDecoder)
 * --------------------------------------------------------------------- */

typedef struct iclforge_decoder iclforge_decoder_t;

/* Mirrors iclforge::ac3::DecoderConfig. */
typedef struct iclforge_decoder_config {
    double drc_scale;      /* 0.0..1.0, default 0.0 (§7.7.1's "Partial Compression") */
    int heavy_compression; /* default 0 */
    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_decoder_config_t;

ICLFORGE_C_EXPORT void iclforge_decoder_config_init(iclforge_decoder_config_t* config);

ICLFORGE_C_EXPORT iclforge_status_t iclforge_decoder_create(const iclforge_decoder_config_t* config,
                                                         iclforge_decoder_t** out_decoder);
ICLFORGE_C_EXPORT void iclforge_decoder_destroy(iclforge_decoder_t* decoder);

/* The delay THIS decoder adds on top of the encoder's own budget. Always 0
 * for AC-3: decode_frame returns a frame's full PCM from the call that
 * supplies its bytes, and the IMDCT overlap those samples came from is
 * already the chain's transform term. Present so "encoder plus decoder" is a
 * sum a caller can write. */
ICLFORGE_C_EXPORT int iclforge_decoder_latency_samples(const iclforge_decoder_t* decoder);

/* One decoded syncframe (iclforge::ac3::DecodedFrame), read through the accessors
 * below. */
typedef struct iclforge_decoded_frame iclforge_decoded_frame_t;

/* `frame` must be exactly one syncframe, same precondition as
 * FrameDecoder::decode_frame(). On success, *out_frame receives the decode
 * result; the caller must destroy it. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_decoder_decode_frame(iclforge_decoder_t* decoder,
                                                               const uint8_t* frame,
                                                               size_t frame_size,
                                                               iclforge_decoded_frame_t** out_frame);

/* As iclforge_decoder_decode_frame, but the PCM lands in caller-owned planar
 * storage instead of an allocation this call would otherwise own - the C
 * mirror of FrameDecoder::decode_frame_into(), for a realtime embedder that
 * cannot allocate on the decode path. channels: exactly
 * ICLFORGE_DECODER_MAX_CHANNELS pointers, each exactly
 * ICLFORGE_SAMPLES_PER_FRAME samples - always six spans, regardless of what
 * this particular frame codes, since that is only known once its header is
 * parsed; a trailing span that neither this frame's acmod/lfe nor the
 * decoder's own stereo output needs is left untouched. On success, *out_frame
 * carries every field decode_frame() would EXCEPT the PCM itself (its
 * channel_count() reports 0 - the samples went to the caller's spans instead,
 * in AC-3 channel order with LFE last). On an error return the spans'
 * contents are unspecified, exactly as discarded as the value form's partial
 * frame is. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_decoder_decode_frame_into(
    iclforge_decoder_t* decoder, const uint8_t* frame, size_t frame_size, float* const* channels,
    size_t channel_count, size_t samples_per_channel, iclforge_decoded_frame_t** out_frame);

ICLFORGE_C_EXPORT iclforge_sample_rate_t iclforge_decoded_frame_sample_rate(
    const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT uint32_t iclforge_decoded_frame_bitrate_kbps(const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT iclforge_acmod_t iclforge_decoded_frame_acmod(const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_decoded_frame_lfe(const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_decoded_frame_dialnorm(const iclforge_decoded_frame_t* frame);

ICLFORGE_C_EXPORT int iclforge_decoded_frame_has_compr(const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_frame_compr(const iclforge_decoded_frame_t* frame);
/* block_index in [0, ICLFORGE_BLOCKS_PER_FRAME). */
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_frame_dynrng(const iclforge_decoded_frame_t* frame,
                                                     int block_index);

/* Ch2's words — meaningful only when acmod() == ICLFORGE_ACMOD_DUAL_MONO. */
ICLFORGE_C_EXPORT int iclforge_decoded_frame_has_dialnorm2(const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_decoded_frame_dialnorm2(const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_decoded_frame_has_compr2(const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_frame_compr2(const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_frame_dynrng2(const iclforge_decoded_frame_t* frame,
                                                      int block_index);

ICLFORGE_C_EXPORT size_t
iclforge_decoded_frame_channel_count(const iclforge_decoded_frame_t* frame);
/* Always ICLFORGE_SAMPLES_PER_FRAME; exposed for a caller that would rather
 * not depend on the macro. */
ICLFORGE_C_EXPORT size_t iclforge_decoded_frame_samples_per_channel(
    const iclforge_decoded_frame_t* frame);
/* channel_index in [0, channel_count()), AC-3 coded order (Table 5.8), LFE
 * last when lfe() is set. The returned pointer is valid until `frame` is
 * destroyed. */
ICLFORGE_C_EXPORT const float* iclforge_decoded_frame_channel_samples(
    const iclforge_decoded_frame_t* frame, size_t channel_index);
/* True where that block used the short (block-switched) transform.
 * channel_index only ranges over the full-bandwidth channels (no LFE/coupling
 * entry — see DecodedFrame::blksw); out of range returns 0. */
ICLFORGE_C_EXPORT int iclforge_decoded_frame_block_switched(const iclforge_decoded_frame_t* frame,
                                                         size_t channel_index, int block_index);

ICLFORGE_C_EXPORT void iclforge_decoded_frame_destroy(iclforge_decoded_frame_t* frame);

/* --------------------------------------------------------------------- *
 * Karaoke (ETSI TS 102 366 Annex C, informative; iclforge::ac3::OutputConfig::karaoke)
 * --------------------------------------------------------------------- */

/* An AC-3 karaoke stream - bsmod 7 with an acmod above 1/0 - carries L and R (the music), a guide
 * melody M where a programme has its centre, and one or two vocals V1 and V2 where it has its
 * surrounds (Table C.2.1: 3/0 is L M R, 2/1 is L R V1, 3/1 is L M R V1, 2/2 is L R V1 V2, 3/2 is
 * L M R V1 V2). A decoder that knows nothing of it plays the channels where they are coded, which
 * puts the vocals in the rear speakers. Annex C describes two that do better, and a decoder made
 * with iclforge_decoder_create_with_karaoke() is one of them.
 *
 * Mirrors iclforge::ac3::KaraokeReproduction. Ordinals match it. */
typedef enum iclforge_karaoke_reproduction {
    /* The channels as they are coded; the default. */
    ICLFORGE_KARAOKE_OFF = 0,
    /* The karaoke-AWARE decoder (C.2.3.1, Table C.2.2): L, C, R and then the LFE when there is
     * one, with M at unity in the centre and the vocals mixed in at the stream's own surround
     * level. Three or four channels replace the four to six coded. */
    ICLFORGE_KARAOKE_AWARE = 1,
    /* The karaoke-CAPABLE decoder (C.2.3.2, Table C.2.3): as aware, with the vocals the listener
     * chose (iclforge_karaoke_config_t::vocals) and each part at its own level (melody_db and its
     * two siblings). */
    ICLFORGE_KARAOKE_CAPABLE = 2
} iclforge_karaoke_reproduction_t;

/* Which of a stream's vocals a listener hears under ICLFORGE_KARAOKE_CAPABLE. A vocal the stream
 * does not code - V2 of a 3/1 stream - reproduces nothing. Mirrors
 * iclforge::ac3::KaraokeVocals. */
typedef enum iclforge_karaoke_vocals {
    ICLFORGE_KARAOKE_VOCALS_NONE = 0,
    ICLFORGE_KARAOKE_VOCALS_V1 = 1,
    ICLFORGE_KARAOKE_VOCALS_V2 = 2,
    ICLFORGE_KARAOKE_VOCALS_BOTH = 3
} iclforge_karaoke_vocals_t;

/* The span a level control for a part covers, in dB against Table C.2.3: the bottom of it is OFF
 * (the part is out of the sums), and the top is 12 dB over the table. The same span and the same
 * conversion Hearth's sliders, the wire's karaoke_*_db keys and a sink's decoder use
 * (iclforge::ac3::kKaraokeMinLevelDb, kKaraokeMaxLevelDb). */
#define ICLFORGE_KARAOKE_MIN_LEVEL_DB (-24.0)
#define ICLFORGE_KARAOKE_MAX_LEVEL_DB 12.0

/* Call iclforge_karaoke_config_init() first, as for every other config here: a zero-initialised
 * struct is the table at 0 dB with no vocals chosen, which is not the default (BOTH). */
typedef struct iclforge_karaoke_config {
    iclforge_karaoke_reproduction_t reproduction; /* default ICLFORGE_KARAOKE_OFF */
    /* Read under ICLFORGE_KARAOKE_CAPABLE alone. Default ICLFORGE_KARAOKE_VOCALS_BOTH. */
    iclforge_karaoke_vocals_t vocals;
    /* Annex C.2.3's "additional flexibility", the capable decoder's alone: the level of the guide
     * melody and of each vocal against Table C.2.3, in dB. 0.0 (the default) is the table bit for
     * bit; a value is held to ICLFORGE_KARAOKE_MIN_LEVEL_DB..MAX_LEVEL_DB, the bottom of which
     * is off, and one that is not a number is 0 dB. A part raised far enough lowers the others:
     * the output stage holds every output's coefficients to a sum of 1. The aware reproduction
     * ignores them. */
    double melody_db;
    double vocal1_db;
    double vocal2_db;
} iclforge_karaoke_config_t;

/* Fills `config` with the defaults above: no reproduction, both vocals, every level 0 dB. */
ICLFORGE_C_EXPORT void iclforge_karaoke_config_init(iclforge_karaoke_config_t* config);

/* As iclforge_decoder_create(), for a decoder that reproduces a karaoke stream as `karaoke`
 * asks: iclforge::ac3::DecoderConfig::output's karaoke fields. Frames that are not karaoke go
 * through exactly as they do from iclforge_decoder_create()'s decoder, and so does everything
 * about a karaoke stream when the reproduction is ICLFORGE_KARAOKE_OFF.
 *
 * A reproduced frame has FEWER channels than it codes: 3 (L, C, R) or 4 (with the LFE) in this
 * header's channel order for those modes, where iclforge_decoded_frame_acmod() still says what
 * was coded. iclforge_decoded_frame_output_acmod() and _output_lfe() say what the channels are.
 * The decoder reproduces the 3/0 form only: a stereo or mono reproduction is the §7.8 fold,
 * which this API has no output stage for. E-AC-3 has no karaoke reproduction here
 * (iclforge_eac3_decoder_create() takes none), and neither does AC-4. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_decoder_create_with_karaoke(
    const iclforge_decoder_config_t* config, const iclforge_karaoke_config_t* karaoke,
    iclforge_decoder_t** out_decoder);

/* The frame's bsmod (A/52 Table 5.7): 7 with an acmod above 1/0 is karaoke. */
ICLFORGE_C_EXPORT int iclforge_decoded_frame_bsmod(const iclforge_decoded_frame_t* frame);

/* The frame's informational fields; bsmod above is among them. A field the frame did not
 * carry has its default. Leaves *out_info untouched when either pointer is NULL. */
ICLFORGE_C_EXPORT void iclforge_decoded_frame_info(const iclforge_decoded_frame_t* frame,
                                                  iclforge_bsi_info_t* out_info);
/* Annex D's fields. Returns 1 and fills *out_alternate_bsi for a frame with bsid 6; returns
 * 0 and leaves it untouched for any other. */
ICLFORGE_C_EXPORT int iclforge_decoded_frame_alternate_bsi(
    const iclforge_decoded_frame_t* frame, iclforge_alternate_bsi_t* out_alternate_bsi);

/* Whether the frame is Annex C's karaoke main service (iclforge::ac3::meta::is_karaoke): bsmod 7
 * with an acmod above 1/0. Independent of how the decoder was created. */
ICLFORGE_C_EXPORT int iclforge_decoded_frame_is_karaoke(const iclforge_decoded_frame_t* frame);

/* The layout the frame's channels are in once the decoder has reproduced it: its coded
 * acmod() and lfe() for everything the decoder left alone, ICLFORGE_ACMOD_3_0 (L, C, R, then
 * the LFE when the stream has one) for a karaoke frame it reproduced. The channel count an
 * accessor above reports, and that decode_frame_into() wrote, is this layout's. */
ICLFORGE_C_EXPORT iclforge_acmod_t iclforge_decoded_frame_output_acmod(
    const iclforge_decoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_decoded_frame_output_lfe(const iclforge_decoded_frame_t* frame);

/* Whether the decoder replaced the coded layout with a karaoke reproduction for this frame. */
ICLFORGE_C_EXPORT int iclforge_decoded_frame_karaoke_reproduced(
    const iclforge_decoded_frame_t* frame);

/* --------------------------------------------------------------------- *
 * E-AC-3 encoder (iclforge::ac3::eac3::FrameEncoder / AccessUnitEncoder)
 * --------------------------------------------------------------------- */

/* Mirrors iclforge::ac3::eac3::StreamType (Table E1.2, §E2.3.1.2). CONVERTIBLE is a type 2
 * substream (§E2.3.1.1), one that a converter can turn back into AC-3 without coding it
 * again: it needs iclforge_eac3_frame_config_t's ac3_frmsizecod, and permits none of the
 * tools that AC-3 lacks. The encoder refuses RESERVED. */
typedef enum iclforge_stream_type {
    ICLFORGE_STREAM_TYPE_INDEPENDENT = 0,
    ICLFORGE_STREAM_TYPE_DEPENDENT = 1,
    ICLFORGE_STREAM_TYPE_CONVERTIBLE = 2,
    ICLFORGE_STREAM_TYPE_RESERVED = 3
} iclforge_stream_type_t;

typedef struct iclforge_eac3_encoder iclforge_eac3_encoder_t;
typedef struct iclforge_eac3_access_unit_encoder iclforge_eac3_access_unit_encoder_t;

/* A rate that follows the content (iclforge::ac3::eac3::VbrConfig). Either `quality`
 * holds, or, with has_abr, the average rate does and `quality` is not read. */
typedef struct iclforge_eac3_vbr_config {
    /* 0..1, default 0.5: a position in this encoder's own range of SNR offsets, not a
     * perceptual scale. The cost in bits rises steeply near the top: set max_kbps with a
     * high quality, or a frame that needs more bits than a syncframe holds fails with
     * ICLFORGE_ERROR_ENCODE_INVALID_BITRATE. */
    double quality;
    int has_min_kbps;
    uint32_t min_kbps;
    int has_max_kbps;
    uint32_t max_kbps;
    /* The rate that the automatic choice of the coding tools' ranges assumes; unset takes
     * abr_target_kbps, then max_kbps, then the library's own default. */
    int has_nominal_kbps;
    uint32_t nominal_kbps;
    int has_abr;
    uint32_t abr_target_kbps;   /* default 192 */
    uint32_t abr_window_frames; /* default 32: the frames that share one budget; 1 is CBR */
} iclforge_eac3_vbr_config_t;

/* Mirrors iclforge::ac3::eac3::FrameConfig. `has_*` flags stand in for
 * std::optional<T>, same convention as iclforge_encoder_config_t. Three fields are not
 * here: last_dependent, which the access-unit encoder sets; the object count, which
 * iclforge_atmos_encoder_t sets; and the syntax trace. Call
 * iclforge_eac3_frame_config_init() first so every field this struct doesn't set
 * explicitly carries the same default FrameConfig{} does. */
typedef struct iclforge_eac3_frame_config {
    iclforge_sample_rate_t sample_rate; /* includes the 3 fscod2 reduced rates */
    uint32_t bitrate_kbps;
    int dialnorm; /* 1..31, §5.4.2.8 */
    iclforge_acmod_t acmod;
    int lfe;

    /* --- Annex E coding tools ------------------------------------------- */
    /* Hands the whole tool set (coupling/spx/aht below) to the encoder,
     * chosen from the per-channel rate and the frame's own content instead of
     * the flags below - it overrides them rather than combining with them
     * (see docs/library/encoding-eac3.md's "How auto chooses"). cplbegf/
     * spxbegf/gaqmod still steer the geometry of whatever it turns on. */
    int auto_tools;
    int coupling; /* §E3.3 */
    int cplbegf;  /* -1 = auto */
    int enhanced; /* §E3.5 enhanced coupling; only meaningful with coupling */
    int spx;      /* §E3.6 spectral extension */
    int spxbegf;  /* -1 = auto */
    int spx_atten;
    int spxattencod;        /* -1 = auto */
    int aht;                /* §E3.4 adaptive hybrid transform */
    int gaqmod;              /* -1 = auto, 0..3 otherwise */
    int transient_prenoise; /* §3.7; the only tool that adds decoder hold-back */
    int fast_mdct;

    /* --- substream identity (Table E1.2) -------------------------------- *
     * Meaningful when building a multi-substream access unit by hand out of
     * several iclforge_eac3_encoder_t instances.
     * iclforge_eac3_access_unit_encoder_t assigns these itself the way
     * iclforge::ac3::eac3::AccessUnitEncoder does, and does not read them from the
     * configs passed to it (see iclforge::ac3::eac3::AccessUnitConfig's own comment) -
     * only chanmap/has_chanmap on a dependent matters there. */
    iclforge_stream_type_t strmtyp;
    int substreamid;
    int has_chanmap; /* dependent substreams only */
    uint16_t chanmap; /* Table E2.5 bitmask; ICLFORGE_CHANMAP_* below name a few */
    int has_ac3_frmsizecod; /* with ICLFORGE_STREAM_TYPE_CONVERTIBLE, and only with it */
    int ac3_frmsizecod;     /* 0..37: the size code of the AC-3 frame it came from */

    /* --- frame length and rate ------------------------------------------ */
    /* Table E2.4: 0, 1, 2 and 3 are 1, 2, 3 and 6 blocks of 256 samples. Default 3, and
     * always 3 at the three reduced sample rates. Every substream of an access unit
     * has the same one. Ask samples_per_frame() below for the result. */
    int numblkscod;
    int has_vbr; /* bitrate_kbps is not read when set */
    iclforge_eac3_vbr_config_t vbr;

    /* --- bit allocation -------------------------------------------------- */
    int chbwcod;          /* 0..60, or -1 for auto-from-bitrate */
    int fgaincod;         /* 0..7, or -1 for auto-from-bitrate */
    int dither;           /* default 1 */
    int delta_allocation; /* default 1 */
    iclforge_encoder_search_t search;

    /* --- loudness and range control --------------------------------------- *
     * As in iclforge_encoder_config_t. A dependent substream has no heavy compression
     * of its own: the access-unit encoder takes the independent substream's. */
    int has_dialnorm2; /* dual mono only, which needs it */
    int dialnorm2;
    int has_drc;
    iclforge_drc_profile_t drc_profile;
    int has_heavy;
    iclforge_heavy_config_t heavy;
    int has_drc2;
    iclforge_drc_profile_t drc2_profile;
    int has_heavy2;
    iclforge_heavy_config_t heavy2;

    /* --- service metadata -------------------------------------------------- *
     * Table E1.2's two groups; NULL sends neither. Read only while _create() runs. */
    const iclforge_mix_metadata_t* mixing;
    const iclforge_bsi_info_t* info;

    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_eac3_frame_config_t;

ICLFORGE_C_EXPORT void iclforge_eac3_frame_config_init(iclforge_eac3_frame_config_t* config);

/* A few of Table E2.5's chanmap combinations, matching
 * iclforge::ac3::eac3::chanmap::k71Rear/k512Height/kTopQuad - what a dependent
 * substream needs to widen a 5.1 bed. See docs/library/encoding-eac3.md's
 * "Wide layouts" table. */
#define ICLFORGE_CHANMAP_71_REAR 0x1A00u    /* Ls, Rs, Lrs, Rrs -> 7.1 */
#define ICLFORGE_CHANMAP_512_HEIGHT 0x0010u /* Vhl, Vhr -> 5.1.2 */
/* Vhl, Vhr, Lts, Rts -> 5.1.4 (or 7.1.4 with 71_REAR in a second dependent) */
#define ICLFORGE_CHANMAP_TOP_QUAD 0x0014u

/* Mirrors iclforge::ac3::eac3::FrameMetadata - the §7.7 words for one frame, shared
 * across every substream of one programme by
 * iclforge_eac3_access_unit_encoder_encode() so they never disagree (see
 * iclforge::ac3::eac3::FrameEncoder's own comment on why "measured per substream" and
 * "shared across substreams" give different answers). */
typedef struct iclforge_eac3_frame_metadata {
    uint8_t dynrng[ICLFORGE_BLOCKS_PER_FRAME];
    int has_compr;
    uint8_t compr;
    /* Ch2's own words, meaningful only when acmod is ICLFORGE_ACMOD_DUAL_MONO. */
    uint8_t dynrng2[ICLFORGE_BLOCKS_PER_FRAME];
    int has_compr2;
    uint8_t compr2;
} iclforge_eac3_frame_metadata_t;

/* All-zero dynrng (§7.7.1's "no change"), no compr - same defaults an
 * all-zero-initialized struct would already have, provided for symmetry with
 * every other _init() function here. */
ICLFORGE_C_EXPORT void iclforge_eac3_frame_metadata_init(iclforge_eac3_frame_metadata_t* metadata);

/* Fails with ICLFORGE_ERROR_INVALID_ARGUMENT as iclforge_encoder_create() does, and for a
 * vbr.quality outside 0..1. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_encoder_create(
    const iclforge_eac3_frame_config_t* config, iclforge_eac3_encoder_t** out_encoder);
ICLFORGE_C_EXPORT void iclforge_eac3_encoder_destroy(iclforge_eac3_encoder_t* encoder);

/* Full-bandwidth channels (per config.acmod) plus, when config.lfe is set,
 * the LFE channel last - the same count encode_frame() below expects. */
ICLFORGE_C_EXPORT size_t
iclforge_eac3_encoder_channel_count(const iclforge_eac3_encoder_t* encoder);
/* The samples of each channel in one syncframe: 256, 512, 768 or 1536, from the
 * configuration's numblkscod. */
ICLFORGE_C_EXPORT size_t iclforge_eac3_encoder_samples_per_frame(
    const iclforge_eac3_encoder_t* encoder);

ICLFORGE_C_EXPORT void iclforge_eac3_encoder_latency(const iclforge_eac3_encoder_t* encoder,
                                                   iclforge_latency_t* out_latency);
ICLFORGE_C_EXPORT int iclforge_eac3_encoder_latency_samples(const iclforge_eac3_encoder_t* encoder);

/* channels: `channel_count` pointers (must equal
 * iclforge_eac3_encoder_channel_count(encoder)), each to exactly
 * iclforge_eac3_encoder_samples_per_frame(encoder) samples nominally in
 * [-1, 1), in AC-3 channel order (Table 5.8) with LFE last. `metadata`, when
 * non-NULL, supplies the §7.7 words explicitly (iclforge::ac3::eac3::FrameEncoder's
 * second encode_frame() overload) instead of measuring them from `channels`
 * - the access-unit path needs this so every substream of one programme
 * agrees; NULL measures internally, matching a standalone stream. `aux`/
 * `aux_size` carry a caller-built EMDF container (iclforge::objects::emdf::build_container)
 * in the frame's aux data, or NULL/0 for none - at most 511 bytes (it rides
 * block 0's skip field, whose skipl is 9 bits); a larger payload fails with
 * ICLFORGE_ERROR_ENCODE_INVALID_OBJECT_AUDIO. On success, *out_frame
 * receives one complete syncframe; the caller must destroy it. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_encoder_encode_frame(
    iclforge_eac3_encoder_t* encoder, const float* const* channels, size_t channel_count,
    size_t samples_per_channel, const iclforge_eac3_frame_metadata_t* metadata,
    const uint8_t* aux, size_t aux_size, iclforge_bytes_t** out_frame);

/* --- wide layouts: iclforge::ac3::eac3::AccessUnitEncoder ------------------------- */

/* An access unit's bytes plus per-substream boundaries - mirrors
 * iclforge::ac3::eac3::AccessUnit. Unlike iclforge_atmos_encoder_encode_frame() (which
 * always produces exactly one substream and so returns a plain
 * iclforge_bytes_t), a general access-unit encoder can produce several, and a
 * caller re-deriving crc2 or demuxing substreams individually needs to know
 * where each one starts. */
typedef struct iclforge_eac3_access_unit iclforge_eac3_access_unit_t;

ICLFORGE_C_EXPORT const uint8_t* iclforge_eac3_access_unit_data(
    const iclforge_eac3_access_unit_t* unit);
ICLFORGE_C_EXPORT size_t iclforge_eac3_access_unit_size(const iclforge_eac3_access_unit_t* unit);
ICLFORGE_C_EXPORT size_t iclforge_eac3_access_unit_substream_count(
    const iclforge_eac3_access_unit_t* unit);
/* Byte length of substream `index` (independent first); sums to
 * iclforge_eac3_access_unit_size(). */
ICLFORGE_C_EXPORT uint32_t iclforge_eac3_access_unit_substream_bytes(
    const iclforge_eac3_access_unit_t* unit, size_t index);
ICLFORGE_C_EXPORT void iclforge_eac3_access_unit_destroy(iclforge_eac3_access_unit_t* unit);

/* `independent` is the bed's config; `dependents`/`dependent_count` are the
 * substreams that widen it (at most 8 - a larger count fails with
 * ICLFORGE_ERROR_INVALID_ARGUMENT), in transmission order - see
 * iclforge::ac3::eac3::AccessUnitConfig. Every substream must agree on sample_rate;
 * numblkscod must also be the same in each. This call assigns every substreamid and each
 * dependent's strmtyp, drc and heavy; `independent` keeps its strmtyp, INDEPENDENT or
 * CONVERTIBLE (which permits no dependents). A dependent's own part is its rate, layout,
 * tools and chanmap (Table E2.5; ICLFORGE_CHANMAP_* above name a few combinations).
 * Fails with ICLFORGE_ERROR_INVALID_ARGUMENT for the values
 * iclforge_eac3_encoder_create() refuses; encode() reports a combination that is wrong. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_access_unit_encoder_create(
    const iclforge_eac3_frame_config_t* independent, const iclforge_eac3_frame_config_t* dependents,
    size_t dependent_count, iclforge_eac3_access_unit_encoder_t** out_encoder);
ICLFORGE_C_EXPORT void iclforge_eac3_access_unit_encoder_destroy(
    iclforge_eac3_access_unit_encoder_t* encoder);

/* Summed across every substream - the span count encode() below expects. */
ICLFORGE_C_EXPORT size_t iclforge_eac3_access_unit_encoder_channel_count(
    const iclforge_eac3_access_unit_encoder_t* encoder);

/* The samples of each channel in one access unit, from the independent substream's
 * numblkscod: what encode() below expects. */
ICLFORGE_C_EXPORT size_t iclforge_eac3_access_unit_encoder_samples_per_frame(
    const iclforge_eac3_access_unit_encoder_t* encoder);

ICLFORGE_C_EXPORT void iclforge_eac3_access_unit_encoder_latency(
    const iclforge_eac3_access_unit_encoder_t* encoder, iclforge_latency_t* out_latency);
ICLFORGE_C_EXPORT int iclforge_eac3_access_unit_encoder_latency_samples(
    const iclforge_eac3_access_unit_encoder_t* encoder);

/* channels: every channel of the access unit grouped by substream in
 * transmission order - the independent's first (AC-3 order, LFE last), then
 * each dependent's in the order its chanmap names them - channel_count()
 * spans total, each samples_per_frame() samples. NULL is accepted when
 * channel_count is 0, which happens when `independent`/`dependents` described
 * a config iclforge::ac3::eac3::AccessUnitEncoder's constructor could not build any
 * substreams from (see iclforge_eac3_access_unit_encoder_create()'s own
 * comment) - calling this then reports the real reason as a status code
 * rather than silently producing nothing. `aux`/`aux_size`: see
 * iclforge_eac3_encoder_encode_frame(). On success, *out_unit receives the
 * whole access unit; the caller must destroy it. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_access_unit_encoder_encode(
    iclforge_eac3_access_unit_encoder_t* encoder, const float* const* channels,
    size_t channel_count, size_t samples_per_channel, const uint8_t* aux, size_t aux_size,
    iclforge_eac3_access_unit_t** out_unit);

/* --------------------------------------------------------------------- *
 * E-AC-3 / Atmos decode (iclforge::ac3::Eac3Decoder)
 * --------------------------------------------------------------------- */

typedef struct iclforge_eac3_decoder iclforge_eac3_decoder_t;

/* Table E2.5 caps one rendered programme (bed plus every dependent) at 16
 * channels (§E3.8.2) - the span count
 * iclforge_eac3_decoder_decode_access_unit_into() always requires, for the
 * same "not known until parsed" reason as ICLFORGE_DECODER_MAX_CHANNELS. */
#define ICLFORGE_EAC3_DECODER_MAX_CHANNELS 16

ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_decoder_create(
    const iclforge_decoder_config_t* config, iclforge_eac3_decoder_t** out_decoder);
ICLFORGE_C_EXPORT void iclforge_eac3_decoder_destroy(iclforge_eac3_decoder_t* decoder);

/* The delay THIS decoder adds, same contract as
 * iclforge_decoder_latency_samples(). 0 until some substream's frame sets
 * transproce, ICLFORGE_SAMPLES_PER_FRAME from then on — §3.7's hold-back is a
 * property of the stream, not of the decoder, and once engaged it stays
 * engaged. A caller sizing buffers BEFORE the stream starts should ask the
 * encoder instead; this reports what has actually happened so far. */
ICLFORGE_C_EXPORT int iclforge_eac3_decoder_latency_samples(
    const iclforge_eac3_decoder_t* decoder);

typedef struct iclforge_decoded_substream iclforge_decoded_substream_t;
typedef struct iclforge_decoded_access_unit iclforge_decoded_access_unit_t;

/* Same std::nullopt-via-out-parameter convention as the C++ API: a return of
 * ICLFORGE_OK with *out_substream left NULL means this frame's PCM is being
 * held back pending transient pre-noise processing (§3.7) — not an error.
 * Call iclforge_eac3_decoder_flush() at end of stream to collect it. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_decoder_decode_substream(
    iclforge_eac3_decoder_t* decoder, const uint8_t* frame, size_t frame_size,
    iclforge_decoded_substream_t** out_substream);

/* Same held-back convention as decode_substream, for the same reason (see
 * iclforge::ac3::Eac3Decoder::decode_access_unit's own comment). `unit` must be
 * delimited exactly as iclforge_split_access_units() would delimit it. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_decoder_decode_access_unit(
    iclforge_eac3_decoder_t* decoder, const uint8_t* unit, size_t unit_size,
    iclforge_decoded_access_unit_t** out_unit);

/* As iclforge_eac3_decoder_decode_access_unit, but the rendered programme's
 * PCM lands in caller-owned planar storage - the C mirror of
 * Eac3Decoder::decode_access_unit_into(). channels: exactly
 * ICLFORGE_EAC3_DECODER_MAX_CHANNELS pointers, each exactly
 * ICLFORGE_SAMPLES_PER_FRAME samples, written in the rendered layout's own
 * slot order (coded order for dual mono); a trailing span this programme
 * does not render is left untouched. Same held-back convention as the value
 * form: ICLFORGE_OK with *out_unit left NULL means the §3.7 hold-back - and
 * the spans are left untouched for that call too, not partially written,
 * because a held-back frame's PCM is buffered internally either way and
 * only copied out (to the caller's spans this time) at the call that
 * releases it. iclforge_eac3_decoder_flush() is still the release path at
 * end of stream and still returns library-owned data even for a decoder
 * driven entirely through this form - there is no flush_into, since flush's
 * own per-substream results were never assembled into one programme to
 * begin with (see its own comment). On an error return the spans' contents
 * are unspecified. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_decoder_decode_access_unit_into(
    iclforge_eac3_decoder_t* decoder, const uint8_t* unit, size_t unit_size,
    float* const* channels, size_t channel_count, size_t samples_per_channel,
    iclforge_decoded_access_unit_t** out_unit);

/* Releases whichever frames transient pre-noise processing is still holding
 * back. *out_substreams receives a library-owned array of *out_count owned
 * handles; *out_count is 0 (and *out_substreams NULL) for a stream that never
 * used the tool. Release it with
 * iclforge_decoded_substream_array_destroy(*out_substreams, *out_count), which
 * destroys every element AND the array - do not also destroy the elements
 * individually. array_destroy destroys only the non-NULL elements in
 * [0, count) and always frees the array itself, so a caller that keeps a
 * handle beyond the array's lifetime (and later destroys it itself with
 * iclforge_decoded_substream_destroy()) either sets its slot to NULL first or,
 * having taken every handle, passes a count of 0 to free just the array.
 * A NULL array is a no-op. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_eac3_decoder_flush(
    iclforge_eac3_decoder_t* decoder, iclforge_decoded_substream_t*** out_substreams,
    size_t* out_count);
ICLFORGE_C_EXPORT void iclforge_decoded_substream_array_destroy(
    iclforge_decoded_substream_t** substreams, size_t count);

/* --- iclforge::ac3::DecodedSubstream accessors ------------------------------------ */

ICLFORGE_C_EXPORT int iclforge_decoded_substream_is_independent(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_id(const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT iclforge_sample_rate_t iclforge_decoded_substream_sample_rate(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT iclforge_acmod_t iclforge_decoded_substream_acmod(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_lfe(const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_dialnorm(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_has_compr(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_substream_compr(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_substream_dynrng(
    const iclforge_decoded_substream_t* substream, int block_index);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_has_dialnorm2(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_dialnorm2(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_has_compr2(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_substream_compr2(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_substream_dynrng2(
    const iclforge_decoded_substream_t* substream, int block_index);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_numblkscod(
    const iclforge_decoded_substream_t* substream);
/* The substream's mixing (mixmdate) and informational (infomdate) metadata. Each returns
 * 1 and fills the structure when the stream carries the group, and otherwise returns 0 and
 * leaves it untouched. */
ICLFORGE_C_EXPORT int iclforge_decoded_substream_mixing(
    const iclforge_decoded_substream_t* substream, iclforge_mix_metadata_t* out_mixing);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_info(
    const iclforge_decoded_substream_t* substream, iclforge_bsi_info_t* out_info);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_has_chanmap(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT uint16_t iclforge_decoded_substream_chanmap(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_last_dependent(
    const iclforge_decoded_substream_t* substream);
/* Table E2.5 location map this substream's channels occupy — chanmap() when
 * present, the acmod/lfe-derived map otherwise. */
ICLFORGE_C_EXPORT uint16_t iclforge_decoded_substream_location_map(
    const iclforge_decoded_substream_t* substream);

ICLFORGE_C_EXPORT size_t iclforge_decoded_substream_channel_count(
    const iclforge_decoded_substream_t* substream);
/* ICLFORGE_SAMPLES_PER_FRAME, or less for a stream of short syncframes (numblkscod below 3).
 * 0 for NULL. */
ICLFORGE_C_EXPORT size_t iclforge_decoded_substream_samples_per_channel(
    const iclforge_decoded_substream_t* substream);
/* channel_index in [0, channel_count()). The returned pointer is valid until `substream` is
 * destroyed, same convention as iclforge_decoded_frame_channel_samples() above. */
ICLFORGE_C_EXPORT const float* iclforge_decoded_substream_channel_samples(
    const iclforge_decoded_substream_t* substream, size_t channel_index);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_block_switched(
    const iclforge_decoded_substream_t* substream, size_t channel_index, int block_index);

/* --- object audio: OAMD (iclforge::objects::oba::DecodedProgram) + JOC reconstruction -- */

ICLFORGE_C_EXPORT int iclforge_decoded_substream_has_object_metadata(
    const iclforge_decoded_substream_t* substream);
/* Below are only meaningful when has_object_metadata() is non-zero. */
ICLFORGE_C_EXPORT int iclforge_decoded_substream_program_dynamic_only(
    const iclforge_decoded_substream_t* substream);
/* b_lfe_present — dynamic_only programmes only; see program_bed() for the
 * bed-instance branch's own LFE flag (bit ICLFORGE_BED_LFE). */
ICLFORGE_C_EXPORT int iclforge_decoded_substream_program_lfe(
    const iclforge_decoded_substream_t* substream);
/* Table 12 bed-instance channel assignment bitmask (0 when dynamic_only). */
ICLFORGE_C_EXPORT uint16_t iclforge_decoded_substream_program_bed(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT int iclforge_decoded_substream_program_dynamic_object_count(
    const iclforge_decoded_substream_t* substream);
/* object_index in [0, program_dynamic_object_count()). Position is §4.2.1's
 * room-anchored, left-handed, normalized-to-the-room-cuboid system: x in
 * [0, 1] left to right, y in [0, 1] front to back, z in [-1, 1] floor to
 * ceiling. gain_db is §5.6.1.4's object gain. */
ICLFORGE_C_EXPORT void iclforge_decoded_substream_dynamic_object(
    const iclforge_decoded_substream_t* substream, int object_index, double* out_x, double* out_y,
    double* out_z, double* out_gain_db);

/* JOC's reconstructed per-object audio, parallel to the dynamic objects
 * above (same index = same object) — 0 when no JOC payload rode alongside
 * the OAMD one. Each waveform is samples_per_channel() samples long, and the returned pointer is
 * valid until `substream` is destroyed, same convention as
 * iclforge_decoded_frame_channel_samples() above. */
ICLFORGE_C_EXPORT size_t iclforge_decoded_substream_object_audio_count(
    const iclforge_decoded_substream_t* substream);
ICLFORGE_C_EXPORT const float* iclforge_decoded_substream_object_audio(
    const iclforge_decoded_substream_t* substream, size_t object_index);

ICLFORGE_C_EXPORT void iclforge_decoded_substream_destroy(iclforge_decoded_substream_t* substream);

/* --- Table 12 bed-instance channel assignment bits (program_bed()) ------ */
#define ICLFORGE_BED_LR (1u << 9)
#define ICLFORGE_BED_C (1u << 8)
#define ICLFORGE_BED_LFE (1u << 7)
#define ICLFORGE_BED_LS_RS (1u << 6)
#define ICLFORGE_BED_LB_RB (1u << 5)
#define ICLFORGE_BED_TFL_TFR (1u << 4)
#define ICLFORGE_BED_TSL_TSR (1u << 3)
#define ICLFORGE_BED_TBL_TBR (1u << 2)
#define ICLFORGE_BED_LW_RW (1u << 1)
#define ICLFORGE_BED_LFE2 (1u << 0)

/* --- iclforge::ac3::eac3::Location (Table E2.5), used by location_map()/layout ---- */
typedef enum iclforge_location {
    ICLFORGE_LOCATION_L = 0,
    ICLFORGE_LOCATION_C = 1,
    ICLFORGE_LOCATION_R = 2,
    ICLFORGE_LOCATION_LS = 3,
    ICLFORGE_LOCATION_RS = 4,
    ICLFORGE_LOCATION_LC = 5,
    ICLFORGE_LOCATION_RC = 6,
    ICLFORGE_LOCATION_LRS = 7,
    ICLFORGE_LOCATION_RRS = 8,
    ICLFORGE_LOCATION_CS = 9,
    ICLFORGE_LOCATION_TS = 10,
    ICLFORGE_LOCATION_LSD = 11,
    ICLFORGE_LOCATION_RSD = 12,
    ICLFORGE_LOCATION_LW = 13,
    ICLFORGE_LOCATION_RW = 14,
    ICLFORGE_LOCATION_VHL = 15,
    ICLFORGE_LOCATION_VHR = 16,
    ICLFORGE_LOCATION_VHC = 17,
    ICLFORGE_LOCATION_LTS = 18,
    ICLFORGE_LOCATION_RTS = 19,
    ICLFORGE_LOCATION_LFE2 = 20,
    ICLFORGE_LOCATION_LFE = 21
} iclforge_location_t;

/* --- iclforge::ac3::DecodedAccessUnit accessors ----------------------------------- */

/* Same held-back-frame convention as decode_substream/decode_access_unit
 * above; see iclforge::ac3::Eac3Decoder::decode_access_unit's own comment. */
ICLFORGE_C_EXPORT iclforge_sample_rate_t iclforge_decoded_access_unit_sample_rate(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT iclforge_acmod_t iclforge_decoded_access_unit_acmod(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_dialnorm(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_has_compr(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_access_unit_compr(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT uint8_t iclforge_decoded_access_unit_dynrng(
    const iclforge_decoded_access_unit_t* unit, int block_index);
/* Ch2's own word — meaningful only when acmod() == ICLFORGE_ACMOD_DUAL_MONO;
 * see iclforge_decoded_frame_has_dialnorm2()'s own comment. */
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_has_dialnorm2(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_dialnorm2(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_numblkscod(
    const iclforge_decoded_access_unit_t* unit);
/* The independent substream's mixing (mixmdate) and informational (infomdate) metadata. Each returns
 * 1 and fills the structure when the stream carries the group, and otherwise returns 0 and
 * leaves it untouched. */
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_mixing(
    const iclforge_decoded_access_unit_t* unit, iclforge_mix_metadata_t* out_mixing);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_info(
    const iclforge_decoded_access_unit_t* unit, iclforge_bsi_info_t* out_info);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_substream_count(
    const iclforge_decoded_access_unit_t* unit);

/* The rendered programme, laid out in Table E2.5 location order — parallel
 * to layout() below, except for dual mono (see layout_count()'s own
 * comment). */
ICLFORGE_C_EXPORT size_t iclforge_decoded_access_unit_channel_count(
    const iclforge_decoded_access_unit_t* unit);
/* As iclforge_decoded_substream_samples_per_channel(). */
ICLFORGE_C_EXPORT size_t iclforge_decoded_access_unit_samples_per_channel(
    const iclforge_decoded_access_unit_t* unit);
/* channel_index in [0, channel_count()). The returned pointer is valid until `unit` is
 * destroyed, same convention as iclforge_decoded_frame_channel_samples() above. */
ICLFORGE_C_EXPORT const float* iclforge_decoded_access_unit_channel_samples(
    const iclforge_decoded_access_unit_t* unit, size_t channel_index);

/* 0 for dual mono (acmod == ICLFORGE_ACMOD_DUAL_MONO): 1+1 has no Table
 * E2.5 layout, its two channels are unrelated programmes — see
 * iclforge::ac3::DecodedAccessUnit::layout's own comment. Otherwise equal to
 * channel_count() above. */
ICLFORGE_C_EXPORT size_t iclforge_decoded_access_unit_layout_count(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT iclforge_location_t iclforge_decoded_access_unit_layout_location(
    const iclforge_decoded_access_unit_t* unit, size_t index);

ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_has_object_metadata(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_program_dynamic_only(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_program_lfe(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT uint16_t iclforge_decoded_access_unit_program_bed(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT int iclforge_decoded_access_unit_program_dynamic_object_count(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT void iclforge_decoded_access_unit_dynamic_object(
    const iclforge_decoded_access_unit_t* unit, int object_index, double* out_x, double* out_y,
    double* out_z, double* out_gain_db);
/* The returned pointer is valid until `unit` is destroyed, same convention as
 * iclforge_decoded_frame_channel_samples() above. */
ICLFORGE_C_EXPORT size_t iclforge_decoded_access_unit_object_audio_count(
    const iclforge_decoded_access_unit_t* unit);
ICLFORGE_C_EXPORT const float* iclforge_decoded_access_unit_object_audio(
    const iclforge_decoded_access_unit_t* unit, size_t object_index);

ICLFORGE_C_EXPORT void iclforge_decoded_access_unit_destroy(iclforge_decoded_access_unit_t* unit);

/* --------------------------------------------------------------------- *
 * Stream framing helpers (iclforge::ac3::split_frames / split_access_units / stream_bsid)
 * --------------------------------------------------------------------- */

/* A library-owned array of (offset, length) spans into the SAME buffer the
 * caller passed to iclforge_split_frames()/iclforge_split_access_units() —
 * the caller must keep that buffer alive and unmodified for as long as this
 * result is in use. */
typedef struct iclforge_span {
    size_t offset;
    size_t length;
} iclforge_span_t;

typedef struct iclforge_spans iclforge_spans_t;

ICLFORGE_C_EXPORT size_t iclforge_spans_count(const iclforge_spans_t* spans);
ICLFORGE_C_EXPORT iclforge_span_t iclforge_spans_get(const iclforge_spans_t* spans, size_t index);
ICLFORGE_C_EXPORT void iclforge_spans_destroy(iclforge_spans_t* spans);

/* Splits a raw elementary stream into syncframes by sync word and declared
 * size. Handles both AC-3 and E-AC-3. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_split_frames(const uint8_t* stream, size_t stream_size,
                                                       iclforge_spans_t** out_spans);
/* Groups those syncframes into access units — a new one begins at each
 * independent substream. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_split_access_units(const uint8_t* stream,
                                                             size_t stream_size,
                                                             iclforge_spans_t** out_spans);
/* bsid at bit 40, without committing to either generation. Fails only if
 * `frame` is too short to hold a header. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_stream_bsid(const uint8_t* frame, size_t frame_size,
                                                      int* out_bsid);

/* --------------------------------------------------------------------- *
 * Stream scan (iclforge::ac3::io::scan / iclforge::ac3::io::ScannedStream)
 * --------------------------------------------------------------------- */

/* split_frames()/split_access_units()/stream_bsid() above only delimit a
 * stream; iclforge_scan() actually reads what it contains - sample rate,
 * layout, every programme it carries, the Annex G/DVB service fields a
 * muxer's descriptors want - without decoding any audio. Mirrors
 * iclforge::ac3::io::scan()/ScannedStream. */

/* Mirrors iclforge::ac3::io::StreamKind. */
typedef enum iclforge_stream_kind {
    ICLFORGE_STREAM_KIND_AC3 = 0,   /* bsid <= 10 */
    ICLFORGE_STREAM_KIND_EAC3 = 1,  /* bsid 16 (Annex E) */
    /* §E2.3.1.2 legacy-core delivery: an AC-3 syncframe carrying the 5.1 bed,
     * immediately followed by one or more Annex E dependent substreams that
     * extend it - see iclforge::ac3::io::StreamKind's own comment on why this is its
     * own kind rather than folded into either of the two above. */
    ICLFORGE_STREAM_KIND_AC3_CORE_EAC3_EXTENSION = 2
} iclforge_stream_kind_t;

typedef struct iclforge_scanned_stream iclforge_scanned_stream_t;

/* On success, *out_stream receives the scan result; the caller must destroy
 * it. `stream`'s bytes must stay valid and unmodified for as long as any
 * access-unit span this result reports is still in use - same convention as
 * iclforge_split_frames()/iclforge_split_access_units(). */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_scan(const uint8_t* stream, size_t stream_size,
                                               iclforge_scanned_stream_t** out_stream);

ICLFORGE_C_EXPORT iclforge_stream_kind_t iclforge_scanned_stream_kind(
    const iclforge_scanned_stream_t* stream);
ICLFORGE_C_EXPORT iclforge_sample_rate_t iclforge_scanned_stream_sample_rate(
    const iclforge_scanned_stream_t* stream);
/* Of the first (or only) substream - see iclforge_scanned_stream_channels()
 * for what the stream as a whole RENDERS. */
ICLFORGE_C_EXPORT iclforge_acmod_t iclforge_scanned_stream_acmod(
    const iclforge_scanned_stream_t* stream);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_lfe(const iclforge_scanned_stream_t* stream);
/* Channels the stream RENDERS - for E-AC-3 this folds in every dependent
 * substream's chanmap, so it is not the bed's own channel count. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_channels(const iclforge_scanned_stream_t* stream);

/* The FIRST programme's access units only (offset/length into the `stream`
 * buffer passed to iclforge_scan()) - see ScannedStream::access_units's own
 * comment on why a second programme's units are not appended here. Use the
 * programme accessors below to reach any others. */
ICLFORGE_C_EXPORT size_t iclforge_scanned_stream_access_unit_count(
    const iclforge_scanned_stream_t* stream);
ICLFORGE_C_EXPORT iclforge_span_t iclforge_scanned_stream_access_unit(
    const iclforge_scanned_stream_t* stream, size_t index);
/* Samples access unit `index` codes - parallel to the count above. Always
 * ICLFORGE_SAMPLES_PER_FRAME for AC-3; an E-AC-3 independent substream's own
 * numblkscod (§E2.3.1.4) lets this be 256, 512, 768 or 1536, and a stream may
 * mix lengths. */
ICLFORGE_C_EXPORT uint32_t iclforge_scanned_stream_access_unit_samples(
    const iclforge_scanned_stream_t* stream, size_t index);
/* Substreams in the first access unit; always 1 for AC-3. */
ICLFORGE_C_EXPORT size_t iclforge_scanned_stream_substreams_per_unit(
    const iclforge_scanned_stream_t* stream);

/* --- raw syntax fields (iclforge::ac3::io::dec3.hpp's codec-config boxes / MPEG-TS
 * descriptors want these straight off the bitstream) --------------------- */

ICLFORGE_C_EXPORT int iclforge_scanned_stream_bsid(const iclforge_scanned_stream_t* stream);
/* 0 when the stream never carried bsmod - see bsmod_present() below, which
 * is what distinguishes "the stream said complete main" from "never said". */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_bsmod(const iclforge_scanned_stream_t* stream);
/* AC-3 only (a kAc3CoreEac3Extension stream's core included): Table 5.18's
 * index into kBitratesKbps. Meaningless for plain E-AC-3, which has no
 * equivalent fixed-table field. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_bit_rate_code(
    const iclforge_scanned_stream_t* stream);
/* TS 103 420 §8.3.2.2's complexity_index_type_a - the Atmos/JOC marker
 * readable without decoding the EMDF container itself. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_has_oba_complexity_index(
    const iclforge_scanned_stream_t* stream);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_oba_complexity_index(
    const iclforge_scanned_stream_t* stream);
/* Whether bsmod was actually transmitted - always true for AC-3, only when
 * infomdate was set for E-AC-3. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_bsmod_present(
    const iclforge_scanned_stream_t* stream);
/* §5.4.2.8/§E2.3.2.3 dsurmod: 0 = not indicated, 1 = NOT Dolby Surround
 * encoded, 2 = Dolby Surround encoded. Only transmitted when acmod is 2/0. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_dsurmod(const iclforge_scanned_stream_t* stream);
/* The Annex G §3.5 mixinfoexists conditions for independent substream 0. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_mix_metadata(const iclforge_scanned_stream_t* stream);
/* Bit n set when an independent substream with substreamid n appears
 * ANYWHERE in the stream - an observation over the whole stream, computed
 * independently of how the programme list below groups them. */
ICLFORGE_C_EXPORT uint8_t iclforge_scanned_stream_independent_substreams(
    const iclforge_scanned_stream_t* stream);
/* The FIRST programme's rendered channel LOCATIONS as one Table E2.5
 * custom-channel-map word (bit 0 = Left in the MSB through bit 15 = LFE in
 * the LSB) - see iclforge::ac3::io::ScannedStream::channel_map's own comment. Written
 * for iclforge::ac3::io::dash_channel_configuration()'s DASH @value. */
ICLFORGE_C_EXPORT uint16_t iclforge_scanned_stream_channel_map(
    const iclforge_scanned_stream_t* stream);

/* --- independent substreams 1-3 (index 0-2), for the DVB/ATSC descriptors
 * that name them individually - substream 0 is the stream's main service,
 * already described by acmod/lfe/bsmod/mix_metadata above. `present` false
 * means that substream id was never seen. -------------------------------- */

ICLFORGE_C_EXPORT int iclforge_scanned_stream_associated_substream_present(
    const iclforge_scanned_stream_t* stream, int index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_associated_substream_bsmod(
    const iclforge_scanned_stream_t* stream, int index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_associated_substream_bsmod_present(
    const iclforge_scanned_stream_t* stream, int index);
ICLFORGE_C_EXPORT iclforge_acmod_t iclforge_scanned_stream_associated_substream_acmod(
    const iclforge_scanned_stream_t* stream, int index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_associated_substream_lfe(
    const iclforge_scanned_stream_t* stream, int index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_associated_substream_mix_metadata(
    const iclforge_scanned_stream_t* stream, int index);

/* --- iclforge::ac3::io::ScannedProgramme, by index - ascending substreamid order,
 * never empty on a successful scan. Entry 0 is the same programme every
 * scalar accessor above describes. §E2.3.1.2 allows up to 8 for E-AC-3;
 * always exactly 1 for AC-3 and ICLFORGE_STREAM_KIND_AC3_CORE_EAC3_EXTENSION,
 * neither of which has a second independent substream to number away from. */

ICLFORGE_C_EXPORT size_t iclforge_scanned_stream_programme_count(
    const iclforge_scanned_stream_t* stream);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_programme_substream_id(
    const iclforge_scanned_stream_t* stream, size_t programme_index);
ICLFORGE_C_EXPORT iclforge_acmod_t iclforge_scanned_stream_programme_acmod(
    const iclforge_scanned_stream_t* stream, size_t programme_index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_programme_lfe(const iclforge_scanned_stream_t* stream,
                                                         size_t programme_index);
/* Channels this PROGRAMME renders, folding in every dependent's chanmap. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_programme_channels(
    const iclforge_scanned_stream_t* stream, size_t programme_index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_programme_bsid(
    const iclforge_scanned_stream_t* stream, size_t programme_index);
/* §5.4.2.2's service type - what tells a receiver this programme is a
 * complete main service (0-1) rather than one to be mixed against another
 * (2-7). */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_programme_bsmod(const iclforge_scanned_stream_t* stream,
                                                           size_t programme_index);
ICLFORGE_C_EXPORT size_t iclforge_scanned_stream_programme_substreams_per_unit(
    const iclforge_scanned_stream_t* stream, size_t programme_index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_programme_has_oba_complexity_index(
    const iclforge_scanned_stream_t* stream, size_t programme_index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_programme_oba_complexity_index(
    const iclforge_scanned_stream_t* stream, size_t programme_index);
/* One entry per frame period, offset/length into the `stream` buffer passed
 * to iclforge_scan() - same span convention as
 * iclforge_scanned_stream_access_unit() above. */
ICLFORGE_C_EXPORT size_t iclforge_scanned_stream_programme_access_unit_count(
    const iclforge_scanned_stream_t* stream, size_t programme_index);
ICLFORGE_C_EXPORT iclforge_span_t iclforge_scanned_stream_programme_access_unit(
    const iclforge_scanned_stream_t* stream, size_t programme_index, size_t au_index);

ICLFORGE_C_EXPORT void iclforge_scanned_stream_destroy(iclforge_scanned_stream_t* stream);

/* --- timing (iclforge::ac3::io::access_unit_timing() and neighbours) - over the FIRST
 * programme's access units, same convention as the scalar fields above. --- */

/* Access unit `index`'s absolute position - returns 0 (out-parameters left
 * untouched) when there is no such unit, 1 otherwise. A caller wanting
 * seconds divides start_sample/duration_samples by sample_rate itself (or an
 * arbitrary-timescale tick by multiplying before dividing) - deliberately not
 * wrapped here, unlike AccessUnitTiming's own start_seconds()/
 * start_in_timescale(), since it is one line either caller side and this
 * keeps the entry point count down. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_access_unit_timing(
    const iclforge_scanned_stream_t* stream, size_t index, uint64_t* out_start_sample,
    uint32_t* out_duration_samples, uint32_t* out_sample_rate);
ICLFORGE_C_EXPORT uint64_t iclforge_scanned_stream_duration_samples(
    const iclforge_scanned_stream_t* stream);
ICLFORGE_C_EXPORT double iclforge_scanned_stream_duration_seconds(
    const iclforge_scanned_stream_t* stream);
/* The access unit covering `sample`/`seconds` - i.e. the one to cut at for a
 * given position. Returns 0 (out_index untouched) past the end of the
 * stream, 1 otherwise. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_access_unit_at_sample(
    const iclforge_scanned_stream_t* stream, uint64_t sample, size_t* out_index);
ICLFORGE_C_EXPORT int iclforge_scanned_stream_access_unit_at_seconds(
    const iclforge_scanned_stream_t* stream, double seconds, size_t* out_index);
/* The one length every access unit shares - returns 0 (out_samples
 * untouched) when they differ, 1 otherwise.
 * iclforge::containers::mp4::AudioTrack/iclforge::containers::mpegts::
 * AudioTrack/iclforge::containers::matroska::AudioTrack each need exactly this before a stream can
 * be muxed into a fixed-duration track. */
ICLFORGE_C_EXPORT int iclforge_scanned_stream_uniform_access_unit_samples(
    const iclforge_scanned_stream_t* stream, uint32_t* out_samples);

/* --------------------------------------------------------------------- *
 * Atmos encode (iclforge::ac3::oba::AtmosEncoder)
 * --------------------------------------------------------------------- */

typedef struct iclforge_atmos_encoder iclforge_atmos_encoder_t;

/* Mirrors iclforge::ac3::oba::AtmosConfig. */
typedef struct iclforge_atmos_config {
    iclforge_sample_rate_t sample_rate;
    uint32_t bitrate_kbps; /* default 448 */
    int dialnorm;
    int num_bands_idx; /* index into iclforge::ac3::oba::joc::kNumBands (Table 50), 0..7; default 4
                        */
    int fine_quant;
    int emit_object_metadata; /* default 1 — see AtmosConfig's own comment on turning this off */
    int fast_mdct;
    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_atmos_config_t;

ICLFORGE_C_EXPORT void iclforge_atmos_config_init(iclforge_atmos_config_t* config);

/* One object's placement for one frame — mirrors iclforge::objects::oba::ObjectPlacement.
 * Position is §4.2.1's room-anchored system, same ranges as
 * iclforge_decoded_substream_dynamic_object()'s out_x/out_y/out_z above. */
typedef struct iclforge_object_placement {
    double x, y, z;
    double gain;     /* linear, default 1.0 */
    double lfe_send; /* linear, default 0.0 — the only route an object reaches the LFE */
} iclforge_object_placement_t;

/* Fills `placement` with the same defaults iclforge::objects::oba::ObjectPlacement's own default
 * member initializers give — room-centre position (x 0.5, y 0.5, z 0.0), unity gain, no LFE send —
 * call this before setting only the fields you need, the same convention every
 * iclforge_*_config_init() above follows. Without it, a zero-initialized
 * iclforge_object_placement_t silently encodes gain 0.0 (a muted object) rather than the
 * documented default of unity gain, and a position at the room's front-left-floor corner rather
 * than its centre. */
ICLFORGE_C_EXPORT void iclforge_object_placement_init(iclforge_object_placement_t* placement);

/* Fails with ICLFORGE_ERROR_INVALID_ARGUMENT for a negative object_count or a
 * config.num_bands_idx outside 0..7. An object_count the object container
 * cannot carry is reported by encode_frame() below instead. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_atmos_encoder_create(
    const iclforge_atmos_config_t* config, int object_count,
    iclforge_atmos_encoder_t** out_encoder);
ICLFORGE_C_EXPORT void iclforge_atmos_encoder_destroy(iclforge_atmos_encoder_t* encoder);
ICLFORGE_C_EXPORT int iclforge_atmos_encoder_dynamic_object_count(
    const iclforge_atmos_encoder_t* encoder);

/* The OBJECT path's latency budget — what this encoder is for. Its
 * transform_samples is ICLFORGE_SAMPLES_PER_BLOCK plus the §7.1 QMF
 * filterbank's own delay (576 samples, iclforge::dsp::kQmfDelay): JOC codes a
 * matrix that pulls objects back out of the decoded bed in a 64-band complex
 * QMF domain rather than the MDCT's, and analysis plus synthesis costs that
 * much on top of the bed's own overlap. With config.emit_object_metadata
 * clear there is no container, no JOC and no filterbank, and this collapses
 * to the bed's own budget below. */
ICLFORGE_C_EXPORT void iclforge_atmos_encoder_latency(const iclforge_atmos_encoder_t* encoder,
                                                    iclforge_latency_t* out_latency);
ICLFORGE_C_EXPORT int iclforge_atmos_encoder_latency_samples(
    const iclforge_atmos_encoder_t* encoder);

/* The 5.1 BED's budget: what a legacy decoder that ignores the container
 * hears. One transform overlap, like any other E-AC-3 stream. */
ICLFORGE_C_EXPORT void iclforge_atmos_encoder_bed_latency(const iclforge_atmos_encoder_t* encoder,
                                                        iclforge_latency_t* out_latency);

/* objects: `object_count` (as given to _create) mono spans, each exactly
 * ICLFORGE_SAMPLES_PER_FRAME samples; placements: the same count, one per
 * object in the same order. On success, *out_unit receives one complete
 * E-AC-3 access unit (a single independent substream carrying the 5.1 bed,
 * with the EMDF object container in its aux data when
 * config.emit_object_metadata was set); the caller must destroy it. With
 * emit_object_metadata set, an encoder created with 0 objects or with more
 * than 15 (the bed's LFE makes the 16th, TS 103 420 §8.3.2.2's cap) fails
 * here with ICLFORGE_ERROR_ENCODE_INVALID_OBJECT_AUDIO. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_atmos_encoder_encode_frame(
    iclforge_atmos_encoder_t* encoder, const float* const* objects, size_t object_count,
    size_t samples_per_object, const iclforge_object_placement_t* placements,
    size_t placement_count, iclforge_bytes_t** out_unit);

/* --------------------------------------------------------------------- *
 * Loudness metering (iclforge::ac3::meta::LoudnessMeter)
 * --------------------------------------------------------------------- */

typedef struct iclforge_loudness_meter iclforge_loudness_meter_t;

/* BS.1770-4 Annex 1's basic algorithm, keyed on acmod/lfe exactly like
 * iclforge::ac3::meta::LoudnessMeter's own first constructor - the lone surround of
 * 2/1 and 3/1 is weighted as the surround FIELD collapsed to one channel
 * (see the C++ class's own comment on how this differs from the chanmap
 * form below for that one case). push() below expects spans in the coded
 * order this acmod implies (Table 5.8), LFE last. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_loudness_meter_create(
    iclforge_sample_rate_t sample_rate, iclforge_acmod_t acmod, int lfe,
    iclforge_loudness_meter_t** out_meter);

/* BS.1770-5 Annex 3's extended algorithm over a rendered Table E2.5 layout -
 * the wide layouts (7.1, 5.1.2, 5.1.4, 7.1.4) an acmod cannot name, because a
 * dependent substream's height/wide/rear channels are not members of Table
 * 5.8 at all. `chanmap` is the same Table E2.5 bitmask
 * iclforge_decoded_substream_location_map()/ICLFORGE_CHANMAP_* use; push()
 * then expects spans in that map's own bit order (iclforge::ac3::eac3::chanmap::expand()'s
 * order). Fails with ICLFORGE_ERROR_INVALID_ARGUMENT for a chanmap with no
 * channels set. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_loudness_meter_create_for_chanmap(
    iclforge_sample_rate_t sample_rate, uint16_t chanmap, iclforge_loudness_meter_t** out_meter);

ICLFORGE_C_EXPORT void iclforge_loudness_meter_destroy(iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT int iclforge_loudness_meter_channel_count(const iclforge_loudness_meter_t* meter);

/* channels: channel_count() planar spans, coded order with LFE last, each
 * samples_per_channel samples - any length works, unlike encode_frame()'s
 * fixed frame size, since a meter is fed incrementally over a whole
 * programme rather than one frame at a time. A channel_count above
 * channel_count() fails with ICLFORGE_ERROR_INVALID_ARGUMENT. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_loudness_meter_push(
    iclforge_loudness_meter_t* meter, const float* const* channels, size_t channel_count,
    size_t samples_per_channel);

/* std::nullopt-via-has_* convention, same as every optional field elsewhere
 * in this header (e.g. iclforge_decoded_frame_has_compr()) - false before
 * enough audio has been pushed for that measurement to mean anything (see
 * iclforge::ac3::meta::LoudnessMeter's own per-accessor comments on how much). */
ICLFORGE_C_EXPORT int iclforge_loudness_meter_has_integrated_lkfs(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT double iclforge_loudness_meter_integrated_lkfs(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT int iclforge_loudness_meter_has_momentary_lkfs(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT double iclforge_loudness_meter_momentary_lkfs(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT int iclforge_loudness_meter_has_short_term_lkfs(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT double iclforge_loudness_meter_short_term_lkfs(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT int iclforge_loudness_meter_has_loudness_range(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT double iclforge_loudness_meter_loudness_range(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT int iclforge_loudness_meter_has_true_peak_dbtp(
    const iclforge_loudness_meter_t* meter);
ICLFORGE_C_EXPORT double iclforge_loudness_meter_true_peak_dbtp(
    const iclforge_loudness_meter_t* meter);

/* §5.4.2.8: dialnorm is how many dB dialogue sits below digital 100 percent,
 * valid 1..31 - a programme louder than -1 LKFS or quieter than -31 clamps,
 * which is why a stream that never measured anything reports 31. */
ICLFORGE_C_EXPORT int iclforge_dialnorm_from_lkfs(double lkfs);

/* --------------------------------------------------------------------- *
 * Level metering (iclforge::ac3::analysis::LevelMeter)
 * --------------------------------------------------------------------- */

/* Everything at or below this reports as this on
 * iclforge_channel_level_t/iclforge_channel_summary_t's *_db fields, so a
 * caller never meets log10(0) - mirrors iclforge::ac3::analysis::kFloorDb. */
#define ICLFORGE_LEVEL_METER_FLOOR_DB (-120.0)

typedef struct iclforge_level_meter_ballistics {
    double rms_integration_ms;  /* default 300.0 */
    double peak_decay_db_per_s; /* default 20.0 */
    double peak_hold_ms;        /* default 1200.0 */
} iclforge_level_meter_ballistics_t;

/* Fills `ballistics` with the same defaults as iclforge::ac3::analysis::MeterBallistics{}. */
ICLFORGE_C_EXPORT void iclforge_level_meter_ballistics_init(
    iclforge_level_meter_ballistics_t* ballistics);

typedef struct iclforge_level_meter iclforge_level_meter_t;

/* `channels` 0 meters exactly acmod's own channel count (mirrors LevelMeter's
 * first constructor); a larger value meters a wider layout no acmod can name
 * - E-AC-3's dependent substreams add speakers Table 5.8 has no word for -
 * with the acmod still naming and placing the first channels of them as the
 * bed (see LevelMeter's second constructor's own comment); a value below
 * acmod's own count is raised to it rather than truncating a layout the
 * caller has already committed to. `ballistics` NULL uses the same defaults
 * iclforge_level_meter_ballistics_init() fills in. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_level_meter_create(
    iclforge_acmod_t acmod, int lfe, uint32_t sample_rate, int channels,
    const iclforge_level_meter_ballistics_t* ballistics, iclforge_level_meter_t** out_meter);

ICLFORGE_C_EXPORT void iclforge_level_meter_destroy(iclforge_level_meter_t* meter);
ICLFORGE_C_EXPORT iclforge_acmod_t iclforge_level_meter_acmod(const iclforge_level_meter_t* meter);
ICLFORGE_C_EXPORT int iclforge_level_meter_lfe(const iclforge_level_meter_t* meter);
ICLFORGE_C_EXPORT int iclforge_level_meter_channel_count(const iclforge_level_meter_t* meter);
ICLFORGE_C_EXPORT uint32_t iclforge_level_meter_sample_rate(const iclforge_level_meter_t* meter);

/* Planar, one span per channel in A/52 order. The shortest span sets the
 * length; channels beyond the ones supplied are metered as silence, so a
 * caller that hands over fewer spans sees the rest fall away rather than
 * freeze. More spans than channel_count() fails with
 * ICLFORGE_ERROR_INVALID_ARGUMENT. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_level_meter_process(
    iclforge_level_meter_t* meter, const float* const* channels, size_t channel_count,
    size_t samples_per_channel);

/* Drops both the ballistic state and the accumulated summary. */
ICLFORGE_C_EXPORT void iclforge_level_meter_reset(iclforge_level_meter_t* meter);

typedef struct iclforge_channel_level {
    double peak_db; /* ballistic peak */
    double hold_db; /* held maximum */
    double rms_db;  /* integrated RMS */
    int clipped;    /* reached full scale since the last reset */
} iclforge_channel_level_t;

/* The live ballistic view - channel_index in [0, channel_count()); every
 * field is ICLFORGE_LEVEL_METER_FLOOR_DB/clipped=0 out of range. */
ICLFORGE_C_EXPORT iclforge_channel_level_t iclforge_level_meter_level(
    const iclforge_level_meter_t* meter, size_t channel_index);

typedef struct iclforge_channel_summary {
    double peak; /* linear */
    double rms;  /* linear - iclforge::ac3::analysis::ChannelSummary::rms() */
    double peak_db;
    double rms_db;
    uint64_t samples;
    uint64_t clipped_samples;
} iclforge_channel_summary_t;

/* Unweighted, exact statistics over everything processed so far - what a
 * file report wants; levels() above exists to make a moving display readable
 * and would only smear a question this has an exact answer to. */
ICLFORGE_C_EXPORT iclforge_channel_summary_t iclforge_level_meter_summary(
    const iclforge_level_meter_t* meter, size_t channel_index);

/* --------------------------------------------------------------------- *
 * QC gate (iclforge::ac3::meta::qc)
 * --------------------------------------------------------------------- */

typedef enum iclforge_qc_loudness_limit {
    ICLFORGE_QC_LOUDNESS_BAND = 0,   /* |measured - target| <= tolerance_lu */
    ICLFORGE_QC_LOUDNESS_CEILING = 1 /* measured <= target; tolerance_lu unused */
} iclforge_qc_loudness_limit_t;

/* Mirrors iclforge::ac3::meta::QcPresetId, ordinals matching kQcPresetIds's own
 * declaration order. */
typedef enum iclforge_qc_preset_id {
    ICLFORGE_QC_PRESET_EBU_R128_S2 = 0,
    ICLFORGE_QC_PRESET_ATSC_A85 = 1,
    ICLFORGE_QC_PRESET_ATSC_A85_STREAMING = 2,
    ICLFORGE_QC_PRESET_NETFLIX = 3,
    ICLFORGE_QC_PRESET_APPLE_MUSIC_ATMOS = 4
} iclforge_qc_preset_id_t;

/* Every preset id is valid in [0, iclforge_qc_preset_count()) - for a caller
 * that wants to check a measurement against all of them (mirrors
 * iclforge::ac3::meta::kQcPresetIds's own size). */
ICLFORGE_C_EXPORT size_t iclforge_qc_preset_count(void);

/* Tagged iclforge_qc_preset_info rather than iclforge_qc_preset: GCC's
 * -Wshadow (built C++) treats a struct tag and a same-named free function as
 * the function "hiding" the tag's implicit constructor-like name - the same
 * reason iclforge_version_info/iclforge_version() above are split. The
 * typedef name below is what callers actually use. */
typedef struct iclforge_qc_preset_info {
    double target_lkfs;
    double tolerance_lu;       /* +/- around target_lkfs, BAND only */
    double max_true_peak_dbtp; /* a ceiling, not a tolerance band */
    iclforge_qc_loudness_limit_t loudness_limit;
    /* The primary document this row was read out of, with its version and
     * date - library-owned storage valid for the process lifetime; never
     * free() it. */
    const char* source;
} iclforge_qc_preset_t;

ICLFORGE_C_EXPORT iclforge_qc_preset_t iclforge_qc_preset(iclforge_qc_preset_id_t id);
/* Library-owned storage valid for the process lifetime. */
ICLFORGE_C_EXPORT const char* iclforge_qc_preset_name(iclforge_qc_preset_id_t id);
/* 1 and *out_id set on a recognized name (e.g. "ebu-r128-s2"), 0 otherwise -
 * *out_id is left untouched when this returns 0. */
ICLFORGE_C_EXPORT int iclforge_parse_qc_preset(const char* name, iclforge_qc_preset_id_t* out_id);

/* One preset's verdict against one measurement - mirrors iclforge::ac3::meta::QcVerdict.
 * Either half is left at its not-passing default when the corresponding
 * measurement was itself unavailable (has_integrated_lkfs/has_true_peak_dbtp
 * false below) - material this gate cannot actually judge, not a false
 * pass. */
typedef struct iclforge_qc_verdict {
    int has_loudness_delta_lu;
    double loudness_delta_lu; /* measured - target */
    int loudness_pass;
    int has_true_peak_margin_dbtp;
    double true_peak_margin_dbtp; /* ceiling - measured; >= 0 passes */
    int true_peak_pass;
} iclforge_qc_verdict_t;

ICLFORGE_C_EXPORT int iclforge_qc_verdict_pass(const iclforge_qc_verdict_t* verdict);

/* has_integrated_lkfs/has_true_peak_dbtp: pass 0 exactly when
 * iclforge_loudness_meter_has_integrated_lkfs()/..._has_true_peak_dbtp()
 * would - see iclforge_qc_verdict_t's own comment on what that leaves in the
 * verdict. */
ICLFORGE_C_EXPORT iclforge_qc_verdict_t iclforge_evaluate_qc_gate(
    const iclforge_qc_preset_t* preset, int has_integrated_lkfs, double integrated_lkfs,
    int has_true_peak_dbtp, double true_peak_dbtp);

/* --------------------------------------------------------------------- *
 * AC-4 (iclforge::ac4::Decoder / iclforge::ac4::Encoder) - ETSI TS 103 190-1 V1.4.1 and
 * TS 103 190-2 V1.3.1
 * --------------------------------------------------------------------- *
 *
 * Always declared, whether or not this library was configured with
 * ICLFORGE_BUILD_AC4 (the default is on): the codebase selects a variant by
 * CMake, never by preprocessor conditional, so a caller does not need an
 * #ifdef of its own either. Built without it, every function below still
 * links; every fallible one, *_create() included, returns
 * ICLFORGE_ERROR_UNSUPPORTED (a *_create() leaves its out-parameter NULL),
 * and one that returns something else gives NULL, 0 or a zero-initialized
 * struct as its type allows.
 * iclforge_c/version.h's ICLFORGE_HAS_AC4 (a plain #define, #cmakedefine'd
 * from that option) still tells a caller which behaviour to expect. Mirrors
 * iclforge::ac4::Decoder (libs/ac4/include/iclforge/ac4/decoder/decoder.hpp) and
 * iclforge::ac4::Encoder (libs/ac4/include/iclforge/ac4/encoder/encoder.hpp), plus the
 * table-of-contents helpers of libs/ac4/include/iclforge/ac4/core/toc.hpp a container muxer needs beside
 * the encoder. AC-4's frame length varies by frame rate (Part 1 Tables 83/84), so unlike the
 * AC-3/E-AC-3 sections above there is no ICLFORGE_SAMPLES_PER_FRAME equivalent - every accessor
 * that needs a length reports it.
 *
 * The encoder writes channel-based and channel-based-immersive content
 * (mono, stereo, 5.0, 5.1, 5.0.4, 5.1.4) and, given an objects configuration
 * (iclforge_ac4_objects_config_t, in the encoder section below), the one
 * object substream iclforge::ac4::Encoder writes with experimental.objects: A-JOC, or
 * direct-coded objects. The decoder's
 * object accessors below read whatever object audio a stream carries. */

/* --- shared enums -------------------------------------------------------- */

/* Mirrors iclforge::ac4::Speaker (Part 1 clause D.1, Part 2 clause A.3). */
typedef enum iclforge_ac4_speaker {
    ICLFORGE_AC4_SPEAKER_LEFT = 0,
    ICLFORGE_AC4_SPEAKER_RIGHT = 1,
    ICLFORGE_AC4_SPEAKER_CENTRE = 2,
    ICLFORGE_AC4_SPEAKER_LFE = 3,
    ICLFORGE_AC4_SPEAKER_LEFT_SURROUND = 4,
    ICLFORGE_AC4_SPEAKER_RIGHT_SURROUND = 5,
    ICLFORGE_AC4_SPEAKER_LEFT_BACK = 6,
    ICLFORGE_AC4_SPEAKER_RIGHT_BACK = 7,
    ICLFORGE_AC4_SPEAKER_LEFT_WIDE = 8,
    ICLFORGE_AC4_SPEAKER_RIGHT_WIDE = 9,
    ICLFORGE_AC4_SPEAKER_TOP_FRONT_LEFT = 10,
    ICLFORGE_AC4_SPEAKER_TOP_FRONT_RIGHT = 11,
    ICLFORGE_AC4_SPEAKER_TOP_BACK_LEFT = 12,
    ICLFORGE_AC4_SPEAKER_TOP_BACK_RIGHT = 13,
    ICLFORGE_AC4_SPEAKER_TOP_SIDE_LEFT = 14,
    ICLFORGE_AC4_SPEAKER_TOP_SIDE_RIGHT = 15,
    ICLFORGE_AC4_SPEAKER_LFE2 = 16,
    /* Part 2 Table A.27's other speakers: 9.X.4's screen pair and 22.2's centre,
     * top and bottom channels. */
    ICLFORGE_AC4_SPEAKER_LEFT_SCREEN = 17,
    ICLFORGE_AC4_SPEAKER_RIGHT_SCREEN = 18,
    ICLFORGE_AC4_SPEAKER_TOP_FRONT_CENTRE = 19,
    ICLFORGE_AC4_SPEAKER_TOP_BACK_CENTRE = 20,
    ICLFORGE_AC4_SPEAKER_TOP_CENTRE = 21,
    ICLFORGE_AC4_SPEAKER_BOTTOM_FRONT_LEFT = 22,
    ICLFORGE_AC4_SPEAKER_BOTTOM_FRONT_RIGHT = 23,
    ICLFORGE_AC4_SPEAKER_BOTTOM_FRONT_CENTRE = 24,
    ICLFORGE_AC4_SPEAKER_CENTRE_BACK = 25
} iclforge_ac4_speaker_t;

/* Mirrors iclforge::ac4::ObjectKind (ac4/ac4.hpp): a bed object, a dynamic object, or an
 * intermediate spatial format object (the decoder renders an ISF's own
 * objects into channels rather than listing them - see
 * iclforge_ac4_decoded_frame_object_kind()'s own comment). */
typedef enum iclforge_ac4_object_kind {
    ICLFORGE_AC4_OBJECT_BED = 0,
    ICLFORGE_AC4_OBJECT_DYN = 1,
    ICLFORGE_AC4_OBJECT_ISF = 2
} iclforge_ac4_object_kind_t;

/* --------------------------------------------------------------------- *
 * AC-4 decoder (iclforge::ac4::Decoder)
 * --------------------------------------------------------------------- */

/* Mirrors iclforge::ac4::DownmixTarget (Part 1 clause 6.2.17, Part 2 clause 5.10.2): the
 * layout iclforge_ac4_decoder_decode() renders to. */
typedef enum iclforge_ac4_downmix_target {
    ICLFORGE_AC4_DOWNMIX_AS_CODED = 0,
    ICLFORGE_AC4_DOWNMIX_5X = 1,
    ICLFORGE_AC4_DOWNMIX_STEREO = 2,
    ICLFORGE_AC4_DOWNMIX_LORO = 3,
    ICLFORGE_AC4_DOWNMIX_LTRT = 4,
    ICLFORGE_AC4_DOWNMIX_MONO = 5,
    ICLFORGE_AC4_DOWNMIX_7X4 = 6,
    ICLFORGE_AC4_DOWNMIX_7X2 = 7,
    ICLFORGE_AC4_DOWNMIX_7X0 = 8,
    ICLFORGE_AC4_DOWNMIX_5X4 = 9,
    ICLFORGE_AC4_DOWNMIX_5X2 = 10
} iclforge_ac4_downmix_target_t;

/* Mirrors iclforge::ac4::DrcMode (Part 1 Table 161). */
typedef enum iclforge_ac4_drc_mode {
    ICLFORGE_AC4_DRC_OFF = 0,
    ICLFORGE_AC4_DRC_DEFAULT = 1,
    ICLFORGE_AC4_DRC_HOME_THEATRE = 2,
    ICLFORGE_AC4_DRC_FLAT_PANEL_TV = 3,
    ICLFORGE_AC4_DRC_PORTABLE_SPEAKERS = 4,
    ICLFORGE_AC4_DRC_PORTABLE_HEADPHONES = 5
} iclforge_ac4_drc_mode_t;

/* Mirrors iclforge::ac4::DecodingMode (Part 2 clause 4.7): full reconstruction, or the
 * immersive element's core (5.X.2/5.X.0) for a low-complexity platform. */
typedef enum iclforge_ac4_decoding_mode {
    ICLFORGE_AC4_DECODING_FULL = 0,
    ICLFORGE_AC4_DECODING_CORE = 1
} iclforge_ac4_decoding_mode_t;

/* Mirrors iclforge::ac4::ConcealmentPolicy: what iclforge_ac4_decoder_decode() does with
 * a frame that will not decode, once at least one frame has. */
typedef enum iclforge_ac4_concealment_policy {
    ICLFORGE_AC4_CONCEALMENT_NONE = 0,
    ICLFORGE_AC4_CONCEALMENT_REPEAT_FADE = 1,
    ICLFORGE_AC4_CONCEALMENT_MUTE = 2
} iclforge_ac4_concealment_policy_t;

/* Mirrors iclforge::ac4::ConcealmentAction: what a concealed frame actually got. */
typedef enum iclforge_ac4_concealment_action {
    ICLFORGE_AC4_CONCEALMENT_ACTION_REPEAT_FADE = 0,
    ICLFORGE_AC4_CONCEALMENT_ACTION_MUTE = 1
} iclforge_ac4_concealment_action_t;

/* Mirrors iclforge::ac4::AssociatedType (Part 1 Table 92), a refinement of
 * iclforge_ac4_presentation_choice_t::associated. */
typedef enum iclforge_ac4_associated_type {
    ICLFORGE_AC4_ASSOCIATED_ANY = 0,
    ICLFORGE_AC4_ASSOCIATED_AUDIO_DESCRIPTION = 1,
    ICLFORGE_AC4_ASSOCIATED_AUDIO_DESCRIPTION_SUBTITLES = 2,
    ICLFORGE_AC4_ASSOCIATED_SPOKEN_SUBTITLES = 3,
    ICLFORGE_AC4_ASSOCIATED_EMERGENCY_INFORMATION = 4
} iclforge_ac4_associated_type_t;

/* Mirrors iclforge::ac4::OutputConfig. `has_output_level_dbfs` stands in for
 * std::optional<double>, same convention as elsewhere in this header. Call
 * iclforge_ac4_output_config_init() first so every field this struct doesn't
 * set explicitly carries the same default OutputConfig{} does. */
typedef struct iclforge_ac4_output_config {
    int has_output_level_dbfs;
    double output_level_dbfs;
    iclforge_ac4_drc_mode_t drc;
    int headphones;
    double dialogue_enhancement_db;
    iclforge_ac4_downmix_target_t downmix;
    int mix_lfe;
    double dialogue_gain_db;
    double associated_gain_db;
} iclforge_ac4_output_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_output_config_init(iclforge_ac4_output_config_t* config);

/* Mirrors iclforge::ac4::PresentationChoice. `language`, when non-NULL and non-empty, is
 * an IETF BCP 47 tag read during the call this struct is passed to and not
 * retained - it need not outlive that call. has_associated/has_index/
 * has_presentation_id stand in for std::optional<T>. Call
 * iclforge_ac4_presentation_choice_init() first for the same reason as every
 * other _init() function in this header. */
typedef struct iclforge_ac4_presentation_choice {
    int has_presentation_id;
    int presentation_id;
    int has_index;
    size_t index;
    const char* language; /* NULL or empty: no language preference */
    int has_associated;
    int associated; /* Part 1 Table 91 content_classifier */
    iclforge_ac4_associated_type_t associated_type;
    int headphones;
} iclforge_ac4_presentation_choice_t;

ICLFORGE_C_EXPORT void iclforge_ac4_presentation_choice_init(
    iclforge_ac4_presentation_choice_t* choice);

/* Mirrors iclforge::ac4::DecoderConfig, less its syntax trace (an internal diagnostic
 * hook with no C surface). */
typedef struct iclforge_ac4_decoder_config {
    iclforge_ac4_output_config_t output;
    iclforge_ac4_concealment_policy_t concealment;
    iclforge_ac4_presentation_choice_t presentation;
    int level; /* md_compat ceiling, Part 2 Table 55; default 7, unrestricted */
    iclforge_ac4_decoding_mode_t decoding;

    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_ac4_decoder_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_decoder_config_init(iclforge_ac4_decoder_config_t* config);

typedef struct iclforge_ac4_decoder iclforge_ac4_decoder_t;

ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_decoder_create(
    const iclforge_ac4_decoder_config_t* config, iclforge_ac4_decoder_t** out_decoder);
ICLFORGE_C_EXPORT void iclforge_ac4_decoder_destroy(iclforge_ac4_decoder_t* decoder);

/* The output processing, from the next frame; and the presentation choice,
 * also from the next frame (a newly chosen presentation needs no I-frame -
 * see iclforge::ac4::Decoder::set_presentation()'s own comment). */
ICLFORGE_C_EXPORT void iclforge_ac4_decoder_set_output(iclforge_ac4_decoder_t* decoder,
                                                     const iclforge_ac4_output_config_t* output);
ICLFORGE_C_EXPORT void iclforge_ac4_decoder_set_presentation(
    iclforge_ac4_decoder_t* decoder, const iclforge_ac4_presentation_choice_t* choice);

/* Forgets everything carried between frames - iclforge::ac4::Decoder::reset(). */
ICLFORGE_C_EXPORT void iclforge_ac4_decoder_reset(iclforge_ac4_decoder_t* decoder);

/* The decoder's own added delay at the output rate, for the stream as last
 * decoded; 0 before a frame has decoded - iclforge::ac4::Decoder::latency_samples(). */
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_latency_samples(const iclforge_ac4_decoder_t* decoder);

/* Why the last decode() call failed, returned nothing, or returned a
 * concealed frame - library-owned storage valid for the process lifetime;
 * empty ("") after a decode() that decoded its frame normally. */
ICLFORGE_C_EXPORT const char* iclforge_ac4_decoder_refusal_reason(
    const iclforge_ac4_decoder_t* decoder);

typedef struct iclforge_ac4_decoded_frame iclforge_ac4_decoded_frame_t;

/* `frame` must be exactly one raw_ac4_frame (an iclforge::ac4::SyncFrame's
 * raw_ac4_frame, or an MP4 sample). On success, *out_frame receives the
 * decode result, which the caller must destroy; std::nullopt-via-out-
 * parameter convention as elsewhere in this header: ICLFORGE_OK with
 * *out_frame left NULL means this frame has no output yet (its substreams
 * need configuration no I-frame has sent), not an error - see
 * iclforge::ac4::Decoder::decode()'s own comment. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_decoder_decode(
    iclforge_ac4_decoder_t* decoder, const uint8_t* frame, size_t frame_size,
    iclforge_ac4_decoded_frame_t** out_frame);

ICLFORGE_C_EXPORT int iclforge_ac4_decoded_frame_sample_rate_hz(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_ac4_decoded_frame_sequence_counter(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT size_t iclforge_ac4_decoded_frame_presentation_index(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_ac4_decoded_frame_has_presentation_id(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_ac4_decoded_frame_presentation_id(
    const iclforge_ac4_decoded_frame_t* frame);

/* Planar PCM at full scale 1.0, samples_per_channel() long - AC-4's frame
 * length varies by frame rate, so unlike the AC-3/E-AC-3 sections above this
 * is not a fixed constant. Speakers are parallel to the channels, in the
 * decoder's own order (not a fixed table): channel_index in
 * [0, channel_count()). Empty (channel_count() 0) for a presentation of
 * objects alone with no intermediate spatial format. */
ICLFORGE_C_EXPORT size_t iclforge_ac4_decoded_frame_channel_count(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT size_t iclforge_ac4_decoded_frame_samples_per_channel(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT const float* iclforge_ac4_decoded_frame_channel_samples(
    const iclforge_ac4_decoded_frame_t* frame, size_t channel_index);
ICLFORGE_C_EXPORT iclforge_ac4_speaker_t iclforge_ac4_decoded_frame_speaker(
    const iclforge_ac4_decoded_frame_t* frame, size_t channel_index);

/* Set only on a frame the decoder's ConcealmentPolicy made in place of one
 * that did not decode; has_concealed() 0 means the frame decoded normally. */
ICLFORGE_C_EXPORT int iclforge_ac4_decoded_frame_has_concealed(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT iclforge_ac4_concealment_action_t iclforge_ac4_decoded_frame_concealment_action(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_decoded_frame_concealment_error(
    const iclforge_ac4_decoded_frame_t* frame);

/* --- objects (Part 2 clause 4.8.3.4; iclforge::ac4::DecodedFrame::objects) --------- *
 *
 * Each object's kind, its bed loudspeaker where it has one, its audio, the
 * ObjectProperties in force at the frame's first sample, and the updates
 * within the frame (iclforge::ac4::DecodedObject::updates): the block updates of the
 * object's metadata a renderer moves through, each at a sample of the frame
 * and with the number of samples it takes to reach its properties. An
 * intermediate spatial format's own objects are rendered into the channels
 * above, not listed here (iclforge::ac4::Decoder's header, "Objects").
 *
 * The objects come in the decoder's order, not that of the encoder's input:
 * the LFE object first, then the bed objects, then the dynamic objects, each
 * group in the order the encoder's configuration lists it (A-JOC and
 * direct-coded alike). Core decoding of an A-JOC substream lists the
 * downmix signals instead, as dynamic objects at their groups' centres. */

ICLFORGE_C_EXPORT size_t iclforge_ac4_decoded_frame_object_count(
    const iclforge_ac4_decoded_frame_t* frame);
ICLFORGE_C_EXPORT iclforge_ac4_object_kind_t iclforge_ac4_decoded_frame_object_kind(
    const iclforge_ac4_decoded_frame_t* frame, size_t object_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoded_frame_object_lfe(const iclforge_ac4_decoded_frame_t* frame,
                                                          size_t object_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoded_frame_object_has_speaker(
    const iclforge_ac4_decoded_frame_t* frame, size_t object_index);
ICLFORGE_C_EXPORT iclforge_ac4_speaker_t iclforge_ac4_decoded_frame_object_speaker(
    const iclforge_ac4_decoded_frame_t* frame, size_t object_index);
/* `samples_per_channel()` long, at full scale 1.0; the returned pointer is
 * valid until `frame` is destroyed. */
ICLFORGE_C_EXPORT const float* iclforge_ac4_decoded_frame_object_samples(
    const iclforge_ac4_decoded_frame_t* frame, size_t object_index);

/* Mirrors iclforge::ac4::ObjectProperties (Part 2 Annex F.2 to F.10 and
 * add_per_object_md()'s data): what one block update of an object's metadata
 * sets. The decoder reports it, and the encoder takes it, in these terms:
 *   - gain_db: F.5, +15 to -49 dB in steps of 1, or -infinity for silence;
 *   - priority: F.7, 0 to 1 in steps of 1/31;
 *   - x, y, z: F.2, X from the left wall (0) to the right (1) and Y from the
 *     front wall (0) to the back (1) in steps of 1/62, Z from the floor (-1)
 *     through the height of the screen (0) to the ceiling (1) in steps of
 *     1/15; a dynamic object's, and ignored for a bed object and the LFE;
 *   - zone_mask (F.8, Table 104: 0 to 7), enable_elevation, snap (F.10);
 *   - width_x, width_y, width_z: F.6, each 0 to 1 in steps of 1/31, the three
 *     sent as one object_width where they are equal;
 *   - screen_factor: F.4, 0 or 1/8 to 1 in steps of 1/8;
 *   - depth_exponent: the exponent object_depth_factor gives Y (Table 107),
 *     exactly 0.25, 0.5, 1 or 2, and where it is not 1 the object needs a
 *     screen_factor of 1/8 or more (the two are one group of fields, whose
 *     factor has no code for 0);
 *   - distance, where has_distance: F.4's object_distance_factor (Table 108),
 *     1 or more, or +infinity for b_obj_at_infinity;
 *   - divergence: F.9, 0 to 1;
 *   - trim_disabled, headphone_render_mode (0 to 3, where
 *     has_headphone_render_mode) and head_track_disabled (Table 121).
 * Each value the encoder is given is written to the nearest its code has and
 * refused outside its range (iclforge_ac4_encoder_refusal_reason() says
 * which); a dynamic object sends all of them, a bed object and the LFE the
 * activity, gain, priority and add_per_object_md()'s data alone. Call
 * iclforge_ac4_object_properties_init() before setting fields for the
 * encoder: a zero-initialised struct is priority 0, depth exponent 0 (which
 * no code holds) and position (0, 0, 0), not the defaults. */
typedef struct iclforge_ac4_object_properties {
    int active;
    double gain_db;
    double priority;
    double x, y, z;
    int zone_mask;
    int enable_elevation;
    int snap;
    double width_x, width_y, width_z;
    double screen_factor;
    double depth_exponent;
    int has_distance;
    double distance;
    double divergence;
    int trim_disabled;
    int has_headphone_render_mode;
    int headphone_render_mode;
    int head_track_disabled;
} iclforge_ac4_object_properties_t;

/* Fills `properties` with iclforge::ac4::ObjectProperties{}'s defaults: active, 0 dB,
 * priority 1, room centre (0.5, 0.5, 0), no zone constraint, elevation
 * enabled, no snap, zero width, screen factor 0, depth exponent 1, no
 * distance, no divergence, trim and head tracking enabled, no headphone
 * render mode. */
ICLFORGE_C_EXPORT void iclforge_ac4_object_properties_init(
    iclforge_ac4_object_properties_t* properties);

/* What is in force at the frame's first sample. */
ICLFORGE_C_EXPORT iclforge_ac4_object_properties_t iclforge_ac4_decoded_frame_object_properties(
    const iclforge_ac4_decoded_frame_t* frame, size_t object_index);

/* Mirrors iclforge::ac4::ObjectUpdate (Part 2 Annex F.11): one block update within the
 * frame - the output sample of the frame it takes effect at (counted with the
 * decoder's delay, as the frame's channels are), the samples a renderer takes
 * to move to `properties` from what was in force, and those properties. */
typedef struct iclforge_ac4_object_update {
    size_t sample;
    int ramp_samples;
    iclforge_ac4_object_properties_t properties;
} iclforge_ac4_object_update_t;

/* The number of updates within the frame for object `object_index`, in the
 * order they take effect; 0 for an index out of range. */
ICLFORGE_C_EXPORT size_t iclforge_ac4_decoded_frame_object_update_count(
    const iclforge_ac4_decoded_frame_t* frame, size_t object_index);
/* Update `update_index` of object `object_index`; sample 0, ramp 0 and the
 * properties iclforge_ac4_object_properties_init() gives for an index out of
 * range. */
ICLFORGE_C_EXPORT iclforge_ac4_object_update_t iclforge_ac4_decoded_frame_object_update(
    const iclforge_ac4_decoded_frame_t* frame, size_t object_index, size_t update_index);

ICLFORGE_C_EXPORT void iclforge_ac4_decoded_frame_destroy(iclforge_ac4_decoded_frame_t* frame);

/* --- presentations (iclforge::ac4::PresentationInfo, iclforge::ac4::Decoder::presentations()) - *
 * the last frame read's table of contents, in its own order; empty before
 * one. `name`/`language` accessors return library-owned storage valid until
 * the next iclforge_ac4_decoder_decode() call or the decoder's destruction -
 * the same lifetime as every other "valid until X" pointer in this header,
 * specialised to what actually invalidates it here. */

ICLFORGE_C_EXPORT size_t iclforge_ac4_decoder_presentation_count(
    const iclforge_ac4_decoder_t* decoder);
ICLFORGE_C_EXPORT size_t iclforge_ac4_decoder_presentation_toc_index(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_has_id(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_id(const iclforge_ac4_decoder_t* decoder,
                                                          size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_has_md_compat(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_md_compat(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_enabled(const iclforge_ac4_decoder_t* decoder,
                                                              size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_alternative(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_pre_virtualized(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
/* Empty ("") until an alternative presentation's name has arrived whole
 * (Part 2 clause 6.3.3.1.4) or for a presentation that is not one. */
ICLFORGE_C_EXPORT const char* iclforge_ac4_decoder_presentation_name(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
/* Its dialogue substream's language, else its main or music-and-effects
 * substream's; empty ("") for none. */
ICLFORGE_C_EXPORT const char* iclforge_ac4_decoder_presentation_language(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_decodable(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
ICLFORGE_C_EXPORT int iclforge_ac4_decoder_presentation_selectable(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
/* The channels decode() puts out as coded for this presentation - its main or
 * music-and-effects substream's; parallel to a decoded frame's own
 * channel/speaker accessors above, but this list does not change frame to
 * frame the way a concealed or object-only frame's does. */
ICLFORGE_C_EXPORT size_t iclforge_ac4_decoder_presentation_speaker_count(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index);
ICLFORGE_C_EXPORT iclforge_ac4_speaker_t iclforge_ac4_decoder_presentation_speaker(
    const iclforge_ac4_decoder_t* decoder, size_t presentation_index, size_t speaker_index);

/* --- loudness metadata (iclforge::ac4::LoudnessInfo, of the presentation decode()
 * selected) - the fields iclforge_evaluate_qc_gate() above already takes, so
 * an AC-4 stream's own sent loudness can feed the same QC gate a
 * iclforge_loudness_meter_t measurement does. has_* 0 leaves the paired field
 * at 0.0, same std::optional convention as elsewhere in this header. */
typedef struct iclforge_ac4_loudness_info {
    int has_dialnorm_dbfs;
    double dialnorm_dbfs;
    int has_integrated_lkfs;
    double integrated_lkfs;
    int has_true_peak_dbtp;
    double true_peak_dbtp;
    int has_loudness_range_lu;
    double loudness_range_lu;
} iclforge_ac4_loudness_info_t;

/* Of the presentation the last decode() call selected; every has_* is 0
 * before any frame has sent loudness metadata. */
ICLFORGE_C_EXPORT iclforge_ac4_loudness_info_t iclforge_ac4_decoder_metadata_loudness(
    const iclforge_ac4_decoder_t* decoder);

/* --------------------------------------------------------------------- *
 * AC-4 encoder (iclforge::ac4::Encoder)
 * --------------------------------------------------------------------- */

/* Mirrors iclforge::ac4::CodecMode (Part 1 clause 4.3.6.1, Part 2 clause 6.3.5.1). */
typedef enum iclforge_ac4_codec_mode {
    ICLFORGE_AC4_CODEC_AUTO = 0,
    ICLFORGE_AC4_CODEC_SIMPLE = 1,
    ICLFORGE_AC4_CODEC_ASPX = 2,
    ICLFORGE_AC4_CODEC_ASPX_ACPL1 = 3,
    ICLFORGE_AC4_CODEC_ASPX_ACPL2 = 4,
    ICLFORGE_AC4_CODEC_ASPX_ACPL3 = 5,
    ICLFORGE_AC4_CODEC_SCPL = 6,
    ICLFORGE_AC4_CODEC_ASPX_SCPL = 7,
    ICLFORGE_AC4_CODEC_ASPX_AJCC = 8
} iclforge_ac4_codec_mode_t;

/* Mirrors iclforge::ac4::RateMode (Part 1 Table 81's wait_frames). */
typedef enum iclforge_ac4_rate_mode {
    ICLFORGE_AC4_RATE_CONSTANT = 0,
    ICLFORGE_AC4_RATE_AVERAGE = 1,
    ICLFORGE_AC4_RATE_VARIABLE = 2
} iclforge_ac4_rate_mode_t;

/* --- objects: the encoder's object substream (iclforge::ac4::ObjectsConfig) --------- *
 *
 * Object audio (Part 2 clause 4.8.3.4): each object is one input channel of
 * PCM, and its metadata (iclforge_ac4_object_properties_t) is what the
 * decoder reports back. It is written behind experimental.objects, which no
 * reader outside this project has read from this encoder. The stream is one
 * object substream in one presentation of it, at frame_rate_index 13 (the
 * 2 048-sample frame) and no other, with no dialogue enhancement; the limits
 * below are the encoder's, and iclforge_ac4_encoder_refusal_reason() names
 * the rule a configuration breaks:
 *   - 1 to ICLFORGE_AC4_MAX_OBJECTS objects, at most one of them the LFE, and
 *     at least one that is not;
 *   - as A-JOC (the default), a computed downmix of downmix_signals signals,
 *     1 to ICLFORGE_AC4_MAX_DOWNMIX_SIGNALS and no more than the full-band
 *     objects, or a static 5.0 bed (no LFE object) or 5.1 bed (with one), and
 *     parameter_bands one of 23, 15, 12, 9, 7, 5, 3 or 1;
 *   - direct-coded, dynamic objects and the LFE only: no bed objects;
 *   - a codec mode of AUTO, SIMPLE or ASPX. */

/* The most objects one object substream takes. */
#define ICLFORGE_AC4_MAX_OBJECTS 64
/* The most downmix signals a computed A-JOC downmix takes. */
#define ICLFORGE_AC4_MAX_DOWNMIX_SIGNALS 11

/* Mirrors iclforge::ac4::BedChannel: the loudspeaker a bed object plays from, Part 2
 * Table 66's nonstd_bed_channel_assignment, whose code each value is. */
typedef enum iclforge_ac4_bed_channel {
    ICLFORGE_AC4_BED_LEFT = 0,
    ICLFORGE_AC4_BED_RIGHT = 1,
    ICLFORGE_AC4_BED_CENTRE = 2,
    ICLFORGE_AC4_BED_LEFT_SURROUND = 4,
    ICLFORGE_AC4_BED_RIGHT_SURROUND = 5,
    ICLFORGE_AC4_BED_LEFT_BACK = 6,
    ICLFORGE_AC4_BED_RIGHT_BACK = 7,
    ICLFORGE_AC4_BED_TOP_FRONT_LEFT = 8,
    ICLFORGE_AC4_BED_TOP_FRONT_RIGHT = 9,
    ICLFORGE_AC4_BED_TOP_SIDE_LEFT = 10,
    ICLFORGE_AC4_BED_TOP_SIDE_RIGHT = 11,
    ICLFORGE_AC4_BED_TOP_BACK_LEFT = 12,
    ICLFORGE_AC4_BED_TOP_BACK_RIGHT = 13,
    ICLFORGE_AC4_BED_LEFT_WIDE = 14,
    ICLFORGE_AC4_BED_RIGHT_WIDE = 15
} iclforge_ac4_bed_channel_t;

/* Mirrors iclforge::ac4::ObjectCoding: how the objects are coded. */
typedef enum iclforge_ac4_object_coding {
    /* An A-JOC substream (Part 2 clause 5.7): a downmix coded in a
     * var_channel_element() or a static 5.X bed, and the matrices that
     * rebuild the objects from it. */
    ICLFORGE_AC4_OBJECT_CODING_AJOC = 0,
    /* Direct-coded object substreams (clause 6.2.1.11): the objects coded as
     * channels of Part 1's elements, with the group's OAMD substream. */
    ICLFORGE_AC4_OBJECT_CODING_DIRECT = 1
} iclforge_ac4_object_coding_t;

/* Mirrors iclforge::ac4::AjocDownmix: A-JOC's downmix, which Part 2 leaves to the
 * encoder. */
typedef enum iclforge_ac4_ajoc_downmix {
    /* Downmix signals the encoder computes: the objects in groups by where
     * they start, in the order of their azimuth, each signal the sum of its
     * group's objects, sent as a dynamic object at the group's centre for core
     * decoding. */
    ICLFORGE_AC4_AJOC_DOWNMIX_COMPUTED = 0,
    /* A static bed (b_static_dmx): the objects panned onto L, R, C, Ls and Rs
     * by X and Y, and with STATIC_51 the LFE object onto the LFE. */
    ICLFORGE_AC4_AJOC_DOWNMIX_STATIC_50 = 1,
    ICLFORGE_AC4_AJOC_DOWNMIX_STATIC_51 = 2
} iclforge_ac4_ajoc_downmix_t;

/* Mirrors iclforge::ac4::AdditionalPair (Part 1 Table 88): the 7.X element's pair
 * beyond L, R, C, Ls and Rs. */
typedef enum iclforge_ac4_additional_pair {
    ICLFORGE_AC4_PAIR_NONE = 0,
    ICLFORGE_AC4_PAIR_BACK = 1,     /* 3/4/0: Lb and Rb */
    ICLFORGE_AC4_PAIR_WIDE = 2,     /* 5/2/0: Lw and Rw */
    ICLFORGE_AC4_PAIR_TOP_FRONT = 3 /* 3/2/2: Tfl and Tfr */
} iclforge_ac4_additional_pair_t;

/* Mirrors iclforge::ac4::ObjectConfig: one object, the input channel at its index. */
typedef struct iclforge_ac4_object_config {
    /* A bed object from the loudspeaker `bed` where has_bed is non-zero; a
     * dynamic object where it is 0. */
    int has_bed;
    iclforge_ac4_bed_channel_t bed;
    /* The LFE, at most one object's: its bed channel and position are
     * ignored. */
    int lfe;
    /* What is in force from the first sample. */
    iclforge_ac4_object_properties_t properties;
} iclforge_ac4_object_config_t;

/* A dynamic object at iclforge::ac4::ObjectConfig{}'s defaults: the room's centre,
 * unity gain, properties as iclforge_ac4_object_properties_init() gives
 * them. */
ICLFORGE_C_EXPORT void iclforge_ac4_object_config_init(iclforge_ac4_object_config_t* config);

/* Mirrors iclforge::ac4::ObjectsConfig: the objects and how they are coded. Call
 * iclforge_ac4_objects_config_init() first. The struct and the array it points
 * to are read only while iclforge_ac4_encoder_create() and
 * iclforge_ac4_encoder_refusal_reason() run. */
typedef struct iclforge_ac4_objects_config {
    /* `object_count` entries, one per input channel of encode. */
    const iclforge_ac4_object_config_t* objects;
    size_t object_count;
    iclforge_ac4_object_coding_t coding;
    iclforge_ac4_ajoc_downmix_t downmix;
    /* A computed downmix's signals, where has_downmix_signals is non-zero;
     * otherwise one a 32 kbps of the substream's rate, up to 10. */
    int has_downmix_signals;
    int downmix_signals;
    /* A-JOC's decorrelators (Part 2 clause 5.7.3.5): each object's share of
     * what the downmix does not rebuild, sent as a decorrelated signal. */
    int decorrelation;
    /* The parameter bands A-JOC's matrices take (Table 78: 23, 15, 12, 9, 7,
     * 5, 3 or 1) and whether they are quantised coarsely, where the has_ flag
     * is non-zero; otherwise 23 fine from 64 kbps a downmix signal, 15 fine
     * from 32 and 12 coarse below. */
    int has_parameter_bands;
    int parameter_bands;
    int has_coarse;
    int coarse;
    /* oamd_common_data(): master_screen_size_ratio_code (0 to 31, where the
     * has_ flag is non-zero; otherwise b_default_screen_size_ratio) and
     * b_bed_object_chan_distribute. Sent where either is set. */
    int has_screen_size_ratio_code;
    int screen_size_ratio_code;
    int bed_object_chan_distribute;
} iclforge_ac4_objects_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_objects_config_init(iclforge_ac4_objects_config_t* config);

/* --- metadata: loudness, DRC, downmix and dialogue --------------------- *
 *
 * What the presentation substream (Part 2 clause 6.2.2.3) and the audio
 * substream's metadata() (clause 6.2.7) carry beside the audio, each written
 * only where the configuration points to it; the semantics are Part 1 clauses
 * 4.3.12 to 4.3.14. In every struct below a has_* field of 0 leaves the value
 * beside it unset, and each _init() function gives the C++ struct's defaults:
 * call it first. The encoder refuses a value its table has no code for, and
 * iclforge_ac4_encoder_refusal_reason() names the rule. */

/* Mirrors iclforge::ac4::LoudnessPractice (Part 1 Table 156): the practice the
 * programme loudness was measured by. */
typedef enum iclforge_ac4_loudness_practice {
    ICLFORGE_AC4_LOUDNESS_PRACTICE_NOT_INDICATED = 0,
    ICLFORGE_AC4_LOUDNESS_PRACTICE_ATSC_A85 = 1,
    ICLFORGE_AC4_LOUDNESS_PRACTICE_EBU_R128 = 2,
    ICLFORGE_AC4_LOUDNESS_PRACTICE_ARIB_TR_B32 = 3,
    ICLFORGE_AC4_LOUDNESS_PRACTICE_FREETV_OP59 = 4,
    ICLFORGE_AC4_LOUDNESS_PRACTICE_MANUAL = 14,
    ICLFORGE_AC4_LOUDNESS_PRACTICE_CONSUMER_LEVELLER = 15
} iclforge_ac4_loudness_practice_t;

/* Mirrors iclforge::ac4::DialogueGating (Part 1 Table 157): how dialogue was gated. */
typedef enum iclforge_ac4_dialogue_gating {
    ICLFORGE_AC4_GATING_NOT_INDICATED = 0,
    ICLFORGE_AC4_GATING_CENTRE_OR_LEFT_RIGHT =
        1,                                     /* automated, on C or on the power sum of L and R */
    ICLFORGE_AC4_GATING_LEFT_CENTRE_RIGHT = 2, /* automated, on each front channel */
    ICLFORGE_AC4_GATING_MANUAL = 3
} iclforge_ac4_dialogue_gating_t;

/* Mirrors iclforge::ac4::FurtherLoudness (further_loudness_info(), Part 1 clause
 * 4.3.12.3): the programme's loudness as the caller measured it, without
 * dialogue normalisation or DRC applied, in steps of 0.1 dB. */
typedef struct iclforge_ac4_further_loudness {
    iclforge_ac4_loudness_practice_t practice;
    /* With a practice: the dialogue gating the loudness was corrected with,
     * and whether the correction ran in real time rather than over the file. */
    int has_corrected_with_gating;
    iclforge_ac4_dialogue_gating_t corrected_with_gating;
    int corrected_in_real_time;
    int has_integrated_lkfs; /* BS.1770, relative gated */
    double integrated_lkfs;
    int has_speech_gated_lkfs; /* gated as speech_gating says */
    double speech_gated_lkfs;
    iclforge_ac4_dialogue_gating_t speech_gating;
    int has_max_short_term_lufs; /* the loudest 3 s */
    double max_short_term_lufs;
    int has_max_true_peak_dbtp;
    double max_true_peak_dbtp;
    int has_loudness_range_lu; /* EBU Tech 3342, v2 or v1 as loudness_range_v2 says */
    double loudness_range_lu;
    int loudness_range_v2;
    int has_max_momentary_lufs;
    double max_momentary_lufs;
} iclforge_ac4_further_loudness_t;

ICLFORGE_C_EXPORT void iclforge_ac4_further_loudness_init(
    iclforge_ac4_further_loudness_t* loudness);

/* Mirrors iclforge::ac4::DrcProfile (Part 1 Table 160). */
typedef enum iclforge_ac4_drc_profile {
    ICLFORGE_AC4_DRC_PROFILE_NONE = 0,
    ICLFORGE_AC4_DRC_PROFILE_FILM_STANDARD = 1,
    ICLFORGE_AC4_DRC_PROFILE_FILM_LIGHT = 2,
    ICLFORGE_AC4_DRC_PROFILE_MUSIC_STANDARD = 3,
    ICLFORGE_AC4_DRC_PROFILE_MUSIC_LIGHT = 4,
    ICLFORGE_AC4_DRC_PROFILE_SPEECH = 5
} iclforge_ac4_drc_profile_t;

/* Mirrors iclforge::ac4::DrcModeConfig: one DRC decoder mode (Part 1 clause 4.3.13.3). */
typedef struct iclforge_ac4_drc_mode_config {
    /* Table 161: 0 home theatre, 1 flat panel TV, 2 portable speakers, 3
     * portable headphones; 4 to 7 for the output levels from
     * output_level_from_db down to output_level_to_db, 0 to -31 dBFS. */
    int id;
    int output_level_from_db;
    int output_level_to_db;
    /* What the mode compresses with: this profile, or the configuration of the
     * mode whose id repeat_of is, or with neither the stream's default. */
    int has_profile;
    iclforge_ac4_drc_profile_t profile;
    int has_repeat_of;
    int repeat_of;
    /* With experimental.drc_gains: the profile's gains, computed and sent in
     * every frame, as Table 163's drc_gains_config 0 to 3. */
    int has_gains_config;
    int gains_config;
} iclforge_ac4_drc_mode_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_drc_mode_config_init(iclforge_ac4_drc_mode_config_t* mode);

/* Mirrors iclforge::ac4::DrcConfig (Part 1 clause 4.3.13). */
typedef struct iclforge_ac4_drc_config {
    /* The profile the modes without their own take, and the one a transcoder
     * to E-AC-3 applies. */
    iclforge_ac4_drc_profile_t profile;
    /* `mode_count` modes; none sends the four of Table 161 on the default
     * profile. */
    const iclforge_ac4_drc_mode_config_t* modes;
    size_t mode_count;
} iclforge_ac4_drc_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_drc_config_init(iclforge_ac4_drc_config_t* drc);

/* Mirrors iclforge::ac4::PreferredDownmix (Part 1 Table 150). */
typedef enum iclforge_ac4_preferred_downmix {
    ICLFORGE_AC4_PREFERRED_DOWNMIX_NOT_INDICATED = 0,
    ICLFORGE_AC4_PREFERRED_DOWNMIX_LORO = 1,
    ICLFORGE_AC4_PREFERRED_DOWNMIX_LTRT = 2,
    ICLFORGE_AC4_PREFERRED_DOWNMIX_LTRT_PLII = 3
} iclforge_ac4_preferred_downmix_t;

/* Mirrors iclforge::ac4::HeightDownmix: where a downmix to 5.X takes an immersive
 * layout's top channels (Part 2 clause 6.3.10.3). */
typedef enum iclforge_ac4_height_downmix {
    ICLFORGE_AC4_HEIGHT_DOWNMIX_FRONT = 0,    /* both pairs into L and R */
    ICLFORGE_AC4_HEIGHT_DOWNMIX_SURROUND = 1, /* both pairs into Ls and Rs */
    ICLFORGE_AC4_HEIGHT_DOWNMIX_FRONT_AND_SURROUND =
        2 /* top front into L and R, top back into Ls and Rs */
} iclforge_ac4_height_downmix_t;

/* Mirrors iclforge::ac4::DownmixConfig: the downmix values of a presentation of 5.X, 7.X
 * or an immersive layout. Gains in dB, each one of the values its table gives;
 * -INFINITY where the table has it. */
typedef struct iclforge_ac4_downmix_config {
    double loro_centre_db;   /* Part 1 Table 149: +3, +1.5, 0, -1.5, -3, -4.5, -6 or -INFINITY */
    double loro_surround_db; /* Table 149a: 0, -1.5, -3, -4.5, -6 or -INFINITY */
    int has_ltrt_centre_db;  /* Lt/Rt's, where they differ from Lo/Ro's */
    double ltrt_centre_db;
    int has_ltrt_surround_db;
    double ltrt_surround_db;
    int has_lfe_db; /* the LFE into the stereo downmix, +5.5 to -25.5 in steps of 1 */
    double lfe_db;
    iclforge_ac4_preferred_downmix_t preferred;
    /* The loudness correction of each downmix, in dB2: -7.5 to +7.5 in steps of 0.5. */
    int has_loro_correction_db2;
    double loro_correction_db2;
    int has_ltrt_correction_db2;
    double ltrt_correction_db2;
    /* An immersive layout's downmix to 5.X: where the top channels go, their
     * gain there and the back pair's into the surrounds, each 0, -1.5, -3, -4.5,
     * -6, -9, -12 dB or -INFINITY. The gains are read where has_height is set. */
    int has_height;
    iclforge_ac4_height_downmix_t height;
    double height_db;
    double back_db;
} iclforge_ac4_downmix_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_downmix_config_init(iclforge_ac4_downmix_config_t* downmix);

/* Mirrors iclforge::ac4::DialogueSource: where dialogue enhancement's parameters come from. */
typedef enum iclforge_ac4_dialogue_source {
    /* The channels marked carry dialogue alone. */
    ICLFORGE_AC4_DIALOGUE_SOURCE_MARKED_CHANNELS = 0,
    /* A dialogue stem, given to iclforge_ac4_encoder_encode_dialogue(). */
    ICLFORGE_AC4_DIALOGUE_SOURCE_STEM = 1
} iclforge_ac4_dialogue_source_t;

/* Mirrors iclforge::ac4::DialogueMethod (Part 1 Table 170, clause 5.7.8). */
typedef enum iclforge_ac4_dialogue_method {
    ICLFORGE_AC4_DIALOGUE_METHOD_CHANNEL_INDEPENDENT = 0, /* each channel by its own parameter */
    ICLFORGE_AC4_DIALOGUE_METHOD_MID = 1,                 /* the Mid of L and R */
    ICLFORGE_AC4_DIALOGUE_METHOD_CROSS_CHANNEL = 2 /* from a stem, over two or three channels */
} iclforge_ac4_dialogue_method_t;

/* Mirrors iclforge::ac4::DialogueConfig: dialogue enhancement (Part 1 clauses 4.3.14 and
 * 5.7.8), which lets a decoder raise the dialogue. */
typedef struct iclforge_ac4_dialogue_config {
    iclforge_ac4_dialogue_method_t method;
    iclforge_ac4_dialogue_source_t source;
    /* Which of L, R and C carry dialogue; a mono programme has only C, a
     * stereo one L and R. */
    int left;
    int right;
    int centre;
    int max_gain_db; /* the most a decoder may raise it: 3, 6, 9 or 12 */
    /* The hybrid methods: the dialogue itself as a waveform beside the
     * parameters, in a substream whose `enhances` names this one, and the
     * waveform's share of the enhancement, 0 to 1 in steps of 1/31. */
    int hybrid;
    double waveform_share;
} iclforge_ac4_dialogue_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_dialogue_config_init(iclforge_ac4_dialogue_config_t* dialogue);

/* --- substreams and presentations (Part 2 clause 4.5.1) ---------------- *
 *
 * A stream of several substreams: each codes input channels of its own, in a
 * substream group of its own, and each presentation names the substreams it
 * plays together. */

/* Mirrors iclforge::ac4::DialogueMix: how a dialogue substream is mixed. */
typedef struct iclforge_ac4_dialogue_mix {
    int has_max_gain_db; /* the most a listener may raise it: 3, 6, 9 or 12; unset for 0 dB */
    int max_gain_db;
    /* `pan_count` angles, one a channel of mono or stereo dialogue: degrees
     * clockwise from the front, 0 to 358.5 in steps of 1.5. NULL for none. */
    const double* pan_degrees;
    size_t pan_count;
} iclforge_ac4_dialogue_mix_t;

ICLFORGE_C_EXPORT void iclforge_ac4_dialogue_mix_init(iclforge_ac4_dialogue_mix_t* mix);

/* Mirrors iclforge::ac4::ContentClassifier (Part 1 Table 91). */
typedef enum iclforge_ac4_content_classifier {
    ICLFORGE_AC4_CONTENT_COMPLETE_MAIN = 0,
    ICLFORGE_AC4_CONTENT_MUSIC_AND_EFFECTS = 1,
    ICLFORGE_AC4_CONTENT_VISUALLY_IMPAIRED = 2,
    ICLFORGE_AC4_CONTENT_HEARING_IMPAIRED = 3,
    ICLFORGE_AC4_CONTENT_DIALOGUE = 4,
    ICLFORGE_AC4_CONTENT_COMMENTARY = 5,
    ICLFORGE_AC4_CONTENT_EMERGENCY = 6,
    ICLFORGE_AC4_CONTENT_VOICE_OVER = 7
} iclforge_ac4_content_classifier_t;

/* Mirrors iclforge::ac4::EmdfPayload: one EMDF payload (Part 1 clause 4.2.4.4), written
 * as given in every frame. */
typedef struct iclforge_ac4_emdf_payload {
    int id; /* 1 and up */
    const uint8_t* bytes;
    size_t byte_count;
    int has_sample_offset;
    int sample_offset;
    int has_duration;
    int duration;
    int has_group_id;
    int group_id;
    int has_codec_data; /* 0 to 255 */
    int codec_data;
    int discard_unknown;
    /* Read where discard_unknown is 0 (emdf_payload_config()). */
    int frame_aligned;
    int create_duplicate;
    int remove_duplicate;
    int priority;           /* 0 to 31 */
    int processing_allowed; /* 0 to 3 */
} iclforge_ac4_emdf_payload_t;

ICLFORGE_C_EXPORT void iclforge_ac4_emdf_payload_init(iclforge_ac4_emdf_payload_t* payload);

/* Mirrors iclforge::ac4::SubstreamConfig, less its objects: an object substream is the
 * stream's only one, and iclforge_ac4_encoder_config_t's `objects` is it. */
typedef struct iclforge_ac4_substream_config {
    /* Its input channels, as iclforge_ac4_encoder_config_t's `channels`; also 3,
     * L R C, with experimental.three_zero, for the dialogue of a music and
     * effects presentation. Ignored with `enhances`. */
    int channels;
    /* Its share of the stream's rate; unset shares what the set ones leave. */
    int has_bitrate_kbps;
    int bitrate_kbps;
    iclforge_ac4_codec_mode_t codec_mode;
    /* What it carries, and an IETF BCP 47 language tag of at most 63 bytes,
     * which needs a classifier; NULL or "" for none. */
    int has_content;
    iclforge_ac4_content_classifier_t content;
    const char* language;
    const iclforge_ac4_dialogue_config_t* dialogue;  /* dialogue enhancement; NULL for none */
    const iclforge_ac4_dialogue_mix_t* dialogue_mix; /* a dialogue substream's; NULL for none */
    /* A dialogue enhancement substream: the waveform of substream `enhances`'
     * hybrid dialogue enhancement, which takes no input channels. */
    int has_enhances;
    int enhances;
    const iclforge_ac4_emdf_payload_t* emdf;
    size_t emdf_count;
} iclforge_ac4_substream_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_substream_config_init(
    iclforge_ac4_substream_config_t* substream);

/* Mirrors iclforge::ac4::AssociatedMix: what associated audio does to the main audio it
 * plays with. 0 to -76.2 dB in steps of 0.3, or -INFINITY. */
typedef struct iclforge_ac4_associated_mix {
    int has_main_db; /* every channel */
    double main_db;
    int has_main_centre_db; /* C */
    double main_centre_db;
    int has_main_front_db; /* L and R */
    double main_front_db;
    int has_pan_degrees; /* where a mono associated substream sits */
    double pan_degrees;
} iclforge_ac4_associated_mix_t;

ICLFORGE_C_EXPORT void iclforge_ac4_associated_mix_init(iclforge_ac4_associated_mix_t* mix);

/* Mirrors iclforge::ac4::PresentationConfig. */
typedef struct iclforge_ac4_presentation_config {
    /* Part 2 Table 53: 0 music and effects with dialogue, 1 main with dialogue
     * enhancement, 2 main with associated audio, 3 music and effects with
     * dialogue and associated audio, 4 main with dialogue enhancement and
     * associated audio, 5 roles by content classifier, 6 EMDF payloads alone;
     * unset for one substream alone. */
    int has_config;
    int config;
    /* The substreams it plays, indices into the encoder's `substreams`, in
     * Table 53's order. */
    const int* substreams;
    size_t substream_count;
    /* Unset: the least no other presentation takes. */
    int has_presentation_id;
    int presentation_id;
    /* Part 2 Table 55; unset takes the least its tracks allow. */
    int has_md_compat;
    int md_compat;
    /* b_enable_presentation, sent where has_enabled is set. */
    int has_enabled;
    int enabled;
    int pre_virtualized;
    /* An alternative presentation's name, UTF-8, at most 31 bytes; NULL or ""
     * for a presentation that is not one. */
    const char* name;
    /* Its values where they are not the stream's; NULL takes the stream's. */
    int has_dialnorm_db;
    double dialnorm_db;
    const iclforge_ac4_further_loudness_t* loudness;
    const iclforge_ac4_drc_config_t* drc;
    const iclforge_ac4_downmix_config_t* downmix;
    /* A gain for each of `substreams`: 0 to -15.5 dB in steps of 0.25, or
     * -INFINITY. NULL for 0 dB throughout. */
    const double* gains_db;
    size_t gain_count;
    const iclforge_ac4_associated_mix_t* associated;
    const iclforge_ac4_emdf_payload_t* emdf;
    size_t emdf_count;
} iclforge_ac4_presentation_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_presentation_config_init(
    iclforge_ac4_presentation_config_t* presentation);

/* Mirrors iclforge::ac4::EncoderConfig::Experimental: syntax only this project's readers
 * have read from this encoder, off unless asked for. The flags are not part of the stable
 * interface, but the size of the structure is: a new flag takes its place from `reserved`. */
typedef struct iclforge_ac4_experimental {
    int aspx_balance;    /* the ASPX mode's pairs as sum and balance where that is fewer bits */
    int aspx_varvar;     /* the ASPX mode's VARVAR framing */
    int aspx_interleave; /* frequency interleaved waveform coding above the crossover */
    int coding_configs;  /* the 5.X and 7.X elements' coding_config 1 to 3 and 2ch_mode 1 */
    iclforge_ac4_additional_pair_t
        seven_x;   /* 7 or 8 input channels, with this pair beyond L R C Ls Rs */
    int acpl;      /* the A-CPL modes DEE's streams do not use (ASPX_ACPL_1, stereo ACPL) */
    int back_pair; /* 7.0.4 and 7.1.4 with the back pair: 11 or 12 input channels */
    int ajcc;      /* the immersive element's ASPX_AJCC */
    int objects;   /* object audio: required by a non-NULL objects configuration */
    int nine_x_4;  /* 9.0.4 and 9.1.4 with the screen pair: 13 or 14 input channels */
    int drc_gains; /* DRC modes that send gains (iclforge_ac4_drc_mode_config_t::gains_config) */
    int three_zero;          /* a 3.0 substream, L R C */
    int noise_fill;          /* spectral noise fill (Part 1 clause 5.1.4) */
    int frame_rate_fraction; /* the efficient high frame rate mode: 2 or 4; 0 or 1 is off */
    int twenty_two_two;      /* the 22.2 channel element: 24 input channels */
    int reserved[17];        /* 0: room for more flags */
} iclforge_ac4_experimental_t;

/* Mirrors iclforge::ac4::EncoderConfig, less its syntax trace. With no substreams, no
 * objects and no presentations, the stream is one substream of `channels` in
 * one presentation, and a config left at these defaults writes DEE's own shape
 * for the channel count given. Call iclforge_ac4_encoder_config_init() first so
 * every field a caller does not set carries the default EncoderConfig{} does.
 * The struct and everything it points to are read only while
 * iclforge_ac4_encoder_create() and iclforge_ac4_encoder_refusal_reason() run;
 * a pointer that is NULL beside a count that is not 0 is
 * ICLFORGE_ERROR_INVALID_ARGUMENT. */
typedef struct iclforge_ac4_encoder_config {
    /* 1, 2, 5, 6, 9 or 10, and the counts `experimental` adds - see
     * EncoderConfig::channels; ignored with `objects` or `substreams`. */
    int channels;
    int sample_rate_hz; /* 48000, or 44100 (frame_rate_index 13 only) */
    int frame_rate_index; /* Part 1 Table 83/84; default 13, the 2048-sample frame */
    int bitrate_kbps;
    iclforge_ac4_rate_mode_t rate_mode;
    iclforge_ac4_codec_mode_t
        codec_mode; /* with `objects`, the object substream's; ignored with `substreams` */
    int iframe_interval;
    double dialnorm_db;
    /* `iframe_count` frames, counted from 0, that must be I-frames besides
     * those iframe_interval makes: EncoderConfig::iframes. NULL for none. */
    const int64_t* iframes;
    size_t iframe_count;
    /* Where the caller's fragments start, in samples of the decoded output
     * from its first (the media time an MP4 track counts): the frame whose
     * output starts there, or the first to start after it, is an I-frame -
     * EncoderConfig::fragment_starts. NULL for none. */
    const int64_t* fragment_starts;
    size_t fragment_start_count;
    iclforge_ac4_experimental_t experimental;
    /* NULL for channel-based content; otherwise the stream is one object
     * substream of these objects, and requires experimental.objects. The
     * encoder refuses it beside `substreams`. */
    const iclforge_ac4_objects_config_t* objects;
    /* The metadata, each written where it is not NULL. dialnorm_db, loudness,
     * drc and downmix are every presentation's but where one sets its own;
     * `dialogue` is ignored with `substreams`, which have their own. */
    const iclforge_ac4_further_loudness_t* loudness;
    const iclforge_ac4_drc_config_t* drc;
    const iclforge_ac4_downmix_config_t* downmix;
    const iclforge_ac4_dialogue_config_t* dialogue;
    /* Several substreams, and the presentations made of them, which several
     * substreams need. encode() then takes every substream's input channels,
     * one substream after the other. Presentations alone are of the one
     * substream above, index 0. */
    const iclforge_ac4_substream_config_t* substreams;
    size_t substream_count;
    const iclforge_ac4_presentation_config_t* presentations;
    size_t presentation_count;

    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_ac4_encoder_config_t;

ICLFORGE_C_EXPORT void iclforge_ac4_encoder_config_init(iclforge_ac4_encoder_config_t* config);

/* Why iclforge_ac4_encoder_create() refuses `config`: a string literal naming
 * the first rule it breaks, such as "objects at a frame_rate_index other than
 * 13"; empty ("") where it makes an encoder of it. For a NULL config, or one
 * that is not a valid argument (create() then returns
 * ICLFORGE_ERROR_INVALID_ARGUMENT), it says so instead. It does create()'s
 * work to find out - iclforge::ac4::Encoder::refusal_reason(). A library built without
 * AC-4 says that. The pointer is to library-owned storage valid for the
 * process lifetime. */
ICLFORGE_C_EXPORT const char* iclforge_ac4_encoder_refusal_reason(
    const iclforge_ac4_encoder_config_t* config);

typedef struct iclforge_ac4_encoder iclforge_ac4_encoder_t;

/* Fails with ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG for a configuration
 * outside what the encoder writes, or whose rate cannot hold its least
 * frame - iclforge::ac4::Encoder::create() - and with ICLFORGE_ERROR_INVALID_ARGUMENT for
 * a NULL pointer where an array has entries, an enumerator outside its
 * enumeration, or a reserved field that is not 0. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_encoder_create(
    const iclforge_ac4_encoder_config_t* config, iclforge_ac4_encoder_t** out_encoder);
ICLFORGE_C_EXPORT void iclforge_ac4_encoder_destroy(iclforge_ac4_encoder_t* encoder);

/* The codec mode the stream is actually coded in - what ICLFORGE_AC4_CODEC_AUTO
 * resolved to; never AUTO. */
ICLFORGE_C_EXPORT iclforge_ac4_codec_mode_t iclforge_ac4_encoder_codec_mode(
    const iclforge_ac4_encoder_t* encoder);
/* Samples of silence the encoder puts before the input, at the input's rate -
 * iclforge::ac4::Encoder::delay_samples(). */
ICLFORGE_C_EXPORT int iclforge_ac4_encoder_delay_samples(const iclforge_ac4_encoder_t* encoder);
/* The delay iclforge_ac4_decoder_t adds on top, at the input's rate -
 * iclforge::ac4::Encoder::decoder_delay_samples(). */
ICLFORGE_C_EXPORT int iclforge_ac4_encoder_decoder_delay_samples(
    const iclforge_ac4_encoder_t* encoder);

/* One coded frame (iclforge::ac4::EncodedFrame): what an MP4 sample holds as it is, and
 * what iclforge_ac4_sync_frame() wraps for a raw .ac4 file or MPEG-2 TS. */
typedef struct iclforge_ac4_encoded_frame iclforge_ac4_encoded_frame_t;

ICLFORGE_C_EXPORT const uint8_t* iclforge_ac4_encoded_frame_data(
    const iclforge_ac4_encoded_frame_t* frame);
ICLFORGE_C_EXPORT size_t iclforge_ac4_encoded_frame_size(const iclforge_ac4_encoded_frame_t* frame);
/* PCM samples per channel this frame decodes to, at the input's rate. */
ICLFORGE_C_EXPORT int iclforge_ac4_encoded_frame_samples(const iclforge_ac4_encoded_frame_t* frame);
ICLFORGE_C_EXPORT int iclforge_ac4_encoded_frame_iframe(const iclforge_ac4_encoded_frame_t* frame);
ICLFORGE_C_EXPORT void iclforge_ac4_encoded_frame_destroy(iclforge_ac4_encoded_frame_t* frame);
/* Same array-plus-count convention as iclforge_decoded_substream_array_destroy()
 * above: destroys every non-NULL element in [0, count) and always frees the
 * array itself. */
ICLFORGE_C_EXPORT void iclforge_ac4_encoded_frame_array_destroy(
    iclforge_ac4_encoded_frame_t** frames, size_t count);

/* channels: `channel_count` pointers (must equal config.channels, or the
 * object count of an objects configuration), each to exactly
 * `samples_per_channel` planar samples nominally in [-1, 1), in
 * iclforge::ac4::Decoder's own channel order for that count. Any samples_per_channel
 * works, unlike encode_frame() elsewhere in this header, since the encoder
 * buffers input to its own frame length internally - see iclforge::ac4::Encoder::
 * encode()'s own comment. On success, *out_frames and *out_count receive the
 * frames this input completed (zero when the encoder's delay is still
 * filling); the caller must destroy the array with
 * iclforge_ac4_encoded_frame_array_destroy(). */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_encoder_encode(
    iclforge_ac4_encoder_t* encoder, const float* const* channels, size_t channel_count,
    size_t samples_per_channel, iclforge_ac4_encoded_frame_t*** out_frames, size_t* out_count);

/* Mirrors iclforge::ac4::ObjectMetadataUpdate: a change to an object's metadata, given
 * with the input it belongs to. From input sample `sample` of that call's
 * channels (0 its first, and any later one, past the call's own length too)
 * object `object` - an index into iclforge_ac4_objects_config_t::objects -
 * moves to `properties` over `ramp_samples` (0 to 2047, or 2048). The decoder
 * reports the update at the output sample its input sample comes out at
 * (iclforge_ac4_encoder_delay_samples() plus
 * iclforge_ac4_encoder_decoder_delay_samples() later), to within 32 samples.
 * The C++ struct's substream index is left out: the stream has one, index 0. */
typedef struct iclforge_ac4_object_metadata_update {
    size_t object;
    int64_t sample;
    int ramp_samples;
    iclforge_ac4_object_properties_t properties;
} iclforge_ac4_object_metadata_update_t;

/* Sample 0, ramp 0, object 0 and the properties
 * iclforge_ac4_object_properties_init() gives. */
ICLFORGE_C_EXPORT void iclforge_ac4_object_metadata_update_init(
    iclforge_ac4_object_metadata_update_t* update);

/* iclforge_ac4_encoder_encode() for an encoder whose dialogue enhancement has
 * ICLFORGE_AC4_DIALOGUE_SOURCE_STEM: `dialogue` is, sample for sample, the
 * dialogue in the programme, `channel_count` channels as `channels` is. With
 * several substreams it has every input channel, and a substream without a
 * stem ignores its own. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_encoder_encode_dialogue(
    iclforge_ac4_encoder_t* encoder, const float* const* channels, const float* const* dialogue,
    size_t channel_count, size_t samples_per_channel, iclforge_ac4_encoded_frame_t*** out_frames,
    size_t* out_count);

/* iclforge_ac4_encoder_encode() for an encoder with an objects configuration,
 * and the changes to the objects' metadata within this input or after it, in
 * any order: `objects` is `object_count` pointers (the configuration's object
 * count), each to `samples_per_object` samples of one object's PCM;
 * `updates` is `update_count` entries, and may be NULL when that is 0. An
 * update for an object the configuration lacks, before this input's first
 * sample or with a property off its range fails with
 * ICLFORGE_ERROR_AC4_ENCODE_INVALID_INPUT, and so does an encoder without an
 * object substream when given any update - iclforge::ac4::Encoder::encode()'s overload
 * with updates. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_encoder_encode_objects(
    iclforge_ac4_encoder_t* encoder, const float* const* objects, size_t object_count,
    size_t samples_per_object, const iclforge_ac4_object_metadata_update_t* updates,
    size_t update_count, iclforge_ac4_encoded_frame_t*** out_frames, size_t* out_count);

/* Ends the stream: pads to the end of the last frame and returns the frames
 * the delay still held, so a decoder's output covers every input sample. The
 * encoder takes no input after this - iclforge::ac4::Encoder::flush(). */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_encoder_flush(
    iclforge_ac4_encoder_t* encoder, iclforge_ac4_encoded_frame_t*** out_frames, size_t* out_count);

/* --- the table of contents, for the dac4 box (iclforge::ac4::Toc) ------------------ *
 *
 * An owned copy of the stream's table of contents as it stands after the
 * frames encoded so far - iclforge::ac4::Encoder::toc(). Everything below reads it
 * rather than raw bytes, matching iclforge::ac4::build_dac4() and neighbours' own
 * "read the already-parsed Toc" design (ac4/ac4.hpp's carriage comment). */
typedef struct iclforge_ac4_toc iclforge_ac4_toc_t;

ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_encoder_toc(const iclforge_ac4_encoder_t* encoder,
                                                           iclforge_ac4_toc_t** out_toc);
ICLFORGE_C_EXPORT void iclforge_ac4_toc_destroy(iclforge_ac4_toc_t* toc);

/* The 'dac4' box payload (ac4_dsi_v1, Annex E.6, box header excluded) an ISO-
 * BMFF 'ac-4' sample entry carries - iclforge::ac4::build_dac4(). Empty
 * (iclforge_bytes_size() 0) where iclforge_ac4_dac4_refusal() names what the
 * table of contents holds that this cannot describe whole. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_build_dac4(const iclforge_ac4_toc_t* toc,
                                                           iclforge_bytes_t** out_box);
/* Why iclforge_ac4_build_dac4() wrote nothing - library-owned storage valid
 * for the process lifetime; empty ("") where it describes every presentation
 * whole - iclforge::ac4::dac4_refusal(). */
ICLFORGE_C_EXPORT const char* iclforge_ac4_dac4_refusal(const iclforge_ac4_toc_t* toc);

/* TS 103 190-2 Table E.1: the media time scale an ISOBMFF track of the stream
 * counts in, and each sample's duration in it - iclforge::ac4::media_timing(). Returns 0
 * (out-parameters untouched) for a frame rate Table 83/84 does not define, 1
 * otherwise, same has-value convention as
 * iclforge_scanned_stream_uniform_access_unit_samples() above. */
ICLFORGE_C_EXPORT int iclforge_ac4_media_timing(const iclforge_ac4_toc_t* toc,
                                              uint32_t* out_timescale, uint32_t* out_sample_delta);
/* Samples per AC-4 frame at the stream's own sample rate - Table 84;
 * nullopt/0 for the 1000/1001-family frame rates, whose length alternates
 * from frame to frame (iclforge_ac4_media_timing() above gives the track a
 * time scale in which they have one) - iclforge::ac4::samples_per_frame(). Same
 * has-value convention as iclforge_ac4_media_timing(). */
ICLFORGE_C_EXPORT int iclforge_ac4_samples_per_frame(const iclforge_ac4_toc_t* toc,
                                                    uint32_t* out_samples);

/* --- sync-frame wrapping (iclforge::ac4::sync_frame) -------------------------------- *
 *
 * Part 2 Annex G.3.1's ac4_syncframe(): the sync word 0xAC40, or 0xAC41 and a
 * trailing crc_word (Annex G.4.2) when `crc` is set, then frame_size and
 * `raw_frame` - what a raw .ac4 file or MPEG-2 TS carries, as opposed to an
 * MP4 sample (iclforge_ac4_encoded_frame_data(), which is the raw frame
 * alone). */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_sync_frame(const uint8_t* raw_frame,
                                                           size_t raw_frame_size, int crc,
                                                           iclforge_bytes_t** out_bytes);

/* --- AC-4 content signatures, with the operator's own key -------------------------- *
 *
 * One ECDSA P-256 signature over a raw .ac4 stream, appended after its last sync frame
 * (iclforge::ac4::sign_stream / verify_stream; docs/library/signing.md). The key and the
 * certificates are the CALLER'S: PEM (PKCS#8 or SEC 1 key, certificate bundle) or DER bytes,
 * held in memory; nothing is read from disk and no key or certificate ships in the library.
 * The signature chains to whatever certificate the caller supplied, NOT to Dolby's trust
 * root, so a licensed Dolby decoder will not treat it as Dolby-authentic. */
typedef enum iclforge_ac4_signature_outcome {
    ICLFORGE_AC4_SIGNATURE_VALID = 0,          /* checks pass and a trust anchor or key vouches */
    ICLFORGE_AC4_SIGNATURE_UNTRUSTED = 1,      /* checks pass; nothing the caller trusts vouches */
    ICLFORGE_AC4_SIGNATURE_NONE = 2,           /* the stream carries no signature */
    ICLFORGE_AC4_SIGNATURE_UNREADABLE = 3,     /* a signature is there and is not read here */
    ICLFORGE_AC4_SIGNATURE_CHAIN_REJECTED = 4, /* certificates do not hold together / not valid */
    ICLFORGE_AC4_SIGNATURE_INVALID = 5,        /* the ECDSA signature does not verify */
    ICLFORGE_AC4_SIGNATURE_CONTENT_ALTERED = 6,  /* the stream is not what was signed */
    ICLFORGE_AC4_SIGNATURE_METADATA_ALTERED = 7, /* the signer information is not what was signed */
    ICLFORGE_AC4_SIGNATURE_REFUSED_BY_POLICY = 8
} iclforge_ac4_signature_outcome_t;

/* A stable lower-case token ("valid", "untrusted", "no-signature", ...), static storage. */
ICLFORGE_C_EXPORT const char* iclforge_ac4_signature_outcome_name(
    iclforge_ac4_signature_outcome_t outcome);

typedef struct iclforge_ac4_sign_config {
    const uint8_t* private_key; /* the signing key, P-256, PEM or DER (required) */
    size_t private_key_size;
    const uint8_t* chain; /* the certificates that vouch for it, PEM bundle or DER (required) */
    size_t chain_size;
    const char* signed_date;     /* "YYYY-MM-DDTHH:MM:SS" UTC; NULL: now */
    const char* publisher_uuid;  /* optional, CS spec 5.3; NULL or "" for none */
    const char* publisher_name;  /* optional */
} iclforge_ac4_sign_config_t;

/* `stream` with a content signature appended. A stream that already has one, is not a raw
 * AC-4 stream, or whose key does not belong to its chain is ICLFORGE_ERROR_AC4_SIGNING (with
 * `out_detail`, when non-NULL, set to a UTF-8 sentence saying why; destroy it with
 * iclforge_bytes_destroy()); a key or chain that is not readable is
 * ICLFORGE_ERROR_INVALID_ARGUMENT. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_sign_stream(
    const uint8_t* stream, size_t stream_size, const iclforge_ac4_sign_config_t* config,
    iclforge_bytes_t** out_signed, iclforge_bytes_t** out_detail);

typedef struct iclforge_ac4_verify_config {
    const uint8_t* trust_anchors; /* certificates to trust as the top of a chain (PEM / DER), or NULL */
    size_t trust_anchors_size;
    const uint8_t* trust_key; /* a P-256 public key to trust to sign (PEM "PUBLIC KEY" / DER), or NULL */
    size_t trust_key_size;
    int64_t now_unix;        /* the clock the certificates are judged at; 0: the system clock */
    int judge_at_signed_date; /* non-zero: judge them at the date the signature records instead */
} iclforge_ac4_verify_config_t;

/* Verifies the stream's content signature. ICLFORGE_OK means the verification RAN: read
 * `out_outcome` for its result (only ICLFORGE_AC4_SIGNATURE_VALID is acceptance). `out_detail`,
 * when non-NULL, is set to UTF-8 text: the first fault, or "" when valid or untrusted. A trust
 * anchor or key that is not readable is ICLFORGE_ERROR_INVALID_ARGUMENT. `config` may be NULL
 * (nothing trusted: a good signature is UNTRUSTED). */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ac4_verify_stream(
    const uint8_t* stream, size_t stream_size, const iclforge_ac4_verify_config_t* config,
    iclforge_ac4_signature_outcome_t* out_outcome, iclforge_bytes_t** out_detail);

/* --------------------------------------------------------------------- *
 * Lyrics (iclforge::lyrics)
 * --------------------------------------------------------------------- */

/* Timed lyrics for a karaoke stream: the words of a song with the times they are sung at, read
 * from a LRC file (UTF-8, or UTF-16 with a byte-order mark in either order), a SubRip `.srt`, an
 * Advanced SubStation Alpha `.ass` with its karaoke tags, or a MIDI karaoke `.kar`, as a person
 * handed it (iclforge::lyrics::parse_timed_text): which it is is told by its content and not its
 * name.
 *
 * LRC is informal, so what is read is stated in iclforge/lyrics/lyrics.hpp and
 * docs/karaoke/index.md: `[mm:ss.xx]` line times, `<mm:ss.xx>` word times, `[offset:]`, the id
 * tags, and a duet's `V1:`, `V2:` and `V1+V2:` markers. Times are milliseconds from the start of
 * the item, with the file's own offset applied.
 *
 * A lyrics object is immutable, and every string read from it is valid until it is destroyed.
 * Reading it is safe from several threads at once. */
typedef struct iclforge_lyrics iclforge_lyrics_t;

/* Mirrors iclforge::lyrics::Singer: which singer of a duet sings a line. UNMARKED is a line that
 * says nothing, which a solo's every line is. */
typedef enum iclforge_lyrics_singer {
    ICLFORGE_LYRICS_SINGER_UNMARKED = 0,
    ICLFORGE_LYRICS_SINGER_FIRST = 1,  /* V1 */
    ICLFORGE_LYRICS_SINGER_SECOND = 2, /* V2 */
    ICLFORGE_LYRICS_SINGER_BOTH = 3    /* V1+V2 */
} iclforge_lyrics_singer_t;

/* Mirrors iclforge::lyrics::WordState: a word against a position. */
typedef enum iclforge_lyrics_word_state {
    ICLFORGE_LYRICS_WORD_SUNG = 0,
    ICLFORGE_LYRICS_WORD_BEING_SUNG = 1,
    ICLFORGE_LYRICS_WORD_NOT_YET_SUNG = 2
} iclforge_lyrics_word_state_t;

/* Reads the bytes of a lyrics file. `duration_ms` is the item's length, which the last line's end
 * is taken from when the file does not say; negative says it is not known. On success
 * *out_lyrics receives the lyrics, which the caller must destroy.
 *
 * ICLFORGE_ERROR_LYRICS_UNREADABLE when the file is empty, is not UTF-8 or UTF-16 (Latin-1,
 * Windows-1255 and UTF-32 are named and not guessed at), or has no lyrics in it; the sentence
 * that says which is iclforge_lyrics_error_message(), and *out_lyrics is left untouched. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_lyrics_parse(const uint8_t* data, size_t size,
                                                         int64_t duration_ms,
                                                         iclforge_lyrics_t** out_lyrics);
ICLFORGE_C_EXPORT void iclforge_lyrics_destroy(iclforge_lyrics_t* lyrics);

/* Why the last iclforge_lyrics_parse() on THIS thread refused its bytes: a sentence for a person,
 * in storage the library owns that is good until that thread's next iclforge_lyrics_parse().
 * Empty after a parse that succeeded, and before any. */
ICLFORGE_C_EXPORT const char* iclforge_lyrics_error_message(void);

/* The file's id tags, UTF-8, "" for one it does not have (and for a NULL `lyrics`). */
ICLFORGE_C_EXPORT const char* iclforge_lyrics_title(const iclforge_lyrics_t* lyrics);
ICLFORGE_C_EXPORT const char* iclforge_lyrics_artist(const iclforge_lyrics_t* lyrics);
ICLFORGE_C_EXPORT const char* iclforge_lyrics_album(const iclforge_lyrics_t* lyrics);
ICLFORGE_C_EXPORT const char* iclforge_lyrics_author(const iclforge_lyrics_t* lyrics);
/* What the file calls the two singers of a duet (`[v1:name]`, `[v2:name]`). */
ICLFORGE_C_EXPORT const char* iclforge_lyrics_first_singer_name(const iclforge_lyrics_t* lyrics);
ICLFORGE_C_EXPORT const char* iclforge_lyrics_second_singer_name(const iclforge_lyrics_t* lyrics);

/* The file's `[length:]` in milliseconds: 0 (out-parameter untouched) when it has none, 1
 * otherwise - the has-value convention of
 * iclforge_scanned_stream_uniform_access_unit_samples(). */
ICLFORGE_C_EXPORT int iclforge_lyrics_length_ms(const iclforge_lyrics_t* lyrics,
                                               int64_t* out_length_ms);
/* The file's `[offset:]`, which is already applied to every time. */
ICLFORGE_C_EXPORT int64_t iclforge_lyrics_offset_ms(const iclforge_lyrics_t* lyrics);
/* 0 for plain text with no times at all: its lines are the words, in order, and are not
 * followed. */
ICLFORGE_C_EXPORT int iclforge_lyrics_timed(const iclforge_lyrics_t* lyrics);
/* Whether any line has a singer: the file is a duet. */
ICLFORGE_C_EXPORT int iclforge_lyrics_has_singers(const iclforge_lyrics_t* lyrics);

/* Lines, in time order and stable among equal times. An index out of range reads 0 and "". */
ICLFORGE_C_EXPORT size_t iclforge_lyrics_line_count(const iclforge_lyrics_t* lyrics);
ICLFORGE_C_EXPORT int64_t iclforge_lyrics_line_start_ms(const iclforge_lyrics_t* lyrics,
                                                       size_t line);
/* The next line's start, or for the last line the item's length, the file's `[length:]` or five
 * seconds after it starts. */
ICLFORGE_C_EXPORT int64_t iclforge_lyrics_line_end_ms(const iclforge_lyrics_t* lyrics,
                                                     size_t line);
/* The line without its tags; "" for a line that only marks a time. */
ICLFORGE_C_EXPORT const char* iclforge_lyrics_line_text(const iclforge_lyrics_t* lyrics,
                                                       size_t line);
ICLFORGE_C_EXPORT iclforge_lyrics_singer_t iclforge_lyrics_line_singer(
    const iclforge_lyrics_t* lyrics, size_t line);
/* 0 for a line with times and no word tags: no word times are invented for it. */
ICLFORGE_C_EXPORT size_t iclforge_lyrics_line_word_count(const iclforge_lyrics_t* lyrics,
                                                        size_t line);
/* A word's text keeps the spacing written after it, so a line's words joined are its text. */
ICLFORGE_C_EXPORT int64_t iclforge_lyrics_word_start_ms(const iclforge_lyrics_t* lyrics,
                                                       size_t line, size_t word);
ICLFORGE_C_EXPORT int64_t iclforge_lyrics_word_end_ms(const iclforge_lyrics_t* lyrics,
                                                     size_t line, size_t word);
ICLFORGE_C_EXPORT const char* iclforge_lyrics_word_text(const iclforge_lyrics_t* lyrics,
                                                       size_t line, size_t word);

/* Where in the lyrics a playing position is: iclforge::lyrics::LyricPosition. Stateless - a seek,
 * a pause and a stop are only a different position.
 *
 * Tagged iclforge_lyrics_position_info rather than iclforge_lyrics_position, for the reason
 * iclforge_version_info's own comment gives: the function below has that name, and GCC's -Wshadow
 * (built C++) treats it as hiding the struct's implicit constructor. */
typedef struct iclforge_lyrics_position_info {
    /* The line most recently started; 0 before the first. */
    int has_line;
    size_t line;
    /* Whether the position is before that line's end: 0 in the stretch after the last line. */
    int in_line;
    /* The word being sung, when that line is word-timed and one word spans the position. */
    int has_word;
    size_t word;
    /* How far through that word, from 0 up to but not including 1, by time. */
    double fraction;
    /* The position the answer is for: the one asked, less the delay. */
    int64_t position_ms;
} iclforge_lyrics_position_t;

/* `delay_ms` is the singer's nudge: positive shows the lyrics later. With a NULL lyrics or a NULL
 * `out`, nothing is written. */
ICLFORGE_C_EXPORT void iclforge_lyrics_position(const iclforge_lyrics_t* lyrics,
                                               int64_t position_ms, int64_t delay_ms,
                                               iclforge_lyrics_position_t* out);

/* A word against a position: sung from its end, being sung from its start, not yet sung before
 * that. A word that starts and ends together is sung from there. An index out of range is not
 * yet sung. */
ICLFORGE_C_EXPORT iclforge_lyrics_word_state_t iclforge_lyrics_word_state(
    const iclforge_lyrics_t* lyrics, size_t line, size_t word, int64_t position_ms);


/* --------------------------------------------------------------------- *
 * TrueHD and MLP: iclforge::truehd
 *
 * A lossless decoder for Dolby TrueHD (0xF8726FBA) and MLP (0xF8726FBB) streams, and an
 * encoder for both further down: the samples that come out are the samples that went in,
 * 24 bits wide, bit for bit. Declared
 * either way, like the AC-4 section above: a library built with ICLFORGE_BUILD_TRUEHD off
 * answers every function with ICLFORGE_ERROR_UNSUPPORTED (a NULL, 0 or "" where the type
 * allows), and ICLFORGE_HAS_TRUEHD (iclforge_c/version.h) says which library a program was
 * built against.
 *
 * A TrueHD stream is a sequence of access units, each opening with a 4-byte header and
 * carrying 40, 80 or 160 samples a channel by the sample rate. Container formats hand a
 * program whole access units; a bare .thd or .mlp file is split with iclforge_truehd_scan().
 * A decode takes one whole access unit at a time, header included, and keeps the state
 * (filter histories, the restart headers, the lossless check) the next one continues.
 *
 * What the C++ library does and does not read is in docs/library/truehd.md and
 * libs/truehd/ERRATA.md. In short: substreams 0 to 2 (up to eight channels) and the
 * sixteen-channel substream 3 decode; a restart header that selects noise generator 1 is
 * refused with ICLFORGE_ERROR_TRUEHD_UNSUPPORTED. The extra data after the last substream is
 * handed back as bytes, and the object audio metadata in it is read
 * (iclforge_truehd_decoded_has_object_metadata).
 *
 * Threads: a decoder, an encoder, a list of units and the handles a call returns (a decoded
 * unit, an encode's access units) are each used by one thread at a time; the library takes no
 * lock. Different handles can be used from different threads at once. A decoded unit and an
 * encode's access units own their data and do not change when the decoder or encoder that made
 * them is used again or destroyed. The sentence iclforge_truehd_decoder_last_error_detail
 * (or the encoder's) returns is good until the next call on that decoder or encoder.
 * --------------------------------------------------------------------- */

typedef struct iclforge_truehd_decoder iclforge_truehd_decoder_t;
typedef struct iclforge_truehd_units iclforge_truehd_units_t;
typedef struct iclforge_truehd_scanned_stream iclforge_truehd_scanned_stream_t;
typedef struct iclforge_truehd_decoded iclforge_truehd_decoded_t;

/* Which substreams a decode reads: iclforge::truehd::Presentation, same ordinals. Reading
 * fewer is cheaper; the PCM is the last one read. */
typedef enum iclforge_truehd_presentation {
    ICLFORGE_TRUEHD_PRESENTATION_BEST = 0, /* the highest of substreams 0 to 2 the stream has */
    ICLFORGE_TRUEHD_PRESENTATION_2CH = 1,  /* substream 0 */
    ICLFORGE_TRUEHD_PRESENTATION_6CH = 2,  /* substreams 0 and 1 */
    ICLFORGE_TRUEHD_PRESENTATION_8CH = 3,  /* substreams 0 to 2 */
    ICLFORGE_TRUEHD_PRESENTATION_ALL = 4   /* every substream, the sixteen-channel one last */
} iclforge_truehd_presentation_t;

typedef struct iclforge_truehd_decoder_config {
    iclforge_truehd_presentation_t presentation;
    /* 0 (the default): a check that fails (check nibble, CRC, parity, the lossless check of
     * a restart interval) is an error and the unit is dropped. Nonzero: the failure is
     * counted (iclforge_truehd_decoder_counters) and the unit is decoded as far as it reads. */
    int lenient;
    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_truehd_decoder_config_t;

ICLFORGE_C_EXPORT void iclforge_truehd_decoder_config_init(iclforge_truehd_decoder_config_t* config);

/* The channel meaning of a TrueHD major sync (TH spec section 14.1): what a stream tells a receiver
 * about each of its presentations. The library carries the values and does not apply them. Mirrors
 * iclforge::truehd::ChannelMeaning; all zero is what a stream that does not set them has. */
typedef struct iclforge_truehd_channel_meaning {
    int heavy_drc_start_up_gain; /* -32 to 31 */
    int drc_start_up_gain;       /* -64 to 63 */
    int twoch_control_enabled;   /* 0 or 1, as the next two */
    int sixch_control_enabled;
    int eightch_control_enabled;
    int twoch_dialogue_norm;   /* 0 to 63 */
    int twoch_mix_level;       /* 0 to 63 */
    int sixch_dialogue_norm;   /* 0 to 31 */
    int sixch_mix_level;       /* 0 to 63 */
    int sixch_source_format;   /* 0 to 31 */
    int eightch_dialogue_norm; /* 0 to 31 */
    int eightch_mix_level;     /* 0 to 63 */
    int eightch_source_format; /* 0 to 63 */
} iclforge_truehd_channel_meaning_t;

/* What the first major sync and the restart headers after it say of a stream. */
typedef struct iclforge_truehd_stream_info {
    int is_mlp; /* 0 for TrueHD, 1 for MLP (DVD-Audio) */
    uint32_t sample_rate;
    int substreams;
    /* The channels a decode of substream i delivers (the substream and the ones it builds on),
     * 0 for a substream the probe did not reach. */
    int channels[4];
    int samples_per_access_unit;
    size_t access_units; /* counted in the data given */
    int variable_rate;
    int peak_data_rate_field; /* the 15-bit field of the major sync, as written */
    int has_object_substream; /* a fourth substream, or the major sync's Atmos bit */
    size_t first_unit_offset; /* where the first access unit's header starts in the data given */
    iclforge_truehd_channel_meaning_t channel_meaning; /* all zero for MLP */
} iclforge_truehd_stream_info_t;

/* Reads the first major sync in `data` (it may start anywhere before it) and the restart headers
 * after it. `info` is left untouched on an error; ICLFORGE_ERROR_TRUEHD_BAD_SYNC when the data
 * holds no major sync. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_probe(const uint8_t* data, size_t size,
                                                          iclforge_truehd_stream_info_t* info);

/* Splits a bare stream into its access units. The data may start anywhere before the first
 * major sync; bytes between units that do not read as one are skipped and counted. A stream
 * with no unit in it is ICLFORGE_ERROR_TRUEHD_BAD_SYNC. The list holds offsets into `data`, not
 * a copy of it, so the data has to outlive any use of an offset. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_scan(const uint8_t* data, size_t size,
                                                         iclforge_truehd_units_t** out_units);
ICLFORGE_C_EXPORT void iclforge_truehd_units_destroy(iclforge_truehd_units_t* units);
ICLFORGE_C_EXPORT size_t iclforge_truehd_units_count(const iclforge_truehd_units_t* units);
/* Unit i's first byte (its 4-byte header) as an offset into the data given to scan, and its
 * length. 0 for an index out of range. */
ICLFORGE_C_EXPORT size_t iclforge_truehd_units_offset(const iclforge_truehd_units_t* units,
                                                      size_t index);
ICLFORGE_C_EXPORT size_t iclforge_truehd_units_size(const iclforge_truehd_units_t* units,
                                                    size_t index);
ICLFORGE_C_EXPORT size_t iclforge_truehd_units_skipped_bytes(const iclforge_truehd_units_t* units);

/* A scan of a whole stream: how long it is, and where a decoder can join it. A unit holds 40, 80 or
 * 160 samples, so a unit's first sample is its number times that length; a decoder can only start at
 * a unit that carries a major sync, so those units are listed ("restarts"), thinned to one every
 * `restart_spacing` units at most (0 or 1 lists every one). To reach a sample, decode from the
 * last restart at or before its unit: the restart interval is the seek granule. Unit numbers count
 * the units that read, from the first one; offsets are into the data given to create, which has to
 * outlive any use of one. A handle is read by any number of threads at once and changed by none. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_scanned_stream_create(
    const uint8_t* data, size_t size, uint64_t restart_spacing,
    iclforge_truehd_scanned_stream_t** out_stream);
ICLFORGE_C_EXPORT void iclforge_truehd_scanned_stream_destroy(
    iclforge_truehd_scanned_stream_t* stream);
ICLFORGE_C_EXPORT uint32_t
iclforge_truehd_scanned_stream_sample_rate(const iclforge_truehd_scanned_stream_t* stream);
ICLFORGE_C_EXPORT int iclforge_truehd_scanned_stream_samples_per_unit(
    const iclforge_truehd_scanned_stream_t* stream);
/* The units that read. */
ICLFORGE_C_EXPORT uint64_t
iclforge_truehd_scanned_stream_units(const iclforge_truehd_scanned_stream_t* stream);
/* Every sample the stream holds per channel: whole units less the padding the last one counts. */
ICLFORGE_C_EXPORT uint64_t
iclforge_truehd_scanned_stream_samples(const iclforge_truehd_scanned_stream_t* stream);
ICLFORGE_C_EXPORT int iclforge_truehd_scanned_stream_padding_samples(
    const iclforge_truehd_scanned_stream_t* stream);
ICLFORGE_C_EXPORT double
iclforge_truehd_scanned_stream_duration_seconds(const iclforge_truehd_scanned_stream_t* stream);
/* Bytes that were not part of a unit that read, those ahead of the first unit included, and the
 * part of them that came before the first unit (not a loss of the stream). */
ICLFORGE_C_EXPORT uint64_t
iclforge_truehd_scanned_stream_skipped_bytes(const iclforge_truehd_scanned_stream_t* stream);
ICLFORGE_C_EXPORT uint64_t
iclforge_truehd_scanned_stream_leading_bytes(const iclforge_truehd_scanned_stream_t* stream);
/* Restart i's unit number and its first byte (the unit's 4-byte header) in the data. 0 for an
 * index out of range. */
ICLFORGE_C_EXPORT size_t
iclforge_truehd_scanned_stream_restart_count(const iclforge_truehd_scanned_stream_t* stream);
ICLFORGE_C_EXPORT uint64_t iclforge_truehd_scanned_stream_restart_unit(
    const iclforge_truehd_scanned_stream_t* stream, size_t index);
ICLFORGE_C_EXPORT uint64_t iclforge_truehd_scanned_stream_restart_offset(
    const iclforge_truehd_scanned_stream_t* stream, size_t index);
/* The sample at `seconds`, rounded down; a negative time is sample 0. */
ICLFORGE_C_EXPORT uint64_t iclforge_truehd_scanned_stream_sample_at_seconds(
    const iclforge_truehd_scanned_stream_t* stream, double seconds);
/* Where to start decoding to reach `sample`: the unit number and the offset of the last restart
 * at or before the unit that holds it. ICLFORGE_ERROR_INVALID_ARGUMENT for a sample past the end
 * (the outputs are left untouched). Decode on from there; the first sample the decoder gives is
 * the unit's number times iclforge_truehd_scanned_stream_samples_per_unit. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_scanned_stream_restart_for_sample(
    const iclforge_truehd_scanned_stream_t* stream, uint64_t sample, uint64_t* out_unit,
    uint64_t* out_offset);

ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_decoder_create(
    const iclforge_truehd_decoder_config_t* config, iclforge_truehd_decoder_t** out_decoder);
ICLFORGE_C_EXPORT void iclforge_truehd_decoder_destroy(iclforge_truehd_decoder_t* decoder);
/* Forgets the stream: the next unit has to carry a major sync. */
ICLFORGE_C_EXPORT void iclforge_truehd_decoder_reset(iclforge_truehd_decoder_t* decoder);
/* For a caller that dropped input between the unit it decoded last and the next one it will
 * decode (a packet lost, bytes iclforge_truehd_scan() skipped): the decoder cannot see a missing
 * unit, so this makes every substream wait for its next restart header, as after an error.
 * The stream's major sync and the counters are kept. */
ICLFORGE_C_EXPORT void iclforge_truehd_decoder_lost_data(iclforge_truehd_decoder_t* decoder);

/* Decodes one whole access unit. On success `*out_decoded` is a new handle, or NULL when the
 * unit gave no samples yet (it came before a major sync, or before its substreams' restart
 * headers: a stream joined part way). On an error `*out_decoded` is left untouched, the
 * decoder stays usable, and the substream that failed waits for its next restart header (every
 * substream does, for a unit that does not read at all): the samples of the units in between
 * are lost, and the decode is exact again from that restart header. In lenient mode a failed
 * check is counted instead and the unit's samples can be wrong; the lossless check at the next
 * restart header says so (lossless_check_failures), and none is made for the last restart
 * interval of a stream, which no restart header follows.
 * The status is one of the ICLFORGE_ERROR_TRUEHD_* codes; iclforge_truehd_decoder_last_error_detail
 * gives the sentence that goes with it. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_decoder_decode(
    iclforge_truehd_decoder_t* decoder, const uint8_t* access_unit, size_t size,
    iclforge_truehd_decoded_t** out_decoded);

/* The sentence that goes with the status of the most recent decode: a static string, "" when
 * that decode succeeded or none has been made. */
ICLFORGE_C_EXPORT const char* iclforge_truehd_decoder_last_error_detail(
    const iclforge_truehd_decoder_t* decoder);

typedef struct iclforge_truehd_counters {
    uint64_t units;         /* given to decode() */
    uint64_t units_decoded; /* ... that gave samples */
    uint64_t units_waiting; /* ... that gave none because no restart header had come yet */
    uint64_t restarts;
    uint64_t lossless_checks_ok;
    uint64_t lossless_check_failures;
    uint64_t check_failures; /* nibble, major sync CRC, restart CRC, parity and segment CRC together */
} iclforge_truehd_counters_t;

ICLFORGE_C_EXPORT void iclforge_truehd_decoder_counters(const iclforge_truehd_decoder_t* decoder,
                                                        iclforge_truehd_counters_t* out);

/* One decoded access unit. The handle owns its samples, so it stays valid after the next
 * decode and is released with _destroy. */
ICLFORGE_C_EXPORT void iclforge_truehd_decoded_destroy(iclforge_truehd_decoded_t* decoded);
ICLFORGE_C_EXPORT uint32_t iclforge_truehd_decoded_sample_rate(const iclforge_truehd_decoded_t* decoded);
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_channels(const iclforge_truehd_decoded_t* decoded);
/* Samples a channel. */
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_samples(const iclforge_truehd_decoded_t* decoded);
/* The substream the PCM is from. */
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_substream(const iclforge_truehd_decoded_t* decoded);
/* Nonzero when a restart header was read in the substream decoded. */
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_restarted(const iclforge_truehd_decoded_t* decoded);
/* The last unit of a stream that does not end on a unit boundary carries a marker counting
 * the samples at its end that are padding. They are not in samples() or pcm(). */
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_padding_samples(const iclforge_truehd_decoded_t* decoded);
/* Interleaved, samples() x channels() values, each 24 bits wide and sign-extended into the
 * int32 (so a 16-bit stream's values are multiples of 256). NULL for a NULL handle. */
ICLFORGE_C_EXPORT const int32_t* iclforge_truehd_decoded_pcm(const iclforge_truehd_decoded_t* decoded);
/* The unit's bytes after its last substream segment, uninterpreted: `*out_size` is their count
 * (0 when the unit has none, and the return is then NULL). Valid until the handle is destroyed. */
ICLFORGE_C_EXPORT const uint8_t* iclforge_truehd_decoded_extra_data(
    const iclforge_truehd_decoded_t* decoded, size_t* out_size);
/* The speaker of channel i by the major sync's channel assignment ("L", "R", "C", "LFE",
 * "Ls", "Rs", "Lrs", "Rrs", ...), or "" when the major sync does not name the channels for this
 * channel count or the index is out of range. A static string. */
ICLFORGE_C_EXPORT const char* iclforge_truehd_decoded_channel_name(
    const iclforge_truehd_decoded_t* decoded, size_t index);

/* --- object audio metadata of a TrueHD Atmos stream --- *
 *
 * ICLFORGE_TRUEHD_PRESENTATION_ALL decodes the channels of substream 3, one an object: first the
 * programme's bed channels (or only the LFE), then the dynamic objects. Where each dynamic object
 * is comes from the object audio metadata (ETSI TS 103 420 clause 5.5) in the extra data of some
 * of the access units, about one unit in 38. The functions below read it, whichever presentation
 * is decoded. Positions hold, or move, until the next unit that carries metadata.
 *
 * Provisional: libs/truehd/ERRATA.md, questions 22 to 24 and 61 to 64. */

/* One dynamic object at one update. The position is the room-anchored one of
 * iclforge_object_placement_t: x left to right, y front to back, z floor to ceiling. */
typedef struct iclforge_truehd_object_state {
    int active; /* 0: the object is silent, and the other fields can be ignored */
    double x, y, z;
    double gain_db;
    double width, depth, height; /* 0 to 1; all 0 is a point */
    int snap;                    /* nonzero: play it from the nearest loudspeaker */
} iclforge_truehd_object_state_t;

/* Nonzero when this unit carries object audio metadata that reads. The functions after it give 0,
 * "" and an inactive object when it does not. */
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_has_object_metadata(
    const iclforge_truehd_decoded_t* decoded);
/* The channels of substream 3 before the first dynamic object, and the dynamic objects after them:
 * dynamic object i is channel object_bed_channels() + i. */
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_object_bed_channels(
    const iclforge_truehd_decoded_t* decoded);
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_dynamic_object_count(
    const iclforge_truehd_decoded_t* decoded);
/* The speaker of bed channel i ("L", "LFE", "Tfl", ...), or "" for one the metadata does not name
 * and for an index out of range. A static string. */
ICLFORGE_C_EXPORT const char* iclforge_truehd_decoded_object_bed_name(
    const iclforge_truehd_decoded_t* decoded, size_t index);
/* The updates in this unit's metadata. Update i starts at sample update_sample() counted from the
 * first sample of this unit (it can be past the unit's end), and moves the objects to their new
 * states over update_ramp() samples. */
ICLFORGE_C_EXPORT size_t iclforge_truehd_decoded_object_update_count(
    const iclforge_truehd_decoded_t* decoded);
ICLFORGE_C_EXPORT uint64_t iclforge_truehd_decoded_object_update_sample(
    const iclforge_truehd_decoded_t* decoded, size_t update);
ICLFORGE_C_EXPORT int iclforge_truehd_decoded_object_update_ramp(
    const iclforge_truehd_decoded_t* decoded, size_t update);
ICLFORGE_C_EXPORT iclforge_truehd_object_state_t iclforge_truehd_decoded_object_state(
    const iclforge_truehd_decoded_t* decoded, size_t update, size_t object);


/* --- TrueHD encoder (iclforge::truehd::Encoder) --- */

/* A lossless encoder: 1 to 8 channels of 16, 20 or 24 bit PCM at 44.1, 48, 88.2, 96, 176.4 or 192
 * kHz as a TrueHD (0xF8726FBA) stream, a 7.1 bed with up to 16 object channels as a TrueHD Atmos
 * stream, or 1 to 6 channels as an MLP (0xF8726FBB) stream. What goes in comes out of a decoder bit
 * for bit. Declared either way, like the decoder above: a library built with ICLFORGE_BUILD_TRUEHD off answers every function
 * with ICLFORGE_ERROR_UNSUPPORTED (a NULL, 0 or "" where the type allows).
 *
 * The encoder codes a restart interval at a time (128 access units, 107 ms at 48 kHz, by default), so
 * most calls to iclforge_truehd_encoder_encode() give no access unit; the ones that complete an
 * interval give all of it. iclforge_truehd_encoder_flush() codes what is held, padding the last unit
 * with zero samples that the unit's end-of-stream marker counts, and the stream is then complete. An
 * MLP stream has no such marker, so a decoder gives those zero samples back.
 *
 * The access units come back whole, one `data` run each, in stream order: a bare .thd file is the
 * runs one after another, and a container takes each as one sample. What the encoder writes, and
 * every place the specification and the streams disagree, is libs/truehd/ERRATA.md. */

typedef struct iclforge_truehd_encoder iclforge_truehd_encoder_t;
typedef struct iclforge_truehd_encoded iclforge_truehd_encoded_t;

/* How the lower presentations of a multichannel stream are made: iclforge::truehd::DownmixMode. */
typedef enum iclforge_truehd_downmix {
    /* Substream 0 carries the first two channels as they are, substream 1 the next four and
     * substream 2 the last two: how FFmpeg's encoder writes a stream. */
    ICLFORGE_TRUEHD_DOWNMIX_NONE = 0,
    /* Substream 0 carries a stereo downmix and substream 1 a 5.1 one, which the later substreams'
     * matrices undo exactly. The gains below fold the channels in. */
    ICLFORGE_TRUEHD_DOWNMIX_STANDARD = 1
} iclforge_truehd_downmix_t;

/* The stream to write: iclforge::truehd::StreamKind, same ordinals. */
typedef enum iclforge_truehd_stream_kind {
    ICLFORGE_TRUEHD_STREAM_TRUEHD = 0,
    /* MLP, the format of DVD-Audio: 1 to 6 channels in one substream. A configuration that asks for
     * a downmix, a stereo mode, a channel meaning or objects with it is refused. FFmpeg's MLP
     * streams declare a peak rate of 9 600 000. */
    ICLFORGE_TRUEHD_STREAM_MLP = 1
} iclforge_truehd_stream_kind_t;

/* How the object channels relate to the 7.1 bed: iclforge::truehd::ObjectLayout, same ordinals. */
typedef enum iclforge_truehd_object_layout {
    /* The caller gives the bed and the objects: 8 + object channels values a frame. */
    ICLFORGE_TRUEHD_OBJECTS_INDEPENDENT = 0,
    /* The caller gives the objects alone, 9 to 16 of them, and the encoder makes the bed: the first
     * eight objects with the others mixed in by a fixed render. No downmix with it. */
    ICLFORGE_TRUEHD_OBJECTS_BED_MATRICES = 1
} iclforge_truehd_object_layout_t;

/* The object channels of a TrueHD Atmos stream: a programme of dynamic objects, with or without an
 * LFE channel. Provisional (libs/truehd/ERRATA.md, entries 61 to 64): no decoder outside this
 * project has been recorded to read the objects of a stream written here. The research settings of
 * the C++ encoder's object matrices are in C++ only. */
typedef struct iclforge_truehd_atmos_config {
    int channels; /* 1 to 16, the LFE included */
    /* Nonzero (the default): the first object channel is the LFE, which has no position. */
    int lfe;
    iclforge_truehd_object_layout_t layout;
    int dialogue_norm; /* 0 to 31, of the object presentation */
    int mix_level;     /* 0 to 63 */
    /* Nonzero (the default): write the placements given to iclforge_truehd_encoder_place_objects()
     * into the stream as object audio metadata, every 1536 samples. */
    int emit_object_metadata;
    /* 0 (the default): the objects are lossless, and a stream that does not fit its rate is an error
     * as for any other. 1 to 16: the object channels give up low bits, one at a time and at most
     * this many, where the stream does not fit. The bed stays lossless, the objects do not. */
    int max_shape_bits;
    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_truehd_atmos_config_t;

/* 12 channels with the LFE first, independent of the bed, with metadata. */
ICLFORGE_C_EXPORT void iclforge_truehd_atmos_config_init(iclforge_truehd_atmos_config_t* config);

typedef struct iclforge_truehd_encoder_config {
    iclforge_truehd_stream_kind_t kind;
    uint32_t sample_rate; /* 44100, 48000, 88200, 96000, 176400 or 192000 */
    int channels;         /* 1 to 8 (1 to 6 for MLP), without the object channels */
    /* The width of the PCM given to encode(): 16, 20 or 24. A sample is a signed integer of this
     * many bits, not left-justified. */
    int bits;
    /* The 13-bit channel assignment (TH spec section 13.1) naming the speakers in the order of the
     * PCM's channels; 0 picks iclforge_truehd_default_channel_assignment(channels). */
    uint32_t channel_assignment;
    /* Access units between restart headers: 1, or at least 8. */
    int restart_interval_units;
    /* Access units between major syncs: 0 (the default) puts one at every restart header, or a
     * multiple of restart_interval_units. */
    int major_sync_interval_units;
    /* The rate the stream is declared not to exceed, bits per second (18 000 000 is Blu-ray's). */
    uint32_t peak_data_rate_bps;
    /* 0: a stream that cannot be sent within the peak rate and the 75 ms of TH spec section 18 is
     * ICLFORGE_ERROR_TRUEHD_ENCODE_RATE_EXCEEDED. Nonzero: it is written, and counted in the
     * stats' rate_violations. */
    int allow_rate_violations;
    /* The bitrate the stream is held to over any 75 ms, bits per second; 0 is the peak rate. */
    uint32_t target_bitrate_bps;
    iclforge_truehd_downmix_t downmix;
    /* The gains the standard downmix folds in, linear (0.7071 is -3 dB): C into L and R, Ls into L
     * and Rs into R, LFE into L and R, and Lrs into Ls and Rrs into Rs. */
    double downmix_centre;
    double downmix_surround;
    double downmix_lfe;
    double downmix_rear_to_surround;
    /* The 2 channel mode the stream declares: 0 stereo, 1 Lt/Rt matrix encoded, 2 headphone. */
    unsigned stereo_mode;
    /* Written into every major sync of a TrueHD stream. */
    iclforge_truehd_channel_meaning_t channel_meaning;
    /* The object channels of a TrueHD Atmos stream, or NULL (the default) for none. With them,
     * `channels` is 8 (L R C LFE Ls Rs Lrs Rrs) and the rate is 48, 96 or 192 kHz. Read by
     * _create() and _refusal_reason() only; it does not have to outlive the call. */
    const iclforge_truehd_atmos_config_t* atmos;
    /* The largest FIR prediction order tried, 0 (prediction off) to 8. */
    int max_fir_order;
    /* Nonzero: decorrelate channel pairs with a primitive matrix where that makes the stream smaller. */
    int matrix_search;
    /* Nonzero: decode every access unit with the library's decoder as it is written and compare it
     * with the input; ICLFORGE_ERROR_TRUEHD_ENCODE_VERIFY_FAILED if it differs. Costs about as much
     * again as the encode. */
    int verify;
    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_truehd_encoder_config_t;

/* The defaults of iclforge::truehd::EncoderConfig{}: 48 kHz stereo, 24 bit, the default assignment,
 * 128-unit restart intervals with a major sync in each, 18 Mbit/s, no downmix, -3 dB gains (LFE
 * off), no channel meaning, no Atmos, FIR order 8, the matrix search on, no verification. */
ICLFORGE_C_EXPORT void iclforge_truehd_encoder_config_init(iclforge_truehd_encoder_config_t* config);

/* The default channel assignment for a channel count (mono C, stereo L R, 3.0, 4.0, 5.0, 5.1, 6.0
 * and 7.1 without LFE as 6 channels, 7.1 as 8), or 0 for a count with none. */
ICLFORGE_C_EXPORT uint32_t iclforge_truehd_default_channel_assignment(int channels);

/* The sentence iclforge_truehd_encoder_create() would fail with for this configuration, or "" if it
 * would not. A static string. */
ICLFORGE_C_EXPORT const char* iclforge_truehd_encoder_refusal_reason(
    const iclforge_truehd_encoder_config_t* config);

/* ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG for a configuration the encoder does not write;
 * `*out_encoder` is left untouched on an error. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_encoder_create(
    const iclforge_truehd_encoder_config_t* config, iclforge_truehd_encoder_t** out_encoder);
ICLFORGE_C_EXPORT void iclforge_truehd_encoder_destroy(iclforge_truehd_encoder_t* encoder);

/* Where the dynamic objects are from the next sample given to encode() on. `count` is the object
 * channels less the LFE, and placements[i] belongs to object channel i, or i + 1 with an LFE. The
 * metadata has a step every 1536 samples, and each step takes the last placements given at or before
 * its first sample; the objects move to them over those 1536 samples. Before the first call every
 * object is where iclforge_object_placement_init() puts it. A gain of 0 is a silent object.
 *
 * ICLFORGE_ERROR_INVALID_ARGUMENT for an encoder with no objects or that writes no metadata,
 * another count, a value that is not finite, a negative gain, or a non-zero lfe_send (the LFE of a
 * TrueHD stream is a channel of its own). */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_encoder_place_objects(
    iclforge_truehd_encoder_t* encoder, const iclforge_object_placement_t* placements, size_t count);

/* The values in one frame of the PCM encode() takes: config.channels, and with objects the object
 * channels after them, or the object channels alone with ICLFORGE_TRUEHD_OBJECTS_BED_MATRICES. */
ICLFORGE_C_EXPORT int iclforge_truehd_encoder_input_channels(
    const iclforge_truehd_encoder_t* encoder);

/* Takes interleaved PCM, `frames` x iclforge_truehd_encoder_input_channels() values, and writes the access units that are
 * complete to `*out_encoded`: a new handle, or NULL when none is yet (the usual answer). On an error
 * `*out_encoded` is left untouched. ICLFORGE_ERROR_TRUEHD_ENCODE_BAD_INPUT (a sample outside the
 * range of `bits`) is found before anything is kept and leaves the encoder as it was; after any
 * other error the encoder's stream state is not defined and it should be destroyed. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_encoder_encode(
    iclforge_truehd_encoder_t* encoder, const int32_t* pcm, size_t frames,
    iclforge_truehd_encoded_t** out_encoded);

/* Codes what is held and ends the stream; as encode() otherwise. The encoder starts a new stream if
 * it is given more input afterwards. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_encoder_flush(
    iclforge_truehd_encoder_t* encoder, iclforge_truehd_encoded_t** out_encoded);

/* The sentence that goes with the status of the most recent encode() or flush(): a static string, ""
 * when that call succeeded or none has been made. */
ICLFORGE_C_EXPORT const char* iclforge_truehd_encoder_last_error_detail(
    const iclforge_truehd_encoder_t* encoder);

/* The samples per channel in a full access unit (40 at 44.1 and 48 kHz, 80 at 88.2 and 96, 160 at
 * 176.4 and 192), and the substreams the configuration writes. 0 for a NULL encoder. */
ICLFORGE_C_EXPORT int iclforge_truehd_encoder_samples_per_access_unit(
    const iclforge_truehd_encoder_t* encoder);
ICLFORGE_C_EXPORT int iclforge_truehd_encoder_substreams(const iclforge_truehd_encoder_t* encoder);

/* Tagged iclforge_truehd_encoder_stats_info rather than iclforge_truehd_encoder_stats, for the reason
 * iclforge_version_info's comment gives: the function below has that name. */
typedef struct iclforge_truehd_encoder_stats_info {
    uint64_t access_units;
    uint64_t restart_intervals;
    uint64_t input_samples; /* per channel */
    uint64_t bytes;
    uint64_t rate_violations;
    uint32_t max_unit_bytes;
    uint64_t max_unit_rate_bps; /* the largest rate any unit would need to arrive at over its own duration */
    uint64_t matrices_used;
    uint64_t downmix_reduced_intervals; /* intervals whose downmix gains were lowered to fit 24 bits */
    uint64_t verified_units;
    /* The least time to spare of any unit at the declared peak rate, in microseconds. */
    int64_t min_headroom_us;
} iclforge_truehd_encoder_stats_t;

ICLFORGE_C_EXPORT void iclforge_truehd_encoder_stats(const iclforge_truehd_encoder_t* encoder,
                                                     iclforge_truehd_encoder_stats_t* out);

/* What the encoder did to the objects of a TrueHD Atmos stream; all zero without them. */
typedef struct iclforge_truehd_atmos_stats {
    /* ICLFORGE_TRUEHD_OBJECTS_BED_MATRICES: intervals whose mix into the bed was lowered to fit. */
    uint64_t mix_reduced_intervals;
    /* Intervals whose objects gave up bits (max_shape_bits), and the most bits any gave up. */
    uint64_t shaped_intervals;
    int shaped_bits;
} iclforge_truehd_atmos_stats_t;

ICLFORGE_C_EXPORT void iclforge_truehd_encoder_atmos_stats(const iclforge_truehd_encoder_t* encoder,
                                                           iclforge_truehd_atmos_stats_t* out);

/* The access units one encode() or flush() completed. The handle owns their bytes, so they stay
 * valid until it is destroyed; an index out of range gives 0 or NULL. */
ICLFORGE_C_EXPORT void iclforge_truehd_encoded_destroy(iclforge_truehd_encoded_t* encoded);
ICLFORGE_C_EXPORT size_t iclforge_truehd_encoded_count(const iclforge_truehd_encoded_t* encoded);
/* One access unit, whole, from its 4-byte header. */
ICLFORGE_C_EXPORT const uint8_t* iclforge_truehd_encoded_data(const iclforge_truehd_encoded_t* encoded,
                                                              size_t index);
ICLFORGE_C_EXPORT size_t iclforge_truehd_encoded_size(const iclforge_truehd_encoded_t* encoded,
                                                      size_t index);
/* The samples per channel the unit holds, padding included. */
ICLFORGE_C_EXPORT int iclforge_truehd_encoded_samples(const iclforge_truehd_encoded_t* encoded,
                                                      size_t index);
/* The zero samples the last unit was filled up with (a TrueHD unit's marker counts them); 0 for
 * every other. */
ICLFORGE_C_EXPORT int iclforge_truehd_encoded_padding_samples(
    const iclforge_truehd_encoded_t* encoded, size_t index);
/* Nonzero when the unit opens with a major sync (the first of a restart interval): the units a
 * container marks as sync samples. */
ICLFORGE_C_EXPORT int iclforge_truehd_encoded_has_major_sync(
    const iclforge_truehd_encoded_t* encoded, size_t index);

/* --- TrueHD metadata edits (iclforge::truehd::edit_channel_meaning) --- */

/* The fields of iclforge_truehd_channel_meaning_t an edit sets, as bits to combine. */
typedef enum iclforge_truehd_meaning_field {
    ICLFORGE_TRUEHD_MEANING_HEAVY_DRC_START_UP_GAIN = 1 << 0,
    ICLFORGE_TRUEHD_MEANING_DRC_START_UP_GAIN = 1 << 1,
    ICLFORGE_TRUEHD_MEANING_TWOCH_CONTROL_ENABLED = 1 << 2,
    ICLFORGE_TRUEHD_MEANING_SIXCH_CONTROL_ENABLED = 1 << 3,
    ICLFORGE_TRUEHD_MEANING_EIGHTCH_CONTROL_ENABLED = 1 << 4,
    ICLFORGE_TRUEHD_MEANING_TWOCH_DIALOGUE_NORM = 1 << 5,
    ICLFORGE_TRUEHD_MEANING_TWOCH_MIX_LEVEL = 1 << 6,
    ICLFORGE_TRUEHD_MEANING_SIXCH_DIALOGUE_NORM = 1 << 7,
    ICLFORGE_TRUEHD_MEANING_SIXCH_MIX_LEVEL = 1 << 8,
    ICLFORGE_TRUEHD_MEANING_SIXCH_SOURCE_FORMAT = 1 << 9,
    ICLFORGE_TRUEHD_MEANING_EIGHTCH_DIALOGUE_NORM = 1 << 10,
    ICLFORGE_TRUEHD_MEANING_EIGHTCH_MIX_LEVEL = 1 << 11,
    ICLFORGE_TRUEHD_MEANING_EIGHTCH_SOURCE_FORMAT = 1 << 12
} iclforge_truehd_meaning_field_t;

typedef struct iclforge_truehd_edit_summary {
    size_t units;           /* access units read */
    size_t major_syncs;     /* ... that carry a major sync, each rewritten */
    size_t changed;         /* major syncs whose bytes the edit changed */
    size_t distinct_before; /* the different channel meanings the stream had */
    size_t skipped_bytes;   /* bytes that did not read as an access unit, left as they are */
    iclforge_truehd_channel_meaning_t before; /* of the first major sync */
    iclforge_truehd_channel_meaning_t after;
} iclforge_truehd_edit_summary_t;

/* Changes the channel meaning of a finished TrueHD stream in place: the fields of `values` that
 * `fields` names, in every major sync, with each one's CRC made again. No other byte changes, so a
 * decoder gives the same samples. `summary` may be NULL. `fields` 0 changes nothing and reports.
 *
 * Nothing is changed on an error: ICLFORGE_ERROR_TRUEHD_BAD_PARAMETER for a value its field cannot
 * hold (iclforge_truehd_channel_meaning_problem() names it), ICLFORGE_ERROR_TRUEHD_BAD_SYNC for data
 * with no TrueHD stream, and ICLFORGE_ERROR_TRUEHD_UNSUPPORTED for MLP, which has no such fields.
 * ICLFORGE_ERROR_INVALID_ARGUMENT for a bit in `fields` that names no field. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_edit_channel_meaning(
    uint8_t* stream, size_t size, uint32_t fields, const iclforge_truehd_channel_meaning_t* values,
    iclforge_truehd_edit_summary_t* summary);

/* A sentence that names the first of the fields named in `fields` whose value it cannot hold, with
 * its range, or "" when all of them fit. A static string. */
ICLFORGE_C_EXPORT const char* iclforge_truehd_channel_meaning_problem(
    uint32_t fields, const iclforge_truehd_channel_meaning_t* values);

/* --- containers (iclforge::containers) ------------------------------------------------ *
 *
 * Matroska, MP4 and MPEG-2 transport stream files, with one audio track of coded frames, and IEC
 * 61937 bursts. A frame is one access unit and is not read or changed: AC-3 and E-AC-3 units come
 * from iclforge_scan() or the encoders, AC-4 in an MP4 is the raw frame
 * (iclforge_ac4_encoded_frame_data()) and in a transport stream the sync frame
 * (iclforge_ac4_sync_frame()), and TrueHD units come from iclforge_truehd_scan() or its encoder.
 *
 * Each of the three containers is optional in a build of this library, and a call for one that is
 * not in it returns ICLFORGE_ERROR_UNSUPPORTED. HLS and DASH manifests, IAMF, and reading a file
 * through a callback stay in C++. */

typedef enum iclforge_container {
    ICLFORGE_CONTAINER_MATROSKA = 0,
    ICLFORGE_CONTAINER_MP4 = 1, /* a whole file, with its sample table */
    /* An initialization segment and media segments (CMAF). A reader takes both forms as either. */
    ICLFORGE_CONTAINER_FRAGMENTED_MP4 = 2,
    ICLFORGE_CONTAINER_MPEGTS = 3,
    /* Blu-ray's 192-byte packets. A reader finds the packet size and takes both forms as either. */
    ICLFORGE_CONTAINER_M2TS = 4
} iclforge_container_t;

typedef enum iclforge_container_codec {
    ICLFORGE_CONTAINER_CODEC_AC3 = 0,
    ICLFORGE_CONTAINER_CODEC_EAC3 = 1,
    ICLFORGE_CONTAINER_CODEC_AC4 = 2, /* no Matroska: it has no identifier for AC-4 */
    ICLFORGE_CONTAINER_CODEC_TRUEHD = 3,
    ICLFORGE_CONTAINER_CODEC_MLP = 4, /* Matroska only */
    ICLFORGE_CONTAINER_CODEC_OTHER = 5
} iclforge_container_codec_t;

/* The track to write. The pointers are read during the call that takes the structure. */
typedef struct iclforge_container_track {
    iclforge_container_codec_t codec;
    /* Matroska only: the CodecID to write in place of the codec's own, which
     * ICLFORGE_CONTAINER_CODEC_OTHER needs. NULL for none. */
    const char* codec_id;
    uint32_t sample_rate;
    int channels;
    uint32_t samples_per_frame;
    /* MP4 only: the units of a second that samples_per_frame counts in. 0 is the sample rate. An
     * AC-4 stream takes both from iclforge_ac4_media_timing(). */
    uint32_t timescale;
    uint32_t bit_depth;   /* Matroska only; 0 writes none */
    const char* language; /* ISO 639-2; NULL is "und". Not written to a transport stream. */
    /* MP4 only, and needed there: the payload of the codec's configuration box. See
     * iclforge_scanned_stream_codec_config(), iclforge_ac4_build_dac4() and
     * iclforge_truehd_codec_config(). */
    const uint8_t* codec_config;
    size_t codec_config_size;
    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_container_track_t;

/* E-AC-3, 48 kHz, 2 channels, 1536 samples a frame. */
ICLFORGE_C_EXPORT void iclforge_container_track_init(iclforge_container_track_t* track);

/* Which registry a transport stream names its codec by. iclforge::containers::mpegts's
 * BroadcastProfile, same ordinals. */
typedef enum iclforge_ts_profile {
    ICLFORGE_TS_PROFILE_DVB = 0,   /* AC-3, E-AC-3 and AC-4 */
    ICLFORGE_TS_PROFILE_ATSC = 1,  /* AC-3 and E-AC-3 */
    ICLFORGE_TS_PROFILE_BLURAY = 2 /* AC-3, E-AC-3 and TrueHD */
} iclforge_ts_profile_t;

/* An independent substream 1 to 3 beside the main programme. Mirrors
 * iclforge::containers::mpegts::SubstreamService. */
typedef struct iclforge_ts_substream_service {
    int present;
    int bsmod;
    int bsmod_present;
    int acmod;
    int lfe;
    int dsurmod;
    int mix_metadata;       /* DVB only */
    int substream_priority; /* ATSC only */
} iclforge_ts_substream_service_t;

/* What the AC-3 or E-AC-3 descriptor of a transport stream says of the service: values of the bit
 * stream, and what an operator decides (full_service and those after it). Mirrors
 * iclforge::containers::mpegts::ServiceInfo. */
typedef struct iclforge_ts_service {
    int bsmod;
    int bsmod_present;
    int acmod;
    int lfe;
    int channels;
    int bsid;
    int dsurmod;
    int bit_rate_code;    /* AC-3 only: the index of the bit rate in A/52 Table 5.18 */
    int sample_rate_code; /* fscod */
    int mix_metadata;     /* E-AC-3 only */
    int independent_substreams; /* bit n: independent substream n is in the stream */
    iclforge_ts_substream_service_t associated_substreams[3]; /* substreams 1, 2 and 3 */
    int full_service;                                         /* 0 or 1; -1 derives it from bsmod */
    int mainid;                                               /* 0 to 7; -1 writes none */
    int priority; /* ATSC, with a mainid: 1 primary, 2 other, 3 not specified */
    int asvc;     /* 0 to 255, for an associated service; -1 writes none */
} iclforge_ts_service_t;

/* A complete main service in stereo. */
ICLFORGE_C_EXPORT void iclforge_ts_service_init(iclforge_ts_service_t* service);

/* iclforge_ts_service_init(), then the values that a scan read from an AC-3 or E-AC-3 stream. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_ts_service_from_scan(
    const iclforge_scanned_stream_t* stream, iclforge_ts_service_t* service);

typedef struct iclforge_mux_options {
    /* Matroska and MP4: the program named as the writer. NULL is "iclforge". */
    const char* writing_app;
    /* Matroska: the length of a cluster in milliseconds. */
    uint32_t cluster_ms;
    /* MP4, the whole file only: an edit list that plays `edit_duration` from `edit_start`, both in
     * the units of the track's timescale. It leaves out an encoder's delay and padding. */
    int has_edit;
    uint64_t edit_start;
    uint64_t edit_duration;
    /* Fragmented MP4: the frames in a segment. A segment starts with a keyframe, so this is the
     * least that one holds. */
    uint32_t frames_per_fragment;
    /* Fragmented MP4: the 'ceao' brand of ETSI TS 103 420, for E-AC-3 with Atmos objects. */
    int object_audio_brand;
    /* Fragmented MP4: more compatible brands of four characters, with commas between them. NULL for
     * none. */
    const char* brands;
    /* Transport streams. */
    iclforge_ts_profile_t ts_profile;
    uint16_t ts_program_number;
    uint16_t ts_transport_stream_id;
    uint16_t ts_pmt_pid;
    uint16_t ts_audio_pid;
    uint32_t ts_psi_repeat;               /* the units between two programme maps; 0 is each 100 ms */
    const iclforge_ts_service_t* service; /* NULL is iclforge_ts_service_init()'s */
    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_mux_options_t;

/* The defaults for one container. ICLFORGE_CONTAINER_M2TS has the Blu-ray profile and PIDs. */
ICLFORGE_C_EXPORT void iclforge_mux_options_init(iclforge_mux_options_t* options,
                                                 iclforge_container_t container);

/* Writes `frame_count` frames to one file. `options` may be NULL for the defaults.
 *
 * `key_frames` has one byte for each frame, nonzero where a decoder can start. With NULL, each
 * TrueHD or MLP unit that has a major sync is a keyframe, and each frame of another codec. That is
 * right for AC-3 and E-AC-3. An AC-4 stream with frames that are not I-frames needs the array.
 *
 * A fragmented MP4 is the initialization segment and then each media segment. The errors are
 * ICLFORGE_ERROR_MUX_*. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_mux(
    iclforge_container_t container, const iclforge_container_track_t* track,
    const iclforge_mux_options_t* options, const uint8_t* const* frames, const size_t* frame_sizes,
    size_t frame_count, const uint8_t* key_frames, iclforge_bytes_t** out_file);

/* A writer that takes the frames one at a time and holds a second of them or less. Its bytes, in
 * order, are a playable file. ICLFORGE_CONTAINER_MP4 needs all the frames for its table, and is
 * ICLFORGE_ERROR_MUX_INVALID_OPTIONS here; use ICLFORGE_CONTAINER_FRAGMENTED_MP4. A writer must be
 * used by one thread at a time. */
typedef struct iclforge_muxer iclforge_muxer_t;

ICLFORGE_C_EXPORT iclforge_status_t iclforge_muxer_create(
    iclforge_container_t container, const iclforge_container_track_t* track,
    const iclforge_mux_options_t* options, iclforge_muxer_t** out_muxer);
ICLFORGE_C_EXPORT void iclforge_muxer_destroy(iclforge_muxer_t* muxer);

/* The bytes to write before any others: Matroska's header, or the initialization segment of a
 * fragmented MP4. Empty for a transport stream. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_muxer_header(const iclforge_muxer_t* muxer,
                                                          iclforge_bytes_t** out_bytes);

/* Adds a frame and returns the bytes that are now complete: a cluster, a media segment or some
 * packets. They are often empty. `key_frame` is 0, 1, or -1 for what iclforge_mux() does with no
 * `key_frames`. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_muxer_push(iclforge_muxer_t* muxer,
                                                        const uint8_t* frame, size_t frame_size,
                                                        int key_frame,
                                                        iclforge_bytes_t** out_bytes);

/* ICLFORGE_CONTAINER_M2TS with TrueHD only: a frame of the AC-3 core that a disc carries beside it,
 * 1536 samples at 48 kHz. Push each one before the TrueHD unit that plays when it starts. Others
 * return ICLFORGE_ERROR_MUX_NO_CORE. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_muxer_push_core(iclforge_muxer_t* muxer,
                                                             const uint8_t* frame,
                                                             size_t frame_size);

/* The bytes that end the file. Call it once, after the last frame. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_muxer_finish(iclforge_muxer_t* muxer,
                                                          iclforge_bytes_t** out_bytes);

/* The configuration box payload ('dac3' or 'dec3') of a scanned stream, for
 * iclforge_container_track_t::codec_config. It has the Atmos extension when the stream has
 * objects. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_scanned_stream_codec_config(
    const iclforge_scanned_stream_t* stream, iclforge_bytes_t** out_payload);

/* The same for TrueHD ('dmlp'), from the first major sync in `data`. The error is that of
 * iclforge_truehd_probe(). MLP has no MP4 form: ICLFORGE_ERROR_TRUEHD_UNSUPPORTED. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_truehd_codec_config(const uint8_t* data, size_t size,
                                                                 iclforge_bytes_t** out_payload);

/* --- reading --- */

typedef struct iclforge_demux_options {
    /* The track to read: a Matroska track number, an MP4 track ID or the PID of a transport stream.
     * 0 takes the first audio track of a codec that `codecs` permits. */
    uint64_t track;
    /* Which codecs track 0 can take: bit n for the iclforge_container_codec_t with that value. MLP
     * goes with TrueHD. 0 is all of them. */
    uint32_t codecs;
    /* Transport streams: the programme. 0 is the first one with a stream that can be read. */
    uint16_t program_number;
    /* The keys for encrypted tracks, as the text of a key file (docs/library/muxing-and-sinks.md).
     * NULL for none. Read during the call that takes the structure. */
    const char* keys;
    size_t keys_size;
    uint64_t reserved[ICLFORGE_CONFIG_RESERVED_WORDS];
} iclforge_demux_options_t;

/* All zero, which is the first track that can be read and no keys. */
ICLFORGE_C_EXPORT void iclforge_demux_options_init(iclforge_demux_options_t* options);

/* What a file says of its audio track and of the others. The object belongs to the reader that gave
 * it. */
typedef struct iclforge_container_contents iclforge_container_contents_t;

typedef struct iclforge_container_track_info {
    iclforge_container_codec_t codec;
    uint64_t track;       /* as iclforge_demux_options_t::track */
    uint32_t sample_rate; /* 0 in a transport stream, which does not say, as the next */
    int channels;
    uint32_t timescale;       /* MP4 only */
    uint32_t movie_timescale; /* MP4 only: the units of an edit's duration */
    int encrypted;            /* the track was encrypted, and its frames are decrypted */
    /* Transport streams only. */
    uint16_t program_number;
    uint16_t pmt_pid;
    int stream_type;
    int packet_size; /* 188, 192 or 204 */
    /* A later programme map replaced the stream with one of another codec or another language, and
     * the payloads stop there. */
    int codec_changed;
    int language_changed;
} iclforge_container_track_info_t;

ICLFORGE_C_EXPORT iclforge_status_t iclforge_container_contents_track(
    const iclforge_container_contents_t* contents, iclforge_container_track_info_t* info);
/* The codec as the file names it ("A_EAC3", "ec-3"), "" in a transport stream; and the language,
 * "" when a transport stream has none. Both live as long as `contents`. */
ICLFORGE_C_EXPORT const char* iclforge_container_contents_codec_id(
    const iclforge_container_contents_t* contents);
ICLFORGE_C_EXPORT const char* iclforge_container_contents_language(
    const iclforge_container_contents_t* contents);
/* MP4: the payload of the codec's configuration box, as stored. NULL and 0 when there is none. */
ICLFORGE_C_EXPORT const uint8_t* iclforge_container_contents_codec_config(
    const iclforge_container_contents_t* contents, size_t* out_size);

/* One entry of an MP4 track's edit list. */
typedef struct iclforge_container_edit {
    uint64_t duration;  /* in the movie's timescale */
    int64_t media_time; /* in the track's timescale; -1 plays nothing */
    double media_rate;
} iclforge_container_edit_t;

ICLFORGE_C_EXPORT size_t iclforge_container_contents_edit_count(
    const iclforge_container_contents_t* contents);
ICLFORGE_C_EXPORT iclforge_status_t iclforge_container_contents_edit(
    const iclforge_container_contents_t* contents, size_t index, iclforge_container_edit_t* edit);

/* The service that a transport stream's AC-3 or E-AC-3 descriptor states. Returns 1, or 0 with
 * `service` untouched when there is no descriptor. A descriptor does not hold the exact acmod,
 * channels, lfe and dsurmod: iclforge_scan() reads those from the stream. */
ICLFORGE_C_EXPORT int iclforge_container_contents_service(
    const iclforge_container_contents_t* contents, iclforge_ts_service_t* service);

typedef enum iclforge_container_track_kind {
    ICLFORGE_CONTAINER_TRACK_AUDIO = 0,
    ICLFORGE_CONTAINER_TRACK_VIDEO = 1,
    ICLFORGE_CONTAINER_TRACK_TEXT = 2,
    ICLFORGE_CONTAINER_TRACK_OTHER = 3
} iclforge_container_track_kind_t;

/* A track that was not read, 64 at most. Of a transport stream, only the ones that can be. */
typedef struct iclforge_container_other_track {
    uint64_t track;
    iclforge_container_track_kind_t kind;
    iclforge_container_codec_t codec;
    int encrypted;
} iclforge_container_other_track_t;

ICLFORGE_C_EXPORT size_t iclforge_container_contents_other_count(
    const iclforge_container_contents_t* contents);
ICLFORGE_C_EXPORT iclforge_status_t iclforge_container_contents_other(
    const iclforge_container_contents_t* contents, size_t index,
    iclforge_container_other_track_t* other);
ICLFORGE_C_EXPORT const char* iclforge_container_contents_other_codec_id(
    const iclforge_container_contents_t* contents, size_t index);
ICLFORGE_C_EXPORT const char* iclforge_container_contents_other_language(
    const iclforge_container_contents_t* contents, size_t index);

/* A file read in one call. */
typedef struct iclforge_demuxed iclforge_demuxed_t;

/* Reads the frames of one track. They point into `file` where they can, so `file` must live as long
 * as the result. `options` may be NULL. `out_detail` may be NULL: on an error of
 * ICLFORGE_ERROR_DEMUX_* it gets a sentence, which names the track, the scheme and the key ID for
 * one that is encrypted.
 *
 * A Matroska or MP4 frame is one access unit. A transport stream gives the payloads of its PES
 * packets, which can hold a part of a unit or several: put them together in order, and split the
 * result with iclforge_scan() or iclforge_truehd_scan(). A Matroska file or a transport stream that
 * stops in the middle gives the frames before the cut. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_demux(iclforge_container_t container,
                                                   const uint8_t* file, size_t file_size,
                                                   const iclforge_demux_options_t* options,
                                                   iclforge_demuxed_t** out_demuxed,
                                                   iclforge_bytes_t** out_detail);
ICLFORGE_C_EXPORT void iclforge_demuxed_destroy(iclforge_demuxed_t* demuxed);
ICLFORGE_C_EXPORT size_t iclforge_demuxed_frame_count(const iclforge_demuxed_t* demuxed);
/* Frame `index` and its size; NULL and 0 for an index out of range. */
ICLFORGE_C_EXPORT const uint8_t* iclforge_demuxed_frame(const iclforge_demuxed_t* demuxed,
                                                        size_t index, size_t* out_size);
ICLFORGE_C_EXPORT const iclforge_container_contents_t* iclforge_demuxed_contents(
    const iclforge_demuxed_t* demuxed);

/* A reader that takes the file in pieces of any size and does not hold it. An MP4 with its index at
 * the end is ICLFORGE_ERROR_DEMUX_INDEX_AT_END here, and iclforge_demux() reads it. Of the
 * other tracks of an MP4, this reader lists the encrypted ones alone. A reader must be used by one
 * thread at a time. */
typedef struct iclforge_demuxer iclforge_demuxer_t;

ICLFORGE_C_EXPORT iclforge_status_t iclforge_demuxer_create(iclforge_container_t container,
                                                            const iclforge_demux_options_t* options,
                                                            iclforge_demuxer_t** out_demuxer);
ICLFORGE_C_EXPORT void iclforge_demuxer_destroy(iclforge_demuxer_t* demuxer);

/* Reads the next piece. The frames that are now complete replace those of the call before. On an
 * error they are the ones before the fault. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_demuxer_push(iclforge_demuxer_t* demuxer,
                                                          const uint8_t* data, size_t size);
/* Call it once, at the end of the file. It can complete a last payload of a transport stream. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_demuxer_finish(iclforge_demuxer_t* demuxer);

/* The frames of the last push or finish; they live until the next. */
ICLFORGE_C_EXPORT size_t iclforge_demuxer_frame_count(const iclforge_demuxer_t* demuxer);
ICLFORGE_C_EXPORT const uint8_t* iclforge_demuxer_frame(const iclforge_demuxer_t* demuxer,
                                                        size_t index, size_t* out_size);
/* NULL until the file has said what the track is. The next push or finish can change it. */
ICLFORGE_C_EXPORT const iclforge_container_contents_t* iclforge_demuxer_contents(
    const iclforge_demuxer_t* demuxer);
/* The sentence for the last error, as iclforge_demux()'s `out_detail`; "" when there is none. It
 * lives until the next call. */
ICLFORGE_C_EXPORT const char* iclforge_demuxer_detail(const iclforge_demuxer_t* demuxer);

/* --- IEC 61937 bursts --- */

/* The coded stream in the shape of 16-bit stereo PCM, for S/PDIF or HDMI. The values are the data
 * types of IEC 61937. */
typedef enum iclforge_burst_type {
    ICLFORGE_BURST_AC3 = 0x01,       /* one syncframe a burst, at the sample rate */
    ICLFORGE_BURST_EAC3 = 0x15,      /* 1536 samples a burst, at 4 times the sample rate */
    ICLFORGE_BURST_TRUEHD = 0x16,    /* MAT frames of 24 access units, at 8 channels of 192 kHz */
    ICLFORGE_BURST_AC4 = 0x18,       /* one sync frame a burst */
    ICLFORGE_BURST_AC4_HBR4 = 0x38,  /* ... at 4 times the rate */
    ICLFORGE_BURST_AC4_HBR16 = 0x58, /* ... at 16 times the rate */
    ICLFORGE_BURST_AC4_LD = 0x78     /* ... low delay, at 48 kHz only */
} iclforge_burst_type_t;

typedef struct iclforge_burst_packer iclforge_burst_packer_t;

ICLFORGE_C_EXPORT iclforge_status_t iclforge_burst_packer_create(
    iclforge_burst_type_t type, iclforge_burst_packer_t** out_packer);
ICLFORGE_C_EXPORT void iclforge_burst_packer_destroy(iclforge_burst_packer_t* packer);

/* Adds one access unit, in the form its burst type names, and returns the bursts that are now
 * complete: little-endian 16-bit words. They are empty while E-AC-3 or TrueHD collects units. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_burst_packer_push(iclforge_burst_packer_t* packer,
                                                               const uint8_t* unit,
                                                               size_t unit_size,
                                                               iclforge_bytes_t** out_bytes);
/* Ends a TrueHD stream: the last MAT frame, with padding for the units that it lacks. Empty for
 * the other types, whose last incomplete burst is dropped. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_burst_packer_finish(iclforge_burst_packer_t* packer,
                                                                 iclforge_bytes_t** out_bytes);

/* The coded stream back out of a whole carrier, in either byte order. `out_type` may be NULL. An
 * AC-4 stream is ICLFORGE_BURST_AC4 or the type of its last burst. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_burst_unwrap(const uint8_t* carrier,
                                                          size_t carrier_size,
                                                          iclforge_burst_type_t* out_type,
                                                          iclforge_bytes_t** out_stream);

/* --- metadata of a finished AC-3 or E-AC-3 stream (iclforge::ac3::io) ------------------- *
 *
 * These change the metadata of a coded stream and make its CRCs again. The audio does not change,
 * so a decoder gives the same samples, apart from what the metadata makes it do. */

/* The fields to change: a value counts when its `has_` field is nonzero. All zero changes
 * nothing. */
typedef struct iclforge_metadata_edit {
    int has_dialnorm;
    int dialnorm; /* 1 to 31 */
    int has_dialnorm2;
    int dialnorm2; /* 1 to 31; dual mono only */
    int has_compr;
    int compr; /* 0 to 255: the heavy compression word of A/52 section 7.7.2 */
    int has_compr2;
    int compr2; /* 0 to 255; dual mono only */
    int has_bsmod;
    int bsmod; /* 0 to 7 */
    int has_dsurmod;
    int dsurmod; /* 0 to 3; stereo only */
} iclforge_metadata_edit_t;

typedef struct iclforge_metadata_edit_summary {
    size_t syncframes;  /* read */
    size_t changed;     /* syncframes with other bytes than before */
    size_t grown;       /* syncframes that got longer; iclforge_metadata_insert_stream() only */
    size_t added_bytes; /* the bytes that the stream is longer by */
} iclforge_metadata_edit_summary_t;

/* Writes the fields of `edit` in place, in each syncframe that carries them. A field that no
 * syncframe carries is ICLFORGE_ERROR_EDIT_FIELD_ABSENT. On an error, nothing is changed.
 * `summary` may be NULL. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_metadata_edit_stream(
    uint8_t* stream, size_t size, const iclforge_metadata_edit_t* edit,
    iclforge_metadata_edit_summary_t* summary);

/* The same for a stream that does not carry a field yet: the field is added, and the result is a
 * new stream. An E-AC-3 syncframe grows for it. An AC-3 syncframe has a fixed size, so the field
 * uses its padding. When a frame has too little, the call fails with
 * ICLFORGE_ERROR_EDIT_NO_SPARE_BITS. With `next_ac3_bit_rate` nonzero, each AC-3 frame gets the
 * next higher bit rate instead, and the added room is padding. `summary` may be NULL. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_metadata_insert_stream(
    const uint8_t* stream, size_t size, const iclforge_metadata_edit_t* edit, int next_ac3_bit_rate,
    iclforge_bytes_t** out_stream, iclforge_metadata_edit_summary_t* summary);

/* The metadata of one syncframe. A value counts when its `has_` field is nonzero: the others are
 * not in the frame. */
typedef struct iclforge_frame_metadata {
    int is_eac3;
    int bsid;
    size_t bytes; /* the syncframe, from its own size field */
    iclforge_sample_rate_t sample_rate;
    int stream_type;  /* E-AC-3's strmtyp; 0 for AC-3 */
    int substream_id; /* 0 for AC-3 */
    int blocks;       /* audio blocks: 1, 2, 3 or 6 */
    iclforge_acmod_t acmod;
    int lfe;
    iclforge_metadata_edit_t fields; /* the fields that an edit can change; dialnorm always is */
    /* AC-3 only. */
    int has_centre_mix_level;
    iclforge_centre_mix_level_t centre_mix_level;
    int has_surround_mix_level;
    iclforge_surround_mix_level_t surround_mix_level;
    /* E-AC-3 only: the codes of the mixing metadata as they are in the frame (A/52 Table E1.2), or
     * -1 for one that is not there. */
    int dmixmod;
    int ltrtcmixlev;
    int lorocmixlev;
    int ltrtsurmixlev;
    int lorosurmixlev;
    int lfemixlevcod;
} iclforge_frame_metadata_t;

/* Reads the syncframe at the start of `frame`, which may hold more. */
ICLFORGE_C_EXPORT iclforge_status_t iclforge_read_frame_metadata(
    const uint8_t* frame, size_t size, iclforge_frame_metadata_t* metadata);


#ifdef __cplusplus
} /* extern "C" */
#endif
