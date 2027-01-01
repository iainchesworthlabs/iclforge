# Crucible: docs/crucible/design/promotion.md, and
# docs/platforms/windows-demo.md for the demo it grew out of. Windows, Linux
# and macOS - the third arrived on 2026-09-06. It compiles: the first CI
# attempt stopped at the install() rule below for want of a BUNDLE
# DESTINATION, and with that fixed both macOS legs built every source here
# and linked bin/crucible.app/Contents/MacOS/crucible. Nobody has
# launched it. No Mac has run this application, only its Qt Quick tests,
# which drive fakes rather than any of the platform arms below.
#
# engine/ is the headless part - what the UI drives and the spikes proved -
# split in two the way the CLI's own platform/ directory is: the pure modules
# (slot plan, bed mixer, placement, output policy) name no operating system
# and are ALSO compiled into iclforge-crucible-tests on every platform (apps/crucible/engine/tests/CMakeLists.txt);
# the modules under engine/src/platform/<os>/ talk to that platform's session
# enumeration, default device and silent device, and exactly one directory of
# them is ever compiled. The rest of engine/ (taps, output stage, signing
# hook, the frame loop) is written against iclforge::audio and iclforge::ac3 and
# would compile anywhere, but only makes sense here, so it rides the same
# option.

add_library(crucible_engine STATIC
    engine/src/slots.cpp
    engine/src/bed_mixer.cpp
    engine/src/placement.cpp
    engine/src/output_policy.cpp
    engine/src/tap_pool.cpp
    engine/src/output_stage.cpp
    engine/src/signing_hook.cpp
    engine/src/library_devices.cpp
    engine/src/diagnostics.cpp
    engine/src/engine.cpp)
add_library(iclforge::crucible_engine ALIAS crucible_engine)
target_include_directories(crucible_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/engine/src")
target_compile_features(crucible_engine PUBLIC cxx_std_23)
# iclforge::coverage is inert unless ICLFORGE_ENABLE_COVERAGE is on
# (config-windows-llvm-coverage); then this library, the window and its
# tests are the instrumented set tools/checks/coverage_crucible.ps1 reports.
target_link_libraries(crucible_engine
    PUBLIC iclforge::ac3 iclforge::audio iclforge::truehd
    PRIVATE iclforge::warnings iclforge::coverage)

# The platform half, selected the way apps/forge/cli/CMakeLists.txt selects its
# platform/ directory: a platform is a directory, never a conditional inside
# a source file. Three arms now (Crucible cross-platform promotion) - Windows over COM and WASAPI,
# Linux over PipeWire, macOS over the CoreAudio HAL and AppKit. The
# application talks to each of those directly here for the same reason it
# talks to COM directly on Windows: session enumeration, the default device
# and the silent device are demo policy rather than audio I/O, and iclforge::audio
# deliberately does not carry them.
#
# The macOS arm compiles and has never run: both macOS CI legs built every
# file under engine/src/platform/macos/ on 2026-09-06, and no Mac has executed a
# line of any of them - the seam tests link the stub and the QML tests drive
# fakes. That is what docs/crucible/design/promotion.md's "What cannot be verified,
# and why" table says and what every file under engine/src/platform/macos/
# repeats at its head.
if(WIN32)
    target_sources(crucible_engine PRIVATE
        engine/src/platform/windows/session_monitor.cpp
        engine/src/platform/windows/default_device.cpp
        engine/src/platform/windows/driver_tools.cpp
        engine/src/platform/windows/driver_tools.hpp
        engine/src/platform/windows/foreground.cpp)
    # A kernel driver has no emulation, so it is always of the computer's own processor. This is
    # MSBuild's name for that platform, and thus the directory that holds the built package
    # (windows/driver/IclForgeNullSink.sln).
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "ARM64")
        set(_crucible_driver_platform ARM64)
    else()
        set(_crucible_driver_platform x64)
    endif()
    target_compile_definitions(crucible_engine PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
        ICLFORGE_CRUCIBLE_DRIVER_PLATFORM="${_crucible_driver_platform}")
    unset(_crucible_driver_platform)
    # COM for the session manager and policy config, the shell for the
    # full-screen query and the Settings fallback.
    target_link_libraries(crucible_engine PRIVATE ole32 shell32 user32 version)
    # This platform's notices directory (../../notices/crucible/notices.cmake).
    set(ICLFORGE_CRUCIBLE_PLATFORM_DIR windows)
elseif(UNIX AND NOT APPLE)
    # Crucible needs a per-application tap, and on Linux only the PipeWire
    # backend has one - ALSA has no per-application concept at all, which is
    # why its process_loopback capability is a flat no rather than a gap.
    # iclforge_audio compiles exactly one backend, and ALSA wins when both sets of
    # headers are present (docs/building.md, "Why ALSA still comes first"), so
    # a machine with libasound2-dev installed - a Raspberry Pi, most desktops -
    # would otherwise configure a Crucible that can list applications and never
    # capture one. That is a worse outcome than refusing, so refuse, and say
    # which flags fix it.
    if(NOT ICLFORGE_AUDIO_BACKEND STREQUAL "pipewire")
        message(FATAL_ERROR
            "ICLFORGE_BUILD_CRUCIBLE=ON needs the PipeWire audio backend on Linux, but "
            "iclforge_audio selected '${ICLFORGE_AUDIO_BACKEND}'. Crucible taps each application "
            "separately and only PipeWire can do that. Reconfigure with "
            "-DICLFORGE_WITH_ALSA=OFF -DICLFORGE_WITH_PIPEWIRE=ON, or turn the application "
            "off with -DICLFORGE_BUILD_CRUCIBLE=OFF. Note that this trades away the "
            "passthrough path confirmed against a real receiver (ALSA iec958) for one that "
            "is not yet - see docs/crucible/design/promotion.md, \"ALSA or PipeWire\".")
    endif()
    target_sources(crucible_engine PRIVATE
        engine/src/platform/linux/session_monitor.cpp
        engine/src/platform/linux/default_device.cpp
        engine/src/platform/linux/foreground.cpp
        engine/src/platform/linux/virtual_device.cpp)
    # The library's own PipeWire helpers (for_each_audio_node, the node
    # property readers) are reused rather than reimplemented, so this needs
    # both that private header's directory and libpipewire itself.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(ICLFORGE_CRUCIBLE_PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
    target_include_directories(crucible_engine
        PRIVATE "${CMAKE_SOURCE_DIR}/libs/audio/src/backend/pipewire")
    # iclforge::json (cmake/NlohmannJson.cmake) reads and writes the JSON PipeWire keeps the
    # default sink in (engine/src/platform/linux/default_device.cpp).
    target_link_libraries(crucible_engine PRIVATE PkgConfig::ICLFORGE_CRUCIBLE_PIPEWIRE
                                                  iclforge::json)
    # X11 full-screen detection (docs/crucible/design/promotion.md, Phase 4's X11
    # addendum). libxcb, not libX11: thread-safe, no global error handler,
    # and already on every machine that runs Qt's xcb platform plugin, so
    # the .deb's shlibdeps add nothing new. Optional the way the audio
    # backends are (libs/audio/CMakeLists.txt): AUTO takes it when the
    # headers are there, ON demands them, OFF leaves it out. Without it the
    # Foreground says so at runtime and the rule is off; exactly one of the
    # two readers is compiled, the same rule as a platform directory.
    set(ICLFORGE_CRUCIBLE_X11 "AUTO" CACHE STRING
        "Crucible's X11 full-screen check: AUTO uses libxcb when found, ON requires it, OFF never builds it")
    set_property(CACHE ICLFORGE_CRUCIBLE_X11 PROPERTY STRINGS AUTO ON OFF)
    if(ICLFORGE_CRUCIBLE_X11 STREQUAL "OFF")
        set(ICLFORGE_CRUCIBLE_XCB_FOUND FALSE)
    elseif(ICLFORGE_CRUCIBLE_X11 STREQUAL "ON")
        pkg_check_modules(ICLFORGE_CRUCIBLE_XCB REQUIRED IMPORTED_TARGET xcb)
    else()
        pkg_check_modules(ICLFORGE_CRUCIBLE_XCB QUIET IMPORTED_TARGET xcb)
    endif()
    target_sources(crucible_engine PRIVATE engine/src/platform/linux/x11_foreground.cpp)
    if(ICLFORGE_CRUCIBLE_XCB_FOUND)
        target_sources(crucible_engine PRIVATE engine/src/platform/linux/xcb_window_reader.cpp)
        target_link_libraries(crucible_engine PRIVATE PkgConfig::ICLFORGE_CRUCIBLE_XCB)
        set(ICLFORGE_CRUCIBLE_X11_BACKEND xcb PARENT_SCOPE)
    else()
        target_sources(crucible_engine PRIVATE engine/src/platform/linux/no_xcb_window_reader.cpp)
        set(ICLFORGE_CRUCIBLE_X11_BACKEND none PARENT_SCOPE)
        if(ICLFORGE_CRUCIBLE_X11 STREQUAL "AUTO")
            message(STATUS "libxcb not found: Crucible's X11 full-screen check is left out "
                           "(libxcb1-dev on Debian/Ubuntu, libxcb-devel on Fedora; "
                           "-DICLFORGE_CRUCIBLE_X11=OFF silences this)")
        endif()
    endif()
    # This platform's notices directory (../../notices/crucible/notices.cmake).
    set(ICLFORGE_CRUCIBLE_PLATFORM_DIR linux)
elseif(APPLE)
    # macOS (Crucible cross-platform promotion, docs/crucible/design/promotion.md's Phase 5). The four
    # seams are the CoreAudio HAL's process object list, NSWorkspace, the HAL's
    # default output device, and a silent device that does not exist because
    # this platform silences at the tap instead. Read the header of each file
    # under engine/src/platform/macos/ before changing anything here: none of it
    # has been run, and each says so.
    #
    # AudioDevices is deliberately NOT in this list. That seam is the one
    # platform service that is not per-platform: engine/src/library_devices.cpp
    # forwards it to iclforge::audio, whose macOS backend
    # (libs/audio/src/backend/macos/) already answers for render devices, sinks
    # and the tap - so a macos/audio_devices.cpp would be a second definition
    # of platform_audio_devices() and a duplicate symbol at link, not a gap.
    # That backend now carries the Core Audio process tap itself
    # (libs/audio/src/backend/macos/process_tap.mm) and reports process_loopback
    # NOT available since 2026-09-06: the first machine ever to run the path
    # never returned from AudioDeviceCreateIOProcID on the tap's aggregate
    # device and wedged the rest of the process's HAL with it, so the path is
    # refused before that call (libs/audio/src/backend/macos/coreaudio_names.hpp
    # carries the observation and the ICLFORGE_MACOS_PROCESS_TAP opt-in). So
    # Crucible lists applications here and taps none of them, and says so.
    # Behind that sit the things that were expected to be in the way and have
    # not been reached: the code-signing identity, the
    # NSAudioCaptureUsageDescription Info.plist key this target declares
    # nowhere (apps/forge/gui/packaging/macos/Info.plist.in is the precedent for supplying one), and
    # the tap's own mono/stereo and sample-rate refusals.
    # engine/src/platform/macos/session_monitor.cpp's header lists them;
    # docs/platforms/macos.md, "Per-application capture: the Core Audio
    # process tap", carries the mechanism and the stack.
    #
    # OBJCXX, and why this directory turns it on. NSWorkspace and NSImage have
    # no C entry point, so the Foreground and the icon provider are .mm
    # translation units - two of the three in the tree, the third being the
    # library's own process_tap.mm, which libs/audio/CMakeLists.txt's APPLE
    # block enables the language for separately. enable_language() from a
    # subdirectory rather than from the root is what this file already does
    # further down, in the window's own icon block, where the WIN32 arm calls
    # enable_language(RC) before compiling crucible.rc (apps/forge/gui does the
    # same); the precedent is the call site, not the compiler pin below it,
    # which has none.
    #
    # CMAKE_OBJCXX_COMPILER is pinned to the C++ compiler the toolchain file
    # chose (cmake/toolchains/macos.llvm.toolchain.cmake finds Homebrew's
    # clang++ and prefers its libc++ over the SDK's). Without the pin, CMake
    # would search for an Objective-C++ compiler of its own and find Apple's
    # clang++ on PATH instead, and the two halves of one target would then be
    # built against two standard libraries. Set before enable_language(),
    # which is when the variable is read.
    if(NOT CMAKE_OBJCXX_COMPILER)
        set(CMAKE_OBJCXX_COMPILER "${CMAKE_CXX_COMPILER}")
    endif()
    enable_language(OBJCXX)
    target_sources(crucible_engine PRIVATE
        engine/src/platform/macos/session_monitor.cpp
        engine/src/platform/macos/default_device.cpp
        engine/src/platform/macos/virtual_device.cpp
        engine/src/platform/macos/foreground.mm
        engine/src/platform/macos/bundle_facts.hpp
        engine/src/platform/macos/process_facts.hpp)
    # target_compile_features(... cxx_std_23) at the top of this file speaks
    # for CXX only; the .mm sources need the same standard said again for
    # their own language, because platform_services.hpp reaches them through
    # std::expected.
    set_target_properties(crucible_engine PROPERTIES
        OBJCXX_STANDARD 23
        OBJCXX_STANDARD_REQUIRED ON
        OBJCXX_EXTENSIONS OFF)
    # The library's own CoreAudio helpers (address(), get_property<T>(),
    # CFOwned, to_utf8, device_uid, default_device) are reused rather than
    # reimplemented, exactly as the Linux arm reuses iclforge::pipewire's, so this
    # needs that private header's directory.
    target_include_directories(crucible_engine
        PRIVATE "${CMAKE_SOURCE_DIR}/libs/audio/src/backend/macos")
    # Apple's <AssertMacros.h> - reached from AppKit through
    # ApplicationServices and CarbonCore/Debugging.h - defines function-like
    # macros called check(), verify() and require() unless this is 0. Qt's own
    # headers declare and call a private member `verify(pos, n)` - eleven
    # QtCore headers do, qbytearray.h, qstring.h, qlist.h and qspan.h among
    # them, grepped out of the Qt 6.8.3 headers on this machine on 2026-09-06 -
    # so a one-parameter macro of that name turns every one of them into "too
    # many arguments provided to function-like macro invocation" the moment a
    # Qt header is first read AFTER an AppKit import. Setting it to 0 is
    # Apple's own documented opt-out, and is the same kind of
    # header-configuration define as the WIN32 arm's WIN32_LEAN_AND_MEAN and
    # NOMINMAX, which is why it lives here rather than as a #define at the top
    # of a .mm.
    #
    # The engine/src's own headers use none of those three names today, so today's
    # include order in foreground.mm may well survive without this; the point
    # is that nothing here can be run to find out, and the next include added
    # after that #import would be the one to break it.
    target_compile_definitions(crucible_engine
        PRIVATE __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES=0)
    # CoreAudio for the HAL, CoreFoundation for the CFStringRef every property
    # read hands back, AppKit for NSWorkspace. Apple frameworks are linked as
    # plain "-framework <name>" strings rather than through find_library -
    # there is nothing to find, they ship with every macOS SDK
    # (libs/audio/CMakeLists.txt's APPLE block says the same).
    #
    # AppKit reaches crucible-run, the console runner, along with the rest
    # of this static library. That is a GUI framework in a command-line
    # binary, which is worth naming: it is linked, not initialised, and
    # -[NSWorkspace frontmostApplication] answering nil without a window
    # session is one of the two reasons the Foreground publishes.
    target_link_libraries(crucible_engine PRIVATE
        "-framework CoreAudio" "-framework CoreFoundation" "-framework AppKit")
    # This platform's notices directory (../../notices/crucible/notices.cmake).
    set(ICLFORGE_CRUCIBLE_PLATFORM_DIR macos)
endif()
# The profiling header pair, on every platform: the engine/src loop and the
# controller carry Tracy zones whichever platform half is compiled in. This
# sat inside the Windows arm when there was only one arm, and lived inside
# the Linux arm for a while after the second was added - which is how a
# Windows build came to lose iclforge/base/detail/profiling.hpp.
target_include_directories(crucible_engine PUBLIC
    "$<IF:$<BOOL:${ICLFORGE_ENABLE_TRACY}>,${CMAKE_SOURCE_DIR}/libs/base/variants/profiling-hooks,${CMAKE_SOURCE_DIR}/libs/base/variants/profiling-tracy_disabled>")

# The console runner: Phase 2's exit criterion, and the thing the UI replaces.
add_executable(crucible-run runner/src/main.cpp)
target_link_libraries(crucible-run PRIVATE iclforge::crucible_engine iclforge::app_profiling iclforge::warnings)
target_compile_definitions(crucible-run PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_target_properties(crucible-run PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The bitstream probe: what each render endpoint accepts (AC-3, E-AC-3, TrueHD in MAT) and a file
# streamed to one, for a receiver's own display to read. Not installed: it is for the person
# taking a reading (docs/crucible/design/promotion.md), not for the people who run Crucible.
add_executable(crucible-probe runner/src/bitstream_probe.cpp)
target_link_libraries(crucible-probe PRIVATE iclforge::ac3 iclforge::audio iclforge::containers
                                             iclforge::truehd iclforge::warnings)
target_compile_definitions(crucible-probe PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_target_properties(crucible-probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---------------------------------------------------------------------------
# The window: crucible, Qt Quick, module Crucible (Phase 3).
#
# Qt is a prebuilt kit found the way apps/forge/gui finds it (cmake/icl/FindQt6.cmake).
# It is optional here so that a build with the engine/src and runner but no Qt
# kit still configures: the UI is simply skipped, with a warning.
#
# Theme, Card, RailBlock and SegmentedControl are the GUI's own files, not
# copies: cmake/SharedFamilyQml.cmake reads each at configure time, rewrites
# its `import ForgeGui` to this module's URI, and writes the result to an
# ignored directory under ui/assets/qml Edit apps/shared/theme/assets/qml/*.qml and every app
# follow. The Theme needs the GUI's SystemTheme singleton (the desktop accent
# colour), so that C++ is compiled into this target too, where QML_ELEMENT
# registers it in this module.
# ---------------------------------------------------------------------------
# Widgets is for the tray alone - Qt.labs.platform's SystemTrayIcon is
# QSystemTrayIcon underneath - and is what lets it exist on Linux.
#
# 6.8 is the floor because the window announces state changes to a screen
# reader through Accessible.announce, which is Q_REVISION(6, 8)
# (docs/crucible/accessibility.md). Every verified platform is already above
# it: 6.8 on the Pi, 6.10 on Windows and on the CI fleet.
find_package(Qt6 6.8 QUIET COMPONENTS Core Gui Widgets Qml Quick QuickControls2 LinguistTools)
if(NOT Qt6_FOUND)
    message(WARNING "Qt6 not found: the Crucible's window (crucible) is skipped; "
                    "the engine/src and the crucible-run runner still build.")
    # The runner still installs, with the notices for what it alone carries.
    include("${CMAKE_CURRENT_SOURCE_DIR}/../../notices/crucible/notices.cmake")
else()
    qt_standard_project_setup(REQUIRES 6.8)

    # Qt Quick 3D is optional: the room's 3D picture (ui/assets/qml/Room3DView.qml)
    # is built when the kit has it and the page hides its toggle when not.
    # The value reaches the controller as a compile-time constant, not a
    # conditional: CrucibleController::has3D() returns ICLFORGE_CRUCIBLE_QUICK3D.
    find_package(Qt6 6.8 QUIET COMPONENTS Quick3D)
    if(Qt6Quick3D_FOUND)
        set(ICLFORGE_CRUCIBLE_QUICK3D 1)
        set(ICLFORGE_CRUCIBLE_QUICK3D_LIB Qt6::Quick3D)
        set(ICLFORGE_CRUCIBLE_QUICK3D_QML "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/Room3DView.qml")
    else()
        set(ICLFORGE_CRUCIBLE_QUICK3D 0)
        set(ICLFORGE_CRUCIBLE_QUICK3D_LIB)
        set(ICLFORGE_CRUCIBLE_QUICK3D_QML)
        message(STATUS "Qt Quick 3D not found: the Crucible's 3D room is left out")
    endif()

    # This build's third-party notices, assembled now that the two facts that
    # change them are known (the kit, and whether it has Quick 3D): installed
    # with the package below and embedded as :/notices/NOTICES.txt for
    # About > Licences (../../notices/crucible/notices.cmake).
    include("${CMAKE_CURRENT_SOURCE_DIR}/../../notices/crucible/notices.cmake")
    # Qt SVG is optional the same way: linked when the kit has it, so that
    # an application whose icon-theme entry is SVG only (org.gnome.*, most
    # Flatpaks) resolves in the Linux icon provider, windeployqt copies the
    # svg image format and icon engine/src on Windows, and the .deb's shlibdeps
    # names libqt6svg6. Without it those applications show the monogram,
    # and the configure log says so.
    find_package(Qt6 6.8 QUIET COMPONENTS Svg)
    if(Qt6Svg_FOUND)
        set(ICLFORGE_CRUCIBLE_SVG_LIB Qt6::Svg)
    else()
        set(ICLFORGE_CRUCIBLE_SVG_LIB)
        message(STATUS "Qt SVG not found: SVG-only application icons show the monogram")
    endif()

    # Qt D-Bus reads the media players on Linux (MPRIS: ui/src/platform/linux/media_sessions.cpp).
    # Optional the way Svg is: a kit without it gets the reader that says so
    # (no_media_sessions.cpp), and the lyric strip keeps Start and the nudge. Exactly one of the
    # two is compiled, the same rule as a platform directory.
    set(ICLFORGE_CRUCIBLE_DBUS_LIB)
    if(LINUX)
        find_package(Qt6 6.8 QUIET COMPONENTS DBus)
        if(Qt6DBus_FOUND)
            set(ICLFORGE_CRUCIBLE_DBUS_LIB Qt6::DBus)
        else()
            message(STATUS "Qt D-Bus not found: Crucible cannot read other players' media sessions")
        endif()
    endif()

    # Generated INTO the source tree (ignored by git, see ui/assets/qml/shared/.gitignore)
    # rather than the build tree: the QML ahead-of-time compiler names its
    # cache files after the path relative to the source directory, and a
    # build-tree path produced an unusable name with a drive letter in the
    # middle of it. cmake/SharedFamilyQml.cmake carries the copy-and-rewrite
    # loop itself now (apps/hearth/ui/CMakeLists.txt calls the same function) -
    # see its header for why.
    include(SharedFamilyQml)
    set(ICLFORGE_CRUCIBLE_SHARED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/shared")
    iclforge_stage_shared_qml(Crucible "${ICLFORGE_CRUCIBLE_SHARED_DIR}" ICLFORGE_CRUCIBLE_SHARED_OUT)

    set(ICLFORGE_CRUCIBLE_QML_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/Main.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/RoomPage.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/RoomView.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/RoomKeys.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/RoomWords.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/A11y.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/LyricStrip.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/AppRow.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/BedChip.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/Monogram.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/AboutDialog.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/FirstRunDialog.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/LicencesDialog.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/AppIcon.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/CrucibleButton.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/CrucibleCheck.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/OutputPage.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/SignalPath.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/SettingsPage.qml"
        ${ICLFORGE_CRUCIBLE_QUICK3D_QML}
        ${ICLFORGE_CRUCIBLE_SHARED_OUT})
    foreach(qml_file IN LISTS ICLFORGE_CRUCIBLE_QML_FILES)
        get_filename_component(qml_name "${qml_file}" NAME)
        set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_name}")
    endforeach()
    set_source_files_properties("${ICLFORGE_CRUCIBLE_SHARED_DIR}/Theme.qml"
        PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
    # The room's words and the announcer are one-per-process the way the
    # theme is: every view that says where something is, and everything that
    # wants a sentence read out, reaches the same object.
    set_source_files_properties(
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/RoomWords.qml"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/A11y.qml"
        PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/tray.svg"
        PROPERTIES QT_RESOURCE_ALIAS "tray.svg")

    qt_add_executable(crucible
        ui/src/main.cpp
        ui/src/capture_lyrics.cpp
        ui/src/capture_lyrics.hpp
        ui/src/scripted_machine.cpp
        ui/src/scripted_machine.hpp
        ui/src/crucible_controller.cpp
        ui/src/crucible_controller.hpp
        ui/src/lyric_osc.cpp
        ui/src/lyric_osc.hpp
        ui/src/lyrics_controller.cpp
        ui/src/lyrics_controller.hpp
        ui/src/media_monitor.cpp
        ui/src/media_monitor.hpp
        ui/src/media_session.cpp
        ui/src/media_session.hpp
        ../shared/theme/src/system_theme.cpp
        ../shared/theme/src/system_theme.hpp
        ../shared/preferences/src/language_manager.cpp
        ../shared/preferences/src/language_manager.hpp
        ../shared/profiling/src/profiling_setting.cpp
        ../shared/profiling/src/profiling_setting.hpp
        ../shared/preferences/src/settings_migration.cpp
        ../shared/preferences/src/settings_migration.hpp
        ../shared/preferences/src/window_memory.cpp
        ../shared/preferences/src/window_memory.hpp
        ../shared/preferences/src/window_placement.cpp
        ../shared/preferences/src/window_placement.hpp
        # The picture of a CD+G disc the lyric strip draws, shared with Hearth and the Forge GUI
        # (apps/shared/cdg-picture): a QML_ELEMENT is registered only by a target that compiles it.
        ../shared/cdg-picture/src/cdg_frame_source.hpp
        ../shared/cdg-picture/src/cdg_frames.cpp
        ../shared/cdg-picture/src/cdg_frames.hpp
        ../shared/cdg-picture/src/cdg_picture.cpp
        ../shared/cdg-picture/src/cdg_picture.hpp
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/src/app_icon_provider.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/src/tray_support.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/src/app_entry.hpp"
    )
    # Whether the operating system has been asked to cut back animation, which Theme.reducedMotion
    # binds to: SystemMotion and the platform file that answers it (cmake/SystemMotion.cmake).
    include(SystemMotion)
    iclforge_add_system_motion(crucible)
    # The application-icon provider and the tray answer are the two parts of
    # the window that talk to the operating system directly, so they are a
    # platform directory like engine/src/platform/: Windows asks the shell for an
    # executable's icon; Linux resolves the icon theme and the .desktop entries
    # (see ui/src/platform/linux/app_icon_provider.cpp for the four rungs), and the
    # Qt-free reader for those entries (ui/src/desktop_entries.cpp) is compiled
    # here beside it and into iclforge-crucible-tests on every platform; macOS asks
    # NSWorkspace for a bundle's icon, which needs Objective-C++ and so needs
    # the OBJCXX language the engine/src's APPLE arm above turned on.
    #
    # EVERY file added under ui/src/platform/ here has to be added to
    # ui/tests/CMakeLists.txt as well: that target compiles the same
    # controller, so a seam it does not choose is an unresolved symbol at link
    # and nothing sooner. That is the mistake this pair of blocks exists to
    # stop being made again.
    if(WIN32)
        target_sources(crucible PRIVATE ui/src/platform/windows/app_icon_provider.cpp
                                           ui/src/platform/windows/media_sessions.cpp
                                           ui/src/platform/windows/tray_support.cpp)
        # The transport controls are WinRT (C++/WinRT, header-only in the SDK); the umbrella import
        # library is what resolves its activation.
        target_link_libraries(crucible PRIVATE WindowsApp)
    elseif(LINUX)
        target_sources(crucible PRIVATE ui/src/platform/linux/app_icon_provider.cpp
                                           ui/src/platform/linux/tray_support.cpp)
        target_sources(crucible PRIVATE ui/src/desktop_entries.cpp ui/src/desktop_entries.hpp)
        if(ICLFORGE_CRUCIBLE_DBUS_LIB)
            target_sources(crucible PRIVATE ui/src/platform/linux/media_sessions.cpp)
            target_link_libraries(crucible PRIVATE ${ICLFORGE_CRUCIBLE_DBUS_LIB})
        else()
            target_sources(crucible PRIVATE ui/src/platform/linux/no_media_sessions.cpp)
        endif()
    elseif(APPLE)
        target_sources(crucible PRIVATE ui/src/platform/macos/app_icon_provider.mm
                                           ui/src/platform/macos/media_sessions.mm
                                           ui/src/platform/macos/tray_support.cpp)
        set_target_properties(crucible PROPERTIES
            OBJCXX_STANDARD 23
            OBJCXX_STANDARD_REQUIRED ON
            OBJCXX_EXTENSIONS OFF)
        # AppKit's check()/verify()/require() macros against Qt's own
        # verify(pos, n) - see the engine/src's APPLE arm above for the whole
        # reasoning. This target is where it matters most: app_icon_provider.mm
        # reads a dozen Qt headers after its #import.
        target_compile_definitions(crucible
            PRIVATE __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES=0)
        target_link_libraries(crucible PRIVATE "-framework AppKit" "-framework CoreGraphics")
    endif()
    qt_add_qml_module(crucible
        URI Crucible
        VERSION 1.0
        QML_FILES ${ICLFORGE_CRUCIBLE_QML_FILES}
        RESOURCES "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml/tray.svg")
    # ui/src for the generated type registrations to find crucible_controller.hpp, the shared
    # theme for system_theme.hpp and the shared preferences for language_manager.hpp,
    # settings_migration.hpp and window_memory.hpp.
    target_include_directories(crucible PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ui/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared/cdg-picture/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared/preferences/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared/theme/src"
        # The header-only stand-ins for the platform seams (fake_devices.hpp, fake_services.hpp),
        # which `crucible --shot ... --app` builds its scripted machine from
        # (ui/src/scripted_machine.cpp): the same ones the engine's cases and the Qt Quick
        # tests use, so a picture is taken over exactly what they are tested over.
        "${CMAKE_CURRENT_SOURCE_DIR}/engine/tests")
    # The driver folder in the source tree is the default place the
    # Settings screen's install/remove buttons look when no driver/ folder
    # sits beside the executable (a build-tree run).
    target_compile_definitions(crucible PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
        ICLFORGE_CRUCIBLE_DRIVER_SOURCE_DIR="${CMAKE_SOURCE_DIR}/apps/crucible/windows/driver"
        ICLFORGE_CRUCIBLE_QUICK3D=${ICLFORGE_CRUCIBLE_QUICK3D})
    # iclforge::warnings is deliberately not linked: Qt's generated sources would
    # be compiled under it (apps/forge/gui carries a workaround for exactly that).
    target_link_libraries(crucible PRIVATE
        iclforge::crucible_engine
        iclforge::audio
        iclforge::lyrics
        iclforge::app_profiling
        iclforge::coverage
        Qt6::Core Qt6::Gui Qt6::Qml Qt6::Widgets Qt6::Quick Qt6::QuickControls2 ${ICLFORGE_CRUCIBLE_QUICK3D_LIB})
    if(Qt6Svg_FOUND)
        target_link_libraries(crucible PRIVATE ${ICLFORGE_CRUCIBLE_SVG_LIB})
    endif()
    qt_add_resources(crucible "crucible_icons"
        PREFIX "/icons"
        BASE "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/icons"
        FILES
            "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/icons/iclforge-32.png"
            "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/icons/iclforge-256.png")
    # The GUI app's faces, so this window renders as designed on a machine
    # that never installed Archivo, and so Arabic, Hebrew and Yiddish have
    # glyphs (the shared LanguageManager selects the Noto faces by name).
    # SIL OFL 1.1: the copyright lines and the licence text travel in the
    # package's NOTICES.txt, which About > Licences shows.
    qt_add_resources(crucible "crucible_fonts"
        PREFIX "/fonts"
        BASE "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts"
        FILES
            "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts/Archivo-Regular.ttf"
            "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts/Archivo-Medium.ttf"
            "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts/Archivo-SemiBold.ttf"
            "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts/Archivo-ExtraBold.ttf"
            "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts/NotoSansArabic.ttf"
            "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts/NotoSansHebrew.ttf")
    # The same NOTICES.txt the package installs, so the Licences dialog shows
    # exactly what this build ships. The file exists at configure time
    # (../../notices/crucible/notices.cmake wrote it), like the rewritten shared QML above,
    # so no GENERATED plumbing is needed.
    qt_add_resources(crucible "crucible_notices"
        PREFIX "/notices"
        BASE "${CMAKE_CURRENT_BINARY_DIR}/notices"
        FILES "${ICLFORGE_CRUCIBLE_NOTICES_FILE}")
    set_target_properties(crucible PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    # The executable's own icon, per platform, the same three-way split as
    # apps/forge/gui/CMakeLists.txt. Windows: a resource script compiled in (RC has
    # to be enabled by hand under Ninja). macOS: the .icns copied into the
    # bundle. Linux: nothing here - the hicolor theme install below is how a
    # freedesktop menu finds it.
    if(WIN32)
        enable_language(RC)
        set(ICLFORGE_GUI_ICON_ICO "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/icons/iclforge.ico")
        file(TO_CMAKE_PATH "${ICLFORGE_GUI_ICON_ICO}" ICLFORGE_GUI_ICON_ICO)
        configure_file("${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/icons/forge-gui.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/crucible.rc" @ONLY)
        target_sources(crucible PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/crucible.rc")
        set_target_properties(crucible PROPERTIES WIN32_EXECUTABLE ON)
    elseif(APPLE)
        set(ICLFORGE_CRUCIBLE_ICON_ICNS "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/icons/iclforge.icns")
        set_source_files_properties("${ICLFORGE_CRUCIBLE_ICON_ICNS}" PROPERTIES
            MACOSX_PACKAGE_LOCATION Resources)
        target_sources(crucible PRIVATE "${ICLFORGE_CRUCIBLE_ICON_ICNS}")
        set_target_properties(crucible PROPERTIES
            MACOSX_BUNDLE ON
            MACOSX_BUNDLE_BUNDLE_NAME "Crucible"
            # The repository's account, as forge-gui's and Hearth's bundles have it
            # (com.iainchesworthlabs.forge-gui, com.iainchesworthlabs.hearth). Unset, the plist
            # carried no identifier of this program's own.
            MACOSX_BUNDLE_GUI_IDENTIFIER "com.iainchesworthlabs.crucible"
            MACOSX_BUNDLE_ICON_FILE "iclforge.icns")
    endif()

    # The same language set as the GUI (GUI localisation), the same pipeline:
    # lupdate scans this target's QML and C++, lrelease compiles the .ts
    # into :/i18n/crucible_<code>.qm, which the shared LanguageManager loads
    # (main.cpp passes it the "crucible" basename). Regenerate with
    # `cmake --build <dir> --target crucible_lupdate`.
    #
    # -no-obsolete drops an entry whose source string is gone rather than
    # keeping it as translation memory: git history is that memory, and
    # apps/crucible/ui/tests/test_translations.cpp wants the files clean after a
    # regeneration. The catalogues were regenerated and filled on 2026-09-06,
    # so all six carry every source string with a translation and none marked
    # unfinished, vanished or obsolete - which is what
    # apps/crucible/ui/tests/test_translations.cpp now asserts rather than warns
    # about. They have still not been read by a speaker of any of the six
    # languages: they were made against the glossary in
    # docs/crucible/localisation.md, which is a different and smaller claim
    # than being right, and the window's own language note says so.
    set(ICLFORGE_CRUCIBLE_TS_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/translations/crucible_fr.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/translations/crucible_de.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/translations/crucible_es.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/translations/crucible_ar.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/translations/crucible_he.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/translations/crucible_yi.ts")
    qt_add_translations(crucible
        IMMEDIATE_CALL
        SOURCE_TARGETS crucible
        TS_FILES ${ICLFORGE_CRUCIBLE_TS_FILES}
        LUPDATE_OPTIONS -no-obsolete
        LUPDATE_TARGET crucible_lupdate
        LRELEASE_TARGET crucible_lrelease)

    # Qt runtime next to the executable, as apps/forge/gui does it, so the window
    # runs from the build tree. Windows only: a Linux build finds Qt through
    # the system's own loader and needs nothing copied, and a warning that
    # "crucible.exe will not run standalone" there would be wrong twice.
    if(WIN32)
        get_filename_component(ICLFORGE_CRUCIBLE_QT_BIN_DIR "${Qt6_DIR}/../../../bin" ABSOLUTE)
        find_program(ICLFORGE_CRUCIBLE_WINDEPLOYQT NAMES windeployqt6 windeployqt HINTS "${ICLFORGE_CRUCIBLE_QT_BIN_DIR}")
        if(ICLFORGE_CRUCIBLE_WINDEPLOYQT)
            add_custom_command(TARGET crucible POST_BUILD
                COMMAND "${ICLFORGE_CRUCIBLE_WINDEPLOYQT}"
                    --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/qml"
                    --qmldir "${ICLFORGE_CRUCIBLE_SHARED_DIR}"
                    --compiler-runtime
                    "$<TARGET_FILE:crucible>"
                COMMENT "Deploying Qt runtime dependencies for crucible")
        else()
            message(WARNING "windeployqt not found next to Qt6; crucible.exe will not run standalone from the build tree.")
        endif()
    endif()

    # Four windeployqt passes share bin/: forge-gui's, forge_gui_qmltests's (ordered
    # after it, apps/forge/gui/tests/qml.cmake says why), this one, and
    # crucible_qmltests's (ordered after this one, below). The GUI's pair and
    # the demo's pair were not ordered against each other, and on a real
    # "build everything" run two of them copying the same Qt file into bin/
    # at once fail with "Cannot create a file when that file already
    # exists" - seen on both Windows CI legs the day the demo joined them,
    # each time the other application losing. This chains the demo's pair
    # after whichever of the GUI's is last, so the four run one at a time.
    if(TARGET forge_gui_qmltests)
        add_dependencies(crucible forge_gui_qmltests)
    elseif(TARGET forge-gui)
        add_dependencies(crucible forge-gui)
    endif()

    # The window's Qt Quick Test suites (ui/tests), include()d rather than
    # add_subdirectory()'d so they see ICLFORGE_CRUCIBLE_QML_FILES and ICLFORGE_CRUCIBLE_TS_FILES
    # as this scope set them.
    if(ICLFORGE_BUILD_TESTS)
        include(ui/tests/CMakeLists.txt)
    endif()

    # Install + Qt runtime deployment for packaging, the shape apps/forge/gui uses
    # (see its own header for why the _qml_ variant is the one that works and
    # why this is separate from the POST_BUILD windeployqt above, which
    # targets the build tree). COMPONENT crucible, not runtime: the demo is
    # its own download rather than something a forge/forge-gui user is given
    # (cmake/Packaging.cmake).
    # BUNDLE DESTINATION as well as RUNTIME, because MACOSX_BUNDLE is on for
    # this target above and CMake refuses an install() of a bundle executable
    # that does not say where the .app goes - which is exactly how the first
    # macOS configure of this application failed, on 2026-09-06. The dot is
    # the archive root, the same place apps/forge/gui puts forge-gui.app, so a .dmg
    # opens on the application rather than on a bin/ directory. RUNTIME is
    # still needed: it is what Windows and Linux use, where the target is not
    # a bundle and this keyword is ignored.
    install(TARGETS crucible
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT crucible
        BUNDLE DESTINATION "." COMPONENT crucible)
    # Only where the package carries its own Qt. On Linux the system's Qt is
    # the one the binary was built against and the loader finds it, so the
    # package ships none (docs/releasing.md); left to run there, this script
    # copies the distribution's QML plugins into the package and then fails
    # to rewrite an RPATH they never had - which is how the first cpack on
    # the Raspberry Pi died.
    if(WIN32 OR APPLE)
        qt_generate_deploy_qml_app_script(
            TARGET crucible
            OUTPUT_SCRIPT ICLFORGE_CRUCIBLE_DEPLOY_SCRIPT
            NO_UNSUPPORTED_PLATFORM_ERROR)
        install(SCRIPT "${ICLFORGE_CRUCIBLE_DEPLOY_SCRIPT}" COMPONENT crucible)
        # Immediately after it, and only after it: that script deploys Qt's
        # test module into the package, because Qt scans this whole directory
        # for QML imports and ui/tests/qml/tst_*.qml all `import QtTest`.
        # Nothing a user runs loads qml/QtTest, Qt6Test.dll, Qt6QuickTest.dll
        # or (macOS) Contents/PlugIns/libquicktestplugin.dylib - only
        # crucible_qmltests does, and that binary is never installed.
        # cmake/StripQtTestDeployment.cmake carries the whole measurement,
        # including why the Qt Quick Test binary's own location in bin/ has
        # nothing to do with it and does not move, and how it strips the
        # macOS bundle shape too. That script needs this bundle's name set in
        # the same install pass it runs in - hence install(CODE) with the
        # SAME COMPONENT immediately before it, only on APPLE since the
        # Windows shape needs no such variable.
        if(APPLE)
            install(CODE "set(_iclforge_macos_bundle_name \"crucible\")" COMPONENT crucible)
        endif()
        install(SCRIPT "${CMAKE_SOURCE_DIR}/cmake/StripQtTestDeployment.cmake"
            COMPONENT crucible)
    endif()
endif()

# ---------------------------------------------------------------------------
# Install (CPack component "crucible", cmake/Packaging.cmake).
#
# The driver's own scripts travel with the application because
# CrucibleController::driverDir() looks for install.ps1 in a "driver" directory
# beside the executable before it falls back to the source tree: a packaged
# copy then points its Settings page at scripts that are actually there.
# The driver BINARY is deliberately absent - it is test-signed only, so it
# would not load on a normal machine; shipping it waits on the EV
# certificate and attestation signing (docs/platforms/windows-demo.md,
# "Phase 6"), after which the installer installs it and removes it on
# uninstall rather than the Settings page asking anyone to.
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS crucible-run RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT crucible)
if(WIN32)
    install(FILES
            "${CMAKE_SOURCE_DIR}/apps/crucible/windows/driver/install.ps1"
            "${CMAKE_SOURCE_DIR}/apps/crucible/windows/driver/remove.ps1"
            "${CMAKE_SOURCE_DIR}/apps/crucible/windows/driver/NullSinkDevice.ps1"
        DESTINATION "${CMAKE_INSTALL_BINDIR}/driver" COMPONENT crucible)
    # The notices and the licence at the archive root, beside bin/ - the
    # layout tools/ci/check_crucible_package.py asserts and reads.
    install(FILES "${ICLFORGE_CRUCIBLE_NOTICES_FILE}" DESTINATION "." COMPONENT crucible)
    install(FILES "${CMAKE_SOURCE_DIR}/LICENSE" DESTINATION "." RENAME "LICENSE.txt" COMPONENT crucible)
elseif(APPLE)
    # The notices and the licence at the archive root, beside crucible.app -
    # ../../notices/crucible/platform/macos/components.cmake's own ICLFORGE_CRUCIBLE_NOTICES_LOCATION
    # string already promised this layout, and it is the same place
    # notices/forge/notices.cmake puts the runtime component's own pair beside
    # forge-gui.app. Harmless in the one place these two pairs share a
    # destination - the monolithic macOS .dmg (cmake/CPackProjectConfig.cmake) -
    # since add_subdirectory(apps/crucible) in the top-level CMakeLists.txt runs
    # before that file's include(), so its copy installs last and wins there;
    # the standalone crucible zip this component actually ships as
    # (cmake/Packaging.cmake) never shares a destination with the runtime
    # component's files at all.
    install(FILES "${ICLFORGE_CRUCIBLE_NOTICES_FILE}" DESTINATION "." COMPONENT crucible)
    install(FILES "${CMAKE_SOURCE_DIR}/LICENSE" DESTINATION "." RENAME "LICENSE.txt" COMPONENT crucible)
elseif(LINUX)
    # What a freedesktop menu needs: the launcher, the AppStream record a
    # software centre reads, and the icon in the hicolor theme at the two
    # sizes the window itself embeds. Same layout apps/forge/gui installs under
    # `runtime`; this is `crucible` because the application is its own
    # package (cmake/Packaging.cmake). No driver scripts: Linux needs no
    # driver, and a PowerShell script in a .deb is a mistake waiting for a
    # reader.
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/com.iainchesworthlabs.crucible.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications" COMPONENT crucible)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/com.iainchesworthlabs.crucible.metainfo.xml"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/metainfo" COMPONENT crucible)
    install(FILES "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/icons/iclforge-256.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
        RENAME "crucible.png" COMPONENT crucible)
    install(FILES "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/icons/iclforge-32.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/32x32/apps"
        RENAME "crucible.png" COMPONENT crucible)
    # The notices and the licence under share/doc/<package>/, where a .deb
    # keeps them; the notices once more as `copyright`, the name dpkg and
    # lintian look for and CPack's DEB generator never writes.
    install(FILES "${ICLFORGE_CRUCIBLE_NOTICES_FILE}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/iclforge-crucible" COMPONENT crucible)
    install(FILES "${CMAKE_SOURCE_DIR}/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/iclforge-crucible"
        RENAME "LICENSE.txt" COMPONENT crucible)
    install(FILES "${ICLFORGE_CRUCIBLE_NOTICES_FILE}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/iclforge-crucible"
        RENAME "copyright" COMPONENT crucible)
endif()
