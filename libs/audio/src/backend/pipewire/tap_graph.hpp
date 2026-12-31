#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Which links a per-application tap needs, worked out from the PipeWire graph
// as the registry describes it. process_tap.cpp feeds this from a live
// session; there is no PipeWire type in it, so the rules are tested without
// one (libs/audio/tests/backend/pipewire/test_tap_graph.cpp).
//
// The tap makes its own links instead of naming a target and leaving the rest
// to the session manager. A target is one node, so a second stream of the same
// application was never heard. And a session manager gives a capture stream
// whose target has gone the default source, so an application that closed its
// stream - a player between two tracks - left the tap recording the
// microphone. Both were seen with WirePlumber 0.4.17.

namespace iclforge::inline v1::pipewire {

// Channel names (audio.channel) for the ports of a tap `channels` wide, in the
// interleaved order every backend's tap delivers: WAVEFORMATEXTENSIBLE's.
// Empty for a width with no such layout.
[[nodiscard]] inline std::vector<std::string> tap_channel_names(std::uint32_t channels) {
    switch (channels) {
        case 1:
            return {"MONO"};
        case 2:
            return {"FL", "FR"};
        case 4:
            return {"FL", "FR", "RL", "RR"};
        case 6:
            return {"FL", "FR", "FC", "LFE", "RL", "RR"};
        case 8:
            return {"FL", "FR", "FC", "LFE", "SL", "SR", "RL", "RR"};
        default:
            return {};
    }
}

// The tap channels that an application's `channel` is heard on. The channel
// itself where the tap has it, otherwise the nearest place the tap does have.
// An LFE with nowhere to go is dropped, as ITU-R BS.775's downmixes drop it.
// A link carries no gain, so channels that share a place are summed as they are.
[[nodiscard]] inline std::vector<std::string> tap_destinations(
    std::string_view channel, const std::vector<std::string>& tap) {
    const auto has = [&tap](std::string_view name) { return std::ranges::contains(tap, name); };
    if (has(channel)) {
        return {std::string{channel}};
    }
    if (channel == "LFE" || channel == "LFE2" || tap.empty()) {
        return {};
    }
    if (has("MONO")) {
        return {"MONO"};
    }
    // Every other layout above has the front pair.
    const auto pick = [&has](std::string_view first, std::string_view second,
                             std::string_view front) {
        return std::string{has(first) ? first : has(second) ? second : front};
    };
    if (channel == "SL" || channel == "RL" || channel == "RLC") {
        return {pick("SL", "RL", "FL")};
    }
    if (channel == "SR" || channel == "RR" || channel == "RRC") {
        return {pick("SR", "RR", "FR")};
    }
    if (channel == "RC") {
        return {pick("RL", "SL", "FL"), pick("RR", "SR", "FR")};
    }
    if (channel == "TRL" || channel == "TSL") {
        return {pick("RL", "SL", "FL")};
    }
    if (channel == "TRR" || channel == "TSR") {
        return {pick("RR", "SR", "FR")};
    }
    if (channel == "FLC" || channel == "FLW" || channel == "FLH" || channel == "TFL") {
        return {"FL"};
    }
    if (channel == "FRC" || channel == "FRW" || channel == "FRH" || channel == "TFR") {
        return {"FR"};
    }
    // The centre of a tap with no centre, a mono application, and any channel
    // with no known place: both sides, so that it is heard.
    return {"FL", "FR"};
}

struct TapLink {
    std::uint32_t output_node = 0;
    std::uint32_t output_port = 0;
    std::uint32_t input_node = 0;
    std::uint32_t input_port = 0;

    friend auto operator<=>(const TapLink&, const TapLink&) = default;
};

class TapGraph {
   public:
    explicit TapGraph(std::uint32_t process_id) : process_id_(process_id) {}

    // A client, with the process id the daemon has for it.
    void add_client(std::uint32_t id, std::uint32_t pid) { clients_[id] = pid; }

    // An application's playback stream. `relayed` says that its client speaks
    // through a relay, whose credentials name the relay and not the
    // application: such a stream has no owner until set_claimed_pid().
    void add_stream(std::uint32_t id, std::uint32_t client_id, bool relayed) {
        streams_[id] = Stream{.client_id = client_id, .claimed_pid = 0, .relayed = relayed};
    }
    void set_claimed_pid(std::uint32_t stream_id, std::uint32_t pid) {
        if (const auto it = streams_.find(stream_id); it != streams_.end()) {
            it->second.claimed_pid = pid;
        }
    }

    // The tap's own capture node, once it has an id.
    void set_tap_node(std::uint32_t id) { tap_node_ = id; }

    void add_port(std::uint32_t id, std::uint32_t node_id, bool output, std::string channel) {
        ports_[id] = Port{.node_id = node_id, .output = output, .channel = std::move(channel)};
    }

    // Any object leaving the graph. Ids are reused, so nothing may stay.
    void remove(std::uint32_t id) {
        clients_.erase(id);
        streams_.erase(id);
        ports_.erase(id);
    }

    // Whether the process has a stream in the graph now.
    [[nodiscard]] bool process_has_stream() const {
        return std::ranges::any_of(streams_,
                                   [this](const auto& entry) { return owned(entry.second); });
    }

    // Every link that should exist now: each output port of each of the
    // process's streams, to the tap ports that carry its channel.
    [[nodiscard]] std::set<TapLink> links() const {
        std::vector<std::string> names;
        std::map<std::string, std::uint32_t, std::less<>> inputs;
        for (const auto& [id, port] : ports_) {
            if (!port.output && tap_node_ != 0 && port.node_id == tap_node_) {
                names.push_back(port.channel);
                inputs.emplace(port.channel, id);
            }
        }
        std::set<TapLink> wanted;
        for (const auto& [id, port] : ports_) {
            const auto stream = streams_.find(port.node_id);
            if (!port.output || stream == streams_.end() || !owned(stream->second)) {
                continue;
            }
            for (const auto& name : tap_destinations(port.channel, names)) {
                if (const auto input = inputs.find(name); input != inputs.end()) {
                    wanted.insert(TapLink{.output_node = port.node_id,
                                          .output_port = id,
                                          .input_node = tap_node_,
                                          .input_port = input->second});
                }
            }
        }
        return wanted;
    }

   private:
    struct Stream {
        std::uint32_t client_id = 0;
        std::uint32_t claimed_pid = 0;
        bool relayed = false;
    };
    struct Port {
        std::uint32_t node_id = 0;
        bool output = false;
        std::string channel;
    };

    // The same answer stream_owner_pid() gives in pipewire_support.hpp, which
    // needs PipeWire's headers, with one difference: a relayed stream that has
    // not said whose it is belongs to nobody yet, not to the relay.
    [[nodiscard]] bool owned(const Stream& stream) const {
        if (process_id_ == 0) {
            return false;
        }
        const auto client = clients_.find(stream.client_id);
        const std::uint32_t credentials = client == clients_.end() ? 0 : client->second;
        if (stream.relayed || credentials == 0) {
            return stream.claimed_pid == process_id_;
        }
        return credentials == process_id_;
    }

    std::uint32_t process_id_;
    std::uint32_t tap_node_ = 0;
    std::map<std::uint32_t, std::uint32_t> clients_;
    std::map<std::uint32_t, Stream> streams_;
    std::map<std::uint32_t, Port> ports_;
};

}  // namespace iclforge::pipewire
