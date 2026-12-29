#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/audio/passthrough.hpp"
#include "iclforge/render/layout.hpp"
#include "iclforge/sendspin/base64url.hpp"
#include "iclforge/sendspin/discovery.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "network_sinks.hpp"
#include "settings_model.hpp"

// More of NetworkSinks' bookkeeping (apps/hearth/engine/src/network_sinks.cpp), driven the way
// test_network_sinks.cpp drives it - hand-built discovery::Service and ClientView facts through
// the listener overrides, a real ServerHost with browse off behind them, and a refused loopback
// port for every dial: how a row reads a standard player, a test sink and a paired sink, what
// happens to a row when its mDNS record expires, a pairing asked for before hello, the pairing
// outcomes the page shows as an error, and the per-sink commands reaching a host that has no such
// connection.

namespace ss = iclforge::sendspin;
using iclforge::hearth::MemorySettingsStore;
using iclforge::hearth::NetworkSinks;
using iclforge::hearth::PairingStore;
using iclforge::hearth::PairState;
using iclforge::hearth::SinkKind;

namespace {

// Each on its own refused low port, so that no two rows share a URL.
ss::discovery::Service service_named(std::string instance, std::uint16_t port = 1) {
    return ss::discovery::Service{.instance = std::move(instance),
                                  .host = "127.0.0.1",
                                  .addresses = {"127.0.0.1"},
                                  .port = port,
                                  .txt = {{.key = "path", .value = "/sendspin"}}};
}

std::string today() {
    return "2026-09-24";
}

// As a Hearth sink says hello: pairable by its pairing PSK or a dynamic code.
ss::ClientView connected(const ss::discovery::Service& service, std::string client_id) {
    ss::ClientView client;
    client.client_id = std::move(client_id);
    client.url = *service.url();
    client.psk = ss::handshake::PskCategory::kSentinel;
    client.hello = true;
    client.pair_methods = {ss::messages::PairMethod::kPairingPsk, ss::messages::PairMethod::kDynamicCode};
    return client;
}

struct Rig {
    MemorySettingsStore settings;
    PairingStore store{settings, today};
    std::optional<NetworkSinks> sinks;

    Rig() {
        const auto identity = ss::noise::KeyPair::generate();
        REQUIRE(identity.has_value());
        // No mDNS browsing: see test_network_sinks.cpp's own header comment.
        sinks.emplace(*identity, "Test Hearth", store, iclforge::hearth::NetworkSinksOptions{.browse = false});
        REQUIRE(sinks->started());
    }
};

}  // namespace

TEST_CASE("network sinks rows: a standard player lists its codecs and its player lead time",
          "[hearth][network-sinks]") {
    Rig rig;
    const auto service = service_named("living-room");
    rig.sinks->on_found(service);
    auto client = connected(service, "client-std");
    client.name = "Living room";
    ss::messages::PlayerSupport support;
    support.supported_formats = {
        {.codec = ss::messages::Codec::kFlac, .channels = 2, .sample_rate = 48000, .bit_depth = 16},
        {.codec = ss::messages::Codec::kFlac, .channels = 2, .sample_rate = 44100, .bit_depth = 16},
        {.codec = ss::messages::Codec::kOpus,
         .channels = 2,
         .sample_rate = 48000,
         .bit_depth = 16}};
    client.player_support = support;
    ss::messages::PlayerState state;
    state.required_lead_time_ms = 750;
    client.player_state = state;
    client.available = true;
    rig.sinks->on_client(client);

    const auto status = rig.sinks->status();
    REQUIRE(status.sinks.size() == 1);
    const auto& row = status.sinks.front();
    CHECK(row.name == "Living room");
    CHECK(row.kind == SinkKind::kStandardPlayer);
    CHECK(row.codecs == std::vector<std::string>{"flac", "opus"});
    CHECK(row.required_lead_time_ms == 750U);
    CHECK(row.clock_converged);
    CHECK(row.path == "/sendspin");
}

TEST_CASE("network sinks rows: a Hearth sink's own lead time wins over its player's, and a test sink is named as one",
          "[hearth][network-sinks]") {
    Rig rig;
    const auto service = service_named("bench");
    rig.sinks->on_found(service);
    auto client = connected(service, "client-bench");
    client.name = "Hearth TestSink bench";
    ss::player::Support support;
    support.data_types = {ss::player::DataType::kEac3};
    support.outputs = {.count = 12, .bit_depth = 24, .bit_depths = {24}};
    client.iclforge_support = support;
    ss::player::State iclforge_state;
    iclforge_state.required_lead_time_ms = 300;
    client.iclforge_state = iclforge_state;
    ss::messages::PlayerState player_state;
    player_state.required_lead_time_ms = 900;
    client.player_state = player_state;
    client.player_support = ss::messages::PlayerSupport{};
    rig.sinks->on_client(client);

    const auto row = rig.sinks->status().sinks.front();
    CHECK(row.kind == SinkKind::kTestSink);  // named "testsink", whatever else it offers
    CHECK(row.data_types == std::vector<std::string>{"eac3"});
    CHECK(row.output_slots == 12U);
    CHECK(row.output_bit_depth == 24U);
    CHECK(row.required_lead_time_ms == 300U);
}

TEST_CASE("network sinks rows: what a device says about itself is never markup",
          "[hearth][network-sinks]") {
    Rig rig;
    auto service = service_named("bench");
    service.txt.push_back({.key = "name", .value = "<img src=a>"});
    rig.sinks->on_found(service);
    CHECK(rig.sinks->status().sinks.front().name == "\u2039img src=a>");

    auto client = connected(service, "client-markup");
    client.name = "<b>Kitchen</b>";
    client.device_info.product_name = "<i>board";
    client.device_info.software_version = "<u>1";
    client.pairing_message = "<a>code";
    rig.sinks->on_client(client);
    const auto row = rig.sinks->status().sinks.front();
    CHECK(row.name == "\u2039b>Kitchen\u2039/b>");
    CHECK(row.hardware == "\u2039i>board");
    CHECK(row.firmware == "\u2039u>1");
    CHECK(row.pairing_message == "\u2039a>code");
}

TEST_CASE("network sinks rows: a paired sink shows the day it paired on", "[hearth][network-sinks]") {
    Rig rig;
    ss::crypto::Key32 key{};
    key[0] = 0x42;
    ss::crypto::Key32 psk{};
    psk[5] = 0x17;
    REQUIRE(rig.store.store_record(key, psk));
    ss::crypto::Key32 other{};
    other[0] = 0x43;
    REQUIRE(rig.store.store_record(other, psk));

    const auto service = service_named("den");
    rig.sinks->on_found(service);
    auto client = connected(service, "client-den");
    client.client_key = other;
    client.psk = ss::handshake::PskCategory::kLongTerm;
    rig.sinks->on_client(client);

    const auto row = rig.sinks->status().sinks.front();
    CHECK(row.pair_state == PairState::kPaired);
    CHECK(row.paired_on == "2026-09-24");
}

TEST_CASE("network sinks rows: an expired mDNS record drops a row only while nothing is connected",
          "[hearth][network-sinks]") {
    Rig rig;
    const auto quiet = service_named("quiet");
    const auto busy = service_named("busy", 2);
    rig.sinks->on_found(quiet);
    rig.sinks->on_found(busy);
    rig.sinks->on_client(connected(busy, "client-busy"));
    const auto before = rig.sinks->status().generation;

    rig.sinks->on_lost("quiet");
    rig.sinks->on_lost("busy");
    rig.sinks->on_lost("never-found");
    const auto status = rig.sinks->status();
    REQUIRE(status.sinks.size() == 1);
    CHECK(status.sinks.front().id == "busy");
    CHECK(status.generation > before);

    // The connection going is what removes the busy row; an unknown client id changes nothing.
    rig.sinks->on_client_gone("client-nobody");
    CHECK(rig.sinks->status().sinks.size() == 1);
    rig.sinks->on_client_gone("client-busy");
    CHECK(rig.sinks->status().sinks.empty());
}

TEST_CASE("network sinks rows: a sink renamed while it is connected keeps its row and its groups",
          "[hearth][network-sinks]") {
    Rig rig;
    const auto before = service_named("Kitchen");
    rig.sinks->on_found(before);
    ss::ClientView client = connected(before, "client-k");
    client.name = "Kitchen";
    rig.sinks->on_client(client);
    CHECK_FALSE(rig.sinks->status().sinks.front().can_rename);
    CHECK_FALSE(rig.sinks->rename_sink("Kitchen", "Larder"));
    client.takes_name = true;
    rig.sinks->on_client(client);
    CHECK(rig.sinks->status().sinks.front().can_rename);
    CHECK(iclforge::hearth::to_detail(rig.sinks->status().sinks.front()).can_rename);
    CHECK_FALSE(rig.sinks->rename_sink("Kitchen", ""));
    const std::string group = rig.sinks->create_group("Downstairs");
    rig.sinks->add_group_member(group, "Kitchen");

    // The board withdraws its service and advertises it again under the new name.
    client.name = "Larder";
    rig.sinks->on_client(client);
    rig.sinks->on_lost("Kitchen");
    rig.sinks->on_found(service_named("Larder"));
    auto status = rig.sinks->status();
    REQUIRE(status.sinks.size() == 1);
    CHECK(status.sinks.front().id == "Kitchen");
    CHECK(status.sinks.front().name == "Larder");
    REQUIRE(status.groups.front().members.size() == 1);
    CHECK(status.groups.front().members.front().sink_id == "Kitchen");

    // It is listed under the new name now: what the old one does is nothing to it.
    rig.sinks->on_lost("Kitchen");
    rig.sinks->on_client_gone("client-k");
    CHECK(rig.sinks->status().sinks.size() == 1);
    // Another sink may take the name it gave up, and has a row of its own.
    rig.sinks->on_found(service_named("Kitchen", 2));
    CHECK(rig.sinks->status().sinks.size() == 2);
    rig.sinks->on_lost("Kitchen");
    status = rig.sinks->status();
    REQUIRE(status.sinks.size() == 1);
    CHECK(status.sinks.front().name == "Larder");
    rig.sinks->on_lost("Larder");
    CHECK(rig.sinks->status().sinks.empty());
}

// The Settings page's "Look for Sendspin players on this network", with a browser that counts.
TEST_CASE("network sinks rows: players are looked for only while the setting is on",
          "[hearth][network-sinks]") {
    class CountedBrowser final : public ss::discovery::Browser {
       public:
        explicit CountedBrowser(int& live) : live_(&live) { ++*live_; }
        ~CountedBrowser() override { --*live_; }
        CountedBrowser(const CountedBrowser&) = delete;
        CountedBrowser& operator=(const CountedBrowser&) = delete;
        CountedBrowser(CountedBrowser&&) = delete;
        CountedBrowser& operator=(CountedBrowser&&) = delete;
        void refresh() override {}

       private:
        int* live_;
    };
    int live = 0;
    const auto options = [&](bool look) {
        return iclforge::hearth::NetworkSinksOptions{
            .look_for_players = look, .make_browser = [&live](ss::discovery::BrowseListener&) {
                return std::make_unique<CountedBrowser>(live);
            }};
    };
    const auto identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    MemorySettingsStore settings;
    PairingStore store{settings, today};
    ss::crypto::Key32 key{};
    key[0] = 0x33;
    REQUIRE(store.store_record(key, key));
    const auto kitchen = service_named("Kitchen", 1);
    {
        NetworkSinks sinks(*identity, "Test Hearth", store, options(true));
        CHECK(live == 1);
        sinks.on_found(kitchen);
        auto client = connected(kitchen, ss::base64url::encode(key));
        client.client_key = key;
        client.psk = ss::handshake::PskCategory::kLongTerm;
        sinks.on_client(client);
        const auto porch = service_named("Porch", 2);
        sinks.on_found(porch);
        sinks.on_client(connected(porch, "client-porch"));
        REQUIRE(sinks.status().sinks.size() == 2);

        // Off: the search stops, and the player that is not paired goes with its connection.
        sinks.look_for_players(false);
        CHECK(live == 0);
        sinks.on_client_gone("client-porch");
        REQUIRE(sinks.status().sinks.size() == 1);
        CHECK(sinks.status().sinks.front().id == "Kitchen");
        // The paired one stays, and is dialled again when its connection ends.
        sinks.on_client_gone(client.client_id);
        REQUIRE(sinks.status().sinks.size() == 1);
        CHECK(sinks.status().sinks.front().link == iclforge::hearth::SinkLink::kRetrying);

        // On: what mDNS does not list is not there.
        sinks.look_for_players(true);
        CHECK(live == 1);
        CHECK(sinks.status().sinks.empty());
    }
    CHECK(live == 0);

    // The next run, with the setting off: the paired player is there at its last address.
    NetworkSinks sinks(*identity, "Test Hearth", store, options(false));
    CHECK(live == 0);
    const auto status = sinks.status();
    REQUIRE(status.sinks.size() == 1);
    CHECK(status.sinks.front().id == "Kitchen");
    CHECK(status.sinks.front().name == "Kitchen");
    CHECK(status.sinks.front().address == "127.0.0.1");
    CHECK(status.sinks.front().pair_state == PairState::kPaired);
    CHECK(status.sinks.front().link != iclforge::hearth::SinkLink::kIdle);

    // Found again, it is the same row.
    sinks.look_for_players(true);
    CHECK(live == 1);
    sinks.on_found(kitchen);
    CHECK(sinks.status().sinks.size() == 1);

    // Off once more, and forgotten: nothing keeps it.
    sinks.look_for_players(false);
    REQUIRE(sinks.status().sinks.size() == 1);
    sinks.forget_pairing("Kitchen");
    CHECK(store.records().empty());
    CHECK(sinks.status().sinks.empty());
}

TEST_CASE("network sinks rows: a client the host never dialled is not given a row", "[hearth][network-sinks]") {
    Rig rig;
    ss::ClientView client;
    client.client_id = "client-inbound";
    client.url = "ws://10.0.0.9:8928/sendspin";
    client.hello = true;
    rig.sinks->on_client(client);
    CHECK(rig.sinks->status().sinks.empty());
}

TEST_CASE("network sinks rows: a player that dialled in has a row while it is connected or paired",
          "[hearth][network-sinks]") {
    Rig rig;
    ss::ClientView phone;
    phone.client_id = "client-phone";
    phone.name = "Phone";
    phone.peer = "192.168.1.30:51234";
    phone.psk = ss::handshake::PskCategory::kSentinel;
    phone.hello = true;
    phone.pair_methods = {ss::messages::PairMethod::kDynamicCode};
    phone.client_key[0] = 0x61;
    rig.sinks->on_client(phone);
    auto status = rig.sinks->status();
    REQUIRE(status.sinks.size() == 1);
    CHECK(status.sinks.front().id == "client-phone");
    CHECK(status.sinks.front().name == "Phone");
    CHECK(status.sinks.front().address == "192.168.1.30");
    auto detail = iclforge::hearth::to_detail(status.sinks.front());
    CHECK(detail.dialled_in);
    CHECK(detail.can_pair);
    CHECK_FALSE(detail.can_connect);
    CHECK(detail.page_url.empty());

    // Not paired, it is nobody's to keep.
    rig.sinks->on_client_gone("client-phone");
    CHECK(rig.sinks->status().sinks.empty());

    // Paired, it stays in its group until it is back, and nothing here dials it.
    ss::crypto::Key32 psk{};
    psk[2] = 0x07;
    REQUIRE(rig.store.store_record(phone.client_key, psk));
    phone.psk = ss::handshake::PskCategory::kLongTerm;
    rig.sinks->on_client(phone);
    const std::string group = rig.sinks->create_group("Downstairs");
    rig.sinks->add_group_member(group, "client-phone");
    rig.sinks->on_client_gone("client-phone");
    status = rig.sinks->status();
    REQUIRE(status.sinks.size() == 1);
    CHECK(status.sinks.front().link == iclforge::hearth::SinkLink::kIdle);
    CHECK_FALSE(iclforge::hearth::to_detail(status.sinks.front()).can_connect);
    rig.sinks->pair_sink("client-phone");
    CHECK_FALSE(rig.sinks->status().sinks.front().pairing_requested);
    phone.peer = "192.168.1.30:51240";
    rig.sinks->on_client(phone);
    status = rig.sinks->status();
    REQUIRE(status.sinks.size() == 1);
    CHECK(status.groups.front().members.size() == 1);

    // Its pairing forgotten, it goes with its connection.
    rig.sinks->forget_pairing("client-phone");
    CHECK(rig.sinks->status().sinks.size() == 1);
    rig.sinks->on_client_gone("client-phone");
    CHECK(rig.sinks->status().sinks.empty());
}

TEST_CASE("network sinks rows: a paired player that dialled in and has gone is forgotten at once",
          "[hearth][network-sinks]") {
    Rig rig;
    ss::ClientView phone;
    phone.client_id = "client-phone";
    phone.name = "Phone";
    phone.peer = "192.168.1.30:51234";
    phone.psk = ss::handshake::PskCategory::kLongTerm;
    phone.hello = true;
    phone.client_key[0] = 0x62;
    ss::crypto::Key32 psk{};
    psk[2] = 0x08;
    REQUIRE(rig.store.store_record(phone.client_key, psk));
    rig.sinks->on_client(phone);
    rig.sinks->on_client_gone("client-phone");
    REQUIRE(rig.sinks->status().sinks.size() == 1);
    rig.sinks->forget_pairing("client-phone");
    CHECK(rig.sinks->status().sinks.empty());
    CHECK_FALSE(rig.store.paired(phone.client_key));
}

TEST_CASE("network sinks rows: a pairing asked for before hello waits for the attempt to run",
          "[hearth][network-sinks]") {
    Rig rig;
    const auto service = service_named("attic");
    rig.sinks->on_found(service);
    rig.sinks->select_sink("attic");
    rig.sinks->pair_sink("attic");
    CHECK(rig.sinks->status().sinks.front().pairing_requested);
    // Hello from a connection with no attempt running yet keeps the request;
    // one whose attempt runs clears it, and the page moves on to the code.
    rig.sinks->on_client(connected(service, "client-attic"));
    CHECK(rig.sinks->status().sinks.front().pairing_requested);
    auto pairing = connected(service, "client-attic");
    pairing.pairing = true;
    pairing.pairing_attempt = true;
    pairing.pairing_held_back = true;
    pairing.pairing_message = "Choose Allow pairing.";
    rig.sinks->on_client(pairing);
    const auto waiting = iclforge::hearth::to_detail(rig.sinks->status().sinks.front());
    CHECK(waiting.pairing == "waiting");
    CHECK(waiting.pairing_message == "Choose Allow pairing.");
    pairing.pairing_held_back = false;
    pairing.pairing_message.reset();
    pairing.wants_code = true;
    rig.sinks->on_client(pairing);
    auto row = rig.sinks->status().sinks.front();
    CHECK_FALSE(row.pairing_requested);
    CHECK(row.pairing_active);
    CHECK(row.wants_code);
    CHECK(iclforge::hearth::to_detail(row).pairing == "code");
    CHECK(rig.sinks->status().selected_id == "attic");

    // An attempt that ended without pairing leaves the activity declared until the host decides
    // again: nothing runs, and the page offers to pair once more.
    auto ended = pairing;
    ended.pairing_attempt = false;
    ended.wants_code = false;
    rig.sinks->on_client(ended);
    row = rig.sinks->status().sinks.front();
    CHECK_FALSE(row.pairing_active);
    CHECK(iclforge::hearth::to_detail(row).pairing == "none");
    CHECK(iclforge::hearth::to_detail(row).can_pair);

    // Cancelling clears the request, and the per-sink commands reach the host for a known id.
    rig.sinks->on_client(connected(service, "client-attic"));
    rig.sinks->pair_sink("attic");
    CHECK(rig.sinks->status().sinks.front().pairing_requested);
    rig.sinks->cancel_pairing("attic");
    CHECK_FALSE(rig.sinks->status().sinks.front().pairing_requested);
    rig.sinks->submit_pairing_code("attic", "123456");
    rig.sinks->forget_pairing("attic");
    CHECK(rig.sinks->status().sinks.size() == 1);
}

TEST_CASE("network sinks rows: forgetting a paired sink that is not connected forgets its record",
          "[hearth][network-sinks]") {
    Rig rig;
    ss::crypto::Key32 key{};
    key[0] = 0x51;
    ss::crypto::Key32 psk{};
    psk[3] = 0x09;
    REQUIRE(rig.store.store_record(key, psk));
    const auto service = service_named("porch");
    rig.sinks->on_found(service);
    auto client = connected(service, "client-porch");
    client.client_key = key;
    client.psk = ss::handshake::PskCategory::kLongTerm;
    rig.sinks->on_client(client);
    rig.sinks->on_client_gone("client-porch");
    REQUIRE(rig.sinks->status().sinks.front().pair_state == PairState::kPaired);

    rig.sinks->forget_pairing("porch");
    CHECK_FALSE(rig.store.paired(key));
    CHECK(rig.sinks->status().sinks.front().pair_state == PairState::kNotPaired);
}

TEST_CASE("network sinks rows: a sink that lost its pairing says so", "[hearth][network-sinks]") {
    Rig rig;
    const auto service = service_named("hall");
    rig.sinks->on_found(service);
    auto client = connected(service, "client-hall");
    client.credential_mismatch = true;
    rig.sinks->on_client(client);
    const auto row = rig.sinks->status().sinks.front();
    CHECK(row.lost_pairing);
    CHECK(row.pair_state == PairState::kNotPaired);
    CHECK_FALSE(row.notice.empty());
    CHECK(iclforge::hearth::to_detail(row).can_pair);
}

TEST_CASE("network sinks rows: mDNS's own name stands until the sink says its own", "[hearth][network-sinks]") {
    Rig rig;
    auto service = service_named("hearth-abc123");
    service.txt.push_back({.key = "name", .value = "Kitchen"});
    rig.sinks->on_found(service);
    CHECK(rig.sinks->status().sinks.front().name == "Kitchen");
    auto client = connected(service, "client-kitchen");
    client.name = "Kitchen sink";
    rig.sinks->on_client(client);
    CHECK(rig.sinks->status().sinks.front().name == "Kitchen sink");
}

TEST_CASE("network sinks rows: pairing outcomes for the selected sink become the page's error",
          "[hearth][network-sinks]") {
    using ss::pairing_messages::AbortReason;
    Rig rig;
    const auto service = service_named("office");
    const auto elsewhere = service_named("hall", 2);
    rig.sinks->on_found(service);
    rig.sinks->on_found(elsewhere);
    rig.sinks->on_client(connected(service, "client-office"));
    rig.sinks->on_client(connected(elsewhere, "client-hall"));
    rig.sinks->select_sink("office");

    const auto error_after = [&](std::optional<AbortReason> reason) {
        rig.sinks->on_pairing_ended("client-office", reason);
        return rig.sinks->status().pairing_error;
    };
    CHECK(error_after(AbortReason::kCodeMismatch) == "That code was not right. Pair again for a new one.");
    CHECK(error_after(AbortReason::kAttemptTimeout) == "Took too long. Pair again for a new code.");
    CHECK(error_after(AbortReason::kConcurrentAttempt) == "Another pairing attempt is already in progress.");
    CHECK(error_after(AbortReason::kMethodNotSupported) == "The sink could not complete pairing.");
    CHECK(error_after(AbortReason::kUserCancelled).empty());

    // Ignored: no reason, a sink that is not selected, a client nothing knows.
    rig.sinks->on_pairing_ended("client-office", AbortReason::kCodeMismatch);
    rig.sinks->on_pairing_ended("client-office", std::nullopt);
    rig.sinks->on_pairing_ended("client-hall", AbortReason::kAttemptTimeout);
    rig.sinks->on_pairing_ended("client-nobody", AbortReason::kAttemptTimeout);
    CHECK(rig.sinks->status().pairing_error == "That code was not right. Pair again for a new one.");

    // Pairing succeeding clears it; the code-wanted and log hooks change nothing.
    rig.sinks->on_pairing_code_wanted("client-office");
    rig.sinks->on_log("a line");
    rig.sinks->on_paired("client-office");
    CHECK(rig.sinks->status().pairing_error.empty());
}

TEST_CASE("network sinks rows: settings and identify for a Hearth sink with no live connection are not recorded",
          "[hearth][network-sinks]") {
    Rig rig;
    const auto service = service_named("cinema");
    rig.sinks->on_found(service);
    auto client = connected(service, "client-cinema");
    client.iclforge_support = ss::player::Support{};
    rig.sinks->on_client(client);

    ss::player::Settings settings;
    settings.layout = "5.1";
    // The host has no connection by that id, so neither command is sent, and the row keeps no
    // optimistic record of either.
    CHECK_FALSE(rig.sinks->push_sink_settings("cinema", settings));
    CHECK_FALSE(rig.sinks->push_sink_identify("cinema", ss::player::Identify{.output = 2}));
    CHECK_FALSE(rig.sinks->push_sink_identify("cinema", std::nullopt));
    const auto row = rig.sinks->status().sinks.front();
    CHECK_FALSE(row.intended_settings.has_value());
    CHECK_FALSE(row.identify_slot.has_value());
}

// Opus in place of PCM is a choice kept per sink, and refused for a sink that lists none.
TEST_CASE("network sinks rows: a sink can be set to Opus only where it lists Opus",
          "[hearth][network-sinks]") {
    Rig rig;
    const auto plain_service = service_named("plain-player", 1);
    rig.sinks->on_found(plain_service);
    auto plain = connected(plain_service, "client-plain");
    ss::messages::PlayerSupport plain_support;
    plain_support.supported_formats = {
        {.codec = ss::messages::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16}};
    plain.player_support = plain_support;
    rig.sinks->on_client(plain);

    const auto opus_service = service_named("opus-player", 2);
    rig.sinks->on_found(opus_service);
    auto with_opus = connected(opus_service, "client-opus");
    ss::messages::PlayerSupport opus_support;
    opus_support.supported_formats = {
        {.codec = ss::messages::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16},
        {.codec = ss::messages::Codec::kOpus,
         .channels = 2,
         .sample_rate = 48000,
         .bit_depth = 16}};
    with_opus.player_support = opus_support;
    rig.sinks->on_client(with_opus);

    const auto fallback_of = [&](const std::string& id) {
        const auto status = rig.sinks->status();
        for (const auto& sink : status.sinks) {
            if (sink.id == id) {
                return sink.opus_fallback;
            }
        }
        return false;
    };
    CHECK_FALSE(rig.sinks->set_sink_opus_fallback("plain-player", true));
    CHECK_FALSE(fallback_of("plain-player"));
    CHECK_FALSE(rig.sinks->set_sink_opus_fallback("no-such-sink", true));
    CHECK(rig.sinks->set_sink_opus_fallback("opus-player", true));
    CHECK(fallback_of("opus-player"));
    CHECK(rig.sinks->set_sink_opus_fallback("opus-player", false));
    CHECK_FALSE(fallback_of("opus-player"));
}

// The choice outlives the run: it is kept with the sink's pairing record, and read back when the
// sink first says hello, so the next group to play is planned with it before anyone opens the page.
TEST_CASE("network sinks rows: a sink's Opus choice is read back at its first hello of a later run",
          "[hearth][network-sinks]") {
    ss::crypto::Key32 key{};
    key[0] = 0x51;
    ss::crypto::Key32 other_key{};
    other_key[0] = 0x52;
    const auto opus_client = [&](const ss::discovery::Service& service, std::string id,
                                 const ss::crypto::Key32& client_key) {
        auto client = connected(service, std::move(id));
        client.client_key = client_key;
        client.psk = ss::handshake::PskCategory::kLongTerm;
        ss::messages::PlayerSupport support;
        support.supported_formats = {{.codec = ss::messages::Codec::kPcm,
                                      .channels = 2,
                                      .sample_rate = 48000,
                                      .bit_depth = 16},
                                     {.codec = ss::messages::Codec::kOpus,
                                      .channels = 2,
                                      .sample_rate = 48000,
                                      .bit_depth = 16}};
        client.player_support = support;
        return client;
    };
    const auto fallback_of = [](NetworkSinks& sinks, const std::string& id) {
        const auto status = sinks.status();
        for (const auto& sink : status.sinks) {
            if (sink.id == id) {
                return sink.opus_fallback;
            }
        }
        return false;
    };

    MemorySettingsStore settings;
    {
        PairingStore store{settings, today};
        REQUIRE(store.store_record(key, key));
        REQUIRE(store.store_record(other_key, key));
        const auto identity = ss::noise::KeyPair::generate();
        REQUIRE(identity.has_value());
        NetworkSinks sinks(*identity, "Test Hearth", store,
                           iclforge::hearth::NetworkSinksOptions{.browse = false});
        REQUIRE(sinks.started());
        const auto kitchen = service_named("kitchen", 1);
        const auto den = service_named("den", 2);
        sinks.on_found(kitchen);
        sinks.on_found(den);
        sinks.on_client(opus_client(kitchen, "client-kitchen", key));
        sinks.on_client(opus_client(den, "client-den", other_key));
        CHECK_FALSE(fallback_of(sinks, "kitchen"));
        REQUIRE(sinks.set_sink_opus_fallback("kitchen", true));
        CHECK(fallback_of(sinks, "kitchen"));
        CHECK_FALSE(fallback_of(sinks, "den"));
    }

    // A later run: a new store over what the first wrote, and sinks that have not said hello.
    MemorySettingsStore reopened{settings.synced()};
    PairingStore store{reopened, today};
    const auto identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    NetworkSinks sinks(*identity, "Test Hearth", store,
                       iclforge::hearth::NetworkSinksOptions{.browse = false});
    REQUIRE(sinks.started());
    const auto kitchen = service_named("kitchen", 1);
    const auto den = service_named("den", 2);
    sinks.on_found(kitchen);
    sinks.on_found(den);
    CHECK_FALSE(fallback_of(sinks, "kitchen"));
    sinks.on_client(opus_client(kitchen, "client-kitchen", key));
    sinks.on_client(opus_client(den, "client-den", other_key));
    CHECK(fallback_of(sinks, "kitchen"));
    CHECK_FALSE(fallback_of(sinks, "den"));

    // Chosen again this run, it is the run's, and the store has the new value.
    REQUIRE(sinks.set_sink_opus_fallback("kitchen", false));
    sinks.on_client(opus_client(kitchen, "client-kitchen", key));
    CHECK_FALSE(fallback_of(sinks, "kitchen"));
    CHECK_FALSE(store.opus(key));

    // Forgetting the pairing forgets the choice with it.
    REQUIRE(sinks.set_sink_opus_fallback("den", true));
    CHECK(store.opus(other_key));
    // Not connected, so that it is the store that forgets: this host holds no connection by that
    // id, and one it does not hold has nothing to unpair.
    sinks.on_client_gone("client-den");
    sinks.forget_pairing("den");
    CHECK_FALSE(fallback_of(sinks, "den"));
    CHECK_FALSE(store.opus(other_key));
}

TEST_CASE("network sinks rows: a group is looked up by its id, and an unknown id finds none",
          "[hearth][network-sinks]") {
    Rig rig;
    const std::string id = rig.sinks->create_group("Downstairs");
    REQUIRE_FALSE(id.empty());
    const auto group = rig.sinks->group(id);
    REQUIRE(group != nullptr);
    CHECK(group->id() == id);
    CHECK(rig.sinks->group("no-such-group") == nullptr);
}

// What a group is sent, decided by what each connected member takes (NetworkSinks::plan_group,
// which the engine's group sink calls as a group opens): a stereo player is planned a 2.0 render
// of a 5.1 stream, a Hearth board that decodes it keeps the coded stream, and a C6 that decodes
// 2.0 only is sent PCM at 2.0 with a caveat, its reason in the log.
TEST_CASE("network sinks rows: a group is planned by what each member takes",
          "[hearth][network-sinks][plan]") {
    Rig rig;
    const auto stereo_service = service_named("stereo-player", 1);
    rig.sinks->on_found(stereo_service);
    auto stereo = connected(stereo_service, "client-stereo");
    stereo.name = "Stereo player";
    ss::messages::PlayerSupport stereo_support;
    stereo_support.supported_formats = {
        {.codec = ss::messages::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16}};
    stereo.player_support = stereo_support;
    rig.sinks->on_client(stereo);

    const auto board_service = service_named("hearth-board", 2);
    rig.sinks->on_found(board_service);
    auto board = connected(board_service, "client-board");
    board.name = "Board";
    board.psk = ss::handshake::PskCategory::kLongTerm;
    ss::player::Support board_support;
    board_support.data_types = {ss::player::DataType::kAc3};
    board_support.sample_rates = {48000};
    board.iclforge_support = board_support;
    rig.sinks->on_client(board);

    const auto c6_service = service_named("hearth-c6", 3);
    rig.sinks->on_found(c6_service);
    auto c6 = connected(c6_service, "client-c6");
    c6.name = "C6";
    c6.psk = ss::handshake::PskCategory::kLongTerm;
    c6.device_info.product_name = "ESP32-C6";
    ss::player::Support c6_support = board_support;
    c6_support.max_coded_channels[static_cast<std::size_t>(ss::player::DataType::kAc3)] = 2;
    c6.iclforge_support = c6_support;
    ss::messages::PlayerSupport c6_pcm;
    c6_pcm.supported_formats = stereo_support.supported_formats;
    c6.player_support = c6_pcm;
    rig.sinks->on_client(c6);

    const std::string group = rig.sinks->create_group("Downstairs");
    REQUIRE_FALSE(group.empty());
    for (const char* id : {"stereo-player", "hearth-board", "hearth-c6"}) {
        rig.sinks->add_group_member(group, id);
    }
    const auto master = iclforge::render::OutputLayout::parse("5.1");
    REQUIRE(master.has_value());
    (void)rig.sinks->take_log();

    const std::vector<iclforge::render::OutputLayout> variants =
        rig.sinks
            ->plan_group({.group_name = group,
                          .stream = iclforge::audio::BitstreamFormat::kAc3,
                          .sample_rate = 48000,
                          .coded_channels = 6,
                          .layout = *master})
            .variants;
    // One render beyond the player's: the stereo player's 2.0.
    REQUIRE(variants.size() == 1);
    CHECK(variants.front().slots() == 2);

    const std::vector<std::string> log = rig.sinks->take_log();
    const auto line_for = [&](std::string_view name) -> std::string {
        for (const std::string& line : log) {
            if (line.find("\"Downstairs\": " + std::string(name) + ": ") != std::string::npos) {
                return line;
            }
        }
        return {};
    };
    // It has said no layout of its own and lists stereo only: the player's 5.1 folded to 2.0.
    CHECK(line_for("Stereo player").find("folded to 2.0") != std::string::npos);
    CHECK(line_for("Board").find("as it is") != std::string::npos);
    CHECK(line_for("C6").find("up to 2 channels") != std::string::npos);
    CHECK(line_for("C6").find("folded to 2.0") != std::string::npos);
    CHECK(line_for("C6").find("drop out") != std::string::npos);

    // What the Network page shows: each member's form, in a few words, and why. The sink id is
    // the key, and the labels are the planner's own.
    const auto group_facts = [&]() -> std::optional<iclforge::hearth::GroupFacts> {
        const auto status = rig.sinks->status();
        for (const iclforge::hearth::GroupFacts& each : status.groups) {
            if (each.id == group) {
                return each;
            }
        }
        return std::nullopt;
    };
    const auto member =
        [&](std::string_view sink_id) -> std::optional<iclforge::hearth::GroupMemberFacts> {
        const auto facts = group_facts();
        if (!facts) {
            return std::nullopt;
        }
        for (const iclforge::hearth::GroupMemberFacts& each : facts->members) {
            if (each.sink_id == sink_id) {
                return each;
            }
        }
        return std::nullopt;
    };
    const auto stereo_member = member("stereo-player");
    REQUIRE(stereo_member.has_value());
    CHECK(stereo_member->form == "pcm");
    CHECK(stereo_member->form_label == "PCM · 2.0");
    CHECK(stereo_member->form_reason.find("folded to 2.0") != std::string::npos);
    const auto board_member = member("hearth-board");
    REQUIRE(board_member.has_value());
    CHECK(board_member->form == "coded");
    CHECK(board_member->form_label == "AC-3 as it is");
    const auto c6_member = member("hearth-c6");
    REQUIRE(c6_member.has_value());
    // Past the 2 channels it decodes: sent PCM folded to 2.0, with the caveat in its reason.
    CHECK(c6_member->form == "pcm");
    CHECK(c6_member->form_label == "PCM · 2.0");
    CHECK(c6_member->form_reason.find("drop out") != std::string::npos);
    // A member that leaves takes what was planned for it with it.
    rig.sinks->remove_group_member(group, "hearth-c6");
    CHECK_FALSE(member("hearth-c6").has_value());
    rig.sinks->add_group_member(group, "hearth-c6");
    const auto back = member("hearth-c6");
    REQUIRE(back.has_value());
    CHECK(back->form.empty());

    // A group this class does not know decides nothing.
    CHECK(rig.sinks
              ->plan_group({.group_name = "no-such-group",
                            .stream = iclforge::audio::BitstreamFormat::kAc3,
                            .sample_rate = 48000,
                            .coded_channels = 6,
                            .layout = *master})
              .variants.empty());
}
