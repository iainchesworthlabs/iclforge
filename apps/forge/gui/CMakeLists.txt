# ---------------------------------------------------------------------------
# forge-gui - the Qt6 Quick front end over iclforge::ac3. Presentation and platform
# glue only: every codec decision lives in the library.
#
# Qt is a PREBUILT dependency discovered by cmake/icl/FindQt6.cmake (which widens
# CMAKE_PREFIX_PATH to the standard install roots on Windows, Linux and
# macOS), never a vcpkg port. Machines with no Qt kit build the rest of the
# project with -DICLFORGE_BUILD_GUI=OFF.
# ---------------------------------------------------------------------------
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Concurrent LinguistTools)

# The kit's version, out to the top level, for notices/forge/notices.cmake's Qt
# section: that file is include()d from the top-level CMakeLists.txt and cannot
# read Qt6_VERSION, which find_package set in THIS directory's scope only.
# PARENT_SCOPE for exactly the reason apps/crucible/CMakeLists.txt exports
# ICLFORGE_CRUCIBLE_X11_BACKEND the same way. REQUIRED above is what lets the
# notices treat ICLFORGE_BUILD_GUI=ON as "a Qt kit was found": the two cannot
# disagree, because a missing kit fails the configure on this line.
set(ICLFORGE_GUI_QT_VERSION "${Qt6_VERSION}" PARENT_SCOPE)

qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(forge-gui
    src/main.cpp
    src/encoder_controller.cpp
    src/encoder_controller.hpp
    src/qc_controller.cpp
    src/qc_controller.hpp
    src/signature_check_controller.cpp
    src/signature_check_controller.hpp
    src/object_decode_controller.cpp
    src/object_decode_controller.hpp
    src/stream_player_controller.cpp
    src/truehd_pcm_source.cpp
    src/truehd_encode_controller.cpp
    src/truehd_encode_controller.hpp
    ../../shared/media/src/truehd_encode_core.cpp
    ../../shared/media/src/truehd_wrap.cpp
    ../../shared/media/src/truehd_wrap.hpp
    ../../shared/media/src/probe_truehd.cpp
    ../../shared/media/src/truehd_stream.cpp
    ../../shared/media/src/truehd_core.cpp
    src/stream_player_controller.hpp
    src/background_jobs.hpp
    src/channel_geometry.cpp
    src/channel_geometry.hpp
    src/gui_diagnostics.cpp
    src/gui_diagnostics.hpp
    src/ac4_encode_settings.cpp
    src/ac4_encode_settings.hpp
    src/ac4_presentations.cpp
    src/ac4_presentations.hpp
    src/karaoke_authoring.cpp
    src/karaoke_authoring.hpp
    src/karaoke_authoring_controller.cpp
    src/karaoke_authoring_controller.hpp
    src/project_file.cpp
    src/project_file.hpp
    ../../shared/project/src/karaoke_parts.cpp
    ../../shared/project/src/karaoke_parts.hpp
    ../../shared/project/src/project_document.cpp
    ../../shared/project/src/project_document.hpp
    ../../shared/media/src/ac4_sync_word.hpp
    ../../shared/media/src/source_frame.hpp
    ../../shared/media/src/fmp4_folder_writer.cpp
    ../../shared/media/src/fmp4_folder_writer.hpp
    ../../shared/media/src/recording_sink.cpp
    ../../shared/media/src/recording_sink.hpp
    ../../shared/media/src/content_signer.cpp
    ../../shared/media/src/content_signer.hpp
    ../../shared/media/src/take_encoder.cpp
    ../../shared/media/src/take_encoder.hpp
    ../../shared/media/src/truehd_take.cpp
    ../../shared/media/src/truehd_take.hpp
    ../../shared/media/src/qc_report.cpp
    ../../shared/media/src/qc_report.hpp
    ../../shared/media/src/container_input.cpp
    ../../shared/media/src/container_input.hpp
    ../../shared/media/src/stream_playback.cpp
    ../../shared/media/src/stream_playback.hpp
    ../../shared/media/src/ac4_encode_core.cpp
    ../../shared/media/src/ac4_encode_core.hpp
    ../../shared/media/src/ac4_object_render.cpp
    ../../shared/media/src/ac4_object_render.hpp
    ../../shared/media/src/ac4_objects_core.cpp
    ../../shared/media/src/ac4_objects_core.hpp
    ../../shared/media/src/ac4_channels.hpp
    # The picture of a CD+G disc beside the stream, shared with Hearth's lyric view and
    # Crucible's lyric strip (apps/shared/cdg-picture).
    ../../shared/cdg-picture/src/cdg_frame_source.hpp
    ../../shared/cdg-picture/src/cdg_frames.cpp
    ../../shared/cdg-picture/src/cdg_frames.hpp
    ../../shared/cdg-picture/src/cdg_picture.cpp
    ../../shared/cdg-picture/src/cdg_picture.hpp
    ../../shared/theme/src/system_theme.cpp
    ../../shared/theme/src/system_theme.hpp
    ../../shared/preferences/src/decryption_key_setting.cpp
    ../../shared/preferences/src/decryption_key_setting.hpp
    ../../shared/preferences/src/language_manager.cpp
    ../../shared/preferences/src/language_manager.hpp
    ../../shared/preferences/src/settings_migration.cpp
    ../../shared/preferences/src/settings_migration.hpp
    ../../shared/preferences/src/window_memory.cpp
    ../../shared/preferences/src/window_memory.hpp
    ../../shared/preferences/src/window_placement.cpp
    ../../shared/preferences/src/window_placement.hpp)
# Whether the operating system has been asked to cut back animation, which Theme.reducedMotion
# binds to: SystemMotion and the platform file that answers it (cmake/SystemMotion.cmake).
include(SystemMotion)
iclforge_add_system_motion(forge-gui)

# RecordingSink and its Fmp4FolderWriter moved to apps/shared/media/src when
# `forge record`/`live` started writing their takes through the same classes
# (wide-layout record/live paths) - see recording_sink.hpp's own header comment, and
# Fmp4FolderWriter's own comment on the third near-identical copy this move
# closes. `RecordingSink::Config::fmp4_window_segments` carries container=
# fmp4's fmp4-window= knob through to Fmp4FolderWriter::open(), so there is no
# separate writer for it any more. Compiled straight into this target as it
# always was (the source lines above); apps/shared/media/src has no CMakeLists.txt and
# no library target of its own, because a two-class static library shared by
# exactly two executables in the same build would be more machinery than the
# thing it wraps. container_input.cpp (container readers (mkv/mp4/ts)) joined it the same way,
# for the QC/Inspect pickers below to accept a container in place of a bare
# elementary stream the same way forge's decode/qc/levels/play/monitor do.
# stream_playback.cpp is the same kind of thing: select_programme() is how the
# stream player (stream_player_controller.cpp) plays ONE programme of an E-AC-3
# stream that carries several, as forge's monitor/play do, and it is device-free.
target_include_directories(forge-gui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/cdg-picture/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/media/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/preferences/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/project/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/src")

# The family components (apps/shared/theme/assets/qml) are staged into assets/qml/shared and
# compiled from there, as Hearth and Crucible compile theirs (cmake/SharedFamilyQml.cmake; the copies
# are ignored by git). Qt names a module's QML cache file after the file's path relative to this
# directory, with the target in front, and a path that climbs out of this directory ("../..") loses
# the target when the path is normalised: forge-gui and forge_gui_qmltests, which compile the same
# files from the same directory, would then name the same output twice. Staged here, the paths stay
# inside it. The import is the module's own, so the copies are the sources byte for byte.
include(SharedFamilyQml)
set(ICLFORGE_GUI_SHARED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/shared")
iclforge_stage_shared_qml(ForgeGui "${ICLFORGE_GUI_SHARED_DIR}" ICLFORGE_GUI_SHARED_OUT)

# The QML lives in qml/ on disk but belongs at the root of the QML module, so
# every file is aliased to its bare name. Left alone, Qt lays the module out as
# <module>/qml/Main.qml, which makes qml/ a second QML root directory - one
# with no qmldir of its own, so the engine resolving a sibling type from inside
# it knows nothing of the module's registrations. Theme, below, is exactly the
# kind of registration that matters. That is what Qt policy QTP0004 warns
# about; aliasing removes the second root instead of papering over it with a
# generated qmldir, and keeps working whichever way the policy defaults later.
# Absolute, not "assets/qml/Main.qml": qt_add_qml_module resolves QML_FILES against
# whichever CMakeLists.txt calls it, and apps/forge/gui/tests/qml.cmake below reuses
# this same list to embed an identical module into forge_gui_qmltests - a
# relative path would resolve against the wrong directory from there.
set(ICLFORGE_QML_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/Main.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/Theme.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/Card.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/SectionHeader.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/StatTile.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/AppButton.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/AppCheckBox.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/IconButton.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/AppSlider.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/AppTextField.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/AppComboBox.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/ChannelMeter.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/SoundfieldView.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/SegmentedControl.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/FocusRing.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/BusyMark.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/PlainText.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/PlainComboBox.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/LoudnessGroup.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/VbrPanel.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/Ac4Panel.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/GuidedWizard.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/KaraokeFlow.qml"
    "${ICLFORGE_GUI_SHARED_DIR}/RailBlock.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/AssignmentPanel.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/FirstRunScreen.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/PreferencesDialog.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/AboutDialog.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/LicencesDialog.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/QcGateMeter.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/QcDialog.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/ObjectInspectorDialog.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/StreamPlayerDialog.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml/TruehdEncodeDialog.qml")

# GUI localisation: one .ts per shipped language, French/German/Spanish/Arabic/
# Hebrew/Yiddish - the same set and order LanguageManager's kLanguages uses
# (../../shared/preferences/src/language_manager.cpp), matching the canonical set already shipped by the
# sibling CountdownSolver project (R:\CountdownSolver). Shared with
# apps/forge/gui/tests/qml.cmake below for the same reason ICLFORGE_QML_FILES is: that file
# is include()d into this one's own scope, not a separate directory, so a
# plain variable set here is already visible there. See
# docs/forge/gui/localisation.md for how to update or add to this list, and
# assets/translations/forge_gui_xx.ts (tools/generators/gen_pseudo_locale.py) for the
# separate pseudo-locale QA fixture, which is intentionally NOT part of this
# list - it is loaded only through the ICLFORGE_GUI_LOCALE test override, never
# through the real qt_add_translations() pipeline below.
set(ICLFORGE_TS_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/forge_gui_fr.ts"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/forge_gui_de.ts"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/forge_gui_es.ts"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/forge_gui_ar.ts"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/forge_gui_he.ts"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/forge_gui_yi.ts")

# The pseudo-locale QA fixture (see ICLFORGE_TS_FILES's own comment above) -
# deliberately kept out of that list and out of forge-gui's own
# qt_add_translations() call below, since production forge-gui.exe has no
# reason to carry it. apps/forge/gui/tests/qml.cmake embeds it into forge_gui_qmltests
# ALONGSIDE ICLFORGE_TS_FILES instead, purely for tst_localisation_pipeline.qml's
# ICLFORGE_GUI_LOCALE=xx suite.
set(ICLFORGE_PSEUDO_TS_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/forge_gui_xx.ts")

foreach(qml_file IN LISTS ICLFORGE_QML_FILES)
    get_filename_component(qml_name "${qml_file}" NAME)
    set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_name}")
endforeach()

# The QML module is backed by the executable itself, so qt_add_qml_module
# embeds the QML and the generated type registrations directly into it - no
# separate plugin, and none of the WHOLE_ARCHIVE gymnastics a standalone
# backing library would need to keep its resource initialisers alive.
# apps/forge/gui/tests/qml.cmake's forge_gui_qmltests target follows the same pattern - a
# second, independent embedding of the identical module, not a shared
# library - for exactly this reason.
# Theme is a QML singleton. This MUST run before qt_add_qml_module below:
# that call reads QT_QML_SINGLETON_TYPE off each QML_FILES entry to decide
# whether to emit a `singleton` line in the generated qmldir. Set it
# afterwards and Theme registers as a plain type instead, so every Theme.*
# binding silently resolves to undefined at runtime.
set_source_files_properties("${ICLFORGE_GUI_SHARED_DIR}/Theme.qml"
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(forge-gui
    URI ForgeGui
    VERSION 1.0
    QML_FILES ${ICLFORGE_QML_FILES})

# The handoff's typeface, bundled so the design renders as designed on a
# machine that never installed it. Archivo is SIL OFL 1.1 (../../shared/theme/assets/fonts/OFL.txt
# ships beside the faces - keep them together; the license requires it).
# Static weights rather than the variable font: Qt's font database resolves
# named static weights on every platform this builds for, while variable-
# font axis selection is only dependable from Qt 6.7 up. src/main.cpp registers
# these with QFontDatabase before the engine loads.
#
# NotoSansArabic/NotoSansHebrew (GUI localisation, RTL languages) are the same
# OFL-licensed faces the sibling CountdownSolver project already vets and
# ships for exactly this purpose (Latin has no Arabic/Hebrew glyph coverage,
# and Yiddish is written in Hebrew script) - copied verbatim rather than
# re-sourced, license files included per font per Noto's own naming.
qt_add_resources(forge-gui "forge_gui_fonts"
    PREFIX "/fonts"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/Archivo-Regular.ttf"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/Archivo-Medium.ttf"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/Archivo-SemiBold.ttf"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/Archivo-ExtraBold.ttf"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/OFL.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/NotoSansArabic.ttf"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/NotoSansArabic-OFL.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/NotoSansHebrew.ttf"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/fonts/NotoSansHebrew-OFL.txt")

# The build-tree/window-icon PNGs (src/main.cpp's QGuiApplication::setWindowIcon)
# plus AboutDialog.qml's own Image. Generated, along with every other
# platform's icon asset, by assets/icon/generate_icons.py - see that
# script's header comment before editing any file under icons/ by hand.
qt_add_resources(forge-gui "forge_gui_icons"
    PREFIX "/icons"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/icons"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/icons/iclforge-32.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/icons/iclforge-256.png")

# This build's third-party notices: the NOTICES.txt the package installs,
# embedded as :/notices/NOTICES.txt so About > Licences... shows exactly what
# this build ships (EncoderController::licenceNotices(), LicencesDialog.qml) -
# the call apps/crucible and apps/hearth make for the same dialog.
# notices/forge/notices.cmake writes the real file from the top-level scope,
# after this directory, because it needs ICLFORGE_GUI_QT_VERSION from here. Qt
# finalises this target's resources at the end of THIS scope, so a resource
# added from there would be left out silently (apps/hearth/CMakeLists.txt found
# that out with a real build): the file is created empty now and overwritten
# later in this same configure, still well before ninja's rcc step reads it.
set(ICLFORGE_FORGE_NOTICES_FILE "${CMAKE_BINARY_DIR}/notices/NOTICES.txt")
file(WRITE "${ICLFORGE_FORGE_NOTICES_FILE}" "")
qt_add_resources(forge-gui "forge_gui_notices"
    PREFIX "/notices"
    BASE "${CMAKE_BINARY_DIR}/notices"
    FILES "${ICLFORGE_FORGE_NOTICES_FILE}")

# ---------------------------------------------------------------------------
# GUI localisation: lupdate (scan every source SOURCE_TARGETS' own target already
# lists - ICLFORGE_QML_FILES is the only source of qsTr() calls in this app; no
# .cpp file has one) plus lrelease (.ts -> .qm) and a /i18n resource
# embedding, all in one call. LanguageManager (../../shared/preferences/src/language_manager.cpp) loads
# the matching forge_gui_<code>.qm at runtime.
#
# IMMEDIATE_CALL, and SOURCE_TARGETS given explicitly rather than left to the
# default auto-collection: CountdownSolver's own src/app/CMakeLists.txt
# documents a real, reproduced Xcode "is attached to multiple targets"
# failure from the deferred form's directory-scope mismatch (its
# qt_add_translations() call and its QML module target lived in different
# scopes; forge-gui doesn't have that split - qt_add_qml_module(forge-gui ...)
# above backs the executable target directly - but there is no upside to
# relying on the deferred/auto-collected path here either, so this avoids
# the failure mode outright rather than trusting the scopes stay aligned).
# ---------------------------------------------------------------------------
# -no-obsolete, the same as apps/crucible's call, and for the same reason:
# an entry whose source string is gone is kept as translation memory
# otherwise, and git history is that memory. It also matters to the gate -
# apps/crucible/ui/tests/test_translations.cpp holds these seven catalogues to
# carrying nothing unfinished and nothing dead, and without this flag a
# reworded string leaves its old self behind as a vanished entry and fails
# that case. Which is how this was found, on 2026-09-06: one note was
# reworded, six catalogues kept the old wording, and the case named all six.
qt_add_translations(forge-gui
    IMMEDIATE_CALL
    SOURCE_TARGETS forge-gui
    TS_FILES ${ICLFORGE_TS_FILES}
    LUPDATE_OPTIONS -no-obsolete
    LUPDATE_TARGET forge-gui_lupdate
    LRELEASE_TARGET forge-gui_lrelease)

# Qt generates a lot of C++ into this target - moc output, the QML type
# registrations, the rcc resources and qmlcachegen's AOT-compiled QML - and it
# all compiles as if it were ours. It is not, and it does not survive the
# strict set: qmlcachegen emits a bare qsizetype-to-int narrowing for
# SoundfieldView's `property int lfeIndex: ...indexOf("LFE")`, which
# -Wconversion rejects under clang-cl and GCC (MSVC's /W4 has no equivalent,
# which is why this only shows up off the default toolchain). Qt's own headers
# are already outside the warning set because Qt's package config marks their
# include directories SYSTEM; generated sources have no include directory to
# mark, so they are excluded here instead. Nothing in this directory is
# authored into the binary dir, so "generated by Qt" is exactly "under
# CMAKE_CURRENT_BINARY_DIR", and matching on that is enough; our own src/main.cpp
# and src/encoder_controller.cpp keep the full set.
#
# MSVC gets a narrower carve-out (see cmake/CompilerWarnings.cmake) rather
# than the blanket "-w" clang-cl/GCC get: cl has almost nothing to say about
# this code under /W4 - the one exception found so far is C4702 (unreachable
# code) in Qt's own <QtQml/qjsprimitivevalue.h>, from the interpreter
# dispatch qmlcachegen falls back to for GuidedWizard.qml's `var`-typed,
# closure-driven step list (a JS array of objects, not a fixed set of typed
# properties - see qmlcache/*/GuidedWizard_qml.cpp.aotstats after a build for
# exactly which of its bindings took that path). If a later Qt does emit
# something else cl dislikes, that surfaces as a build failure to look at
# rather than as silence, the same as it always has.
#
# This deliberately misses one generated file: AUTOMOC adds
# forge-gui_autogen/mocs_compilation.cpp at generate time, which is after this
# directory's CMakeLists.txt - and therefore this loop - has already run, so
# it never appears in SOURCES here and keeps the full set. That is the outcome
# we want - moc's own output is clean under these flags, and the file pulls in
# our headers, so checking it costs nothing and covers something.
#
# (An earlier version of this file had a second loop here, filtering the same
# SOURCES list by the GENERATED source-file property instead of by path and
# setting COMPILE_OPTIONS to a hardcoded "-w" behind a non-MSVC generator
# expression. It selected the same files this one does - every Qt-generated
# source is both GENERATED and under CMAKE_CURRENT_BINARY_DIR - and ran first,
# so set_source_files_properties() below silently overwrote it every time:
# dead code with no effect on any build. Removed rather than kept "for
# clarity", since it was actively misleading about there being two cases.)
#
# This must run after qt_add_qml_module, which is what adds the sources.
# ---------------------------------------------------------------------------
get_target_property(ICLFORGE_GUI_SOURCES forge-gui SOURCES)
set(ICLFORGE_GUI_GENERATED_SOURCES "")
foreach(source IN LISTS ICLFORGE_GUI_SOURCES)
    if(source MATCHES "^${CMAKE_CURRENT_BINARY_DIR}/.*\\.(cpp|cxx|cc)$")
        list(APPEND ICLFORGE_GUI_GENERATED_SOURCES "${source}")
    endif()
endforeach()

if(ICLFORGE_GUI_GENERATED_SOURCES)
    set_source_files_properties(${ICLFORGE_GUI_GENERATED_SOURCES}
        PROPERTIES COMPILE_OPTIONS "${ICLFORGE_WARNINGS_OFF_FLAG}")
else()
    message(WARNING
        "No Qt-generated sources found on forge-gui. If Qt has changed where it "
        "writes them, they are now being compiled with iclforge::warnings and a "
        "warning in Qt's own output will fail the build.")
endif()

target_link_libraries(forge-gui
    PRIVATE
        iclforge::ac3
        # EncoderController's live-capture/monitor/passthrough panel is a
        # real, load-bearing consumer of this - not incidental.
        iclforge::audio
        # The GUI can save straight to .mkv, .mp4 and .ts, so it needs the muxers the CLI's 'mkv',
        # 'mp4', 'fmp4' and 'ts' commands use - see EncoderController::writeOutput().
        iclforge::containers
        # AC-4 in the codec list, the QC, the player and the object page, through
        # the decoder's and the encoder's public APIs.
        iclforge::ac4
        # TrueHD and MLP: the player, the QC and the encode tab (src/truehd_pcm_source.hpp).
        iclforge::truehd
        # The Karaoke flow's lyrics: any of .lrc, .srt, .ass and .kar is read and written beside the
        # stream as the stream's own UTF-8 .lrc (the same place_lyrics_beside `forge encode lyrics=`
        # uses).
        iclforge::lyrics
        # The Lyrics row's code-page picker: the operating system's conversion of a file that is
        # not UTF-8 or UTF-16, as `forge encode lyrics-encoding=` reads it
        # (apps/shared/text-encoding).
        iclforge::app_text_encoding
        iclforge::warnings
        iclforge::fmt
        # The project file's reader and writer (apps/shared/project), which `forge` compiles in
        # too.
        iclforge::json
        # What the CD+G picture's frames are decoded with (apps/shared/cdg-picture).
        iclforge::lyrics
        # Unlike iclforge::ac3's own PRIVATE, $<BUILD_INTERFACE:...>-wrapped link
        # (libs/ac3/CMakeLists.txt), this app has no intermediate engine
        # library of its own to hang the profiling header pair on the way
        # apps/crucible/CMakeLists.txt and apps/hearth/engine/CMakeLists.txt
        # do for their windows - so forge-gui (and forge_gui_qmltests, apps/forge/gui/tests/qml.cmake's
        # identical pair below) links and includes it directly.
        iclforge::tracy
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Concurrent)
target_include_directories(forge-gui PRIVATE
    "$<IF:$<BOOL:${ICLFORGE_ENABLE_TRACY}>,${CMAKE_SOURCE_DIR}/libs/base/variants/profiling-tracy_enabled,${CMAKE_SOURCE_DIR}/libs/base/variants/profiling-tracy_disabled>")

# A GUI app rather than a console one. MACOSX_BUNDLE moves the binary to
# bin/forge-gui.app/Contents/MacOS/forge-gui, which is where --smoke lives on macOS;
# both properties are ignored on the platform they do not apply to.
set_target_properties(forge-gui PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON)

# ---------------------------------------------------------------------------
# The packaged/installed icon - the .exe's own file icon on Windows, the
# .app bundle's Finder/Dock icon on macOS. Independent of the qrc-embedded
# PNGs above, which only cover the in-app window/taskbar icon. Both source
# files are generated by assets/icon/generate_icons.py.
# ---------------------------------------------------------------------------
if(WIN32)
    # Not auto-enabled just by adding a .rc source below - Ninja (this
    # project's only Windows generator, see CMakePresets.json) needs RC
    # support turned on explicitly, unlike the Visual Studio generators.
    enable_language(RC)

    # rc.exe's own path parsing is happier with forward slashes than the
    # backslashes CMAKE_CURRENT_SOURCE_DIR carries on Windows - avoids the
    # icon path being misread as containing escape sequences.
    set(ICLFORGE_GUI_ICON_ICO "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/icons/iclforge.ico")
    file(TO_CMAKE_PATH "${ICLFORGE_GUI_ICON_ICO}" ICLFORGE_GUI_ICON_ICO)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/icons/forge-gui.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/forge-gui.rc"
        @ONLY)
    target_sources(forge-gui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/forge-gui.rc")
elseif(APPLE)
    set(ICLFORGE_GUI_ICON_ICNS "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/icons/iclforge.icns")
    # MACOSX_PACKAGE_LOCATION is what makes add_executable/qt_add_executable
    # copy this source into Contents/Resources instead of trying to compile
    # it; MACOSX_BUNDLE_ICON_FILE below takes just the bare filename since
    # it's resolved relative to that same Resources directory at bundle time.
    set_source_files_properties("${ICLFORGE_GUI_ICON_ICNS}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources")
    target_sources(forge-gui PRIVATE "${ICLFORGE_GUI_ICON_ICNS}")
    set_target_properties(forge-gui PROPERTIES MACOSX_BUNDLE_ICON_FILE iclforge.icns)

    # GUI AppStream packaging: a custom Info.plist (packaging/macos/Info.plist.in, beside this file). It
    # carried .ac3/.ec3's CFBundleDocumentTypes/UTExportedTypeDeclarations until
    # hearth took them over (packaging/macos/Info.plist.in says why) and declares none now. Supplying
    # a template of our own means opting out of the default Info.plist CMake
    # generates when MACOSX_BUNDLE_INFO_PLIST is left unset, so every variable
    # that default would have substituted is set explicitly here too. These are plain CMake
    # variables (not target properties) because that is what CMake's own
    # bundle-generation logic - the same logic MACOSX_BUNDLE_ICON_FILE's
    # target property above already reaches through - substitutes into
    # packaging/macos/Info.plist.in's ${VAR} tokens.
    set(MACOSX_BUNDLE_EXECUTABLE_NAME "forge-gui")
    set(MACOSX_BUNDLE_BUNDLE_NAME "forge-gui")
    set(MACOSX_BUNDLE_INFO_STRING "${PROJECT_DESCRIPTION}")
    set(MACOSX_BUNDLE_ICON_FILE "iclforge.icns")
    set(MACOSX_BUNDLE_GUI_IDENTIFIER "com.iainchesworthlabs.forge-gui")
    set(MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
    set(MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
    set(MACOSX_BUNDLE_LONG_VERSION_STRING "${PROJECT_VERSION_FULL}")
    set(MACOSX_BUNDLE_COPYRIGHT "Copyright (c) Iain Chesworth")
    set_target_properties(forge-gui PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in")
endif()

# ---------------------------------------------------------------------------
# Deploy Qt's runtime DLLs and QML plugins next to the built exe so it runs
# straight from the build tree. Without this the loader cannot find Qt6Core /
# Qt6Quick and the QtQuick.Controls imports fail to resolve at startup.
#
# Windows only, and not an oversight: ELF and Mach-O builds record the Qt kit's
# library directory in the binary's RPATH, and Qt then locates its own plugins
# and QML modules relative to the install prefix it was built with. So the
# build tree already runs - including under QT_QPA_PLATFORM=offscreen, because
# the kit's own offscreen plugin is found in place rather than needing to be
# copied. Shipping the app elsewhere would still want macdeployqt / linuxdeploy;
# that is a packaging step, not a build one.
# ---------------------------------------------------------------------------
if(WIN32)
    get_filename_component(ICLFORGE_QT_BIN_DIR "${Qt6_DIR}/../../../bin" ABSOLUTE)
    find_program(ICLFORGE_WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt6 windeployqt
        HINTS "${ICLFORGE_QT_BIN_DIR}")

    if(ICLFORGE_WINDEPLOYQT_EXECUTABLE)
        # --plugindir platforms is implicit, but windeployqt only ships the
        # platform plugin the app will actually use (qwindows). The offscreen
        # plugin is added deliberately so the app can be smoke-tested headless
        # in CI and from a script - without it, QT_QPA_PLATFORM=offscreen
        # aborts before any QML is parsed and a "did it start?" check silently
        # proves nothing.
        #
        # --compiler-runtime locates the MSVC redistributable through
        # VCINSTALLDIR, which only exists in a Developer PowerShell. The
        # toolchain files set it up for the configure process, but this command
        # runs under ninja in whatever shell drives the build, so pass it
        # through explicitly - otherwise windeployqt quietly skips the runtime
        # ("Cannot find Visual Studio installation directory") and the deployed
        # tree is incomplete on a machine without VS.
        #
        # Strip the trailing separator MSVC leaves on the value first: the raw
        # "...\Community\VC\" ends the quoted argument with a backslash, which
        # cmd reads as an escaped quote and swallows the rest of the command
        # line ("cmake -E env: no command given").
        set(ICLFORGE_VCINSTALLDIR "$ENV{VCINSTALLDIR}")
        string(REGEX REPLACE "[\\\\/]+$" "" ICLFORGE_VCINSTALLDIR "${ICLFORGE_VCINSTALLDIR}")
        file(TO_CMAKE_PATH "${ICLFORGE_VCINSTALLDIR}" ICLFORGE_VCINSTALLDIR)

        # windeployqt prints "Warning: Cannot find any version of the
        # dxcompiler.dll and dxil.dll." on every run. This is not a missing
        # dependency of ours: windeployqt bundles every qmltooling plugin the
        # Qt kit ships (they can be loaded for QML debugging/profiling at
        # runtime), and one of them - qmldbg_quick3dprofiler.dll, the Quick3D
        # profiler backend - pulls in Qt6Quick3DUtils, which optionally links
        # the DirectX Shader Compiler. forge-gui has no QtQuick3D import anywhere
        # (grep the qml/ tree) and never loads that profiler plugin, so the
        # two DLLs windeployqt cannot find are for a code path this app never
        # takes. Safe to ignore.
        add_custom_command(TARGET forge-gui POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E env "VCINSTALLDIR=${ICLFORGE_VCINSTALLDIR}"
                "${ICLFORGE_WINDEPLOYQT_EXECUTABLE}"
                --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/assets/qml"
                --compiler-runtime
                "$<TARGET_FILE:forge-gui>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${ICLFORGE_QT_BIN_DIR}/../plugins/platforms/qoffscreen$<$<CONFIG:Debug>:d>.dll"
                "$<TARGET_FILE_DIR:forge-gui>/platforms/"
            COMMENT "Deploying Qt runtime dependencies for forge-gui")
    else()
        message(WARNING
            "windeployqt not found next to Qt6 (looked in ${ICLFORGE_QT_BIN_DIR}); "
            "forge-gui.exe will not run standalone from the build tree.")
    endif()
endif()

# ---------------------------------------------------------------------------
# Install + Qt runtime deployment for packaging. qt_generate_deploy_qml_app_script()
# is Qt's CMake-native replacement for windeployqt/macdeployqt at install
# time: it inspects the built target - including scanning its QML files for
# imports, since this is a QQmlApplicationEngine app - and emits an
# install(SCRIPT) that copies the Qt libraries/plugins/QML modules the app
# actually uses next to it (or into the .app bundle on macOS). This is
# separate from the POST_BUILD windeployqt step above, which targets the
# build tree, not an install/package tree.
#
# The plain qt_generate_deploy_app_script() (no "_qml_") looks like the more
# obvious choice and is NOT what this calls: it only runs
# qt6_deploy_runtime_dependencies() (library dependencies), never
# qt6_deploy_qml_imports() - confirmed empirically, a packaged build with it
# produced a completely empty qml/ directory and forge-gui.exe failed outside
# the build tree with "the QML failed to load" (no Fusion style plugin, no
# QtQuick.Controls modules - nothing qmlimportscanner would have caught).
# qt_generate_deploy_qml_app_script() is the QML-aware sibling that actually
# scans src/main.cpp's engine.loadFromModule() and the .qml files, matching what
# the POST_BUILD windeployqt --qmldir call above already does for the build
# tree - including bundling every built-in QtQuick.Controls style (Fusion
# among them), because QQuickStyle::setStyle("Fusion") is a runtime C++ call
# no static QML scan can see is the one actually used.
#
# Linux gets none of this: qt_generate_deploy_qml_app_script() still writes a
# "Prefix = .." qt.conf next to the installed binary even with
# NO_UNSUPPORTED_PLATFORM_ERROR, which misdirects the SYSTEM Qt6's QML import
# path lookup and breaks QtQuick.Controls at startup - confirmed empirically
# in CountdownSolver (R:\CountdownSolver\src\app\CMakeLists.txt), which hit
# this exact bug and documents it in the same place. Linux packaging instead
# relies on the system's own Qt6 install plus a declared runtime dependency on
# it in cmake/Packaging.cmake's DEB generator, which is now written: see that
# file's CPACK_DEBIAN_RUNTIME_PACKAGE_DEPENDS block for the qml6-module-* list
# and, more to the point, for why dpkg-shlibdeps cannot work that list out on
# its own whatever the Qt kit came from. This comment used to say the
# dependency was not implemented "yet" and could not bite in CI because
# ICLFORGE_BUILD_GUI defaults OFF on every Linux preset. Both halves had gone
# stale: .github/workflows/_build.yml's four Linux legs carry `gui: true`
# alongside `packageable: true`, so forge-gui has been going into a released .deb
# with nothing declaring the QML runtime it needs. Do not "fix" the qt.conf
# problem above by adding the WIN32 OR APPLE guard below back in for Linux too.
# ---------------------------------------------------------------------------
include(GNUInstallDirs)

# COMPONENT runtime - see apps/forge/cli/CMakeLists.txt's identical forge install()
# for why.
install(TARGETS forge-gui
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
    BUNDLE DESTINATION "." COMPONENT runtime)

if(WIN32 OR APPLE)
    qt_generate_deploy_qml_app_script(
        TARGET forge-gui
        OUTPUT_SCRIPT ICLFORGE_GUI_DEPLOY_SCRIPT
        NO_UNSUPPORTED_PLATFORM_ERROR)
    # COMPONENT runtime, not left implicit: install(SCRIPT) with no COMPONENT
    # is filed under CPack's own "Unspecified" component, which only runs
    # during a full (non-component-filtered) install - exactly what `cpack`
    # always does here (CPACK_MONOLITHIC_INSTALL for DragNDrop, and the
    # archive/DEB/RPM generators install every requested component in one
    # pass), so this went unnoticed until something did a real
    # component-scoped `cmake --install --component runtime` - .github/
    # workflows/_build.yml's package-macos-universal job, which needs just
    # the runtime component's tree, including this script's copied Qt
    # Frameworks/PlugIns/QML, to lipo-merge against the other architecture's.
    # Without this, that install would silently skip the whole deploy step
    # and stage a forge-gui.app with no Qt inside it.
    install(SCRIPT "${ICLFORGE_GUI_DEPLOY_SCRIPT}" COMPONENT runtime)
endif()

# The same defect the Crucible has, in the same place and for the same reason:
# the deploy script above scans THIS directory for QML imports, tests/qml/
# tst_*.qml all `import QtTest`, and the runtime zip, the NSIS installer and
# the macOS .app have been carrying qml/QtTest/ (plus Qt6Test.dll and
# Qt6QuickTest.dll on Windows, Contents/PlugIns/libquicktestplugin.dylib on
# macOS) ever since. Only forge_gui_qmltests loads any of it, and that binary is
# not installed. cmake/StripQtTestDeployment.cmake has the measurement.
#
# WIN32 OR APPLE, matching the deploy-script block above: a macOS .app keeps
# its deployed Qt inside the bundle rather than beside the executable, and
# cmake/StripQtTestDeployment.cmake now knows that shape too - confirmed
# against a real packages-macos-llvm CI artifact, which shipped both paths
# named above before this guard widened. COMPONENT runtime on the
# install(CODE) below matters as much as it does on install(SCRIPT): a
# component-scoped install runs only the rules tagged for that component, and
# the strip script needs this bundle name set in the same pass it runs in.
if(WIN32 OR APPLE)
    if(APPLE)
        install(CODE "set(_iclforge_macos_bundle_name \"forge-gui\")" COMPONENT runtime)
    endif()
    install(SCRIPT "${CMAKE_SOURCE_DIR}/cmake/StripQtTestDeployment.cmake"
        COMPONENT runtime)
endif()

# ---------------------------------------------------------------------------
# GUI AppStream packaging's Linux leg: what actually puts forge-gui in a desktop's own
# application menu, the gap the roadmap named directly ("forge-gui is absent
# from Linux application menus"). Every file lives under packaging/linux/
# beside this CMakeLists.txt rather than under icons/ (the macOS/Windows
# icon assets .rc.in/.icns wiring above already claims that directory for a
# narrower, per-platform meaning) and installs under the standard XDG/FHS
# paths GNUInstallDirs' own CMAKE_INSTALL_DATADIR already resolves
# correctly for both a system prefix and a package's staging root. COMPONENT
# runtime - same component forge-gui's own binary installs under, so a .deb/
# .rpm split by component (cmake/Packaging.cmake) still ships every one of
# these alongside the executable they describe rather than needing a
# component of its own.
#
# LINUX, not "UNIX AND NOT APPLE": the same variable
# cmake/Packaging.cmake's own CPACK_SYSTEM_NAME block already uses for
# exactly this Linux-not-any-other-Unix distinction (a CMake >= 3.25
# built-in, true only on Linux).
# ---------------------------------------------------------------------------
if(LINUX)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/com.iainchesworthlabs.forge-gui.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
        COMPONENT runtime)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/com.iainchesworthlabs.forge-gui.metainfo.xml"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/metainfo"
        COMPONENT runtime)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/forge-gui-mime.xml"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/mime/packages"
        COMPONENT runtime)
    # Both sizes generate_icons.py already produces (the same two the
    # in-app window/taskbar icon above embeds via qt_add_resources) - the
    # hicolor theme picks whichever fits, same convention every other
    # freedesktop-menu application follows.
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/icons/iclforge-256.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
        RENAME "forge-gui.png"
        COMPONENT runtime)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/theme/assets/icons/iclforge-32.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/32x32/apps"
        RENAME "forge-gui.png"
        COMPONENT runtime)
endif()

# Qt Quick Test coverage for the interactive surfaces above - gated the same
# way tests/ is at the top level, and kept beside the GUI code it exercises
# rather than inside the Qt-free tests/ Catch2 tree.
#
# include(), not add_subdirectory(): apps/forge/gui/tests/qml.cmake's qt_add_executable
# and qt_add_qml_module calls for forge_gui_qmltests need to run in THIS
# directory's own scope, not a nested one - add_subdirectory() creates one,
# and a fresh CI build (never an incrementally-rebuilt local tree, which can
# mask this on stale cached state) then fails: Qt's AUTOMOC "collect
# metatypes JSON" custom command silently does not get generated for a
# target whose executable and QML module registration straddle a directory
# boundary, leaving qmltyperegistrar fed an empty file with no visible error
# unless QT_FORCE_STDERR_LOGGING=1 is also set - confirmed by reproducing
# the CI failure locally with the Release preset. include() keeps
# apps/forge/gui/tests/qml.cmake's own CMAKE_CURRENT_SOURCE_DIR/BINARY_DIR equal to
# this file's, so every path inside it is written relative to apps/forge/gui, not
# apps/forge/gui/tests.
if(ICLFORGE_BUILD_TESTS)
    include(tests/qml.cmake)
endif()
