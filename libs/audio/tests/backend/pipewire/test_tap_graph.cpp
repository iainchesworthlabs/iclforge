#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "tap_graph.hpp"

// Which links a per-application tap makes, over a graph built by hand. The
// live half (process_tap.cpp) needs a session and is checked by
// tools/checks/crucible_platform_probe.cpp.

using iclforge::pipewire::tap_channel_names;
using iclforge::pipewire::tap_destinations;
using iclforge::pipewire::TapGraph;
using iclforge::pipewire::TapLink;

namespace {

constexpr std::uint32_t kPlayer = 4242;
constexpr std::uint32_t kTapNode = 90;

// A stereo tap whose ports are 91 and 92.
void add_stereo_tap(TapGraph& graph) {
    graph.set_tap_node(kTapNode);
    graph.add_port(91, kTapNode, false, "FL");
    graph.add_port(92, kTapNode, false, "FR");
}

// A stereo stream whose ports are the two ids after its own.
void add_stereo_stream(TapGraph& graph, std::uint32_t id, std::uint32_t client,
                       bool relayed = false) {
    graph.add_stream(id, client, relayed);
    graph.add_port(id + 1, id, true, "FL");
    graph.add_port(id + 2, id, true, "FR");
}

std::set<TapLink> stereo_links(std::uint32_t id) {
    return {{.output_node = id, .output_port = id + 1, .input_node = kTapNode, .input_port = 91},
            {.output_node = id, .output_port = id + 2, .input_node = kTapNode, .input_port = 92}};
}

}  // namespace

TEST_CASE("tap graph: every stream of the process is linked, and nobody else's") {
    TapGraph graph{kPlayer};
    graph.add_client(1, kPlayer);
    graph.add_client(2, 777);
    add_stereo_stream(graph, 10, 1);
    add_stereo_stream(graph, 20, 1);
    add_stereo_stream(graph, 30, 2);
    CHECK(graph.process_has_stream());
    // Nothing to link to until the tap has a node of its own.
    CHECK(graph.links().empty());

    add_stereo_tap(graph);
    auto expected = stereo_links(10);
    expected.merge(stereo_links(20));
    CHECK(graph.links() == expected);
}

TEST_CASE("tap graph: a stream that ends takes its links, and the next one is picked up") {
    TapGraph graph{kPlayer};
    graph.add_client(1, kPlayer);
    add_stereo_stream(graph, 10, 1);
    add_stereo_tap(graph);
    REQUIRE(graph.links() == stereo_links(10));

    graph.remove(10);
    CHECK_FALSE(graph.process_has_stream());
    CHECK(graph.links().empty());

    add_stereo_stream(graph, 40, 1);
    CHECK(graph.links() == stereo_links(40));
}

TEST_CASE("tap graph: a relayed stream belongs to the process it names, once it has") {
    // pipewire-pulse owns the socket of every application that uses the
    // PulseAudio API, so the client's pid is its own.
    constexpr std::uint32_t kRelay = 500;
    TapGraph graph{kPlayer};
    graph.add_client(1, kRelay);
    add_stereo_tap(graph);
    add_stereo_stream(graph, 10, 1, true);
    CHECK_FALSE(graph.process_has_stream());
    graph.set_claimed_pid(10, kPlayer);
    CHECK(graph.links() == stereo_links(10));

    // A client that speaks for itself cannot claim to be somebody else.
    graph.add_client(2, 777);
    add_stereo_stream(graph, 20, 2);
    graph.set_claimed_pid(20, kPlayer);
    CHECK(graph.links() == stereo_links(10));

    // And a tap on the relay does not take what it relays.
    TapGraph relay{kRelay};
    relay.add_client(1, kRelay);
    add_stereo_stream(relay, 10, 1, true);
    CHECK_FALSE(relay.process_has_stream());
}

TEST_CASE("tap graph: process id 0 owns nothing") {
    TapGraph graph{0};
    graph.add_client(1, 0);
    add_stereo_stream(graph, 10, 1);
    add_stereo_tap(graph);
    CHECK_FALSE(graph.process_has_stream());
    CHECK(graph.links().empty());
}

TEST_CASE("tap graph: a channel goes to its own place, or to the nearest the tap has") {
    using Names = std::vector<std::string>;
    const auto stereo = tap_channel_names(2);
    const auto five_one = tap_channel_names(6);
    const auto seven_one = tap_channel_names(8);
    CHECK(tap_channel_names(1) == Names{"MONO"});
    CHECK(tap_channel_names(4).size() == 4);
    CHECK(tap_channel_names(3).empty());

    for (const auto& name : seven_one) {
        CHECK(tap_destinations(name, seven_one) == Names{name});
    }
    // 7.1 into 5.1: both surround pairs share the one there is.
    CHECK(tap_destinations("SL", five_one) == Names{"RL"});
    CHECK(tap_destinations("RL", five_one) == Names{"RL"});
    CHECK(tap_destinations("SR", five_one) == Names{"RR"});
    CHECK(tap_destinations("RC", five_one) == Names{"RL", "RR"});
    // Surround into stereo.
    CHECK(tap_destinations("FC", stereo) == Names{"FL", "FR"});
    CHECK(tap_destinations("SL", stereo) == Names{"FL"});
    CHECK(tap_destinations("RR", stereo) == Names{"FR"});
    CHECK(tap_destinations("LFE", stereo).empty());
    CHECK(tap_destinations("TFL", five_one) == Names{"FL"});
    CHECK(tap_destinations("TRR", five_one) == Names{"RR"});
    // A mono application, and a channel with no name worth knowing.
    CHECK(tap_destinations("MONO", stereo) == Names{"FL", "FR"});
    CHECK(tap_destinations("AUX3", seven_one) == Names{"FL", "FR"});
    // Everything but the LFE into a mono tap.
    CHECK(tap_destinations("FL", tap_channel_names(1)) == Names{"MONO"});
    CHECK(tap_destinations("LFE", tap_channel_names(1)).empty());
    CHECK(tap_destinations("FL", {}).empty());
}
