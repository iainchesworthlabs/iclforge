//! Containers: writing and reading Matroska, MP4, fragmented MP4 and MPEG-2 transport stream files
//! with one audio track of coded frames (`iclforge::containers` via `iclforge_mux`,
//! `iclforge_demux` and their piecewise forms).
//!
//! A frame is one access unit and is not read or changed: AC-3 and E-AC-3 units come from
//! [`crate::stream::scan`] or the encoders, AC-4 in an MP4 is the raw frame and in a transport stream
//! the sync frame, and TrueHD units come from [`crate::truehd::scan`] or its encoder.
//!
//! [`mux`] and [`demux`] take a whole file. [`Muxer`] and [`Demuxer`] take it in pieces.

use iclforge_sys as sys;
use std::ffi::{CStr, CString};
use std::fmt;
use std::marker::PhantomData;
use std::ptr;
use std::slice;

use crate::bytes::Bytes;
use crate::error::Error;
use crate::stream::ScannedStream;

c_enum! {
    /// The file formats.
    Container: iclforge_container_t {
        Matroska = iclforge_container_ICLFORGE_CONTAINER_MATROSKA,
        /// A whole file, with its sample table. [`Muxer`] cannot write it.
        Mp4 = iclforge_container_ICLFORGE_CONTAINER_MP4,
        /// An initialization segment and media segments (CMAF). A reader takes both forms as either.
        FragmentedMp4 = iclforge_container_ICLFORGE_CONTAINER_FRAGMENTED_MP4,
        MpegTs = iclforge_container_ICLFORGE_CONTAINER_MPEGTS,
        /// Blu-ray's 192-byte packets. A reader finds the packet size and takes both forms as either.
        M2ts = iclforge_container_ICLFORGE_CONTAINER_M2TS,
    }
}

c_enum! {
    /// What a track holds.
    Codec: iclforge_container_codec_t {
        Ac3 = iclforge_container_codec_ICLFORGE_CONTAINER_CODEC_AC3,
        Eac3 = iclforge_container_codec_ICLFORGE_CONTAINER_CODEC_EAC3,
        /// Not in Matroska, which has no identifier for AC-4.
        Ac4 = iclforge_container_codec_ICLFORGE_CONTAINER_CODEC_AC4,
        TrueHd = iclforge_container_codec_ICLFORGE_CONTAINER_CODEC_TRUEHD,
        /// Matroska only.
        Mlp = iclforge_container_codec_ICLFORGE_CONTAINER_CODEC_MLP,
        /// Matroska only, with [`Track::codec_id`].
        Other = iclforge_container_codec_ICLFORGE_CONTAINER_CODEC_OTHER,
    }
}

c_enum! {
    /// Which registry a transport stream names its codec by.
    TsProfile: iclforge_ts_profile_t {
        /// AC-3, E-AC-3 and AC-4.
        Dvb = iclforge_ts_profile_ICLFORGE_TS_PROFILE_DVB,
        /// AC-3 and E-AC-3.
        Atsc = iclforge_ts_profile_ICLFORGE_TS_PROFILE_ATSC,
        /// AC-3, E-AC-3 and TrueHD.
        Bluray = iclforge_ts_profile_ICLFORGE_TS_PROFILE_BLURAY,
    }
}

c_enum! {
    /// What a track that was not read holds.
    TrackKind: iclforge_container_track_kind_t {
        Audio = iclforge_container_track_kind_ICLFORGE_CONTAINER_TRACK_AUDIO,
        Video = iclforge_container_track_kind_ICLFORGE_CONTAINER_TRACK_VIDEO,
        Text = iclforge_container_track_kind_ICLFORGE_CONTAINER_TRACK_TEXT,
        Other = iclforge_container_track_kind_ICLFORGE_CONTAINER_TRACK_OTHER,
    }
}

c_enum! {
    /// Why a file was not written (`ICLFORGE_ERROR_MUX_*`). [`Error::Mux`] carries it.
    MuxErrorKind: iclforge_status_t {
        NoFrames = iclforge_status_ICLFORGE_ERROR_MUX_NO_FRAMES,
        /// Or a codec that the container cannot carry.
        InvalidTrack = iclforge_status_ICLFORGE_ERROR_MUX_INVALID_TRACK,
        InvalidOptions = iclforge_status_ICLFORGE_ERROR_MUX_INVALID_OPTIONS,
        FrameTooLarge = iclforge_status_ICLFORGE_ERROR_MUX_FRAME_TOO_LARGE,
        FileTooLarge = iclforge_status_ICLFORGE_ERROR_MUX_FILE_TOO_LARGE,
        /// [`Muxer::push_core`] on another stream than TrueHD in [`Container::M2ts`].
        NoCore = iclforge_status_ICLFORGE_ERROR_MUX_NO_CORE,
    }
}

c_enum! {
    /// Why a file was not read (`ICLFORGE_ERROR_DEMUX_*`). [`Error::Demux`] carries it.
    DemuxErrorKind: iclforge_status_t {
        /// Not a file of this container.
        WrongFormat = iclforge_status_ICLFORGE_ERROR_DEMUX_WRONG_FORMAT,
        /// The file ends before its audio track.
        Truncated = iclforge_status_ICLFORGE_ERROR_DEMUX_TRUNCATED,
        Malformed = iclforge_status_ICLFORGE_ERROR_DEMUX_MALFORMED,
        /// No audio track that can be read.
        NoAudio = iclforge_status_ICLFORGE_ERROR_DEMUX_NO_AUDIO,
        LimitExceeded = iclforge_status_ICLFORGE_ERROR_DEMUX_LIMIT_EXCEEDED,
        /// [`Demuxer`] only: [`demux`] reads such an MP4.
        IndexAtEnd = iclforge_status_ICLFORGE_ERROR_DEMUX_INDEX_AT_END,
        /// The track is encrypted, and no key was given.
        Encrypted = iclforge_status_ICLFORGE_ERROR_DEMUX_ENCRYPTED,
        /// There is no key for its key ID.
        MissingKey = iclforge_status_ICLFORGE_ERROR_DEMUX_MISSING_KEY,
        WrongKey = iclforge_status_ICLFORGE_ERROR_DEMUX_WRONG_KEY,
        UnsupportedEncryption = iclforge_status_ICLFORGE_ERROR_DEMUX_UNSUPPORTED_ENCRYPTION,
        UnsupportedCompression = iclforge_status_ICLFORGE_ERROR_DEMUX_UNSUPPORTED_COMPRESSION,
        /// [`DemuxOptions::keys`] is not a key file.
        BadKeys = iclforge_status_ICLFORGE_ERROR_DEMUX_BAD_KEYS,
    }
}

/// The track to write (`iclforge_container_track_t`). The default is E-AC-3 at 48 kHz, 2 channels and
/// 1536 samples a frame.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Track {
    pub codec: Codec,
    /// Matroska only: the CodecID to write in place of the codec's own, which [`Codec::Other`]
    /// needs.
    pub codec_id: Option<String>,
    pub sample_rate: u32,
    pub channels: u32,
    pub samples_per_frame: u32,
    /// MP4 only: the units of a second that `samples_per_frame` counts in. 0 is the sample rate.
    pub timescale: u32,
    /// Matroska only; 0 writes none.
    pub bit_depth: u32,
    /// ISO 639-2. Not written to a transport stream.
    pub language: String,
    /// MP4 only, and needed there: the payload of the codec's configuration box
    /// ([`codec_config`], [`truehd_codec_config`]).
    pub codec_config: Vec<u8>,
}

impl Default for Track {
    fn default() -> Self {
        // SAFETY: zero is a valid value of every field, and the C call sets the ones it defines.
        let mut raw: sys::iclforge_container_track_t = unsafe { std::mem::zeroed() };
        unsafe { sys::iclforge_container_track_init(&mut raw) };
        Track {
            codec: Codec::from_raw(raw.codec).unwrap_or(Codec::Eac3),
            codec_id: None,
            sample_rate: raw.sample_rate,
            channels: raw.channels as u32,
            samples_per_frame: raw.samples_per_frame,
            timescale: raw.timescale,
            bit_depth: raw.bit_depth,
            language: "und".to_owned(),
            codec_config: Vec::new(),
        }
    }
}

/// An independent substream 1 to 3 beside the main programme.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct TsSubstreamService {
    pub present: bool,
    pub bsmod: i32,
    pub bsmod_present: bool,
    pub acmod: i32,
    pub lfe: bool,
    pub dsurmod: i32,
    /// DVB only.
    pub mix_metadata: bool,
    /// ATSC only.
    pub substream_priority: i32,
}

/// What the AC-3 or E-AC-3 descriptor of a transport stream says of the service
/// (`iclforge_ts_service_t`): values of the bit stream, and what an operator decides (`full_service`
/// and those after it). The default is a complete main service in stereo.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct TsService {
    pub bsmod: i32,
    pub bsmod_present: bool,
    pub acmod: i32,
    pub lfe: bool,
    pub channels: i32,
    pub bsid: i32,
    pub dsurmod: i32,
    /// AC-3 only: the index of the bit rate in A/52 Table 5.18.
    pub bit_rate_code: i32,
    /// `fscod`.
    pub sample_rate_code: i32,
    /// E-AC-3 only.
    pub mix_metadata: bool,
    /// Bit n: independent substream n is in the stream.
    pub independent_substreams: i32,
    /// Substreams 1, 2 and 3.
    pub associated_substreams: [TsSubstreamService; 3],
    /// `None` derives it from `bsmod`.
    pub full_service: Option<bool>,
    /// 0 to 7.
    pub mainid: Option<i32>,
    /// ATSC, with a `mainid`: 1 primary, 2 other, 3 not specified.
    pub priority: i32,
    /// 0 to 255, for an associated service.
    pub asvc: Option<i32>,
}

impl TsService {
    /// The default, with the values that a scan read from an AC-3 or E-AC-3 stream.
    pub fn from_scan(stream: &ScannedStream<'_>) -> Result<Self, Error> {
        // SAFETY: zero is a valid iclforge_ts_service_t, and the C call overwrites it.
        let mut raw: sys::iclforge_ts_service_t = unsafe { std::mem::zeroed() };
        // SAFETY: the handle is valid for the borrow; `raw` is a valid out-parameter.
        let status = unsafe { sys::iclforge_ts_service_from_scan(stream.as_raw(), &mut raw) };
        Error::check(status)?;
        Ok(Self::from_raw(&raw))
    }

    fn to_raw(self) -> sys::iclforge_ts_service_t {
        sys::iclforge_ts_service_t {
            bsmod: self.bsmod,
            bsmod_present: self.bsmod_present as i32,
            acmod: self.acmod,
            lfe: self.lfe as i32,
            channels: self.channels,
            bsid: self.bsid,
            dsurmod: self.dsurmod,
            bit_rate_code: self.bit_rate_code,
            sample_rate_code: self.sample_rate_code,
            mix_metadata: self.mix_metadata as i32,
            independent_substreams: self.independent_substreams,
            associated_substreams: self.associated_substreams.map(|service| {
                sys::iclforge_ts_substream_service_t {
                    present: service.present as i32,
                    bsmod: service.bsmod,
                    bsmod_present: service.bsmod_present as i32,
                    acmod: service.acmod,
                    lfe: service.lfe as i32,
                    dsurmod: service.dsurmod,
                    mix_metadata: service.mix_metadata as i32,
                    substream_priority: service.substream_priority,
                }
            }),
            full_service: self.full_service.map_or(-1, i32::from),
            mainid: self.mainid.unwrap_or(-1),
            priority: self.priority,
            asvc: self.asvc.unwrap_or(-1),
        }
    }

    fn from_raw(raw: &sys::iclforge_ts_service_t) -> Self {
        TsService {
            bsmod: raw.bsmod,
            bsmod_present: raw.bsmod_present != 0,
            acmod: raw.acmod,
            lfe: raw.lfe != 0,
            channels: raw.channels,
            bsid: raw.bsid,
            dsurmod: raw.dsurmod,
            bit_rate_code: raw.bit_rate_code,
            sample_rate_code: raw.sample_rate_code,
            mix_metadata: raw.mix_metadata != 0,
            independent_substreams: raw.independent_substreams,
            associated_substreams: raw.associated_substreams.map(|service| TsSubstreamService {
                present: service.present != 0,
                bsmod: service.bsmod,
                bsmod_present: service.bsmod_present != 0,
                acmod: service.acmod,
                lfe: service.lfe != 0,
                dsurmod: service.dsurmod,
                mix_metadata: service.mix_metadata != 0,
                substream_priority: service.substream_priority,
            }),
            full_service: (raw.full_service >= 0).then_some(raw.full_service != 0),
            mainid: (raw.mainid >= 0).then_some(raw.mainid),
            priority: raw.priority,
            asvc: (raw.asvc >= 0).then_some(raw.asvc),
        }
    }
}

impl Default for TsService {
    fn default() -> Self {
        // SAFETY: zero is a valid value of every field, and the C call overwrites them.
        let mut raw: sys::iclforge_ts_service_t = unsafe { std::mem::zeroed() };
        unsafe { sys::iclforge_ts_service_init(&mut raw) };
        Self::from_raw(&raw)
    }
}

/// An edit list for a whole MP4, in the units of the track's timescale. It leaves out an encoder's
/// delay and padding.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct MuxEdit {
    pub start: u64,
    pub duration: u64,
}

/// The settings of a writer (`iclforge_mux_options_t`). [`MuxOptions::new`] has the defaults for one
/// container; a field that the container does not use is not read.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MuxOptions {
    /// Matroska and MP4: the program named as the writer. `None` is "iclforge".
    pub writing_app: Option<String>,
    /// Matroska: the length of a cluster in milliseconds.
    pub cluster_ms: u32,
    /// [`Container::Mp4`] only.
    pub edit: Option<MuxEdit>,
    /// Fragmented MP4: the frames in a segment. A segment starts with a keyframe, so this is the
    /// least that one holds.
    pub frames_per_fragment: u32,
    /// Fragmented MP4: the 'ceao' brand of ETSI TS 103 420, for E-AC-3 with Atmos objects.
    pub object_audio_brand: bool,
    /// Fragmented MP4: more compatible brands, of four characters each.
    pub brands: Vec<String>,
    pub ts_profile: TsProfile,
    pub ts_program_number: u16,
    pub ts_transport_stream_id: u16,
    pub ts_pmt_pid: u16,
    pub ts_audio_pid: u16,
    /// The units between two programme maps; 0 is each 100 ms.
    pub ts_psi_repeat: u32,
    pub ts_service: TsService,
}

impl MuxOptions {
    /// The defaults for `container`. [`Container::M2ts`] has the Blu-ray profile and PIDs.
    pub fn new(container: Container) -> Self {
        // SAFETY: zero is a valid value of every field, and the C call sets the ones it defines.
        let mut raw: sys::iclforge_mux_options_t = unsafe { std::mem::zeroed() };
        unsafe { sys::iclforge_mux_options_init(&mut raw, container.to_raw()) };
        MuxOptions {
            writing_app: None,
            cluster_ms: raw.cluster_ms,
            edit: None,
            frames_per_fragment: raw.frames_per_fragment,
            object_audio_brand: raw.object_audio_brand != 0,
            brands: Vec::new(),
            ts_profile: TsProfile::from_raw(raw.ts_profile).unwrap_or(TsProfile::Dvb),
            ts_program_number: raw.ts_program_number,
            ts_transport_stream_id: raw.ts_transport_stream_id,
            ts_pmt_pid: raw.ts_pmt_pid,
            ts_audio_pid: raw.ts_audio_pid,
            ts_psi_repeat: raw.ts_psi_repeat,
            ts_service: TsService::default(),
        }
    }
}

fn c_string(text: &str) -> Result<CString, Error> {
    CString::new(text).map_err(|_| Error::InvalidArgument)
}

/// Calls `body` with the raw track and options, whose pointers are good only inside the call.
fn with_raw<T>(
    track: &Track,
    options: Option<&MuxOptions>,
    body: impl FnOnce(
        &sys::iclforge_container_track_t,
        *const sys::iclforge_mux_options_t,
    ) -> Result<T, Error>,
) -> Result<T, Error> {
    let codec_id = track.codec_id.as_deref().map(c_string).transpose()?;
    let language = c_string(&track.language)?;
    let raw_track = sys::iclforge_container_track_t {
        codec: track.codec.to_raw(),
        codec_id: codec_id.as_ref().map_or(ptr::null(), |id| id.as_ptr()),
        sample_rate: track.sample_rate,
        channels: i32::try_from(track.channels).map_err(|_| Error::InvalidArgument)?,
        samples_per_frame: track.samples_per_frame,
        timescale: track.timescale,
        bit_depth: track.bit_depth,
        language: language.as_ptr(),
        codec_config: if track.codec_config.is_empty() {
            ptr::null()
        } else {
            track.codec_config.as_ptr()
        },
        codec_config_size: track.codec_config.len(),
        reserved: [0; sys::ICLFORGE_CONFIG_RESERVED_WORDS as usize],
    };
    let Some(options) = options else {
        return body(&raw_track, ptr::null());
    };
    let writing_app = options.writing_app.as_deref().map(c_string).transpose()?;
    let brands = if options.brands.is_empty() {
        None
    } else {
        Some(c_string(&options.brands.join(","))?)
    };
    let service = options.ts_service.to_raw();
    let edit = options.edit.unwrap_or_default();
    let raw_options = sys::iclforge_mux_options_t {
        writing_app: writing_app.as_ref().map_or(ptr::null(), |app| app.as_ptr()),
        cluster_ms: options.cluster_ms,
        has_edit: options.edit.is_some() as i32,
        edit_start: edit.start,
        edit_duration: edit.duration,
        frames_per_fragment: options.frames_per_fragment,
        object_audio_brand: options.object_audio_brand as i32,
        brands: brands.as_ref().map_or(ptr::null(), |list| list.as_ptr()),
        ts_profile: options.ts_profile.to_raw(),
        ts_program_number: options.ts_program_number,
        ts_transport_stream_id: options.ts_transport_stream_id,
        ts_pmt_pid: options.ts_pmt_pid,
        ts_audio_pid: options.ts_audio_pid,
        ts_psi_repeat: options.ts_psi_repeat,
        service: &service,
        reserved: [0; sys::ICLFORGE_CONFIG_RESERVED_WORDS as usize],
    };
    body(&raw_track, &raw_options)
}

/// Writes `frames` to one file. `options` of `None` is [`MuxOptions::new`].
///
/// `key_frames` says of each frame if a decoder can start there. With `None`, each TrueHD or MLP
/// unit that has a major sync is a keyframe, and each frame of another codec. That is right for AC-3
/// and E-AC-3. An AC-4 stream with frames that are not I-frames needs the list.
pub fn mux(
    container: Container,
    track: &Track,
    options: Option<&MuxOptions>,
    frames: &[&[u8]],
    key_frames: Option<&[bool]>,
) -> Result<Bytes, Error> {
    if key_frames.is_some_and(|keys| keys.len() != frames.len()) {
        return Err(Error::InvalidArgument);
    }
    let pointers: Vec<*const u8> = frames.iter().map(|frame| frame.as_ptr()).collect();
    let sizes: Vec<usize> = frames.iter().map(|frame| frame.len()).collect();
    let keys: Option<Vec<u8>> = key_frames.map(|keys| keys.iter().map(|&key| key as u8).collect());
    with_raw(track, options, |raw_track, raw_options| {
        let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
        // SAFETY: the arrays have `frames.len()` entries each and outlive the call, as do the two
        // structures; `out` is a valid out-parameter.
        let status = unsafe {
            sys::iclforge_mux(
                container.to_raw(),
                raw_track,
                raw_options,
                pointers.as_ptr(),
                sizes.as_ptr(),
                frames.len(),
                keys.as_ref().map_or(ptr::null(), |keys| keys.as_ptr()),
                &mut out,
            )
        };
        Error::check(status)?;
        // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
        Ok(unsafe { Bytes::from_raw(out) })
    })
}

/// A writer that takes the frames one at a time and holds a second of them or less
/// (`iclforge_muxer_t`). Its bytes, in order, are a playable file. [`Container::Mp4`] needs all the
/// frames for its table and is refused here: use [`Container::FragmentedMp4`].
pub struct Muxer {
    raw: ptr::NonNull<sys::iclforge_muxer_t>,
}

// SAFETY: the handle has no thread affinity, and `&mut self` prevents concurrent use.
unsafe impl Send for Muxer {}

impl Muxer {
    pub fn new(
        container: Container,
        track: &Track,
        options: Option<&MuxOptions>,
    ) -> Result<Self, Error> {
        with_raw(track, options, |raw_track, raw_options| {
            let mut out: *mut sys::iclforge_muxer_t = ptr::null_mut();
            // SAFETY: both structures outlive the call; `out` is a valid out-parameter.
            let status = unsafe {
                sys::iclforge_muxer_create(container.to_raw(), raw_track, raw_options, &mut out)
            };
            Error::check(status)?;
            let raw = ptr::NonNull::new(out)
                .expect("iclforge_muxer_create returned OK with a null muxer");
            Ok(Muxer { raw })
        })
    }

    /// The bytes to write before any others: Matroska's header, or the initialization segment of a
    /// fragmented MP4. Empty for a transport stream.
    pub fn header(&self) -> Result<Bytes, Error> {
        let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
        // SAFETY: `self.raw` is valid; `out` is a valid out-parameter.
        let status = unsafe { sys::iclforge_muxer_header(self.raw.as_ptr(), &mut out) };
        Error::check(status)?;
        // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
        Ok(unsafe { Bytes::from_raw(out) })
    }

    /// Adds a frame and returns the bytes that are now complete: a cluster, a media segment or some
    /// packets. They are often empty. `key_frame` of `None` is what [`mux`] does with no list.
    pub fn push(&mut self, frame: &[u8], key_frame: Option<bool>) -> Result<Bytes, Error> {
        let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
        // SAFETY: `frame` is valid for its length; `out` is a valid out-parameter.
        let status = unsafe {
            sys::iclforge_muxer_push(
                self.raw.as_ptr(),
                frame.as_ptr(),
                frame.len(),
                key_frame.map_or(-1, i32::from),
                &mut out,
            )
        };
        Error::check(status)?;
        // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
        Ok(unsafe { Bytes::from_raw(out) })
    }

    /// [`Container::M2ts`] with TrueHD only: a frame of the AC-3 core that a disc carries beside it,
    /// 1536 samples at 48 kHz. Push each one before the TrueHD unit that plays when it starts.
    pub fn push_core(&mut self, frame: &[u8]) -> Result<(), Error> {
        // SAFETY: `frame` is valid for its length.
        Error::check(unsafe {
            sys::iclforge_muxer_push_core(self.raw.as_ptr(), frame.as_ptr(), frame.len())
        })
    }

    /// The bytes that end the file. A second call, or a push after it, is an error.
    pub fn finish(&mut self) -> Result<Bytes, Error> {
        let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
        // SAFETY: `self.raw` is valid; `out` is a valid out-parameter.
        let status = unsafe { sys::iclforge_muxer_finish(self.raw.as_ptr(), &mut out) };
        Error::check(status)?;
        // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
        Ok(unsafe { Bytes::from_raw(out) })
    }
}

impl Drop for Muxer {
    fn drop(&mut self) {
        // SAFETY: `self.raw` is owned exclusively by this value.
        unsafe { sys::iclforge_muxer_destroy(self.raw.as_ptr()) };
    }
}

/// The configuration box payload ('dac3' or 'dec3') of a scanned stream, for
/// [`Track::codec_config`]. It has the Atmos extension when the stream has objects.
pub fn codec_config(stream: &ScannedStream<'_>) -> Result<Bytes, Error> {
    let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
    // SAFETY: the handle is valid for the borrow; `out` is a valid out-parameter.
    let status = unsafe { sys::iclforge_scanned_stream_codec_config(stream.as_raw(), &mut out) };
    Error::check(status)?;
    // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
    Ok(unsafe { Bytes::from_raw(out) })
}

/// The same for TrueHD ('dmlp'), from the first major sync in `data`. The error is that of
/// [`crate::truehd::probe`]. MLP has no MP4 form.
pub fn truehd_codec_config(data: &[u8]) -> Result<Bytes, Error> {
    let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
    // SAFETY: `data` is valid for its length; `out` is a valid out-parameter.
    let status = unsafe { sys::iclforge_truehd_codec_config(data.as_ptr(), data.len(), &mut out) };
    Error::check(status)?;
    // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
    Ok(unsafe { Bytes::from_raw(out) })
}

/// What to read (`iclforge_demux_options_t`). The default is the first audio track that can be read,
/// and no keys.
#[derive(Clone, PartialEq, Eq, Default)]
pub struct DemuxOptions {
    /// A Matroska track number, an MP4 track ID or the PID of a transport stream.
    pub track: Option<u64>,
    /// The codecs that a `track` of `None` can take. Empty is all of them. MLP goes with TrueHD.
    pub codecs: Vec<Codec>,
    /// Transport streams: the programme. `None` is the first one with a stream that can be read.
    pub program_number: Option<u16>,
    /// The keys for encrypted tracks, as the text of a key file
    /// (`docs/library/muxing-and-sinks.md`).
    pub keys: Option<String>,
}

impl fmt::Debug for DemuxOptions {
    /// Says that there are keys, and not what they are.
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("DemuxOptions")
            .field("track", &self.track)
            .field("codecs", &self.codecs)
            .field("program_number", &self.program_number)
            .field("keys", &self.keys.as_ref().map(|_| "..."))
            .finish()
    }
}

impl DemuxOptions {
    /// Its `keys` point into `self`.
    fn to_raw(&self) -> sys::iclforge_demux_options_t {
        sys::iclforge_demux_options_t {
            track: self.track.unwrap_or(0),
            codecs: self
                .codecs
                .iter()
                .fold(0, |bits, codec| bits | (1u32 << codec.to_raw())),
            program_number: self.program_number.unwrap_or(0),
            keys: self
                .keys
                .as_ref()
                .map_or(ptr::null(), |keys| keys.as_ptr().cast()),
            keys_size: self.keys.as_ref().map_or(0, |keys| keys.len()),
            reserved: [0; sys::ICLFORGE_CONFIG_RESERVED_WORDS as usize],
        }
    }
}

/// A failure to read a file, with the library's sentence about it: it names the track, the scheme
/// and the key ID for one that is encrypted.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DemuxError {
    pub error: Error,
    /// Empty when there is nothing to add to `error`.
    pub detail: String,
}

impl fmt::Display for DemuxError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        if self.detail.is_empty() {
            self.error.fmt(f)
        } else {
            f.write_str(&self.detail)
        }
    }
}

impl std::error::Error for DemuxError {
    fn source(&self) -> Option<&(dyn std::error::Error + 'static)> {
        Some(&self.error)
    }
}

impl From<DemuxError> for Error {
    fn from(error: DemuxError) -> Self {
        error.error
    }
}

/// One entry of an MP4 track's edit list.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Edit {
    /// In the movie's timescale.
    pub duration: u64,
    /// In the track's timescale; `None` plays nothing.
    pub media_time: Option<i64>,
    pub media_rate: f64,
}

/// A track that was not read.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct OtherTrack {
    pub track: u64,
    pub kind: TrackKind,
    pub codec: Codec,
    pub encrypted: bool,
    pub codec_id: String,
    pub language: String,
}

/// What a file says of its audio track and of the others (`iclforge_container_contents_t`).
#[derive(Debug, Clone, PartialEq)]
pub struct Contents {
    pub codec: Codec,
    /// As [`DemuxOptions::track`].
    pub track: u64,
    /// The codec as the file names it ("A_EAC3", "ec-3"); empty in a transport stream.
    pub codec_id: String,
    /// Empty when a transport stream has none.
    pub language: String,
    /// 0 in a transport stream, which does not say.
    pub sample_rate: u32,
    /// 0 in a transport stream, which does not say.
    pub channels: u32,
    /// MP4 only.
    pub timescale: u32,
    /// MP4 only: the units of an edit's duration.
    pub movie_timescale: u32,
    /// The track was encrypted, and its frames are decrypted.
    pub encrypted: bool,
    /// MP4: the payload of the codec's configuration box, as stored.
    pub codec_config: Vec<u8>,
    /// MP4.
    pub edits: Vec<Edit>,
    /// Transport streams only, as the next three.
    pub program_number: u16,
    pub pmt_pid: u16,
    pub stream_type: i32,
    /// 188, 192 or 204.
    pub packet_size: i32,
    /// A later programme map replaced the stream with one of another codec, and the payloads stop
    /// there.
    pub codec_changed: bool,
    /// The same, for another language.
    pub language_changed: bool,
    /// The service that a transport stream's AC-3 or E-AC-3 descriptor states. A descriptor does not
    /// hold the exact `acmod`, `channels`, `lfe` and `dsurmod`: [`crate::stream::scan`] reads those
    /// from the stream.
    pub service: Option<TsService>,
    /// The tracks that were not read, 64 at most. Of a transport stream, only the ones that can be.
    pub others: Vec<OtherTrack>,
}

/// # Safety
/// `text` is a valid C string.
unsafe fn owned_text(text: *const std::os::raw::c_char) -> String {
    unsafe { CStr::from_ptr(text) }
        .to_string_lossy()
        .into_owned()
}

impl Contents {
    /// Copies everything out, so that the value outlives its reader.
    ///
    /// # Safety
    /// `raw` is a valid object of a reader that lives through the call.
    unsafe fn from_raw(raw: *const sys::iclforge_container_contents_t) -> Result<Self, Error> {
        // SAFETY (the whole body): `raw` is valid by the contract, every index is below its count,
        // zero is a valid value of each plain structure, and the strings are NUL-terminated and
        // live as long as `raw`.
        unsafe {
            let mut info: sys::iclforge_container_track_info_t = std::mem::zeroed();
            Error::check(sys::iclforge_container_contents_track(raw, &mut info))?;

            let mut size = 0usize;
            let config = sys::iclforge_container_contents_codec_config(raw, &mut size);
            let codec_config = if config.is_null() {
                Vec::new()
            } else {
                slice::from_raw_parts(config, size).to_vec()
            };

            let mut edits = Vec::new();
            for index in 0..sys::iclforge_container_contents_edit_count(raw) {
                let mut edit: sys::iclforge_container_edit_t = std::mem::zeroed();
                Error::check(sys::iclforge_container_contents_edit(raw, index, &mut edit))?;
                edits.push(Edit {
                    duration: edit.duration,
                    media_time: (edit.media_time >= 0).then_some(edit.media_time),
                    media_rate: edit.media_rate,
                });
            }

            let mut service: sys::iclforge_ts_service_t = std::mem::zeroed();
            let has_service = sys::iclforge_container_contents_service(raw, &mut service) != 0;

            let mut others = Vec::new();
            for index in 0..sys::iclforge_container_contents_other_count(raw) {
                let mut other: sys::iclforge_container_other_track_t = std::mem::zeroed();
                Error::check(sys::iclforge_container_contents_other(
                    raw, index, &mut other,
                ))?;
                others.push(OtherTrack {
                    track: other.track,
                    kind: TrackKind::from_raw(other.kind).unwrap_or(TrackKind::Other),
                    codec: Codec::from_raw(other.codec).unwrap_or(Codec::Other),
                    encrypted: other.encrypted != 0,
                    codec_id: owned_text(sys::iclforge_container_contents_other_codec_id(
                        raw, index,
                    )),
                    language: owned_text(sys::iclforge_container_contents_other_language(
                        raw, index,
                    )),
                });
            }

            Ok(Contents {
                codec: Codec::from_raw(info.codec).unwrap_or(Codec::Other),
                track: info.track,
                codec_id: owned_text(sys::iclforge_container_contents_codec_id(raw)),
                language: owned_text(sys::iclforge_container_contents_language(raw)),
                sample_rate: info.sample_rate,
                channels: u32::try_from(info.channels).unwrap_or(0),
                timescale: info.timescale,
                movie_timescale: info.movie_timescale,
                encrypted: info.encrypted != 0,
                codec_config,
                edits,
                program_number: info.program_number,
                pmt_pid: info.pmt_pid,
                stream_type: info.stream_type,
                packet_size: info.packet_size,
                codec_changed: info.codec_changed != 0,
                language_changed: info.language_changed != 0,
                service: has_service.then(|| TsService::from_raw(&service)),
                others,
            })
        }
    }
}

/// A file read in one call (`iclforge_demuxed_t`). Borrows the file: its frames point into it where
/// they can.
pub struct Demuxed<'a> {
    raw: ptr::NonNull<sys::iclforge_demuxed_t>,
    contents: Contents,
    file: PhantomData<&'a [u8]>,
}

// SAFETY: the handle has no thread affinity and is only read once made.
unsafe impl Send for Demuxed<'_> {}

/// Reads the frames of one track.
///
/// A Matroska or MP4 frame is one access unit. A transport stream gives the payloads of its PES
/// packets, which can hold a part of a unit or several: put them together in order, and split the
/// result with [`crate::stream::scan`] or [`crate::truehd::scan`]. A Matroska file or a transport
/// stream that stops in the middle gives the frames before the cut.
pub fn demux<'a>(
    container: Container,
    file: &'a [u8],
    options: &DemuxOptions,
) -> Result<Demuxed<'a>, DemuxError> {
    let raw_options = options.to_raw();
    let mut out: *mut sys::iclforge_demuxed_t = ptr::null_mut();
    let mut detail: *mut sys::iclforge_bytes_t = ptr::null_mut();
    // SAFETY: `file` and `raw_options` outlive the call; both out-parameters are valid.
    let status = unsafe {
        sys::iclforge_demux(
            container.to_raw(),
            file.as_ptr(),
            file.len(),
            &raw_options,
            &mut out,
            &mut detail,
        )
    };
    let detail = if detail.is_null() {
        String::new()
    } else {
        // SAFETY: a non-null detail is a handle this function now owns.
        String::from_utf8_lossy(&unsafe { Bytes::from_raw(detail) }).into_owned()
    };
    if let Some(error) = Error::from_status(status) {
        return Err(DemuxError { error, detail });
    }
    let raw = ptr::NonNull::new(out).expect("iclforge_demux returned OK with a null result");
    // SAFETY: the contents belong to `raw`, which lives through the call.
    let contents = unsafe { Contents::from_raw(sys::iclforge_demuxed_contents(raw.as_ptr())) };
    match contents {
        Ok(contents) => Ok(Demuxed {
            raw,
            contents,
            file: PhantomData,
        }),
        Err(error) => {
            // SAFETY: `raw` is owned here and not used again.
            unsafe { sys::iclforge_demuxed_destroy(raw.as_ptr()) };
            Err(DemuxError { error, detail })
        }
    }
}

impl Demuxed<'_> {
    pub fn contents(&self) -> &Contents {
        &self.contents
    }

    pub fn frame_count(&self) -> usize {
        // SAFETY: `self.raw` is valid.
        unsafe { sys::iclforge_demuxed_frame_count(self.raw.as_ptr()) }
    }

    /// Frame `index`, or `None` past the last.
    pub fn frame(&self, index: usize) -> Option<&[u8]> {
        let mut size = 0usize;
        // SAFETY: `self.raw` is valid, and the frame lives as long as it and the borrowed file.
        unsafe {
            let data = sys::iclforge_demuxed_frame(self.raw.as_ptr(), index, &mut size);
            (!data.is_null()).then(|| slice::from_raw_parts(data, size))
        }
    }

    /// Every frame, in order.
    pub fn frames(&self) -> impl Iterator<Item = &[u8]> {
        (0..self.frame_count()).filter_map(|index| self.frame(index))
    }
}

impl Drop for Demuxed<'_> {
    fn drop(&mut self) {
        // SAFETY: `self.raw` is owned exclusively by this value.
        unsafe { sys::iclforge_demuxed_destroy(self.raw.as_ptr()) };
    }
}

/// A reader that takes the file in pieces of any size and does not hold it (`iclforge_demuxer_t`).
/// An MP4 with its index at the end is [`DemuxErrorKind::IndexAtEnd`] here, and [`demux`] reads it.
/// Of the other tracks of an MP4, this reader lists the encrypted ones alone.
pub struct Demuxer {
    raw: ptr::NonNull<sys::iclforge_demuxer_t>,
}

// SAFETY: the handle has no thread affinity, and `&mut self` prevents concurrent use.
unsafe impl Send for Demuxer {}

impl Demuxer {
    pub fn new(container: Container, options: &DemuxOptions) -> Result<Self, Error> {
        let raw_options = options.to_raw();
        let mut out: *mut sys::iclforge_demuxer_t = ptr::null_mut();
        // SAFETY: `raw_options` outlives the call; `out` is a valid out-parameter.
        let status =
            unsafe { sys::iclforge_demuxer_create(container.to_raw(), &raw_options, &mut out) };
        Error::check(status)?;
        let raw = ptr::NonNull::new(out)
            .expect("iclforge_demuxer_create returned OK with a null demuxer");
        Ok(Demuxer { raw })
    }

    fn check(&self, status: sys::iclforge_status_t) -> Result<(), DemuxError> {
        match Error::from_status(status) {
            None => Ok(()),
            Some(error) => Err(DemuxError {
                error,
                // SAFETY: the detail is a valid C string until the next call on the handle.
                detail: unsafe { owned_text(sys::iclforge_demuxer_detail(self.raw.as_ptr())) },
            }),
        }
    }

    /// Reads the next piece. The frames that are now complete replace those of the call before
    /// ([`Demuxer::frames`]). On an error they are the ones before the fault.
    pub fn push(&mut self, data: &[u8]) -> Result<(), DemuxError> {
        // SAFETY: `data` is valid for its length.
        let status =
            unsafe { sys::iclforge_demuxer_push(self.raw.as_ptr(), data.as_ptr(), data.len()) };
        self.check(status)
    }

    /// Call it once, at the end of the file. It can complete a last payload of a transport stream.
    pub fn finish(&mut self) -> Result<(), DemuxError> {
        // SAFETY: `self.raw` is valid.
        let status = unsafe { sys::iclforge_demuxer_finish(self.raw.as_ptr()) };
        self.check(status)
    }

    /// The frames of the last push or finish.
    pub fn frames(&self) -> impl Iterator<Item = &[u8]> {
        // SAFETY: `self.raw` is valid, every index is below the count, and the frames live until the
        // next push or finish, which need `&mut self`.
        let count = unsafe { sys::iclforge_demuxer_frame_count(self.raw.as_ptr()) };
        (0..count).filter_map(|index| unsafe {
            let mut size = 0usize;
            let data = sys::iclforge_demuxer_frame(self.raw.as_ptr(), index, &mut size);
            (!data.is_null()).then(|| slice::from_raw_parts(data, size))
        })
    }

    /// `None` until the file has said what the track is. The next push or finish can change it.
    pub fn contents(&self) -> Option<Contents> {
        // SAFETY: `self.raw` is valid, and the contents belong to it.
        unsafe {
            let raw = sys::iclforge_demuxer_contents(self.raw.as_ptr());
            if raw.is_null() {
                None
            } else {
                Contents::from_raw(raw).ok()
            }
        }
    }
}

impl Drop for Demuxer {
    fn drop(&mut self) {
        // SAFETY: `self.raw` is owned exclusively by this value.
        unsafe { sys::iclforge_demuxer_destroy(self.raw.as_ptr()) };
    }
}
