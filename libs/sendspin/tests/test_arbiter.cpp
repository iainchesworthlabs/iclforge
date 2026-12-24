#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <vector>

#include "iclforge/sendspin/arbiter.hpp"
#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/messages.hpp"

// Admission between servers, as connection.md's Multiple servers (server-initiated) sets it:
// the ranking, its three exceptions, and what a later activation or a closed connection
// changes.

namespace {

using iclforge::sendspin::Arbiter;
using iclforge::sendspin::crypto::Key32;
using Rank = Arbiter::Rank;
namespace m = iclforge::sendspin::messages;

const std::vector<m::Activity> kNothing;
const std::vector<m::Activity> kPair{m::Activity::kPairing};
const std::vector<m::Activity> kPlay{m::Activity::kPlayback};
const std::vector<m::Activity> kBoth{m::Activity::kPlayback, m::Activity::kPairing};

Key32 server(std::uint8_t id) {
    Key32 key{};
    key.fill(id);
    return key;
}

bool admitted(const Arbiter::Verdict& verdict) {
    return verdict.admit && verdict.displaced.empty();
}

bool displaces(const Arbiter::Verdict& verdict, Arbiter::Id id) {
    return verdict.admit && verdict.displaced == std::vector<Arbiter::Id>{id};
}

bool rejected(const Arbiter::Verdict& verdict) {
    return !verdict.admit && verdict.displaced.empty();
}

}  // namespace

TEST_CASE("arbiter: the rank of an activity set", "[sendspin][arbiter]") {
    using Set = std::vector<m::Activity>;
    CHECK(Arbiter::rank_of(Set{}) == Rank::kNone);
    CHECK(Arbiter::rank_of(Set{m::Activity::kPairing}) == Rank::kPairing);
    CHECK(Arbiter::rank_of(Set{m::Activity::kPlayback}) == Rank::kPlayback);
    CHECK(Arbiter::rank_of(Set{m::Activity::kPairing, m::Activity::kPlayback}) == Rank::kPlayback);
}

TEST_CASE("arbiter: equal or higher displaces the holder, lower is rejected", "[sendspin][arbiter]") {
    Arbiter arbiter;
    CHECK(admitted(arbiter.activation(1, server(1), kPair, true)));
    CHECK(arbiter.admitted() == std::optional<Arbiter::Id>(1));
    CHECK(rejected(arbiter.activation(2, server(2), kNothing, true)));
    CHECK(displaces(arbiter.activation(3, server(3), kPair, true), 1));
    // Playing and pairing are different activities, so the one goes beside the other.
    CHECK(admitted(arbiter.activation(4, server(4), kPlay, true)));
    CHECK(displaces(arbiter.activation(5, server(5), kPlay, true), 4));
    CHECK(rejected(arbiter.activation(6, server(6), kNothing, true)));
    CHECK(arbiter.admitted() == std::optional<Arbiter::Id>(5));
    // The last server to hold the admitted connection with playback.
    CHECK(arbiter.last_playback() == std::optional<Key32>(server(5)));
    // A rejected or displaced connection is no longer held, whatever it declares next.
    CHECK(rejected(arbiter.activation(4, server(4), kPlay, false)));
}

TEST_CASE("arbiter: a pairing attempt in progress is not displaced", "[sendspin][arbiter]") {
    Arbiter arbiter;
    CHECK(admitted(arbiter.activation(1, server(1), kPair, true)));
    arbiter.attempt(1, true);
    CHECK(rejected(arbiter.activation(2, server(2), kBoth, true)));
    CHECK(rejected(arbiter.activation(3, server(3), kPair, true)));
    // Once it ends, it is displaced like any holder.
    arbiter.attempt(1, false);
    CHECK(displaces(arbiter.activation(4, server(4), kBoth, true), 1));
}

TEST_CASE("arbiter: with nothing declared on either, the last-playback server wins", "[sendspin][arbiter]") {
    Arbiter arbiter(server(9));
    CHECK(admitted(arbiter.activation(1, server(1), kNothing, true)));
    // Another server with nothing declared: the holder stays.
    CHECK(rejected(arbiter.activation(2, server(2), kNothing, true)));
    // The last-playback server takes the client from one that is not.
    CHECK(displaces(arbiter.activation(3, server(9), kNothing, true), 1));
    // A server that is not keeps no holder from it, and it stays.
    CHECK(rejected(arbiter.activation(4, server(2), kNothing, true)));
}

TEST_CASE("arbiter: a forgotten last-playback server no longer wins with nothing declared", "[sendspin][arbiter]") {
    Arbiter arbiter(server(9));
    // Forgetting another server leaves the last-playback server as it was.
    arbiter.forget(server(2));
    CHECK(arbiter.last_playback() == std::optional<Key32>(server(9)));
    arbiter.forget(server(9));
    CHECK_FALSE(arbiter.last_playback().has_value());
    CHECK(admitted(arbiter.activation(1, server(1), kNothing, true)));
    // Coming back, it is one more server with nothing declared: the holder stays.
    CHECK(rejected(arbiter.activation(2, server(9), kNothing, true)));
    // Playing again makes it the last-playback server again.
    CHECK(displaces(arbiter.activation(3, server(9), kPlay, true), 1));
    CHECK(arbiter.last_playback() == std::optional<Key32>(server(9)));
}

TEST_CASE("arbiter: one pairing connection beside the playback holder", "[sendspin][arbiter]") {
    Arbiter arbiter;
    CHECK(admitted(arbiter.activation(1, server(1), kPlay, true)));
    CHECK(admitted(arbiter.activation(2, server(2), kPair, true)));
    CHECK(arbiter.beside() == std::optional<Arbiter::Id>(2));
    // Pairing again keeps it beside.
    CHECK(admitted(arbiter.activation(2, server(2), kPair, false)));

    SECTION("a second pairing connection conflicts with the first alone, and displaces it") {
        CHECK(displaces(arbiter.activation(3, server(3), kPair, true), 2));
        CHECK(arbiter.admitted() == std::optional<Arbiter::Id>(1));
        CHECK(arbiter.beside() == std::optional<Arbiter::Id>(3));
    }
    SECTION("one that plays and pairs conflicts with both, and displaces both") {
        const Arbiter::Verdict verdict = arbiter.activation(3, server(3), kBoth, true);
        CHECK(verdict.admit);
        CHECK(verdict.displaced == std::vector<Arbiter::Id>{1, 2});
        CHECK_FALSE(arbiter.beside().has_value());
    }
    SECTION("dropping pairing for nothing conflicts with no one, and it stays") {
        CHECK(admitted(arbiter.activation(2, server(2), kNothing, false)));
        CHECK(arbiter.admitted() == std::optional<Arbiter::Id>(1));
    }
    SECTION("dropping pairing for playback, it displaces the holder") {
        CHECK(displaces(arbiter.activation(2, server(2), kPlay, false), 1));
        CHECK(arbiter.admitted() == std::optional<Arbiter::Id>(2));
        CHECK(arbiter.last_playback() == std::optional<Key32>(server(2)));
    }
    SECTION("the holder closes, and the client holds the pairing connection") {
        arbiter.ended(1);
        CHECK(arbiter.admitted() == std::optional<Arbiter::Id>(2));
        CHECK_FALSE(arbiter.beside().has_value());
    }
    SECTION("an incoming playback connection displaces the playing one, and the pairing goes on") {
        arbiter.attempt(2, true);
        CHECK(displaces(arbiter.activation(4, server(4), kPlay, true), 1));
        CHECK(arbiter.admitted() == std::optional<Arbiter::Id>(4));
        CHECK(arbiter.beside() == std::optional<Arbiter::Id>(2));
    }
    SECTION("a server's own new connection replaces its old one, whatever that one is doing") {
        arbiter.attempt(2, true);
        CHECK(displaces(arbiter.activation(4, server(2), kPair, true), 2));
        CHECK(arbiter.beside() == std::optional<Arbiter::Id>(4));
    }
    SECTION("one connection may play and pair") {
        CHECK(displaces(arbiter.activation(1, server(1), kBoth, false), 2));
        CHECK_FALSE(arbiter.beside().has_value());
        CHECK(rejected(arbiter.activation(5, server(5), kPair, true)));
    }
}

TEST_CASE("arbiter: a new connection from the same server takes the place of its old one", "[sendspin][arbiter]") {
    Arbiter arbiter;
    CHECK(admitted(arbiter.activation(1, server(1), kPlay, true)));
    CHECK(displaces(arbiter.activation(2, server(1), kNothing, true), 1));
    CHECK(arbiter.admitted() == std::optional<Arbiter::Id>(2));
}

TEST_CASE("arbiter: a held connection's later activation is compared only where it conflicts",
          "[sendspin][arbiter]") {
    Arbiter arbiter;
    CHECK(admitted(arbiter.activation(1, server(1), kNothing, true)));
    CHECK_FALSE(arbiter.last_playback().has_value());
    CHECK(admitted(arbiter.activation(1, server(1), kPlay, false)));
    CHECK(arbiter.last_playback() == std::optional<Key32>(server(1)));
    // Now a playback holder, it has pairing beside it.
    CHECK(admitted(arbiter.activation(2, server(2), kPair, true)));
    CHECK(arbiter.beside() == std::optional<Arbiter::Id>(2));
    // Dropping to nothing keeps the last-playback server as it was.
    CHECK(admitted(arbiter.activation(1, server(1), kNothing, false)));
    CHECK(arbiter.last_playback() == std::optional<Key32>(server(1)));
}
