// When a board decides that its WiFi link is dead although the driver has not said
// so, tested on the host: after the full quiet time and not before, never against a
// gateway that does not answer, and with a restart of the station, and then of the
// board, only after the step before it did not help.

#include <catch2/catch_test_macros.hpp>

#include "iclforge/link_watch.hpp"

using iclforge::LinkWatch;
using Action = iclforge::LinkWatch::Action;

namespace {

constexpr LinkWatch::Heard kSilence{};
constexpr LinkWatch::Heard kBroadcast{.any = true};
constexpr LinkWatch::Heard kFrame{.any = true, .board = true};
constexpr LinkWatch::Heard kAnswer{.any = true, .board = true, .gateway = true};

// Ticks through a silence up to the last one that only probes.
void stay_quiet(LinkWatch& watch) {
    for (unsigned i = 1; i < LinkWatch::kQuietTicks; ++i) {
        REQUIRE(watch.tick(kSilence) == Action::kProbe);
    }
}

LinkWatch proven() {
    LinkWatch watch;
    watch.joined();
    REQUIRE(watch.tick(kAnswer) == Action::kNone);
    return watch;
}

}  // namespace

TEST_CASE("link watch: does nothing without a network", "[io][link_watch]") {
    LinkWatch watch;
    for (unsigned i = 0; i < 100; ++i) {
        REQUIRE(watch.tick(kSilence) == Action::kNone);
    }
}

TEST_CASE("link watch: a silent link is joined again after the quiet time", "[io][link_watch]") {
    LinkWatch watch = proven();
    stay_quiet(watch);
    CHECK(watch.tick(kSilence) == Action::kReconnect);
}

TEST_CASE("link watch: any frame to the board starts the quiet time again", "[io][link_watch]") {
    LinkWatch watch = proven();
    stay_quiet(watch);
    CHECK(watch.tick(kFrame) == Action::kNone);
    stay_quiet(watch);
    CHECK(watch.tick(kAnswer) == Action::kNone);
    stay_quiet(watch);
    CHECK(watch.tick(kSilence) == Action::kReconnect);
}

TEST_CASE("link watch: a gateway that never answered does not condemn a link that carries frames",
          "[io][link_watch]") {
    LinkWatch watch;
    watch.joined();
    CHECK(watch.tick(kFrame) == Action::kProbe);
    for (unsigned i = 0; i < 10; ++i) {
        for (unsigned k = 1; k < LinkWatch::kUnprovenTicks; ++k) {
            REQUIRE(watch.tick(kSilence) == Action::kProbe);
        }
        REQUIRE(watch.tick(kBroadcast) == Action::kProbe);
    }
    // One answer, and from then on its silence counts, whatever is broadcast.
    CHECK(watch.tick(kAnswer) == Action::kNone);
    for (unsigned i = 1; i < LinkWatch::kQuietTicks; ++i) {
        REQUIRE(watch.tick(kBroadcast) == Action::kProbe);
    }
    CHECK(watch.tick(kBroadcast) == Action::kReconnect);
}

TEST_CASE("link watch: a link that dies before the gateway's first answer is found, later",
          "[io][link_watch]") {
    LinkWatch watch;
    watch.joined();
    for (const Action step : {Action::kReconnect, Action::kRestart, Action::kReboot}) {
        for (unsigned i = 1; i < LinkWatch::kUnprovenTicks; ++i) {
            REQUIRE(watch.tick(kSilence) == Action::kProbe);
        }
        CHECK(watch.tick(kSilence) == step);
    }
}

TEST_CASE("link watch: a network that is only quiet costs a reconnect and never a restart",
          "[io][link_watch]") {
    LinkWatch watch;
    for (unsigned round = 0; round < 5; ++round) {
        watch.joined();
        for (unsigned i = 1; i < LinkWatch::kUnprovenTicks; ++i) {
            REQUIRE(watch.tick(kSilence) == Action::kProbe);
        }
        CHECK(watch.tick(kSilence) == Action::kReconnect);
        watch.dropped();
        CHECK(watch.tick(kSilence) == Action::kNone);
    }
}

TEST_CASE("link watch: restarts the station when the driver ignored the reconnect", "[io][link_watch]") {
    LinkWatch watch = proven();
    stay_quiet(watch);
    REQUIRE(watch.tick(kSilence) == Action::kReconnect);
    stay_quiet(watch);
    CHECK(watch.tick(kSilence) == Action::kRestart);
    stay_quiet(watch);
    CHECK(watch.tick(kSilence) == Action::kReboot);
}

TEST_CASE("link watch: restarts the station and then the board, once, when no address comes",
          "[io][link_watch]") {
    LinkWatch watch = proven();
    stay_quiet(watch);
    REQUIRE(watch.tick(kSilence) == Action::kReconnect);
    for (const Action step : {Action::kRestart, Action::kReboot}) {
        watch.dropped();
        for (unsigned i = 1; i < LinkWatch::kAwayTicks; ++i) {
            REQUIRE(watch.tick(kSilence) == Action::kNone);
        }
        CHECK(watch.tick(kSilence) == step);
    }
    for (unsigned i = 0; i < 100; ++i) {
        REQUIRE(watch.tick(kSilence) == Action::kNone);
    }
}

TEST_CASE("link watch: a reconnect that works leaves nothing owed", "[io][link_watch]") {
    LinkWatch watch = proven();
    stay_quiet(watch);
    REQUIRE(watch.tick(kSilence) == Action::kReconnect);
    watch.dropped();
    watch.joined();
    CHECK(watch.tick(kAnswer) == Action::kNone);
    stay_quiet(watch);
    CHECK(watch.tick(kSilence) == Action::kReconnect);
}

TEST_CASE("link watch: leaves a loss the driver reported to the station's retries", "[io][link_watch]") {
    LinkWatch watch = proven();
    watch.dropped();
    for (unsigned i = 0; i < 100; ++i) {
        REQUIRE(watch.tick(kSilence) == Action::kNone);
    }
}

TEST_CASE("link watch: a stopped station is left alone", "[io][link_watch]") {
    LinkWatch watch = proven();
    stay_quiet(watch);
    REQUIRE(watch.tick(kSilence) == Action::kReconnect);
    watch.stopped();
    for (unsigned i = 0; i < 100; ++i) {
        REQUIRE(watch.tick(kSilence) == Action::kNone);
    }
}
