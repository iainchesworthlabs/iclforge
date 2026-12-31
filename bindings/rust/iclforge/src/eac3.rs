//! E-AC-3 encode and decode — `iclforge::ac3::eac3::FrameEncoder`/`AccessUnitEncoder`/`iclforge::ac3::Eac3Decoder`
//! via their C mirrors: the single-substream pair, the wide-layout access-unit pair
//! ([`AccessUnitEncoder`]/[`DecodedAccessUnit`]), and the OAMD/JOC object-audio accessors on
//! both decoded types. The object ENCODER lives in [`crate::atmos`].

use iclforge_sys as sys;
use std::ptr;

use crate::bytes::Bytes;
use crate::error::Error;
use crate::metadata::{BsiInfo, MixMetadata};
use crate::types::{
    Acmod, DecoderConfig, DrcProfile, EncoderSearch, HeavyConfig, Latency, SampleRate,
};

/// Mirrors `iclforge_stream_type_t` (Table E1.2, §E2.3.1.2). This crate's [`Eac3Encoder`] only
/// ever emits `Independent` in practice (a standalone substream); `Dependent`/`Convertible`/
/// `Reserved` are mirrored for completeness against the raw type, matching the C header's own
/// "accepted here for a faithful mirror" stance.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum StreamType {
    #[default]
    Independent,
    Dependent,
    Convertible,
    Reserved,
}

impl StreamType {
    fn to_raw(self) -> sys::iclforge_stream_type_t {
        match self {
            StreamType::Independent => sys::iclforge_stream_type_ICLFORGE_STREAM_TYPE_INDEPENDENT,
            StreamType::Dependent => sys::iclforge_stream_type_ICLFORGE_STREAM_TYPE_DEPENDENT,
            StreamType::Convertible => sys::iclforge_stream_type_ICLFORGE_STREAM_TYPE_CONVERTIBLE,
            StreamType::Reserved => sys::iclforge_stream_type_ICLFORGE_STREAM_TYPE_RESERVED,
        }
    }

    fn from_raw(raw: sys::iclforge_stream_type_t) -> Option<Self> {
        #[allow(non_upper_case_globals)]
        Some(match raw {
            sys::iclforge_stream_type_ICLFORGE_STREAM_TYPE_INDEPENDENT => StreamType::Independent,
            sys::iclforge_stream_type_ICLFORGE_STREAM_TYPE_DEPENDENT => StreamType::Dependent,
            sys::iclforge_stream_type_ICLFORGE_STREAM_TYPE_CONVERTIBLE => StreamType::Convertible,
            sys::iclforge_stream_type_ICLFORGE_STREAM_TYPE_RESERVED => StreamType::Reserved,
            _ => return None,
        })
    }
}

/// The average rate that a variable bit rate holds to ([`VariableBitRate::average`]).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct AverageBitRate {
    /// 192 by default.
    pub target_kbps: u32,
    /// The frames that share one budget, 32 by default. 1 is a constant bit rate.
    pub window_frames: u32,
}

impl Default for AverageBitRate {
    fn default() -> Self {
        let raw = Eac3FrameConfig::raw_default().vbr;
        AverageBitRate {
            target_kbps: raw.abr_target_kbps,
            window_frames: raw.abr_window_frames,
        }
    }
}

/// A variable bit rate (`iclforge_eac3_vbr_config_t`), for [`Eac3FrameConfig::vbr`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct VariableBitRate {
    /// 0 to 1, 0.5 by default: a position in this encoder's own range of SNR offsets, not a
    /// perceptual scale. The cost in bits rises steeply near the top: set `max_kbps` with a high
    /// quality, or a frame that needs more bits than a syncframe holds fails with
    /// [`Error::EncodeInvalidBitrate`].
    pub quality: f64,
    pub min_kbps: Option<u32>,
    pub max_kbps: Option<u32>,
    /// The rate that the automatic choice of the coding tools' ranges assumes. `None` takes the
    /// average's target, then `max_kbps`, then the library's own default.
    pub nominal_kbps: Option<u32>,
    pub average: Option<AverageBitRate>,
}

impl VariableBitRate {
    fn to_raw(self) -> sys::iclforge_eac3_vbr_config_t {
        let average = self.average.unwrap_or_default();
        sys::iclforge_eac3_vbr_config_t {
            quality: self.quality,
            has_min_kbps: self.min_kbps.is_some() as i32,
            min_kbps: self.min_kbps.unwrap_or_default(),
            has_max_kbps: self.max_kbps.is_some() as i32,
            max_kbps: self.max_kbps.unwrap_or_default(),
            has_nominal_kbps: self.nominal_kbps.is_some() as i32,
            nominal_kbps: self.nominal_kbps.unwrap_or_default(),
            has_abr: self.average.is_some() as i32,
            abr_target_kbps: average.target_kbps,
            abr_window_frames: average.window_frames,
        }
    }
}

impl Default for VariableBitRate {
    fn default() -> Self {
        VariableBitRate {
            quality: Eac3FrameConfig::raw_default().vbr.quality,
            min_kbps: None,
            max_kbps: None,
            nominal_kbps: None,
            average: None,
        }
    }
}

/// `numblkscod` (Table E2.4): the audio blocks of 256 samples in a syncframe. A short frame lowers
/// the delay and costs bits.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum FrameBlocks {
    One,
    Two,
    Three,
    /// 1536 samples; the only length at the three reduced sample rates.
    #[default]
    Six,
}

impl FrameBlocks {
    fn to_raw(self) -> i32 {
        match self {
            FrameBlocks::One => 0,
            FrameBlocks::Two => 1,
            FrameBlocks::Three => 2,
            FrameBlocks::Six => 3,
        }
    }

    fn from_raw(raw: i32) -> Self {
        match raw {
            0 => FrameBlocks::One,
            1 => FrameBlocks::Two,
            2 => FrameBlocks::Three,
            _ => FrameBlocks::Six,
        }
    }

    /// The samples of each channel in a syncframe.
    pub fn samples(self) -> usize {
        let blocks = match self {
            FrameBlocks::One => 1,
            FrameBlocks::Two => 2,
            FrameBlocks::Three => 3,
            FrameBlocks::Six => 6,
        };
        blocks * crate::SAMPLES_PER_FRAME / 6
    }
}

/// Mirrors `iclforge_eac3_frame_config_t`. Construct with
/// [`Eac3FrameConfig::default`] (calls the raw `iclforge_eac3_frame_config_init()`) and override
/// only what you need — see [`crate::ac3::EncoderConfig`]'s identical convention.
#[derive(Debug, Clone, PartialEq)]
pub struct Eac3FrameConfig {
    pub sample_rate: SampleRate,
    pub bitrate_kbps: u32,
    pub dialnorm: i32,
    pub acmod: Acmod,
    pub lfe: bool,
    /// Hands the whole Annex E tool set to the encoder, chosen from the per-channel rate and the
    /// frame's own content instead of the flags below — see `docs/library/encoding-eac3.md`'s
    /// "How auto chooses".
    pub auto_tools: bool,
    pub coupling: bool,
    /// `None` is auto.
    pub cplbegf: Option<i32>,
    /// §E3.5 enhanced coupling; only meaningful with `coupling`.
    pub enhanced: bool,
    /// §E3.6 spectral extension.
    pub spx: bool,
    /// `None` is auto.
    pub spxbegf: Option<i32>,
    pub spx_atten: bool,
    /// `None` is auto, `Some(0..=3)` otherwise.
    pub spxattencod: Option<i32>,
    /// §E3.4 adaptive hybrid transform.
    pub aht: bool,
    /// `None` is auto, `Some(0..=3)` otherwise.
    pub gaqmod: Option<i32>,
    /// §3.7; the only tool that adds decoder hold-back.
    pub transient_prenoise: bool,
    pub fast_mdct: bool,
    /// Substream identity (Table E1.2) — only meaningful when hand-assembling a multi-substream
    /// access unit out of several standalone encoders; see `iclforge.h`'s own comment.
    pub strmtyp: StreamType,
    pub substreamid: i32,
    /// Dependent substreams only.
    pub chanmap: Option<u16>,
    /// 0..37, the size code of the AC-3 frame it came from: with [`StreamType::Convertible`], and
    /// only with it.
    pub ac3_frmsizecod: Option<i32>,
    /// Every substream of an access unit has the same length.
    pub blocks: FrameBlocks,
    /// `bitrate_kbps` is not read when set.
    pub vbr: Option<VariableBitRate>,
    /// 0..60; `None` is auto-from-bitrate.
    pub chbwcod: Option<i32>,
    /// 0..7; `None` is auto-from-bitrate.
    pub fgaincod: Option<i32>,
    pub dither: bool,
    pub delta_allocation: bool,
    pub search: EncoderSearch,
    /// Dual mono only, which needs it.
    pub dialnorm2: Option<i32>,
    pub drc: Option<DrcProfile>,
    /// Not read on a dependent: the access-unit encoder takes the independent substream's.
    pub heavy: Option<HeavyConfig>,
    /// Ch2's; dual mono only.
    pub drc2: Option<DrcProfile>,
    /// Ch2's; dual mono only.
    pub heavy2: Option<HeavyConfig>,
    /// Table E1.2's `mixmdate` group; `None` sends none.
    pub mixing: Option<MixMetadata>,
    /// Table E1.2's `infomdate` group; `None` sends none.
    pub info: Option<BsiInfo>,
}

/// The raw metadata that a raw configuration points at.
#[derive(Default)]
struct RawGroups {
    mixing: Option<sys::iclforge_mix_metadata_t>,
    info: Option<sys::iclforge_bsi_info_t>,
}

impl Eac3FrameConfig {
    fn raw_default() -> sys::iclforge_eac3_frame_config_t {
        let mut raw: sys::iclforge_eac3_frame_config_t = unsafe { std::mem::zeroed() };
        // SAFETY: see EncoderConfig::default()'s identical comment - full-assignment init,
        // never read before written.
        unsafe { sys::iclforge_eac3_frame_config_init(&mut raw) };
        raw
    }

    fn raw_groups(&self) -> RawGroups {
        RawGroups {
            mixing: self.mixing.as_ref().map(MixMetadata::to_raw),
            info: self.info.as_ref().map(BsiInfo::to_raw),
        }
    }

    /// The raw configuration, which points into `groups` ([`Eac3FrameConfig::raw_groups`]) and is
    /// good only while that is.
    fn to_raw(&self, groups: &RawGroups) -> sys::iclforge_eac3_frame_config_t {
        sys::iclforge_eac3_frame_config_t {
            sample_rate: self.sample_rate.to_raw(),
            bitrate_kbps: self.bitrate_kbps,
            dialnorm: self.dialnorm,
            acmod: self.acmod.to_raw(),
            lfe: self.lfe as i32,
            auto_tools: self.auto_tools as i32,
            coupling: self.coupling as i32,
            cplbegf: self.cplbegf.unwrap_or(-1),
            enhanced: self.enhanced as i32,
            spx: self.spx as i32,
            spxbegf: self.spxbegf.unwrap_or(-1),
            spx_atten: self.spx_atten as i32,
            spxattencod: self.spxattencod.unwrap_or(-1),
            aht: self.aht as i32,
            gaqmod: self.gaqmod.unwrap_or(-1),
            transient_prenoise: self.transient_prenoise as i32,
            fast_mdct: self.fast_mdct as i32,
            strmtyp: self.strmtyp.to_raw(),
            substreamid: self.substreamid,
            has_chanmap: self.chanmap.is_some() as i32,
            chanmap: self.chanmap.unwrap_or_default(),
            has_ac3_frmsizecod: self.ac3_frmsizecod.is_some() as i32,
            ac3_frmsizecod: self.ac3_frmsizecod.unwrap_or_default(),
            numblkscod: self.blocks.to_raw(),
            has_vbr: self.vbr.is_some() as i32,
            vbr: self.vbr.unwrap_or_default().to_raw(),
            chbwcod: self.chbwcod.unwrap_or(-1),
            fgaincod: self.fgaincod.unwrap_or(-1),
            dither: self.dither as i32,
            delta_allocation: self.delta_allocation as i32,
            search: self.search.to_raw(),
            has_dialnorm2: self.dialnorm2.is_some() as i32,
            dialnorm2: self.dialnorm2.unwrap_or_default(),
            has_drc: self.drc.is_some() as i32,
            drc_profile: self.drc.unwrap_or(DrcProfile::FilmStandard).to_raw(),
            has_heavy: self.heavy.is_some() as i32,
            heavy: self.heavy.unwrap_or_default().to_raw(),
            has_drc2: self.drc2.is_some() as i32,
            drc2_profile: self.drc2.unwrap_or(DrcProfile::FilmStandard).to_raw(),
            has_heavy2: self.heavy2.is_some() as i32,
            heavy2: self.heavy2.unwrap_or_default().to_raw(),
            mixing: groups.mixing.as_ref().map_or(ptr::null(), ptr::from_ref),
            info: groups.info.as_ref().map_or(ptr::null(), ptr::from_ref),
            reserved: [0; sys::ICLFORGE_CONFIG_RESERVED_WORDS as usize],
        }
    }

    fn from_raw(raw: &sys::iclforge_eac3_frame_config_t) -> Self {
        Eac3FrameConfig {
            sample_rate: SampleRate::from_raw(raw.sample_rate)
                .expect("unrecognized sample_rate in eac3 default"),
            bitrate_kbps: raw.bitrate_kbps,
            dialnorm: raw.dialnorm,
            acmod: Acmod::from_raw(raw.acmod).expect("unrecognized acmod in eac3 default"),
            lfe: raw.lfe != 0,
            auto_tools: raw.auto_tools != 0,
            coupling: raw.coupling != 0,
            cplbegf: (raw.cplbegf >= 0).then_some(raw.cplbegf),
            enhanced: raw.enhanced != 0,
            spx: raw.spx != 0,
            spxbegf: (raw.spxbegf >= 0).then_some(raw.spxbegf),
            spx_atten: raw.spx_atten != 0,
            spxattencod: (raw.spxattencod >= 0).then_some(raw.spxattencod),
            aht: raw.aht != 0,
            gaqmod: (raw.gaqmod >= 0).then_some(raw.gaqmod),
            transient_prenoise: raw.transient_prenoise != 0,
            fast_mdct: raw.fast_mdct != 0,
            strmtyp: StreamType::from_raw(raw.strmtyp)
                .expect("unrecognized strmtyp in eac3 default"),
            substreamid: raw.substreamid,
            chanmap: (raw.has_chanmap != 0).then_some(raw.chanmap),
            ac3_frmsizecod: None,
            blocks: FrameBlocks::from_raw(raw.numblkscod),
            vbr: None,
            chbwcod: (raw.chbwcod >= 0).then_some(raw.chbwcod),
            fgaincod: (raw.fgaincod >= 0).then_some(raw.fgaincod),
            dither: raw.dither != 0,
            delta_allocation: raw.delta_allocation != 0,
            search: EncoderSearch::from_raw(raw.search)
                .expect("unrecognized search in eac3 default"),
            dialnorm2: None,
            drc: None,
            heavy: None,
            drc2: None,
            heavy2: None,
            mixing: None,
            info: None,
        }
    }
}

impl Default for Eac3FrameConfig {
    fn default() -> Self {
        Eac3FrameConfig::from_raw(&Self::raw_default())
    }
}

/// §7.7 metadata words for one frame — `iclforge_eac3_frame_metadata_t`. All-zero `dynrng`
/// (§7.7.1's "no change"), no `compr` by default, same as `Default::default()` would already
/// give (a plain POD value type with no growth story, unlike the `_config_init` structs — see
/// `iclforge_eac3_frame_metadata_init()`'s own comment on why it exists purely for symmetry).
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Eac3FrameMetadata {
    pub dynrng: [u8; sys::ICLFORGE_BLOCKS_PER_FRAME as usize],
    pub compr: Option<u8>,
    /// Meaningful only when `acmod` is `Acmod::DualMono`.
    pub dynrng2: [u8; sys::ICLFORGE_BLOCKS_PER_FRAME as usize],
    pub compr2: Option<u8>,
}

impl Eac3FrameMetadata {
    fn to_raw(self) -> sys::iclforge_eac3_frame_metadata_t {
        sys::iclforge_eac3_frame_metadata_t {
            dynrng: self.dynrng,
            has_compr: self.compr.is_some() as i32,
            compr: self.compr.unwrap_or_default(),
            dynrng2: self.dynrng2,
            has_compr2: self.compr2.is_some() as i32,
            compr2: self.compr2.unwrap_or_default(),
        }
    }
}

/// An E-AC-3 encoder (single, standalone substream) — `iclforge::ac3::eac3::FrameEncoder` via
/// `iclforge_eac3_encoder_t`.
pub struct Eac3Encoder {
    raw: ptr::NonNull<sys::iclforge_eac3_encoder_t>,
    channel_count: usize,
    samples_per_frame: usize,
}

unsafe impl Send for Eac3Encoder {}

impl Eac3Encoder {
    pub fn new(config: &Eac3FrameConfig) -> Result<Self, Error> {
        let groups = config.raw_groups();
        let raw_config = config.to_raw(&groups);
        let mut out: *mut sys::iclforge_eac3_encoder_t = ptr::null_mut();
        let status = unsafe { sys::iclforge_eac3_encoder_create(&raw_config, &mut out) };
        Error::check(status)?;
        let raw = ptr::NonNull::new(out)
            .expect("iclforge_eac3_encoder_create returned OK with a null encoder");
        let channel_count = unsafe { sys::iclforge_eac3_encoder_channel_count(raw.as_ptr()) };
        let samples_per_frame =
            unsafe { sys::iclforge_eac3_encoder_samples_per_frame(raw.as_ptr()) };
        Ok(Eac3Encoder {
            raw,
            channel_count,
            samples_per_frame,
        })
    }

    pub fn channel_count(&self) -> usize {
        self.channel_count
    }

    /// The samples of each channel in a frame: 1536, or less with [`Eac3FrameConfig::blocks`].
    pub fn samples_per_frame(&self) -> usize {
        self.samples_per_frame
    }

    pub fn latency(&self) -> Latency {
        let mut raw = sys::iclforge_latency_t::default();
        unsafe { sys::iclforge_eac3_encoder_latency(self.raw.as_ptr(), &mut raw) };
        Latency::from_raw(raw)
    }

    /// Encodes one syncframe. `channels` must have exactly [`Eac3Encoder::channel_count`]
    /// entries, each exactly [`Eac3Encoder::samples_per_frame`] samples, in AC-3 channel order
    /// with LFE last. `metadata`, when `Some`, supplies the §7.7 words explicitly instead of
    /// measuring them from `channels`. `aux`, when `Some`, carries a caller-built EMDF container
    /// in the frame's aux data.
    pub fn encode_frame(
        &mut self,
        channels: &[&[f32]],
        metadata: Option<&Eac3FrameMetadata>,
        aux: Option<&[u8]>,
    ) -> Result<Bytes, Error> {
        if channels.len() != self.channel_count
            || channels.iter().any(|c| c.len() != self.samples_per_frame)
        {
            return Err(Error::InvalidArgument);
        }

        let pointers: Vec<*const f32> = channels.iter().map(|c| c.as_ptr()).collect();
        let raw_metadata = metadata.map(|m| m.to_raw());
        let metadata_ptr = raw_metadata.as_ref().map_or(ptr::null(), |m| {
            m as *const sys::iclforge_eac3_frame_metadata_t
        });
        let (aux_ptr, aux_len) = aux.map_or((ptr::null(), 0), |a| (a.as_ptr(), a.len()));

        let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
        // SAFETY: `pointers`/`metadata_ptr`/`aux_ptr` are all valid for the duration of this
        // call; `out` is a valid out-parameter.
        let status = unsafe {
            sys::iclforge_eac3_encoder_encode_frame(
                self.raw.as_ptr(),
                pointers.as_ptr(),
                pointers.len(),
                self.samples_per_frame,
                metadata_ptr,
                aux_ptr,
                aux_len,
                &mut out,
            )
        };
        Error::check(status)?;
        Ok(unsafe { Bytes::from_raw(out) })
    }
}

impl Drop for Eac3Encoder {
    fn drop(&mut self) {
        unsafe { sys::iclforge_eac3_encoder_destroy(self.raw.as_ptr()) };
    }
}

/// An E-AC-3/Atmos decoder — `iclforge::ac3::Eac3Decoder` via `iclforge_eac3_decoder_t`.
pub struct Eac3Decoder {
    raw: ptr::NonNull<sys::iclforge_eac3_decoder_t>,
}

unsafe impl Send for Eac3Decoder {}

impl Eac3Decoder {
    pub fn new(config: &DecoderConfig) -> Result<Self, Error> {
        let raw_config = config.to_raw();
        let mut out: *mut sys::iclforge_eac3_decoder_t = ptr::null_mut();
        let status = unsafe { sys::iclforge_eac3_decoder_create(&raw_config, &mut out) };
        Error::check(status)?;
        let raw = ptr::NonNull::new(out)
            .expect("iclforge_eac3_decoder_create returned OK with a null decoder");
        Ok(Eac3Decoder { raw })
    }

    /// The delay this decoder adds, same contract as [`crate::ac3::Decoder::latency_samples`] —
    /// 0 until some substream's frame engages transient pre-noise processing (§3.7), then
    /// `ICLFORGE_SAMPLES_PER_FRAME` for the rest of the stream.
    pub fn latency_samples(&self) -> i32 {
        unsafe { sys::iclforge_eac3_decoder_latency_samples(self.raw.as_ptr()) }
    }

    /// Decodes one substream's syncframe. Returns `Ok(None)` — not an error — when this frame's
    /// PCM is being held back pending transient pre-noise processing (§3.7); call
    /// [`Eac3Decoder::flush`] at end of stream to collect it. This is the one place a Rust
    /// wrapper is a strictly better fit than the C convention it mirrors: the C API's
    /// `ICLFORGE_OK` + null-out-parameter pairing collapses onto `Result<Option<_>, _>` exactly.
    pub fn decode_substream(&mut self, frame: &[u8]) -> Result<Option<DecodedSubstream>, Error> {
        let mut out: *mut sys::iclforge_decoded_substream_t = ptr::null_mut();
        let status = unsafe {
            sys::iclforge_eac3_decoder_decode_substream(
                self.raw.as_ptr(),
                frame.as_ptr(),
                frame.len(),
                &mut out,
            )
        };
        Error::check(status)?;
        Ok(ptr::NonNull::new(out).map(|raw| DecodedSubstream { raw }))
    }

    /// Releases whichever frames transient pre-noise processing is still holding back, in order.
    pub fn flush(&mut self) -> Result<Vec<DecodedSubstream>, Error> {
        let mut out_substreams: *mut *mut sys::iclforge_decoded_substream_t = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe {
            sys::iclforge_eac3_decoder_flush(self.raw.as_ptr(), &mut out_substreams, &mut out_count)
        };
        Error::check(status)?;
        if out_count == 0 || out_substreams.is_null() {
            return Ok(Vec::new());
        }
        // SAFETY: ICLFORGE_OK with a non-null array and out_count > 0 guarantees `out_count`
        // valid, library-owned handles at `out_substreams[0..out_count]` (iclforge.h's own
        // comment on iclforge_eac3_decoder_flush).
        let handles = unsafe { std::slice::from_raw_parts(out_substreams, out_count) };
        let result = handles
            .iter()
            .map(|&h| DecodedSubstream {
                raw: ptr::NonNull::new(h)
                    .expect("iclforge_eac3_decoder_flush returned a null substream handle"),
            })
            .collect();
        // iclforge_decoded_substream_array_destroy(array, count) destroys the first `count`
        // elements AND the array. Ownership of every element has just moved into `result`
        // (each DecodedSubstream's Drop destroys its own handle), so pass a count of 0: that
        // frees only the array. Passing `out_count` here would free every substream now, before
        // the caller ever reads it, and again when the Vec drops.
        unsafe { sys::iclforge_decoded_substream_array_destroy(out_substreams, 0) };
        Ok(result)
    }
}

impl Drop for Eac3Decoder {
    fn drop(&mut self) {
        unsafe { sys::iclforge_eac3_decoder_destroy(self.raw.as_ptr()) };
    }
}

/// One decoded E-AC-3 substream — `iclforge::ac3::DecodedSubstream` via `iclforge_decoded_substream_t`.
pub struct DecodedSubstream {
    raw: ptr::NonNull<sys::iclforge_decoded_substream_t>,
}

unsafe impl Send for DecodedSubstream {}

impl DecodedSubstream {
    pub fn is_independent(&self) -> bool {
        unsafe { sys::iclforge_decoded_substream_is_independent(self.raw.as_ptr()) != 0 }
    }

    pub fn id(&self) -> i32 {
        unsafe { sys::iclforge_decoded_substream_id(self.raw.as_ptr()) }
    }

    pub fn sample_rate(&self) -> Option<SampleRate> {
        SampleRate::from_raw(unsafe {
            sys::iclforge_decoded_substream_sample_rate(self.raw.as_ptr())
        })
    }

    pub fn acmod(&self) -> Option<Acmod> {
        Acmod::from_raw(unsafe { sys::iclforge_decoded_substream_acmod(self.raw.as_ptr()) })
    }

    pub fn lfe(&self) -> bool {
        unsafe { sys::iclforge_decoded_substream_lfe(self.raw.as_ptr()) != 0 }
    }

    pub fn dialnorm(&self) -> i32 {
        unsafe { sys::iclforge_decoded_substream_dialnorm(self.raw.as_ptr()) }
    }

    pub fn channel_count(&self) -> usize {
        unsafe { sys::iclforge_decoded_substream_channel_count(self.raw.as_ptr()) }
    }

    pub fn samples_per_channel(&self) -> usize {
        unsafe { sys::iclforge_decoded_substream_samples_per_channel(self.raw.as_ptr()) }
    }

    /// `channel_index` in `[0, channel_count())`. Panics if out of range.
    ///
    /// The header does not document this pointer's lifetime the way
    /// `iclforge_decoded_frame_channel_samples()` does for the AC-3 side (see
    /// `bindings/rust/README.md`'s "header defects found" section, item 2) — this crate assumes the same
    /// "valid until the owner is destroyed" convention every other handle in the header follows,
    /// and ties the returned slice to `&self`'s lifetime regardless, so a wrong assumption here
    /// would show up as a borrow-checker error in this crate, never as a use-after-free in a
    /// caller's.
    pub fn channel_samples(&self, channel_index: usize) -> &[f32] {
        assert!(
            channel_index < self.channel_count(),
            "channel index out of range"
        );
        unsafe {
            let ptr =
                sys::iclforge_decoded_substream_channel_samples(self.raw.as_ptr(), channel_index);
            std::slice::from_raw_parts(ptr, self.samples_per_channel())
        }
    }

    pub fn block_switched(&self, channel_index: usize, block_index: usize) -> bool {
        unsafe {
            sys::iclforge_decoded_substream_block_switched(
                self.raw.as_ptr(),
                channel_index,
                block_index as i32,
            ) != 0
        }
    }
}

impl DecodedSubstream {
    /// The substream's mixing metadata, when the stream carries it.
    pub fn mixing(&self) -> Option<MixMetadata> {
        let mut raw = MixMetadata::raw_default();
        // SAFETY: `self.raw` is valid; `raw` is a valid out-parameter.
        let present =
            unsafe { sys::iclforge_decoded_substream_mixing(self.raw.as_ptr(), &mut raw) };
        (present != 0).then(|| MixMetadata::from_raw(&raw))
    }

    /// The substream's informational metadata, when the stream carries it.
    pub fn info(&self) -> Option<BsiInfo> {
        let mut raw = BsiInfo::raw_default();
        // SAFETY: `self.raw` is valid; `raw` is a valid out-parameter.
        let present = unsafe { sys::iclforge_decoded_substream_info(self.raw.as_ptr(), &mut raw) };
        (present != 0).then(|| BsiInfo::from_raw(&raw))
    }
}

impl Drop for DecodedSubstream {
    fn drop(&mut self) {
        unsafe { sys::iclforge_decoded_substream_destroy(self.raw.as_ptr()) };
    }
}

/// One dynamic object's decoded OAMD state — position (§4.2.1's room-anchored, left-handed,
/// normalized-to-the-room-cuboid system: `x`/`y` in `[0, 1]`, `z` in `[-1, 1]`) and §5.6.1.4's
/// object gain.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct DynamicObject {
    pub x: f64,
    pub y: f64,
    pub z: f64,
    pub gain_db: f64,
}

impl DecodedSubstream {
    /// Whether an OAMD object-metadata payload rode alongside this substream's audio.
    pub fn has_object_metadata(&self) -> bool {
        unsafe { sys::iclforge_decoded_substream_has_object_metadata(self.raw.as_ptr()) != 0 }
    }

    /// Table 12's bed-instance channel-assignment bits (`ICLFORGE_BED_*`), 0 for a
    /// dynamic-object-only program.
    pub fn program_bed(&self) -> u16 {
        unsafe { sys::iclforge_decoded_substream_program_bed(self.raw.as_ptr()) }
    }

    pub fn dynamic_object_count(&self) -> usize {
        let count = unsafe {
            sys::iclforge_decoded_substream_program_dynamic_object_count(self.raw.as_ptr())
        };
        usize::try_from(count).unwrap_or(0)
    }

    /// `object_index` in `[0, dynamic_object_count())`. Panics if out of range — the C call's
    /// own precondition, promoted to a check the same way `channel_samples` does it.
    pub fn dynamic_object(&self, object_index: usize) -> DynamicObject {
        assert!(
            object_index < self.dynamic_object_count(),
            "object index out of range"
        );
        let mut object = DynamicObject::default();
        unsafe {
            sys::iclforge_decoded_substream_dynamic_object(
                self.raw.as_ptr(),
                object_index as i32,
                &mut object.x,
                &mut object.y,
                &mut object.z,
                &mut object.gain_db,
            );
        }
        object
    }

    /// How many objects JOC reconstructed audio for — 0 when no JOC payload rode alongside the
    /// OAMD one, and parallel to [`DecodedSubstream::dynamic_object`] otherwise (same index,
    /// same object).
    pub fn object_audio_count(&self) -> usize {
        unsafe { sys::iclforge_decoded_substream_object_audio_count(self.raw.as_ptr()) }
    }

    /// Object `object_index`'s reconstructed waveform, [`DecodedSubstream::samples_per_channel`]
    /// samples. Panics if out of range. Lifetime-tied to `&self` exactly as `channel_samples`.
    pub fn object_audio(&self, object_index: usize) -> &[f32] {
        assert!(
            object_index < self.object_audio_count(),
            "object index out of range"
        );
        unsafe {
            let ptr = sys::iclforge_decoded_substream_object_audio(self.raw.as_ptr(), object_index);
            std::slice::from_raw_parts(ptr, self.samples_per_channel())
        }
    }
}

/// One encoded access unit — `iclforge::ac3::eac3::AccessUnit` via `iclforge_eac3_access_unit_t`: the
/// bytes plus per-substream boundaries, which a caller demuxing substreams individually (or
/// re-deriving crc2) needs and a plain byte buffer cannot carry.
pub struct AccessUnit {
    raw: ptr::NonNull<sys::iclforge_eac3_access_unit_t>,
}

unsafe impl Send for AccessUnit {}

impl AccessUnit {
    pub fn as_slice(&self) -> &[u8] {
        unsafe {
            let data = sys::iclforge_eac3_access_unit_data(self.raw.as_ptr());
            let size = sys::iclforge_eac3_access_unit_size(self.raw.as_ptr());
            std::slice::from_raw_parts(data, size)
        }
    }

    pub fn substream_count(&self) -> usize {
        unsafe { sys::iclforge_eac3_access_unit_substream_count(self.raw.as_ptr()) }
    }

    /// Byte length of substream `index` (independent first). The lengths sum to
    /// `as_slice().len()`.
    pub fn substream_bytes(&self, index: usize) -> u32 {
        assert!(
            index < self.substream_count(),
            "substream index out of range"
        );
        unsafe { sys::iclforge_eac3_access_unit_substream_bytes(self.raw.as_ptr(), index) }
    }
}

impl std::ops::Deref for AccessUnit {
    type Target = [u8];
    fn deref(&self) -> &[u8] {
        self.as_slice()
    }
}

impl Drop for AccessUnit {
    fn drop(&mut self) {
        unsafe { sys::iclforge_eac3_access_unit_destroy(self.raw.as_ptr()) };
    }
}

/// Wide layouts — `iclforge::ac3::eac3::AccessUnitEncoder` via `iclforge_eac3_access_unit_encoder_t`: one
/// independent substream (the bed) plus up to eight dependents that widen it (7.1, 5.1.2,
/// 5.1.4, 7.1.4...), encoded together into one access unit per frame.
///
/// `strmtyp`/`substreamid` on the configs are assigned by the constructor the way the C++ class
/// does — whatever the caller set there is not read; only a dependent's `chanmap` matters
/// (Table E2.5).
pub struct AccessUnitEncoder {
    raw: ptr::NonNull<sys::iclforge_eac3_access_unit_encoder_t>,
    channel_count: usize,
    samples_per_frame: usize,
}

unsafe impl Send for AccessUnitEncoder {}

impl AccessUnitEncoder {
    pub fn new(
        independent: &Eac3FrameConfig,
        dependents: &[Eac3FrameConfig],
    ) -> Result<Self, Error> {
        let groups = independent.raw_groups();
        let raw_independent = independent.to_raw(&groups);
        let dependent_groups: Vec<RawGroups> =
            dependents.iter().map(Eac3FrameConfig::raw_groups).collect();
        let raw_dependents: Vec<sys::iclforge_eac3_frame_config_t> = dependents
            .iter()
            .zip(&dependent_groups)
            .map(|(dependent, groups)| dependent.to_raw(groups))
            .collect();
        let mut out: *mut sys::iclforge_eac3_access_unit_encoder_t = ptr::null_mut();
        let status = unsafe {
            sys::iclforge_eac3_access_unit_encoder_create(
                &raw_independent,
                if raw_dependents.is_empty() {
                    ptr::null()
                } else {
                    raw_dependents.as_ptr()
                },
                raw_dependents.len(),
                &mut out,
            )
        };
        Error::check(status)?;
        let raw = ptr::NonNull::new(out)
            .expect("iclforge_eac3_access_unit_encoder_create returned OK with a null encoder");
        let channel_count =
            unsafe { sys::iclforge_eac3_access_unit_encoder_channel_count(raw.as_ptr()) };
        let samples_per_frame =
            unsafe { sys::iclforge_eac3_access_unit_encoder_samples_per_frame(raw.as_ptr()) };
        Ok(AccessUnitEncoder {
            raw,
            channel_count,
            samples_per_frame,
        })
    }

    /// The samples of each channel in an access unit: 1536, or less with
    /// [`Eac3FrameConfig::blocks`].
    pub fn samples_per_frame(&self) -> usize {
        self.samples_per_frame
    }

    /// Summed across every substream — the span count [`AccessUnitEncoder::encode`] expects.
    /// 0 means the configs described something the constructor could not build substreams from;
    /// `encode` then reports the real reason as an error.
    pub fn channel_count(&self) -> usize {
        self.channel_count
    }

    pub fn latency(&self) -> Latency {
        // SAFETY: zero is a valid iclforge_latency_t and the C call overwrites it.
        let mut raw: sys::iclforge_latency_t = unsafe { std::mem::zeroed() };
        unsafe { sys::iclforge_eac3_access_unit_encoder_latency(self.raw.as_ptr(), &mut raw) };
        Latency::from_raw(raw)
    }

    pub fn latency_samples(&self) -> i32 {
        unsafe { sys::iclforge_eac3_access_unit_encoder_latency_samples(self.raw.as_ptr()) }
    }

    /// `channels`: every channel of the access unit grouped by substream in transmission order —
    /// the independent's first (AC-3 order, LFE last), then each dependent's in its chanmap's
    /// own order — [`AccessUnitEncoder::channel_count`] spans of
    /// [`AccessUnitEncoder::samples_per_frame`] samples each. `aux` rides the independent substream's aux
    /// data, same as [`Eac3Encoder::encode_frame`].
    pub fn encode(&mut self, channels: &[&[f32]], aux: Option<&[u8]>) -> Result<AccessUnit, Error> {
        if channels.len() != self.channel_count
            || channels.iter().any(|c| c.len() != self.samples_per_frame)
        {
            return Err(Error::InvalidArgument);
        }
        let pointers: Vec<*const f32> = channels.iter().map(|c| c.as_ptr()).collect();
        let (aux_ptr, aux_len) = aux.map_or((ptr::null(), 0), |a| (a.as_ptr(), a.len()));
        let mut out: *mut sys::iclforge_eac3_access_unit_t = ptr::null_mut();
        let status = unsafe {
            sys::iclforge_eac3_access_unit_encoder_encode(
                self.raw.as_ptr(),
                if pointers.is_empty() {
                    ptr::null()
                } else {
                    pointers.as_ptr()
                },
                pointers.len(),
                self.samples_per_frame,
                aux_ptr,
                aux_len,
                &mut out,
            )
        };
        Error::check(status)?;
        let raw = ptr::NonNull::new(out)
            .expect("iclforge_eac3_access_unit_encoder_encode returned OK with a null unit");
        Ok(AccessUnit { raw })
    }
}

impl Drop for AccessUnitEncoder {
    fn drop(&mut self) {
        unsafe { sys::iclforge_eac3_access_unit_encoder_destroy(self.raw.as_ptr()) };
    }
}

/// One decoded, fully-rendered programme — `iclforge::ac3::DecodedAccessUnit` via
/// `iclforge_decoded_access_unit_t`: the bed plus every dependent's channels rendered into one
/// layout, which is what [`Eac3Decoder::decode_access_unit`] produces for a multi-substream
/// unit and what a wide-layout round trip has to be checked against.
pub struct DecodedAccessUnit {
    raw: ptr::NonNull<sys::iclforge_decoded_access_unit_t>,
}

unsafe impl Send for DecodedAccessUnit {}

impl DecodedAccessUnit {
    pub fn channel_count(&self) -> usize {
        unsafe { sys::iclforge_decoded_access_unit_channel_count(self.raw.as_ptr()) }
    }

    pub fn samples_per_channel(&self) -> usize {
        unsafe { sys::iclforge_decoded_access_unit_samples_per_channel(self.raw.as_ptr()) }
    }

    /// Rendered-layout slot order (coded order for dual mono). Panics if out of range;
    /// lifetime-tied to `&self` exactly as [`DecodedSubstream::channel_samples`].
    pub fn channel_samples(&self, channel_index: usize) -> &[f32] {
        assert!(
            channel_index < self.channel_count(),
            "channel index out of range"
        );
        unsafe {
            let ptr =
                sys::iclforge_decoded_access_unit_channel_samples(self.raw.as_ptr(), channel_index);
            std::slice::from_raw_parts(ptr, self.samples_per_channel())
        }
    }

    pub fn has_object_metadata(&self) -> bool {
        unsafe { sys::iclforge_decoded_access_unit_has_object_metadata(self.raw.as_ptr()) != 0 }
    }

    pub fn dynamic_object_count(&self) -> usize {
        let count = unsafe {
            sys::iclforge_decoded_access_unit_program_dynamic_object_count(self.raw.as_ptr())
        };
        usize::try_from(count).unwrap_or(0)
    }

    pub fn dynamic_object(&self, object_index: usize) -> DynamicObject {
        assert!(
            object_index < self.dynamic_object_count(),
            "object index out of range"
        );
        let mut object = DynamicObject::default();
        unsafe {
            sys::iclforge_decoded_access_unit_dynamic_object(
                self.raw.as_ptr(),
                object_index as i32,
                &mut object.x,
                &mut object.y,
                &mut object.z,
                &mut object.gain_db,
            );
        }
        object
    }

    pub fn object_audio_count(&self) -> usize {
        unsafe { sys::iclforge_decoded_access_unit_object_audio_count(self.raw.as_ptr()) }
    }

    pub fn object_audio(&self, object_index: usize) -> &[f32] {
        assert!(
            object_index < self.object_audio_count(),
            "object index out of range"
        );
        unsafe {
            let ptr =
                sys::iclforge_decoded_access_unit_object_audio(self.raw.as_ptr(), object_index);
            std::slice::from_raw_parts(ptr, self.samples_per_channel())
        }
    }
}

impl DecodedAccessUnit {
    /// The independent substream's mixing metadata, when the stream carries it.
    pub fn mixing(&self) -> Option<MixMetadata> {
        let mut raw = MixMetadata::raw_default();
        // SAFETY: `self.raw` is valid; `raw` is a valid out-parameter.
        let present =
            unsafe { sys::iclforge_decoded_access_unit_mixing(self.raw.as_ptr(), &mut raw) };
        (present != 0).then(|| MixMetadata::from_raw(&raw))
    }

    /// The independent substream's informational metadata, when the stream carries it.
    pub fn info(&self) -> Option<BsiInfo> {
        let mut raw = BsiInfo::raw_default();
        // SAFETY: `self.raw` is valid; `raw` is a valid out-parameter.
        let present =
            unsafe { sys::iclforge_decoded_access_unit_info(self.raw.as_ptr(), &mut raw) };
        (present != 0).then(|| BsiInfo::from_raw(&raw))
    }
}

impl Drop for DecodedAccessUnit {
    fn drop(&mut self) {
        unsafe { sys::iclforge_decoded_access_unit_destroy(self.raw.as_ptr()) };
    }
}

impl Eac3Decoder {
    /// Decodes one whole access unit — the bed plus every dependent — into one rendered
    /// programme. `unit` must be delimited exactly as [`crate::stream::split_access_units`]
    /// would delimit it. Same `Ok(None)` hold-back convention as
    /// [`Eac3Decoder::decode_substream`].
    pub fn decode_access_unit(&mut self, unit: &[u8]) -> Result<Option<DecodedAccessUnit>, Error> {
        let mut out: *mut sys::iclforge_decoded_access_unit_t = ptr::null_mut();
        let status = unsafe {
            sys::iclforge_eac3_decoder_decode_access_unit(
                self.raw.as_ptr(),
                unit.as_ptr(),
                unit.len(),
                &mut out,
            )
        };
        Error::check(status)?;
        Ok(ptr::NonNull::new(out).map(|raw| DecodedAccessUnit { raw }))
    }
}
