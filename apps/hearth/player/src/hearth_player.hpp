#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <string>

#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sink/frame_device.hpp"
#include "iclforge/sink/lyric_frame.hpp"
#include "iclforge/sink/playing_outputs.hpp"
#include "iclforge/sink/scheduled_sink.hpp"
#include "iclforge/sink/sink.hpp"

// hearth-player (docs/hearth/player.md): a Sendspin player for a computer, on Windows, Linux and
// macOS. libs/sink's sink waits for servers and pairs with them as the test sink does, and its
// playing outputs (iclforge/sink/playing_outputs.hpp) decode what it is sent, render it to the
// speakers' layout and play it. What is here is the program's: its options, its name and where it
// keeps its identity.

namespace iclforge::hearth::player {

using sink::CodeMethod;
using sink::DeviceEntry;
using sink::DeviceFactory;
using sink::FrameDevice;
using sink::list_devices;
using sink::NullDevice;
using sink::PlayStats;
using sink::ScheduledPcmSink;
using PlayerLog = sink::Log;
using PlayerStatus = sink::PlayingStatus;

// "hearth-pc-<host>": the name a computer advertises unless it is given one.
[[nodiscard]] std::string default_player_name();
// Where the identity and the long-term PSK are kept between runs: the user's application-data
// directory, never the repository.
[[nodiscard]] std::filesystem::path default_state_directory();

struct PlayerOptions : sink::Options {
    PlayerOptions() {
        name = default_player_name();
        product_name = "hearth-player";
        // Every coded format the decoder reads: AC-3, E-AC-3, AC-4 and TrueHD, the default.
        // Every karaoke setting the decoder has.
        karaoke = true;
        karaoke_eac3 = true;
        lyrics_max_bytes = sendspin::player::kMaxLyricsBytes;
        // What is playing, for the lyrics' heading.
        other_roles = {"metadata@v1"};
        layout = "2.0";
        required_lead_time_ms = 500;
        min_buffer_ms = 200;
    }

    // The output device: an endpoint id from --list-devices, "null" for one that plays to
    // nowhere in real time, or empty for the default endpoint. `layout` is the speakers it plays
    // to, in the layout grammar, or "auto" for the ones the device says it has; start() works out
    // `output_count` and `pcm_channels` from it.
    std::string device;
    // Gain in dB on everything played (negative to be quiet); 0 plays it as decoded.
    double gain_db = 0.0;
};

class Player {
   public:
    // Starts the player; `device` makes one device for each stream played, so a test can give it a
    // fake. The default is the endpoint (or the null device) PlayerOptions::device names. An error
    // for a layout that is not one.
    [[nodiscard]] static std::expected<std::unique_ptr<Player>, std::string> start(PlayerOptions options,
                                                                                   PlayerLog& log,
                                                                                   DeviceFactory device = {});
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    Player(Player&&) = delete;
    Player& operator=(Player&&) = delete;

    [[nodiscard]] std::uint16_t port() const;
    [[nodiscard]] std::string client_id() const;
    [[nodiscard]] std::string pairing_token() const;
    void open_window();
    void reset_rounds();
    void cancel_pairing();
    [[nodiscard]] sink::Sink::Totals totals() const;
    [[nodiscard]] PlayerStatus status() const;
    // The layout everything is rendered to: what PlayerOptions::layout came to.
    [[nodiscard]] std::string layout() const;
    // The words of what is playing now, for the console.
    [[nodiscard]] sink::LyricFrame lyric_frame() const;
    // One line for the console.
    [[nodiscard]] std::string status_line() const;

   private:
    explicit Player(std::unique_ptr<sink::PlayingOutputs> outputs);

    // Declared first, so that it outlives the sink.
    std::unique_ptr<sink::PlayingOutputs> outputs_;
    std::unique_ptr<sink::Sink> core_;
};

}  // namespace iclforge::hearth::player
