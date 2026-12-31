#include "optional_modules.hpp"

#include "iclforge/ac4/io/carriage.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/ac4/encoder/encoder.hpp"

#include "binding_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// The variant of the `ac3.ac4` submodule compiled when iclforge::ac4/
// iclforge::ac4 are in this build.
//
// pybind11-direct on iclforge::ac4::Decoder/iclforge::ac4::Encoder, the same policy as the rest of
// this extension (see bindings.cpp's own header comment) - no intermediate C
// API. The surface bound here is close to what the two headers
// declare, matching the cut this project's AC-4 C API took for the same
// reason (see libs/capi's own AC-4 header): decoder output config, presentation
// selection, concealment, decoded PCM/speakers/objects (with their metadata
// updates within a frame) and loudness metadata; the whole encoder config,
// with a dialogue stem and object metadata updates to encode() - and a minimal
// Toc wrapper for container muxing. Left out: the syntax trace, on both sides,
// and what the decoder read of the stream's DRC, dialogue enhancement and
// downmix metadata, beyond LoudnessInfo.
//
// Every AC-4 failure raises Ac4Error's subclasses: Ac4DecodeError for a frame
// that will not decode and Ac4EncodeError for a configuration or an input the
// encoder refuses. They derive from ValueError - what these functions raised
// before they had types of their own - so nothing that catches ValueError
// stops catching them; each carries the C++ error enumerator as `.error`.
//
// See optional_modules.hpp for why this is a translation unit rather than an
// #ifdef, and bindings/python/CMakeLists.txt for the selection that picks this file
// over the absent/ one beside it.

namespace {

namespace py = pybind11;

// --- zero-copy planar float32 channel views (encode direction) -------------
//
// This TU's own copy of bindings.cpp's ChannelViews/extract_channel_views -
// anonymous-namespace helpers are per-translation-unit in this extension by
// design (binding_support.hpp's own header comment), and containers/signing
// never needed a copy because neither moves PCM. iclforge::ac4::Encoder::encode() takes
// "any length" input (unlike iclforge::ac3::FrameEncoder's fixed SAMPLES_PER_FRAME), so
// there is no expected_len to check here - a channel-count/length mismatch is
// iclforge::ac4::EncodeError::kInvalidInput, which the caller below turns into a
// ValueError.
struct ChannelViews {
    std::vector<py::array_t<float, py::array::c_style | py::array::forcecast>> owners;
    std::vector<std::span<const float>> spans;
};

ChannelViews extract_channel_views(const py::object& channels) {
    ChannelViews out;
    if (py::isinstance<py::array>(channels) && py::cast<py::array>(channels).ndim() == 2) {
        py::array_t<float, py::array::c_style | py::array::forcecast> arr(channels);
        const auto n_channels = static_cast<std::size_t>(arr.shape(0));
        const auto n_samples = static_cast<std::size_t>(arr.shape(1));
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
        out.spans.emplace_back(arr.data(), static_cast<std::size_t>(arr.shape(0)));
        out.owners.push_back(std::move(arr));
    }
    return out;
}

// --- decode-direction channel views (read-only, zero-copy) ------------------
//
// Mirrors bindings.cpp's float_view/channel_views: a view over memory owned by
// `base` (the DecodedFrame/DecodedObject Python instance itself), kept alive
// by its refcount rather than a copy. Marked non-writeable for the same reason
// as bindings.cpp's copy - see there.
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

// --- failures, translated into Ac4DecodeError/Ac4EncodeError ---------------
//
// Thrown where a std::expected's error branch is, and turned into the Python
// exception (with `.error` set to the enumerator) by the translator
// register_ac4() installs - the same shape as bindings.cpp's EncodeFailure.
struct DecodeFailure : std::runtime_error {
    explicit DecodeFailure(iclforge::ac4::DecodeError c)
        : std::runtime_error(std::string(iclforge::ac4::describe(c))), code(c) {}
    iclforge::ac4::DecodeError code;
};

struct EncodeFailure : std::runtime_error {
    EncodeFailure(iclforge::ac4::EncodeError c, const std::string& message)
        : std::runtime_error(message), code(c) {}
    iclforge::ac4::EncodeError code;
};

// --- the encoder configuration ---------------------------------------------------
//
// EncoderConfig as Python has it: iclforge::ac4::EncoderConfig, with the one object
// substream a stream can have as `objects` instead of an entry of `substreams`,
// which is where the C API has it too.
struct PyEncoderConfig : iclforge::ac4::EncoderConfig {
    std::optional<iclforge::ac4::ObjectsConfig> objects{};
};

// The configuration the encoder is given. An object substream takes the
// config's codec_mode - the stream's own stays kAuto, where the substreams'
// codec_mode is the one in force (iclforge::ac4::EncoderConfig::substreams;
// forge's ac4-encode objects= leaves it so) - and its dialogue enhancement,
// which the encoder refuses by name, as it does substreams beside this one.
[[nodiscard]] iclforge::ac4::EncoderConfig effective(const PyEncoderConfig& config) {
    iclforge::ac4::EncoderConfig out = config;
    if (config.objects) {
        iclforge::ac4::SubstreamConfig substream;
        substream.codec_mode = std::exchange(out.codec_mode, iclforge::ac4::CodecMode::kAuto);
        substream.dialogue = std::exchange(out.dialogue, std::nullopt);
        substream.objects = *config.objects;
        out.substreams.push_back(std::move(substream));
    }
    return out;
}

// --- EmdfPayload from keyword arguments ----------------------------------------
//
// Its bytes are a Python bytes-like object, `data`, which the vector caster
// KwargBinder would use refuses.
std::vector<std::uint8_t> payload_bytes(const py::buffer& data) {
    const std::vector<std::byte> given = iclforge::python::detail::to_bytes(data);
    std::vector<std::uint8_t> out(given.size());
    std::ranges::transform(given, out.begin(),
                           [](std::byte b) { return std::to_integer<std::uint8_t>(b); });
    return out;
}

iclforge::ac4::EmdfPayload make_payload(py::kwargs kwargs) {
    using iclforge::ac4::EmdfPayload;
    std::vector<std::uint8_t> bytes;
    if (kwargs.contains("data")) {
        bytes = payload_bytes(kwargs["data"].cast<py::buffer>());
        PyDict_DelItemString(kwargs.ptr(), "data");
    }
    EmdfPayload out = iclforge::python::detail::KwargBinder<EmdfPayload>(std::move(kwargs))
                          .field("id", &EmdfPayload::id)
                          .field("sample_offset", &EmdfPayload::sample_offset)
                          .field("duration", &EmdfPayload::duration)
                          .field("group_id", &EmdfPayload::group_id)
                          .field("codec_data", &EmdfPayload::codec_data)
                          .field("discard_unknown", &EmdfPayload::discard_unknown)
                          .field("frame_aligned", &EmdfPayload::frame_aligned)
                          .field("create_duplicate", &EmdfPayload::create_duplicate)
                          .field("remove_duplicate", &EmdfPayload::remove_duplicate)
                          .field("priority", &EmdfPayload::priority)
                          .field("processing_allowed", &EmdfPayload::processing_allowed)
                          .finish();
    out.bytes = std::move(bytes);
    return out;
}

// --- ObjectProperties from keyword arguments -----------------------------------
//
// `x`, `y`, `z` and `width_x`, `width_y`, `width_z` name the elements of
// iclforge::ac4::ObjectProperties::position and ::width, which KwargBinder's member
// pointers cannot reach: they are taken from the keywords first, and the rest
// go through KwargBinder as everywhere else in this extension.
iclforge::ac4::ObjectProperties make_properties(py::kwargs kwargs) {
    const iclforge::ac4::ObjectProperties defaults{};
    std::array<double, 3> position = defaults.position;
    std::array<double, 3> width = defaults.width;
    const auto take = [&kwargs](const char* name, double& value) {
        if (kwargs.contains(name)) {
            value = kwargs[name].cast<double>();
            PyDict_DelItemString(kwargs.ptr(), name);
        }
    };
    take("x", position[0]);
    take("y", position[1]);
    take("z", position[2]);
    take("width_x", width[0]);
    take("width_y", width[1]);
    take("width_z", width[2]);
    iclforge::ac4::ObjectProperties out =
        iclforge::python::detail::KwargBinder<iclforge::ac4::ObjectProperties>(std::move(kwargs))
            .field("active", &iclforge::ac4::ObjectProperties::active)
            .field("gain_db", &iclforge::ac4::ObjectProperties::gain_db)
            .field("priority", &iclforge::ac4::ObjectProperties::priority)
            .field("zone_mask", &iclforge::ac4::ObjectProperties::zone_mask)
            .field("enable_elevation", &iclforge::ac4::ObjectProperties::enable_elevation)
            .field("snap", &iclforge::ac4::ObjectProperties::snap)
            .field("screen_factor", &iclforge::ac4::ObjectProperties::screen_factor)
            .field("depth_exponent", &iclforge::ac4::ObjectProperties::depth_exponent)
            .field("distance", &iclforge::ac4::ObjectProperties::distance)
            .field("divergence", &iclforge::ac4::ObjectProperties::divergence)
            .field("trim_disabled", &iclforge::ac4::ObjectProperties::trim_disabled)
            .field("headphone_render_mode", &iclforge::ac4::ObjectProperties::headphone_render_mode)
            .field("head_track_disabled", &iclforge::ac4::ObjectProperties::head_track_disabled)
            .finish();
    out.position = position;
    out.width = width;
    return out;
}

}  // namespace

namespace iclforge::inline v1::python {

namespace py = pybind11;
using detail::KwargBinder;
using detail::to_bytes;

void register_ac4(py::module_& m) {
    // --- exceptions ----------------------------------------------------------
    // Defined on the extension module itself, beside Ac3Error and its subclasses
    // (iclforge/__init__.py re-exports them). Ac4Error is a ValueError, which
    // is what AC-4 failures raised before they had types of their own.
    static py::exception<std::runtime_error> ac4_error(m, "Ac4Error", PyExc_ValueError);
    static py::exception<std::runtime_error> decode_error(m, "Ac4DecodeError", ac4_error.ptr());
    static py::exception<std::runtime_error> encode_error(m, "Ac4EncodeError", ac4_error.ptr());

    // Constructed through PyObject_CallFunction, as bindings.cpp's translator
    // does, so `.error` can be attached to a real instance before it becomes
    // the active exception.
    py::register_exception_translator([](std::exception_ptr p) {
        if (!p) {
            return;
        }
        try {
            std::rethrow_exception(p);
        } catch (const DecodeFailure& e) {
            py::object exc = py::reinterpret_steal<py::object>(
                PyObject_CallFunction(decode_error.ptr(), "s", e.what()));
            exc.attr("error") = py::cast(e.code);
            PyErr_SetObject(decode_error.ptr(), exc.ptr());
        } catch (const EncodeFailure& e) {
            py::object exc = py::reinterpret_steal<py::object>(
                PyObject_CallFunction(encode_error.ptr(), "s", e.what()));
            exc.attr("error") = py::cast(e.code);
            PyErr_SetObject(encode_error.ptr(), exc.ptr());
        }
    });

    auto ac4_module = m.def_submodule(
        "ac4",
        "AC-4 decode/encode (ETSI TS 103 190-1 V1.4.1, TS 103 190-2 V1.3.1) - "
        "iclforge::ac4::Decoder/"
        "iclforge::ac4::Encoder bound directly. See libs/ac4/include/iclforge/ac4/decoder/decoder.hpp "
        "and "
        "libs/ac4/include/iclforge/ac4/encoder/encoder.hpp for the full scope statement and what each "
        "refuses; this binding covers a subset of both - see this file's own header comment.");

    // --- enums ---------------------------------------------------------------
    // Every value keeps its C++ name verbatim (kXxx), as every other enum in
    // this extension does (ac3.Acmod.kDualMono, not ac3.Acmod.DualMono) - no
    // .export_values(), matching that same convention.

    py::enum_<iclforge::ac4::Speaker>(
        ac4_module, "Speaker",
        "Where a decoded channel is meant to be heard (Part 1 clause D.1, "
        "Part 2 clause A.3).")
        .value("kLeft", iclforge::ac4::Speaker::kLeft)
        .value("kRight", iclforge::ac4::Speaker::kRight)
        .value("kCentre", iclforge::ac4::Speaker::kCentre)
        .value("kLfe", iclforge::ac4::Speaker::kLfe)
        .value("kLeftSurround", iclforge::ac4::Speaker::kLeftSurround,
               "Ls: a side speaker in the 7.X modes")
        .value("kRightSurround", iclforge::ac4::Speaker::kRightSurround)
        .value("kLeftBack", iclforge::ac4::Speaker::kLeftBack, "Lb, in 7.X 3/4/0 and 7.X.4")
        .value("kRightBack", iclforge::ac4::Speaker::kRightBack)
        .value("kLeftWide", iclforge::ac4::Speaker::kLeftWide, "Lw, in 7.X 5/2/0")
        .value("kRightWide", iclforge::ac4::Speaker::kRightWide)
        .value("kTopFrontLeft", iclforge::ac4::Speaker::kTopFrontLeft,
               "Tfl, in 7.X 3/2/2 and the X.4 layouts")
        .value("kTopFrontRight", iclforge::ac4::Speaker::kTopFrontRight)
        .value("kTopBackLeft", iclforge::ac4::Speaker::kTopBackLeft, "Tbl, in the X.4 layouts")
        .value("kTopBackRight", iclforge::ac4::Speaker::kTopBackRight)
        .value("kTopSideLeft", iclforge::ac4::Speaker::kTopSideLeft,
               "Tsl, the top pair of the X.2 layouts")
        .value("kTopSideRight", iclforge::ac4::Speaker::kTopSideRight)
        .value("kLfe2", iclforge::ac4::Speaker::kLfe2, "the second LFE a bed can assign")
        .value("kLeftScreen", iclforge::ac4::Speaker::kLeftScreen,
               "Lscr, the screen edge pair of the 9.X.4 layouts")
        .value("kRightScreen", iclforge::ac4::Speaker::kRightScreen)
        .value("kTopFrontCentre", iclforge::ac4::Speaker::kTopFrontCentre, "Tfc, in 22.2")
        .value("kTopBackCentre", iclforge::ac4::Speaker::kTopBackCentre, "Tbc, in 22.2")
        .value("kTopCentre", iclforge::ac4::Speaker::kTopCentre, "Tc, in 22.2")
        .value("kBottomFrontLeft", iclforge::ac4::Speaker::kBottomFrontLeft, "Bfl, in 22.2")
        .value("kBottomFrontRight", iclforge::ac4::Speaker::kBottomFrontRight)
        .value("kBottomFrontCentre", iclforge::ac4::Speaker::kBottomFrontCentre)
        .value("kCentreBack", iclforge::ac4::Speaker::kCentreBack, "Cb, in 22.2");

    py::enum_<iclforge::ac4::ObjectKind>(ac4_module, "ObjectKind",
                               "bed_dyn_obj_assignment() (Part 2 clause 6.2.1.10).")
        .value("kBed", iclforge::ac4::ObjectKind::kBed)
        .value("kDyn", iclforge::ac4::ObjectKind::kDyn)
        .value("kIsf", iclforge::ac4::ObjectKind::kIsf, "intermediate spatial format");

    py::enum_<iclforge::ac4::DownmixTarget>(
        ac4_module, "DownmixTarget",
        "The layout Decoder.decode() renders decoded channels to (Part 1 clause 6.2.17; "
        "Part 2 clause 5.10.2 for the immersive element).")
        .value("kAsCoded", iclforge::ac4::DownmixTarget::kAsCoded, "the channels as coded")
        .value("k5X", iclforge::ac4::DownmixTarget::k5X,
               "a 7.X element's channels folded to 5.X (Table 219)")
        .value("kStereo", iclforge::ac4::DownmixTarget::kStereo,
               "Lo/Ro or Lt/Rt per the stream's preference")
        .value("kLoRo", iclforge::ac4::DownmixTarget::kLoRo)
        .value("kLtRt", iclforge::ac4::DownmixTarget::kLtRt)
        .value("kMono", iclforge::ac4::DownmixTarget::kMono, "L + R of the stereo downmix")
        .value("k7X4", iclforge::ac4::DownmixTarget::k7X4,
               "the immersive element's other layouts (Part 2 Tables 38-42)")
        .value("k7X2", iclforge::ac4::DownmixTarget::k7X2)
        .value("k7X0", iclforge::ac4::DownmixTarget::k7X0)
        .value("k5X4", iclforge::ac4::DownmixTarget::k5X4)
        .value("k5X2", iclforge::ac4::DownmixTarget::k5X2);

    py::enum_<iclforge::ac4::DrcMode>(ac4_module, "DrcMode",
                                      "Part 1 Table 161's DRC decoder modes.")
        .value("kOff", iclforge::ac4::DrcMode::kOff, "no compression: the output level gain alone")
        .value("kDefault", iclforge::ac4::DrcMode::kDefault,
               "the mode clause 5.7.9.2 selects for the output level")
        .value("kHomeTheatre", iclforge::ac4::DrcMode::kHomeTheatre)
        .value("kFlatPanelTv", iclforge::ac4::DrcMode::kFlatPanelTv)
        .value("kPortableSpeakers", iclforge::ac4::DrcMode::kPortableSpeakers)
        .value("kPortableHeadphones", iclforge::ac4::DrcMode::kPortableHeadphones);

    py::enum_<iclforge::ac4::AssociatedType>(
        ac4_module, "AssociatedType",
        "Part 1 Table 92's refinements of associated audio (PresentationChoice.associated_type).")
        .value("kAny", iclforge::ac4::AssociatedType::kAny, "whatever content_classifier says")
        .value("kAudioDescription", iclforge::ac4::AssociatedType::kAudioDescription)
        .value("kAudioDescriptionSubtitles",
               iclforge::ac4::AssociatedType::kAudioDescriptionSubtitles)
        .value("kSpokenSubtitles", iclforge::ac4::AssociatedType::kSpokenSubtitles)
        .value("kEmergencyInformation", iclforge::ac4::AssociatedType::kEmergencyInformation);

    py::enum_<iclforge::ac4::ConcealmentPolicy>(
        ac4_module, "ConcealmentPolicy",
        "What Decoder.decode() does with a frame that will not decode (DecoderConfig.concealment). "
        "kNone, the default, raises instead.")
        .value("kNone", iclforge::ac4::ConcealmentPolicy::kNone)
        .value("kRepeatFade", iclforge::ac4::ConcealmentPolicy::kRepeatFade,
               "the last good frame again, fading 20 dB per 32 ms lost in a row")
        .value("kMute", iclforge::ac4::ConcealmentPolicy::kMute,
               "silence, the last good frame's overlap playing out through it");

    py::enum_<iclforge::ac4::ConcealmentAction>(ac4_module, "ConcealmentAction",
                                      "What a concealed frame's decode() did (Concealment.action).")
        .value("kRepeatFade", iclforge::ac4::ConcealmentAction::kRepeatFade)
        .value("kMute", iclforge::ac4::ConcealmentAction::kMute);

    py::enum_<iclforge::ac4::DecodeError>(
        ac4_module, "DecodeError",
        "Why a frame did not decode (Concealment.error; Decoder.decode() raises ValueError with "
        "this text - see describe() in the C++ header - when no concealment policy applies).")
        .value("kTruncated", iclforge::ac4::DecodeError::kTruncated)
        .value("kInvalidToc", iclforge::ac4::DecodeError::kInvalidToc)
        .value("kInvalidStream", iclforge::ac4::DecodeError::kInvalidStream)
        .value("kUnsupported", iclforge::ac4::DecodeError::kUnsupported, "legal AC-4 this decoder does not read yet")
        .value("kMissingIFrame", iclforge::ac4::DecodeError::kMissingIFrame);

    py::enum_<iclforge::ac4::DecodingMode>(
        ac4_module, "DecodingMode",
        "Part 2 clause 4.7: full decoding, or core decoding (5.X.2) for low-complexity platforms.")
        .value("kFull", iclforge::ac4::DecodingMode::kFull)
        .value("kCore", iclforge::ac4::DecodingMode::kCore);

    py::enum_<iclforge::ac4::CodecMode>(
        ac4_module, "CodecMode",
        "The channel element's codec mode (Part 1 clause 4.3.6.1) or the immersive element's "
        "(Part 2 clause 6.3.5.1, Table 73).")
        .value("kAuto", iclforge::ac4::CodecMode::kAuto, "chosen from the rate - see the C++ header for the table")
        .value("kSimple", iclforge::ac4::CodecMode::kSimple, "the audio spectral frontend over the whole band")
        .value("kAspx", iclforge::ac4::CodecMode::kAspx)
        .value("kAspxAcpl1", iclforge::ac4::CodecMode::kAspxAcpl1, "experimental.acpl only")
        .value("kAspxAcpl2", iclforge::ac4::CodecMode::kAspxAcpl2)
        .value("kAspxAcpl3", iclforge::ac4::CodecMode::kAspxAcpl3)
        .value("kScpl", iclforge::ac4::CodecMode::kScpl, "the immersive layouts (Part 2 Table 73)")
        .value("kAspxScpl", iclforge::ac4::CodecMode::kAspxScpl)
        .value("kAspxAjcc", iclforge::ac4::CodecMode::kAspxAjcc, "experimental.ajcc only");

    py::enum_<iclforge::ac4::RateMode>(ac4_module, "RateMode",
                                       "How frames share the rate (Part 1 Table 81's wait_frames).")
        .value("kConstant", iclforge::ac4::RateMode::kConstant,
               "every frame's exact share, to the byte")
        .value("kAverage", iclforge::ac4::RateMode::kAverage,
               "frames lend each other bytes within the decoder's buffer")
        .value("kVariable", iclforge::ac4::RateMode::kVariable,
               "as kAverage without the buffer limit");

    py::enum_<iclforge::ac4::EncodeError>(
        ac4_module, "EncodeError",
        "Why an encoder refused (Ac4EncodeError.error): the configuration, or the input.")
        .value("kInvalidConfig", iclforge::ac4::EncodeError::kInvalidConfig,
               "a configuration the encoder does not write - Encoder.refusal_reason() says why")
        .value("kInvalidInput", iclforge::ac4::EncodeError::kInvalidInput,
               "a channel count or lengths that do not match, or a sample that is not finite");

    py::enum_<iclforge::ac4::BedChannel>(
        ac4_module, "BedChannel",
        "The loudspeaker a bed object plays from: Part 2 Table 66's nonstd_bed_channel_assignment.")
        .value("kLeft", iclforge::ac4::BedChannel::kLeft)
        .value("kRight", iclforge::ac4::BedChannel::kRight)
        .value("kCentre", iclforge::ac4::BedChannel::kCentre)
        .value("kLeftSurround", iclforge::ac4::BedChannel::kLeftSurround)
        .value("kRightSurround", iclforge::ac4::BedChannel::kRightSurround)
        .value("kLeftBack", iclforge::ac4::BedChannel::kLeftBack)
        .value("kRightBack", iclforge::ac4::BedChannel::kRightBack)
        .value("kTopFrontLeft", iclforge::ac4::BedChannel::kTopFrontLeft)
        .value("kTopFrontRight", iclforge::ac4::BedChannel::kTopFrontRight)
        .value("kTopSideLeft", iclforge::ac4::BedChannel::kTopSideLeft)
        .value("kTopSideRight", iclforge::ac4::BedChannel::kTopSideRight)
        .value("kTopBackLeft", iclforge::ac4::BedChannel::kTopBackLeft)
        .value("kTopBackRight", iclforge::ac4::BedChannel::kTopBackRight)
        .value("kLeftWide", iclforge::ac4::BedChannel::kLeftWide)
        .value("kRightWide", iclforge::ac4::BedChannel::kRightWide);

    py::enum_<iclforge::ac4::ObjectCoding>(ac4_module, "ObjectCoding",
                                 "How an object substream's objects are coded.")
        .value("kAjoc", iclforge::ac4::ObjectCoding::kAjoc,
               "an A-JOC substream (Part 2 clause 5.7): a downmix and the matrices that rebuild "
               "the objects")
        .value("kDirect", iclforge::ac4::ObjectCoding::kDirect,
               "direct-coded object substreams (clause 6.2.1.11): dynamic objects and the LFE");

    py::enum_<iclforge::ac4::AjocDownmix>(ac4_module, "AjocDownmix",
                                "A-JOC's downmix, which Part 2 leaves to the encoder.")
        .value("kComputed", iclforge::ac4::AjocDownmix::kComputed,
               "downmix signals the encoder computes, each the sum of a group of objects")
        .value("kStatic50", iclforge::ac4::AjocDownmix::kStatic50,
               "a static 5.0 bed the objects are panned onto by X and Y")
        .value("kStatic51", iclforge::ac4::AjocDownmix::kStatic51,
               "a static 5.1 bed, the LFE object on the LFE");

    py::enum_<iclforge::ac4::AdditionalPair>(
        ac4_module, "AdditionalPair",
        "The 7.X element's pair beyond L, R, C, Ls and Rs (Part 1 Table 88).")
        .value("kNone", iclforge::ac4::AdditionalPair::kNone)
        .value("kBack", iclforge::ac4::AdditionalPair::kBack, "3/4/0: Lb and Rb")
        .value("kWide", iclforge::ac4::AdditionalPair::kWide, "5/2/0: Lw and Rw")
        .value("kTopFront", iclforge::ac4::AdditionalPair::kTopFront, "3/2/2: Tfl and Tfr");

    py::enum_<iclforge::ac4::LoudnessPractice>(
        ac4_module, "LoudnessPractice",
        "The practice the programme loudness was measured by (Part 1 Table 156).")
        .value("kNotIndicated", iclforge::ac4::LoudnessPractice::kNotIndicated)
        .value("kAtscA85", iclforge::ac4::LoudnessPractice::kAtscA85)
        .value("kEbuR128", iclforge::ac4::LoudnessPractice::kEbuR128)
        .value("kAribTrB32", iclforge::ac4::LoudnessPractice::kAribTrB32)
        .value("kFreeTvOp59", iclforge::ac4::LoudnessPractice::kFreeTvOp59)
        .value("kManual", iclforge::ac4::LoudnessPractice::kManual)
        .value("kConsumerLeveller", iclforge::ac4::LoudnessPractice::kConsumerLeveller);

    py::enum_<iclforge::ac4::DialogueGating>(ac4_module, "DialogueGating",
                                             "How dialogue was gated (Part 1 Table 157).")
        .value("kNotIndicated", iclforge::ac4::DialogueGating::kNotIndicated)
        .value("kCentreOrLeftRight", iclforge::ac4::DialogueGating::kCentreOrLeftRight,
               "automated, on C or on the power sum of L and R")
        .value("kLeftCentreRight", iclforge::ac4::DialogueGating::kLeftCentreRight,
               "automated, on each front channel")
        .value("kManual", iclforge::ac4::DialogueGating::kManual);

    py::enum_<iclforge::ac4::DrcProfile>(ac4_module, "DrcProfile",
                                         "A DRC compression profile (Part 1 Table 160).")
        .value("kNone", iclforge::ac4::DrcProfile::kNone)
        .value("kFilmStandard", iclforge::ac4::DrcProfile::kFilmStandard)
        .value("kFilmLight", iclforge::ac4::DrcProfile::kFilmLight)
        .value("kMusicStandard", iclforge::ac4::DrcProfile::kMusicStandard)
        .value("kMusicLight", iclforge::ac4::DrcProfile::kMusicLight)
        .value("kSpeech", iclforge::ac4::DrcProfile::kSpeech);

    py::enum_<iclforge::ac4::PreferredDownmix>(ac4_module, "PreferredDownmix",
                                               "The downmix the stream prefers (Part 1 Table 150).")
        .value("kNotIndicated", iclforge::ac4::PreferredDownmix::kNotIndicated)
        .value("kLoRo", iclforge::ac4::PreferredDownmix::kLoRo)
        .value("kLtRt", iclforge::ac4::PreferredDownmix::kLtRt)
        .value("kLtRtProLogicII", iclforge::ac4::PreferredDownmix::kLtRtProLogicII);

    py::enum_<iclforge::ac4::HeightDownmix>(
        ac4_module, "HeightDownmix",
        "Where a downmix to 5.X takes an immersive layout's top channels (Part 2 clause 6.3.10.3).")
        .value("kFront", iclforge::ac4::HeightDownmix::kFront, "both pairs into L and R")
        .value("kSurround", iclforge::ac4::HeightDownmix::kSurround, "both pairs into Ls and Rs")
        .value("kFrontAndSurround", iclforge::ac4::HeightDownmix::kFrontAndSurround,
               "top front into L and R, top back into Ls and Rs");

    py::enum_<iclforge::ac4::DialogueSource>(ac4_module, "DialogueSource",
                                             "Where dialogue enhancement's parameters come from.")
        .value("kMarkedChannels", iclforge::ac4::DialogueSource::kMarkedChannels,
               "the channels marked carry dialogue alone")
        .value("kStem", iclforge::ac4::DialogueSource::kStem,
               "a dialogue stem, given to Encoder.encode() beside the programme");

    py::enum_<iclforge::ac4::DialogueMethod>(
        ac4_module, "DialogueMethod",
        "How dialogue enhancement raises the dialogue (Part 1 Table 170, clause 5.7.8).")
        .value("kChannelIndependent", iclforge::ac4::DialogueMethod::kChannelIndependent,
               "each channel by its own parameter")
        .value("kMid", iclforge::ac4::DialogueMethod::kMid, "the Mid of L and R")
        .value("kCrossChannel", iclforge::ac4::DialogueMethod::kCrossChannel,
               "from a stem, over two or three channels");

    py::enum_<iclforge::ac4::ContentClassifier>(ac4_module, "ContentClassifier",
                                                "What a substream carries (Part 1 Table 91).")
        .value("kCompleteMain", iclforge::ac4::ContentClassifier::kCompleteMain)
        .value("kMusicAndEffects", iclforge::ac4::ContentClassifier::kMusicAndEffects)
        .value("kVisuallyImpaired", iclforge::ac4::ContentClassifier::kVisuallyImpaired)
        .value("kHearingImpaired", iclforge::ac4::ContentClassifier::kHearingImpaired)
        .value("kDialogue", iclforge::ac4::ContentClassifier::kDialogue)
        .value("kCommentary", iclforge::ac4::ContentClassifier::kCommentary)
        .value("kEmergency", iclforge::ac4::ContentClassifier::kEmergency)
        .value("kVoiceOver", iclforge::ac4::ContentClassifier::kVoiceOver);

    // --- decoder-side plain structs (kwargs-constructible, every field defaulted) --------------

    py::class_<iclforge::ac4::OutputConfig>(
        ac4_module, "OutputConfig",
        "The controls Decoder.set_output() changes from the next frame (Part 1 clauses 5.7.8, "
        "5.7.9, 6.2.17; Part 2 clause 5.10.2 for the immersive element).")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::OutputConfig>(std::move(kwargs))
                .field("output_level_dbfs", &iclforge::ac4::OutputConfig::output_level_dbfs)
                .field("drc", &iclforge::ac4::OutputConfig::drc)
                .field("headphones", &iclforge::ac4::OutputConfig::headphones)
                .field("dialogue_enhancement_db",
                       &iclforge::ac4::OutputConfig::dialogue_enhancement_db)
                .field("downmix", &iclforge::ac4::OutputConfig::downmix)
                .field("mix_lfe", &iclforge::ac4::OutputConfig::mix_lfe)
                .field("dialogue_gain_db", &iclforge::ac4::OutputConfig::dialogue_gain_db)
                .field("associated_gain_db", &iclforge::ac4::OutputConfig::associated_gain_db)
                .finish();
        }))
        .def_readwrite("output_level_dbfs", &iclforge::ac4::OutputConfig::output_level_dbfs)
        .def_readwrite("drc", &iclforge::ac4::OutputConfig::drc)
        .def_readwrite("headphones", &iclforge::ac4::OutputConfig::headphones)
        .def_readwrite("dialogue_enhancement_db",
                       &iclforge::ac4::OutputConfig::dialogue_enhancement_db)
        .def_readwrite("downmix", &iclforge::ac4::OutputConfig::downmix)
        .def_readwrite("mix_lfe", &iclforge::ac4::OutputConfig::mix_lfe)
        .def_readwrite("dialogue_gain_db", &iclforge::ac4::OutputConfig::dialogue_gain_db)
        .def_readwrite("associated_gain_db", &iclforge::ac4::OutputConfig::associated_gain_db);

    py::class_<iclforge::ac4::PresentationChoice>(
        ac4_module, "PresentationChoice",
        "Which presentation Decoder.decode() decodes (Part 2 clause 4.8.2) - by presentation_id, "
        "by position, or by preference; see select_presentation() in the C++ header for the order.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::PresentationChoice>(std::move(kwargs))
                .field("presentation_id", &iclforge::ac4::PresentationChoice::presentation_id)
                .field("index", &iclforge::ac4::PresentationChoice::index)
                .field("language", &iclforge::ac4::PresentationChoice::language)
                .field("associated", &iclforge::ac4::PresentationChoice::associated)
                .field("associated_type", &iclforge::ac4::PresentationChoice::associated_type)
                .field("headphones", &iclforge::ac4::PresentationChoice::headphones)
                .finish();
        }))
        .def_readwrite("presentation_id", &iclforge::ac4::PresentationChoice::presentation_id)
        .def_readwrite("index", &iclforge::ac4::PresentationChoice::index)
        .def_readwrite("language", &iclforge::ac4::PresentationChoice::language)
        .def_readwrite("associated", &iclforge::ac4::PresentationChoice::associated)
        .def_readwrite("associated_type", &iclforge::ac4::PresentationChoice::associated_type)
        .def_readwrite("headphones", &iclforge::ac4::PresentationChoice::headphones);

    py::class_<iclforge::ac4::DecoderConfig>(
        ac4_module, "DecoderConfig",
        "A decoder's configuration. Decoder.set_output()/set_presentation() change output and "
        "presentation later; the rest is fixed for the decoder. The syntax trace "
        "(iclforge::ac4::DecoderConfig::syntax) is not bound here.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::DecoderConfig>(std::move(kwargs))
                .field("output", &iclforge::ac4::DecoderConfig::output)
                .field("concealment", &iclforge::ac4::DecoderConfig::concealment)
                .field("presentation", &iclforge::ac4::DecoderConfig::presentation)
                .field("level", &iclforge::ac4::DecoderConfig::level)
                .field("decoding", &iclforge::ac4::DecoderConfig::decoding)
                .finish();
        }))
        .def_readwrite("output", &iclforge::ac4::DecoderConfig::output)
        .def_readwrite("concealment", &iclforge::ac4::DecoderConfig::concealment)
        .def_readwrite("presentation", &iclforge::ac4::DecoderConfig::presentation)
        .def_readwrite("level", &iclforge::ac4::DecoderConfig::level)
        .def_readwrite("decoding", &iclforge::ac4::DecoderConfig::decoding);

    // --- decoded-frame pieces (read-only: these only ever come from a decode) -----------------

    py::class_<iclforge::ac4::Concealment>(
        ac4_module, "Concealment",
        "What decode() did on a concealed frame (DecodedFrame.concealed) - why the real frame "
        "did not decode, and how the concealed one was made.")
        .def_readonly("error", &iclforge::ac4::Concealment::error)
        .def_readonly("action", &iclforge::ac4::Concealment::action);

    // The Decoder reports one and the Encoder takes it: an object's metadata is the same
    // structure both ways (ac4/ac4.hpp), so its fields are settable, and the constructor
    // starts from iclforge::ac4::ObjectProperties{}'s defaults (priority 1, depth exponent 1, the
    // room's centre) rather than zeroes.
    py::class_<iclforge::ac4::ObjectProperties>(
        ac4_module, "ObjectProperties",
        "One block update of an object's metadata (Part 2 Annex F.2-F.10), as the Decoder "
        "reports it and the Encoder takes it. x/y/z and width_x/width_y/width_z are Annex F.2's "
        "position and F.6's width: X and Y 0 to 1 in steps of 1/62, Z -1 to 1 in steps of 1/15, "
        "each width 0 to 1 in steps of 1/31. gain_db is +15 to -49 dB in steps of 1, or -inf; "
        "priority 0 to 1 in steps of 1/31; zone_mask 0 to 7; screen_factor 0 or 1/8 to 1 in "
        "steps of 1/8; depth_exponent exactly 0.25, 0.5, 1 or 2; distance 1 or more, or inf; "
        "divergence 0 to 1; headphone_render_mode 0 to 3. The Encoder writes each to the nearest "
        "its code has and refuses one off its range.")
        .def(py::init([](py::kwargs kwargs) { return make_properties(std::move(kwargs)); }))
        .def_readwrite("active", &iclforge::ac4::ObjectProperties::active)
        .def_readwrite("gain_db", &iclforge::ac4::ObjectProperties::gain_db)
        .def_readwrite("priority", &iclforge::ac4::ObjectProperties::priority)
        .def_property(
            "x", [](const iclforge::ac4::ObjectProperties& p) { return p.position[0]; },
            [](iclforge::ac4::ObjectProperties& p, double v) { p.position[0] = v; })
        .def_property(
            "y", [](const iclforge::ac4::ObjectProperties& p) { return p.position[1]; },
            [](iclforge::ac4::ObjectProperties& p, double v) { p.position[1] = v; })
        .def_property(
            "z", [](const iclforge::ac4::ObjectProperties& p) { return p.position[2]; },
            [](iclforge::ac4::ObjectProperties& p, double v) { p.position[2] = v; })
        .def_readwrite("zone_mask", &iclforge::ac4::ObjectProperties::zone_mask)
        .def_readwrite("enable_elevation", &iclforge::ac4::ObjectProperties::enable_elevation)
        .def_readwrite("snap", &iclforge::ac4::ObjectProperties::snap)
        .def_property(
            "width_x", [](const iclforge::ac4::ObjectProperties& p) { return p.width[0]; },
            [](iclforge::ac4::ObjectProperties& p, double v) { p.width[0] = v; })
        .def_property(
            "width_y", [](const iclforge::ac4::ObjectProperties& p) { return p.width[1]; },
            [](iclforge::ac4::ObjectProperties& p, double v) { p.width[1] = v; })
        .def_property(
            "width_z", [](const iclforge::ac4::ObjectProperties& p) { return p.width[2]; },
            [](iclforge::ac4::ObjectProperties& p, double v) { p.width[2] = v; })
        .def_readwrite("screen_factor", &iclforge::ac4::ObjectProperties::screen_factor)
        .def_readwrite("depth_exponent", &iclforge::ac4::ObjectProperties::depth_exponent)
        .def_readwrite("distance", &iclforge::ac4::ObjectProperties::distance)
        .def_readwrite("divergence", &iclforge::ac4::ObjectProperties::divergence)
        .def_readwrite("trim_disabled", &iclforge::ac4::ObjectProperties::trim_disabled)
        .def_readwrite("headphone_render_mode",
                       &iclforge::ac4::ObjectProperties::headphone_render_mode)
        .def_readwrite("head_track_disabled",
                       &iclforge::ac4::ObjectProperties::head_track_disabled);

    py::class_<iclforge::ac4::ObjectUpdate>(
        ac4_module, "ObjectUpdate",
        "One block update of an object's metadata within a decoded frame (Part 2 Annex F.11): "
        "`sample` is the output sample of the frame it takes effect at, counted with the "
        "decoder's delay as the frame's channels are, `ramp_samples` the samples a renderer "
        "takes to move to `properties` from what was in force.")
        .def_readonly("sample", &iclforge::ac4::ObjectUpdate::sample)
        .def_readonly("ramp_samples", &iclforge::ac4::ObjectUpdate::ramp_samples)
        .def_readonly("properties", &iclforge::ac4::ObjectUpdate::properties);

    py::class_<iclforge::ac4::DecodedObject>(
        ac4_module, "DecodedObject",
        "One object of a presentation with object audio (Part 2 clause 4.8.3.4) - a bed or "
        "dynamic object; an intermediate spatial format's objects are rendered into "
        "DecodedFrame.channels instead, not listed here. `properties` is what is in force at the "
        "frame's first sample and `updates` the block updates within the frame, in the order "
        "they take effect. The objects of a frame come in the decoder's order, not the "
        "encoder's input order: the LFE first, then the bed objects, then the dynamic objects, "
        "each group in the order the encoder's ObjectsConfig lists it.")
        .def_readonly("kind", &iclforge::ac4::DecodedObject::kind)
        .def_readonly("lfe", &iclforge::ac4::DecodedObject::lfe)
        .def_readonly("speaker", &iclforge::ac4::DecodedObject::speaker)
        .def_property_readonly(
            "samples",
            [](py::object self) {
                return float_view(self.cast<const iclforge::ac4::DecodedObject&>().samples, self);
            })
        .def_readonly("properties", &iclforge::ac4::DecodedObject::properties)
        .def_readonly("updates", &iclforge::ac4::DecodedObject::updates);

    py::class_<iclforge::ac4::DecodedFrame>(
        ac4_module, "DecodedFrame",
        "One frame of Decoder.decode() output. `channels` is planar PCM at full scale 1.0, the "
        "decoder's delay already applied (Decoder.latency_samples); `samples` is its length.")
        .def_readonly("sample_rate_hz", &iclforge::ac4::DecodedFrame::sample_rate_hz)
        .def_readonly("sequence_counter", &iclforge::ac4::DecodedFrame::sequence_counter)
        .def_readonly("presentation_index", &iclforge::ac4::DecodedFrame::presentation)
        .def_readonly("presentation_id", &iclforge::ac4::DecodedFrame::presentation_id)
        .def_readonly("speakers", &iclforge::ac4::DecodedFrame::speakers)
        .def_property_readonly("channels", [](py::object self) {
            return channel_views(self.cast<const iclforge::ac4::DecodedFrame&>().channels, self);
        })
        .def_readonly("samples", &iclforge::ac4::DecodedFrame::samples)
        .def_readonly("concealed", &iclforge::ac4::DecodedFrame::concealed)
        .def_readonly("objects", &iclforge::ac4::DecodedFrame::objects);

    py::class_<iclforge::ac4::PresentationInfo>(
        ac4_module, "PresentationInfo",
        "One presentation of the last frame's table of contents (Decoder.presentations), as the "
        "frames read so far have sent it.")
        .def_readonly("index", &iclforge::ac4::PresentationInfo::index)
        .def_readonly("presentation_id", &iclforge::ac4::PresentationInfo::presentation_id)
        .def_readonly("md_compat", &iclforge::ac4::PresentationInfo::md_compat)
        .def_readonly("enabled", &iclforge::ac4::PresentationInfo::enabled)
        .def_readonly("alternative", &iclforge::ac4::PresentationInfo::alternative)
        .def_readonly("pre_virtualized", &iclforge::ac4::PresentationInfo::pre_virtualized)
        .def_readonly("name", &iclforge::ac4::PresentationInfo::name)
        .def_readonly("language", &iclforge::ac4::PresentationInfo::language)
        .def_readonly("decodable", &iclforge::ac4::PresentationInfo::decodable,
                      "whether this decoder turns every substream of it into PCM")
        .def_readonly("selectable", &iclforge::ac4::PresentationInfo::selectable,
                      "whether select_presentation() may choose it at the decoder's level")
        .def_readonly("speakers", &iclforge::ac4::PresentationInfo::speakers);

    py::class_<iclforge::ac4::LoudnessInfo>(
        ac4_module, "LoudnessInfo",
        "Part 1 clause 4.3.12's loudness values as the stream sends them (Decoder.metadata_loudness). "
        "DrcInfo/DialogueEnhancementInfo/DownmixInfo detail is not bound here.")
        .def_readonly("dialnorm_dbfs", &iclforge::ac4::LoudnessInfo::dialnorm_dbfs)
        .def_readonly("integrated_lkfs", &iclforge::ac4::LoudnessInfo::integrated_lkfs)
        .def_readonly("true_peak_dbtp", &iclforge::ac4::LoudnessInfo::true_peak_dbtp)
        .def_readonly("loudness_range_lu", &iclforge::ac4::LoudnessInfo::loudness_range_lu);

    // --- Decoder ---------------------------------------------------------------

    py::class_<iclforge::ac4::Decoder>(
        ac4_module, "Decoder",
        "One decoder per stream - configuration sent only in I-frames persists until a change of "
        "source (Part 1 clause 4.3.3.2.2). See the C++ header for what it refuses.")
        .def(py::init<>())
        .def(py::init<const iclforge::ac4::DecoderConfig&>(), py::arg("config"))
        .def(
            "decode",
            [](iclforge::ac4::Decoder& self, const py::buffer& frame) -> py::object {
                const auto bytes = to_bytes(frame);
                std::optional<iclforge::ac4::DecodedFrame> result;
                {
                    py::gil_scoped_release release;
                    auto decoded = self.decode(bytes);
                    if (!decoded) {
                        throw DecodeFailure(decoded.error());
                    }
                    result = std::move(*decoded);
                }
                return result ? py::cast(*result) : py::none();
            },
            py::arg("frame"),
            "Decode one raw_ac4_frame (an ac4.sync_frame payload with the sync word and "
            "frame_size stripped, or an MP4 sample). None when the frame has no output yet (its "
            "substreams need configuration no I-frame has sent). Raises Ac4DecodeError - a "
            "ValueError carrying the table of contents' or a substream's DecodeError, described, "
            "as `.error` - when it does not read, unless DecoderConfig.concealment supplies a "
            "frame in its place.")
        .def("set_output", &iclforge::ac4::Decoder::set_output, py::arg("output"),
             "The output processing, from the next frame.")
        .def_property_readonly("output", &iclforge::ac4::Decoder::output)
        .def("set_presentation", &iclforge::ac4::Decoder::set_presentation, py::arg("choice"),
             "The presentation choice, from the next frame.")
        .def_property_readonly(
            "presentations",
            [](const iclforge::ac4::Decoder& self) {
                const auto span = self.presentations();
                return std::vector<iclforge::ac4::PresentationInfo>(span.begin(), span.end());
            },
            "The presentations of the last frame read, table-of-contents order; empty before one.")
        .def_property_readonly(
            "metadata_loudness",
            [](const iclforge::ac4::Decoder& self) { return self.metadata().loudness; },
            "The loudness metadata of the presentation the last frame selected.")
        .def_property_readonly(
            "refusal_reason",
            [](const iclforge::ac4::Decoder& self) { return std::string(self.refusal_reason()); },
            "Why the last decode() failed, returned nothing or returned a concealed frame; empty "
            "after a decode() that decoded its frame outright.")
        .def_property_readonly("latency_samples", &iclforge::ac4::Decoder::latency_samples)
        .def("reset", &iclforge::ac4::Decoder::reset, "Forgets everything carried between frames.");

    // --- encoder-side plain structs ---------------------------------------------

    py::class_<iclforge::ac4::ObjectConfig>(
        ac4_module, "ObjectConfig",
        "One object of an ObjectsConfig, the input channel at its index: a bed object from the "
        "loudspeaker `bed`, or a dynamic object where `bed` is None; the LFE where `lfe` is set "
        "(at most one object's; its bed channel and position are ignored). `properties` is what "
        "is in force from the first sample.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::ObjectConfig>(std::move(kwargs))
                .field("bed", &iclforge::ac4::ObjectConfig::bed)
                .field("lfe", &iclforge::ac4::ObjectConfig::lfe)
                .field("properties", &iclforge::ac4::ObjectConfig::properties)
                .finish();
        }))
        .def_readwrite("bed", &iclforge::ac4::ObjectConfig::bed)
        .def_readwrite("lfe", &iclforge::ac4::ObjectConfig::lfe)
        .def_readwrite("properties", &iclforge::ac4::ObjectConfig::properties);

    py::class_<iclforge::ac4::ObjectsConfig>(
        ac4_module, "ObjectsConfig",
        "The objects of the one object substream a stream can have, and how they are coded "
        "(EncoderConfig.objects, with experimental.objects). The limits are the encoder's: 1 to "
        "64 objects, at most one the LFE and at least one not; as A-JOC, a computed downmix of "
        "`downmix_signals` signals - 1 to 11, no more than the full-band objects - or a static "
        "5.0 bed (no LFE object) or 5.1 bed (with one), and `parameter_bands` one of 23, 15, 12, "
        "9, 7, 5, 3 or 1; direct-coded, dynamic objects and the LFE only; frame_rate_index 13 "
        "only. Encoder.refusal_reason() names the rule a configuration breaks. Assign a whole "
        "list to `objects`: reading it gives a copy.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::ObjectsConfig>(std::move(kwargs))
                .field("objects", &iclforge::ac4::ObjectsConfig::objects)
                .field("coding", &iclforge::ac4::ObjectsConfig::coding)
                .field("downmix", &iclforge::ac4::ObjectsConfig::downmix)
                .field("downmix_signals", &iclforge::ac4::ObjectsConfig::downmix_signals)
                .field("decorrelation", &iclforge::ac4::ObjectsConfig::decorrelation)
                .field("parameter_bands", &iclforge::ac4::ObjectsConfig::parameter_bands)
                .field("coarse", &iclforge::ac4::ObjectsConfig::coarse)
                .field("screen_size_ratio_code",
                       &iclforge::ac4::ObjectsConfig::screen_size_ratio_code)
                .field("bed_object_chan_distribute",
                       &iclforge::ac4::ObjectsConfig::bed_object_chan_distribute)
                .finish();
        }))
        .def_readwrite("objects", &iclforge::ac4::ObjectsConfig::objects)
        .def_readwrite("coding", &iclforge::ac4::ObjectsConfig::coding)
        .def_readwrite("downmix", &iclforge::ac4::ObjectsConfig::downmix)
        .def_readwrite(
            "downmix_signals", &iclforge::ac4::ObjectsConfig::downmix_signals,
            "a computed downmix's signals; None takes one a 32 kbps of the rate, up to 10")
        .def_readwrite("decorrelation", &iclforge::ac4::ObjectsConfig::decorrelation)
        .def_readwrite("parameter_bands", &iclforge::ac4::ObjectsConfig::parameter_bands,
                       "A-JOC's parameter bands (Table 78); None takes 23, 15 or 12 by the rate")
        .def_readwrite("coarse", &iclforge::ac4::ObjectsConfig::coarse)
        .def_readwrite("screen_size_ratio_code",
                       &iclforge::ac4::ObjectsConfig::screen_size_ratio_code,
                       "oamd_common_data()'s master_screen_size_ratio_code, 0 to 31; None sends "
                       "b_default_screen_size_ratio")
        .def_readwrite("bed_object_chan_distribute",
                       &iclforge::ac4::ObjectsConfig::bed_object_chan_distribute);

    py::class_<iclforge::ac4::ObjectMetadataUpdate>(
        ac4_module, "ObjectMetadataUpdate",
        "A change to an object's metadata, given to Encoder.encode() with the input it belongs "
        "to: from input sample `sample` of that call's channels (0 its first, and any later one) "
        "object `object` - an index into ObjectsConfig.objects - moves to `properties` over "
        "`ramp_samples` (0 to 2047, or 2048). The decoder reports it at the output sample the "
        "input sample comes out at (Encoder.delay_samples + Encoder.decoder_delay_samples "
        "later), to within 32 samples.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::ObjectMetadataUpdate>(std::move(kwargs))
                .field("object", &iclforge::ac4::ObjectMetadataUpdate::object)
                .field("sample", &iclforge::ac4::ObjectMetadataUpdate::sample)
                .field("ramp_samples", &iclforge::ac4::ObjectMetadataUpdate::ramp_samples)
                .field("properties", &iclforge::ac4::ObjectMetadataUpdate::properties)
                .finish();
        }))
        .def_readwrite("object", &iclforge::ac4::ObjectMetadataUpdate::object)
        .def_readwrite("sample", &iclforge::ac4::ObjectMetadataUpdate::sample)
        .def_readwrite("ramp_samples", &iclforge::ac4::ObjectMetadataUpdate::ramp_samples)
        .def_readwrite("properties", &iclforge::ac4::ObjectMetadataUpdate::properties);

    // --- the encoder's metadata, substreams and presentations ----------------------

    py::class_<iclforge::ac4::FurtherLoudness>(
        ac4_module, "FurtherLoudness",
        "The programme's loudness as the caller measured it, without dialogue normalisation "
        "or DRC applied (Part 1 clause 4.3.12.3), in steps of 0.1 dB. A value left at None is "
        "not sent.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::FurtherLoudness>(std::move(kwargs))
                .field("practice", &iclforge::ac4::FurtherLoudness::practice)
                .field("corrected_with_gating",
                       &iclforge::ac4::FurtherLoudness::corrected_with_gating)
                .field("corrected_in_real_time",
                       &iclforge::ac4::FurtherLoudness::corrected_in_real_time)
                .field("integrated_lkfs", &iclforge::ac4::FurtherLoudness::integrated_lkfs)
                .field("speech_gated_lkfs", &iclforge::ac4::FurtherLoudness::speech_gated_lkfs)
                .field("speech_gating", &iclforge::ac4::FurtherLoudness::speech_gating)
                .field("max_short_term_lufs", &iclforge::ac4::FurtherLoudness::max_short_term_lufs)
                .field("max_true_peak_dbtp", &iclforge::ac4::FurtherLoudness::max_true_peak_dbtp)
                .field("loudness_range_lu", &iclforge::ac4::FurtherLoudness::loudness_range_lu)
                .field("loudness_range_v2", &iclforge::ac4::FurtherLoudness::loudness_range_v2)
                .field("max_momentary_lufs", &iclforge::ac4::FurtherLoudness::max_momentary_lufs)
                .finish();
        }))
        .def_readwrite("practice", &iclforge::ac4::FurtherLoudness::practice)
        .def_readwrite("corrected_with_gating",
                       &iclforge::ac4::FurtherLoudness::corrected_with_gating,
                       "with a practice: the gating the loudness was corrected with")
        .def_readwrite("corrected_in_real_time",
                       &iclforge::ac4::FurtherLoudness::corrected_in_real_time)
        .def_readwrite("integrated_lkfs", &iclforge::ac4::FurtherLoudness::integrated_lkfs,
                       "BS.1770, relative gated")
        .def_readwrite("speech_gated_lkfs", &iclforge::ac4::FurtherLoudness::speech_gated_lkfs,
                       "gated as speech_gating says")
        .def_readwrite("speech_gating", &iclforge::ac4::FurtherLoudness::speech_gating)
        .def_readwrite("max_short_term_lufs", &iclforge::ac4::FurtherLoudness::max_short_term_lufs,
                       "the loudest 3 s")
        .def_readwrite("max_true_peak_dbtp", &iclforge::ac4::FurtherLoudness::max_true_peak_dbtp)
        .def_readwrite("loudness_range_lu", &iclforge::ac4::FurtherLoudness::loudness_range_lu,
                       "EBU Tech 3342, v2 or v1 as loudness_range_v2 says")
        .def_readwrite("loudness_range_v2", &iclforge::ac4::FurtherLoudness::loudness_range_v2)
        .def_readwrite("max_momentary_lufs", &iclforge::ac4::FurtherLoudness::max_momentary_lufs);

    py::class_<iclforge::ac4::DrcModeConfig>(
        ac4_module, "DrcModeConfig",
        "One DRC decoder mode (Part 1 clause 4.3.13.3). `id` is Table 161's: 0 home theatre, "
        "1 flat panel TV, 2 portable speakers, 3 portable headphones, and 4 to 7 for the "
        "output levels from output_level_from_db down to output_level_to_db, 0 to -31 dBFS. "
        "With neither `profile` nor `repeat_of`, the mode takes the DrcConfig's profile.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::DrcModeConfig>(std::move(kwargs))
                .field("id", &iclforge::ac4::DrcModeConfig::id)
                .field("output_level_from_db", &iclforge::ac4::DrcModeConfig::output_level_from_db)
                .field("output_level_to_db", &iclforge::ac4::DrcModeConfig::output_level_to_db)
                .field("profile", &iclforge::ac4::DrcModeConfig::profile)
                .field("repeat_of", &iclforge::ac4::DrcModeConfig::repeat_of)
                .field("gains_config", &iclforge::ac4::DrcModeConfig::gains_config)
                .finish();
        }))
        .def_readwrite("id", &iclforge::ac4::DrcModeConfig::id)
        .def_readwrite("output_level_from_db", &iclforge::ac4::DrcModeConfig::output_level_from_db)
        .def_readwrite("output_level_to_db", &iclforge::ac4::DrcModeConfig::output_level_to_db)
        .def_readwrite("profile", &iclforge::ac4::DrcModeConfig::profile)
        .def_readwrite("repeat_of", &iclforge::ac4::DrcModeConfig::repeat_of,
                       "the id of the mode whose configuration this one takes")
        .def_readwrite("gains_config", &iclforge::ac4::DrcModeConfig::gains_config,
                       "with experimental.drc_gains: Table 163's drc_gains_config, 0 to 3");

    py::class_<iclforge::ac4::DrcConfig>(
        ac4_module, "DrcConfig",
        "DRC (Part 1 clause 4.3.13): the profile of the modes without their own and of a "
        "transcoder to E-AC-3, and the modes. No modes sends the four of Table 161. Assign a "
        "whole list to `modes`: reading it gives a copy.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::DrcConfig>(std::move(kwargs))
                .field("profile", &iclforge::ac4::DrcConfig::profile)
                .field("modes", &iclforge::ac4::DrcConfig::modes)
                .finish();
        }))
        .def_readwrite("profile", &iclforge::ac4::DrcConfig::profile)
        .def_readwrite("modes", &iclforge::ac4::DrcConfig::modes);

    py::class_<iclforge::ac4::DownmixConfig>(
        ac4_module, "DownmixConfig",
        "The downmix values of a presentation of 5.X, 7.X or an immersive layout, in dB; each "
        "is one of the values its table gives, float('-inf') where the table has it. Lo/Ro's "
        "centre takes +3, +1.5, 0, -1.5, -3, -4.5 or -6 and its surrounds 0 to -6 (Part 1 "
        "Tables 149 and 149a); lfe_db +5.5 to -25.5 in steps of 1; the loudness corrections "
        "-7.5 to +7.5 dB2 in steps of 0.5.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::DownmixConfig>(std::move(kwargs))
                .field("loro_centre_db", &iclforge::ac4::DownmixConfig::loro_centre_db)
                .field("loro_surround_db", &iclforge::ac4::DownmixConfig::loro_surround_db)
                .field("ltrt_centre_db", &iclforge::ac4::DownmixConfig::ltrt_centre_db)
                .field("ltrt_surround_db", &iclforge::ac4::DownmixConfig::ltrt_surround_db)
                .field("lfe_db", &iclforge::ac4::DownmixConfig::lfe_db)
                .field("preferred", &iclforge::ac4::DownmixConfig::preferred)
                .field("loro_correction_db2", &iclforge::ac4::DownmixConfig::loro_correction_db2)
                .field("ltrt_correction_db2", &iclforge::ac4::DownmixConfig::ltrt_correction_db2)
                .field("height", &iclforge::ac4::DownmixConfig::height)
                .field("height_db", &iclforge::ac4::DownmixConfig::height_db)
                .field("back_db", &iclforge::ac4::DownmixConfig::back_db)
                .finish();
        }))
        .def_readwrite("loro_centre_db", &iclforge::ac4::DownmixConfig::loro_centre_db)
        .def_readwrite("loro_surround_db", &iclforge::ac4::DownmixConfig::loro_surround_db)
        .def_readwrite("ltrt_centre_db", &iclforge::ac4::DownmixConfig::ltrt_centre_db,
                       "Lt/Rt's, where it differs from Lo/Ro's")
        .def_readwrite("ltrt_surround_db", &iclforge::ac4::DownmixConfig::ltrt_surround_db)
        .def_readwrite("lfe_db", &iclforge::ac4::DownmixConfig::lfe_db)
        .def_readwrite("preferred", &iclforge::ac4::DownmixConfig::preferred)
        .def_readwrite("loro_correction_db2", &iclforge::ac4::DownmixConfig::loro_correction_db2)
        .def_readwrite("ltrt_correction_db2", &iclforge::ac4::DownmixConfig::ltrt_correction_db2)
        .def_readwrite("height", &iclforge::ac4::DownmixConfig::height,
                       "an immersive layout's downmix to 5.X: where the top channels go")
        .def_readwrite("height_db", &iclforge::ac4::DownmixConfig::height_db,
                       "with height: their gain there, 0 to -12 dB or -inf")
        .def_readwrite("back_db", &iclforge::ac4::DownmixConfig::back_db,
                       "with height: the back pair's gain into the surrounds");

    py::class_<iclforge::ac4::DialogueConfig>(
        ac4_module, "DialogueConfig",
        "Dialogue enhancement (Part 1 clauses 4.3.14 and 5.7.8), which lets a decoder raise "
        "the dialogue. `left`, `right` and `centre` name the channels that carry it; a mono "
        "programme has only `centre`, a stereo one the other two.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::DialogueConfig>(std::move(kwargs))
                .field("method", &iclforge::ac4::DialogueConfig::method)
                .field("source", &iclforge::ac4::DialogueConfig::source)
                .field("left", &iclforge::ac4::DialogueConfig::left)
                .field("right", &iclforge::ac4::DialogueConfig::right)
                .field("centre", &iclforge::ac4::DialogueConfig::centre)
                .field("max_gain_db", &iclforge::ac4::DialogueConfig::max_gain_db)
                .field("hybrid", &iclforge::ac4::DialogueConfig::hybrid)
                .field("waveform_share", &iclforge::ac4::DialogueConfig::waveform_share)
                .finish();
        }))
        .def_readwrite("method", &iclforge::ac4::DialogueConfig::method)
        .def_readwrite("source", &iclforge::ac4::DialogueConfig::source)
        .def_readwrite("left", &iclforge::ac4::DialogueConfig::left)
        .def_readwrite("right", &iclforge::ac4::DialogueConfig::right)
        .def_readwrite("centre", &iclforge::ac4::DialogueConfig::centre)
        .def_readwrite("max_gain_db", &iclforge::ac4::DialogueConfig::max_gain_db,
                       "the most a decoder may raise it: 3, 6, 9 or 12")
        .def_readwrite(
            "hybrid", &iclforge::ac4::DialogueConfig::hybrid,
            "the dialogue as a waveform too, in a substream whose `enhances` names this one")
        .def_readwrite("waveform_share", &iclforge::ac4::DialogueConfig::waveform_share,
                       "with hybrid: the waveform's share, 0 to 1 in steps of 1/31");

    py::class_<iclforge::ac4::DialogueMix>(
        ac4_module, "DialogueMix",
        "How a dialogue substream is mixed (Part 2 clause 6.2.7.4). pan_degrees has an angle "
        "for each channel of mono or stereo dialogue, clockwise from the front, 0 to 358.5 in "
        "steps of 1.5.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::DialogueMix>(std::move(kwargs))
                .field("max_gain_db", &iclforge::ac4::DialogueMix::max_gain_db)
                .field("pan_degrees", &iclforge::ac4::DialogueMix::pan_degrees)
                .finish();
        }))
        .def_readwrite("max_gain_db", &iclforge::ac4::DialogueMix::max_gain_db,
                       "the most a listener may raise it: 3, 6, 9 or 12; None for 0 dB")
        .def_readwrite("pan_degrees", &iclforge::ac4::DialogueMix::pan_degrees);

    py::class_<iclforge::ac4::EmdfPayload>(
        ac4_module, "EmdfPayload",
        "One EMDF payload (Part 1 clause 4.2.4.4), written as given in every frame. frame_aligned "
        "to processing_allowed are sent where discard_unknown is False.")
        .def(py::init([](py::kwargs kwargs) { return make_payload(std::move(kwargs)); }))
        .def_readwrite("id", &iclforge::ac4::EmdfPayload::id, "1 and up")
        .def_property(
            "data",
            [](const iclforge::ac4::EmdfPayload& p) {
                return py::bytes(reinterpret_cast<const char*>(p.bytes.data()), p.bytes.size());
            },
            [](iclforge::ac4::EmdfPayload& p, const py::buffer& data) {
                p.bytes = payload_bytes(data);
            })
        .def_readwrite("sample_offset", &iclforge::ac4::EmdfPayload::sample_offset)
        .def_readwrite("duration", &iclforge::ac4::EmdfPayload::duration)
        .def_readwrite("group_id", &iclforge::ac4::EmdfPayload::group_id)
        .def_readwrite("codec_data", &iclforge::ac4::EmdfPayload::codec_data, "0 to 255")
        .def_readwrite("discard_unknown", &iclforge::ac4::EmdfPayload::discard_unknown)
        .def_readwrite("frame_aligned", &iclforge::ac4::EmdfPayload::frame_aligned)
        .def_readwrite("create_duplicate", &iclforge::ac4::EmdfPayload::create_duplicate)
        .def_readwrite("remove_duplicate", &iclforge::ac4::EmdfPayload::remove_duplicate)
        .def_readwrite("priority", &iclforge::ac4::EmdfPayload::priority, "0 to 31")
        .def_readwrite("processing_allowed", &iclforge::ac4::EmdfPayload::processing_allowed,
                       "0 to 3");

    py::class_<iclforge::ac4::SubstreamConfig>(
        ac4_module, "SubstreamConfig",
        "One of several substreams (Part 2 clause 4.5.1), which codes input channels of its "
        "own. A stream's one object substream is EncoderConfig.objects instead. Assign a "
        "whole list to `emdf`: reading it gives a copy.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::SubstreamConfig>(std::move(kwargs))
                .field("channels", &iclforge::ac4::SubstreamConfig::channels)
                .field("bitrate_kbps", &iclforge::ac4::SubstreamConfig::bitrate_kbps)
                .field("codec_mode", &iclforge::ac4::SubstreamConfig::codec_mode)
                .field("content", &iclforge::ac4::SubstreamConfig::content)
                .field("language", &iclforge::ac4::SubstreamConfig::language)
                .field("dialogue", &iclforge::ac4::SubstreamConfig::dialogue)
                .field("dialogue_mix", &iclforge::ac4::SubstreamConfig::dialogue_mix)
                .field("enhances", &iclforge::ac4::SubstreamConfig::enhances)
                .field("emdf", &iclforge::ac4::SubstreamConfig::emdf)
                .finish();
        }))
        .def_readwrite("channels", &iclforge::ac4::SubstreamConfig::channels,
                       "as EncoderConfig.channels; also 3, L R C, with experimental.three_zero")
        .def_readwrite("bitrate_kbps", &iclforge::ac4::SubstreamConfig::bitrate_kbps,
                       "its share of the rate; None shares what the set ones leave")
        .def_readwrite("codec_mode", &iclforge::ac4::SubstreamConfig::codec_mode)
        .def_readwrite("content", &iclforge::ac4::SubstreamConfig::content)
        .def_readwrite("language", &iclforge::ac4::SubstreamConfig::language,
                       "an IETF BCP 47 tag, which needs `content`; empty for none")
        .def_readwrite("dialogue", &iclforge::ac4::SubstreamConfig::dialogue)
        .def_readwrite("dialogue_mix", &iclforge::ac4::SubstreamConfig::dialogue_mix,
                       "a dialogue substream's mixing values")
        .def_readwrite("enhances", &iclforge::ac4::SubstreamConfig::enhances,
                       "the substream whose hybrid dialogue enhancement this is the waveform of")
        .def_readwrite("emdf", &iclforge::ac4::SubstreamConfig::emdf);

    py::class_<iclforge::ac4::AssociatedMix>(
        ac4_module, "AssociatedMix",
        "What associated audio does to the main audio it plays with (Part 1 clauses "
        "4.3.12.4.4 to 4.3.12.4.9): gains of 0 to -76.2 dB in steps of 0.3, or float('-inf').")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::AssociatedMix>(std::move(kwargs))
                .field("main_db", &iclforge::ac4::AssociatedMix::main_db)
                .field("main_centre_db", &iclforge::ac4::AssociatedMix::main_centre_db)
                .field("main_front_db", &iclforge::ac4::AssociatedMix::main_front_db)
                .field("pan_degrees", &iclforge::ac4::AssociatedMix::pan_degrees)
                .finish();
        }))
        .def_readwrite("main_db", &iclforge::ac4::AssociatedMix::main_db, "every channel")
        .def_readwrite("main_centre_db", &iclforge::ac4::AssociatedMix::main_centre_db, "C")
        .def_readwrite("main_front_db", &iclforge::ac4::AssociatedMix::main_front_db, "L and R")
        .def_readwrite("pan_degrees", &iclforge::ac4::AssociatedMix::pan_degrees,
                       "where a mono associated substream sits");

    py::class_<iclforge::ac4::PresentationConfig>(
        ac4_module, "PresentationConfig",
        "One presentation: the substreams a decoder plays together. `config` is Part 2 Table "
        "53's: 0 music and effects with dialogue, 1 main with dialogue enhancement, 2 main "
        "with associated audio, 3 music and effects with dialogue and associated audio, 4 "
        "main with dialogue enhancement and associated audio, 5 roles by content classifier, "
        "6 EMDF payloads alone; None for one substream alone. dialnorm_db, loudness, drc and "
        "downmix are the stream's where None. Assign a whole list to a list field: reading it "
        "gives a copy.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<iclforge::ac4::PresentationConfig>(std::move(kwargs))
                .field("config", &iclforge::ac4::PresentationConfig::config)
                .field("substreams", &iclforge::ac4::PresentationConfig::substreams)
                .field("presentation_id", &iclforge::ac4::PresentationConfig::presentation_id)
                .field("md_compat", &iclforge::ac4::PresentationConfig::md_compat)
                .field("enabled", &iclforge::ac4::PresentationConfig::enabled)
                .field("pre_virtualized", &iclforge::ac4::PresentationConfig::pre_virtualized)
                .field("name", &iclforge::ac4::PresentationConfig::name)
                .field("dialnorm_db", &iclforge::ac4::PresentationConfig::dialnorm_db)
                .field("loudness", &iclforge::ac4::PresentationConfig::loudness)
                .field("drc", &iclforge::ac4::PresentationConfig::drc)
                .field("downmix", &iclforge::ac4::PresentationConfig::downmix)
                .field("gains_db", &iclforge::ac4::PresentationConfig::gains_db)
                .field("associated", &iclforge::ac4::PresentationConfig::associated)
                .field("emdf", &iclforge::ac4::PresentationConfig::emdf)
                .finish();
        }))
        .def_readwrite("config", &iclforge::ac4::PresentationConfig::config)
        .def_readwrite("substreams", &iclforge::ac4::PresentationConfig::substreams,
                       "indices into EncoderConfig.substreams, in Table 53's order")
        .def_readwrite("presentation_id", &iclforge::ac4::PresentationConfig::presentation_id,
                       "None takes the least no other presentation has")
        .def_readwrite("md_compat", &iclforge::ac4::PresentationConfig::md_compat,
                       "Part 2 Table 55; None takes the least its tracks allow")
        .def_readwrite("enabled", &iclforge::ac4::PresentationConfig::enabled)
        .def_readwrite("pre_virtualized", &iclforge::ac4::PresentationConfig::pre_virtualized)
        .def_readwrite("name", &iclforge::ac4::PresentationConfig::name,
                       "an alternative presentation's name, at most 31 bytes; empty for none")
        .def_readwrite("dialnorm_db", &iclforge::ac4::PresentationConfig::dialnorm_db)
        .def_readwrite("loudness", &iclforge::ac4::PresentationConfig::loudness)
        .def_readwrite("drc", &iclforge::ac4::PresentationConfig::drc)
        .def_readwrite("downmix", &iclforge::ac4::PresentationConfig::downmix)
        .def_readwrite("gains_db", &iclforge::ac4::PresentationConfig::gains_db,
                       "a gain for each of `substreams`, 0 to -15.5 dB in steps of 0.25, or -inf")
        .def_readwrite("associated", &iclforge::ac4::PresentationConfig::associated)
        .def_readwrite("emdf", &iclforge::ac4::PresentationConfig::emdf);

    using Experimental = iclforge::ac4::EncoderConfig::Experimental;
    py::class_<Experimental>(
        ac4_module, "Experimental",
        "Syntax only this project's readers have read from this encoder, off unless asked for "
        "(EncoderConfig.experimental).")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<Experimental>(std::move(kwargs))
                .field("aspx_balance", &Experimental::aspx_balance)
                .field("aspx_varvar", &Experimental::aspx_varvar)
                .field("aspx_interleave", &Experimental::aspx_interleave)
                .field("coding_configs", &Experimental::coding_configs)
                .field("seven_x", &Experimental::seven_x)
                .field("acpl", &Experimental::acpl)
                .field("back_pair", &Experimental::back_pair)
                .field("ajcc", &Experimental::ajcc)
                .field("objects", &Experimental::objects)
                .field("nine_x_4", &Experimental::nine_x_4)
                .field("drc_gains", &Experimental::drc_gains)
                .field("three_zero", &Experimental::three_zero)
                .field("noise_fill", &Experimental::noise_fill)
                .field("frame_rate_fraction", &Experimental::frame_rate_fraction)
                .field("twenty_two_two", &Experimental::twenty_two_two)
                .finish();
        }))
        .def_readwrite("aspx_balance", &Experimental::aspx_balance,
                       "the ASPX mode's pairs as sum and balance where that is fewer bits")
        .def_readwrite("aspx_varvar", &Experimental::aspx_varvar, "the ASPX mode's VARVAR framing")
        .def_readwrite("aspx_interleave", &Experimental::aspx_interleave,
                       "frequency interleaved waveform coding above the crossover")
        .def_readwrite("coding_configs", &Experimental::coding_configs,
                       "the 5.X and 7.X elements' coding_config 1 to 3 and 2ch_mode 1")
        .def_readwrite("seven_x", &Experimental::seven_x,
                       "seven or eight input channels, with this pair beyond L R C Ls Rs")
        .def_readwrite("acpl", &Experimental::acpl,
                       "the A-CPL modes DEE's streams do not use (ASPX_ACPL_1, stereo A-CPL)")
        .def_readwrite("back_pair", &Experimental::back_pair,
                       "7.0.4 and 7.1.4 with the back pair: eleven or twelve input channels")
        .def_readwrite("ajcc", &Experimental::ajcc, "the immersive element's ASPX_AJCC")
        .def_readwrite("objects", &Experimental::objects,
                       "object audio: required by an EncoderConfig.objects")
        .def_readwrite("nine_x_4", &Experimental::nine_x_4,
                       "9.0.4 and 9.1.4 with the screen pair: 13 or 14 input channels")
        .def_readwrite("drc_gains", &Experimental::drc_gains,
                       "DRC modes that send gains (DrcModeConfig.gains_config)")
        .def_readwrite("three_zero", &Experimental::three_zero, "a 3.0 substream, L R C")
        .def_readwrite("noise_fill", &Experimental::noise_fill,
                       "spectral noise fill (Part 1 clause 5.1.4)")
        .def_readwrite("frame_rate_fraction", &Experimental::frame_rate_fraction,
                       "the efficient high frame rate mode: 2 or 4; 1 is off")
        .def_readwrite("twenty_two_two", &Experimental::twenty_two_two,
                       "the 22.2 channel element: 24 input channels");

    py::class_<PyEncoderConfig>(
        ac4_module, "EncoderConfig",
        "An encoder's configuration (see the C++ header for the channel counts `channels` takes "
        "at each value). `iframes` and `fragment_starts` are the frames, counted from 0, that "
        "must be I-frames, and where the caller's fragments start, in samples of the decoded "
        "output. `loudness`, `drc`, `downmix` and `dialogue` are written where they are set. "
        "With `substreams`, encode() takes every substream's input channels, one substream after "
        "the other, and `channels`, `codec_mode` and `dialogue` are each substream's own; several "
        "substreams need `presentations`. `objects` makes a stream of one object substream "
        "instead (`channels` is then ignored, `codec_mode` is the object substream's, and "
        "experimental.objects is required). Assign a whole list to a list field: reading it "
        "gives a copy. The syntax trace is not bound here.")
        .def(py::init([](py::kwargs kwargs) {
            return KwargBinder<PyEncoderConfig>(std::move(kwargs))
                .field("channels", &PyEncoderConfig::channels)
                .field("sample_rate_hz", &PyEncoderConfig::sample_rate_hz)
                .field("frame_rate_index", &PyEncoderConfig::frame_rate_index)
                .field("bitrate_kbps", &PyEncoderConfig::bitrate_kbps)
                .field("rate_mode", &PyEncoderConfig::rate_mode)
                .field("codec_mode", &PyEncoderConfig::codec_mode)
                .field("iframe_interval", &PyEncoderConfig::iframe_interval)
                .field("dialnorm_db", &PyEncoderConfig::dialnorm_db)
                .field("iframes", &PyEncoderConfig::iframes)
                .field("fragment_starts", &PyEncoderConfig::fragment_starts)
                .field("loudness", &PyEncoderConfig::loudness)
                .field("drc", &PyEncoderConfig::drc)
                .field("downmix", &PyEncoderConfig::downmix)
                .field("dialogue", &PyEncoderConfig::dialogue)
                .field("substreams", &PyEncoderConfig::substreams)
                .field("presentations", &PyEncoderConfig::presentations)
                .field("experimental", &PyEncoderConfig::experimental)
                .field("objects", &PyEncoderConfig::objects)
                .finish();
        }))
        .def_readwrite("channels", &PyEncoderConfig::channels)
        .def_readwrite("sample_rate_hz", &PyEncoderConfig::sample_rate_hz)
        .def_readwrite("frame_rate_index", &PyEncoderConfig::frame_rate_index)
        .def_readwrite("bitrate_kbps", &PyEncoderConfig::bitrate_kbps)
        .def_readwrite("rate_mode", &PyEncoderConfig::rate_mode)
        .def_readwrite("codec_mode", &PyEncoderConfig::codec_mode)
        .def_readwrite("iframe_interval", &PyEncoderConfig::iframe_interval)
        .def_readwrite("dialnorm_db", &PyEncoderConfig::dialnorm_db)
        .def_readwrite("iframes", &PyEncoderConfig::iframes)
        .def_readwrite("fragment_starts", &PyEncoderConfig::fragment_starts)
        .def_readwrite("loudness", &PyEncoderConfig::loudness)
        .def_readwrite("drc", &PyEncoderConfig::drc)
        .def_readwrite("downmix", &PyEncoderConfig::downmix)
        .def_readwrite("dialogue", &PyEncoderConfig::dialogue)
        .def_readwrite("substreams", &PyEncoderConfig::substreams)
        .def_readwrite(
            "presentations", &PyEncoderConfig::presentations,
            "the presentations made of `substreams`, or of the one substream without them")
        .def_readwrite("experimental", &PyEncoderConfig::experimental)
        .def_readwrite("objects", &PyEncoderConfig::objects,
                       "the stream's one object substream, or None for channels");

    py::class_<iclforge::ac4::EncodedFrame>(
        ac4_module, "EncodedFrame",
        "One coded frame - what an MP4 sample holds as it is, and what ac4.sync_frame() wraps "
        "for a raw .ac4 file or MPEG-2 TS.")
        .def_property_readonly("data",
                               [](const iclforge::ac4::EncodedFrame& f) {
                                   return py::bytes(reinterpret_cast<const char*>(f.raw_ac4_frame.data()),
                                                    f.raw_ac4_frame.size());
                               })
        .def_readonly("samples", &iclforge::ac4::EncodedFrame::samples,
                     "PCM samples per channel this frame decodes to, at the input's rate.")
        .def_readonly("iframe", &iclforge::ac4::EncodedFrame::iframe);

    py::class_<iclforge::ac4::Toc>(
        ac4_module, "Toc",
        "A minimal wrapper over the table of contents every frame carries (Encoder.toc), for "
        "what a container muxer needs - the rest of iclforge::ac4::Toc (presentations, substream "
        "groups) "
        "is not bound here.")
        .def(
            "build_dac4",
            [](const iclforge::ac4::Toc& self) {
                const auto box = iclforge::ac4::build_dac4(self);
                return py::bytes(reinterpret_cast<const char*>(box.data()), box.size());
            },
            "The 'dac4' box payload (ac4_dsi_v1, Annex E.6), box header excluded. Empty when "
            "dac4_refusal() is not empty.")
        .def(
            "dac4_refusal",
            [](const iclforge::ac4::Toc& self) {
                return std::string(iclforge::ac4::dac4_refusal(self));
            },
            "Why build_dac4() wrote nothing for this Toc; empty where it described every "
            "presentation whole.")
        .def(
            "media_timing",
            [](const iclforge::ac4::Toc& self)
                -> std::optional<std::pair<std::uint32_t, std::uint32_t>> {
                const auto timing = iclforge::ac4::media_timing(self);
                if (!timing) {
                    return std::nullopt;
                }
                return std::make_pair(timing->timescale, timing->sample_delta);
            },
            "(timescale, sample_delta) for an ISOBMFF track (TS 103 190-2 Table E.1); unset for a "
            "frame rate Table 83/84 does not define.")
        .def(
            "samples_per_frame",
            [](const iclforge::ac4::Toc& self) -> std::optional<std::uint32_t> {
                return iclforge::ac4::samples_per_frame(self);
            },
            "Samples per AC-4 frame at the stream's own sample rate; unset at the 1000/1001 frame "
            "rates, whose frame length alternates between two values (see media_timing()).");

    // --- Encoder ---------------------------------------------------------------

    py::class_<iclforge::ac4::Encoder>(
        ac4_module, "Encoder",
        "Writes mono, stereo, 5.0, 5.1, 5.0.4 or 5.1.4 PCM as one or more channel-coded "
        "substreams, or one object substream of A-JOC or direct-coded objects (see the C++ "
        "header for the rules a configuration must keep). Constructed only through create().")
        .def_static(
            "create",
            [](const PyEncoderConfig& config) {
                const iclforge::ac4::EncoderConfig given = effective(config);
                auto result = iclforge::ac4::Encoder::create(given);
                if (!result) {
                    throw EncodeFailure(result.error(),
                                        std::string(iclforge::ac4::Encoder::refusal_reason(given)));
                }
                return std::move(*result);
            },
            py::arg("config"),
            "An Encoder for `config`, or raises Ac4EncodeError (a ValueError) with the reason "
            "(the first rule the configuration breaks) when it writes a configuration outside "
            "what this encoder writes, or whose rate cannot hold its least frame.")
        .def_static(
            "refusal_reason",
            [](const PyEncoderConfig& config) {
                return std::string(iclforge::ac4::Encoder::refusal_reason(effective(config)));
            },
            py::arg("config"),
            "Why create() refuses `config`: the first rule it breaks, such as \"objects at a "
            "frame_rate_index other than 13\"; empty where create() makes an encoder of it. It "
            "does create()'s work to find out.")
        .def(
            "encode",
            [](iclforge::ac4::Encoder& self, const py::object& channels,
               const std::vector<iclforge::ac4::ObjectMetadataUpdate>& updates,
               const std::optional<py::object>& dialogue) {
                if (dialogue && !updates.empty()) {
                    throw py::value_error(
                        "updates are for an encoder of objects, which takes no dialogue stem");
                }
                auto views = extract_channel_views(channels);
                const ChannelViews stem =
                    dialogue ? extract_channel_views(*dialogue) : ChannelViews{};
                std::vector<iclforge::ac4::EncodedFrame> frames;
                {
                    py::gil_scoped_release release;
                    auto result = dialogue ? self.encode(views.spans, stem.spans)
                                           : self.encode(views.spans, updates);
                    if (!result) {
                        throw EncodeFailure(result.error(),
                                            std::string(iclforge::ac4::describe(result.error())));
                    }
                    frames = std::move(*result);
                }
                return frames;
            },
            py::arg("channels"),
            py::arg("updates") = std::vector<iclforge::ac4::ObjectMetadataUpdate>{},
            py::arg("dialogue") = py::none(),
            "Planar float32 samples at full scale 1.0, one channel per EncoderConfig.channels (or "
            "one per input channel of EncoderConfig.substreams, or one per object of "
            "EncoderConfig.objects), any equal length - a 2-D array or a "
            "sequence of 1-D arrays (zero-copy when already contiguous float32; don't mutate "
            "them from another thread while this call is in flight). `updates`, for an encoder "
            "of objects, are the changes to the objects' metadata within this input or after it, "
            "in any order (ObjectMetadataUpdate); one for an object the configuration lacks, "
            "before this input's first sample, or with a property off its range raises "
            "Ac4EncodeError. `dialogue`, for an encoder whose dialogue enhancement has "
            "DialogueSource.kStem and for no other, is the dialogue in the programme, sample for "
            "sample, in the same shape as `channels`; a substream without a stem ignores its own "
            "channels of it. Returns the frames this input completes, in order; the encoder's "
            "delay holds back the frames the last input still needs.")
        .def(
            "flush",
            [](iclforge::ac4::Encoder& self) {
                std::vector<iclforge::ac4::EncodedFrame> frames;
                {
                    py::gil_scoped_release release;
                    auto result = self.flush();
                    if (!result) {
                        throw EncodeFailure(result.error(),
                                            std::string(iclforge::ac4::describe(result.error())));
                    }
                    frames = std::move(*result);
                }
                return frames;
            },
            "Pads the input with silence to the end of its last frame and returns the frames the "
            "delay still held. Takes no input after this.")
        .def_property_readonly(
            "toc",
            [](const iclforge::ac4::Encoder& self) -> iclforge::ac4::Toc { return self.toc(); },
            "A snapshot of the table of contents every frame carries.")
        .def_property_readonly("codec_mode", &iclforge::ac4::Encoder::codec_mode,
                               "What kAuto chose from the rate; never kAuto.")
        .def_property_readonly(
            "delay_samples", &iclforge::ac4::Encoder::delay_samples,
            "Samples of silence the encoder puts before the input, at the input's rate.")
        .def_property_readonly(
            "decoder_delay_samples", &iclforge::ac4::Encoder::decoder_delay_samples,
            "The delay iclforge::ac4::Decoder adds, at the input's rate - see delay_samples "
            "for the combined relationship to the encoder's own input samples.");

    // --- free functions ----------------------------------------------------

    ac4_module.def(
        "sync_frame",
        [](const py::buffer& raw_ac4_frame, bool crc) {
            const auto bytes = to_bytes(raw_ac4_frame);
            const auto framed = iclforge::ac4::sync_frame(bytes, crc);
            return py::bytes(reinterpret_cast<const char*>(framed.data()), framed.size());
        },
        py::arg("raw_ac4_frame"), py::arg("crc"),
        "Annex G.3.1's ac4_syncframe(): the sync word (0xAC40, or 0xAC41 with a trailing "
        "crc_word per Annex G.4.2 when `crc` is set), then frame_size and `raw_ac4_frame`.");
}

}  // namespace iclforge::python
