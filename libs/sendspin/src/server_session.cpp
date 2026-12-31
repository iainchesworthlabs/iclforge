#include "iclforge/sendspin/server_session.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/channel.hpp"
#include "iclforge/sendspin/chunks.hpp"
#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/frames.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/handshake_session.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sendspin/session.hpp"
#include "iclforge/sendspin/state_roles.hpp"
#include "iclforge/sendspin/stream_roles.hpp"
#include "iclforge/sendspin/transport.hpp"

namespace iclforge::inline v1::sendspin {

namespace {

namespace m = messages;
using handshake::PskCategory;
using m::kPlayerRole;

constexpr std::size_t kMaxTokens = 4096;

[[nodiscard]] std::string_view text_of(std::span<const std::uint8_t> bytes) {
    return {static_cast<const char*>(static_cast<const void*>(bytes.data())), bytes.size()};
}

[[nodiscard]] bool contains(const std::vector<m::Activity>& activities, m::Activity activity) {
    return std::find(activities.begin(), activities.end(), activity) != activities.end();
}

[[nodiscard]] std::string_view family_of(std::string_view role) {
    return role.substr(0, role.find('@'));
}

[[nodiscard]] std::unexpected<Refusal> refuse(Refusal refusal) {
    return std::unexpected(refusal);
}

// The messages pairing.md defines that a client sends.
[[nodiscard]] bool is_pairing_message(std::string_view type) {
    return type.starts_with("client/pair-") || type == "pair/abort";
}

[[nodiscard]] const m::PairMethodDescriptor* offered(const std::vector<m::PairMethodDescriptor>& methods,
                                                     m::PairMethod method) {
    const auto found = std::find_if(methods.begin(), methods.end(),
                                    [method](const m::PairMethodDescriptor& d) { return d.method == method; });
    return found == methods.end() ? nullptr : &*found;
}

[[nodiscard]] bool contains(const std::vector<std::string>& roles, std::string_view role) {
    return std::find(roles.begin(), roles.end(), role) != roles.end();
}

// The _iclforge_player settings a server/command's text carries, read back as a client reads
// them; nothing when the reader refuses them.
[[nodiscard]] std::optional<player::Settings> settings_read_back(std::string_view text) {
    json::TokenStorage tokens;
    json::Document document;
    if (!document.parse(text, tokens, kMaxTokens)) {
        return std::nullopt;
    }
    const std::optional<m::Envelope> envelope = m::read_envelope(document);
    if (!envelope) {
        return std::nullopt;
    }
    const std::expected<m::ServerCommand, m::MessageError> read = m::read_server_command(envelope->payload);
    if (!read || !read->iclforge) {
        return std::nullopt;
    }
    return read->iclforge->settings;
}

}  // namespace

ServerSession::ServerSession(ServerConfig config, const handshake::ServerKeyring& keyring,
                             ServerListener& listener, const Clock& clock)
    : config_(std::move(config)),
      listener_(&listener),
      clock_(&clock),
      phase_started_(clock.now_us()),
      initiator_(std::make_unique<handshake::Initiator>(config_.identity, keyring)) {}

ServerSession::~ServerSession() = default;

SessionOutput ServerSession::close_silently() {
    phase_ = Phase::kClosed;
    return {.frames = {}, .close = true};
}

bool ServerSession::seal_json(std::string_view json, SessionOutput& out) {
    if (!channel_) {
        return false;
    }
    std::vector<std::vector<std::uint8_t>> sealed;
    if (!channel_->seal_json(json, sealed)) {
        phase_ = Phase::kClosed;
        out.close = true;
        return false;
    }
    for (std::vector<std::uint8_t>& ciphertext : sealed) {
        out.binary(std::move(ciphertext));
    }
    return true;
}

bool ServerSession::seal_binary(std::span<const std::uint8_t> message, SessionOutput& out) {
    if (!channel_) {
        return false;
    }
    std::vector<std::vector<std::uint8_t>> sealed;
    if (!channel_->seal(message, sealed)) {
        phase_ = Phase::kClosed;
        out.close = true;
        return false;
    }
    for (std::vector<std::uint8_t>& ciphertext : sealed) {
        out.binary(std::move(ciphertext));
    }
    return true;
}

std::expected<SessionOutput, Refusal> ServerSession::sent(SessionOutput out, bool ok) {
    if (!ok) {
        return refuse(Refusal::kCrypto);
    }
    return out;
}

SessionOutput ServerSession::receive(const transport::Frame& frame) {
    const std::int64_t arrival = clock_->now_us();
    if (phase_ == Phase::kClosed) {
        return {};
    }
    if (phase_ == Phase::kHandshake) {
        if (frame.kind != transport::FrameKind::kText || !initiator_) {
            return close_silently();
        }
        return on_handshake_text(frame.text());
    }
    if (frame.kind != transport::FrameKind::kBinary || !channel_) {
        return close_silently();
    }
    const Channel::Opened opened = channel_->open(frame.bytes);
    if (opened.error != Channel::OpenError::kNone) {
        return close_silently();
    }
    if (opened.message.empty()) {
        // A fragment of a message still arriving.
        return {};
    }
    if (opened.message.front() == message_id::kSourceFirst) {
        return on_source_chunk(opened.message);
    }
    if (opened.message.front() != message_id::kJson) {
        // No other role sends binary data to a server.
        return {};
    }
    return on_json(text_of(opened.message.subspan(1)), arrival);
}

SessionOutput ServerSession::on_handshake_text(std::string_view text) {
    const handshake::Step step = initiator_->receive(text);
    SessionOutput out;
    for (const std::string& reply : step.replies) {
        out.text(reply);
    }
    if (step.outcome == handshake::Outcome::kContinue) {
        phase_started_ = clock_->now_us();
        return out;
    }
    if (step.outcome == handshake::Outcome::kFailed) {
        phase_ = Phase::kClosed;
        out.close = true;
        return out;
    }
    out.append(established(*initiator_));
    return out;
}

SessionOutput ServerSession::established(handshake::Initiator& initiator) {
    std::optional<noise::Handshake::Transport> keys = initiator.take_keys();
    if (!keys) {
        return close_silently();
    }
    client_key_ = initiator.client_key();
    suite_ = initiator.suite();
    category_ = initiator.category();
    mismatch_ = initiator.credential_mismatch();
    crypto::wipe(pairing_psk_);
    if (category_ == PskCategory::kPairing) {
        pairing_psk_ = initiator.named_psk();
    }
    attempt_.reset();
    pairing_index_ = 0;
    phase_started_ = clock_->now_us();
    if (channel_) {
        // The keys alone change: server/activate is the first message under the new ones.
        channel_->rekey(std::move(*keys));
        initiator_.reset();
        phase_ = Phase::kReady;
        listener_->on_hello(*hello_);
        return {};
    }
    channel_.emplace(std::move(*keys), config_.max_message_bytes);
    initiator_.reset();
    SessionOutput out;
    if (!seal_json(m::write_server_hello({.name = config_.name,
                                          .languages = config_.languages,
                                          .source_codecs = config_.source_codecs}),
                   out)) {
        return close_silently();
    }
    phase_ = Phase::kHello;
    return out;
}

SessionOutput ServerSession::on_json(std::string_view text, std::int64_t arrival) {
    json::TokenStorage tokens;
    json::Document document;
    if (const auto parsed = document.parse(text, tokens, kMaxTokens); !parsed) {
        // One with more values than this reader holds is no message it reads; the rest are not JSON.
        return parsed.error == json::Error::kTooManyTokens ? SessionOutput{} : close_silently();
    }
    const std::optional<m::Envelope> envelope = m::read_envelope(document);
    if (!envelope) {
        return close_silently();
    }
    const std::string_view type = envelope->type;
    const json::Value payload = envelope->payload;

    if (type == "noise/handshake") {
        if (phase_ != Phase::kRehandshake || !initiator_) {
            return close_silently();
        }
        const handshake::Step step = initiator_->receive(text);
        if (step.outcome != handshake::Outcome::kEstablished) {
            return close_silently();
        }
        return established(*initiator_);
    }
    if (type == "client/goodbye") {
        if (const auto reason = m::read_client_goodbye(payload)) {
            listener_->on_goodbye(*reason);
        }
        return close_silently();
    }
    if (phase_ == Phase::kHello) {
        if (type != "client/hello") {
            return {};
        }
        std::expected<m::ClientHello, m::MessageError> hello = m::read_client_hello(payload);
        if (!hello) {
            return close_silently();
        }
        hello_ = std::move(*hello);
        phase_ = Phase::kReady;
        listener_->on_hello(*hello_);
        return {};
    }
    if (!activated_) {
        // Nothing else comes before the first activation.
        return {};
    }
    // During a re-handshake the client's messages under the old keys count as if it had not started,
    // except these, whose answers could not go out (connection.md, Re-handshake).
    if (is_pairing_message(type)) {
        return phase_ == Phase::kActive ? on_pairing_message(type, payload, arrival) : SessionOutput{};
    }
    if (type == "client/time") {
        const auto time = m::read_client_time(payload);
        if (!time) {
            return close_silently();
        }
        if (phase_ != Phase::kActive) {
            return {};
        }
        SessionOutput out;
        // server_transmitted is taken as late as possible, just before sealing (messaging.md,
        // Transmit timestamps).
        const std::string reply = m::write_server_time({.client_transmitted = time->client_transmitted,
                                                        .server_received = arrival,
                                                        .server_transmitted = clock_->now_us()});
        if (!seal_json(reply, out)) {
            return close_silently();
        }
        return out;
    }
    if (type == "client/state") {
        return on_state(payload);
    }
    if (type == "client/leave") {
        listener_->on_leave();
        return {};
    }
    if (type == "client/command") {
        return on_command(payload);
    }
    if (type == "client-stream/start") {
        return on_source_stream(payload);
    }
    if (type == "client-stream/end") {
        return on_source_stream_end(payload);
    }
    return {};
}

SessionOutput ServerSession::on_state(json::Value payload) {
    std::expected<m::ClientState, m::MessageError> state = m::read_client_state(payload, m::RoleFilter(active_roles_));
    if (!state) {
        return state.error() == m::MessageError::kMalformed ? close_silently() : SessionOutput{};
    }
    player_state_received_ = player_state_received_ || state->player;
    iclforge_state_received_ = iclforge_state_received_ || state->iclforge;
    artwork_state_received_ = artwork_state_received_ || state->artwork;
    visualizer_state_received_ = visualizer_state_received_ || state->visualizer;
    source_state_received_ = source_state_received_ || state->source;
    // Omitting a role object leaves that role's state as it was (messaging.md, client/state),
    // for a role still active.
    if (state_) {
        const auto keep = [&]<class T>(std::optional<T>& next, const std::optional<T>& previous, std::string_view role) {
            if (!next && holds(role)) {
                next = previous;
            }
        };
        keep(state->player, state_->player, kPlayerRole);
        keep(state->iclforge, state_->iclforge, player::kRole);
        keep(state->artwork, state_->artwork, artwork::kRole);
        keep(state->visualizer, state_->visualizer, visualizer::kRole);
        keep(state->source, state_->source, source::kRole);
        if (!state->client) {
            state->client = state_->client;
        }
    }
    state_ = std::move(*state);
    listener_->on_state(*state_);
    return {};
}

SessionOutput ServerSession::on_command(json::Value payload) {
    const auto command = m::read_client_command(payload, m::RoleFilter(active_roles_));
    if (!command) {
        return command.error() == m::MessageError::kMalformed ? close_silently() : SessionOutput{};
    }
    if (command->iclforge && hello_->iclforge_support) {
        // A sink's request: only the keys it listed, and only while it plays the role.
        if (const std::optional<player::Request> accepted =
                player::accept_request(*command->iclforge, *hello_->iclforge_support)) {
            listener_->on_iclforge_request(*accepted);
        }
    }
    if (!command->controller || !controller_state_) {
        return {};
    }
    // Only a command the latest controller state lists, and a seek inside its range
    // (roles/controller/v1.md).
    const controller::CommandMessage& which = *command->controller;
    const std::vector<controller::Command>& listed = controller_state_->supported_commands;
    if (std::find(listed.begin(), listed.end(), which.command) == listed.end() ||
        (which.command == controller::Command::kSeek &&
         (!controller_state_->seek_max_ms || which.position_ms > *controller_state_->seek_max_ms))) {
        return {};
    }
    listener_->on_controller_command(which);
    return {};
}

SessionOutput ServerSession::on_source_stream(json::Value payload) {
    const auto start = m::read_client_stream_start(payload, m::RoleFilter(active_roles_));
    if (!start) {
        return close_silently();
    }
    if (!*start && !(payload["source"].exists() && source_starts_ > 0)) {
        return {};
    }
    if (!source_stream_open_) {
        // A start sent before the client's last client-stream/end arrived still authorises this one;
        // with none, the client opened a stream it was not asked for (roles/source/v1.md).
        if (source_starts_ == 0) {
            return close_silently();
        }
        --source_starts_;
        source_stream_open_ = true;
    }
    if (!*start) {
        // Sent before the client saw the role removed: only that the stream is open counts.
        return {};
    }
    const std::vector<m::Codec>& codecs = config_.source_codecs;
    if (std::find(codecs.begin(), codecs.end(), (*start)->format.codec) == codecs.end()) {
        SessionOutput out;
        m::ServerCommand stop;
        stop.source = source::CommandMessage{.command = source::Command::kStop, .unsupported_format = true};
        if (phase_ == Phase::kActive && !seal_json(m::write_server_command(stop), out)) {
            return close_silently();
        }
        return out;
    }
    source_reported_ = true;
    listener_->on_source_stream_start(**start);
    return {};
}

SessionOutput ServerSession::on_source_stream_end(json::Value payload) {
    const auto end = m::read_client_stream_end(payload);
    if (!end) {
        return close_silently();
    }
    if (!end->source) {
        return {};
    }
    // With no stream open this declines the start.
    const bool declined = !source_stream_open_ && source_starts_ > 0;
    if (declined) {
        --source_starts_;
    }
    source_stream_open_ = false;
    if (source_reported_ || (declined && holds(source::kRole))) {
        source_reported_ = false;
        listener_->on_source_stream_end();
    }
    return {};
}

SessionOutput ServerSession::on_source_chunk(std::span<const std::uint8_t> message) {
    if (!holds(source::kRole)) {
        return {};
    }
    // The client's messages arrive in the order it sent them, so a chunk outside its stream or from
    // an unavailable client is no accident of timing. After a stop, chunks may still arrive until the
    // client ends its stream, and are passed on.
    const std::optional<source::Chunk> chunk = source::parse_chunk(message);
    if (!chunk || !source_stream_open_ || !state_ || !state_->available) {
        return close_silently();
    }
    if (source_reported_) {
        listener_->on_source_audio(chunk->timestamp, chunk->frame);
    }
    return {};
}

SessionOutput ServerSession::on_pairing_message(std::string_view type, json::Value payload, std::int64_t arrival) {
    if (!attempt_) {
        // Messages still in flight from an attempt that ended are discarded (pairing.md,
        // Entering and leaving pairing); with no pairing activation since the handshake, one
        // is out of sequence, a protocol error.
        return pairing_index_ > 0 ? SessionOutput{} : close_silently();
    }
    const bool started = attempt_->started();
    const bool held_back = attempt_->held_back();
    const bool wanted = attempt_->wants_code();
    SessionOutput out = pairing_step(attempt_->receive(type, payload), wanted);
    if (attempt_ && !started && attempt_->started()) {
        attempt_since_ = arrival;
    }
    if (attempt_ && !held_back && attempt_->held_back()) {
        listener_->on_pairing_held_back(attempt_->pending());
    }
    return out;
}

SessionOutput ServerSession::pairing_step(pairing_flow::Step step, bool wanted) {
    if (step.after == pairing_flow::After::kPaired) {
        return paired(std::move(step));
    }
    SessionOutput out;
    for (const std::string& message : step.messages) {
        if (!seal_json(message, out)) {
            return out;
        }
    }
    switch (step.after) {
        case pairing_flow::After::kContinue:
            break;
        case pairing_flow::After::kEnded:
            listener_->on_pairing_ended(attempt_->aborted());
            break;
        case pairing_flow::After::kClose:
            listener_->on_pairing_ended(attempt_->aborted());
            phase_ = Phase::kClosed;
            out.close = true;
            return out;
        case pairing_flow::After::kPaired:
            break;
    }
    if (!wanted && attempt_->wants_code()) {
        listener_->on_pairing_code_wanted();
    }
    return out;
}

SessionOutput ServerSession::paired(pairing_flow::Step step) {
    crypto::Key32 psk = attempt_->long_term_psk();
    // server/pair-finalize says the record is persisted, so it is persisted first (pairing.md).
    if (!listener_->on_paired(client_key_, psk)) {
        crypto::wipe(psk);
        return close_silently();
    }
    attempt_.reset();
    SessionOutput out;
    for (const std::string& message : step.messages) {
        if (!seal_json(message, out)) {
            crypto::wipe(psk);
            return out;
        }
    }
    // Noise message 1 of the re-handshake to the new PSK follows at once.
    std::expected<SessionOutput, Refusal> rehandshake =
        begin_rehandshake({.psk = psk, .category = PskCategory::kLongTerm});
    crypto::wipe(psk);
    if (!rehandshake) {
        return close_silently();
    }
    out.append(std::move(*rehandshake));
    return out;
}

void ServerSession::leave_pairing(SessionOutput& out) {
    attempt_.reset();
    std::erase(activities_, m::Activity::kPairing);
    if (!playback_capable()) {
        active_roles_.clear();
    }
    (void)seal_json(m::write_activate({.activities = activities_, .active_roles = active_roles_, .pairing = std::nullopt}),
                    out);
}

bool ServerSession::pairing() const {
    return phase_ == Phase::kActive && contains(activities_, m::Activity::kPairing);
}

bool ServerSession::holds(std::string_view role) const {
    return contains(active_roles_, role);
}

bool ServerSession::role_active(std::string_view role) const {
    return phase_ == Phase::kActive && holds(role);
}

bool ServerSession::playing_role(std::string_view role) const {
    return role_active(role) && contains(activities_, m::Activity::kPlayback);
}

bool ServerSession::playback_capable() const {
    // Unpaired access only when the client offers it, and not to a client that has lost its pairing.
    // The engine decides operator approval.
    return category_ == PskCategory::kLongTerm || (hello_ && hello_->unpaired_access && !mismatch_);
}

bool ServerSession::end_streams(const std::vector<std::string>& roles, bool playback, SessionOutput& out) {
    std::vector<std::string> ended;
    if (stream_ && (!playback || !contains(roles, kPlayerRole))) {
        stream_.reset();
        ended.emplace_back("player");
    }
    if (burst_stream_ && (!playback || !contains(roles, player::kRole))) {
        burst_stream_.reset();
        ended.emplace_back(player::kObjectKey);
    }
    if (visualizer_stream_ && (!playback || !contains(roles, visualizer::kRole))) {
        visualizer_stream_.reset();
        visualizer_pending_.clear();
        ended.emplace_back("visualizer");
    }
    if (artwork_stream_ && !contains(roles, artwork::kRole)) {
        if (artwork_transfer_ && !seal_binary(artwork::cancel(artwork_transfer_->channel), out)) {
            return false;
        }
        artwork_transfer_.reset();
        artwork_stream_.reset();
        ended.emplace_back("artwork");
    }
    if (!ended.empty() && !seal_json(m::write_stream_end({.roles = std::move(ended)}), out)) {
        return false;
    }
    if (source_reported_ && (!playback || !contains(roles, source::kRole))) {
        // The client ends its input stream on the activation; for the listener it is over now.
        source_reported_ = false;
        listener_->on_source_stream_end();
    }
    return true;
}

std::optional<m::PairingActivation> ServerSession::pairing_parameters(
    const std::optional<m::PairingActivation>& requested) const {
    if (!requested || !requested->method || !hello_) {
        return std::nullopt;
    }
    const m::PairMethod method = *requested->method;
    // pairing_psk exactly when the pairing PSK matched, and code pairing on the Sentinel; the
    // long-term PSK allows no pairing (messaging.md, server/activate).
    if (category_ == PskCategory::kLongTerm ||
        (method == m::PairMethod::kPairingPsk) != (category_ == PskCategory::kPairing)) {
        return std::nullopt;
    }
    const m::PairMethodDescriptor* descriptor = offered(hello_->pair_methods, method);
    if (descriptor == nullptr) {
        return std::nullopt;
    }
    m::PairingActivation parameters{.method = method, .format = std::nullopt};
    if (method == m::PairMethod::kDynamicCode) {
        const std::vector<m::CodeFormat>& formats = descriptor->formats;
        if (!requested->format || std::find(formats.begin(), formats.end(), *requested->format) == formats.end()) {
            return std::nullopt;
        }
        parameters.format = requested->format;
    }
    return parameters;
}

std::expected<SessionOutput, Refusal> ServerSession::activate(const m::Activate& activate) {
    if ((phase_ != Phase::kReady && phase_ != Phase::kActive) || !hello_) {
        return refuse(Refusal::kNotReady);
    }
    const bool playback = contains(activate.activities, m::Activity::kPlayback);
    const bool pairing = contains(activate.activities, m::Activity::kPairing);
    const std::size_t declared = (playback ? 1U : 0U) + (pairing ? 1U : 0U);
    if (activate.activities.size() != declared || (playback && !playback_capable())) {
        return refuse(Refusal::kBadActivation);
    }
    m::Activate written = activate;
    written.pairing.reset();
    if (pairing) {
        // A method the client offers and the PSK allows.
        written.pairing = pairing_parameters(activate.pairing);
        if (!written.pairing) {
            return refuse(Refusal::kBadActivation);
        }
    }
    // Roles only where playback is allowed: those declared before lapse with it.
    std::vector<std::string> roles;
    if (activate.active_roles) {
        roles = *activate.active_roles;
        if (!roles.empty() && !playback_capable()) {
            return refuse(Refusal::kBadActivation);
        }
    } else if (playback_capable()) {
        roles = active_roles_;
    }
    std::vector<std::string_view> families;
    for (const std::string& role : roles) {
        const std::string_view family = family_of(role);
        // A role whose support object is missing is never activated.
        const bool unsupported = (role == kPlayerRole && !hello_->player_support) ||
                                 (role == player::kRole && !hello_->iclforge_support) ||
                                 (role == source::kRole && config_.source_codecs.empty()) ||
                                 (role == visualizer::kRole && !hello_->visualizer_support);
        if (!contains(hello_->supported_roles, role) || unsupported ||
            std::find(families.begin(), families.end(), family) != families.end()) {
            return refuse(Refusal::kBadActivation);
        }
        families.push_back(family);
    }

    SessionOutput out;
    if (!end_streams(roles, playback, out)) {
        return refuse(Refusal::kCrypto);
    }
    // The roles always go out, so that both sides hold the same ones whatever came before.
    written.active_roles = roles;
    if (!seal_json(m::write_activate(written), out)) {
        return refuse(Refusal::kCrypto);
    }
    const std::vector<std::string> previous = std::move(active_roles_);
    activities_ = activate.activities;
    active_roles_ = std::move(roles);
    activated_ = true;
    phase_ = Phase::kActive;
    // A role added or re-added starts again: a fresh client/state before its stream, and a state
    // not yet sent (messaging.md, server/state and client/state).
    const auto renewed = [&](std::string_view role) {
        return !contains(previous, role) || !holds(role);
    };
    if (renewed(kPlayerRole)) {
        player_state_received_ = false;
    }
    if (renewed(player::kRole)) {
        iclforge_state_received_ = false;
    }
    if (renewed(metadata::kRole)) {
        metadata_sent_ = false;
    }
    if (renewed(controller::kRole)) {
        controller_sent_ = false;
        controller_state_.reset();
    }
    if (renewed(color::kRole)) {
        color_sent_ = false;
    }
    if (renewed(artwork::kRole)) {
        artwork_state_received_ = false;
    }
    if (renewed(visualizer::kRole)) {
        visualizer_state_received_ = false;
    }
    if (renewed(source::kRole)) {
        // A stream the client has yet to end stays open until it does.
        source_state_received_ = false;
    }
    // An activation ends the attempt in progress, whose messages still in flight are then
    // discarded, and a pairing activation admits a new one.
    attempt_.reset();
    if (pairing) {
        ++pairing_index_;
        attempt_ = std::make_unique<pairing_flow::ServerPairing>(pairing_flow::ServerPairingConfig{
            .suite = suite_,
            .handshake_hash = channel_->handshake_hash(),
            .matched = category_,
            .pairing_psk = pairing_psk_});
        attempt_->activated(*written.pairing, pairing_index_);
        attempt_since_ = clock_->now_us();
    }
    return out;
}

std::expected<SessionOutput, Refusal> ServerSession::start_stream(const m::PlayerStream& stream) {
    if (!playing_role(kPlayerRole) || !player_state_received_) {
        return refuse(Refusal::kNoPlayerState);
    }
    if (!state_ || !state_->available) {
        return refuse(Refusal::kUnavailable);
    }
    const std::vector<m::AudioFormat>& formats = hello_->player_support->supported_formats;
    if (std::find(formats.begin(), formats.end(), stream.format) == formats.end() ||
        (stream.format.codec == m::Codec::kFlac && !m::is_flac_header(stream.codec_header, stream.format))) {
        return refuse(Refusal::kFormatNotListed);
    }
    SessionOutput out;
    const bool ok = seal_json(
        m::write_stream_start({.server_transmitted = clock_->now_us(), .player = stream, .iclforge = std::nullopt}), out);
    if (ok) {
        stream_ = stream;
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::send_audio(std::int64_t timestamp_us,
                                                                std::span<const std::uint8_t> frame) {
    if (!stream_ || !playing_role(kPlayerRole)) {
        return refuse(Refusal::kNoStream);
    }
    constexpr std::size_t header = kAudioChunkHeaderBytes;
    std::vector<std::uint8_t> message(header + frame.size());
    std::copy(frame.begin(), frame.end(), message.begin() + static_cast<std::ptrdiff_t>(header));
    const std::uint32_t send_ahead = saturate_send_ahead(timestamp_us - clock_->now_us());
    if (!write_player_chunk_header(message, timestamp_us, send_ahead)) {
        return refuse(Refusal::kCrypto);
    }
    std::vector<std::vector<std::uint8_t>> sealed;
    if (!channel_->seal(message, sealed)) {
        phase_ = Phase::kClosed;
        return refuse(Refusal::kCrypto);
    }
    SessionOutput out;
    for (std::vector<std::uint8_t>& ciphertext : sealed) {
        out.binary(std::move(ciphertext));
    }
    return out;
}

std::expected<SessionOutput, Refusal> ServerSession::clear_stream() {
    if (!stream_) {
        return refuse(Refusal::kNoStream);
    }
    SessionOutput out;
    const bool ok = seal_json(m::write_stream_clear({.server_transmitted = clock_->now_us(),
                                                     .from_timestamp = std::nullopt,
                                                     .roles = std::vector<std::string>{"player"}}),
                              out);
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::end_stream() {
    if (!stream_) {
        return refuse(Refusal::kNoStream);
    }
    SessionOutput out;
    const bool ok = seal_json(m::write_stream_end({.roles = std::vector<std::string>{"player"}}), out);
    stream_.reset();
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::update_group(const m::GroupUpdate& update) {
    if (phase_ != Phase::kActive) {
        return refuse(Refusal::kNotReady);
    }
    SessionOutput out;
    const bool ok = seal_json(m::write_group_update(update), out);
    if (ok) {
        group_ = update;
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::command(const m::PlayerCommandMessage& command) {
    if (!role_active(kPlayerRole) || !player_state_received_ || !state_ || !state_->player) {
        return refuse(Refusal::kNoPlayerState);
    }
    const std::vector<m::PlayerCommand>& listed = state_->player->supported_commands;
    if (std::find(listed.begin(), listed.end(), command.command) == listed.end()) {
        return refuse(Refusal::kCommandNotListed);
    }
    SessionOutput out;
    const bool ok = seal_json(
        m::write_server_command({.player = command, .iclforge = std::nullopt, .iclforge_refused = std::nullopt}), out);
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::start_burst_stream(const player::StreamStart& stream) {
    if (!playing_role(player::kRole) || !iclforge_state_received_) {
        return refuse(Refusal::kNoPlayerState);
    }
    if (!state_ || !state_->available) {
        return refuse(Refusal::kUnavailable);
    }
    const player::Support& support = *hello_->iclforge_support;
    if (std::find(support.data_types.begin(), support.data_types.end(), stream.data_type) == support.data_types.end() ||
        std::find(support.sample_rates.begin(), support.sample_rates.end(), stream.sample_rate) ==
            support.sample_rates.end()) {
        return refuse(Refusal::kFormatNotListed);
    }
    m::StreamStart start;
    start.server_transmitted = clock_->now_us();
    start.iclforge = stream;
    SessionOutput out;
    const bool ok = seal_json(m::write_stream_start(start), out);
    if (ok) {
        burst_stream_ = stream;
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::send_burst(std::int64_t timestamp_us, std::uint16_t pc,
                                                                std::uint16_t pd,
                                                                std::span<const std::uint8_t> payload) {
    if (!burst_stream_ || !playing_role(player::kRole)) {
        return refuse(Refusal::kNoStream);
    }
    std::vector<std::uint8_t> message(kBurstChunkHeaderBytes + payload.size());
    std::copy(payload.begin(), payload.end(), message.begin() + static_cast<std::ptrdiff_t>(kBurstChunkHeaderBytes));
    const std::uint32_t send_ahead = saturate_send_ahead(timestamp_us - clock_->now_us());
    if (!write_burst_chunk_header(message, timestamp_us, send_ahead, pc, pd)) {
        return refuse(Refusal::kBadBurst);
    }
    // What the player would reject is not sent.
    const auto parsed = parse_burst_chunk(message);
    if (!parsed || !player::carries(burst_stream_->data_type, parsed->data_type())) {
        return refuse(Refusal::kBadBurst);
    }
    std::vector<std::vector<std::uint8_t>> sealed;
    if (!channel_->seal(message, sealed)) {
        phase_ = Phase::kClosed;
        return refuse(Refusal::kCrypto);
    }
    SessionOutput out;
    for (std::vector<std::uint8_t>& ciphertext : sealed) {
        out.binary(std::move(ciphertext));
    }
    return out;
}

std::expected<SessionOutput, Refusal> ServerSession::clear_burst_stream() {
    if (!burst_stream_) {
        return refuse(Refusal::kNoStream);
    }
    SessionOutput out;
    const bool ok = seal_json(m::write_stream_clear({.server_transmitted = clock_->now_us(),
                                                     .from_timestamp = std::nullopt,
                                                     .roles = std::vector<std::string>{std::string(player::kObjectKey)}}),
                              out);
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::end_burst_stream() {
    if (!burst_stream_) {
        return refuse(Refusal::kNoStream);
    }
    SessionOutput out;
    const bool ok =
        seal_json(m::write_stream_end({.roles = std::vector<std::string>{std::string(player::kObjectKey)}}), out);
    burst_stream_.reset();
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::iclforge_command(const player::CommandMessage& command) {
    if (!role_active(player::kRole) || !iclforge_state_received_ || !state_ || !state_->iclforge) {
        return refuse(Refusal::kNoPlayerState);
    }
    const std::vector<player::Command>& listed = state_->iclforge->supported_commands;
    if (std::find(listed.begin(), listed.end(), command.command) == listed.end()) {
        return refuse(Refusal::kCommandNotListed);
    }
    m::ServerCommand message;
    message.iclforge = command;
    const std::string text = m::write_server_command(message);
    if (command.command == player::Command::kSettings) {
        // Settings go out only as the client reads them whole: inside the reader's ranges as
        // written, and inside what its support object admits.
        const std::optional<player::Settings> read = settings_read_back(text);
        if (!read || player::check_settings(*read, *hello_->iclforge_support)) {
            return refuse(Refusal::kBadSettings);
        }
    }
    SessionOutput out;
    const bool ok = seal_json(text, out);
    return sent(std::move(out), ok);
}

// --- The other roles ---------------------------------------------------------------------------

std::expected<SessionOutput, Refusal> ServerSession::send_state(const m::ServerState& state) {
    if (phase_ != Phase::kActive) {
        return refuse(Refusal::kNotReady);
    }
    if ((state.metadata && !role_active(metadata::kRole)) || (state.controller && !role_active(controller::kRole)) ||
        (state.color && !role_active(color::kRole))) {
        return refuse(Refusal::kNoRole);
    }
    if (!state_) {
        // Not before the client's first state, by which it has the server's clock.
        return refuse(Refusal::kNoRole);
    }
    // A role's first state brings the client up to date before anything is scheduled.
    const std::int64_t now = clock_->now_us();
    if ((!metadata_sent_ && state.metadata && state.metadata->timestamp > now) ||
        (!color_sent_ && state.color && state.color->timestamp > now)) {
        return refuse(Refusal::kScheduled);
    }
    SessionOutput out;
    const bool ok = seal_json(m::write_server_state(state), out);
    if (ok) {
        metadata_sent_ = metadata_sent_ || state.metadata.has_value();
        color_sent_ = color_sent_ || state.color.has_value();
        if (state.controller) {
            controller_sent_ = true;
            controller_state_ = state.controller;
        }
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::start_artwork_stream() {
    if (!role_active(artwork::kRole) || !artwork_state_received_ || !state_ || !state_->artwork) {
        return refuse(Refusal::kNoRole);
    }
    if (!state_->available) {
        return refuse(Refusal::kUnavailable);
    }
    artwork::Channels channels = *state_->artwork;
    SessionOutput out;
    const std::int64_t now = clock_->now_us();
    if (artwork_stream_) {
        // A transfer on a channel whose configuration changes is cancelled, and a channel whose
        // source becomes none is cleared, before the new stream/start (roles/artwork/v1.md).
        if (artwork_transfer_ && artwork_stream_->at(artwork_transfer_->channel) != channels.at(artwork_transfer_->channel)) {
            if (!seal_binary(artwork::cancel(artwork_transfer_->channel), out)) {
                return refuse(Refusal::kCrypto);
            }
            artwork_transfer_.reset();
        }
        for (std::size_t channel = 0; channel < artwork::kMaxChannels; ++channel) {
            if (artwork_stream_->at(channel).source == artwork::Source::kNone ||
                channels.at(channel).source != artwork::Source::kNone) {
                continue;
            }
            if (artwork_transfer_) {
                if (!seal_binary(artwork::cancel(artwork_transfer_->channel), out)) {
                    return refuse(Refusal::kCrypto);
                }
                artwork_transfer_.reset();
            }
            if (!seal_binary(artwork::announce(channel, now, 0), out)) {
                return refuse(Refusal::kCrypto);
            }
        }
    }
    // Truncated after the last channel streamed.
    while (!channels.channels.empty() && channels.channels.back().source == artwork::Source::kNone) {
        channels.channels.pop_back();
    }
    m::StreamStart start;
    start.server_transmitted = clock_->now_us();
    start.artwork = channels;
    if (!seal_json(m::write_stream_start(start), out)) {
        return refuse(Refusal::kCrypto);
    }
    artwork_stream_ = std::move(channels);
    return out;
}

std::expected<SessionOutput, Refusal> ServerSession::announce_artwork(std::size_t channel, std::int64_t timestamp_us,
                                                                      std::uint32_t total_size) {
    if (!artwork_stream_ || !role_active(artwork::kRole) || channel >= artwork::kMaxChannels ||
        artwork_stream_->at(channel).source == artwork::Source::kNone) {
        return refuse(Refusal::kNoStream);
    }
    if (artwork_transfer_) {
        return refuse(Refusal::kTransfer);
    }
    SessionOutput out;
    const bool ok = seal_binary(artwork::announce(channel, timestamp_us, total_size), out);
    if (ok && total_size > 0) {
        artwork_transfer_ = ArtworkTransfer{.channel = channel, .remaining = total_size};
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::send_artwork_part(std::span<const std::uint8_t> data) {
    if (!artwork_stream_ || !artwork_transfer_ || data.empty() || data.size() > artwork_transfer_->remaining) {
        return refuse(Refusal::kTransfer);
    }
    const std::optional<std::vector<std::uint8_t>> message = artwork::part(artwork_transfer_->channel, data);
    if (!message) {
        return refuse(Refusal::kTransfer);
    }
    SessionOutput out;
    const bool ok = seal_binary(*message, out);
    if (ok) {
        artwork_transfer_->remaining -= static_cast<std::uint32_t>(data.size());
        if (artwork_transfer_->remaining == 0) {
            artwork_transfer_.reset();
        }
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::cancel_artwork(std::size_t channel) {
    if (!artwork_stream_ || channel >= artwork::kMaxChannels) {
        return refuse(Refusal::kNoStream);
    }
    SessionOutput out;
    const bool ok = seal_binary(artwork::cancel(channel), out);
    if (ok && artwork_transfer_ && artwork_transfer_->channel == channel) {
        artwork_transfer_.reset();
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::end_artwork_stream() {
    if (!artwork_stream_) {
        return refuse(Refusal::kNoStream);
    }
    SessionOutput out;
    if (artwork_transfer_ && !seal_binary(artwork::cancel(artwork_transfer_->channel), out)) {
        return refuse(Refusal::kCrypto);
    }
    artwork_transfer_.reset();
    artwork_stream_.reset();
    const bool ok = seal_json(m::write_stream_end({.roles = std::vector<std::string>{"artwork"}}), out);
    return sent(std::move(out), ok);
}

bool ServerSession::state_sent(std::string_view role) const {
    if (role == metadata::kRole) {
        return metadata_sent_;
    }
    if (role == controller::kRole) {
        return controller_sent_;
    }
    return role == color::kRole && color_sent_;
}

std::optional<std::size_t> ServerSession::artwork_transfer() const {
    return artwork_transfer_ ? std::optional<std::size_t>(artwork_transfer_->channel) : std::nullopt;
}

std::expected<SessionOutput, Refusal> ServerSession::start_visualizer_stream(const visualizer::StreamStart& start) {
    if (!playing_role(visualizer::kRole) || !visualizer_state_received_ || !state_ || !state_->visualizer ||
        !hello_->visualizer_support) {
        return refuse(Refusal::kNoRole);
    }
    if (!state_->available) {
        return refuse(Refusal::kUnavailable);
    }
    // Only what the client's latest state asks for (roles/visualizer/v1.md, stream/start).
    const visualizer::State& asked = *state_->visualizer;
    const auto has = [](const std::vector<visualizer::Type>& types, visualizer::Type type) {
        return std::find(types.begin(), types.end(), type) != types.end();
    };
    const bool subset = std::all_of(start.types.begin(), start.types.end(),
                                    [&](visualizer::Type type) { return has(asked.types, type); });
    const bool beat = has(start.types, visualizer::Type::kBeat);
    const bool spectrum = has(start.types, visualizer::Type::kSpectrum);
    if (!subset || start.rate_max < 1 || start.rate_max > asked.rate_max || beat != start.tracks_downbeats.has_value() ||
        spectrum != start.spectrum.has_value() || (spectrum && start.spectrum != asked.spectrum)) {
        return refuse(Refusal::kFormatNotListed);
    }
    m::StreamStart message;
    message.server_transmitted = clock_->now_us();
    message.visualizer = start;
    SessionOutput out;
    const bool ok = seal_json(m::write_stream_start(message), out);
    if (ok) {
        if (!visualizer_stream_) {
            visualizer_last_ = std::numeric_limits<std::int64_t>::min();
            visualizer_type_last_.fill(std::nullopt);
            visualizer_pending_.clear();
        }
        visualizer_stream_ = start;
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::send_visualizer_frame(const visualizer::Frame& frame) {
    // Nothing to show while the group is stopped (roles/visualizer/v1.md).
    if (!visualizer_stream_ || !playing_role(visualizer::kRole) || !group_ ||
        group_->playback_state != m::PlaybackState::kPlaying) {
        return refuse(Refusal::kNoStream);
    }
    const visualizer::StreamStart& stream = *visualizer_stream_;
    const auto index = static_cast<std::size_t>(frame.type);
    const bool periodic = frame.type == visualizer::Type::kLoudness || frame.type == visualizer::Type::kFPeak ||
                          frame.type == visualizer::Type::kSpectrum;
    const bool listed = std::find(stream.types.begin(), stream.types.end(), frame.type) != stream.types.end();
    const std::int64_t interval = 1'000'000 / std::max(stream.rate_max, 1);
    if (!listed || frame.timestamp < visualizer_last_ ||
        (frame.type == visualizer::Type::kSpectrum &&
         (!stream.spectrum || frame.bins.size() != static_cast<std::size_t>(stream.spectrum->n_disp_bins))) ||
        (periodic && visualizer_type_last_[index] && frame.timestamp - *visualizer_type_last_[index] < interval)) {
        return refuse(Refusal::kBadFrame);
    }
    const std::vector<std::uint8_t> message = visualizer::write_frame(frame);
    // Frames still to be shown count against the client's capacity (roles/visualizer/v1.md).
    const std::int64_t now = clock_->now_us();
    std::erase_if(visualizer_pending_, [&](const auto& pending) { return pending.first <= now; });
    std::uint64_t held = 0;
    for (const auto& pending : visualizer_pending_) {
        held += pending.second;
    }
    if (held + message.size() > hello_->visualizer_support->buffer_capacity) {
        return refuse(Refusal::kBufferFull);
    }
    SessionOutput out;
    const bool ok = seal_binary(message, out);
    if (ok) {
        visualizer_last_ = frame.timestamp;
        visualizer_type_last_[index] = frame.timestamp;
        if (frame.timestamp > now) {
            visualizer_pending_.emplace_back(frame.timestamp, message.size());
        }
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::clear_visualizer_stream() {
    if (!visualizer_stream_) {
        return refuse(Refusal::kNoStream);
    }
    SessionOutput out;
    const bool ok = seal_json(m::write_stream_clear({.server_transmitted = clock_->now_us(),
                                                     .from_timestamp = std::nullopt,
                                                     .roles = std::vector<std::string>{"visualizer"}}),
                              out);
    if (ok) {
        // Timestamps may start again from earlier, and nothing is held.
        visualizer_last_ = std::numeric_limits<std::int64_t>::min();
        visualizer_type_last_.fill(std::nullopt);
        visualizer_pending_.clear();
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::end_visualizer_stream() {
    if (!visualizer_stream_) {
        return refuse(Refusal::kNoStream);
    }
    SessionOutput out;
    const bool ok = seal_json(m::write_stream_end({.roles = std::vector<std::string>{"visualizer"}}), out);
    visualizer_stream_.reset();
    visualizer_pending_.clear();
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::source_command(const source::CommandMessage& command) {
    const bool start = command.command == source::Command::kStart;
    if (!role_active(source::kRole) || !source_state_received_ || (start && !playing_role(source::kRole))) {
        return refuse(Refusal::kNoRole);
    }
    if (start && !state_->available) {
        return refuse(Refusal::kUnavailable);
    }
    if (command.command == source::Command::kSetName) {
        const std::vector<source::Command>& listed = state_->source->supported_commands;
        if (std::find(listed.begin(), listed.end(), source::Command::kSetName) == listed.end()) {
            return refuse(Refusal::kCommandNotListed);
        }
    }
    m::ServerCommand message;
    message.source = command;
    SessionOutput out;
    const bool ok = seal_json(m::write_server_command(message), out);
    if (ok && start) {
        ++source_starts_;
    }
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::set_client_name(std::string name) {
    if (phase_ != Phase::kActive || !state_) {
        return refuse(Refusal::kNotReady);
    }
    if (!state_->client || state_->client->supported_commands.empty()) {
        return refuse(Refusal::kCommandNotListed);
    }
    m::ServerCommand message;
    message.client = m::ClientLevelCommandMessage{.command = m::ClientLevelCommand::kSetName, .name = std::move(name)};
    SessionOutput out;
    const bool ok = seal_json(m::write_server_command(message), out);
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::unpair() {
    if (phase_ != Phase::kActive) {
        return refuse(Refusal::kNotReady);
    }
    if (category_ != PskCategory::kLongTerm) {
        return refuse(Refusal::kNotPaired);
    }
    SessionOutput out;
    const bool ok = seal_json(m::write_server_unpair(), out);
    return sent(std::move(out), ok);
}

std::expected<SessionOutput, Refusal> ServerSession::rehandshake(const handshake::PskChoice& choice) {
    if ((phase_ != Phase::kReady && phase_ != Phase::kActive) || !channel_ || attempt_running()) {
        return refuse(Refusal::kNotReady);
    }
    return begin_rehandshake(choice);
}

std::expected<SessionOutput, Refusal> ServerSession::enter_code(const pairing_flow::Code& code) {
    if (!pairing() || !attempt_ || !attempt_->wants_code()) {
        return refuse(Refusal::kNoAttempt);
    }
    pairing_flow::Step step = attempt_->enter_code(code);
    if (attempt_->wants_code()) {
        return refuse(Refusal::kBadCode);
    }
    return pairing_step(std::move(step), true);
}

std::expected<SessionOutput, Refusal> ServerSession::cancel_pairing() {
    if (!pairing()) {
        return refuse(Refusal::kNoAttempt);
    }
    SessionOutput out;
    if (attempt_) {
        const auto step = attempt_->cancel();
        for (const std::string& message : step.messages) {
            if (!seal_json(message, out)) {
                return refuse(Refusal::kCrypto);
            }
        }
    }
    leave_pairing(out);
    return out;
}

std::expected<SessionOutput, Refusal> ServerSession::begin_rehandshake(const handshake::PskChoice& choice) {
    initiator_ = std::make_unique<handshake::Initiator>(config_.identity, client_key_, suite_,
                                                         channel_->handshake_hash(), choice);
    const handshake::Step step = initiator_->start();
    if (step.outcome == handshake::Outcome::kFailed) {
        return refuse(Refusal::kCrypto);
    }
    SessionOutput out;
    if (!activated_) {
        // Nothing but server/activate may come first (messaging.md, Communication).
        if (!seal_json(m::write_activate({.activities = {}, .active_roles = std::vector<std::string>{}, .pairing = {}}),
                       out)) {
            return refuse(Refusal::kCrypto);
        }
        activated_ = true;
    }
    if (choice.category != PskCategory::kLongTerm && !end_streams({}, false, out)) {
        return refuse(Refusal::kCrypto);
    }
    for (const std::string& reply : step.replies) {
        if (!seal_json(reply, out)) {
            return refuse(Refusal::kCrypto);
        }
    }
    phase_ = Phase::kRehandshake;
    phase_started_ = clock_->now_us();
    return out;
}

SessionOutput ServerSession::tick() {
    const std::int64_t now = clock_->now_us();
    switch (phase_) {
        case Phase::kHandshake:
        case Phase::kRehandshake:
        case Phase::kHello:
            if (now - phase_started_ > kHandshakeTimeout) {
                return close_silently();
            }
            return {};
        case Phase::kActive:
            if (attempt_running()) {
                const std::int64_t limit = attempt_->started() ? kPairingAttemptTimeout : kPairingStartTimeout;
                if (now - attempt_since_ > limit) {
                    SessionOutput out;
                    leave_pairing(out);
                    listener_->on_pairing_ended(pairing_messages::AbortReason::kAttemptTimeout);
                    return out;
                }
            }
            return {};
        case Phase::kReady:
        case Phase::kClosed:
            return {};
    }
    return {};
}

}  // namespace iclforge::sendspin
