// hearth-player: a Sendspin player that plays through this computer's speakers (docs/hearth/player.md).

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "iclforge/base/crypto/x509.hpp"
#include "hearth_player.hpp"
#include "iclforge/base/number_parse.hpp"
#include "iclforge/sendspin/firewall.hpp"
#include "lyric_console.hpp"
#include "platform/computer.hpp"
#include "profiling.hpp"

namespace {

namespace player = iclforge::hearth::player;
using namespace std::chrono_literals;

constexpr std::string_view kUsage = R"(usage: hearth-player [options]

A Sendspin player for this computer. AC-3, E-AC-3 (Dolby Atmos objects included), AC-4 and TrueHD
arrive undecoded over _iclforge_player@v1 and are decoded here and rendered to the speakers; PCM,
FLAC and Opus arrive over player@v1. All play through the output device.

  --list-devices         print the output devices and exit
  --device ID            the output device (default: the default endpoint); "null" plays to
                         nowhere, in real time
  --layout LAYOUT        the speakers to render to: 2.0 (default), 5.1, 7.1.4 and the like, a list
                         such as "L R C lfe Ls Rs", or auto for the ones the device says it has
  --gain-db DB           gain on everything played, zero or below (default 0)
  --name NAME            the name servers show (default hearth-pc-<computer name>)
  --address ADDRESS      the address to listen on (default 0.0.0.0; 127.0.0.1 for this computer
                         only, which Windows never asks the firewall about)
  --port PORT            the port to listen on (default 8928; 0 for any)
  --state DIRECTORY      identity, pairing PSK and pairing records (default: hearth-player
                         under the user's application data)
  --pair METHOD          the pairing code offered: dynamic (default, printed here), static or
                         none; the pairing token is always offered
  --static-code DIGITS   the eight-digit code for --pair static
  --unpaired-access      admit servers that have not paired
  --no-mdns              do not advertise _sendspin._tcp
  --mdns-interface ADDR  advertise on this IPv4 interface only; repeatable
  --status SECONDS       print a status line this often while a stream plays (default 2; 0 for
                         none)
  --lyrics MODE          the words of a song that comes with them: lines (default; each line as it
                         is sung), live (a view that follows the words, on a terminal) or off
  --run-for SECONDS      exit after this long instead of waiting for 'quit'

Commands on standard input: window (open a pairing window: a server can pair by a code for the next
five minutes, and what servers send is not played), cancel (close it), status, quit.
)";

// A line can hold a name or an error that a server on the network sent, so it is escaped: it cannot
// move the cursor or begin a line of its own.
class ConsoleLog final : public player::PlayerLog {
   public:
    void line(std::string_view text) override {
        const std::lock_guard lock(mutex_);
        erase();
        std::cout << iclforge::base::crypto::escape_text(text) << "\n";
        draw();
    }

    // The rows of the live lyrics, kept under whatever is printed. An empty list takes them away.
    void view(std::vector<std::string> rows) {
        const std::lock_guard lock(mutex_);
        if (rows == rows_) {
            return;
        }
        erase();
        rows_ = std::move(rows);
        draw();
    }

   private:
    // Back to the first row of the view, clearing from there on.
    void erase() {
        if (!rows_.empty()) {
            std::cout << "\x1b[" << rows_.size() << "F\x1b[J";
        }
    }
    void draw() {
        for (const std::string& row : rows_) {
            std::cout << row << "\n";
        }
        std::cout.flush();
    }

    std::mutex mutex_;
    std::vector<std::string> rows_;
};

enum class LyricMode { kOff, kLines, kLive };

// The most characters a row of the live lyrics has: the width of a terminal nobody has changed.
constexpr std::size_t kColumns = 79;

[[nodiscard]] std::optional<std::uint16_t> parse_number(std::string_view text) {
    unsigned value = 0;
    if (text.empty() || text.size() > 5) {
        return std::nullopt;
    }
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = (value * 10) + static_cast<unsigned>(c - '0');
    }
    if (value > 65535) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(value);
}

}  // namespace

int main(int argc, char** argv) {
    // The elevated relaunch for a Windows Firewall rule (libs/sendspin/firewall.hpp).
    iclforge::sendspin::firewall::maybe_run_as_firewall_helper_and_exit(argc, argv);

    // Before the arguments are read: it takes its own out of them. It ends after everything below.
    const iclforge::profiling::Session profiling{argc, argv};
    if (!profiling.ok()) {
        return EXIT_FAILURE;
    }

    player::PlayerOptions options;
    options.state_directory = player::default_state_directory();
    std::optional<std::chrono::seconds> run_for;
    std::chrono::seconds status_every = 2s;
    LyricMode lyric_mode = LyricMode::kLines;

    const std::vector<std::string_view> arguments(argv + 1, argv + argc);
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string_view argument = arguments[i];
        if (argument == "--help" || argument == "-h") {
            std::cout << kUsage << "\nTo profile it (Tracy 0.15.1):\n" << iclforge::profiling::usage();
            return EXIT_SUCCESS;
        }
        if (argument == "--list-devices") {
            const std::vector<player::DeviceEntry> devices = player::list_devices();
            if (devices.empty()) {
                std::cout << "no output devices\n";
            }
            for (const player::DeviceEntry& device : devices) {
                std::cout << (device.is_default ? "* " : "  ") << device.id << "  " << device.name;
                if (!device.layout.empty()) {
                    std::cout << " (" << device.layout << ")";
                } else if (device.channels != 0) {
                    std::cout << " (" << device.channels << " channels)";
                }
                std::cout << "\n";
            }
            return EXIT_SUCCESS;
        }
        if (argument == "--unpaired-access") {
            options.unpaired_access = true;
            continue;
        }
        if (argument == "--no-mdns") {
            options.advertise = false;
            continue;
        }
        if (i + 1 >= arguments.size()) {
            std::cerr << "unknown option or missing value: " << argument << "\n\n" << kUsage;
            return EXIT_FAILURE;
        }
        const std::string_view value = arguments[++i];
        if (argument == "--device") {
            options.device = value;
        } else if (argument == "--gain-db") {
            const auto gain = iclforge::base::parse_double(value);
            if (!gain || gain->value > 0.0) {
                std::cerr << "--gain-db takes a number of dB, zero or below\n";
                return EXIT_FAILURE;
            }
            options.gain_db = gain->value;
        } else if (argument == "--layout") {
            options.layout = value;
        } else if (argument == "--lyrics") {
            if (value == "lines") {
                lyric_mode = LyricMode::kLines;
            } else if (value == "live") {
                lyric_mode = LyricMode::kLive;
            } else if (value == "off") {
                lyric_mode = LyricMode::kOff;
            } else {
                std::cerr << "--lyrics takes lines, live or off\n";
                return EXIT_FAILURE;
            }
        } else if (argument == "--name") {
            options.name = value;
        } else if (argument == "--address") {
            options.address = value;
        } else if (argument == "--port") {
            const std::optional<std::uint16_t> port = parse_number(value);
            if (!port) {
                std::cerr << "--port takes a number from 0 to 65535\n";
                return EXIT_FAILURE;
            }
            options.port = *port;
        } else if (argument == "--state") {
            options.state_directory = std::filesystem::path(value);
        } else if (argument == "--pair") {
            if (value == "dynamic") {
                options.code_method = player::CodeMethod::kDynamic;
            } else if (value == "static") {
                options.code_method = player::CodeMethod::kStatic;
            } else if (value == "none") {
                options.code_method = player::CodeMethod::kNone;
            } else {
                std::cerr << "--pair takes dynamic, static or none\n";
                return EXIT_FAILURE;
            }
        } else if (argument == "--static-code") {
            options.static_code = value;
        } else if (argument == "--mdns-interface") {
            options.mdns_interfaces.emplace_back(value);
        } else if (argument == "--status") {
            const std::optional<std::uint16_t> seconds = parse_number(value);
            if (!seconds) {
                std::cerr << "--status takes a number of seconds\n";
                return EXIT_FAILURE;
            }
            status_every = std::chrono::seconds(*seconds);
        } else if (argument == "--run-for") {
            const std::optional<std::uint16_t> seconds = parse_number(value);
            if (!seconds) {
                std::cerr << "--run-for takes a number of seconds up to 65535\n";
                return EXIT_FAILURE;
            }
            run_for = std::chrono::seconds(*seconds);
        } else {
            std::cerr << "unknown option " << argument << "\n\n" << kUsage;
            return EXIT_FAILURE;
        }
    }
    if (options.name.empty()) {
        options.name = player::default_player_name();
    }
    options.pairing_gesture = "In the hearth-player console, type window and press Enter.";

    if (lyric_mode == LyricMode::kOff) {
        options.lyrics_max_bytes = 0;
    }
    if (!player::platform::prepare_console() && lyric_mode == LyricMode::kLive) {
        // A file or a pipe takes the lines and not a view drawn over itself.
        lyric_mode = LyricMode::kLines;
    }

    ConsoleLog log;
    auto started = player::Player::start(options, log);
    if (!started) {
        std::cerr << "hearth-player: " << iclforge::base::crypto::escape_text(started.error()) << "\n";
        return EXIT_FAILURE;
    }
    player::Player& hearth = **started;
    log.line("listening on " + options.address + ":" + std::to_string(hearth.port()) + " as \"" + options.name + "\"");
    log.line("rendering to " + hearth.layout());
    log.line("client_id " + hearth.client_id());
    log.line("pairing token " + hearth.pairing_token());

    std::atomic<bool> quit{false};
    std::thread reader([&] {
        std::string command;
        while (std::getline(std::cin, command)) {
            if (command == "quit" || command == "exit") {
                quit = true;
                return;
            }
            if (command == "window") {
                hearth.open_window();
            } else if (command == "cancel") {
                hearth.cancel_pairing();
            } else if (command == "status") {
                log.line(hearth.status_line());
            } else if (!command.empty()) {
                log.line("commands: window, cancel, status, quit");
            }
        }
        // Standard input closed, as it is when run in the background: keep playing until the time
        // that --run-for gives is up, or until killed.
    });
    reader.detach();

    const auto began = std::chrono::steady_clock::now();
    auto last_state = hearth.status().state;
    auto last_printed = began;
    player::LyricLines lyric_lines;
    while (!quit.load()) {
        std::this_thread::sleep_for(50ms);
        const auto now = std::chrono::steady_clock::now();
        if (run_for && now - began >= *run_for) {
            break;
        }
        const player::PlayerStatus status = hearth.status();
        const bool playing = status.state == "playing";
        if (status_every.count() > 0 && ((playing && now - last_printed >= status_every) || status.state != last_state)) {
            log.line(hearth.status_line());
            last_printed = now;
        }
        last_state = status.state;
        if (lyric_mode == LyricMode::kLines) {
            for (const std::string& line : lyric_lines.next(hearth.lyric_frame())) {
                log.line(line);
            }
        } else if (lyric_mode == LyricMode::kLive) {
            log.view(player::lyric_rows(hearth.lyric_frame(), kColumns));
        }
    }
    log.view({});
    log.line("final: " + hearth.status_line());
    return EXIT_SUCCESS;
}
