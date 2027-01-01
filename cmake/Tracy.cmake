# ---------------------------------------------------------------------------
# Tracy.cmake
#
# ICLFORGE_ENABLE_TRACY puts the Tracy profiler in the build. It is compiled in, and runs only when
# the user turns it on (docs/profiling.md): a program starts no thread and opens no port before that.
#
# On, two things change. The zones in the libraries and the programs become a test of one pointer
# (libs/base/variants/profiling-hooks, chosen over its profiling-tracy_disabled sibling by an include
# directory, not an #ifdef). And iclforge::app_profiling (apps/shared/profiling), which sets that
# pointer, links Tracy's client through the INTERFACE target iclforge::tracy that this file defines.
# Nothing else links iclforge::tracy: an installed library never needs Tracy.
#
# The default follows vcpkg's manifest feature "profiling", which CMakePresets.json's core preset
# selects, so the presets have it and a build without them does not need Tracy. It is off, whatever
# the feature says, where Tracy does not work or spoils the result: with a sanitizer, with coverage,
# with the fuzzers, in the minimum-footprint profiles, on Android and in the browser.
#
# The client and the profiler program that reads it must have the same version, 0.15.1 now, from
# cmake/vcpkg/ports/tracy.
# ---------------------------------------------------------------------------

set(_iclforge_tracy_default OFF)
if("profiling" IN_LIST VCPKG_MANIFEST_FEATURES
   AND NOT ICLFORGE_SANITIZERS
   AND NOT ICLFORGE_ENABLE_COVERAGE
   AND NOT ICLFORGE_BUILD_FUZZERS
   AND NOT ICLFORGE_MINIMAL_DECODER
   AND NOT ICLFORGE_MINIMAL_ENCODER
   AND NOT ANDROID
   AND NOT EMSCRIPTEN)
    set(_iclforge_tracy_default ON)
endif()
option(ICLFORGE_ENABLE_TRACY "Build the Tracy profiler in; the user turns it on" ${_iclforge_tracy_default})
if(_iclforge_tracy_default AND NOT ICLFORGE_ENABLE_TRACY)
    # A build directory from before the option followed the feature keeps OFF in its cache.
    message(WARNING
        "The vcpkg feature \"profiling\" is on, but ICLFORGE_ENABLE_TRACY is OFF, so the programs have "
        "no Tracy profiler in them. An old build directory can have the value in its cache: configure "
        "with -DICLFORGE_ENABLE_TRACY=ON. To build without Tracy and without this warning, leave "
        "\"profiling\" out of VCPKG_MANIFEST_FEATURES.")
endif()
unset(_iclforge_tracy_default)

if(ICLFORGE_ENABLE_TRACY AND ICLFORGE_SANITIZERS)
    message(FATAL_ERROR
        "ICLFORGE_SANITIZERS='${ICLFORGE_SANITIZERS}' and ICLFORGE_ENABLE_TRACY cannot both be on. "
        "Use separate build directories.")
endif()

add_library(iclforge_tracy INTERFACE)
add_library(iclforge::tracy ALIAS iclforge_tracy)

if(ICLFORGE_ENABLE_TRACY)
    find_package(Tracy CONFIG REQUIRED)
    # A Tracy from elsewhere than our overlay port can lack these. The programs then end on a
    # processor without an invariant TSC, or send the user's files to a profiler that asks.
    get_target_property(_iclforge_tracy_definitions Tracy::TracyClient INTERFACE_COMPILE_DEFINITIONS)
    foreach(definition TRACY_MANUAL_LIFETIME TRACY_NO_BROADCAST TRACY_NO_CODE_TRANSFER
                       TRACY_ON_DEMAND TRACY_TIMER_FALLBACK)
        if(NOT definition IN_LIST _iclforge_tracy_definitions)
            message(FATAL_ERROR
                "The Tracy package in '${Tracy_DIR}' was built without ${definition}. Use the port in "
                "cmake/vcpkg/ports/tracy, with the features that vcpkg.json gives for \"profiling\".")
        endif()
    endforeach()
    unset(_iclforge_tracy_definitions)
    target_link_libraries(iclforge_tracy INTERFACE Tracy::TracyClient)
endif()
