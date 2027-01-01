#pragma once

// Zone macros, the variant a program can switch on at run time. CMake selects this directory, not
// its profiling-tracy_disabled sibling, when ICLFORGE_ENABLE_TRACY is on (cmake/Tracy.cmake); there
// is no #ifdef, per the project's isolation rule (tools/checks/check_platform_macros.ps1).
//
// Nothing here names Tracy. A zone asks one pointer, profiling_hooks, whether anyone listens. It is
// null until a program installs its own functions there, which apps/shared/profiling does when the
// user switches profiling on. So the libraries have no dependency on Tracy, and another program that
// links them gets none: only our own programs link the client. Off, a zone costs one relaxed load
// and one branch when it opens, and one branch when it closes.
//
// Internal, not installed. profiling_hooks is an inline variable with hidden visibility, so a shared
// library has a copy of its own, which nothing sets: our programs link the codecs statically.

#include <atomic>
#include <cstdint>

namespace iclforge::inline v1::base::detail {

// Where a zone is in the source. The layout is that of tracy::SourceLocationData, which
// apps/shared/profiling/src/tracy/control.cpp checks.
struct ZoneSite {
    const char* name;
    const char* function;
    const char* file;
    std::uint32_t line;
    std::uint32_t color;
};

// What begin() gives and end() takes back.
struct ZoneToken {
    std::uint64_t connection = 0;
    std::uint32_t id = 0;
    std::int16_t shard = -1;
    bool sent = false;
};

struct ProfilingHooks {
    ZoneToken (*begin)(const ZoneSite* site) noexcept;
    void (*end)(const ZoneToken& token) noexcept;
    // A null name is the main frame.
    void (*frame)(const char* name) noexcept;
};

// The table it points to must live as long as the program does.
inline std::atomic<const ProfilingHooks*> profiling_hooks{nullptr};

// For a span that is not one C++ scope: ICLFORGE_ZONE_BEGIN and ICLFORGE_ZONE_END.
struct ManualZone {
    explicit ManualZone(const ZoneSite* site) noexcept
        : hooks{profiling_hooks.load(std::memory_order_relaxed)} {
        if (hooks != nullptr) [[unlikely]] {
            token = hooks->begin(site);
        }
    }

    void end() const noexcept {
        if (hooks != nullptr) [[unlikely]] {
            hooks->end(token);
        }
    }

    const ProfilingHooks* hooks;
    ZoneToken token;
};

class ScopedZone {
public:
    explicit ScopedZone(const ZoneSite* site) noexcept : zone_{site} {}
    ~ScopedZone() { zone_.end(); }
    ScopedZone(const ScopedZone&) = delete;
    ScopedZone& operator=(const ScopedZone&) = delete;
    ScopedZone(ScopedZone&&) = delete;
    ScopedZone& operator=(ScopedZone&&) = delete;

private:
    ManualZone zone_;
};

inline void mark_frame(const char* name) noexcept {
    if (const auto* hooks = profiling_hooks.load(std::memory_order_relaxed); hooks != nullptr) {
        hooks->frame(name);
    }
}

}  // namespace iclforge::inline v1::base::detail

// Not in a member template of an exported class: the zone's site has the visibility of its function,
// so a shared library would export it.
#define ICLFORGE_ZONE_JOIN_2(a, b) a##b
#define ICLFORGE_ZONE_JOIN(a, b) ICLFORGE_ZONE_JOIN_2(a, b)
#define ICLFORGE_ZONE_SITE(var, name)                                          \
    static constexpr ::iclforge::base::detail::ZoneSite var {                  \
        name, static_cast<const char*>(__func__), __FILE__, __LINE__, 0        \
    }

#define ICLFORGE_ZONE_SCOPED_N(name)                                           \
    ICLFORGE_ZONE_SITE(ICLFORGE_ZONE_JOIN(iclforge_zone_site_, __LINE__), name); \
    const ::iclforge::base::detail::ScopedZone ICLFORGE_ZONE_JOIN(             \
        iclforge_zone_, __LINE__) {                                            \
        &ICLFORGE_ZONE_JOIN(iclforge_zone_site_, __LINE__)                     \
    }
#define ICLFORGE_ZONE_SCOPED() ICLFORGE_ZONE_SCOPED_N(nullptr)
// Manual (non-lexically-scoped) begin/end pair, for marking a span that does
// not correspond to a single C++ scope - e.g. one numbered "section" inside
// an existing, already-large function this profiling pass does not want to
// restructure into nested blocks just to give each section its own scope.
// `var` names the local these two calls share.
#define ICLFORGE_ZONE_BEGIN(var, name)                                         \
    ICLFORGE_ZONE_SITE(ICLFORGE_ZONE_JOIN(var, _site), name);                  \
    const ::iclforge::base::detail::ManualZone var { &ICLFORGE_ZONE_JOIN(var, _site) }
#define ICLFORGE_ZONE_END(var) (var).end()
// One per real-time frame, for the frame view.
#define ICLFORGE_FRAME_MARK() ::iclforge::base::detail::mark_frame(nullptr)
// A second, independent frame view alongside the default one - for a
// real-time cadence that is not "the" main loop (e.g. Qt Quick's render
// frames in an app whose own primary loop, like Crucible's audio frame,
// already marks the default/unnamed set - two unrelated cadences on one
// frame set would interleave into a single meaningless graph).
#define ICLFORGE_FRAME_MARK_NAMED(name) ::iclforge::base::detail::mark_frame(name)
