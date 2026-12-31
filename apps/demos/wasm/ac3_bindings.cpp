// Embind wrapper around the AC-3 and E-AC-3 frame encoders of iclforge::ac3, with every group of
// their metadata, the variable bit rate and the short syncframes of E-AC-3, and around the edits of
// the metadata of a finished stream. The JavaScript counterpart of bindings/python's FrameEncoder,
// eac3.FrameEncoder and edit_stream_metadata; bindings/js/src/ac3.ts is the typed wrapper over it.
// The decoder is in the decode module (decoder_bindings.cpp), and encoder_bindings.cpp is the
// encode demo's own module: the wide layouts and the loudness meter are there.
//
// Four JS-visible things:
//   - Ac3Encoder(options): wraps ac3::FrameEncoder, or ac3::eac3::FrameEncoder with
//     `options.eac3`. One syncframe for each call.
//   - readFrameMetadata(frame): wraps io::read_frame_metadata().
//   - editStreamMetadata(stream, edit): wraps io::edit_stream_metadata().
//   - insertStreamMetadata(stream, edit, nextBitRate): wraps io::insert_stream_metadata().
//
// The options are a plain object. The names are those of the C++ fields, in camel case, and a field
// left out keeps the C++ default, so the defaults live in one place, the C++ headers. An
// enumeration is its number in the bit stream. A value that the C++ field is too narrow to hold,
// and a field of the other codec, are refused by name (OptionReader), because the library would not
// see them.
//
// A failure is not thrown here, where an Embind throw reaches the page as a bare pointer number. A
// call returns `{ error, message, detail }` in place of its result: the number of the FrameError or
// the EditError (which can be 0, so a caller asks whether the property is there), or -1 for a call
// that the binding refuses itself, and the text. The encoder is made before it can say that it
// failed, so it has failure(), which is null for an encoder that can be used. ac3.ts turns each of
// these into an exception.
//
// Every array that leaves is a copy, so what JS holds stays valid across the next call.

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include "iclforge/ac3/core/types.hpp"
#include "iclforge/ac3/encoder/eac3_frame.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/encoder/silent_frame.hpp"
#include "iclforge/ac3/io/metadata_edit.hpp"
#include "iclforge/ac3/meta/bsi.hpp"
#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge/ac3/meta/mixing.hpp"
#include "iclforge/ac3/quality/distortion.hpp"

namespace {

namespace ac3 = iclforge::ac3;
namespace eac3 = iclforge::ac3::eac3;
namespace io = iclforge::ac3::io;
namespace meta = iclforge::ac3::meta;

using emscripten::val;

// --- Bytes and failures -----------------------------------------------------------

std::vector<std::byte> bytes_from_js(const val& array) {
    const auto length = array["length"].as<std::size_t>();
    std::vector<std::byte> bytes(length);
    if (length != 0) {
        const val view(
            emscripten::typed_memory_view(length, reinterpret_cast<std::uint8_t*>(bytes.data())));
        view.call<void>("set", array);
    }
    return bytes;
}

val uint8_array(std::span<const std::byte> values) {
    const val view(emscripten::typed_memory_view(
        values.size(), reinterpret_cast<const std::uint8_t*>(values.data())));
    return val::global("Uint8Array").new_(view);
}

val failure(int error, std::string_view message, std::string_view detail) {
    auto out = val::object();
    out.set("error", error);
    out.set("message", std::string(message));
    out.set("detail", std::string(detail));
    return out;
}

val failure(ac3::FrameError error) {
    return failure(static_cast<int>(error), ac3::describe(error), "");
}

val failure(io::EditError error) {
    return failure(static_cast<int>(error), io::describe(error), "");
}

val invalid_option(std::string_view detail) {
    return failure(-1, "invalid option", detail);
}

val invalid_input(std::string_view detail) {
    return failure(-1, "invalid input", detail);
}

// --- Options ----------------------------------------------------------------------

[[nodiscard]] bool is_set(const val& value) {
    return !value.isUndefined() && !value.isNull();
}

// Reads the fields of an object, and keeps the name of the first one that cannot be held. The
// readers of the objects inside it share that name.
class OptionReader {
   public:
    OptionReader(val object, std::string& problem, std::string prefix = {})
        : object_(std::move(object)), problem_(&problem), prefix_(std::move(prefix)) {}

    void read(const char* key, bool& out) {
        const val value = object_[key];
        if (is_set(value)) {
            out = value.as<bool>();
        }
    }

    void read(const char* key, double& out) {
        if (const auto value = number(key)) {
            out = *value;
        }
    }

    template <typename T>
        requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
    void read(const char* key, T& out) {
        if (const auto value = whole(key, static_cast<double>(std::numeric_limits<T>::min()),
                                     static_cast<double>(std::numeric_limits<T>::max()))) {
            out = static_cast<T>(*value);
        }
    }

    // An enumeration whose values are 0 to `last`.
    template <typename T>
        requires std::is_enum_v<T>
    void read(const char* key, T& out, T last) {
        if (const auto value = whole(key, 0.0, static_cast<double>(last))) {
            out = static_cast<T>(static_cast<int>(*value));
        }
    }

    template <typename T>
    void read(const char* key, std::optional<T>& out) {
        if (is_set(object_[key])) {
            read(key, out.emplace());
        }
    }

    // The object at `key`, or nothing.
    [[nodiscard]] std::optional<OptionReader> member(const char* key) {
        val value = object_[key];
        if (!is_set(value)) {
            return std::nullopt;
        }
        return OptionReader(std::move(value), *problem_, prefix_ + key + ".");
    }

    // An array at `key`, each entry a code or null, of exactly N entries.
    template <std::size_t N>
    void read(const char* key, std::optional<std::array<std::optional<int>, N>>& out) {
        const val list = object_[key];
        if (!is_set(list)) {
            return;
        }
        if (list["length"].as<std::size_t>() != N) {
            refuse(key, "must have " + std::to_string(N) + " entries");
            return;
        }
        auto& codes = out.emplace();
        OptionReader entries(list, *problem_, prefix_ + key + ".");
        for (std::size_t i = 0; i < N; ++i) {
            entries.read(std::to_string(i).c_str(), codes[i]);
        }
    }

    // Refuses each of `keys` that has a value.
    void absent(std::initializer_list<const char*> keys, const char* reason) {
        for (const char* key : keys) {
            if (is_set(object_[key])) {
                refuse(key, reason);
            }
        }
    }

    void refuse(const char* key, std::string_view reason) {
        if (problem_->empty()) {
            *problem_ = prefix_ + key + " " + std::string(reason);
        }
    }

   private:
    [[nodiscard]] std::optional<double> number(const char* key) {
        const val value = object_[key];
        if (!is_set(value)) {
            return std::nullopt;
        }
        const double given = value.as<double>();
        if (!(given - given == 0.0)) {  // a NaN or an infinity
            refuse(key, "must be a finite number");
            return std::nullopt;
        }
        return given;
    }

    [[nodiscard]] std::optional<double> whole(const char* key, double low, double high) {
        const auto value = number(key);
        if (value && (*value < low || *value > high ||
                      *value != static_cast<double>(static_cast<std::int64_t>(*value)))) {
            refuse(key, "is not a value of this field");
            return std::nullopt;
        }
        return value;
    }

    val object_;
    std::string* problem_;
    std::string prefix_;
};

void read_sample_rate(OptionReader& in, ac3::SampleRate& out) {
    int hz = static_cast<int>(ac3::sample_rate_hz(out));
    in.read("sampleRate", hz);
    for (const auto rate :
         {ac3::SampleRate::k48000, ac3::SampleRate::k44100, ac3::SampleRate::k32000,
          ac3::SampleRate::k24000, ac3::SampleRate::k22050, ac3::SampleRate::k16000}) {
        if (static_cast<int>(ac3::sample_rate_hz(rate)) == hz) {
            out = rate;
            return;
        }
    }
    in.refuse("sampleRate", "is not a sample rate of the codec");
}

void read_profile(OptionReader& in, const char* key, std::optional<meta::Profile>& out) {
    if (in.member(key)) {
        auto id = meta::ProfileId::kFilmStandard;
        in.read(key, id, meta::ProfileId::kSpeech);
        out = meta::profile(id);
    }
}

void read_heavy(OptionReader& in, const char* key, std::optional<meta::HeavyConfig>& out) {
    if (auto heavy = in.member(key)) {
        auto& config = out.emplace();
        heavy->read("dialogueTargetDbfs", config.dialogue_target_dbfs);
        heavy->read("peakCeilingDbfs", config.peak_ceiling_dbfs);
        heavy->read("releaseDbPerSecond", config.release_db_per_second);
    }
}

void read_production(OptionReader& in, const char* key, std::optional<meta::AudioProduction>& out) {
    if (auto production = in.member(key)) {
        auto& value = out.emplace();
        production->read("mixlevel", value.mixlevel);
        production->read("roomtyp", value.roomtyp, meta::RoomType::kSmallRoomFlat);
        production->read("adconvtyp", value.adconvtyp, meta::AdConverterType::kHdcd);
    }
}

void read_info(OptionReader& in, meta::BsiInfo& out) {
    in.read("bsmod", out.bsmod, meta::BitstreamMode::kVoiceOverOrKaraoke);
    in.read("dsurmod", out.dsurmod, meta::SurroundMode::kDolbySurround);
    in.read("dheadphonmod", out.dheadphonmod, meta::HeadphoneMode::kDolbyHeadphone);
    in.read("dsurexmod", out.dsurexmod, meta::SurroundExMode::kProLogicIIz);
    in.read("langcod", out.langcod);
    in.read("langcod2", out.langcod2);
    read_production(in, "audprod", out.audprod);
    read_production(in, "audprod2", out.audprod2);
    in.read("copyrightb", out.copyrightb);
    in.read("origbs", out.origbs);
    if (auto coarse = in.member("timecod1")) {
        auto& value = out.timecod1.emplace();
        coarse->read("hours", value.hours);
        coarse->read("minutes", value.minutes);
        coarse->read("eightSeconds", value.eight_seconds);
    }
    if (auto fine = in.member("timecod2")) {
        auto& value = out.timecod2.emplace();
        fine->read("seconds", value.seconds);
        fine->read("frames", value.frames);
        fine->read("sixtyFourths", value.sixty_fourths);
    }
    in.read("sourcefscod", out.sourcefscod);
}

void read_premix(OptionReader& in, meta::PremixCompression& out) {
    if (auto premix = in.member("premix")) {
        premix->read("premixcmpsel", out.premixcmpsel, meta::PremixCompressionSource::kCompr);
        premix->read("drcsrc", out.drcsrc, meta::DrcSource::kThisSubstream);
        premix->read("premixcmpscl", out.premixcmpscl);
    }
}

void read_mixing_parameters(OptionReader& in, meta::MixingParameters& out) {
    in.read("mixdef", out.mixdef, meta::MixDefinition::kExtended);
    read_premix(in, out.premix);
    in.read("reserved", out.reserved);
    if (auto external = in.member("external")) {
        auto& scales = out.external.emplace();
        read_premix(*external, scales.premix);
        external->read("left", scales.left);
        external->read("centre", scales.centre);
        external->read("right", scales.right);
        external->read("leftSurround", scales.left_surround);
        external->read("rightSurround", scales.right_surround);
        external->read("lfe", scales.lfe);
        external->read("dmixscl", scales.dmixscl);
        external->read("auxiliary", scales.auxiliary);
    }
    if (auto speech = in.member("speech")) {
        auto& data = out.speech.emplace();
        speech->read("spchdat", data.spchdat);
        if (auto additional = speech->member("additional")) {
            auto& second = data.additional.emplace();
            additional->read("spchdat1", second.spchdat1);
            additional->read("spchan1att", second.spchan1att);
            if (auto more = additional->member("more")) {
                auto& third = second.more.emplace();
                more->read("spchdat2", third.spchdat2);
                more->read("spchan2att", third.spchan2att);
            }
        }
    }
}

void read_pan(OptionReader& in, const char* key, std::optional<meta::PanInfo>& out) {
    if (auto pan = in.member(key)) {
        auto& value = out.emplace();
        pan->read("panmean", value.panmean);
        pan->read("paninfo", value.paninfo);
    }
}

void read_mix(OptionReader& in, meta::MixMetadata& out) {
    in.read("dmixmod", out.dmixmod, meta::DownmixMode::kReserved);
    in.read("ltrtcmixlev", out.ltrtcmixlev, meta::MixLevel::kSilent);
    in.read("lorocmixlev", out.lorocmixlev, meta::MixLevel::kSilent);
    in.read("ltrtsurmixlev", out.ltrtsurmixlev, meta::MixLevel::kSilent);
    in.read("lorosurmixlev", out.lorosurmixlev, meta::MixLevel::kSilent);
    in.read("lfemixlevcod", out.lfemixlevcod);
    in.read("pgmscl", out.pgmscl);
    in.read("pgmscl2", out.pgmscl2);
    in.read("extpgmscl", out.extpgmscl);
    if (auto mixing = in.member("mixing")) {
        read_mixing_parameters(*mixing, out.mixing);
    }
    read_pan(in, "pan", out.pan);
    read_pan(in, "pan2", out.pan2);
    in.read("blkmixcfginfo", out.blkmixcfginfo);
}

// The fields that the two configurations share.
template <typename Config>
void read_common(OptionReader& in, Config& out) {
    read_sample_rate(in, out.sample_rate);
    in.read("bitrateKbps", out.bitrate_kbps);
    in.read("acmod", out.acmod, ac3::Acmod::k3_2);
    in.read("lfe", out.lfe);
    in.read("dialnorm", out.dialnorm);
    in.read("dialnorm2", out.dialnorm2);
    in.read("chbwcod", out.chbwcod);
    in.read("fgaincod", out.fgaincod);
    in.read("coupling", out.coupling);
    in.read("cplbegf", out.cplbegf);
    read_profile(in, "drc", out.drc);
    read_heavy(in, "heavy", out.heavy);
    read_profile(in, "drc2", out.drc2);
    read_heavy(in, "heavy2", out.heavy2);
    in.read("search", out.search, ac3::quality::Criterion::kPerceptual);
    in.read("dither", out.dither);
    in.read("deltaAllocation", out.delta_allocation);
}

ac3::EncoderConfig ac3_config(OptionReader& in) {
    ac3::EncoderConfig config;
    read_common(in, config);
    in.read("cplendf", config.cplendf);
    in.read("cmixlev", config.cmixlev, meta::CentreMixLevel::kMinus6dB);
    in.read("surmixlev", config.surmixlev, meta::SurroundMixLevel::kSilent);
    if (auto info = in.member("info")) {
        read_info(*info, config.info);
    }
    if (auto alternate = in.member("alternateBsi")) {
        auto& value = config.alternate_bsi.emplace();
        if (auto mix = alternate->member("mix")) {
            read_mix(*mix, value.mix.emplace());
        }
        if (auto extended = alternate->member("extended")) {
            auto& group = value.extended.emplace();
            extended->read("dsurexmod", group.dsurexmod, meta::SurroundExMode::kProLogicIIz);
            extended->read("dheadphonmod", group.dheadphonmod,
                           meta::HeadphoneMode::kDolbyHeadphone);
            extended->read("adconvtyp", group.adconvtyp, meta::AdConverterType::kHdcd);
            extended->read("encinfo", group.encinfo);
        }
    }
    in.absent({"vbr", "blocksPerFrame", "mixing", "autoTools", "enhanced", "spx", "spxbegf",
               "spxAtten", "spxattencod", "aht", "gaqmod", "transientPrenoise"},
              "is for E-AC-3 only");
    return config;
}

eac3::FrameConfig eac3_config(OptionReader& in) {
    eac3::FrameConfig config;
    read_common(in, config);
    if (auto vbr = in.member("vbr")) {
        auto& rate = config.vbr.emplace();
        vbr->read("quality", rate.quality);
        vbr->read("minKbps", rate.min_kbps);
        vbr->read("maxKbps", rate.max_kbps);
        vbr->read("nominalKbps", rate.nominal_kbps);
        if (auto abr = vbr->member("abr")) {
            auto& mean = rate.abr.emplace();
            abr->read("targetKbps", mean.target_kbps);
            abr->read("windowFrames", mean.window_frames);
        }
    }
    int blocks = ac3::kBlocksPerFrame;
    in.read("blocksPerFrame", blocks);
    switch (blocks) {  // Table E2.4
        case 1:
            config.numblkscod = 0;
            break;
        case 2:
            config.numblkscod = 1;
            break;
        case 3:
            config.numblkscod = 2;
            break;
        case 6:
            config.numblkscod = 3;
            break;
        default:
            in.refuse("blocksPerFrame", "must be 1, 2, 3 or 6");
            break;
    }
    if (auto info = in.member("info")) {
        read_info(*info, config.info.emplace());
    }
    if (auto mixing = in.member("mixing")) {
        read_mix(*mixing, config.mixing.emplace());
    }
    in.read("autoTools", config.auto_tools);
    in.read("enhanced", config.enhanced);
    in.read("spx", config.spx);
    in.read("spxbegf", config.spxbegf);
    in.read("spxAtten", config.spx_atten);
    in.read("spxattencod", config.spxattencod);
    in.read("aht", config.aht);
    in.read("gaqmod", config.gaqmod);
    in.read("transientPrenoise", config.transient_prenoise);
    in.absent({"cplendf", "cmixlev", "surmixlev", "alternateBsi"}, "is for AC-3 only");
    return config;
}

// --- The encoders ------------------------------------------------------------------

class Ac3Encoder {
   public:
    explicit Ac3Encoder(const val& options) {
        std::string problem;
        OptionReader in(options, problem);
        bool enhanced = false;
        in.read("eac3", enhanced);
        if (enhanced) {
            const eac3::FrameConfig config = eac3_config(in);
            if (problem.empty()) {
                start<eac3::FrameEncoder>(config);
            }
        } else {
            const ac3::EncoderConfig config = ac3_config(in);
            if (problem.empty()) {
                start<ac3::FrameEncoder>(config);
            }
        }
        if (!problem.empty()) {
            failure_ = invalid_option(problem);
        }
    }

    // Null for an encoder that can be used.
    [[nodiscard]] val failed() const { return failure_; }

    // One syncframe: a Float32Array of samplesPerFrame() samples for each channel, in the order of
    // A/52 Table 5.8 with the LFE last.
    val encodeFrame(const val& channels) {
        if (!failure_.isNull()) {
            return failure_;
        }
        const auto count = static_cast<std::size_t>(channelCount());
        const auto samples = static_cast<std::size_t>(samplesPerFrame());
        if (channels["length"].as<std::size_t>() != count) {
            return invalid_input("one array is needed for each of the " + std::to_string(count) +
                                 " channels");
        }
        std::vector<std::vector<float>> storage(count, std::vector<float>(samples));
        std::vector<std::span<const float>> spans;
        spans.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const val channel = channels[i];
            if (channel["length"].as<std::size_t>() != samples) {
                return invalid_input("each channel must have " + std::to_string(samples) +
                                     " samples");
            }
            const val view(emscripten::typed_memory_view(samples, storage[i].data()));
            view.call<void>("set", channel);
            spans.emplace_back(storage[i]);
        }
        const auto frame = encode(spans);
        return frame ? uint8_array(*frame) : failure(frame.error());
    }

    [[nodiscard]] int channelCount() const {
        return visit([](const auto& encoder) { return encoder.channel_count(); });
    }

    [[nodiscard]] int samplesPerFrame() const {
        return visit([](const auto& encoder) {
            if constexpr (requires { encoder.samples_per_frame(); }) {
                return encoder.samples_per_frame();
            } else {
                return ac3::kSamplesPerFrame;
            }
        });
    }

    [[nodiscard]] int latencySamples() const {
        return visit([](const auto& encoder) { return encoder.latency_samples(); });
    }

   private:
    // The library checks a configuration when it encodes. A frame of silence through an encoder of
    // its own makes a wrong one fail here, before the caller has any audio to give.
    template <typename Encoder, typename Config>
    void start(const Config& config) {
        auto& encoder = encoder_.template emplace<Encoder>(config);
        const std::vector<float> silence(static_cast<std::size_t>(samplesPerFrame()));
        const std::vector<std::span<const float>> channels(
            static_cast<std::size_t>(encoder.channel_count()), silence);
        if (const auto tried = Encoder(config).encode_frame(channels); !tried) {
            failure_ = failure(tried.error());
        }
    }

    std::expected<std::vector<std::byte>, ac3::FrameError> encode(
        std::span<const std::span<const float>> channels) {
        if (auto* encoder = std::get_if<ac3::FrameEncoder>(&encoder_)) {
            return encoder->encode_frame(channels);
        }
        return std::get<eac3::FrameEncoder>(encoder_).encode_frame(channels);
    }

    // `ask` of the encoder, or 0 when there is none.
    template <typename Ask>
    [[nodiscard]] int visit(const Ask& ask) const {
        if (const auto* encoder = std::get_if<ac3::FrameEncoder>(&encoder_)) {
            return ask(*encoder);
        }
        if (const auto* encoder = std::get_if<eac3::FrameEncoder>(&encoder_)) {
            return ask(*encoder);
        }
        return 0;
    }

    std::variant<std::monostate, ac3::FrameEncoder, eac3::FrameEncoder> encoder_;
    val failure_ = val::null();
};

// --- The metadata of a finished stream ----------------------------------------------

// The number of a field, or null for one that the frame does not have.
template <typename T>
val number_or_null(const std::optional<T>& value) {
    return value ? val(static_cast<int>(*value)) : val::null();
}

val read_frame_metadata(const val& frame) {
    const std::vector<std::byte> bytes = bytes_from_js(frame);
    const auto read = io::read_frame_metadata(bytes);
    if (!read) {
        return failure(read.error());
    }
    auto out = val::object();
    out.set("eac3", read->kind != io::StreamKind::kAc3);
    out.set("bsid", read->bsid);
    out.set("bytes", static_cast<double>(read->bytes));
    out.set("sampleRate", static_cast<int>(ac3::sample_rate_hz(read->sample_rate)));
    out.set("strmtyp", read->strmtyp);
    out.set("substreamid", read->substreamid);
    constexpr std::array<int, 4> kBlocks = {1, 2, 3, 6};  // Table E2.4
    out.set("blocksPerFrame", kBlocks.at(static_cast<std::size_t>(read->numblkscod)));
    out.set("acmod", static_cast<int>(read->acmod));
    out.set("lfe", read->lfe);
    out.set("dialnorm", read->dialnorm);
    out.set("compr", number_or_null(read->compr));
    out.set("dialnorm2", number_or_null(read->dialnorm2));
    out.set("compr2", number_or_null(read->compr2));
    out.set("bsmod", number_or_null(read->bsmod));
    out.set("dsurmod", number_or_null(read->dsurmod));
    out.set("cmixlev", number_or_null(read->cmixlev));
    out.set("surmixlev", number_or_null(read->surmixlev));
    if (read->mix) {
        auto mix = val::object();
        mix.set("dmixmod", number_or_null(read->mix->dmixmod));
        mix.set("ltrtcmixlev", number_or_null(read->mix->ltrtcmixlev));
        mix.set("lorocmixlev", number_or_null(read->mix->lorocmixlev));
        mix.set("ltrtsurmixlev", number_or_null(read->mix->ltrtsurmixlev));
        mix.set("lorosurmixlev", number_or_null(read->mix->lorosurmixlev));
        mix.set("lfemixlevcod", number_or_null(read->mix->lfemixlevcod));
        out.set("mix", mix);
    } else {
        out.set("mix", val::null());
    }
    return out;
}

io::MetadataEdit metadata_edit(const val& js, std::string& problem) {
    io::MetadataEdit edit;
    OptionReader in(js, problem);
    in.read("dialnorm", edit.dialnorm);
    in.read("dialnorm2", edit.dialnorm2);
    in.read("compr", edit.compr);
    in.read("compr2", edit.compr2);
    in.read("bsmod", edit.bsmod);
    in.read("dsurmod", edit.dsurmod);
    return edit;
}

val edited_stream(std::span<const std::byte> bytes, const io::EditSummary& summary) {
    auto out = val::object();
    out.set("data", uint8_array(bytes));
    out.set("syncframes", static_cast<double>(summary.syncframes));
    out.set("changed", static_cast<double>(summary.changed));
    return out;
}

val edit_stream_metadata(const val& stream, const val& js) {
    std::string problem;
    const io::MetadataEdit edit = metadata_edit(js, problem);
    if (!problem.empty()) {
        return invalid_option(problem);
    }
    std::vector<std::byte> bytes = bytes_from_js(stream);
    const auto summary = io::edit_stream_metadata(bytes, edit);
    return summary ? edited_stream(bytes, *summary) : failure(summary.error());
}

val insert_stream_metadata(const val& stream, const val& js, bool next_bit_rate) {
    std::string problem;
    const io::MetadataEdit edit = metadata_edit(js, problem);
    if (!problem.empty()) {
        return invalid_option(problem);
    }
    const std::vector<std::byte> bytes = bytes_from_js(stream);
    const auto inserted = io::insert_stream_metadata(
        bytes, edit, next_bit_rate ? io::Ac3InsertSize::kNextBitRate : io::Ac3InsertSize::kKeep);
    if (!inserted) {
        return failure(inserted.error());
    }
    val out = edited_stream(inserted->bytes, inserted->summary);
    out.set("grown", static_cast<double>(inserted->grown));
    out.set("addedBytes", static_cast<double>(inserted->added_bytes));
    return out;
}

}  // namespace

EMSCRIPTEN_BINDINGS(iclforge_wasm_ac3) {
    emscripten::function("readFrameMetadata", &read_frame_metadata);
    emscripten::function("editStreamMetadata", &edit_stream_metadata);
    emscripten::function("insertStreamMetadata", &insert_stream_metadata);

    emscripten::class_<Ac3Encoder>("Ac3Encoder")
        .constructor<val>()
        .function("failure", &Ac3Encoder::failed)
        .function("encodeFrame", &Ac3Encoder::encodeFrame)
        .function("channelCount", &Ac3Encoder::channelCount)
        .function("samplesPerFrame", &Ac3Encoder::samplesPerFrame)
        .function("latencySamples", &Ac3Encoder::latencySamples);
}
