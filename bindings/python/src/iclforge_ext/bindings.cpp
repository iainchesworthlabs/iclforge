// pybind11 bindings for iclforge (Python on PyPI) - wraps iclforge::ac3::FrameEncoder,
// iclforge::ac3::FrameDecoder, iclforge::ac3::Eac3Decoder and iclforge::ac3::oba::AtmosEncoder
// directly (pybind11-direct, per the roadmap's own dependency note - no intermediate C API). Every
// C++ class kept here is exactly the one declared in
// libs/ac3/include/iclforge/ac3/{encoder/encoder,decoder/decoder,oba/atmos}.hpp; this file adds no
// codec behaviour of its own; error handling exists only because Python has no std::expected-shaped
// calling convention.
//
// GIL handling: argument conversion (bytes -> owned std::vector<std::byte>) happens with the GIL
// held, since it touches Python objects; the actual encode/decode call runs inside a
// py::gil_scoped_release block, and results are converted back to Python objects after that block
// ends (GIL reacquired by the guard's destructor, including on the exception path - unwinding
// through the block still runs it). This is deliberately explicit per call site rather than
// py::call_guard, which only wraps the C++ invocation and not this file's own ordering.
//
// Channel PCM (Python bindings completeness) is the one exception to "operating only on C++
// locals": encode input and the *_into decode forms hold live py::array/py::array_t handles
// (ChannelViews/ MutableChannelViews below) across the release block, with std::span pointing
// directly into their buffers - genuinely zero-copy when the caller already passed a contiguous
// float32 array, where the earlier version always copied into an owned std::vector<float> first.
// This is safe without the GIL because nothing in the release block touches the Python C API - no
// refcounting, no attribute access, just reads/writes through the raw pointers captured before the
// block started; the handles keep the underlying buffers alive (refcount > 0) regardless of GIL
// state, and are only destroyed after the block ends and the GIL is held again. It does NOT protect
// against a caller mutating the same array from another Python thread while the call is in
// flight - the same data-race contract any zero-copy buffer-protocol API has (encode: don't
// mutate what you passed in; decode_*_into: don't touch `out` until the call returns). That
// contract is documented on every call site it applies to.

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "binding_support.hpp"
#include "optional_modules.hpp"

#include "iclforge/ac3/core/eac3_tables.hpp"
#include "iclforge/ac3/io/dec3.hpp"
#include "iclforge/ac3/meta/loudness.hpp"
#include "iclforge/ac3/meta/qc.hpp"
#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/output.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/encoder/plan.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac3/latency.hpp"
#include "iclforge/ac3/meta/bsi.hpp"
#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge/ac3/meta/mixing.hpp"
#include "iclforge/ac3/oba/atmos.hpp"
#include "iclforge/objects/oamd.hpp"
#include "iclforge/ac3/verify/trace_export.hpp"

namespace py = pybind11;

namespace {

// KwargBinder, to_bytes and to_bytes_list moved to binding_support.hpp when the
// signing and containers submodules became their own translation units (see
// optional_modules.hpp) and needed them too. Named here so they stay
// unqualified throughout this file, exactly as when they were defined in it.
using iclforge::python::detail::KwargBinder;
using iclforge::python::detail::to_bytes;
using iclforge::python::detail::to_bytes_list;

// decode_frame_into/decode_access_unit_into's own `out` sizing contract (Python bindings
// completeness) - see iclforge::ac3::FrameDecoder::decode_frame_into and
// iclforge::ac3::Eac3Decoder::decode_access_unit_into's doc comments ("six covers every AC-3
// layout" / "16 covers §E3.8.2's cap"). Exposed to Python as
// ac3.MAX_AC3_CHANNELS/ac3.eac3.MAX_RENDER_CHANNELS below so a caller doesn't have to hardcode
// them.
constexpr std::size_t kMaxAc3Channels = 6;
constexpr std::size_t kMaxEac3RenderChannels = 16;


// --- error translation -------------------------------------------------------

struct EncodeFailure : std::runtime_error {
    iclforge::ac3::FrameError code;
    explicit EncodeFailure(iclforge::ac3::FrameError c)
        : std::runtime_error("iclforge encode failed: " + std::string(iclforge::ac3::describe(c))),
          code(c) {}
};

struct DecodeFailure : std::runtime_error {
    iclforge::ac3::DecodeError code;
    explicit DecodeFailure(iclforge::ac3::DecodeError c)
        : std::runtime_error("iclforge decode failed: " + std::string(iclforge::ac3::describe(c))),
          code(c) {}
};

struct ScanFailure : std::runtime_error {
    iclforge::ac3::io::ScanError code;
    explicit ScanFailure(iclforge::ac3::io::ScanError c)
        : std::runtime_error("iclforge scan failed: " + std::string(iclforge::ac3::io::describe(c))), code(c) {}
};

// --- buffer / array plumbing -------------------------------------------------


//
// Builds spans directly over each array's own buffer instead of copying into an intermediate
// std::vector<float> the way the earlier extract_channels() did - genuinely zero-copy when the
// caller already passed a contiguous float32 array or 2-D block; array::forcecast still copies
// when dtype/layout force it, exactly as before, just once instead of twice. Owning py::array_t
// handles (not the arrays' own data) so this stays valid across a gil_scoped_release block - see
// this file's header comment.
struct ChannelViews {
    std::vector<py::array_t<float, py::array::c_style | py::array::forcecast>> owners;
    std::vector<std::span<const float>> spans;
};

ChannelViews extract_channel_views(const py::object& channels, std::size_t expected_len) {
    ChannelViews out;
    if (py::isinstance<py::array>(channels) && py::cast<py::array>(channels).ndim() == 2) {
        py::array_t<float, py::array::c_style | py::array::forcecast> arr(channels);
        const auto n_channels = static_cast<std::size_t>(arr.shape(0));
        const auto n_samples = static_cast<std::size_t>(arr.shape(1));
        if (expected_len != 0 && n_samples != expected_len) {
            throw py::value_error("expected " + std::to_string(expected_len) +
                                  " samples per channel (ac3.SAMPLES_PER_FRAME), got " +
                                  std::to_string(n_samples));
        }
        out.spans.reserve(n_channels);
        for (std::size_t ch = 0; ch < n_channels; ++ch) {
            out.spans.emplace_back(arr.data(static_cast<py::ssize_t>(ch), 0), n_samples);
        }
        out.owners.push_back(std::move(arr));
        return out;
    }

    const auto seq = py::reinterpret_borrow<py::sequence>(channels);
    const auto n = static_cast<std::size_t>(py::len(seq));
    out.owners.reserve(n);
    out.spans.reserve(n);
    for (const auto& item : seq) {
        py::array_t<float, py::array::c_style | py::array::forcecast> arr(item);
        if (arr.ndim() != 1) {
            throw py::value_error("each channel must be a 1-D array");
        }
        const auto len = static_cast<std::size_t>(arr.shape(0));
        if (expected_len != 0 && len != expected_len) {
            throw py::value_error("each channel must have exactly " + std::to_string(expected_len) +
                                   " samples (ac3.SAMPLES_PER_FRAME)");
        }
        out.spans.emplace_back(arr.data(), len);
        out.owners.push_back(std::move(arr));
    }
    return out;
}

// --- scan() plumbing ----------------------------------------------------------
//
// iclforge::ac3::io::ScannedStream/ScannedProgramme's own `access_units` are std::span<const
// std::byte> pointing into the CALLER's buffer (documented on ScannedStream itself) - here, that
// buffer is `to_bytes(stream)`'s local copy inside the scan() lambda below, which does not outlive
// that call. Rather than tie a returned Python object's lifetime to a buffer it does not own (the
// pattern this file's decode-output views use, where the buffer genuinely IS the returned
// object's own memory), every access unit is copied into an ordinary self-contained py::bytes
// right here, once, while the source buffer is still alive - same reasoning split_frames/
// split_access_units already copy their own spans into py::bytes for, just applied to every span
// scan() itself produces instead of only the top-level list.
struct ScanProgrammeInfo {
    int substreamid = 0;
    iclforge::ac3::Acmod acmod = iclforge::ac3::Acmod::k2_0;
    bool lfe = false;
    int channels = 0;
    int bsid = 0;
    int bsmod = 0;
    std::size_t substreams_per_unit = 0;
    std::optional<int> oba_complexity_index;
    std::vector<py::bytes> access_units;
};

// Everything iclforge::ac3::io::ScannedStream reports, with access_units (both its own and every
// programme's) already converted to owned py::bytes - see ScanProgrammeInfo's comment above for
// why. access_unit_timing()/stream_duration_samples() and friends (bound as free functions
// below) only ever read `access_unit_samples`/`sample_rate` off a ScannedStream (confirmed
// against libs/ac3/src/io/elementary.cpp), so they reconstruct a throwaway
// iclforge::ac3::io::ScannedStream from those two fields alone rather than needing this struct to
// keep the real one, spans and all, alive.
struct ScanResult {
    iclforge::ac3::io::StreamKind kind = iclforge::ac3::io::StreamKind::kAc3;
    iclforge::ac3::SampleRate sample_rate = iclforge::ac3::SampleRate::k48000;
    iclforge::ac3::Acmod acmod = iclforge::ac3::Acmod::k2_0;
    bool lfe = false;
    int channels = 0;
    std::vector<py::bytes> access_units;
    std::vector<std::uint32_t> access_unit_samples;
    std::size_t substreams_per_unit = 0;
    std::vector<ScanProgrammeInfo> programmes;
    int bsid = 0;
    int bsmod = 0;
    int bit_rate_code = 0;
    std::optional<int> oba_complexity_index;
    bool bsmod_present = false;
    int dsurmod = 0;
    bool mix_metadata = false;
    std::uint8_t independent_substreams = 0;
    std::vector<iclforge::ac3::io::SubstreamService> associated_substreams;
    std::uint16_t channel_map = 0;
};


ScanProgrammeInfo to_programme_info(const iclforge::ac3::io::ScannedProgramme& p) {
    ScanProgrammeInfo info;
    info.substreamid = p.substreamid;
    info.acmod = p.acmod;
    info.lfe = p.lfe;
    info.channels = p.channels;
    info.bsid = p.bsid;
    info.bsmod = p.bsmod;
    info.substreams_per_unit = p.substreams_per_unit;
    info.oba_complexity_index = p.oba_complexity_index;
    info.access_units = to_bytes_list(p.access_units);
    return info;
}

ScanResult to_scan_result(const iclforge::ac3::io::ScannedStream& s) {
    ScanResult out;
    out.kind = s.kind;
    out.sample_rate = s.sample_rate;
    out.acmod = s.acmod;
    out.lfe = s.lfe;
    out.channels = s.channels;
    out.access_units = to_bytes_list(s.access_units);
    out.access_unit_samples = s.access_unit_samples;
    out.substreams_per_unit = s.substreams_per_unit;
    out.programmes.reserve(s.programmes.size());
    for (const auto& p : s.programmes) {
        out.programmes.push_back(to_programme_info(p));
    }
    out.bsid = s.bsid;
    out.bsmod = s.bsmod;
    out.bit_rate_code = s.bit_rate_code;
    out.oba_complexity_index = s.oba_complexity_index;
    out.bsmod_present = s.bsmod_present;
    out.dsurmod = s.dsurmod;
    out.mix_metadata = s.mix_metadata;
    out.independent_substreams = s.independent_substreams;
    out.associated_substreams.assign(s.associated_substreams.begin(), s.associated_substreams.end());
    out.channel_map = s.channel_map;
    return out;
}

// The minimal reconstruction access_unit_timing()/stream_duration_samples()/etc. below need - see
// ScanResult's own comment on why this is safe (those free functions only ever touch these two
// fields of the ScannedStream they're given).
iclforge::ac3::io::ScannedStream timing_view(const ScanResult& s) {
    iclforge::ac3::io::ScannedStream stream;
    stream.sample_rate = s.sample_rate;
    stream.access_unit_samples = s.access_unit_samples;
    return stream;
}

// channels: a Python sequence of 1-D array-likes, one per audio channel, AC-3 order (Table 5.8,
// LFE last - see docs/library/index.md's own "Channel order" convention). expected_len == 0
// skips the length check (used nowhere today, kept for the one call site that legitimately has
// no fixed length).
// --- decode-direction channel views (read-only, zero-copy) -------------------
//
// A view over memory owned by `base` (the DecodedFrame/DecodedSubstream/DecodedAccessUnit
// Python instance itself) - no allocation, no memcpy; base's refcount keeps the memory alive for
// as long as the returned array does (pybind11's array(shape, ptr, base) ctor calls
// PyArray_SetBaseObject rather than copying, exactly because base is non-null - see
// pybind11/numpy.h). Marked non-writeable: mutating a decoder's own internal buffer through what
// looks like an ordinary returned array would be a surprising way to corrupt decoder state.
// Called only from property getters, always under the GIL, so no release-block concerns here.
py::array_t<float> float_view(const std::vector<float>& v, py::handle base) {
    py::array_t<float> arr(static_cast<py::ssize_t>(v.size()), v.data(), base);
    arr.attr("flags").attr("writeable") = false;
    return arr;
}

py::list channel_views(const std::vector<std::vector<float>>& channels, py::handle base) {
    py::list out;
    for (const auto& channel : channels) {
        out.append(float_view(channel, base));
    }
    return out;
}

// --- decode-direction channel views (writable, for the *_into forms) ---------
//
// out: either a single 2-D (n_channels, n_samples) writable float32 array, or a sequence of at
// least min_channels 1-D writable float32 arrays, each at least min_len samples long - the
// caller-buffer contract
// iclforge::ac3::FrameDecoder::decode_frame_into/Eac3Decoder::decode_access_unit_into document
// ("six covers every AC-3 layout" / "16 covers Annex E's cap", both exposed as
// ac3.MAX_AC3_CHANNELS/ac3.eac3.MAX_RENDER_CHANNELS below) - the real channel count for THIS
// frame is only known after decoding it, so a caller sizes for the worst case up front.
//
// Deliberately never uses array_t's own converting constructor here (unlike
// extract_channel_views above): even without array::forcecast, PyArray_FromAny will still copy
// to satisfy c_style contiguity, silently handing the decoder a throwaway buffer instead of the
// caller's own - which would defeat the entire point of an _into call. Every check here raises
// instead of relying on the C++ side's assert() (compiled out in release wheels) - the same
// "validate explicitly" policy PR #409 established for channel COUNTS on the encode side,
// extended here to dtype/contiguity/writability too.
struct MutableChannelViews {
    std::vector<py::array> owners;
    std::vector<std::span<float>> spans;
};

void check_writable_float32(const py::array& arr, const std::string& what) {
    if (!arr.dtype().equal(py::dtype::of<float>())) {
        throw py::type_error(what + " must be float32");
    }
    if ((arr.flags() & py::array::c_style) == 0) {
        throw py::value_error(what + " must be C-contiguous");
    }
    if (!arr.writeable()) {
        throw py::value_error(what + " must be writeable");
    }
}

MutableChannelViews extract_out_views(const py::object& out, std::size_t min_channels,
                                      std::size_t min_len) {
    MutableChannelViews result;
    if (py::isinstance<py::array>(out) && py::cast<py::array>(out).ndim() == 2) {
        auto arr = py::cast<py::array>(out);
        check_writable_float32(arr, "out");
        const auto n_channels = static_cast<std::size_t>(arr.shape(0));
        const auto n_samples = static_cast<std::size_t>(arr.shape(1));
        if (n_channels < min_channels) {
            throw py::value_error("out must provide at least " + std::to_string(min_channels) +
                                  " channel buffers, got " + std::to_string(n_channels));
        }
        if (n_samples < min_len) {
            throw py::value_error("out's channel buffers must each hold at least " +
                                  std::to_string(min_len) + " samples, got " +
                                  std::to_string(n_samples));
        }
        auto* base = static_cast<float*>(arr.mutable_data());
        result.spans.reserve(n_channels);
        for (std::size_t ch = 0; ch < n_channels; ++ch) {
            result.spans.emplace_back(base + ch * n_samples, n_samples);
        }
        result.owners.push_back(std::move(arr));
        return result;
    }

    const auto seq = py::reinterpret_borrow<py::sequence>(out);
    const auto n = static_cast<std::size_t>(py::len(seq));
    if (n < min_channels) {
        throw py::value_error("out must provide at least " + std::to_string(min_channels) +
                              " channel buffers, got " + std::to_string(n));
    }
    result.owners.reserve(n);
    result.spans.reserve(n);
    for (const auto& item : seq) {
        if (!py::isinstance<py::array>(item)) {
            throw py::type_error("each element of out must be a numpy array");
        }
        auto arr = py::cast<py::array>(item);
        if (arr.ndim() != 1) {
            throw py::value_error("each element of out must be a 1-D array");
        }
        check_writable_float32(arr, "each element of out");
        const auto len = static_cast<std::size_t>(arr.shape(0));
        if (len < min_len) {
            throw py::value_error("each element of out must hold at least " +
                                  std::to_string(min_len) + " samples, got " + std::to_string(len));
        }
        result.spans.emplace_back(static_cast<float*>(arr.mutable_data()), len);
        result.owners.push_back(std::move(arr));
    }
    return result;
}

std::vector<std::uint8_t> to_vec(
    const std::array<std::uint8_t, iclforge::ac3::kBlocksPerFrame>& a) {
    return {a.begin(), a.end()};
}

py::list blksw_to_list(const std::vector<std::array<bool, iclforge::ac3::kBlocksPerFrame>>& blksw) {
    py::list out;
    for (const auto& per_channel : blksw) {
        py::list inner;
        for (bool b : per_channel) {
            inner.append(b);
        }
        out.append(inner);
    }
    return out;
}

// The AC-3 frame decoder as Python holds it: the library's, with the output configuration it was
// made with kept beside it, so that a decoded frame can say what the output stage left its
// channels as (iclforge::ac3::output_mode() is a function of that and the frame; FrameDecoder
// keeps its configuration behind its pimpl).
struct PyFrameDecoder : iclforge::ac3::FrameDecoder {
    PyFrameDecoder() = default;
    explicit PyFrameDecoder(const iclforge::ac3::DecoderConfig& config)
        : iclforge::ac3::FrameDecoder(config), output(config.output) {}
    iclforge::ac3::OutputConfig output{};
};

// A decoded frame and what became of its channels: the layout they are in (the coded one unless
// Annex C's karaoke reproduction replaced it) and whether it did.
struct PyDecodedFrame : iclforge::ac3::DecodedFrame {
    PyDecodedFrame() = default;
    PyDecodedFrame(iclforge::ac3::DecodedFrame&& frame, const iclforge::ac3::OutputConfig& config)
        : iclforge::ac3::DecodedFrame(std::move(frame)) {
        karaoke = iclforge::ac3::meta::is_karaoke(
            static_cast<iclforge::ac3::meta::BitstreamMode>(bsmod), acmod);
        output = iclforge::ac3::output_mode(config, acmod, lfe, karaoke);
        reproduced = karaoke && config.karaoke != iclforge::ac3::KaraokeReproduction::kOff &&
                     (output.acmod != acmod || output.lfe != lfe);
    }
    iclforge::ac3::OutputMode output{iclforge::ac3::Acmod::k2_0, false};
    bool karaoke = false;
    bool reproduced = false;
};

// The samples of each channel in one syncframe with this numblkscod (§E2.3.1.4).
std::size_t frame_samples(int numblkscod) {
    return static_cast<std::size_t>(iclforge::ac3::eac3::blocks_per_syncframe(numblkscod)) *
           static_cast<std::size_t>(iclforge::ac3::kSamplesPerBlock);
}

// The Atmos encoder with the length of its frames, which its configuration sets.
struct PyAtmosEncoder : iclforge::ac3::oba::AtmosEncoder {
    PyAtmosEncoder(const iclforge::ac3::oba::AtmosConfig& config, int objects)
        : iclforge::ac3::oba::AtmosEncoder(config, objects),
          samples_per_frame(frame_samples(config.numblkscod)) {}
    std::size_t samples_per_frame;
};

// Whether the output stage replaced the rendered layout by one of its own: a downmix, or Annex C's
// karaoke reproduction. Dual mono has no downmix.
bool replaces_layout(const iclforge::ac3::OutputConfig& config, iclforge::ac3::Acmod acmod,
                     bool karaoke) {
    return karaoke || (config.target != iclforge::ac3::DownmixTarget::kAsCoded &&
                       acmod != iclforge::ac3::Acmod::kDualMono);
}

// The Annex E twins of PyDecodedFrame. `output` has a value only if the output stage replaced the
// layout of the stream.
struct PyDecodedAccessUnit : iclforge::ac3::DecodedAccessUnit {
    PyDecodedAccessUnit(iclforge::ac3::DecodedAccessUnit&& unit,
                        const iclforge::ac3::OutputConfig& config)
        : iclforge::ac3::DecodedAccessUnit(std::move(unit)) {
        const bool lfe_out = layout.index_of(iclforge::ac3::eac3::chanmap::Location::kLfe) >= 0;
        const bool karaoke = config.karaoke != iclforge::ac3::KaraokeReproduction::kOff &&
                             iclforge::ac3::is_karaoke_programme(*this);
        if (replaces_layout(config, acmod, karaoke)) {
            output = iclforge::ac3::output_mode(config, acmod, lfe_out, karaoke);
        }
    }
    std::optional<iclforge::ac3::OutputMode> output;
};

struct PyDecodedSubstream : iclforge::ac3::DecodedSubstream {
    explicit PyDecodedSubstream(iclforge::ac3::DecodedSubstream&& substream)
        : iclforge::ac3::DecodedSubstream(std::move(substream)) {}
    std::optional<iclforge::ac3::OutputMode> output;
};

// decode_substream() gives the channels of the stream. flush() applies the output stage to each
// substream as a programme of its own, and a dependent among them means that no programme is
// karaoke (Eac3Decoder::flush()).
std::vector<PyDecodedSubstream> flushed_substreams(
    std::vector<iclforge::ac3::DecodedSubstream>&& substreams,
    const iclforge::ac3::OutputConfig& config) {
    const bool dependent =
        std::ranges::any_of(substreams, [](const iclforge::ac3::DecodedSubstream& s) {
            return s.strmtyp == iclforge::ac3::eac3::StreamType::kDependent;
        });
    std::vector<PyDecodedSubstream> out;
    out.reserve(substreams.size());
    for (auto& substream : substreams) {
        auto& added = out.emplace_back(std::move(substream));
        const bool karaoke = config.karaoke != iclforge::ac3::KaraokeReproduction::kOff &&
                             !dependent &&
                             iclforge::ac3::is_karaoke_programme(added.info, added.acmod, 1,
                                                                 added.object_metadata.has_value());
        if (replaces_layout(config, added.acmod, karaoke)) {
            added.output = iclforge::ac3::output_mode(config, added.acmod, added.lfe, karaoke);
        }
    }
    return out;
}

// The E-AC-3 decoder with its output configuration beside it, as PyFrameDecoder.
struct PyEac3Decoder : iclforge::ac3::Eac3Decoder {
    PyEac3Decoder() = default;
    explicit PyEac3Decoder(const iclforge::ac3::DecoderConfig& config)
        : iclforge::ac3::Eac3Decoder(config), output(config.output) {}
    iclforge::ac3::OutputConfig output{};
};

// A karaoke part's linear gain as the dB the setter took it from (iclforge::ac3::karaoke_gain_from_db):
// 0 is off, which is the bottom of the span. Held to the span, so what a setter was given outside
// it reads back as the end it was held to.
double karaoke_db_of(double gain) {
    if (!std::isfinite(gain) || gain <= 0.0) {
        return iclforge::ac3::kKaraokeMinLevelDb;
    }
    return iclforge::ac3::karaoke_level_db(20.0 * std::log10(gain));
}

// AC-3's own channel labels (Table 5.8) - independent of the E-AC-3 Table E2.5 chanmap machinery
// used for DecodedSubstream/DecodedAccessUnit below, same split
// apps/demos/wasm/decoder_bindings.cpp draws between its own ac3_channel_labels() and
// apply_layout()/apply_layout_substream().
std::vector<std::string> ac3_channel_labels(iclforge::ac3::Acmod acmod, bool lfe) {
    static const std::array<std::vector<std::string>, 8> kByAcmod{{
        {"Ch1", "Ch2"},              // kDualMono
        {"C"},                       // k1_0
        {"L", "R"},                  // k2_0
        {"L", "C", "R"},             // k3_0
        {"L", "R", "S"},             // k2_1
        {"L", "C", "R", "S"},        // k3_1
        {"L", "R", "Ls", "Rs"},      // k2_2
        {"L", "C", "R", "Ls", "Rs"}  // k3_2
    }};
    auto labels = kByAcmod[static_cast<std::uint8_t>(acmod)];
    if (lfe) {
        labels.emplace_back("LFE");
    }
    return labels;
}

std::vector<std::string> chanmap_labels(std::uint16_t map) {
    std::vector<std::string> labels;
    const auto layout = iclforge::ac3::eac3::chanmap::expand(map);
    for (int i = 0; i < layout.count; ++i) {
        labels.emplace_back(iclforge::ac3::eac3::chanmap::name(layout[i]));
    }
    return labels;
}

// The named-layout convenience Python bindings completeness asks for: a caller names a
// LayoutId (e.g. k71) instead of hand-building the dependents' chanmaps -
// iclforge::ac3::plan::channel_plan_for() already carries that table
// (ac3/encoder/plan.hpp), this just turns its ChannelPlan into a real
// eac3.AccessUnitConfig. Each dependent's acmod/lfe is derived from its own
// chanmap via chanmap::acmod_for_chanmap() the same way
// iclforge::ac3::plan::eac3_config() does internally. dependent_bitrate_kbps defaults
// to half the independent's rate - the same ratio
// docs/library/encoding-eac3.md's own 7.1 example uses (384/192) - since
// substreams share a frame period rather than dividing it.
iclforge::ac3::eac3::AccessUnitConfig access_unit_config_for_layout(
    iclforge::ac3::plan::LayoutId layout, std::uint32_t bitrate_kbps,
    std::optional<std::uint32_t> dependent_bitrate_kbps, iclforge::ac3::SampleRate sample_rate) {
    const auto plan = iclforge::ac3::plan::channel_plan_for(layout);
    iclforge::ac3::eac3::AccessUnitConfig config;
    config.independent.sample_rate = sample_rate;
    config.independent.bitrate_kbps = bitrate_kbps;
    config.independent.acmod = plan.bed_acmod;
    config.independent.lfe = plan.bed_lfe;
    const std::uint32_t dep_kbps = dependent_bitrate_kbps.value_or(bitrate_kbps / 2);
    for (const auto chanmap : plan.dependents) {
        const auto acmod_lfe = iclforge::ac3::eac3::chanmap::acmod_for_chanmap(chanmap);
        if (!acmod_lfe) {
            // Unreachable for any LayoutId's own table (every kLayouts entry is
            // built from a chanmap this always resolves) - guarded rather than
            // asserted so a future LayoutId addition fails loudly in Python
            // instead of silently building an incomplete access unit.
            throw py::value_error(
                "no acmod/lfe combination codes this layout's dependent channels");
        }
        iclforge::ac3::eac3::FrameConfig dependent;
        dependent.sample_rate = sample_rate;
        dependent.bitrate_kbps = dep_kbps;
        dependent.acmod = acmod_lfe->first;
        dependent.lfe = acmod_lfe->second;
        dependent.chanmap = chanmap;
        config.dependents.push_back(dependent);
    }
    return config;
}

}  // namespace

PYBIND11_MODULE(_iclforge, m) {
    m.doc() = "pybind11 bindings for iclforge - AC-3/E-AC-3 encode/decode plus Atmos objects";

    m.attr("SAMPLES_PER_FRAME") = iclforge::ac3::kSamplesPerFrame;
    m.attr("BLOCKS_PER_FRAME") = iclforge::ac3::kBlocksPerFrame;
    m.attr("TRANSFORM_DELAY_SAMPLES") = iclforge::ac3::kTransformDelaySamples;
    // FrameDecoder.decode_frame_into's own `out` sizing floor - see extract_out_views above.
    m.attr("MAX_AC3_CHANNELS") = kMaxAc3Channels;

    // --- exceptions ----------------------------------------------------------
    // Defined here (rather than pure-Python subclasses of RuntimeError) so the extension owns
    // its own exception identity - iclforge/__init__.py just re-exports these three names.
    static py::exception<std::runtime_error> ac3_error(m, "Ac3Error", PyExc_RuntimeError);
    static py::exception<std::runtime_error> encode_error(m, "Ac3EncodeError", ac3_error.ptr());
    static py::exception<std::runtime_error> decode_error(m, "Ac3DecodeError", ac3_error.ptr());
    static py::exception<std::runtime_error> scan_error(m, "Ac3ScanError", ac3_error.ptr());

    // Constructing through PyObject_CallFunction rather than py::exception<T>'s own operator()
    // (deprecated, and only ever sets a plain string message) - this needs a real INSTANCE so
    // ".error" can be attached to it before it becomes the active exception.
    py::register_exception_translator([](std::exception_ptr p) {
        if (!p) {
            return;
        }
        try {
            std::rethrow_exception(p);
        } catch (const EncodeFailure& e) {
            py::object exc = py::reinterpret_steal<py::object>(
                PyObject_CallFunction(encode_error.ptr(), "s", e.what()));
            exc.attr("error") = py::cast(e.code);
            PyErr_SetObject(encode_error.ptr(), exc.ptr());
        } catch (const DecodeFailure& e) {
            py::object exc = py::reinterpret_steal<py::object>(
                PyObject_CallFunction(decode_error.ptr(), "s", e.what()));
            exc.attr("error") = py::cast(e.code);
            PyErr_SetObject(decode_error.ptr(), exc.ptr());
        } catch (const ScanFailure& e) {
            py::object exc =
                py::reinterpret_steal<py::object>(PyObject_CallFunction(scan_error.ptr(), "s", e.what()));
            exc.attr("error") = py::cast(e.code);
            PyErr_SetObject(scan_error.ptr(), exc.ptr());
        }
    });

    // --- enums -----------------------------------------------------------------
    py::enum_<iclforge::ac3::Acmod>(m, "Acmod", "A/52 Table 5.8 audio coding mode")
        .value("kDualMono", iclforge::ac3::Acmod::kDualMono,
               "1+1: two independent programmes (Ch1, Ch2)")
        .value("k1_0", iclforge::ac3::Acmod::k1_0, "C")
        .value("k2_0", iclforge::ac3::Acmod::k2_0, "L, R")
        .value("k3_0", iclforge::ac3::Acmod::k3_0, "L, C, R")
        .value("k2_1", iclforge::ac3::Acmod::k2_1, "L, R, S")
        .value("k3_1", iclforge::ac3::Acmod::k3_1, "L, C, R, S")
        .value("k2_2", iclforge::ac3::Acmod::k2_2, "L, R, Ls, Rs")
        .value("k3_2", iclforge::ac3::Acmod::k3_2, "L, C, R, Ls, Rs");

    // Annex C (ETSI TS 102 366, informative): how a karaoke stream is reproduced.
    py::enum_<iclforge::ac3::KaraokeReproduction>(
        m, "KaraokeReproduction",
        "How an AC-3 karaoke stream (bsmod 7 above 1/0: L, R, a guide melody and one or two "
        "vocals) is reproduced - DecoderConfig(karaoke=...)")
        .value("kOff", iclforge::ac3::KaraokeReproduction::kOff, "The channels as coded (default)")
        .value("kAware", iclforge::ac3::KaraokeReproduction::kAware,
               "C.2.3.1, Table C.2.2: L, C, R with the vocals at the stream's own level")
        .value("kCapable", iclforge::ac3::KaraokeReproduction::kCapable,
               "C.2.3.2, Table C.2.3: the listener's vocals and each part's level");
    py::enum_<iclforge::ac3::KaraokeVocals>(
        m, "KaraokeVocals", "Which vocals are heard under KaraokeReproduction.kCapable")
        .value("kNone", iclforge::ac3::KaraokeVocals::kNone)
        .value("kV1", iclforge::ac3::KaraokeVocals::kV1)
        .value("kV2", iclforge::ac3::KaraokeVocals::kV2)
        .value("kBoth", iclforge::ac3::KaraokeVocals::kBoth);
    m.attr("KARAOKE_MIN_LEVEL_DB") = iclforge::ac3::kKaraokeMinLevelDb;
    m.attr("KARAOKE_MAX_LEVEL_DB") = iclforge::ac3::kKaraokeMaxLevelDb;

    py::enum_<iclforge::ac3::SampleRate>(m, "SampleRate")
        .value("k48000", iclforge::ac3::SampleRate::k48000)
        .value("k44100", iclforge::ac3::SampleRate::k44100)
        .value("k32000", iclforge::ac3::SampleRate::k32000)
        .value("k24000", iclforge::ac3::SampleRate::k24000, "E-AC-3 fscod2 only")
        .value("k22050", iclforge::ac3::SampleRate::k22050, "E-AC-3 fscod2 only")
        .value("k16000", iclforge::ac3::SampleRate::k16000, "E-AC-3 fscod2 only");

    py::enum_<iclforge::ac3::DecodeError>(m, "DecodeError")
        .value("kTruncated", iclforge::ac3::DecodeError::kTruncated)
        .value("kBadSyncWord", iclforge::ac3::DecodeError::kBadSyncWord)
        .value("kBadCrc", iclforge::ac3::DecodeError::kBadCrc)
        .value("kReservedValue", iclforge::ac3::DecodeError::kReservedValue)
        .value("kUnsupported", iclforge::ac3::DecodeError::kUnsupported)
        .value("kInvalidStream", iclforge::ac3::DecodeError::kInvalidStream)
        .value("kNoReferenceTransform", iclforge::ac3::DecodeError::kNoReferenceTransform);

    py::enum_<iclforge::ac3::FrameError>(m, "FrameError")
        .value("kInvalidBitrate", iclforge::ac3::FrameError::kInvalidBitrate)
        .value("kInvalidDialnorm", iclforge::ac3::FrameError::kInvalidDialnorm)
        .value("kInvalidSubstream", iclforge::ac3::FrameError::kInvalidSubstream)
        .value("kInvalidChannelMap", iclforge::ac3::FrameError::kInvalidChannelMap)
        .value("kTooManyChannels", iclforge::ac3::FrameError::kTooManyChannels)
        .value("kInvalidMixLevel", iclforge::ac3::FrameError::kInvalidMixLevel)
        .value("kInvalidBsi", iclforge::ac3::FrameError::kInvalidBsi)
        .value("kInvalidObjectAudio", iclforge::ac3::FrameError::kInvalidObjectAudio);

    py::enum_<iclforge::ac3::eac3::StreamType>(m, "StreamType")
        .value("kIndependent", iclforge::ac3::eac3::StreamType::kIndependent)
        .value("kDependent", iclforge::ac3::eac3::StreamType::kDependent)
        .value("kConvertible", iclforge::ac3::eac3::StreamType::kConvertible);

    // iclforge::ac3::io::StreamKind - Python bindings completeness's scan(). A different question
    // from StreamType above (which frames belong to which E-AC-3 substream role); this is "is the
    // stream AC-3, E-AC-3, or an AC-3 core carrying E-AC-3 dependent extensions" - see
    // iclforge::ac3::io::StreamKind's own header comment for kAc3CoreEac3Extension.
    py::enum_<iclforge::ac3::io::StreamKind>(m, "StreamKind")
        .value("kAc3", iclforge::ac3::io::StreamKind::kAc3)
        .value("kEac3", iclforge::ac3::io::StreamKind::kEac3)
        .value("kAc3CoreEac3Extension", iclforge::ac3::io::StreamKind::kAc3CoreEac3Extension);

    py::enum_<iclforge::ac3::io::ScanError>(m, "ScanError")
        .value("kEmpty", iclforge::ac3::io::ScanError::kEmpty)
        .value("kLostSync", iclforge::ac3::io::ScanError::kLostSync)
        .value("kUnsupportedBsid", iclforge::ac3::io::ScanError::kUnsupportedBsid)
        .value("kReservedValue", iclforge::ac3::io::ScanError::kReservedValue)
        .value("kTruncated", iclforge::ac3::io::ScanError::kTruncated)
        .value("kUnsupportedStructure", iclforge::ac3::io::ScanError::kUnsupportedStructure);

    py::enum_<iclforge::ac3::meta::ProfileId>(m, "ProfileId",
                                    "Conventional Dolby DRC profiles (ac3.profile_for)")
        .value("kFilmStandard", iclforge::ac3::meta::ProfileId::kFilmStandard)
        .value("kFilmLight", iclforge::ac3::meta::ProfileId::kFilmLight)
        .value("kMusicStandard", iclforge::ac3::meta::ProfileId::kMusicStandard)
        .value("kMusicLight", iclforge::ac3::meta::ProfileId::kMusicLight)
        .value("kSpeech", iclforge::ac3::meta::ProfileId::kSpeech);

    py::enum_<iclforge::ac3::meta::CentreMixLevel>(m, "CentreMixLevel")
        .value("kMinus3dB", iclforge::ac3::meta::CentreMixLevel::kMinus3dB)
        .value("kMinus4_5dB", iclforge::ac3::meta::CentreMixLevel::kMinus4_5dB)
        .value("kMinus6dB", iclforge::ac3::meta::CentreMixLevel::kMinus6dB);

    py::enum_<iclforge::ac3::meta::SurroundMixLevel>(m, "SurroundMixLevel")
        .value("kMinus3dB", iclforge::ac3::meta::SurroundMixLevel::kMinus3dB)
        .value("kMinus6dB", iclforge::ac3::meta::SurroundMixLevel::kMinus6dB)
        .value("kSilent", iclforge::ac3::meta::SurroundMixLevel::kSilent);

    // --- free functions ----------------------------------------------------
    m.def("fullbw_channel_count", &iclforge::ac3::fullbw_channel_count, py::arg("acmod"));
    m.def("sample_rate_hz", &iclforge::ac3::sample_rate_hz, py::arg("sample_rate"));
    // Three overloads of the same C++ name now (iclforge::ac3::describe(DecodeError),
    // iclforge::ac3::describe(FrameError) since AP2's FrameError::describe(), and
    // iclforge::ac3::describe(DiagnosticEvent), decoder diagnostics describe()'s ac3/decoder/diagnostics.hpp) -
    // &iclforge::ac3::describe alone is ambiguous, so each bound overload is cast to its own
    // function-pointer type. DiagnosticEvent's overload is not surfaced to Python at
    // all (see docs/library/python-api.md's "What isn't exposed").
    m.def("describe",
          static_cast<std::string_view (*)(iclforge::ac3::DecodeError)>(&iclforge::ac3::describe),
          py::arg("error"), "Text for a DecodeError value");
    m.def("describe",
          static_cast<std::string_view (*)(iclforge::ac3::FrameError)>(&iclforge::ac3::describe),
          py::arg("error"), "Text for a FrameError value");
    m.def(
        "describe",
        [](iclforge::ac3::io::ScanError e) { return std::string(iclforge::ac3::io::describe(e)); },
        py::arg("error"), "Text for a ScanError value");
    m.def(
        "profile_for",
        [](iclforge::ac3::meta::ProfileId id) { return iclforge::ac3::meta::profile(id); },
        py::arg("id"), "The ac3.Profile for one of the conventional ac3.ProfileId presets");
    m.def(
        "profile_name",
        [](iclforge::ac3::meta::ProfileId id) {
            return std::string(iclforge::ac3::meta::profile_name(id));
        },
        py::arg("id"));

    m.def(
        "split_frames",
        [](const py::buffer& stream) {
            const auto bytes = to_bytes(stream);
            const auto result = iclforge::ac3::split_frames(bytes);
            if (!result) {
                throw DecodeFailure(result.error());
            }
            py::list out;
            for (const auto frame : *result) {
                out.append(py::bytes(reinterpret_cast<const char*>(frame.data()), frame.size()));
            }
            return out;
        },
        py::arg("stream"), "Split a raw AC-3/E-AC-3 elementary stream into individual syncframes");

    m.def(
        "split_access_units",
        [](const py::buffer& stream) {
            const auto bytes = to_bytes(stream);
            const auto result = iclforge::ac3::split_access_units(bytes);
            if (!result) {
                throw DecodeFailure(result.error());
            }
            py::list out;
            for (const auto unit : *result) {
                out.append(py::bytes(reinterpret_cast<const char*>(unit.data()), unit.size()));
            }
            return out;
        },
        py::arg("stream"),
        "Group an E-AC-3 elementary stream's syncframes into access units "
        "(Eac3Decoder.decode_access_unit's own input shape)");

    m.def(
        "stream_bsid",
        [](const py::buffer& frame) {
            const auto bytes = to_bytes(frame);
            const auto result = iclforge::ac3::stream_bsid(bytes);
            if (!result) {
                throw DecodeFailure(result.error());
            }
            return *result;
        },
        py::arg("frame"));

    // --- scan() and friends (Python bindings completeness) - iclforge::ac3::io/elementary.hpp -------------------------
    py::class_<iclforge::ac3::io::SubstreamService>(
        m, "SubstreamService",
        "One associated independent substream's own bed, as ScannedStream.associated_substreams "
        "reports it for the MPEG-TS/ATSC registry descriptors.")
        .def_readonly("present", &iclforge::ac3::io::SubstreamService::present)
        .def_readonly("bsmod", &iclforge::ac3::io::SubstreamService::bsmod)
        .def_readonly("bsmod_present", &iclforge::ac3::io::SubstreamService::bsmod_present)
        .def_readonly("acmod", &iclforge::ac3::io::SubstreamService::acmod)
        .def_readonly("lfe", &iclforge::ac3::io::SubstreamService::lfe)
        .def_readonly("mix_metadata", &iclforge::ac3::io::SubstreamService::mix_metadata);

    py::class_<iclforge::ac3::io::FrameHeader>(
        m, "FrameHeader",
        "One syncframe's bit stream information, read without decoding any audio - "
        "read_frame_header()'s own return type.")
        .def_readonly("kind", &iclforge::ac3::io::FrameHeader::kind)
        .def_readonly("bytes", &iclforge::ac3::io::FrameHeader::bytes)
        .def_readonly("bsid", &iclforge::ac3::io::FrameHeader::bsid)
        .def_readonly("bsmod", &iclforge::ac3::io::FrameHeader::bsmod)
        .def_readonly("bsmod_present", &iclforge::ac3::io::FrameHeader::bsmod_present)
        .def_readonly("dsurmod", &iclforge::ac3::io::FrameHeader::dsurmod)
        .def_readonly("sample_rate", &iclforge::ac3::io::FrameHeader::sample_rate)
        .def_readonly("acmod", &iclforge::ac3::io::FrameHeader::acmod)
        .def_readonly("lfe", &iclforge::ac3::io::FrameHeader::lfe)
        .def_readonly("dialnorm", &iclforge::ac3::io::FrameHeader::dialnorm)
        .def_readonly("compr", &iclforge::ac3::io::FrameHeader::compr)
        .def_readonly("dialnorm2", &iclforge::ac3::io::FrameHeader::dialnorm2)
        .def_readonly("compr2", &iclforge::ac3::io::FrameHeader::compr2)
        .def_readonly("strmtyp", &iclforge::ac3::io::FrameHeader::strmtyp)
        .def_readonly("substreamid", &iclforge::ac3::io::FrameHeader::substreamid)
        .def_readonly("numblkscod", &iclforge::ac3::io::FrameHeader::numblkscod)
        .def_readonly("reduced_rate", &iclforge::ac3::io::FrameHeader::reduced_rate)
        .def_readonly("chanmap", &iclforge::ac3::io::FrameHeader::chanmap)
        .def_readonly("oba_complexity_index", &iclforge::ac3::io::FrameHeader::oba_complexity_index)
        .def_readonly("mix_metadata", &iclforge::ac3::io::FrameHeader::mix_metadata)
        .def_readonly("bit_rate_code", &iclforge::ac3::io::FrameHeader::bit_rate_code)
        .def_readonly("bitrate_kbps", &iclforge::ac3::io::FrameHeader::bitrate_kbps)
        .def_property_readonly("coded_channels", &iclforge::ac3::io::FrameHeader::coded_channels);

    py::class_<iclforge::ac3::io::AccessUnitTiming>(
        m, "AccessUnitTiming",
        "Where one access unit starts and how long it lasts - access_unit_timing()'s own return "
        "type. The integer accessors avoid the drift a running sum of per-frame durations would "
        "have, by always computing from the absolute sample position.")
        .def_readonly("start_sample", &iclforge::ac3::io::AccessUnitTiming::start_sample)
        .def_readonly("duration_samples", &iclforge::ac3::io::AccessUnitTiming::duration_samples)
        .def_readonly("sample_rate", &iclforge::ac3::io::AccessUnitTiming::sample_rate)
        .def_property_readonly("start_seconds", &iclforge::ac3::io::AccessUnitTiming::start_seconds)
        .def_property_readonly("duration_seconds",
                               &iclforge::ac3::io::AccessUnitTiming::duration_seconds)
        .def("start_in_timescale", &iclforge::ac3::io::AccessUnitTiming::start_in_timescale,
             py::arg("timescale"))
        .def("duration_in_timescale", &iclforge::ac3::io::AccessUnitTiming::duration_in_timescale,
             py::arg("timescale"));

    py::class_<ScanProgrammeInfo>(
        m, "ScannedProgramme",
        "One programme scan() found: an independent substream (or, for StreamKind."
        "kAc3CoreEac3Extension, the AC-3 core standing in for one) plus the dependents that "
        "extend it, across every frame period the stream covers.")
        .def_readonly("substreamid", &ScanProgrammeInfo::substreamid)
        .def_readonly("acmod", &ScanProgrammeInfo::acmod)
        .def_readonly("lfe", &ScanProgrammeInfo::lfe)
        .def_readonly("channels", &ScanProgrammeInfo::channels)
        .def_readonly("bsid", &ScanProgrammeInfo::bsid)
        .def_readonly("bsmod", &ScanProgrammeInfo::bsmod)
        .def_readonly("substreams_per_unit", &ScanProgrammeInfo::substreams_per_unit)
        .def_readonly("oba_complexity_index", &ScanProgrammeInfo::oba_complexity_index)
        .def_readonly("access_units", &ScanProgrammeInfo::access_units,
                       "This programme's access units, in stream order, each the independent "
                       "substream's bytes followed immediately by its dependents' - the input "
                       "shape Eac3Decoder.decode_access_unit expects.");

    py::class_<ScanResult>(
        m, "ScannedStream",
        "What scan() learns about an elementary stream without decoding any audio - shape, "
        "channel layout, every programme, and the raw syntax values a container muxer needs "
        "(see iclforge::ac3::io::ScannedStream's own header comment). Every scalar field below "
        "describes "
        "the FIRST (or only) programme; see `programmes` for the rest.")
        .def_readonly("kind", &ScanResult::kind)
        .def_readonly("sample_rate", &ScanResult::sample_rate)
        .def_readonly("acmod", &ScanResult::acmod)
        .def_readonly("lfe", &ScanResult::lfe)
        .def_readonly("channels", &ScanResult::channels)
        .def_readonly("access_units", &ScanResult::access_units,
                      "The first programme's access units - split_access_units's own input, "
                      "already split for you.")
        .def_readonly("access_unit_samples", &ScanResult::access_unit_samples)
        .def_readonly("substreams_per_unit", &ScanResult::substreams_per_unit)
        .def_readonly("programmes", &ScanResult::programmes)
        .def_readonly("bsid", &ScanResult::bsid)
        .def_readonly("bsmod", &ScanResult::bsmod)
        .def_readonly("bit_rate_code", &ScanResult::bit_rate_code)
        .def_readonly("oba_complexity_index", &ScanResult::oba_complexity_index)
        .def_readonly("bsmod_present", &ScanResult::bsmod_present)
        .def_readonly("dsurmod", &ScanResult::dsurmod)
        .def_readonly("mix_metadata", &ScanResult::mix_metadata)
        .def_readonly("independent_substreams", &ScanResult::independent_substreams)
        .def_readonly("associated_substreams", &ScanResult::associated_substreams)
        .def_readonly("channel_map", &ScanResult::channel_map);

    m.def(
        "read_frame_header",
        [](const py::buffer& at) {
            const auto bytes = to_bytes(at);
            const auto result = iclforge::ac3::io::read_frame_header(bytes);
            if (!result) {
                throw ScanFailure(result.error());
            }
            return *result;
        },
        py::arg("at"),
        "The header of the syncframe starting at `at` - `at` must begin with a sync word and "
        "hold at least the whole of bsi; it may be longer, same contract as iclforge::ac3::io::"
        "read_frame_header.");

    m.def(
        "scan",
        [](const py::buffer& stream) {
            const auto bytes = to_bytes(stream);
            const auto result = iclforge::ac3::io::scan(bytes);
            if (!result) {
                throw ScanFailure(result.error());
            }
            return to_scan_result(*result);
        },
        py::arg("stream"),
        "Read an AC-3/E-AC-3 elementary stream's shape - access units, channel layout, every "
        "programme - without decoding any audio.");

    m.def(
        "access_unit_timing",
        [](const ScanResult& s, std::size_t index) {
            return iclforge::ac3::io::access_unit_timing(timing_view(s), index);
        },
        py::arg("stream"), py::arg("index"), "Access unit `index`'s own timing, or None past the end.");
    m.def(
        "stream_duration_samples",
        [](const ScanResult& s) {
            return iclforge::ac3::io::stream_duration_samples(timing_view(s));
        },
        py::arg("stream"));
    m.def(
        "stream_duration_seconds",
        [](const ScanResult& s) {
            return iclforge::ac3::io::stream_duration_seconds(timing_view(s));
        },
        py::arg("stream"));
    m.def(
        "access_unit_at_sample",
        [](const ScanResult& s, std::uint64_t sample) {
            return iclforge::ac3::io::access_unit_at_sample(timing_view(s), sample);
        },
        py::arg("stream"), py::arg("sample"),
        "The access unit covering `sample`, or None past the end of the stream.");
    m.def(
        "access_unit_at_seconds",
        [](const ScanResult& s, double seconds) {
            return iclforge::ac3::io::access_unit_at_seconds(timing_view(s), seconds);
        },
        py::arg("stream"), py::arg("seconds"), "Same question as access_unit_at_sample, in seconds.");
    m.def(
        "uniform_access_unit_samples",
        [](const ScanResult& s) {
            return iclforge::ac3::io::uniform_access_unit_samples(timing_view(s));
        },
        py::arg("stream"),
        "The one access-unit length every unit in the stream shares, or None when they differ.");

    // --- plain data types (kwargs-constructible where a caller builds one) -------------------
    // --- latency (bare-metal probe harness) ---------------------------------------------
    py::class_<iclforge::ac3::LatencyBudget>(
        m, "LatencyBudget",
        "Algorithmic delay of an encode->decode chain, in samples at the coded rate. "
        "frame_samples is the encoder's input granularity; transform_samples is the "
        "MDCT/IMDCT overlap and the one term that is a sample-domain shift (decoded sample "
        "k is input sample k - transform_samples); lookahead_samples is input needed beyond "
        "the frame being coded (zero throughout this library); holdback_samples is the "
        "E-AC-3 §3.7 decoder hold-back.")
        .def_readonly("frame_samples", &iclforge::ac3::LatencyBudget::frame_samples)
        .def_readonly("transform_samples", &iclforge::ac3::LatencyBudget::transform_samples)
        .def_readonly("lookahead_samples", &iclforge::ac3::LatencyBudget::lookahead_samples)
        .def_readonly("holdback_samples", &iclforge::ac3::LatencyBudget::holdback_samples)
        .def_property_readonly("total_samples", &iclforge::ac3::LatencyBudget::total_samples)
        .def(
            "milliseconds",
            [](const iclforge::ac3::LatencyBudget& self, iclforge::ac3::SampleRate sample_rate) {
                return iclforge::ac3::latency_ms(self, sample_rate);
            },
            py::arg("sample_rate"), "total_samples at the given coded rate, in milliseconds")
        .def("__repr__", [](const iclforge::ac3::LatencyBudget& b) {
            return "LatencyBudget(frame=" + std::to_string(b.frame_samples) +
                   ", transform=" + std::to_string(b.transform_samples) +
                   ", lookahead=" + std::to_string(b.lookahead_samples) +
                   ", holdback=" + std::to_string(b.holdback_samples) +
                   ", total=" + std::to_string(b.total_samples()) + ")";
        });

    py::class_<iclforge::ac3::meta::Profile>(m, "Profile",
                                             "A/52 §7.7 DRC compression characteristic")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac3::meta::Profile>(std::move(kwargs))
                .field("null_low_db", &iclforge::ac3::meta::Profile::null_low_db)
                .field("null_high_db", &iclforge::ac3::meta::Profile::null_high_db)
                .field("boost_ratio", &iclforge::ac3::meta::Profile::boost_ratio)
                .field("max_boost_db", &iclforge::ac3::meta::Profile::max_boost_db)
                .field("early_cut_ratio", &iclforge::ac3::meta::Profile::early_cut_ratio)
                .field("early_cut_end_db", &iclforge::ac3::meta::Profile::early_cut_end_db)
                .field("cut_ratio", &iclforge::ac3::meta::Profile::cut_ratio)
                .field("max_cut_db", &iclforge::ac3::meta::Profile::max_cut_db)
                .field("attack_ms", &iclforge::ac3::meta::Profile::attack_ms)
                .field("release_ms", &iclforge::ac3::meta::Profile::release_ms)
                .finish();
        }))
        .def_readwrite("null_low_db", &iclforge::ac3::meta::Profile::null_low_db)
        .def_readwrite("null_high_db", &iclforge::ac3::meta::Profile::null_high_db)
        .def_readwrite("boost_ratio", &iclforge::ac3::meta::Profile::boost_ratio)
        .def_readwrite("max_boost_db", &iclforge::ac3::meta::Profile::max_boost_db)
        .def_readwrite("early_cut_ratio", &iclforge::ac3::meta::Profile::early_cut_ratio)
        .def_readwrite("early_cut_end_db", &iclforge::ac3::meta::Profile::early_cut_end_db)
        .def_readwrite("cut_ratio", &iclforge::ac3::meta::Profile::cut_ratio)
        .def_readwrite("max_cut_db", &iclforge::ac3::meta::Profile::max_cut_db)
        .def_readwrite("attack_ms", &iclforge::ac3::meta::Profile::attack_ms)
        .def_readwrite("release_ms", &iclforge::ac3::meta::Profile::release_ms);

    py::class_<iclforge::ac3::meta::HeavyConfig>(m, "HeavyConfig",
                                                 "A/52 §7.7.2 heavy compression (RF mode)")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac3::meta::HeavyConfig>(std::move(kwargs))
                .field("dialogue_target_dbfs",
                       &iclforge::ac3::meta::HeavyConfig::dialogue_target_dbfs)
                .field("peak_ceiling_dbfs", &iclforge::ac3::meta::HeavyConfig::peak_ceiling_dbfs)
                .field("release_db_per_second",
                       &iclforge::ac3::meta::HeavyConfig::release_db_per_second)
                .finish();
        }))
        .def_readwrite("dialogue_target_dbfs",
                       &iclforge::ac3::meta::HeavyConfig::dialogue_target_dbfs)
        .def_readwrite("peak_ceiling_dbfs", &iclforge::ac3::meta::HeavyConfig::peak_ceiling_dbfs)
        .def_readwrite("release_db_per_second",
                       &iclforge::ac3::meta::HeavyConfig::release_db_per_second);

    py::class_<iclforge::objects::oba::Position>(m, "Position",
                                                 "Room-anchored object position (§4.2.1)")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::objects::oba::Position>(std::move(kwargs))
                .field("x", &iclforge::objects::oba::Position::x)
                .field("y", &iclforge::objects::oba::Position::y)
                .field("z", &iclforge::objects::oba::Position::z)
                .finish();
        }))
        .def_readwrite("x", &iclforge::objects::oba::Position::x)
        .def_readwrite("y", &iclforge::objects::oba::Position::y)
        .def_readwrite("z", &iclforge::objects::oba::Position::z)
        .def("__repr__", [](const iclforge::objects::oba::Position& p) {
            return "Position(x=" + std::to_string(p.x) + ", y=" + std::to_string(p.y) +
                   ", z=" + std::to_string(p.z) + ")";
        });

    py::class_<iclforge::objects::oba::ObjectPlacement>(m, "ObjectPlacement",
                                          "One object's placement for one frame")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::objects::oba::ObjectPlacement>(std::move(kwargs))
                .field("position", &iclforge::objects::oba::ObjectPlacement::position)
                .field("gain", &iclforge::objects::oba::ObjectPlacement::gain)
                .field("lfe_send", &iclforge::objects::oba::ObjectPlacement::lfe_send)
                .finish();
        }))
        .def_readwrite("position", &iclforge::objects::oba::ObjectPlacement::position)
        .def_readwrite("gain", &iclforge::objects::oba::ObjectPlacement::gain)
        .def_readwrite("lfe_send", &iclforge::objects::oba::ObjectPlacement::lfe_send);

    py::class_<iclforge::objects::oba::DynamicObject>(m, "DynamicObject",
                                             "A decoded object's position and gain")
        .def_readonly("position", &iclforge::objects::oba::DynamicObject::position)
        .def_readonly("gain_db", &iclforge::objects::oba::DynamicObject::gain_db);

    py::class_<iclforge::objects::oba::Program>(m, "Program", "OAMD programme shape (§5.6)")
        .def_readonly("dynamic_only", &iclforge::objects::oba::Program::dynamic_only)
        .def_readonly("lfe", &iclforge::objects::oba::Program::lfe)
        .def_readonly("bed", &iclforge::objects::oba::Program::bed)
        .def_readonly("dynamic_objects", &iclforge::objects::oba::Program::dynamic_objects);

    py::class_<iclforge::objects::oba::DecodedProgram>(m, "DecodedProgram",
                                         "Decoded OAMD: programme shape plus every object")
        .def_readonly("program", &iclforge::objects::oba::DecodedProgram::program)
        .def_readonly("objects", &iclforge::objects::oba::DecodedProgram::objects);

    // The types that the configurations and the decoded frames below have members of.
    iclforge::python::register_metadata(m);

    // --- encoder -------------------------------------------------------------
    py::class_<iclforge::ac3::EncoderConfig>(m, "EncoderConfig")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac3::EncoderConfig>(std::move(kwargs))
                .field("sample_rate", &iclforge::ac3::EncoderConfig::sample_rate)
                .field("bitrate_kbps", &iclforge::ac3::EncoderConfig::bitrate_kbps)
                .field("dialnorm", &iclforge::ac3::EncoderConfig::dialnorm)
                .field("dialnorm2", &iclforge::ac3::EncoderConfig::dialnorm2)
                .field("chbwcod", &iclforge::ac3::EncoderConfig::chbwcod)
                .field("acmod", &iclforge::ac3::EncoderConfig::acmod)
                .field("lfe", &iclforge::ac3::EncoderConfig::lfe)
                .field("coupling", &iclforge::ac3::EncoderConfig::coupling)
                .field("cplbegf", &iclforge::ac3::EncoderConfig::cplbegf)
                .field("cplendf", &iclforge::ac3::EncoderConfig::cplendf)
                .field("fast_mdct", &iclforge::ac3::EncoderConfig::fast_mdct)
                .field("drc", &iclforge::ac3::EncoderConfig::drc)
                .field("heavy", &iclforge::ac3::EncoderConfig::heavy)
                .field("drc2", &iclforge::ac3::EncoderConfig::drc2)
                .field("heavy2", &iclforge::ac3::EncoderConfig::heavy2)
                .field("cmixlev", &iclforge::ac3::EncoderConfig::cmixlev)
                .field("surmixlev", &iclforge::ac3::EncoderConfig::surmixlev)
                .field("fgaincod", &iclforge::ac3::EncoderConfig::fgaincod)
                .field("dither", &iclforge::ac3::EncoderConfig::dither)
                .field("delta_allocation", &iclforge::ac3::EncoderConfig::delta_allocation)
                .field("info", &iclforge::ac3::EncoderConfig::info)
                .field("alternate_bsi", &iclforge::ac3::EncoderConfig::alternate_bsi)
                .field("search", &iclforge::ac3::EncoderConfig::search)
                .finish();
        }))
        .def_readwrite("sample_rate", &iclforge::ac3::EncoderConfig::sample_rate)
        .def_readwrite("bitrate_kbps", &iclforge::ac3::EncoderConfig::bitrate_kbps)
        .def_readwrite("dialnorm", &iclforge::ac3::EncoderConfig::dialnorm)
        .def_readwrite("dialnorm2", &iclforge::ac3::EncoderConfig::dialnorm2)
        .def_readwrite("chbwcod", &iclforge::ac3::EncoderConfig::chbwcod)
        .def_readwrite("acmod", &iclforge::ac3::EncoderConfig::acmod)
        .def_readwrite("lfe", &iclforge::ac3::EncoderConfig::lfe)
        .def_readwrite("coupling", &iclforge::ac3::EncoderConfig::coupling)
        .def_readwrite("cplbegf", &iclforge::ac3::EncoderConfig::cplbegf)
        .def_readwrite("cplendf", &iclforge::ac3::EncoderConfig::cplendf)
        .def_readwrite("fast_mdct", &iclforge::ac3::EncoderConfig::fast_mdct)
        .def_readwrite("drc", &iclforge::ac3::EncoderConfig::drc)
        .def_readwrite("heavy", &iclforge::ac3::EncoderConfig::heavy)
        .def_readwrite("drc2", &iclforge::ac3::EncoderConfig::drc2)
        .def_readwrite("heavy2", &iclforge::ac3::EncoderConfig::heavy2)
        .def_readwrite("cmixlev", &iclforge::ac3::EncoderConfig::cmixlev)
        .def_readwrite("surmixlev", &iclforge::ac3::EncoderConfig::surmixlev)
        .def_readwrite("fgaincod", &iclforge::ac3::EncoderConfig::fgaincod)
        .def_readwrite("dither", &iclforge::ac3::EncoderConfig::dither)
        .def_readwrite("delta_allocation", &iclforge::ac3::EncoderConfig::delta_allocation)
        .def_readwrite("info", &iclforge::ac3::EncoderConfig::info)
        .def_readwrite("alternate_bsi", &iclforge::ac3::EncoderConfig::alternate_bsi)
        .def_readwrite("search", &iclforge::ac3::EncoderConfig::search);

    py::class_<iclforge::ac3::FrameEncoder>(m, "FrameEncoder")
        .def(py::init<const iclforge::ac3::EncoderConfig&>(), py::arg("config"))
        .def(
            "encode_frame",
            [](iclforge::ac3::FrameEncoder& self, const py::object& channels) {
                auto views = extract_channel_views(channels, static_cast<std::size_t>(iclforge::ac3::kSamplesPerFrame));
                if (views.spans.size() != static_cast<std::size_t>(self.channel_count())) {
                    throw py::value_error("expected " + std::to_string(self.channel_count()) +
                                          " channels (self.channel_count), got " +
                                          std::to_string(views.spans.size()));
                }
                std::vector<std::byte> bytes;
                {
                    py::gil_scoped_release release;
                    auto result = self.encode_frame(views.spans);
                    if (!result) {
                        throw EncodeFailure(result.error());
                    }
                    bytes = std::move(*result);
                }
                return py::bytes(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            },
            py::arg("channels"),
            "channels: a 2-D (n_channels, ac3.SAMPLES_PER_FRAME) array, or a sequence of 1-D "
            "float arrays of that length - AC-3 channel order (LFE last). Zero-copy when the "
            "array(s) are already contiguous float32; don't mutate them from another thread "
            "while this call is in flight (the GIL is released for the encode itself). Returns "
            "one syncframe as bytes.")
        .def_property_readonly("config", &iclforge::ac3::FrameEncoder::config)
        .def_property_readonly("channel_count", &iclforge::ac3::FrameEncoder::channel_count)
        .def_property_readonly("latency", &iclforge::ac3::FrameEncoder::latency)
        .def_property_readonly("latency_samples", &iclforge::ac3::FrameEncoder::latency_samples);

    // --- research trace export (iclforge::ac3::verify)
    // --------------------- The encoder/decoder mirror trace (ac3/verify/mirror.hpp,
    // .../eac3_mirror.hpp), added for the in-repo self-check, exported here in a form a caller
    // doing codec research can put in a DataFrame: per-frame bap, exponent, SNR-offset and
    // masking-curve values. FrameTrace/Eac3AccessUnitTrace are opaque handles
    // - construct one, pass it to DecoderConfig(trace=...)/(eac3_trace=...), decode,
    // then read it back out with trace_to_csv/trace_to_json_lines below. See
    // ac3/verify/trace_export.hpp for the row schema (frame, substream, block,
    // stream, kind, index, value) and why there is no direct Parquet writer here -
    // pandas.read_csv(...)/pandas.read_json(..., lines=True) then .to_parquet() is
    // the intended route, so Python's own, more complete Parquet support is used
    // rather than a second one grown in this library for one export path.
    py::module_ verify_module = m.def_submodule(
        "verify",
        "iclforge::ac3::verify - the encoder/decoder mirror trace and its research export "
        "(research trace export).");

    py::class_<iclforge::ac3::verify::FrameTrace>(
        verify_module, "FrameTrace",
        "Caller-owned AC-3 decode trace. Pass to DecoderConfig(trace=...); after "
        "FrameDecoder.decode_frame it holds exponents/bap/mask/snr_offset per block per "
        "stream, read back with trace_to_csv/trace_to_json_lines.")
        .def(py::init<>());

    py::class_<iclforge::ac3::verify::Eac3AccessUnitTrace>(
        verify_module, "Eac3AccessUnitTrace",
        "Caller-owned E-AC-3 decode trace, the counterpart of FrameTrace. Pass to "
        "DecoderConfig(eac3_trace=...); after Eac3Decoder.decode_substream it holds one "
        "substream's worth of exponents/bap/mask/snr_offset per block per stream.")
        .def(py::init<>());

    verify_module.def("trace_csv_header", &iclforge::ac3::verify::trace_csv_header,
                      "\"frame,substream,block,stream,kind,index,value\\n\" - write once, "
                      "before the first trace_to_csv row, for a self-describing file.");

    verify_module.def(
        "trace_to_csv",
        [](const iclforge::ac3::verify::FrameTrace& trace, std::uint64_t frame_index) {
            std::string out;
            iclforge::ac3::verify::append_trace_csv(trace, frame_index, out);
            return out;
        },
        py::arg("trace"), py::arg("frame_index"),
        "One AC-3 frame's trace as CSV rows (no header - see trace_csv_header()).");
    verify_module.def(
        "trace_to_csv",
        [](const iclforge::ac3::verify::Eac3AccessUnitTrace& trace, std::uint64_t frame_index) {
            std::string out;
            iclforge::ac3::verify::append_trace_csv(trace, frame_index, out);
            return out;
        },
        py::arg("trace"), py::arg("frame_index"),
        "One E-AC-3 access unit's trace as CSV rows (no header - see trace_csv_header()).");

    verify_module.def(
        "trace_to_json_lines",
        [](const iclforge::ac3::verify::FrameTrace& trace, std::uint64_t frame_index) {
            std::string out;
            iclforge::ac3::verify::append_trace_json_lines(trace, frame_index, out);
            return out;
        },
        py::arg("trace"), py::arg("frame_index"),
        "One AC-3 frame's trace as JSON Lines - the same rows trace_to_csv writes, one "
        "compact JSON object per line.");
    verify_module.def(
        "trace_to_json_lines",
        [](const iclforge::ac3::verify::Eac3AccessUnitTrace& trace, std::uint64_t frame_index) {
            std::string out;
            iclforge::ac3::verify::append_trace_json_lines(trace, frame_index, out);
            return out;
        },
        py::arg("trace"), py::arg("frame_index"), "One E-AC-3 access unit's trace as JSON Lines.");

    // --- decoder ---------------------------------------------------------------
    py::class_<iclforge::ac3::DecoderConfig>(m, "DecoderConfig")
        .def(py::init([](py::kwargs kwargs) {
            // trace/eac3_trace (research trace export) hold pointers into caller-owned
            // ac3.verify.FrameTrace/Eac3AccessUnitTrace objects, not a shape
            // KwargBinder's generic value-member field() handles - popped by
            // hand before the rest goes through it exactly as before, so
            // finish()'s unexpected-keyword check never sees them and does
            // not reject them as unknown.
            py::object trace_obj = kwargs.attr("pop")("trace", py::none());
            py::object eac3_trace_obj = kwargs.attr("pop")("eac3_trace", py::none());
            // The karaoke choice lives in the config's output stage, which KwargBinder's
            // direct-member fields cannot reach: popped by hand, as the traces are. The levels
            // are dB against Table C.2.3 (iclforge::ac3::karaoke_gain_from_db).
            py::object karaoke_obj = kwargs.attr("pop")("karaoke", py::none());
            py::object vocals_obj = kwargs.attr("pop")("karaoke_vocals", py::none());
            py::object melody_obj = kwargs.attr("pop")("karaoke_melody_db", py::none());
            py::object vocal1_obj = kwargs.attr("pop")("karaoke_vocal1_db", py::none());
            py::object vocal2_obj = kwargs.attr("pop")("karaoke_vocal2_db", py::none());
            iclforge::ac3::DecoderConfig config =
                KwargBinder<iclforge::ac3::DecoderConfig>(std::move(kwargs))
                    .field("drc_scale", &iclforge::ac3::DecoderConfig::drc_scale)
                    .field("heavy_compression", &iclforge::ac3::DecoderConfig::heavy_compression)
                    .field("output", &iclforge::ac3::DecoderConfig::output)
                    .field("drc_boost_scale", &iclforge::ac3::DecoderConfig::drc_boost_scale)
                    .field("fast_imdct", &iclforge::ac3::DecoderConfig::fast_imdct)
                    .field("fast_mdct", &iclforge::ac3::DecoderConfig::fast_mdct)
                    .field("concealment", &iclforge::ac3::DecoderConfig::concealment)
                    .field("joc_domain", &iclforge::ac3::DecoderConfig::joc_domain)
                    .field("programme", &iclforge::ac3::DecoderConfig::programme)
                    .field("skip_reconstruction",
                           &iclforge::ac3::DecoderConfig::skip_reconstruction)
                    .field("skip_object_reconstruction",
                           &iclforge::ac3::DecoderConfig::skip_object_reconstruction)
                    .finish();
            if (!karaoke_obj.is_none()) {
                config.output.karaoke = karaoke_obj.cast<iclforge::ac3::KaraokeReproduction>();
            }
            if (!vocals_obj.is_none()) {
                config.output.karaoke_vocals = vocals_obj.cast<iclforge::ac3::KaraokeVocals>();
            }
            if (!melody_obj.is_none()) {
                config.output.karaoke_melody_gain =
                    iclforge::ac3::karaoke_gain_from_db(melody_obj.cast<double>());
            }
            if (!vocal1_obj.is_none()) {
                config.output.karaoke_vocal1_gain =
                    iclforge::ac3::karaoke_gain_from_db(vocal1_obj.cast<double>());
            }
            if (!vocal2_obj.is_none()) {
                config.output.karaoke_vocal2_gain =
                    iclforge::ac3::karaoke_gain_from_db(vocal2_obj.cast<double>());
            }
            if (!trace_obj.is_none()) {
                config.trace = trace_obj.cast<iclforge::ac3::verify::FrameTrace*>();
            }
            if (!eac3_trace_obj.is_none()) {
                config.eac3_trace =
                    eac3_trace_obj.cast<iclforge::ac3::verify::Eac3AccessUnitTrace*>();
            }
            return config;
        }))
        .def_readwrite("drc_scale", &iclforge::ac3::DecoderConfig::drc_scale)
        .def_readwrite("heavy_compression", &iclforge::ac3::DecoderConfig::heavy_compression)
        .def_readwrite("output", &iclforge::ac3::DecoderConfig::output,
                       "The downmix, the operating mode and the dialogue level (OutputConfig). "
                       "The five karaoke fields below are also a part of it, so set them after "
                       "this one.")
        .def_readwrite("drc_boost_scale", &iclforge::ac3::DecoderConfig::drc_boost_scale)
        .def_readwrite("fast_imdct", &iclforge::ac3::DecoderConfig::fast_imdct)
        .def_readwrite("fast_mdct", &iclforge::ac3::DecoderConfig::fast_mdct)
        .def_readwrite("concealment", &iclforge::ac3::DecoderConfig::concealment)
        .def_readwrite("joc_domain", &iclforge::ac3::DecoderConfig::joc_domain)
        .def_readwrite("programme", &iclforge::ac3::DecoderConfig::programme)
        .def_readwrite("skip_reconstruction", &iclforge::ac3::DecoderConfig::skip_reconstruction)
        .def_readwrite("skip_object_reconstruction",
                       &iclforge::ac3::DecoderConfig::skip_object_reconstruction)
        .def_property(
            "karaoke", [](const iclforge::ac3::DecoderConfig& c) { return c.output.karaoke; },
            [](iclforge::ac3::DecoderConfig& c, iclforge::ac3::KaraokeReproduction value) {
                c.output.karaoke = value;
            },
            "Annex C's karaoke reproduction (KaraokeReproduction): kOff plays the coded "
            "channels, kAware the karaoke-aware decoder's L, C, R and kCapable the capable "
            "decoder's, with karaoke_vocals and the levels. Ignored for a frame that is not "
            "karaoke. Eac3Decoder applies it to a programme of one substream without objects.")
        .def_property(
            "karaoke_vocals",
            [](const iclforge::ac3::DecoderConfig& c) { return c.output.karaoke_vocals; },
            [](iclforge::ac3::DecoderConfig& c, iclforge::ac3::KaraokeVocals value) {
                c.output.karaoke_vocals = value;
            },
            "Which vocals the listener hears under kCapable (KaraokeVocals).")
        .def_property(
            "karaoke_melody_db",
            [](const iclforge::ac3::DecoderConfig& c) {
                return karaoke_db_of(c.output.karaoke_melody_gain);
            },
            [](iclforge::ac3::DecoderConfig& c, double db) {
                c.output.karaoke_melody_gain = iclforge::ac3::karaoke_gain_from_db(db);
            },
            "The guide melody's level against Table C.2.3, in dB, under kCapable: 0 is the "
            "table bit for bit, KARAOKE_MIN_LEVEL_DB (-24) is off and KARAOKE_MAX_LEVEL_DB "
            "(12) the top. A value outside the span is held to it; one that is not a number "
            "is 0 dB.")
        .def_property(
            "karaoke_vocal1_db",
            [](const iclforge::ac3::DecoderConfig& c) {
                return karaoke_db_of(c.output.karaoke_vocal1_gain);
            },
            [](iclforge::ac3::DecoderConfig& c, double db) {
                c.output.karaoke_vocal1_gain = iclforge::ac3::karaoke_gain_from_db(db);
            },
            "V1's level, as karaoke_melody_db.")
        .def_property(
            "karaoke_vocal2_db",
            [](const iclforge::ac3::DecoderConfig& c) {
                return karaoke_db_of(c.output.karaoke_vocal2_gain);
            },
            [](iclforge::ac3::DecoderConfig& c, double db) {
                c.output.karaoke_vocal2_gain = iclforge::ac3::karaoke_gain_from_db(db);
            },
            "V2's level, as karaoke_melody_db.");

    py::class_<PyDecodedFrame>(m, "DecodedFrame")
        .def_readonly("sample_rate", &iclforge::ac3::DecodedFrame::sample_rate)
        .def_readonly("bitrate_kbps", &iclforge::ac3::DecodedFrame::bitrate_kbps)
        .def_readonly("acmod", &iclforge::ac3::DecodedFrame::acmod,
                      "What the frame codes. `output_acmod` is what `channels` are.")
        .def_readonly("lfe", &iclforge::ac3::DecodedFrame::lfe)
        .def_readonly("bsmod", &iclforge::ac3::DecodedFrame::bsmod,
                      "The frame's bsmod (A/52 Table 5.7): 7 with an acmod above 1/0 is karaoke")
        .def_readonly("dialnorm", &iclforge::ac3::DecodedFrame::dialnorm)
        .def_readonly("compr", &iclforge::ac3::DecodedFrame::compr)
        .def_readonly("dialnorm2", &iclforge::ac3::DecodedFrame::dialnorm2)
        .def_readonly("compr2", &iclforge::ac3::DecodedFrame::compr2)
        .def_readonly("bsid", &iclforge::ac3::DecodedFrame::bsid)
        .def_readonly("info", &iclforge::ac3::DecodedFrame::info)
        .def_readonly("alternate_bsi", &iclforge::ac3::DecodedFrame::alternate_bsi)
        .def_readonly("cmixlev", &iclforge::ac3::DecodedFrame::cmixlev)
        .def_readonly("surmixlev", &iclforge::ac3::DecodedFrame::surmixlev)
        .def_readonly("concealed", &iclforge::ac3::DecodedFrame::concealed)
        .def_readonly("is_karaoke", &PyDecodedFrame::karaoke,
                      "Whether the frame is Annex C's karaoke main service (bsmod 7 above 1/0), "
                      "however the decoder was configured")
        .def_property_readonly(
            "output_acmod", [](const PyDecodedFrame& f) { return f.output.acmod; },
            "The layout `channels` are in: `acmod` for everything the decoder left alone, that of "
            "the downmix after one, k3_0 (L, C, R, then the LFE) for a karaoke frame it "
            "reproduced")
        .def_property_readonly("output_lfe", [](const PyDecodedFrame& f) { return f.output.lfe; })
        .def_readonly("karaoke_reproduced", &PyDecodedFrame::reproduced,
                      "Whether the decoder replaced the coded layout with a karaoke reproduction "
                      "for this frame")
        .def_property_readonly("dynrng", [](const PyDecodedFrame& f) { return to_vec(f.dynrng); })
        .def_property_readonly("dynrng2", [](const PyDecodedFrame& f) { return to_vec(f.dynrng2); })
        .def_property_readonly("blksw",
                               [](const PyDecodedFrame& f) { return blksw_to_list(f.blksw); })
        .def_property_readonly("channels",
                               [](py::object self) {
                                   return channel_views(self.cast<const PyDecodedFrame&>().channels,
                                                        self);
                               })
        .def_property_readonly("channel_labels", [](const PyDecodedFrame& f) {
            // The channels are what the output stage left, not what the frame coded.
            return ac3_channel_labels(f.output.acmod, f.output.lfe);
        });

    py::class_<PyDecodedSubstream>(m, "DecodedSubstream")
        .def_readonly("strmtyp", &iclforge::ac3::DecodedSubstream::strmtyp)
        .def_readonly("substreamid", &iclforge::ac3::DecodedSubstream::substreamid)
        .def_readonly("sample_rate", &iclforge::ac3::DecodedSubstream::sample_rate)
        .def_readonly("acmod", &iclforge::ac3::DecodedSubstream::acmod)
        .def_readonly("lfe", &iclforge::ac3::DecodedSubstream::lfe)
        .def_readonly("dialnorm", &iclforge::ac3::DecodedSubstream::dialnorm)
        .def_readonly("compr", &iclforge::ac3::DecodedSubstream::compr)
        .def_readonly("dialnorm2", &iclforge::ac3::DecodedSubstream::dialnorm2)
        .def_readonly("compr2", &iclforge::ac3::DecodedSubstream::compr2)
        .def_readonly("numblkscod", &iclforge::ac3::DecodedSubstream::numblkscod)
        .def_readonly("chanmap", &iclforge::ac3::DecodedSubstream::chanmap)
        .def_readonly("last_dependent", &iclforge::ac3::DecodedSubstream::last_dependent)
        .def_readonly("object_metadata", &iclforge::ac3::DecodedSubstream::object_metadata)
        .def_readonly("bsid", &iclforge::ac3::DecodedSubstream::bsid)
        .def_readonly("bsmod", &iclforge::ac3::DecodedSubstream::bsmod)
        .def_readonly("mixing", &iclforge::ac3::DecodedSubstream::mixing)
        .def_readonly("info", &iclforge::ac3::DecodedSubstream::info)
        .def_readonly("alternate_bsi", &iclforge::ac3::DecodedSubstream::alternate_bsi)
        .def_readonly("cmixlev", &iclforge::ac3::DecodedSubstream::cmixlev)
        .def_readonly("surmixlev", &iclforge::ac3::DecodedSubstream::surmixlev)
        .def_readonly("concealed", &iclforge::ac3::DecodedSubstream::concealed)
        .def_readonly("object_indices", &iclforge::ac3::DecodedSubstream::object_indices)
        .def_property_readonly("dynrng",
                               [](const PyDecodedSubstream& s) { return to_vec(s.dynrng); })
        .def_property_readonly("dynrng2",
                               [](const PyDecodedSubstream& s) { return to_vec(s.dynrng2); })
        .def_property_readonly("blksw",
                               [](const PyDecodedSubstream& s) { return blksw_to_list(s.blksw); })
        .def_property_readonly("channels",
                               [](py::object self) {
                                   return channel_views(
                                       self.cast<const PyDecodedSubstream&>().channels, self);
                               })
        .def_property_readonly("object_audio",
                               [](py::object self) {
                                   return channel_views(
                                       self.cast<const PyDecodedSubstream&>().object_audio, self);
                               })
        .def_property_readonly("channel_labels", [](const PyDecodedSubstream& s) {
            return s.output ? ac3_channel_labels(s.output->acmod, s.output->lfe)
                            : chanmap_labels(s.location_map());
        });

    py::class_<PyDecodedAccessUnit>(m, "DecodedAccessUnit")
        .def_readonly("sample_rate", &iclforge::ac3::DecodedAccessUnit::sample_rate)
        .def_readonly("acmod", &iclforge::ac3::DecodedAccessUnit::acmod)
        .def_readonly("dialnorm", &iclforge::ac3::DecodedAccessUnit::dialnorm)
        .def_readonly("dialnorm2", &iclforge::ac3::DecodedAccessUnit::dialnorm2)
        .def_readonly("compr", &iclforge::ac3::DecodedAccessUnit::compr)
        .def_readonly("numblkscod", &iclforge::ac3::DecodedAccessUnit::numblkscod)
        .def_readonly("object_metadata", &iclforge::ac3::DecodedAccessUnit::object_metadata)
        .def_readonly("substream_count", &iclforge::ac3::DecodedAccessUnit::substream_count)
        .def_readonly("programme", &iclforge::ac3::DecodedAccessUnit::programme)
        .def_readonly("bsid", &iclforge::ac3::DecodedAccessUnit::bsid)
        .def_readonly("mixing", &iclforge::ac3::DecodedAccessUnit::mixing)
        .def_readonly("info", &iclforge::ac3::DecodedAccessUnit::info)
        .def_readonly("alternate_bsi", &iclforge::ac3::DecodedAccessUnit::alternate_bsi)
        .def_readonly("cmixlev", &iclforge::ac3::DecodedAccessUnit::cmixlev)
        .def_readonly("surmixlev", &iclforge::ac3::DecodedAccessUnit::surmixlev)
        .def_readonly("concealed", &iclforge::ac3::DecodedAccessUnit::concealed)
        .def_readonly("object_indices", &iclforge::ac3::DecodedAccessUnit::object_indices)
        .def_property_readonly("dynrng",
                               [](const PyDecodedAccessUnit& u) { return to_vec(u.dynrng); })
        .def_property_readonly("object_audio",
                               [](py::object self) {
                                   return channel_views(
                                       self.cast<const PyDecodedAccessUnit&>().object_audio, self);
                               })
        .def_property_readonly("channels",
                               [](py::object self) {
                                   return channel_views(
                                       self.cast<const PyDecodedAccessUnit&>().channels, self);
                               })
        .def_property_readonly("channel_labels", [](const PyDecodedAccessUnit& u) {
            // A downmix or a karaoke reproduction is not in the layout of the stream.
            if (u.output) {
                return ac3_channel_labels(u.output->acmod, u.output->lfe);
            }
            // Dual mono has no Table E2.5 layout at all (DecodedAccessUnit::layout's own
            // comment) - fall back to the plain AC-3 acmod labels, same as
            // apps/demos/wasm/decoder_bindings.cpp's apply_layout() does.
            if (u.layout.count == 0) {
                return ac3_channel_labels(u.acmod, false);
            }
            std::vector<std::string> labels;
            for (int i = 0; i < u.layout.count; ++i) {
                labels.emplace_back(iclforge::ac3::eac3::chanmap::name(u.layout[i]));
            }
            return labels;
        });

    py::class_<PyFrameDecoder>(m, "FrameDecoder")
        .def(py::init<>())
        .def(py::init<const iclforge::ac3::DecoderConfig&>(), py::arg("config"))
        .def(
            "decode_frame",
            [](PyFrameDecoder& self, const py::buffer& frame) {
                const auto bytes = to_bytes(frame);
                std::optional<iclforge::ac3::DecodedFrame> result;
                {
                    py::gil_scoped_release release;
                    auto decoded = self.decode_frame(bytes);
                    if (!decoded) {
                        throw DecodeFailure(decoded.error());
                    }
                    result = std::move(*decoded);
                }
                return PyDecodedFrame{std::move(*result), self.output};
            },
            py::arg("frame"), "Decode exactly one AC-3 syncframe")
        .def(
            "decode_frame_into",
            [](PyFrameDecoder& self, const py::buffer& frame, const py::object& out) {
                const auto bytes = to_bytes(frame);
                auto views =
                    extract_out_views(out, kMaxAc3Channels,
                                      static_cast<std::size_t>(iclforge::ac3::kSamplesPerFrame));
                std::optional<iclforge::ac3::DecodedFrame> result;
                {
                    py::gil_scoped_release release;
                    auto decoded = self.decode_frame_into(bytes, views.spans);
                    if (!decoded) {
                        throw DecodeFailure(decoded.error());
                    }
                    result = std::move(*decoded);
                }
                return PyDecodedFrame{std::move(*result), self.output};
            },
            py::arg("frame"), py::arg("out"),
            "As decode_frame, but PCM lands in `out` (a (n, SAMPLES_PER_FRAME) array, or a "
            "sequence of at least ac3.MAX_AC3_CHANNELS 1-D float32 C-contiguous writeable arrays "
            "of that length) instead of being freshly allocated - the returned DecodedFrame's "
            "own .channels stays empty. Don't touch `out` from another thread until this call "
            "returns.")
        .def_property_readonly(
            "latency_samples",
            [](const PyFrameDecoder&) { return iclforge::ac3::FrameDecoder::latency_samples(); },
            "The delay this decoder adds on top of the encoder's budget: always 0 for AC-3.")
        .def_property_readonly(
            "output_latency_samples", &iclforge::ac3::FrameDecoder::output_latency_samples,
            "The delay that the output stage adds: the phase shift of an Lt/Rt downmix.");

    py::class_<PyEac3Decoder>(m, "Eac3Decoder")
        .def(py::init<>())
        .def(py::init<const iclforge::ac3::DecoderConfig&>(), py::arg("config"))
        .def(
            "decode_substream",
            [](PyEac3Decoder& self, const py::buffer& frame) -> py::object {
                const auto bytes = to_bytes(frame);
                std::optional<iclforge::ac3::DecodedSubstream> result;
                {
                    py::gil_scoped_release release;
                    auto decoded = self.decode_substream(bytes);
                    if (!decoded) {
                        throw DecodeFailure(decoded.error());
                    }
                    result = std::move(*decoded);
                }
                return result ? py::cast(PyDecodedSubstream{std::move(*result)}) : py::none();
            },
            py::arg("frame"),
            "Decode one E-AC-3 syncframe. None means the frame's PCM is held back pending "
            "transient pre-noise processing (§3.7) - see flush().")
        .def(
            "decode_access_unit",
            [](PyEac3Decoder& self, const py::buffer& unit) -> py::object {
                const auto bytes = to_bytes(unit);
                std::optional<iclforge::ac3::DecodedAccessUnit> result;
                {
                    py::gil_scoped_release release;
                    auto decoded = self.decode_access_unit(bytes);
                    if (!decoded) {
                        throw DecodeFailure(decoded.error());
                    }
                    result = std::move(*decoded);
                }
                return result ? py::cast(PyDecodedAccessUnit{std::move(*result), self.output})
                              : py::none();
            },
            py::arg("unit"),
            "Decode one access unit (independent substream + dependents, as split_access_units "
            "delimits them). Same None convention as decode_substream, for the same reason.")
        .def(
            "decode_access_unit_into",
            [](PyEac3Decoder& self, const py::buffer& unit, const py::object& out) -> py::object {
                const auto bytes = to_bytes(unit);
                auto views =
                    extract_out_views(out, kMaxEac3RenderChannels,
                                      static_cast<std::size_t>(iclforge::ac3::kSamplesPerFrame));
                std::optional<iclforge::ac3::DecodedAccessUnit> result;
                {
                    py::gil_scoped_release release;
                    auto decoded = self.decode_access_unit_into(bytes, views.spans);
                    if (!decoded) {
                        throw DecodeFailure(decoded.error());
                    }
                    result = std::move(*decoded);
                }
                return result ? py::cast(PyDecodedAccessUnit{std::move(*result), self.output})
                              : py::none();
            },
            py::arg("unit"), py::arg("out"),
            "As decode_access_unit, but the rendered programme's PCM lands in `out` (a (n, "
            "SAMPLES_PER_FRAME) array, or a sequence of at least eac3.MAX_RENDER_CHANNELS 1-D "
            "float32 C-contiguous writeable arrays of that length) instead of being freshly "
            "allocated - the returned DecodedAccessUnit's own .channels stays empty "
            "(.object_audio, an Atmos bed's own separately-carried channels, stays by value). "
            "Same None convention as decode_access_unit; on that outcome `out` is left "
            "untouched. Don't touch `out` from another thread until this call returns.")
        .def("flush",
             [](PyEac3Decoder& self) {
                 std::vector<iclforge::ac3::DecodedSubstream> out;
                 {
                     py::gil_scoped_release release;
                     out = self.flush();
                 }
                 return flushed_substreams(std::move(out), self.output);
             })
        .def_property_readonly(
            "latency_samples", &iclforge::ac3::Eac3Decoder::latency_samples,
            "The delay this decoder adds on top of the encoder's budget: 0 until some "
            "substream's frame sets transproce, SAMPLES_PER_FRAME from then on.")
        .def_property_readonly(
            "output_latency_samples", &iclforge::ac3::Eac3Decoder::output_latency_samples,
            "The delay that the output stage adds: the phase shift of an Lt/Rt downmix.")
        // Context-manager support (Python bindings completeness): `with ac3.eac3.Eac3Decoder() as
        // d:` drains the decoder's transproce hold-back on scope exit, so a stream that engaged
        // transient pre-noise processing never leaves its final frame silently buffered in a
        // decoder that is about to be garbage-collected. Exit DISCARDS what it drains - a
        // caller that wants the held-back PCM calls flush() itself, which is why exit's
        // drain is deliberately not returned anywhere.
        .def(
            "__enter__", [](PyEac3Decoder& self) -> PyEac3Decoder& { return self; },
            py::return_value_policy::reference_internal)
        .def(
            "__exit__",
            [](PyEac3Decoder& self, const py::object&, const py::object&, const py::object&) {
                {
                    py::gil_scoped_release release;
                    (void)self.flush();
                }
                return false;  // never swallow an exception
            },
            py::arg("exc_type"), py::arg("exc_value"), py::arg("traceback"));

    // --- Atmos objects -----------------------------------------------------
    py::class_<iclforge::ac3::oba::AtmosConfig>(m, "AtmosConfig")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac3::oba::AtmosConfig>(std::move(kwargs))
                .field("sample_rate", &iclforge::ac3::oba::AtmosConfig::sample_rate)
                .field("bitrate_kbps", &iclforge::ac3::oba::AtmosConfig::bitrate_kbps)
                .field("dialnorm", &iclforge::ac3::oba::AtmosConfig::dialnorm)
                .field("num_bands_idx", &iclforge::ac3::oba::AtmosConfig::num_bands_idx)
                .field("fine_quant", &iclforge::ac3::oba::AtmosConfig::fine_quant)
                .field("emit_object_metadata",
                       &iclforge::ac3::oba::AtmosConfig::emit_object_metadata)
                .field("fast_mdct", &iclforge::ac3::oba::AtmosConfig::fast_mdct)
                .field("joc_domain", &iclforge::ac3::oba::AtmosConfig::joc_domain)
                .field("numblkscod", &iclforge::ac3::oba::AtmosConfig::numblkscod)
                .finish();
        }))
        .def_readwrite("sample_rate", &iclforge::ac3::oba::AtmosConfig::sample_rate)
        .def_readwrite("bitrate_kbps", &iclforge::ac3::oba::AtmosConfig::bitrate_kbps)
        .def_readwrite("dialnorm", &iclforge::ac3::oba::AtmosConfig::dialnorm)
        .def_readwrite("num_bands_idx", &iclforge::ac3::oba::AtmosConfig::num_bands_idx)
        .def_readwrite("fine_quant", &iclforge::ac3::oba::AtmosConfig::fine_quant)
        .def_readwrite("emit_object_metadata",
                       &iclforge::ac3::oba::AtmosConfig::emit_object_metadata)
        .def_readwrite("fast_mdct", &iclforge::ac3::oba::AtmosConfig::fast_mdct)
        .def_readwrite("joc_domain", &iclforge::ac3::oba::AtmosConfig::joc_domain)
        .def_readwrite("numblkscod", &iclforge::ac3::oba::AtmosConfig::numblkscod);

    py::class_<PyAtmosEncoder>(m, "AtmosEncoder")
        .def(py::init<const iclforge::ac3::oba::AtmosConfig&, int>(), py::arg("config"),
             py::arg("objects"))
        .def(
            "encode_frame",
            [](PyAtmosEncoder& self, const py::object& objects,
               std::vector<iclforge::objects::oba::ObjectPlacement> placement) {
                auto views = extract_channel_views(objects, self.samples_per_frame);
                if (views.spans.size() != static_cast<std::size_t>(self.dynamic_object_count())) {
                    throw py::value_error("expected " + std::to_string(self.dynamic_object_count()) +
                                          " objects (self.dynamic_object_count), got " +
                                          std::to_string(views.spans.size()));
                }
                std::vector<std::byte> bytes;
                {
                    py::gil_scoped_release release;
                    auto result = self.encode_frame(views.spans, placement);
                    if (!result) {
                        throw EncodeFailure(result.error());
                    }
                    bytes = std::move(result->bytes);
                }
                return py::bytes(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            },
            py::arg("objects"), py::arg("placement"),
            "objects: a 2-D (n_objects, self.samples_per_frame) array, or a sequence of that many "
            "mono 1-D arrays of that length, in construction order. placement: one "
            "ac3.ObjectPlacement per object. Returns one E-AC-3 access unit as bytes.")
        .def_property_readonly("dynamic_object_count",
                               &iclforge::ac3::oba::AtmosEncoder::dynamic_object_count)
        .def_readonly("samples_per_frame", &PyAtmosEncoder::samples_per_frame)
        .def_property_readonly("program", &iclforge::ac3::oba::AtmosEncoder::program)
        .def_property_readonly(
            "latency", &iclforge::ac3::oba::AtmosEncoder::latency,
            "The OBJECT path's budget. Its transform term is TRANSFORM_DELAY_SAMPLES plus the "
            "§7.1 QMF filterbank's own delay (576 samples): JOC reconstruction pulls objects "
            "back out of the decoded bed in a 64-band complex QMF domain, not the MDCT's.")
        .def_property_readonly("latency_samples",
                               &iclforge::ac3::oba::AtmosEncoder::latency_samples)
        .def_property_readonly(
            "bed_latency", &iclforge::ac3::oba::AtmosEncoder::bed_latency,
            "The 5.1 bed's budget: what a legacy decoder that ignores the container hears.");

    // --- E-AC-3 encoder (iclforge::ac3::eac3::FrameEncoder / AccessUnitEncoder), Python bindings
    // completeness ------------ A real submodule rather than flat top-level names like Eac3Decoder:
    // iclforge::ac3::FrameEncoder and iclforge::ac3::eac3::FrameEncoder share a name across C++
    // namespaces, so ac3.FrameEncoder (AC-3) vs ac3.eac3.FrameEncoder (E-AC-3) is
    // what keeps that collision out of the binding surface. pybind11-direct on
    // iclforge::ac3::eac3::FrameEncoder/AccessUnitEncoder, same policy as every other class here
    // (see this file's own header comment) - not layered on the C API.
    auto eac3 = m.attr("eac3").cast<py::module_>();  // register_metadata() makes it

    // Eac3Decoder.decode_access_unit_into's own `out` sizing floor - see extract_out_views above.
    eac3.attr("MAX_RENDER_CHANNELS") = kMaxEac3RenderChannels;

    // ac3.StreamType (registered above, shared with DecodedSubstream.strmtyp) is reused here
    // rather than re-bound - pybind11 has one C++-type-to-Python-type mapping process-wide, and a
    // submodule is a namespace for lookup, not a second type registry.

    py::enum_<iclforge::ac3::plan::LayoutId>(
        eac3, "LayoutId",
        "Named speaker layouts (iclforge::ac3::plan::LayoutId) - the named-layout convenience "
        "access_unit_config_for_layout() below builds a full AccessUnitConfig from, without "
        "hand-building a dependent's chanmap.")
        .value("kMono", iclforge::ac3::plan::LayoutId::kMono, "1/0 mono")
        .value("kStereo", iclforge::ac3::plan::LayoutId::kStereo, "2/0 stereo")
        .value("kDualMono", iclforge::ac3::plan::LayoutId::kDualMono, "1+1 dual mono")
        .value("k51", iclforge::ac3::plan::LayoutId::k51, "5.1")
        .value("k71", iclforge::ac3::plan::LayoutId::k71, "7.1 (one dependent)")
        .value("k512", iclforge::ac3::plan::LayoutId::k512, "5.1.2 (one dependent)")
        .value("k514", iclforge::ac3::plan::LayoutId::k514, "5.1.4 (one dependent)")
        .value("k714", iclforge::ac3::plan::LayoutId::k714, "7.1.4 (two dependents)");

    // Not mirrored on ac3.eac3.FrameConfig: the internal self-check `trace` hook, which is never
    // exposed for an encoder anywhere in this binding layer.
    py::class_<iclforge::ac3::eac3::FrameConfig>(
        eac3, "FrameConfig",
        "One substream's config (iclforge::ac3::eac3::FrameConfig) - sample rate (including the "
        "fscod2 reduced rates), bitrate or vbr, acmod/lfe, the Annex E tools, the mixing and info "
        "metadata, and substream identity.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac3::eac3::FrameConfig>(std::move(kwargs))
                .field("sample_rate", &iclforge::ac3::eac3::FrameConfig::sample_rate)
                .field("bitrate_kbps", &iclforge::ac3::eac3::FrameConfig::bitrate_kbps)
                .field("numblkscod", &iclforge::ac3::eac3::FrameConfig::numblkscod)
                .field("dialnorm", &iclforge::ac3::eac3::FrameConfig::dialnorm)
                .field("dialnorm2", &iclforge::ac3::eac3::FrameConfig::dialnorm2)
                .field("chbwcod", &iclforge::ac3::eac3::FrameConfig::chbwcod)
                .field("acmod", &iclforge::ac3::eac3::FrameConfig::acmod)
                .field("lfe", &iclforge::ac3::eac3::FrameConfig::lfe)
                .field("strmtyp", &iclforge::ac3::eac3::FrameConfig::strmtyp)
                .field("substreamid", &iclforge::ac3::eac3::FrameConfig::substreamid)
                .field("chanmap", &iclforge::ac3::eac3::FrameConfig::chanmap)
                .field("last_dependent", &iclforge::ac3::eac3::FrameConfig::last_dependent)
                .field("drc", &iclforge::ac3::eac3::FrameConfig::drc)
                .field("heavy", &iclforge::ac3::eac3::FrameConfig::heavy)
                .field("drc2", &iclforge::ac3::eac3::FrameConfig::drc2)
                .field("heavy2", &iclforge::ac3::eac3::FrameConfig::heavy2)
                .field("auto_tools", &iclforge::ac3::eac3::FrameConfig::auto_tools)
                .field("coupling", &iclforge::ac3::eac3::FrameConfig::coupling)
                .field("cplbegf", &iclforge::ac3::eac3::FrameConfig::cplbegf)
                .field("enhanced", &iclforge::ac3::eac3::FrameConfig::enhanced)
                .field("spx", &iclforge::ac3::eac3::FrameConfig::spx)
                .field("spxbegf", &iclforge::ac3::eac3::FrameConfig::spxbegf)
                .field("spx_atten", &iclforge::ac3::eac3::FrameConfig::spx_atten)
                .field("spxattencod", &iclforge::ac3::eac3::FrameConfig::spxattencod)
                .field("aht", &iclforge::ac3::eac3::FrameConfig::aht)
                .field("gaqmod", &iclforge::ac3::eac3::FrameConfig::gaqmod)
                .field("transient_prenoise", &iclforge::ac3::eac3::FrameConfig::transient_prenoise)
                .field("fast_mdct", &iclforge::ac3::eac3::FrameConfig::fast_mdct)
                .field("dither", &iclforge::ac3::eac3::FrameConfig::dither)
                .field("oba_complexity_index",
                       &iclforge::ac3::eac3::FrameConfig::oba_complexity_index)
                .field("vbr", &iclforge::ac3::eac3::FrameConfig::vbr)
                .field("fgaincod", &iclforge::ac3::eac3::FrameConfig::fgaincod)
                .field("ac3_frmsizecod", &iclforge::ac3::eac3::FrameConfig::ac3_frmsizecod)
                .field("mixing", &iclforge::ac3::eac3::FrameConfig::mixing)
                .field("info", &iclforge::ac3::eac3::FrameConfig::info)
                .field("search", &iclforge::ac3::eac3::FrameConfig::search)
                .field("delta_allocation", &iclforge::ac3::eac3::FrameConfig::delta_allocation)
                .finish();
        }))
        .def_readwrite("sample_rate", &iclforge::ac3::eac3::FrameConfig::sample_rate)
        .def_readwrite("bitrate_kbps", &iclforge::ac3::eac3::FrameConfig::bitrate_kbps)
        .def_readwrite("numblkscod", &iclforge::ac3::eac3::FrameConfig::numblkscod)
        .def_readwrite("dialnorm", &iclforge::ac3::eac3::FrameConfig::dialnorm)
        .def_readwrite("dialnorm2", &iclforge::ac3::eac3::FrameConfig::dialnorm2)
        .def_readwrite("chbwcod", &iclforge::ac3::eac3::FrameConfig::chbwcod)
        .def_readwrite("acmod", &iclforge::ac3::eac3::FrameConfig::acmod)
        .def_readwrite("lfe", &iclforge::ac3::eac3::FrameConfig::lfe)
        .def_readwrite("strmtyp", &iclforge::ac3::eac3::FrameConfig::strmtyp)
        .def_readwrite("substreamid", &iclforge::ac3::eac3::FrameConfig::substreamid)
        .def_readwrite("chanmap", &iclforge::ac3::eac3::FrameConfig::chanmap)
        .def_readwrite("last_dependent", &iclforge::ac3::eac3::FrameConfig::last_dependent)
        .def_readwrite("drc", &iclforge::ac3::eac3::FrameConfig::drc)
        .def_readwrite("heavy", &iclforge::ac3::eac3::FrameConfig::heavy)
        .def_readwrite("drc2", &iclforge::ac3::eac3::FrameConfig::drc2)
        .def_readwrite("heavy2", &iclforge::ac3::eac3::FrameConfig::heavy2)
        .def_readwrite("auto_tools", &iclforge::ac3::eac3::FrameConfig::auto_tools)
        .def_readwrite("coupling", &iclforge::ac3::eac3::FrameConfig::coupling)
        .def_readwrite("cplbegf", &iclforge::ac3::eac3::FrameConfig::cplbegf)
        .def_readwrite("enhanced", &iclforge::ac3::eac3::FrameConfig::enhanced)
        .def_readwrite("spx", &iclforge::ac3::eac3::FrameConfig::spx)
        .def_readwrite("spxbegf", &iclforge::ac3::eac3::FrameConfig::spxbegf)
        .def_readwrite("spx_atten", &iclforge::ac3::eac3::FrameConfig::spx_atten)
        .def_readwrite("spxattencod", &iclforge::ac3::eac3::FrameConfig::spxattencod)
        .def_readwrite("aht", &iclforge::ac3::eac3::FrameConfig::aht)
        .def_readwrite("gaqmod", &iclforge::ac3::eac3::FrameConfig::gaqmod)
        .def_readwrite("transient_prenoise", &iclforge::ac3::eac3::FrameConfig::transient_prenoise)
        .def_readwrite("fast_mdct", &iclforge::ac3::eac3::FrameConfig::fast_mdct)
        .def_readwrite("dither", &iclforge::ac3::eac3::FrameConfig::dither)
        .def_readwrite("oba_complexity_index",
                       &iclforge::ac3::eac3::FrameConfig::oba_complexity_index)
        .def_readwrite("vbr", &iclforge::ac3::eac3::FrameConfig::vbr)
        .def_readwrite("fgaincod", &iclforge::ac3::eac3::FrameConfig::fgaincod)
        .def_readwrite("ac3_frmsizecod", &iclforge::ac3::eac3::FrameConfig::ac3_frmsizecod)
        .def_readwrite("mixing", &iclforge::ac3::eac3::FrameConfig::mixing)
        .def_readwrite("info", &iclforge::ac3::eac3::FrameConfig::info)
        .def_readwrite("search", &iclforge::ac3::eac3::FrameConfig::search)
        .def_readwrite("delta_allocation", &iclforge::ac3::eac3::FrameConfig::delta_allocation);

    py::class_<iclforge::ac3::eac3::FrameMetadata>(eac3, "FrameMetadata",
                                                   "The §7.7 words for one frame")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac3::eac3::FrameMetadata>(std::move(kwargs))
                .field("dynrng", &iclforge::ac3::eac3::FrameMetadata::dynrng)
                .field("compr", &iclforge::ac3::eac3::FrameMetadata::compr)
                .field("dynrng2", &iclforge::ac3::eac3::FrameMetadata::dynrng2)
                .field("compr2", &iclforge::ac3::eac3::FrameMetadata::compr2)
                .finish();
        }))
        .def_readwrite("dynrng", &iclforge::ac3::eac3::FrameMetadata::dynrng)
        .def_readwrite("compr", &iclforge::ac3::eac3::FrameMetadata::compr)
        .def_readwrite("dynrng2", &iclforge::ac3::eac3::FrameMetadata::dynrng2)
        .def_readwrite("compr2", &iclforge::ac3::eac3::FrameMetadata::compr2);

    py::class_<iclforge::ac3::eac3::FrameEncoder>(
        eac3, "FrameEncoder",
        "One substream. AccessUnitEncoder below builds several of these to widen past 5.1.")
        .def(py::init<const iclforge::ac3::eac3::FrameConfig&>(), py::arg("config"))
        .def(
            "encode_frame",
            [](iclforge::ac3::eac3::FrameEncoder& self, const py::object& channels,
               std::optional<iclforge::ac3::eac3::FrameMetadata> metadata, const py::buffer& aux) {
                auto views =
                    extract_channel_views(channels, static_cast<std::size_t>(self.samples_per_frame()));
                if (views.spans.size() != static_cast<std::size_t>(self.channel_count())) {
                    throw py::value_error("expected " + std::to_string(self.channel_count()) +
                                          " channels (self.channel_count), got " +
                                          std::to_string(views.spans.size()));
                }
                const auto aux_bytes = to_bytes(aux);
                std::vector<std::byte> bytes;
                {
                    py::gil_scoped_release release;
                    auto result = metadata ? self.encode_frame(views.spans, *metadata, aux_bytes)
                                            : self.encode_frame(views.spans, aux_bytes);
                    if (!result) {
                        throw EncodeFailure(result.error());
                    }
                    bytes = std::move(*result);
                }
                return py::bytes(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            },
            py::arg("channels"), py::arg("metadata") = py::none(), py::arg("aux") = py::bytes(),
            "channels: a 2-D (n_channels, self.samples_per_frame) array, or a sequence of 1-D "
            "float arrays of that length - AC-3 channel order (LFE last). metadata: explicit "
            "§7.7 words (FrameMetadata) in place of measuring them from `channels` - "
            "AccessUnitEncoder needs this so every substream of one programme agrees; None "
            "measures internally. aux: a pre-built EMDF container. Returns one syncframe as bytes.")
        .def_property_readonly("config", &iclforge::ac3::eac3::FrameEncoder::config)
        .def_property_readonly("channel_count", &iclforge::ac3::eac3::FrameEncoder::channel_count)
        .def_property_readonly("samples_per_frame",
                               &iclforge::ac3::eac3::FrameEncoder::samples_per_frame)
        .def_property_readonly("latency", &iclforge::ac3::eac3::FrameEncoder::latency)
        .def_property_readonly("latency_samples",
                               &iclforge::ac3::eac3::FrameEncoder::latency_samples);

    iclforge::python::detail::bind_config<iclforge::ac3::eac3::ProgrammeConfig>(
        eac3, "ProgrammeConfig",
        "One more independent programme (I1 to I7) of an access unit, and its dependents.",
        iclforge::python::detail::ConfigField{"independent",
                                              &iclforge::ac3::eac3::ProgrammeConfig::independent},
        iclforge::python::detail::ConfigField{"dependents",
                                              &iclforge::ac3::eac3::ProgrammeConfig::dependents});

    // dependents/additional are std::vector<FrameConfig>/std::vector<ProgrammeConfig> on the C++
    // side; pybind11/stl.h converts a Python list directly.
    py::class_<iclforge::ac3::eac3::AccessUnitConfig>(
        eac3, "AccessUnitConfig",
        "The independent substream's config plus its dependents', in transmission order, and "
        "the additional programmes.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac3::eac3::AccessUnitConfig>(std::move(kwargs))
                .field("independent", &iclforge::ac3::eac3::AccessUnitConfig::independent)
                .field("dependents", &iclforge::ac3::eac3::AccessUnitConfig::dependents)
                .field("additional", &iclforge::ac3::eac3::AccessUnitConfig::additional)
                .finish();
        }))
        .def_readwrite("independent", &iclforge::ac3::eac3::AccessUnitConfig::independent)
        .def_readwrite("dependents", &iclforge::ac3::eac3::AccessUnitConfig::dependents)
        .def_readwrite("additional", &iclforge::ac3::eac3::AccessUnitConfig::additional);

    py::class_<iclforge::ac3::eac3::AccessUnit>(
        eac3, "AccessUnit", "One encoded access unit: every substream's bytes, concatenated.")
        .def_property_readonly("bytes",
                               [](const iclforge::ac3::eac3::AccessUnit& u) {
                                   return py::bytes(reinterpret_cast<const char*>(u.bytes.data()),
                                                    u.bytes.size());
                               })
        .def_readonly("substream_bytes", &iclforge::ac3::eac3::AccessUnit::substream_bytes,
                      "Byte length of each substream (independent first); sums to len(bytes).")
        .def_property_readonly("substream_count",
                               &iclforge::ac3::eac3::AccessUnit::substream_count);

    py::class_<iclforge::ac3::eac3::AccessUnitEncoder>(
        eac3, "AccessUnitEncoder",
        "Wide layouts past 5.1: one independent substream plus dependents that widen it. See "
        "access_unit_config_for_layout() for building a config from a named LayoutId.")
        .def(py::init<const iclforge::ac3::eac3::AccessUnitConfig&>(), py::arg("config"))
        .def(
            "encode_access_unit",
            [](iclforge::ac3::eac3::AccessUnitEncoder& self, const py::object& channels,
               const py::buffer& aux) {
                auto views = extract_channel_views(
                    channels, frame_samples(self.config().independent.numblkscod));
                if (views.spans.size() != static_cast<std::size_t>(self.channel_count())) {
                    throw py::value_error("expected " + std::to_string(self.channel_count()) +
                                          " channels (self.channel_count), got " +
                                          std::to_string(views.spans.size()));
                }
                const auto aux_bytes = to_bytes(aux);
                iclforge::ac3::eac3::AccessUnit result;
                {
                    py::gil_scoped_release release;
                    auto encoded = self.encode_access_unit(views.spans, aux_bytes);
                    if (!encoded) {
                        throw EncodeFailure(encoded.error());
                    }
                    result = std::move(*encoded);
                }
                return result;
            },
            py::arg("channels"), py::arg("aux") = py::bytes(),
            "channels: every channel of the access unit grouped by substream in transmission "
            "order - the independent's first (AC-3 order, LFE last), then each dependent's in the "
            "order its chanmap names them - self.channel_count spans total, "
            "self.samples_per_frame samples each. aux: a pre-built EMDF container.")
        .def_property_readonly("config", &iclforge::ac3::eac3::AccessUnitEncoder::config)
        .def_property_readonly("channel_count",
                               &iclforge::ac3::eac3::AccessUnitEncoder::channel_count)
        .def_property_readonly("samples_per_frame",
                               [](const iclforge::ac3::eac3::AccessUnitEncoder& self) {
                                   return frame_samples(self.config().independent.numblkscod);
                               })
        .def_property_readonly("latency", &iclforge::ac3::eac3::AccessUnitEncoder::latency)
        .def_property_readonly("latency_samples",
                               &iclforge::ac3::eac3::AccessUnitEncoder::latency_samples);

    eac3.def("access_unit_config_for_layout", &access_unit_config_for_layout, py::arg("layout"),
             py::arg("bitrate_kbps"), py::arg("dependent_bitrate_kbps") = py::none(),
             py::arg("sample_rate") = iclforge::ac3::SampleRate::k48000,
             "A ready AccessUnitConfig for a named LayoutId (e.g. eac3.LayoutId.k71), without "
             "hand-building a dependent's chanmap - see iclforge::ac3::plan::channel_plan_for(). "
             "dependent_bitrate_kbps defaults to half of bitrate_kbps, applied to every "
             "dependent.");

    // --- Loudness metering and QC (Python bindings completeness) ----------------------------
    //
    // iclforge::ac3::meta::LoudnessMeter and the QC gate, bound pybind11-direct like
    // everything above. The meter takes the same planar float32 input shape
    // the encoders do (a 2-D numpy array or a sequence of 1-D arrays), any
    // length per push - a meter runs over a programme, not a frame.
    auto meta = m.attr("meta").cast<py::module_>();  // register_metadata() makes it

    py::class_<iclforge::ac3::meta::LoudnessMeter>(
        meta, "LoudnessMeter",
        "BS.1770-4 loudness over a programme, fed incrementally. Every gated measurement is "
        "None until enough audio has been pushed for it to mean anything - silence has no "
        "meaningful loudness, and inventing one would put a wrong dialnorm on the stream.")
        .def(py::init<iclforge::ac3::SampleRate, iclforge::ac3::Acmod, bool>(),
             py::arg("sample_rate"), py::arg("acmod"), py::arg("lfe"),
             "Annex 1's basic algorithm keyed on acmod/lfe; push() expects the coded order "
             "(Table 5.8), LFE last - the encoder's own input convention.")
        .def(
            "push",
            [](iclforge::ac3::meta::LoudnessMeter& self, const py::object& channels) {
                auto views = extract_channel_views(channels, 0);
                py::gil_scoped_release release;
                self.push(views.spans);
            },
            py::arg("channels"),
            "Planar float32 audio, channel_count spans of any (equal) length - a 2-D "
            "(n_channels, n_samples) array or a sequence of 1-D arrays, same shapes the "
            "encoders take.")
        .def_property_readonly("integrated_lkfs",
                               &iclforge::ac3::meta::LoudnessMeter::integrated_lkfs)
        .def_property_readonly("momentary_lkfs",
                               &iclforge::ac3::meta::LoudnessMeter::momentary_lkfs)
        .def_property_readonly("short_term_lkfs",
                               &iclforge::ac3::meta::LoudnessMeter::short_term_lkfs)
        .def_property_readonly("loudness_range",
                               &iclforge::ac3::meta::LoudnessMeter::loudness_range)
        .def_property_readonly("true_peak_dbtp",
                               &iclforge::ac3::meta::LoudnessMeter::true_peak_dbtp)
        .def_property_readonly("channel_count", &iclforge::ac3::meta::LoudnessMeter::channel_count);

    py::enum_<iclforge::ac3::meta::QcPresetId>(meta, "QcPresetId")
        .value("kEbuR128S2", iclforge::ac3::meta::QcPresetId::kEbuR128S2)
        .value("kAtscA85", iclforge::ac3::meta::QcPresetId::kAtscA85)
        .value("kAtscA85Streaming", iclforge::ac3::meta::QcPresetId::kAtscA85Streaming)
        .value("kNetflix", iclforge::ac3::meta::QcPresetId::kNetflix)
        .value("kAppleMusicAtmos", iclforge::ac3::meta::QcPresetId::kAppleMusicAtmos);

    py::enum_<iclforge::ac3::meta::QcLoudnessLimit>(meta, "QcLoudnessLimit")
        .value("kBand", iclforge::ac3::meta::QcLoudnessLimit::kBand)
        .value("kCeiling", iclforge::ac3::meta::QcLoudnessLimit::kCeiling);

    py::class_<iclforge::ac3::meta::QcPreset>(meta, "QcPreset",
                                    "One delivery spec's numbers, each cited to its primary "
                                    "source - see ac3/meta/qc.hpp.")
        .def_readonly("target_lkfs", &iclforge::ac3::meta::QcPreset::target_lkfs)
        .def_readonly("tolerance_lu", &iclforge::ac3::meta::QcPreset::tolerance_lu)
        .def_readonly("max_true_peak_dbtp", &iclforge::ac3::meta::QcPreset::max_true_peak_dbtp)
        .def_readonly("loudness_limit", &iclforge::ac3::meta::QcPreset::loudness_limit)
        .def_property_readonly(
            "source", [](const iclforge::ac3::meta::QcPreset& p) { return std::string{p.source}; });

    py::class_<iclforge::ac3::meta::QcVerdict>(meta, "QcVerdict")
        .def_readonly("loudness_delta_lu", &iclforge::ac3::meta::QcVerdict::loudness_delta_lu)
        .def_readonly("loudness_pass", &iclforge::ac3::meta::QcVerdict::loudness_pass)
        .def_readonly("true_peak_margin_dbtp",
                      &iclforge::ac3::meta::QcVerdict::true_peak_margin_dbtp)
        .def_readonly("true_peak_pass", &iclforge::ac3::meta::QcVerdict::true_peak_pass)
        .def_property_readonly("passed", &iclforge::ac3::meta::QcVerdict::pass);

    meta.def("qc_preset", &iclforge::ac3::meta::qc_preset, py::arg("id"),
             "The cited numbers for a named delivery spec.");
    meta.def("evaluate_qc_gate", &iclforge::ac3::meta::evaluate_qc_gate, py::arg("preset"),
             py::arg("integrated_lkfs"), py::arg("true_peak_dbtp"),
             "Judge a LoudnessMeter's measurements against a preset. A None measurement "
             "leaves that half of the verdict not-passing - the gate cannot judge material "
             "the meter could not measure.");

    // The codec-config box a container's sample entry wants (dac3/dec3),
    // built straight off the stream the same way `forge mp4` does - never
    // off whatever a source container declared. One call from bytes, since
    // the Python-side ScannedStream is a value snapshot rather than a handle
    // the C++ builder could read.
    m.def(
        "build_codec_config_box",
        [](const py::buffer& stream) {
            const auto bytes = to_bytes(stream);
            const auto scanned = iclforge::ac3::io::scan(bytes);
            if (!scanned) {
                throw ScanFailure(scanned.error());
            }
            const auto payload = iclforge::ac3::io::build_codec_config_box(*scanned);
            return py::bytes(reinterpret_cast<const char*>(payload.data()), payload.size());
        },
        py::arg("stream"),
        "The dac3/dec3 sample-entry box payload for this elementary stream (ETSI TS 102 366 "
        "Annex F, plus TS 103 420's Atmos extension when the stream carries objects) - what "
        "containers.Mp4Track.codec_config wants. It describes the lead programme, as "
        "ScannedStream.access_units holds it. A legacy AC-3 core with E-AC-3 dependents gets "
        "the dec3 box (use the 'ec-3' codec id for it).");

    // The three optional submodules - see optional_modules.hpp. Each is its own
    // translation unit, picked by bindings/python/CMakeLists.txt from a {present,absent}
    // pair on exactly the condition that used to set a compile definition here.
    iclforge::python::register_signing(m);

    iclforge::python::register_containers(m);

    iclforge::python::register_ac4(m);

    iclforge::python::register_lyrics(m);

    iclforge::python::register_truehd(m);
}
