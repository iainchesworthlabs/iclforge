// The switch in a build that has Tracy's client (ICLFORGE_ENABLE_TRACY). The client is built with
// TRACY_MANUAL_LIFETIME, TRACY_ON_DEMAND and TRACY_NO_BROADCAST (cmake/vcpkg/ports/tracy).
#include "profiling.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include <tracy/Tracy.hpp>
#include <tracy/TracyC.h>

#include "iclforge/base/detail/profiling.hpp"
#include "platform/environment.hpp"

namespace iclforge::profiling {
namespace {

using base::detail::ProfilingHooks;
using base::detail::ZoneSite;
using base::detail::ZoneToken;

// begin_zone() hands a ZoneSite to Tracy as its own type.
static_assert(sizeof(ZoneSite) == sizeof(___tracy_source_location_data));
static_assert(offsetof(ZoneSite, name) == offsetof(___tracy_source_location_data, name));
static_assert(offsetof(ZoneSite, function) == offsetof(___tracy_source_location_data, function));
static_assert(offsetof(ZoneSite, file) == offsetof(___tracy_source_location_data, file));
static_assert(offsetof(ZoneSite, line) == offsetof(___tracy_source_location_data, line));
static_assert(offsetof(ZoneSite, color) == offsetof(___tracy_source_location_data, color));

// How many zones are open, so that finish() never frees the client below a thread that still uses
// it. In sixteen counters, each on its own cache line, so that the threads do not share one.
constexpr std::size_t kShardCount = 16;
constexpr std::size_t kCacheLine = 64;

struct Shard {
    std::atomic<std::int32_t> open{0};
    std::array<std::byte, kCacheLine - sizeof(std::atomic<std::int32_t>)> padding{};
};

std::array<Shard, kShardCount> shards;
std::atomic<bool> recording{false};

std::mutex control;
// Under `control`, and atomic for status(), which does not take it.
std::atomic<bool> started{false};
std::atomic<bool> finished{false};
std::atomic<bool> remote{false};

[[nodiscard]] std::size_t this_shard() noexcept {
    thread_local const std::size_t shard =
        std::hash<std::thread::id>{}(std::this_thread::get_id()) % kShardCount;
    return shard;
}

// True when Tracy may be called; leave() must follow.
[[nodiscard]] bool enter(std::size_t shard) noexcept {
    shards[shard].open.fetch_add(1, std::memory_order_seq_cst);
    if (recording.load(std::memory_order_seq_cst)) {
        return true;
    }
    shards[shard].open.fetch_sub(1, std::memory_order_release);
    return false;
}

void leave(std::size_t shard) noexcept {
    shards[shard].open.fetch_sub(1, std::memory_order_release);
}

ZoneToken begin_zone(const ZoneSite* site) noexcept {
    const std::size_t shard = this_shard();
    if (!enter(shard)) {
        return {};
    }
    const TracyCZoneCtx zone = ___tracy_emit_zone_begin(
        reinterpret_cast<const ___tracy_source_location_data*>(site), 1);
    return {.connection = zone.connectionId,
            .id = zone.id,
            .shard = static_cast<std::int16_t>(shard),
            .sent = zone.active != 0};
}

void end_zone(const ZoneToken& token) noexcept {
    if (token.shard < 0) {
        return;
    }
    if (token.sent) {
        ___tracy_emit_zone_end({.id = token.id, .active = 1, .connectionId = token.connection});
    }
    leave(static_cast<std::size_t>(token.shard));
}

void mark_frame(const char* name) noexcept {
    const std::size_t shard = this_shard();
    if (enter(shard)) {
        ___tracy_emit_frame_mark(name);
        leave(shard);
    }
}

constexpr ProfilingHooks kTracyHooks{.begin = begin_zone, .end = end_zone, .frame = mark_frame};

// Tracy reads these when it opens its socket. IPv4 alone for a local one, because the profiler
// program connects to 127.0.0.1 and not to ::1. A value that is there already is not written again.
[[nodiscard]] bool configure(const Options& options) {
    const auto set = [](const char* name, const std::string& value) {
        return platform::read_environment(name) == value ||
               platform::write_environment(name, value.c_str());
    };
    const char* const local = options.allow_remote ? "0" : "1";
    return set("TRACY_ONLY_LOCALHOST", local) && set("TRACY_ONLY_IPV4", local) &&
           set("TRACY_PORT", std::to_string(options.port));
}

// The client opens its socket on its own thread, after it has measured the clock.
[[nodiscard]] bool wait_until_listening() {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (TracyPort == 0) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    return true;
}

}  // namespace

void prepare() noexcept {
    try {
        // turn_on() tries again, and reports it.
        static_cast<void>(configure({}));
    } catch (...) {  // no memory for a name of some characters
    }
}

Status status() noexcept {
    const std::size_t shard = this_shard();
    if (enter(shard)) {
        const Status result{.state = State::kOn,
                            .port = static_cast<std::uint16_t>(TracyPort),
                            .remote = remote.load(std::memory_order_relaxed),
                            .connected = TracyIsConnected};
        leave(shard);
        return result;
    }
    if (!started.load(std::memory_order_acquire) || finished.load(std::memory_order_acquire)) {
        return {};
    }
    const std::scoped_lock lock{control};
    if (finished.load(std::memory_order_relaxed)) {
        return {};
    }
    return {.state = State::kPaused,
            .port = static_cast<std::uint16_t>(TracyPort),
            .remote = remote.load(std::memory_order_relaxed),
            .connected = false};
}

std::expected<Status, Error> turn_on(const Options& options) {
    {
        const std::scoped_lock lock{control};
        if (finished.load(std::memory_order_relaxed)) {
            return std::unexpected{Error::kNotBuilt};
        }
        if (!started.load(std::memory_order_relaxed)) {
            if (!configure(options)) {
                return std::unexpected{Error::kEnvironment};
            }
            tracy::StartupProfiler();
            if (!wait_until_listening()) {
                // No zone has reached the client yet, so it can go again.
                tracy::ShutdownProfiler();
                return std::unexpected{Error::kPortTaken};
            }
            remote.store(options.allow_remote, std::memory_order_relaxed);
            started.store(true, std::memory_order_release);
        } else if (options.allow_remote && !remote.load(std::memory_order_relaxed)) {
            return std::unexpected{Error::kAlreadyLocal};
        }
        recording.store(true, std::memory_order_seq_cst);
        base::detail::profiling_hooks.store(&kTracyHooks, std::memory_order_release);
    }
    return status();
}

void turn_off() noexcept {
    base::detail::profiling_hooks.store(nullptr, std::memory_order_release);
    recording.store(false, std::memory_order_seq_cst);
}

void finish() noexcept {
    turn_off();
    const std::scoped_lock lock{control};
    if (!started.load(std::memory_order_relaxed) || finished.load(std::memory_order_relaxed)) {
        return;
    }
    // A thread that never leaves its zone keeps the client alive: the process is about to end, and
    // that is better than memory freed below it.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    for (const Shard& shard : shards) {
        while (shard.open.load(std::memory_order_seq_cst) != 0) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
    }
    finished.store(true, std::memory_order_release);
    tracy::ShutdownProfiler();
}

}  // namespace iclforge::profiling
