#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/state_roles.hpp"
#include "iclforge/sendspin/stream_roles.hpp"

// Sendspin's JSON messages after the Noise handshake (messaging.md, Core messages;
// roles/player/v1.md), each a struct with a writer and a reader. The pairing messages have a header of their own, and so do the objects of the other
// roles (state_roles.hpp, stream_roles.hpp) and of `_iclforge_player@v1` (iclforge_player.hpp),
// which the messages here carry.
//
// Every message is {"type": "<type>", "payload": {...}}. A session parses the text into a
// json::Document, reads the type with read_envelope(), and hands the payload to that type's
// reader. Readers follow the specification's rules for what they do not know: unknown
// members are ignored, and so are the entries of a list that says its unknown entries are, and the
// objects of roles that are not active (RoleFilter). A required member that is missing, and any
// member of the wrong type or outside the range or length its definition gives, makes the message
// malformed, on which the receiver closes the connection (messaging.md, Invalid fields).
//
// Writers return the whole message text. Strings a peer sent are decoded copies, bounded by
// the message's own size, and names longer than a message allows are cut (plain_text.hpp).

namespace iclforge::inline v1::sendspin::messages {

inline constexpr std::string_view kPlayerRole = "player@v1";

enum class MessageError : std::uint8_t {
    // A protocol error: the receiver closes the connection.
    kMalformed,
    // The message is sound but its `_iclforge_player` object is not one this version reads. The
    // receiver ignores the message, so that two versions of Hearth stay connected.
    kExtension,
};

// The roles whose objects a reader reads. An object of a role that is not active is ignored and its
// values are left unvalidated (messaging.md, server/activate), and on a connection without the
// `playback` activity so are the audio and visualizer objects of a stream/start.
class RoleFilter {
   public:
    // Every role.
    RoleFilter() = default;
    // The roles in `active`, which must outlive the filter.
    explicit RoleFilter(std::span<const std::string> active, bool playback = true)
        : active_(active), every_(false), playback_(playback) {}

    [[nodiscard]] bool reads(std::string_view role) const;

   private:
    std::span<const std::string> active_;
    bool every_ = true;
    bool playback_ = true;
};

struct Envelope {
    // Points into the Document's text.
    std::string_view type;
    json::Value payload;
};

// The type and payload of a message, or nothing when the text is not an object with a
// string `type` and an object `payload`.
[[nodiscard]] std::optional<Envelope> read_envelope(const json::Document& document);

// --- Shared values --------------------------------------------------------------------

enum class Codec : std::uint8_t {
    kOpus,
    kFlac,
    kPcm,
};

[[nodiscard]] std::string_view codec_name(Codec codec);
[[nodiscard]] std::optional<Codec> parse_codec(std::string_view name);

struct AudioFormat {
    Codec codec = Codec::kPcm;
    std::int32_t channels = 2;
    std::int32_t sample_rate = 48000;
    // Meaningful for PCM and FLAC. Opus takes any value and ignores it, also in a comparison.
    std::int32_t bit_depth = 16;

    friend bool operator==(const AudioFormat& a, const AudioFormat& b);
};

// Whether `header` is the 42-byte FLAC codec_header of `format`: the fLaC marker and a STREAMINFO
// block with its sample rate, channels and bit depth (roles/player/v1.md, Codec framing).
[[nodiscard]] bool is_flac_header(std::span<const std::uint8_t> header, const AudioFormat& format);

enum class PlayerCommand : std::uint8_t {
    kVolume,
    kMute,
    kSetOutputDelay,
};

// --- server/hello and client/hello ------------------------------------------------------

struct ServerHello {
    std::string name;
    // BCP 47 tags in the operator's order; empty when not sent. A writer sends the first eight of
    // at most 35 bytes.
    std::vector<std::string> languages;
    // source@v1_support: the codecs a server that supports the role takes; empty when it does not.
    std::vector<Codec> source_codecs;
};

[[nodiscard]] std::string write_server_hello(const ServerHello& hello);
[[nodiscard]] std::expected<ServerHello, MessageError> read_server_hello(json::Value payload);

struct DeviceInfo {
    // Empty when not sent.
    std::string product_name;
    std::string manufacturer;
    std::string software_version;
    std::string mac_address;
};

struct PlayerSupport {
    // In the player's order of preference; entries with a codec the reader does not know
    // are left out.
    std::vector<AudioFormat> supported_formats;
    std::uint64_t buffer_capacity = 0;
};

enum class PairMethod : std::uint8_t {
    kPairingPsk,
    kDynamicCode,
    kStaticCode,
};

enum class SecretLocation : std::uint8_t {
    kDevice,
    kLeaflet,
    kOperator,
};

enum class OutChannel : std::uint8_t {
    kDisplay,
    kSpeaker,
};

enum class CodeFormat : std::uint8_t {
    kDigits,
    kQrCode,
};

struct PairMethodDescriptor {
    PairMethod method = PairMethod::kPairingPsk;
    // Pairing PSK and static code.
    std::vector<SecretLocation> locations;
    // Dynamic code.
    std::vector<OutChannel> out_channels;
    // Dynamic code.
    std::vector<CodeFormat> formats;
};

struct ClientHello {
    std::string name;
    DeviceInfo device_info;
    std::vector<std::string> supported_roles;
    std::optional<PlayerSupport> player_support;
    // Read as nothing when the object is absent or one player::read_support refuses: the
    // message stands, and a server does not activate the role.
    std::optional<player::Support> iclforge_support;
    std::vector<PairMethodDescriptor> pair_methods;
    bool unpaired_access = false;
    // Nothing when absent.
    std::optional<visualizer::Support> visualizer_support = std::nullopt;
};

// Support objects are read only for the roles the client lists.
[[nodiscard]] std::string write_client_hello(const ClientHello& hello);

// The specification's rules for supported_pair_methods: an unrecognised method is ignored, and a
// dynamic-code descriptor left with no recognised format or channel counts as unrecognised.
[[nodiscard]] std::expected<ClientHello, MessageError> read_client_hello(json::Value payload);

// --- server/activate --------------------------------------------------------------------

enum class Activity : std::uint8_t {
    kPlayback,
    kPairing,
};

struct PairingActivation {
    // Nothing when the method is not one the reader recognises, which a client answers
    // with pair/abort reason method_not_supported.
    std::optional<PairMethod> method;
    // Dynamic code: the emission format; nothing when it is not one the reader recognises.
    std::optional<CodeFormat> format;
};

struct Activate {
    std::vector<Activity> activities;
    // Absent: the roles last declared persist.
    std::optional<std::vector<std::string>> active_roles;
    // Present exactly when `activities` holds kPairing.
    std::optional<PairingActivation> pairing;
};

// An unrecognised method is not written.
[[nodiscard]] std::string write_activate(const Activate& activate);
// Malformed when an activity is repeated or unknown, or `pairing` is missing while `activities` holds
// kPairing. A `pairing` object without kPairing is ignored.
[[nodiscard]] std::expected<Activate, MessageError> read_activate(json::Value payload);

// --- client/time and server/time --------------------------------------------------------

struct ClientTime {
    std::int64_t client_transmitted = 0;
};

struct ServerTime {
    std::int64_t client_transmitted = 0;
    std::int64_t server_received = 0;
    std::int64_t server_transmitted = 0;
};

[[nodiscard]] std::string write_client_time(const ClientTime& time);
[[nodiscard]] std::expected<ClientTime, MessageError> read_client_time(json::Value payload);
[[nodiscard]] std::string write_server_time(const ServerTime& time);
[[nodiscard]] std::expected<ServerTime, MessageError> read_server_time(json::Value payload);

// --- client/state -----------------------------------------------------------------------

struct PlayerState {
    // Each required when the player lists the matching command.
    std::optional<std::int32_t> volume;
    std::optional<bool> muted;
    // 0 to 5,000.
    std::int32_t output_delay_ms = 0;
    std::int32_t required_lead_time_ms = 0;
    // 0 to 5,000; a writer caps it.
    std::int32_t min_buffer_ms = 0;
    std::vector<PlayerCommand> supported_commands;
    // The format the player prefers now.
    std::optional<AudioFormat> format;
};

// What a server may ask of the client itself, apart from its roles.
enum class ClientLevelCommand : std::uint8_t {
    kSetName,
};

// The `client` object: sent by a client that takes one of those commands on some connection.
struct ClientObject {
    // What the client takes on this connection; empty for none.
    std::vector<ClientLevelCommand> supported_commands;
    // The name the client has now, in place of client/hello's.
    std::string name;

    friend bool operator==(const ClientObject&, const ClientObject&) = default;
};

struct ClientState {
    bool available = false;
    std::optional<PlayerState> player;
    std::optional<player::State> iclforge;
    std::optional<source::State> source = std::nullopt;
    std::optional<artwork::Channels> artwork = std::nullopt;
    std::optional<visualizer::State> visualizer = std::nullopt;
    std::optional<ClientObject> client = std::nullopt;
};

[[nodiscard]] std::string write_client_state(const ClientState& state);
[[nodiscard]] std::expected<ClientState, MessageError> read_client_state(json::Value payload,
                                                                        const RoleFilter& roles = {});

// --- server/command ---------------------------------------------------------------------

struct PlayerCommandMessage {
    PlayerCommand command = PlayerCommand::kVolume;
    std::int32_t volume = 0;
    bool mute = false;
    std::int32_t output_delay_ms = 0;
};

struct ClientLevelCommandMessage {
    ClientLevelCommand command = ClientLevelCommand::kSetName;
    // kSetName: the client's new name.
    std::string name;
};

struct ServerCommand {
    std::optional<PlayerCommandMessage> player;
    std::optional<player::CommandMessage> iclforge;
    // Read only: a settings command player::read_command refused, with the revision it named,
    // for the sink's settings_error. The message is not malformed.
    std::optional<player::SettingsError> iclforge_refused;
    std::optional<source::CommandMessage> source = std::nullopt;
    std::optional<ClientLevelCommandMessage> client = std::nullopt;
};

[[nodiscard]] std::string write_server_command(const ServerCommand& command);
// A client, player or source command the reader does not know is left out: the peer cannot have listed it,
// and one that is not listed is ignored.
[[nodiscard]] std::expected<ServerCommand, MessageError> read_server_command(json::Value payload,
                                                                            const RoleFilter& roles = {});

// --- server/state and client/command ----------------------------------------------------

// A role object left out leaves the role's state as it is and any scheduled update in place.
struct ServerState {
    std::optional<metadata::State> metadata = std::nullopt;
    std::optional<controller::State> controller = std::nullopt;
    std::optional<color::State> color = std::nullopt;
};

[[nodiscard]] std::string write_server_state(const ServerState& state);
[[nodiscard]] std::expected<ServerState, MessageError> read_server_state(json::Value payload,
                                                                        const RoleFilter& roles = {});

struct ClientCommand {
    std::optional<controller::CommandMessage> controller = std::nullopt;
    // _iclforge_player@v1's request, for the singer's karaoke choice (D8).
    std::optional<player::Request> iclforge = std::nullopt;
};

[[nodiscard]] std::string write_client_command(const ClientCommand& command);
// A controller command the reader does not know is left out.
[[nodiscard]] std::expected<ClientCommand, MessageError> read_client_command(json::Value payload,
                                                                            const RoleFilter& roles = {});

// --- stream/start, stream/clear and stream/end ------------------------------------------

struct PlayerStream {
    AudioFormat format;
    // Decoded from standard Base64: is_flac_header() for FLAC, empty otherwise.
    std::vector<std::uint8_t> codec_header;
};

struct StreamStart {
    std::int64_t server_transmitted = 0;
    std::optional<PlayerStream> player;
    std::optional<player::StreamStart> iclforge;
    std::optional<artwork::Channels> artwork = std::nullopt;
    std::optional<visualizer::StreamStart> visualizer = std::nullopt;
};

// `roles` absent means every role the message covers.
struct StreamClear {
    std::int64_t server_transmitted = 0;
    // Server time: what plays before it is kept. Absent: everything is cleared.
    std::optional<std::int64_t> from_timestamp;
    std::optional<std::vector<std::string>> roles;
};

struct StreamEnd {
    std::optional<std::vector<std::string>> roles;
};

[[nodiscard]] std::string write_stream_start(const StreamStart& start);
[[nodiscard]] std::expected<StreamStart, MessageError> read_stream_start(json::Value payload,
                                                                        const RoleFilter& roles = {});
[[nodiscard]] std::string write_stream_clear(const StreamClear& clear);
[[nodiscard]] std::expected<StreamClear, MessageError> read_stream_clear(json::Value payload);
[[nodiscard]] std::string write_stream_end(const StreamEnd& end);
[[nodiscard]] std::expected<StreamEnd, MessageError> read_stream_end(json::Value payload);

// --- client-stream/start and client-stream/end (source@v1) ------------------------------

struct ClientStreamStart {
    AudioFormat format;
    // As PlayerStream's.
    std::vector<std::uint8_t> codec_header;
};

struct ClientStreamEnd {
    // Whether the input stream is among those it ends.
    bool source = false;
};

[[nodiscard]] std::string write_client_stream_start(const ClientStreamStart& start);
// Nothing when the message has no source object, or one for a role that is not active.
[[nodiscard]] std::expected<std::optional<ClientStreamStart>, MessageError> read_client_stream_start(
    json::Value payload, const RoleFilter& roles = {});
[[nodiscard]] std::string write_client_stream_end();
[[nodiscard]] std::expected<ClientStreamEnd, MessageError> read_client_stream_end(json::Value payload);

// --- group/update -----------------------------------------------------------------------

enum class PlaybackState : std::uint8_t {
    kPlaying,
    kStopped,
};

struct GroupUpdate {
    PlaybackState playback_state = PlaybackState::kStopped;
    // 32 random bytes as 43 characters of base64url.
    std::string group_id;
    std::string group_name;
};

[[nodiscard]] std::string write_group_update(const GroupUpdate& update);
[[nodiscard]] std::expected<GroupUpdate, MessageError> read_group_update(json::Value payload);

// --- client/goodbye, client/leave, server/unpair ----------------------------------------

enum class GoodbyeReason : std::uint8_t {
    kAnotherServer,
    kShutdown,
    kRestart,
    kUserRequest,
    kUnauthorized,
    kPairingRequired,
    kConcurrentAttempt,
    kUnpaired,
    // Read only: a reason a later revision defines.
    kUnrecognized,
};

[[nodiscard]] std::string write_client_goodbye(GoodbyeReason reason);
[[nodiscard]] std::expected<GoodbyeReason, MessageError> read_client_goodbye(json::Value payload);

// No payload fields.
[[nodiscard]] std::string write_client_leave();
[[nodiscard]] std::string write_server_unpair();

}  // namespace iclforge::sendspin::messages
