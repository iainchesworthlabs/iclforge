#include "ac4_encode_settings.hpp"
#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge/ac4/io/carriage.hpp"
#include "iclforge/base/number_parse.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fmt/format.h>
#include <fmt/ranges.h>
#include <limits>
#include <utility>

#include "ac4_encode_core.hpp"

namespace forge_gui {

namespace {

// Part 1 Tables 149 and 149a in dB, in the order of kAc4CentreLevels and
// kAc4SurroundLevels; "off" is -infinity, as forge reads it.
constexpr double kOff = -std::numeric_limits<double>::infinity();
constexpr std::array<double, 8> kCentreDb{3.0, 1.5, 0.0, -1.5, -3.0, -4.5, -6.0, kOff};
constexpr std::array<double, 6> kSurroundDb{0.0, -1.5, -3.0, -4.5, -6.0, kOff};

constexpr std::array<iclforge::ac4::RateMode, 3> kRateModes{iclforge::ac4::RateMode::kConstant,
                                                            iclforge::ac4::RateMode::kAverage,
                                                            iclforge::ac4::RateMode::kVariable};
constexpr std::array<iclforge::ac4::CodecMode, 6> kCodecModes{
    iclforge::ac4::CodecMode::kAuto,      iclforge::ac4::CodecMode::kSimple,
    iclforge::ac4::CodecMode::kAspx,      iclforge::ac4::CodecMode::kAspxAcpl1,
    iclforge::ac4::CodecMode::kAspxAcpl2, iclforge::ac4::CodecMode::kAspxAcpl3};
constexpr std::array<iclforge::ac4::LoudnessPractice, 7> kPractices{
    iclforge::ac4::LoudnessPractice::kEbuR128,
    iclforge::ac4::LoudnessPractice::kAtscA85,
    iclforge::ac4::LoudnessPractice::kAribTrB32,
    iclforge::ac4::LoudnessPractice::kFreeTvOp59,
    iclforge::ac4::LoudnessPractice::kManual,
    iclforge::ac4::LoudnessPractice::kConsumerLeveller,
    iclforge::ac4::LoudnessPractice::kNotIndicated};
constexpr std::array<iclforge::ac4::DrcProfile, 5> kProfiles{
    iclforge::ac4::DrcProfile::kFilmStandard, iclforge::ac4::DrcProfile::kFilmLight,
    iclforge::ac4::DrcProfile::kMusicStandard, iclforge::ac4::DrcProfile::kMusicLight,
    iclforge::ac4::DrcProfile::kSpeech};
constexpr std::array<iclforge::ac4::PreferredDownmix, 4> kPreferred{
    iclforge::ac4::PreferredDownmix::kLoRo, iclforge::ac4::PreferredDownmix::kLtRt,
    iclforge::ac4::PreferredDownmix::kLtRtProLogicII,
    iclforge::ac4::PreferredDownmix::kNotIndicated};

constexpr std::array<iclforge::ac4::DialogueMethod, 3> kDialogueMethods{
    iclforge::ac4::DialogueMethod::kChannelIndependent, iclforge::ac4::DialogueMethod::kMid,
    iclforge::ac4::DialogueMethod::kCrossChannel};

constexpr std::array<iclforge::ac4::AdditionalPair, 3> kSevenX{
    iclforge::ac4::AdditionalPair::kBack, iclforge::ac4::AdditionalPair::kWide,
    iclforge::ac4::AdditionalPair::kTopFront};
constexpr std::array<iclforge::ac4::HeightDownmix, 3> kHeights{
    iclforge::ac4::HeightDownmix::kFront, iclforge::ac4::HeightDownmix::kSurround,
    iclforge::ac4::HeightDownmix::kFrontAndSurround};
constexpr std::array<double, 8> kHeightDb{0.0, -1.5, -3.0, -4.5, -6.0, -9.0, -12.0, kOff};
constexpr std::array<iclforge::ac4::ContentClassifier, 8> kContents{
    iclforge::ac4::ContentClassifier::kCompleteMain,
    iclforge::ac4::ContentClassifier::kMusicAndEffects,
    iclforge::ac4::ContentClassifier::kVisuallyImpaired,
    iclforge::ac4::ContentClassifier::kHearingImpaired,
    iclforge::ac4::ContentClassifier::kDialogue,
    iclforge::ac4::ContentClassifier::kCommentary,
    iclforge::ac4::ContentClassifier::kEmergency,
    iclforge::ac4::ContentClassifier::kVoiceOver};
constexpr std::array<std::optional<int>, 5> kPresentationConfigs{std::nullopt, 0, 2, 3, 5};

// The experimental= name a source's layout needs, empty where it needs none.
[[nodiscard]] std::string_view layout_tool(const Ac4EncodeSettings& s, std::size_t channels);

// The index `at` of a table of `size` entries, or the first where it is past
// the end.
[[nodiscard]] std::size_t within(std::size_t at, std::size_t size) {
    return at < size ? at : 0;
}

[[nodiscard]] std::string dialogue_channels(const Ac4EncodeSettings& s) {
    std::string out;
    const auto add = [&out](bool on, std::string_view name) {
        if (on) {
            out += out.empty() ? "" : ",";
            out += name;
        }
    };
    add(s.dialogue_left, "l");
    add(s.dialogue_right, "r");
    add(s.dialogue_centre, "c");
    return out;
}

std::string_view layout_tool(const Ac4EncodeSettings& s, std::size_t channels) {
    switch (channels) {
        case 3:
            return "three-zero";
        case 7:
        case 8:
            return kAc4SevenX[within(s.seven_x, kAc4SevenX.size())].token;
        case 11:
        case 12:
            return "back-pair";
        case 13:
        case 14:
            return "nine-x-4";
        case 24:
            return "twenty-two-two";
        default:
            return {};
    }
}

// Whether the settings say something of a source that only a substream carries.
[[nodiscard]] bool names_substream(const Ac4SubstreamSettings& s) {
    return s.content.has_value() || !s.language.empty() || s.bitrate_kbps > 0 || !s.emdf.empty();
}

[[nodiscard]] Ac4SubstreamSettings substream_of(const Ac4EncodeSettings& s, std::size_t source) {
    return source < s.substreams.size() ? s.substreams[source] : Ac4SubstreamSettings{};
}

[[nodiscard]] std::string joined_numbers(const std::vector<int>& numbers) {
    return fmt::format("{}", fmt::join(numbers, ","));
}

}  // namespace

bool ac4_downmix_named(const Ac4EncodeSettings& settings) {
    return settings.centre_level.has_value() || settings.surround_level.has_value() ||
           settings.preferred_downmix.has_value() || settings.height_downmix.has_value() ||
           settings.height_gain.has_value();
}

bool ac4_dialogue_named(const Ac4EncodeSettings& settings) {
    return settings.dialogue_left || settings.dialogue_right || settings.dialogue_centre ||
           !settings.dialogue_stem.empty();
}

std::optional<std::string> ac4_take_refusal(const Ac4EncodeSettings& s) {
    if (s.measure_dialnorm) {
        return "a measured dialnorm, which needs the whole programme before its first frame";
    }
    if (s.loudness) {
        return "loudness information, which is measured from the whole programme";
    }
    if (!ac4_object_dialnorm(s)) {
        return "a dialnorm that is not a whole number of dB from 1 to 31";
    }
    const Ac4EncodeSettings defaults;
    if (s.frame_rate != defaults.frame_rate) {
        return "a frame rate other than the native one";
    }
    if (s.rate_mode != defaults.rate_mode) {
        return "a rate mode other than constant";
    }
    if (s.codec_mode != defaults.codec_mode) {
        return "a chosen codec mode";
    }
    if (ac4_downmix_named(s)) {
        return "stereo downmix levels";
    }
    if (ac4_dialogue_named(s)) {
        return "dialogue enhancement";
    }
    if (s.iframe_interval != defaults.iframe_interval) {
        return "an I-frame interval";
    }
    if (!s.crc) {
        return "frames without a CRC";
    }
    return std::nullopt;
}

iclforge::ac3::plan::Metadata ac4_take_metadata(const Ac4EncodeSettings& s) {
    // kAc4DrcProfiles' order.
    constexpr std::array<iclforge::ac3::meta::ProfileId, kAc4DrcProfiles.size()> kTakeProfiles{
        iclforge::ac3::meta::ProfileId::kFilmStandard, iclforge::ac3::meta::ProfileId::kFilmLight,
        iclforge::ac3::meta::ProfileId::kMusicStandard, iclforge::ac3::meta::ProfileId::kMusicLight,
        iclforge::ac3::meta::ProfileId::kSpeech};
    iclforge::ac3::plan::Metadata meta;
    meta.dialnorm = ac4_object_dialnorm(s).value_or(31);
    if (s.drc) {
        meta.drc =
            iclforge::ac3::meta::profile(kTakeProfiles[within(*s.drc, kTakeProfiles.size())]);
    }
    return meta;
}

std::vector<std::string> ac4_take_cli_tokens(const Ac4EncodeSettings& s) {
    std::vector<std::string> out;
    if (const int dialnorm = ac4_object_dialnorm(s).value_or(31); dialnorm != 31) {
        out.push_back(fmt::format("dialnorm={}", dialnorm));
    }
    if (s.drc) {
        out.push_back(
            fmt::format("drc={}", kAc4DrcProfiles[within(*s.drc, kAc4DrcProfiles.size())].token));
    }
    return out;
}

std::optional<iclforge::ac4::LoudnessPractice> ac4_loudness_practice(
    const Ac4EncodeSettings& settings) {
    if (!settings.loudness) {
        return std::nullopt;
    }
    return kPractices[within(*settings.loudness, kPractices.size())];
}

std::vector<std::string> ac4_cli_tokens(const Ac4EncodeSettings& s, bool mp4) {
    std::vector<std::string> out;
    const auto put = [&out](std::string_view key, std::string_view value) {
        out.push_back(fmt::format("{}={}", key, value));
    };
    if (const std::size_t rate = within(s.frame_rate, kAc4FrameRates.size());
        rate != kAc4NativeFrameRate) {
        put("frame-rate", kAc4FrameRates[rate].token);
    }
    if (const std::size_t mode = within(s.rate_mode, kAc4RateModes.size()); mode != 0) {
        put("rate-mode", kAc4RateModes[mode].token);
    }
    if (const std::size_t mode = within(s.codec_mode, kAc4CodecModes.size()); mode != 0) {
        put("codec-mode", kAc4CodecModes[mode].token);
    }
    // With loudness= the dialnorm is always named: without it, ac4-encode
    // measures one, and the page would not show which it sends.
    if (s.measure_dialnorm) {
        put("dialnorm", "auto");
    } else if (s.dialnorm_db != 31.0 || s.loudness) {
        put("dialnorm", fmt::format("{:g}", s.dialnorm_db));
    }
    if (s.loudness) {
        put("loudness", kAc4LoudnessPractices[within(*s.loudness, kPractices.size())].token);
    }
    if (s.drc) {
        put("drc", kAc4DrcProfiles[within(*s.drc, kProfiles.size())].token);
    }
    if (s.centre_level) {
        put("cmixlev", kAc4CentreLevels[within(*s.centre_level, kCentreDb.size())].token);
    }
    if (s.surround_level) {
        put("surmixlev", kAc4SurroundLevels[within(*s.surround_level, kSurroundDb.size())].token);
    }
    if (s.preferred_downmix) {
        put("dmixmod",
            kAc4PreferredDownmixes[within(*s.preferred_downmix, kPreferred.size())].token);
    }
    if (s.height_downmix) {
        put("height-downmix",
            kAc4HeightDownmixes[within(*s.height_downmix, kHeights.size())].token);
    }
    if (s.height_gain) {
        put("height-gain", kAc4HeightGains[within(*s.height_gain, kHeightDb.size())].token);
    }
    if (ac4_dialogue_named(s)) {
        if (const std::string marked = dialogue_channels(s); !marked.empty()) {
            put("dialogue-channels", marked);
        }
        if (!s.dialogue_stem.empty()) {
            put("dialogue-stem", s.dialogue_stem);
        }
        if (const std::size_t method = within(s.dialogue_method, kAc4DialogueMethods.size());
            method != 0) {
            put("dialogue-method", kAc4DialogueMethods[method].token);
        }
        if (const int gain =
                kAc4DialogueMaxGains[within(s.dialogue_max_gain, kAc4DialogueMaxGains.size())];
            gain != 9) {
            put("dialogue-max-gain", fmt::format("{}", gain));
        }
    }
    if (s.iframe_interval != 24) {
        put("iframe-interval", fmt::format("{}", s.iframe_interval));
    }
    if (!s.crc && !mp4) {
        put("crc", "off");
    }
    return out;
}

std::vector<std::string> ac4_source_tokens(const Ac4EncodeSettings& s,
                                           std::span<const Ac4SourceShape> sources,
                                           bool with_files) {
    std::vector<std::string> out;
    if (s.experimental_layouts) {
        std::vector<std::string_view> tools;
        for (const Ac4SourceShape& source : sources) {
            const std::string_view tool = layout_tool(s, source.channels);
            if (!tool.empty() && std::ranges::find(tools, tool) == tools.end()) {
                tools.push_back(tool);
            }
        }
        if (!tools.empty()) {
            out.push_back(fmt::format("experimental={}", fmt::join(tools, ",")));
        }
    }
    for (std::size_t n = 0; n < sources.size(); ++n) {
        const Ac4SubstreamSettings substream = substream_of(s, n);
        if (n > 0 && with_files) {
            out.push_back(fmt::format("substream{}={}", n + 1, sources[n].name));
        }
        if (substream.content) {
            out.push_back(
                fmt::format("substream{}-content={}", n + 1,
                            kAc4Contents[within(*substream.content, kContents.size())].token));
        }
        if (!substream.language.empty()) {
            out.push_back(fmt::format("substream{}-language={}", n + 1, substream.language));
        }
        if (substream.bitrate_kbps > 0) {
            out.push_back(fmt::format("substream{}-bitrate={}", n + 1, substream.bitrate_kbps));
        }
        for (const iclforge::ac4::EmdfPayload& payload : substream.emdf) {
            out.push_back(
                fmt::format("substream{}-emdf={}", n + 1, ac4_emdf_text(std::span{&payload, 1})));
        }
    }
    for (std::size_t n = 0; n < s.presentations.size(); ++n) {
        const Ac4PresentationSettings& p = s.presentations[n];
        out.push_back(fmt::format("presentation{}={}", n + 1, joined_numbers(p.substreams)));
        if (const std::size_t config = within(p.config, kPresentationConfigs.size()); config != 0) {
            out.push_back(fmt::format("presentation{}-config={}", n + 1,
                                      kAc4PresentationConfigs[config].token));
        }
        if (!p.name.empty()) {
            out.push_back(fmt::format("presentation{}-name={}", n + 1, p.name));
        }
        if (p.dialnorm_db) {
            out.push_back(fmt::format("presentation{}-dialnorm={:g}", n + 1, *p.dialnorm_db));
        }
        if (!p.gains_db.empty()) {
            out.push_back(
                fmt::format("presentation{}-gains={}", n + 1, ac4_gains_text(p.gains_db)));
        }
        const auto main = [&out, n](std::string_view key, const std::optional<double>& db) {
            if (db) {
                out.push_back(fmt::format("presentation{}-{}={}", n + 1, key, ac4_gain_text(*db)));
            }
        };
        main("main-gain", p.main_db);
        main("main-centre-gain", p.main_centre_db);
        main("main-front-gain", p.main_front_db);
        for (const iclforge::ac4::EmdfPayload& payload : p.emdf) {
            out.push_back(fmt::format("presentation{}-emdf={}", n + 1,
                                      ac4_emdf_text(std::span{&payload, 1})));
        }
    }
    return out;
}

namespace {

// The position of `value` among `choices`' tokens. The token is what forge's parser compares the
// value with, so it is compared here the same way and a project's value is accepted exactly where
// the command line would accept it.
template <std::size_t N>
std::optional<std::size_t> choice_of(const std::array<Ac4Choice, N>& choices,
                                     std::string_view value) {
    for (std::size_t i = 0; i < N; ++i) {
        if (choices[i].token == value) {
            return i;
        }
    }
    return std::nullopt;
}

// A decimal number, read without the process's locale (strtod would read "0.5" as 0 under one that
// writes a comma, which Qt sets from the user's) by iclforge::base::parse_double, which is
// std::from_chars' reader on every toolchain, the NDK's and the macOS wheel's included. It is text a
// person typed into an option, so the syntax is theirs: a leading '+' and leading space are fine.
std::optional<double> number_of(std::string_view text) {
    const auto parsed = iclforge::base::parse_double(text, iclforge::base::kUserNumber);
    if (!parsed || !std::isfinite(parsed->value)) {
        return std::nullopt;
    }
    return parsed->value;
}

std::optional<int> whole_of(std::string_view text) {
    int value = 0;
    const char* const end = text.data() + text.size();
    const auto [at, error] = std::from_chars(text.data(), end, value);
    if (text.empty() || error != std::errc{} || at != end) {
        return std::nullopt;
    }
    return value;
}

}  // namespace

const std::vector<std::string_view>& ac4_option_keys() {
    static const std::vector<std::string_view> keys{"frame-rate",
                                                    "rate-mode",
                                                    "codec-mode",
                                                    "dialnorm",
                                                    "loudness",
                                                    "drc",
                                                    "cmixlev",
                                                    "surmixlev",
                                                    "dmixmod",
                                                    "dialogue-channels",
                                                    "dialogue-stem",
                                                    "dialogue-method",
                                                    "dialogue-max-gain",
                                                    "iframe-interval",
                                                    "crc",
                                                    "height-downmix",
                                                    "height-gain",
                                                    "experimental",
                                                    "substream1-content",
                                                    "substream1-language",
                                                    "substream1-bitrate",
                                                    "substream1-emdf",
                                                    "presentation1",
                                                    "presentation1-config",
                                                    "presentation1-name",
                                                    "presentation1-dialnorm",
                                                    "presentation1-gains",
                                                    "presentation1-main-gain",
                                                    "presentation1-main-centre-gain",
                                                    "presentation1-main-front-gain",
                                                    "presentation1-emdf",
                                                    "coding"};
    return keys;
}

namespace {

// "substream2-content" as 2 and "content", and "presentation1" as 1 and nothing: a key of the
// `prefix` family, numbered from 1 to `most` as forge's parser counts them.
std::optional<std::pair<std::size_t, std::string_view>> numbered_key(std::string_view key,
                                                                     std::string_view prefix,
                                                                     std::size_t most) {
    if (!key.starts_with(prefix)) {
        return std::nullopt;
    }
    const std::string_view rest = key.substr(prefix.size());
    const std::size_t dash = rest.find('-');
    const std::string_view digits = rest.substr(0, dash);
    const auto n = whole_of(digits);
    if (!n || *n < 1 || static_cast<std::size_t>(*n) > most || digits.front() == '0') {
        return std::nullopt;
    }
    return std::pair{static_cast<std::size_t>(*n),
                     dash == std::string_view::npos ? std::string_view{} : rest.substr(dash + 1)};
}

// Part 1 clause 4.3.12.2.1: 0 to 31.75 dB below full scale in steps of 0.25.
std::optional<double> dialnorm_of(std::string_view value) {
    const auto db = number_of(value);
    if (!db || !(*db >= 0.0 && *db <= 31.75) ||
        std::fabs(*db * 4.0 - std::round(*db * 4.0)) > 1e-9) {
        return std::nullopt;
    }
    return db;
}

Ac4OptionResult apply_substream_option(Ac4EncodeSettings& s, std::size_t n, std::string_view suffix,
                                       std::string_view value) {
    Ac4SubstreamSettings substream = substream_of(s, n - 1);
    if (suffix == "content") {
        substream.content = choice_of(kAc4Contents, value);
        if (!substream.content) {
            return Ac4OptionResult::kBadValue;
        }
    } else if (suffix == "language") {
        if (!ac4_language_tag(value)) {
            return Ac4OptionResult::kBadValue;
        }
        substream.language = std::string{value};
    } else if (suffix == "bitrate") {
        const auto kbps = whole_of(value);
        if (!kbps || *kbps < 1 || *kbps > 3000) {
            return Ac4OptionResult::kBadValue;
        }
        substream.bitrate_kbps = *kbps;
    } else if (suffix == "emdf") {
        // One payload a token, as the command line gives them.
        const auto payload = iclforge::apps::parse_ac4_emdf_payload(value);
        if (!payload) {
            return Ac4OptionResult::kBadValue;
        }
        substream.emdf.push_back(*payload);
    } else {
        // The path (substreamN=) is the source's own, and the rest is the command line's.
        return Ac4OptionResult::kNotHeld;
    }
    if (s.substreams.size() < n) {
        s.substreams.resize(n);
    }
    s.substreams[n - 1] = std::move(substream);
    return Ac4OptionResult::kApplied;
}

Ac4OptionResult apply_presentation_option(Ac4EncodeSettings& s, std::size_t n,
                                          std::string_view suffix, std::string_view value) {
    Ac4PresentationSettings p =
        n <= s.presentations.size() ? s.presentations[n - 1] : Ac4PresentationSettings{};
    if (suffix.empty()) {
        const auto numbers = ac4_substream_list(value);
        if (!numbers) {
            return Ac4OptionResult::kBadValue;
        }
        p.substreams = *numbers;
    } else if (suffix == "config") {
        const auto config = choice_of(kAc4PresentationConfigs, value);
        if (!config || *config == 0) {
            // 1, 4 and 6 are the command's, and the page has no control for them.
            const bool commands = value == "1" || value == "4" || value == "6";
            return commands ? Ac4OptionResult::kNotHeld : Ac4OptionResult::kBadValue;
        }
        p.config = *config;
    } else if (suffix == "name") {
        if (value.empty()) {
            return Ac4OptionResult::kBadValue;
        }
        p.name = std::string{value};
    } else if (suffix == "dialnorm") {
        p.dialnorm_db = dialnorm_of(value);
        if (!p.dialnorm_db) {
            return Ac4OptionResult::kBadValue;
        }
    } else if (suffix == "gains") {
        const auto gains = ac4_cut_gains(value);
        if (!gains) {
            return Ac4OptionResult::kBadValue;
        }
        p.gains_db = *gains;
    } else if (suffix == "main-gain" || suffix == "main-centre-gain" ||
               suffix == "main-front-gain") {
        const auto db = ac4_cut_gain(value);
        if (!db) {
            return Ac4OptionResult::kBadValue;
        }
        (suffix == "main-gain"          ? p.main_db
         : suffix == "main-centre-gain" ? p.main_centre_db
                                        : p.main_front_db) = db;
    } else if (suffix == "emdf") {
        const auto payload = iclforge::apps::parse_ac4_emdf_payload(value);
        if (!payload) {
            return Ac4OptionResult::kBadValue;
        }
        p.emdf.push_back(*payload);
    } else {
        return Ac4OptionResult::kNotHeld;
    }
    if (s.presentations.size() < n) {
        s.presentations.resize(n);
    }
    s.presentations[n - 1] = std::move(p);
    return Ac4OptionResult::kApplied;
}

// experimental='s list: the layouts, which are the page's, and the tools, which are not.
Ac4OptionResult apply_experimental(Ac4EncodeSettings& s, std::string_view value) {
    constexpr std::array<std::string_view, 4> kLayoutTools{"three-zero", "back-pair", "nine-x-4",
                                                           "twenty-two-two"};
    constexpr std::array<std::string_view, 10> kOtherTools{
        "aspx-balance", "aspx-varvar", "aspx-interleave", "coding-configs", "acpl",
        "ajcc",         "objects",     "noise-fill",      "hfr-2",          "hfr-4"};
    Ac4OptionResult result = Ac4OptionResult::kApplied;
    std::optional<std::size_t> seven_x;
    std::string_view rest = value;
    while (!rest.empty()) {
        const std::size_t comma = rest.find(',');
        const std::string_view tool = rest.substr(0, comma);
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        if (const auto pair = choice_of(kAc4SevenX, tool)) {
            seven_x = pair;
        } else if (std::ranges::find(kLayoutTools, tool) == kLayoutTools.end()) {
            const bool commands = std::ranges::find(kOtherTools, tool) != kOtherTools.end() ||
                                  tool.starts_with("drc-gains-");
            result = commands && result != Ac4OptionResult::kBadValue ? Ac4OptionResult::kNotHeld
                                                                      : Ac4OptionResult::kBadValue;
        }
    }
    if (value.empty() || result != Ac4OptionResult::kApplied) {
        return value.empty() ? Ac4OptionResult::kBadValue : result;
    }
    s.experimental_layouts = true;
    s.seven_x = seven_x.value_or(s.seven_x);
    return Ac4OptionResult::kApplied;
}

}  // namespace

bool ac4_language_tag(std::string_view text) {
    return !text.empty() && text.size() <= 63 && std::ranges::all_of(text, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '-';
    });
}

std::optional<std::vector<iclforge::ac4::EmdfPayload>> ac4_emdf_list(std::string_view text) {
    std::vector<iclforge::ac4::EmdfPayload> out;
    while (true) {
        const std::size_t start = text.find_first_not_of(" ,");
        if (start == std::string_view::npos) {
            return out;
        }
        text.remove_prefix(start);
        const std::string_view item = text.substr(0, text.find_first_of(" ,"));
        const auto payload = iclforge::apps::parse_ac4_emdf_payload(item);
        if (!payload) {
            return std::nullopt;
        }
        out.push_back(*payload);
        text.remove_prefix(item.size());
    }
}

std::string ac4_emdf_text(std::span<const iclforge::ac4::EmdfPayload> payloads) {
    std::string out;
    for (const iclforge::ac4::EmdfPayload& payload : payloads) {
        out += fmt::format("{}{}:{:02x}", out.empty() ? "" : " ", payload.id,
                           fmt::join(payload.bytes, ""));
    }
    return out;
}

std::optional<double> ac4_cut_gain(std::string_view text) {
    while (text.starts_with(' ')) {
        text.remove_prefix(1);
    }
    while (text.ends_with(' ')) {
        text.remove_suffix(1);
    }
    if (text == "off") {
        return kOff;
    }
    const auto db = number_of(text);
    return db && *db <= 0.0 ? db : std::nullopt;
}

std::optional<std::vector<double>> ac4_cut_gains(std::string_view text) {
    std::vector<double> out;
    while (true) {
        const std::size_t comma = text.find(',');
        const auto db = ac4_cut_gain(text.substr(0, comma));
        if (!db) {
            return std::nullopt;
        }
        out.push_back(*db);
        if (comma == std::string_view::npos) {
            return out;
        }
        text.remove_prefix(comma + 1);
    }
}

std::string ac4_gain_text(double db) {
    return std::isinf(db) ? std::string{"off"} : fmt::format("{:g}", db);
}

std::string ac4_gains_text(std::span<const double> gains_db) {
    std::string out;
    for (const double db : gains_db) {
        out += (out.empty() ? "" : ",") + ac4_gain_text(db);
    }
    return out;
}

std::optional<std::vector<int>> ac4_substream_list(std::string_view text) {
    std::vector<int> out;
    std::string_view rest = text;
    while (true) {
        const std::size_t comma = rest.find(',');
        std::string_view item = rest.substr(0, comma);
        while (item.starts_with(' ')) {
            item.remove_prefix(1);
        }
        while (item.ends_with(' ')) {
            item.remove_suffix(1);
        }
        const auto n = whole_of(item);
        if (!n || *n < 1 || static_cast<std::size_t>(*n) > kAc4MaxSubstreams) {
            return std::nullopt;
        }
        out.push_back(*n);
        if (comma == std::string_view::npos) {
            return out;
        }
        rest.remove_prefix(comma + 1);
    }
}

Ac4OptionResult ac4_apply_option(Ac4EncodeSettings& s, std::string_view key,
                                 std::string_view value) {
    if (const auto at = numbered_key(key, "substream", kAc4MaxSubstreams)) {
        return apply_substream_option(s, at->first, at->second, value);
    }
    if (const auto at = numbered_key(key, "presentation", kAc4MaxPresentations)) {
        return apply_presentation_option(s, at->first, at->second, value);
    }
    using Result = Ac4OptionResult;
    // The choice lists whose token is the whole answer.
    const auto choose = [&](const auto& choices, std::size_t& into) {
        if (const auto at = choice_of(choices, value)) {
            into = *at;
            return Result::kApplied;
        }
        return Result::kBadValue;
    };
    const auto choose_optional = [&](const auto& choices, std::optional<std::size_t>& into) {
        if (const auto at = choice_of(choices, value)) {
            into = *at;
            return Result::kApplied;
        }
        return Result::kBadValue;
    };

    if (key == "frame-rate") {
        return choose(kAc4FrameRates, s.frame_rate);
    }
    if (key == "rate-mode") {
        return choose(kAc4RateModes, s.rate_mode);
    }
    if (key == "codec-mode") {
        if (choice_of(kAc4CodecModes, value)) {
            return choose(kAc4CodecModes, s.codec_mode);
        }
        // Valid for the command, and without a control on the page.
        for (const std::string_view named : {"scpl", "aspx-scpl", "aspx-ajcc"}) {
            if (value == named) {
                return Result::kNotHeld;
            }
        }
        return Result::kBadValue;
    }
    if (key == "dialnorm") {
        if (value == "auto") {
            s.measure_dialnorm = true;
            return Result::kApplied;
        }
        const auto db = dialnorm_of(value);
        if (!db) {
            return Result::kBadValue;
        }
        s.dialnorm_db = *db;
        s.measure_dialnorm = false;
        return Result::kApplied;
    }
    if (key == "loudness") {
        return choose_optional(kAc4LoudnessPractices, s.loudness);
    }
    if (key == "drc") {
        if (value == "none") {
            s.drc.reset();
            return Result::kApplied;
        }
        return choose_optional(kAc4DrcProfiles, s.drc);
    }
    if (key == "cmixlev") {
        return choose_optional(kAc4CentreLevels, s.centre_level);
    }
    if (key == "surmixlev") {
        return choose_optional(kAc4SurroundLevels, s.surround_level);
    }
    if (key == "dmixmod") {
        return choose_optional(kAc4PreferredDownmixes, s.preferred_downmix);
    }
    if (key == "dialogue-channels") {
        bool left = false;
        bool right = false;
        bool centre = false;
        std::string_view rest = value;
        bool ok = !rest.empty();
        while (ok && !rest.empty()) {
            const std::size_t comma = rest.find(',');
            const std::string_view item = rest.substr(0, comma);
            if (item == "l") {
                left = true;
            } else if (item == "r") {
                right = true;
            } else if (item == "c") {
                centre = true;
            } else {
                ok = false;
            }
            rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        }
        if (!ok) {
            return Result::kBadValue;
        }
        s.dialogue_left = left;
        s.dialogue_right = right;
        s.dialogue_centre = centre;
        return Result::kApplied;
    }
    if (key == "dialogue-method") {
        return choose(kAc4DialogueMethods, s.dialogue_method);
    }
    if (key == "dialogue-stem") {
        if (value.empty()) {
            return Result::kBadValue;
        }
        s.dialogue_stem = std::string{value};
        return Result::kApplied;
    }
    if (key == "dialogue-max-gain") {
        const auto db = whole_of(value);
        for (std::size_t i = 0; db && i < kAc4DialogueMaxGains.size(); ++i) {
            if (kAc4DialogueMaxGains[i] == *db) {
                s.dialogue_max_gain = i;
                return Result::kApplied;
            }
        }
        return Result::kBadValue;
    }
    if (key == "iframe-interval") {
        const auto frames = whole_of(value);
        if (!frames || *frames < 1 || *frames > 100000) {
            return Result::kBadValue;
        }
        s.iframe_interval = *frames;
        return Result::kApplied;
    }
    if (key == "crc") {
        if (value != "on" && value != "off") {
            return Result::kBadValue;
        }
        s.crc = value == "on";
        return Result::kApplied;
    }
    if (key == "height-downmix") {
        return choose_optional(kAc4HeightDownmixes, s.height_downmix);
    }
    if (key == "height-gain") {
        return choose_optional(kAc4HeightGains, s.height_gain);
    }
    if (key == "experimental") {
        return apply_experimental(s, value);
    }
    if (key == "coding") {
        return choose(kAc4ObjectCodings, s.object_coding);
    }
    return Result::kNotHeld;
}

std::vector<iclforge::ac4::Speaker> ac4_source_speakers(const Ac4EncodeSettings& s,
                                                        std::size_t channels) {
    const bool on = s.experimental_layouts;
    return iclforge::apps::ac4_input_speakers(
        channels,
        on ? kSevenX[within(s.seven_x, kSevenX.size())] : iclforge::ac4::AdditionalPair::kNone, on,
        on, on, on);
}

std::string ac4_source_layout(const Ac4EncodeSettings& s, std::size_t channels) {
    return std::string{
        iclforge::apps::ac4_layout_name(channels, kSevenX[within(s.seven_x, kSevenX.size())])};
}

std::optional<std::string> ac4_settings_refusal(const Ac4EncodeSettings& settings,
                                                std::size_t channels, int sample_rate_hz) {
    return ac4_settings_refusal(settings, std::span{&channels, 1}, sample_rate_hz);
}

std::optional<std::string> ac4_settings_refusal(const Ac4EncodeSettings& settings,
                                                std::span<const std::size_t> channels,
                                                int sample_rate_hz) {
    if (channels.empty()) {
        return std::nullopt;
    }
    if (channels.size() > kAc4MaxSubstreams) {
        return fmt::format("a stream has at most {} substreams", kAc4MaxSubstreams);
    }
    for (std::size_t n = 0; n < channels.size(); ++n) {
        if (!ac4_source_speakers(settings, channels[n]).empty()) {
            continue;
        }
        const std::string_view tool = layout_tool(settings, channels[n]);
        return tool.empty()
                   ? fmt::format("source {} has {} channels, and AC-4 has no layout of that many",
                                 n + 1, channels[n])
                   : fmt::format(
                         "source {} has {} channels, {}, a layout no other decoder has "
                         "checked; allow experimental layouts to write it",
                         n + 1, channels[n], ac4_source_layout(settings, channels[n]));
    }
    if (sample_rate_hz == 44100 && within(settings.frame_rate, kAc4FrameRates.size()) !=
                                       kAc4NativeFrameRate) {
        return std::string{
            "at 44.1 kHz AC-4 has the native frame rate alone (Part 1 Table 83); frame-rate= "
            "names another"};
    }
    const std::size_t main = channels.front();
    if (settings.height_gain && !settings.height_downmix) {
        return std::string{"the height gain is the gain a height downmix is sent at; choose one"};
    }
    if (ac4_dialogue_named(settings) && settings.dialogue_stem.empty() &&
        kDialogueMethods[within(settings.dialogue_method, kDialogueMethods.size())] ==
            iclforge::ac4::DialogueMethod::kCrossChannel) {
        return std::string{
            "the mix that follows the stem is measured from a dialogue stem; choose one"};
    }
    if (channels.size() > 1) {
        if (settings.measure_dialnorm || settings.loudness) {
            return std::string{
                "a measured dialnorm and the loudness values describe one programme, and this "
                "stream has several substreams"};
        }
        if (settings.presentations.empty()) {
            return std::string{
                "several substreams need a presentation to play them; add one on the AC-4 page"};
        }
    } else {
        if (ac4_downmix_named(settings) && (main < 5 || main == 24)) {
            return fmt::format(
                "the downmix options describe the stereo downmix of 5.0, 5.1, 7.0, 7.1 and the "
                "immersive layouts; the source is {}",
                ac4_source_layout(settings, main));
        }
        if (settings.height_downmix && (main < 9 || main > 12)) {
            return fmt::format(
                "the height downmix describes the top channels of 5.0.4, 5.1.4, 7.0.4 and 7.1.4; "
                "the source is {}",
                ac4_source_layout(settings, main));
        }
    }
    for (std::size_t n = 0; n < settings.presentations.size(); ++n) {
        const std::vector<int>& plays = settings.presentations[n].substreams;
        if (plays.empty()) {
            return fmt::format("presentation {} plays no substream", n + 1);
        }
        for (const int s : plays) {
            if (static_cast<std::size_t>(s) > channels.size()) {
                return fmt::format("presentation {} names substream {}, which the stream lacks",
                                   n + 1, s);
            }
        }
    }
    return std::nullopt;
}

std::optional<int> ac4_object_dialnorm(const Ac4EncodeSettings& s) {
    if (s.measure_dialnorm || s.dialnorm_db < 1.0 || s.dialnorm_db > 31.0 ||
        s.dialnorm_db != std::floor(s.dialnorm_db)) {
        return std::nullopt;
    }
    return static_cast<int>(s.dialnorm_db);
}

std::vector<std::string> ac4_object_cli_tokens(const Ac4EncodeSettings& s, bool mp4) {
    std::vector<std::string> out;
    if (within(s.object_coding, kAc4ObjectCodings.size()) != 0) {
        out.push_back(fmt::format(
            "coding={}",
            kAc4ObjectCodings[within(s.object_coding, kAc4ObjectCodings.size())].token));
    }
    // atmos-encode's own default is 31, as ac4-encode's.
    if (const auto dialnorm = ac4_object_dialnorm(s); dialnorm && *dialnorm != 31) {
        out.push_back(fmt::format("dialnorm={}", *dialnorm));
    }
    if (!s.crc && !mp4) {
        out.push_back("crc=off");
    }
    return out;
}

std::optional<std::string> ac4_object_settings_refusal(const Ac4EncodeSettings& s) {
    if (s.measure_dialnorm) {
        return std::string{
            "an AC-4 object stream has no bed to measure a loudness on; set the dialnorm by hand, "
            "1 to 31"};
    }
    if (!ac4_object_dialnorm(s)) {
        return fmt::format(
            "an AC-4 object stream takes its dialnorm in whole dB, 1 to 31, as atmos-encode reads "
            "it; the setting is {:g}",
            s.dialnorm_db);
    }
    return std::nullopt;
}

iclforge::apps::Ac4ObjectsParams ac4_objects_params(const Ac4EncodeSettings& s,
                                               std::uint32_t sample_rate_hz, int bitrate_kbps) {
    iclforge::apps::Ac4ObjectsParams params;
    params.sample_rate_hz = sample_rate_hz;
    params.bitrate_kbps = bitrate_kbps;
    params.dialnorm_db = ac4_object_dialnorm(s).value_or(31);
    params.coding = within(s.object_coding, kAc4ObjectCodings.size()) == 0
                        ? iclforge::ac4::ObjectCoding::kAjoc
                        : iclforge::ac4::ObjectCoding::kDirect;
    return params;
}

iclforge::ac4::EncoderConfig ac4_encoder_config(const Ac4EncodeSettings& s, int channels,
                                                int sample_rate_hz, int bitrate_kbps) {
    iclforge::ac4::EncoderConfig config;
    config.channels = channels;
    config.sample_rate_hz = sample_rate_hz;
    config.frame_rate_index = static_cast<int>(within(s.frame_rate, kAc4FrameRates.size()));
    config.bitrate_kbps = bitrate_kbps;
    config.rate_mode = kRateModes[within(s.rate_mode, kRateModes.size())];
    config.codec_mode = kCodecModes[within(s.codec_mode, kCodecModes.size())];
    config.iframe_interval = s.iframe_interval;
    config.dialnorm_db = -s.dialnorm_db;
    if (s.drc) {
        // ac4-encode's drc=: Table 161's four modes on the profile.
        iclforge::ac4::DrcConfig drc;
        drc.profile = kProfiles[within(*s.drc, kProfiles.size())];
        for (int id = 0; id < 4; ++id) {
            drc.modes.push_back(
                iclforge::ac4::DrcModeConfig{.id = id, .gains_config = std::nullopt});
        }
        config.drc = drc;
    }
    if (ac4_downmix_named(s)) {
        iclforge::ac4::DownmixConfig downmix;
        if (s.centre_level) {
            downmix.loro_centre_db = kCentreDb[within(*s.centre_level, kCentreDb.size())];
        }
        if (s.surround_level) {
            downmix.loro_surround_db = kSurroundDb[within(*s.surround_level, kSurroundDb.size())];
        }
        if (s.preferred_downmix) {
            downmix.preferred = kPreferred[within(*s.preferred_downmix, kPreferred.size())];
        }
        if (s.height_downmix) {
            downmix.height = kHeights[within(*s.height_downmix, kHeights.size())];
        }
        if (s.height_gain) {
            downmix.height_db = kHeightDb[within(*s.height_gain, kHeightDb.size())];
        }
        config.downmix = downmix;
    }
    if (ac4_dialogue_named(s)) {
        iclforge::ac4::DialogueConfig dialogue;
        const bool stem = !s.dialogue_stem.empty();
        dialogue.method = kDialogueMethods[within(s.dialogue_method, kDialogueMethods.size())];
        dialogue.source = stem ? iclforge::ac4::DialogueSource::kStem
                               : iclforge::ac4::DialogueSource::kMarkedChannels;
        dialogue.max_gain_db =
            kAc4DialogueMaxGains[within(s.dialogue_max_gain, kAc4DialogueMaxGains.size())];
        dialogue.left = s.dialogue_left;
        dialogue.right = s.dialogue_right;
        dialogue.centre = s.dialogue_centre;
        if (stem && dialogue_channels(s).empty()) {
            // As ac4-encode reads a stem with no dialogue-channels=.
            dialogue.left = channels > 1;
            dialogue.right = channels > 1;
            dialogue.centre = channels != 2;
        }
        config.dialogue = dialogue;
    }
    return config;
}

iclforge::ac4::EncoderConfig ac4_encoder_config(const Ac4EncodeSettings& s,
                                                std::span<const std::size_t> channels,
                                                int sample_rate_hz, int bitrate_kbps) {
    const std::size_t main = channels.empty() ? 0 : channels.front();
    iclforge::ac4::EncoderConfig config =
        ac4_encoder_config(s, static_cast<int>(main), sample_rate_hz, bitrate_kbps);
    // Each tool where a source's layout names it, as the echoed experimental= does.
    if (s.experimental_layouts) {
        const auto any = [&channels](std::size_t a, std::size_t b) {
            return std::ranges::any_of(channels,
                                       [a, b](std::size_t c) { return c == a || c == b; });
        };
        if (any(7, 8)) {
            config.experimental.seven_x = kSevenX[within(s.seven_x, kSevenX.size())];
        }
        config.experimental.three_zero = any(3, 3);
        config.experimental.back_pair = any(11, 12);
        config.experimental.nine_x_4 = any(13, 14);
        config.experimental.twenty_two_two = any(24, 24);
    }
    // One source with nothing a substream alone carries is the configuration's own channels.
    if (channels.size() > 1 || names_substream(substream_of(s, 0))) {
        const std::optional<iclforge::ac4::DialogueConfig> dialogue = config.dialogue;
        config.dialogue.reset();
        for (std::size_t n = 0; n < channels.size(); ++n) {
            const Ac4SubstreamSettings settings = substream_of(s, n);
            iclforge::ac4::SubstreamConfig substream;
            substream.channels = static_cast<int>(channels[n]);
            if (settings.bitrate_kbps > 0) {
                substream.bitrate_kbps = settings.bitrate_kbps;
            }
            if (n == 0) {
                substream.codec_mode = config.codec_mode;
                substream.dialogue = dialogue;
            }
            if (settings.content) {
                substream.content = kContents[within(*settings.content, kContents.size())];
            }
            substream.language = settings.language;
            substream.emdf = settings.emdf;
            config.substreams.push_back(std::move(substream));
        }
    }
    for (const Ac4PresentationSettings& p : s.presentations) {
        iclforge::ac4::PresentationConfig presentation;
        presentation.config = kPresentationConfigs[within(p.config, kPresentationConfigs.size())];
        for (const int number : p.substreams) {
            presentation.substreams.push_back(number - 1);
        }
        presentation.name = p.name;
        if (p.dialnorm_db) {
            presentation.dialnorm_db = -*p.dialnorm_db;
        }
        presentation.gains_db = p.gains_db;
        if (p.main_db || p.main_centre_db || p.main_front_db) {
            iclforge::ac4::AssociatedMix mix;
            mix.main_db = p.main_db;
            mix.main_centre_db = p.main_centre_db;
            mix.main_front_db = p.main_front_db;
            presentation.associated = mix;
        }
        presentation.emdf = p.emdf;
        config.presentations.push_back(std::move(presentation));
    }
    return config;
}

}  // namespace forge_gui
