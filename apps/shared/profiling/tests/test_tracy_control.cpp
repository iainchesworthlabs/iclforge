// The switch with Tracy's client in the build. One case: the client starts once in a process, and
// ctest gives each case a process of its own.
#include <catch2/catch_test_macros.hpp>

#include "iclforge/base/detail/profiling.hpp"
#include "profiling.hpp"

#include <tracy/Tracy.hpp>

namespace profiling = iclforge::profiling;
using iclforge::base::detail::profiling_hooks;

TEST_CASE("profiling is off until it is turned on, then listens on this computer only",
          "[profiling]") {
    // Nothing has started: no client, and so no thread and no port.
    REQUIRE(profiling::status().state == profiling::State::kOff);
    REQUIRE_FALSE(tracy::IsProfilerStarted());
    REQUIRE(profiling_hooks.load() == nullptr);
    { ICLFORGE_ZONE_SCOPED_N("off"); }

    const auto on = profiling::turn_on();
    REQUIRE(on.has_value());
    CHECK(on->state == profiling::State::kOn);
    CHECK(on->port != 0);
    CHECK_FALSE(on->remote);
    CHECK_FALSE(on->connected);
    CHECK(tracy::IsProfilerStarted());
    CHECK(profiling_hooks.load() != nullptr);

    // A zone that is open when profiling goes off must still close.
    {
        ICLFORGE_ZONE_SCOPED_N("across the switch");
        profiling::turn_off();
    }
    CHECK(profiling_hooks.load() == nullptr);
    CHECK(profiling::status().state == profiling::State::kPaused);
    CHECK(profiling::status().port == on->port);

    // The socket is open for this computer, and nothing can widen it.
    const auto wider = profiling::turn_on({.allow_remote = true});
    REQUIRE_FALSE(wider.has_value());
    CHECK(wider.error() == profiling::Error::kAlreadyLocal);

    const auto again = profiling::turn_on();
    REQUIRE(again.has_value());
    CHECK(again->port == on->port);

    profiling::finish();
    CHECK(profiling::status().state == profiling::State::kOff);
    CHECK_FALSE(profiling::turn_on().has_value());
}
