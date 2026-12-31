// The service metadata, rate and frame-length fields of the C API's AC-3 and E-AC-3 encoders,
// and the metadata the decoders report: what goes in through one C structure has to come out of
// the other, and a C configuration has to give the bytes that the same C++ one gives.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge_c/iclforge.h"

namespace {

namespace meta = iclforge::ac3::meta;
using Bytes = std::vector<std::uint8_t>;

// Channels of tones with a different level in every 32 ms, so that the range control and a
// variable rate have something to follow.
class Programme {
   public:
    explicit Programme(std::size_t channels, std::size_t samples)
        : samples_(samples), data_(channels, std::vector<float>(samples)), pointers_(channels) {}

    const float* const* next() {
        for (std::size_t ch = 0; ch < data_.size(); ++ch) {
            for (std::size_t n = 0; n < samples_; ++n) {
                const auto at = static_cast<double>(position_ + n);
                const double level = ((position_ + n) / 1536) % 2 == 0 ? 0.5 : 0.02;
                const double hz = 300.0 * static_cast<double>(ch + 1);
                data_[ch][n] = static_cast<float>(
                    level * std::sin(2.0 * std::numbers::pi * hz * at / 48000.0));
            }
            pointers_[ch] = data_[ch].data();
        }
        position_ += samples_;
        return pointers_.data();
    }
    std::vector<std::span<const float>> spans() const { return {data_.begin(), data_.end()}; }

   private:
    std::size_t samples_;
    std::size_t position_ = 0;
    std::vector<std::vector<float>> data_;
    std::vector<const float*> pointers_;
};

Bytes take(iclforge_bytes_t* bytes) {
    REQUIRE(bytes != nullptr);
    const std::uint8_t* data = iclforge_bytes_data(bytes);
    Bytes out(data, data + iclforge_bytes_size(bytes));
    iclforge_bytes_destroy(bytes);
    return out;
}

std::vector<Bytes> encode_eac3(const iclforge_eac3_frame_config_t& config, int frames) {
    iclforge_eac3_encoder_t* encoder = nullptr;
    REQUIRE(iclforge_eac3_encoder_create(&config, &encoder) == ICLFORGE_OK);
    const std::size_t channels = iclforge_eac3_encoder_channel_count(encoder);
    const std::size_t samples = iclforge_eac3_encoder_samples_per_frame(encoder);
    Programme programme(channels, samples);
    std::vector<Bytes> out;
    for (int i = 0; i < frames; ++i) {
        iclforge_bytes_t* bytes = nullptr;
        REQUIRE(iclforge_eac3_encoder_encode_frame(encoder, programme.next(), channels, samples,
                                                   nullptr, nullptr, 0, &bytes) == ICLFORGE_OK);
        out.push_back(take(bytes));
    }
    iclforge_eac3_encoder_destroy(encoder);
    return out;
}

iclforge_status_t eac3_status(const iclforge_eac3_frame_config_t& config) {
    iclforge_eac3_encoder_t* encoder = nullptr;
    if (const auto status = iclforge_eac3_encoder_create(&config, &encoder);
        status != ICLFORGE_OK) {
        CHECK(encoder == nullptr);
        return status;
    }
    const std::size_t channels = iclforge_eac3_encoder_channel_count(encoder);
    const std::size_t samples = iclforge_eac3_encoder_samples_per_frame(encoder);
    Programme programme(channels, samples);
    iclforge_bytes_t* bytes = nullptr;
    const auto status = iclforge_eac3_encoder_encode_frame(
        encoder, programme.next(), channels, samples, nullptr, nullptr, 0, &bytes);
    iclforge_bytes_destroy(bytes);
    iclforge_eac3_encoder_destroy(encoder);
    return status;
}

Bytes encode_ac3(const iclforge_encoder_config_t& config) {
    iclforge_encoder_t* encoder = nullptr;
    REQUIRE(iclforge_encoder_create(&config, &encoder) == ICLFORGE_OK);
    const std::size_t channels = iclforge_encoder_channel_count(encoder);
    Programme programme(channels, ICLFORGE_SAMPLES_PER_FRAME);
    iclforge_bytes_t* bytes = nullptr;
    REQUIRE(iclforge_encoder_encode_frame(encoder, programme.next(), channels,
                                          ICLFORGE_SAMPLES_PER_FRAME, &bytes) == ICLFORGE_OK);
    iclforge_encoder_destroy(encoder);
    return take(bytes);
}

iclforge_status_t ac3_status(const iclforge_encoder_config_t& config) {
    iclforge_encoder_t* encoder = nullptr;
    if (const auto status = iclforge_encoder_create(&config, &encoder); status != ICLFORGE_OK) {
        CHECK(encoder == nullptr);
        return status;
    }
    const std::size_t channels = iclforge_encoder_channel_count(encoder);
    Programme programme(channels, ICLFORGE_SAMPLES_PER_FRAME);
    iclforge_bytes_t* bytes = nullptr;
    const auto status = iclforge_encoder_encode_frame(encoder, programme.next(), channels,
                                                      ICLFORGE_SAMPLES_PER_FRAME, &bytes);
    iclforge_bytes_destroy(bytes);
    iclforge_encoder_destroy(encoder);
    return status;
}

// An enumeration field with a value a C caller can store and the enumeration does not have.
template <typename E>
void store_code(E& field, int code) {
    static_assert(sizeof(E) == sizeof(int));
    std::memcpy(&field, &code, sizeof code);
}

iclforge_mix_metadata_t full_mixing() {
    iclforge_mix_metadata_t mix;
    iclforge_mix_metadata_init(&mix);
    mix.dmixmod = ICLFORGE_DOWNMIX_MODE_LORO;
    mix.ltrtcmixlev = ICLFORGE_MIX_LEVEL_PLUS_3DB;
    mix.lorocmixlev = ICLFORGE_MIX_LEVEL_PLUS_1_5DB;
    mix.ltrtsurmixlev = ICLFORGE_MIX_LEVEL_MINUS_4_5DB;
    mix.lorosurmixlev = ICLFORGE_MIX_LEVEL_SILENT;
    mix.has_lfemixlevcod = 1;
    mix.lfemixlevcod = 13;
    mix.has_pgmscl = 1;
    mix.pgmscl = 47;
    mix.has_extpgmscl = 1;
    mix.extpgmscl = 33;
    mix.mixdef = ICLFORGE_MIX_DEFINITION_EXTENDED;
    mix.has_external = 1;
    mix.external.premix = {ICLFORGE_PREMIX_COMPRESSION_COMPR, ICLFORGE_MIX_DRC_SOURCE_THIS_SUBSTREAM,
                           5};
    mix.external.has_left = 1;
    mix.external.left = 1;
    mix.external.has_centre = 1;
    mix.external.centre = 2;
    mix.external.has_right = 1;
    mix.external.right = 3;
    mix.external.has_left_surround = 1;
    mix.external.left_surround = 4;
    mix.external.has_lfe = 1;
    mix.external.lfe = 6;
    mix.external.has_dmixscl = 1;
    mix.external.dmixscl = 7;
    mix.external.has_auxiliary = 1;
    mix.external.has_auxiliary2 = 1;
    mix.external.auxiliary2 = 9;
    mix.has_speech = 1;
    mix.speech = {.spchdat = 10,
                  .has_additional = 1,
                  .spchdat1 = 11,
                  .spchan1att = 2,
                  .has_more = 1,
                  .spchdat2 = 12,
                  .spchan2att = 6};
    mix.has_blkmixcfginfo = 1;
    mix.blkmixcfginfo[0] = 21;
    mix.blkmixcfginfo[4] = 0;
    return mix;
}

void check_same(const iclforge_premix_compression_t& a, const iclforge_premix_compression_t& b) {
    CHECK(a.premixcmpsel == b.premixcmpsel);
    CHECK(a.drcsrc == b.drcsrc);
    CHECK(a.premixcmpscl == b.premixcmpscl);
}

void check_same(const iclforge_mix_metadata_t& a, const iclforge_mix_metadata_t& b) {
    CHECK(a.dmixmod == b.dmixmod);
    CHECK(a.ltrtcmixlev == b.ltrtcmixlev);
    CHECK(a.lorocmixlev == b.lorocmixlev);
    CHECK(a.ltrtsurmixlev == b.ltrtsurmixlev);
    CHECK(a.lorosurmixlev == b.lorosurmixlev);
    CHECK(a.has_lfemixlevcod == b.has_lfemixlevcod);
    CHECK(a.lfemixlevcod == b.lfemixlevcod);
    CHECK(a.has_pgmscl == b.has_pgmscl);
    CHECK(a.pgmscl == b.pgmscl);
    CHECK(a.has_pgmscl2 == b.has_pgmscl2);
    CHECK(a.pgmscl2 == b.pgmscl2);
    CHECK(a.has_extpgmscl == b.has_extpgmscl);
    CHECK(a.extpgmscl == b.extpgmscl);
    CHECK(a.mixdef == b.mixdef);
    check_same(a.premix, b.premix);
    CHECK(a.mixdef_reserved == b.mixdef_reserved);
    CHECK(a.has_external == b.has_external);
    check_same(a.external.premix, b.external.premix);
    CHECK(a.external.has_left == b.external.has_left);
    CHECK(a.external.left == b.external.left);
    CHECK(a.external.has_centre == b.external.has_centre);
    CHECK(a.external.centre == b.external.centre);
    CHECK(a.external.has_right == b.external.has_right);
    CHECK(a.external.right == b.external.right);
    CHECK(a.external.has_left_surround == b.external.has_left_surround);
    CHECK(a.external.left_surround == b.external.left_surround);
    CHECK(a.external.has_right_surround == b.external.has_right_surround);
    CHECK(a.external.right_surround == b.external.right_surround);
    CHECK(a.external.has_lfe == b.external.has_lfe);
    CHECK(a.external.lfe == b.external.lfe);
    CHECK(a.external.has_dmixscl == b.external.has_dmixscl);
    CHECK(a.external.dmixscl == b.external.dmixscl);
    CHECK(a.external.has_auxiliary == b.external.has_auxiliary);
    CHECK(a.external.has_auxiliary1 == b.external.has_auxiliary1);
    CHECK(a.external.auxiliary1 == b.external.auxiliary1);
    CHECK(a.external.has_auxiliary2 == b.external.has_auxiliary2);
    CHECK(a.external.auxiliary2 == b.external.auxiliary2);
    CHECK(a.has_speech == b.has_speech);
    CHECK(a.speech.spchdat == b.speech.spchdat);
    CHECK(a.speech.has_additional == b.speech.has_additional);
    CHECK(a.speech.spchdat1 == b.speech.spchdat1);
    CHECK(a.speech.spchan1att == b.speech.spchan1att);
    CHECK(a.speech.has_more == b.speech.has_more);
    CHECK(a.speech.spchdat2 == b.speech.spchdat2);
    CHECK(a.speech.spchan2att == b.speech.spchan2att);
    CHECK(a.has_pan == b.has_pan);
    CHECK(a.pan.panmean == b.pan.panmean);
    CHECK(a.pan.paninfo == b.pan.paninfo);
    CHECK(a.has_pan2 == b.has_pan2);
    CHECK(a.pan2.panmean == b.pan2.panmean);
    CHECK(a.pan2.paninfo == b.pan2.paninfo);
    CHECK(a.has_blkmixcfginfo == b.has_blkmixcfginfo);
    CHECK(std::ranges::equal(a.blkmixcfginfo, b.blkmixcfginfo));
}

void check_same(const iclforge_audio_production_t& a, const iclforge_audio_production_t& b) {
    CHECK(a.mixlevel == b.mixlevel);
    CHECK(a.roomtyp == b.roomtyp);
    CHECK(a.adconvtyp == b.adconvtyp);
}

void check_same(const iclforge_bsi_info_t& a, const iclforge_bsi_info_t& b) {
    CHECK(a.bsmod == b.bsmod);
    CHECK(a.dsurmod == b.dsurmod);
    CHECK(a.dheadphonmod == b.dheadphonmod);
    CHECK(a.dsurexmod == b.dsurexmod);
    CHECK(a.langcod == b.langcod);
    CHECK(a.langcod2 == b.langcod2);
    CHECK(a.has_audprod == b.has_audprod);
    check_same(a.audprod, b.audprod);
    CHECK(a.has_audprod2 == b.has_audprod2);
    check_same(a.audprod2, b.audprod2);
    CHECK(a.copyrightb == b.copyrightb);
    CHECK(a.origbs == b.origbs);
    CHECK(a.has_timecod1 == b.has_timecod1);
    CHECK(a.timecod1_hours == b.timecod1_hours);
    CHECK(a.timecod1_minutes == b.timecod1_minutes);
    CHECK(a.timecod1_eight_seconds == b.timecod1_eight_seconds);
    CHECK(a.has_timecod2 == b.has_timecod2);
    CHECK(a.timecod2_seconds == b.timecod2_seconds);
    CHECK(a.timecod2_frames == b.timecod2_frames);
    CHECK(a.timecod2_sixty_fourths == b.timecod2_sixty_fourths);
    CHECK(a.sourcefscod == b.sourcefscod);
}

struct Reported {
    int has_mixing = -1;
    iclforge_mix_metadata_t mixing{};
    int has_info = -1;
    iclforge_bsi_info_t info{};
};

// The metadata of one frame through the substream accessors, which have to agree with the
// access unit's.
Reported decode_eac3(const Bytes& frame) {
    iclforge_decoder_config_t config;
    iclforge_decoder_config_init(&config);
    Reported out;

    iclforge_eac3_decoder_t* decoder = nullptr;
    REQUIRE(iclforge_eac3_decoder_create(&config, &decoder) == ICLFORGE_OK);
    iclforge_decoded_substream_t* substream = nullptr;
    REQUIRE(iclforge_eac3_decoder_decode_substream(decoder, frame.data(), frame.size(),
                                                   &substream) == ICLFORGE_OK);
    out.has_mixing = iclforge_decoded_substream_mixing(substream, &out.mixing);
    out.has_info = iclforge_decoded_substream_info(substream, &out.info);
    iclforge_decoded_substream_destroy(substream);
    iclforge_eac3_decoder_destroy(decoder);

    decoder = nullptr;
    REQUIRE(iclforge_eac3_decoder_create(&config, &decoder) == ICLFORGE_OK);
    iclforge_decoded_access_unit_t* unit = nullptr;
    REQUIRE(iclforge_eac3_decoder_decode_access_unit(decoder, frame.data(), frame.size(), &unit) ==
            ICLFORGE_OK);
    iclforge_mix_metadata_t mixing{};
    iclforge_bsi_info_t info{};
    CHECK(iclforge_decoded_access_unit_mixing(unit, &mixing) == out.has_mixing);
    CHECK(iclforge_decoded_access_unit_info(unit, &info) == out.has_info);
    check_same(mixing, out.mixing);
    check_same(info, out.info);
    iclforge_decoded_access_unit_destroy(unit);
    iclforge_eac3_decoder_destroy(decoder);
    return out;
}

iclforge_eac3_frame_config_t eac3_config(iclforge_acmod_t acmod, std::uint32_t kbps) {
    iclforge_eac3_frame_config_t config;
    iclforge_eac3_frame_config_init(&config);
    config.acmod = acmod;
    config.bitrate_kbps = kbps;
    return config;
}

}  // namespace

TEST_CASE("the metadata structures start at the C++ structures' defaults", "[capi][metadata]") {
    iclforge_bsi_info_t info;
    iclforge_bsi_info_init(&info);
    CHECK(info.bsmod == ICLFORGE_BITSTREAM_MODE_COMPLETE_MAIN);
    CHECK(info.origbs == 1);
    CHECK(info.copyrightb == 0);
    CHECK(info.has_audprod == 0);
    CHECK(info.has_timecod1 == 0);

    iclforge_mix_metadata_t mix;
    iclforge_mix_metadata_init(&mix);
    CHECK(mix.dmixmod == ICLFORGE_DOWNMIX_MODE_NOT_INDICATED);
    CHECK(mix.ltrtcmixlev == ICLFORGE_MIX_LEVEL_MINUS_3DB);
    CHECK(mix.lorosurmixlev == ICLFORGE_MIX_LEVEL_MINUS_3DB);
    CHECK(mix.mixdef == ICLFORGE_MIX_DEFINITION_NONE);
    CHECK(mix.has_blkmixcfginfo == 0);
    CHECK(std::ranges::all_of(mix.blkmixcfginfo, [](int word) { return word == -1; }));

    iclforge_alternate_bsi_t alternate;
    iclforge_alternate_bsi_init(&alternate);
    CHECK(alternate.has_mix == 0);
    CHECK(alternate.mix.lorocmixlev == ICLFORGE_MIX_LEVEL_MINUS_3DB);
    CHECK(alternate.has_extended == 0);

    iclforge_eac3_frame_config_t eac3;
    iclforge_eac3_frame_config_init(&eac3);
    CHECK(eac3.numblkscod == 3);
    CHECK(eac3.has_vbr == 0);
    CHECK(eac3.vbr.quality == 0.5);
    CHECK(eac3.vbr.abr_target_kbps == 192);
    CHECK(eac3.vbr.abr_window_frames == 32);
    CHECK(eac3.chbwcod == -1);
    CHECK(eac3.fgaincod == -1);
    CHECK(eac3.dither == 1);
    CHECK(eac3.delta_allocation == 1);
    CHECK(eac3.search == ICLFORGE_ENCODER_SEARCH_NONE);
    CHECK(eac3.heavy.dialogue_target_dbfs == meta::HeavyConfig{}.dialogue_target_dbfs);
    CHECK(eac3.mixing == nullptr);
    CHECK(eac3.info == nullptr);

    iclforge_encoder_config_t ac3;
    iclforge_encoder_config_init(&ac3);
    CHECK(ac3.fgaincod == -1);
    CHECK(ac3.dither == 1);
    CHECK(ac3.delta_allocation == 1);
    CHECK(ac3.search == ICLFORGE_ENCODER_SEARCH_NONE);
    CHECK(ac3.info == nullptr);
    CHECK(ac3.alternate_bsi == nullptr);

    // NULL is not a crash anywhere here.
    iclforge_bsi_info_init(nullptr);
    iclforge_mix_metadata_init(nullptr);
    iclforge_alternate_bsi_init(nullptr);
    CHECK(iclforge_decoded_substream_mixing(nullptr, &mix) == 0);
    CHECK(iclforge_decoded_substream_info(nullptr, &info) == 0);
    CHECK(iclforge_decoded_access_unit_mixing(nullptr, &mix) == 0);
    CHECK(iclforge_decoded_access_unit_info(nullptr, &info) == 0);
    CHECK(iclforge_decoded_frame_alternate_bsi(nullptr, &alternate) == 0);
    iclforge_decoded_frame_info(nullptr, &info);
    CHECK(iclforge_eac3_access_unit_encoder_samples_per_frame(nullptr) == 0);
}

TEST_CASE("E-AC-3 mixing and informational metadata come back out of the decoder",
          "[capi][eac3][metadata]") {
    auto config = eac3_config(ICLFORGE_ACMOD_3_2, 448);
    config.lfe = 1;

    SECTION("neither group is sent unless asked for") {
        const auto got = decode_eac3(encode_eac3(config, 1).front());
        CHECK(got.has_mixing == 0);
        CHECK(got.has_info == 0);
    }
    SECTION("every field a 5.1 programme can carry") {
        const iclforge_mix_metadata_t mix = full_mixing();
        iclforge_bsi_info_t info;
        iclforge_bsi_info_init(&info);
        info.bsmod = ICLFORGE_BITSTREAM_MODE_COMMENTARY;
        info.dsurexmod = ICLFORGE_SURROUND_EX_MODE_PRO_LOGIC_IIZ;
        info.has_audprod = 1;
        info.audprod = {25, ICLFORGE_ROOM_TYPE_SMALL_FLAT, ICLFORGE_AD_CONVERTER_HDCD};
        info.copyrightb = 1;
        info.origbs = 0;
        info.sourcefscod = 1;
        config.mixing = &mix;
        config.info = &info;
        const auto got = decode_eac3(encode_eac3(config, 1).front());
        REQUIRE(got.has_mixing == 1);
        REQUIRE(got.has_info == 1);
        check_same(got.mixing, mix);
        check_same(got.info, info);
    }
    SECTION("the other two mixing definitions") {
        iclforge_mix_metadata_t mix;
        iclforge_mix_metadata_init(&mix);
        config.mixing = &mix;
        mix.mixdef = ICLFORGE_MIX_DEFINITION_PREMIX;
        mix.premix = {ICLFORGE_PREMIX_COMPRESSION_COMPR, ICLFORGE_MIX_DRC_SOURCE_THIS_SUBSTREAM, 7};
        check_same(decode_eac3(encode_eac3(config, 1).front()).mixing, mix);

        iclforge_mix_metadata_init(&mix);
        mix.mixdef = ICLFORGE_MIX_DEFINITION_RESERVED;
        mix.mixdef_reserved = 0x0ABC;
        check_same(decode_eac3(encode_eac3(config, 1).front()).mixing, mix);
    }
    SECTION("2/0's own fields") {
        config = eac3_config(ICLFORGE_ACMOD_2_0, 192);
        iclforge_bsi_info_t info;
        iclforge_bsi_info_init(&info);
        info.dsurmod = ICLFORGE_SURROUND_MODE_DOLBY_SURROUND;
        info.dheadphonmod = ICLFORGE_HEADPHONE_MODE_DOLBY_HEADPHONE;
        config.info = &info;
        const auto got = decode_eac3(encode_eac3(config, 1).front());
        REQUIRE(got.has_info == 1);
        check_same(got.info, info);
    }
    SECTION("dual mono's second programme") {
        config = eac3_config(ICLFORGE_ACMOD_DUAL_MONO, 192);
        CHECK(eac3_status(config) == ICLFORGE_ERROR_ENCODE_INVALID_DIALNORM);
        config.dialnorm = 27;
        config.has_dialnorm2 = 1;
        config.dialnorm2 = 19;
        iclforge_mix_metadata_t mix;
        iclforge_mix_metadata_init(&mix);
        mix.has_pgmscl2 = 1;
        mix.pgmscl2 = 40;
        mix.has_pan = 1;
        mix.pan = {239, 5};
        mix.has_pan2 = 1;
        mix.pan2 = {80, 63};
        iclforge_bsi_info_t info;
        iclforge_bsi_info_init(&info);
        info.has_audprod2 = 1;
        info.audprod2 = {3, ICLFORGE_ROOM_TYPE_LARGE_X_CURVE, ICLFORGE_AD_CONVERTER_STANDARD};
        config.mixing = &mix;
        config.info = &info;
        const Bytes frame = encode_eac3(config, 1).front();
        const auto got = decode_eac3(frame);
        check_same(got.mixing, mix);
        check_same(got.info, info);
    }
}

TEST_CASE("AC-3 informational metadata and Annex D's fields come back out of the decoder",
          "[capi][metadata]") {
    iclforge_encoder_config_t config;
    iclforge_encoder_config_init(&config);
    config.acmod = ICLFORGE_ACMOD_2_0;
    iclforge_decoder_config_t decoder_config;
    iclforge_decoder_config_init(&decoder_config);

    const auto decode = [&](iclforge_bsi_info_t& info, iclforge_alternate_bsi_t& alternate) {
        const Bytes bytes = encode_ac3(config);
        iclforge_decoder_t* decoder = nullptr;
        REQUIRE(iclforge_decoder_create(&decoder_config, &decoder) == ICLFORGE_OK);
        iclforge_decoded_frame_t* frame = nullptr;
        REQUIRE(iclforge_decoder_decode_frame(decoder, bytes.data(), bytes.size(), &frame) ==
                ICLFORGE_OK);
        iclforge_decoded_frame_info(frame, &info);
        const int has_alternate = iclforge_decoded_frame_alternate_bsi(frame, &alternate);
        iclforge_decoded_frame_destroy(frame);
        iclforge_decoder_destroy(decoder);
        return has_alternate;
    };

    iclforge_bsi_info_t info;
    iclforge_bsi_info_init(&info);
    info.bsmod = ICLFORGE_BITSTREAM_MODE_HEARING_IMPAIRED;
    info.dsurmod = ICLFORGE_SURROUND_MODE_NOT_DOLBY_SURROUND;
    info.langcod = 1;
    info.has_audprod = 1;
    info.audprod = {31, ICLFORGE_ROOM_TYPE_LARGE_X_CURVE, ICLFORGE_AD_CONVERTER_STANDARD};
    info.copyrightb = 1;
    info.origbs = 0;
    config.info = &info;
    iclforge_bsi_info_t got_info{};
    iclforge_alternate_bsi_t got_alternate{};

    SECTION("with a time code") {
        info.has_timecod1 = 1;
        info.timecod1_hours = 23;
        info.timecod1_minutes = 58;
        info.timecod1_eight_seconds = 7;
        info.has_timecod2 = 1;
        info.timecod2_seconds = 5;
        info.timecod2_frames = 29;
        info.timecod2_sixty_fourths = 62;
        CHECK(decode(got_info, got_alternate) == 0);
        check_same(got_info, info);

        iclforge_alternate_bsi_t alternate;
        iclforge_alternate_bsi_init(&alternate);
        config.alternate_bsi = &alternate;
        CHECK(ac3_status(config) == ICLFORGE_ERROR_ENCODE_INVALID_BSI);
    }
    SECTION("with Annex D's alternate syntax") {
        iclforge_alternate_bsi_t alternate;
        iclforge_alternate_bsi_init(&alternate);
        alternate.has_mix = 1;
        alternate.mix.dmixmod = ICLFORGE_DOWNMIX_MODE_LTRT;
        alternate.mix.ltrtcmixlev = ICLFORGE_MIX_LEVEL_UNITY;
        alternate.mix.lorocmixlev = ICLFORGE_MIX_LEVEL_PLUS_3DB;
        alternate.mix.ltrtsurmixlev = ICLFORGE_MIX_LEVEL_MINUS_1_5DB;
        alternate.mix.lorosurmixlev = ICLFORGE_MIX_LEVEL_MINUS_6DB;
        alternate.has_extended = 1;
        alternate.dsurexmod = ICLFORGE_SURROUND_EX_MODE_SURROUND_EX;
        alternate.dheadphonmod = ICLFORGE_HEADPHONE_MODE_DOLBY_HEADPHONE;
        alternate.adconvtyp = ICLFORGE_AD_CONVERTER_HDCD;
        alternate.encinfo = 1;
        config.alternate_bsi = &alternate;
        REQUIRE(decode(got_info, got_alternate) == 1);
        check_same(got_info, info);
        CHECK(got_alternate.has_mix == 1);
        check_same(got_alternate.mix, alternate.mix);
        CHECK(got_alternate.has_extended == 1);
        CHECK(got_alternate.dsurexmod == alternate.dsurexmod);
        CHECK(got_alternate.dheadphonmod == alternate.dheadphonmod);
        CHECK(got_alternate.adconvtyp == alternate.adconvtyp);
        CHECK(got_alternate.encinfo == 1);
        CHECK(got_alternate.xbsi2 == 0);
    }
}

TEST_CASE("the C configurations give the bytes of the same C++ configuration",
          "[capi][eac3][metadata]") {
    // Each value differs from its default, so a field that the translation drops or swaps
    // changes the bytes.
    SECTION("E-AC-3") {
        auto config = eac3_config(ICLFORGE_ACMOD_DUAL_MONO, 128);
        config.dialnorm = 24;
        config.has_dialnorm2 = 1;
        config.dialnorm2 = 18;
        config.chbwcod = 33;
        config.fgaincod = 2;
        config.dither = 0;
        config.delta_allocation = 0;
        config.search = ICLFORGE_ENCODER_SEARCH_DISTORTION;
        config.has_drc = 1;
        config.drc_profile = ICLFORGE_DRC_SPEECH;
        config.has_drc2 = 1;
        config.drc2_profile = ICLFORGE_DRC_MUSIC_LIGHT;
        config.has_heavy = 1;
        config.heavy.dialogue_target_dbfs = -17.0;
        config.has_heavy2 = 1;
        config.heavy2.peak_ceiling_dbfs = -3.0;
        config.has_vbr = 1;
        config.vbr.quality = 0.4;
        config.vbr.has_min_kbps = 1;
        config.vbr.min_kbps = 64;
        config.vbr.has_max_kbps = 1;
        config.vbr.max_kbps = 256;
        config.vbr.has_nominal_kbps = 1;
        config.vbr.nominal_kbps = 160;

        iclforge::ac3::eac3::FrameConfig cpp;
        cpp.acmod = iclforge::ac3::Acmod::kDualMono;
        cpp.bitrate_kbps = 128;
        cpp.dialnorm = 24;
        cpp.dialnorm2 = 18;
        cpp.chbwcod = 33;
        cpp.fgaincod = 2;
        cpp.dither = false;
        cpp.delta_allocation = false;
        cpp.search = iclforge::ac3::quality::Criterion::kDistortion;
        cpp.drc = meta::profile(meta::ProfileId::kSpeech);
        cpp.drc2 = meta::profile(meta::ProfileId::kMusicLight);
        cpp.heavy.emplace().dialogue_target_dbfs = -17.0;
        cpp.heavy2.emplace().peak_ceiling_dbfs = -3.0;
        auto& vbr = cpp.vbr.emplace();
        vbr.quality = 0.4;
        vbr.min_kbps = 64;
        vbr.max_kbps = 256;
        vbr.nominal_kbps = 160;

        const auto frames = encode_eac3(config, 4);
        iclforge::ac3::eac3::FrameEncoder encoder(cpp);
        Programme programme(2, ICLFORGE_SAMPLES_PER_FRAME);
        for (const Bytes& frame : frames) {
            programme.next();
            const auto expected = encoder.encode_frame(programme.spans());
            REQUIRE(expected.has_value());
            REQUIRE(expected->size() == frame.size());
            CHECK(std::memcmp(expected->data(), frame.data(), frame.size()) == 0);
        }
    }
    SECTION("AC-3") {
        iclforge_encoder_config_t config;
        iclforge_encoder_config_init(&config);
        config.acmod = ICLFORGE_ACMOD_3_2;
        config.bitrate_kbps = 256;
        config.fgaincod = 1;
        config.dither = 0;
        config.delta_allocation = 0;
        config.search = ICLFORGE_ENCODER_SEARCH_PERCEPTUAL;

        iclforge::ac3::EncoderConfig cpp;
        cpp.acmod = iclforge::ac3::Acmod::k3_2;
        cpp.bitrate_kbps = 256;
        cpp.fgaincod = 1;
        cpp.dither = false;
        cpp.delta_allocation = false;
        cpp.search = iclforge::ac3::quality::Criterion::kPerceptual;

        const Bytes frame = encode_ac3(config);
        iclforge::ac3::FrameEncoder encoder(cpp);
        Programme programme(5, ICLFORGE_SAMPLES_PER_FRAME);
        programme.next();
        const auto expected = encoder.encode_frame(programme.spans());
        REQUIRE(expected.has_value());
        REQUIRE(expected->size() == frame.size());
        CHECK(std::memcmp(expected->data(), frame.data(), frame.size()) == 0);
    }
    SECTION("a convertible E-AC-3 substream") {
        auto config = eac3_config(ICLFORGE_ACMOD_2_0, 192);
        config.strmtyp = ICLFORGE_STREAM_TYPE_CONVERTIBLE;
        CHECK(eac3_status(config) == ICLFORGE_ERROR_ENCODE_INVALID_SUBSTREAM);
        config.has_ac3_frmsizecod = 1;
        config.ac3_frmsizecod = 20;
        CHECK(eac3_status(config) == ICLFORGE_OK);
        config.ac3_frmsizecod = 38;
        CHECK(eac3_status(config) == ICLFORGE_ERROR_ENCODE_INVALID_SUBSTREAM);
    }
}

TEST_CASE("short E-AC-3 syncframes carry the samples their encoder asks for", "[capi][eac3]") {
    const int numblkscod = GENERATE(0, 1, 2, 3);
    const std::size_t samples = std::vector<std::size_t>{256, 512, 768, 1536}.at(
        static_cast<std::size_t>(numblkscod));
    CAPTURE(numblkscod);

    auto independent = eac3_config(ICLFORGE_ACMOD_3_2, 640);
    independent.lfe = 1;
    independent.numblkscod = numblkscod;
    auto dependent = eac3_config(ICLFORGE_ACMOD_2_0, 256);
    dependent.has_chanmap = 1;
    dependent.chanmap = ICLFORGE_CHANMAP_512_HEIGHT;
    dependent.numblkscod = numblkscod;

    iclforge_eac3_encoder_t* single = nullptr;
    REQUIRE(iclforge_eac3_encoder_create(&independent, &single) == ICLFORGE_OK);
    CHECK(iclforge_eac3_encoder_samples_per_frame(single) == samples);
    iclforge_eac3_encoder_destroy(single);

    iclforge_eac3_access_unit_encoder_t* encoder = nullptr;
    REQUIRE(iclforge_eac3_access_unit_encoder_create(&independent, &dependent, 1, &encoder) ==
            ICLFORGE_OK);
    REQUIRE(iclforge_eac3_access_unit_encoder_samples_per_frame(encoder) == samples);
    REQUIRE(iclforge_eac3_access_unit_encoder_channel_count(encoder) == 8);

    iclforge_decoder_config_t decoder_config;
    iclforge_decoder_config_init(&decoder_config);
    iclforge_eac3_decoder_t* decoder = nullptr;
    REQUIRE(iclforge_eac3_decoder_create(&decoder_config, &decoder) == ICLFORGE_OK);

    Programme programme(8, samples);
    for (int i = 0; i < 3; ++i) {
        const float* const* channels = programme.next();
        iclforge_eac3_access_unit_t* unit = nullptr;
        CHECK(iclforge_eac3_access_unit_encoder_encode(encoder, channels, 8, samples + 256, nullptr,
                                                       0, &unit) == ICLFORGE_ERROR_INVALID_ARGUMENT);
        REQUIRE(iclforge_eac3_access_unit_encoder_encode(encoder, channels, 8, samples, nullptr, 0,
                                                         &unit) == ICLFORGE_OK);
        iclforge_decoded_access_unit_t* decoded = nullptr;
        REQUIRE(iclforge_eac3_decoder_decode_access_unit(
                    decoder, iclforge_eac3_access_unit_data(unit),
                    iclforge_eac3_access_unit_size(unit), &decoded) == ICLFORGE_OK);
        CHECK(iclforge_decoded_access_unit_numblkscod(decoded) == numblkscod);
        CHECK(iclforge_decoded_access_unit_channel_count(decoded) == 8);
        CHECK(iclforge_decoded_access_unit_samples_per_channel(decoded) == samples);
        iclforge_decoded_access_unit_destroy(decoded);
        iclforge_eac3_access_unit_destroy(unit);
    }
    iclforge_eac3_decoder_destroy(decoder);
    iclforge_eac3_access_unit_encoder_destroy(encoder);
}

TEST_CASE("the E-AC-3 rate follows the content, and an average rate holds", "[capi][eac3]") {
    auto config = eac3_config(ICLFORGE_ACMOD_2_0, 192);
    config.has_vbr = 1;
    config.vbr.quality = 0.3;
    const auto free_running = encode_eac3(config, 8);
    const auto [smallest, largest] = std::ranges::minmax(
        free_running, {}, [](const Bytes& frame) { return frame.size(); });
    CHECK(smallest.size() < largest.size());

    config.vbr.has_abr = 1;
    config.vbr.abr_target_kbps = 128;
    config.vbr.abr_window_frames = 8;
    // Not read with an average rate, so not a reason to refuse one either.
    config.vbr.quality = std::numeric_limits<double>::quiet_NaN();
    const auto averaged = encode_eac3(config, 64);
    std::size_t total = 0;
    for (const Bytes& frame : averaged) {
        total += frame.size();
    }
    const double kbps = static_cast<double>(total) * 8.0 / (64.0 * 32.0);
    CHECK(kbps > 128.0 * 0.95);
    CHECK(kbps < 128.0 * 1.05);
}

TEST_CASE("the C encoders refuse codes their fields do not have", "[capi][eac3][metadata]") {
    iclforge_mix_metadata_t mix;
    iclforge_mix_metadata_init(&mix);
    iclforge_bsi_info_t info;
    iclforge_bsi_info_init(&info);

    SECTION("E-AC-3") {
        auto config = eac3_config(ICLFORGE_ACMOD_2_0, 192);
        config.mixing = &mix;
        config.info = &info;
        REQUIRE(eac3_status(config) == ICLFORGE_OK);
        auto expected = ICLFORGE_ERROR_INVALID_ARGUMENT;

        SECTION("sample_rate") { store_code(config.sample_rate, 6); }
        SECTION("acmod") { store_code(config.acmod, 8); }
        SECTION("strmtyp") { store_code(config.strmtyp, 4); }
        SECTION("search") { store_code(config.search, 3); }
        SECTION("search below") { store_code(config.search, -1); }
        SECTION("chbwcod") { config.chbwcod = 61; }
        SECTION("fgaincod") { config.fgaincod = 8; }
        SECTION("drc_profile") {
            config.has_drc = 1;
            store_code(config.drc_profile, 5);
        }
        SECTION("quality") {
            config.has_vbr = 1;
            config.vbr.quality = GENERATE(-0.1, 1.1, std::numeric_limits<double>::quiet_NaN());
        }
        SECTION("reserved") { config.reserved[ICLFORGE_CONFIG_RESERVED_WORDS - 1] = 1; }
        SECTION("dmixmod") { store_code(mix.dmixmod, 4); }
        SECTION("a centre level") { store_code(mix.lorocmixlev, 8); }
        SECTION("mixdef") { store_code(mix.mixdef, 4); }
        SECTION("external premix") {
            mix.has_external = 1;
            store_code(mix.external.premix.drcsrc, 2);
        }
        SECTION("bsmod") { store_code(info.bsmod, 8); }
        SECTION("dsurexmod") { store_code(info.dsurexmod, 4); }
        SECTION("roomtyp") {
            info.has_audprod = 1;
            store_code(info.audprod.roomtyp, 3);
        }
        // From here on the values fit the structure, and the encoder has its own answer.
        SECTION("numblkscod") {
            config.numblkscod = 4;
            expected = ICLFORGE_ERROR_ENCODE_INVALID_SUBSTREAM;
        }
        SECTION("reserved dmixmod") {
            mix.dmixmod = ICLFORGE_DOWNMIX_MODE_RESERVED;
            expected = ICLFORGE_ERROR_ENCODE_INVALID_MIX_LEVEL;
        }
        SECTION("reserved surround level") {
            mix.ltrtsurmixlev = ICLFORGE_MIX_LEVEL_UNITY;
            expected = ICLFORGE_ERROR_ENCODE_INVALID_MIX_LEVEL;
        }
        SECTION("pan") {
            mix.has_pan = 1;
            mix.pan.panmean = 240;
            expected = ICLFORGE_ERROR_ENCODE_INVALID_BSI;
        }
        SECTION("mixlevel") {
            info.has_audprod = 1;
            info.audprod.mixlevel = 32;
            expected = ICLFORGE_ERROR_ENCODE_INVALID_BSI;
        }
        CHECK(eac3_status(config) == expected);
        if (expected == ICLFORGE_ERROR_INVALID_ARGUMENT) {
            // The access-unit encoder looks at every configuration it takes.
            const auto good = eac3_config(ICLFORGE_ACMOD_2_0, 192);
            iclforge_eac3_access_unit_encoder_t* encoder = nullptr;
            CHECK(iclforge_eac3_access_unit_encoder_create(&config, nullptr, 0, &encoder) ==
                  expected);
            CHECK(iclforge_eac3_access_unit_encoder_create(&good, &config, 1, &encoder) == expected);
            CHECK(encoder == nullptr);
        }
    }
    SECTION("AC-3") {
        iclforge_encoder_config_t config;
        iclforge_encoder_config_init(&config);
        iclforge_alternate_bsi_t alternate;
        iclforge_alternate_bsi_init(&alternate);
        config.info = &info;
        config.alternate_bsi = &alternate;
        REQUIRE(ac3_status(config) == ICLFORGE_OK);
        SECTION("cmixlev") { store_code(config.cmixlev, 3); }
        SECTION("surmixlev") { store_code(config.surmixlev, 3); }
        SECTION("fgaincod") { config.fgaincod = 8; }
        SECTION("search") { store_code(config.search, 3); }
        SECTION("dsurmod") { store_code(info.dsurmod, 3); }
        SECTION("reserved") { config.reserved[0] = 1; }
        SECTION("alternate level") {
            alternate.has_mix = 1;
            store_code(alternate.mix.ltrtcmixlev, 8);
        }
        SECTION("alternate dheadphonmod") {
            alternate.has_extended = 1;
            store_code(alternate.dheadphonmod, 3);
        }
        CHECK(ac3_status(config) == ICLFORGE_ERROR_INVALID_ARGUMENT);
    }
    SECTION("the reserved words of the decoder and Atmos configurations") {
        iclforge_decoder_config_t decoder_config;
        iclforge_decoder_config_init(&decoder_config);
        decoder_config.reserved[3] = 1;
        iclforge_decoder_t* decoder = nullptr;
        iclforge_eac3_decoder_t* eac3_decoder = nullptr;
        iclforge_karaoke_config_t karaoke;
        iclforge_karaoke_config_init(&karaoke);
        CHECK(iclforge_decoder_create(&decoder_config, &decoder) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
        CHECK(iclforge_decoder_create_with_karaoke(&decoder_config, &karaoke, &decoder) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
        CHECK(iclforge_eac3_decoder_create(&decoder_config, &eac3_decoder) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);

        iclforge_atmos_config_t atmos_config;
        iclforge_atmos_config_init(&atmos_config);
        atmos_config.reserved[0] = 1;
        iclforge_atmos_encoder_t* atmos = nullptr;
        CHECK(iclforge_atmos_encoder_create(&atmos_config, 1, &atmos) ==
              ICLFORGE_ERROR_INVALID_ARGUMENT);
    }
}
