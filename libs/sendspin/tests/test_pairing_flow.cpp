#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/noise.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"

// The pairing flows run between ClientPairing and ServerPairing directly, message by message:
// the Pairing PSK Flow, the dynamic code in digits and as a QR token with a mistyped code and
// its retry round, the static code behind its
// window and the connection the window binds to, the round limit, the attempt timeout and
// cancels from either side.

namespace {

using iclforge::sendspin::crypto::Digest32;
using iclforge::sendspin::crypto::Key32;
namespace flow = iclforge::sendspin::pairing_flow;
namespace m = iclforge::sendspin::messages;
namespace hs = iclforge::sendspin::handshake;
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
        REQUIRE(envelope.has_value());
    }
    Parsed(const Parsed&) = delete;
    Parsed& operator=(const Parsed&) = delete;
    Parsed(Parsed&&) = delete;
    Parsed& operator=(Parsed&&) = delete;
    ~Parsed() = default;
};

struct ClientEvents final : flow::ClientPairingEvents {
    std::vector<flow::Code> codes;
    int held_back = 0;
    std::optional<Key32> paired;

    void on_code(const flow::Code& code) override { codes.push_back(code); }
    void on_held_back() override { ++held_back; }
    void on_paired(const Key32& psk) override { paired = psk; }
};

Digest32 hash_of(std::uint8_t seed) {
    Digest32 h{};
    for (std::size_t i = 0; i < h.size(); ++i) {
        h[i] = static_cast<std::uint8_t>(seed + (i * 3));
    }
    return h;
}

const m::PairMethodDescriptor kPskDescriptor{
    .method = m::PairMethod::kPairingPsk, .locations = {}, .out_channels = {}, .formats = {}};
const m::PairMethodDescriptor kDynamicDescriptor{.method = m::PairMethod::kDynamicCode,
                                                 .locations = {},
                                                 .out_channels = {m::OutChannel::kDisplay},
                                                 .formats = {m::CodeFormat::kDigits, m::CodeFormat::kQrCode}};
const m::PairMethodDescriptor kStaticDescriptor{
    .method = m::PairMethod::kStaticCode, .locations = {m::SecretLocation::kDevice}, .out_channels = {}, .formats = {}};

// A client and a server pairing on one connection.
struct Pairing {
    iclforge::sendspin::noise::Suite suite = iclforge::sendspin::noise::Suite::kAesGcmSha256;
    flow::ClientPairingState state;
    ClientEvents events;
    std::unique_ptr<flow::ClientPairing> client;
    std::unique_ptr<flow::ServerPairing> server;
    std::int64_t now = 0;
    flow::After client_after = flow::After::kContinue;
    flow::After server_after = flow::After::kContinue;

    Pairing(hs::PskCategory matched, std::vector<m::PairMethodDescriptor> offered,
            std::string static_code = "12345678", Digest32 client_hash = hash_of(1), Digest32 server_hash = hash_of(1),
            std::uint64_t connection = 1) {
        // The operator has opened a window, but for a case that closes it.
        state.open_window(0);
        client = std::make_unique<flow::ClientPairing>(
            flow::ClientPairingConfig{.suite = suite,
                                      .handshake_hash = client_hash,
                                      .matched = matched,
                                      .offered = std::move(offered),
                                      .static_code = std::move(static_code),
                                      .connection = connection,
                                      .gesture = "Press the button on the back."},
            state, events);
        server = std::make_unique<flow::ServerPairing>(flow::ServerPairingConfig{
            .suite = suite, .handshake_hash = server_hash, .matched = matched});
    }

    // Delivers `messages` to the server, and what the server answers to the client, until
    // neither has anything more to say.
    void to_server(std::vector<std::string> messages) {
        while (!messages.empty()) {
            std::vector<std::string> answers;
            for (const std::string& text : messages) {
                const Parsed parsed(text);
                flow::Step step = server->receive(parsed.envelope->type, parsed.envelope->payload);
                server_after = step.after;
                for (std::string& answer : step.messages) {
                    answers.push_back(std::move(answer));
                }
            }
            messages.clear();
            for (const std::string& text : answers) {
                const Parsed parsed(text);
                flow::Step step = client->receive(parsed.envelope->type, parsed.envelope->payload, now);
                client_after = step.after;
                for (std::string& reply : step.messages) {
                    messages.push_back(std::move(reply));
                }
            }
        }
    }

    // The server's own step (the operator entered a code, or cancelled): its messages go to the
    // client, and the client's answers back.
    void from_server(flow::Step step) {
        server_after = step.after;
        std::vector<std::string> replies;
        for (const std::string& text : step.messages) {
            const Parsed parsed(text);
            flow::Step answer = client->receive(parsed.envelope->type, parsed.envelope->payload, now);
            client_after = answer.after;
            for (std::string& reply : answer.messages) {
                replies.push_back(std::move(reply));
            }
        }
        to_server(std::move(replies));
    }

    void start(const m::PairingActivation& activation, std::uint32_t index = 1) {
        server->activated(activation, index);
        flow::Step step = client->start(activation, index, now);
        client_after = step.after;
        to_server(std::move(step.messages));
    }
};

std::string digits_of(const flow::Code& code) {
    REQUIRE(std::holds_alternative<std::string>(code));
    return std::get<std::string>(code);
}

}  // namespace

TEST_CASE("pairing flow: the Pairing PSK Flow", "[sendspin][pairing_flow]") {
    Pairing pairing(hs::PskCategory::kPairing, {kPskDescriptor});
    pairing.start({.method = m::PairMethod::kPairingPsk, .format = std::nullopt});
    CHECK(pairing.server_after == flow::After::kPaired);
    CHECK(pairing.client_after == flow::After::kPaired);
    REQUIRE(pairing.events.paired.has_value());
    CHECK(*pairing.events.paired == pairing.server->long_term_psk());
    CHECK(pairing.client->finished());
}

TEST_CASE("pairing flow: a server takes client/pair-init before the Pairing PSK's finalize",
          "[sendspin][pairing_flow]") {
    const m::PairingActivation activation{
        .method = m::PairMethod::kPairingPsk, .format = std::nullopt};
    namespace pm = iclforge::sendspin::pairing_messages;
    const auto feed = [](Pairing& pairing, const std::string& text) {
        const Parsed parsed(text);
        return pairing.server->receive(parsed.envelope->type, parsed.envelope->payload);
    };

    SECTION("pair-init, then the client's finalize, pairs") {
        Pairing pairing(hs::PskCategory::kPairing, {kPskDescriptor});
        pairing.server->activated(activation, 1);
        flow::Step started = pairing.client->start(activation, 1, 0);
        // The client sends both at once, without waiting for the server.
        REQUIRE(started.messages.size() == 2);
        const flow::Step init = feed(pairing, started.messages[0]);
        CHECK(init.after == flow::After::kContinue);
        CHECK(init.messages.empty());
        pairing.to_server({started.messages[1]});
        CHECK(pairing.server_after == flow::After::kPaired);
        CHECK(pairing.events.paired.has_value());
    }
    SECTION("an init for another activation, or one with a commitment, ends the attempt") {
        for (const pm::ClientPairInit& bad :
             {pm::ClientPairInit{.pairing_index = 2, .commit_b = std::nullopt},
              pm::ClientPairInit{.pairing_index = 1, .commit_b = hash_of(3)}}) {
            Pairing pairing(hs::PskCategory::kPairing, {kPskDescriptor});
            pairing.server->activated(activation, 1);
            CHECK(feed(pairing, pm::write_client_pair_init(bad)).after == flow::After::kClose);
        }
    }
}

TEST_CASE("pairing flow: a client sends client/pair-init before the Pairing PSK's finalize",
          "[sendspin][pairing_flow]") {
    const m::PairingActivation activation{
        .method = m::PairMethod::kPairingPsk, .format = std::nullopt};
    SECTION("init for this activation, then finalize") {
        Pairing pairing(hs::PskCategory::kPairing, {kPskDescriptor});
        const flow::Step step = pairing.client->start(activation, 7, 0);
        CHECK(step.after == flow::After::kContinue);
        REQUIRE(step.messages.size() == 2);
        const Parsed init(step.messages[0]);
        CHECK(init.envelope->type == "client/pair-init");
        const auto read = iclforge::sendspin::pairing_messages::read_client_pair_init(init.envelope->payload);
        REQUIRE(read.has_value());
        CHECK(read->pairing_index == 7);
        CHECK_FALSE(read->commit_b.has_value());
        CHECK(Parsed(step.messages[1]).envelope->type == "client/pair-finalize");
    }
    SECTION("both halves pair with the init in the stream") {
        Pairing pairing(hs::PskCategory::kPairing, {kPskDescriptor});
        pairing.start(activation);
        CHECK(pairing.server_after == flow::After::kPaired);
        CHECK(pairing.client_after == flow::After::kPaired);
    }
}

TEST_CASE("pairing flow: pairing_psk needs the pairing PSK to have matched", "[sendspin][pairing_flow]") {
    Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    const flow::Step step = pairing.client->start(
        {.method = m::PairMethod::kPairingPsk, .format = std::nullopt}, 1, 0);
    CHECK(step.after == flow::After::kEnded);
    REQUIRE(step.messages.size() == 1);
    CHECK(step.messages[0] == R"({"type":"pair/abort","payload":{"pairing_index":1,"reason":"method_not_supported"}})");
    // And a code method is refused on the pairing PSK.
    Pairing other(hs::PskCategory::kPairing, {kPskDescriptor, kDynamicDescriptor});
    CHECK(other.client
              ->start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits},
                      1, 0)
              .after == flow::After::kEnded);
}

TEST_CASE("pairing flow: the dynamic code in digits, with a mistyped code and a second round",
          "[sendspin][pairing_flow]") {
    Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits});
    REQUIRE(pairing.events.codes.size() == 1);
    const std::string code = digits_of(pairing.events.codes[0]);
    CHECK(code.size() == 6);
    REQUIRE(pairing.server->wants_code());

    // The operator mistypes: the client's check of server_kc fails and it asks for another
    // round, which emits the same code again.
    std::string wrong = code;
    wrong[0] = wrong[0] == '9' ? '0' : static_cast<char>(wrong[0] + 1);
    pairing.from_server(pairing.server->enter_code(wrong));
    REQUIRE(pairing.server->wants_code());
    REQUIRE(pairing.events.codes.size() == 2);
    CHECK(digits_of(pairing.events.codes[1]) == code);
    // Two rounds have begun, the failed one and the one now emitting the code.
    CHECK(pairing.state.window_rounds == 2);

    pairing.from_server(pairing.server->enter_code(code));
    CHECK(pairing.server_after == flow::After::kPaired);
    CHECK(pairing.client_after == flow::After::kPaired);
    REQUIRE(pairing.events.paired.has_value());
    CHECK(*pairing.events.paired == pairing.server->long_term_psk());
    // A completed pairing closes the window.
    CHECK_FALSE(pairing.state.window_open(pairing.now));
}

TEST_CASE("pairing flow: the dynamic code as a QR token", "[sendspin][pairing_flow]") {
    Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kQrCode});
    REQUIRE(pairing.events.codes.size() == 1);
    REQUIRE(std::holds_alternative<std::array<std::uint8_t, 24>>(pairing.events.codes[0]));
    // Digits are not what this attempt takes.
    CHECK(pairing.server->enter_code(std::string("123456")).messages.empty());
    pairing.from_server(pairing.server->enter_code(pairing.events.codes[0]));
    CHECK(pairing.server_after == flow::After::kPaired);
    CHECK(pairing.client_after == flow::After::kPaired);
}

TEST_CASE("pairing flow: two different handshakes cannot pair, whatever code is typed", "[sendspin][pairing_flow]") {
    // A relay in the middle holds two handshakes with different hashes: the client derives its
    // code from one, and the server's CPace session id comes from the other.
    Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor}, "12345678",
                    hash_of(1), hash_of(2));
    pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits});
    const std::string code = digits_of(pairing.events.codes[0]);
    for (int round = 0; round < 3; ++round) {
        pairing.from_server(pairing.server->enter_code(code));
        CHECK_FALSE(pairing.events.paired.has_value());
    }
    // Three failed rounds, and a fourth emitting the code.
    CHECK(pairing.state.window_rounds == 4);
}

TEST_CASE("pairing flow: a dynamic code waits for a window", "[sendspin][pairing_flow]") {
    Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    pairing.state.close_window();
    pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits});
    CHECK(pairing.events.held_back == 1);
    CHECK(pairing.client->held_back());
    CHECK(pairing.events.codes.empty());
    // The server hears what opens it.
    CHECK(pairing.server->held_back());
    CHECK(pairing.server->pending() == std::optional<std::string>("Press the button on the back."));

    pairing.state.open_window(pairing.now);
    pairing.to_server(pairing.client->resume(pairing.now).messages);
    REQUIRE(pairing.events.codes.size() == 1);
    CHECK_FALSE(pairing.server->held_back());
    pairing.from_server(pairing.server->enter_code(pairing.events.codes[0]));
    CHECK(pairing.client_after == flow::After::kPaired);

    // A window that has run out admits nothing more, whatever it had counted.
    Pairing late(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    late.now = flow::ClientPairingState::kWindowLifetime;
    late.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits});
    CHECK(late.client->held_back());
}

TEST_CASE("pairing flow: outputs are held while a window is open or its attempt runs",
          "[sendspin][pairing_flow]") {
    constexpr std::int64_t lifetime = flow::ClientPairingState::kWindowLifetime;
    flow::OutputHold hold;
    CHECK_FALSE(hold.held(0));
    {
        Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
        pairing.state.close_window();
        pairing.state.hold = &hold;
        pairing.state.open_window(1'000);
        CHECK(hold.held(1'000));
        CHECK(hold.held(lifetime + 999));
        CHECK_FALSE(hold.held(lifetime + 1'000));

        // An attempt the window admitted holds them past its end, until it ends itself.
        pairing.now = lifetime;
        pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits});
        REQUIRE(pairing.server->wants_code());
        CHECK(hold.held(2 * lifetime));
        pairing.to_server(pairing.client->tick(pairing.now + flow::ClientPairing::kAttemptTimeout).messages);
        CHECK(pairing.client->finished());
        CHECK_FALSE(hold.held(2 * lifetime));

        // The operator cancelling an attempt closes the window as well.
        pairing.state.open_window(pairing.now);
        pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits}, 2);
        CHECK(pairing.client->cancel().after == flow::After::kEnded);
        CHECK_FALSE(hold.held(pairing.now));

        // And one that goes with its connection holds them no longer.
        pairing.state.open_window(pairing.now);
        pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits}, 3);
        pairing.client.reset();
        CHECK_FALSE(hold.held(pairing.now + lifetime));
    }
}

TEST_CASE("pairing flow: the static code behind its window", "[sendspin][pairing_flow]") {
    Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kStaticDescriptor}, "20260915");
    pairing.now = 1'000'000;
    pairing.state.close_window();
    pairing.start({.method = m::PairMethod::kStaticCode, .format = std::nullopt});
    // No window yet: the client holds the attempt back and says so.
    CHECK(pairing.events.held_back == 1);
    CHECK(pairing.client->held_back());
    CHECK_FALSE(pairing.server->wants_code());
    CHECK(pairing.client->resume(pairing.now).messages.empty());

    pairing.state.open_window(pairing.now);
    flow::Step opened = pairing.client->resume(pairing.now);
    pairing.to_server(std::move(opened.messages));
    REQUIRE(pairing.server->wants_code());
    CHECK(pairing.state.admits(pairing.now, 1));

    pairing.from_server(pairing.server->enter_code(std::string("20260915")));
    CHECK(pairing.server_after == flow::After::kPaired);
    CHECK(pairing.client_after == flow::After::kPaired);
    CHECK(*pairing.events.paired == pairing.server->long_term_psk());
    // A completed pairing closes the window.
    CHECK_FALSE(pairing.state.window_open(pairing.now));
}

TEST_CASE("pairing flow: five static attempts exhaust the window", "[sendspin][pairing_flow]") {
    flow::ClientPairingState shared;
    shared.open_window(0);
    for (int attempt = 0; attempt < 5; ++attempt) {
        Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kStaticDescriptor}, "20260915");
        pairing.state = shared;
        pairing.start({.method = m::PairMethod::kStaticCode, .format = std::nullopt},
                      static_cast<std::uint32_t>(attempt + 1));
        REQUIRE(pairing.server->wants_code());
        pairing.from_server(pairing.server->enter_code(std::string("00000000")));
        CHECK(pairing.client_after == flow::After::kEnded);
        CHECK(pairing.client->aborted() == iclforge::sendspin::pairing_messages::AbortReason::kCodeMismatch);
        shared = pairing.state;
    }
    CHECK(shared.window_attempts == 5);
    CHECK(shared.window_open(1'000));
    CHECK_FALSE(shared.admits(1'000, 1));
}

TEST_CASE("pairing flow: a window admits attempts only on the connection of its first", "[sendspin][pairing_flow]") {
    flow::ClientPairingState shared;
    shared.open_window(0);
    const m::PairingActivation activation{
        .method = m::PairMethod::kStaticCode, .format = std::nullopt};

    Pairing first(hs::PskCategory::kSentinel, {kPskDescriptor, kStaticDescriptor}, "20260915",
                  hash_of(1), hash_of(1), 7);
    first.state = shared;
    first.start(activation);
    REQUIRE(first.server->wants_code());
    // The attempt times out, which leaves the window open, bound to connection 7.
    CHECK(first.client->tick(flow::ClientPairing::kAttemptTimeout).after == flow::After::kEnded);
    CHECK(first.state.admits(1'000, 7));
    CHECK_FALSE(first.state.admits(1'000, 8));

    Pairing second(hs::PskCategory::kSentinel, {kPskDescriptor, kStaticDescriptor}, "20260915",
                   hash_of(2), hash_of(2), 8);
    second.state = first.state;
    second.start(activation);
    CHECK(second.client->held_back());
    CHECK_FALSE(second.server->wants_code());

    // Connection 7 drops, which frees the window for connection 8; what it had counted stays.
    second.state.window_attempts = 4;
    second.state.dropped(7);
    second.to_server(second.client->resume(1'000).messages);
    CHECK(second.state.window_attempts == 4);
    CHECK(second.server->wants_code());
    CHECK(second.state.window_connection == std::optional<std::uint64_t>(8));
}

TEST_CASE("pairing flow: the round limit exhausts the window, and a new one admits attempts", "[sendspin][pairing_flow]") {
    Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    pairing.state.window_rounds = flow::ClientPairingState::kRoundLimit - 1;
    pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits});
    std::string wrong = digits_of(pairing.events.codes[0]);
    wrong[0] = wrong[0] == '1' ? '2' : '1';
    pairing.from_server(pairing.server->enter_code(wrong));
    CHECK(pairing.client_after == flow::After::kEnded);
    CHECK(pairing.state.exhausted());

    // The next attempt waits for the operator.
    Pairing next(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    next.state = pairing.state;
    next.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits}, 2);
    CHECK(next.events.held_back == 1);
    CHECK(next.events.codes.empty());
    next.state.open_window(0);
    flow::Step resumed = next.client->resume(0);
    next.to_server(std::move(resumed.messages));
    REQUIRE(next.events.codes.size() == 1);
    next.from_server(next.server->enter_code(next.events.codes[0]));
    CHECK(next.client_after == flow::After::kPaired);
}

TEST_CASE("pairing flow: the attempt timeout, cancels, and a leftover pairing_index", "[sendspin][pairing_flow]") {
    Pairing pairing(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    pairing.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits}, 3);
    CHECK(pairing.client->tick(flow::ClientPairing::kAttemptTimeout - 1).messages.empty());
    const flow::Step timeout = pairing.client->tick(flow::ClientPairing::kAttemptTimeout);
    CHECK(timeout.after == flow::After::kEnded);
    REQUIRE(timeout.messages.size() == 1);
    CHECK(timeout.messages[0] == R"({"type":"pair/abort","payload":{"pairing_index":3,"reason":"attempt_timeout"}})");

    Pairing cancelled(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    cancelled.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits});
    cancelled.from_server(cancelled.server->cancel());
    CHECK(cancelled.client_after == flow::After::kEnded);
    CHECK(cancelled.client->finished());
    CHECK(cancelled.client->aborted() == iclforge::sendspin::pairing_messages::AbortReason::kUserCancelled);

    // Cancelled on the device instead, while the code is emitted: the round still counts.
    Pairing on_device(hs::PskCategory::kSentinel, {kPskDescriptor, kDynamicDescriptor});
    on_device.start({.method = m::PairMethod::kDynamicCode, .format = m::CodeFormat::kDigits});
    on_device.to_server(on_device.client->cancel().messages);
    CHECK(on_device.server->aborted() == iclforge::sendspin::pairing_messages::AbortReason::kUserCancelled);
    CHECK(on_device.server_after == flow::After::kEnded);
    CHECK(on_device.state.window_rounds == 1);

    // A client/pair-init from an earlier activation is ignored; one from a later is an error.
    flow::ServerPairing server({.suite = iclforge::sendspin::noise::Suite::kChaChaPolySha256,
                                .handshake_hash = hash_of(1),
                                .matched = hs::PskCategory::kSentinel});
    server.activated({.method = m::PairMethod::kStaticCode, .format = std::nullopt}, 2);
    const Parsed old(R"({"type":"client/pair-init","payload":{"pairing_index":1}})");
    CHECK(server.receive(old.envelope->type, old.envelope->payload).after == flow::After::kContinue);
    CHECK_FALSE(server.wants_code());
    const Parsed ahead(R"({"type":"client/pair-init","payload":{"pairing_index":3}})");
    CHECK(server.receive(ahead.envelope->type, ahead.envelope->payload).after == flow::After::kClose);
}
