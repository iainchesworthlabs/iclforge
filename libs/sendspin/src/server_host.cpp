#include "iclforge/sendspin/server_host.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <expected>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/base64url.hpp"
#include "iclforge/sendspin/chunks.hpp"
#include "iclforge/sendspin/codec.hpp"
#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/discovery.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/handshake_session.hpp"
#include "iclforge/sendspin/mdns.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/pairing.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"
#include "iclforge/sendspin/server_session.hpp"
#include "iclforge/sendspin/server_store.hpp"
#include "iclforge/sendspin/session.hpp"
#include "iclforge/sendspin/session_driver.hpp"
#include "iclforge/sendspin/transport.hpp"
#include "iclforge/sendspin/websocket.hpp"

namespace iclforge::inline v1::sendspin {

namespace {

namespace m = messages;
namespace hs = handshake;
namespace pm = pairing_messages;
namespace websocket = transport::websocket;
using crypto::Key32;

using m::kPlayerRole;
// How far past its lead a group reads a buffered source ahead.
constexpr std::int64_t kReadAhead = 1'500'000;
// The lead every group adds for the network, above what its players ask for.
constexpr std::int64_t kNetworkLead = 100'000;
// The most of a player's required lead time, or of its minimum buffer, that a group gives it. The
// lead is one member's word that every member waits by.
constexpr std::int64_t kLongestLeadMs = 30'000;
// A unit's longest play time, which a group counts each queued unit of a codec other than PCM
// as lasting. A PCM unit is counted as lasting what its bytes make.
constexpr std::int64_t kLongestUnit = 150'000;
// A PCM sink whose buffer (player_support.buffer_capacity) holds less than kShallowBuffer of the
// stream is sent units of at most kShortUnit. On a board with such a buffer, a unit's bytes
// arriving late stalls the whole unit, and the longer the unit the more often and the longer the
// stall: an ESP32-C6, 48 KB, dropped out a median 2 times in 15 s on 10 ms units and 22 on 21 ms
// ones, the same stream over the same link.
constexpr std::int64_t kShallowBuffer = 1'000'000;
constexpr std::int64_t kShortUnit = 10'000;
constexpr std::chrono::seconds kRedialAfter{10};
// The longest a group holds the start of its timeline for a member the host has moved onto
// player@v1 (ServerHost::use_pcm()) that is still moving: a few milliseconds on a loopback, and
// more to a board over Wi-Fi. One that has not moved by then is left behind, as a member that is
// not there is, and plays from the frame the group has reached when it does.
constexpr std::int64_t kSettleWait = 1'000'000;

[[nodiscard]] bool contains(const std::vector<std::string>& roles, std::string_view role) {
    return std::find(roles.begin(), roles.end(), role) != roles.end();
}

// A group's identifier (messaging.md, group/update): 32 random bytes in base64url.
[[nodiscard]] std::string new_group_id() {
    std::array<std::uint8_t, 32> bytes{};
    (void)crypto::random_bytes(bytes);
    return base64url::encode(bytes);
}

// A sample at `from` bits as one at `to` bits.
[[nodiscard]] std::int32_t rescaled(std::int32_t sample, std::int32_t from, std::int32_t to) {
    if (to > from) {
        return static_cast<std::int32_t>(static_cast<std::uint32_t>(sample) << static_cast<unsigned>(to - from));
    }
    return sample >> static_cast<unsigned>(from - to);
}

[[nodiscard]] bool producible(const m::AudioFormat& wanted, const m::AudioFormat& source) {
    if (wanted.channels != source.channels || wanted.sample_rate != source.sample_rate) {
        return false;
    }
    if (wanted.codec == m::Codec::kOpus) {
        return wanted.sample_rate == 48000 && wanted.channels <= 2;
    }
    return wanted.bit_depth == 16 || wanted.bit_depth == 24 || wanted.bit_depth == 32;
}

}  // namespace

class HostConnection;

struct ServerHost::State {
    ServerHostOptions options;
    ServerStore* store = nullptr;
    ServerHostEvents* events = nullptr;
    SteadyClock clock;

    mutable std::mutex mutex;
    std::map<std::uint64_t, std::shared_ptr<HostConnection>> connections;
    std::uint64_t next_id = 1;
    struct Requested {
        m::PairMethod method = m::PairMethod::kDynamicCode;
        std::optional<m::CodeFormat> format;
    };
    std::map<Key32, Requested> requested;
    // Pairings asked for by URL (dial_to_pair()), before the client behind it is known: the
    // connection dialled there moves its entry into `requested` when it decides.
    std::map<std::string, Requested> requested_at;
    // Services browsing found, by URL, and when to dial each again; and each one's URL by instance
    // name, so a service browsing loses is not dialled again.
    std::map<std::string, std::chrono::steady_clock::time_point> redial;
    std::map<std::string, std::string> found_urls;
    // The clients the operator has allowed source@v1, and every group made, which the host tells
    // of a member's changes.
    std::set<Key32> sources;
    // The clients the host plays on player@v1's PCM although they offer the extension role
    // (use_pcm()), each with the most audio a chunk to it may carry (0: no limit) and the channel
    // count of the PCM it is to get (0: the first its player lists that the programme can make),
    // and the codec it is to get it in (unset: the first its player lists).
    struct PcmRequest {
        std::size_t max_chunk_bytes = 0;
        std::int32_t channels = 0;
        std::optional<m::Codec> codec{};
    };
    std::map<Key32, PcmRequest> pcm_clients;
    std::vector<std::weak_ptr<Group::State>> groups;

    std::mutex posted_mutex;
    std::condition_variable posted_changed;
    std::deque<std::function<void()>> posted;
    bool stopping = false;
    std::thread worker;

    // Under its own mutex: listen() and stop_listening() replace it while the host runs. The lock
    // is held while a listener stops, so its workers take only `mutex` and `posted_mutex`.
    mutable std::mutex listener_mutex;
    std::unique_ptr<websocket::Listener> listener;
    std::unique_ptr<discovery::Advertiser> advertiser;
    std::unique_ptr<discovery::BrowseListener> browse_listener;
    std::unique_ptr<discovery::Browser> browser;

    void post(std::function<void()> work) {
        {
            const std::lock_guard lock(posted_mutex);
            posted.push_back(std::move(work));
        }
        posted_changed.notify_all();
    }

    void log(std::string_view line) { events->on_log(line); }

    bool listen(std::uint16_t port, std::vector<websocket::Page> pages) {
        const std::lock_guard lock(listener_mutex);
        if (listener) {
            return false;
        }
        websocket::ListenerOptions listening;
        listening.address = options.address;
        listening.port = port;
        listening.max_connections = 32;
        listening.pages = std::move(pages);
        listener = websocket::Listener::start(
            std::move(listening), [this](std::unique_ptr<transport::Connection> transport) {
                accept(std::move(transport), {});
            });
        return listener != nullptr;
    }

    void run();
    void accept(std::unique_ptr<transport::Connection> transport, std::string url);
    void dial(const std::string& url);
    void remove(std::uint64_t id);
    [[nodiscard]] std::shared_ptr<HostConnection> find(const std::string& client_id) const;
    [[nodiscard]] std::vector<std::shared_ptr<HostConnection>> all() const;
    [[nodiscard]] std::vector<std::shared_ptr<Group::State>> live_groups();
    // A client's state or roles changed: every group it belongs to brings its members' roles up to
    // date. On the host's thread.
    void member_changed(const std::string& client_id);
    // A controller@v1 command from a client: volume and mute for its group, the rest for the engine.
    void controller_command(const std::string& client_id, const controller::CommandMessage& command);
    void sink_request(const std::string& client_id, const player::Request& request);
    // The client left its group (client/leave): it stops taking part in the programme.
    void left(const std::string& client_id);
};

// One connection to a client, whichever side dialled.
class HostConnection final : public ServerListener, public std::enable_shared_from_this<HostConnection> {
   public:
    HostConnection(ServerHost::State& host, std::uint64_t id, std::string url) : host_(&host), id_(id), url_(std::move(url)) {
        const ServerKeyringAdapter& keys = keyring_;
        session_.emplace(ServerConfig{.identity = host.options.identity,
                                      .name = host.options.name,
                                      .languages = host.options.languages,
                                      .source_codecs = host.options.source_codecs,
                                      .max_message_bytes = 4 * 1024 * 1024},
                         keys, *this, host.clock);
    }

    ~HostConnection() override { driver_.reset(); }
    HostConnection(const HostConnection&) = delete;
    HostConnection& operator=(const HostConnection&) = delete;
    HostConnection(HostConnection&&) = delete;
    HostConnection& operator=(HostConnection&&) = delete;

    // Makes the driver, which every other call here uses: before the host's other threads can find
    // this connection.
    void attach(std::unique_ptr<transport::Connection> transport) {
        peer_ = transport->peer();
        ServerHost::State* host = host_;
        driver_ = std::make_unique<SessionDriver>(
            std::move(transport),
            DrivenSession{.receive = [this](const transport::Frame& frame) { return session_->receive(frame); },
                          .tick = [this] { return session_->tick(); },
                          .next_tick_us = [this] { return session_->next_tick_us(); },
                          .ended = [host, id = id_] { host->post([host, id] { host->remove(id); }); }});
    }

    // Starts the driver's threads: once the host holds this connection, since its end removes it.
    void start() { driver_->start(); }

    // Tells the client of its group, when that is not what it was last told.
    void tell_group(m::PlaybackState state, const std::string& id, const std::string& name) {
        const m::GroupUpdate update{.playback_state = state, .group_id = id, .group_name = name};
        const bool told = driver_->inspect([&] {
            const std::optional<m::GroupUpdate>& last = session_->group();
            return last && last->playback_state == state && last->group_id == id && last->group_name == name;
        });
        if (!told) {
            (void)driver_->call([&] { return session_->update_group(update); });
        }
    }

    // The client is in no group, or takes no part in the one it is a member of: a stopped group of its
    // own, with nothing to show. `again` sends the empty states to roles that already have one.
    void show_alone(bool again) {
        const ClientView client = view();
        tell_group(m::PlaybackState::kStopped, own_group_, client.name);
        m::ServerState nothing;
        driver_->inspect([&] {
            const auto wanted = [&](std::string_view role) {
                return session_->role_active(role) && (again || !session_->state_sent(role));
            };
            const std::int64_t now = host_->clock.now_us();
            if (wanted(metadata::kRole)) {
                nothing.metadata.emplace().timestamp = now;
            }
            if (wanted(controller::kRole)) {
                nothing.controller.emplace();
            }
            if (wanted(color::kRole)) {
                nothing.color.emplace().timestamp = now;
            }
            return 0;
        });
        if (nothing.metadata || nothing.controller || nothing.color) {
            (void)driver_->call([&] { return session_->send_state(nothing); });
        }
    }

    [[nodiscard]] SessionDriver& driver() { return *driver_; }
    [[nodiscard]] ServerSession& session() { return *session_; }
    [[nodiscard]] const std::string& url() const { return url_; }
    [[nodiscard]] std::uint64_t id() const { return id_; }

    // Whether the client has said hello, and is `client_id`.
    [[nodiscard]] bool said_hello_as(const std::string& client_id) {
        return driver_->inspect(
            [&] { return session_->hello().has_value() && base64url::encode(session_->client_key()) == client_id; });
    }

    [[nodiscard]] ClientView view() {
        return driver_->inspect([&] {
            ClientView view;
            const ServerSession& session = *session_;
            view.client_key = session.client_key();
            view.client_id = base64url::encode(view.client_key);
            view.peer = peer_;
            view.url = url_;
            view.psk = session.psk_category();
            view.credential_mismatch = session.credential_mismatch();
            view.hello = session.hello().has_value();
            if (session.hello()) {
                view.name = session.hello()->name;
                view.device_info = session.hello()->device_info;
                view.offers_unpaired_access = session.hello()->unpaired_access;
                for (const m::PairMethodDescriptor& method : session.hello()->pair_methods) {
                    view.pair_methods.push_back(method.method);
                }
                view.player_support = session.hello()->player_support;
                if (contains(session.hello()->supported_roles, player::kRole)) {
                    view.iclforge_support = session.hello()->iclforge_support;
                }
                view.supported_roles = session.hello()->supported_roles;
                view.visualizer_support = session.hello()->visualizer_support;
            }
            view.pairing = session.pairing();
            view.pairing_attempt = session.pairing_attempt_running();
            view.wants_code = session.pairing_wants_code();
            view.pairing_held_back = session.pairing_held_back();
            view.pairing_message = session.pairing_message();
            view.code_requests = code_requests_;
            view.bursts = contains(session.active_roles(), player::kRole);
            view.playing = view.bursts || contains(session.active_roles(), kPlayerRole);
            view.active_roles = session.active_roles();
            if (session.state()) {
                view.reported = true;
                view.available = session.state()->available;
                if (session.state()->client) {
                    view.name = session.state()->client->name;
                    view.takes_name = !session.state()->client->supported_commands.empty();
                }
                view.player_state = session.state()->player;
                view.iclforge_state = session.state()->iclforge;
                view.artwork_state = session.state()->artwork;
                view.visualizer_state = session.state()->visualizer;
                view.source_state = session.state()->source;
            }
            return view;
        });
    }

    // Chooses the client's activation from the store and what the operator asked for. On the
    // host's thread.
    void decide() {
        const ClientView client = view();
        if (!client.hello) {
            return;
        }
        // A second connection to a client the host already holds is closed. Where the client
        // dialled both, the first is: a client dials again because it has lost that one, which the
        // host would otherwise hold until its pings went unanswered, a minute or more.
        for (const std::shared_ptr<HostConnection>& other : host_->all()) {
            if (other.get() != this && other->id() < id_ && other->view().client_key == client.client_key) {
                if (url_.empty() && other->url().empty()) {
                    host_->log(client.name + ": connected again, the first connection closed");
                    other->driver().close();
                    host_->remove(other->id());
                    continue;
                }
                host_->log(client.name + ": a second connection, closed");
                driver_->close();
                return;
            }
        }
        std::optional<ServerHost::State::Requested> requested;
        {
            const std::lock_guard lock(host_->mutex);
            if (const auto at = host_->requested_at.find(url_); !url_.empty() && at != host_->requested_at.end()) {
                // A pairing dial_to_pair() asked for at this connection's URL: now the client is
                // known, it is this client's request like any other.
                host_->requested[client.client_key] = at->second;
                host_->requested_at.erase(at);
            }
            if (const auto found = host_->requested.find(client.client_key); found != host_->requested.end()) {
                requested = found->second;
            }
        }
        const ServerStore& store = *host_->store;
        const bool approved = store.approved(client.client_key);

        // An attempt in progress is left alone. One that ended without pairing leaves the pairing
        // activity declared, which is decided again like any other: back to waiting, or a new
        // attempt the operator has asked for since.
        if (client.pairing && client.pairing_attempt) {
            return;
        }
        m::Activate activate{.activities = {}, .active_roles = std::vector<std::string>{}, .pairing = std::nullopt};
        std::optional<hs::PskChoice> rehandshake;
        std::string decision;
        switch (client.psk) {
            case hs::PskCategory::kPairing:
                activate.activities = {m::Activity::kPairing};
                activate.pairing = m::PairingActivation{.method = m::PairMethod::kPairingPsk, .format = std::nullopt};
                decision = "pairing by its pairing PSK";
                break;
            case hs::PskCategory::kLongTerm:
                if (requested && requested->method != m::PairMethod::kPairingPsk) {
                    // Paired again by a code: from the Sentinel, where code pairing runs.
                    rehandshake = hs::sentinel_choice();
                    decision = "back to the Sentinel to pair again";
                } else {
                    activate.activities = {m::Activity::kPlayback};
                    decision = "playback, paired";
                }
                break;
            case hs::PskCategory::kSentinel:
                if (requested && requested->method != m::PairMethod::kPairingPsk) {
                    activate.activities = {m::Activity::kPairing};
                    activate.pairing = m::PairingActivation{.method = requested->method, .format = requested->format};
                    decision = "pairing by a code";
                } else if (store.has_pairing_psk(client.client_key)) {
                    rehandshake = store.choose(client.client_key);
                    decision = "re-handshaking to its pairing PSK";
                } else if (approved && client.offers_unpaired_access && !client.credential_mismatch) {
                    activate.activities = {m::Activity::kPlayback};
                    decision = "playback, approved unpaired";
                } else {
                    decision = client.credential_mismatch ? "waiting: it has lost its pairing and needs pairing again"
                                                          : "waiting for pairing or approval";
                }
                break;
        }
        if (!activate.activities.empty() && activate.activities.front() == m::Activity::kPlayback) {
            std::vector<std::string> roles;
            bool wants_pcm = false;
            {
                const std::lock_guard lock(host_->mutex);
                wants_pcm = host_->pcm_clients.contains(client.client_key);
            }
            const bool offers_pcm =
                client.player_support && contains(client.supported_roles, kPlayerRole);
            // The extension role only on a long-term PSK connection, and never beside player@v1.
            // A client the
            // host was asked to play PCM to (use_pcm()) takes player@v1 instead, where it offers
            // it.
            if (client.psk == hs::PskCategory::kLongTerm && client.iclforge_support &&
                !(wants_pcm && offers_pcm)) {
                roles.emplace_back(player::kRole);
            } else if (offers_pcm) {
                roles.emplace_back(kPlayerRole);
            }
            // The other roles by policy.
            bool source_allowed = false;
            {
                const std::lock_guard lock(host_->mutex);
                source_allowed = host_->sources.contains(client.client_key);
            }
            for (const std::string_view role : {controller::kRole, metadata::kRole, color::kRole}) {
                if (contains(client.supported_roles, role)) {
                    roles.emplace_back(role);
                }
            }
            if (contains(client.supported_roles, artwork::kRole)) {
                roles.emplace_back(artwork::kRole);
            }
            if (contains(client.supported_roles, visualizer::kRole) && client.visualizer_support) {
                roles.emplace_back(visualizer::kRole);
            }
            if (source_allowed && !host_->options.source_codecs.empty() &&
                contains(client.supported_roles, source::kRole)) {
                roles.emplace_back(source::kRole);
            }
            for (const std::string& role : roles) {
                decision += " " + role;
            }
            activate.active_roles = std::move(roles);
        }
        if (decision == last_decision_) {
            return;
        }
        last_decision_ = decision;
        host_->log(client.name + ": " + decision);
        if (rehandshake) {
            (void)driver_->call([&] { return session_->rehandshake(*rehandshake); });
            return;
        }
        if (activate.activities.size() == 1 && activate.activities.front() == m::Activity::kPairing) {
            const std::lock_guard lock(host_->mutex);
            host_->requested.erase(client.client_key);
        }
        (void)driver_->call([&] { return session_->activate(activate); });
        // The roles just activated get the state their groups hold, or none.
        host_->member_changed(client.client_id);
    }

    // Forgets the last decision, so the next decide() acts again, and reports what the host now
    // knows of the client: an activation it sent, or a pairing attempt that ended, changes what
    // ClientView says (pairing, wants_code, the roles), and nothing else would report it. On the
    // host's thread.
    void reconsider() {
        last_decision_.clear();
        decide();
        report();
    }

    // Tells the host's events what it now knows of the client, once it has said hello. On the
    // host's thread.
    void report() {
        ClientView client = view();
        if (client.hello) {
            host_->events->on_client(client);
        }
    }

    // --- ServerListener, with the session lock held --------------------------------------

    void on_hello(const m::ClientHello& /*hello*/) override { post_decision(); }

    void on_state(const m::ClientState& /*state*/) override {
        post_view();
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id] { host->member_changed(client_id); });
    }
    void on_goodbye(m::GoodbyeReason reason) override {
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id, reason] { host->events->on_client_goodbye(client_id, reason); });
    }
    void on_leave() override {
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id] { host->left(client_id); });
    }

    void on_controller_command(const controller::CommandMessage& command) override {
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id, command] { host->controller_command(client_id, command); });
    }

    void on_iclforge_request(const player::Request& request) override {
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id, request] { host->sink_request(client_id, request); });
    }

    void on_source_stream_start(const m::ClientStreamStart& start) override {
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id, start] { host->events->on_source_stream_start(client_id, start); });
    }
    void on_source_audio(std::int64_t timestamp_us, std::span<const std::uint8_t> frame) override {
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id, timestamp_us, bytes = std::vector<std::uint8_t>(frame.begin(), frame.end())] {
            host->events->on_source_audio(client_id, timestamp_us, bytes);
        });
    }
    void on_source_stream_end() override {
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id] { host->events->on_source_stream_end(client_id); });
    }

    void on_pairing_held_back(const std::optional<std::string>& /*message*/) override { post_view(); }

    void on_pairing_code_wanted() override {
        ++code_requests_;
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        host->post([host, client_id] { host->events->on_pairing_code_wanted(client_id); });
        // ClientView::wants_code and code_requests changed: what the host knows of the client did.
        post_view();
    }

    bool on_paired(const Key32& client_key, const Key32& long_term_psk) override {
        const bool stored = host_->store->store_record(client_key, long_term_psk);
        const std::string client_id = base64url::encode(client_key);
        ServerHost::State* host = host_;
        host->post([host, client_id] { host->events->on_paired(client_id); });
        return stored;
    }

    void on_pairing_ended(std::optional<pm::AbortReason> reason) override {
        const std::string client_id = base64url::encode(session_->client_key());
        ServerHost::State* host = host_;
        const std::weak_ptr<HostConnection> self = weak_from_this();
        host->post([host, client_id, reason, self] {
            host->events->on_pairing_ended(client_id, reason);
            if (const std::shared_ptr<HostConnection> connection = self.lock()) {
                connection->reconsider();
            }
        });
    }

   private:
    // The key ring the session names PSKs from: the store's.
    class ServerKeyringAdapter final : public hs::ServerKeyring {
       public:
        explicit ServerKeyringAdapter(ServerStore& store) : store_(&store) {}
        [[nodiscard]] hs::PskChoice choose(const Key32& client_key) const override { return store_->choose(client_key); }

       private:
        ServerStore* store_;
    };

    void post_decision() {
        const std::weak_ptr<HostConnection> self = weak_from_this();
        host_->post([self] {
            if (const std::shared_ptr<HostConnection> connection = self.lock()) {
                connection->last_decision_.clear();
                connection->decide();
                connection->host_->events->on_client(connection->view());
            }
        });
    }

    void post_view() {
        const std::weak_ptr<HostConnection> self = weak_from_this();
        host_->post([self] {
            if (const std::shared_ptr<HostConnection> connection = self.lock()) {
                connection->host_->events->on_client(connection->view());
            }
        });
    }

    ServerHost::State* host_;
    std::uint64_t id_;
    std::string url_;
    std::string peer_;
    ServerKeyringAdapter keyring_{*host_->store};
    // The group the client is told of while it is in none.
    const std::string own_group_ = new_group_id();
    // Read and written on the host's thread, and cleared under the session lock by on_paired.
    std::string last_decision_;
    // ClientView::code_requests: counted by on_pairing_code_wanted and read by view(), both
    // under the session lock.
    std::uint32_t code_requests_ = 0;
    std::optional<ServerSession> session_;
    std::unique_ptr<SessionDriver> driver_;
};

// Browsing's events, carried to the host's thread.
class HostBrowseListener final : public discovery::BrowseListener {
   public:
    explicit HostBrowseListener(ServerHost::State& host) : host_(&host) {}

    void on_found(const discovery::Service& service) override {
        const std::optional<std::string> url = service.url();
        if (!url) {
            return;
        }
        ServerHost::State* host = host_;
        const std::string name = service.instance;
        host->post([host, url = *url, name] {
            {
                const std::lock_guard lock(host->mutex);
                if (const auto previous = host->found_urls.find(name);
                    previous != host->found_urls.end() && previous->second != url) {
                    host->redial.erase(previous->second);
                }
                host->found_urls[name] = url;
                host->redial[url] = std::chrono::steady_clock::now();
            }
            host->log("found " + name + " at " + url);
        });
    }

    void on_lost(const std::string& instance) override {
        ServerHost::State* host = host_;
        host->post([host, instance] {
            {
                const std::lock_guard lock(host->mutex);
                if (const auto lost = host->found_urls.find(instance); lost != host->found_urls.end()) {
                    host->redial.erase(lost->second);
                    host->found_urls.erase(lost);
                }
            }
            host->log("lost " + instance);
        });
    }

   private:
    ServerHost::State* host_;
};

void ServerHost::State::run() {
    std::unique_lock lock(posted_mutex);
    while (true) {
        posted_changed.wait_for(lock, std::chrono::seconds(1), [this] { return stopping || !posted.empty(); });
        if (stopping && posted.empty()) {
            return;
        }
        if (!posted.empty()) {
            std::function<void()> work = std::move(posted.front());
            posted.pop_front();
            lock.unlock();
            work();
            lock.lock();
            continue;
        }
        // Dial the services browsing found that no connection serves.
        lock.unlock();
        std::vector<std::string> due;
        {
            const std::lock_guard state(mutex);
            const auto now = std::chrono::steady_clock::now();
            for (auto& [url, at] : redial) {
                const bool served = std::any_of(connections.begin(), connections.end(),
                                                [&](const auto& entry) { return entry.second->url() == url; });
                if (!served && at <= now) {
                    due.push_back(url);
                    at = now + kRedialAfter;
                }
            }
        }
        for (const std::string& url : due) {
            dial(url);
        }
        lock.lock();
    }
}

void ServerHost::State::accept(std::unique_ptr<transport::Connection> transport, std::string url) {
    std::shared_ptr<HostConnection> connection;
    {
        const std::lock_guard lock(mutex);
        connection = std::make_shared<HostConnection>(*this, next_id++, std::move(url));
    }
    connection->attach(std::move(transport));
    {
        const std::lock_guard lock(mutex);
        connections[connection->id()] = connection;
    }
    connection->start();
}

void ServerHost::State::dial(const std::string& url) {
    std::expected<std::unique_ptr<transport::Connection>, websocket::ConnectError> dialled =
        options.connect ? options.connect(url) : websocket::connect(url);
    if (!dialled) {
        log("could not dial " + url);
        {
            // A pairing asked for there goes with the dial: a later dial is not a pairing unless
            // it is asked for again.
            const std::lock_guard lock(mutex);
            requested_at.erase(url);
        }
        events->on_dial_failed(url, false);
        return;
    }
    log("dialled " + url);
    accept(std::move(*dialled), url);
}

void ServerHost::State::remove(std::uint64_t id) {
    std::shared_ptr<HostConnection> gone;
    {
        const std::lock_guard lock(mutex);
        const auto found = connections.find(id);
        if (found == connections.end()) {
            return;
        }
        gone = std::move(found->second);
        connections.erase(found);
    }
    const ClientView client = gone->view();
    if (!client.hello) {
        if (!gone->url().empty()) {
            log("the connection to " + gone->url() + " ended before hello");
            {
                const std::lock_guard lock(mutex);
                requested_at.erase(gone->url());
            }
            events->on_dial_failed(gone->url(), true);
        }
        return;
    }
    // A second connection decide() closed leaves the client connected by its first.
    if (find(client.client_id)) {
        return;
    }
    events->on_client_gone(client.client_id);
    // Its player no longer counts towards its groups' volume and mute.
    member_changed(client.client_id);
}

std::shared_ptr<HostConnection> ServerHost::State::find(const std::string& client_id) const {
    for (const std::shared_ptr<HostConnection>& connection : all()) {
        if (connection->said_hello_as(client_id)) {
            return connection;
        }
    }
    return nullptr;
}

std::vector<std::shared_ptr<HostConnection>> ServerHost::State::all() const {
    std::vector<std::shared_ptr<HostConnection>> result;
    const std::lock_guard lock(mutex);
    for (const auto& [id, connection] : connections) {
        result.push_back(connection);
    }
    return result;
}

// --- ServerHost ------------------------------------------------------------------------------

ServerHost::ServerHost(std::shared_ptr<State> state) : state_(std::move(state)) {}

std::expected<std::unique_ptr<ServerHost>, std::string> ServerHost::start(ServerHostOptions options, ServerStore& store,
                                                                          ServerHostEvents& events) {
    auto state = std::make_shared<State>();
    state->options = std::move(options);
    state->store = &store;
    state->events = &events;
    State* raw = state.get();
    std::unique_ptr<ServerHost> host(new ServerHost(std::move(state)));
    raw->worker = std::thread([raw] { raw->run(); });

    if (raw->options.port) {
        if (!raw->listen(*raw->options.port, {})) {
            return std::unexpected("cannot listen on " + raw->options.address + ":" + std::to_string(*raw->options.port));
        }
        if (raw->options.advertise) {
            raw->advertiser = discovery::mdns::advertise(
                {.service = std::string(discovery::kServerService),
                 .instance = raw->options.name,
                 .port = raw->listener->port(),
                 .txt = {{.key = "path", .value = std::string(websocket::kPath)}, {.key = "name", .value = raw->options.name}}},
                {.interfaces = raw->options.mdns_interfaces, .host = {}});
        }
    }
    if (raw->options.browse) {
        raw->browse_listener = std::make_unique<HostBrowseListener>(*raw);
        raw->browser = discovery::mdns::browse(std::string(discovery::kPlayerService), *raw->browse_listener,
                                               {.interfaces = raw->options.mdns_interfaces, .host = {}});
    }
    return host;
}

ServerHost::~ServerHost() {
    State& state = *state_;
    state.browser.reset();
    state.advertiser.reset();
    stop_listening();
    for (const std::shared_ptr<HostConnection>& connection : state.all()) {
        connection->driver().close();
    }
    {
        const std::lock_guard lock(state.posted_mutex);
        state.stopping = true;
    }
    state.posted_changed.notify_all();
    state.worker.join();
    std::map<std::uint64_t, std::shared_ptr<HostConnection>> remaining;
    {
        const std::lock_guard lock(state.mutex);
        remaining.swap(state.connections);
    }
    remaining.clear();
}

std::optional<std::uint16_t> ServerHost::port() const {
    const std::lock_guard lock(state_->listener_mutex);
    return state_->listener ? std::optional<std::uint16_t>(state_->listener->port()) : std::nullopt;
}

bool ServerHost::listen(std::uint16_t port, std::vector<websocket::Page> pages) {
    return state_->listen(port, std::move(pages));
}

void ServerHost::stop_listening() {
    const std::lock_guard lock(state_->listener_mutex);
    if (state_->listener) {
        state_->listener->stop();
        state_->listener.reset();
    }
}

std::string ServerHost::server_id() const {
    return base64url::encode(state_->options.identity.public_key());
}

void ServerHost::dial(const std::string& url) {
    State* state = state_.get();
    state->post([state, url] { state->dial(url); });
}

bool ServerHost::dial_to_pair(const std::string& url, m::PairMethod method, std::optional<m::CodeFormat> format) {
    if (method == m::PairMethod::kPairingPsk || url.empty()) {
        return false;
    }
    State* state = state_.get();
    std::shared_ptr<HostConnection> existing;
    {
        const std::lock_guard lock(state->mutex);
        state->requested_at[url] = {.method = method, .format = format};
        for (const auto& [id, connection] : state->connections) {
            if (connection->url() == url) {
                existing = connection;
                break;
            }
        }
    }
    if (!existing) {
        state->post([state, url] { state->dial(url); });
        return true;
    }
    // Already dialled: the connection takes the request when it next decides - at its hello, or
    // now for one that has said hello (a connection its client has refused is closing, and the
    // request waits for the next dial).
    const std::weak_ptr<HostConnection> weak = existing;
    state->post([weak] {
        if (const std::shared_ptr<HostConnection> held = weak.lock()) {
            held->reconsider();
        }
    });
    return true;
}

std::vector<ClientView> ServerHost::clients() const {
    std::vector<ClientView> views;
    for (const std::shared_ptr<HostConnection>& connection : state_->all()) {
        ClientView view = connection->view();
        if (view.hello) {
            views.push_back(std::move(view));
        }
    }
    return views;
}

std::optional<ClientView> ServerHost::client(const std::string& client_id) const {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    return connection ? std::optional<ClientView>(connection->view()) : std::nullopt;
}

bool ServerHost::enter_pairing_token(std::string_view token) {
    const std::optional<pairing::PairingPskToken> decoded = pairing::decode_pairing_psk_token(token);
    if (!decoded) {
        return false;
    }
    state_->store->set_pairing_psk(decoded->client_key, decoded->pairing_psk);
    const std::string client_id = base64url::encode(decoded->client_key);
    State* state = state_.get();
    state->post([state, client_id] {
        if (const std::shared_ptr<HostConnection> connection = state->find(client_id)) {
            connection->reconsider();
        }
    });
    return true;
}

bool ServerHost::pair(const std::string& client_id, m::PairMethod method, std::optional<m::CodeFormat> format) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection || method == m::PairMethod::kPairingPsk) {
        return false;
    }
    {
        const std::lock_guard lock(state_->mutex);
        state_->requested[connection->view().client_key] = {.method = method, .format = format};
    }
    State* state = state_.get();
    const std::weak_ptr<HostConnection> weak = connection;
    state->post([weak] {
        if (const std::shared_ptr<HostConnection> held = weak.lock()) {
            held->reconsider();
        }
    });
    return true;
}

bool ServerHost::enter_code(const std::string& client_id, const pairing_flow::Code& code) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection || !connection->driver().call([&] { return connection->session().enter_code(code); }).has_value()) {
        return false;
    }
    // The attempt no longer waits for a code.
    const std::weak_ptr<HostConnection> weak = connection;
    state_->post([weak] {
        if (const std::shared_ptr<HostConnection> held = weak.lock()) {
            held->report();
        }
    });
    return true;
}

bool ServerHost::cancel_pairing(const std::string& client_id) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection ||
        !connection->driver().call([&] { return connection->session().cancel_pairing(); }).has_value()) {
        return false;
    }
    // The session has left pairing with an activation declaring nothing, which is what the host
    // would have decided anyway: only the client's view has changed.
    const std::weak_ptr<HostConnection> weak = connection;
    state_->post([weak] {
        if (const std::shared_ptr<HostConnection> held = weak.lock()) {
            held->report();
        }
    });
    return true;
}

bool ServerHost::iclforge_command(const std::string& client_id, const player::CommandMessage& command) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    return connection &&
           connection->driver().call([&] { return connection->session().iclforge_command(command); }).has_value();
}

bool ServerHost::approve(const std::string& client_id, bool approved) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection) {
        return false;
    }
    state_->store->set_approved(connection->view().client_key, approved);
    State* state = state_.get();
    const std::weak_ptr<HostConnection> weak = connection;
    state->post([weak] {
        if (const std::shared_ptr<HostConnection> held = weak.lock()) {
            held->reconsider();
        }
    });
    return true;
}

bool ServerHost::unpair(const std::string& client_id) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection) {
        return false;
    }
    const Key32 key = connection->view().client_key;
    // The client removes its own record and leaves (messaging.md, server/unpair).
    (void)connection->driver().call([&] { return connection->session().unpair(); });
    state_->store->remove_record(key);
    return true;
}

bool ServerHost::disconnect(const std::string& client_id) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection) {
        return false;
    }
    connection->driver().close();
    return true;
}

bool ServerHost::allow_source(const std::string& client_id, bool allowed) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection) {
        return false;
    }
    {
        const std::lock_guard lock(state_->mutex);
        if (allowed) {
            state_->sources.insert(connection->view().client_key);
        } else {
            state_->sources.erase(connection->view().client_key);
        }
    }
    State* state = state_.get();
    const std::weak_ptr<HostConnection> weak = connection;
    state->post([weak] {
        if (const std::shared_ptr<HostConnection> held = weak.lock()) {
            held->reconsider();
        }
    });
    return true;
}

bool ServerHost::use_pcm(const std::string& client_id, bool use, std::size_t max_chunk_bytes,
                         std::int32_t channels, std::optional<m::Codec> codec) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection) {
        return false;
    }
    {
        const std::lock_guard lock(state_->mutex);
        const Key32 key = connection->view().client_key;
        if (use) {
            state_->pcm_clients[key] = {
                .max_chunk_bytes = max_chunk_bytes, .channels = channels, .codec = codec};
        } else {
            state_->pcm_clients.erase(key);
        }
    }
    State* state = state_.get();
    const std::weak_ptr<HostConnection> weak = connection;
    state->post([weak] {
        if (const std::shared_ptr<HostConnection> held = weak.lock()) {
            held->reconsider();
        }
    });
    return true;
}

bool ServerHost::start_source(const std::string& client_id) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    return connection &&
           connection->driver()
               .call([&] { return connection->session().source_command({.command = source::Command::kStart}); })
               .has_value();
}

bool ServerHost::stop_source(const std::string& client_id, bool unsupported_format) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    return connection &&
           connection->driver()
               .call([&] {
                   return connection->session().source_command(
                       {.command = source::Command::kStop, .unsupported_format = unsupported_format});
               })
               .has_value();
}

bool ServerHost::rename(const std::string& client_id, const std::string& name) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    return connection &&
           connection->driver().call([&] { return connection->session().set_client_name(name); }).has_value();
}

bool ServerHost::name_source(const std::string& client_id, const std::string& name) {
    const std::shared_ptr<HostConnection> connection = state_->find(client_id);
    if (!connection) {
        return false;
    }
    source::CommandMessage command;
    command.command = source::Command::kSetName;
    command.name = name;
    return connection->driver().call([&] { return connection->session().source_command(command); }).has_value();
}

// --- Group ------------------------------------------------------------------------------------

struct Group::State {
    // Shared: the group may outlive the host (Group's own comment in the header).
    std::shared_ptr<ServerHost::State> host;
    std::string id;
    std::string name;

    mutable std::mutex mutex;
    std::optional<m::AudioFormat> pcm;
    // The programme rendered to other widths (Programme::more_pcm).
    std::vector<m::AudioFormat> more_pcm;
    std::vector<std::optional<std::vector<std::uint8_t>>> player_orders;
    std::optional<player::StreamStart> bursts;
    std::int64_t sample_rate = 0;
    bool buffered = false;
    std::optional<std::int64_t> start_time;
    // When the timeline stops waiting for a member that is still moving, set when it first does.
    std::optional<std::int64_t> settle_until;
    std::int64_t lead = 0;
    std::int64_t frames_pushed = 0;

    struct Member {
        std::string client_id;
        bool started = false;
        // The connection (HostConnection::id()) its stream was started on.
        std::uint64_t connection = 0;
        // The client left or became unavailable: it takes no part until the group next starts
        // (messaging.md, Server behavior when a client becomes unavailable).
        bool away = false;
        // Not started because its client is still moving onto player@v1 (use_pcm()): what
        // try_start() found the last time it looked, which is what the timeline's wait goes by.
        bool moving = false;
        // Plays _iclforge_player@v1's bursts rather than player@v1's PCM.
        bool bursts = false;
        std::optional<m::AudioFormat> format;
        // Which of the programme's PCM variants the member plays: 0 is `pcm`, n is `more_pcm[n-1]`.
        std::size_t variant = 0;
        // The variant's channel for each of the player's; empty where they are the same.
        std::vector<std::uint8_t> order;
        std::unique_ptr<codec::Encoder> encoder;
        codec::EncoderOptions encoder_options;
        // The encoder has given its last units (Group::finish()); audio after them needs a new one.
        bool finished = false;
        std::int64_t joined_frame = 0;
        std::uint64_t capacity = 0;
        // Each chunk sent and not yet played: when it has played, and its bytes. Those skipped
        // count as sent, so that the group keeps its pace and the member can go on with it.
        std::deque<std::pair<std::int64_t, std::size_t>> queued;
        std::size_t queued_bytes = 0;
        // Each chunk its connection has not taken yet: when it plays, and the driver's
        // frames_queued() with it.
        std::deque<std::pair<std::int64_t, std::uint64_t>> unsent;
        // Sent nothing until `unsent` is empty: a chunk was still there when it was due.
        bool skipping = false;
        std::int64_t lead = 0;
        // The part of `lead` that is the player's output delay: a chunk is due that much before it
        // plays.
        std::int64_t output_delay = 0;
        // The other roles: the version of each state last sent, the controller state last sent,
        // the artwork channels the images went to, and the visualizer stream started.
        std::uint64_t metadata_sent = 0;
        std::uint64_t colors_sent = 0;
        std::optional<controller::State> controller_sent;
        std::uint64_t artwork_sent = 0;
        std::optional<artwork::Channels> artwork_channels;
        std::optional<visualizer::StreamStart> visualizer_started;
    };
    std::vector<Member> members;
    // Clients held back from the programme (Group::hold()), by client_id.
    std::set<std::string> held;

    // What the other roles show, each state with a version that changes whenever it is set.
    std::optional<metadata::State> metadata;
    std::uint64_t metadata_version = 0;
    std::optional<color::State> colors;
    std::uint64_t colors_version = 0;
    std::optional<Transport> transport;
    ArtworkImage artwork;
    std::int64_t artwork_timestamp = 0;
    std::uint64_t artwork_version = 0;
    std::vector<visualizer::Type> visualizer_types;
    std::int32_t visualizer_rate = 0;
    bool tracks_downbeats = false;

    [[nodiscard]] bool playing() const { return pcm || bursts; }

    // The programme's PCM variants: `pcm` and then `more_pcm`; none while it has no PCM.
    [[nodiscard]] std::size_t variant_count() const { return pcm ? 1 + more_pcm.size() : 0; }
    [[nodiscard]] const m::AudioFormat& variant(std::size_t index) const {
        return index == 0 ? *pcm : more_pcm[index - 1];
    }
    // The channel order of a variant for a player that is not an iclforge sink
    // (Programme::player_orders); nothing where such a player is not to have the variant.
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> player_order(std::size_t index) const {
        return index < player_orders.size() ? player_orders[index] : std::vector<std::uint8_t>{};
    }

    [[nodiscard]] Member* member_of(const std::string& client_id) {
        const auto found = std::find_if(members.begin(), members.end(),
                                        [&](const Member& member) { return member.client_id == client_id; });
        return found == members.end() ? nullptr : &*found;
    }

    // The connection of a member that takes part.
    [[nodiscard]] std::shared_ptr<HostConnection> playing_member(const Member& member) const {
        return member.away ? nullptr : host->find(member.client_id);
    }

    // A member's player as the group volume sees it, from whichever playback role is active.
    [[nodiscard]] static std::optional<controller::Player> player_of(const ClientView& client) {
        if (client.bursts && client.iclforge_state) {
            const player::State& state = *client.iclforge_state;
            const auto lists = [&](player::Command command) {
                return std::find(state.supported_commands.begin(), state.supported_commands.end(), command) !=
                       state.supported_commands.end();
            };
            return controller::Player{.volume = state.volume.value_or(100),
                                      .muted = state.muted.value_or(false),
                                      .volume_supported = lists(player::Command::kVolume),
                                      .mute_supported = lists(player::Command::kMute)};
        }
        if (client.playing && client.player_state) {
            const m::PlayerState& state = *client.player_state;
            const std::vector<m::PlayerCommand>& listed = state.supported_commands;
            const auto lists = [&](m::PlayerCommand command) {
                return std::find(listed.begin(), listed.end(), command) != listed.end();
            };
            return controller::Player{.volume = state.volume.value_or(100),
                                      .muted = state.muted.value_or(false),
                                      .volume_supported = lists(m::PlayerCommand::kVolume),
                                      .mute_supported = lists(m::PlayerCommand::kMute)};
        }
        return std::nullopt;
    }

    // The controller state for the group now: the engine's transport, if it has given one, with volume and mute while a
    // player supports them and the group volume and mute its players give.
    [[nodiscard]] controller::State controller_state() {
        controller::State state;
        std::vector<controller::Player> players;
        for (const Member& member : members) {
            if (const std::shared_ptr<HostConnection> connection = playing_member(member)) {
                if (const std::optional<controller::Player> player = player_of(connection->view())) {
                    players.push_back(*player);
                }
            }
        }
        const Transport given = transport.value_or(Transport{});
        for (const controller::Command command : given.commands) {
            const bool ours = command == controller::Command::kVolume || command == controller::Command::kMute ||
                              command == controller::Command::kSwitch;
            const bool seekless = command == controller::Command::kSeek && !given.seek_max_ms;
            if (!ours && !seekless) {
                state.supported_commands.push_back(command);
            }
        }
        if (std::any_of(players.begin(), players.end(), [](const controller::Player& p) { return p.volume_supported; })) {
            state.supported_commands.push_back(controller::Command::kVolume);
        }
        if (std::any_of(players.begin(), players.end(), [](const controller::Player& p) { return p.mute_supported; })) {
            state.supported_commands.push_back(controller::Command::kMute);
        }
        state.volume = controller::group_volume(players);
        state.muted = controller::group_muted(players);
        state.repeat = given.repeat;
        state.shuffle = given.shuffle;
        state.seek_max_ms = given.seek_max_ms;
        return state;
    }

    // A controller's volume or mute, applied to the group's players (roles/controller/v1.md): the
    // volume by set_group_volume, the mute to every player that supports it. Each player that
    // changes gets one command; the controller state follows from the players' reports.
    void apply(const controller::CommandMessage& command) {
        std::vector<std::shared_ptr<HostConnection>> connections;
        std::vector<bool> extension;
        std::vector<controller::Player> players;
        for (const Member& member : members) {
            if (const std::shared_ptr<HostConnection> connection = playing_member(member)) {
                const ClientView client = connection->view();
                if (const std::optional<controller::Player> player = player_of(client)) {
                    connections.push_back(connection);
                    extension.push_back(client.bursts);
                    players.push_back(*player);
                }
            }
        }
        const std::vector<std::int32_t> volumes =
            command.command == controller::Command::kVolume ? controller::set_group_volume(players, command.volume)
                                                            : std::vector<std::int32_t>{};
        for (std::size_t i = 0; i < players.size(); ++i) {
            const bool volume = command.command == controller::Command::kVolume && players[i].volume_supported &&
                                volumes[i] != players[i].volume;
            const bool mute = command.command == controller::Command::kMute && players[i].mute_supported &&
                              players[i].muted != command.mute;
            if (!volume && !mute) {
                continue;
            }
            HostConnection& connection = *connections[i];
            if (extension[i]) {
                player::CommandMessage message;
                message.command = volume ? player::Command::kVolume : player::Command::kMute;
                message.volume = volume ? volumes[i] : 0;
                message.mute = command.mute;
                (void)connection.driver().call([&] { return connection.session().iclforge_command(message); });
            } else {
                const m::PlayerCommandMessage message{.command = volume ? m::PlayerCommand::kVolume : m::PlayerCommand::kMute,
                                                      .volume = volume ? volumes[i] : 0,
                                                      .mute = command.mute,
                                                      .output_delay_ms = 0};
                (void)connection.driver().call([&] { return connection.session().command(message); });
            }
        }
    }

    // One member's volume or mute, sent to it directly: no redistribution,
    // unlike apply()'s group-wide command - only this connection is asked,
    // on the same terms apply()'s own per-player loop already checks
    // (connected, has a playback role active, that role lists the command).
    void send_member_command(const std::string& client_id, controller::Command command, std::int32_t volume,
                             bool mute) {
        if (member_of(client_id) == nullptr) {
            return;
        }
        const std::shared_ptr<HostConnection> connection = host->find(client_id);
        if (!connection) {
            return;
        }
        const ClientView client = connection->view();
        const std::optional<controller::Player> player = player_of(client);
        if (!player) {
            return;
        }
        if ((command == controller::Command::kVolume && !player->volume_supported) ||
            (command == controller::Command::kMute && !player->mute_supported)) {
            return;
        }
        if (client.bursts) {
            player::CommandMessage message;
            message.command = command == controller::Command::kVolume ? player::Command::kVolume : player::Command::kMute;
            message.volume = volume;
            message.mute = mute;
            (void)connection->driver().call([&] { return connection->session().iclforge_command(message); });
        } else {
            const m::PlayerCommandMessage message{
                .command = command == controller::Command::kVolume ? m::PlayerCommand::kVolume : m::PlayerCommand::kMute,
                .volume = volume,
                .mute = mute,
                .output_delay_ms = 0};
            (void)connection->driver().call([&] { return connection->session().command(message); });
        }
    }

    // Stops a member taking part until the group next starts. With the group's lock held.
    void set_away(Member& member) {
        member.away = true;
        if (const std::shared_ptr<HostConnection> connection = host->find(member.client_id); connection && member.started) {
            end_stream(member, *connection);
        }
        forget(member);
        leave(member);
        member.controller_sent.reset();
        member.artwork_channels.reset();
        member.visualizer_started.reset();
    }

    static void end_stream(const Member& member, HostConnection& connection) {
        (void)connection.driver().call([&] {
            return member.bursts ? connection.session().end_burst_stream() : connection.session().end_stream();
        });
    }

    // Brings a member up to date with the group: what it is playing, and what its other roles show.
    // With the group's lock held.
    void sync_member(Member& member) {
        const std::shared_ptr<HostConnection> connection = host->find(member.client_id);
        if (!connection) {
            member.controller_sent.reset();
            member.artwork_channels.reset();
            member.visualizer_started.reset();
            return;
        }
        const ClientView client = connection->view();
        if (!member.away && client.reported && !client.available) {
            set_away(member);
        }
        if (member.away) {
            connection->show_alone(false);
            return;
        }
        if (member.started) {
            member.lead = lead_of(client, member.bursts).value_or(member.lead);
            member.output_delay = output_delay_of(client, member.bursts);
        }
        connection->tell_group(playing() ? m::PlaybackState::kPlaying : m::PlaybackState::kStopped, id, name);
        const auto active = [&](std::string_view role) { return contains(client.active_roles, role); };
        const auto sent = [&](std::string_view role) {
            return connection->driver().inspect([&] { return connection->session().state_sent(role); });
        };

        m::ServerState state;
        if (active(metadata::kRole) && (member.metadata_sent != metadata_version || !sent(metadata::kRole))) {
            state.metadata = metadata.value_or(metadata::State{});
            if (!metadata) {
                state.metadata->timestamp = host->clock.now_us();
            }
            member.metadata_sent = metadata_version;
        }
        if (active(color::kRole) && (member.colors_sent != colors_version || !sent(color::kRole))) {
            state.color = colors.value_or(color::State{});
            if (!colors) {
                state.color->timestamp = host->clock.now_us();
            }
            member.colors_sent = colors_version;
        }
        if (active(controller::kRole)) {
            const controller::State wanted = controller_state();
            if (member.controller_sent != wanted || !sent(controller::kRole)) {
                state.controller = wanted;
                member.controller_sent = wanted;
            }
        }
        if (state.metadata || state.color || state.controller) {
            const auto sent_state = connection->driver().call([&] { return connection->session().send_state(state); });
            if (!sent_state && sent_state.error() == Refusal::kScheduled) {
                // A role's first state cannot wait for its time: what is scheduled shows now.
                const std::int64_t now = host->clock.now_us();
                if (state.metadata) {
                    state.metadata->timestamp = std::min(state.metadata->timestamp, now);
                }
                if (state.color) {
                    state.color->timestamp = std::min(state.color->timestamp, now);
                }
                (void)connection->driver().call([&] { return connection->session().send_state(state); });
            }
        }

        sync_artwork(member, *connection, client);
        sync_visualizer(member, *connection, client);
    }

    void sync_artwork(Member& member, HostConnection& connection, const ClientView& client) {
        if (!contains(client.active_roles, artwork::kRole) || !client.artwork_state || !client.available) {
            member.artwork_channels.reset();
            return;
        }
        const bool streaming = connection.driver().inspect([&] { return connection.session().artwork_streaming(); });
        if (!streaming || member.artwork_channels != client.artwork_state) {
            if (!connection.driver().call([&] { return connection.session().start_artwork_stream(); }).has_value()) {
                return;
            }
            member.artwork_channels = client.artwork_state;
            member.artwork_sent = 0;
        }
        if (member.artwork_sent == artwork_version) {
            return;
        }
        member.artwork_sent = artwork_version;
        for (std::size_t channel = 0; channel < artwork::kMaxChannels; ++channel) {
            const artwork::Channel wanted = client.artwork_state->at(channel);
            if (wanted.source == artwork::Source::kNone) {
                continue;
            }
            const std::optional<std::vector<std::uint8_t>> image =
                artwork ? artwork(wanted.source, wanted.format, wanted.width, wanted.height) : std::nullopt;
            send_image(connection, channel, image ? std::span<const std::uint8_t>(*image) : std::span<const std::uint8_t>{});
        }
    }

    // One image, or a clear for none, replacing a transfer still in flight.
    void send_image(HostConnection& connection, std::size_t channel, std::span<const std::uint8_t> image) {
        if (const std::optional<std::size_t> in_flight =
                connection.driver().inspect([&] { return connection.session().artwork_transfer(); })) {
            (void)connection.driver().call([&] { return connection.session().cancel_artwork(*in_flight); });
        }
        if (!connection.driver()
                 .call([&] {
                     return connection.session().announce_artwork(channel, artwork_timestamp,
                                                                  static_cast<std::uint32_t>(image.size()));
                 })
                 .has_value()) {
            return;
        }
        constexpr std::size_t kPart = artwork::kMaxMessageBytes - 2;
        for (std::size_t offset = 0; offset < image.size(); offset += kPart) {
            const std::span<const std::uint8_t> part = image.subspan(offset, std::min(kPart, image.size() - offset));
            if (!connection.driver().call([&] { return connection.session().send_artwork_part(part); }).has_value()) {
                return;
            }
        }
    }

    void sync_visualizer(Member& member, HostConnection& connection, const ClientView& client) {
        const bool active = contains(client.active_roles, visualizer::kRole);
        // The types both the client asked for and the engine analyses, if any.
        std::optional<visualizer::StreamStart> wanted;
        if (playing() && active && client.visualizer_state && client.available) {
            wanted = visualizer::derive(*client.visualizer_state, visualizer_types, visualizer_rate, tracks_downbeats);
            if (wanted->types.empty() || wanted->rate_max < 1) {
                wanted.reset();
            }
        }
        if (!wanted) {
            if (member.visualizer_started && active) {
                (void)connection.driver().call([&] { return connection.session().end_visualizer_stream(); });
            }
            member.visualizer_started.reset();
            return;
        }
        if (member.visualizer_started != wanted &&
            connection.driver().call([&] { return connection.session().start_visualizer_stream(*wanted); }).has_value()) {
            member.visualizer_started = wanted;
        }
    }

    // A member no longer takes part: its artwork and visualizer streams end, and it is told of a
    // group of its own with nothing to show. With the group's lock held.
    void leave(const Member& member) {
        const std::shared_ptr<HostConnection> connection = host->find(member.client_id);
        if (!connection) {
            return;
        }
        if (member.artwork_channels) {
            (void)connection->driver().call([&] { return connection->session().end_artwork_stream(); });
        }
        if (member.visualizer_started) {
            (void)connection->driver().call([&] { return connection->session().end_visualizer_stream(); });
        }
        connection->show_alone(true);
    }

    // The lead a player needs from the moment a chunk is sent: its minimum buffer, or for a
    // buffered source its required lead time, beyond its output delay, and the network's.
    [[nodiscard]] std::int64_t lead_for(std::int64_t output_delay_ms, std::int64_t min_buffer_ms,
                                        std::int64_t required_lead_ms) const {
        const std::int64_t wanted = std::max(min_buffer_ms, buffered ? required_lead_ms : 0);
        return ((std::min(wanted, kLongestLeadMs) + output_delay_ms) * 1000) + kNetworkLead;
    }

    // The lead `client` asks for now, in the state of the role it plays; nothing before it has one.
    [[nodiscard]] std::optional<std::int64_t> lead_of(const ClientView& client, bool plays_bursts) const {
        if (plays_bursts && client.iclforge_state) {
            const player::State& state = *client.iclforge_state;
            return lead_for(state.output_delay_ms, state.min_buffer_ms, state.required_lead_time_ms);
        }
        if (!plays_bursts && client.player_state) {
            const m::PlayerState& state = *client.player_state;
            return lead_for(state.output_delay_ms, state.min_buffer_ms, state.required_lead_time_ms);
        }
        return std::nullopt;
    }

    [[nodiscard]] static std::int64_t output_delay_of(const ClientView& client, bool plays_bursts) {
        if (plays_bursts) {
            return client.iclforge_state ? std::int64_t{client.iclforge_state->output_delay_ms} * 1000 : 0;
        }
        return client.player_state ? std::int64_t{client.player_state->output_delay_ms} * 1000 : 0;
    }

    // Brings the group's lead to the most its playing members need now, as members join, leave and
    // change their timing (roles/player/v1.md, Server audio send constraints). A buffered source is
    // read that far ahead and the timeline stays where it is. A live one has no more to send yet,
    // so more lead moves the rest of the programme later, which is a gap in what every member
    // plays; less lead would drop audio, so there the lead is kept.
    void follow_lead() {
        std::int64_t needed = 0;
        for (const Member& member : members) {
            if (member.started) {
                needed = std::max(needed, member.lead);
            }
        }
        if (buffered) {
            lead = needed;
        } else if (needed > lead) {
            *start_time += needed - lead;
            lead = needed;
        }
    }

    // Starts `member`'s stream if its client can play the programme now. Of a member it does not
    // start it notes whether the host asked its client onto player@v1 (use_pcm()) and the client
    // is still moving there (Member::moving): on the extension role it is leaving, or on player@v1
    // without the state it owes before a stream (ServerSession::start_stream()). The note is made
    // from the one view of the client the start was decided by, and from what the session answered.
    // A second look for it, taken after the member had been passed over, saw the client's state
    // arrive in between and called a member that had not been started one that was not moving.
    void try_start(Member& member) {
        member.moving = false;
        const std::shared_ptr<HostConnection> connection = playing_member(member);
        if (!connection || !playing()) {
            return;
        }
        const ClientView client = connection->view();
        if (!client.playing || held.contains(member.client_id)) {
            return;
        }
        // What use_pcm() asked of this client, if it asked: the most audio a chunk to it may
        // carry, the width of PCM it is to get and the codec it is to get it in.
        std::optional<ServerHost::State::PcmRequest> asked;
        {
            const std::lock_guard lock(host->mutex);
            if (const auto found = host->pcm_clients.find(client.client_key);
                found != host->pcm_clients.end()) {
                asked = found->second;
            }
        }
        // Whether the host has this client on player@v1, or on its way there.
        const bool moved =
            asked && client.player_support && contains(client.supported_roles, kPlayerRole);
        member.moving = moved && (client.bursts || !client.player_state);
        if (!client.available) {
            return;
        }
        if (client.bursts) {
            // A client the host has been asked to play PCM to is moving to player@v1 (use_pcm()),
            // which takes a moment on the live connection: until it has, it is not started on
            // the burst stream it is still on, which it would be sent in the form the host
            // meant it not to have.
            if (moved) {
                return;
            }
            if (!bursts || !client.iclforge_support || !client.iclforge_state ||
                !connection->driver()
                     .call([&] { return connection->session().start_burst_stream(*bursts); })
                     .has_value()) {
                return;
            }
            member.lead = lead_of(client, true).value_or(0);
            member.output_delay = output_delay_of(client, true);
            member.capacity = client.iclforge_support->buffer_capacity;
        } else {
            if (!pcm || !client.player_support || !client.player_state) {
                return;
            }
            const ServerHost::State::PcmRequest request =
                asked.value_or(ServerHost::State::PcmRequest{});
            // The format it prefers now, or else the first of its listed formats, that the programme
            // can make, at the width and in the
            // codec asked for when one was, from whichever of the programme's variants has that
            // width.
            const m::AudioFormat* chosen = nullptr;
            std::size_t chosen_variant = 0;
            const std::vector<m::AudioFormat>& listed = client.player_support->supported_formats;
            std::vector<const m::AudioFormat*> candidates;
            if (client.player_state->format) {
                if (const auto preferred = std::find(listed.begin(), listed.end(), *client.player_state->format);
                    preferred != listed.end()) {
                    candidates.push_back(&*preferred);
                }
            }
            for (const m::AudioFormat& format : listed) {
                candidates.push_back(&format);
            }
            for (const m::AudioFormat* candidate : candidates) {
                const m::AudioFormat& format = *candidate;
                if (request.channels != 0 && format.channels != request.channels) {
                    continue;
                }
                if (request.codec && format.codec != *request.codec) {
                    continue;
                }
                for (std::size_t index = 0; index < variant_count() && chosen == nullptr; ++index) {
                    if (producible(format, variant(index)) &&
                        (client.iclforge_support || player_order(index))) {
                        chosen = &format;
                        chosen_variant = index;
                    }
                }
                if (chosen != nullptr) {
                    break;
                }
            }
            if (chosen == nullptr) {
                return;
            }
            // A client the host was asked to play small chunks to (use_pcm()) gets PCM units of as
            // many whole frames as fit its limit, where the default is 20 ms; and a sink with a
            // shallow buffer gets units of at most 10 ms.
            codec::EncoderOptions options;
            if (chosen->codec == m::Codec::kPcm) {
                std::size_t limit = request.max_chunk_bytes;
                // Where use_pcm() gave none, the limit the sink states (support.max_chunk_bytes).
                // That figure counts a chunk with its header; use_pcm()'s counts the audio alone.
                if (limit == 0 && client.iclforge_support &&
                    client.iclforge_support->max_chunk_bytes != 0) {
                    constexpr std::size_t header = kAudioChunkHeaderBytes;
                    const std::size_t stated = client.iclforge_support->max_chunk_bytes;
                    limit = stated > header ? stated - header : 1;
                }
                const auto frame_bytes = static_cast<std::size_t>(chosen->channels) *
                                         static_cast<std::size_t>(chosen->bit_depth / 8);
                if (limit != 0 && frame_bytes != 0) {
                    options.frames =
                        static_cast<std::int32_t>(std::max<std::size_t>(1, limit / frame_bytes));
                }
                // And short ones where its buffer is shallow, whatever limit it states.
                const std::uint64_t capacity = client.player_support->buffer_capacity;
                if (capacity != 0 && frame_bytes != 0 && chosen->sample_rate > 0) {
                    const auto held_us = static_cast<std::int64_t>(capacity / frame_bytes) *
                                         1'000'000 / chosen->sample_rate;
                    if (held_us < kShallowBuffer) {
                        const auto short_frames = static_cast<std::int32_t>(std::max<std::int64_t>(
                            1, chosen->sample_rate * kShortUnit / 1'000'000));
                        options.frames = options.frames == 0
                                             ? short_frames
                                             : std::min(options.frames, short_frames);
                    }
                }
            }
            std::unique_ptr<codec::Encoder> encoder = codec::make_encoder(*chosen, options);
            if (!encoder) {
                return;
            }
            const m::PlayerStream stream{.format = *chosen, .codec_header = encoder->codec_header()};
            if (const auto begun = connection->driver().call(
                    [&] { return connection->session().start_stream(stream); });
                !begun.has_value()) {
                // The view may hold the state from an earlier time on player@v1, which the session
                // does not take for the one the client owes since it took the role again.
                member.moving = moved && begun.error() == Refusal::kNoPlayerState;
                return;
            }
            member.lead = lead_of(client, false).value_or(0);
            member.output_delay = output_delay_of(client, false);
            member.format = *chosen;
            member.variant = chosen_variant;
            member.order = client.iclforge_support
                               ? std::vector<std::uint8_t>{}
                               : player_order(chosen_variant).value_or(std::vector<std::uint8_t>{});
            member.encoder = std::move(encoder);
            member.encoder_options = options;
            member.finished = false;
            member.capacity = client.player_support->buffer_capacity;
            member.joined_frame = frames_pushed;
        }
        member.bursts = client.bursts;
        member.started = true;
        member.connection = connection->id();
        host->log(client.name + " joined group " + name);
    }

    // Whether a member the host asked to move onto player@v1 (use_pcm()) is still moving, as
    // try_start() found it when it passed the member over just now. Such a member is not started,
    // and one that is started after the timeline has begun is sent the programme from the frame
    // the group has reached, and is never sent what went before: so the timeline waits for it, for
    // no longer than kSettleWait from the first time it does.
    [[nodiscard]] bool settling(std::int64_t now) {
        if (std::none_of(members.begin(), members.end(),
                         [](const Member& member) { return !member.started && member.moving; })) {
            return false;
        }
        if (!settle_until) {
            settle_until = now + kSettleWait;
        }
        return now < *settle_until;
    }

    // Starts every member whose client can play, and the timeline once one has and none that the
    // host has moved is still moving: the time now, or nothing while no member plays or one is
    // about to. `frame` is the programme frame about to be sent.
    [[nodiscard]] std::optional<std::int64_t> begin(std::int64_t frame) {
        // A member whose client has gone starts afresh if it comes back. One that came back since
        // the last push is on another connection, which has no stream yet and refuses its audio.
        for (Member& member : members) {
            if (member.started) {
                const std::shared_ptr<HostConnection> connection = host->find(member.client_id);
                if (!connection || connection->id() != member.connection) {
                    forget(member);
                }
            }
        }
        const bool heard =
            std::any_of(members.begin(), members.end(), [](const Member& member) { return member.started; });
        for (Member& member : members) {
            if (!member.started) {
                try_start(member);
            }
        }
        if (std::none_of(members.begin(), members.end(), [](const Member& member) { return member.started; })) {
            return std::nullopt;
        }
        const std::int64_t now = host->clock.now_us();
        if (!start_time) {
            if (settling(now)) {
                return std::nullopt;
            }
            // One timeline for every member, as far ahead as the member that needs the most lead.
            for (const Member& member : members) {
                lead = std::max(lead, member.lead);
            }
            start_time = now + lead;
        }
        follow_lead();
        // With no member playing, nothing was sent, and the timeline ran on. The programme goes on
        // from where it stopped: sent on the old timeline, all of it up to now would be late.
        if (!heard) {
            *start_time += std::max<std::int64_t>(0, now + lead - time_of(frame));
        }
        return now;
    }

    // When programme frame `frame` plays, on the server clock.
    [[nodiscard]] std::int64_t time_of(std::int64_t frame) const {
        return *start_time + (frame * 1'000'000 / sample_rate);
    }

    // The most `frames` frames take in a member's buffer: as PCM, which the other codecs stay within.
    [[nodiscard]] static std::size_t frames_bytes(const Member& member, std::size_t frames) {
        if (member.format->codec == m::Codec::kOpus) {
            return 0;
        }
        return frames * static_cast<std::size_t>(member.format->channels) *
               static_cast<std::size_t>(member.format->bit_depth / 8);
    }

    // Whether a chunk that plays from `frame` may go now to the members that play `to_bursts`' kind,
    // a burst of `bytes` bytes or `frames` frames of the programme's PCM: within the read-ahead, and
    // while none of them holds three quarters of its buffer capacity, nor would be taken past it.
    [[nodiscard]] bool may_send(std::int64_t frame, std::int64_t now, bool to_bursts, std::size_t bytes,
                                std::size_t frames) {
        if (time_of(frame) > now + lead + (buffered ? kReadAhead : 0)) {
            return false;
        }
        for (Member& member : members) {
            if (!member.started || member.bursts != to_bursts) {
                continue;
            }
            if (!to_bursts) {
                bytes = frames_bytes(member, frames);
            }
            while (!member.queued.empty() && member.queued.front().first <= now) {
                member.queued_bytes -= member.queued.front().second;
                member.queued.pop_front();
            }
            // A block of PCM too large for the buffer on its own goes once the buffer is empty: it is
            // sent in units, and holding it back for good would stop the programme.
            const bool fits = member.queued_bytes + bytes <= member.capacity ||
                              (!to_bursts && bytes > member.capacity && member.queued.empty());
            if (member.capacity > 0 && (member.queued_bytes > (member.capacity / 4) * 3 || !fits)) {
                return false;
            }
        }
        return true;
    }

    // Whether `member` is sent the next chunk. A connection slower than the programme leaves chunks
    // waiting in its driver, sealed in order and so past taking back. Once one is still there when
    // it is due, all that follow it would come late too, for as long as the wait is not made up. So
    // the member skips chunks until its connection has taken every one it was given, and the next
    // it gets is then as far ahead of its play time as any member's.
    [[nodiscard]] bool keeps_up(Member& member, HostConnection& connection, std::int64_t now) {
        const std::uint64_t sent = connection.driver().frames_sent();
        while (!member.unsent.empty() && member.unsent.front().second <= sent) {
            member.unsent.pop_front();
        }
        if (member.skipping ? member.unsent.empty()
                            : !member.unsent.empty() && member.unsent.front().first - member.output_delay <= now) {
            member.skipping = !member.skipping;
            host->log(connection.view().name + (member.skipping ? " has fallen behind group " : " has caught up with group ") +
                      name);
        }
        return !member.skipping;
    }

    // Gives `member` a chunk of `bytes` bytes that plays from `timestamp` until `played`, by
    // `send`, or skips it while the member is behind.
    template <class Send>
    void send_chunk(Member& member, HostConnection& connection, std::int64_t timestamp, std::int64_t played,
                    std::size_t bytes, Send&& send) {
        if (keeps_up(member, connection, host->clock.now_us())) {
            if (!connection.driver().call(std::forward<Send>(send))) {
                return;
            }
            member.unsent.emplace_back(timestamp, connection.driver().frames_queued());
        }
        member.queued.emplace_back(played, bytes);
        member.queued_bytes += bytes;
    }

    // Sends `units` from `member`'s encoder, each at its first frame's time on the group's timeline,
    // earlier by its codec's look-ahead.
    void send_units(Member& member, HostConnection& connection, const std::vector<codec::Unit>& units) {
        for (const codec::Unit& unit : units) {
            const std::int64_t timestamp =
                time_of(member.joined_frame + unit.first_frame - member.encoder->delay_frames());
            // The sink holds a unit until its samples have played. A PCM unit lasts what its
            // bytes make; another codec's is counted at the longest a unit lasts. Counting a
            // PCM unit as kLongestUnit, as every codec's once was, filled a small sink's
            // buffer with units that had already played, and the group then sent each
            // chunk after its play time (a board's ring holds 125 ms of 24-bit stereo, which
            // is less than that tail).
            std::int64_t held_us = kLongestUnit;
            if (member.format->codec == m::Codec::kPcm) {
                const std::int64_t frame_bytes = static_cast<std::int64_t>(member.format->channels) *
                                                 (member.format->bit_depth / 8);
                if (frame_bytes > 0 && member.format->sample_rate > 0) {
                    held_us = (static_cast<std::int64_t>(unit.bytes.size()) / frame_bytes) * 1'000'000 /
                              member.format->sample_rate;
                }
            }
            send_chunk(member, connection, timestamp, timestamp + held_us, kAudioChunkHeaderBytes + unit.bytes.size(),
                       [&] { return connection.session().send_audio(timestamp, unit.bytes); });
        }
    }

    // Sends what each member's encoder still holds: audio that fills no whole unit, and a codec's
    // look-ahead. A member whose rest would arrive after its play time is sent none of it.
    void finish_encoders() {
        if (!start_time) {
            return;
        }
        for (Member& member : members) {
            if (!member.started || member.bursts || member.finished) {
                continue;
            }
            const std::shared_ptr<HostConnection> connection = host->find(member.client_id);
            if (!connection) {
                continue;
            }
            member.finished = true;
            std::optional<std::vector<codec::Unit>> units = member.encoder->finish();
            if (!units) {
                continue;
            }
            const std::int64_t now = host->clock.now_us();
            std::erase_if(*units, [&](const codec::Unit& unit) {
                return time_of(member.joined_frame + unit.first_frame - member.encoder->delay_frames()) <= now;
            });
            send_units(member, *connection, *units);
        }
    }

    static void forget(Member& member) {
        member.started = false;
        member.moving = false;
        member.bursts = false;
        member.encoder.reset();
        member.finished = false;
        member.queued.clear();
        member.queued_bytes = 0;
        member.unsent.clear();
        member.skipping = false;
    }
};

Group::Group(std::shared_ptr<State> state) : state_(std::move(state)) {}

Group::~Group() {
    try {
        stop();
    } catch (const std::exception&) {
        // No memory to tell the sinks of the end: each plays what it has and gets no more.
    }
    try {
        const std::lock_guard lock(state_->mutex);
        for (const State::Member& member : state_->members) {
            state_->leave(member);
        }
        state_->members.clear();
    } catch (const std::exception&) {
        // The same: the connections stay as they are until their clients go.
    }
}

std::shared_ptr<Group> ServerHost::make_group(std::string name) {
    auto state = std::make_shared<Group::State>();
    state->host = state_;
    state->name = std::move(name);
    state->id = new_group_id();
    {
        const std::lock_guard lock(state_->mutex);
        std::erase_if(state_->groups, [](const std::weak_ptr<Group::State>& group) { return group.expired(); });
        state_->groups.push_back(state);
    }
    return std::shared_ptr<Group>(new Group(std::move(state)));
}

std::vector<std::shared_ptr<Group::State>> ServerHost::State::live_groups() {
    std::vector<std::shared_ptr<Group::State>> result;
    const std::lock_guard lock(mutex);
    for (const std::weak_ptr<Group::State>& group : groups) {
        if (std::shared_ptr<Group::State> held = group.lock()) {
            result.push_back(std::move(held));
        }
    }
    return result;
}

void ServerHost::State::member_changed(const std::string& client_id) {
    bool grouped = false;
    for (const std::shared_ptr<Group::State>& group : live_groups()) {
        const std::lock_guard lock(group->mutex);
        if (group->member_of(client_id) != nullptr) {
            // Every member: a player's volume and mute are part of each controller's group state.
            for (Group::State::Member& member : group->members) {
                group->sync_member(member);
            }
            grouped = true;
        }
    }
    if (grouped) {
        return;
    }
    if (const std::shared_ptr<HostConnection> connection = find(client_id)) {
        connection->show_alone(false);
    }
}

void ServerHost::State::left(const std::string& client_id) {
    for (const std::shared_ptr<Group::State>& group : live_groups()) {
        const std::lock_guard lock(group->mutex);
        if (Group::State::Member* member = group->member_of(client_id); member != nullptr && !member->away) {
            group->set_away(*member);
            for (Group::State::Member& each : group->members) {
                group->sync_member(each);
            }
        }
    }
}

void ServerHost::State::controller_command(const std::string& client_id, const controller::CommandMessage& command) {
    for (const std::shared_ptr<Group::State>& group : live_groups()) {
        std::string group_id;
        {
            const std::scoped_lock lock(group->mutex);
            if (group->member_of(client_id) == nullptr) {
                continue;
            }
            if (command.command == controller::Command::kVolume || command.command == controller::Command::kMute) {
                group->apply(command);
                return;
            }
            group_id = group->id;
        }
        // The callback runs without the group's lock.
        events->on_controller_command(group_id, client_id, command);
        return;
    }
    if (command.command != controller::Command::kVolume && command.command != controller::Command::kMute) {
        events->on_controller_command({}, client_id, command);
    }
}

void ServerHost::State::sink_request(const std::string& client_id, const player::Request& request) {
    // The group the sink is a member of, or none for a sink that is not in one: the callback says
    // which, and what a request means for one that is in none is the host's to decide.
    std::string group_id;
    for (const std::shared_ptr<Group::State>& group : live_groups()) {
        const std::scoped_lock lock(group->mutex);
        if (group->member_of(client_id) != nullptr) {
            group_id = group->id;
            break;
        }
    }
    // The callback runs without the group's lock.
    events->on_sink_request(group_id, client_id, request);
}

const std::string& Group::id() const {
    return state_->id;
}

void Group::add(const std::string& client_id) {
    const std::lock_guard lock(state_->mutex);
    if (State::Member* const present = state_->member_of(client_id)) {
        // One that left is grouped again.
        if (std::exchange(present->away, false)) {
            for (State::Member& each : state_->members) {
                state_->sync_member(each);
            }
        }
    } else {
        State::Member member;
        member.client_id = client_id;
        state_->members.push_back(std::move(member));
        // The newcomer's roles, and every controller's group volume and mute, which now count it.
        for (State::Member& each : state_->members) {
            state_->sync_member(each);
        }
    }
}

void Group::hold(const std::string& client_id, bool held) {
    const std::lock_guard lock(state_->mutex);
    if (held) {
        state_->held.insert(client_id);
    } else {
        state_->held.erase(client_id);
    }
}

std::optional<controller::Player> Group::member_player(const std::string& client_id) const {
    const std::lock_guard lock(state_->mutex);
    if (state_->member_of(client_id) == nullptr) {
        return std::nullopt;
    }
    const std::shared_ptr<HostConnection> connection = state_->host->find(client_id);
    if (!connection) {
        return std::nullopt;
    }
    return State::player_of(connection->view());
}

void Group::set_member_volume(const std::string& client_id, std::int32_t volume) {
    const std::lock_guard lock(state_->mutex);
    state_->send_member_command(client_id, controller::Command::kVolume, volume, false);
}

void Group::set_member_muted(const std::string& client_id, bool muted) {
    const std::lock_guard lock(state_->mutex);
    state_->send_member_command(client_id, controller::Command::kMute, 0, muted);
}

void Group::set_group_volume(std::int32_t volume) {
    const std::lock_guard lock(state_->mutex);
    state_->apply(controller::CommandMessage{.command = controller::Command::kVolume, .volume = volume});
}

void Group::set_group_muted(bool muted) {
    const std::lock_guard lock(state_->mutex);
    state_->apply(controller::CommandMessage{.command = controller::Command::kMute, .mute = muted});
}

void Group::set_metadata(std::optional<metadata::State> state) {
    const std::lock_guard lock(state_->mutex);
    state_->metadata = std::move(state);
    ++state_->metadata_version;
    for (State::Member& member : state_->members) {
        state_->sync_member(member);
    }
}

void Group::set_colors(std::optional<color::State> state) {
    const std::lock_guard lock(state_->mutex);
    state_->colors = state ? std::optional<color::State>(color::with_contrast(*state)) : std::nullopt;
    ++state_->colors_version;
    for (State::Member& member : state_->members) {
        state_->sync_member(member);
    }
}

void Group::set_transport(std::optional<Transport> transport) {
    const std::lock_guard lock(state_->mutex);
    state_->transport = std::move(transport);
    for (State::Member& member : state_->members) {
        state_->sync_member(member);
    }
}

void Group::set_artwork(std::int64_t timestamp_us, ArtworkImage image) {
    const std::lock_guard lock(state_->mutex);
    state_->artwork = std::move(image);
    state_->artwork_timestamp = timestamp_us;
    ++state_->artwork_version;
    for (State::Member& member : state_->members) {
        state_->sync_member(member);
    }
}

void Group::set_visualizer(std::vector<visualizer::Type> types, std::int32_t rate_max, bool tracks_downbeats) {
    const std::lock_guard lock(state_->mutex);
    state_->visualizer_types = std::move(types);
    state_->visualizer_rate = rate_max;
    state_->tracks_downbeats = tracks_downbeats;
    for (State::Member& member : state_->members) {
        state_->sync_member(member);
    }
}

void Group::push_visualizer(const visualizer::Frame& frame) {
    const std::lock_guard lock(state_->mutex);
    for (const State::Member& member : state_->members) {
        if (!member.visualizer_started ||
            std::find(member.visualizer_started->types.begin(), member.visualizer_started->types.end(), frame.type) ==
                member.visualizer_started->types.end()) {
            continue;
        }
        if (const std::shared_ptr<HostConnection> connection = state_->host->find(member.client_id)) {
            (void)connection->driver().call([&] { return connection->session().send_visualizer_frame(frame); });
        }
    }
}

void Group::remove(const std::string& client_id) {
    const std::lock_guard lock(state_->mutex);
    state_->held.erase(client_id);
    const auto found = std::find_if(state_->members.begin(), state_->members.end(),
                                    [&](const State::Member& member) { return member.client_id == client_id; });
    if (found == state_->members.end()) {
        return;
    }
    if (found->started) {
        if (const std::shared_ptr<HostConnection> connection = state_->host->find(client_id)) {
            State::end_stream(*found, *connection);
        }
    }
    state_->leave(*found);
    state_->members.erase(found);
    for (State::Member& member : state_->members) {
        state_->sync_member(member);
    }
}

bool Group::start(const Programme& programme) {
    const std::optional<m::AudioFormat>& pcm = programme.pcm;
    const std::optional<player::StreamStart>& bursts = programme.bursts;
    if ((!pcm && !bursts) ||
        (pcm && (pcm->codec != m::Codec::kPcm || pcm->channels < 1 || pcm->sample_rate < 1 ||
                 (pcm->bit_depth != 16 && pcm->bit_depth != 24 && pcm->bit_depth != 32))) ||
        (bursts && bursts->sample_rate < 1) || (pcm && bursts && pcm->sample_rate != bursts->sample_rate)) {
        return false;
    }
    // The other widths are the same programme at the same rate and depth, each at a width of its
    // own, and are PCM only; a programme with none has no use for them.
    if (!pcm && !programme.more_pcm.empty()) {
        return false;
    }
    std::vector<std::int32_t> widths;
    if (pcm) {
        widths.push_back(pcm->channels);
    }
    for (const m::AudioFormat& other : programme.more_pcm) {
        if (other.codec != m::Codec::kPcm || other.channels < 1 ||
            other.sample_rate != pcm->sample_rate || other.bit_depth != pcm->bit_depth ||
            std::find(widths.begin(), widths.end(), other.channels) != widths.end()) {
            return false;
        }
        widths.push_back(other.channels);
    }
    for (std::size_t index = 0; index < std::min(widths.size(), programme.player_orders.size());
         ++index) {
        const auto& order = programme.player_orders[index];
        const auto channels = static_cast<std::size_t>(widths[index]);
        if (order && !order->empty() &&
            (order->size() != channels || std::ranges::any_of(*order, [&](std::uint8_t channel) {
                 return channel >= channels;
             }))) {
            return false;
        }
    }
    stop();
    const std::lock_guard lock(state_->mutex);
    state_->pcm = pcm;
    state_->more_pcm = programme.more_pcm;
    state_->player_orders = programme.player_orders;
    state_->bursts = bursts;
    state_->sample_rate = pcm ? pcm->sample_rate : bursts->sample_rate;
    state_->buffered = programme.buffered;
    state_->start_time.reset();
    state_->settle_until.reset();
    state_->lead = 0;
    state_->frames_pushed = 0;
    for (State::Member& member : state_->members) {
        State::forget(member);
        member.away = false;
    }
    for (State::Member& member : state_->members) {
        state_->sync_member(member);
    }
    return true;
}

std::size_t Group::push(std::span<const std::int32_t> interleaved) {
    const std::array<std::span<const std::int32_t>, 1> only{interleaved};
    return push_variants(only);
}

std::size_t Group::push_variants(std::span<const std::span<const std::int32_t>> variants) {
    State& state = *state_;
    const std::lock_guard lock(state.mutex);
    // A block of every variant or none of the call: a member whose variant went without would have
    // its encoder's frame count fall behind the group's, and every later unit would be stamped
    // early.
    if (!state.pcm || variants.size() != state.variant_count()) {
        return 0;
    }
    // The frames every block holds: a block that is short holds the rest back.
    std::size_t frames = std::numeric_limits<std::size_t>::max();
    for (std::size_t index = 0; index < variants.size(); ++index) {
        frames = std::min(frames, variants[index].size() /
                                      static_cast<std::size_t>(state.variant(index).channels));
    }
    if (frames == 0) {
        return 0;
    }
    const std::optional<std::int64_t> now = state.begin(state.frames_pushed);
    if (!now || !state.may_send(state.frames_pushed, *now, false, 0, frames)) {
        return 0;
    }

    for (State::Member& member : state.members) {
        if (!member.started || member.bursts) {
            continue;
        }
        const auto channels = static_cast<std::size_t>(state.variant(member.variant).channels);
        const std::span<const std::int32_t> taken =
            variants[member.variant].first(frames * channels);
        const std::shared_ptr<HostConnection> connection = state.host->find(member.client_id);
        if (!connection) {
            // The client has gone; it starts afresh if it comes back.
            State::forget(member);
            continue;
        }
        if (member.finished) {
            // More audio after finish(): a new encoder takes it from the frame the group has reached.
            std::unique_ptr<codec::Encoder> encoder =
                codec::make_encoder(*member.format, member.encoder_options);
            if (!encoder) {
                continue;
            }
            member.encoder = std::move(encoder);
            member.joined_frame = state.frames_pushed;
            member.finished = false;
        }
        const std::int32_t depth = member.format->codec == m::Codec::kOpus ? 16 : member.format->bit_depth;
        std::vector<std::int32_t> samples(taken.begin(), taken.end());
        if (!member.order.empty()) {
            for (std::size_t sample = 0; sample < samples.size(); ++sample) {
                const std::size_t channel = sample % channels;
                samples[sample] = taken[sample - channel + member.order[channel]];
            }
        }
        if (depth != state.pcm->bit_depth) {
            for (std::int32_t& sample : samples) {
                sample = rescaled(sample, state.pcm->bit_depth, depth);
            }
        }
        const std::optional<std::vector<codec::Unit>> units = member.encoder->encode(samples);
        if (!units) {
            continue;
        }
        state.send_units(member, *connection, *units);
    }
    state.frames_pushed += static_cast<std::int64_t>(frames);
    return frames;
}

bool Group::push_burst(const Burst& burst) {
    State& state = *state_;
    const std::lock_guard lock(state.mutex);
    if (!state.bursts || burst.payload.empty()) {
        return false;
    }
    const std::size_t bytes = kBurstChunkHeaderBytes + burst.payload.size();
    const std::optional<std::int64_t> now = state.begin(burst.frame);
    if (!now || !state.may_send(burst.frame, *now, true, bytes, 0)) {
        return false;
    }
    const std::int64_t timestamp = state.time_of(burst.frame);
    // A sink holds each chunk until its samples have played.
    const std::int64_t played = state.time_of(burst.frame + burst.frames);
    for (State::Member& member : state.members) {
        if (!member.started || !member.bursts) {
            continue;
        }
        const std::shared_ptr<HostConnection> connection = state.host->find(member.client_id);
        if (!connection) {
            State::forget(member);
            continue;
        }
        state.send_chunk(member, *connection, timestamp, played, bytes, [&] {
            return connection->session().send_burst(timestamp, burst.pc, burst.pd, burst.payload);
        });
    }
    return true;
}

void Group::finish() {
    const std::lock_guard lock(state_->mutex);
    if (state_->playing()) {
        state_->finish_encoders();
    }
}

void Group::stop() {
    State& state = *state_;
    const std::lock_guard lock(state.mutex);
    if (!state.playing()) {
        return;
    }
    state.finish_encoders();
    for (State::Member& member : state.members) {
        if (!member.started) {
            continue;
        }
        if (const std::shared_ptr<HostConnection> connection = state.host->find(member.client_id)) {
            if (member.bursts) {
                (void)connection->driver().call([&] { return connection->session().end_burst_stream(); });
            } else {
                (void)connection->driver().call([&] { return connection->session().end_stream(); });
            }
        }
        State::forget(member);
    }
    state.pcm.reset();
    state.bursts.reset();
    state.start_time.reset();
    for (State::Member& member : state.members) {
        state.sync_member(member);
    }
}

std::optional<std::int64_t> Group::start_time() const {
    const std::lock_guard lock(state_->mutex);
    return state_->start_time;
}

std::size_t Group::members_playing() const {
    const std::lock_guard lock(state_->mutex);
    return static_cast<std::size_t>(std::count_if(state_->members.begin(), state_->members.end(),
                                                   [](const State::Member& member) { return member.started; }));
}

}  // namespace iclforge::sendspin
