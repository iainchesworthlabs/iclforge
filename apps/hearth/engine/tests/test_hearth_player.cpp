#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "platform/process.hpp"
#include "hearth_player.hpp"
#include "iclforge/lyrics/lyrics.hpp"
#include "iclforge/lyrics/stage.hpp"
#include "iclforge/sink/lyric_frame.hpp"
#include "lyric_console.hpp"

// hearth-player (apps/hearth/player): the whole player, over loopback, played by hearth-testserver
// into the null device, and what it prints of a song's words. The scheduler and the outputs it
// plays through are libs/sink's, and so are their tests.

namespace {

namespace fs = std::filesystem;
namespace hp = iclforge::hearth::player;
namespace lyrics = iclforge::lyrics;
using iclforge::sink::LyricFrame;
using namespace std::chrono_literals;

class Quiet final : public hp::PlayerLog {
   public:
    void line(std::string_view /*text*/) override {}
};

// A player on a loopback port that plays to `layout`'s speakers on the null device, and
// hearth-testserver playing to it with `arguments`.
struct Loopback {
    explicit Loopback(const std::string& name, const std::string& layout = "2.0")
        : scratch(fs::path{ICLFORGE_TEST_SCRATCH_DIR} /
                  ("hearth_player_" + name + "_" + iclforge::test::platform::process_id())) {
        fs::remove_all(scratch);
        fs::create_directories(scratch);
        options.name = "Loopback player";
        options.address = "127.0.0.1";
        options.port = 0;
        options.advertise = false;
        options.state_directory = scratch / "state";
        options.device = "null";
        options.layout = layout;
        start();
        // The same port if it starts again.
        options.port = player->port();
    }

    // Starts the player, or starts it again as it was.
    void start() {
        auto started = hp::Player::start(options, log);
        REQUIRE(started.has_value());
        player = std::move(*started);
    }

    // `made` is told once the command line is, after which this reads nothing of the player.
    [[nodiscard]] int serve(const std::string& arguments, std::promise<void>* made = nullptr) const {
        const std::string command = std::string("\"") + ICLFORGE_TESTSERVER_EXE +
                                    "\" --player ws://127.0.0.1:" + std::to_string(player->port()) +
                                    "/sendspin --token " + player->pairing_token() + " " +
                                    arguments + " --state \"" + (scratch / "server").string() +
                                    "\" --timeout 20 --report \"" +
                                    (scratch / "report.json").string() + "\" > \"" +
                                    (scratch / "server.log").string() + "\" 2>&1";
        if (made != nullptr) {
            made->set_value();
        }
        const int status = iclforge::test::platform::run_shell(command);
        if (status != 0) {
            // The caller's CHECK shows only the number. The server's log has the reason.
            std::ifstream served(scratch / "server.log");
            std::cerr << "hearth-testserver ended with " << status << ":\n" << served.rdbuf() << std::endl;
        }
        return status;
    }

    fs::path scratch;
    hp::PlayerOptions options{};
    Quiet log;
    std::unique_ptr<hp::Player> player;
};

[[nodiscard]] std::string quoted(const std::string& path) {
    return "\"" + path + "\"";
}

// A frame of a song with word times, two words into its second line.
[[nodiscard]] LyricFrame sung_frame() {
    LyricFrame frame;
    frame.item = 1;
    frame.streaming = true;
    frame.mode = lyrics::StageMode::kLine;
    frame.position_ms = 65'500;
    frame.length_ms = 180'000;
    frame.title = "Leave Her, Johnny";
    frame.artist = "Trad.";
    frame.timed = true;
    frame.current = {.text = "leave her Johnny"};
    frame.word_timed = true;
    frame.words = {"leave ", "her ", "Johnny"};
    frame.words_sung = 1;
    frame.word = 1;
    frame.before = {{.text = "the line before"}};
    frame.after = {{.text = "the next line"}, {.text = "and the one after"}};
    frame.line_number = 2;
    frame.line_count = 12;
    return frame;
}

}  // namespace

TEST_CASE("hearth player: the name and the state directory are the computer's, not the repository's", "[hearth][player]") {
    CHECK(hp::default_player_name().starts_with("hearth-pc-"));
    CHECK(hp::default_state_directory().filename() == "hearth-player");
}

TEST_CASE("hearth player: hearth-testserver plays demo.ec3 to it over loopback with nothing invalid or late",
          "[hearth][player][websocket]") {
    const Loopback loopback("demo");
    CHECK(loopback.serve("--play " + quoted(ICLFORGE_DEMO_EC3)) == 0);

    const auto totals = loopback.player->totals();
    CHECK(totals.burst_streams >= 1);
    CHECK(totals.bursts > 100);
    const hp::PlayerStatus status = loopback.player->status();
    CHECK(status.invalid == 0);
    CHECK(status.play.underruns == 0);
    CHECK(status.play.corrected == 0);
    CHECK(status.codec == "eac3");
    CHECK(status.objects > 0);
    CHECK(status.objects_placed == false);  // folded: a stereo layout has no heights to place into
}

TEST_CASE("hearth player: a layout with heights places the objects",
          "[hearth][player][websocket]") {
    const Loopback loopback("heights", "5.1.4");
    CHECK(loopback.player->layout() == "5.1.4");
    CHECK(loopback.serve("--play " + quoted(ICLFORGE_DEMO_EC3)) == 0);
    const hp::PlayerStatus status = loopback.player->status();
    CHECK(status.invalid == 0);
    CHECK(status.channels == 10);
    CHECK(status.objects > 0);
    CHECK(status.objects_placed);
}

TEST_CASE("hearth player: TrueHD and AC-4 arrive undecoded and play",
          "[hearth][player][websocket]") {
    SECTION("TrueHD 5.1") {
        const Loopback loopback("truehd", "5.1");
        // Once through: a file that is played again from its start has a gap in its timing at the
        // seam.
        CHECK(loopback.serve("--play " +
                             quoted(ICLFORGE_GOLDEN_TRUEHD_DIR "/truehd_m51_s24.thd")) == 0);
        const hp::PlayerStatus status = loopback.player->status();
        CHECK(status.codec == "truehd");
        CHECK(status.invalid == 0);
        CHECK(loopback.player->totals().burst_frames > 9'000);
    }
    SECTION("AC-4 stereo") {
        const Loopback loopback("ac4");
        const fs::path file =
            fs::path{ICLFORGE_GOLDEN_EXTERNAL_BASELINE_DIR} / "ac4-stereo-64" / "dee.ac4";
        CHECK(loopback.serve("--seconds 1 --play " + quoted(file.string())) == 0);
        const hp::PlayerStatus status = loopback.player->status();
        CHECK(status.codec == "ac4");
        CHECK(status.invalid == 0);
        CHECK(loopback.player->totals().burst_frames > 40'000);
    }
}

TEST_CASE("hearth player: PCM and Opus arrive over player@v1 and play",
          "[hearth][player][websocket]") {
    const Loopback loopback("pcm");
    const std::string codec = GENERATE("", "--opus ");
    CHECK(loopback.serve("--pcm " + codec + "--tone --seconds 1") == 0);
    const hp::PlayerStatus status = loopback.player->status();
    CHECK(status.codec == (codec.empty() ? "pcm" : "opus"));
    CHECK(status.invalid == 0);
    CHECK(loopback.player->totals().frames > 40'000);
}

TEST_CASE("hearth player: hearth-testserver waits for a player that goes away, and it plays on",
          "[hearth][player][websocket]") {
    Loopback loopback("absence");
    const bool pcm = GENERATE(false, true);
    const bool paused = GENERATE(false, true);
    CAPTURE(pcm, paused);
    const std::string arguments = (pcm ? "--pcm --tone" : "--play " + quoted(ICLFORGE_DEMO_EC3)) +
                                  " --seconds 6 --keep-for 20" + (paused ? " --pause-while-away" : "");
    // The command line is made before the player goes: serve() reads its port and token.
    std::promise<void> made;
    std::future<int> served = std::async(std::launch::async, [&] { return loopback.serve(arguments, &made); });
    made.get_future().wait();
    const auto playing = [&] {
        const auto totals = loopback.player->totals();
        return totals.frames + totals.burst_frames > 48'000;
    };
    for (int look = 0; look < 1500 && !playing(); ++look) {
        std::this_thread::sleep_for(20ms);
    }
    REQUIRE(playing());
    loopback.player.reset();
    loopback.start();
    CHECK(served.get() == 0);

    // The new player's own count: most of what was left of the six seconds.
    const auto totals = loopback.player->totals();
    CHECK(totals.frames + totals.burst_frames > 96'000);
    std::ifstream in(loopback.scratch / "report.json");
    const std::string report{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    CAPTURE(report);
    CHECK(report.contains("\"absences\":[{\"lost_s\":"));
    CHECK_FALSE(report.contains("\"back_s\":null"));
}

TEST_CASE("hearth player: hearth-testserver ends the run when a player stays away",
          "[hearth][player][websocket]") {
    Loopback loopback("lost");
    const std::string keep = GENERATE("", " --keep-for 2");
    CAPTURE(keep);
    std::promise<void> made;
    std::future<int> served =
        std::async(std::launch::async, [&] { return loopback.serve("--pcm --tone --seconds 6" + keep, &made); });
    made.get_future().wait();
    for (int look = 0; look < 1500 && loopback.player->totals().frames < 24'000; ++look) {
        std::this_thread::sleep_for(20ms);
    }
    loopback.player.reset();
    CHECK(served.get() == 3);
}

TEST_CASE("hearth player: a layout that is not one is refused", "[hearth][player]") {
    Quiet log;
    hp::PlayerOptions options;
    options.state_directory = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / "hearth_player_refused";
    options.device = "null";
    options.layout = "five.one";
    const auto player = hp::Player::start(options, log);
    REQUIRE_FALSE(player.has_value());
    CHECK(player.error().find("five.one") != std::string::npos);
}

TEST_CASE("hearth player: the words are printed a line at a time, once each",
          "[hearth][player][lyrics]") {
    hp::LyricLines lines;
    LyricFrame frame = sung_frame();
    CHECK(lines.next(frame) == std::vector<std::string>{"song: Trad. - Leave Her, Johnny",
                                                        "lyric 1:05  leave her Johnny"});
    frame.position_ms += 400;
    CHECK(lines.next(frame).empty());
    // Between two lines there is nothing to print.
    frame.mode = lyrics::StageMode::kGap;
    CHECK(lines.next(frame).empty());

    frame.mode = lyrics::StageMode::kLine;
    frame.line_number = 3;
    frame.duet = true;
    frame.second_singer = "Bosun";
    frame.current = {.text = "for the voyage", .singer = lyrics::Singer::kSecond};
    CHECK(lines.next(frame) == std::vector<std::string>{"lyric 1:05  Bosun: for the voyage"});
    // A seek back sings the line again.
    frame.position_ms -= 20'000;
    CHECK(lines.next(frame) == std::vector<std::string>{"lyric 0:45  Bosun: for the voyage"});

    frame.streaming = false;
    CHECK(lines.next(frame).empty());
}

TEST_CASE("hearth player: the live view sets the words already sung apart and never wraps",
          "[hearth][player][lyrics]") {
    LyricFrame frame = sung_frame();
    CHECK(hp::lyric_rows(frame, 79) ==
          std::vector<std::string>{
              "1:05 / 3:00  \x1b[1mTrad. - Leave Her, Johnny\x1b[0m",
              "\x1b[2m  the line before\x1b[0m",
              "\x1b[1m> \x1b[0m\x1b[1;36mleave \x1b[0m\x1b[1;36mher \x1b[0m\x1b[1mJohnny\x1b[0m",
              "  the next line", "  and the one after"});
    // Characters are counted, not bytes, and what a server sends cannot steer the console.
    frame.after = {{.text = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D"}, {.text = "\x1b[2Jgone\x07"}};
    const std::vector<std::string> narrow = hp::lyric_rows(frame, 5);
    REQUIRE(narrow.size() == 5);
    CHECK(narrow[3] == "  \xD7\xA9\xD7\x9C\xD7\x95");
    CHECK(narrow[4] == "  [2J");

    frame.mode = lyrics::StageMode::kGap;
    frame.instrumental = true;
    frame.count_in = 3;
    CHECK(hp::lyric_rows(frame, 79)[2] == "  * * * ");
    frame.mode = lyrics::StageMode::kNoLyrics;
    CHECK(hp::lyric_rows(frame, 79).empty());
}

// Run in the background or by a script, the program has a standard input that is closed. That is
// not a command to stop: --run-for says how long it runs.
TEST_CASE("hearth-player: --run-for runs for its time when standard input is closed",
          "[hearth][player][cli]") {
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} /
                             ("hearth_player_run_for_" + iclforge::test::platform::process_id());
    fs::remove_all(scratch);
    fs::create_directories(scratch);
    // An empty file reads as a closed input on every platform.
    { const std::ofstream nothing(scratch / "nothing"); }
    const std::string log = (scratch / "player.log").string();
    const std::string command = quoted(ICLFORGE_HEARTH_PLAYER_EXE) +
                                " --device null --layout 2.0 --address 127.0.0.1 --port 0 --no-mdns"
                                " --run-for 2 --state " +
                                quoted((scratch / "state").string()) + " < " +
                                quoted((scratch / "nothing").string()) + " > " + quoted(log) +
                                " 2>&1";
    const auto began = std::chrono::steady_clock::now();
    const int status = iclforge::test::platform::run_shell(command);
    const auto ran = std::chrono::steady_clock::now() - began;
    std::ifstream said(log);
    INFO(std::string((std::istreambuf_iterator<char>(said)), std::istreambuf_iterator<char>()));
    CHECK(status == 0);
    CHECK(ran >= 2s);
}
