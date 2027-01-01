# ---------------------------------------------------------------------------
# iclforge::app_profiling: the user's switch for the Tracy profiler, in every program of the
# repository (src/profiling.hpp). The only target that links Tracy's client: the zones in the
# libraries call through iclforge/base/detail/profiling.hpp, which names no profiler.
#
# Internal: not installed, not packaged, and never linked by a library that is.
# ---------------------------------------------------------------------------
add_library(iclforge_app_profiling STATIC src/profiling.cpp)
add_library(iclforge::app_profiling ALIAS iclforge_app_profiling)
target_include_directories(iclforge_app_profiling
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src"
    PRIVATE "${ICLFORGE_PROFILING_INCLUDE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
target_compile_features(iclforge_app_profiling PUBLIC cxx_std_23)
target_link_libraries(iclforge_app_profiling
    PRIVATE iclforge::tracy iclforge::warnings iclforge::coverage)

file(READ src/profiling_default.hpp.in _iclforge_profiling_default)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/profiling_default.hpp"
    CONTENT "${_iclforge_profiling_default}")

if(ICLFORGE_ENABLE_TRACY)
    target_sources(iclforge_app_profiling PRIVATE src/tracy/control.cpp)
else()
    target_sources(iclforge_app_profiling PRIVATE src/absent/control.cpp)
endif()

if(WIN32)
    target_sources(iclforge_app_profiling PRIVATE src/platform/windows/environment.cpp)
    target_compile_definitions(iclforge_app_profiling PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
else()
    target_sources(iclforge_app_profiling PRIVATE src/platform/posix/environment.cpp)
endif()
