#------------------------------------------------------------------------------
# macOS LLVM/Clang Toolchain Configuration
#
# Chainloaded by the config-macos-llvm* presets via
# VCPKG_CHAINLOAD_TOOLCHAIN_FILE. LLVM 23 is the pinned version.
#
# Deliberately prefers Homebrew/MacPorts LLVM over Apple's bundled clang: the
# codec leans on C++23 library features (std::to_chars, <format>, ranges) whose
# availability in Apple's libc++ is gated on the deployment target. Where an
# LLVM libc++ is found it is used in place of the SDK's for exactly that reason.
#
# NOTE: written from the aqualink-automate reference; this project still has
# no local macOS host, but CI (.github/workflows/_build.yml's macos-llvm leg,
# on macos-latest/Apple Silicon) has run this for real and found the Homebrew
# LLVM it's written to find - see docs/building.md's Verified configuration
# section for the actual numbers.
#------------------------------------------------------------------------------

message(STATUS "Configuring macOS Toolchain (LLVM/Clang Variant)")

set(CMAKE_SYSTEM_NAME Darwin)

# Resolve the target architecture. vcpkg sets VCPKG_TARGET_ARCHITECTURE only
# while building a port; in the project's own configure scope fall back to the
# host, so an Apple Silicon machine does not quietly build x86_64.
if(VCPKG_TARGET_ARCHITECTURE STREQUAL "arm64")
    set(_MACOS_ARCH "arm64")
elseif(VCPKG_TARGET_ARCHITECTURE STREQUAL "x64")
    set(_MACOS_ARCH "x86_64")
else()
    execute_process(
        COMMAND uname -m
        OUTPUT_VARIABLE _HOST_ARCH
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(_HOST_ARCH STREQUAL "arm64")
        set(_MACOS_ARCH "arm64")
    else()
        set(_MACOS_ARCH "x86_64")
    endif()
endif()

set(CMAKE_SYSTEM_PROCESSOR ${_MACOS_ARCH})

# Drive the architecture through CMAKE_OSX_ARCHITECTURES as well as the raw
# -arch flag. With only the compile flag set, CMake runs its own checks against
# the SDK/host architecture and an arch/SDK mismatch goes unnoticed until link.
set(CMAKE_OSX_ARCHITECTURES "${_MACOS_ARCH}" CACHE STRING "Target macOS architecture")

message(STATUS "Target architecture: ${CMAKE_SYSTEM_PROCESSOR}")

set(_LLVM_BIN_HINTS
    "/opt/homebrew/opt/llvm/bin"
    "/usr/local/opt/llvm/bin"
    "/opt/local/libexec/llvm-23/bin"
    "/opt/local/bin"
    "/opt/homebrew/bin"
    "/usr/local/bin"
    "/usr/bin")

find_program(CMAKE_C_COMPILER
    NAMES clang-23 clang
    HINTS ${_LLVM_BIN_HINTS}
    REQUIRED)

find_program(CMAKE_CXX_COMPILER
    NAMES clang++-23 clang++
    HINTS ${_LLVM_BIN_HINTS}
    REQUIRED)

unset(_LLVM_BIN_HINTS)

# No LLD on macOS. LLVM ships ld64.lld, but autotools-based vcpkg ports drive
# libtool, which emits the ELF -Wl,-soname instead of the Mach-O
# -Wl,-install_name once it detects lld. Apple's system linker works.

# 14.4 is the macOS floor of Qt 6.12, the LTS .github/toolchain-versions.json
# pins and the three GUI applications link; Qt's own supported-platforms page
# says "macOS 14.4 or higher", and its kit is built on macOS 26. It sits above
# the 13.3 this used to be, which was the floor for unrestricted
# std::to_chars in Apple's libc++, so nothing the C++ code uses is lost.
# __builtin_available(macOS 14.0 / 14.2, *) gates in the Core Audio code
# stay: they compile to constant-true under this target without a diagnostic
# (clang 22, this repo's whole warning set, both slices), and cost nothing.
# The two macOS triplets in cmake/vcpkg/triplets give vcpkg's ports the same version.
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.4" CACHE STRING "Minimum macOS version")

execute_process(
    COMMAND xcrun --show-sdk-path
    OUTPUT_VARIABLE CMAKE_OSX_SYSROOT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)

if(CMAKE_OSX_SYSROOT)
    message(STATUS "Using macOS SDK: ${CMAKE_OSX_SYSROOT}")
endif()

set(CMAKE_C_FLAGS_INIT "-arch ${_MACOS_ARCH}")
set(CMAKE_CXX_FLAGS_INIT "-arch ${_MACOS_ARCH}")
# Objective-C++ is a C++ dialect and has to be given the same C++ standard
# library, or one target ends up with two. Added 2026-09-06, when the tree
# gained Objective-C++ at all.
#
# Two directories enable the language and three .mm files exist:
# libs/audio/CMakeLists.txt's APPLE block, for the Core Audio process tap's
# seam (libs/audio/src/backend/macos/process_tap.mm - CATapDescription has no C
# entry point), and apps/crucible/CMakeLists.txt's APPLE arm, for Crucible's
# two AppKit seams (engine/src/platform/macos/foreground.mm and
# ui/src/platform/macos/app_icon_provider.mm - NSWorkspace and NSImage have none
# either).
#
# CMake applies CMAKE_CXX_FLAGS to CXX sources only, so without this line
# those three .mm files would be compiled by the same clang++ as their
# neighbours but with a different standard library configuration - see the
# libc++ block below, which is the part that actually matters. Set
# unconditionally: these variables mean nothing unless OBJCXX is enabled, and
# are read when it is, wherever the enable_language() call happens to sit.
# All three .mm files have since compiled and linked on both macOS CI legs, so
# this line has been exercised; what nobody has checked is the thing it exists
# to prevent, since a target built against two standard libraries would show
# up at link or at run time and neither leg has been made to do it deliberately.
set(CMAKE_OBJCXX_FLAGS_INIT "-arch ${_MACOS_ARCH}")

# Prefer LLVM's own libc++ over the SDK's when the chosen clang ships one.
# _LIBCPP_DISABLE_AVAILABILITY drops the vendor availability annotations, which
# otherwise gate library features on the deployment target even though we link
# against a runtime that has every symbol.
get_filename_component(_LLVM_COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
get_filename_component(_LLVM_PREFIX "${_LLVM_COMPILER_DIR}" DIRECTORY)

set(_LLVM_LIBCXX_INCLUDE "${_LLVM_PREFIX}/include/c++/v1")
set(_LLVM_LIBCXX_LIB "${_LLVM_PREFIX}/lib")

if(EXISTS "${_LLVM_LIBCXX_INCLUDE}")
    message(STATUS "Using LLVM libc++ headers: ${_LLVM_LIBCXX_INCLUDE}")

    string(APPEND CMAKE_CXX_FLAGS_INIT
        " -nostdinc++ -isystem ${_LLVM_LIBCXX_INCLUDE} -D_LIBCPP_DISABLE_AVAILABILITY")
    # The same three flags for Objective-C++, so that a .mm resolves <string>
    # and <vector> to the same libc++ headers, with the same availability
    # macro, as the .cpp files it shares headers with. This is the half that
    # would fail quietly: the headers are still found either way, and only
    # some inline definition differs, so two translation units disagreeing
    # about which libc++ they compile against is a link error or an ODR
    # surprise rather than a compile error - the kind that survives a green
    # build. See docs/platforms/macos.md.
    string(APPEND CMAKE_OBJCXX_FLAGS_INIT
        " -nostdinc++ -isystem ${_LLVM_LIBCXX_INCLUDE} -D_LIBCPP_DISABLE_AVAILABILITY")

    # The static libc++ where there is one, so that a program needs nothing of LLVM's to start. The
    # dynamic one has its path in the Homebrew directory as its name, and a program that links it
    # starts only on a Mac that has Homebrew's LLVM: the forge command of 0.11.0-beta.1 did.
    # macdeployqt puts a copy into an app bundle, but nothing does that for a command.
    #
    # -load_hidden keeps the archives' symbols inside the program. operator new is a weak symbol,
    # and with a visible one the frameworks of macOS and Qt would call this copy, also before its
    # own initialisers have run.
    set(_LLVM_STATIC_LIBCXX_A "${_LLVM_LIBCXX_LIB}/c++/libc++.a")
    set(_LLVM_STATIC_LIBCXXABI_A "${_LLVM_LIBCXX_LIB}/c++/libc++abi.a")
    if(EXISTS "${_LLVM_STATIC_LIBCXX_A}" AND EXISTS "${_LLVM_STATIC_LIBCXXABI_A}")
        message(STATUS "Linking LLVM's static libc++: ${_LLVM_STATIC_LIBCXX_A}")
        set(CMAKE_EXE_LINKER_FLAGS_INIT "-nostdlib++")
        set(CMAKE_CXX_STANDARD_LIBRARIES
            "-Wl,-load_hidden,${_LLVM_STATIC_LIBCXX_A} -Wl,-load_hidden,${_LLVM_STATIC_LIBCXXABI_A}")
        set(CMAKE_OBJCXX_STANDARD_LIBRARIES "${CMAKE_CXX_STANDARD_LIBRARIES}")
    else()
        set(CMAKE_EXE_LINKER_FLAGS_INIT
            "-L${_LLVM_LIBCXX_LIB}/c++ -L${_LLVM_LIBCXX_LIB} -Wl,-rpath,${_LLVM_LIBCXX_LIB}/c++ -Wl,-rpath,${_LLVM_LIBCXX_LIB}")
    endif()
    set(CMAKE_SHARED_LINKER_FLAGS_INIT "${CMAKE_EXE_LINKER_FLAGS_INIT}")
    set(CMAKE_MODULE_LINKER_FLAGS_INIT "${CMAKE_EXE_LINKER_FLAGS_INIT}")
else()
    # Apple's clang - fall back to the SDK libc++. C++23 library coverage then
    # depends on the Xcode version rather than on the LLVM version.
    message(STATUS "No LLVM libc++ at ${_LLVM_LIBCXX_INCLUDE}; using the SDK's")
    add_compile_options(-stdlib=libc++)
    add_link_options(-stdlib=libc++)
endif()

add_compile_options(-fcolor-diagnostics)

message(STATUS "Using LLVM/Clang at: ${CMAKE_CXX_COMPILER}")
message(STATUS "macOS deployment target: ${CMAKE_OSX_DEPLOYMENT_TARGET}")
