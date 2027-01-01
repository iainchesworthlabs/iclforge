cmake_minimum_required(VERSION 3.28...4.3)

# Derive the version from the nearest reachable v* git tag before project() -
# see the file for the fallback/override rules. This makes a pushed tag the
# single source of truth: nothing in this tree needs bumping by hand anymore.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GitVersionDerivation.cmake")

# Which vcpkg checkout this configure uses, and so CMAKE_TOOLCHAIN_FILE: the
# presets do not set it. The vcpkg toolchain is loaded at project(), so this has
# to come first. The choices (a shared per-commit store, a root of your own,
# VCPKG_ROOT as CI sets it) are in cmake/icl/IclVcpkgRoot.cmake and docs/building.md.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/VcpkgRoot.cmake")
iclforge_resolve_vcpkg("${CMAKE_CURRENT_SOURCE_DIR}")

project(iclforge
    VERSION ${DERIVED_VERSION_SEMVER}
    DESCRIPTION "Clean-room AC-3 (ATSC A/52), E-AC-3 and AC-4 encoder and decoder with a spatial object layer"
    HOMEPAGE_URL "https://github.com/iainchesworthlabs/iclforge"
    LANGUAGES CXX)

# CMake's project() VERSION field can only hold M.M.P, so a tag's prerelease
# suffix (e.g. the "-beta.1" in v0.2.0-beta.1) is carried separately here.
set(PROJECT_VERSION_PRERELEASE "${DERIVED_VERSION_PRERELEASE}" CACHE STRING "Prerelease label (e.g. beta.2)" FORCE)
set(PROJECT_VERSION_FULL "${DERIVED_VERSION_FULL}" CACHE STRING "Full semver version (M.M.P[-prerelease])" FORCE)

# vcpkg.json's "version" is a fixed placeholder, deliberately never kept in
# sync with PROJECT_VERSION: it is only read by vcpkg's manifest resolver
# before any CMake configure step runs, and this project is never published
# to a vcpkg registry, so the field has no real meaning to synchronise.
# Matches R:\aqualink-automate, whose vcpkg.json version sits equally static.

# ---------------------------------------------------------------------------
# Global language settings: C++23 only, no compiler extensions.
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# No source in this tree is a C++20 module, but CMake 3.28+ scans every C++20-or-later target
# for them under Ninja and the Visual Studio generators. The scan is not free: each changed file
# re-collates its target's module map, and a re-collated map marks every object in the target
# dirty, so editing one test file recompiled all of iclforge-tests (measured: 224 objects, 3m17s on
# 4 cores, instead of one object and a link). Turn it back on here if a module is ever added.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# One place for runtime artefacts so the Qt app finds its plugins and the CLI
# and tests sit beside it.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# The modules shared by the Iain Chesworth Labs repositories, copied from icl-common-infra at the
# commit cmake/icl/SOURCE names. Do not edit them here: change them there and run
# tools/ci/repin.py. FindQt6.cmake reads ICLFORGE_QT_ROOT because of the prefix.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/icl")
set(ICL_PROJECT_PREFIX ICLFORGE)

include(CompilerWarnings)

# An Android build needs NDK r28 or later (Clang 19): an older libc++ miscompiles std::expected for
# a payload with tail padding, among other things. A no-op on every other toolchain.
include(AndroidNdkMinimum)

# std::jthread and std::stop_token are behind libc++'s experimental switch on the NDK. Android only.
include(AndroidExperimentalLibrary)

# Empty unless -DICLFORGE_SANITIZERS=<comma-list> is set (see the *-asan-ubsan
# presets in CMakePresets.json); a plain configure is unaffected.
set(ICLFORGE_SANITIZERS "" CACHE STRING "Comma-separated -fsanitize= value, e.g. address,undefined")
include(Sanitizers)

# iclforge::coverage, off unless -DICLFORGE_ENABLE_COVERAGE=ON (see the
# linux-gcc-coverage preset in CMakePresets.json); a plain configure is unaffected.
include(Coverage)

# ICLFORGE_ENABLE_TRACY, on when vcpkg's "profiling" manifest feature is selected, as the presets do;
# a plain configure is unaffected.
include(Tracy)

# iclforge::fmt used to be resolved here, beside Tracy. It is now further down,
# after ICLFORGE_MINIMAL_DECODER is declared, because the minimum-footprint
# profile must not resolve it at all - see the include(Fmt) below.

# Sources carry spec citations with non-ASCII glyphs (section marks, degrees,
# arrows). Tell MSVC both the source and execution charsets are UTF-8 so it
# neither mis-decodes them nor warns; harmless everywhere else.
add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

# ---------------------------------------------------------------------------
# Floating-point contraction: OFF, everywhere, deliberately.
#
# GCC and Clang both let the optimiser fuse `a * b + c` into a single
# fused-multiply-add by default (-ffp-contract=fast for GCC, =on for Clang),
# which keeps ONE EXTRA rounding step's worth of precision compared with
# evaluating the multiply and the add separately. That is a perfectly
# reasonable default for numerical code and the wrong one here, for three
# reasons that all point the same way:
#
#  - It is architecture-dependent. FMA is a base ARMv8-A instruction, so
#    every arm64 and Apple-silicon leg contracts; x86-64 has no FMA below
#    AVX2 and this project passes no -march=, so no x86 leg does. The same
#    source therefore computes different numbers on different legs purely
#    because of what the ISA happens to offer - and the gold-reference gate
#    has been recording exactly that: `linux-gcc-arm64`, `linux-llvm-arm64`
#    and `macos-llvm` score ~61.8 dB where every x86 leg scores ~67.8 dB, a
#    gap of 6.02 dB, which is not a vague "floating-point differences"
#    number but precisely one AC-3 exponent step (§7.2.2.2's PSD units are
#    128 per exponent, one exponent is 6.02 dB). A last-bit difference in an
#    MDCT coefficient that straddles a power of two moves
#    exponent_from_fixed()'s leading-zero count by one, and a whole band's
#    allocation with it. See cross-platform bitstream reproducibility policy for the half this option pins.
#  - It is invisible. Nothing in the source says a contraction happened, so
#    the difference cannot be reviewed, only measured after the fact.
#  - It would break the SIMD seam's correctness argument outright.
#    libs/base/variants/arch-*/iclforge/base/detail/simd.hpp maps every
#    operation to exactly one IEEE-754 add/subtract/multiply so that a
#    vectorised kernel is bit-identical to the scalar loop it replaced. That
#    holds only if the scalar loop is not silently getting a fused form the
#    intrinsics cannot express (and NEON's vmulq_f64 + vsubq_f64 pair CAN be
#    re-fused by the compiler, so "use intrinsics" is not by itself a
#    defence).
#
# Cost, measured: none on x86-64, where the flag is a no-op because baseline
# x86-64 has no FMA instruction to emit. On aarch64 it gives up FMLA in the
# transform inner loops, and buys agreement with every other leg for it -
# see docs/building.md's "Floating-point contraction".
#
# MSVC has no -ffp-contract; /fp:precise is its equivalent statement of
# intent, and is also already its default. It is spelled out so the policy is
# stated on every compiler rather than three of four. Like the x86-64 case
# above it is a no-op in practice today: without an /arch: switch MSVC
# targets baseline SSE2, which has no FMA either.
#
# clang-cl needs the /clang: escape. It reports CXX_COMPILER_ID "Clang" like
# upstream Clang but parses MSVC-style arguments, and a bare
# -ffp-contract=off there is not an error - it is a WARNING ("unknown
# argument ignored in clang-cl"), which -Werror then turns into a failed
# build on the windows-llvm leg while quietly meaning the policy was never
# applied at all. Same split as cmake/CompilerWarnings.cmake's, and resolved
# the same way: at configure time, where CMAKE_CXX_COMPILER_FRONTEND_VARIANT
# is available, rather than in a generator expression that cannot see it.
#
# Project-wide via add_compile_options rather than on iclforge::ac3 alone: the
# benchmarks and the tests' own scalar reference kernels have to be compiled
# under the same rules as the code they measure and check.
# ---------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set(ICLFORGE_FP_CONTRACT_FLAG "/fp:precise")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND
       CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(ICLFORGE_FP_CONTRACT_FLAG "/clang:-ffp-contract=off")
else()
    set(ICLFORGE_FP_CONTRACT_FLAG "-ffp-contract=off")
endif()
add_compile_options("${ICLFORGE_FP_CONTRACT_FLAG}")

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(ICLFORGE_BUILD_CLI "Build the forge command-line application" ON)
option(ICLFORGE_BUILD_GUI "Build the Qt6 Quick GUI application" ON)
option(ICLFORGE_BUILD_CRUCIBLE "Build Crucible (Windows, Linux and macOS)" OFF)
option(ICLFORGE_BUILD_TESTS "Build the unit test suite" ON)
# Catch2 is the only build-time dependency. Turn this off to insist it comes
# from a package manager instead of the network (see cmake/External.cmake).
option(ICLFORGE_FETCH_CATCH2 "Download Catch2 when no local copy is found" ON)
option(ICLFORGE_BUILD_EXAMPLES "Build the documented library examples" ON)
# libFuzzer harnesses over the libraries' untrusted-input entry points (see
# libs/<lib>/fuzz/ and tools/fuzz/). Off by default: it needs upstream Clang (GCC and MSVC do not ship
# libFuzzer) and instruments iclforge itself with ASan+UBSan, which no other
# configuration wants paid for. Use tools/fuzz/run.sh rather than this option
# directly - it configures a dedicated build/fuzz directory with the right
# compiler.
option(ICLFORGE_BUILD_FUZZERS "Build libFuzzer harnesses (Clang only; see tools/fuzz/)" OFF)
# Every other library component (iclforge::containers, and the AC-4,
# IAB and IAMF libraries below) gets its own ICLFORGE_BUILD_<NAME> option, defaulting ON so
# nothing changes for today's direct/CPack builds. This is what lets the vcpkg port and the Conan
# recipe (packaging/) expose each as an opt-in feature or option, off unless asked for - see
# cmake/InstallLibrary.cmake's matching install()/export() gate.
option(ICLFORGE_BUILD_MATROSKA "Build the standalone Matroska container writer (libs/containers/src/matroska)" ON)
option(ICLFORGE_BUILD_MP4 "Build the standalone MP4/ISOBMFF container writer (libs/containers/src/mp4)" ON)
option(ICLFORGE_BUILD_MPEGTS "Build the standalone MPEG-TS container writer (libs/containers/src/mpegts)" ON)
# The AC-4 codec (libs/ac4): the sync-frame/TOC/presentation/substream-group
# inspector, the decoder and the encoder, one library. Same "own option,
# defaults ON" treatment as the three above - apps/forge/cli/src's `probe` command links
# it unconditionally.
option(ICLFORGE_BUILD_AC4 "Build the AC-4 codec: the bitstream inspector, the decoder and the encoder (libs/ac4)" ON)

# The TrueHD and MLP codec (libs/truehd, iclforge::truehd): the bitstream layer and
# the lossless decoder. It links iclforge::base and nothing else, so it defaults ON like iclforge::iab.
option(ICLFORGE_BUILD_TRUEHD "Build the TrueHD and MLP codec: the bitstream layer and the decoder (libs/truehd)" ON)

# iclforge::iab (libs/iab) - IAB reader, phase 1: a standalone reader for SMPTE
# ST 2098-2's Immersive Audio Bitstream. Like the three container writers above, it needs no
# opt-in third-party library (unlike iclforge::adm, see its own option() below), so it defaults ON the
# same way; unlike them, nothing in apps/forge/cli/src, apps/forge/gui or examples/ links it yet (IAB reader's
# phase 3 is what will eventually give it a consumer), so there is no matching FATAL_ERROR
# guard here - tests/CMakeLists.txt only adds iclforge::iab's own test file and links iclforge::iab
# when this option is on, the same conditional shape it already uses for iclforge::adm/
# ICLFORGE_BUILD_ADM.
option(ICLFORGE_BUILD_IAB "Build the standalone Immersive Audio Bitstream reader (libs/iab)" ON)

# iclforge::containers (libs/containers/src/iamf) - IAMF writer, phase 1: a standalone OBU/ISOBMFF writer for AOM's
# IAMF (Immersive Audio Model and Formats) v1.1.0, emitting `ipcm` substreams for a channel-based
# 7.1.4 element. Same zero-third-party-dependency shape as iclforge::iab immediately above (unlike
# iclforge::adm, see its own option() below), so it defaults ON the same way and for the same reason;
# also like iclforge::iab, nothing in apps/forge/cli/src, apps/forge/gui or examples/ links it unconditionally yet (only
# examples/mux_iamf.cpp does, guarded on this option) - see libs/containers/CMakeLists.txt's own header
# comment.
option(ICLFORGE_BUILD_IAMF "Build the standalone IAMF OBU/ISOBMFF reader and writer (libs/containers/src/iamf)" ON)

# The minimum-footprint decoder profile. Not a "build X too"
# option like the ones above - it REPLACES what libs/ac3 builds with a single
# decode-only static library for a target with a few hundred kilobytes of RAM
# and no operating system (see cmake/MinimalDecoder.cmake and
# docs/building.md). Off by default, and the guard below refuses it alongside
# anything that needs the full library, so an ordinary configure is unaffected
# and a half-configured one fails here rather than deep inside a subdirectory.
option(ICLFORGE_MINIMAL_DECODER
    "Build ONLY the decode-only, exception-free, table-trimmed iclforge::ac3_minimal (minimum-footprint decoder profile)"
    OFF)

# The same profile pointed the other way: encode only, no decoder.
#
# Mutually exclusive with the decoder above, and that is a measurement rather
# than a simplification. On the ESP32-S3, which has 277,400 bytes of internal
# SRAM free once the image is placed, the three shapes peak at:
#
#   decode (including Atmos objects)   233,546
#   AC-3 encode                        201,770
#   E-AC-3 encode                      243,770
#
# Each fits alone. No two fit at once - the two encoders together reach 440,420,
# and decode alongside E-AC-3 encode would be worse. A build that offered both
# would be offering something the part cannot run, so the option refuses it
# rather than letting the failure arrive as out_of_memory on a device.
#
# Sequential use is a different question and is fine: tear one down, build the
# other. It is holding both at once that does not fit.
option(ICLFORGE_MINIMAL_ENCODER
    "Build ONLY the encode-only, exception-free iclforge::ac3_minimal (minimum-footprint encoder profile)"
    OFF)

if(ICLFORGE_MINIMAL_DECODER AND ICLFORGE_MINIMAL_ENCODER)
    message(FATAL_ERROR
        "ICLFORGE_MINIMAL_DECODER and ICLFORGE_MINIMAL_ENCODER are mutually exclusive - see "
        "the measured peaks beside the option above. Pick one; a target that needs both in "
        "sequence can build one library and rebuild, but neither part this profile serves can "
        "hold both at once.")
endif()

# The AC-4 decoder inside the same profile: the
# library's decode-only archive (libs/ac4/minimal.cmake: the inspector, the core
# and the decoder) built with the profile's own compile options, and no encoder -
# the encoder is built for no ESP32 part (decision 34). It is an option of its
# own rather than a use of ICLFORGE_BUILD_AC4, which the guard below refuses in
# the profile because it also builds the encoder, the applications and the
# tests. Off by default, and when off the profile builds exactly what it did
# before: firmware/esp-idf/iclforge/CMakeLists.txt sets it from CONFIG_ICLFORGE_AC4.
option(ICLFORGE_MINIMAL_AC4
    "Minimum-footprint decoder profile only: also build the AC-4 inspector, core and decoder (no encoder)"
    OFF)
if(ICLFORGE_MINIMAL_AC4 AND NOT ICLFORGE_MINIMAL_DECODER)
    message(FATAL_ERROR
        "ICLFORGE_MINIMAL_AC4 adds the AC-4 decoder to the minimum-footprint decoder profile, "
        "and needs ICLFORGE_MINIMAL_DECODER=ON (a full build has ICLFORGE_BUILD_AC4).")
endif()

# The TrueHD decoder, in the same profile and for the same reason: libs/truehd/minimal.cmake builds
# what a decode reads (the core, the major sync, the access unit and the decoder) and no encoder, with
# the profile's compile options. An option of its own, since ICLFORGE_BUILD_TRUEHD also builds the
# encoder and what the CLI links. Off by default; firmware/esp-idf/iclforge/CMakeLists.txt sets it
# from CONFIG_ICLFORGE_TRUEHD.
option(ICLFORGE_MINIMAL_TRUEHD
    "Minimum-footprint decoder profile only: also build the TrueHD core, bitstream layer and decoder (no encoder)"
    OFF)
if(ICLFORGE_MINIMAL_TRUEHD AND NOT ICLFORGE_MINIMAL_DECODER)
    message(FATAL_ERROR
        "ICLFORGE_MINIMAL_TRUEHD adds the TrueHD decoder to the minimum-footprint decoder profile, "
        "and needs ICLFORGE_MINIMAL_DECODER=ON (a full build has ICLFORGE_BUILD_TRUEHD).")
endif()

# Object reconstruction (TS 103 420 clause 6's JOC and the QMF bank it runs through) in the same
# profile. On by default. Off, the decoder reads a stream's object metadata and plays its bed, as
# DecoderConfig::skip_object_reconstruction has it do, and the archive carries no reconstruction:
# about 90 KB of flash on an ESP32-C6, which takes six and a half times real time to reconstruct four
# objects and has no use for it. firmware/esp-idf/iclforge/CMakeLists.txt sets it from
# CONFIG_ICLFORGE_OBJECTS.
option(ICLFORGE_MINIMAL_OBJECTS
    "Minimum-footprint decoder profile only: build the object reconstruction (OFF plays an Atmos stream's bed)"
    ON)

# Where a frame's time goes, on a target that cannot run Tracy. Routes the
# library's ICLFORGE_ZONE_SCOPED_N() markers - the same ones ICLFORGE_ENABLE_TRACY
# turns into Tracy zones - to two functions the APPLICATION supplies (see
# libs/base/variants/profiling-stage_timers/), so a bare-metal probe can
# report per-stage microseconds beside its per-frame ones. Minimum-footprint
# profile only: it is that profile's targets that have no other profiler, and
# firmware/baremetal/stage_timers.cpp is the one implementation of the two
# functions. Off by default, and when off the markers compile to nothing
# exactly as before, so a timed build and a plain one differ only in the
# library's include path.
option(ICLFORGE_STAGE_TIMERS
    "Minimum-footprint profile only: route zone markers to an application-supplied stage timer"
    OFF)
if(ICLFORGE_STAGE_TIMERS AND NOT (ICLFORGE_MINIMAL_DECODER OR ICLFORGE_MINIMAL_ENCODER))
    message(FATAL_ERROR
        "ICLFORGE_STAGE_TIMERS is only meaningful with ICLFORGE_MINIMAL_DECODER or "
        "ICLFORGE_MINIMAL_ENCODER - the ordinary library has Tracy (ICLFORGE_ENABLE_TRACY) for "
        "this, and nothing in it defines the two functions the stage-timer backend calls.")
endif()

# The scalar the decoders carry their coefficients in, for every codec: double is the default and
# stays it for every ordinary build (the gold references, the quality trend and the cross-platform
# bitstream hashes are all stated in that arithmetic); float is the single-precision-FPU parts';
# fixed is iclforge::internal::Fixed32, Q7.24 in an int32, for parts with no FPU.
# Each codec takes its decode-scalar-<tier>/ variant directory from
# ICLFORGE_DECODE_SCALAR_TIER, so the three spellings are float64, float32 and fixed32 everywhere.
# A CACHE variable, so an ESP-IDF project or a preset that set it first keeps its value.
set(ICLFORGE_DECODE_SCALAR "double" CACHE STRING
    "Scalar the decoder carries coefficients in: double (default), float, or fixed (Q7.24 in an int32, for parts with no FPU)")
set_property(CACHE ICLFORGE_DECODE_SCALAR PROPERTY STRINGS double float fixed)
if(ICLFORGE_DECODE_SCALAR STREQUAL "double")
    set(ICLFORGE_DECODE_SCALAR_TIER "float64")
elseif(ICLFORGE_DECODE_SCALAR STREQUAL "float")
    set(ICLFORGE_DECODE_SCALAR_TIER "float32")
elseif(ICLFORGE_DECODE_SCALAR STREQUAL "fixed")
    set(ICLFORGE_DECODE_SCALAR_TIER "fixed32")
else()
    message(FATAL_ERROR
        "ICLFORGE_DECODE_SCALAR is 'double', 'float' or 'fixed' (got '${ICLFORGE_DECODE_SCALAR}')")
endif()

# apps/forge/cli/src, apps/forge/gui, tests/ and examples/ all link iclforge::containers and
# iclforge::containers unconditionally - none of them are written to cope with any of the three being
# absent. ICLFORGE_BUILD_MATROSKA=OFF, ICLFORGE_BUILD_MP4=OFF or ICLFORGE_BUILD_MPEGTS=OFF only
# make sense with all four also OFF (this is the shape a vcpkg or Conan build without the
# matching feature or option actually uses, see cmake/InstallLibrary.cmake and packaging/);
# catch the unsupported combination here with a clear message
# rather than letting it fail deep inside one of those subdirectories with a "target not found"
# error.
if(NOT ICLFORGE_BUILD_MATROSKA AND (ICLFORGE_BUILD_CLI OR ICLFORGE_BUILD_GUI OR ICLFORGE_BUILD_TESTS OR ICLFORGE_BUILD_EXAMPLES))
    message(FATAL_ERROR "ICLFORGE_BUILD_MATROSKA=OFF requires ICLFORGE_BUILD_CLI, "
        "ICLFORGE_BUILD_GUI, ICLFORGE_BUILD_TESTS and ICLFORGE_BUILD_EXAMPLES to all be OFF too - "
        "they all link iclforge::containers unconditionally.")
endif()
if(NOT ICLFORGE_BUILD_MP4 AND (ICLFORGE_BUILD_CLI OR ICLFORGE_BUILD_GUI OR ICLFORGE_BUILD_TESTS OR ICLFORGE_BUILD_EXAMPLES))
    message(FATAL_ERROR "ICLFORGE_BUILD_MP4=OFF requires ICLFORGE_BUILD_CLI, "
        "ICLFORGE_BUILD_GUI, ICLFORGE_BUILD_TESTS and ICLFORGE_BUILD_EXAMPLES to all be OFF too - "
        "they all link iclforge::containers unconditionally.")
endif()
if(NOT ICLFORGE_BUILD_MPEGTS AND (ICLFORGE_BUILD_CLI OR ICLFORGE_BUILD_GUI OR
                                  ICLFORGE_BUILD_TESTS OR ICLFORGE_BUILD_EXAMPLES))
    message(FATAL_ERROR "ICLFORGE_BUILD_MPEGTS=OFF requires ICLFORGE_BUILD_CLI, "
        "ICLFORGE_BUILD_GUI, ICLFORGE_BUILD_TESTS and ICLFORGE_BUILD_EXAMPLES to all be OFF too - "
        "they all link iclforge::containers unconditionally.")
endif()
if(NOT ICLFORGE_BUILD_AC4 AND (ICLFORGE_BUILD_CLI OR ICLFORGE_BUILD_GUI OR ICLFORGE_BUILD_TESTS))
    message(FATAL_ERROR "ICLFORGE_BUILD_AC4=OFF requires ICLFORGE_BUILD_CLI, "
        "ICLFORGE_BUILD_GUI and ICLFORGE_BUILD_TESTS to all be OFF too - they all link iclforge::ac4 "
        "unconditionally.")
endif()
if(NOT ICLFORGE_BUILD_TRUEHD AND ICLFORGE_BUILD_CLI)
    message(FATAL_ERROR "ICLFORGE_BUILD_TRUEHD=OFF requires ICLFORGE_BUILD_CLI to be OFF too - forge "
        "decodes and probes TrueHD and MLP through iclforge::truehd unconditionally.")
endif()
# Hearth's applications (apps/hearth), as distinct from the libraries under them. ON, with
# ICLFORGE_BUILD_HEARTH, is every build that is not a board's or an Android app's. OFF leaves
# libs/sendspin and libs/sink to a program that links them through a wrapper of its own: Hearth for
# Android's (apps/hearth/android/app/src/main/cpp/CMakeLists.txt), whose top-level project is the
# wrapper, so that CMAKE_SOURCE_DIR - which the applications' notices and packaging read as the
# repository root - is not.
option(ICLFORGE_BUILD_HEARTH_APPS "Build Hearth's applications (apps/hearth) when ICLFORGE_BUILD_HEARTH is ON; OFF builds libs/sendspin and libs/sink alone" ON)
# Hearth's applications, which a board's build leaves out: a board takes libs/sendspin's player
# half alone (ICLFORGE_SENDSPIN_PLAYER_ONLY, set by firmware/esp-idf/iclforge/CMakeLists.txt, with the
# minimum-footprint profile and no AC-4), and the two guards below are about the applications.
if(ICLFORGE_BUILD_HEARTH AND ICLFORGE_BUILD_HEARTH_APPS AND NOT ICLFORGE_SENDSPIN_PLAYER_ONLY)
    set(_iclforge_hearth_apps ON)
else()
    set(_iclforge_hearth_apps OFF)
endif()
if(NOT ICLFORGE_BUILD_AC4 AND _iclforge_hearth_apps)
    message(FATAL_ERROR "ICLFORGE_BUILD_AC4=OFF requires ICLFORGE_BUILD_HEARTH to be OFF too, "
        "unless ICLFORGE_SENDSPIN_PLAYER_ONLY is set - Hearth's engine reads an AC-4 item's table "
        "of contents with iclforge::ac4, and its presentations and metadata with iclforge::ac4.")
endif()
if(NOT ICLFORGE_BUILD_TRUEHD AND _iclforge_hearth_apps)
    message(FATAL_ERROR "ICLFORGE_BUILD_TRUEHD=OFF requires ICLFORGE_BUILD_HEARTH to be OFF too, "
        "unless ICLFORGE_SENDSPIN_PLAYER_ONLY is set - Hearth's engine decodes a TrueHD or MLP item "
        "with iclforge::truehd.")
endif()

# ICLFORGE_MINIMAL_DECODER's own version of the three guards above. Everything listed here
# either links the full iclforge::ac3 (CLI, GUI, tests, examples, the C API) or is a module the
# profile deliberately leaves out (the container writers, the ADM reader); none of them build
# against a decode-only archive, and several would not even configure for a bare-metal target.
# Name every offender at once rather than failing on the first, so a caller assembling the
# option set gets one message instead of six configures.
if(ICLFORGE_MINIMAL_DECODER OR ICLFORGE_MINIMAL_ENCODER)
    set(_ac3_minimal_conflicts "")
    foreach(_opt IN ITEMS ICLFORGE_BUILD_CLI ICLFORGE_BUILD_GUI ICLFORGE_BUILD_TESTS
                          ICLFORGE_BUILD_EXAMPLES ICLFORGE_BUILD_MATROSKA ICLFORGE_BUILD_MP4
                          ICLFORGE_BUILD_MPEGTS ICLFORGE_BUILD_IAB ICLFORGE_BUILD_IAMF
                          ICLFORGE_BUILD_CAPI ICLFORGE_BUILD_ADM ICLFORGE_BUILD_PYTHON
                          ICLFORGE_BUILD_FUZZERS ICLFORGE_BUILD_AC4 ICLFORGE_BUILD_TRUEHD)
        if(${_opt})
            list(APPEND _ac3_minimal_conflicts "${_opt}")
        endif()
    endforeach()
    # Hearth's applications link the full iclforge::ac3; a board's Sendspin player half does not.
    if(_iclforge_hearth_apps)
        list(APPEND _ac3_minimal_conflicts "ICLFORGE_BUILD_HEARTH")
    endif()
    if(_ac3_minimal_conflicts)
        list(JOIN _ac3_minimal_conflicts "=OFF, " _ac3_minimal_message)
        message(FATAL_ERROR
            "The minimum-footprint profile needs ${_ac3_minimal_message}=OFF - none of them build "
            "against a decode-only or encode-only archive. The config-*-minimal presets in CMakePresets.json "
            "already set them; see docs/building.md's minimum-footprint decoder profile.")
    endif()
    unset(_ac3_minimal_conflicts)
    unset(_ac3_minimal_message)
endif()
unset(_iclforge_hearth_apps)

# iclforge::minimal_profile - the compile/link options the profile above adds. Not
# beside include(Sanitizers)/include(Coverage)/include(Tracy) up top because,
# unlike those three, this one is driven by an option() declared in this
# section rather than by a bare cache variable, and a module cannot read an
# option that has not been declared yet. No-op when the profile is off.
include(MinimalDecoder)

# iclforge::fmt - {fmt}, used everywhere instead of std::format/std::print (see
# cmake/Fmt.cmake). A base dependency for the ordinary build: always resolved,
# never opt-in, unlike Tracy above.
#
# NOT for the minimum-footprint profile, which links it nowhere: no source in
# libs/ac3/minimal.cmake's list mentions fmt, and neither iclforge_ac3_minimal nor
# firmware/baremetal's probe lists iclforge::fmt among its libraries. The profile is in
# fact built to avoid it - src/internal/cpu/minimal/cpu_features.cpp exists as
# a whole separate translation unit rather than a branch precisely because the
# shared one reports through fmt, "which this profile does not carry and whose
# formatted-output machinery it cannot afford" (that file's own header).
#
# Resolving it anyway was not free. Neither config-arm-none-eabi-minimal nor
# the ESP-IDF build wires vcpkg in, so find_package(fmt CONFIG QUIET) missed
# and cmake/Fmt.cmake's FetchContent fallback cloned fmt from GitHub at
# CONFIGURE time - a network dependency, on every fresh configure, for a
# library neither build links. Confirmed on the first ESP32-S3 configure,
# which produced a build/_deps/fmt-build for nothing.
#
# This sits here rather than beside Tracy for the same reason
# include(MinimalDecoder) does, stated directly above: the option it reads is
# declared in this section, and a module cannot read an option that does not
# exist yet. Everything that consumes iclforge::fmt is added by add_subdirectory()
# further down, so resolving it here is still early enough.
if(NOT ICLFORGE_MINIMAL_DECODER AND NOT ICLFORGE_MINIMAL_ENCODER)
    include(Fmt)
    # iclforge::json - nlohmann/json (cmake/NlohmannJson.cmake): the project file's reader and
    # writer (apps/shared/project) and iclforge::objects' scene file reader. Header-only and
    # linked PRIVATE through $<BUILD_INTERFACE:...> the way iclforge::fmt_private is, so no export
    # graph names it; it is resolved wherever iclforge::objects is built, which is everywhere this
    # block is reached.
    include(NlohmannJson)
    # iclforge::fast_float - fast_float (cmake/FastFloat.cmake), iclforge::base::parse_double's
    # reader of decimal text (libs/base/src/number_parse.cpp). Header-only and PRIVATE to
    # iclforge::base through $<BUILD_INTERFACE:...>, like the two above. The minimum-footprint builds
    # skip it with them and take libs/base/src/number_parse_libc.cpp instead.
    include(FastFloat)
endif()

# iclforge::adm (libs/adm) is a READER, not a writer like the three container modules above -
# ADM BWF reader, phase 1, parsing
# BW64/RF64 + the Audio Definition Model rather than muxing a container. Unlike
# matroska/mp4/mpegts, it defaults OFF rather than ON and is genuinely additive: nothing in
# apps/forge/cli/src, apps/forge/gui, tests/ or examples/ links it unconditionally, so every one of those builds
# identically whether this is on or off. The reason for the different default is its
# dependency footprint - see libs/adm/CMakeLists.txt's own header comment - libadm needs
# several Boost header libraries, resolved through a dedicated opt-in vcpkg feature
# (-DVCPKG_MANIFEST_FEATURES=adm, see vcpkg.json) that a normal build never pulls in.
option(ICLFORGE_BUILD_ADM "Build the standalone BW64/RF64 + ADM parser (libs/adm) - needs Boost, see vcpkg.json's \"adm\" feature" OFF)

# iclforge_c (libs/capi) - the C API over iclforge::ac3's encode/decode core. Depends
# on nothing but iclforge::ac3_static (see libs/capi/CMakeLists.txt's own header comment on why it
# always embeds the static codec rather than tracking BUILD_SHARED_LIBS), so - unlike
# ICLFORGE_BUILD_ADM - there is no extra dependency footprint to opt out of; default ON matches
# matroska/mp4/mpegts above, not ADM.
option(ICLFORGE_BUILD_CAPI "Build the C API over the encode/decode core (libs/capi)" ON)

# Python on PyPI: the pybind11 extension module (bindings/python/) - off by default like ICLFORGE_BUILD_ADM
# above, and for the same reason: nothing under src/, apps/forge/cli/src, apps/forge/gui, tests/ or examples/ links
# it or is affected by it either way. A normal C++ build (and every existing CI leg) is unchanged
# with this OFF. Turned ON by bindings/python/pyproject.toml's own cmake.define when scikit-build-core
# drives the configure for `pip install`/cibuildwheel - see bindings/python/CMakeLists.txt.
option(ICLFORGE_BUILD_PYTHON "Build the pybind11 Python extension module (bindings/python/)" OFF)

# Hearth, the desktop reference player: libs/sendspin and
# apps/hearth (the engine, the window, the test sink and server). ON by default: every leg of
# build-and-test's own matrix (_build.yml) has built and tested it since A7, so a plain local
# configure now matches what CI already proves rather than needing -DICLFORGE_BUILD_HEARTH=ON by
# hand to see the same targets. Its dependencies (cpp-httplib, mdns, mbedTLS, libFLAC, Opus) still
# come through vcpkg's own opt-in "hearth" feature rather than the base manifest - CMakePresets.json's
# "core" fragment selects it by default for every hosted preset, the same way this option now
# defaults ON, but the minimum-footprint decoder profile, the Emscripten/WASM demo and the Windows
# Crucible-coverage leg turn BOTH back off explicitly (see their own entries in CMakePresets.json)
# because none of the three can build Hearth at all - no OS for the minimum-footprint profile, no
# vcpkg toolchain under Emscripten, and a deliberately Crucible-only scope for that coverage leg.
# "Every CI leg" above means build-and-test's matrix specifically, not every job in the repo's CI:
# _ci-core.yml's own standalone jobs are not part of that matrix and do not all request the
# "hearth" vcpkg feature, so a leg that narrows VCPKG_MANIFEST_FEATURES away from it (adm-validate's
# own "adm"-only feature list is the one example found so far) needs this same explicit OFF or its
# plain add_subdirectory(libs/sendspin) below fails resolving mbedTLS/cpp-httplib/libFLAC/Opus/mdns
# that were never installed - found the hard way once this option's default flipped to ON.
option(ICLFORGE_BUILD_HEARTH "Build Hearth: libs/sendspin and apps/hearth - see vcpkg.json's \"hearth\" feature, selected by default via CMakePresets.json's core fragment" ON)
# The ESP-IDF component's TrueHD player path (firmware/esp-idf/iclforge/src/burst_player.cpp and
# truehd_stream.cpp) built for the host over stand-ins for the part's kernel, with its tests and a bench
# (firmware/esp-idf-host-tests). Needs Hearth (libs/sendspin), TrueHD and the tests.
option(ICLFORGE_BUILD_FIRMWARE_HOST_TESTS "Build the host tests and bench of the ESP-IDF component's AC-4 and TrueHD player paths" OFF)

# enable_testing() has to run before ANY add_subdirectory() that might contain
# an add_test() call, not merely before tests/ itself - CTest silently drops
# an add_test() registered from a directory processed earlier in the same
# configure pass (confirmed the hard way: apps/forge/gui/tests/'s forge_gui_qml_tests_*
# entries were invisible to `ctest -N` until this moved here). Calling it unconditionally
# is harmless when ICLFORGE_BUILD_TESTS is OFF - nothing calls add_test() then.
if(ICLFORGE_BUILD_TESTS)
    enable_testing()
endif()

# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------
include(IclforgeLibrary)

# The codec-blind libraries the AC-3 codec builds on, each linking only the ones above it:
# base (bit I/O, the speaker vocabulary, the scalar arithmetic, the signing key and its hash and MAC,
# the kernels' build variants), dsp, objects (the object model and the OAMD payload) and render.
# Then the codec, which links all four and holds the EMDF Atmos signer. None of them links a codec;
# AC-4 (libs/ac4) takes base's profiling directory and its arithmetic headers and links none of them
# yet.
add_subdirectory(libs/base)
add_subdirectory(libs/dsp)
add_subdirectory(libs/objects)
add_subdirectory(libs/render)
# The device-side logic of the ESP32 sinks and players that needs no SDK: headers the ESP-IDF
# component, Hearth's engine and their tests share (libs/device/CMakeLists.txt).
add_subdirectory(libs/device)
# Timed lyrics (an LRC file read, and the cursor over it): standard library only, for Hearth,
# Crucible and the sink firmware alike (libs/lyrics/CMakeLists.txt). The minimum-footprint profile
# carries none, and the ESP-IDF component's archive does not stage the directory, so it is not
# reached there (tools/packaging/pack_esp_component.py) - except for a sink's player
# (ICLFORGE_SENDSPIN_PLAYER_ONLY, which firmware/esp-idf/iclforge/CMakeLists.txt sets with
# CONFIG_ICLFORGE_SENDSPIN): it follows an item's words and links the library, in a checkout, which
# has libs/sendspin as the archive has not.
#
# EXCLUDE_FROM_ALL: it is built when a program links it (Hearth, the tests) and not otherwise. It
# reads files through std::filesystem, which the Python wheel's Intel macOS target (10.9) does not
# have, and the wheel links nothing of it (bindings/python/pyproject.toml).
if((NOT ICLFORGE_MINIMAL_DECODER AND NOT ICLFORGE_MINIMAL_ENCODER) OR ICLFORGE_SENDSPIN_PLAYER_ONLY)
    add_subdirectory(libs/lyrics EXCLUDE_FROM_ALL)
endif()
# A singing voice's pitch, a reference melody and a score of one against the other: standard
# library only, for Hearth, the browser and the sink firmware alike. The
# minimum-footprint profile carries none, and it is built when a program or its tests link it.
if(NOT ICLFORGE_MINIMAL_DECODER AND NOT ICLFORGE_MINIMAL_ENCODER)
    add_subdirectory(libs/pitch EXCLUDE_FROM_ALL)
endif()
add_subdirectory(libs/ac3)

# The containers, codec-blind and one library: IEC 61937 burst packing, always, and the Matroska,
# MP4/ISOBMFF, MPEG-2 TS and IAMF writers and readers, each selected by its own option
# (ICLFORGE_BUILD_MATROSKA, _MP4, _MPEGTS and _IAMF, default ON), which a vcpkg feature or a Conan
# option of the same name switches - see libs/containers/CMakeLists.txt. The minimum-footprint
# profile carries no container.
if(NOT ICLFORGE_MINIMAL_DECODER AND NOT ICLFORGE_MINIMAL_ENCODER)
    add_subdirectory(libs/containers)
endif()

# Live capture, monitor playback and IEC 61937 passthrough - the only
# platform-specific code in the project. After libs/ac3 and libs/containers (it links
# the codec, and the containers' IEC 61937 framer); before apps/forge/cli, apps/forge/gui and the tests, which
# link it alongside iclforge::ac3 for their live-audio commands/features. Not
# linked by examples/ - none of them touch live audio.
#
# Skipped entirely under Emscripten: libs/audio/CMakeLists.txt hard-fails
# configure when none of WIN32/LINUX/APPLE/ANDROID is set (it has no browser
# platform directory, and never will - a WASM build gets live audio from the
# Web Audio API in JS instead, not from this library), and nothing a WASM
# configure builds needs it anyway (ICLFORGE_BUILD_CLI/GUI/TESTS are all OFF
# there, and examples/wasm_decode_demo does not link iclforge::audio).
#
# Skipped under ICLFORGE_MINIMAL_DECODER for a different reason than under
# Emscripten but with the same effect: a bare-metal target has no audio
# device, no backend directory would match it, and the profile's whole point
# is that nothing outside the decode path is compiled.
if(NOT EMSCRIPTEN AND NOT ICLFORGE_MINIMAL_DECODER AND NOT ICLFORGE_MINIMAL_ENCODER)
    add_subdirectory(libs/audio)
endif()

# The AC-4 codec, a peer of iclforge::ac3 that links nothing of it: the
# inspector, the decoder and the encoder, one library (libs/ac4). Gated by
# ICLFORGE_BUILD_AC4 (default ON, see the option() and its FATAL_ERROR guard
# above), or in the minimum-footprint profile by ICLFORGE_MINIMAL_AC4, where
# libs/ac4/minimal.cmake builds what a decode reads and no encoder.
if(ICLFORGE_BUILD_AC4 OR ICLFORGE_MINIMAL_AC4)
    add_subdirectory(libs/ac4)
endif()

# The TrueHD and MLP codec, a peer of iclforge::ac3 and iclforge::ac4 that links only iclforge::base:
# the bitstream layer and the decoder (libs/truehd). Gated by ICLFORGE_BUILD_TRUEHD (default ON, see
# the option() above).
if(ICLFORGE_BUILD_TRUEHD OR ICLFORGE_MINIMAL_TRUEHD)
    add_subdirectory(libs/truehd)
endif()

# A standalone reader - roadmap item IM1
# phase 1 ("IAB (SMPTE ST 2098-2) reader"). Gated by ICLFORGE_BUILD_IAB
# (default ON, see the option() above).
if(ICLFORGE_BUILD_IAB)
    add_subdirectory(libs/iab)
endif()

# A standalone BW64/RF64 + Audio Definition Model parser - reader, not writer, but the same
# "depends on nothing of iclforge::ac3" shape as the containers above. Gated by
# ICLFORGE_BUILD_ADM (default OFF, unlike the three above - see the option() itself for why).
if(ICLFORGE_BUILD_ADM)
    # IAB reader bridge, phase 3: iclforge::adm's own IAB mapping (libs/adm/src/iab_bridge.cpp)
    # names iclforge::iab::IABitstreamFrame in a public header, so it needs the libs/iab add_subdirectory()
    # above to have actually run. ICLFORGE_BUILD_IAB defaults ON, unlike ICLFORGE_BUILD_ADM, so this
    # is the one combination that can silently fail to configure without an explicit guard - every
    # other ICLFORGE_BUILD_ADM consequence below only ever depends on flags that are already
    # unconditionally true (iclforge::ac3) or already checked by this same if() (iclforge::adm).
    if(NOT ICLFORGE_BUILD_IAB)
        message(FATAL_ERROR "ICLFORGE_BUILD_ADM=ON requires ICLFORGE_BUILD_IAB=ON (default ON) - "
                             "iclforge::adm's IAB mapping (IAB reader phase 3) depends on iclforge::iab")
    endif()

    add_subdirectory(libs/adm)
endif()

# iclforge_c (C API) - after libs/ac3 so iclforge::ac3_static exists to embed, gated by its own
# ICLFORGE_BUILD_CAPI option (see the option() above) the same way matroska/mp4/mpegts are gated by
# theirs.
if(ICLFORGE_BUILD_CAPI)
    add_subdirectory(libs/capi)
endif()

# iclforge::sendspin - gated by ICLFORGE_BUILD_HEARTH, the
# option above. Never installed or exported, like iclforge::audio.
if(ICLFORGE_BUILD_HEARTH)
    add_subdirectory(libs/sendspin)
endif()

# iclforge::sink: the sink a program runs, over libs/sendspin's player
# half, which was hearth-testsink's. It listens and advertises, so a board's build (the player half
# alone, which brings its own WebSocket and mDNS) and a fuzz build (the core alone) leave it out.
# EXCLUDE_FROM_ALL, like iclforge::lyrics: it is built when a program or its tests link it.
if(ICLFORGE_BUILD_HEARTH AND NOT ICLFORGE_SENDSPIN_PLAYER_ONLY AND NOT ICLFORGE_SENDSPIN_CORE_ONLY)
    add_subdirectory(libs/sink EXCLUDE_FROM_ALL)
endif()

# install()/find_package(iclforge) support for iclforge::ac3, iclforge::containers,
# iclforge::containers - after every add_subdirectory() call above (needs their targets to
# exist), before include(Packaging) (CPack's library component packages exactly what gets
# install()'d here). Deliberately not iclforge::audio - see cmake/InstallLibrary.cmake's own header
# comment for why. iclforge::adm ARE installed/exported here (ICLFORGE_BUILD_ADM
# block) but SHARED ONLY, unlike every other component - iclforge::adm PRIVATE-embeds the third-party
# libbw64/libadm (FetchContent'd, never installed/exported by this project in their own right,
# see libs/adm/CMakeLists.txt's header comment), which only a self-contained SHARED library can
# absorb without either re-exporting them or shipping a STATIC archive with genuinely unresolved
# symbols. The ADM bridge, a part of it, follows suit.
# Not under ICLFORGE_MINIMAL_DECODER: the exported package describes
# iclforge::ac3_static/iclforge::ac3_shared, neither of which exists in that
# profile, and an embedded integrator consumes iclforge::ac3_minimal from an
# in-tree add_subdirectory() build rather than from find_package().
if(NOT ICLFORGE_MINIMAL_DECODER AND NOT ICLFORGE_MINIMAL_ENCODER)
    include(InstallLibrary)
endif()

# The pybind11 extension module - after iclforge::ac3 exists (it links straight against it, the
# same way examples/ does), independent of everything below: it needs none of CLI/GUI/tests/
# examples and isn't consumed via find_package(iclforge), so it doesn't need to come before or
# after InstallLibrary for any reason other than "iclforge::ac3 must already be a target".
if(ICLFORGE_BUILD_PYTHON)
    add_subdirectory(bindings/python)
endif()

# What forge's `lyrics-encoding=` and the Forge GUI's Lyrics row read a code page with: the
# operating system's conversion, as the decoder libs/lyrics asks a program for.
# Before both programs, which link it, and when the
# tests are on, whichever programs are: the GUI's Qt-free test binary (apps/forge/gui/tests)
# links it on every leg, including one that builds neither program.
if(ICLFORGE_BUILD_CLI OR ICLFORGE_BUILD_GUI OR ICLFORGE_BUILD_TESTS)
    add_subdirectory(apps/shared/text-encoding)
endif()

# The user's switch for the Tracy profiler, which every program links.
if(ICLFORGE_BUILD_CLI OR ICLFORGE_BUILD_GUI OR ICLFORGE_BUILD_HEARTH OR ICLFORGE_BUILD_CRUCIBLE OR
   ICLFORGE_BUILD_TESTS)
    add_subdirectory(apps/shared/profiling)
endif()

if(ICLFORGE_BUILD_CLI)
    add_subdirectory(apps/forge/cli)
endif()

if(ICLFORGE_BUILD_GUI)
    add_subdirectory(apps/forge/gui)
endif()

# Hearth's applications, the test sink so far. Not in a
# board's build, which takes libs/sendspin's player half alone (ICLFORGE_SENDSPIN_PLAYER_ONLY,
# set by firmware/esp-idf/iclforge/CMakeLists.txt) and has no iclforge::ac3 for the applications to link.
if(ICLFORGE_BUILD_HEARTH AND ICLFORGE_BUILD_HEARTH_APPS AND NOT ICLFORGE_SENDSPIN_PLAYER_ONLY)
    add_subdirectory(apps/hearth)
endif()

# Crucible (docs/crucible/design/promotion.md).
# In-tree like the GUI rather than wrapping the root the way the Android app
# does, because it shares this toolchain. All three desktop platforms now have
# a half under apps/crucible/engine/src/platform/ and apps/crucible/ui/src/platform/,
# so all three are allowed in; the guard names them rather than being dropped,
# because a platform with no arm in apps/crucible/CMakeLists.txt would
# configure and then fail to link, which is what this list has always been for.
#
# macOS was excluded here until 2026-09-06 and is now included on the strength
# of the code compiling and nothing more: no Mac has run any part of this
# application, and docs/crucible/design/promotion.md's "What cannot be verified, and
# why" table still says so. The engine core is tested everywhere regardless
# (apps/crucible/engine/tests).
if(ICLFORGE_BUILD_CRUCIBLE AND (WIN32 OR APPLE OR LINUX))
    add_subdirectory(apps/crucible)
endif()

# The tests, a binary per project: tests/ first, for the test-support
# library every binary links, then the tests/ beside each program and each library, after every
# target they link. `cmake --build ... --target iclforge-tests` builds them all.
if(ICLFORGE_BUILD_TESTS)
    include(External)
    iclforge_find_catch2()
    add_subdirectory(tests)
    # The products', beside the programs they test. Forge's command line is run as a subprocess, so
    # its tests need the target; the shared code and the GUI's Qt-free part are held on every leg.
    if(TARGET forge)
        add_subdirectory(apps/forge/cli/tests)
    endif()
    add_subdirectory(apps/shared/media/tests)
    add_subdirectory(apps/shared/cdg-picture/tests)
    # Not on Android: its conversion is the stub that says no page is installed, and these tests hold
    # what the operating system makes of known bytes in each page.
    if(TARGET iclforge::app_text_encoding AND NOT ANDROID)
        add_subdirectory(apps/shared/text-encoding/tests)
    endif()
    add_subdirectory(apps/shared/preferences/tests)
    add_subdirectory(apps/shared/profiling/tests)
    add_subdirectory(apps/shared/theme/tests)
    add_subdirectory(apps/shared/project/tests)
    # The forge-gui and Crucible engine tests link iclforge::truehd unconditionally (the GUI and Crucible
    # decode TrueHD through it, as forge and Hearth do), so a library-only build with the codec off,
    # config-linux-gcc-no-truehd, leaves them out rather than fail to generate.
    if(ICLFORGE_BUILD_TRUEHD)
        add_subdirectory(apps/forge/gui/tests)
    endif()
    if(ICLFORGE_BUILD_HEARTH AND ICLFORGE_BUILD_HEARTH_APPS)
        add_subdirectory(apps/hearth/engine/tests)
    endif()
    if(ICLFORGE_BUILD_TRUEHD)
        add_subdirectory(apps/crucible/engine/tests)
    endif()
    foreach(_iclforge_lib IN ITEMS base dsp objects render device lyrics pitch ac3 containers audio ac4 truehd iab adm capi sendspin sink)
        set(_iclforge_lib_target "iclforge::${_iclforge_lib}")
        if(_iclforge_lib STREQUAL "capi")
            set(_iclforge_lib_target "iclforge::c")
        endif()
        if(TARGET ${_iclforge_lib_target})
            add_subdirectory(libs/${_iclforge_lib}/tests)
        endif()
    endforeach()
    unset(_iclforge_lib)
    unset(_iclforge_lib_target)
    if(ICLFORGE_BUILD_FIRMWARE_HOST_TESTS AND ICLFORGE_BUILD_HEARTH AND ICLFORGE_BUILD_AC4 AND ICLFORGE_BUILD_TRUEHD)
        add_subdirectory(firmware/esp-idf-host-tests)
    endif()
endif()

# After the tests block: the examples register themselves as tests, which needs
# enable_testing() to have run.
if(ICLFORGE_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# Each library's libFuzzer harnesses (libs/<lib>/fuzz), over what cmake/IclforgeFuzz.cmake
# instruments; each file guards its harnesses on the option that builds their library.
if(ICLFORGE_BUILD_FUZZERS)
    include(IclforgeFuzz)
    foreach(_iclforge_lib IN ITEMS ac3 base containers iab objects ac4 truehd adm sendspin)
        add_subdirectory(libs/${_iclforge_lib}/fuzz)
    endforeach()
    unset(_iclforge_lib)
endif()

# The browser decode demo (docs/platforms/wasm.md) - a platform
# app, same shape and reasoning as apps/demos/android/'s Shield app: a small
# demo consuming iclforge::ac3 unmodified, kept out of both src/ (not library
# code) and examples/ (not a single-API-call snippet backing a
# docs/library/*.md page, see CONTRIBUTING.md). Unlike apps/demos/android/,
# which is a wholly separate Gradle/NDK build reached from the other
# direction, this platform has no non-CMake build system to work around, so
# it is a normal add_subdirectory() gated on EMSCRIPTEN (set by
# cmake/toolchains/wasm.emscripten.toolchain.cmake) rather than an
# ICLFORGE_BUILD_* option - there is nothing to opt in or out of on a host
# that isn't targeting WASM in the first place.
if(EMSCRIPTEN)
    add_subdirectory(apps/demos/wasm)
endif()

# The minimum-footprint probe, decoder or encoder (docs/building.md). Gated on
# the profile rather than on an option of its own, for the same reason
# apps/demos/wasm is gated on EMSCRIPTEN: outside that profile there is no
# iclforge::ac3_minimal for it to link, so there is nothing to opt in or out of.
if(ICLFORGE_MINIMAL_DECODER OR ICLFORGE_MINIMAL_ENCODER)
    # Guarded on existence because this tree is also PACKED, as the ESP-IDF
    # component archive (tools/packaging/pack_esp_component.py), and that
    # archive carries the library without the probe that measures it - a
    # consumer wants the decoder, not a footprint harness. In a checkout the
    # directory is always there and this is a no-op.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/firmware/baremetal/CMakeLists.txt")
        add_subdirectory(firmware/baremetal)
    endif()
endif()

# Forge's own LICENSE.txt and NOTICES.txt, and the install() rules that put
# them in the `runtime` component (notices/forge/notices.cmake). After both
# application subdirectories, because it needs ICLFORGE_BUILD_GUI settled and
# ICLFORGE_GUI_QT_VERSION exported; before include(Packaging), because CPack
# packages the install rules it declares. Gated on the two applications
# because every section of that file describes them: a library-only configure
# would otherwise generate a notice naming binaries its packages do not
# contain. The library components want notices of their own too - {fmt} is
# compiled into the library as well as into the applications
# (libs/ac3/CMakeLists.txt compiles it in through iclforge::fmt_private, which
# puts it in the static archive as well as the shared library), so
# libiclforge0 and libiclforge-dev still have the missing-copyright gap the
# runtime package had until now - and that is separate work, over install
# rules in cmake/InstallLibrary.cmake rather than these, not started here.
if(ICLFORGE_BUILD_CLI OR ICLFORGE_BUILD_GUI)
    include("${CMAKE_CURRENT_SOURCE_DIR}/notices/forge/notices.cmake")
endif()

# After every target's install() rules (apps/forge/cli/src, apps/forge/gui) have been declared.
# Nothing to package under ICLFORGE_MINIMAL_DECODER - no application is built
# and nothing is installed (see include(InstallLibrary) above).
if(NOT ICLFORGE_MINIMAL_DECODER AND NOT ICLFORGE_MINIMAL_ENCODER)
    include(WindowsRuntime)
    include(Packaging)
endif()

message(STATUS "iclforge ${PROJECT_VERSION_FULL}")
message(STATUS "  Build CLI      : ${ICLFORGE_BUILD_CLI}")
message(STATUS "  Build GUI      : ${ICLFORGE_BUILD_GUI}")
message(STATUS "  Build tests    : ${ICLFORGE_BUILD_TESTS}")
message(STATUS "  Build examples : ${ICLFORGE_BUILD_EXAMPLES}")
message(STATUS "  Build Python   : ${ICLFORGE_BUILD_PYTHON}")
# Which libs/audio/src/backend/ directory was compiled, and so whether 'record'
# and 'play' work in this build at all - see the platform tree in
# libs/audio/CMakeLists.txt. 'posix' is the one that means no.
message(STATUS "  Audio backend  : ${ICLFORGE_AUDIO_BACKEND}")
# Which of apps/crucible/engine/src/platform/linux/'s two X11 readers Crucible
# compiled (docs/crucible/design/promotion.md, "X11 full-screen detection"): 'xcb'
# reads the active window through libxcb; 'none' says so at runtime and
# leaves the full-screen rule off. Linux only, since only Linux has the
# choice; the Linux Crucible CI leg asserts on this line.
if(ICLFORGE_BUILD_CRUCIBLE AND LINUX)
    message(STATUS "  Crucible X11   : ${ICLFORGE_CRUCIBLE_X11_BACKEND}")
endif()
# Which libs/base/variants/ directory the codec's vector kernels
# were compiled from (SIMD kernels). 'generic' is the portable scalar
# reference; -DICLFORGE_SIMD=generic forces it anywhere.
message(STATUS "  SIMD kernels   : ${ICLFORGE_SIMD_RESOLVED}")
