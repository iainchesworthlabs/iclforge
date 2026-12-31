#include "iclforge/sendspin/player_session.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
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
#include "iclforge/sendspin/frames.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/handshake_session.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"
#include "iclforge/sendspin/session.hpp"
#include "iclforge/sendspin/state_roles.hpp"
#include "iclforge/sendspin/stream_roles.hpp"
#include "iclforge/sendspin/transport.hpp"

namespace iclforge::inline v1::sendspin {

namespace {

namespace m = messages;
using handshake::PskCategory;

using m::kPlayerRole;

[[nodiscard]] std::string_view text_of(std::span<const std::uint8_t> bytes) {
    return {static_cast<const char*>(static_cast<const void*>(bytes.data())), bytes.size()};
}

[[nodiscard]] bool contains(const std::vector<m::Activity>& activities, m::Activity activity) {
    return std::find(activities.begin(), activities.end(), activity) != activities.end();
}

[[nodiscard]] bool contains(const std::vector<std::string>& roles, std::string_view role) {
    return std::find(roles.begin(), roles.end(), role) != roles.end();
}

// Whether the matched PSK allows a set with these activities (messaging.md, server/activate).
[[nodiscard]] bool allowed_set(bool playback, bool pairing, PskCategory psk, bool unpaired_access) {
    if (psk == PskCategory::kLongTerm) {
        return !pairing;
    }
    return !playback || unpaired_access;
}

// The messages pairing.md defines that a server sends.
[[nodiscard]] bool is_pairing_message(std::string_view type) {
    return type.starts_with("server/pair-") || type == "pair/abort";
}

}  // namespace

// The pairing flow's events, carried to the listener with the server they concern.
class PlayerSession::PairingEvents final : public pairing_flow::ClientPairingEvents {
   public:
    explicit PairingEvents(PlayerSession& session) : session_(&session) {}

    void on_code(const pairing_flow::Code& code) override { session_->listener_->on_pairing_code(code); }
    void on_held_back() override { session_->listener_->on_pairing_held_back(); }
    void on_paired(const crypto::Key32& long_term_psk) override {
        session_->listener_->on_paired(session_->server_key_, long_term_psk);
    }

   private:
    PlayerSession* session_;
};

PlayerSession::PlayerSession(PlayerConfig config, const handshake::ClientKeyring& keyring,
                             pairing_flow::ClientPairingState& pairing, PlayerListener& listener, const Clock& clock)
    : config_(std::move(config)),
      keyring_(&keyring),
      pairing_state_(&pairing),
      listener_(&listener),
      clock_source_(&clock),
      connection_(pairing.next_connection++),
      pairing_events_(std::make_unique<PairingEvents>(*this)),
      state_(config_.player_state),
      iclforge_state_(config_.iclforge_state),
      source_state_(config_.source_state),
      artwork_state_(config_.artwork_state),
      visualizer_state_(config_.visualizer_state) {}

PlayerSession::~PlayerSession() {
    // The session goes with its connection, which frees a pairing window bound to it.
    attempt_.reset();
    pairing_state_->dropped(connection_);
}

SessionOutput PlayerSession::close_silently() {
    phase_ = Phase::kClosed;
    return {.frames = {}, .close = true};
}

void PlayerSession::seal(std::string_view json, SessionOutput& out) {
    if (!channel_) {
        out.close = true;
        return;
    }
    std::vector<std::vector<std::uint8_t>> sealed;
    if (!channel_->seal_json(json, sealed)) {
        phase_ = Phase::kClosed;
        out.close = true;
        return;
    }
    for (std::vector<std::uint8_t>& ciphertext : sealed) {
        out.binary(std::move(ciphertext));
    }
}

SessionOutput PlayerSession::open() {
    responder_ = std::make_unique<handshake::Responder>(config_.identity, config_.suite, *keyring_);
    phase_ = Phase::kHandshake;
    phase_started_ = clock_source_->now_us();
    SessionOutput out;
    out.text(responder_->client_init());
    return out;
}

SessionOutput PlayerSession::receive(const transport::Frame& frame) {
    return receive(frame, clock_source_->now_us());
}

SessionOutput PlayerSession::receive(const transport::Frame& frame, std::int64_t arrival) {
    switch (phase_) {
        case Phase::kClosed:
            return {};
        case Phase::kHandshake:
            if (frame.kind != transport::FrameKind::kText || !responder_) {
                return close_silently();
            }
            return on_handshake_text(frame.text());
        case Phase::kHello:
        case Phase::kProvisional:
        case Phase::kActive:
        case Phase::kRekeyed:
            break;
    }
    // Transport mode carries binary frames only; a cleartext one is a silent failure.
    if (frame.kind != transport::FrameKind::kBinary || !channel_) {
        return close_silently();
    }
    const Channel::Opened opened = channel_->open(frame.bytes);
    if (opened.error != Channel::OpenError::kNone) {
        return close_silently();
    }
    if (opened.message.empty()) {
        return {};
    }
    SessionOutput out = on_message(opened.message, arrival);
    out.large_document = opened.large_document;
    return out;
}

SessionOutput PlayerSession::on_handshake_text(std::string_view text) {
    const handshake::Step step = responder_->receive(text);
    SessionOutput out;
    for (const std::string& reply : step.replies) {
        out.text(reply);
    }
    if (step.outcome == handshake::Outcome::kContinue) {
        phase_started_ = clock_source_->now_us();
        return out;
    }
    if (step.outcome == handshake::Outcome::kFailed) {
        phase_ = Phase::kClosed;
        out.close = true;
        return out;
    }
    std::optional<noise::Handshake::Transport> keys = responder_->take_keys();
    if (!keys) {
        return close_silently();
    }
    server_key_ = responder_->server_key();
    category_ = responder_->category();
    fell_back_ = responder_->fell_back();
    channel_.emplace(std::move(*keys), config_.max_message_bytes);
    responder_.reset();
    phase_ = Phase::kHello;
    phase_started_ = clock_source_->now_us();
    return out;
}

SessionOutput PlayerSession::on_message(std::span<const std::uint8_t> message, std::int64_t arrival) {
    const std::uint8_t id = message.front();
    if (id == message_id::kJson) {
        return on_json(text_of(message.subspan(1)), arrival);
    }
    // Data for a role that is not active is discarded unread. During an active stream an unavailable
    // player discards it too, once it has checked it.
    if (id == message_id::kPlayerAudio) {
        if (!role_active(kPlayerRole)) {
            return {};
        }
        const auto chunk = parse_player_chunk(message);
        if (!chunk) {
            return close_silently();
        }
        if (stream_ && !external_source_ && clock_.updates() > 0) {
            const std::int64_t delay = static_cast<std::int64_t>(state_.output_delay_ms) * 1000;
            listener_->on_audio(chunk->data, clock_.to_local(chunk->timestamp_us) - delay);
        }
        return {};
    }
    if (id == message_id::kIclforgeBurst) {
        // As player@v1's audio.
        if (!role_active(player::kRole) || !burst_stream_ || external_source_ || clock_.updates() == 0) {
            return {};
        }
        const auto chunk = parse_burst_chunk(message);
        if (!chunk || !player::carries(burst_stream_->data_type, chunk->data_type())) {
            listener_->on_invalid_burst();
            return {};
        }
        const std::int64_t delay = static_cast<std::int64_t>(iclforge_state_.output_delay_ms) * 1000;
        listener_->on_burst(*chunk, clock_.to_local(chunk->chunk.timestamp_us) - delay);
        return {};
    }
    if (id >= message_id::kArtworkFirst && id <= message_id::kArtworkLast) {
        return !role_active(artwork::kRole) || on_artwork(message) ? SessionOutput{} : close_silently();
    }
    if (id >= message_id::kVisualizerFirst && id <= message_id::kVisualizerLast) {
        if (!role_active(visualizer::kRole)) {
            return {};
        }
        if (message.size() < visualizer::kFrameHeaderBytes) {
            return close_silently();
        }
        if (!visualizer_stream_ || external_source_ || clock_.updates() == 0) {
            return {};
        }
        const std::size_t bins =
            visualizer_stream_->spectrum ? static_cast<std::size_t>(visualizer_stream_->spectrum->n_disp_bins) : 0;
        if (const std::optional<visualizer::Frame> frame = visualizer::parse_frame(message, bins)) {
            // One whose time has passed is never shown (roles/visualizer/v1.md).
            const std::int64_t local = clock_.to_local(frame->timestamp);
            if (local > arrival) {
                listener_->on_visualizer_frame(*frame, local);
            }
        }
        return {};
    }
    // Types this player does not implement are ignored.
    return {};
}

bool PlayerSession::on_artwork(std::span<const std::uint8_t> message) {
    const auto parsed = artwork::parse_message(message);
    if (!parsed) {
        return false;
    }
    if (!artwork_stream_) {
        return true;
    }
    // At most one transfer in flight, whose parts come on its channel and stop at its size
    // (roles/artwork/v1.md, Malformed sequences).
    switch (parsed->kind) {
        case artwork::Kind::kAnnounce:
            if (artwork_transfer_) {
                return false;
            }
            if (parsed->total_size > 0) {
                artwork_transfer_.emplace(parsed->channel, parsed->total_size);
            }
            break;
        case artwork::Kind::kPart:
            if (!artwork_transfer_ || artwork_transfer_->first != parsed->channel ||
                parsed->data.size() > artwork_transfer_->second) {
                return false;
            }
            artwork_transfer_->second -= static_cast<std::uint32_t>(parsed->data.size());
            if (artwork_transfer_->second == 0) {
                artwork_transfer_.reset();
            }
            break;
        case artwork::Kind::kCancel:
            if (artwork_transfer_ && artwork_transfer_->first == parsed->channel) {
                artwork_transfer_.reset();
            }
            break;
    }
    // An unavailable client discards the images but keeps count.
    if (!external_source_) {
        listener_->on_artwork_message(*parsed);
    }
    return true;
}

SessionOutput PlayerSession::on_json(std::string_view text, std::int64_t arrival) {
    // The message's tokens are read in on_json_message(), whose frame holds a kilobyte of
    // them. A re-handshake runs X25519 and SHA-256 on this same task, which has a few KB of
    // stack to spare, so it is entered once that frame is gone.
    bool rehandshake = false;
    SessionOutput out = on_json_message(text, arrival, rehandshake);
    if (rehandshake) {
        return on_rehandshake(text);
    }
    return out;
}

SessionOutput PlayerSession::on_json_message(std::string_view text, std::int64_t arrival,
                                             bool& rehandshake) {
    json::TokenStorage tokens;
    json::Document document;
    if (const auto parsed = document.parse(text, tokens, config_.max_json_tokens); !parsed) {
        // One over the cap is valid as far as this player can tell, and dropped.
        return parsed.error == json::Error::kTooManyTokens ? SessionOutput{} : close_silently();
    }
    const std::optional<m::Envelope> envelope = m::read_envelope(document);
    if (!envelope) {
        return close_silently();
    }
    const std::string_view type = envelope->type;
    const json::Value payload = envelope->payload;
    SessionOutput out;

    if (type == "noise/handshake") {
        rehandshake = true;
        return {};
    }
    if (phase_ == Phase::kHello) {
        if (type != "server/hello") {
            return {};
        }
        std::expected<m::ServerHello, m::MessageError> hello = m::read_server_hello(payload);
        if (!hello) {
            return close_silently();
        }
        server_name_ = std::move(hello->name);
        source_codecs_ = std::move(hello->source_codecs);
        const m::ClientHello client_hello{
            .name = config_.name,
            .device_info = config_.device_info,
            .supported_roles = config_.supported_roles,
            .player_support = config_.player_support,
            .iclforge_support = config_.iclforge_support,
            .pair_methods = config_.pair_methods,
            .unpaired_access = config_.unpaired_access,
            .visualizer_support = config_.visualizer_support,
        };
        seal(m::write_client_hello(client_hello), out);
        phase_ = Phase::kProvisional;
        phase_started_ = clock_source_->now_us();
        return out;
    }

    if (type == "server/activate") {
        std::expected<m::Activate, m::MessageError> activate = m::read_activate(payload);
        if (!activate) {
            return close_silently();
        }
        return on_activate(*activate);
    }
    if (phase_ != Phase::kActive) {
        return {};
    }
    // What to do about a message its reader refused.
    const auto refused = [this](m::MessageError error) {
        return error == m::MessageError::kMalformed ? close_silently() : SessionOutput{};
    };

    if (is_pairing_message(type)) {
        if (!attempt_) {
            // Messages from an attempt that has ended are discarded until the next activation
            // (pairing.md, Entering and leaving pairing); with no pairing activation since the
            // handshake, one is out of sequence, a protocol error.
            return pairing_index_ > 0 ? SessionOutput{} : close_silently();
        }
        return pairing_step(attempt_->receive(type, payload, clock_source_->now_us()));
    }
    if (type == "server/time") {
        const auto time = m::read_server_time(payload);
        if (!time) {
            return refused(time.error());
        }
        clock_.receive(*time, arrival);
        report(out);
        send_clock(out);
        return out;
    }
    const m::RoleFilter reads(active_roles_, contains(activities_, m::Activity::kPlayback));
    if (type == "stream/start") {
        const auto start = m::read_stream_start(payload, reads);
        if (!start) {
            return refused(start.error());
        }
        if (start->player) {
            const std::vector<m::AudioFormat>& listed = config_.player_support.supported_formats;
            if (std::find(listed.begin(), listed.end(), start->player->format) == listed.end()) {
                return close_silently();
            }
            stream_ = start->player;
            listener_->on_stream_start(*stream_);
        }
        if (start->iclforge && lists(*start->iclforge)) {
            burst_stream_ = start->iclforge;
            listener_->on_burst_stream_start(*burst_stream_);
        }
        if (start->artwork) {
            // A channel whose configuration changes discards its pending image, and with it a
            // transfer in flight on it.
            if (artwork_stream_ && artwork_transfer_ &&
                artwork_stream_->at(artwork_transfer_->first) != start->artwork->at(artwork_transfer_->first)) {
                artwork_transfer_.reset();
            }
            artwork_stream_ = start->artwork;
            listener_->on_artwork_stream_start(*artwork_stream_);
        }
        if (start->visualizer) {
            visualizer_stream_ = start->visualizer;
            listener_->on_visualizer_stream_start(*visualizer_stream_);
        }
        return {};
    }
    // Whether a stream/clear or stream/end covers the role whose family is `family`.
    const auto names = [](const std::optional<std::vector<std::string>>& roles, std::string_view family) {
        return !roles || std::find(roles->begin(), roles->end(), family) != roles->end();
    };
    if (type == "stream/clear") {
        const auto clear = m::read_stream_clear(payload);
        if (!clear) {
            return refused(clear.error());
        }
        // Everything, or what plays from a time on.
        const bool partial = clear->from_timestamp.has_value() && clock_.updates() > 0;
        const std::int64_t from = partial ? clock_.to_local(*clear->from_timestamp) : 0;
        if (stream_ && names(clear->roles, "player")) {
            if (partial) {
                listener_->on_stream_clear_from(from - (static_cast<std::int64_t>(state_.output_delay_ms) * 1000));
            } else {
                listener_->on_stream_clear();
            }
        }
        if (burst_stream_ && names(clear->roles, player::kObjectKey)) {
            listener_->on_burst_stream_clear();
        }
        if (visualizer_stream_ && names(clear->roles, "visualizer")) {
            if (partial) {
                listener_->on_visualizer_stream_clear_from(from);
            } else {
                listener_->on_visualizer_stream_clear();
            }
        }
        return {};
    }
    if (type == "stream/end") {
        const auto end = m::read_stream_end(payload);
        if (!end) {
            return refused(end.error());
        }
        if (stream_ && names(end->roles, "player")) {
            stream_.reset();
            listener_->on_stream_end();
        }
        if (burst_stream_ && names(end->roles, player::kObjectKey)) {
            burst_stream_.reset();
            listener_->on_burst_stream_end();
        }
        if (artwork_stream_ && names(end->roles, "artwork")) {
            artwork_stream_.reset();
            artwork_transfer_.reset();
            listener_->on_artwork_stream_end();
        }
        if (visualizer_stream_ && names(end->roles, "visualizer")) {
            visualizer_stream_.reset();
            listener_->on_visualizer_stream_end();
        }
        return {};
    }
    if (type == "server/state") {
        const auto state = m::read_server_state(payload, reads);
        if (!state) {
            return refused(state.error());
        }
        if (state->metadata || state->controller || state->color) {
            listener_->on_server_state(*state);
        }
        return {};
    }
    if (type == "server/command") {
        const auto command = m::read_server_command(payload, reads);
        if (!command) {
            return refused(command.error());
        }
        return on_command(*command);
    }
    if (type == "group/update") {
        const auto update = m::read_group_update(payload);
        if (!update) {
            return refused(update.error());
        }
        listener_->on_group(*update);
        return {};
    }
    if (type == "server/unpair") {
        // An unpaired session ignores it.
        if (category_ != PskCategory::kLongTerm) {
            return {};
        }
        listener_->on_unpaired(server_key_);
        return goodbye(m::GoodbyeReason::kUnpaired);
    }
    // Messages of roles this player does not have, pairing's, and types no rule covers.
    return {};
}

SessionOutput PlayerSession::on_command(const m::ServerCommand& command) {
    // Only commands the latest state lists are applied.
    const m::ClientState reported = current_state();
    const auto lists_command = [](const auto& listed, auto which) {
        return std::find(listed.begin(), listed.end(), which) != listed.end();
    };
    if (command.client && reported.client &&
        lists_command(reported.client->supported_commands, command.client->command)) {
        listener_->on_set_name(command.client->name);
    }
    if (command.player && reported.player &&
        lists_command(reported.player->supported_commands, command.player->command)) {
        listener_->on_command(*command.player);
    }
    if (reported.iclforge) {
        const std::vector<player::Command>& listed = reported.iclforge->supported_commands;
        if (command.iclforge && lists_command(listed, command.iclforge->command)) {
            listener_->on_iclforge_command(*command.iclforge);
        }
        if (command.iclforge_refused && lists_command(listed, player::Command::kSettings)) {
            listener_->on_settings_refused(*command.iclforge_refused);
        }
    }
    if (!command.source) {
        return {};
    }
    if (command.source->command == source::Command::kSetName) {
        if (reported.source && lists_command(reported.source->supported_commands, source::Command::kSetName)) {
            listener_->on_source_command(*command.source);
        }
        return {};
    }
    if (command.source->command == source::Command::kStart) {
        // Ignored while unavailable or without the playback activity, and with a start pending or the
        // stream open (roles/source/v1.md).
        if (!external_source_ && plays() && !source_started()) {
            source_pending_ = true;
            listener_->on_source_command(*command.source);
        }
        return {};
    }
    SessionOutput out;
    if (source_started() || command.source->unsupported_format) {
        source_pending_ = false;
        out = end_source_stream();
        listener_->on_source_command(*command.source);
    }
    return out;
}

bool PlayerSession::takes(const std::optional<m::PairingActivation>& activation) const {
    if (!activation || !activation->method) {
        return false;
    }
    const m::PairMethod method = *activation->method;
    const auto offered = std::find_if(config_.pair_methods.begin(), config_.pair_methods.end(),
                                      [method](const m::PairMethodDescriptor& d) { return d.method == method; });
    if (offered == config_.pair_methods.end() ||
        (method == m::PairMethod::kPairingPsk) != (category_ == PskCategory::kPairing)) {
        return false;
    }
    return method != m::PairMethod::kDynamicCode ||
           (activation->format &&
            std::find(offered->formats.begin(), offered->formats.end(), *activation->format) != offered->formats.end());
}

void PlayerSession::remove_roles(const std::vector<std::string>& roles, bool playback, SessionOutput& out) {
    const auto removed = [&](std::string_view role) { return contains(active_roles_, role) && !contains(roles, role); };
    // What a removed role had buffered goes with it, even after a stream/end that let it play out.
    if (removed(kPlayerRole)) {
        listener_->on_stream_clear();
    }
    if (stream_ && (!playback || !contains(roles, kPlayerRole))) {
        stream_.reset();
        listener_->on_stream_end();
    }
    if (removed(player::kRole)) {
        listener_->on_burst_stream_clear();
    }
    if (burst_stream_ && (!playback || !contains(roles, player::kRole))) {
        burst_stream_.reset();
        listener_->on_burst_stream_end();
    }
    if (visualizer_stream_ && (!playback || !contains(roles, visualizer::kRole))) {
        visualizer_stream_.reset();
        listener_->on_visualizer_stream_end();
    }
    if (artwork_stream_ && !contains(roles, artwork::kRole)) {
        artwork_stream_.reset();
        artwork_transfer_.reset();
        listener_->on_artwork_stream_end();
    }
    for (const std::string_view role : {metadata::kRole, controller::kRole, color::kRole}) {
        if (removed(role)) {
            listener_->on_state_role_removed(role);
        }
    }
    if (source_started() && (!playback || !contains(roles, source::kRole))) {
        // The start authorisation goes with the role, and an open input stream ends.
        source_pending_ = false;
        out.append(end_source_stream());
        listener_->on_source_command({.command = source::Command::kStop});
    }
}

SessionOutput PlayerSession::on_activate(const m::Activate& activate) {
    SessionOutput out;
    const bool playback = contains(activate.activities, m::Activity::kPlayback);
    const bool pairing = contains(activate.activities, m::Activity::kPairing);
    if (phase_ == Phase::kRekeyed) {
        // The message the client waited for: others may go out again.
        phase_ = Phase::kActive;
    }
    const PskCategory psk = category_.value_or(PskCategory::kSentinel);
    const bool unpaired = config_.unpaired_access;

    // The roles this activation leaves in place: those it sends, or the persisted ones where they
    // are still allowed (messaging.md, server/activate).
    std::vector<std::string> roles;
    if (activate.active_roles) {
        roles = *activate.active_roles;
    } else if (allowed_set(true, pairing, psk, unpaired)) {
        roles = active_roles_;
    }
    const bool supported = std::all_of(roles.begin(), roles.end(), [this](const std::string& role) {
        return contains(config_.supported_roles, role);
    });
    const bool method = !pairing || takes(activate.pairing);
    const auto authorized = [&](bool with_unpaired_access) {
        return supported && allowed_set(playback || !roles.empty(), pairing, psk, with_unpaired_access);
    };
    if (!authorized(unpaired)) {
        end_pairing();
        return goodbye(psk != PskCategory::kLongTerm && !unpaired && method && authorized(true)
                           ? m::GoodbyeReason::kPairingRequired
                           : m::GoodbyeReason::kUnauthorized);
    }

    // Any activation ends an attempt in progress, and any wait for the re-handshake after a pairing
    // (pairing.md, Entering and leaving pairing). One that declares pairing counts towards the
    // pairing index, applied or not.
    end_pairing();
    rehandshake_due_.reset();
    if (pairing) {
        ++pairing_index_;
    }
    if (!method) {
        // The connection goes on as the last activation applied left it.
        seal(pairing_messages::write_client_pair_abort(pairing_messages::AbortReason::kMethodNotSupported,
                                                       pairing_index_),
             out);
        return out;
    }

    // The owner arbitrates between its servers (connection.md, Multiple servers).
    const bool first = !activated_;
    if (!listener_->on_activation(server_key_, activate, first)) {
        if (!pairing) {
            return goodbye(m::GoodbyeReason::kConcurrentAttempt);
        }
        seal(pairing_messages::write_client_pair_abort(pairing_messages::AbortReason::kConcurrentAttempt,
                                                       pairing_index_),
             out);
        phase_ = Phase::kClosed;
        out.close = true;
        return out;
    }

    phase_ = Phase::kActive;
    if (source_end_due_) {
        source_end_due_ = false;
        seal(m::write_client_stream_end(), out);
    }
    remove_roles(roles, playback, out);
    // A role that becomes active owes the server its state (messaging.md, client/state), as does the
    // first activation with any role.
    state_due_ = state_due_ || std::any_of(roles.begin(), roles.end(), [this](const std::string& role) {
                     return !contains(active_roles_, role);
                 });
    activities_ = activate.activities;
    active_roles_ = std::move(roles);
    activated_ = true;
    if (pairing) {
        attempt_ = std::make_unique<pairing_flow::ClientPairing>(
            pairing_flow::ClientPairingConfig{.suite = config_.suite,
                                              .handshake_hash = channel_->handshake_hash(),
                                              .matched = psk,
                                              .offered = config_.pair_methods,
                                              .static_code = config_.static_code,
                                              .connection = connection_,
                                              .gesture = config_.pairing_gesture},
            *pairing_state_, *pairing_events_);
        out.append(pairing_step(attempt_->start(*activate.pairing, pairing_index_, clock_source_->now_us())));
    }
    report(out);
    send_clock(out);
    return out;
}

SessionOutput PlayerSession::on_rehandshake(std::string_view text) {
    // Only between activations: before the first there is nothing to rotate for, and after a
    // re-handshake its server/activate comes first.
    if (!channel_ || phase_ != Phase::kActive) {
        return close_silently();
    }
    handshake::Responder responder(config_.identity, config_.suite, server_key_, channel_->handshake_hash(),
                                   *keyring_);
    const handshake::Step step = responder.receive(text);
    if (step.outcome != handshake::Outcome::kEstablished) {
        return close_silently();
    }
    SessionOutput out;
    // Message 2 goes under the keys in use; the next frame uses the new ones.
    for (const std::string& reply : step.replies) {
        seal(reply, out);
    }
    std::optional<noise::Handshake::Transport> keys = responder.take_keys();
    if (!keys) {
        return close_silently();
    }
    channel_->rekey(std::move(*keys));
    category_ = responder.category();
    end_pairing();
    rehandshake_due_.reset();
    pairing_index_ = 0;
    // The server may have discarded a client/time it received before message 2.
    clock_.restart_burst();
    phase_ = Phase::kRekeyed;
    phase_started_ = clock_source_->now_us();
    return out;
}

SessionOutput PlayerSession::pairing_step(pairing_flow::Step step) {
    SessionOutput out;
    for (const std::string& message : step.messages) {
        seal(message, out);
    }
    switch (step.after) {
        case pairing_flow::After::kContinue:
            break;
        case pairing_flow::After::kEnded:
            listener_->on_pairing_ended(attempt_ ? attempt_->aborted() : std::nullopt);
            break;
        case pairing_flow::After::kClose:
            listener_->on_pairing_ended(attempt_ ? attempt_->aborted() : std::nullopt);
            phase_ = Phase::kClosed;
            out.close = true;
            break;
        case pairing_flow::After::kPaired:
            // The record is persisted, and the server's re-handshake follows.
            rehandshake_due_ = clock_source_->now_us() + kHandshakeTimeout;
            break;
    }
    report_attempt();
    return out;
}

void PlayerSession::end_pairing() {
    if (!attempt_) {
        return;
    }
    if (!attempt_->finished()) {
        attempt_->abandon();
        listener_->on_pairing_ended(std::nullopt);
    }
    attempt_.reset();
    report_attempt();
}

void PlayerSession::report_attempt() {
    const bool in_progress = pairing_attempt_in_progress();
    if (in_progress != reported_attempt_) {
        reported_attempt_ = in_progress;
        listener_->on_pairing_attempt(in_progress);
    }
}

SessionOutput PlayerSession::displace() {
    if (phase_ == Phase::kClosed) {
        return {};
    }
    if (!only_pairing()) {
        end_pairing();
        return goodbye(m::GoodbyeReason::kAnotherServer);
    }
    SessionOutput out;
    if (attempt_ && !attempt_->finished()) {
        out = pairing_step(attempt_->abort(pairing_messages::AbortReason::kConcurrentAttempt));
    } else {
        seal(pairing_messages::write_client_pair_abort(pairing_messages::AbortReason::kConcurrentAttempt,
                                                       pairing_index_),
             out);
    }
    phase_ = Phase::kClosed;
    out.close = true;
    return out;
}

bool PlayerSession::pairing() const {
    return phase_ == Phase::kActive && contains(activities_, m::Activity::kPairing);
}

bool PlayerSession::plays() const {
    return contains(activities_, m::Activity::kPlayback);
}

bool PlayerSession::only_pairing() const {
    return pairing() && !plays();
}

bool PlayerSession::role_active(std::string_view role) const {
    return phase_ == Phase::kActive && contains(active_roles_, role);
}

bool PlayerSession::lists(const player::StreamStart& stream) const {
    if (!config_.iclforge_support) {
        return false;
    }
    const player::Support& support = *config_.iclforge_support;
    return std::find(support.data_types.begin(), support.data_types.end(), stream.data_type) !=
               support.data_types.end() &&
           std::find(support.sample_rates.begin(), support.sample_rates.end(), stream.sample_rate) !=
               support.sample_rates.end();
}

bool PlayerSession::guarded() const {
    return category_ != PskCategory::kLongTerm && keyring_->holds_record();
}

std::optional<m::ClientObject> PlayerSession::client_object() const {
    if (!config_.takes_name) {
        return std::nullopt;
    }
    m::ClientObject object{.supported_commands = {}, .name = config_.name};
    if (!guarded()) {
        object.supported_commands.push_back(m::ClientLevelCommand::kSetName);
    }
    return object;
}

SessionOutput PlayerSession::set_name(std::string name) {
    config_.name = std::move(name);
    SessionOutput out;
    if (client_reported_ && client_object() != client_reported_) {
        state_due_ = true;
        report(out);
    }
    return out;
}

m::ClientState PlayerSession::current_state() const {
    m::ClientState state;
    state.available = !external_source_;
    state.client = client_object();
    if (role_active(kPlayerRole)) {
        state.player = state_;
        if (guarded()) {
            // A paired player's output delay is not an unpaired server's to set.
            std::erase(state.player->supported_commands, m::PlayerCommand::kSetOutputDelay);
        }
    }
    if (role_active(player::kRole)) {
        state.iclforge = iclforge_state_;
    }
    if (role_active(source::kRole)) {
        state.source = source_state_;
        if (guarded()) {
            std::erase(state.source->supported_commands, source::Command::kSetName);
        }
    }
    if (role_active(artwork::kRole)) {
        state.artwork = artwork_state_;
    }
    if (role_active(visualizer::kRole)) {
        state.visualizer = visualizer_state_;
    }
    return state;
}

void PlayerSession::report(SessionOutput& out) {
    if (!state_due_ || phase_ != Phase::kActive || active_roles_.empty() || !clock_.converged()) {
        return;
    }
    state_due_ = false;
    const m::ClientState state = current_state();
    client_reported_ = state.client;
    seal(m::write_client_state(state), out);
}

SessionOutput PlayerSession::changed(std::string_view role) {
    SessionOutput out;
    if (contains(active_roles_, role)) {
        state_due_ = true;
        report(out);
    }
    return out;
}

void PlayerSession::seal_binary(std::span<const std::uint8_t> message, SessionOutput& out) {
    if (!channel_) {
        out.close = true;
        return;
    }
    std::vector<std::vector<std::uint8_t>> sealed;
    if (!channel_->seal(message, sealed)) {
        phase_ = Phase::kClosed;
        out.close = true;
        return;
    }
    for (std::vector<std::uint8_t>& ciphertext : sealed) {
        out.binary(std::move(ciphertext));
    }
}

void PlayerSession::send_clock(SessionOutput& out) {
    if (phase_ != Phase::kActive || only_pairing()) {
        return;
    }
    if (const std::optional<m::ClientTime> request = clock_.poll(clock_source_->now_us())) {
        seal(m::write_client_time(*request), out);
    }
}

SessionOutput PlayerSession::tick() {
    const std::int64_t now = clock_source_->now_us();
    switch (phase_) {
        case Phase::kHandshake:
        case Phase::kHello:
            if (now - phase_started_ > kHandshakeTimeout) {
                return close_silently();
            }
            return {};
        case Phase::kProvisional:
        case Phase::kRekeyed:
            if (now - phase_started_ > kProvisionalTimeout) {
                return close_silently();
            }
            return {};
        case Phase::kActive: {
            if (rehandshake_due_ && now > *rehandshake_due_) {
                return close_silently();
            }
            SessionOutput out;
            if (attempt_) {
                out = pairing_step(attempt_->tick(now));
            }
            send_clock(out);
            return out;
        }
        case Phase::kClosed:
            return {};
    }
    return {};
}

std::int64_t PlayerSession::next_tick_us() const {
    constexpr std::int64_t kIdle = 1'000'000;
    if (phase_ != Phase::kActive || only_pairing()) {
        return kIdle;
    }
    const std::int64_t now = clock_source_->now_us();
    const std::int64_t due = clock_.next_due();
    if (due <= now) {
        return 1'000;
    }
    return std::clamp<std::int64_t>(due - now, 1'000, kIdle);
}

SessionOutput PlayerSession::set_state(const m::PlayerState& state) {
    state_ = state;
    return changed(kPlayerRole);
}

SessionOutput PlayerSession::set_iclforge_state(const player::State& state) {
    iclforge_state_ = state;
    return changed(player::kRole);
}

SessionOutput PlayerSession::set_artwork_state(const artwork::Channels& channels) {
    artwork_state_ = channels;
    return changed(artwork::kRole);
}

SessionOutput PlayerSession::set_visualizer_state(const visualizer::State& state) {
    visualizer_state_ = state;
    return changed(visualizer::kRole);
}

SessionOutput PlayerSession::set_source_state(const source::State& state) {
    source_state_ = state;
    return changed(source::kRole);
}

SessionOutput PlayerSession::send_command(const controller::CommandMessage& command) {
    SessionOutput out;
    if (role_active(controller::kRole)) {
        m::ClientCommand message;
        message.controller = command;
        seal(m::write_client_command(message), out);
    }
    return out;
}

SessionOutput PlayerSession::send_iclforge_request(const player::Request& request) {
    SessionOutput out;
    if (!role_active(player::kRole) || !config_.iclforge_support) {
        return out;
    }
    const std::optional<player::Request> cut = player::accept_request(request, *config_.iclforge_support);
    if (!cut) {
        return out;
    }
    m::ClientCommand message;
    message.iclforge = *cut;
    seal(m::write_client_command(message), out);
    return out;
}

SessionOutput PlayerSession::start_source_stream(const m::ClientStreamStart& start) {
    SessionOutput out;
    if (!role_active(source::kRole) || !source_started() || external_source_ ||
        std::find(source_codecs_.begin(), source_codecs_.end(), start.format.codec) == source_codecs_.end()) {
        return out;
    }
    seal(m::write_client_stream_start(start), out);
    source_pending_ = false;
    source_stream_open_ = true;
    return out;
}

SessionOutput PlayerSession::send_source_audio(std::int64_t timestamp_us, std::span<const std::uint8_t> frame) {
    SessionOutput out;
    if (source_stream_open_ && role_active(source::kRole)) {
        seal_binary(source::write_chunk(timestamp_us, frame), out);
    }
    return out;
}

SessionOutput PlayerSession::end_source_stream() {
    SessionOutput out;
    if (!source_started()) {
        return out;
    }
    source_pending_ = false;
    source_stream_open_ = false;
    if (phase_ == Phase::kRekeyed) {
        // Nothing may go out until the server's activation.
        source_end_due_ = true;
        return out;
    }
    seal(m::write_client_stream_end(), out);
    return out;
}

SessionOutput PlayerSession::set_external_source(bool external) {
    SessionOutput out;
    if (external == external_source_) {
        return out;
    }
    external_source_ = external;
    if (external) {
        // A source ends its input stream before it reports itself unavailable, and needs a new
        // start after (roles/source/v1.md).
        source_pending_ = false;
        out.append(end_source_stream());
    }
    state_due_ = true;
    report(out);
    return out;
}

SessionOutput PlayerSession::resume_pairing() {
    if (!attempt_ || !pairing()) {
        return {};
    }
    return pairing_step(attempt_->resume(clock_source_->now_us()));
}

SessionOutput PlayerSession::cancel_pairing() {
    if (!attempt_ || !pairing()) {
        return {};
    }
    return pairing_step(attempt_->cancel());
}

SessionOutput PlayerSession::goodbye(m::GoodbyeReason reason) {
    SessionOutput out;
    // After a re-handshake nothing goes out before the server's activation.
    if (channel_ && phase_ != Phase::kHandshake && phase_ != Phase::kClosed && phase_ != Phase::kRekeyed) {
        seal(m::write_client_goodbye(reason), out);
    }
    phase_ = Phase::kClosed;
    out.close = true;
    return out;
}

}  // namespace iclforge::sendspin
