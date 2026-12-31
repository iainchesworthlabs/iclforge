// The types that describe a stream rather than code it: the bit stream information and mixing
// groups, the output stage's configuration, concealment, the variable-rate configuration, and the
// edits of the metadata of a finished AC-3 or E-AC-3 stream. The configurations of the encoders
// and the decoders (bindings.cpp) have members of these types.
//
// The C++ headers (ac3/meta/bsi.hpp, ac3/meta/mixing.hpp, ac3/decoder/output.hpp) have the clause
// of the standard for each field. The names here are the same.

#include <cstddef>
#include <exception>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "binding_support.hpp"
#include "optional_modules.hpp"

#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/output.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/io/metadata_edit.hpp"
#include "iclforge/ac3/meta/bsi.hpp"
#include "iclforge/ac3/meta/mixing.hpp"
#include "iclforge/ac3/quality/distortion.hpp"
#include "iclforge/objects/joc_domain.hpp"

namespace py = pybind11;

namespace {

namespace ac3 = iclforge::ac3;
namespace io = iclforge::ac3::io;
namespace meta = iclforge::ac3::meta;

using iclforge::python::detail::bind_config;
using iclforge::python::detail::ConfigField;
using iclforge::python::detail::to_bytes;

struct EditFailure : std::runtime_error {
    explicit EditFailure(io::EditError value)
        : std::runtime_error(std::string{io::describe(value)}), code(value) {}
    io::EditError code;
};

py::bytes bytes_of(std::span<const std::byte> data) {
    return {reinterpret_cast<const char*>(data.data()), data.size()};
}

void register_bsi_types(py::module_& module) {
    py::enum_<meta::BitstreamMode>(module, "BitstreamMode",
                                   "bsmod (A/52 Table 5.7): the type of service")
        .value("kCompleteMain", meta::BitstreamMode::kCompleteMain)
        .value("kMusicAndEffects", meta::BitstreamMode::kMusicAndEffects)
        .value("kVisuallyImpaired", meta::BitstreamMode::kVisuallyImpaired)
        .value("kHearingImpaired", meta::BitstreamMode::kHearingImpaired)
        .value("kDialogue", meta::BitstreamMode::kDialogue)
        .value("kCommentary", meta::BitstreamMode::kCommentary)
        .value("kEmergency", meta::BitstreamMode::kEmergency)
        .value("kVoiceOverOrKaraoke", meta::BitstreamMode::kVoiceOverOrKaraoke,
               "voice over with acmod 1/0, karaoke above it");
    py::enum_<meta::SurroundMode>(module, "SurroundMode", "dsurmod (A/52 Table 5.11)")
        .value("kNotIndicated", meta::SurroundMode::kNotIndicated)
        .value("kNotDolbySurround", meta::SurroundMode::kNotDolbySurround)
        .value("kDolbySurround", meta::SurroundMode::kDolbySurround);
    py::enum_<meta::SurroundExMode>(module, "SurroundExMode", "dsurexmod (A/52 Table D2.7)")
        .value("kNotIndicated", meta::SurroundExMode::kNotIndicated)
        .value("kNotSurroundEx", meta::SurroundExMode::kNotSurroundEx)
        .value("kSurroundEx", meta::SurroundExMode::kSurroundEx)
        .value("kProLogicIIz", meta::SurroundExMode::kProLogicIIz);
    py::enum_<meta::HeadphoneMode>(module, "HeadphoneMode", "dheadphonmod (A/52 Table D2.8)")
        .value("kNotIndicated", meta::HeadphoneMode::kNotIndicated)
        .value("kNotDolbyHeadphone", meta::HeadphoneMode::kNotDolbyHeadphone)
        .value("kDolbyHeadphone", meta::HeadphoneMode::kDolbyHeadphone);
    py::enum_<meta::AdConverterType>(module, "AdConverterType", "adconvtyp (A/52 Table D2.9)")
        .value("kStandard", meta::AdConverterType::kStandard)
        .value("kHdcd", meta::AdConverterType::kHdcd);
    py::enum_<meta::RoomType>(module, "RoomType", "roomtyp (A/52 Table 5.12)")
        .value("kNotIndicated", meta::RoomType::kNotIndicated)
        .value("kLargeRoomXCurve", meta::RoomType::kLargeRoomXCurve)
        .value("kSmallRoomFlat", meta::RoomType::kSmallRoomFlat);

    bind_config<meta::AudioProduction>(module, "AudioProduction",
                                       "The mixing level and the room of the mix",
                                       ConfigField{"mixlevel", &meta::AudioProduction::mixlevel},
                                       ConfigField{"roomtyp", &meta::AudioProduction::roomtyp},
                                       ConfigField{"adconvtyp", &meta::AudioProduction::adconvtyp});
    bind_config<meta::TimeCodeCoarse>(
        module, "TimeCodeCoarse", "timecod1: hours, minutes and periods of 8 seconds",
        ConfigField{"hours", &meta::TimeCodeCoarse::hours},
        ConfigField{"minutes", &meta::TimeCodeCoarse::minutes},
        ConfigField{"eight_seconds", &meta::TimeCodeCoarse::eight_seconds});
    bind_config<meta::TimeCodeFine>(
        module, "TimeCodeFine", "timecod2: seconds in the period of 8, frames and 1/64 frames",
        ConfigField{"seconds", &meta::TimeCodeFine::seconds},
        ConfigField{"frames", &meta::TimeCodeFine::frames},
        ConfigField{"sixty_fourths", &meta::TimeCodeFine::sixty_fourths});
    bind_config<meta::BsiInfo>(
        module, "BsiInfo",
        "What the stream says about its programme: the bsi fields of AC-3, and the infomdat "
        "group of E-AC-3",
        ConfigField{"bsmod", &meta::BsiInfo::bsmod},
        ConfigField{"dsurmod", &meta::BsiInfo::dsurmod},
        ConfigField{"dheadphonmod", &meta::BsiInfo::dheadphonmod},
        ConfigField{"dsurexmod", &meta::BsiInfo::dsurexmod},
        ConfigField{"langcod", &meta::BsiInfo::langcod},
        ConfigField{"langcod2", &meta::BsiInfo::langcod2},
        ConfigField{"audprod", &meta::BsiInfo::audprod},
        ConfigField{"audprod2", &meta::BsiInfo::audprod2},
        ConfigField{"copyrightb", &meta::BsiInfo::copyrightb},
        ConfigField{"origbs", &meta::BsiInfo::origbs},
        ConfigField{"timecod1", &meta::BsiInfo::timecod1},
        ConfigField{"timecod2", &meta::BsiInfo::timecod2},
        ConfigField{"sourcefscod", &meta::BsiInfo::sourcefscod});
    module.def("valid_bsi_info", &meta::valid_bsi_info, py::arg("value"),
               "Whether each value of a BsiInfo fits its field.");
}

void register_mixing_types(py::module_& module) {
    py::enum_<meta::MixLevel>(module, "MixLevel", "A 3-bit mix level (A/52 Tables D2.3 to D2.6)")
        .value("kPlus3dB", meta::MixLevel::kPlus3dB)
        .value("kPlus1_5dB", meta::MixLevel::kPlus1_5dB)
        .value("kUnity", meta::MixLevel::kUnity)
        .value("kMinus1_5dB", meta::MixLevel::kMinus1_5dB)
        .value("kMinus3dB", meta::MixLevel::kMinus3dB)
        .value("kMinus4_5dB", meta::MixLevel::kMinus4_5dB)
        .value("kMinus6dB", meta::MixLevel::kMinus6dB)
        .value("kSilent", meta::MixLevel::kSilent);
    py::enum_<meta::DownmixMode>(module, "DownmixMode",
                                 "dmixmod (A/52 Table D2.2): the stereo downmix that the producer "
                                 "prefers")
        .value("kNotIndicated", meta::DownmixMode::kNotIndicated)
        .value("kLtRt", meta::DownmixMode::kLtRt)
        .value("kLoRo", meta::DownmixMode::kLoRo)
        .value("kReserved", meta::DownmixMode::kReserved);
    py::enum_<meta::PremixCompressionSource>(module, "PremixCompressionSource", "premixcmpsel")
        .value("kDynrng", meta::PremixCompressionSource::kDynrng)
        .value("kCompr", meta::PremixCompressionSource::kCompr);
    py::enum_<meta::DrcSource>(module, "DrcSource", "drcsrc")
        .value("kExternal", meta::DrcSource::kExternal)
        .value("kThisSubstream", meta::DrcSource::kThisSubstream);
    py::enum_<meta::MixDefinition>(module, "MixDefinition", "mixdef: how much mixing data follows")
        .value("kNone", meta::MixDefinition::kNone)
        .value("kPremix", meta::MixDefinition::kPremix)
        .value("kReserved", meta::MixDefinition::kReserved)
        .value("kExtended", meta::MixDefinition::kExtended);

    bind_config<meta::PremixCompression>(
        module, "PremixCompression", "How to compress the programme before the mix",
        ConfigField{"premixcmpsel", &meta::PremixCompression::premixcmpsel},
        ConfigField{"drcsrc", &meta::PremixCompression::drcsrc},
        ConfigField{"premixcmpscl", &meta::PremixCompression::premixcmpscl});
    bind_config<meta::ExternalScales>(
        module, "ExternalScales",
        "The scale of each channel of the external programme, as a code from 0 to 15. "
        "`auxiliary` is a list of two codes.",
        ConfigField{"premix", &meta::ExternalScales::premix},
        ConfigField{"left", &meta::ExternalScales::left},
        ConfigField{"centre", &meta::ExternalScales::centre},
        ConfigField{"right", &meta::ExternalScales::right},
        ConfigField{"left_surround", &meta::ExternalScales::left_surround},
        ConfigField{"right_surround", &meta::ExternalScales::right_surround},
        ConfigField{"lfe", &meta::ExternalScales::lfe},
        ConfigField{"dmixscl", &meta::ExternalScales::dmixscl},
        ConfigField{"auxiliary", &meta::ExternalScales::auxiliary});
    using Additional = meta::SpeechEnhancement::Additional;
    using More = meta::SpeechEnhancement::Additional::More;
    bind_config<More>(module, "SpeechMore", "The third set of speech enhancement data",
                      ConfigField{"spchdat2", &More::spchdat2},
                      ConfigField{"spchan2att", &More::spchan2att});
    bind_config<Additional>(module, "SpeechAdditional", "The second set of speech enhancement data",
                            ConfigField{"spchdat1", &Additional::spchdat1},
                            ConfigField{"spchan1att", &Additional::spchan1att},
                            ConfigField{"more", &Additional::more});
    bind_config<meta::SpeechEnhancement>(
        module, "SpeechEnhancement", "The speech enhancement data of the mixing parameters",
        ConfigField{"spchdat", &meta::SpeechEnhancement::spchdat},
        ConfigField{"additional", &meta::SpeechEnhancement::additional});
    bind_config<meta::MixingParameters>(
        module, "MixingParameters",
        "The mixing data. `mixdef` selects the members that the stream has.",
        ConfigField{"mixdef", &meta::MixingParameters::mixdef},
        ConfigField{"premix", &meta::MixingParameters::premix},
        ConfigField{"reserved", &meta::MixingParameters::reserved},
        ConfigField{"external", &meta::MixingParameters::external},
        ConfigField{"speech", &meta::MixingParameters::speech});
    bind_config<meta::PanInfo>(module, "PanInfo",
                               "The direction of a mono programme, in steps of 1.5 degrees",
                               ConfigField{"panmean", &meta::PanInfo::panmean},
                               ConfigField{"paninfo", &meta::PanInfo::paninfo});
    bind_config<meta::MixMetadata>(
        module, "MixMetadata",
        "The mixmdat group of E-AC-3 (A/52 Annex E): the downmix levels and the mixing data",
        ConfigField{"dmixmod", &meta::MixMetadata::dmixmod},
        ConfigField{"ltrtcmixlev", &meta::MixMetadata::ltrtcmixlev},
        ConfigField{"lorocmixlev", &meta::MixMetadata::lorocmixlev},
        ConfigField{"ltrtsurmixlev", &meta::MixMetadata::ltrtsurmixlev},
        ConfigField{"lorosurmixlev", &meta::MixMetadata::lorosurmixlev},
        ConfigField{"lfemixlevcod", &meta::MixMetadata::lfemixlevcod},
        ConfigField{"pgmscl", &meta::MixMetadata::pgmscl},
        ConfigField{"pgmscl2", &meta::MixMetadata::pgmscl2},
        ConfigField{"extpgmscl", &meta::MixMetadata::extpgmscl},
        ConfigField{"mixing", &meta::MixMetadata::mixing},
        ConfigField{"pan", &meta::MixMetadata::pan}, ConfigField{"pan2", &meta::MixMetadata::pan2},
        ConfigField{"blkmixcfginfo", &meta::MixMetadata::blkmixcfginfo});
    bind_config<meta::ExtendedBsi>(module, "ExtendedBsi",
                                   "The second group of AC-3's alternate syntax (xbsi2, Annex D)",
                                   ConfigField{"dsurexmod", &meta::ExtendedBsi::dsurexmod},
                                   ConfigField{"dheadphonmod", &meta::ExtendedBsi::dheadphonmod},
                                   ConfigField{"adconvtyp", &meta::ExtendedBsi::adconvtyp},
                                   ConfigField{"xbsi2", &meta::ExtendedBsi::xbsi2},
                                   ConfigField{"encinfo", &meta::ExtendedBsi::encinfo});
    bind_config<meta::AlternateBsi>(
        module, "AlternateBsi",
        "AC-3's alternate syntax (bsid 6, Annex D). A MixMetadata here uses only the preferred "
        "downmix and the four mix levels.",
        ConfigField{"mix", &meta::AlternateBsi::mix},
        ConfigField{"extended", &meta::AlternateBsi::extended});
    module.def("valid_mix_metadata", &meta::valid_mix_metadata, py::arg("value"),
               "Whether each value of a MixMetadata fits its field.");
    module.def("valid_alternate_bsi", &meta::valid_alternate_bsi, py::arg("value"),
               "Whether each value of an AlternateBsi fits its field.");
}

void register_output_types(py::module_& m) {
    py::enum_<ac3::DownmixTarget>(m, "DownmixTarget",
                                  "The channels that the decoder gives (A/52 §7.8)")
        .value("kAsCoded", ac3::DownmixTarget::kAsCoded, "the channels as they are in the stream")
        .value("kLoRo", ac3::DownmixTarget::kLoRo, "a stereo downmix")
        .value("kLtRt", ac3::DownmixTarget::kLtRt, "a stereo downmix for a surround decoder")
        .value("kMono", ac3::DownmixTarget::kMono);
    py::enum_<ac3::OperatingMode>(m, "OperatingMode",
                                  "The operating modes of a decoder (A/52 §7.7)")
        .value("kCustom", ac3::OperatingMode::kCustom, "drc_scale and heavy_compression apply")
        .value("kLine", ac3::OperatingMode::kLine)
        .value("kRf", ac3::OperatingMode::kRf);
    py::enum_<ac3::ConcealmentPolicy>(m, "ConcealmentPolicy",
                                      "What to do with a frame that does not decode")
        .value("kNone", ac3::ConcealmentPolicy::kNone, "raise the error")
        .value("kRepeatFade", ac3::ConcealmentPolicy::kRepeatFade,
               "repeat the last good frame, and fade")
        .value("kMute", ac3::ConcealmentPolicy::kMute, "silence");
    py::enum_<ac3::ConcealmentAction>(m, "ConcealmentAction", "What the decoder did")
        .value("kRepeatFade", ac3::ConcealmentAction::kRepeatFade)
        .value("kMute", ac3::ConcealmentAction::kMute)
        .value("kBedOnly", ac3::ConcealmentAction::kBedOnly,
               "the independent substream decoded, and a dependent did not");
    py::enum_<iclforge::objects::oba::joc::Domain>(
        m, "JocDomain", "The domain in which JOC reconstructs the objects")
        .value("kMdctBand", iclforge::objects::oba::joc::Domain::kMdctBand)
        .value("kQmf", iclforge::objects::oba::joc::Domain::kQmf);
    py::enum_<ac3::quality::Criterion>(
        m, "SearchCriterion", "What an encoder that searches its own parameters makes smallest")
        .value("kNone", ac3::quality::Criterion::kNone, "no search")
        .value("kDistortion", ac3::quality::Criterion::kDistortion)
        .value("kPerceptual", ac3::quality::Criterion::kPerceptual);

    py::class_<ac3::Concealment>(m, "Concealment", "A frame that the decoder replaced")
        .def_readonly("error", &ac3::Concealment::error)
        .def_readonly("action", &ac3::Concealment::action);
    bind_config<ac3::MixLevelOverride>(
        m, "MixLevelOverride",
        "Downmix levels that replace those of the stream: linear gains, and the LFE in dB",
        ConfigField{"loro_clev", &ac3::MixLevelOverride::loro_clev},
        ConfigField{"loro_slev", &ac3::MixLevelOverride::loro_slev},
        ConfigField{"ltrt_clev", &ac3::MixLevelOverride::ltrt_clev},
        ConfigField{"ltrt_slev", &ac3::MixLevelOverride::ltrt_slev},
        ConfigField{"lfe_mix_level_db", &ac3::MixLevelOverride::lfe_mix_level_db});
    bind_config<ac3::OutputConfig>(
        m, "OutputConfig",
        "The output stage of a decoder: the downmix, the operating mode and the dialogue level. "
        "The karaoke fields are in DecoderConfig.",
        ConfigField{"target", &ac3::OutputConfig::target},
        ConfigField{"mode", &ac3::OutputConfig::mode},
        ConfigField{"apply_dialnorm", &ac3::OutputConfig::apply_dialnorm},
        ConfigField{"mix_lfe", &ac3::OutputConfig::mix_lfe},
        ConfigField{"ltrt_phase_shift", &ac3::OutputConfig::ltrt_phase_shift},
        ConfigField{"rf_ceiling", &ac3::OutputConfig::rf_ceiling},
        ConfigField{"mix_override", &ac3::OutputConfig::mix_override});
    m.def("automatic_stereo_target", &ac3::automatic_stereo_target, py::arg("acmod"),
          py::arg("preferred"),
          "The stereo downmix for a programme: the one that the producer prefers, or the default "
          "of the standard when the stream does not say.");
}

void register_edits(py::module_& m) {
    static py::exception<std::runtime_error> edit_error(m, "Ac3EditError",
                                                        m.attr("Ac3Error").ptr());
    py::enum_<io::EditError>(m, "EditError", "Why an edit of the metadata failed")
        .value("kBadSyncWord", io::EditError::kBadSyncWord)
        .value("kTruncated", io::EditError::kTruncated)
        .value("kUnsupportedBsid", io::EditError::kUnsupportedBsid)
        .value("kReservedValue", io::EditError::kReservedValue)
        .value("kFieldAbsent", io::EditError::kFieldAbsent)
        .value("kOutOfRange", io::EditError::kOutOfRange)
        .value("kCannotInsert", io::EditError::kCannotInsert)
        .value("kNoSpareBits", io::EditError::kNoSpareBits);
    py::register_exception_translator([](std::exception_ptr p) {
        if (!p) {
            return;
        }
        try {
            std::rethrow_exception(p);
        } catch (const EditFailure& e) {
            py::object exc = py::reinterpret_steal<py::object>(
                PyObject_CallFunction(edit_error.ptr(), "s", e.what()));
            exc.attr("error") = py::cast(e.code);
            PyErr_SetObject(edit_error.ptr(), exc.ptr());
        }
    });
    py::enum_<io::Ac3InsertSize>(m, "Ac3InsertSize",
                                 "Where an AC-3 frame gets the bits for a new field")
        .value("kKeep", io::Ac3InsertSize::kKeep, "from its padding; the bit rate stays")
        .value("kNextBitRate", io::Ac3InsertSize::kNextBitRate,
               "each AC-3 frame goes one bit rate up");

    py::class_<io::WireMixMetadata>(m, "WireMixMetadata",
                                    "The downmix fields of a frame. A field that the frame does "
                                    "not have is None.")
        .def_readonly("dmixmod", &io::WireMixMetadata::dmixmod)
        .def_readonly("ltrtcmixlev", &io::WireMixMetadata::ltrtcmixlev)
        .def_readonly("lorocmixlev", &io::WireMixMetadata::lorocmixlev)
        .def_readonly("ltrtsurmixlev", &io::WireMixMetadata::ltrtsurmixlev)
        .def_readonly("lorosurmixlev", &io::WireMixMetadata::lorosurmixlev)
        .def_readonly("lfemixlevcod", &io::WireMixMetadata::lfemixlevcod);
    py::class_<io::FrameMetadata>(m, "FrameMetadata",
                                  "The metadata of one syncframe, read without a decode. A field "
                                  "that the frame does not have is None.")
        .def_readonly("kind", &io::FrameMetadata::kind)
        .def_readonly("bsid", &io::FrameMetadata::bsid)
        .def_readonly("bytes", &io::FrameMetadata::bytes)
        .def_readonly("sample_rate", &io::FrameMetadata::sample_rate)
        .def_readonly("strmtyp", &io::FrameMetadata::strmtyp)
        .def_readonly("substreamid", &io::FrameMetadata::substreamid)
        .def_readonly("numblkscod", &io::FrameMetadata::numblkscod)
        .def_readonly("acmod", &io::FrameMetadata::acmod)
        .def_readonly("lfe", &io::FrameMetadata::lfe)
        .def_readonly("dialnorm", &io::FrameMetadata::dialnorm)
        .def_readonly("compr", &io::FrameMetadata::compr)
        .def_readonly("dialnorm2", &io::FrameMetadata::dialnorm2)
        .def_readonly("compr2", &io::FrameMetadata::compr2)
        .def_readonly("bsmod", &io::FrameMetadata::bsmod)
        .def_readonly("dsurmod", &io::FrameMetadata::dsurmod)
        .def_readonly("cmixlev", &io::FrameMetadata::cmixlev)
        .def_readonly("surmixlev", &io::FrameMetadata::surmixlev)
        .def_readonly("mix", &io::FrameMetadata::mix);
    bind_config<io::MetadataEdit>(m, "MetadataEdit",
                                  "The fields to change. A field that is None stays as it is.",
                                  ConfigField{"dialnorm", &io::MetadataEdit::dialnorm},
                                  ConfigField{"dialnorm2", &io::MetadataEdit::dialnorm2},
                                  ConfigField{"compr", &io::MetadataEdit::compr},
                                  ConfigField{"compr2", &io::MetadataEdit::compr2},
                                  ConfigField{"bsmod", &io::MetadataEdit::bsmod},
                                  ConfigField{"dsurmod", &io::MetadataEdit::dsurmod});
    py::class_<io::EditSummary>(m, "EditSummary")
        .def_readonly("syncframes", &io::EditSummary::syncframes)
        .def_readonly("changed", &io::EditSummary::changed);
    py::class_<io::InsertedStream>(m, "InsertedStream", "A stream after insert_stream_metadata()")
        .def_property_readonly("bytes",
                               [](const io::InsertedStream& s) { return bytes_of(s.bytes); })
        .def_readonly("summary", &io::InsertedStream::summary)
        .def_readonly("grown", &io::InsertedStream::grown, "The number of frames that grew")
        .def_readonly("added_bytes", &io::InsertedStream::added_bytes);

    m.def(
        "read_frame_metadata",
        [](const py::buffer& frame) {
            const auto bytes = to_bytes(frame);
            auto result = io::read_frame_metadata(bytes);
            if (!result) {
                throw EditFailure(result.error());
            }
            return std::move(*result);
        },
        py::arg("frame"), "The metadata of one AC-3 or E-AC-3 syncframe.");
    m.def(
        "edit_stream_metadata",
        [](const py::buffer& stream, const io::MetadataEdit& edit) {
            auto bytes = to_bytes(stream);
            io::EditSummary summary;
            {
                py::gil_scoped_release release;
                auto result = io::edit_stream_metadata(bytes, edit);
                if (!result) {
                    throw EditFailure(result.error());
                }
                summary = *result;
            }
            return std::pair{bytes_of(bytes), summary};
        },
        py::arg("stream"), py::arg("edit"),
        "Change fields that the stream already has, and calculate the check words again. The "
        "result is the edited copy and an EditSummary. The audio data does not change.");
    m.def(
        "insert_stream_metadata",
        [](const py::buffer& stream, const io::MetadataEdit& edit, io::Ac3InsertSize ac3_size) {
            const auto bytes = to_bytes(stream);
            py::gil_scoped_release release;
            auto result = io::insert_stream_metadata(bytes, edit, ac3_size);
            if (!result) {
                throw EditFailure(result.error());
            }
            return std::move(*result);
        },
        py::arg("stream"), py::arg("edit"), py::arg("ac3_size") = io::Ac3InsertSize::kKeep,
        "As edit_stream_metadata, and add a field to a frame that does not have it.");
}

void register_rate_types(py::module_& module) {
    namespace eac3 = iclforge::ac3::eac3;
    bind_config<eac3::AbrConfig>(module, "AbrConfig",
                                 "A mean bit rate that the encoder holds over a window of frames",
                                 ConfigField{"target_kbps", &eac3::AbrConfig::target_kbps},
                                 ConfigField{"window_frames", &eac3::AbrConfig::window_frames});
    bind_config<eac3::VbrConfig>(
        module, "VbrConfig",
        "A variable bit rate. `quality` is from 0 to 1. With `abr`, the encoder holds a mean bit "
        "rate, and does not use `quality`.",
        ConfigField{"quality", &eac3::VbrConfig::quality},
        ConfigField{"min_kbps", &eac3::VbrConfig::min_kbps},
        ConfigField{"max_kbps", &eac3::VbrConfig::max_kbps},
        ConfigField{"nominal_kbps", &eac3::VbrConfig::nominal_kbps},
        ConfigField{"abr", &eac3::VbrConfig::abr});
}

}  // namespace

namespace iclforge::inline v1::python {

void register_metadata(py::module_& m) {
    // bindings.cpp adds the loudness meter to `meta`, and the encoders to `eac3`.
    auto meta_module =
        m.def_submodule("meta",
                        "Bit stream information, mixing metadata, loudness metering (BS.1770) and "
                        "delivery-spec QC.");
    auto eac3_module = m.def_submodule(
        "eac3",
        "iclforge::ac3::eac3::FrameEncoder/AccessUnitEncoder - E-AC-3 encoding, including wide "
        "layouts past 5.1 via dependent substreams.");
    register_bsi_types(meta_module);
    register_mixing_types(meta_module);
    register_output_types(m);
    register_rate_types(eac3_module);
    register_edits(m);
}

}  // namespace iclforge::python
