# ---------------------------------------------------------------------------
# The pybind11 extension backing the `iclforge` PyPI package (Python on PyPI).
# Bound straight onto iclforge::ac3's existing C++ classes (pybind11-direct, per
# the roadmap's own dependency note) - no intermediate C API, unlike a normal
# third-party-language binding, because pybind11 talks C++ ABI directly.
#
# Included from the root CMakeLists.txt only when ICLFORGE_BUILD_PYTHON is ON
# (default OFF, see that option's own comment) - normally driven by
# bindings/python/pyproject.toml's cmake.define when scikit-build-core configures this
# tree for `pip install`/cibuildwheel, not by a developer's ordinary build.
# ---------------------------------------------------------------------------

find_package(pybind11 CONFIG REQUIRED)

pybind11_add_module(_iclforge src/iclforge_ext/bindings.cpp src/iclforge_ext/metadata.cpp)

# Deliberately not iclforge::warnings, unlike every other in-tree consumer of
# iclforge::ac3 (examples/, tests/, apps/forge/cli/src, apps/forge/gui) - that target makes this
# project's OWN warnings fatal, and pybind11's vendored headers are not this
# project's code to hold to that bar. A real external consumer wrapping
# iclforge::ac3 would not inherit iclforge::warnings either; this target is exactly
# that kind of consumer, just an in-tree one.
target_link_libraries(_iclforge PRIVATE iclforge::ac3)

# The extension's own include root, so its translation units reach each other
# by plain filename (binding_support.hpp, optional_modules.hpp) regardless of
# which {present,absent} directory they were selected from.
target_include_directories(_iclforge PRIVATE src/iclforge_ext)

# Python bindings completeness's completeness surface. Both groups are conditional on the same
# configure that built (or skipped) the libraries, so a trimmed dev build -
# codec only - still produces a working extension without them; the wheel
# build (bindings/python/pyproject.toml) turns every one of these targets ON, so a
# published wheel always carries the full surface.
#
# Each group used to be a compile definition (ICLFORGE_PY_HAVE_CONTAINERS /
# ICLFORGE_PY_HAVE_SIGNING) that bindings.cpp asked about with an #ifdef around
# three hundred lines of its module body. It is now a directory-selected
# translation unit per group, on exactly the same condition - the shape every
# other either/or in this tree uses (src/core/transform/{reference,stub}/,
# src/internal/avx2/none/, libs/ac3/tests/core/avx2/{present,absent}/) and the one
# tools/checks/check_platform_macros.ps1 exists to keep. See
# src/iclforge_ext/optional_modules.hpp for the seam itself.
if(ICLFORGE_BUILD_MATROSKA AND ICLFORGE_BUILD_MP4 AND ICLFORGE_BUILD_MPEGTS)
    target_link_libraries(_iclforge PRIVATE iclforge::containers)
    target_sources(_iclforge PRIVATE src/iclforge_ext/containers/present/containers_module.cpp)
else()
    target_sources(_iclforge PRIVATE src/iclforge_ext/containers/absent/containers_module.cpp)
endif()
if(TARGET iclforge::ac3)
    target_link_libraries(_iclforge PRIVATE iclforge::ac3)
    target_sources(_iclforge PRIVATE src/iclforge_ext/signing/present/signing_module.cpp)
else()
    target_sources(_iclforge PRIVATE src/iclforge_ext/signing/absent/signing_module.cpp)
endif()
if(TARGET iclforge::ac4)
    target_link_libraries(_iclforge PRIVATE iclforge::ac4)
    target_sources(_iclforge PRIVATE src/iclforge_ext/ac4/present/ac4_module.cpp)
else()
    target_sources(_iclforge PRIVATE src/iclforge_ext/ac4/absent/ac4_module.cpp)
endif()
# TrueHD and MLP (iclforge::truehd): probe, scan, seek, lossless decode and the TrueHD encoder. A target only when
# ICLFORGE_BUILD_TRUEHD is on, so a trimmed build without it gets the absent variant and no
# `iclforge.truehd`.
if(TARGET iclforge::truehd)
    target_link_libraries(_iclforge PRIVATE iclforge::truehd iclforge::objects)
    # truehd_atmos.hpp, header only: the Atmos encoder that the C API also compiles in.
    target_include_directories(_iclforge PRIVATE "${PROJECT_SOURCE_DIR}/libs/capi/shared")
    target_sources(_iclforge PRIVATE src/iclforge_ext/truehd/present/truehd_module.cpp)
else()
    target_sources(_iclforge PRIVATE src/iclforge_ext/truehd/absent/truehd_module.cpp)
endif()
# Timed lyrics (iclforge::lyrics, the reader Hearth, Crucible and the sink firmware use): an
# internal static library, standard library only, left out of the minimum-footprint profiles.
# Linked into the extension, which is not an installed library, so what the C API's install rules
# could not do with it (libs/capi/CMakeLists.txt) is not a problem here. It reads files through
# std::filesystem, which the Intel macOS wheels' deployment target (10.9 to 10.13) does not have
# (the root CMakeLists.txt's note on libs/lyrics), so a compiler that cannot use it builds the
# extension without the submodule, as a build without the library does.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles(
    "#include <filesystem>
     int main() { const std::filesystem::path p{\"a\"}; return static_cast<int>(p.string().size()); }"
    ICLFORGE_HAS_STD_FILESYSTEM)
if(TARGET iclforge::lyrics AND ICLFORGE_HAS_STD_FILESYSTEM)
    target_link_libraries(_iclforge PRIVATE iclforge::lyrics)
    target_sources(_iclforge PRIVATE src/iclforge_ext/lyrics/present/lyrics_module.cpp)
else()
    target_sources(_iclforge PRIVATE src/iclforge_ext/lyrics/absent/lyrics_module.cpp)
endif()

# scikit-build-core's wheel.install-dir (see bindings/python/pyproject.toml) is the
# package root, so a relative DESTINATION here lands the compiled extension
# next to bindings/python/src/iclforge/__init__.py inside the wheel.
#
# COMPONENT python, paired with pyproject.toml's install.components = ["python"]: the root
# CMakeLists.txt's include(InstallLibrary) always installs the full iclforge::ac3 SDK (headers,
# .lib/.dll, CMake package config) under COMPONENT library/libruntime, unconditionally - it has
# no idea this configure is a Python build and shouldn't skip its normal job for every OTHER
# consumer (the windows-msvc CI leg, a real `cmake --install`/CPack release). Restricting
# scikit-build-core to installing only this one component is what keeps that SDK content out of
# the wheel - confirmed the hard way: without this, the wheel had `include/ac3/*.hpp`,
# `lib/iclforge*.lib`, `bin/iclforge.dll` and `lib/cmake/iclforge/*.cmake` sitting loose in
# site-packages alongside the actual `iclforge/_iclforge*.pyd` extension.
install(TARGETS _iclforge DESTINATION iclforge COMPONENT python)
