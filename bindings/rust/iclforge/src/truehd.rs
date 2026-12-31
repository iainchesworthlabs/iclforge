//! TrueHD and MLP decode, probe, scan and encode, and TrueHD metadata edits —
//! `iclforge::truehd` via `iclforge_truehd_*`.
//!
//! A lossless codec: the samples a decode returns are the samples the stream was made from, 24
//! bits wide and sign-extended into an `i32`. A stream is read in three ways, each a type here:
//!
//! * [`probe`] reads the first major sync and the restart headers after it;
//! * [`scan`] splits a bare `.thd` or `.mlp` file into access units, and [`ScannedStream`] says how
//!   long the whole stream is and where a decoder can join it (the restart interval is the seek
//!   granule: decode from the last restart at or before a sample);
//! * [`Decoder`] takes one whole access unit at a time and keeps the state the next one continues.
//!
//! [`Encoder`] writes interleaved PCM as access units, of TrueHD, of TrueHD Atmos
//! ([`EncoderConfig::atmos`]) or of MLP. [`Decoded::object_metadata`] reads where the objects of an
//! Atmos stream are, and [`edit_channel_meaning`] changes the metadata of a finished stream.
//!
//! The results of [`scan`] and [`ScannedStream::restart_for_sample`] are offsets into the CALLER's
//! stream buffer, which Rust expresses as borrows of it, as [`crate::stream`] does for the AC-3
//! family.
//!
//! Present only when the linked `iclforge_c` was built with `ICLFORGE_BUILD_TRUEHD` on (the
//! default); a library built without it answers every function with an unsupported status.

use iclforge_sys as sys;
use std::ffi::CStr;
use std::ptr;
use std::slice;

use crate::atmos::ObjectPlacement;
use crate::error::Error;

/// Mirrors `iclforge::truehd::ErrorKind`, one for one, in the order of `ICLFORGE_ERROR_TRUEHD_*`.
/// [`Error::Truehd`] carries one of these for every status [`probe`], [`scan`] and
/// [`Decoder::decode`] return.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum ErrorKind {
    Truncated,
    BadSync,
    BadCheckNibble,
    BadLength,
    BadSignature,
    BadMajorSyncCrc,
    BadRestartSync,
    BadRestartCrc,
    BadParity,
    BadSubstreamCrc,
    BadParameter,
    BadBlockData,
    BadLosslessCheck,
    NeedsRestart,
    Unsupported,
}

impl ErrorKind {
    /// The kind a raw `iclforge_status_t` names, or `None` for a status that is not one of
    /// `ICLFORGE_ERROR_TRUEHD_TRUNCATED` to `_UNSUPPORTED` (the encoder's `_ENCODE_*` codes are
    /// [`EncodeErrorKind`]'s).
    pub(crate) fn from_status(status: sys::iclforge_status_t) -> Option<Self> {
        use sys::*;
        Some(match status {
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_TRUNCATED => ErrorKind::Truncated,
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_SYNC => ErrorKind::BadSync,
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_CHECK_NIBBLE => {
                ErrorKind::BadCheckNibble
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_LENGTH => ErrorKind::BadLength,
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_SIGNATURE => {
                ErrorKind::BadSignature
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_MAJOR_SYNC_CRC => {
                ErrorKind::BadMajorSyncCrc
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_RESTART_SYNC => {
                ErrorKind::BadRestartSync
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_RESTART_CRC => {
                ErrorKind::BadRestartCrc
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_PARITY => ErrorKind::BadParity,
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_SUBSTREAM_CRC => {
                ErrorKind::BadSubstreamCrc
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_PARAMETER => {
                ErrorKind::BadParameter
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_BLOCK_DATA => {
                ErrorKind::BadBlockData
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_LOSSLESS_CHECK => {
                ErrorKind::BadLosslessCheck
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_NEEDS_RESTART => {
                ErrorKind::NeedsRestart
            }
            s if s == iclforge_status_ICLFORGE_ERROR_TRUEHD_UNSUPPORTED => ErrorKind::Unsupported,
            _ => return None,
        })
    }

    pub(crate) fn raw(self) -> sys::iclforge_status_t {
        use sys::*;
        match self {
            ErrorKind::Truncated => iclforge_status_ICLFORGE_ERROR_TRUEHD_TRUNCATED,
            ErrorKind::BadSync => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_SYNC,
            ErrorKind::BadCheckNibble => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_CHECK_NIBBLE,
            ErrorKind::BadLength => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_LENGTH,
            ErrorKind::BadSignature => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_SIGNATURE,
            ErrorKind::BadMajorSyncCrc => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_MAJOR_SYNC_CRC,
            ErrorKind::BadRestartSync => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_RESTART_SYNC,
            ErrorKind::BadRestartCrc => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_RESTART_CRC,
            ErrorKind::BadParity => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_PARITY,
            ErrorKind::BadSubstreamCrc => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_SUBSTREAM_CRC,
            ErrorKind::BadParameter => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_PARAMETER,
            ErrorKind::BadBlockData => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_BLOCK_DATA,
            ErrorKind::BadLosslessCheck => iclforge_status_ICLFORGE_ERROR_TRUEHD_BAD_LOSSLESS_CHECK,
            ErrorKind::NeedsRestart => iclforge_status_ICLFORGE_ERROR_TRUEHD_NEEDS_RESTART,
            ErrorKind::Unsupported => iclforge_status_ICLFORGE_ERROR_TRUEHD_UNSUPPORTED,
        }
    }
}

/// Mirrors `iclforge_truehd_presentation_t`: which substreams a decode reads.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum Presentation {
    /// The highest of substreams 0 to 2 the stream has.
    #[default]
    Best,
    /// Substream 0.
    TwoChannel,
    /// Substreams 0 and 1.
    SixChannel,
    /// Substreams 0 to 2.
    EightChannel,
    /// Every substream, the sixteen-channel one last.
    All,
}

impl Presentation {
    fn to_raw(self) -> sys::iclforge_truehd_presentation_t {
        match self {
            Presentation::Best => {
                sys::iclforge_truehd_presentation_ICLFORGE_TRUEHD_PRESENTATION_BEST
            }
            Presentation::TwoChannel => {
                sys::iclforge_truehd_presentation_ICLFORGE_TRUEHD_PRESENTATION_2CH
            }
            Presentation::SixChannel => {
                sys::iclforge_truehd_presentation_ICLFORGE_TRUEHD_PRESENTATION_6CH
            }
            Presentation::EightChannel => {
                sys::iclforge_truehd_presentation_ICLFORGE_TRUEHD_PRESENTATION_8CH
            }
            Presentation::All => sys::iclforge_truehd_presentation_ICLFORGE_TRUEHD_PRESENTATION_ALL,
        }
    }
}

/// Mirrors `iclforge_truehd_decoder_config_t`. [`DecoderConfig::default`] calls the raw
/// `iclforge_truehd_decoder_config_init()`, as the other configs of this crate do.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DecoderConfig {
    pub presentation: Presentation,
    /// `false` (the default): a check that fails (check nibble, CRC, parity, the lossless check of a
    /// restart interval) is an error and the unit is dropped. `true`: the failure is counted
    /// ([`Decoder::counters`]) and the unit is decoded as far as it reads.
    pub lenient: bool,
}

impl Default for DecoderConfig {
    fn default() -> Self {
        let mut raw = unsafe { std::mem::zeroed() };
        // SAFETY: iclforge_truehd_decoder_config_init() overwrites every field of `raw`.
        unsafe { sys::iclforge_truehd_decoder_config_init(&mut raw) };
        let presentation = [
            Presentation::Best,
            Presentation::TwoChannel,
            Presentation::SixChannel,
            Presentation::EightChannel,
            Presentation::All,
        ]
        .into_iter()
        .find(|candidate| candidate.to_raw() == raw.presentation)
        .unwrap_or_default();
        DecoderConfig {
            presentation,
            lenient: raw.lenient != 0,
        }
    }
}

/// Mirrors `iclforge_truehd_channel_meaning_t` (TH spec section 14.1): what a stream tells a receiver
/// about each of its presentations. The library carries the values and does not apply them.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct ChannelMeaning {
    /// -32 to 31.
    pub heavy_drc_start_up_gain: i32,
    /// -64 to 63.
    pub drc_start_up_gain: i32,
    pub twoch_control_enabled: bool,
    pub sixch_control_enabled: bool,
    pub eightch_control_enabled: bool,
    /// 0 to 63.
    pub twoch_dialogue_norm: i32,
    /// 0 to 63.
    pub twoch_mix_level: i32,
    /// 0 to 31.
    pub sixch_dialogue_norm: i32,
    /// 0 to 63.
    pub sixch_mix_level: i32,
    /// 0 to 31.
    pub sixch_source_format: i32,
    /// 0 to 31.
    pub eightch_dialogue_norm: i32,
    /// 0 to 63.
    pub eightch_mix_level: i32,
    /// 0 to 63.
    pub eightch_source_format: i32,
}

impl ChannelMeaning {
    fn to_raw(self) -> sys::iclforge_truehd_channel_meaning_t {
        sys::iclforge_truehd_channel_meaning_t {
            heavy_drc_start_up_gain: self.heavy_drc_start_up_gain,
            drc_start_up_gain: self.drc_start_up_gain,
            twoch_control_enabled: self.twoch_control_enabled as i32,
            sixch_control_enabled: self.sixch_control_enabled as i32,
            eightch_control_enabled: self.eightch_control_enabled as i32,
            twoch_dialogue_norm: self.twoch_dialogue_norm,
            twoch_mix_level: self.twoch_mix_level,
            sixch_dialogue_norm: self.sixch_dialogue_norm,
            sixch_mix_level: self.sixch_mix_level,
            sixch_source_format: self.sixch_source_format,
            eightch_dialogue_norm: self.eightch_dialogue_norm,
            eightch_mix_level: self.eightch_mix_level,
            eightch_source_format: self.eightch_source_format,
        }
    }

    fn from_raw(raw: &sys::iclforge_truehd_channel_meaning_t) -> Self {
        ChannelMeaning {
            heavy_drc_start_up_gain: raw.heavy_drc_start_up_gain,
            drc_start_up_gain: raw.drc_start_up_gain,
            twoch_control_enabled: raw.twoch_control_enabled != 0,
            sixch_control_enabled: raw.sixch_control_enabled != 0,
            eightch_control_enabled: raw.eightch_control_enabled != 0,
            twoch_dialogue_norm: raw.twoch_dialogue_norm,
            twoch_mix_level: raw.twoch_mix_level,
            sixch_dialogue_norm: raw.sixch_dialogue_norm,
            sixch_mix_level: raw.sixch_mix_level,
            sixch_source_format: raw.sixch_source_format,
            eightch_dialogue_norm: raw.eightch_dialogue_norm,
            eightch_mix_level: raw.eightch_mix_level,
            eightch_source_format: raw.eightch_source_format,
        }
    }
}

/// What the first major sync and the restart headers after it say of a stream
/// (`iclforge_truehd_stream_info_t`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct StreamInfo {
    /// `false` for TrueHD, `true` for MLP (DVD-Audio).
    pub is_mlp: bool,
    pub sample_rate: u32,
    pub substreams: u32,
    /// The channels a decode of substream `i` delivers (the substream and the ones it builds on), 0
    /// for a substream the probe did not reach.
    pub channels: [u32; 4],
    pub samples_per_access_unit: u32,
    /// Counted in the data given.
    pub access_units: usize,
    pub variable_rate: bool,
    /// The 15-bit field of the major sync, as written.
    pub peak_data_rate_field: u32,
    /// A fourth substream, or the major sync's Atmos bit.
    pub has_object_substream: bool,
    /// Where the first access unit's header starts in the data given.
    pub first_unit_offset: usize,
    /// All zero for MLP.
    pub channel_meaning: ChannelMeaning,
}

/// Reads the first major sync in `data` (it may start anywhere before it) and the restart headers
/// after it. [`ErrorKind::BadSync`] when the data holds no major sync.
pub fn probe(data: &[u8]) -> Result<StreamInfo, Error> {
    let mut raw = unsafe { std::mem::zeroed() };
    // SAFETY: `data` is valid for `data.len()` bytes; `raw` is a valid out-parameter.
    let status = unsafe { sys::iclforge_truehd_probe(data.as_ptr(), data.len(), &mut raw) };
    Error::check(status)?;
    let raw: sys::iclforge_truehd_stream_info_t = raw;
    Ok(StreamInfo {
        is_mlp: raw.is_mlp != 0,
        sample_rate: raw.sample_rate,
        substreams: raw.substreams as u32,
        channels: raw.channels.map(|channels| channels as u32),
        samples_per_access_unit: raw.samples_per_access_unit as u32,
        access_units: raw.access_units,
        variable_rate: raw.variable_rate != 0,
        peak_data_rate_field: raw.peak_data_rate_field as u32,
        has_object_substream: raw.has_object_substream != 0,
        first_unit_offset: raw.first_unit_offset,
        channel_meaning: ChannelMeaning::from_raw(&raw.channel_meaning),
    })
}

/// The access units of a bare stream: slices of the caller's data, in order.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Units<'a> {
    /// Each unit's bytes, its 4-byte header first.
    pub units: Vec<&'a [u8]>,
    /// Bytes between units (and ahead of the first) that did not read as one.
    pub skipped_bytes: usize,
}

/// Splits a bare stream into its access units. The data may start anywhere before the first major
/// sync; bytes between units that do not read as one are skipped and counted. A stream with no unit
/// in it is [`ErrorKind::BadSync`].
pub fn scan(data: &[u8]) -> Result<Units<'_>, Error> {
    let mut raw: *mut sys::iclforge_truehd_units_t = ptr::null_mut();
    // SAFETY: `data` is valid for `data.len()` bytes; `raw` is a valid out-parameter.
    let status = unsafe { sys::iclforge_truehd_scan(data.as_ptr(), data.len(), &mut raw) };
    Error::check(status)?;
    let raw = ptr::NonNull::new(raw).expect("iclforge_truehd_scan returned OK with a null list");
    // SAFETY: `raw` is a list this function now owns; it is destroyed below, after its offsets are
    // copied out, and the units it names are slices of `data`, which outlives them.
    let units = unsafe {
        let count = sys::iclforge_truehd_units_count(raw.as_ptr());
        let mut units = Vec::with_capacity(count);
        for index in 0..count {
            let offset = sys::iclforge_truehd_units_offset(raw.as_ptr(), index);
            let size = sys::iclforge_truehd_units_size(raw.as_ptr(), index);
            units.push(&data[offset..offset + size]);
        }
        let skipped_bytes = sys::iclforge_truehd_units_skipped_bytes(raw.as_ptr());
        sys::iclforge_truehd_units_destroy(raw.as_ptr());
        Units {
            units,
            skipped_bytes,
        }
    };
    Ok(units)
}

/// Where to start decoding to reach a sample: the last restart at or before the unit that holds it.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Restart {
    /// The unit's number, counting the units that read from the first one. The first sample a
    /// decoder gives from there is this times [`ScannedStream::samples_per_unit`].
    pub unit: u64,
    /// The unit's first byte (its 4-byte header) in the data the scan was made from.
    pub offset: usize,
}

/// A scan of a whole stream (`iclforge_truehd_scanned_stream_t`): how long it is, and where a
/// decoder can join it. A unit holds 40, 80 or 160 samples, so a unit's first sample is its number
/// times that length; a decoder can only start at a unit that carries a major sync, so those units
/// are listed ("restarts"). To reach a sample, decode from the last restart at or before its unit:
/// the restart interval is the seek granule.
///
/// Borrows the stream it was made from: a [`Restart`]'s offset is into it. Read by any number of
/// threads at once.
pub struct ScannedStream<'a> {
    raw: ptr::NonNull<sys::iclforge_truehd_scanned_stream_t>,
    data: &'a [u8],
}

// SAFETY: the C handle is read by any number of threads at once and changed by none
// (iclforge.h), and `data` is a shared borrow.
unsafe impl Send for ScannedStream<'_> {}
unsafe impl Sync for ScannedStream<'_> {}

impl<'a> ScannedStream<'a> {
    /// Scans the whole of `data`. `restart_spacing` thins the restarts to one every that many units
    /// at most (0 or 1 lists every one).
    pub fn new(data: &'a [u8], restart_spacing: u64) -> Result<Self, Error> {
        let mut raw: *mut sys::iclforge_truehd_scanned_stream_t = ptr::null_mut();
        // SAFETY: `data` is valid for `data.len()` bytes; `raw` is a valid out-parameter.
        let status = unsafe {
            sys::iclforge_truehd_scanned_stream_create(
                data.as_ptr(),
                data.len(),
                restart_spacing,
                &mut raw,
            )
        };
        Error::check(status)?;
        let raw = ptr::NonNull::new(raw)
            .expect("iclforge_truehd_scanned_stream_create returned OK with a null stream");
        Ok(ScannedStream { raw, data })
    }

    pub fn sample_rate(&self) -> u32 {
        unsafe { sys::iclforge_truehd_scanned_stream_sample_rate(self.raw.as_ptr()) }
    }

    /// 40, 80 or 160 by the sample rate.
    pub fn samples_per_unit(&self) -> u32 {
        unsafe { sys::iclforge_truehd_scanned_stream_samples_per_unit(self.raw.as_ptr()) as u32 }
    }

    /// The units that read.
    pub fn units(&self) -> u64 {
        unsafe { sys::iclforge_truehd_scanned_stream_units(self.raw.as_ptr()) }
    }

    /// Every sample the stream holds per channel: whole units less the padding the last one counts.
    pub fn samples(&self) -> u64 {
        unsafe { sys::iclforge_truehd_scanned_stream_samples(self.raw.as_ptr()) }
    }

    /// The samples at the end of the last unit that are padding.
    pub fn padding_samples(&self) -> u32 {
        unsafe { sys::iclforge_truehd_scanned_stream_padding_samples(self.raw.as_ptr()) as u32 }
    }

    pub fn duration_seconds(&self) -> f64 {
        unsafe { sys::iclforge_truehd_scanned_stream_duration_seconds(self.raw.as_ptr()) }
    }

    /// Bytes that were not part of a unit that read, those ahead of the first unit included.
    pub fn skipped_bytes(&self) -> u64 {
        unsafe { sys::iclforge_truehd_scanned_stream_skipped_bytes(self.raw.as_ptr()) }
    }

    /// The part of [`skipped_bytes`](Self::skipped_bytes) that came before the first unit (not a
    /// loss of the stream).
    pub fn leading_bytes(&self) -> u64 {
        unsafe { sys::iclforge_truehd_scanned_stream_leading_bytes(self.raw.as_ptr()) }
    }

    /// The restarts listed, in order.
    pub fn restarts(&self) -> Vec<Restart> {
        let count = unsafe { sys::iclforge_truehd_scanned_stream_restart_count(self.raw.as_ptr()) };
        (0..count)
            .map(|index| unsafe {
                Restart {
                    unit: sys::iclforge_truehd_scanned_stream_restart_unit(
                        self.raw.as_ptr(),
                        index,
                    ),
                    offset: sys::iclforge_truehd_scanned_stream_restart_offset(
                        self.raw.as_ptr(),
                        index,
                    ) as usize,
                }
            })
            .collect()
    }

    /// The sample at `seconds`, rounded down; a negative time is sample 0.
    pub fn sample_at_seconds(&self, seconds: f64) -> u64 {
        unsafe { sys::iclforge_truehd_scanned_stream_sample_at_seconds(self.raw.as_ptr(), seconds) }
    }

    /// Where to start decoding to reach `sample`, or `None` for a sample past the end. Decode on
    /// from [`Restart::offset`]; [`stream_from`](Self::stream_from) is the bytes.
    pub fn restart_for_sample(&self, sample: u64) -> Option<Restart> {
        let mut unit = 0;
        let mut offset = 0;
        // SAFETY: both out-parameters are valid.
        let status = unsafe {
            sys::iclforge_truehd_scanned_stream_restart_for_sample(
                self.raw.as_ptr(),
                sample,
                &mut unit,
                &mut offset,
            )
        };
        if Error::check(status).is_err() {
            return None;
        }
        Some(Restart {
            unit,
            offset: offset as usize,
        })
    }

    /// The stream from `restart` to its end: what to hand to a [`Decoder`] to reach the restart's
    /// samples.
    pub fn stream_from(&self, restart: Restart) -> &'a [u8] {
        &self.data[restart.offset..]
    }
}

impl Drop for ScannedStream<'_> {
    fn drop(&mut self) {
        // SAFETY: `self.raw` is owned exclusively by this handle.
        unsafe { sys::iclforge_truehd_scanned_stream_destroy(self.raw.as_ptr()) };
    }
}

impl std::fmt::Debug for ScannedStream<'_> {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("ScannedStream")
            .field("units", &self.units())
            .field("samples", &self.samples())
            .finish()
    }
}

/// What a [`Decoder`] has counted (`iclforge_truehd_counters_t`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct Counters {
    /// Given to [`Decoder::decode`].
    pub units: u64,
    /// ... that gave samples.
    pub units_decoded: u64,
    /// ... that gave none because no restart header had come yet.
    pub units_waiting: u64,
    pub restarts: u64,
    pub lossless_checks_ok: u64,
    pub lossless_check_failures: u64,
    /// Nibble, major sync CRC, restart CRC, parity and segment CRC together.
    pub check_failures: u64,
}

/// A TrueHD or MLP decoder (`iclforge_truehd_decoder_t`): one whole access unit at a time, header
/// included, keeping the state (filter histories, the restart headers, the lossless check) the next
/// one continues. Used by one thread at a time.
pub struct Decoder {
    raw: ptr::NonNull<sys::iclforge_truehd_decoder_t>,
}

// SAFETY: one thread at a time (the C handle has no thread affinity), and `&mut self` for every
// call that changes it.
unsafe impl Send for Decoder {}

impl Decoder {
    pub fn new(config: &DecoderConfig) -> Result<Self, Error> {
        let mut raw_config = unsafe { std::mem::zeroed() };
        // SAFETY: _config_init() fills every field, which are then set from `config`.
        unsafe { sys::iclforge_truehd_decoder_config_init(&mut raw_config) };
        let mut raw_config: sys::iclforge_truehd_decoder_config_t = raw_config;
        raw_config.presentation = config.presentation.to_raw();
        raw_config.lenient = config.lenient as _;
        let mut out: *mut sys::iclforge_truehd_decoder_t = ptr::null_mut();
        // SAFETY: `raw_config` is fully initialised; `out` is a valid out-parameter.
        let status = unsafe { sys::iclforge_truehd_decoder_create(&raw_config, &mut out) };
        Error::check(status)?;
        let raw = ptr::NonNull::new(out)
            .expect("iclforge_truehd_decoder_create returned OK with a null decoder");
        Ok(Decoder { raw })
    }

    /// Forgets the stream: the next unit has to carry a major sync.
    pub fn reset(&mut self) {
        unsafe { sys::iclforge_truehd_decoder_reset(self.raw.as_ptr()) };
    }

    /// For a caller that dropped input between the unit it decoded last and the next one (a packet
    /// lost, bytes [`scan`] skipped): the decoder cannot see a missing unit, so this makes every
    /// substream wait for its next restart header, as after an error.
    pub fn lost_data(&mut self) {
        unsafe { sys::iclforge_truehd_decoder_lost_data(self.raw.as_ptr()) };
    }

    /// Decodes one whole access unit. `Ok(None)` when the unit gave no samples yet (it came before a
    /// major sync, or before its substreams' restart headers: a stream joined part way). On an error
    /// the decoder stays usable, and the substream that failed waits for its next restart header.
    pub fn decode(&mut self, access_unit: &[u8]) -> Result<Option<Decoded>, Error> {
        let mut out: *mut sys::iclforge_truehd_decoded_t = ptr::null_mut();
        // SAFETY: `access_unit` is valid for its length; `out` is a valid out-parameter.
        let status = unsafe {
            sys::iclforge_truehd_decoder_decode(
                self.raw.as_ptr(),
                access_unit.as_ptr(),
                access_unit.len(),
                &mut out,
            )
        };
        Error::check(status)?;
        Ok(ptr::NonNull::new(out).map(|raw| Decoded { raw }))
    }

    /// The sentence that goes with the status of the most recent decode: empty when that decode
    /// succeeded or none has been made.
    pub fn last_error_detail(&self) -> String {
        // SAFETY: a static NUL-terminated string.
        unsafe {
            CStr::from_ptr(sys::iclforge_truehd_decoder_last_error_detail(
                self.raw.as_ptr(),
            ))
            .to_string_lossy()
            .into_owned()
        }
    }

    pub fn counters(&self) -> Counters {
        let mut raw = unsafe { std::mem::zeroed() };
        // SAFETY: `raw` is a valid out-parameter.
        unsafe { sys::iclforge_truehd_decoder_counters(self.raw.as_ptr(), &mut raw) };
        let raw: sys::iclforge_truehd_counters_t = raw;
        Counters {
            units: raw.units,
            units_decoded: raw.units_decoded,
            units_waiting: raw.units_waiting,
            restarts: raw.restarts,
            lossless_checks_ok: raw.lossless_checks_ok,
            lossless_check_failures: raw.lossless_check_failures,
            check_failures: raw.check_failures,
        }
    }
}

impl Drop for Decoder {
    fn drop(&mut self) {
        // SAFETY: `self.raw` is owned exclusively by this decoder.
        unsafe { sys::iclforge_truehd_decoder_destroy(self.raw.as_ptr()) };
    }
}

impl std::fmt::Debug for Decoder {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("Decoder")
            .field("counters", &self.counters())
            .finish()
    }
}

/// One decoded access unit (`iclforge_truehd_decoded_t`). Owns its samples, so it stays valid after
/// the next decode.
pub struct Decoded {
    raw: ptr::NonNull<sys::iclforge_truehd_decoded_t>,
}

// SAFETY: an owned, immutable buffer with no thread affinity.
unsafe impl Send for Decoded {}
unsafe impl Sync for Decoded {}

impl Decoded {
    pub fn sample_rate(&self) -> u32 {
        unsafe { sys::iclforge_truehd_decoded_sample_rate(self.raw.as_ptr()) }
    }

    pub fn channels(&self) -> usize {
        unsafe { sys::iclforge_truehd_decoded_channels(self.raw.as_ptr()) as usize }
    }

    /// Samples a channel.
    pub fn samples(&self) -> usize {
        unsafe { sys::iclforge_truehd_decoded_samples(self.raw.as_ptr()) as usize }
    }

    /// The substream the PCM is from.
    pub fn substream(&self) -> usize {
        unsafe { sys::iclforge_truehd_decoded_substream(self.raw.as_ptr()) as usize }
    }

    /// Whether a restart header was read in the substream decoded.
    pub fn restarted(&self) -> bool {
        unsafe { sys::iclforge_truehd_decoded_restarted(self.raw.as_ptr()) != 0 }
    }

    /// The last unit of a stream that does not end on a unit boundary carries a marker counting the
    /// samples at its end that are padding. They are not in [`samples`](Self::samples) or
    /// [`pcm`](Self::pcm).
    pub fn padding_samples(&self) -> usize {
        unsafe { sys::iclforge_truehd_decoded_padding_samples(self.raw.as_ptr()) as usize }
    }

    /// Interleaved, `samples() * channels()` values, each 24 bits wide and sign-extended into the
    /// `i32` (so a 16-bit stream's values are multiples of 256).
    pub fn pcm(&self) -> &[i32] {
        let count = self.samples() * self.channels();
        // SAFETY: the pointer is valid for `count` values until the handle is destroyed.
        unsafe {
            let data = sys::iclforge_truehd_decoded_pcm(self.raw.as_ptr());
            if data.is_null() || count == 0 {
                &[]
            } else {
                slice::from_raw_parts(data, count)
            }
        }
    }

    /// The unit's bytes after its last substream segment, uninterpreted (the object audio metadata
    /// is in them). Empty when the unit has none.
    pub fn extra_data(&self) -> &[u8] {
        let mut size = 0;
        // SAFETY: valid until the handle is destroyed; the size is written through `size`.
        unsafe {
            let data = sys::iclforge_truehd_decoded_extra_data(self.raw.as_ptr(), &mut size);
            if data.is_null() || size == 0 {
                &[]
            } else {
                slice::from_raw_parts(data, size)
            }
        }
    }

    /// The speaker of channel `index` by the major sync's channel assignment (`"L"`, `"R"`, `"C"`,
    /// `"LFE"`, `"Ls"`, `"Rs"`, ...), or `None` when the major sync does not name the channels for
    /// this channel count or the index is out of range.
    pub fn channel_name(&self, index: usize) -> Option<&str> {
        // SAFETY: a static NUL-terminated string.
        let name = unsafe {
            CStr::from_ptr(sys::iclforge_truehd_decoded_channel_name(
                self.raw.as_ptr(),
                index,
            ))
        };
        match name.to_str() {
            Ok("") | Err(_) => None,
            Ok(name) => Some(name),
        }
    }
}

/// One dynamic object at one update (`iclforge_truehd_object_state_t`). The position is the
/// room-anchored one of [`ObjectPlacement`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ObjectState {
    /// `false`: the object is silent, and the other fields can be ignored.
    pub active: bool,
    pub x: f64,
    pub y: f64,
    pub z: f64,
    pub gain_db: f64,
    /// 0 to 1, as `depth` and `height`; all 0 is a point.
    pub width: f64,
    pub depth: f64,
    pub height: f64,
    /// Play it from the nearest loudspeaker.
    pub snap: bool,
}

/// A step of the objects to new states.
#[derive(Debug, Clone, PartialEq)]
pub struct ObjectUpdate {
    /// Where it starts, in samples from the first sample of the unit that carries it. It can be past
    /// the unit's end.
    pub sample: u64,
    /// The samples the objects take to get there.
    pub ramp: u32,
    /// One for each dynamic object.
    pub objects: Vec<ObjectState>,
}

/// The object audio metadata of an access unit ([`Decoded::object_metadata`]).
#[derive(Debug, Clone, PartialEq)]
pub struct ObjectMetadata {
    /// The channels of [`Presentation::All`] ahead of the first dynamic object, each with the
    /// speaker it is for (`"LFE"`, `"L"`, ...) where the metadata names it.
    pub bed: Vec<Option<String>>,
    /// Dynamic object `i` is channel `bed.len() + i`.
    pub dynamic_objects: usize,
    pub updates: Vec<ObjectUpdate>,
}

impl Decoded {
    /// Where the objects of a TrueHD Atmos stream are, for a unit that carries metadata (about one
    /// in 38), whichever presentation is decoded. The objects hold their place, or finish their
    /// move, until the next one.
    pub fn object_metadata(&self) -> Option<ObjectMetadata> {
        let raw = self.raw.as_ptr();
        // SAFETY: every accessor takes a live handle, answers an index out of range, and returns
        // values or static NUL-terminated strings.
        unsafe {
            if sys::iclforge_truehd_decoded_has_object_metadata(raw) == 0 {
                return None;
            }
            let bed = (0..sys::iclforge_truehd_decoded_object_bed_channels(raw) as usize)
                .map(|index| {
                    let name =
                        CStr::from_ptr(sys::iclforge_truehd_decoded_object_bed_name(raw, index));
                    (!name.is_empty()).then(|| name.to_string_lossy().into_owned())
                })
                .collect();
            let dynamic_objects = sys::iclforge_truehd_decoded_dynamic_object_count(raw) as usize;
            let updates = (0..sys::iclforge_truehd_decoded_object_update_count(raw))
                .map(|update| ObjectUpdate {
                    sample: sys::iclforge_truehd_decoded_object_update_sample(raw, update),
                    ramp: sys::iclforge_truehd_decoded_object_update_ramp(raw, update) as u32,
                    objects: (0..dynamic_objects)
                        .map(|object| {
                            let state =
                                sys::iclforge_truehd_decoded_object_state(raw, update, object);
                            ObjectState {
                                active: state.active != 0,
                                x: state.x,
                                y: state.y,
                                z: state.z,
                                gain_db: state.gain_db,
                                width: state.width,
                                depth: state.depth,
                                height: state.height,
                                snap: state.snap != 0,
                            }
                        })
                        .collect(),
                })
                .collect();
            Some(ObjectMetadata {
                bed,
                dynamic_objects,
                updates,
            })
        }
    }
}

impl Drop for Decoded {
    fn drop(&mut self) {
        // SAFETY: `self.raw` is owned exclusively by this handle.
        unsafe { sys::iclforge_truehd_decoded_destroy(self.raw.as_ptr()) };
    }
}

impl std::fmt::Debug for Decoded {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("Decoded")
            .field("channels", &self.channels())
            .field("samples", &self.samples())
            .finish()
    }
}

// --- encoder ---------------------------------------------------------------------------------

/// Mirrors `iclforge::truehd::EncodeErrorKind`. [`Error::TruehdEncode`] carries one of these for
/// every status [`Encoder`] returns.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum EncodeErrorKind {
    /// A configuration the encoder does not write; [`Encoder::refusal_reason`] says why.
    InvalidConfig,
    /// PCM with a sample outside the range of [`EncoderConfig::bits`].
    BadInput,
    /// Asked for something this version does not write.
    Unsupported,
    /// The stream cannot be sent within the peak data rate and 75 ms.
    RateExceeded,
    /// [`EncoderConfig::verify`]: the decoder did not give back the input.
    VerifyFailed,
    Internal,
}

impl EncodeErrorKind {
    /// The kind a raw `iclforge_status_t` names, or `None` for a status that is not one of
    /// `ICLFORGE_ERROR_TRUEHD_ENCODE_*`.
    pub(crate) fn from_status(status: sys::iclforge_status_t) -> Option<Self> {
        [
            EncodeErrorKind::InvalidConfig,
            EncodeErrorKind::BadInput,
            EncodeErrorKind::Unsupported,
            EncodeErrorKind::RateExceeded,
            EncodeErrorKind::VerifyFailed,
            EncodeErrorKind::Internal,
        ]
        .into_iter()
        .find(|kind| kind.raw() == status)
    }

    pub(crate) fn raw(self) -> sys::iclforge_status_t {
        use sys::*;
        match self {
            EncodeErrorKind::InvalidConfig => {
                iclforge_status_ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG
            }
            EncodeErrorKind::BadInput => iclforge_status_ICLFORGE_ERROR_TRUEHD_ENCODE_BAD_INPUT,
            EncodeErrorKind::Unsupported => {
                iclforge_status_ICLFORGE_ERROR_TRUEHD_ENCODE_UNSUPPORTED
            }
            EncodeErrorKind::RateExceeded => {
                iclforge_status_ICLFORGE_ERROR_TRUEHD_ENCODE_RATE_EXCEEDED
            }
            EncodeErrorKind::VerifyFailed => {
                iclforge_status_ICLFORGE_ERROR_TRUEHD_ENCODE_VERIFY_FAILED
            }
            EncodeErrorKind::Internal => iclforge_status_ICLFORGE_ERROR_TRUEHD_ENCODE_INTERNAL,
        }
    }
}

/// Mirrors `iclforge_truehd_downmix_t`: how a multichannel stream's lower presentations are made.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum Downmix {
    /// The first two channels, then the next four, as they are.
    #[default]
    None,
    /// A stereo downmix, and a 5.1 downmix of 8 channels, which the later substreams undo exactly.
    Standard,
}

impl Downmix {
    fn to_raw(self) -> sys::iclforge_truehd_downmix_t {
        match self {
            Downmix::None => sys::iclforge_truehd_downmix_ICLFORGE_TRUEHD_DOWNMIX_NONE,
            Downmix::Standard => sys::iclforge_truehd_downmix_ICLFORGE_TRUEHD_DOWNMIX_STANDARD,
        }
    }
}

/// Mirrors `iclforge_truehd_stream_kind_t`: the stream to write.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum StreamKind {
    #[default]
    TrueHd,
    /// The format of DVD-Audio: 1 to 6 channels, with no downmix, stereo mode, channel meaning or
    /// objects. It has no end-of-stream marker, so the zeros that fill its last unit stay in the
    /// decoded samples.
    Mlp,
}

impl StreamKind {
    fn to_raw(self) -> sys::iclforge_truehd_stream_kind_t {
        match self {
            StreamKind::TrueHd => sys::iclforge_truehd_stream_kind_ICLFORGE_TRUEHD_STREAM_TRUEHD,
            StreamKind::Mlp => sys::iclforge_truehd_stream_kind_ICLFORGE_TRUEHD_STREAM_MLP,
        }
    }
}

/// Mirrors `iclforge_truehd_object_layout_t`: how the object channels relate to the 7.1 bed.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum ObjectLayout {
    /// [`Encoder::encode`] takes the bed and the objects: 8 + object channels values a frame.
    #[default]
    Independent,
    /// [`Encoder::encode`] takes the objects alone, 9 to 16 of them, and the encoder makes the bed.
    BedMatrices,
}

impl ObjectLayout {
    fn to_raw(self) -> sys::iclforge_truehd_object_layout_t {
        match self {
            ObjectLayout::Independent => {
                sys::iclforge_truehd_object_layout_ICLFORGE_TRUEHD_OBJECTS_INDEPENDENT
            }
            ObjectLayout::BedMatrices => {
                sys::iclforge_truehd_object_layout_ICLFORGE_TRUEHD_OBJECTS_BED_MATRICES
            }
        }
    }
}

/// Mirrors `iclforge_truehd_atmos_config_t`: the object channels of a TrueHD Atmos stream.
/// Experimental: the open-source `truehdd` decoder reads the objects of a stream written here, but
/// a licensed decoder can refuse them.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct AtmosConfig {
    /// 1 to 16, the LFE included.
    pub channels: usize,
    /// The first object channel is the LFE, which has no position.
    pub lfe: bool,
    pub layout: ObjectLayout,
    /// 0 to 31, of the object presentation.
    pub dialogue_norm: i32,
    /// 0 to 63.
    pub mix_level: i32,
    /// Write the placements of [`Encoder::place_objects`] into the stream.
    pub emit_object_metadata: bool,
    /// 0: the objects are lossless. 1 to 16: they give up low bits, at most this many, where the
    /// stream does not fit its rate. The bed stays lossless.
    pub max_shape_bits: i32,
}

impl AtmosConfig {
    fn to_raw(self) -> sys::iclforge_truehd_atmos_config_t {
        sys::iclforge_truehd_atmos_config_t {
            channels: i32::try_from(self.channels).unwrap_or(i32::MAX),
            lfe: self.lfe as i32,
            layout: self.layout.to_raw(),
            dialogue_norm: self.dialogue_norm,
            mix_level: self.mix_level,
            emit_object_metadata: self.emit_object_metadata as i32,
            max_shape_bits: self.max_shape_bits,
            reserved: [0; sys::ICLFORGE_CONFIG_RESERVED_WORDS as usize],
        }
    }
}

impl Default for AtmosConfig {
    fn default() -> Self {
        let mut raw = unsafe { std::mem::zeroed() };
        // SAFETY: iclforge_truehd_atmos_config_init() overwrites every field of `raw`.
        unsafe { sys::iclforge_truehd_atmos_config_init(&mut raw) };
        let raw: sys::iclforge_truehd_atmos_config_t = raw;
        AtmosConfig {
            channels: raw.channels as usize,
            lfe: raw.lfe != 0,
            layout: if raw.layout == ObjectLayout::BedMatrices.to_raw() {
                ObjectLayout::BedMatrices
            } else {
                ObjectLayout::Independent
            },
            dialogue_norm: raw.dialogue_norm,
            mix_level: raw.mix_level,
            emit_object_metadata: raw.emit_object_metadata != 0,
            max_shape_bits: raw.max_shape_bits,
        }
    }
}

/// Mirrors `iclforge_truehd_encoder_config_t`. [`EncoderConfig::default`] calls the raw
/// `iclforge_truehd_encoder_config_init()`, as the other configs of this crate do.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct EncoderConfig {
    pub kind: StreamKind,
    /// 44100, 48000, 88200, 96000, 176400 or 192000.
    pub sample_rate: u32,
    /// 1 to 8 (1 to 6 for MLP), without the object channels.
    pub channels: usize,
    /// The width of the PCM given to [`Encoder::encode`]: 16, 20 or 24. A sample is a signed integer
    /// of this many bits, not left-justified.
    pub bits: i32,
    /// The 13-bit channel assignment (TH spec section 13.1) naming the speakers in the order of the
    /// PCM's channels; 0 picks [`default_channel_assignment`].
    pub channel_assignment: u32,
    /// Access units between restart headers: 1, or at least 8.
    pub restart_interval_units: i32,
    /// Access units between major syncs: 0 puts one at every restart header, or a multiple of
    /// `restart_interval_units`.
    pub major_sync_interval_units: i32,
    /// The rate the stream is declared not to exceed (18 000 000 is Blu-ray's).
    pub peak_data_rate_bps: u32,
    /// `false`: a stream that cannot be sent within the peak rate and 75 ms is
    /// [`EncodeErrorKind::RateExceeded`]. `true`: it is written, and counted in
    /// [`EncoderStats::rate_violations`].
    pub allow_rate_violations: bool,
    /// The bitrate the stream is held to over any 75 ms; 0 is the peak rate.
    pub target_bitrate_bps: u32,
    pub downmix: Downmix,
    /// The gains the standard downmix folds in, linear (0.7071 is -3 dB): C into L and R.
    pub downmix_centre: f64,
    /// Ls into L and Rs into R.
    pub downmix_surround: f64,
    /// The LFE into L and R.
    pub downmix_lfe: f64,
    /// The rear pair into Ls and Rs.
    pub downmix_rear_to_surround: f64,
    /// The 2 channel mode the stream declares: 0 stereo, 1 Lt/Rt matrix encoded, 2 headphone.
    pub stereo_mode: u32,
    /// Written into every major sync of a TrueHD stream.
    pub channel_meaning: ChannelMeaning,
    /// The object channels of a TrueHD Atmos stream. With them, `channels` is 8 (L R C LFE Ls Rs
    /// Lrs Rrs) and the rate is 48, 96 or 192 kHz.
    pub atmos: Option<AtmosConfig>,
    /// The largest FIR prediction order tried, 0 (prediction off) to 8.
    pub max_fir_order: i32,
    /// Decorrelate channel pairs with a primitive matrix where that makes the stream smaller.
    pub matrix_search: bool,
    /// Decode every access unit as it is written and compare it with the input
    /// ([`EncodeErrorKind::VerifyFailed`]). Costs about as much again as the encode.
    pub verify: bool,
}

impl EncoderConfig {
    /// Calls `body` with the raw configuration, which points at the raw object configuration and is
    /// therefore good only inside the call.
    fn with_raw<T>(self, body: impl FnOnce(&sys::iclforge_truehd_encoder_config_t) -> T) -> T {
        let atmos = self.atmos.map(AtmosConfig::to_raw);
        body(&sys::iclforge_truehd_encoder_config_t {
            kind: self.kind.to_raw(),
            sample_rate: self.sample_rate,
            // A count past i32 is past the encoder's limit too, which it refuses.
            channels: i32::try_from(self.channels).unwrap_or(i32::MAX),
            bits: self.bits,
            channel_assignment: self.channel_assignment,
            restart_interval_units: self.restart_interval_units,
            major_sync_interval_units: self.major_sync_interval_units,
            peak_data_rate_bps: self.peak_data_rate_bps,
            allow_rate_violations: self.allow_rate_violations as i32,
            target_bitrate_bps: self.target_bitrate_bps,
            downmix: self.downmix.to_raw(),
            downmix_centre: self.downmix_centre,
            downmix_surround: self.downmix_surround,
            downmix_lfe: self.downmix_lfe,
            downmix_rear_to_surround: self.downmix_rear_to_surround,
            stereo_mode: self.stereo_mode,
            channel_meaning: self.channel_meaning.to_raw(),
            atmos: atmos.as_ref().map_or(ptr::null(), ptr::from_ref),
            max_fir_order: self.max_fir_order,
            matrix_search: self.matrix_search as i32,
            verify: self.verify as i32,
            reserved: [0; sys::ICLFORGE_CONFIG_RESERVED_WORDS as usize],
        })
    }
}

impl Default for EncoderConfig {
    fn default() -> Self {
        let mut raw = unsafe { std::mem::zeroed() };
        // SAFETY: iclforge_truehd_encoder_config_init() overwrites every field of `raw`.
        unsafe { sys::iclforge_truehd_encoder_config_init(&mut raw) };
        let raw: sys::iclforge_truehd_encoder_config_t = raw;
        EncoderConfig {
            kind: if raw.kind == StreamKind::Mlp.to_raw() {
                StreamKind::Mlp
            } else {
                StreamKind::TrueHd
            },
            sample_rate: raw.sample_rate,
            channels: raw.channels as usize,
            bits: raw.bits,
            channel_assignment: raw.channel_assignment,
            restart_interval_units: raw.restart_interval_units,
            major_sync_interval_units: raw.major_sync_interval_units,
            peak_data_rate_bps: raw.peak_data_rate_bps,
            allow_rate_violations: raw.allow_rate_violations != 0,
            target_bitrate_bps: raw.target_bitrate_bps,
            downmix: if raw.downmix == Downmix::Standard.to_raw() {
                Downmix::Standard
            } else {
                Downmix::None
            },
            downmix_centre: raw.downmix_centre,
            downmix_surround: raw.downmix_surround,
            downmix_lfe: raw.downmix_lfe,
            downmix_rear_to_surround: raw.downmix_rear_to_surround,
            stereo_mode: raw.stereo_mode,
            channel_meaning: ChannelMeaning::from_raw(&raw.channel_meaning),
            atmos: None,
            max_fir_order: raw.max_fir_order,
            matrix_search: raw.matrix_search != 0,
            verify: raw.verify != 0,
        }
    }
}

/// The channel assignment [`EncoderConfig::channel_assignment`] 0 picks for a channel count; 0 for a
/// count with none.
pub fn default_channel_assignment(channels: usize) -> u32 {
    i32::try_from(channels).map_or(0, |channels| unsafe {
        sys::iclforge_truehd_default_channel_assignment(channels)
    })
}

/// One access unit, whole, as it goes into a file.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EncodedUnit {
    pub data: Vec<u8>,
    /// Samples a channel, the padding included.
    pub samples: usize,
    /// Zero samples the last unit was filled up with.
    pub padding_samples: usize,
    pub has_major_sync: bool,
}

/// What an [`Encoder`] has written so far (`iclforge_truehd_encoder_stats_t`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct EncoderStats {
    pub access_units: u64,
    pub restart_intervals: u64,
    /// Per channel.
    pub input_samples: u64,
    pub bytes: u64,
    pub rate_violations: u64,
    pub max_unit_bytes: u32,
    /// The largest rate any unit would need to arrive at over its own duration.
    pub max_unit_rate_bps: u64,
    pub matrices_used: u64,
    /// Intervals whose downmix gains were lowered to fit 24 bits.
    pub downmix_reduced_intervals: u64,
    pub verified_units: u64,
    /// The least time to spare of any unit at the declared peak rate.
    pub min_headroom_us: i64,
}

/// What an [`Encoder`] did to the objects (`iclforge_truehd_atmos_stats_t`); all zero without them.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct AtmosStats {
    /// [`ObjectLayout::BedMatrices`]: intervals whose mix into the bed was lowered to fit.
    pub mix_reduced_intervals: u64,
    /// Intervals whose objects gave up bits ([`AtmosConfig::max_shape_bits`]).
    pub shaped_intervals: u64,
    /// The most bits any of them gave up.
    pub shaped_bits: u32,
}

/// A TrueHD encoder (`iclforge_truehd_encoder_t`). It holds one restart interval of input before it
/// writes it, so most calls to [`Encoder::encode`] give no unit. Used by one thread at a time.
pub struct Encoder {
    raw: ptr::NonNull<sys::iclforge_truehd_encoder_t>,
    channels: usize,
}

// SAFETY: one thread at a time (the C handle has no thread affinity), and `&mut self` for every
// call that changes it.
unsafe impl Send for Encoder {}

impl Encoder {
    /// Fails with [`EncodeErrorKind::InvalidConfig`] or [`EncodeErrorKind::Unsupported`] for a
    /// configuration the encoder does not write; [`Encoder::refusal_reason`] says why.
    pub fn new(config: &EncoderConfig) -> Result<Self, Error> {
        let mut out: *mut sys::iclforge_truehd_encoder_t = ptr::null_mut();
        // SAFETY: `raw_config` is fully initialised; `out` is a valid out-parameter.
        let status = config.with_raw(|raw_config| unsafe {
            sys::iclforge_truehd_encoder_create(raw_config, &mut out)
        });
        Error::check(status)?;
        let raw = ptr::NonNull::new(out)
            .expect("iclforge_truehd_encoder_create returned OK with a null encoder");
        // SAFETY: `raw` is the encoder just made.
        let channels =
            unsafe { sys::iclforge_truehd_encoder_input_channels(raw.as_ptr()) as usize };
        Ok(Encoder { raw, channels })
    }

    /// Why [`Encoder::new`] refuses `config`; empty where it does not.
    pub fn refusal_reason(config: &EncoderConfig) -> String {
        // SAFETY: `raw_config` is fully initialised; the result is a static NUL-terminated string.
        config.with_raw(|raw_config| unsafe {
            CStr::from_ptr(sys::iclforge_truehd_encoder_refusal_reason(raw_config))
                .to_string_lossy()
                .into_owned()
        })
    }

    /// Takes interleaved PCM, whole frames of [`input_channels`](Self::input_channels) values, and returns the
    /// access units it completes. A sample outside the range of [`EncoderConfig::bits`] is
    /// [`EncodeErrorKind::BadInput`] and leaves the encoder as it was; after any other error, make
    /// another encoder.
    pub fn encode(&mut self, pcm: &[i32]) -> Result<Vec<EncodedUnit>, Error> {
        if !pcm.len().is_multiple_of(self.channels) {
            return Err(Error::InvalidArgument);
        }
        let mut out: *mut sys::iclforge_truehd_encoded_t = ptr::null_mut();
        // SAFETY: `pcm` holds the frames times `channels` values; `out` is a valid out-parameter.
        let status = unsafe {
            sys::iclforge_truehd_encoder_encode(
                self.raw.as_ptr(),
                pcm.as_ptr(),
                pcm.len() / self.channels,
                &mut out,
            )
        };
        Error::check(status)?;
        Ok(Self::take(out))
    }

    /// Codes what is held, the last unit padded with zero samples. Input after this starts a new
    /// stream.
    pub fn flush(&mut self) -> Result<Vec<EncodedUnit>, Error> {
        let mut out: *mut sys::iclforge_truehd_encoded_t = ptr::null_mut();
        // SAFETY: `out` is a valid out-parameter.
        let status = unsafe { sys::iclforge_truehd_encoder_flush(self.raw.as_ptr(), &mut out) };
        Error::check(status)?;
        Ok(Self::take(out))
    }

    /// The sentence that goes with the status of the most recent encode or flush: empty when it
    /// succeeded or none has been made.
    pub fn last_error_detail(&self) -> String {
        // SAFETY: a static NUL-terminated string.
        unsafe {
            CStr::from_ptr(sys::iclforge_truehd_encoder_last_error_detail(
                self.raw.as_ptr(),
            ))
            .to_string_lossy()
            .into_owned()
        }
    }

    /// 40, 80 or 160 by the sample rate.
    pub fn samples_per_access_unit(&self) -> usize {
        unsafe { sys::iclforge_truehd_encoder_samples_per_access_unit(self.raw.as_ptr()) as usize }
    }

    pub fn substreams(&self) -> usize {
        unsafe { sys::iclforge_truehd_encoder_substreams(self.raw.as_ptr()) as usize }
    }

    pub fn stats(&self) -> EncoderStats {
        let mut raw = unsafe { std::mem::zeroed() };
        // SAFETY: `raw` is a valid out-parameter.
        unsafe { sys::iclforge_truehd_encoder_stats(self.raw.as_ptr(), &mut raw) };
        let raw: sys::iclforge_truehd_encoder_stats_t = raw;
        EncoderStats {
            access_units: raw.access_units,
            restart_intervals: raw.restart_intervals,
            input_samples: raw.input_samples,
            bytes: raw.bytes,
            rate_violations: raw.rate_violations,
            max_unit_bytes: raw.max_unit_bytes,
            max_unit_rate_bps: raw.max_unit_rate_bps,
            matrices_used: raw.matrices_used,
            downmix_reduced_intervals: raw.downmix_reduced_intervals,
            verified_units: raw.verified_units,
            min_headroom_us: raw.min_headroom_us,
        }
    }

    pub fn atmos_stats(&self) -> AtmosStats {
        let mut raw = unsafe { std::mem::zeroed() };
        // SAFETY: `raw` is a valid out-parameter.
        unsafe { sys::iclforge_truehd_encoder_atmos_stats(self.raw.as_ptr(), &mut raw) };
        let raw: sys::iclforge_truehd_atmos_stats_t = raw;
        AtmosStats {
            mix_reduced_intervals: raw.mix_reduced_intervals,
            shaped_intervals: raw.shaped_intervals,
            shaped_bits: raw.shaped_bits as u32,
        }
    }

    /// The values in one frame of the PCM [`encode`](Self::encode) takes:
    /// [`EncoderConfig::channels`], and for Atmos the object channels after them, or the object
    /// channels alone with [`ObjectLayout::BedMatrices`].
    pub fn input_channels(&self) -> usize {
        self.channels
    }

    /// Where the dynamic objects are from the next sample given to [`encode`](Self::encode) on, one
    /// placement for each object channel that is not the LFE. The stream has a step every 1536
    /// samples; each takes the last placements given at or before its first sample, and the objects
    /// move to them over those 1536 samples. Before the first call every object is where
    /// [`ObjectPlacement::default`] puts it.
    ///
    /// [`Error::InvalidArgument`] for an encoder that writes no object metadata, another count, a
    /// value that is not finite, a negative gain, or a non-zero `lfe_send` (the LFE of a TrueHD
    /// stream is a channel of its own).
    pub fn place_objects(&mut self, placements: &[ObjectPlacement]) -> Result<(), Error> {
        let raw: Vec<_> = placements.iter().map(|p| p.to_raw()).collect();
        // SAFETY: `raw` is valid for its length.
        let status = unsafe {
            sys::iclforge_truehd_encoder_place_objects(self.raw.as_ptr(), raw.as_ptr(), raw.len())
        };
        Error::check(status)
    }

    /// The units of a C list, copied out of it, and the list destroyed. NULL is none.
    fn take(list: *mut sys::iclforge_truehd_encoded_t) -> Vec<EncodedUnit> {
        if list.is_null() {
            return Vec::new();
        }
        // SAFETY: `list` is a list this function now owns; each unit's bytes are copied before it
        // is destroyed.
        unsafe {
            let units = (0..sys::iclforge_truehd_encoded_count(list))
                .map(|index| EncodedUnit {
                    data: slice::from_raw_parts(
                        sys::iclforge_truehd_encoded_data(list, index),
                        sys::iclforge_truehd_encoded_size(list, index),
                    )
                    .to_vec(),
                    samples: sys::iclforge_truehd_encoded_samples(list, index) as usize,
                    padding_samples: sys::iclforge_truehd_encoded_padding_samples(list, index)
                        as usize,
                    has_major_sync: sys::iclforge_truehd_encoded_has_major_sync(list, index) != 0,
                })
                .collect();
            sys::iclforge_truehd_encoded_destroy(list);
            units
        }
    }
}

impl Drop for Encoder {
    fn drop(&mut self) {
        // SAFETY: `self.raw` is owned exclusively by this handle.
        unsafe { sys::iclforge_truehd_encoder_destroy(self.raw.as_ptr()) };
    }
}

// --- metadata edits --------------------------------------------------------------------------

/// The fields of a stream's [`ChannelMeaning`] to change; `None` leaves one as the stream has it.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct ChannelMeaningEdit {
    /// -32 to 31.
    pub heavy_drc_start_up_gain: Option<i32>,
    /// -64 to 63.
    pub drc_start_up_gain: Option<i32>,
    pub twoch_control_enabled: Option<bool>,
    pub sixch_control_enabled: Option<bool>,
    pub eightch_control_enabled: Option<bool>,
    /// 0 to 63.
    pub twoch_dialogue_norm: Option<i32>,
    /// 0 to 63.
    pub twoch_mix_level: Option<i32>,
    /// 0 to 31.
    pub sixch_dialogue_norm: Option<i32>,
    /// 0 to 63.
    pub sixch_mix_level: Option<i32>,
    /// 0 to 31.
    pub sixch_source_format: Option<i32>,
    /// 0 to 31.
    pub eightch_dialogue_norm: Option<i32>,
    /// 0 to 63.
    pub eightch_mix_level: Option<i32>,
    /// 0 to 63.
    pub eightch_source_format: Option<i32>,
}

impl ChannelMeaningEdit {
    /// The bits of `iclforge_truehd_meaning_field_t` for the fields that are set, and their values.
    // bindgen makes a C enum u32 on Unix and i32 on MSVC.
    #[allow(clippy::unnecessary_cast)]
    fn to_raw(self) -> (u32, sys::iclforge_truehd_channel_meaning_t) {
        use sys::*;
        let mut fields = 0;
        let mut values = ChannelMeaning::default().to_raw();
        if let Some(value) = self.heavy_drc_start_up_gain {
            fields |= iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_HEAVY_DRC_START_UP_GAIN
                as u32;
            values.heavy_drc_start_up_gain = value;
        }
        if let Some(value) = self.drc_start_up_gain {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_DRC_START_UP_GAIN as u32;
            values.drc_start_up_gain = value;
        }
        if let Some(value) = self.twoch_control_enabled {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_TWOCH_CONTROL_ENABLED as u32;
            values.twoch_control_enabled = value as i32;
        }
        if let Some(value) = self.sixch_control_enabled {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_SIXCH_CONTROL_ENABLED as u32;
            values.sixch_control_enabled = value as i32;
        }
        if let Some(value) = self.eightch_control_enabled {
            fields |= iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_EIGHTCH_CONTROL_ENABLED
                as u32;
            values.eightch_control_enabled = value as i32;
        }
        if let Some(value) = self.twoch_dialogue_norm {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_TWOCH_DIALOGUE_NORM as u32;
            values.twoch_dialogue_norm = value;
        }
        if let Some(value) = self.twoch_mix_level {
            fields |= iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_TWOCH_MIX_LEVEL as u32;
            values.twoch_mix_level = value;
        }
        if let Some(value) = self.sixch_dialogue_norm {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_SIXCH_DIALOGUE_NORM as u32;
            values.sixch_dialogue_norm = value;
        }
        if let Some(value) = self.sixch_mix_level {
            fields |= iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_SIXCH_MIX_LEVEL as u32;
            values.sixch_mix_level = value;
        }
        if let Some(value) = self.sixch_source_format {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_SIXCH_SOURCE_FORMAT as u32;
            values.sixch_source_format = value;
        }
        if let Some(value) = self.eightch_dialogue_norm {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_EIGHTCH_DIALOGUE_NORM as u32;
            values.eightch_dialogue_norm = value;
        }
        if let Some(value) = self.eightch_mix_level {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_EIGHTCH_MIX_LEVEL as u32;
            values.eightch_mix_level = value;
        }
        if let Some(value) = self.eightch_source_format {
            fields |=
                iclforge_truehd_meaning_field_ICLFORGE_TRUEHD_MEANING_EIGHTCH_SOURCE_FORMAT as u32;
            values.eightch_source_format = value;
        }
        (fields, values)
    }

    /// A sentence that names the first field whose value it cannot hold, or `None` when all fit.
    pub fn problem(&self) -> Option<String> {
        let (fields, values) = self.to_raw();
        // SAFETY: `values` is fully initialised; the result is a static NUL-terminated string.
        let sentence = unsafe {
            CStr::from_ptr(sys::iclforge_truehd_channel_meaning_problem(
                fields, &values,
            ))
        };
        (!sentence.is_empty()).then(|| sentence.to_string_lossy().into_owned())
    }
}

/// What [`edit_channel_meaning`] did (`iclforge_truehd_edit_summary_t`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct EditSummary {
    /// Access units read.
    pub units: usize,
    /// ... that carry a major sync, each rewritten.
    pub major_syncs: usize,
    /// Major syncs whose bytes the edit changed.
    pub changed: usize,
    /// The different channel meanings the stream had.
    pub distinct_before: usize,
    /// Bytes that did not read as an access unit, left as they are.
    pub skipped_bytes: usize,
    /// Of the first major sync.
    pub before: ChannelMeaning,
    pub after: ChannelMeaning,
}

/// Changes the channel meaning of a finished TrueHD stream in place, in every major sync. No other
/// byte changes than those and their CRCs, so a decoder gives the same samples.
///
/// Nothing is changed on an error: [`ErrorKind::BadParameter`] for a value its field cannot hold
/// ([`ChannelMeaningEdit::problem`] names it), [`ErrorKind::BadSync`] for data with no TrueHD
/// stream, and [`ErrorKind::Unsupported`] for MLP, which has no such fields.
pub fn edit_channel_meaning(
    stream: &mut [u8],
    edit: &ChannelMeaningEdit,
) -> Result<EditSummary, Error> {
    let (fields, values) = edit.to_raw();
    let mut raw = unsafe { std::mem::zeroed() };
    // SAFETY: `stream` is valid for reads and writes of its length; `raw` is a valid out-parameter.
    let status = unsafe {
        sys::iclforge_truehd_edit_channel_meaning(
            stream.as_mut_ptr(),
            stream.len(),
            fields,
            &values,
            &mut raw,
        )
    };
    Error::check(status)?;
    let raw: sys::iclforge_truehd_edit_summary_t = raw;
    Ok(EditSummary {
        units: raw.units,
        major_syncs: raw.major_syncs,
        changed: raw.changed,
        distinct_before: raw.distinct_before,
        skipped_bytes: raw.skipped_bytes,
        before: ChannelMeaning::from_raw(&raw.before),
        after: ChannelMeaning::from_raw(&raw.after),
    })
}
