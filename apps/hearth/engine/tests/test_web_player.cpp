#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>

#include "iclforge/sendspin/noise.hpp"
#include "network_sinks.hpp"
#include "pairing_store.hpp"
#include "settings_model.hpp"

// Last: it brings in the platform's socket headers and their macros.
#include <httplib.h>

// The player page (apps/hearth/web) as NetworkSinks serves it, over loopback. That the page plays
// is apps/hearth/web/tests' to say, in a browser.

namespace ss = iclforge::sendspin;
using iclforge::hearth::MemorySettingsStore;
using iclforge::hearth::NetworkSinks;
using iclforge::hearth::PairingStore;

namespace {

std::string today() {
    return "2026-12-28";
}

}  // namespace

TEST_CASE("web player: the player page is served only while browsers may play",
          "[hearth][network-sinks]") {
    MemorySettingsStore settings;
    PairingStore store{settings, today};
    const auto identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    NetworkSinks sinks(*identity, "Test Hearth", store,
                       {.browse = false, .listen_address = "127.0.0.1"});
    CHECK_FALSE(sinks.status().browser_port.has_value());
    REQUIRE(sinks.let_browsers_play(0));
    const std::uint16_t port = sinks.status().browser_port.value();

    httplib::Client http("127.0.0.1", port);
    const auto index = http.Get("/");
    REQUIRE(index);
    CHECK(index->status == 200);
    // Every file that the page asks for is there.
    for (const std::string file : {"player.css", "player.js"}) {
        INFO(file);
        CHECK(index->body.find('"' + file + '"') != std::string::npos);
        const auto answer = http.Get("/" + file);
        REQUIRE(answer);
        CHECK(answer->status == 200);
    }
    const auto script = http.Get("/player.js");
    REQUIRE(script);
    for (const std::string file : {"languages.js", "sendspin.js", "speakers.js"}) {
        INFO(file);
        CHECK(script->body.find("\"./" + file + '"') != std::string::npos);
        const auto answer = http.Get("/" + file);
        REQUIRE(answer);
        CHECK(answer->status == 200);
    }
    const auto player = http.Get("/sendspin.js");
    REQUIRE(player);
    CHECK(player->body.size() > 100000);

    // The port is another program's now.
    NetworkSinks second(*identity, "Second", store,
                        {.browse = false, .listen_address = "127.0.0.1"});
    CHECK_FALSE(second.let_browsers_play(port));
    CHECK_FALSE(second.status().browser_port.has_value());

    CHECK(sinks.let_browsers_play(std::nullopt));
    CHECK_FALSE(sinks.status().browser_port.has_value());
    CHECK_FALSE(http.Get("/"));
    CHECK(second.let_browsers_play(port));
}
