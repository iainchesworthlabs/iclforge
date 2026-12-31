// The service metadata structures (iclforge_bsi_info_t, iclforge_mix_metadata_t and
// iclforge_alternate_bsi_t) both ways: to the C++ structures for the encoders, and from them
// for the _init() functions and the decoders' accessors.

#include <cstdint>
#include <iterator>
#include <optional>

#include "internal.hpp"

namespace {

namespace meta = iclforge::ac3::meta;
using iclforge_c::code_in_range;

std::optional<int> optional_int(int has, int value) {
    return has != 0 ? std::optional<int>(value) : std::nullopt;
}

void store(const std::optional<int>& value, int& has, int& out) {
    has = value.has_value() ? 1 : 0;
    out = value.value_or(0);
}

bool codes_in_range(const iclforge_audio_production_t& production) {
    return code_in_range(production.roomtyp, ICLFORGE_ROOM_TYPE_SMALL_FLAT) &&
           code_in_range(production.adconvtyp, ICLFORGE_AD_CONVERTER_HDCD);
}

bool codes_in_range(const iclforge_premix_compression_t& premix) {
    return code_in_range(premix.premixcmpsel, ICLFORGE_PREMIX_COMPRESSION_COMPR) &&
           code_in_range(premix.drcsrc, ICLFORGE_MIX_DRC_SOURCE_THIS_SUBSTREAM);
}

meta::AudioProduction production_to_cpp(const iclforge_audio_production_t& production) {
    return {.mixlevel = production.mixlevel,
            .roomtyp = static_cast<meta::RoomType>(production.roomtyp),
            .adconvtyp = static_cast<meta::AdConverterType>(production.adconvtyp)};
}

iclforge_audio_production_t production_from_cpp(const meta::AudioProduction& production) {
    return {.mixlevel = production.mixlevel,
            .roomtyp = static_cast<iclforge_room_type_t>(production.roomtyp),
            .adconvtyp = static_cast<iclforge_ad_converter_type_t>(production.adconvtyp)};
}

meta::PremixCompression premix_to_cpp(const iclforge_premix_compression_t& premix) {
    return {.premixcmpsel = static_cast<meta::PremixCompressionSource>(premix.premixcmpsel),
            .drcsrc = static_cast<meta::DrcSource>(premix.drcsrc),
            .premixcmpscl = premix.premixcmpscl};
}

iclforge_premix_compression_t premix_from_cpp(const meta::PremixCompression& premix) {
    return {.premixcmpsel = static_cast<iclforge_premix_compression_source_t>(premix.premixcmpsel),
            .drcsrc = static_cast<iclforge_mix_drc_source_t>(premix.drcsrc),
            .premixcmpscl = premix.premixcmpscl};
}

meta::ExternalScales external_to_cpp(const iclforge_external_scales_t& external) {
    meta::ExternalScales out;
    out.premix = premix_to_cpp(external.premix);
    out.left = optional_int(external.has_left, external.left);
    out.centre = optional_int(external.has_centre, external.centre);
    out.right = optional_int(external.has_right, external.right);
    out.left_surround = optional_int(external.has_left_surround, external.left_surround);
    out.right_surround = optional_int(external.has_right_surround, external.right_surround);
    out.lfe = optional_int(external.has_lfe, external.lfe);
    out.dmixscl = optional_int(external.has_dmixscl, external.dmixscl);
    if (external.has_auxiliary != 0) {
        out.auxiliary = {optional_int(external.has_auxiliary1, external.auxiliary1),
                         optional_int(external.has_auxiliary2, external.auxiliary2)};
    }
    return out;
}

iclforge_external_scales_t external_from_cpp(const meta::ExternalScales& external) {
    iclforge_external_scales_t out{};
    out.premix = premix_from_cpp(external.premix);
    store(external.left, out.has_left, out.left);
    store(external.centre, out.has_centre, out.centre);
    store(external.right, out.has_right, out.right);
    store(external.left_surround, out.has_left_surround, out.left_surround);
    store(external.right_surround, out.has_right_surround, out.right_surround);
    store(external.lfe, out.has_lfe, out.lfe);
    store(external.dmixscl, out.has_dmixscl, out.dmixscl);
    if (external.auxiliary.has_value()) {
        out.has_auxiliary = 1;
        store((*external.auxiliary)[0], out.has_auxiliary1, out.auxiliary1);
        store((*external.auxiliary)[1], out.has_auxiliary2, out.auxiliary2);
    }
    return out;
}

meta::SpeechEnhancement speech_to_cpp(const iclforge_speech_enhancement_t& speech) {
    meta::SpeechEnhancement out;
    out.spchdat = speech.spchdat;
    if (speech.has_additional != 0) {
        auto& additional = out.additional.emplace();
        additional.spchdat1 = speech.spchdat1;
        additional.spchan1att = speech.spchan1att;
        if (speech.has_more != 0) {
            // Not emplace(): Clang says that More has no default constructor here.
            additional.more = meta::SpeechEnhancement::Additional::More{
                .spchdat2 = speech.spchdat2, .spchan2att = speech.spchan2att};
        }
    }
    return out;
}

iclforge_speech_enhancement_t speech_from_cpp(const meta::SpeechEnhancement& speech) {
    iclforge_speech_enhancement_t out{};
    out.spchdat = speech.spchdat;
    if (speech.additional.has_value()) {
        out.has_additional = 1;
        out.spchdat1 = speech.additional->spchdat1;
        out.spchan1att = speech.additional->spchan1att;
        if (speech.additional->more.has_value()) {
            out.has_more = 1;
            out.spchdat2 = speech.additional->more->spchdat2;
            out.spchan2att = speech.additional->more->spchan2att;
        }
    }
    return out;
}

std::optional<meta::PanInfo> pan_to_cpp(int has, const iclforge_pan_info_t& pan) {
    return has != 0 ? std::optional<meta::PanInfo>({.panmean = pan.panmean, .paninfo = pan.paninfo})
                    : std::nullopt;
}

void store(const std::optional<meta::PanInfo>& pan, int& has, iclforge_pan_info_t& out) {
    has = pan.has_value() ? 1 : 0;
    const meta::PanInfo value = pan.value_or(meta::PanInfo{});
    out = {.panmean = value.panmean, .paninfo = value.paninfo};
}

}  // namespace

namespace iclforge_c {

bool codes_in_range(const iclforge_bsi_info_t& info) {
    return code_in_range(info.bsmod, ICLFORGE_BITSTREAM_MODE_VOICE_OVER_OR_KARAOKE) &&
           code_in_range(info.dsurmod, ICLFORGE_SURROUND_MODE_DOLBY_SURROUND) &&
           code_in_range(info.dheadphonmod, ICLFORGE_HEADPHONE_MODE_DOLBY_HEADPHONE) &&
           code_in_range(info.dsurexmod, ICLFORGE_SURROUND_EX_MODE_PRO_LOGIC_IIZ) &&
           (info.has_audprod == 0 || ::codes_in_range(info.audprod)) &&
           (info.has_audprod2 == 0 || ::codes_in_range(info.audprod2));
}

bool codes_in_range(const iclforge_mix_metadata_t& mixing) {
    return code_in_range(mixing.dmixmod, ICLFORGE_DOWNMIX_MODE_RESERVED) &&
           code_in_range(mixing.ltrtcmixlev, ICLFORGE_MIX_LEVEL_SILENT) &&
           code_in_range(mixing.lorocmixlev, ICLFORGE_MIX_LEVEL_SILENT) &&
           code_in_range(mixing.ltrtsurmixlev, ICLFORGE_MIX_LEVEL_SILENT) &&
           code_in_range(mixing.lorosurmixlev, ICLFORGE_MIX_LEVEL_SILENT) &&
           code_in_range(mixing.mixdef, ICLFORGE_MIX_DEFINITION_EXTENDED) &&
           ::codes_in_range(mixing.premix) &&
           (mixing.has_external == 0 || ::codes_in_range(mixing.external.premix));
}

bool codes_in_range(const iclforge_alternate_bsi_t& alternate) {
    return (alternate.has_mix == 0 || codes_in_range(alternate.mix)) &&
           (alternate.has_extended == 0 ||
            (code_in_range(alternate.dsurexmod, ICLFORGE_SURROUND_EX_MODE_PRO_LOGIC_IIZ) &&
             code_in_range(alternate.dheadphonmod, ICLFORGE_HEADPHONE_MODE_DOLBY_HEADPHONE) &&
             code_in_range(alternate.adconvtyp, ICLFORGE_AD_CONVERTER_HDCD)));
}

meta::BsiInfo to_cpp(const iclforge_bsi_info_t& info) {
    meta::BsiInfo out;
    out.bsmod = static_cast<meta::BitstreamMode>(info.bsmod);
    out.dsurmod = static_cast<meta::SurroundMode>(info.dsurmod);
    out.dheadphonmod = static_cast<meta::HeadphoneMode>(info.dheadphonmod);
    out.dsurexmod = static_cast<meta::SurroundExMode>(info.dsurexmod);
    out.langcod = info.langcod != 0;
    out.langcod2 = info.langcod2 != 0;
    if (info.has_audprod != 0) {
        out.audprod = production_to_cpp(info.audprod);
    }
    if (info.has_audprod2 != 0) {
        out.audprod2 = production_to_cpp(info.audprod2);
    }
    out.copyrightb = info.copyrightb != 0;
    out.origbs = info.origbs != 0;
    if (info.has_timecod1 != 0) {
        out.timecod1 = {.hours = info.timecod1_hours,
                        .minutes = info.timecod1_minutes,
                        .eight_seconds = info.timecod1_eight_seconds};
    }
    if (info.has_timecod2 != 0) {
        out.timecod2 = {.seconds = info.timecod2_seconds,
                        .frames = info.timecod2_frames,
                        .sixty_fourths = info.timecod2_sixty_fourths};
    }
    out.sourcefscod = info.sourcefscod != 0;
    return out;
}

iclforge_bsi_info_t from_cpp(const meta::BsiInfo& info) {
    iclforge_bsi_info_t out{};
    out.bsmod = static_cast<iclforge_bitstream_mode_t>(info.bsmod);
    out.dsurmod = static_cast<iclforge_surround_mode_t>(info.dsurmod);
    out.dheadphonmod = static_cast<iclforge_headphone_mode_t>(info.dheadphonmod);
    out.dsurexmod = static_cast<iclforge_surround_ex_mode_t>(info.dsurexmod);
    out.langcod = info.langcod ? 1 : 0;
    out.langcod2 = info.langcod2 ? 1 : 0;
    out.has_audprod = info.audprod.has_value() ? 1 : 0;
    out.audprod = production_from_cpp(info.audprod.value_or(meta::AudioProduction{}));
    out.has_audprod2 = info.audprod2.has_value() ? 1 : 0;
    out.audprod2 = production_from_cpp(info.audprod2.value_or(meta::AudioProduction{}));
    out.copyrightb = info.copyrightb ? 1 : 0;
    out.origbs = info.origbs ? 1 : 0;
    if (info.timecod1.has_value()) {
        out.has_timecod1 = 1;
        out.timecod1_hours = info.timecod1->hours;
        out.timecod1_minutes = info.timecod1->minutes;
        out.timecod1_eight_seconds = info.timecod1->eight_seconds;
    }
    if (info.timecod2.has_value()) {
        out.has_timecod2 = 1;
        out.timecod2_seconds = info.timecod2->seconds;
        out.timecod2_frames = info.timecod2->frames;
        out.timecod2_sixty_fourths = info.timecod2->sixty_fourths;
    }
    out.sourcefscod = info.sourcefscod ? 1 : 0;
    return out;
}

meta::MixMetadata to_cpp(const iclforge_mix_metadata_t& mixing) {
    meta::MixMetadata out;
    out.dmixmod = static_cast<meta::DownmixMode>(mixing.dmixmod);
    out.ltrtcmixlev = static_cast<meta::MixLevel>(mixing.ltrtcmixlev);
    out.lorocmixlev = static_cast<meta::MixLevel>(mixing.lorocmixlev);
    out.ltrtsurmixlev = static_cast<meta::MixLevel>(mixing.ltrtsurmixlev);
    out.lorosurmixlev = static_cast<meta::MixLevel>(mixing.lorosurmixlev);
    out.lfemixlevcod = optional_int(mixing.has_lfemixlevcod, mixing.lfemixlevcod);
    out.pgmscl = optional_int(mixing.has_pgmscl, mixing.pgmscl);
    out.pgmscl2 = optional_int(mixing.has_pgmscl2, mixing.pgmscl2);
    out.extpgmscl = optional_int(mixing.has_extpgmscl, mixing.extpgmscl);
    out.mixing.mixdef = static_cast<meta::MixDefinition>(mixing.mixdef);
    out.mixing.premix = premix_to_cpp(mixing.premix);
    out.mixing.reserved = mixing.mixdef_reserved;
    if (mixing.has_external != 0) {
        out.mixing.external = external_to_cpp(mixing.external);
    }
    if (mixing.has_speech != 0) {
        out.mixing.speech = speech_to_cpp(mixing.speech);
    }
    out.pan = pan_to_cpp(mixing.has_pan, mixing.pan);
    out.pan2 = pan_to_cpp(mixing.has_pan2, mixing.pan2);
    if (mixing.has_blkmixcfginfo != 0) {
        auto& words = out.blkmixcfginfo.emplace();
        for (std::size_t block = 0; block < words.size(); ++block) {
            const int word = mixing.blkmixcfginfo[block];
            words[block] = word < 0 ? std::nullopt : std::optional<int>(word);
        }
    }
    return out;
}

iclforge_mix_metadata_t from_cpp(const meta::MixMetadata& mixing) {
    iclforge_mix_metadata_t out{};
    out.dmixmod = static_cast<iclforge_downmix_mode_t>(mixing.dmixmod);
    out.ltrtcmixlev = static_cast<iclforge_mix_level_t>(mixing.ltrtcmixlev);
    out.lorocmixlev = static_cast<iclforge_mix_level_t>(mixing.lorocmixlev);
    out.ltrtsurmixlev = static_cast<iclforge_mix_level_t>(mixing.ltrtsurmixlev);
    out.lorosurmixlev = static_cast<iclforge_mix_level_t>(mixing.lorosurmixlev);
    store(mixing.lfemixlevcod, out.has_lfemixlevcod, out.lfemixlevcod);
    store(mixing.pgmscl, out.has_pgmscl, out.pgmscl);
    store(mixing.pgmscl2, out.has_pgmscl2, out.pgmscl2);
    store(mixing.extpgmscl, out.has_extpgmscl, out.extpgmscl);
    out.mixdef = static_cast<iclforge_mix_definition_t>(mixing.mixing.mixdef);
    out.premix = premix_from_cpp(mixing.mixing.premix);
    out.mixdef_reserved = mixing.mixing.reserved;
    out.has_external = mixing.mixing.external.has_value() ? 1 : 0;
    out.external = external_from_cpp(mixing.mixing.external.value_or(meta::ExternalScales{}));
    out.has_speech = mixing.mixing.speech.has_value() ? 1 : 0;
    out.speech = speech_from_cpp(mixing.mixing.speech.value_or(meta::SpeechEnhancement{}));
    store(mixing.pan, out.has_pan, out.pan);
    store(mixing.pan2, out.has_pan2, out.pan2);
    out.has_blkmixcfginfo = mixing.blkmixcfginfo.has_value() ? 1 : 0;
    for (std::size_t block = 0; block < std::size(out.blkmixcfginfo); ++block) {
        out.blkmixcfginfo[block] =
            mixing.blkmixcfginfo.has_value() ? (*mixing.blkmixcfginfo)[block].value_or(-1) : -1;
    }
    return out;
}

meta::AlternateBsi to_cpp(const iclforge_alternate_bsi_t& alternate) {
    meta::AlternateBsi out;
    if (alternate.has_mix != 0) {
        out.mix = to_cpp(alternate.mix);
    }
    if (alternate.has_extended != 0) {
        out.extended = {.dsurexmod = static_cast<meta::SurroundExMode>(alternate.dsurexmod),
                        .dheadphonmod = static_cast<meta::HeadphoneMode>(alternate.dheadphonmod),
                        .adconvtyp = static_cast<meta::AdConverterType>(alternate.adconvtyp),
                        .xbsi2 = alternate.xbsi2,
                        .encinfo = alternate.encinfo != 0};
    }
    return out;
}

iclforge_alternate_bsi_t from_cpp(const meta::AlternateBsi& alternate) {
    iclforge_alternate_bsi_t out{};
    out.has_mix = alternate.mix.has_value() ? 1 : 0;
    out.mix = from_cpp(alternate.mix.value_or(meta::MixMetadata{}));
    out.has_extended = alternate.extended.has_value() ? 1 : 0;
    const meta::ExtendedBsi extended = alternate.extended.value_or(meta::ExtendedBsi{});
    out.dsurexmod = static_cast<iclforge_surround_ex_mode_t>(extended.dsurexmod);
    out.dheadphonmod = static_cast<iclforge_headphone_mode_t>(extended.dheadphonmod);
    out.adconvtyp = static_cast<iclforge_ad_converter_type_t>(extended.adconvtyp);
    out.xbsi2 = extended.xbsi2;
    out.encinfo = extended.encinfo ? 1 : 0;
    return out;
}

}  // namespace iclforge_c

extern "C" {

void iclforge_bsi_info_init(iclforge_bsi_info_t* info) {
    if (info != nullptr) {
        *info = iclforge_c::from_cpp(meta::BsiInfo{});
    }
}

void iclforge_mix_metadata_init(iclforge_mix_metadata_t* mixing) {
    if (mixing != nullptr) {
        *mixing = iclforge_c::from_cpp(meta::MixMetadata{});
    }
}

void iclforge_alternate_bsi_init(iclforge_alternate_bsi_t* alternate_bsi) {
    if (alternate_bsi != nullptr) {
        *alternate_bsi = iclforge_c::from_cpp(meta::AlternateBsi{});
    }
}

void iclforge_decoded_frame_info(const iclforge_decoded_frame_t* frame,
                                 iclforge_bsi_info_t* out_info) {
    if (frame != nullptr && out_info != nullptr) {
        *out_info = iclforge_c::from_cpp(frame->data.info);
    }
}

int iclforge_decoded_frame_alternate_bsi(const iclforge_decoded_frame_t* frame,
                                         iclforge_alternate_bsi_t* out_alternate_bsi) {
    if (frame == nullptr || out_alternate_bsi == nullptr || !frame->data.alternate_bsi) {
        return 0;
    }
    *out_alternate_bsi = iclforge_c::from_cpp(*frame->data.alternate_bsi);
    return 1;
}

int iclforge_decoded_substream_mixing(const iclforge_decoded_substream_t* substream,
                                      iclforge_mix_metadata_t* out_mixing) {
    if (substream == nullptr || out_mixing == nullptr || !substream->data.mixing) {
        return 0;
    }
    *out_mixing = iclforge_c::from_cpp(*substream->data.mixing);
    return 1;
}

int iclforge_decoded_substream_info(const iclforge_decoded_substream_t* substream,
                                    iclforge_bsi_info_t* out_info) {
    if (substream == nullptr || out_info == nullptr || !substream->data.info) {
        return 0;
    }
    *out_info = iclforge_c::from_cpp(*substream->data.info);
    return 1;
}

int iclforge_decoded_access_unit_mixing(const iclforge_decoded_access_unit_t* unit,
                                        iclforge_mix_metadata_t* out_mixing) {
    if (unit == nullptr || out_mixing == nullptr || !unit->data.mixing) {
        return 0;
    }
    *out_mixing = iclforge_c::from_cpp(*unit->data.mixing);
    return 1;
}

int iclforge_decoded_access_unit_info(const iclforge_decoded_access_unit_t* unit,
                                      iclforge_bsi_info_t* out_info) {
    if (unit == nullptr || out_info == nullptr || !unit->data.info) {
        return 0;
    }
    *out_info = iclforge_c::from_cpp(*unit->data.info);
    return 1;
}

}  // extern "C"
