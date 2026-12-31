#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/messages.hpp"

// The pairing messages (pairing.md, Messages), each a struct with a writer and a reader. The
// binary values - nonces, shares, tags, wrapped PSKs - are fixed-size and base64url, and a
// reader refuses any of the wrong length: a pairing message that no conformant peer produces
// is a protocol error (pairing.md, Protocol errors).

namespace iclforge::inline v1::sendspin::pairing_messages {

using crypto::Digest32;
using crypto::Digest64;
using crypto::Key32;
using messages::MessageError;

inline constexpr std::size_t kWrappedBytes = 48;
using Wrapped = std::array<std::uint8_t, kWrappedBytes>;

inline constexpr std::size_t kMaxPendingMessageBytes = 200;

struct PairPending {
    std::uint32_t pairing_index = 0;
    // Empty when absent. A longer one than kMaxPendingMessageBytes is cut when written, and
    // malformed when read.
    std::string message;
};

// client/pair-init: commit_B in the dynamic code flow only.
struct ClientPairInit {
    std::uint32_t pairing_index = 0;
    std::optional<Digest32> commit_b;
};

// server/pair-init: nonce_A in the first round only.
struct ServerPairInit {
    std::optional<Key32> nonce_a;
};

// client/pair-confirm: the sealed nonce_B in the dynamic code flow only.
struct ClientPairConfirm {
    Digest64 client_kc{};
    std::optional<Wrapped> wrapped_nonce_b;
};

// client/pair-finalize: exactly one of the two.
struct ClientPairFinalize {
    std::optional<Key32> long_term_psk;
    std::optional<Wrapped> wrapped_psk;
};

enum class AbortReason : std::uint8_t {
    kAttemptTimeout,
    kConcurrentAttempt,
    kMethodNotSupported,
    kCodeMismatch,
    kUserCancelled,
};

struct PairAbort {
    // Required from a client and absent from a server; which side sent it is the flow's check.
    std::optional<std::uint32_t> pairing_index;
    // Nothing when the reason is not one the reader knows, which is no error.
    std::optional<AbortReason> reason;
};

[[nodiscard]] std::string write_pair_pending(const PairPending& pending);
[[nodiscard]] std::expected<PairPending, MessageError> read_pair_pending(json::Value payload);

[[nodiscard]] std::string write_client_pair_init(const ClientPairInit& init);
[[nodiscard]] std::expected<ClientPairInit, MessageError> read_client_pair_init(json::Value payload);

[[nodiscard]] std::string write_server_pair_init(const ServerPairInit& init);
[[nodiscard]] std::expected<ServerPairInit, MessageError> read_server_pair_init(json::Value payload);

// server/pair-auth and client/pair-auth: one CPace share each.
[[nodiscard]] std::string write_server_pair_auth(const Key32& pake_msg_1);
[[nodiscard]] std::expected<Key32, MessageError> read_server_pair_auth(json::Value payload);
[[nodiscard]] std::string write_client_pair_auth(const Key32& pake_msg_2);
[[nodiscard]] std::expected<Key32, MessageError> read_client_pair_auth(json::Value payload);

// server/pair-confirm: one tag.
[[nodiscard]] std::string write_server_pair_confirm(const Digest64& server_kc);
[[nodiscard]] std::expected<Digest64, MessageError> read_server_pair_confirm(json::Value payload);

// client/pair-retry: no payload fields.
[[nodiscard]] std::string write_client_pair_retry();

[[nodiscard]] std::string write_client_pair_confirm(const ClientPairConfirm& confirm);
// Which flow requires wrapped_nonce_B is the flow's check.
[[nodiscard]] std::expected<ClientPairConfirm, MessageError> read_client_pair_confirm(json::Value payload);

[[nodiscard]] std::string write_client_pair_finalize(const ClientPairFinalize& finalize);
// Malformed unless exactly one field is present.
[[nodiscard]] std::expected<ClientPairFinalize, MessageError> read_client_pair_finalize(json::Value payload);

// server/pair-finalize: no payload fields.
[[nodiscard]] std::string write_server_pair_finalize();

[[nodiscard]] std::string write_client_pair_abort(AbortReason reason, std::uint32_t pairing_index);
[[nodiscard]] std::string write_server_pair_abort(AbortReason reason);
[[nodiscard]] std::expected<PairAbort, MessageError> read_pair_abort(json::Value payload);

}  // namespace iclforge::sendspin::pairing_messages
