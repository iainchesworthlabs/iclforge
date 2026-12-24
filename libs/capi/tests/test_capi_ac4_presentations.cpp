// The AC-4 encoder's metadata, substreams and presentations through the C API. Each stream is
// encoded twice, from the C configuration and from the C++ one it stands for, and the two must be
// the same bytes: a field that is dropped or misread changes them. Then the arguments the C layer
// answers for itself, and the encode with a dialogue stem. libs/ac4's own tests hold what the
// fields mean.

#include <cstdio>
#include <cstring>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge_c/iclforge.h"
#include "iclforge/ac4/encoder/encoder.hpp"

namespace {

constexpr std::size_t kSamples = 4 * 2048;  // four frames at frame_rate_index 13
constexpr double kRate = 48000.0;
constexpr double kNegativeInfinity = -std::numeric_limits<double>::infinity();

using Frames = std::vector<std::vector<std::uint8_t>>;
using Planar = std::vector<std::vector<float>>;

// One tone a channel, each at its own frequency.
Planar tones(std::size_t channels, double first_hz = 331.0) {
    Planar input(channels, std::vector<float>(kSamples));
    for (std::size_t c = 0; c < channels; ++c) {
        const double hz = first_hz + 211.0 * static_cast<double>(c);
        for (std::size_t n = 0; n < kSamples; ++n) {
            input[c][n] = static_cast<float>(
                0.1 * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(n) / kRate));
        }
    }
    return input;
}

std::vector<const float*> pointers(const Planar& input) {
    std::vector<const float*> out;
    for (const std::vector<float>& channel : input) {
        out.push_back(channel.data());
    }
    return out;
}

Frames encode_with_c_api(const iclforge_ac4_encoder_config_t& config, const Planar& input,
                         const Planar* dialogue = nullptr) {
    Frames out;
    INFO(iclforge_ac4_encoder_refusal_reason(&config));
    iclforge_ac4_encoder_t* encoder = nullptr;
    REQUIRE(iclforge_ac4_encoder_create(&config, &encoder) == ICLFORGE_OK);
    iclforge_ac4_encoded_frame_t** frames = nullptr;
    std::size_t count = 0;
    const auto take = [&] {
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint8_t* bytes = iclforge_ac4_encoded_frame_data(frames[i]);
            out.emplace_back(bytes, bytes + iclforge_ac4_encoded_frame_size(frames[i]));
        }
        iclforge_ac4_encoded_frame_array_destroy(frames, count);
    };
    const std::vector<const float*> channels = pointers(input);
    if (dialogue != nullptr) {
        const std::vector<const float*> stem = pointers(*dialogue);
        REQUIRE(iclforge_ac4_encoder_encode_dialogue(encoder, channels.data(), stem.data(),
                                                     channels.size(), kSamples, &frames,
                                                     &count) == ICLFORGE_OK);
    } else {
        REQUIRE(iclforge_ac4_encoder_encode(encoder, channels.data(), channels.size(), kSamples,
                                            &frames, &count) == ICLFORGE_OK);
    }
    take();
    REQUIRE(iclforge_ac4_encoder_flush(encoder, &frames, &count) == ICLFORGE_OK);
    take();
    iclforge_ac4_encoder_destroy(encoder);
    return out;
}

Frames encode_with_cpp(const iclforge::ac4::EncoderConfig& config, const Planar& input,
                       const Planar* dialogue = nullptr) {
    Frames out;
    INFO(iclforge::ac4::Encoder::refusal_reason(config));
    auto encoder = iclforge::ac4::Encoder::create(config);
    REQUIRE(encoder.has_value());
    const std::vector<std::span<const float>> channels(input.begin(), input.end());
    const auto take = [&out](const std::vector<iclforge::ac4::EncodedFrame>& frames) {
        for (const iclforge::ac4::EncodedFrame& frame : frames) {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(frame.raw_ac4_frame.data());
            out.emplace_back(bytes, bytes + frame.raw_ac4_frame.size());
        }
    };
    if (dialogue != nullptr) {
        const std::vector<std::span<const float>> stem(dialogue->begin(), dialogue->end());
        const auto frames = encoder->encode(channels, stem);
        REQUIRE(frames.has_value());
        take(*frames);
    } else {
        const auto frames = encoder->encode(channels);
        REQUIRE(frames.has_value());
        take(*frames);
    }
    const auto rest = encoder->flush();
    REQUIRE(rest.has_value());
    take(*rest);
    return out;
}

void check_same_stream(const iclforge_ac4_encoder_config_t& config,
                       const iclforge::ac4::EncoderConfig& reference, const Planar& input,
                       const Planar* dialogue = nullptr) {
    const Frames expected = encode_with_cpp(reference, input, dialogue);
    REQUIRE_FALSE(expected.empty());
    CHECK((encode_with_c_api(config, input, dialogue) == expected));
}

iclforge_ac4_encoder_config_t encoder_config(int channels, int bitrate_kbps) {
    iclforge_ac4_encoder_config_t config;
    iclforge_ac4_encoder_config_init(&config);
    config.channels = channels;
    config.bitrate_kbps = bitrate_kbps;
    return config;
}

iclforge::ac4::EncoderConfig cpp_config(int channels, int bitrate_kbps) {
    iclforge::ac4::EncoderConfig config;
    config.channels = channels;
    config.bitrate_kbps = bitrate_kbps;
    return config;
}

iclforge_status_t create_status(const iclforge_ac4_encoder_config_t& config) {
    iclforge_ac4_encoder_t* encoder = nullptr;
    const iclforge_status_t status = iclforge_ac4_encoder_create(&config, &encoder);
    CHECK((encoder != nullptr) == (status == ICLFORGE_OK));
    iclforge_ac4_encoder_destroy(encoder);
    return status;
}

// An enumeration's storage set to a value its enumerators do not name, which a caller's C code can
// store. The bytes are written, as test_capi_ac4_arguments.cpp explains.
template <typename E>
void set_raw(E& target, int value) {
    static_assert(sizeof(E) == sizeof(int));
    std::memcpy(&target, &value, sizeof value);
}

iclforge_ac4_substream_config_t c_substream(int channels, int bitrate_kbps,
                                            iclforge_ac4_content_classifier_t content,
                                            const char* language = nullptr) {
    iclforge_ac4_substream_config_t substream;
    iclforge_ac4_substream_config_init(&substream);
    substream.channels = channels;
    substream.has_bitrate_kbps = 1;
    substream.bitrate_kbps = bitrate_kbps;
    substream.has_content = 1;
    substream.content = content;
    substream.language = language;
    return substream;
}

iclforge::ac4::SubstreamConfig cpp_substream(int channels, int bitrate_kbps,
                                             iclforge::ac4::ContentClassifier content,
                                             std::string language = {}) {
    iclforge::ac4::SubstreamConfig substream;
    substream.channels = channels;
    substream.bitrate_kbps = bitrate_kbps;
    substream.content = content;
    substream.language = std::move(language);
    return substream;
}

// `config` of -1 leaves the presentation without one.
iclforge_ac4_presentation_config_t c_presentation(int config, const std::vector<int>& substreams,
                                                  int id) {
    iclforge_ac4_presentation_config_t presentation;
    iclforge_ac4_presentation_config_init(&presentation);
    presentation.has_config = config >= 0 ? 1 : 0;
    presentation.config = std::max(config, 0);
    presentation.substreams = substreams.data();
    presentation.substream_count = substreams.size();
    presentation.has_presentation_id = 1;
    presentation.presentation_id = id;
    return presentation;
}

iclforge::ac4::PresentationConfig cpp_presentation(int config, const std::vector<int>& substreams,
                                                   int id) {
    iclforge::ac4::PresentationConfig presentation;
    if (config >= 0) {
        presentation.config = config;
    }
    presentation.substreams = substreams;
    presentation.presentation_id = id;
    return presentation;
}

}  // namespace

TEST_CASE("the AC-4 encoder configuration's defaults are the C++ encoder's", "[capi][ac4]") {
    iclforge_ac4_further_loudness_t loudness;
    iclforge_ac4_further_loudness_init(&loudness);
    const iclforge::ac4::FurtherLoudness cpp_loudness;
    CHECK(static_cast<int>(loudness.practice) == static_cast<int>(cpp_loudness.practice));
    CHECK(static_cast<int>(loudness.speech_gating) == static_cast<int>(cpp_loudness.speech_gating));
    CHECK((loudness.loudness_range_v2 != 0) == cpp_loudness.loudness_range_v2);
    CHECK((loudness.corrected_in_real_time != 0) == cpp_loudness.corrected_in_real_time);
    CHECK(loudness.has_integrated_lkfs == 0);

    iclforge_ac4_drc_config_t drc;
    iclforge_ac4_drc_config_init(&drc);
    CHECK(static_cast<int>(drc.profile) == static_cast<int>(iclforge::ac4::DrcConfig{}.profile));
    CHECK(drc.modes == nullptr);
    CHECK(drc.mode_count == 0);

    iclforge_ac4_drc_mode_config_t mode;
    iclforge_ac4_drc_mode_config_init(&mode);
    CHECK(mode.id == iclforge::ac4::DrcModeConfig{}.id);
    CHECK(mode.has_profile == 0);
    CHECK(mode.has_repeat_of == 0);
    CHECK(mode.has_gains_config == 0);

    iclforge_ac4_downmix_config_t downmix;
    iclforge_ac4_downmix_config_init(&downmix);
    const iclforge::ac4::DownmixConfig cpp_downmix;
    CHECK(downmix.loro_centre_db == cpp_downmix.loro_centre_db);
    CHECK(downmix.loro_surround_db == cpp_downmix.loro_surround_db);
    CHECK(static_cast<int>(downmix.preferred) == static_cast<int>(cpp_downmix.preferred));
    CHECK(downmix.height_db == cpp_downmix.height_db);
    CHECK(downmix.back_db == cpp_downmix.back_db);

    iclforge_ac4_dialogue_config_t dialogue;
    iclforge_ac4_dialogue_config_init(&dialogue);
    const iclforge::ac4::DialogueConfig cpp_dialogue;
    CHECK(static_cast<int>(dialogue.method) == static_cast<int>(cpp_dialogue.method));
    CHECK(static_cast<int>(dialogue.source) == static_cast<int>(cpp_dialogue.source));
    CHECK((dialogue.left != 0) == cpp_dialogue.left);
    CHECK((dialogue.right != 0) == cpp_dialogue.right);
    CHECK((dialogue.centre != 0) == cpp_dialogue.centre);
    CHECK(dialogue.max_gain_db == cpp_dialogue.max_gain_db);
    CHECK((dialogue.hybrid != 0) == cpp_dialogue.hybrid);
    CHECK(dialogue.waveform_share == cpp_dialogue.waveform_share);

    iclforge_ac4_substream_config_t substream;
    iclforge_ac4_substream_config_init(&substream);
    const iclforge::ac4::SubstreamConfig cpp_defaults;
    CHECK(substream.channels == cpp_defaults.channels);
    CHECK(static_cast<int>(substream.codec_mode) == static_cast<int>(cpp_defaults.codec_mode));
    CHECK(substream.language == nullptr);

    iclforge_ac4_emdf_payload_t payload;
    iclforge_ac4_emdf_payload_init(&payload);
    const iclforge::ac4::EmdfPayload cpp_payload;
    CHECK(payload.id == cpp_payload.id);
    CHECK((payload.discard_unknown != 0) == cpp_payload.discard_unknown);

    // NULL is ignored.
    iclforge_ac4_further_loudness_init(nullptr);
    iclforge_ac4_drc_mode_config_init(nullptr);
    iclforge_ac4_drc_config_init(nullptr);
    iclforge_ac4_downmix_config_init(nullptr);
    iclforge_ac4_dialogue_config_init(nullptr);
    iclforge_ac4_dialogue_mix_init(nullptr);
    iclforge_ac4_emdf_payload_init(nullptr);
    iclforge_ac4_substream_config_init(nullptr);
    iclforge_ac4_associated_mix_init(nullptr);
    iclforge_ac4_presentation_config_init(nullptr);
}

TEST_CASE("the AC-4 encoder's metadata reaches the stream", "[capi][ac4]") {
    iclforge_ac4_further_loudness_t loudness;
    iclforge_ac4_further_loudness_init(&loudness);
    loudness.practice = ICLFORGE_AC4_LOUDNESS_PRACTICE_EBU_R128;
    loudness.has_corrected_with_gating = 1;
    loudness.corrected_with_gating = ICLFORGE_AC4_GATING_MANUAL;
    loudness.corrected_in_real_time = 1;
    loudness.has_integrated_lkfs = 1;
    loudness.integrated_lkfs = -23.0;
    loudness.has_speech_gated_lkfs = 1;
    loudness.speech_gated_lkfs = -22.4;
    loudness.speech_gating = ICLFORGE_AC4_GATING_LEFT_CENTRE_RIGHT;
    loudness.has_max_short_term_lufs = 1;
    loudness.max_short_term_lufs = -18.5;
    loudness.has_max_true_peak_dbtp = 1;
    loudness.max_true_peak_dbtp = -1.2;
    loudness.has_loudness_range_lu = 1;
    loudness.loudness_range_lu = 7.5;
    loudness.loudness_range_v2 = 0;
    loudness.has_max_momentary_lufs = 1;
    loudness.max_momentary_lufs = -16.3;

    std::array<iclforge_ac4_drc_mode_config_t, 4> modes{};
    std::ranges::for_each(modes, [](auto& mode) { iclforge_ac4_drc_mode_config_init(&mode); });
    modes[0].id = 0;
    modes[1].id = 1;
    modes[1].has_profile = 1;
    modes[1].profile = ICLFORGE_AC4_DRC_PROFILE_SPEECH;
    modes[2].id = 2;
    modes[2].has_repeat_of = 1;
    modes[2].repeat_of = 1;
    modes[3].id = 5;
    modes[3].output_level_from_db = -20;
    modes[3].output_level_to_db = -12;
    modes[3].has_profile = 1;
    modes[3].profile = ICLFORGE_AC4_DRC_PROFILE_FILM_LIGHT;
    iclforge_ac4_drc_config_t drc;
    iclforge_ac4_drc_config_init(&drc);
    drc.profile = ICLFORGE_AC4_DRC_PROFILE_MUSIC_STANDARD;
    drc.modes = modes.data();
    drc.mode_count = modes.size();

    iclforge_ac4_downmix_config_t downmix;
    iclforge_ac4_downmix_config_init(&downmix);
    downmix.loro_centre_db = -1.5;
    downmix.loro_surround_db = kNegativeInfinity;
    downmix.has_ltrt_centre_db = 1;
    downmix.ltrt_centre_db = -4.5;
    downmix.has_ltrt_surround_db = 1;
    downmix.ltrt_surround_db = -6.0;
    downmix.has_lfe_db = 1;
    downmix.lfe_db = -10.5;
    downmix.preferred = ICLFORGE_AC4_PREFERRED_DOWNMIX_LTRT;
    downmix.has_loro_correction_db2 = 1;
    downmix.loro_correction_db2 = 1.5;
    downmix.has_ltrt_correction_db2 = 1;
    downmix.ltrt_correction_db2 = -2.0;

    iclforge_ac4_dialogue_config_t dialogue;
    iclforge_ac4_dialogue_config_init(&dialogue);
    dialogue.left = 0;
    dialogue.right = 0;
    dialogue.centre = 1;
    dialogue.max_gain_db = 12;

    iclforge_ac4_encoder_config_t config = encoder_config(6, 384);
    config.dialnorm_db = -24.0;
    config.loudness = &loudness;
    config.drc = &drc;
    config.downmix = &downmix;
    config.dialogue = &dialogue;

    iclforge::ac4::EncoderConfig reference = cpp_config(6, 384);
    reference.dialnorm_db = -24.0;
    iclforge::ac4::FurtherLoudness& expected_loudness = reference.loudness.emplace();
    expected_loudness.practice = iclforge::ac4::LoudnessPractice::kEbuR128;
    expected_loudness.corrected_with_gating = iclforge::ac4::DialogueGating::kManual;
    expected_loudness.corrected_in_real_time = true;
    expected_loudness.integrated_lkfs = -23.0;
    expected_loudness.speech_gated_lkfs = -22.4;
    expected_loudness.speech_gating = iclforge::ac4::DialogueGating::kLeftCentreRight;
    expected_loudness.max_short_term_lufs = -18.5;
    expected_loudness.max_true_peak_dbtp = -1.2;
    expected_loudness.loudness_range_lu = 7.5;
    expected_loudness.loudness_range_v2 = false;
    expected_loudness.max_momentary_lufs = -16.3;
    iclforge::ac4::DrcConfig& expected_drc = reference.drc.emplace();
    expected_drc.profile = iclforge::ac4::DrcProfile::kMusicStandard;
    expected_drc.modes.resize(4);
    expected_drc.modes[0].id = 0;
    expected_drc.modes[1].id = 1;
    expected_drc.modes[1].profile = iclforge::ac4::DrcProfile::kSpeech;
    expected_drc.modes[2].id = 2;
    expected_drc.modes[2].repeat_of = 1;
    expected_drc.modes[3].id = 5;
    expected_drc.modes[3].output_level_from_db = -20;
    expected_drc.modes[3].output_level_to_db = -12;
    expected_drc.modes[3].profile = iclforge::ac4::DrcProfile::kFilmLight;
    iclforge::ac4::DownmixConfig& expected_downmix = reference.downmix.emplace();
    expected_downmix.loro_centre_db = -1.5;
    expected_downmix.loro_surround_db = kNegativeInfinity;
    expected_downmix.ltrt_centre_db = -4.5;
    expected_downmix.ltrt_surround_db = -6.0;
    expected_downmix.lfe_db = -10.5;
    expected_downmix.preferred = iclforge::ac4::PreferredDownmix::kLtRt;
    expected_downmix.loro_correction_db2 = 1.5;
    expected_downmix.ltrt_correction_db2 = -2.0;
    iclforge::ac4::DialogueConfig& expected_dialogue = reference.dialogue.emplace();
    expected_dialogue.left = false;
    expected_dialogue.right = false;
    expected_dialogue.centre = true;
    expected_dialogue.max_gain_db = 12;

    const Planar input = tones(6);
    check_same_stream(config, reference, input);

    // Each value is one the stream carries: any left unset gives another stream.
    const Frames whole = encode_with_c_api(config, input);
    const std::array<int*, 12> flags = {&loudness.has_corrected_with_gating,
                                        &loudness.has_integrated_lkfs,
                                        &loudness.has_speech_gated_lkfs,
                                        &loudness.has_max_short_term_lufs,
                                        &loudness.has_max_true_peak_dbtp,
                                        &loudness.has_loudness_range_lu,
                                        &loudness.has_max_momentary_lufs,
                                        &modes[1].has_profile,
                                        &modes[2].has_repeat_of,
                                        &downmix.has_ltrt_centre_db,
                                        &downmix.has_lfe_db,
                                        &downmix.has_loro_correction_db2};
    for (std::size_t i = 0; i < flags.size(); ++i) {
        CAPTURE(i);
        *flags[i] = 0;
        CHECK((encode_with_c_api(config, input) != whole));
        *flags[i] = 1;
    }
    for (const auto& clear : std::initializer_list<std::function<void()>>{
             [&] { config.loudness = nullptr; }, [&] { config.drc = nullptr; },
             [&] { config.downmix = nullptr; }, [&] { config.dialogue = nullptr; }}) {
        const iclforge_ac4_encoder_config_t kept = config;
        clear();
        CHECK((encode_with_c_api(config, input) != whole));
        config = kept;
    }
}

TEST_CASE("the AC-4 encoder's height downmix and DRC gains reach the stream", "[capi][ac4]") {
    iclforge_ac4_downmix_config_t downmix;
    iclforge_ac4_downmix_config_init(&downmix);
    downmix.has_height = 1;
    downmix.height = ICLFORGE_AC4_HEIGHT_DOWNMIX_FRONT_AND_SURROUND;
    downmix.height_db = -4.5;
    downmix.back_db = -1.5;
    iclforge_ac4_encoder_config_t config = encoder_config(10, 512);
    config.downmix = &downmix;
    iclforge::ac4::EncoderConfig reference = cpp_config(10, 512);
    iclforge::ac4::DownmixConfig& expected = reference.downmix.emplace();
    expected.height = iclforge::ac4::HeightDownmix::kFrontAndSurround;
    expected.height_db = -4.5;
    expected.back_db = -1.5;
    check_same_stream(config, reference, tones(10));

    iclforge_ac4_drc_mode_config_t mode;
    iclforge_ac4_drc_mode_config_init(&mode);
    mode.has_profile = 1;
    mode.profile = ICLFORGE_AC4_DRC_PROFILE_FILM_STANDARD;
    mode.has_gains_config = 1;
    mode.gains_config = 1;
    iclforge_ac4_drc_config_t drc;
    iclforge_ac4_drc_config_init(&drc);
    drc.modes = &mode;
    drc.mode_count = 1;
    iclforge_ac4_encoder_config_t stereo = encoder_config(2, 192);
    stereo.drc = &drc;
    CHECK(create_status(stereo) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG);
    stereo.experimental.drc_gains = 1;
    iclforge::ac4::EncoderConfig stereo_reference = cpp_config(2, 192);
    stereo_reference.experimental.drc_gains = true;
    iclforge::ac4::DrcModeConfig cpp_mode;
    cpp_mode.profile = iclforge::ac4::DrcProfile::kFilmStandard;
    cpp_mode.gains_config = 1;
    stereo_reference.drc.emplace().modes = {cpp_mode};
    check_same_stream(stereo, stereo_reference, tones(2));
}

TEST_CASE("the AC-4 encoder's substreams and presentations reach the stream", "[capi][ac4]") {
    // Music and effects in 5.1, dialogue in two languages, audio description and a commentary,
    // and presentations of them in each of the ways the configuration has.
    const std::array<double, 1> pan = {330.0};
    iclforge_ac4_dialogue_mix_t mix;
    iclforge_ac4_dialogue_mix_init(&mix);
    mix.has_max_gain_db = 1;
    mix.max_gain_db = 6;
    mix.pan_degrees = pan.data();
    mix.pan_count = pan.size();
    const std::array<std::uint8_t, 4> english_bytes = {9, 8, 7, 6};
    iclforge_ac4_emdf_payload_t english_payload;
    iclforge_ac4_emdf_payload_init(&english_payload);
    english_payload.id = 3;
    english_payload.bytes = english_bytes.data();
    english_payload.byte_count = english_bytes.size();
    english_payload.discard_unknown = 0;
    english_payload.frame_aligned = 1;
    english_payload.priority = 5;
    english_payload.processing_allowed = 2;
    std::array<iclforge_ac4_substream_config_t, 5> substreams = {
        c_substream(6, 256, ICLFORGE_AC4_CONTENT_MUSIC_AND_EFFECTS),
        c_substream(1, 64, ICLFORGE_AC4_CONTENT_DIALOGUE, "en"),
        c_substream(1, 64, ICLFORGE_AC4_CONTENT_DIALOGUE, "de"),
        c_substream(1, 48, ICLFORGE_AC4_CONTENT_VISUALLY_IMPAIRED, "qad"),
        c_substream(2, 80, ICLFORGE_AC4_CONTENT_COMMENTARY, "en")};
    substreams[1].dialogue_mix = &mix;
    substreams[1].emdf = &english_payload;
    substreams[1].emdf_count = 1;

    iclforge_ac4_further_loudness_t loudness;
    iclforge_ac4_further_loudness_init(&loudness);
    loudness.practice = ICLFORGE_AC4_LOUDNESS_PRACTICE_ATSC_A85;
    loudness.has_integrated_lkfs = 1;
    loudness.integrated_lkfs = -24.0;
    iclforge_ac4_drc_config_t drc;
    iclforge_ac4_drc_config_init(&drc);
    drc.profile = ICLFORGE_AC4_DRC_PROFILE_SPEECH;
    iclforge_ac4_downmix_config_t downmix;
    iclforge_ac4_downmix_config_init(&downmix);
    downmix.loro_centre_db = 0.0;
    iclforge_ac4_associated_mix_t associated;
    iclforge_ac4_associated_mix_init(&associated);
    associated.has_main_db = 1;
    associated.main_db = -6.0;
    associated.has_main_centre_db = 1;
    associated.main_centre_db = -3.0;
    associated.has_main_front_db = 1;
    associated.main_front_db = -1.5;
    associated.has_pan_degrees = 1;
    associated.pan_degrees = 30.0;
    const std::array<std::uint8_t, 3> first_bytes = {1, 2, 3};
    iclforge_ac4_emdf_payload_t first_payload;
    iclforge_ac4_emdf_payload_init(&first_payload);
    first_payload.id = 2;
    first_payload.bytes = first_bytes.data();
    first_payload.byte_count = first_bytes.size();
    first_payload.has_sample_offset = 1;
    first_payload.sample_offset = 17;
    first_payload.has_duration = 1;
    first_payload.duration = 512;
    first_payload.has_group_id = 1;
    first_payload.group_id = 4;
    first_payload.has_codec_data = 1;
    first_payload.codec_data = 200;

    const std::vector<int> mixed_english = {0, 1};
    const std::vector<int> mixed_german = {0, 2};
    const std::vector<int> described = {0, 1, 3};
    const std::vector<int> commented = {0, 4};
    const std::vector<int> alone = {0};
    const std::array<double, 3> gains = {0.0, -2.0, kNegativeInfinity};
    std::array<iclforge_ac4_presentation_config_t, 5> presentations = {
        c_presentation(0, mixed_english, 1), c_presentation(0, mixed_german, 2),
        c_presentation(3, described, 3), c_presentation(2, commented, 4),
        c_presentation(-1, alone, 30)};
    presentations[0].loudness = &loudness;
    presentations[0].drc = &drc;
    presentations[0].downmix = &downmix;
    presentations[0].gains_db = gains.data();
    presentations[0].gain_count = 2;
    presentations[0].emdf = &first_payload;
    presentations[0].emdf_count = 1;
    presentations[1].name = "Deutsch";
    presentations[1].has_dialnorm_db = 1;
    presentations[1].dialnorm_db = -24.0;
    presentations[2].gains_db = gains.data();
    presentations[2].gain_count = 3;
    presentations[2].associated = &associated;
    presentations[3].has_md_compat = 1;
    presentations[3].md_compat = 3;
    presentations[4].has_enabled = 1;
    presentations[4].enabled = 0;
    presentations[4].pre_virtualized = 1;

    iclforge_ac4_encoder_config_t config = encoder_config(2, 640);
    config.dialnorm_db = -27.0;
    config.substreams = substreams.data();
    config.substream_count = substreams.size();
    config.presentations = presentations.data();
    config.presentation_count = presentations.size();

    using iclforge::ac4::ContentClassifier;
    iclforge::ac4::EncoderConfig reference = cpp_config(2, 640);
    reference.dialnorm_db = -27.0;
    reference.substreams = {cpp_substream(6, 256, ContentClassifier::kMusicAndEffects),
                            cpp_substream(1, 64, ContentClassifier::kDialogue, "en"),
                            cpp_substream(1, 64, ContentClassifier::kDialogue, "de"),
                            cpp_substream(1, 48, ContentClassifier::kVisuallyImpaired, "qad"),
                            cpp_substream(2, 80, ContentClassifier::kCommentary, "en")};
    iclforge::ac4::DialogueMix& expected_mix = reference.substreams[1].dialogue_mix.emplace();
    expected_mix.max_gain_db = 6;
    expected_mix.pan_degrees = {330.0};
    iclforge::ac4::EmdfPayload expected_payload;
    expected_payload.id = 3;
    expected_payload.bytes = {9, 8, 7, 6};
    expected_payload.discard_unknown = false;
    expected_payload.frame_aligned = true;
    expected_payload.priority = 5;
    expected_payload.processing_allowed = 2;
    reference.substreams[1].emdf = {expected_payload};
    reference.presentations = {cpp_presentation(0, mixed_english, 1),
                               cpp_presentation(0, mixed_german, 2),
                               cpp_presentation(3, described, 3), cpp_presentation(2, commented, 4),
                               cpp_presentation(-1, alone, 30)};
    iclforge::ac4::PresentationConfig& first = reference.presentations[0];
    first.loudness.emplace().practice = iclforge::ac4::LoudnessPractice::kAtscA85;
    first.loudness->integrated_lkfs = -24.0;
    first.drc.emplace().profile = iclforge::ac4::DrcProfile::kSpeech;
    first.downmix.emplace().loro_centre_db = 0.0;
    first.gains_db = {0.0, -2.0};
    iclforge::ac4::EmdfPayload expected_first;
    expected_first.id = 2;
    expected_first.bytes = {1, 2, 3};
    expected_first.sample_offset = 17;
    expected_first.duration = 512;
    expected_first.group_id = 4;
    expected_first.codec_data = 200;
    first.emdf = {expected_first};
    reference.presentations[1].name = "Deutsch";
    reference.presentations[1].dialnorm_db = -24.0;
    reference.presentations[2].gains_db = {0.0, -2.0, kNegativeInfinity};
    iclforge::ac4::AssociatedMix& expected_associated =
        reference.presentations[2].associated.emplace();
    expected_associated.main_db = -6.0;
    expected_associated.main_centre_db = -3.0;
    expected_associated.main_front_db = -1.5;
    expected_associated.pan_degrees = 30.0;
    reference.presentations[3].md_compat = 3;
    reference.presentations[4].enabled = false;
    reference.presentations[4].pre_virtualized = true;

    const Planar input = tones(11);
    check_same_stream(config, reference, input);

    // Encoding takes every substream's channels.
    iclforge_ac4_encoder_t* encoder = nullptr;
    REQUIRE(iclforge_ac4_encoder_create(&config, &encoder) == ICLFORGE_OK);
    const std::vector<const float*> channels = pointers(input);
    iclforge_ac4_encoded_frame_t** frames = nullptr;
    std::size_t count = 0;
    CHECK(iclforge_ac4_encoder_encode(encoder, channels.data(), 6, kSamples, &frames, &count) ==
          ICLFORGE_ERROR_AC4_ENCODE_INVALID_INPUT);
    iclforge_ac4_encoder_destroy(encoder);

    // A rule of the encoder's is named as the C++ API names it.
    const std::vector<int> missing = {0, 9};
    presentations[0].substreams = missing.data();
    reference.presentations[0].substreams = missing;
    CHECK(create_status(config) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG);
    CHECK(iclforge_ac4_encoder_refusal_reason(&config) ==
          std::string(iclforge::ac4::Encoder::refusal_reason(reference)));
}

TEST_CASE("the AC-4 encoder's hybrid dialogue enhancement reaches the stream", "[capi][ac4]") {
    iclforge_ac4_dialogue_config_t dialogue;
    iclforge_ac4_dialogue_config_init(&dialogue);
    dialogue.method = ICLFORGE_AC4_DIALOGUE_METHOD_MID;
    dialogue.left = 1;
    dialogue.right = 1;
    dialogue.centre = 0;
    dialogue.max_gain_db = 12;
    dialogue.hybrid = 1;
    dialogue.waveform_share = 8.0 / 31.0;
    std::array<iclforge_ac4_substream_config_t, 2> substreams = {
        c_substream(2, 128, ICLFORGE_AC4_CONTENT_COMPLETE_MAIN),
        c_substream(2, 48, ICLFORGE_AC4_CONTENT_COMPLETE_MAIN)};
    substreams[0].dialogue = &dialogue;
    substreams[1].has_content = 0;
    substreams[1].has_enhances = 1;
    substreams[1].enhances = 0;
    const std::vector<int> both = {0, 1};
    iclforge_ac4_presentation_config_t presentation = c_presentation(1, both, 1);
    iclforge_ac4_encoder_config_t config = encoder_config(2, 192);
    config.substreams = substreams.data();
    config.substream_count = substreams.size();
    config.presentations = &presentation;
    config.presentation_count = 1;

    iclforge::ac4::EncoderConfig reference = cpp_config(2, 192);
    reference.substreams.resize(2);
    reference.substreams[0].bitrate_kbps = 128;
    reference.substreams[0].content = iclforge::ac4::ContentClassifier::kCompleteMain;
    iclforge::ac4::DialogueConfig& expected = reference.substreams[0].dialogue.emplace();
    expected.method = iclforge::ac4::DialogueMethod::kMid;
    expected.left = true;
    expected.right = true;
    expected.centre = false;
    expected.max_gain_db = 12;
    expected.hybrid = true;
    expected.waveform_share = 8.0 / 31.0;
    reference.substreams[1].bitrate_kbps = 48;
    reference.substreams[1].enhances = 0;
    reference.presentations = {cpp_presentation(1, both, 1)};
    check_same_stream(config, reference, tones(2));
}

TEST_CASE("the AC-4 encoder takes a dialogue stem beside the programme", "[capi][ac4]") {
    iclforge_ac4_dialogue_config_t dialogue;
    iclforge_ac4_dialogue_config_init(&dialogue);
    dialogue.method = ICLFORGE_AC4_DIALOGUE_METHOD_CROSS_CHANNEL;
    dialogue.source = ICLFORGE_AC4_DIALOGUE_SOURCE_STEM;
    dialogue.left = 1;
    dialogue.right = 1;
    dialogue.centre = 0;
    dialogue.max_gain_db = 9;
    iclforge_ac4_encoder_config_t config = encoder_config(2, 192);
    config.codec_mode = ICLFORGE_AC4_CODEC_SIMPLE;
    config.dialogue = &dialogue;
    iclforge::ac4::EncoderConfig reference = cpp_config(2, 192);
    reference.codec_mode = iclforge::ac4::CodecMode::kSimple;
    iclforge::ac4::DialogueConfig& expected = reference.dialogue.emplace();
    expected.method = iclforge::ac4::DialogueMethod::kCrossChannel;
    expected.source = iclforge::ac4::DialogueSource::kStem;
    expected.left = true;
    expected.right = true;
    expected.centre = false;
    expected.max_gain_db = 9;

    // The dialogue is one tone, panned to the left, over the programme's own.
    Planar programme = tones(2);
    Planar stem(2, std::vector<float>(kSamples));
    for (std::size_t n = 0; n < kSamples; ++n) {
        const double sample =
            0.1 * std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(n) / kRate);
        stem[0][n] = static_cast<float>(1.2 * sample);
        stem[1][n] = static_cast<float>(0.6 * sample);
        programme[0][n] += stem[0][n];
        programme[1][n] += stem[1][n];
    }
    check_same_stream(config, reference, programme, &stem);

    iclforge_ac4_encoder_t* encoder = nullptr;
    REQUIRE(iclforge_ac4_encoder_create(&config, &encoder) == ICLFORGE_OK);
    const std::vector<const float*> channels = pointers(programme);
    std::vector<const float*> dialogue_channels = pointers(stem);
    iclforge_ac4_encoded_frame_t** frames = nullptr;
    std::size_t count = 0;
    // The stem is given where one is configured...
    CHECK(iclforge_ac4_encoder_encode(encoder, channels.data(), 2, kSamples, &frames, &count) ==
          ICLFORGE_ERROR_AC4_ENCODE_INVALID_INPUT);
    // ...and no argument may be NULL.
    CHECK(iclforge_ac4_encoder_encode_dialogue(nullptr, channels.data(), dialogue_channels.data(),
                                               2, kSamples, &frames,
                                               &count) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_ac4_encoder_encode_dialogue(encoder, nullptr, dialogue_channels.data(), 2,
                                               kSamples, &frames,
                                               &count) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_ac4_encoder_encode_dialogue(encoder, channels.data(), nullptr, 2, kSamples,
                                               &frames, &count) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_ac4_encoder_encode_dialogue(encoder, channels.data(), dialogue_channels.data(),
                                               2, kSamples, nullptr,
                                               &count) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    CHECK(iclforge_ac4_encoder_encode_dialogue(encoder, channels.data(), dialogue_channels.data(),
                                               2, kSamples, &frames,
                                               nullptr) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    dialogue_channels[1] = nullptr;
    CHECK(iclforge_ac4_encoder_encode_dialogue(encoder, channels.data(), dialogue_channels.data(),
                                               2, kSamples, &frames,
                                               &count) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    iclforge_ac4_encoder_destroy(encoder);

    // A stem without the configuration for one is the encoder's to refuse.
    config.dialogue = nullptr;
    dialogue_channels = pointers(stem);
    REQUIRE(iclforge_ac4_encoder_create(&config, &encoder) == ICLFORGE_OK);
    CHECK(iclforge_ac4_encoder_encode_dialogue(encoder, channels.data(), dialogue_channels.data(),
                                               2, kSamples, &frames,
                                               &count) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_INPUT);
    iclforge_ac4_encoder_destroy(encoder);
}

TEST_CASE("the AC-4 encoder's further experiments reach the encoder", "[capi][ac4]") {
    // Each flag is one the encoder needs before it takes the configuration beside it.
    iclforge_ac4_encoder_config_t config = encoder_config(14, 768);
    CHECK(create_status(config) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG);
    config.experimental.nine_x_4 = 1;
    CHECK(create_status(config) == ICLFORGE_OK);

    config = encoder_config(24, 1024);
    CHECK(create_status(config) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG);
    config.experimental.twenty_two_two = 1;
    CHECK(create_status(config) == ICLFORGE_OK);

    config = encoder_config(2, 96);
    config.experimental.noise_fill = 1;
    iclforge::ac4::EncoderConfig reference = cpp_config(2, 96);
    reference.experimental.noise_fill = true;
    CHECK(iclforge_ac4_encoder_refusal_reason(&config) ==
          std::string(iclforge::ac4::Encoder::refusal_reason(reference)));
    config.experimental.noise_fill = 0;

    // The fraction needs one of the high frame rates, and is 2 or 4: 0 and 1 are off.
    config.experimental.frame_rate_fraction = 3;
    CHECK(create_status(config) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG);
    config.experimental.frame_rate_fraction = 1;
    CHECK(create_status(config) == ICLFORGE_OK);

    // A 3.0 dialogue substream beside music and effects.
    std::array<iclforge_ac4_substream_config_t, 2> substreams = {
        c_substream(6, 256, ICLFORGE_AC4_CONTENT_MUSIC_AND_EFFECTS),
        c_substream(3, 128, ICLFORGE_AC4_CONTENT_DIALOGUE, "en")};
    const std::vector<int> both = {0, 1};
    iclforge_ac4_presentation_config_t presentation = c_presentation(0, both, 1);
    config = encoder_config(2, 384);
    config.substreams = substreams.data();
    config.substream_count = substreams.size();
    config.presentations = &presentation;
    config.presentation_count = 1;
    CHECK(create_status(config) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG);
    config.experimental.three_zero = 1;
    CHECK(create_status(config) == ICLFORGE_OK);
}

TEST_CASE("the AC-4 encoder configuration refuses what the C layer cannot read", "[capi][ac4]") {
    iclforge_ac4_further_loudness_t loudness;
    iclforge_ac4_further_loudness_init(&loudness);
    iclforge_ac4_drc_mode_config_t mode;
    iclforge_ac4_drc_mode_config_init(&mode);
    iclforge_ac4_drc_config_t drc;
    iclforge_ac4_drc_config_init(&drc);
    drc.modes = &mode;
    drc.mode_count = 1;
    iclforge_ac4_downmix_config_t downmix;
    iclforge_ac4_downmix_config_init(&downmix);
    iclforge_ac4_dialogue_config_t dialogue;
    iclforge_ac4_dialogue_config_init(&dialogue);
    const std::array<double, 2> pan = {0.0, 30.0};
    iclforge_ac4_dialogue_mix_t mix;
    iclforge_ac4_dialogue_mix_init(&mix);
    mix.pan_degrees = pan.data();
    mix.pan_count = pan.size();
    const std::array<std::uint8_t, 2> bytes = {1, 2};
    iclforge_ac4_emdf_payload_t payload;
    iclforge_ac4_emdf_payload_init(&payload);
    payload.bytes = bytes.data();
    payload.byte_count = bytes.size();
    std::array<iclforge_ac4_substream_config_t, 2> substreams = {
        c_substream(6, 256, ICLFORGE_AC4_CONTENT_MUSIC_AND_EFFECTS),
        c_substream(2, 96, ICLFORGE_AC4_CONTENT_DIALOGUE, "en")};
    substreams[0].dialogue = &dialogue;
    substreams[1].dialogue_mix = &mix;
    substreams[1].emdf = &payload;
    substreams[1].emdf_count = 1;
    const std::vector<int> both = {0, 1};
    const std::array<double, 2> gains = {0.0, -1.0};
    iclforge_ac4_presentation_config_t presentation = c_presentation(0, both, 1);
    presentation.loudness = &loudness;
    presentation.drc = &drc;
    presentation.downmix = &downmix;
    presentation.gains_db = gains.data();
    presentation.gain_count = gains.size();
    presentation.emdf = &payload;
    presentation.emdf_count = 1;
    iclforge_ac4_encoder_config_t config = encoder_config(2, 384);
    config.substreams = substreams.data();
    config.substream_count = substreams.size();
    config.presentations = &presentation;
    config.presentation_count = 1;
    INFO(iclforge_ac4_encoder_refusal_reason(&config));
    REQUIRE(create_status(config) == ICLFORGE_OK);

    const auto refused = [&config](const char* what) {
        INFO(what);
        CHECK(create_status(config) == ICLFORGE_ERROR_INVALID_ARGUMENT);
        CHECK_FALSE(std::string_view(iclforge_ac4_encoder_refusal_reason(&config)).empty());
    };

    SECTION("a list that is NULL beside a count") {
        SECTION("the substreams") {
            config.substreams = nullptr;
        }
        SECTION("the presentations") {
            config.presentations = nullptr;
        }
        SECTION("the DRC modes") {
            drc.modes = nullptr;
        }
        SECTION("the dialogue's angles") {
            mix.pan_degrees = nullptr;
        }
        SECTION("a payload's bytes") {
            payload.bytes = nullptr;
        }
        SECTION("a substream's payloads") {
            substreams[1].emdf = nullptr;
        }
        SECTION("a presentation's payloads") {
            presentation.emdf = nullptr;
        }
        SECTION("a presentation's substreams") {
            presentation.substreams = nullptr;
        }
        SECTION("a presentation's gains") {
            presentation.gains_db = nullptr;
        }
        refused("NULL list");
    }
    SECTION("an enumerator outside its enumeration") {
        for (const int value : {-1, 64}) {
            CAPTURE(value);
            const auto each = [&](auto& field, const char* what) {
                const auto kept = field;
                set_raw(field, value);
                refused(what);
                field = kept;
            };
            each(loudness.practice, "the loudness practice");
            each(loudness.speech_gating, "the speech gating");
            each(drc.profile, "the DRC profile");
            each(downmix.preferred, "the preferred downmix");
            each(dialogue.source, "the dialogue source");
            each(dialogue.method, "the dialogue method");
            each(substreams[0].codec_mode, "a substream's codec mode");
            each(substreams[0].content, "the content classifier");
            loudness.has_corrected_with_gating = 1;
            each(loudness.corrected_with_gating, "the correction's gating");
            loudness.has_corrected_with_gating = 0;
            mode.has_profile = 1;
            each(mode.profile, "a DRC mode's profile");
            mode.has_profile = 0;
            downmix.has_height = 1;
            each(downmix.height, "the height downmix");
            downmix.has_height = 0;
        }
        // Table 156 leaves 5 to 13 reserved.
        set_raw(loudness.practice, 9);
        refused("a reserved loudness practice");
    }
    SECTION("an optional enumerator that is not set is not read") {
        set_raw(loudness.corrected_with_gating, 64);
        set_raw(mode.profile, 64);
        set_raw(downmix.height, 64);
        CHECK(create_status(config) == ICLFORGE_OK);
    }
    SECTION("a number outside its field") {
        // The encoder checks numbers, and names the rule.
        payload.has_codec_data = 1;
        payload.codec_data = 256;
        CHECK(create_status(config) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG);
        CHECK_FALSE(std::string_view(iclforge_ac4_encoder_refusal_reason(&config)).empty());
    }
    SECTION("objects beside substreams are the encoder's to refuse") {
        std::array<iclforge_ac4_object_config_t, 2> objects{};
        std::ranges::for_each(objects, [](auto& o) { iclforge_ac4_object_config_init(&o); });
        iclforge_ac4_objects_config_t scene;
        iclforge_ac4_objects_config_init(&scene);
        scene.objects = objects.data();
        scene.object_count = objects.size();
        config.objects = &scene;
        config.experimental.objects = 1;
        CHECK(create_status(config) == ICLFORGE_ERROR_AC4_ENCODE_INVALID_CONFIG);
    }
}

extern "C" {
void tmp_emdf_b(iclforge_ac4_emdf_payload_t*);
void tmp_emdf_c(iclforge_ac4_emdf_payload_t*);
void tmp_emdf_d(iclforge_ac4_emdf_payload_t*);
}
TEST_CASE("tmp emdf variants", "[tmp]") {
    using F = void (*)(iclforge_ac4_emdf_payload_t*);
    const F all[] = {iclforge_ac4_emdf_payload_init, tmp_emdf_b, tmp_emdf_c, tmp_emdf_d};
    for (F f : all) {
        for (const int fill : {0, 0xAA}) {
            iclforge_ac4_emdf_payload_t p;
            std::memset(&p, fill, sizeof p);
            f(&p);
            int w[sizeof p / sizeof(int)];
            std::memcpy(w, &p, sizeof p);
            for (const int v : w) {
                std::printf(" %x", static_cast<unsigned>(v));
            }
            std::printf(" | discard %d\n", p.discard_unknown);
        }
    }
    CHECK(true);
}
