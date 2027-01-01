# ---------------------------------------------------------------------------
# iclforge-app-profiling-tests - the user's switch for the Tracy profiler
# (cmake/IclforgeTests.cmake): what the command line and the environment ask for, that nothing
# starts until it is asked for, and which address it listens on.
# ---------------------------------------------------------------------------
iclforge_add_test_binary(iclforge-app-profiling-tests PROJECT app-profiling SOURCES
    test_profiling.cpp)
target_include_directories(iclforge-app-profiling-tests PRIVATE "${ICLFORGE_PROFILING_INCLUDE_DIR}")
target_link_libraries(iclforge-app-profiling-tests PRIVATE iclforge::app_profiling)
if(ICLFORGE_ENABLE_TRACY)
    target_sources(iclforge-app-profiling-tests PRIVATE test_tracy_control.cpp)
    target_link_libraries(iclforge-app-profiling-tests PRIVATE iclforge::tracy)
endif()
