//! The AC-4 encoder's metadata, substreams and presentations: what
//! [`EncoderConfig`](super::EncoderConfig) carries beside its core fields. The encoder refuses a
//! value its table has no code for, and [`Encoder::refusal_reason`](super::Encoder::refusal_reason)
//! names the rule; gains are in dB, and `f64::NEG_INFINITY` is a value where the table has it.

use iclforge_sys as sys;
use std::any::Any;
use std::cell::RefCell;
use std::ffi::{c_char, CString};
use std::ptr;

use super::CodecMode;

/// Keeps what a raw configuration points to alive while the C API reads it: the arrays, structs
/// and strings a conversion below makes, at addresses that do not move.
#[derive(Default)]
pub(super) struct Arena {
    kept: RefCell<Vec<Box<dyn Any>>>,
}

impl Arena {
    /// The items as a C array: NULL for none.
    pub(super) fn list<T: Copy + 'static>(&self, items: Vec<T>) -> *const T {
        if items.is_empty() {
            return ptr::null();
        }
        let first = items.as_ptr();
        // Moving a Vec does not move its elements.
        self.kept.borrow_mut().push(Box::new(items));
        first
    }

    /// The item as an optional struct: NULL for `None`.
    pub(super) fn optional<T: Copy + 'static>(&self, item: Option<T>) -> *const T {
        self.list(item.into_iter().collect())
    }

    /// The text as a C string: NULL for an empty one. A NUL inside it, which the C API cannot
    /// carry, is dropped.
    fn text(&self, text: &str) -> *const c_char {
        if text.is_empty() {
            return ptr::null();
        }
        let text = CString::new(text.replace('\0', "")).unwrap_or_default();
        let first = text.as_ptr();
        self.kept.borrow_mut().push(Box::new(text));
        first
    }
}

/// The practice the programme loudness was measured by (Part 1 Table 156).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum LoudnessPractice {
    #[default]
    NotIndicated,
    AtscA85,
    EbuR128,
    AribTrB32,
    FreeTvOp59,
    Manual,
    ConsumerLeveller,
}

impl LoudnessPractice {
    fn to_raw(self) -> sys::iclforge_ac4_loudness_practice_t {
        match self {
            LoudnessPractice::NotIndicated => {
                sys::iclforge_ac4_loudness_practice_ICLFORGE_AC4_LOUDNESS_PRACTICE_NOT_INDICATED
            }
            LoudnessPractice::AtscA85 => {
                sys::iclforge_ac4_loudness_practice_ICLFORGE_AC4_LOUDNESS_PRACTICE_ATSC_A85
            }
            LoudnessPractice::EbuR128 => {
                sys::iclforge_ac4_loudness_practice_ICLFORGE_AC4_LOUDNESS_PRACTICE_EBU_R128
            }
            LoudnessPractice::AribTrB32 => {
                sys::iclforge_ac4_loudness_practice_ICLFORGE_AC4_LOUDNESS_PRACTICE_ARIB_TR_B32
            }
            LoudnessPractice::FreeTvOp59 => {
                sys::iclforge_ac4_loudness_practice_ICLFORGE_AC4_LOUDNESS_PRACTICE_FREETV_OP59
            }
            LoudnessPractice::Manual => {
                sys::iclforge_ac4_loudness_practice_ICLFORGE_AC4_LOUDNESS_PRACTICE_MANUAL
            }
            LoudnessPractice::ConsumerLeveller => {
                sys::iclforge_ac4_loudness_practice_ICLFORGE_AC4_LOUDNESS_PRACTICE_CONSUMER_LEVELLER
            }
        }
    }
}

/// How dialogue was gated (Part 1 Table 157).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum DialogueGating {
    #[default]
    NotIndicated,
    /// Automated, on C or on the power sum of L and R.
    CentreOrLeftRight,
    /// Automated, on each front channel.
    LeftCentreRight,
    Manual,
}

impl DialogueGating {
    fn to_raw(self) -> sys::iclforge_ac4_dialogue_gating_t {
        match self {
            DialogueGating::NotIndicated => {
                sys::iclforge_ac4_dialogue_gating_ICLFORGE_AC4_GATING_NOT_INDICATED
            }
            DialogueGating::CentreOrLeftRight => {
                sys::iclforge_ac4_dialogue_gating_ICLFORGE_AC4_GATING_CENTRE_OR_LEFT_RIGHT
            }
            DialogueGating::LeftCentreRight => {
                sys::iclforge_ac4_dialogue_gating_ICLFORGE_AC4_GATING_LEFT_CENTRE_RIGHT
            }
            DialogueGating::Manual => sys::iclforge_ac4_dialogue_gating_ICLFORGE_AC4_GATING_MANUAL,
        }
    }
}

/// A DRC compression profile (Part 1 Table 160).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum DrcProfile {
    None,
    FilmStandard,
    FilmLight,
    MusicStandard,
    MusicLight,
    Speech,
}

impl DrcProfile {
    fn to_raw(self) -> sys::iclforge_ac4_drc_profile_t {
        match self {
            DrcProfile::None => sys::iclforge_ac4_drc_profile_ICLFORGE_AC4_DRC_PROFILE_NONE,
            DrcProfile::FilmStandard => {
                sys::iclforge_ac4_drc_profile_ICLFORGE_AC4_DRC_PROFILE_FILM_STANDARD
            }
            DrcProfile::FilmLight => {
                sys::iclforge_ac4_drc_profile_ICLFORGE_AC4_DRC_PROFILE_FILM_LIGHT
            }
            DrcProfile::MusicStandard => {
                sys::iclforge_ac4_drc_profile_ICLFORGE_AC4_DRC_PROFILE_MUSIC_STANDARD
            }
            DrcProfile::MusicLight => {
                sys::iclforge_ac4_drc_profile_ICLFORGE_AC4_DRC_PROFILE_MUSIC_LIGHT
            }
            DrcProfile::Speech => sys::iclforge_ac4_drc_profile_ICLFORGE_AC4_DRC_PROFILE_SPEECH,
        }
    }
}

/// The downmix the stream prefers (Part 1 Table 150).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum PreferredDownmix {
    NotIndicated,
    LoRo,
    LtRt,
    LtRtProLogicIi,
}

impl PreferredDownmix {
    fn to_raw(self) -> sys::iclforge_ac4_preferred_downmix_t {
        match self {
            PreferredDownmix::NotIndicated => {
                sys::iclforge_ac4_preferred_downmix_ICLFORGE_AC4_PREFERRED_DOWNMIX_NOT_INDICATED
            }
            PreferredDownmix::LoRo => {
                sys::iclforge_ac4_preferred_downmix_ICLFORGE_AC4_PREFERRED_DOWNMIX_LORO
            }
            PreferredDownmix::LtRt => {
                sys::iclforge_ac4_preferred_downmix_ICLFORGE_AC4_PREFERRED_DOWNMIX_LTRT
            }
            PreferredDownmix::LtRtProLogicIi => {
                sys::iclforge_ac4_preferred_downmix_ICLFORGE_AC4_PREFERRED_DOWNMIX_LTRT_PLII
            }
        }
    }
}

/// Where a downmix to 5.X takes an immersive layout's top channels (Part 2 clause 6.3.10.3).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum HeightDownmix {
    /// Both pairs into L and R.
    Front,
    /// Both pairs into Ls and Rs.
    Surround,
    /// Top front into L and R, top back into Ls and Rs.
    FrontAndSurround,
}

impl HeightDownmix {
    fn to_raw(self) -> sys::iclforge_ac4_height_downmix_t {
        match self {
            HeightDownmix::Front => {
                sys::iclforge_ac4_height_downmix_ICLFORGE_AC4_HEIGHT_DOWNMIX_FRONT
            }
            HeightDownmix::Surround => {
                sys::iclforge_ac4_height_downmix_ICLFORGE_AC4_HEIGHT_DOWNMIX_SURROUND
            }
            HeightDownmix::FrontAndSurround => {
                sys::iclforge_ac4_height_downmix_ICLFORGE_AC4_HEIGHT_DOWNMIX_FRONT_AND_SURROUND
            }
        }
    }
}

/// Where dialogue enhancement's parameters come from.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum DialogueSource {
    /// The channels marked carry dialogue alone.
    MarkedChannels,
    /// A dialogue stem, given to [`Encoder::encode_dialogue`](super::Encoder::encode_dialogue).
    Stem,
}

impl DialogueSource {
    fn to_raw(self) -> sys::iclforge_ac4_dialogue_source_t {
        match self {
            DialogueSource::MarkedChannels => {
                sys::iclforge_ac4_dialogue_source_ICLFORGE_AC4_DIALOGUE_SOURCE_MARKED_CHANNELS
            }
            DialogueSource::Stem => {
                sys::iclforge_ac4_dialogue_source_ICLFORGE_AC4_DIALOGUE_SOURCE_STEM
            }
        }
    }
}

/// How dialogue enhancement raises the dialogue (Part 1 Table 170, clause 5.7.8).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum DialogueMethod {
    /// Each channel by its own parameter.
    ChannelIndependent,
    /// The Mid of L and R.
    Mid,
    /// From a stem, over two or three channels.
    CrossChannel,
}

impl DialogueMethod {
    fn to_raw(self) -> sys::iclforge_ac4_dialogue_method_t {
        match self {
            DialogueMethod::ChannelIndependent => {
                sys::iclforge_ac4_dialogue_method_ICLFORGE_AC4_DIALOGUE_METHOD_CHANNEL_INDEPENDENT
            }
            DialogueMethod::Mid => {
                sys::iclforge_ac4_dialogue_method_ICLFORGE_AC4_DIALOGUE_METHOD_MID
            }
            DialogueMethod::CrossChannel => {
                sys::iclforge_ac4_dialogue_method_ICLFORGE_AC4_DIALOGUE_METHOD_CROSS_CHANNEL
            }
        }
    }
}

/// What a substream carries (Part 1 Table 91).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum ContentClassifier {
    CompleteMain,
    MusicAndEffects,
    VisuallyImpaired,
    HearingImpaired,
    Dialogue,
    Commentary,
    Emergency,
    VoiceOver,
}

impl ContentClassifier {
    fn to_raw(self) -> sys::iclforge_ac4_content_classifier_t {
        match self {
            ContentClassifier::CompleteMain => {
                sys::iclforge_ac4_content_classifier_ICLFORGE_AC4_CONTENT_COMPLETE_MAIN
            }
            ContentClassifier::MusicAndEffects => {
                sys::iclforge_ac4_content_classifier_ICLFORGE_AC4_CONTENT_MUSIC_AND_EFFECTS
            }
            ContentClassifier::VisuallyImpaired => {
                sys::iclforge_ac4_content_classifier_ICLFORGE_AC4_CONTENT_VISUALLY_IMPAIRED
            }
            ContentClassifier::HearingImpaired => {
                sys::iclforge_ac4_content_classifier_ICLFORGE_AC4_CONTENT_HEARING_IMPAIRED
            }
            ContentClassifier::Dialogue => {
                sys::iclforge_ac4_content_classifier_ICLFORGE_AC4_CONTENT_DIALOGUE
            }
            ContentClassifier::Commentary => {
                sys::iclforge_ac4_content_classifier_ICLFORGE_AC4_CONTENT_COMMENTARY
            }
            ContentClassifier::Emergency => {
                sys::iclforge_ac4_content_classifier_ICLFORGE_AC4_CONTENT_EMERGENCY
            }
            ContentClassifier::VoiceOver => {
                sys::iclforge_ac4_content_classifier_ICLFORGE_AC4_CONTENT_VOICE_OVER
            }
        }
    }
}

/// Mirrors `iclforge_ac4_further_loudness_t` (Part 1 clause 4.3.12.3): the programme's loudness as
/// the caller measured it, without dialogue normalisation or DRC applied, in steps of 0.1 dB.
/// A value left at `None` is not sent.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct FurtherLoudness {
    pub practice: LoudnessPractice,
    /// With a practice: the dialogue gating the loudness was corrected with.
    pub corrected_with_gating: Option<DialogueGating>,
    pub corrected_in_real_time: bool,
    /// BS.1770, relative gated.
    pub integrated_lkfs: Option<f64>,
    /// Gated as `speech_gating` says.
    pub speech_gated_lkfs: Option<f64>,
    pub speech_gating: DialogueGating,
    /// The loudest 3 s.
    pub max_short_term_lufs: Option<f64>,
    pub max_true_peak_dbtp: Option<f64>,
    /// EBU Tech 3342, v2 or v1 as `loudness_range_v2` says.
    pub loudness_range_lu: Option<f64>,
    pub loudness_range_v2: bool,
    pub max_momentary_lufs: Option<f64>,
}

impl FurtherLoudness {
    pub(super) fn raw_in(&self, _arena: &Arena) -> sys::iclforge_ac4_further_loudness_t {
        sys::iclforge_ac4_further_loudness_t {
            practice: self.practice.to_raw(),
            has_corrected_with_gating: self.corrected_with_gating.is_some() as i32,
            corrected_with_gating: self
                .corrected_with_gating
                .unwrap_or(DialogueGating::NotIndicated)
                .to_raw(),
            corrected_in_real_time: self.corrected_in_real_time as i32,
            has_integrated_lkfs: self.integrated_lkfs.is_some() as i32,
            integrated_lkfs: self.integrated_lkfs.unwrap_or_default(),
            has_speech_gated_lkfs: self.speech_gated_lkfs.is_some() as i32,
            speech_gated_lkfs: self.speech_gated_lkfs.unwrap_or_default(),
            speech_gating: self.speech_gating.to_raw(),
            has_max_short_term_lufs: self.max_short_term_lufs.is_some() as i32,
            max_short_term_lufs: self.max_short_term_lufs.unwrap_or_default(),
            has_max_true_peak_dbtp: self.max_true_peak_dbtp.is_some() as i32,
            max_true_peak_dbtp: self.max_true_peak_dbtp.unwrap_or_default(),
            has_loudness_range_lu: self.loudness_range_lu.is_some() as i32,
            loudness_range_lu: self.loudness_range_lu.unwrap_or_default(),
            loudness_range_v2: self.loudness_range_v2 as i32,
            has_max_momentary_lufs: self.max_momentary_lufs.is_some() as i32,
            max_momentary_lufs: self.max_momentary_lufs.unwrap_or_default(),
        }
    }
}

impl Default for FurtherLoudness {
    fn default() -> Self {
        FurtherLoudness {
            practice: LoudnessPractice::NotIndicated,
            corrected_with_gating: None,
            corrected_in_real_time: false,
            integrated_lkfs: None,
            speech_gated_lkfs: None,
            speech_gating: DialogueGating::NotIndicated,
            max_short_term_lufs: None,
            max_true_peak_dbtp: None,
            loudness_range_lu: None,
            loudness_range_v2: true,
            max_momentary_lufs: None,
        }
    }
}

/// Mirrors `iclforge_ac4_drc_mode_config_t`: one DRC decoder mode (Part 1 clause 4.3.13.3). With
/// neither `profile` nor `repeat_of` it takes the [`DrcConfig`]'s profile.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct DrcModeConfig {
    /// Table 161: 0 home theatre, 1 flat panel TV, 2 portable speakers, 3 portable headphones; 4 to
    /// 7 for the output levels from `output_level_from_db` down to `output_level_to_db`, 0 to -31
    /// dBFS.
    pub id: i32,
    pub output_level_from_db: i32,
    pub output_level_to_db: i32,
    pub profile: Option<DrcProfile>,
    /// The id of the mode whose configuration this one takes.
    pub repeat_of: Option<i32>,
    /// With `experimental.drc_gains`: Table 163's `drc_gains_config`, 0 to 3.
    pub gains_config: Option<i32>,
}

impl DrcModeConfig {
    pub(super) fn raw_in(&self, _arena: &Arena) -> sys::iclforge_ac4_drc_mode_config_t {
        sys::iclforge_ac4_drc_mode_config_t {
            id: self.id,
            output_level_from_db: self.output_level_from_db,
            output_level_to_db: self.output_level_to_db,
            has_profile: self.profile.is_some() as i32,
            profile: self.profile.unwrap_or(DrcProfile::FilmLight).to_raw(),
            has_repeat_of: self.repeat_of.is_some() as i32,
            repeat_of: self.repeat_of.unwrap_or_default(),
            has_gains_config: self.gains_config.is_some() as i32,
            gains_config: self.gains_config.unwrap_or_default(),
        }
    }
}

/// Mirrors `iclforge_ac4_drc_config_t` (Part 1 clause 4.3.13).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DrcConfig {
    /// The profile the modes without their own take, and the one a transcoder to E-AC-3 applies.
    pub profile: DrcProfile,
    /// Empty sends the four of Table 161.
    pub modes: Vec<DrcModeConfig>,
}

impl DrcConfig {
    pub(super) fn raw_in(&self, arena: &Arena) -> sys::iclforge_ac4_drc_config_t {
        sys::iclforge_ac4_drc_config_t {
            profile: self.profile.to_raw(),
            modes: arena.list(self.modes.iter().map(|item| item.raw_in(arena)).collect()),
            mode_count: self.modes.len(),
        }
    }
}

impl Default for DrcConfig {
    fn default() -> Self {
        DrcConfig {
            profile: DrcProfile::FilmLight,
            modes: Vec::new(),
        }
    }
}

/// Mirrors `iclforge_ac4_downmix_config_t`: the downmix values of a presentation of 5.X, 7.X or an
/// immersive layout, each one of the values its table gives.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct DownmixConfig {
    /// Part 1 Table 149: +3, +1.5, 0, -1.5, -3, -4.5, -6 or `NEG_INFINITY`.
    pub loro_centre_db: f64,
    /// Table 149a: 0, -1.5, -3, -4.5, -6 or `NEG_INFINITY`.
    pub loro_surround_db: f64,
    /// Lt/Rt's, where they differ from Lo/Ro's.
    pub ltrt_centre_db: Option<f64>,
    pub ltrt_surround_db: Option<f64>,
    /// The LFE into the stereo downmix, +5.5 to -25.5 in steps of 1.
    pub lfe_db: Option<f64>,
    pub preferred: PreferredDownmix,
    /// The loudness correction of each downmix, in dB2: -7.5 to +7.5 in steps of 0.5.
    pub loro_correction_db2: Option<f64>,
    pub ltrt_correction_db2: Option<f64>,
    /// An immersive layout's downmix to 5.X: where the top channels go, and with it their gain there
    /// and the back pair's into the surrounds, 0 to -12 dB or `NEG_INFINITY`.
    pub height: Option<HeightDownmix>,
    pub height_db: f64,
    pub back_db: f64,
}

impl DownmixConfig {
    pub(super) fn raw_in(&self, _arena: &Arena) -> sys::iclforge_ac4_downmix_config_t {
        sys::iclforge_ac4_downmix_config_t {
            loro_centre_db: self.loro_centre_db,
            loro_surround_db: self.loro_surround_db,
            has_ltrt_centre_db: self.ltrt_centre_db.is_some() as i32,
            ltrt_centre_db: self.ltrt_centre_db.unwrap_or_default(),
            has_ltrt_surround_db: self.ltrt_surround_db.is_some() as i32,
            ltrt_surround_db: self.ltrt_surround_db.unwrap_or_default(),
            has_lfe_db: self.lfe_db.is_some() as i32,
            lfe_db: self.lfe_db.unwrap_or_default(),
            preferred: self.preferred.to_raw(),
            has_loro_correction_db2: self.loro_correction_db2.is_some() as i32,
            loro_correction_db2: self.loro_correction_db2.unwrap_or_default(),
            has_ltrt_correction_db2: self.ltrt_correction_db2.is_some() as i32,
            ltrt_correction_db2: self.ltrt_correction_db2.unwrap_or_default(),
            has_height: self.height.is_some() as i32,
            height: self.height.unwrap_or(HeightDownmix::Front).to_raw(),
            height_db: self.height_db,
            back_db: self.back_db,
        }
    }
}

impl Default for DownmixConfig {
    fn default() -> Self {
        DownmixConfig {
            loro_centre_db: -3.0,
            loro_surround_db: -3.0,
            ltrt_centre_db: None,
            ltrt_surround_db: None,
            lfe_db: None,
            preferred: PreferredDownmix::LoRo,
            loro_correction_db2: None,
            ltrt_correction_db2: None,
            height: None,
            height_db: -3.0,
            back_db: -3.0,
        }
    }
}

/// Mirrors `iclforge_ac4_dialogue_config_t`: dialogue enhancement (Part 1 clauses 4.3.14 and
/// 5.7.8), which lets a decoder raise the dialogue. `left`, `right` and `centre` name the channels
/// that carry it; a mono programme has only `centre`, a stereo one the other two.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct DialogueConfig {
    pub method: DialogueMethod,
    pub source: DialogueSource,
    pub left: bool,
    pub right: bool,
    pub centre: bool,
    /// The most a decoder may raise it: 3, 6, 9 or 12.
    pub max_gain_db: i32,
    /// The dialogue as a waveform too, in a substream whose `enhances` names this one.
    pub hybrid: bool,
    /// With `hybrid`: the waveform's share of the enhancement, 0 to 1 in steps of 1/31.
    pub waveform_share: f64,
}

impl DialogueConfig {
    pub(super) fn raw_in(&self, _arena: &Arena) -> sys::iclforge_ac4_dialogue_config_t {
        sys::iclforge_ac4_dialogue_config_t {
            method: self.method.to_raw(),
            source: self.source.to_raw(),
            left: self.left as i32,
            right: self.right as i32,
            centre: self.centre as i32,
            max_gain_db: self.max_gain_db,
            hybrid: self.hybrid as i32,
            waveform_share: self.waveform_share,
        }
    }
}

impl Default for DialogueConfig {
    fn default() -> Self {
        DialogueConfig {
            method: DialogueMethod::ChannelIndependent,
            source: DialogueSource::MarkedChannels,
            left: false,
            right: false,
            centre: true,
            max_gain_db: 9,
            hybrid: false,
            waveform_share: 1.0,
        }
    }
}

/// Mirrors `iclforge_ac4_dialogue_mix_t`: how a dialogue substream is mixed.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct DialogueMix {
    /// The most a listener may raise it: 3, 6, 9 or 12; `None` for 0 dB.
    pub max_gain_db: Option<i32>,
    /// An angle for each channel of mono or stereo dialogue: degrees clockwise from the front, 0 to
    /// 358.5 in steps of 1.5. Empty for none.
    pub pan_degrees: Vec<f64>,
}

impl DialogueMix {
    pub(super) fn raw_in(&self, arena: &Arena) -> sys::iclforge_ac4_dialogue_mix_t {
        sys::iclforge_ac4_dialogue_mix_t {
            has_max_gain_db: self.max_gain_db.is_some() as i32,
            max_gain_db: self.max_gain_db.unwrap_or_default(),
            pan_degrees: arena.list(self.pan_degrees.clone()),
            pan_count: self.pan_degrees.len(),
        }
    }
}

/// Mirrors `iclforge_ac4_emdf_payload_t`: one EMDF payload (Part 1 clause 4.2.4.4), written as given
/// in every frame. `frame_aligned` to `processing_allowed` are read where `discard_unknown` is
/// `false`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EmdfPayload {
    /// 1 and up.
    pub id: i32,
    pub bytes: Vec<u8>,
    pub sample_offset: Option<i32>,
    pub duration: Option<i32>,
    pub group_id: Option<i32>,
    /// 0 to 255.
    pub codec_data: Option<i32>,
    pub discard_unknown: bool,
    pub frame_aligned: bool,
    pub create_duplicate: bool,
    pub remove_duplicate: bool,
    /// 0 to 31.
    pub priority: i32,
    /// 0 to 3.
    pub processing_allowed: i32,
}

impl EmdfPayload {
    pub(super) fn raw_in(&self, arena: &Arena) -> sys::iclforge_ac4_emdf_payload_t {
        sys::iclforge_ac4_emdf_payload_t {
            id: self.id,
            bytes: arena.list(self.bytes.clone()),
            byte_count: self.bytes.len(),
            has_sample_offset: self.sample_offset.is_some() as i32,
            sample_offset: self.sample_offset.unwrap_or_default(),
            has_duration: self.duration.is_some() as i32,
            duration: self.duration.unwrap_or_default(),
            has_group_id: self.group_id.is_some() as i32,
            group_id: self.group_id.unwrap_or_default(),
            has_codec_data: self.codec_data.is_some() as i32,
            codec_data: self.codec_data.unwrap_or_default(),
            discard_unknown: self.discard_unknown as i32,
            frame_aligned: self.frame_aligned as i32,
            create_duplicate: self.create_duplicate as i32,
            remove_duplicate: self.remove_duplicate as i32,
            priority: self.priority,
            processing_allowed: self.processing_allowed,
        }
    }
}

impl Default for EmdfPayload {
    fn default() -> Self {
        EmdfPayload {
            id: 1,
            bytes: Vec::new(),
            sample_offset: None,
            duration: None,
            group_id: None,
            codec_data: None,
            discard_unknown: true,
            frame_aligned: false,
            create_duplicate: false,
            remove_duplicate: false,
            priority: 0,
            processing_allowed: 0,
        }
    }
}

/// Mirrors `iclforge_ac4_substream_config_t`: one of several substreams (Part 2 clause 4.5.1), which
/// codes input channels of its own. A stream's one object substream is
/// [`EncoderConfig::objects`](super::EncoderConfig::objects) instead.
#[derive(Debug, Clone, PartialEq)]
pub struct SubstreamConfig {
    /// Its input channels, as [`EncoderConfig::channels`](super::EncoderConfig::channels); also 3,
    /// L R C, with `experimental.three_zero`. Ignored with `enhances`.
    pub channels: i32,
    /// Its share of the stream's rate; `None` shares what the set ones leave.
    pub bitrate_kbps: Option<i32>,
    pub codec_mode: CodecMode,
    pub content: Option<ContentClassifier>,
    /// An IETF BCP 47 tag of at most 63 bytes, which needs `content`; empty for none.
    pub language: String,
    /// Its dialogue enhancement.
    pub dialogue: Option<DialogueConfig>,
    /// A dialogue substream's mixing values.
    pub dialogue_mix: Option<DialogueMix>,
    /// The substream whose hybrid dialogue enhancement this one is the waveform of; it then takes no
    /// input channels.
    pub enhances: Option<i32>,
    pub emdf: Vec<EmdfPayload>,
}

impl SubstreamConfig {
    pub(super) fn raw_in(&self, arena: &Arena) -> sys::iclforge_ac4_substream_config_t {
        sys::iclforge_ac4_substream_config_t {
            channels: self.channels,
            has_bitrate_kbps: self.bitrate_kbps.is_some() as i32,
            bitrate_kbps: self.bitrate_kbps.unwrap_or_default(),
            codec_mode: self.codec_mode.to_raw(),
            has_content: self.content.is_some() as i32,
            content: self
                .content
                .unwrap_or(ContentClassifier::CompleteMain)
                .to_raw(),
            language: arena.text(&self.language),
            dialogue: arena.optional(self.dialogue.as_ref().map(|item| item.raw_in(arena))),
            dialogue_mix: arena.optional(self.dialogue_mix.as_ref().map(|item| item.raw_in(arena))),
            has_enhances: self.enhances.is_some() as i32,
            enhances: self.enhances.unwrap_or_default(),
            emdf: arena.list(self.emdf.iter().map(|item| item.raw_in(arena)).collect()),
            emdf_count: self.emdf.len(),
        }
    }
}

impl Default for SubstreamConfig {
    fn default() -> Self {
        SubstreamConfig {
            channels: 2,
            bitrate_kbps: None,
            codec_mode: CodecMode::Auto,
            content: None,
            language: String::new(),
            dialogue: None,
            dialogue_mix: None,
            enhances: None,
            emdf: Vec::new(),
        }
    }
}

/// Mirrors `iclforge_ac4_associated_mix_t`: what associated audio does to the main audio it plays
/// with, 0 to -76.2 dB in steps of 0.3 or `NEG_INFINITY`.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct AssociatedMix {
    /// Every channel.
    pub main_db: Option<f64>,
    /// C.
    pub main_centre_db: Option<f64>,
    /// L and R.
    pub main_front_db: Option<f64>,
    /// Where a mono associated substream sits.
    pub pan_degrees: Option<f64>,
}

impl AssociatedMix {
    pub(super) fn raw_in(&self, _arena: &Arena) -> sys::iclforge_ac4_associated_mix_t {
        sys::iclforge_ac4_associated_mix_t {
            has_main_db: self.main_db.is_some() as i32,
            main_db: self.main_db.unwrap_or_default(),
            has_main_centre_db: self.main_centre_db.is_some() as i32,
            main_centre_db: self.main_centre_db.unwrap_or_default(),
            has_main_front_db: self.main_front_db.is_some() as i32,
            main_front_db: self.main_front_db.unwrap_or_default(),
            has_pan_degrees: self.pan_degrees.is_some() as i32,
            pan_degrees: self.pan_degrees.unwrap_or_default(),
        }
    }
}

/// Mirrors `iclforge_ac4_presentation_config_t`: the substreams a decoder plays together.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct PresentationConfig {
    /// Part 2 Table 53: 0 music and effects with dialogue, 1 main with dialogue enhancement, 2 main
    /// with associated audio, 3 music and effects with dialogue and associated audio, 4 main with
    /// dialogue enhancement and associated audio, 5 roles by content classifier, 6 EMDF payloads
    /// alone; `None` for one substream alone.
    pub config: Option<i32>,
    /// Indices into [`EncoderConfig::substreams`](super::EncoderConfig::substreams), in Table 53's
    /// order.
    pub substreams: Vec<i32>,
    /// `None` takes the least no other presentation has.
    pub presentation_id: Option<i32>,
    /// Part 2 Table 55; `None` takes the least its tracks allow.
    pub md_compat: Option<i32>,
    /// `b_enable_presentation`, sent where it is set.
    pub enabled: Option<bool>,
    pub pre_virtualized: bool,
    /// An alternative presentation's name, at most 31 bytes; empty for one that is not.
    pub name: String,
    /// Its values where they are not the stream's.
    pub dialnorm_db: Option<f64>,
    pub loudness: Option<FurtherLoudness>,
    pub drc: Option<DrcConfig>,
    pub downmix: Option<DownmixConfig>,
    /// A gain for each of `substreams`: 0 to -15.5 dB in steps of 0.25, or `NEG_INFINITY`. Empty for
    /// 0 dB throughout.
    pub gains_db: Vec<f64>,
    pub associated: Option<AssociatedMix>,
    pub emdf: Vec<EmdfPayload>,
}

impl PresentationConfig {
    pub(super) fn raw_in(&self, arena: &Arena) -> sys::iclforge_ac4_presentation_config_t {
        sys::iclforge_ac4_presentation_config_t {
            has_config: self.config.is_some() as i32,
            config: self.config.unwrap_or_default(),
            substreams: arena.list(self.substreams.clone()),
            substream_count: self.substreams.len(),
            has_presentation_id: self.presentation_id.is_some() as i32,
            presentation_id: self.presentation_id.unwrap_or_default(),
            has_md_compat: self.md_compat.is_some() as i32,
            md_compat: self.md_compat.unwrap_or_default(),
            has_enabled: self.enabled.is_some() as i32,
            enabled: self.enabled.unwrap_or_default() as i32,
            pre_virtualized: self.pre_virtualized as i32,
            name: arena.text(&self.name),
            has_dialnorm_db: self.dialnorm_db.is_some() as i32,
            dialnorm_db: self.dialnorm_db.unwrap_or_default(),
            loudness: arena.optional(self.loudness.as_ref().map(|item| item.raw_in(arena))),
            drc: arena.optional(self.drc.as_ref().map(|item| item.raw_in(arena))),
            downmix: arena.optional(self.downmix.as_ref().map(|item| item.raw_in(arena))),
            gains_db: arena.list(self.gains_db.clone()),
            gain_count: self.gains_db.len(),
            associated: arena.optional(self.associated.as_ref().map(|item| item.raw_in(arena))),
            emdf: arena.list(self.emdf.iter().map(|item| item.raw_in(arena)).collect()),
            emdf_count: self.emdf.len(),
        }
    }
}
