#include "iclforge/sendspin/pairing_flow.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "iclforge/sendspin/cpace.hpp"
#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/pairing.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"

namespace iclforge::inline v1::sendspin::pairing_flow {

namespace {

namespace m = messages;
namespace pm = pairing_messages;
using handshake::PskCategory;

constexpr std::size_t kStaticCodeDigits = 8;

[[nodiscard]] std::span<const std::uint8_t> bytes_of(std::string_view text) {
    return {static_cast<const std::uint8_t*>(static_cast<const void*>(text.data())), text.size()};
}

[[nodiscard]] const m::PairMethodDescriptor* offered(const std::vector<m::PairMethodDescriptor>& list,
                                                     m::PairMethod method) {
    const auto found = std::find_if(list.begin(), list.end(),
                                    [method](const m::PairMethodDescriptor& d) { return d.method == method; });
    return found == list.end() ? nullptr : &*found;
}

// PRS: the code's ASCII digits, or the qr_code format's 24 raw bytes (pairing.md, PAKE).
[[nodiscard]] std::vector<std::uint8_t> code_bytes(const Code& code) {
    if (const auto* digits = std::get_if<std::string>(&code)) {
        const std::span<const std::uint8_t> bytes = bytes_of(*digits);
        return {bytes.begin(), bytes.end()};
    }
    const auto& raw = std::get<std::array<std::uint8_t, 24>>(code);
    return {raw.begin(), raw.end()};
}

[[nodiscard]] bool all_digits(std::string_view text, std::size_t length) {
    return text.size() == length && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

}  // namespace

// --- ClientPairing ---------------------------------------------------------------------

ClientPairing::ClientPairing(ClientPairingConfig config, ClientPairingState& state, ClientPairingEvents& events)
    : config_(std::move(config)), shared_(&state), events_(&events) {}

ClientPairing::~ClientPairing() {
    finish();
    crypto::wipe(nonce_b_);
    crypto::wipe(long_term_psk_);
}

void ClientPairing::finish() {
    state_ = State::kDone;
    if (std::exchange(running_, false)) {
        shared_->attempt_ended();
    }
}

Step ClientPairing::abort(pm::AbortReason reason) {
    finish();
    aborted_ = reason;
    return {.after = reason == pm::AbortReason::kConcurrentAttempt ? After::kClose : After::kEnded,
            .messages = {pm::write_client_pair_abort(reason, pairing_index_)}};
}

Step ClientPairing::protocol_error() {
    finish();
    return {.after = After::kClose, .messages = {}};
}

std::vector<std::uint8_t> ClientPairing::prs() const {
    return code_ ? code_bytes(*code_) : std::vector<std::uint8_t>{};
}

Step ClientPairing::start(const m::PairingActivation& activation, std::uint32_t pairing_index, std::int64_t now) {
    pairing_index_ = pairing_index;
    if (!activation.method) {
        return abort(pm::AbortReason::kMethodNotSupported);
    }
    method_ = *activation.method;
    const m::PairMethodDescriptor* descriptor = offered(config_.offered, method_);
    // pairing.method is pairing_psk exactly when the matched PSK is the pairing PSK
    // (messaging.md, server/activate).
    const bool pairing_psk_matched = config_.matched == PskCategory::kPairing;
    if (descriptor == nullptr || (method_ == m::PairMethod::kPairingPsk) != pairing_psk_matched) {
        return abort(pm::AbortReason::kMethodNotSupported);
    }

    switch (method_) {
        case m::PairMethod::kPairingPsk:
            if (!crypto::random_bytes(long_term_psk_)) {
                return protocol_error();
            }
            attempt_started_ = now;
            state_ = State::kFinalize;
            // client/pair-finalize follows without waiting for an answer.
            return {.after = After::kContinue,
                    .messages = {pm::write_client_pair_init({.pairing_index = pairing_index_, .commit_b = std::nullopt}),
                                 pm::write_client_pair_finalize(
                                     {.long_term_psk = long_term_psk_, .wrapped_psk = std::nullopt})}};

        case m::PairMethod::kDynamicCode:
            if (!activation.format || std::find(descriptor->formats.begin(), descriptor->formats.end(),
                                                *activation.format) == descriptor->formats.end()) {
                return abort(pm::AbortReason::kMethodNotSupported);
            }
            format_ = activation.format;
            break;

        case m::PairMethod::kStaticCode:
            if (!all_digits(config_.static_code, kStaticCodeDigits)) {
                return abort(pm::AbortReason::kMethodNotSupported);
            }
            break;
    }
    return may_start(now) ? begin_attempt(now) : hold_back();
}

bool ClientPairing::may_start(std::int64_t now) const {
    return shared_->admits(now, config_.connection);
}

Step ClientPairing::hold_back() {
    state_ = State::kPending;
    events_->on_held_back();
    // One client/pair-pending an attempt.
    return {.after = After::kContinue,
            .messages = {pm::write_pair_pending({.pairing_index = pairing_index_, .message = config_.gesture})}};
}

Step ClientPairing::begin_attempt(std::int64_t now) {
    attempt_started_ = now;
    round_ = 1;
    // The window's first attempt binds it to this connection.
    if (!shared_->window_connection) {
        shared_->window_connection = config_.connection;
    }
    running_ = true;
    shared_->attempt_began();
    if (method_ == m::PairMethod::kDynamicCode) {
        const std::optional<Digest32> commitment =
            crypto::random_bytes(nonce_b_) ? pairing::commit(nonce_b_) : std::nullopt;
        if (!commitment) {
            return protocol_error();
        }
        state_ = State::kServerInit;
        return {.after = After::kContinue,
                .messages = {pm::write_client_pair_init({.pairing_index = pairing_index_, .commit_b = *commitment})}};
    }
    code_ = config_.static_code;
    state_ = State::kAuth;
    return {.after = After::kContinue,
            .messages = {pm::write_client_pair_init({.pairing_index = pairing_index_, .commit_b = std::nullopt})}};
}

Step ClientPairing::resume(std::int64_t now) {
    if (state_ != State::kPending || !may_start(now)) {
        return {};
    }
    return begin_attempt(now);
}

Step ClientPairing::cancel() {
    if (state_ == State::kDone) {
        return {};
    }
    shared_->close_window();
    return abort(pm::AbortReason::kUserCancelled);
}

void ClientPairing::abandon() {
    // A round already counted when its server/pair-init arrived, which is the spec's "only
    // when the code was already being emitted".
    finish();
}

Step ClientPairing::tick(std::int64_t now) {
    if (state_ == State::kDone || state_ == State::kPending || !attempt_started_) {
        return {};
    }
    if (now - *attempt_started_ >= kAttemptTimeout) {
        return abort(pm::AbortReason::kAttemptTimeout);
    }
    return {};
}

Step ClientPairing::receive(std::string_view type, json::Value payload, std::int64_t /*now*/) {
    if (state_ == State::kDone) {
        // Messages still in flight after the attempt ended are discarded.
        return {};
    }
    if (type == "pair/abort") {
        const auto received = pm::read_pair_abort(payload);
        if (!received) {
            return protocol_error();
        }
        finish();
        aborted_ = received->reason;
        return {.after = received->reason == pm::AbortReason::kConcurrentAttempt ? After::kClose : After::kEnded,
                .messages = {}};
    }

    switch (state_) {
        case State::kPending:
            return protocol_error();

        case State::kServerInit: {
            if (type != "server/pair-init") {
                return protocol_error();
            }
            const auto init = pm::read_server_pair_init(payload);
            if (!init || (round_ == 1) != init->nonce_a.has_value()) {
                return protocol_error();
            }
            if (round_ == 1) {
                if (format_ == m::CodeFormat::kQrCode) {
                    const auto qr = pairing::derive_qr_code(config_.handshake_hash, *init->nonce_a, nonce_b_);
                    if (!qr) {
                        return protocol_error();
                    }
                    code_ = *qr;
                } else {
                    std::optional<std::string> digits =
                        pairing::derive_digits(config_.handshake_hash, *init->nonce_a, nonce_b_);
                    if (!digits) {
                        return protocol_error();
                    }
                    code_ = std::move(*digits);
                }
            }
            // The round begins, and the code is emitted: it counts toward the round limit
            // however it ends.
            ++shared_->window_rounds;
            events_->on_code(*code_);
            state_ = State::kAuth;
            return {};
        }

        case State::kAuth: {
            if (type != "server/pair-auth") {
                return protocol_error();
            }
            const auto ya = pm::read_server_pair_auth(payload);
            if (!ya) {
                return protocol_error();
            }
            if (method_ == m::PairMethod::kStaticCode) {
                ++shared_->window_attempts;
            }
            sid_ = pairing::pake_sid(config_.handshake_hash, pairing_index_, round_);
            const std::vector<std::uint8_t> code = prs();
            std::optional<cpace::Party> party =
                cpace::Party::start(cpace::Role::kResponder, code, {}, sid_, bytes_of(pairing::kClientAd));
            if (!party || !party->derive(*ya, bytes_of(pairing::kServerAd))) {
                return protocol_error();
            }
            party_ = std::make_unique<cpace::Party>(std::move(*party));
            state_ = State::kConfirm;
            return {.after = After::kContinue, .messages = {pm::write_client_pair_auth(party_->share())}};
        }

        case State::kConfirm: {
            if (type != "server/pair-confirm") {
                return protocol_error();
            }
            const auto ta = pm::read_server_pair_confirm(payload);
            if (!ta || !party_) {
                return protocol_error();
            }
            if (!party_->verify(*ta)) {
                if (method_ == m::PairMethod::kStaticCode) {
                    return abort(pm::AbortReason::kCodeMismatch);
                }
                // At the round limit the attempt ends, and later ones wait for the operator.
                if (shared_->exhausted()) {
                    return abort(pm::AbortReason::kCodeMismatch);
                }
                ++round_;
                party_.reset();
                state_ = State::kServerInit;
                return {.after = After::kContinue, .messages = {pm::write_client_pair_retry()}};
            }
            const std::optional<crypto::Digest64> tb = party_->tag();
            const std::optional<Key32> psk_key =
                pairing::wrap_key(pairing::Wrapped::kLongTermPsk, sid_, party_->isk());
            if (!tb || !psk_key || !crypto::random_bytes(long_term_psk_)) {
                return protocol_error();
            }
            const auto wrapped_psk = pairing::wrap(config_.suite, *psk_key, long_term_psk_);
            if (!wrapped_psk) {
                return protocol_error();
            }
            pm::ClientPairConfirm confirm{.client_kc = *tb, .wrapped_nonce_b = std::nullopt};
            if (method_ == m::PairMethod::kDynamicCode) {
                const std::optional<Key32> nonce_key =
                    pairing::wrap_key(pairing::Wrapped::kNonceB, sid_, party_->isk());
                const auto wrapped_nonce = nonce_key ? pairing::wrap(config_.suite, *nonce_key, nonce_b_) : std::nullopt;
                if (!wrapped_nonce) {
                    return protocol_error();
                }
                confirm.wrapped_nonce_b = *wrapped_nonce;
            }
            state_ = State::kFinalize;
            // client/pair-finalize follows client/pair-confirm without waiting (pairing.md).
            return {.after = After::kContinue,
                    .messages = {pm::write_client_pair_confirm(confirm),
                                 pm::write_client_pair_finalize({.long_term_psk = std::nullopt, .wrapped_psk = *wrapped_psk})}};
        }

        case State::kFinalize: {
            if (type != "server/pair-finalize") {
                return protocol_error();
            }
            events_->on_paired(long_term_psk_);
            if (method_ != m::PairMethod::kPairingPsk) {
                shared_->close_window();
            }
            finish();
            return {.after = After::kPaired, .messages = {}};
        }

        case State::kDone:
            return {};
    }
    return protocol_error();
}

// --- ServerPairing ---------------------------------------------------------------------

ServerPairing::ServerPairing(ServerPairingConfig config) : config_(config) {}

ServerPairing::~ServerPairing() {
    crypto::wipe(config_.pairing_psk);
    crypto::wipe(nonce_a_);
    crypto::wipe(long_term_psk_);
}

void ServerPairing::activated(const m::PairingActivation& activation, std::uint32_t pairing_index) {
    method_ = activation.method.value_or(m::PairMethod::kPairingPsk);
    format_ = activation.format;
    pairing_index_ = pairing_index;
    round_ = 0;
    state_ = State::kInit;
}

Step ServerPairing::protocol_error() {
    state_ = State::kDone;
    return {.after = After::kClose, .messages = {}};
}

Step ServerPairing::mismatch() {
    state_ = State::kDone;
    aborted_ = pm::AbortReason::kCodeMismatch;
    return {.after = After::kEnded, .messages = {pm::write_server_pair_abort(pm::AbortReason::kCodeMismatch)}};
}

std::vector<std::uint8_t> ServerPairing::prs() const {
    return code_ ? code_bytes(*code_) : std::vector<std::uint8_t>{};
}

Step ServerPairing::cancel() {
    if (state_ == State::kDone) {
        return {};
    }
    state_ = State::kDone;
    aborted_ = pm::AbortReason::kUserCancelled;
    return {.after = After::kEnded, .messages = {pm::write_server_pair_abort(pm::AbortReason::kUserCancelled)}};
}

Step ServerPairing::enter_code(const Code& code) {
    if (state_ != State::kCode) {
        return {};
    }
    const bool qr = std::holds_alternative<std::array<std::uint8_t, 24>>(code);
    const bool wants_qr = method_ == m::PairMethod::kDynamicCode && format_ == m::CodeFormat::kQrCode;
    const std::size_t digits = method_ == m::PairMethod::kStaticCode ? kStaticCodeDigits : pairing::kCodeDigits;
    if (qr != wants_qr || (!qr && !all_digits(std::get<std::string>(code), digits))) {
        // Not a code of the shape this attempt uses; the operator can enter it again.
        return {};
    }
    code_ = code;
    sid_ = pairing::pake_sid(config_.handshake_hash, pairing_index_, round_);
    const std::vector<std::uint8_t> bytes = prs();
    std::optional<cpace::Party> party =
        cpace::Party::start(cpace::Role::kInitiator, bytes, {}, sid_, bytes_of(pairing::kServerAd));
    if (!party) {
        return protocol_error();
    }
    party_ = std::make_unique<cpace::Party>(std::move(*party));
    state_ = State::kClientAuth;
    return {.after = After::kContinue, .messages = {pm::write_server_pair_auth(party_->share())}};
}

Step ServerPairing::finalize(const pm::ClientPairFinalize& finalize) {
    if (finalize.long_term_psk) {
        long_term_psk_ = *finalize.long_term_psk;
    } else {
        const std::optional<Key32> key =
            party_ ? pairing::wrap_key(pairing::Wrapped::kLongTermPsk, sid_, party_->isk()) : std::nullopt;
        const std::optional<Key32> psk =
            key && finalize.wrapped_psk ? pairing::unwrap(config_.suite, *key, *finalize.wrapped_psk) : std::nullopt;
        if (!psk) {
            return protocol_error();
        }
        long_term_psk_ = *psk;
    }
    // Neither the published Sentinel nor the pairing PSK may become a record (pairing.md, Protocol
    // errors).
    if (long_term_psk_ == handshake::sentinel_psk() ||
        (config_.matched == PskCategory::kPairing && long_term_psk_ == config_.pairing_psk)) {
        return protocol_error();
    }
    state_ = State::kDone;
    return {.after = After::kPaired, .messages = {pm::write_server_pair_finalize()}};
}

Step ServerPairing::receive(std::string_view type, json::Value payload) {
    if (state_ == State::kDone) {
        return {};
    }
    if (type == "pair/abort") {
        const auto received = pm::read_pair_abort(payload);
        if (!received || !received->pairing_index || *received->pairing_index > pairing_index_) {
            return protocol_error();
        }
        if (*received->pairing_index < pairing_index_) {
            // About an attempt this one superseded (pairing.md, Pairing index).
            return {};
        }
        aborted_ = received->reason.value_or(pm::AbortReason::kUserCancelled);
        state_ = State::kDone;
        return {.after = received->reason == pm::AbortReason::kConcurrentAttempt ? After::kClose : After::kEnded,
                .messages = {}};
    }
    if (type == "client/pair-pending") {
        const auto pending = pm::read_pair_pending(payload);
        if (!pending || pending->pairing_index > pairing_index_) {
            return protocol_error();
        }
        if (pending->pairing_index == pairing_index_) {
            if (state_ != State::kInit || method_ == m::PairMethod::kPairingPsk) {
                return protocol_error();
            }
            held_back_ = true;
            if (pending->message.empty()) {
                pending_.reset();
            } else {
                pending_ = pending->message;
            }
        }
        return {};
    }

    switch (state_) {
        case State::kInit: {
            if (type != "client/pair-init") {
                // Until this activation's client/pair-init, any other message can only be one the
                // client sent in the attempt this activation superseded, which is discarded
                // (pairing.md, Entering and leaving pairing).
                return pairing_index_ > 1 ? Step{} : protocol_error();
            }
            const auto init = pm::read_client_pair_init(payload);
            if (!init || init->pairing_index > pairing_index_) {
                return protocol_error();
            }
            if (init->pairing_index < pairing_index_) {
                // A leftover from a superseded pairing (pairing.md, Pairing index).
                return {};
            }
            held_back_ = false;
            pending_.reset();
            round_ = 1;
            if (method_ == m::PairMethod::kDynamicCode) {
                if (!init->commit_b || !crypto::random_bytes(nonce_a_)) {
                    return protocol_error();
                }
                commit_b_ = init->commit_b;
                state_ = State::kCode;
                return {.after = After::kContinue, .messages = {pm::write_server_pair_init({.nonce_a = nonce_a_})}};
            }
            if (init->commit_b) {
                return protocol_error();
            }
            if (method_ == m::PairMethod::kPairingPsk) {
                state_ = State::kFinalize;
                return {};
            }
            state_ = State::kCode;
            return {};
        }

        case State::kCode:
            return protocol_error();

        case State::kClientAuth: {
            if (type != "client/pair-auth") {
                return protocol_error();
            }
            const auto yb = pm::read_client_pair_auth(payload);
            if (!yb || !party_ || !party_->derive(*yb, bytes_of(pairing::kClientAd))) {
                return protocol_error();
            }
            const std::optional<crypto::Digest64> ta = party_->tag();
            if (!ta) {
                return protocol_error();
            }
            state_ = State::kConfirm;
            return {.after = After::kContinue, .messages = {pm::write_server_pair_confirm(*ta)}};
        }

        case State::kConfirm: {
            if (type == "client/pair-retry") {
                if (method_ != m::PairMethod::kDynamicCode) {
                    return protocol_error();
                }
                if (round_ >= ClientPairingState::kRoundLimit) {
                    return mismatch();
                }
                // Another round: the same code, entered again, under a new sid.
                ++round_;
                party_.reset();
                code_.reset();
                state_ = State::kCode;
                return {.after = After::kContinue, .messages = {pm::write_server_pair_init({.nonce_a = std::nullopt})}};
            }
            if (type != "client/pair-confirm") {
                return protocol_error();
            }
            const auto confirm = pm::read_client_pair_confirm(payload);
            if (!confirm || !party_) {
                return protocol_error();
            }
            const bool tag_ok = party_->verify(confirm->client_kc);
            if (method_ == m::PairMethod::kStaticCode) {
                if (!tag_ok) {
                    return mismatch();
                }
                state_ = State::kFinalize;
                return {};
            }

            // The dynamic code: the tag, the commitment, and the binding of the entered code to
            // this handshake, in that order (pairing.md, Server verification).
            if (!confirm->wrapped_nonce_b) {
                return protocol_error();
            }
            if (!tag_ok) {
                return mismatch();
            }
            const std::optional<Key32> key = pairing::wrap_key(pairing::Wrapped::kNonceB, sid_, party_->isk());
            const std::optional<Key32> nonce_b =
                key ? pairing::unwrap(config_.suite, *key, *confirm->wrapped_nonce_b) : std::nullopt;
            const std::optional<Digest32> opened = nonce_b ? pairing::commit(*nonce_b) : std::nullopt;
            if (!opened || !commit_b_ || *opened != *commit_b_) {
                return protocol_error();
            }
            bool bound = false;
            if (format_ == m::CodeFormat::kQrCode) {
                const auto expected = pairing::derive_qr_code(config_.handshake_hash, nonce_a_, *nonce_b);
                bound = expected && code_ && std::holds_alternative<std::array<std::uint8_t, 24>>(*code_) &&
                        *expected == std::get<std::array<std::uint8_t, 24>>(*code_);
            } else {
                const auto expected = pairing::derive_digits(config_.handshake_hash, nonce_a_, *nonce_b);
                bound = expected && code_ && std::holds_alternative<std::string>(*code_) &&
                        *expected == std::get<std::string>(*code_);
            }
            if (!bound) {
                return protocol_error();
            }
            state_ = State::kFinalize;
            return {};
        }

        case State::kFinalize: {
            if (type != "client/pair-finalize") {
                return protocol_error();
            }
            const auto finalize_message = pm::read_client_pair_finalize(payload);
            const bool direct = method_ == m::PairMethod::kPairingPsk;
            if (!finalize_message || finalize_message->long_term_psk.has_value() != direct ||
                (direct && config_.matched != PskCategory::kPairing)) {
                return protocol_error();
            }
            return finalize(*finalize_message);
        }

        case State::kDone:
            return {};
    }
    return protocol_error();
}

}  // namespace iclforge::sendspin::pairing_flow
