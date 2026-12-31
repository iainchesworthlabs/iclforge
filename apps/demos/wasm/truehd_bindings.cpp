// Embind wrapper around iclforge::truehd (libs/truehd): the probe, the scan into access units, the
// scan of a whole stream for its length and its joining points, the decoder and the encoder.
// The JavaScript counterpart of bindings/python's iclforge.truehd and bindings/rust's
// iclforge::truehd (WP7); bindings/js/src/truehd.ts is the typed wrapper over it.
//
// Seven JS-visible things:
//   - probe(bytes): wraps iclforge::truehd::probe_stream().
//   - scanUnits(bytes): wraps iclforge::truehd::ElementaryReader, the access units of a bare
//   stream.
//   - TruehdScan: wraps iclforge::truehd::scan_stream() and the ScannedStream it returns.
//   - TruehdDecoder: wraps iclforge::truehd::Decoder.
//   - TruehdEncoder: wraps iclforge::truehd::Encoder, and the placements of the objects of an Atmos
//   stream (libs/capi/shared/truehd_atmos.hpp, which the C API and the Python module also use).
//   - editChannelMeaning(bytes, edit): wraps iclforge::truehd::edit_channel_meaning().
//   - defaultChannelAssignment(channels): wraps iclforge::truehd::default_channel_assignment().
//
// One convention crosses the boundary for a call that can fail: the library's std::expected is
// not turned into a JavaScript exception here, where an Embind throw reaches the page as a bare
// pointer number. A free function returns, instead of its result, `{ error, message, detail }`:
// the ErrorKind's number (its declaration order in core/error.hpp, which can be 0, so a caller
// asks whether the property is there and not whether it is truthy), to_string()'s text for it, and
// the library's detail text. The result of a success never has an `error` property. TruehdScan is
// built before it can say it failed, so it has errorKind() (-1 when it did not fail), message()
// and detail() like Ac4Encoder's constructionError(), and the decoder's decode() returns the same
// `{ error, message, detail }`. The encoder follows both rules, with the number of an
// EncodeErrorKind. bindings/js/src/truehd.ts turns either into a TruehdError or a
// TruehdEncodeError.
//
// Every number is a JS number: the stream's sample and unit counts and byte offsets are exact to
// 2^53, which a stream that fits in a 32-bit WebAssembly heap never approaches. Every array that
// leaves is a copy (the `new Int32Array(view)` idiom of ac4_bindings.cpp), so what JS holds stays
// valid across the next call; the decoder's own PCM buffer is reused by its next decode().

#include <cstddef>
#include <cstdint>
#include <expected>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include "iclforge/objects/oamd.hpp"
#include "iclforge/objects/placement.hpp"
#include "iclforge/truehd/core/error.hpp"
#include "iclforge/truehd/core/format.hpp"
#include "iclforge/truehd/decoder/decoder.hpp"
#include "iclforge/truehd/encoder/encoder.hpp"
#include "iclforge/truehd/io/elementary.hpp"
#include "iclforge/truehd/io/major_sync.hpp"
#include "iclforge/truehd/io/metadata_edit.hpp"
#include "iclforge/truehd/io/scan.hpp"

#include "truehd_atmos.hpp"

namespace {

namespace atmos = iclforge_c::truehd_objects;
namespace oba = iclforge::objects::oba;
namespace truehd = iclforge::truehd;

// --- Small shared helpers ---------------------------------------------------

// The bytes of a JS Uint8Array, copied out of the JS heap. The vector is the one place a call's
// input is held, so the library's spans stay valid for the whole call.
std::vector<std::byte> bytes_from_js(const emscripten::val& array) {
    const auto length = array["length"].as<std::size_t>();
    std::vector<std::byte> bytes(length);
    if (length != 0) {
        const emscripten::val view(emscripten::typed_memory_view(
            length, reinterpret_cast<std::uint8_t*>(bytes.data())));
        view.call<void>("set", array);
    }
    return bytes;
}

emscripten::val int32_array(std::span<const std::int32_t> values) {
    const emscripten::val view(emscripten::typed_memory_view(values.size(), values.data()));
    return emscripten::val::global("Int32Array").new_(view);
}

emscripten::val uint8_array(std::span<const std::byte> values) {
    const emscripten::val view(emscripten::typed_memory_view(
        values.size(), reinterpret_cast<const std::uint8_t*>(values.data())));
    return emscripten::val::global("Uint8Array").new_(view);
}

emscripten::val failure(const truehd::Error& error) {
    auto out = emscripten::val::object();
    out.set("error", static_cast<int>(error.kind));
    out.set("message", std::string(truehd::to_string(error.kind)));
    out.set("detail", std::string(error.detail));
    return out;
}

emscripten::val failure(const truehd::EncodeError& error) {
    auto out = emscripten::val::object();
    out.set("error", static_cast<int>(error.kind));
    out.set("message", std::string(truehd::to_string(error.kind)));
    out.set("detail", std::string(error.detail));
    return out;
}

// `object[key]` into `out`, where the object has it as something other than undefined or null.
template <typename T>
void read(const emscripten::val& object, const char* key, T& out) {
    const emscripten::val value = object[key];
    if (!value.isUndefined() && !value.isNull()) {
        out = value.as<T>();
    }
}

// The same for a field that has no value until it is given.
template <typename T>
void read(const emscripten::val& object, const char* key, std::optional<T>& out) {
    const emscripten::val value = object[key];
    if (!value.isUndefined() && !value.isNull()) {
        out = value.as<T>();
    }
}

// `object[key]` where it is an object, or nothing.
std::optional<emscripten::val> member(const emscripten::val& object, const char* key) {
    emscripten::val value = object[key];
    if (value.isUndefined() || value.isNull()) {
        return std::nullopt;
    }
    return value;
}

emscripten::val restart_point(const truehd::RestartPoint& point) {
    auto out = emscripten::val::object();
    out.set("unit", static_cast<double>(point.unit));
    out.set("offset", static_cast<double>(point.offset));
    return out;
}

emscripten::val channel_counts(const std::array<int, truehd::kMaxSubstreams>& channels) {
    auto out = emscripten::val::array();
    for (std::size_t i = 0; i < channels.size(); ++i) {
        out.set(static_cast<unsigned>(i), channels[i]);
    }
    return out;
}

// --- The channel meaning of a major sync ----------------------------------------

emscripten::val channel_meaning(const truehd::ChannelMeaning& meaning) {
    auto out = emscripten::val::object();
    out.set("heavyDrcStartUpGain", static_cast<int>(meaning.heavy_drc_start_up_gain));
    out.set("drcStartUpGain", static_cast<int>(meaning.drc_start_up_gain));
    out.set("twochControlEnabled", meaning.twoch_control_enabled);
    out.set("sixchControlEnabled", meaning.sixch_control_enabled);
    out.set("eightchControlEnabled", meaning.eightch_control_enabled);
    out.set("twochDialogueNorm", static_cast<int>(meaning.twoch_dialogue_norm));
    out.set("twochMixLevel", static_cast<int>(meaning.twoch_mix_level));
    out.set("sixchDialogueNorm", static_cast<int>(meaning.sixch_dialogue_norm));
    out.set("sixchMixLevel", static_cast<int>(meaning.sixch_mix_level));
    out.set("sixchSourceFormat", static_cast<int>(meaning.sixch_source_format));
    out.set("eightchDialogueNorm", static_cast<int>(meaning.eightch_dialogue_norm));
    out.set("eightchMixLevel", static_cast<int>(meaning.eightch_mix_level));
    out.set("eightchSourceFormat", static_cast<int>(meaning.eightch_source_format));
    return out;
}

// The fields of `js` that have a value. The library checks each one against its width.
truehd::ChannelMeaningEdit channel_meaning_edit(const emscripten::val& js) {
    truehd::ChannelMeaningEdit edit;
    read(js, "heavyDrcStartUpGain", edit.heavy_drc_start_up_gain);
    read(js, "drcStartUpGain", edit.drc_start_up_gain);
    read(js, "twochControlEnabled", edit.twoch_control_enabled);
    read(js, "sixchControlEnabled", edit.sixch_control_enabled);
    read(js, "eightchControlEnabled", edit.eightch_control_enabled);
    read(js, "twochDialogueNorm", edit.twoch_dialogue_norm);
    read(js, "twochMixLevel", edit.twoch_mix_level);
    read(js, "sixchDialogueNorm", edit.sixch_dialogue_norm);
    read(js, "sixchMixLevel", edit.sixch_mix_level);
    read(js, "sixchSourceFormat", edit.sixch_source_format);
    read(js, "eightchDialogueNorm", edit.eightch_dialogue_norm);
    read(js, "eightchMixLevel", edit.eightch_mix_level);
    read(js, "eightchSourceFormat", edit.eightch_source_format);
    return edit;
}

// The edited copy of a complete stream, and what the edit found and changed.
emscripten::val edit_channel_meaning(const emscripten::val& data, const emscripten::val& edit) {
    std::vector<std::byte> bytes = bytes_from_js(data);
    const auto summary = truehd::edit_channel_meaning(bytes, channel_meaning_edit(edit));
    if (!summary) {
        return failure(summary.error());
    }
    auto out = emscripten::val::object();
    out.set("data", uint8_array(bytes));
    out.set("units", static_cast<double>(summary->units));
    out.set("majorSyncs", static_cast<double>(summary->major_syncs));
    out.set("changed", static_cast<double>(summary->changed));
    out.set("distinctBefore", static_cast<double>(summary->distinct_before));
    out.set("skippedBytes", static_cast<double>(summary->skipped_bytes));
    out.set("before", channel_meaning(summary->before));
    out.set("after", channel_meaning(summary->after));
    return out;
}

// --- The object audio metadata of a unit ----------------------------------------

emscripten::val object_state(const oba::DynamicObject& object) {
    auto out = emscripten::val::object();
    out.set("x", object.position.x);
    out.set("y", object.position.y);
    out.set("z", object.position.z);
    out.set("gainDb", object.gain_db);
    out.set("active", object.active);
    out.set("width", object.size.width);
    out.set("depth", object.size.depth);
    out.set("height", object.size.height);
    out.set("priority", object.priority);
    out.set("snap", object.snap);
    out.set("zone", static_cast<int>(object.zone));
    out.set("enableElevation", object.enable_elevation);
    out.set("divergence", object.divergence);
    out.set("screenReference", object.screen_reference);
    out.set("screenFactor", object.screen_factor);
    out.set("depthFactor", object.depth_factor);
    return out;
}

// Null for a unit with no metadata that reads.
emscripten::val object_metadata(std::span<const std::byte> extra_data) {
    const auto metadata = atmos::read_metadata(extra_data);
    if (!metadata) {
        return emscripten::val::null();
    }
    auto labels = emscripten::val::array();
    unsigned index = 0;
    for (const oba::BedLabel label : metadata->bed_labels) {
        labels.set(index++, std::string(oba::describe(label)));
    }
    auto updates = emscripten::val::array();
    index = 0;
    for (const atmos::Update& update : metadata->updates) {
        auto objects = emscripten::val::array();
        unsigned object_index = 0;
        for (const oba::DynamicObject& object : update.objects) {
            objects.set(object_index++, object_state(object));
        }
        auto entry = emscripten::val::object();
        entry.set("sample", static_cast<double>(update.sample));
        entry.set("ramp", update.ramp);
        entry.set("objects", objects);
        updates.set(index++, entry);
    }
    auto out = emscripten::val::object();
    out.set("bedChannels", metadata->bed_channels);
    out.set("bedLabels", labels);
    out.set("dynamicObjects", metadata->dynamic_objects);
    out.set("updates", updates);
    return out;
}

// Nothing for a zone outside TS 103 420 Table 20.
std::optional<oba::ObjectPlacement> placement(const emscripten::val& js) {
    oba::ObjectPlacement out;
    read(js, "x", out.position.x);
    read(js, "y", out.position.y);
    read(js, "z", out.position.z);
    read(js, "gain", out.gain);
    read(js, "width", out.size.width);
    read(js, "depth", out.size.depth);
    read(js, "height", out.size.height);
    read(js, "snap", out.snap);
    int zone = static_cast<int>(out.zone);
    read(js, "zone", zone);
    if (zone < 0 || zone > static_cast<int>(oba::ZoneConstraint::kSurroundOnly)) {
        return std::nullopt;
    }
    out.zone = static_cast<oba::ZoneConstraint>(zone);
    read(js, "enableElevation", out.enable_elevation);
    read(js, "divergence", out.divergence);
    read(js, "screenReference", out.screen_reference);
    read(js, "screenFactor", out.screen_factor);
    read(js, "depthFactor", out.depth_factor);
    return out;
}

// --- probe and the access units -----------------------------------------------

emscripten::val probe(const emscripten::val& data) {
    const std::vector<std::byte> bytes = bytes_from_js(data);
    const auto found = truehd::probe_stream(bytes);
    if (!found) {
        return failure(found.error());
    }
    auto out = emscripten::val::object();
    out.set("isMlp", found->major_sync.kind == truehd::StreamKind::kMlp);
    out.set("sampleRate", found->sample_rate);
    out.set("substreams", found->num_substreams);
    out.set("channels", channel_counts(found->channels));
    out.set("samplesPerAccessUnit", found->samples_per_access_unit);
    out.set("accessUnits", static_cast<double>(found->access_units));
    out.set("variableRate", found->major_sync.is_vbr);
    out.set("peakDataRateField", found->major_sync.peak_data_rate);
    out.set("hasObjectSubstream", found->has_object_substream);
    out.set("firstUnitOffset", static_cast<double>(found->first_unit_offset));
    // An MLP stream has no channel meaning.
    out.set("channelMeaning", found->major_sync.kind == truehd::StreamKind::kMlp
                                  ? emscripten::val::null()
                                  : channel_meaning(found->major_sync.channel_meaning));
    return out;
}

// Each access unit as its offset and size in the data given, and the bytes that belonged to no
// unit; the wrapper makes the subarrays, so no unit's bytes are copied.
emscripten::val scan_units(const emscripten::val& data) {
    const std::vector<std::byte> bytes = bytes_from_js(data);
    truehd::ElementaryReader reader(bytes);
    auto units = emscripten::val::array();
    unsigned count = 0;
    while (const auto unit = reader.next()) {
        auto entry = emscripten::val::object();
        entry.set("offset", static_cast<double>(unit->data() - bytes.data()));
        entry.set("size", static_cast<double>(unit->size()));
        units.set(count++, entry);
    }
    if (count == 0) {
        return failure(truehd::Error{.kind = truehd::ErrorKind::kBadSync, .detail = {}});
    }
    auto out = emscripten::val::object();
    out.set("units", units);
    out.set("skippedBytes", static_cast<double>(reader.skipped_bytes()));
    return out;
}

// --- iclforge::truehd::ScannedStream ------------------------------------------

class TruehdScan {
public:
    TruehdScan(const emscripten::val& data, double restart_spacing) {
        const std::vector<std::byte> bytes = bytes_from_js(data);
        // A negative or NaN spacing is taken as 0, which scan_stream() takes as 1.
        const auto spacing = restart_spacing >= 1.0 ? static_cast<std::uint64_t>(restart_spacing) : 0U;
        auto scanned = truehd::scan_stream(bytes, truehd::ScanOptions{.restart_spacing = spacing});
        if (scanned) {
            stream_ = std::move(*scanned);
        } else {
            error_ = static_cast<int>(scanned.error().kind);
            message_ = std::string(truehd::to_string(scanned.error().kind));
            detail_ = std::string(scanned.error().detail);
        }
    }

    // The ErrorKind's number when the scan failed, -1 when it did not.
    int errorKind() const { return error_; }
    std::string message() const { return message_; }
    std::string detail() const { return detail_; }

    emscripten::val info() const {
        auto out = emscripten::val::object();
        if (!stream_) {
            return out;
        }
        const truehd::ScannedStream& s = *stream_;
        out.set("isMlp", s.kind == truehd::StreamKind::kMlp);
        out.set("sampleRate", s.sample_rate);
        out.set("samplesPerUnit", s.samples_per_unit);
        out.set("substreams", s.num_substreams);
        out.set("channels", channel_counts(s.channels));
        out.set("variableRate", s.variable_rate);
        out.set("peakDataRateField", s.peak_data_rate);
        out.set("hasObjectSubstream", s.has_object_substream);
        out.set("units", static_cast<double>(s.units));
        out.set("unitBytes", static_cast<double>(s.unit_bytes));
        out.set("skippedBytes", static_cast<double>(s.skipped_bytes));
        out.set("leadingBytes", static_cast<double>(s.leading_bytes));
        out.set("majorSyncs", static_cast<double>(s.major_syncs));
        out.set("paddingSamples", s.padding_samples);
        out.set("samples", static_cast<double>(s.samples()));
        out.set("durationSeconds", s.duration_seconds());
        return out;
    }

    emscripten::val restarts() const {
        auto out = emscripten::val::array();
        if (stream_) {
            unsigned index = 0;
            for (const truehd::RestartPoint& point : stream_->restarts) {
                out.set(index++, restart_point(point));
            }
        }
        return out;
    }

    // The restart a decode must start at to reach `sample`; null for a sample past the end.
    emscripten::val restartForSample(double sample) const {
        if (!stream_ || !(sample >= 0.0)) {
            return emscripten::val::null();
        }
        const auto found = stream_->restart_for_sample(static_cast<std::uint64_t>(sample));
        return found ? restart_point(*found) : emscripten::val::null();
    }

    double sampleAtSeconds(double seconds) const {
        return stream_ ? static_cast<double>(stream_->sample_at_seconds(seconds)) : 0.0;
    }

private:
    std::optional<truehd::ScannedStream> stream_;
    int error_ = -1;
    std::string message_;
    std::string detail_;
};

// --- iclforge::truehd::Decoder -------------------------------------------------

class TruehdDecoder {
public:
    // `presentation` is iclforge::truehd::Presentation's own number (0 best, 1 2ch, 2 6ch, 3 8ch,
    // 4 all); a number outside them is the default, as the C API's config init does.
    TruehdDecoder(int presentation, bool lenient)
        : decoder_(truehd::DecoderConfig{
              .presentation = presentation >= 0 && presentation <= 4
                                  ? static_cast<truehd::Presentation>(presentation)
                                  : truehd::Presentation::kBest,
              .strictness = lenient ? truehd::Strictness::kLenient : truehd::Strictness::kStrict}) {}

    // One whole access unit. Null for a unit that gave no samples (no restart header has come yet);
    // `{ error, message, detail }` for one that failed; otherwise the decoded unit.
    emscripten::val decode(const emscripten::val& access_unit) {
        const std::vector<std::byte> bytes = bytes_from_js(access_unit);
        const auto result = decoder_.decode(bytes);
        if (!result) {
            return failure(result.error());
        }
        if (!result->has_value()) {
            return emscripten::val::null();
        }
        const truehd::DecodedAccessUnit& unit = **result;
        auto out = emscripten::val::object();
        out.set("sampleRate", unit.sample_rate);
        out.set("channels", unit.channels);
        out.set("samples", unit.samples);
        out.set("substream", unit.substream);
        out.set("restarted", unit.restarted);
        out.set("paddingSamples", unit.padding_samples);
        out.set("pcm", int32_array(unit.pcm));
        out.set("extraData", uint8_array(unit.extra_data));
        out.set("objectMetadata", object_metadata(unit.extra_data));
        auto layout = emscripten::val::array();
        unsigned index = 0;
        for (const truehd::Channel channel : unit.layout) {
            layout.set(index++, std::string(truehd::channel_name(channel)));
        }
        out.set("layout", layout);
        return out;
    }

    void lostData() { decoder_.lost_data(); }

    void reset() { decoder_.reset(); }

    emscripten::val counters() const {
        const truehd::DecoderCounters& c = decoder_.counters();
        auto out = emscripten::val::object();
        out.set("units", static_cast<double>(c.units));
        out.set("unitsDecoded", static_cast<double>(c.units_decoded));
        out.set("unitsWaiting", static_cast<double>(c.units_waiting));
        out.set("restarts", static_cast<double>(c.restarts));
        out.set("losslessChecksOk", static_cast<double>(c.lossless_checks_ok));
        out.set("losslessCheckFailures", static_cast<double>(c.lossless_check_failures));
        out.set("checkFailures", static_cast<double>(c.check_failures));
        out.set("matrixHeaders", static_cast<double>(c.matrix_headers));
        out.set("lsbBypassMatrices", static_cast<double>(c.lsb_bypass_matrices));
        return out;
    }

private:
    truehd::Decoder decoder_;
};

// --- iclforge::truehd::Encoder -------------------------------------------------

// The options as given: a field left out keeps the C++ struct's default, so the defaults live in
// one place, encoder.hpp.
truehd::EncoderConfig encoder_config(const emscripten::val& js) {
    truehd::EncoderConfig config;
    read(js, "sampleRate", config.sample_rate);
    read(js, "channels", config.channels);
    read(js, "bits", config.bits);
    read(js, "channelAssignment", config.channel_assignment);
    read(js, "restartIntervalUnits", config.restart_interval_units);
    read(js, "peakDataRateBps", config.peak_data_rate_bps);
    read(js, "allowRateViolations", config.allow_rate_violations);
    bool downmix = false;
    read(js, "downmix", downmix);
    config.downmix = downmix ? truehd::DownmixMode::kStandard : truehd::DownmixMode::kNone;
    if (const auto gains = member(js, "downmixGains")) {
        read(*gains, "centre", config.downmix_gains.centre);
        read(*gains, "surround", config.downmix_gains.surround);
        read(*gains, "lfe", config.downmix_gains.lfe);
        read(*gains, "rearToSurround", config.downmix_gains.rear_to_surround);
    }
    read(js, "stereoMode", config.stereo_mode);
    read(js, "maxFirOrder", config.max_fir_order);
    read(js, "matrixSearch", config.matrix_search);
    read(js, "verify", config.verify);
    bool mlp = false;
    read(js, "isMlp", mlp);
    config.kind = mlp ? truehd::StreamKind::kMlp : truehd::StreamKind::kTrueHd;
    read(js, "targetBitrateBps", config.rate_control.target_bitrate_bps);
    read(js, "majorSyncIntervalUnits", config.major_sync_interval_units);
    return config;
}

// The object layer of `js.atmos`, or nothing when there is none.
std::optional<atmos::AtmosOptions> atmos_options(const emscripten::val& js) {
    const auto given = member(js, "atmos");
    if (!given) {
        return std::nullopt;
    }
    atmos::AtmosOptions options;
    read(*given, "channels", options.channels);
    read(*given, "lfe", options.lfe);
    bool bed_matrices = false;
    read(*given, "bedMatrices", bed_matrices);
    options.layout = bed_matrices ? truehd::ObjectLayout::kBedMatrices
                                  : truehd::ObjectLayout::kIndependent;
    read(*given, "dialogueNorm", options.dialogue_norm);
    read(*given, "mixLevel", options.mix_level);
    read(*given, "emitObjectMetadata", options.emit_object_metadata);
    read(*given, "maxShapeBits", options.max_shape_bits);
    return options;
}

emscripten::val access_units(const std::vector<truehd::EncodedAccessUnit>& units) {
    auto out = emscripten::val::array();
    unsigned index = 0;
    for (const truehd::EncodedAccessUnit& unit : units) {
        auto entry = emscripten::val::object();
        entry.set("data", uint8_array(unit.bytes));
        entry.set("samples", unit.samples);
        entry.set("paddingSamples", unit.padding_samples);
        entry.set("hasMajorSync", unit.has_major_sync);
        out.set(index++, entry);
    }
    return out;
}

class TruehdEncoder {
   public:
    explicit TruehdEncoder(const emscripten::val& options) {
        truehd::EncoderConfig config = encoder_config(options);
        if (const auto meaning = member(options, "channelMeaning")) {
            const std::string_view problem =
                truehd::apply_edit(channel_meaning_edit(*meaning), config.channel_meaning);
            if (!problem.empty()) {
                refuse({.kind = truehd::EncodeErrorKind::kInvalidConfig, .detail = problem});
                return;
            }
        }
        auto made = atmos::StreamEncoder::create(config, atmos_options(options));
        if (made) {
            encoder_.emplace(std::move(*made));
        } else {
            refuse(made.error());
        }
    }

    // The EncodeErrorKind's number when the configuration was refused, -1 when it was not.
    int errorKind() const { return error_; }
    std::string message() const { return message_; }
    std::string detail() const { return detail_; }

    // Interleaved samples as an Int32Array, of any whole number of frames. The access units they
    // complete, in order, or `{ error, message, detail }`.
    emscripten::val encode(const emscripten::val& pcm) {
        if (!encoder_) {
            return refused();
        }
        const auto length = pcm["length"].as<std::size_t>();
        std::vector<std::int32_t> samples(length);
        if (length != 0) {
            const emscripten::val view(emscripten::typed_memory_view(length, samples.data()));
            view.call<void>("set", pcm);
        }
        const auto units = encoder_->encode(samples);
        return units ? access_units(*units) : failure(units.error());
    }

    // The objects from the next sample that encode() takes, one placement for each dynamic object.
    // Null, or `{ error, message, detail }` with the objects left where they were.
    emscripten::val placeObjects(const emscripten::val& placements) {
        if (!encoder_) {
            return refused();
        }
        if (encoder_->dynamic_objects() == 0) {
            return bad_input("this encoder writes no object metadata");
        }
        const auto count = placements["length"].as<std::size_t>();
        if (count != encoder_->dynamic_objects()) {
            return bad_input("one placement is needed for each dynamic object");
        }
        std::vector<oba::ObjectPlacement> objects;
        objects.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto object = placement(placements[i]);
            if (!object) {
                return bad_input("the zone of a placement must be 0 to 5");
            }
            objects.push_back(*object);
        }
        if (!encoder_->place(objects)) {
            return bad_input("a placement must be finite, with a gain of 0 or more");
        }
        return emscripten::val::null();
    }

    // Ends the stream: the last units, the final one filled up with padding.
    emscripten::val flush() {
        if (!encoder_) {
            return refused();
        }
        const auto units = encoder_->flush();
        return units ? access_units(*units) : failure(units.error());
    }

    emscripten::val stats() const {
        auto out = emscripten::val::object();
        if (!encoder_) {
            return out;
        }
        const truehd::EncoderStats& s = encoder_->encoder().stats();
        out.set("accessUnits", static_cast<double>(s.access_units));
        out.set("restartIntervals", static_cast<double>(s.restart_intervals));
        out.set("inputSamples", static_cast<double>(s.input_samples));
        out.set("bytes", static_cast<double>(s.bytes));
        out.set("rateViolations", static_cast<double>(s.rate_violations));
        out.set("maxUnitBytes", s.max_unit_bytes);
        out.set("maxUnitRateBps", static_cast<double>(s.max_unit_rate_bps));
        out.set("matricesUsed", static_cast<double>(s.matrices_used));
        out.set("downmixReducedIntervals", static_cast<double>(s.downmix_reduced_intervals));
        out.set("verifiedUnits", static_cast<double>(s.verified_units));
        out.set("objectMixReducedIntervals", static_cast<double>(s.object_mix_reduced_intervals));
        out.set("minHeadroomUs", static_cast<double>(s.min_headroom_us));
        out.set("shapedIntervals", static_cast<double>(s.shaped_intervals));
        out.set("maxShapeBits", s.max_shape_bits);
        return out;
    }

    int samplesPerAccessUnit() const { return encoder_ ? encoder_->encoder().samples_per_access_unit() : 0; }
    int substreams() const { return encoder_ ? encoder_->encoder().substreams() : 0; }
    int inputChannels() const { return encoder_ ? encoder_->input_channels() : 0; }
    int dynamicObjects() const {
        return encoder_ ? static_cast<int>(encoder_->dynamic_objects()) : 0;
    }

   private:
    void refuse(const truehd::EncodeError& error) {
        error_ = static_cast<int>(error.kind);
        message_ = std::string(truehd::to_string(error.kind));
        detail_ = std::string(error.detail);
    }

    static emscripten::val bad_input(std::string_view detail) {
        return failure(
            truehd::EncodeError{.kind = truehd::EncodeErrorKind::kBadInput, .detail = detail});
    }

    // What a call on an encoder whose configuration was refused returns: the refusal.
    emscripten::val refused() const {
        auto out = emscripten::val::object();
        out.set("error", error_);
        out.set("message", message_);
        out.set("detail", detail_);
        return out;
    }

    std::optional<atmos::StreamEncoder> encoder_;
    int error_ = -1;
    std::string message_;
    std::string detail_;
};

unsigned default_channel_assignment(int channels) {
    return truehd::default_channel_assignment(channels);
}

}  // namespace

EMSCRIPTEN_BINDINGS(iclforge_wasm_truehd) {
    emscripten::function("probe", &probe);
    emscripten::function("scanUnits", &scan_units);
    emscripten::function("defaultChannelAssignment", &default_channel_assignment);
    emscripten::function("editChannelMeaning", &edit_channel_meaning);

    emscripten::class_<TruehdScan>("TruehdScan")
        .constructor<emscripten::val, double>()
        .function("errorKind", &TruehdScan::errorKind)
        .function("message", &TruehdScan::message)
        .function("detail", &TruehdScan::detail)
        .function("info", &TruehdScan::info)
        .function("restarts", &TruehdScan::restarts)
        .function("restartForSample", &TruehdScan::restartForSample)
        .function("sampleAtSeconds", &TruehdScan::sampleAtSeconds);

    emscripten::class_<TruehdDecoder>("TruehdDecoder")
        .constructor<int, bool>()
        .function("decode", &TruehdDecoder::decode)
        .function("lostData", &TruehdDecoder::lostData)
        .function("reset", &TruehdDecoder::reset)
        .function("counters", &TruehdDecoder::counters);

    emscripten::class_<TruehdEncoder>("TruehdEncoder")
        .constructor<emscripten::val>()
        .function("errorKind", &TruehdEncoder::errorKind)
        .function("message", &TruehdEncoder::message)
        .function("detail", &TruehdEncoder::detail)
        .function("encode", &TruehdEncoder::encode)
        .function("flush", &TruehdEncoder::flush)
        .function("stats", &TruehdEncoder::stats)
        .function("samplesPerAccessUnit", &TruehdEncoder::samplesPerAccessUnit)
        .function("substreams", &TruehdEncoder::substreams)
        .function("placeObjects", &TruehdEncoder::placeObjects)
        .function("inputChannels", &TruehdEncoder::inputChannels)
        .function("dynamicObjects", &TruehdEncoder::dynamicObjects);
}
