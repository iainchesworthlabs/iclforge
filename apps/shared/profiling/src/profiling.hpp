#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

// The user's switch for the Tracy profiler, in every program of this repository.
//
// The zones are in the release builds too, but nothing runs until turn_on(): no thread, no socket,
// no buffer. turn_on() starts Tracy's client and installs the functions that the zones call
// (iclforge/base/detail/profiling.hpp). The client then listens on this computer only, unless the
// user asked for more, and it sends nothing until a Tracy profiler connects. It never announces
// itself on the network.
//
// turn_off() stops the recording at once. Tracy cannot close its socket while threads that used it
// still run, so the port stays open until the program ends, and state() says kPaused.
namespace iclforge::profiling {

enum class State {
    kNotBuilt,  // this build has no profiler in it
    kOff,       // never turned on in this process
    kOn,        // recording, when a profiler is connected
    kPaused,    // turned off again: the port is open and nothing is recorded
};

struct Options {
    // 0 is the first free port from 8086, of the twenty that the profiler program looks at.
    std::uint16_t port = 0;
    // Accept a profiler on another computer. Only the first turn_on() of a process can choose it.
    bool allow_remote = false;
};

struct Status {
    State state = State::kOff;
    std::uint16_t port = 0;  // 0 until the client listens
    bool remote = false;
    bool connected = false;
};

enum class Error {
    kNotBuilt,
    kPortTaken,        // the port that was asked for, or all twenty
    kAlreadyLocal,     // allow_remote, but the socket is open for this computer only
    kEnvironment,      // the settings could not be given to Tracy, so it was not started
};

// Sets the environment that Tracy reads, for a switch that the user moves later: only a program's
// first thread may change its environment. Session calls it.
void prepare() noexcept;

[[nodiscard]] Status status() noexcept;
[[nodiscard]] std::expected<Status, Error> turn_on(const Options& options = {});
void turn_off() noexcept;

// Sends the rest of the trace to a connected profiler and ends the client. For the end of main(),
// when the program's other threads have stopped. Nothing can turn profiling on after it.
void finish() noexcept;

// What the user asked for at the start of a program.
struct Request {
    bool on = false;
    // The user named it, rather than the build's default: a program reports the address then.
    bool asked = false;
    Options options;
    // How long start() waits for a profiler, so that a short run is recorded from its first zone.
    std::chrono::seconds wait{0};
};

// The build's default (on in a Debug build, off in every other), then the environment:
// ICLFORGE_PROFILE=1 or 0, ICLFORGE_PROFILE_PORT, ICLFORGE_PROFILE_REMOTE=1 and
// ICLFORGE_PROFILE_WAIT=<seconds>.
[[nodiscard]] Request request_from_environment();

// Takes the profiling options out of the command line, so that the program's own parser never sees
// them: --profile, --profile=<port>, --profile-remote, --profile-wait=<seconds>, --no-profile. They
// win over the environment. Returns the first one that is not correct, or an empty view.
[[nodiscard]] std::string_view take_arguments(int& argc, char** argv, Request& request);

// The option lines for a program's help.
[[nodiscard]] std::string_view usage() noexcept;

// One sentence on a status or an error, in English, for a console.
[[nodiscard]] std::string describe(const Status& status);
[[nodiscard]] std::string_view describe(Error error) noexcept;

// The whole switch for a program with a console: made first in main(), it reads the environment and
// the command line, turns profiling on when asked and says on stderr where it listens. Its
// destructor calls finish().
class Session {
public:
    Session(int& argc, char** argv);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) = delete;
    Session& operator=(Session&&) = delete;

    // False when a profiling option was not correct, or profiling was asked for and did not start.
    // The reason is on stderr.
    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    bool ok_ = true;
};

}  // namespace iclforge::profiling
