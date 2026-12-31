#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/noise.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"
#include "iclforge/sendspin/server_store.hpp"
#include "iclforge/sendspin/state_roles.hpp"
#include "iclforge/sendspin/stream_roles.hpp"
#include "iclforge/sendspin/websocket.hpp"

// A Sendspin server on a computer: every connection to its clients, whichever side dialled, and
// the groups that play to them.
//
// The host listens for clients that dial it and advertises _sendspin-server._tcp, browses for
// players that advertise _sendspin._tcp and dials them, and runs a ServerSession under a
// SessionDriver for each connection. It decides each client's activation from the store: a paired
// client, or an approved one on the Sentinel that offers unpaired access, gets playback with
// player@v1; a client whose token the operator entered is re-handshaken to its pairing PSK and
// paired by it; any other waits with no activities until the operator pairs or approves it. A
// paired client that offers _iclforge_player@v1 gets that role instead of player@v1.
//
// Groups play one programme to several clients: a member playing player@v1 gets the programme's
// PCM in the first of its formats the group can produce from it (PCM or FLAC at any depth, Opus at
// 48 kHz), and a member playing _iclforge_player@v1 gets the coded stream's bursts, all on one
// timeline started far enough ahead for the member that needs the most lead. A member whose
// connection is slower than the programme for so long that a chunk still waits here at its play time
// is sent no more until what waits has gone, and then goes on with the others: it loses that part of
// the programme, not the rest of it, and the others are not held up.
//
// The other roles are activated by policy:
// controller@v1, metadata@v1 and color@v1 for any client that lists them, artwork@v1 and
// visualizer@v1 for a client that lists them, and source@v1 only for a client the operator has
// allowed it, on a host that takes sources. A client in no group is told of one of its own, stopped
// and with nothing to show. A group gives its members' roles the programme's metadata,
// colours, transport, artwork and visualizer frames, and applies a controller's volume and mute to
// its players. A member that leaves by client/leave, or reports itself unavailable, stops taking
// part and is not started again until the group's next start.
//
// Thread-safe. Events arrive on the host's own thread.

namespace iclforge::inline v1::sendspin {

struct ServerHostOptions {
    noise::KeyPair identity;
    std::string name = "Hearth";
    std::vector<std::string> languages{"en"};
    // The codecs the events take source@v1 streams in, FLAC and PCM among them; empty for a host
    // that takes no sources.
    std::vector<messages::Codec> source_codecs{};
    std::string address = "0.0.0.0";
    // The port to listen on for clients that dial: 8927 by default, 0 for any, none for none.
    std::optional<std::uint16_t> port = transport::websocket::kServerPort;
    bool advertise = true;
    bool browse = true;
    // The IPv4 interfaces to advertise and browse on; empty for every one.
    std::vector<std::string> mdns_interfaces;
    // How a client's URL is dialled: over a WebSocket when empty. A test gives its own, for a
    // connection that is slow or that fails.
    std::function<std::expected<std::unique_ptr<transport::Connection>, transport::websocket::ConnectError>(
        const std::string& url)>
        connect{};
};

// What the host knows of one connected client.
struct ClientView {
    crypto::Key32 client_key{};
    std::string client_id;
    // The client's latest name, and whether it lets this host change it: ServerHost::rename().
    std::string name;
    bool takes_name = false;
    std::string peer;
    // The URL the host dialled for the client; empty for a client that dialled the host.
    std::string url;
    handshake::PskCategory psk = handshake::PskCategory::kSentinel;
    // A client the store holds a record for, that could not use it (connection.md, Sentinel
    // Fallback): it needs pairing again.
    bool credential_mismatch = false;
    bool hello = false;
    // Empty until hello arrives; DeviceInfo's own fields are empty in turn
    // when the client did not send them (DeviceInfo's own comment).
    messages::DeviceInfo device_info;
    bool offers_unpaired_access = false;
    std::vector<messages::PairMethod> pair_methods;
    // A pairing activity is declared; an attempt runs under it (pairing_attempt) until it pairs
    // or ends, and one that ended leaves the activity declared until the host decides again.
    bool pairing = false;
    bool pairing_attempt = false;
    bool wants_code = false;
    // The client holds the attempt back until its operator opens a pairing window on it, and the
    // sentence it sent for this host's operator, if any: what to do there. The client is not
    // authenticated yet, so a caller shows the sentence as the device's own.
    bool pairing_held_back = false;
    std::optional<std::string> pairing_message;
    // How many times the attempts on this connection have asked for a code: once a round
    // (pairing.md, rounds). A code entered and then another request means it did not match -
    // whichever of the two a caller hears about first.
    std::uint32_t code_requests = 0;
    // A playback role is active: player@v1, or _iclforge_player@v1 when `bursts`.
    bool playing = false;
    bool bursts = false;
    // The client's first client/state has arrived, and what it says of its availability.
    bool reported = false;
    bool available = false;
    std::optional<messages::PlayerState> player_state;
    std::optional<messages::PlayerSupport> player_support;
    std::optional<player::State> iclforge_state;
    std::optional<player::Support> iclforge_support;
    // The roles the client lists and the roles active on its connection, with the other roles'
    // support and client/state objects.
    std::vector<std::string> supported_roles;
    std::vector<std::string> active_roles;
    std::optional<visualizer::Support> visualizer_support;
    std::optional<artwork::Channels> artwork_state;
    std::optional<visualizer::State> visualizer_state;
    std::optional<source::State> source_state;
};

class ServerHostEvents {
   public:
    ServerHostEvents() = default;
    virtual ~ServerHostEvents() = default;
    ServerHostEvents(const ServerHostEvents&) = delete;
    ServerHostEvents& operator=(const ServerHostEvents&) = delete;
    ServerHostEvents(ServerHostEvents&&) = delete;
    ServerHostEvents& operator=(ServerHostEvents&&) = delete;

    // A client connected, or what the host knows of it changed.
    virtual void on_client(const ClientView& client) = 0;
    // The client's last connection ended. A second connection to a client the host already holds
    // is closed without this: the client is still connected.
    virtual void on_client_gone(const std::string& client_id) = 0;
    // A connection the host dialled at `url` ended before the client said hello. `answered` is
    // false when the dial itself failed (nothing answered, or not with a WebSocket), true when the
    // WebSocket opened but the handshake did not complete, as when the client holds a pairing
    // record for another server identity (connection.md, E8). A connection that got as far as
    // hello ends with on_client_gone() instead.
    virtual void on_dial_failed(const std::string& /*url*/, bool /*answered*/) {}
    // The client sent client/goodbye, its own reason for the disconnect that follows shortly as
    // on_client_gone(): kAnotherServer when a connection of equal or higher rank displaced this
    // one, kConcurrentAttempt when this one's own activation was rejected because another
    // server's pairing attempt was already in progress on the client (Arbiter's own protection
    // for an attempt underway, arbiter.hpp) - both readable as "something else is using this
    // client" without this host ever seeing that rival connection itself (issue #876). The other
    // reasons (shutdown, restart, user request, unauthorized, pairing required, unpaired) are the
    // client's own choice or this host's, and already knowable from the call that caused them.
    virtual void on_client_goodbye(const std::string& /*client_id*/, messages::GoodbyeReason /*reason*/) {}
    // The pairing attempt with a client waits for the operator's code: ServerHost::enter_code().
    virtual void on_pairing_code_wanted(const std::string& client_id) = 0;
    virtual void on_paired(const std::string& client_id) = 0;
    virtual void on_pairing_ended(const std::string& client_id, std::optional<pairing_messages::AbortReason> reason) = 0;
    virtual void on_log(std::string_view line) = 0;

    // A controller@v1 command from a member of group `group_id` that is the engine's to carry out:
    // play, pause, stop, next, previous, repeat, shuffle and seeks. The group applies volume and
    // mute itself.
    virtual void on_controller_command(const std::string& /*group_id*/, const std::string& /*client_id*/,
                                       const controller::CommandMessage& /*command*/) {}
    // _iclforge_player@v1: a member's request for the singer's karaoke choice (D8), cut to the keys
    // its support object listed. `group_id` is the group the client is in, empty for one that is in
    // none. The singer's choice is the host's to hold: it applies a request as it would the
    // singer's own change, or ignores it.
    virtual void on_sink_request(const std::string& /*group_id*/, const std::string& /*client_id*/,
                                 const player::Request& /*request*/) {}
    // source@v1: a client's input stream began or changed format, one chunk captured from
    // `timestamp_us` on the server clock, and its end.
    virtual void on_source_stream_start(const std::string& /*client_id*/, const messages::ClientStreamStart& /*start*/) {}
    virtual void on_source_audio(const std::string& /*client_id*/, std::int64_t /*timestamp_us*/,
                                 std::span<const std::uint8_t> /*frame*/) {}
    virtual void on_source_stream_end(const std::string& /*client_id*/) {}
};

class Group;

class ServerHost {
   public:
    // `store` and `events` are borrowed: both must outlive the host, whose destructor is the last
    // thing to call into them.
    [[nodiscard]] static std::expected<std::unique_ptr<ServerHost>, std::string> start(ServerHostOptions options,
                                                                                       ServerStore& store,
                                                                                       ServerHostEvents& events);
    ~ServerHost();
    ServerHost(const ServerHost&) = delete;
    ServerHost& operator=(const ServerHost&) = delete;
    ServerHost(ServerHost&&) = delete;
    ServerHost& operator=(ServerHost&&) = delete;

    // The port the host listens on for clients that dial it; nothing while it does not.
    [[nodiscard]] std::optional<std::uint16_t> port() const;
    // Listens from now on, for a host started with no port: 0 takes any free one. `pages` are
    // served on the same port, for a client that is a web page: only one of these pages, among a
    // browser's, can then connect (websocket.hpp, from_own_page()). Nothing is advertised. False
    // when the port cannot be bound, and for a host that listens already.
    bool listen(std::uint16_t port, std::vector<transport::websocket::Page> pages = {});
    // Stops that, and ends the connections the clients dialled.
    void stop_listening();
    [[nodiscard]] std::string server_id() const;

    // Dials a client at a ws:// URL, on the host's thread.
    void dial(const std::string& url);
    // Dials a client at a ws:// URL to pair it by a code method it offers, as pair() does for a
    // client already connected: the connection's first activation is the pairing, which a client
    // another server holds admits beside that server, where it refuses an activation with no
    // activities (connection.md, Multiple servers). A connection to `url` that has not yet said
    // hello, or has not yet been activated, takes the request instead of a second dial. False for
    // the pairing-PSK method, which pairs by enter_pairing_token().
    bool dial_to_pair(const std::string& url, messages::PairMethod method, std::optional<messages::CodeFormat> format);

    [[nodiscard]] std::vector<ClientView> clients() const;
    [[nodiscard]] std::optional<ClientView> client(const std::string& client_id) const;

    // The operator entered a client's SP:0 token: the client pairs by its pairing PSK as soon as
    // it is connected. False for text that is not such a token.
    bool enter_pairing_token(std::string_view token);
    // Pairs a connected client by a code method it offers.
    bool pair(const std::string& client_id, messages::PairMethod method, std::optional<messages::CodeFormat> format);
    bool enter_code(const std::string& client_id, const pairing_flow::Code& code);
    bool cancel_pairing(const std::string& client_id);
    // Sends a client playing _iclforge_player@v1 a command its state lists, settings checked
    // against its support object first (ServerSession::iclforge_command). False when the client is
    // not connected or the session refuses it.
    bool iclforge_command(const std::string& client_id, const player::CommandMessage& command);
    // Plays a client that lists both _iclforge_player@v1 and player@v1 on player@v1's PCM, rather
    // than on the extension role, or (use false) puts it back. A paired Hearth sink is otherwise
    // always on the extension role, whose streams are bursts only: a stream it does not list is
    // sent it nothing, where PCM from this host would play. A client that does not list player@v1
    // stays on the extension role. The role moves on the live connection, as roles do at an
    // activation; a play already under way keeps the role it started with, and the change is
    // taken at the group's next start.
    //
    // `max_chunk_bytes` is the most audio one chunk to this client may carry, for a sink that
    // takes small chunks (a board's message limit is a few KB). It counts the samples only: a
    // chunk's header and its encryption tag come on top. 0 leaves it to what the sink states in its
    // support object (max_chunk_bytes there, header included), and to 20 ms a chunk where it
    // states none. A figure given here wins over the sink's. Whatever the limit, a sink whose
    // buffer (player_support.buffer_capacity) holds under a second of the stream is sent units of
    // at most 10 ms: a long unit stalls a shallow buffer more often than a short one. False when
    // the client is not connected.
    //
    // `channels` is the width of PCM to play it, when a group's programme carries more than one
    // (Group::Programme::more_pcm): the first format its player lists with that many channels,
    // where 0 takes the first it lists that the programme can produce. A client held for PCM
    // is not started on a burst stream while its role is still moving, so a group that has
    // been told what each sink gets never sends one the other form. Nor does the group begin its
    // timeline while such a client is still moving, for up to a second, so that it is sent the
    // programme from its first frame: a member that is started after the timeline has begun is
    // sent it from the frame the group has reached, and never what went before.
    //
    // `codec` is the codec to play it in, where its player lists more than one that the programme
    // can make: PCM, or Opus for a sink on a link that cannot carry PCM (a twelfth of the bytes,
    // and lossy). Unset takes the first format it lists, which a player lists its preference
    // first in. A sink that lists none of that codec is not started.
    bool use_pcm(const std::string& client_id, bool use, std::size_t max_chunk_bytes = 0,
                 std::int32_t channels = 0, std::optional<messages::Codec> codec = std::nullopt);
    // Approves a client for unpaired access, or withdraws the approval.
    bool approve(const std::string& client_id, bool approved);
    bool unpair(const std::string& client_id);

    // Ends the connection to a client. It keeps its pairing, and nothing here dials it again. False
    // for a client that is not connected.
    bool disconnect(const std::string& client_id);
    // Lets a client that lists source@v1 have the role, which the host activates for no client
    // without this, paired or not (roles/source/v1.md, Unpaired access), or withdraws it.
    bool allow_source(const std::string& client_id, bool allowed);
    // Asks a source to stream, or to stop, with `unsupported_format` when the format it announced is
    // not one the host can take.
    bool start_source(const std::string& client_id);
    bool stop_source(const std::string& client_id, bool unsupported_format = false);
    // The operator's new name for a client (ClientView::takes_name), and for a source's input, empty
    // to remove it, where ClientView::source_state lists the command. The client keeps the name and
    // reports it. Of a longer name, the first 64 bytes are sent. False when the client does not take it.
    bool rename(const std::string& client_id, const std::string& name);
    bool name_source(const std::string& client_id, const std::string& name);

    [[nodiscard]] std::shared_ptr<Group> make_group(std::string name);

   private:
    friend class HostConnection;
    friend class HostBrowseListener;
    friend class Group;
    struct State;
    explicit ServerHost(std::shared_ptr<State> state);
    // Shared with every Group made here, which may outlive the host (Group's own comment).
    std::shared_ptr<State> state_;
};

// One programme to several clients on one timeline. A group may outlive its host - an
// application that hands one to its player cannot always order the two - but once the host has
// gone it has no connected members, so every call on it does nothing.
class Group {
   public:
    ~Group();
    Group(const Group&) = delete;
    Group& operator=(const Group&) = delete;
    Group(Group&&) = delete;
    Group& operator=(Group&&) = delete;

    [[nodiscard]] const std::string& id() const;

    // A client joins; it starts receiving at the next audio pushed once it can play.
    void add(const std::string& client_id);
    void remove(const std::string& client_id);
    // Holds a client back (or, with `held` false, lets it go): while held it is sent none of the
    // group's programme, neither the coded stream nor PCM, whichever role it is on. For a member
    // the host has found takes the programme in neither form. It takes effect at the group's next
    // start, as ServerHost::use_pcm() does; a programme under way keeps sending to it. Kept
    // across start() and stop(), and forgotten when the client is removed.
    void hold(const std::string& client_id, bool held);

    // What the group volume and mute see for one of its members right now:
    // its own reported volume and mute, and whether its active playback role
    // lists the commands - the same facts set_group_volume()'s own
    // redistribution reads for every member. Nothing when the client is not
    // a member, is not connected right now, or has no playback role active
    // yet.
    [[nodiscard]] std::optional<controller::Player> member_player(const std::string& client_id) const;
    // Sets one member's volume or mute directly: unlike set_group_volume(),
    // no redistribution across the rest of the group - only this member's
    // own player is asked, whatever the group's own volume and mute end up
    // reading as a result. Silently does nothing for a client_id that is not
    // a member, is not connected right now, or whose active role does not
    // list the command.
    void set_member_volume(const std::string& client_id, std::int32_t volume);
    void set_member_muted(const std::string& client_id, bool muted);
    // Sets the group's own volume or mute, redistributed across every member
    // that supports it - the same arithmetic (state_roles.hpp's
    // set_group_volume()) a controller@v1 client's own kVolume/kMute command
    // already applies, for the hosting application to call without one.
    void set_group_volume(std::int32_t volume);
    void set_group_muted(bool muted);

    struct Programme {
        // The PCM push() takes, for members playing player@v1: interleaved at its bit depth, in
        // 32 bits. Nothing for a programme only members playing _iclforge_player@v1 can play.
        std::optional<messages::AudioFormat> pcm;
        // The same programme rendered to other widths, for members whose players take PCM of
        // another channel count: each at `pcm`'s sample rate and depth, none at a width another
        // has. push_variants() takes one block of each. A member gets the variant whose width its
        // player lists and ServerHost::use_pcm() asked for, or, with none asked, the first of its
        // listed formats any variant produces. Empty for a programme of one width, which push()
        // takes. A member whose player lists none of the widths is not started.
        std::vector<messages::AudioFormat> more_pcm{};
        // For players that do not offer _iclforge_player@v1, which say nothing of their speakers
        // and take channels in the order of a WAVE file: for each variant, `pcm` first, which
        // channel of push()'s block goes to each of the player's. No value is a variant that no
        // such player is sent, and a variant past the end, or with an empty order, goes as it is
        // pushed.
        std::vector<std::optional<std::vector<std::uint8_t>>> player_orders{};
        // The coded stream push_burst() takes, for members playing _iclforge_player@v1.
        std::optional<player::StreamStart> bursts;
        // A source that can be read ahead: it may start with more lead, and gains lead without a
        // gap when a member comes to need more. Any other is live.
        bool buffered = false;
    };
    // Starts a programme. With both forms, frame n of the PCM is sample n of the stream as the
    // library decodes it, at the same sample rate.
    bool start(const Programme& programme);
    // Encodes and sends the frames in `interleaved`, or none while it is too early for them or a
    // member's player holds enough, so a caller paces a buffered source by trying again shortly.
    // Returns the number of frames taken.
    [[nodiscard]] std::size_t push(std::span<const std::int32_t> interleaved);
    // The same frames of every variant of the programme: `variants[0]` is `Programme::pcm`'s
    // block and the rest follow `more_pcm`'s order, each interleaved at its own width. The frames
    // taken are those every block holds, so one that is short holds the rest back. A call that
    // does not give a block of every variant takes nothing, and so does push() on a programme that
    // has more than one: a member would otherwise fall behind the group's timeline. On the terms
    // of push() otherwise.
    [[nodiscard]] std::size_t push_variants(
        std::span<const std::span<const std::int32_t>> variants);

    struct Burst {
        // The burst's Pc and Pd as iclforge::containers::iec61937 writes them, and the
        // elementary-stream bytes they describe.
        std::uint16_t pc = 0;
        std::uint16_t pd = 0;
        std::span<const std::uint8_t> payload;
        // The programme frame that is the burst's first decoded sample.
        std::int64_t frame = 0;
        // The samples it decodes to: 1,536 for AC-3 and E-AC-3, and an AC-4
        // frame's length, which follows its frame rate.
        std::int64_t frames = 1536;
    };
    // Sends one burst to every member playing _iclforge_player@v1; false, taking nothing, on the
    // same terms as push().
    [[nodiscard]] bool push_burst(const Burst& burst);
    // The last of the programme has been pushed: sends what the members' encoders still hold, which
    // is audio short of a whole unit and a codec's look-ahead. Call it then, and stop() once the
    // programme has played, since a player drops what it has not played at stream/end. More audio
    // can be pushed after it.
    void finish();
    // Ends the programme: finish(), less any unit whose play time has passed, then stream/end.
    void stop();

    // What the group shows to members with the other roles. Each reaches the members whose role is
    // active now, and a member when it joins or its role becomes active; a member that leaves, or is
    // left when the group goes, has its state roles cleared and its artwork and visualizer streams
    // ended.
    //
    // metadata@v1's state.
    void set_metadata(std::optional<metadata::State> state);
    // color@v1's state, moved to the contrast the role requires (color::with_contrast) first.
    void set_colors(std::optional<color::State> state);

    // What the engine can do with the programme, for controller@v1: the commands it carries out
    // among play, pause, stop, next, previous, the repeat and shuffle commands and the seeks, with
    // its repeat, shuffle and seek range. The group adds volume and mute while a member supports
    // them, with the group volume and mute its players give, and carries out those two itself.
    struct Transport {
        std::vector<controller::Command> commands;
        controller::Repeat repeat = controller::Repeat::kOff;
        bool shuffle = false;
        std::optional<std::int64_t> seek_max_ms;
    };
    void set_transport(std::optional<Transport> transport);

    // artwork@v1: the image for a channel's source, encoded in its format at exactly its size,
    // scaled to fit and padded with black, never cropped (roles/artwork/v1.md); nothing when there
    // is none. Called with the group's lock held, on whichever thread set or needs the image.
    using ArtworkImage =
        std::function<std::optional<std::vector<std::uint8_t>>(artwork::Source, artwork::Format, std::int32_t, std::int32_t)>;
    // The programme's artwork from `timestamp_us` on the server clock; an empty function clears it.
    void set_artwork(std::int64_t timestamp_us, ArtworkImage image);

    // visualizer@v1: the types the engine analyses the programme for, at up to `rate_max` frames a
    // second, and whether its beats mark downbeats; then each frame, to the members that asked for
    // its type. A frame a member's stream cannot take now is not sent to it.
    void set_visualizer(std::vector<visualizer::Type> types, std::int32_t rate_max, bool tracks_downbeats);
    void push_visualizer(const visualizer::Frame& frame);

    // When frame n of the programme plays, on the server clock, less n at the sample rate; nothing
    // before the programme starts. It holds for the frames still to be sent: in a programme that is
    // not `buffered` it moves later when a member comes to need more lead than the group has.
    [[nodiscard]] std::optional<std::int64_t> start_time() const;
    [[nodiscard]] std::size_t members_playing() const;

   private:
    friend class ServerHost;
    struct State;
    explicit Group(std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
};

}  // namespace iclforge::sendspin
