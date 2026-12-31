//! What an AC-3 or E-AC-3 stream says about itself: the fields the encoders write and the decoders
//! report ([`BsiInfo`], [`MixMetadata`], [`AlternateBsi`]), and the functions that change or read
//! the metadata of a finished stream ([`edit_stream`], [`insert_stream`], [`read_frame`]).
//!
//! An optional part of the syntax is an `Option`: `None` is not in the stream. A value out of its
//! field's range is refused by the encoder, at construction or with the first frame.

use iclforge_sys as sys;
use std::ptr;

use crate::bytes::Bytes;
use crate::error::Error;
use crate::types::{Acmod, CentreMixLevel, SampleRate, SurroundMixLevel};

fn optional(has: i32, value: i32) -> Option<i32> {
    (has != 0).then_some(value)
}

c_enum! {
    /// `bsmod` (A/52 Table 5.7): the kind of service.
    #[derive(Default)]
    BitstreamMode: iclforge_bitstream_mode_t {
        #[default]
        CompleteMain = iclforge_bitstream_mode_ICLFORGE_BITSTREAM_MODE_COMPLETE_MAIN,
        MusicAndEffects = iclforge_bitstream_mode_ICLFORGE_BITSTREAM_MODE_MUSIC_AND_EFFECTS,
        VisuallyImpaired = iclforge_bitstream_mode_ICLFORGE_BITSTREAM_MODE_VISUALLY_IMPAIRED,
        HearingImpaired = iclforge_bitstream_mode_ICLFORGE_BITSTREAM_MODE_HEARING_IMPAIRED,
        Dialogue = iclforge_bitstream_mode_ICLFORGE_BITSTREAM_MODE_DIALOGUE,
        Commentary = iclforge_bitstream_mode_ICLFORGE_BITSTREAM_MODE_COMMENTARY,
        Emergency = iclforge_bitstream_mode_ICLFORGE_BITSTREAM_MODE_EMERGENCY,
        /// Karaoke when `acmod` is above 1/0.
        VoiceOverOrKaraoke = iclforge_bitstream_mode_ICLFORGE_BITSTREAM_MODE_VOICE_OVER_OR_KARAOKE,
    }
}

c_enum! {
    /// `dsurmod` (Table 5.11).
    #[derive(Default)]
    SurroundMode: iclforge_surround_mode_t {
        #[default]
        NotIndicated = iclforge_surround_mode_ICLFORGE_SURROUND_MODE_NOT_INDICATED,
        NotDolbySurround = iclforge_surround_mode_ICLFORGE_SURROUND_MODE_NOT_DOLBY_SURROUND,
        DolbySurround = iclforge_surround_mode_ICLFORGE_SURROUND_MODE_DOLBY_SURROUND,
    }
}

c_enum! {
    /// `dsurexmod` (Table D2.7).
    #[derive(Default)]
    SurroundExMode: iclforge_surround_ex_mode_t {
        #[default]
        NotIndicated = iclforge_surround_ex_mode_ICLFORGE_SURROUND_EX_MODE_NOT_INDICATED,
        NotSurroundEx = iclforge_surround_ex_mode_ICLFORGE_SURROUND_EX_MODE_NOT_SURROUND_EX,
        /// Or Pro Logic IIx.
        SurroundEx = iclforge_surround_ex_mode_ICLFORGE_SURROUND_EX_MODE_SURROUND_EX,
        ProLogicIiz = iclforge_surround_ex_mode_ICLFORGE_SURROUND_EX_MODE_PRO_LOGIC_IIZ,
    }
}

c_enum! {
    /// `dheadphonmod` (Table D2.8).
    #[derive(Default)]
    HeadphoneMode: iclforge_headphone_mode_t {
        #[default]
        NotIndicated = iclforge_headphone_mode_ICLFORGE_HEADPHONE_MODE_NOT_INDICATED,
        NotDolbyHeadphone = iclforge_headphone_mode_ICLFORGE_HEADPHONE_MODE_NOT_DOLBY_HEADPHONE,
        DolbyHeadphone = iclforge_headphone_mode_ICLFORGE_HEADPHONE_MODE_DOLBY_HEADPHONE,
    }
}

c_enum! {
    /// `adconvtyp` (Table D2.9).
    #[derive(Default)]
    AdConverterType: iclforge_ad_converter_type_t {
        #[default]
        Standard = iclforge_ad_converter_type_ICLFORGE_AD_CONVERTER_STANDARD,
        Hdcd = iclforge_ad_converter_type_ICLFORGE_AD_CONVERTER_HDCD,
    }
}

c_enum! {
    /// `roomtyp` (section 5.4.2.15).
    #[derive(Default)]
    RoomType: iclforge_room_type_t {
        #[default]
        NotIndicated = iclforge_room_type_ICLFORGE_ROOM_TYPE_NOT_INDICATED,
        LargeXCurve = iclforge_room_type_ICLFORGE_ROOM_TYPE_LARGE_X_CURVE,
        SmallFlat = iclforge_room_type_ICLFORGE_ROOM_TYPE_SMALL_FLAT,
    }
}

c_enum! {
    /// Tables D2.3 to D2.6. A surround level takes only [`MixLevel::Minus1_5Db`] and below; the three
    /// louder codes are reserved there.
    #[derive(Default)]
    MixLevel: iclforge_mix_level_t {
        Plus3Db = iclforge_mix_level_ICLFORGE_MIX_LEVEL_PLUS_3DB,
        Plus1_5Db = iclforge_mix_level_ICLFORGE_MIX_LEVEL_PLUS_1_5DB,
        Unity = iclforge_mix_level_ICLFORGE_MIX_LEVEL_UNITY,
        Minus1_5Db = iclforge_mix_level_ICLFORGE_MIX_LEVEL_MINUS_1_5DB,
        #[default]
        Minus3Db = iclforge_mix_level_ICLFORGE_MIX_LEVEL_MINUS_3DB,
        Minus4_5Db = iclforge_mix_level_ICLFORGE_MIX_LEVEL_MINUS_4_5DB,
        Minus6Db = iclforge_mix_level_ICLFORGE_MIX_LEVEL_MINUS_6DB,
        Silent = iclforge_mix_level_ICLFORGE_MIX_LEVEL_SILENT,
    }
}

c_enum! {
    /// `dmixmod` (Table D2.2): the stereo downmix the programme prefers.
    #[derive(Default)]
    DownmixMode: iclforge_downmix_mode_t {
        #[default]
        NotIndicated = iclforge_downmix_mode_ICLFORGE_DOWNMIX_MODE_NOT_INDICATED,
        LtRt = iclforge_downmix_mode_ICLFORGE_DOWNMIX_MODE_LTRT,
        LoRo = iclforge_downmix_mode_ICLFORGE_DOWNMIX_MODE_LORO,
        /// A decoder can report it; the encoder refuses it.
        Reserved = iclforge_downmix_mode_ICLFORGE_DOWNMIX_MODE_RESERVED,
    }
}

c_enum! {
    /// `premixcmpsel`: the word that compresses a programme before the mix.
    #[derive(Default)]
    PremixCompressionSource: iclforge_premix_compression_source_t {
        #[default]
        Dynrng = iclforge_premix_compression_source_ICLFORGE_PREMIX_COMPRESSION_DYNRNG,
        Compr = iclforge_premix_compression_source_ICLFORGE_PREMIX_COMPRESSION_COMPR,
    }
}

c_enum! {
    /// `drcsrc`: whose compression the mixed programme takes.
    #[derive(Default)]
    MixDrcSource: iclforge_mix_drc_source_t {
        #[default]
        External = iclforge_mix_drc_source_ICLFORGE_MIX_DRC_SOURCE_EXTERNAL,
        ThisSubstream = iclforge_mix_drc_source_ICLFORGE_MIX_DRC_SOURCE_THIS_SUBSTREAM,
    }
}

/// The mixing room (`audprodie`): one per programme.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct AudioProduction {
    /// 0 to 31, for 80 to 111 dB SPL.
    pub mixlevel: i32,
    pub roomtyp: RoomType,
    /// E-AC-3 only; AC-3 has it in Annex D ([`ExtendedBsi::adconvtyp`]).
    pub adconvtyp: AdConverterType,
}

impl AudioProduction {
    fn to_raw(self) -> sys::iclforge_audio_production_t {
        sys::iclforge_audio_production_t {
            mixlevel: self.mixlevel,
            roomtyp: self.roomtyp.to_raw(),
            adconvtyp: self.adconvtyp.to_raw(),
        }
    }

    fn from_raw(raw: &sys::iclforge_audio_production_t) -> Self {
        AudioProduction {
            mixlevel: raw.mixlevel,
            roomtyp: RoomType::from_raw(raw.roomtyp).unwrap_or_default(),
            adconvtyp: AdConverterType::from_raw(raw.adconvtyp).unwrap_or_default(),
        }
    }
}

/// The first half of AC-3's time code (section 5.4.2.26).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct TimeCode1 {
    /// 0 to 23.
    pub hours: i32,
    /// 0 to 59.
    pub minutes: i32,
    /// 0 to 7, for 0, 8 and so on to 56 seconds.
    pub eight_seconds: i32,
}

/// The second half of AC-3's time code, which may go out without the first.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct TimeCode2 {
    /// 0 to 7, added to the first half's.
    pub seconds: i32,
    /// 0 to 29.
    pub frames: i32,
    /// 0 to 63 of a frame.
    pub sixty_fourths: i32,
}

/// The informational fields of `bsi` (`iclforge_bsi_info_t`).
///
/// A field that the format or the layout has no room for is not written: AC-3 carries
/// `dheadphonmod` and `dsurexmod` in Annex D's syntax only ([`AlternateBsi`]), E-AC-3 carries no
/// language or time code, `dsurmod` and `dheadphonmod` need a 2/0 layout, and `dsurexmod` needs 2/2
/// or 3/2.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BsiInfo {
    pub bsmod: BitstreamMode,
    pub dsurmod: SurroundMode,
    pub dheadphonmod: HeadphoneMode,
    pub dsurexmod: SurroundExMode,
    /// AC-3: writes the reserved language code 0xFF.
    pub langcod: bool,
    /// The same for Ch2; dual mono only.
    pub langcod2: bool,
    pub audprod: Option<AudioProduction>,
    /// Ch2's; dual mono only.
    pub audprod2: Option<AudioProduction>,
    pub copyrightb: bool,
    /// The original stream, not a copy; on by default.
    pub origbs: bool,
    /// AC-3 only.
    pub timecod1: Option<TimeCode1>,
    /// AC-3 only.
    pub timecod2: Option<TimeCode2>,
    /// E-AC-3: the source had twice this sample rate.
    pub sourcefscod: bool,
}

impl BsiInfo {
    pub(crate) fn raw_default() -> sys::iclforge_bsi_info_t {
        // SAFETY: zero is a valid value of every field, and the C call sets the ones it defines.
        let mut raw: sys::iclforge_bsi_info_t = unsafe { std::mem::zeroed() };
        unsafe { sys::iclforge_bsi_info_init(&mut raw) };
        raw
    }

    pub(crate) fn to_raw(&self) -> sys::iclforge_bsi_info_t {
        let timecod1 = self.timecod1.unwrap_or_default();
        let timecod2 = self.timecod2.unwrap_or_default();
        sys::iclforge_bsi_info_t {
            bsmod: self.bsmod.to_raw(),
            dsurmod: self.dsurmod.to_raw(),
            dheadphonmod: self.dheadphonmod.to_raw(),
            dsurexmod: self.dsurexmod.to_raw(),
            langcod: self.langcod as i32,
            langcod2: self.langcod2 as i32,
            has_audprod: self.audprod.is_some() as i32,
            audprod: self.audprod.unwrap_or_default().to_raw(),
            has_audprod2: self.audprod2.is_some() as i32,
            audprod2: self.audprod2.unwrap_or_default().to_raw(),
            copyrightb: self.copyrightb as i32,
            origbs: self.origbs as i32,
            has_timecod1: self.timecod1.is_some() as i32,
            timecod1_hours: timecod1.hours,
            timecod1_minutes: timecod1.minutes,
            timecod1_eight_seconds: timecod1.eight_seconds,
            has_timecod2: self.timecod2.is_some() as i32,
            timecod2_seconds: timecod2.seconds,
            timecod2_frames: timecod2.frames,
            timecod2_sixty_fourths: timecod2.sixty_fourths,
            sourcefscod: self.sourcefscod as i32,
        }
    }

    pub(crate) fn from_raw(raw: &sys::iclforge_bsi_info_t) -> Self {
        BsiInfo {
            bsmod: BitstreamMode::from_raw(raw.bsmod).unwrap_or_default(),
            dsurmod: SurroundMode::from_raw(raw.dsurmod).unwrap_or_default(),
            dheadphonmod: HeadphoneMode::from_raw(raw.dheadphonmod).unwrap_or_default(),
            dsurexmod: SurroundExMode::from_raw(raw.dsurexmod).unwrap_or_default(),
            langcod: raw.langcod != 0,
            langcod2: raw.langcod2 != 0,
            audprod: (raw.has_audprod != 0).then(|| AudioProduction::from_raw(&raw.audprod)),
            audprod2: (raw.has_audprod2 != 0).then(|| AudioProduction::from_raw(&raw.audprod2)),
            copyrightb: raw.copyrightb != 0,
            origbs: raw.origbs != 0,
            timecod1: (raw.has_timecod1 != 0).then_some(TimeCode1 {
                hours: raw.timecod1_hours,
                minutes: raw.timecod1_minutes,
                eight_seconds: raw.timecod1_eight_seconds,
            }),
            timecod2: (raw.has_timecod2 != 0).then_some(TimeCode2 {
                seconds: raw.timecod2_seconds,
                frames: raw.timecod2_frames,
                sixty_fourths: raw.timecod2_sixty_fourths,
            }),
            sourcefscod: raw.sourcefscod != 0,
        }
    }
}

impl Default for BsiInfo {
    fn default() -> Self {
        BsiInfo::from_raw(&Self::raw_default())
    }
}

/// How a programme is compressed before it is mixed with another.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct PremixCompression {
    pub premixcmpsel: PremixCompressionSource,
    pub drcsrc: MixDrcSource,
    /// 0 to 7 (Table E2.7): 0 % to 100 %.
    pub premixcmpscl: i32,
}

impl PremixCompression {
    fn to_raw(self) -> sys::iclforge_premix_compression_t {
        sys::iclforge_premix_compression_t {
            premixcmpsel: self.premixcmpsel.to_raw(),
            drcsrc: self.drcsrc.to_raw(),
            premixcmpscl: self.premixcmpscl,
        }
    }

    fn from_raw(raw: &sys::iclforge_premix_compression_t) -> Self {
        PremixCompression {
            premixcmpsel: PremixCompressionSource::from_raw(raw.premixcmpsel).unwrap_or_default(),
            drcsrc: MixDrcSource::from_raw(raw.drcsrc).unwrap_or_default(),
            premixcmpscl: raw.premixcmpscl,
        }
    }
}

/// Scale factors for another stream's channels. Each value is a code of Table E2.8, 0 to 15: -1 dB
/// down to -28 dB, and 15 for silence.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct ExternalScales {
    pub premix: PremixCompression,
    pub left: Option<i32>,
    pub centre: Option<i32>,
    pub right: Option<i32>,
    pub left_surround: Option<i32>,
    pub right_surround: Option<i32>,
    pub lfe: Option<i32>,
    pub dmixscl: Option<i32>,
    /// The auxiliary group (`addche`), and its two scales, each optional in it.
    pub auxiliary: Option<[Option<i32>; 2]>,
}

impl ExternalScales {
    fn to_raw(self) -> sys::iclforge_external_scales_t {
        let auxiliary = self.auxiliary.unwrap_or_default();
        sys::iclforge_external_scales_t {
            premix: self.premix.to_raw(),
            has_left: self.left.is_some() as i32,
            left: self.left.unwrap_or_default(),
            has_centre: self.centre.is_some() as i32,
            centre: self.centre.unwrap_or_default(),
            has_right: self.right.is_some() as i32,
            right: self.right.unwrap_or_default(),
            has_left_surround: self.left_surround.is_some() as i32,
            left_surround: self.left_surround.unwrap_or_default(),
            has_right_surround: self.right_surround.is_some() as i32,
            right_surround: self.right_surround.unwrap_or_default(),
            has_lfe: self.lfe.is_some() as i32,
            lfe: self.lfe.unwrap_or_default(),
            has_dmixscl: self.dmixscl.is_some() as i32,
            dmixscl: self.dmixscl.unwrap_or_default(),
            has_auxiliary: self.auxiliary.is_some() as i32,
            has_auxiliary1: auxiliary[0].is_some() as i32,
            auxiliary1: auxiliary[0].unwrap_or_default(),
            has_auxiliary2: auxiliary[1].is_some() as i32,
            auxiliary2: auxiliary[1].unwrap_or_default(),
        }
    }

    fn from_raw(raw: &sys::iclforge_external_scales_t) -> Self {
        ExternalScales {
            premix: PremixCompression::from_raw(&raw.premix),
            left: optional(raw.has_left, raw.left),
            centre: optional(raw.has_centre, raw.centre),
            right: optional(raw.has_right, raw.right),
            left_surround: optional(raw.has_left_surround, raw.left_surround),
            right_surround: optional(raw.has_right_surround, raw.right_surround),
            lfe: optional(raw.has_lfe, raw.lfe),
            dmixscl: optional(raw.has_dmixscl, raw.dmixscl),
            auxiliary: (raw.has_auxiliary != 0).then(|| {
                [
                    optional(raw.has_auxiliary1, raw.auxiliary1),
                    optional(raw.has_auxiliary2, raw.auxiliary2),
                ]
            }),
        }
    }
}

/// Speech enhancement data.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct SpeechEnhancement {
    /// 0 to 31.
    pub spchdat: i32,
    /// The part that `addspchdate` adds.
    pub additional: Option<AdditionalSpeech>,
}

/// [`SpeechEnhancement::additional`].
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct AdditionalSpeech {
    /// 0 to 31.
    pub spchdat1: i32,
    /// 0 to 3.
    pub spchan1att: i32,
    pub more: Option<MoreSpeech>,
}

/// [`AdditionalSpeech::more`].
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct MoreSpeech {
    /// 0 to 31.
    pub spchdat2: i32,
    /// 0 to 7.
    pub spchan2att: i32,
}

impl SpeechEnhancement {
    fn to_raw(self) -> sys::iclforge_speech_enhancement_t {
        let additional = self.additional.unwrap_or_default();
        let more = additional.more.unwrap_or_default();
        sys::iclforge_speech_enhancement_t {
            spchdat: self.spchdat,
            has_additional: self.additional.is_some() as i32,
            spchdat1: additional.spchdat1,
            spchan1att: additional.spchan1att,
            has_more: additional.more.is_some() as i32,
            spchdat2: more.spchdat2,
            spchan2att: more.spchan2att,
        }
    }

    fn from_raw(raw: &sys::iclforge_speech_enhancement_t) -> Self {
        SpeechEnhancement {
            spchdat: raw.spchdat,
            additional: (raw.has_additional != 0).then(|| AdditionalSpeech {
                spchdat1: raw.spchdat1,
                spchan1att: raw.spchan1att,
                more: (raw.has_more != 0).then_some(MoreSpeech {
                    spchdat2: raw.spchdat2,
                    spchan2att: raw.spchan2att,
                }),
            }),
        }
    }
}

/// `mixdef` (Table E2.6): the data a decoder uses to mix this programme with another.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum MixDefinition {
    #[default]
    None,
    Premix(PremixCompression),
    /// 12 reserved bits.
    Reserved(u16),
    Extended {
        external: Option<ExternalScales>,
        speech: Option<SpeechEnhancement>,
    },
}

/// Where a mono programme goes in the mix.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct PanInfo {
    /// 0 to 239, in steps of 1.5 degrees.
    pub panmean: i32,
    /// 0 to 63, reserved bits.
    pub paninfo: i32,
}

impl PanInfo {
    fn to_raw(self) -> sys::iclforge_pan_info_t {
        sys::iclforge_pan_info_t {
            panmean: self.panmean,
            paninfo: self.paninfo,
        }
    }

    fn from_raw(raw: &sys::iclforge_pan_info_t) -> Self {
        PanInfo {
            panmean: raw.panmean,
            paninfo: raw.paninfo,
        }
    }
}

/// E-AC-3's mixing metadata, the `mixmdate` group of Table E1.2 (`iclforge_mix_metadata_t`). The
/// fields from `pgmscl` on go out in an independent substream only. In [`AlternateBsi::mix`] only
/// the first five are used.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MixMetadata {
    pub dmixmod: DownmixMode,
    pub ltrtcmixlev: MixLevel,
    pub lorocmixlev: MixLevel,
    pub ltrtsurmixlev: MixLevel,
    pub lorosurmixlev: MixLevel,
    /// 0 to 31, for +10 dB down to -21 dB.
    pub lfemixlevcod: Option<i32>,
    /// The programme's own gain: 0 mutes, 1 to 63 is -50 to +12 dB.
    pub pgmscl: Option<i32>,
    /// Ch2's; dual mono only.
    pub pgmscl2: Option<i32>,
    /// The gain for an external programme, same codes.
    pub extpgmscl: Option<i32>,
    pub mixdef: MixDefinition,
    /// Mono, and Ch1 of dual mono.
    pub pan: Option<PanInfo>,
    /// Ch2's; dual mono only.
    pub pan2: Option<PanInfo>,
    /// A mixing word for each block, 0 to 31, or `None` for a block without one.
    pub blkmixcfginfo: Option<[Option<i32>; sys::ICLFORGE_BLOCKS_PER_FRAME as usize]>,
}

impl MixMetadata {
    pub(crate) fn raw_default() -> sys::iclforge_mix_metadata_t {
        // SAFETY: zero is a valid value of every field, and the C call sets the ones it defines.
        let mut raw: sys::iclforge_mix_metadata_t = unsafe { std::mem::zeroed() };
        unsafe { sys::iclforge_mix_metadata_init(&mut raw) };
        raw
    }

    pub(crate) fn to_raw(&self) -> sys::iclforge_mix_metadata_t {
        let mut raw = Self::raw_default();
        raw.dmixmod = self.dmixmod.to_raw();
        raw.ltrtcmixlev = self.ltrtcmixlev.to_raw();
        raw.lorocmixlev = self.lorocmixlev.to_raw();
        raw.ltrtsurmixlev = self.ltrtsurmixlev.to_raw();
        raw.lorosurmixlev = self.lorosurmixlev.to_raw();
        raw.has_lfemixlevcod = self.lfemixlevcod.is_some() as i32;
        raw.lfemixlevcod = self.lfemixlevcod.unwrap_or_default();
        raw.has_pgmscl = self.pgmscl.is_some() as i32;
        raw.pgmscl = self.pgmscl.unwrap_or_default();
        raw.has_pgmscl2 = self.pgmscl2.is_some() as i32;
        raw.pgmscl2 = self.pgmscl2.unwrap_or_default();
        raw.has_extpgmscl = self.extpgmscl.is_some() as i32;
        raw.extpgmscl = self.extpgmscl.unwrap_or_default();
        match self.mixdef {
            MixDefinition::None => {
                raw.mixdef = sys::iclforge_mix_definition_ICLFORGE_MIX_DEFINITION_NONE;
            }
            MixDefinition::Premix(premix) => {
                raw.mixdef = sys::iclforge_mix_definition_ICLFORGE_MIX_DEFINITION_PREMIX;
                raw.premix = premix.to_raw();
            }
            MixDefinition::Reserved(bits) => {
                raw.mixdef = sys::iclforge_mix_definition_ICLFORGE_MIX_DEFINITION_RESERVED;
                raw.mixdef_reserved = bits;
            }
            MixDefinition::Extended { external, speech } => {
                raw.mixdef = sys::iclforge_mix_definition_ICLFORGE_MIX_DEFINITION_EXTENDED;
                raw.has_external = external.is_some() as i32;
                raw.external = external.unwrap_or_default().to_raw();
                raw.has_speech = speech.is_some() as i32;
                raw.speech = speech.unwrap_or_default().to_raw();
            }
        }
        raw.has_pan = self.pan.is_some() as i32;
        raw.pan = self.pan.unwrap_or_default().to_raw();
        raw.has_pan2 = self.pan2.is_some() as i32;
        raw.pan2 = self.pan2.unwrap_or_default().to_raw();
        raw.has_blkmixcfginfo = self.blkmixcfginfo.is_some() as i32;
        raw.blkmixcfginfo = self
            .blkmixcfginfo
            .unwrap_or_default()
            .map(|word| word.unwrap_or(-1));
        raw
    }

    pub(crate) fn from_raw(raw: &sys::iclforge_mix_metadata_t) -> Self {
        let level = |code| MixLevel::from_raw(code).unwrap_or_default();
        let mixdef = match raw.mixdef {
            sys::iclforge_mix_definition_ICLFORGE_MIX_DEFINITION_PREMIX => {
                MixDefinition::Premix(PremixCompression::from_raw(&raw.premix))
            }
            sys::iclforge_mix_definition_ICLFORGE_MIX_DEFINITION_RESERVED => {
                MixDefinition::Reserved(raw.mixdef_reserved)
            }
            sys::iclforge_mix_definition_ICLFORGE_MIX_DEFINITION_EXTENDED => {
                MixDefinition::Extended {
                    external: (raw.has_external != 0)
                        .then(|| ExternalScales::from_raw(&raw.external)),
                    speech: (raw.has_speech != 0).then(|| SpeechEnhancement::from_raw(&raw.speech)),
                }
            }
            _ => MixDefinition::None,
        };
        MixMetadata {
            dmixmod: DownmixMode::from_raw(raw.dmixmod).unwrap_or_default(),
            ltrtcmixlev: level(raw.ltrtcmixlev),
            lorocmixlev: level(raw.lorocmixlev),
            ltrtsurmixlev: level(raw.ltrtsurmixlev),
            lorosurmixlev: level(raw.lorosurmixlev),
            lfemixlevcod: optional(raw.has_lfemixlevcod, raw.lfemixlevcod),
            pgmscl: optional(raw.has_pgmscl, raw.pgmscl),
            pgmscl2: optional(raw.has_pgmscl2, raw.pgmscl2),
            extpgmscl: optional(raw.has_extpgmscl, raw.extpgmscl),
            mixdef,
            pan: (raw.has_pan != 0).then(|| PanInfo::from_raw(&raw.pan)),
            pan2: (raw.has_pan2 != 0).then(|| PanInfo::from_raw(&raw.pan2)),
            blkmixcfginfo: (raw.has_blkmixcfginfo != 0)
                .then(|| raw.blkmixcfginfo.map(|word| (word >= 0).then_some(word))),
        }
    }
}

impl Default for MixMetadata {
    /// Every level -3 dB, and no optional part.
    fn default() -> Self {
        MixMetadata::from_raw(&Self::raw_default())
    }
}

/// The `xbsi2` part of AC-3's alternate syntax.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct ExtendedBsi {
    pub dsurexmod: SurroundExMode,
    pub dheadphonmod: HeadphoneMode,
    pub adconvtyp: AdConverterType,
    /// Reserved bits, which a decoder reports; the encoder always writes 0.
    pub xbsi2: u8,
    /// A bit for the encoder's own use.
    pub encinfo: bool,
}

/// AC-3's alternate syntax (Annex D, `bsid` 6), which uses the bits of the time code
/// (`iclforge_alternate_bsi_t`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct AlternateBsi {
    /// `xbsi1`: `dmixmod` and the four levels of [`MixMetadata`].
    pub mix: Option<MixMetadata>,
    pub extended: Option<ExtendedBsi>,
}

impl AlternateBsi {
    pub(crate) fn raw_default() -> sys::iclforge_alternate_bsi_t {
        // SAFETY: zero is a valid value of every field, and the C call sets the ones it defines.
        let mut raw: sys::iclforge_alternate_bsi_t = unsafe { std::mem::zeroed() };
        unsafe { sys::iclforge_alternate_bsi_init(&mut raw) };
        raw
    }

    pub(crate) fn to_raw(&self) -> sys::iclforge_alternate_bsi_t {
        let mut raw = Self::raw_default();
        if let Some(mix) = &self.mix {
            raw.has_mix = 1;
            raw.mix = mix.to_raw();
        }
        if let Some(extended) = self.extended {
            raw.has_extended = 1;
            raw.dsurexmod = extended.dsurexmod.to_raw();
            raw.dheadphonmod = extended.dheadphonmod.to_raw();
            raw.adconvtyp = extended.adconvtyp.to_raw();
            raw.xbsi2 = extended.xbsi2;
            raw.encinfo = extended.encinfo as i32;
        }
        raw
    }

    pub(crate) fn from_raw(raw: &sys::iclforge_alternate_bsi_t) -> Self {
        AlternateBsi {
            mix: (raw.has_mix != 0).then(|| MixMetadata::from_raw(&raw.mix)),
            extended: (raw.has_extended != 0).then(|| ExtendedBsi {
                dsurexmod: SurroundExMode::from_raw(raw.dsurexmod).unwrap_or_default(),
                dheadphonmod: HeadphoneMode::from_raw(raw.dheadphonmod).unwrap_or_default(),
                adconvtyp: AdConverterType::from_raw(raw.adconvtyp).unwrap_or_default(),
                xbsi2: raw.xbsi2,
                encinfo: raw.encinfo != 0,
            }),
        }
    }
}

c_enum! {
    /// `iclforge::ac3::io::EditError`: why [`edit_stream`], [`insert_stream`] or [`read_frame`] refused
    /// (`ICLFORGE_ERROR_EDIT_*`). [`Error::Edit`] carries it.
    EditErrorKind: iclforge_status_t {
        BadSyncWord = iclforge_status_ICLFORGE_ERROR_EDIT_BAD_SYNC_WORD,
        Truncated = iclforge_status_ICLFORGE_ERROR_EDIT_TRUNCATED,
        UnsupportedBsid = iclforge_status_ICLFORGE_ERROR_EDIT_UNSUPPORTED_BSID,
        ReservedValue = iclforge_status_ICLFORGE_ERROR_EDIT_RESERVED_VALUE,
        /// No syncframe carries the field, or can.
        FieldAbsent = iclforge_status_ICLFORGE_ERROR_EDIT_FIELD_ABSENT,
        OutOfRange = iclforge_status_ICLFORGE_ERROR_EDIT_OUT_OF_RANGE,
        /// A frame cannot take the field.
        CannotInsert = iclforge_status_ICLFORGE_ERROR_EDIT_CANNOT_INSERT,
        /// An AC-3 frame has too little padding for the field.
        NoSpareBits = iclforge_status_ICLFORGE_ERROR_EDIT_NO_SPARE_BITS,
    }
}

/// The fields of a finished stream to change (`iclforge_metadata_edit_t`). `None` leaves a field as it
/// is; the default changes nothing.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct MetadataEdit {
    /// 1 to 31.
    pub dialnorm: Option<i32>,
    /// 1 to 31; dual mono only.
    pub dialnorm2: Option<i32>,
    /// The heavy compression word of A/52 section 7.7.2.
    pub compr: Option<u8>,
    /// Dual mono only.
    pub compr2: Option<u8>,
    pub bsmod: Option<BitstreamMode>,
    /// Stereo only.
    pub dsurmod: Option<i32>,
}

// A C enum is u32 on the Unix targets and i32 on MSVC, where these casts change nothing.
#[allow(clippy::unnecessary_cast)]
impl MetadataEdit {
    fn to_raw(self) -> sys::iclforge_metadata_edit_t {
        sys::iclforge_metadata_edit_t {
            has_dialnorm: self.dialnorm.is_some() as i32,
            dialnorm: self.dialnorm.unwrap_or_default(),
            has_dialnorm2: self.dialnorm2.is_some() as i32,
            dialnorm2: self.dialnorm2.unwrap_or_default(),
            has_compr: self.compr.is_some() as i32,
            compr: self.compr.unwrap_or_default().into(),
            has_compr2: self.compr2.is_some() as i32,
            compr2: self.compr2.unwrap_or_default().into(),
            has_bsmod: self.bsmod.is_some() as i32,
            bsmod: self.bsmod.unwrap_or_default().to_raw() as i32,
            has_dsurmod: self.dsurmod.is_some() as i32,
            dsurmod: self.dsurmod.unwrap_or_default(),
        }
    }

    fn from_raw(raw: &sys::iclforge_metadata_edit_t) -> Self {
        MetadataEdit {
            dialnorm: optional(raw.has_dialnorm, raw.dialnorm),
            dialnorm2: optional(raw.has_dialnorm2, raw.dialnorm2),
            compr: optional(raw.has_compr, raw.compr).map(|word| word as u8),
            compr2: optional(raw.has_compr2, raw.compr2).map(|word| word as u8),
            bsmod: optional(raw.has_bsmod, raw.bsmod)
                .and_then(|code| BitstreamMode::from_raw(code as sys::iclforge_bitstream_mode_t)),
            dsurmod: optional(raw.has_dsurmod, raw.dsurmod),
        }
    }
}

/// What an edit did.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct EditSummary {
    /// The syncframes read.
    pub syncframes: usize,
    /// The syncframes with other bytes than before.
    pub changed: usize,
    /// The syncframes that got longer; [`insert_stream`] only.
    pub grown: usize,
    /// The bytes that the stream is longer by.
    pub added_bytes: usize,
}

impl EditSummary {
    fn from_raw(raw: &sys::iclforge_metadata_edit_summary_t) -> Self {
        EditSummary {
            syncframes: raw.syncframes,
            changed: raw.changed,
            grown: raw.grown,
            added_bytes: raw.added_bytes,
        }
    }
}

/// Writes the fields of `edit` in place, in each syncframe of an AC-3 or E-AC-3 stream that carries
/// them, and makes the CRCs again. The coded audio does not change. A field that no syncframe
/// carries is [`EditErrorKind::FieldAbsent`]. On an error, nothing is changed.
pub fn edit_stream(stream: &mut [u8], edit: &MetadataEdit) -> Result<EditSummary, Error> {
    let raw_edit = edit.to_raw();
    // SAFETY: zero is a valid iclforge_metadata_edit_summary_t.
    let mut summary: sys::iclforge_metadata_edit_summary_t = unsafe { std::mem::zeroed() };
    // SAFETY: `stream` is valid for writes of its length; the other two outlive the call.
    let status = unsafe {
        sys::iclforge_metadata_edit_stream(
            stream.as_mut_ptr(),
            stream.len(),
            &raw_edit,
            &mut summary,
        )
    };
    Error::check(status)?;
    Ok(EditSummary::from_raw(&summary))
}

/// The same for a stream that does not carry a field yet: the field is added, and the result is a
/// new stream. An E-AC-3 syncframe grows for it. An AC-3 syncframe has a fixed size, so the field
/// uses its padding, and [`EditErrorKind::NoSpareBits`] says that there is too little. With
/// `next_ac3_bit_rate`, each AC-3 frame gets the next higher bit rate instead.
pub fn insert_stream(
    stream: &[u8],
    edit: &MetadataEdit,
    next_ac3_bit_rate: bool,
) -> Result<(Bytes, EditSummary), Error> {
    let raw_edit = edit.to_raw();
    // SAFETY: zero is a valid iclforge_metadata_edit_summary_t.
    let mut summary: sys::iclforge_metadata_edit_summary_t = unsafe { std::mem::zeroed() };
    let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
    // SAFETY: every pointer is valid for the call; `out` is a valid out-parameter.
    let status = unsafe {
        sys::iclforge_metadata_insert_stream(
            stream.as_ptr(),
            stream.len(),
            &raw_edit,
            next_ac3_bit_rate as i32,
            &mut out,
            &mut summary,
        )
    };
    Error::check(status)?;
    // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
    let bytes = unsafe { Bytes::from_raw(out) };
    Ok((bytes, EditSummary::from_raw(&summary)))
}

/// The metadata of one syncframe (`iclforge_frame_metadata_t`), read without a decode. `None` is not
/// in the frame.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct FrameMetadata {
    pub is_eac3: bool,
    pub bsid: i32,
    /// The length of the syncframe, from its own size field.
    pub bytes: usize,
    pub sample_rate: Option<SampleRate>,
    /// E-AC-3's `strmtyp`; 0 for AC-3.
    pub stream_type: i32,
    /// 0 for AC-3.
    pub substream_id: i32,
    /// Audio blocks: 1, 2, 3 or 6.
    pub blocks: i32,
    pub acmod: Option<Acmod>,
    pub lfe: bool,
    /// The fields that an edit can change; `dialnorm` always is there.
    pub fields: MetadataEdit,
    /// AC-3 only.
    pub centre_mix_level: Option<CentreMixLevel>,
    /// AC-3 only.
    pub surround_mix_level: Option<SurroundMixLevel>,
    /// This and the next five are E-AC-3's, as the codes of Table E1.2.
    pub dmixmod: Option<i32>,
    pub ltrtcmixlev: Option<i32>,
    pub lorocmixlev: Option<i32>,
    pub ltrtsurmixlev: Option<i32>,
    pub lorosurmixlev: Option<i32>,
    pub lfemixlevcod: Option<i32>,
}

/// Reads the syncframe at the start of `frame`, which may hold more.
pub fn read_frame(frame: &[u8]) -> Result<FrameMetadata, Error> {
    // SAFETY: zero is a valid iclforge_frame_metadata_t.
    let mut raw: sys::iclforge_frame_metadata_t = unsafe { std::mem::zeroed() };
    // SAFETY: `frame` is valid for its length; `raw` is a valid out-parameter.
    let status =
        unsafe { sys::iclforge_read_frame_metadata(frame.as_ptr(), frame.len(), &mut raw) };
    Error::check(status)?;
    let code = |value: i32| (value >= 0).then_some(value);
    Ok(FrameMetadata {
        is_eac3: raw.is_eac3 != 0,
        bsid: raw.bsid,
        bytes: raw.bytes,
        sample_rate: SampleRate::from_raw(raw.sample_rate),
        stream_type: raw.stream_type,
        substream_id: raw.substream_id,
        blocks: raw.blocks,
        acmod: Acmod::from_raw(raw.acmod),
        lfe: raw.lfe != 0,
        fields: MetadataEdit::from_raw(&raw.fields),
        centre_mix_level: (raw.has_centre_mix_level != 0)
            .then(|| CentreMixLevel::from_raw(raw.centre_mix_level))
            .flatten(),
        surround_mix_level: (raw.has_surround_mix_level != 0)
            .then(|| SurroundMixLevel::from_raw(raw.surround_mix_level))
            .flatten(),
        dmixmod: code(raw.dmixmod),
        ltrtcmixlev: code(raw.ltrtcmixlev),
        lorocmixlev: code(raw.lorocmixlev),
        ltrtsurmixlev: code(raw.ltrtsurmixlev),
        lorosurmixlev: code(raw.lorosurmixlev),
        lfemixlevcod: code(raw.lfemixlevcod),
    })
}
