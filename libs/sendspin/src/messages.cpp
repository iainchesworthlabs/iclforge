#include "iclforge/sendspin/messages.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/base64.hpp"
#include "iclforge/sendspin/base64url.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/plain_text.hpp"
#include "iclforge/sendspin/state_roles.hpp"
#include "iclforge/sendspin/stream_roles.hpp"

namespace iclforge::inline v1::sendspin::messages {

namespace {

// --- Names on the wire ------------------------------------------------------------------

template <class E>
struct Named {
    E value;
    std::string_view name;
};

template <class E, std::size_t N>
[[nodiscard]] std::optional<E> find_value(const std::array<Named<E>, N>& table, json::Value value) {
    for (const Named<E>& entry : table) {
        if (value.equals(entry.name)) {
            return entry.value;
        }
    }
    return std::nullopt;
}

template <class E, std::size_t N>
[[nodiscard]] std::optional<E> find_value(const std::array<Named<E>, N>& table,
                                          std::string_view name) {
    for (const Named<E>& entry : table) {
        if (name == entry.name) {
            return entry.value;
        }
    }
    return std::nullopt;
}

template <class E, std::size_t N>
[[nodiscard]] std::string_view find_name(const std::array<Named<E>, N>& table, E value) {
    for (const Named<E>& entry : table) {
        if (entry.value == value) {
            return entry.name;
        }
    }
    return {};
}

constexpr std::array<Named<Codec>, 3> kCodecs{{
    {Codec::kOpus, "opus"},
    {Codec::kFlac, "flac"},
    {Codec::kPcm, "pcm"},
}};

constexpr std::array<Named<ClientLevelCommand>, 1> kClientLevelCommands{{
    {ClientLevelCommand::kSetName, "set_name"},
}};

constexpr std::array<Named<PlayerCommand>, 3> kPlayerCommands{{
    {PlayerCommand::kVolume, "volume"},
    {PlayerCommand::kMute, "mute"},
    {PlayerCommand::kSetOutputDelay, "set_output_delay"},
}};

constexpr std::array<Named<PairMethod>, 3> kPairMethods{{
    {PairMethod::kPairingPsk, "pairing_psk"},
    {PairMethod::kDynamicCode, "dynamic_pairing_code"},
    {PairMethod::kStaticCode, "static_pairing_code"},
}};

constexpr std::array<Named<SecretLocation>, 3> kLocations{{
    {SecretLocation::kDevice, "device"},
    {SecretLocation::kLeaflet, "leaflet"},
    {SecretLocation::kOperator, "operator"},
}};

constexpr std::array<Named<OutChannel>, 2> kOutChannels{{
    {OutChannel::kDisplay, "display"},
    {OutChannel::kSpeaker, "speaker"},
}};

constexpr std::array<Named<CodeFormat>, 2> kCodeFormats{{
    {CodeFormat::kDigits, "digits"},
    {CodeFormat::kQrCode, "qr_code"},
}};

constexpr std::array<Named<Activity>, 2> kActivities{{
    {Activity::kPlayback, "playback"},
    {Activity::kPairing, "pairing"},
}};

constexpr std::array<Named<PlaybackState>, 2> kPlaybackStates{{
    {PlaybackState::kPlaying, "playing"},
    {PlaybackState::kStopped, "stopped"},
}};

constexpr std::array<Named<GoodbyeReason>, 8> kGoodbyeReasons{{
    {GoodbyeReason::kAnotherServer, "another_server"},
    {GoodbyeReason::kShutdown, "shutdown"},
    {GoodbyeReason::kRestart, "restart"},
    {GoodbyeReason::kUserRequest, "user_request"},
    {GoodbyeReason::kUnauthorized, "unauthorized"},
    {GoodbyeReason::kPairingRequired, "pairing_required"},
    {GoodbyeReason::kConcurrentAttempt, "concurrent_attempt"},
    {GoodbyeReason::kUnpaired, "unpaired"},
}};

constexpr std::int32_t kMaxOutputDelay = 5000;
constexpr std::int32_t kMaxMinBuffer = 5000;
constexpr std::size_t kMaxLanguages = 8;
constexpr std::size_t kMaxLanguageBytes = 35;
// group_id and multichannel group identifiers: 32 bytes as unpadded base64url.
constexpr std::size_t kGroupIdBytes = 32;
// fLaC, the metadata block header and STREAMINFO.
constexpr std::size_t kFlacHeaderBytes = 42;
constexpr std::int64_t kMaxInt32 = std::numeric_limits<std::int32_t>::max();

// --- Writing ----------------------------------------------------------------------------

// {"type":"<type>","payload":{...}} with the payload's members written by `body`.
template <class Body>
[[nodiscard]] std::string envelope(std::string_view type, const Body& body) {
    std::string out;
    json::Writer w(out);
    w.begin_object().member("type", type).key("payload").begin_object();
    body(w);
    w.end_object().end_object();
    return out;
}

[[nodiscard]] std::string empty_envelope(std::string_view type) {
    return envelope(type, [](json::Writer&) {});
}

void write_strings(json::Writer& w, std::string_view name, const std::vector<std::string>& values) {
    w.key(name).begin_array();
    for (const std::string& value : values) {
        w.string(value);
    }
    w.end_array();
}

template <class E, std::size_t N>
void write_names(json::Writer& w, std::string_view name, const std::array<Named<E>, N>& table,
                 const std::vector<E>& values) {
    w.key(name).begin_array();
    for (const E value : values) {
        w.string(find_name(table, value));
    }
    w.end_array();
}

void write_format(json::Writer& w, const AudioFormat& format) {
    w.begin_object()
        .member("codec", find_name(kCodecs, format.codec))
        .member("channels", format.channels)
        .member("sample_rate", format.sample_rate)
        .member("bit_depth", format.bit_depth)
        .end_object();
}

// --- Reading ----------------------------------------------------------------------------

[[nodiscard]] std::optional<std::int32_t> read_int32(json::Value value, std::int64_t min,
                                                     std::int64_t max) {
    const std::optional<std::int64_t> number = value.as_int();
    if (!number || *number < min || *number > max) {
        return std::nullopt;
    }
    return static_cast<std::int32_t>(*number);
}

// A list of strings, or nothing when `value` is not an array of strings.
[[nodiscard]] std::optional<std::vector<std::string>> read_strings(json::Value value) {
    if (!value.is_array()) {
        return std::nullopt;
    }
    std::vector<std::string> out;
    out.reserve(value.size());
    for (const json::Value element : value.elements()) {
        std::optional<std::string> text = element.as_string();
        if (!text) {
            return std::nullopt;
        }
        out.push_back(std::move(*text));
    }
    return out;
}

// The recognised identifiers of a list of strings, in order and without repeats; nothing
// when `value` is not an array of strings.
template <class E, std::size_t N>
[[nodiscard]] std::optional<std::vector<E>> read_names(json::Value value,
                                                       const std::array<Named<E>, N>& table) {
    if (!value.is_array()) {
        return std::nullopt;
    }
    std::vector<E> out;
    for (const json::Value element : value.elements()) {
        if (!element.is_string()) {
            return std::nullopt;
        }
        const std::optional<E> known = find_value(table, element);
        if (known && std::find(out.begin(), out.end(), *known) == out.end()) {
            out.push_back(*known);
        }
    }
    return out;
}

// A string of at most `max_bytes` bytes of UTF-8.
[[nodiscard]] std::optional<std::string> read_text(json::Value value, std::size_t max_bytes) {
    std::optional<std::string> text = value.as_string();
    if (text && text->size() > max_bytes) {
        text.reset();
    }
    return text;
}

// The `roles` of a message that ends or clears streams: absent for every stream, otherwise not empty,
// each a role `known` names or an application-specific one.
[[nodiscard]] bool read_role_list(json::Value value, std::span<const std::string_view> known,
                                  std::optional<std::vector<std::string>>& out) {
    if (!value.exists()) {
        return true;
    }
    out = read_strings(value);
    return out && !out->empty() && std::all_of(out->begin(), out->end(), [&](const std::string& role) {
        return role.starts_with('_') || std::find(known.begin(), known.end(), role) != known.end();
    });
}

// An audio format, or nothing when its codec is not recognised, which leaves the rest of the object
// unread. Sets `malformed` when a field is missing or out of range.
[[nodiscard]] std::optional<AudioFormat> read_format(json::Value value, bool& malformed) {
    const json::Value codec_value = value["codec"];
    if (!value.is_object() || !codec_value.is_string()) {
        malformed = true;
        return std::nullopt;
    }
    const std::optional<Codec> codec = find_value(kCodecs, codec_value);
    if (!codec) {
        return std::nullopt;
    }
    // The specification stops at 8 (roles/player/v1.md). Hearth sends PCM of more to its own sinks that
    // list it, for a layout such as 7.1.4 of a programme the sink cannot place itself.
    const std::int32_t most = *codec == Codec::kOpus ? 2 : *codec == Codec::kFlac ? 8 : 255;
    const std::optional<std::int32_t> channels = read_int32(value["channels"], 1, most);
    const std::optional<std::int32_t> sample_rate = read_int32(value["sample_rate"], 1, kMaxInt32);
    const std::optional<std::int64_t> bit_depth = value["bit_depth"].as_int();
    if (!channels || !sample_rate || !bit_depth) {
        malformed = true;
        return std::nullopt;
    }
    if (*codec == Codec::kOpus) {
        // Any integer, and ignored.
        return AudioFormat{.codec = *codec, .channels = *channels, .sample_rate = *sample_rate, .bit_depth = 16};
    }
    if (*bit_depth < 1 || *bit_depth > 32) {
        malformed = true;
        return std::nullopt;
    }
    return AudioFormat{
        .codec = *codec,
        .channels = *channels,
        .sample_rate = *sample_rate,
        .bit_depth = static_cast<std::int32_t>(*bit_depth),
    };
}

// stream/start's and client-stream/start's codec_header: 42 bytes of FLAC header that say the same
// as the format, and nothing for the other codecs, whose header is not read.
[[nodiscard]] bool read_codec_header(json::Value object, const AudioFormat& format, std::vector<std::uint8_t>& out) {
    if (format.codec != Codec::kFlac) {
        return true;
    }
    const std::optional<std::string> text = object["codec_header"].as_string();
    std::optional<std::vector<std::uint8_t>> bytes = text ? base64::decode(*text) : std::nullopt;
    if (!bytes || !is_flac_header(*bytes, format)) {
        return false;
    }
    out = std::move(*bytes);
    return true;
}

[[nodiscard]] std::unexpected<MessageError> malformed() {
    return std::unexpected(MessageError::kMalformed);
}

[[nodiscard]] std::unexpected<MessageError> bad_extension() {
    return std::unexpected(MessageError::kExtension);
}

// --- client/hello's pieces --------------------------------------------------------------

void write_pair_method(json::Writer& w, const PairMethodDescriptor& descriptor) {
    const bool dynamic = descriptor.method == PairMethod::kDynamicCode;
    if (dynamic) {
        write_names(w, "out_channels", kOutChannels, descriptor.out_channels);
        write_names(w, "formats", kCodeFormats, descriptor.formats);
    } else if (!descriptor.locations.empty()) {
        write_names(w, "locations", kLocations, descriptor.locations);
    }
}

// One descriptor's body; nothing when the reader cannot use it: a dynamic-code descriptor left with
// no recognised format or channel counts as unrecognised.
[[nodiscard]] std::optional<PairMethodDescriptor> read_pair_method(PairMethod method,
                                                                   json::Value body) {
    if (!body.is_object()) {
        return std::nullopt;
    }
    PairMethodDescriptor descriptor;
    descriptor.method = method;
    if (method == PairMethod::kDynamicCode) {
        std::optional<std::vector<OutChannel>> channels = read_names(body["out_channels"], kOutChannels);
        std::optional<std::vector<CodeFormat>> formats = read_names(body["formats"], kCodeFormats);
        if (!channels || channels->empty() || !formats || formats->empty()) {
            return std::nullopt;
        }
        descriptor.formats = std::move(*formats);
        descriptor.out_channels = std::move(*channels);
    } else if (const json::Value locations = body["locations"]; locations.exists()) {
        std::optional<std::vector<SecretLocation>> read = read_names(locations, kLocations);
        if (read) {
            descriptor.locations = std::move(*read);
        }
    }
    return descriptor;
}

[[nodiscard]] bool read_pair_methods(json::Value value, std::vector<PairMethodDescriptor>& out) {
    if (!value.is_object()) {
        return false;
    }
    for (const json::Member& member : value.members()) {
        const std::optional<std::string_view> key = member.key.raw();
        const std::optional<PairMethod> method = key ? find_value(kPairMethods, *key) : std::nullopt;
        if (!method) {
            continue;
        }
        if (std::optional<PairMethodDescriptor> descriptor = read_pair_method(*method, member.value)) {
            out.push_back(std::move(*descriptor));
        }
    }
    return true;
}

[[nodiscard]] bool read_player_support(json::Value value, PlayerSupport& out) {
    if (!value.is_object() || !value["supported_formats"].is_array() || value["supported_formats"].size() == 0) {
        return false;
    }
    for (const json::Value element : value["supported_formats"].elements()) {
        bool bad = false;
        std::optional<AudioFormat> format = read_format(element, bad);
        if (bad) {
            return false;
        }
        if (format) {
            out.supported_formats.push_back(*format);
        }
    }
    const std::optional<std::int64_t> capacity = value["buffer_capacity"].as_int();
    if (!capacity || *capacity < 0) {
        return false;
    }
    out.buffer_capacity = static_cast<std::uint64_t>(*capacity);
    return true;
}

}  // namespace

// --- Envelope and shared values ---------------------------------------------------------

std::optional<Envelope> read_envelope(const json::Document& document) {
    const json::Value root = document.root();
    const std::optional<std::string_view> type = root["type"].raw();
    if (!root.is_object() || !type || !root["payload"].is_object()) {
        return std::nullopt;
    }
    return Envelope{.type = *type, .payload = root["payload"]};
}

std::string_view codec_name(Codec codec) {
    return find_name(kCodecs, codec);
}

std::optional<Codec> parse_codec(std::string_view name) {
    return find_value(kCodecs, name);
}

bool operator==(const AudioFormat& a, const AudioFormat& b) {
    return a.codec == b.codec && a.channels == b.channels && a.sample_rate == b.sample_rate &&
           (a.codec == Codec::kOpus || a.bit_depth == b.bit_depth);
}

bool is_flac_header(std::span<const std::uint8_t> header, const AudioFormat& format) {
    constexpr std::array<std::uint8_t, 4> kMarker{'f', 'L', 'a', 'C'};
    if (header.size() != kFlacHeaderBytes || !std::equal(kMarker.begin(), kMarker.end(), header.begin())) {
        return false;
    }
    // The block header: its last-metadata-block flag, which is ignored, type 0, and 34 bytes.
    if ((header[4] & 0x7FU) != 0 || header[5] != 0 || header[6] != 0 || header[7] != 34) {
        return false;
    }
    // STREAMINFO after its block and frame sizes: 20 bits of sample rate, 3 of channels less one,
    // 5 of bits a sample less one.
    const std::uint32_t fields = (static_cast<std::uint32_t>(header[18]) << 24U) |
                                 (static_cast<std::uint32_t>(header[19]) << 16U) |
                                 (static_cast<std::uint32_t>(header[20]) << 8U) | header[21];
    return static_cast<std::int32_t>(fields >> 12U) == format.sample_rate &&
           static_cast<std::int32_t>((fields >> 9U) & 0x7U) + 1 == format.channels &&
           static_cast<std::int32_t>((fields >> 4U) & 0x1FU) + 1 == format.bit_depth;
}

bool RoleFilter::reads(std::string_view role) const {
    if (every_) {
        return true;
    }
    if (!playback_ && (role == kPlayerRole || role == player::kRole || role == visualizer::kRole)) {
        return false;
    }
    return std::find(active_.begin(), active_.end(), role) != active_.end();
}

// --- server/hello and client/hello ------------------------------------------------------

std::string write_server_hello(const ServerHello& hello) {
    return envelope("server/hello", [&](json::Writer& w) {
        w.member("name", clip_utf8(hello.name, kMaxNameBytes));
        std::vector<std::string> languages;
        for (const std::string& language : hello.languages) {
            if (language.size() <= kMaxLanguageBytes && languages.size() < kMaxLanguages) {
                languages.push_back(language);
            }
        }
        if (!languages.empty()) {
            write_strings(w, "languages", languages);
        }
        if (!hello.source_codecs.empty()) {
            w.key(source::kSupportKey).begin_object();
            write_names(w, "supported_codecs", kCodecs, hello.source_codecs);
            w.end_object();
        }
    });
}

std::expected<ServerHello, MessageError> read_server_hello(json::Value payload) {
    std::optional<std::string> name = read_text(payload["name"], kMaxNameBytes);
    if (!name) {
        return malformed();
    }
    ServerHello hello;
    hello.name = std::move(*name);
    if (const json::Value languages = payload["languages"]; languages.exists()) {
        std::optional<std::vector<std::string>> read = read_strings(languages);
        if (!read || read->empty() || read->size() > kMaxLanguages ||
            std::any_of(read->begin(), read->end(),
                        [](const std::string& language) { return language.size() > kMaxLanguageBytes; })) {
            return malformed();
        }
        hello.languages = std::move(*read);
    }
    if (const json::Value support = payload[source::kSupportKey]; support.exists()) {
        const json::Value codecs = support["supported_codecs"];
        std::optional<std::vector<Codec>> read = read_names(codecs, kCodecs);
        if (!support.is_object() || !read || codecs.size() == 0) {
            return malformed();
        }
        hello.source_codecs = std::move(*read);
    }
    return hello;
}

std::string write_client_hello(const ClientHello& hello) {
    return envelope("client/hello", [&](json::Writer& w) {
        w.member("name", clip_utf8(hello.name, kMaxNameBytes));
        const DeviceInfo& info = hello.device_info;
        if (!info.product_name.empty() || !info.manufacturer.empty() ||
            !info.software_version.empty() || !info.mac_address.empty()) {
            w.key("device_info").begin_object();
            if (!info.product_name.empty()) {
                w.member("product_name", clip_utf8(info.product_name, kMaxNameBytes));
            }
            if (!info.manufacturer.empty()) {
                w.member("manufacturer", clip_utf8(info.manufacturer, kMaxNameBytes));
            }
            if (!info.software_version.empty()) {
                w.member("software_version", clip_utf8(info.software_version, kMaxNameBytes));
            }
            if (!info.mac_address.empty()) {
                w.member("mac_address", std::string_view{info.mac_address});
            }
            w.end_object();
        }
        write_strings(w, "supported_roles", hello.supported_roles);
        if (hello.player_support) {
            const PlayerSupport& support = *hello.player_support;
            w.key("player@v1_support").begin_object().key("supported_formats").begin_array();
            for (const AudioFormat& format : support.supported_formats) {
                write_format(w, format);
            }
            w.end_array().key("buffer_capacity").unsigned_integer(support.buffer_capacity);
            w.end_object();
        }
        if (hello.iclforge_support) {
            w.key(player::kSupportKey);
            player::write_support(w, *hello.iclforge_support);
        }
        if (hello.visualizer_support) {
            w.key(visualizer::kSupportKey);
            visualizer::write_support(w, *hello.visualizer_support);
        }
        w.key("supported_pair_methods").begin_object();
        for (const PairMethodDescriptor& descriptor : hello.pair_methods) {
            w.key(find_name(kPairMethods, descriptor.method)).begin_object();
            write_pair_method(w, descriptor);
            w.end_object();
        }
        w.end_object();
        w.key("unpaired_access").begin_object().member("enabled", hello.unpaired_access).end_object();
    });
}

std::expected<ClientHello, MessageError> read_client_hello(json::Value payload) {
    ClientHello hello;
    std::optional<std::string> name = read_text(payload["name"], kMaxNameBytes);
    std::optional<std::vector<std::string>> roles = read_strings(payload["supported_roles"]);
    if (!name || !roles) {
        return malformed();
    }
    hello.name = std::move(*name);
    hello.supported_roles = std::move(*roles);

    if (const json::Value info = payload["device_info"]; info.exists()) {
        const auto copy = [&](std::string_view key, std::string& out) {
            const json::Value value = info[key];
            if (!value.exists()) {
                return true;
            }
            std::optional<std::string> text = read_text(value, kMaxNameBytes);
            if (text) {
                out = std::move(*text);
            }
            return text.has_value();
        };
        DeviceInfo& out = hello.device_info;
        if (!info.is_object() || !copy("product_name", out.product_name) || !copy("manufacturer", out.manufacturer) ||
            !copy("software_version", out.software_version) || !copy("mac_address", out.mac_address)) {
            return malformed();
        }
    }

    // A support object is defined for a role the client lists; without the object the role is not
    // one a server activates.
    const RoleFilter listed(hello.supported_roles);
    if (const json::Value support = payload["player@v1_support"]; support.exists() && listed.reads(kPlayerRole)) {
        PlayerSupport player;
        if (!read_player_support(support, player)) {
            return malformed();
        }
        hello.player_support = std::move(player);
    }
    if (const json::Value support = payload[player::kSupportKey]; support.exists() && listed.reads(player::kRole)) {
        hello.iclforge_support = player::read_support(support);
    }
    if (const json::Value support = payload[visualizer::kSupportKey];
        support.exists() && listed.reads(visualizer::kRole)) {
        hello.visualizer_support = visualizer::read_support(support);
        if (!hello.visualizer_support) {
            return malformed();
        }
    }

    const std::optional<bool> unpaired = payload["unpaired_access"]["enabled"].as_bool();
    if (!read_pair_methods(payload["supported_pair_methods"], hello.pair_methods) || !unpaired) {
        return malformed();
    }
    hello.unpaired_access = *unpaired;
    return hello;
}

// --- server/activate --------------------------------------------------------------------

std::string write_activate(const Activate& activate) {
    return envelope("server/activate", [&](json::Writer& w) {
        write_names(w, "activities", kActivities, activate.activities);
        if (activate.active_roles) {
            write_strings(w, "active_roles", *activate.active_roles);
        }
        if (activate.pairing && activate.pairing->method) {
            const PairingActivation& pairing = *activate.pairing;
            w.key("pairing").begin_object().member("method", find_name(kPairMethods, *pairing.method));
            if (*pairing.method == PairMethod::kDynamicCode && pairing.format) {
                w.member("format", find_name(kCodeFormats, *pairing.format));
            }
            w.end_object();
        }
    });
}

std::expected<Activate, MessageError> read_activate(json::Value payload) {
    const json::Value activities = payload["activities"];
    std::optional<std::vector<Activity>> read = read_names(activities, kActivities);
    // An activity the reader does not know, and one given twice, are both left out of `read`.
    if (!read || read->size() != activities.size()) {
        return malformed();
    }
    Activate activate;
    activate.activities = std::move(*read);

    if (const json::Value roles = payload["active_roles"]; roles.exists()) {
        activate.active_roles = read_strings(roles);
        if (!activate.active_roles) {
            return malformed();
        }
    }

    const bool pairs = std::find(activate.activities.begin(), activate.activities.end(), Activity::kPairing) !=
                       activate.activities.end();
    if (pairs) {
        const json::Value object = payload["pairing"];
        if (!object.is_object() || !object["method"].is_string()) {
            return malformed();
        }
        PairingActivation pairing;
        pairing.method = find_value(kPairMethods, object["method"]);
        if (pairing.method == PairMethod::kDynamicCode) {
            if (!object["format"].is_string()) {
                return malformed();
            }
            pairing.format = find_value(kCodeFormats, object["format"]);
        }
        activate.pairing = pairing;
    }
    return activate;
}

// --- client/time and server/time --------------------------------------------------------

std::string write_client_time(const ClientTime& time) {
    return envelope("client/time", [&](json::Writer& w) {
        w.member("client_transmitted", time.client_transmitted);
    });
}

std::expected<ClientTime, MessageError> read_client_time(json::Value payload) {
    const std::optional<std::int64_t> transmitted = payload["client_transmitted"].as_int();
    if (!transmitted) {
        return malformed();
    }
    return ClientTime{.client_transmitted = *transmitted};
}

std::string write_server_time(const ServerTime& time) {
    return envelope("server/time", [&](json::Writer& w) {
        w.member("client_transmitted", time.client_transmitted)
            .member("server_received", time.server_received)
            .member("server_transmitted", time.server_transmitted);
    });
}

std::expected<ServerTime, MessageError> read_server_time(json::Value payload) {
    const std::optional<std::int64_t> client = payload["client_transmitted"].as_int();
    const std::optional<std::int64_t> received = payload["server_received"].as_int();
    const std::optional<std::int64_t> transmitted = payload["server_transmitted"].as_int();
    if (!client || !received || !transmitted) {
        return malformed();
    }
    return ServerTime{
        .client_transmitted = *client,
        .server_received = *received,
        .server_transmitted = *transmitted,
    };
}

// --- client/state -----------------------------------------------------------------------

std::string write_client_state(const ClientState& state) {
    return envelope("client/state", [&](json::Writer& w) {
        w.member("available", state.available);
        if (state.client) {
            w.key("client").begin_object();
            write_names(w, "supported_commands", kClientLevelCommands, state.client->supported_commands);
            w.member("name", clip_utf8(state.client->name, kMaxNameBytes)).end_object();
        }
        if (state.player) {
            const PlayerState& player = *state.player;
            w.key("player").begin_object();
            if (player.volume) {
                w.member("volume", *player.volume);
            }
            if (player.muted) {
                w.member("muted", *player.muted);
            }
            w.member("output_delay_ms", player.output_delay_ms)
                .member("required_lead_time_ms", player.required_lead_time_ms)
                .member("min_buffer_ms", std::min(player.min_buffer_ms, kMaxMinBuffer));
            write_names(w, "supported_commands", kPlayerCommands, player.supported_commands);
            if (player.format) {
                w.key("format");
                write_format(w, *player.format);
            }
            w.end_object();
        }
        if (state.source) {
            w.key("source");
            source::write_state(w, *state.source);
        }
        if (state.artwork) {
            w.key("artwork");
            // The client's array has one entry at least.
            artwork::write_channels(w, state.artwork->channels.empty() ? artwork::Channels{.channels = {{}}}
                                                                        : *state.artwork);
        }
        if (state.visualizer) {
            w.key("visualizer");
            visualizer::write_state(w, *state.visualizer);
        }
        if (state.iclforge) {
            w.key(player::kObjectKey);
            player::write_state(w, *state.iclforge);
        }
    });
}

std::expected<ClientState, MessageError> read_client_state(json::Value payload, const RoleFilter& roles) {
    ClientState state;
    const std::optional<bool> available = payload["available"].as_bool();
    if (!available) {
        return malformed();
    }
    state.available = *available;

    if (const json::Value object = payload["client"]; object.exists()) {
        auto commands = read_names(object["supported_commands"], kClientLevelCommands);
        std::optional<std::string> name = read_text(object["name"], kMaxNameBytes);
        if (!object.is_object() || !commands || !name) {
            return malformed();
        }
        state.client = ClientObject{.supported_commands = std::move(*commands), .name = std::move(*name)};
    }
    if (const json::Value object = payload["source"]; object.exists() && roles.reads(source::kRole)) {
        state.source = source::read_state(object);
        if (!state.source) {
            return malformed();
        }
    }
    if (const json::Value object = payload["artwork"]; object.exists() && roles.reads(artwork::kRole)) {
        state.artwork = artwork::read_channels(object, 1);
        if (!state.artwork) {
            return malformed();
        }
    }
    if (const json::Value object = payload["visualizer"]; object.exists() && roles.reads(visualizer::kRole)) {
        state.visualizer = visualizer::read_state(object);
        if (!state.visualizer) {
            return malformed();
        }
    }
    if (const json::Value object = payload["player"]; object.exists() && roles.reads(kPlayerRole)) {
        PlayerState player;
        if (const json::Value volume = object["volume"]; volume.exists()) {
            player.volume = read_int32(volume, 0, 100);
            if (!player.volume) {
                return malformed();
            }
        }
        if (const json::Value muted = object["muted"]; muted.exists()) {
            player.muted = muted.as_bool();
            if (!player.muted) {
                return malformed();
            }
        }
        const std::optional<std::int32_t> delay = read_int32(object["output_delay_ms"], 0, kMaxOutputDelay);
        const std::optional<std::int32_t> lead = read_int32(object["required_lead_time_ms"], 0, kMaxInt32);
        const std::optional<std::int32_t> buffer = read_int32(object["min_buffer_ms"], 0, kMaxMinBuffer);
        std::optional<std::vector<PlayerCommand>> commands = read_names(object["supported_commands"], kPlayerCommands);
        if (!object.is_object() || !delay || !lead || !buffer || !commands) {
            return malformed();
        }
        const auto lists = [&](PlayerCommand command) {
            return std::find(commands->begin(), commands->end(), command) != commands->end();
        };
        if ((lists(PlayerCommand::kVolume) && !player.volume) || (lists(PlayerCommand::kMute) && !player.muted)) {
            return malformed();
        }
        player.output_delay_ms = *delay;
        player.required_lead_time_ms = *lead;
        player.min_buffer_ms = *buffer;
        player.supported_commands = std::move(*commands);
        if (const json::Value format = object["format"]; format.exists()) {
            bool bad = false;
            player.format = read_format(format, bad);
            if (bad) {
                return malformed();
            }
        }
        state.player = std::move(player);
    }
    if (const json::Value extension = payload[player::kObjectKey]; extension.exists() && roles.reads(player::kRole)) {
        state.iclforge = player::read_state(extension);
        if (!state.iclforge) {
            return bad_extension();
        }
    }
    return state;
}

// --- server/command ---------------------------------------------------------------------

std::string write_server_command(const ServerCommand& command) {
    return envelope("server/command", [&](json::Writer& w) {
        if (command.client) {
            w.key("client")
                .begin_object()
                .member("command", find_name(kClientLevelCommands, command.client->command))
                .member("name", clip_utf8(command.client->name, kMaxNameBytes))
                .end_object();
        }
        if (command.player) {
            const PlayerCommandMessage& player = *command.player;
            w.key("player").begin_object().member("command", find_name(kPlayerCommands, player.command));
            switch (player.command) {
                case PlayerCommand::kVolume:
                    w.member("volume", player.volume);
                    break;
                case PlayerCommand::kMute:
                    w.member("mute", player.mute);
                    break;
                case PlayerCommand::kSetOutputDelay:
                    w.member("output_delay_ms", player.output_delay_ms);
                    break;
            }
            w.end_object();
        }
        if (command.source) {
            w.key("source");
            source::write_command(w, *command.source);
        }
        if (command.iclforge) {
            w.key(player::kObjectKey);
            player::write_command(w, *command.iclforge);
        }
    });
}

std::expected<ServerCommand, MessageError> read_server_command(json::Value payload, const RoleFilter& roles) {
    ServerCommand command;
    if (const json::Value object = payload["client"]; object.exists()) {
        if (!object.is_object() || !object["command"].is_string()) {
            return malformed();
        }
        if (const std::optional<ClientLevelCommand> which = find_value(kClientLevelCommands, object["command"])) {
            std::optional<std::string> name = read_text(object["name"], kMaxNameBytes);
            if (!name) {
                return malformed();
            }
            command.client = ClientLevelCommandMessage{.command = *which, .name = std::move(*name)};
        }
    }
    if (const json::Value object = payload["source"]; object.exists() && roles.reads(source::kRole)) {
        if (!source::read_command(object, command.source)) {
            return malformed();
        }
    }
    if (const json::Value object = payload["player"]; object.exists() && roles.reads(kPlayerRole)) {
        if (!object.is_object() || !object["command"].is_string()) {
            return malformed();
        }
        // A command the reader does not know is one no supported_commands lists, and is ignored.
        if (const std::optional<PlayerCommand> which = find_value(kPlayerCommands, object["command"])) {
            PlayerCommandMessage player;
            player.command = *which;
            switch (*which) {
                case PlayerCommand::kVolume: {
                    const std::optional<std::int32_t> volume = read_int32(object["volume"], 0, 100);
                    if (!volume) {
                        return malformed();
                    }
                    player.volume = *volume;
                    break;
                }
                case PlayerCommand::kMute: {
                    const std::optional<bool> mute = object["mute"].as_bool();
                    if (!mute) {
                        return malformed();
                    }
                    player.mute = *mute;
                    break;
                }
                case PlayerCommand::kSetOutputDelay: {
                    const std::optional<std::int32_t> delay = read_int32(object["output_delay_ms"], 0, kMaxOutputDelay);
                    if (!delay) {
                        return malformed();
                    }
                    player.output_delay_ms = *delay;
                    break;
                }
            }
            command.player = player;
        }
    }
    if (const json::Value extension = payload[player::kObjectKey]; extension.exists() && roles.reads(player::kRole)) {
        std::expected<player::CommandMessage, player::CommandFailure> read = player::read_command(extension);
        if (read) {
            command.iclforge = std::move(*read);
        } else if (read.error().error == player::CommandError::kSettingsRefused) {
            command.iclforge_refused = std::move(read.error().settings);
        } else {
            return bad_extension();
        }
    }
    return command;
}

// --- server/state and client/command ----------------------------------------------------

std::string write_server_state(const ServerState& state) {
    return envelope("server/state", [&](json::Writer& w) {
        if (state.metadata) {
            w.key("metadata");
            metadata::write_state(w, *state.metadata);
        }
        if (state.controller) {
            w.key("controller");
            controller::write_state(w, *state.controller);
        }
        if (state.color) {
            w.key("color");
            color::write_state(w, *state.color);
        }
    });
}

std::expected<ServerState, MessageError> read_server_state(json::Value payload, const RoleFilter& roles) {
    ServerState state;
    const auto read = [&]<class T>(std::string_view key, std::string_view role, std::optional<T>& out,
                                   std::optional<T> (*reader)(json::Value)) {
        const json::Value object = payload[key];
        if (!object.exists() || !roles.reads(role)) {
            return true;
        }
        out = reader(object);
        return out.has_value();
    };
    if (!read("metadata", metadata::kRole, state.metadata, metadata::read_state) ||
        !read("controller", controller::kRole, state.controller, controller::read_state) ||
        !read("color", color::kRole, state.color, color::read_state)) {
        return malformed();
    }
    return state;
}

std::string write_client_command(const ClientCommand& command) {
    return envelope("client/command", [&](json::Writer& w) {
        if (command.controller) {
            w.key("controller");
            controller::write_command(w, *command.controller);
        }
        if (command.iclforge) {
            w.key(player::kObjectKey);
            player::write_request(w, *command.iclforge);
        }
    });
}

std::expected<ClientCommand, MessageError> read_client_command(json::Value payload, const RoleFilter& roles) {
    ClientCommand command;
    if (const json::Value object = payload["controller"]; object.exists() && roles.reads(controller::kRole)) {
        if (!controller::read_command(object, command.controller)) {
            return malformed();
        }
    }
    if (const json::Value object = payload[player::kObjectKey]; object.exists() && roles.reads(player::kRole)) {
        command.iclforge = player::read_request(object);
        if (!command.iclforge) {
            return bad_extension();
        }
    }
    return command;
}

// --- stream/start, stream/clear and stream/end ------------------------------------------

std::string write_stream_start(const StreamStart& start) {
    return envelope("stream/start", [&](json::Writer& w) {
        w.member("server_transmitted", start.server_transmitted);
        if (start.player) {
            const PlayerStream& player = *start.player;
            w.key("player").begin_object()
                .member("codec", codec_name(player.format.codec))
                .member("sample_rate", player.format.sample_rate)
                .member("channels", player.format.channels)
                .member("bit_depth", player.format.bit_depth);
            if (!player.codec_header.empty()) {
                w.member("codec_header", std::string_view{base64::encode(player.codec_header)});
            }
            w.end_object();
        }
        if (start.artwork) {
            w.key("artwork");
            artwork::write_channels(w, *start.artwork);
        }
        if (start.visualizer) {
            w.key("visualizer");
            visualizer::write_stream_start(w, *start.visualizer);
        }
        if (start.iclforge) {
            w.key(player::kObjectKey);
            player::write_stream_start(w, *start.iclforge);
        }
    });
}

std::expected<StreamStart, MessageError> read_stream_start(json::Value payload, const RoleFilter& roles) {
    const std::optional<std::int64_t> transmitted = payload["server_transmitted"].as_int();
    if (!transmitted) {
        return malformed();
    }
    StreamStart start;
    start.server_transmitted = *transmitted;
    if (const json::Value object = payload["artwork"]; object.exists() && roles.reads(artwork::kRole)) {
        start.artwork = artwork::read_channels(object, 0);
        if (!start.artwork) {
            return malformed();
        }
    }
    if (const json::Value object = payload["visualizer"]; object.exists() && roles.reads(visualizer::kRole)) {
        start.visualizer = visualizer::read_stream_start(object);
        if (!start.visualizer) {
            return malformed();
        }
    }
    if (const json::Value object = payload["player"]; object.exists() && roles.reads(kPlayerRole)) {
        bool bad = false;
        const std::optional<AudioFormat> format = read_format(object, bad);
        PlayerStream player;
        if (bad || !format || !read_codec_header(object, *format, player.codec_header)) {
            return malformed();
        }
        player.format = *format;
        start.player = std::move(player);
    }
    if (const json::Value extension = payload[player::kObjectKey]; extension.exists() && roles.reads(player::kRole)) {
        start.iclforge = player::read_stream_start(extension);
        if (!start.iclforge) {
            return bad_extension();
        }
    }
    return start;
}

std::string write_stream_clear(const StreamClear& clear) {
    return envelope("stream/clear", [&](json::Writer& w) {
        w.member("server_transmitted", clear.server_transmitted);
        if (clear.from_timestamp) {
            w.member("from_timestamp", *clear.from_timestamp);
        }
        if (clear.roles) {
            write_strings(w, "roles", *clear.roles);
        }
    });
}

std::expected<StreamClear, MessageError> read_stream_clear(json::Value payload) {
    const std::optional<std::int64_t> transmitted = payload["server_transmitted"].as_int();
    if (!transmitted) {
        return malformed();
    }
    StreamClear clear;
    clear.server_transmitted = *transmitted;
    if (const json::Value from = payload["from_timestamp"]; from.exists()) {
        clear.from_timestamp = from.as_int();
        if (!clear.from_timestamp) {
            return malformed();
        }
    }
    constexpr std::array<std::string_view, 2> kClearable{"player", "visualizer"};
    if (!read_role_list(payload["roles"], kClearable, clear.roles)) {
        return malformed();
    }
    return clear;
}

std::string write_stream_end(const StreamEnd& end) {
    return envelope("stream/end", [&](json::Writer& w) {
        if (end.roles) {
            write_strings(w, "roles", *end.roles);
        }
    });
}

std::expected<StreamEnd, MessageError> read_stream_end(json::Value payload) {
    StreamEnd end;
    constexpr std::array<std::string_view, 3> kStreams{"player", "artwork", "visualizer"};
    if (!read_role_list(payload["roles"], kStreams, end.roles)) {
        return malformed();
    }
    return end;
}

// --- client-stream/start and client-stream/end ------------------------------------------

std::string write_client_stream_start(const ClientStreamStart& start) {
    return envelope("client-stream/start", [&](json::Writer& w) {
        w.key("source")
            .begin_object()
            .member("codec", codec_name(start.format.codec))
            .member("channels", start.format.channels)
            .member("sample_rate", start.format.sample_rate)
            .member("bit_depth", start.format.bit_depth);
        if (!start.codec_header.empty()) {
            w.member("codec_header", std::string_view{base64::encode(start.codec_header)});
        }
        w.end_object();
    });
}

std::expected<std::optional<ClientStreamStart>, MessageError> read_client_stream_start(json::Value payload,
                                                                                       const RoleFilter& roles) {
    const json::Value object = payload["source"];
    if (!object.exists() || !roles.reads(source::kRole)) {
        return std::nullopt;
    }
    bool bad = false;
    const std::optional<AudioFormat> format = read_format(object, bad);
    ClientStreamStart start;
    if (bad || !format || !read_codec_header(object, *format, start.codec_header)) {
        return malformed();
    }
    start.format = *format;
    return start;
}

std::string write_client_stream_end() {
    return envelope("client-stream/end", [](json::Writer& w) {
        w.key("roles").begin_array().string("source").end_array();
    });
}

std::expected<ClientStreamEnd, MessageError> read_client_stream_end(json::Value payload) {
    ClientStreamEnd end;
    constexpr std::array<std::string_view, 1> kStreams{"source"};
    std::optional<std::vector<std::string>> roles;
    if (!read_role_list(payload["roles"], kStreams, roles)) {
        return malformed();
    }
    end.source = !roles || std::find(roles->begin(), roles->end(), "source") != roles->end();
    return end;
}

// --- group/update -----------------------------------------------------------------------

std::string write_group_update(const GroupUpdate& update) {
    return envelope("group/update", [&](json::Writer& w) {
        w.member("playback_state", find_name(kPlaybackStates, update.playback_state))
            .member("group_id", std::string_view{update.group_id})
            .member("group_name", clip_utf8(update.group_name, kMaxNameBytes));
    });
}

std::expected<GroupUpdate, MessageError> read_group_update(json::Value payload) {
    const std::optional<PlaybackState> state = find_value(kPlaybackStates, payload["playback_state"]);
    std::optional<std::string> id = payload["group_id"].as_string();
    std::optional<std::string> name = read_text(payload["group_name"], kMaxNameBytes);
    std::array<std::uint8_t, kGroupIdBytes> id_bytes{};
    if (!state || !id || !base64url::decode_exact(*id, id_bytes) || !name) {
        return malformed();
    }
    return GroupUpdate{.playback_state = *state, .group_id = std::move(*id), .group_name = std::move(*name)};
}

// --- client/goodbye, client/leave, server/unpair ----------------------------------------

std::string write_client_goodbye(GoodbyeReason reason) {
    return envelope("client/goodbye", [&](json::Writer& w) {
        w.member("reason", find_name(kGoodbyeReasons, reason));
    });
}

std::expected<GoodbyeReason, MessageError> read_client_goodbye(json::Value payload) {
    if (!payload["reason"].is_string()) {
        return malformed();
    }
    return find_value(kGoodbyeReasons, payload["reason"]).value_or(GoodbyeReason::kUnrecognized);
}

std::string write_client_leave() {
    return empty_envelope("client/leave");
}

std::string write_server_unpair() {
    return empty_envelope("server/unpair");
}

}  // namespace iclforge::sendspin::messages
