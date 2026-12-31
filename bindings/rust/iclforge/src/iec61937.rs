//! IEC 61937 bursts: a coded stream in the shape of 16-bit stereo PCM, for S/PDIF or HDMI
//! (`iclforge::containers::iec61937` via `iclforge_burst_*`).

use iclforge_sys as sys;
use std::ptr;

use crate::bytes::Bytes;
use crate::error::Error;

c_enum! {
    /// The data types of IEC 61937.
    BurstType: iclforge_burst_type_t {
        /// One syncframe a burst, at the sample rate.
        Ac3 = iclforge_burst_type_ICLFORGE_BURST_AC3,
        /// 1536 samples a burst, at 4 times the sample rate.
        Eac3 = iclforge_burst_type_ICLFORGE_BURST_EAC3,
        /// MAT frames of 24 access units, at 8 channels of 192 kHz.
        TrueHd = iclforge_burst_type_ICLFORGE_BURST_TRUEHD,
        /// One sync frame a burst.
        Ac4 = iclforge_burst_type_ICLFORGE_BURST_AC4,
        /// The same at 4 times the rate.
        Ac4Hbr4 = iclforge_burst_type_ICLFORGE_BURST_AC4_HBR4,
        /// The same at 16 times the rate.
        Ac4Hbr16 = iclforge_burst_type_ICLFORGE_BURST_AC4_HBR16,
        /// The same for low delay, at 48 kHz only.
        Ac4LowDelay = iclforge_burst_type_ICLFORGE_BURST_AC4_LD,
    }
}

c_enum! {
    /// Why a burst was not made or read (`ICLFORGE_ERROR_BURST_*`). [`Error::Burst`] carries it.
    ErrorKind: iclforge_status_t {
        NotAFrame = iclforge_status_ICLFORGE_ERROR_BURST_NOT_A_FRAME,
        FrameTooLarge = iclforge_status_ICLFORGE_ERROR_BURST_FRAME_TOO_LARGE,
        UnsupportedRate = iclforge_status_ICLFORGE_ERROR_BURST_UNSUPPORTED_RATE,
        RateChanged = iclforge_status_ICLFORGE_ERROR_BURST_RATE_CHANGED,
        NoSync = iclforge_status_ICLFORGE_ERROR_BURST_NO_SYNC,
        Truncated = iclforge_status_ICLFORGE_ERROR_BURST_TRUNCATED,
        Invalid = iclforge_status_ICLFORGE_ERROR_BURST_INVALID,
    }
}

/// Packs access units into bursts (`iclforge_burst_packer_t`).
pub struct BurstPacker {
    raw: ptr::NonNull<sys::iclforge_burst_packer_t>,
}

// SAFETY: the handle has no thread affinity, and `&mut self` prevents concurrent use.
unsafe impl Send for BurstPacker {}

impl BurstPacker {
    pub fn new(burst_type: BurstType) -> Result<Self, Error> {
        let mut out: *mut sys::iclforge_burst_packer_t = ptr::null_mut();
        // SAFETY: `out` is a valid out-parameter.
        let status = unsafe { sys::iclforge_burst_packer_create(burst_type.to_raw(), &mut out) };
        Error::check(status)?;
        let raw = ptr::NonNull::new(out)
            .expect("iclforge_burst_packer_create returned OK with a null packer");
        Ok(BurstPacker { raw })
    }

    /// Adds one access unit, in the form its burst type names, and returns the bursts that are now
    /// complete: little-endian 16-bit words. They are empty while E-AC-3 or TrueHD collects units.
    pub fn push(&mut self, unit: &[u8]) -> Result<Bytes, Error> {
        let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
        // SAFETY: `unit` is valid for its length; `out` is a valid out-parameter.
        let status = unsafe {
            sys::iclforge_burst_packer_push(self.raw.as_ptr(), unit.as_ptr(), unit.len(), &mut out)
        };
        Error::check(status)?;
        // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
        Ok(unsafe { Bytes::from_raw(out) })
    }

    /// Ends a TrueHD stream: the last MAT frame, with padding for the units that it lacks. Empty for
    /// the other types, whose last incomplete burst is dropped.
    pub fn finish(&mut self) -> Result<Bytes, Error> {
        let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
        // SAFETY: `self.raw` is valid; `out` is a valid out-parameter.
        let status = unsafe { sys::iclforge_burst_packer_finish(self.raw.as_ptr(), &mut out) };
        Error::check(status)?;
        // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
        Ok(unsafe { Bytes::from_raw(out) })
    }
}

impl Drop for BurstPacker {
    fn drop(&mut self) {
        // SAFETY: `self.raw` is owned exclusively by this value.
        unsafe { sys::iclforge_burst_packer_destroy(self.raw.as_ptr()) };
    }
}

/// The coded stream back out of a whole carrier, in either byte order, with its type. The type of an
/// AC-4 stream is [`BurstType::Ac4`] or the one of its last burst.
pub fn unwrap(carrier: &[u8]) -> Result<(BurstType, Bytes), Error> {
    let mut burst_type = BurstType::Ac3.to_raw();
    let mut out: *mut sys::iclforge_bytes_t = ptr::null_mut();
    // SAFETY: `carrier` is valid for its length; both out-parameters are valid.
    let status = unsafe {
        sys::iclforge_burst_unwrap(carrier.as_ptr(), carrier.len(), &mut burst_type, &mut out)
    };
    Error::check(status)?;
    // SAFETY: ICLFORGE_OK guarantees `out` is a valid, exclusively-owned handle.
    let stream = unsafe { Bytes::from_raw(out) };
    let burst_type = BurstType::from_raw(burst_type).ok_or(Error::Internal)?;
    Ok((burst_type, stream))
}
