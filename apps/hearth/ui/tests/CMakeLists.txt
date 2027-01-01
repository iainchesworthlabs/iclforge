# ---------------------------------------------------------------------------
# hearth_qmltests - Qt Quick Test coverage for the Hearth window (ui/assets/qml),
# driving the real HearthController the way crucible_qmltests drives the
# real CrucibleController and forge_gui_qmltests drives the real
# EncoderController (apps/crucible/ui/tests/CMakeLists.txt's own header,
# whose reasoning this file follows and does not repeat) - closer template
# than apps/forge/gui/tests/qml.cmake since Hearth, like Crucible, keeps its
# window under its own ui/ subdirectory rather than inline in the app's
# top-level CMakeLists.txt. apps/hearth/ui/CMakeLists.txt's own comment, next
# to the windeployqt chain (search "A5's exit"), has anticipated this file's
# arrival since Hearth's window was first scaffolded.
#
# include()d from ../CMakeLists.txt inside its Qt6_FOUND block, after
# hearth is defined, so paths are relative to apps/hearth/ui and the
# ICLFORGE_HEARTH_QML_FILES / ICLFORGE_HEARTH_SHARED_DIR variables are the ones hearth
# itself embeds: the two targets cannot list different files without both
# being edited. Second, independent embedding of the Hearth module,
# not a shared library, for the WHOLE_ARCHIVE reason the GUI gives.
#
# Unlike crucible_qmltests, this target carries no tray, no icon provider
# and no per-platform sources: apps/hearth/ui/CMakeLists.txt's own qt_add_executable(hearth ...)
# lists only src/main.cpp, hearth_controller.cpp/.hpp, item_loader.cpp/.hpp,
# network_controller.cpp/.hpp and apps/shared/media/src/container_input.cpp/.hpp - this
# target embeds the same controller/loader sources (src/main.cpp is excluded: it
# is hearth's own entry point, and qml_test_main.cpp is this target's).
# network_controller.cpp/.hpp are included from tst_network_sink_settings.qml
# onwards (issue #875): NetworkController is a second QML_SINGLETON, and
# without its own sources here QML fails at runtime with "NetworkController
# is not defined" rather than at configure or compile time - moc/qmltyperegistrar
# only register a QML_ELEMENT class that is actually part of the target it runs
# against. apps/shared/preferences/src/language_manager.cpp/.hpp is the third, for the same
# reason: Settings.qml imports HearthLanguage, whose LanguageManager
# src/main.cpp registers as a singleton instance.
# ---------------------------------------------------------------------------
find_package(Qt6 6.8 REQUIRED COMPONENTS QuickTest Test)

qt_add_executable(hearth_qmltests
    tests/qml_test_main.cpp
    # TestServices' fakes (tests/test_room.hpp): a fake device room for
    # HearthController::set_test_outputs() and an in-process test sink for
    # NetworkController::sinks_for_test() - kept in their own translation
    # unit, apart from qml_test_main.cpp's Qt headers, for the `slots` macro
    # reason test_room.hpp gives.
    tests/test_room.cpp
    tests/test_room.hpp
    src/test_outputs.hpp
    src/hearth_controller.cpp
    src/hearth_controller.hpp
    src/item_loader.cpp
    src/item_loader.hpp
    src/karaoke_controller.cpp
    src/karaoke_controller.hpp
    src/microphone_controller.cpp
    src/microphone_controller.hpp
    src/network_controller.cpp
    src/network_controller.hpp
    # Settings.qml imports HearthLanguage now, so the suite needs the
    # same LanguageManager hearth itself compiles in - a third singleton,
    # registered the same way and failing the same way without its sources.
    "${PROJECT_SOURCE_DIR}/apps/shared/preferences/src/decryption_key_setting.cpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/preferences/src/decryption_key_setting.hpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/preferences/src/language_manager.cpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/preferences/src/language_manager.hpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/profiling/src/profiling_setting.cpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/profiling/src/profiling_setting.hpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/media/src/container_input.cpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/media/src/container_input.hpp"
    # CdgPicture, which LyricView.qml draws a CD+G disc with, and what KaraokeController
    # answers it through (the same reason as network_controller.cpp above: a QML_ELEMENT
    # class is registered only by a target that compiles it).
    "${PROJECT_SOURCE_DIR}/apps/shared/cdg-picture/src/cdg_frame_source.hpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/cdg-picture/src/cdg_frames.cpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/cdg-picture/src/cdg_frames.hpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/cdg-picture/src/cdg_picture.cpp"
    "${PROJECT_SOURCE_DIR}/apps/shared/cdg-picture/src/cdg_picture.hpp")
# Whether the operating system has been asked to cut back animation, which Theme.reducedMotion
# binds to: SystemMotion and the platform file that answers it (cmake/SystemMotion.cmake).
include(SystemMotion)
iclforge_add_system_motion(hearth_qmltests)

qt_add_qml_module(hearth_qmltests
    URI Hearth
    VERSION 1.0
    # Both targets embed the same URI; without this they'd both compute the
    # same "<binary dir>/Hearth" output directory and collide -
    # hearth's own module lives there already.
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/Hearth"
    QML_FILES ${ICLFORGE_HEARTH_QML_FILES})

# The faces hearth itself embeds (ICLFORGE_HEARTH_FONT_FILES, set beside its own
# qt_add_resources()), which qml_test_main.cpp registers the way src/main.cpp does. Without
# them this binary has no font at all on a machine with no QT_QPA_FONTDIR ("QFontDatabase:
# Cannot find font directory"): Qt.fontFamilies() is empty and every glyph is a square as wide as
# its pixel size, about twice an Archivo glyph, so a layout suite measures a window no person
# sees. A name of its own, since both targets generate their qrc_*.cpp into this directory.
qt_add_resources(hearth_qmltests "hearth_qmltests_fonts"
    PREFIX "/fonts"
    BASE "${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts"
    FILES ${ICLFORGE_HEARTH_FONT_FILES})

# Forces this target's own POST_BUILD windeployqt step (below) to run only
# after hearth's has finished - apps/forge/gui/tests/qml.cmake's own
# add_dependencies(forge_gui_qmltests forge-gui) comment explains why: two
# windeployqt passes racing to write the same shared bin/ fails with "Cannot
# create a file when that file already exists" on a real "build everything"
# run.
add_dependencies(hearth_qmltests hearth)

target_include_directories(hearth_qmltests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/apps/shared/preferences/src"
    "${CMAKE_SOURCE_DIR}/apps/shared/cdg-picture/src"
    "${CMAKE_SOURCE_DIR}/apps/shared/media/src"
    # multi_track_files.hpp, for TestServices.stageTwoTracks().
    "${CMAKE_SOURCE_DIR}/tests/support")
target_compile_definitions(hearth_qmltests PRIVATE
    QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/qml")
target_link_libraries(hearth_qmltests PRIVATE
    hearth_engine
    # apps/hearth/testsink's library, for TestServices.startTestSink() - the
    # same in-process Sink apps/hearth/engine/tests/test_testsink.cpp pairs over loopback.
    hearth_testsink
    # The AC-4 encoder, for TestServices.writeAc4Stream(): the AC-4 decoder
    # page's suite plays tones it writes.
    iclforge::ac4
    iclforge::containers
    iclforge::app_profiling
    iclforge::warnings iclforge::fmt
    # Inert unless ICLFORGE_ENABLE_COVERAGE is on (cmake/Coverage.cmake). This target recompiles
    # the controllers in ../src, so without it the instrumented libraries it links would give it
    # the gcov runtime and leave apps/hearth/ui/src with no data for coverage_report.sh -q
    # (Crucible's and forge-gui's qmltests link it the same way).
    iclforge::coverage
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::QuickTest
    # QTest::keyClick() on a QWindow, for TestServices.keyClick() (see
    # qml_test_main.cpp).
    Qt6::Test)

# Same rationale as apps/forge/gui/tests/qml.cmake's identical loop: Qt's
# generated moc/rcc/qmlcachegen output for THIS target compiles under the
# strict warning set unless excluded, and qmlcachegen is known to emit at
# least one warning clang-cl/GCC's -Wconversion rejects.
get_target_property(ICLFORGE_HEARTH_QMLTEST_SOURCES hearth_qmltests SOURCES)
set(ICLFORGE_HEARTH_QMLTEST_GENERATED_SOURCES "")
foreach(source IN LISTS ICLFORGE_HEARTH_QMLTEST_SOURCES)
    if(source MATCHES "^${CMAKE_CURRENT_BINARY_DIR}/.*\\.(cpp|cxx|cc)$")
        list(APPEND ICLFORGE_HEARTH_QMLTEST_GENERATED_SOURCES "${source}")
    endif()
endforeach()
if(ICLFORGE_HEARTH_QMLTEST_GENERATED_SOURCES)
    set_source_files_properties(${ICLFORGE_HEARTH_QMLTEST_GENERATED_SOURCES}
        PROPERTIES COMPILE_OPTIONS "${ICLFORGE_WARNINGS_OFF_FLAG}")
endif()

# Into bin/ beside hearth.exe, whose windeployqt step puts the Qt runtime
# there; ordered after it (add_dependencies above) so the two never deploy
# into bin/ at once.
set_target_properties(hearth_qmltests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Its own windeployqt pass: hearth's deploys the app's own Qt, not
# Qt6Test/Qt6QuickTest, and a missing DLL is not a failure but a modal
# "cannot proceed" dialog nobody sees under ctest - apps/crucible/ui/tests's
# own comment on this exact trap applies here unchanged.
if(WIN32)
    get_filename_component(ICLFORGE_HEARTH_QMLTEST_QT_BIN_DIR "${Qt6_DIR}/../../../bin" ABSOLUTE)
    find_program(ICLFORGE_HEARTH_QMLTEST_WINDEPLOYQT NAMES windeployqt6 windeployqt
        HINTS "${ICLFORGE_HEARTH_QMLTEST_QT_BIN_DIR}")
    if(ICLFORGE_HEARTH_QMLTEST_WINDEPLOYQT)
        add_custom_command(TARGET hearth_qmltests POST_BUILD
            COMMAND "${ICLFORGE_HEARTH_QMLTEST_WINDEPLOYQT}"
                --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml"
                --qmldir "${ICLFORGE_HEARTH_SHARED_DIR}"
                --no-compiler-runtime
                "$<TARGET_FILE:hearth_qmltests>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${ICLFORGE_HEARTH_QMLTEST_QT_BIN_DIR}/../plugins/platforms/qoffscreen$<$<CONFIG:Debug>:d>.dll"
                "$<TARGET_FILE_DIR:hearth_qmltests>/platforms/"
            COMMENT "Deploying Qt runtime dependencies for hearth_qmltests")
    else()
        message(WARNING
            "windeployqt not found next to Qt6; hearth_qmltests.exe will not run standalone from the build tree.")
    endif()
endif()

# One ctest entry per tst_*.qml suite, each its own process and its own fresh
# HearthController singleton - apps/forge/gui/tests/qml.cmake's own comment on
# why (failure isolation, tighter per-suite isolation than one shared
# process) applies unchanged. QT_QPA_PLATFORM=offscreen and
# QT_FORCE_STDERR_LOGGING=1 for the reasons both existing suites give:
# without the platform, Qt asks for a real window; without the logging
# override, Windows can silently reroute PASS/FAIL output away from stderr.
# QT_QUICK_BACKEND=software: apps/crucible/ui/tests/CMakeLists.txt's own
# comment records real macOS hangs under the default GPU-accelerated backend
# for suites that build heavily on an offscreen runner with no display
# server - applied here from the start rather than waiting to rediscover it.
file(GLOB ICLFORGE_HEARTH_QML_TEST_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/qml/tst_*.qml")
foreach(test_file IN LISTS ICLFORGE_HEARTH_QML_TEST_FILES)
    get_filename_component(test_name "${test_file}" NAME_WE)
    string(REGEX REPLACE "^tst_" "" suite "${test_name}")
    add_test(NAME hearth_qml_tests_${suite}
        COMMAND hearth_qmltests -input "${test_file}" -platform offscreen)
    set_tests_properties(hearth_qml_tests_${suite} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_FORCE_STDERR_LOGGING=1"
        TIMEOUT 300
        LABELS "hearth-ui")
endforeach()
