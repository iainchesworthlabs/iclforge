#include "profiling.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#include "platform/environment.hpp"
#include "profiling_default.hpp"

namespace iclforge::profiling {
namespace {

constexpr std::uint32_t kMaxWaitSeconds = 3600;

[[nodiscard]] std::optional<std::uint32_t> parse_number(std::string_view text, std::uint32_t most) {
    std::uint32_t value = 0;
    const char* const end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || stop != end || value > most) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::optional<std::uint16_t> parse_port(std::string_view text) {
    const auto value = parse_number(text, 65535);
    if (!value || *value == 0) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(*value);
}

// True when `argument` is a correct profiling option.
[[nodiscard]] bool take_argument(std::string_view argument, Request& request) {
    if (argument == "--no-profile") {
        request.on = false;
        request.asked = false;
        return true;
    }
    Request next = request;
    next.on = true;
    next.asked = true;
    if (argument == "--profile-remote") {
        next.options.allow_remote = true;
    } else if (argument.starts_with("--profile-wait=")) {
        const auto seconds = parse_number(argument.substr(argument.find('=') + 1), kMaxWaitSeconds);
        if (!seconds) {
            return false;
        }
        next.wait = std::chrono::seconds{*seconds};
    } else if (argument.starts_with("--profile=")) {
        const auto port = parse_port(argument.substr(argument.find('=') + 1));
        if (!port) {
            return false;
        }
        next.options.port = *port;
    } else if (argument != "--profile") {
        return false;
    }
    request = next;
    return true;
}

void wait_for_profiler(std::chrono::seconds most) {
    const auto deadline = std::chrono::steady_clock::now() + most;
    while (!status().connected && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
}

void say(std::string_view prefix, std::string_view text) {
    std::fprintf(stderr, "%.*s%.*s\n", static_cast<int>(prefix.size()), prefix.data(),
                 static_cast<int>(text.size()), text.data());
}

}  // namespace

Request request_from_environment() {
    Request request;
    request.on = kOnByDefault;
    if (const auto value = platform::read_environment("ICLFORGE_PROFILE")) {
        if (*value == "1") {
            request.on = true;
            request.asked = true;
        } else if (*value == "0") {
            request.on = false;
        }
    }
    if (const auto value = platform::read_environment("ICLFORGE_PROFILE_PORT")) {
        request.options.port = parse_port(*value).value_or(0);
    }
    if (const auto value = platform::read_environment("ICLFORGE_PROFILE_REMOTE")) {
        request.options.allow_remote = *value == "1";
    }
    if (const auto value = platform::read_environment("ICLFORGE_PROFILE_WAIT")) {
        request.wait = std::chrono::seconds{parse_number(*value, kMaxWaitSeconds).value_or(0)};
    }
    return request;
}

std::string_view take_arguments(int& argc, char** argv, Request& request) {
    std::string_view refused;
    int kept = std::min(argc, 1);
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument{argv[i]};
        if (!argument.starts_with("--profile") && argument != "--no-profile") {
            argv[kept++] = argv[i];
        } else if (!take_argument(argument, request) && refused.empty()) {
            refused = argument;
        }
    }
    if (kept < argc) {
        argv[kept] = nullptr;
    }
    argc = kept;
    return refused;
}

std::string_view usage() noexcept {
    return "  --profile[=PORT]    let a Tracy profiler on this computer connect (ICLFORGE_PROFILE=1)\n"
           "  --profile-remote    also let one on another computer connect\n"
           "  --profile-wait=SEC  wait up to SEC seconds for the profiler before the work starts\n"
           "  --no-profile        do not start it, also where the build starts it by default\n";
}

std::string describe(const Status& status) {
    const std::string where = (status.remote ? "every network address, port " : "127.0.0.1, port ") +
                              std::to_string(status.port);
    switch (status.state) {
        case State::kNotBuilt:
            return "this build has no profiler in it";
        case State::kOff:
            return "off";
        case State::kOn:
            return (status.connected ? "a profiler is connected on " : "ready for a profiler on ") +
                   where;
        case State::kPaused:
            return "paused; " + where + " stays open until the program ends";
    }
    return {};
}

std::string_view describe(Error error) noexcept {
    switch (error) {
        case Error::kNotBuilt:
            return "this build has no profiler in it";
        case Error::kPortTaken:
            return "another program uses the port";
        case Error::kAlreadyLocal:
            return "the port is already open for this computer only; start the program again";
        case Error::kEnvironment:
            return "the settings for the profiler could not be written";
    }
    return {};
}

Session::Session(int& argc, char** argv) {
    prepare();
    Request request = request_from_environment();
    if (const std::string_view refused = take_arguments(argc, argv, request); !refused.empty()) {
        say("error: not a correct profiling option: ", refused);
        ok_ = false;
        return;
    }
    if (!request.on) {
        return;
    }
    const auto result = turn_on(request.options);
    if (!request.asked) {
        // The default of a Debug build: a program that runs twenty times at once, as the tests do,
        // is not wrong when it finds no port.
        return;
    }
    if (!result) {
        say("error: profiling: ", describe(result.error()));
        ok_ = false;
        return;
    }
    say("profiling: ", describe(*result));
    if (request.wait.count() > 0) {
        wait_for_profiler(request.wait);
    }
}

Session::~Session() { finish(); }

}  // namespace iclforge::profiling
