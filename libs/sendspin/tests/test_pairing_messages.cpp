#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"

// The pairing messages: each written as pairing.md defines it, read back, and refused when a value
// has the wrong length or a required one is missing.

namespace {

namespace pm = iclforge::sendspin::pairing_messages;
namespace m = iclforge::sendspin::messages;
namespace json = iclforge::sendspin::json;

struct Parsed {
    std::string text;
    std::vector<json::Token> tokens;
    json::Document document;
    std::optional<m::Envelope> envelope;

    explicit Parsed(std::string message) : text(std::move(message)) {
        if (document.parse(text, tokens, 1024)) {
            envelope = m::read_envelope(document);
        }
    }
    Parsed(const Parsed&) = delete;
    Parsed& operator=(const Parsed&) = delete;
    Parsed(Parsed&&) = delete;
    Parsed& operator=(Parsed&&) = delete;
    ~Parsed() = default;

    [[nodiscard]] json::Value payload() const {
        REQUIRE(envelope.has_value());
        return envelope->payload;
    }
};

template <class T>
T filled(std::uint8_t first) {
    T bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::uint8_t>(first + i);
    }
    return bytes;
}

}  // namespace

TEST_CASE("pairing messages: pair-pending and pair-init", "[sendspin][pairing_messages]") {
    const std::string pending = pm::write_pair_pending({.pairing_index = 2, .message = "Press the button"});
    CHECK(pending == R"({"type":"client/pair-pending","payload":{"pairing_index":2,"message":"Press the button"}})");
    const auto read_pending = pm::read_pair_pending(Parsed(pending).payload());
    REQUIRE(read_pending.has_value());
    CHECK(read_pending->pairing_index == 2);
    CHECK(read_pending->message == "Press the button");

    const pm::Digest32 commit = filled<pm::Digest32>(0);
    const std::string init = pm::write_client_pair_init({.pairing_index = 1, .commit_b = commit});
    CHECK(init ==
          R"({"type":"client/pair-init","payload":{"pairing_index":1,"commit_B":"AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8"}})");
    const auto read_init = pm::read_client_pair_init(Parsed(init).payload());
    REQUIRE(read_init.has_value());
    CHECK(read_init->commit_b == commit);
    CHECK_FALSE(pm::read_client_pair_init(
                    Parsed(R"({"type":"client/pair-init","payload":{"pairing_index":1,"commit_B":"AAEC"}})").payload())
                    .has_value());
    CHECK_FALSE(pm::read_client_pair_init(Parsed(R"({"type":"client/pair-init","payload":{}})").payload()).has_value());

    // server/pair-init: nonce_A in the first round only.
    const std::string later = pm::write_server_pair_init({.nonce_a = std::nullopt});
    CHECK(later == R"({"type":"server/pair-init","payload":{}})");
    CHECK(pm::read_server_pair_init(Parsed(later).payload()).has_value());
    const pm::Key32 nonce = filled<pm::Key32>(100);
    const auto first = pm::read_server_pair_init(Parsed(pm::write_server_pair_init({.nonce_a = nonce})).payload());
    REQUIRE(first.has_value());
    CHECK(first->nonce_a == nonce);
}

TEST_CASE("pairing messages: shares, tags, confirm and finalize", "[sendspin][pairing_messages]") {
    const pm::Key32 ya = filled<pm::Key32>(1);
    const pm::Key32 yb = filled<pm::Key32>(2);
    CHECK(pm::read_server_pair_auth(Parsed(pm::write_server_pair_auth(ya)).payload()) == ya);
    CHECK(pm::read_client_pair_auth(Parsed(pm::write_client_pair_auth(yb)).payload()) == yb);
    CHECK_FALSE(pm::read_client_pair_auth(Parsed(pm::write_server_pair_auth(ya)).payload()).has_value());

    const pm::Digest64 tag = filled<pm::Digest64>(7);
    const std::string confirm = pm::write_server_pair_confirm(tag);
    // A 64-byte tag is 86 characters.
    CHECK(confirm.size() == std::string(R"({"type":"server/pair-confirm","payload":{"server_kc":""}})").size() + 86);
    CHECK(pm::read_server_pair_confirm(Parsed(confirm).payload()) == tag);

    const pm::Wrapped wrapped = filled<pm::Wrapped>(9);
    const pm::ClientPairConfirm both{.client_kc = tag, .wrapped_nonce_b = wrapped};
    const std::string text = pm::write_client_pair_confirm(both);
    CHECK(text.find("wrapped_nonce_B") != std::string::npos);
    const auto read_back = pm::read_client_pair_confirm(Parsed(text).payload());
    REQUIRE(read_back.has_value());
    CHECK(read_back->client_kc == tag);
    CHECK(read_back->wrapped_nonce_b == wrapped);

    CHECK(pm::write_client_pair_retry() == R"({"type":"client/pair-retry","payload":{}})");
    CHECK(pm::write_server_pair_finalize() == R"({"type":"server/pair-finalize","payload":{}})");

    const auto direct = pm::read_client_pair_finalize(
        Parsed(pm::write_client_pair_finalize({.long_term_psk = ya, .wrapped_psk = std::nullopt})).payload());
    REQUIRE(direct.has_value());
    CHECK(direct->long_term_psk == ya);
    const auto sealed = pm::read_client_pair_finalize(
        Parsed(pm::write_client_pair_finalize({.long_term_psk = std::nullopt, .wrapped_psk = wrapped})).payload());
    REQUIRE(sealed.has_value());
    CHECK(sealed->wrapped_psk == wrapped);
    CHECK_FALSE(pm::read_client_pair_finalize(Parsed(R"({"type":"client/pair-finalize","payload":{}})").payload())
                    .has_value());
}

TEST_CASE("pairing messages: abort", "[sendspin][pairing_messages]") {
    // A client names the pairing it means, a server does not.
    CHECK(pm::write_client_pair_abort(pm::AbortReason::kCodeMismatch, 3) ==
          R"({"type":"pair/abort","payload":{"pairing_index":3,"reason":"pairing_code_mismatch"}})");
    CHECK(pm::write_server_pair_abort(pm::AbortReason::kUserCancelled) ==
          R"({"type":"pair/abort","payload":{"reason":"user_cancelled"}})");

    for (const pm::AbortReason reason :
         {pm::AbortReason::kAttemptTimeout, pm::AbortReason::kConcurrentAttempt, pm::AbortReason::kMethodNotSupported,
          pm::AbortReason::kCodeMismatch, pm::AbortReason::kUserCancelled}) {
        const auto from_client = pm::read_pair_abort(Parsed(pm::write_client_pair_abort(reason, 7)).payload());
        REQUIRE(from_client.has_value());
        CHECK(from_client->reason == reason);
        CHECK(from_client->pairing_index == 7U);
        const auto from_server = pm::read_pair_abort(Parsed(pm::write_server_pair_abort(reason)).payload());
        REQUIRE(from_server.has_value());
        CHECK(from_server->reason == reason);
        CHECK_FALSE(from_server->pairing_index.has_value());
    }
    // A reason this reader does not know is no error; one that is missing, or an index that is not a
    // number, is.
    const auto unknown = pm::read_pair_abort(Parsed(R"({"type":"pair/abort","payload":{"reason":"bored"}})").payload());
    REQUIRE(unknown.has_value());
    CHECK_FALSE(unknown->reason.has_value());
    CHECK_FALSE(pm::read_pair_abort(Parsed(R"({"type":"pair/abort","payload":{}})").payload()).has_value());
    CHECK_FALSE(pm::read_pair_abort(
                    Parsed(R"({"type":"pair/abort","payload":{"pairing_index":"1","reason":"user_cancelled"}})").payload())
                    .has_value());
}
