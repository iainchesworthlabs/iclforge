# ---------------------------------------------------------------------------
# Hearth's NOTICES.txt: the third-party software libs/sendspin brings into Hearth's programs,
# plus - on Windows and macOS - the Qt it bundles, assembled by cmake/Notices.cmake from the
# fragments beside this file (and, for
# the Qt section, notices/fragments/, shared rather than copied - see that file's
# header). The licence texts are the copyright files vcpkg installs with each port, and the
# versions are those vcpkg recorded (Qt's from apps/hearth/ui/CMakeLists.txt's own find_package),
# so the file describes what this build actually links and bundles.
#
# Written to ${CMAKE_BINARY_DIR}/notices/hearth/NOTICES.txt. The `hearth` package component (A7,
# apps/hearth/ui/CMakeLists.txt's install() rules) installs it at the package root on Windows and
# macOS and under share/doc/iclforge-hearth/ on Linux; the test sink, unpackaged, does not.
# hearth-player's package has a file of its own, without Qt, the fonts or the firmware (sink.cmake).
#
# include()d from apps/hearth/CMakeLists.txt for a full Sendspin build only, AFTER that file's
# add_subdirectory(ui) - this file's Qt section needs ui/'s own PARENT_SCOPE exports
# (ICLFORGE_HEARTH_UI_QT_FOUND, ICLFORGE_HEARTH_UI_QT_VERSION), which only exist once ui/ has run. A
# core-only build (ICLFORGE_SENDSPIN_CORE_ONLY) skips ui/ along with this file entirely, so
# neither var is ever read there.
# ---------------------------------------------------------------------------
include(Notices)

set(ICLFORGE_HEARTH_NOTICES_DIR "${CMAKE_CURRENT_LIST_DIR}")
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")

set(ICLFORGE_HEARTH_NOTICE_FRAGMENTS hearth-header ${ICLFORGE_HEARTH_COMMON_FRAGMENTS})

# Qt, bundled into the package on Windows (beside hearth.exe) and inside
# hearth.app on macOS - apps/hearth/ui/CMakeLists.txt's windeployqt /
# qt_generate_deploy_qml_app_script install rules (A7). Linux links the
# system Qt and ships none, the same split
# notices/crucible/platform/<os>/components.cmake makes per platform for
# Crucible. ICLFORGE_HEARTH_UI_QT_FOUND/ICLFORGE_HEARTH_UI_QT_VERSION are that ui/
# directory's own PARENT_SCOPE exports (see its comment); reaching this file
# at all depends on apps/hearth/CMakeLists.txt add_subdirectory()'ing ui/
# first, which the "not defined" branch below is guarding against regressing.
if((WIN32 OR APPLE OR LINUX) AND NOT DEFINED ICLFORGE_HEARTH_UI_QT_FOUND)
    message(FATAL_ERROR
        "notices: ICLFORGE_HEARTH_UI_QT_FOUND is not defined. apps/hearth/CMakeLists.txt must "
        "add_subdirectory(ui) before include()ing notices/notices.cmake, or this file "
        "cannot tell whether the hearth package bundles Qt.")
endif()

set(ICLFORGE_HEARTH_QT_PAYLOAD "")
set(ICLFORGE_HEARTH_QT_LOOKUP "")
if(ICLFORGE_HEARTH_UI_QT_FOUND AND (WIN32 OR APPLE))
    # Found and bundled but blank would mean the version export above broke
    # loose from the find_package it travels with - the same failure
    # notices/forge/notices.cmake guards against for apps/forge/gui, and for the
    # same reason: an unfilled {{QT_VERSION}} still passes
    # iclforge_generate_notices's leftover check (a token is substituted with
    # nothing, not left as a marker), so a shipped "Qt " with an empty
    # source URL would otherwise pass silently.
    if(NOT ICLFORGE_HEARTH_UI_QT_VERSION)
        message(FATAL_ERROR
            "notices: Qt6 was found for hearth and this platform bundles it into the "
            "hearth package, but ICLFORGE_HEARTH_UI_QT_VERSION is empty, so the Qt section "
            "would name no version and its source URL would point nowhere. "
            "apps/hearth/ui/CMakeLists.txt exports it with set(... PARENT_SCOPE) beside "
            "its find_package(Qt6).")
    endif()
    list(INSERT ICLFORGE_HEARTH_NOTICE_FRAGMENTS 1 qt-bundled)
    if(WIN32)
        set(ICLFORGE_HEARTH_QT_PAYLOAD
            "hearth.exe loads (bin/Qt6*.dll, plugins/, qml/\nand translations/)")
        set(ICLFORGE_HEARTH_QT_LOOKUP
            "they are looked up by name from the directories\nbin/qt.conf points at.")
    elseif(APPLE)
        set(ICLFORGE_HEARTH_QT_PAYLOAD
            "hearth loads from inside its application bundle\n(Contents/Frameworks/, Contents/PlugIns/ and\nContents/Resources/)")
        set(ICLFORGE_HEARTH_QT_LOOKUP
            "they are loaded from inside the\napplication bundle, by the install names each Mach-O file records.")
    endif()
endif()
# Tracy's version, from its package - the same Tracy_VERSION/"not reported" choice
# notices/crucible/notices.cmake makes for the identical shared fragment (see the
# ICLFORGE_ENABLE_TRACY block below for why this is computed unconditionally).
if(Tracy_VERSION)
    set(ICLFORGE_HEARTH_TRACY_VERSION "${Tracy_VERSION}")
else()
    set(ICLFORGE_HEARTH_TRACY_VERSION "(version not reported by the Tracy package)")
endif()
string(REGEX MATCH "^[0-9]+\\.[0-9]+" ICLFORGE_HEARTH_QT_SERIES "${ICLFORGE_HEARTH_UI_QT_VERSION}")

set(ICLFORGE_HEARTH_NOTICE_TOKENS "VERSION=${PROJECT_VERSION_FULL}" ${ICLFORGE_HEARTH_COMMON_TOKENS})
set(ICLFORGE_HEARTH_NOTICE_FILES ${ICLFORGE_HEARTH_COMMON_FILES})
list(APPEND ICLFORGE_HEARTH_NOTICE_FRAGMENTS hearth-fonts hearth-lvgl
       hearth-firmware material-symbols sendspin-js trademarks)
# The player page that hearth_engine has compiled in (apps/hearth/web), so in this file and not in
# common.cmake: hearth-player and Hearth for Android do not link the engine.
file(READ "${CMAKE_SOURCE_DIR}/external/sendspin-js/package-lock.json" ICLFORGE_HEARTH_SENDSPIN_JS_LOCK)
foreach(package sendspin/sendspin-js noble/ciphers noble/curves noble/hashes)
    string(JSON version GET "${ICLFORGE_HEARTH_SENDSPIN_JS_LOCK}" packages "node_modules/@${package}" version)
    string(REGEX REPLACE "^sendspin/" "" key "${package}")
    string(REGEX REPLACE "[-/]" "_" key "${key}")
    string(TOUPPER "${key}_VERSION" key)
    list(APPEND ICLFORGE_HEARTH_NOTICE_TOKENS "${key}=${version}")
endforeach()
# Tracy's client library: hearth_engine (engine/CMakeLists.txt) links iclforge::tracy
# unconditionally, which only pulls in Tracy::TracyClient - and so is only worth
# disclosing - when ICLFORGE_ENABLE_TRACY is on (cmake/Tracy.cmake). Same fact,
# same fragment (found via the notices/fragments FRAGMENT_DIR entry
# below, not copied) and same conditional as notices/crucible/notices.cmake's
# own tracy section.
if(ICLFORGE_ENABLE_TRACY)
    list(APPEND ICLFORGE_HEARTH_NOTICE_FRAGMENTS tracy)
endif()
list(APPEND ICLFORGE_HEARTH_NOTICE_TOKENS
    "QT_VERSION=${ICLFORGE_HEARTH_UI_QT_VERSION}"
    "QT_SERIES=${ICLFORGE_HEARTH_QT_SERIES}"
    "QT_PAYLOAD=${ICLFORGE_HEARTH_QT_PAYLOAD}"
    "QT_LOOKUP=${ICLFORGE_HEARTH_QT_LOOKUP}"
    # fonts and tracy are notices/fragments/ fragments shared
    # verbatim across applications (like qt-bundled above) - these are Hearth's own
    # values for the tokens they each leave for the including app to fill.
    "FONT_USER=Hearth"
    "TRACY_VERSION=${ICLFORGE_HEARTH_TRACY_VERSION}"
    "TRACY_USERS=Hearth's programs")
# LGPL3 is read only when qt-bundled is actually in the fragment list above; OFL is
# read by the unconditional fonts fragment just added; LVGL_MIT and
# ESP_IDF_COMPONENTS by the unconditional hearth-lvgl and hearth-firmware fragments (LVGL
# and ESP-IDF are in the ESP32 sinks' firmware images, not in these programs, and are named
# here because the notices are the one place Hearth shows what its releases carry from
# others; notices/licences/ESP-IDF-components.txt is made by
# tools/generators/gen_esp_idf_notices.py); MATERIAL_SYMBOLS_
# LICENSE by the unconditional material-symbols fragment; TRACY_BSD only when
# ICLFORGE_ENABLE_TRACY added tracy above. iclforge_generate_notices ignores a {{FILE:...}}
# marker no fragment mentions, so passing all of them here unconditionally is safe
# regardless of platform, Qt-bundling or ICLFORGE_ENABLE_TRACY.
list(APPEND ICLFORGE_HEARTH_NOTICE_FILES
    "LGPL3=${CMAKE_SOURCE_DIR}/notices/licences/LGPL-3.0.txt"
    "OFL=${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts/OFL.txt"
    "LVGL_MIT=${CMAKE_SOURCE_DIR}/notices/licences/MIT-lvgl.txt"
    "ESP_IDF_COMPONENTS=${CMAKE_SOURCE_DIR}/notices/licences/ESP-IDF-components.txt"
    "MATERIAL_SYMBOLS_LICENSE=${CMAKE_SOURCE_DIR}/apps/shared/theme/assets/fonts/MaterialSymbolsSharp-Apache-2.0.txt"
    "SENDSPIN_JS_APACHE=${CMAKE_SOURCE_DIR}/external/sendspin-js/LICENSE"
    "NOBLE_MIT=${CMAKE_SOURCE_DIR}/notices/licences/MIT-noble.txt"
    "TRACY_BSD=${CMAKE_SOURCE_DIR}/notices/licences/BSD-3-Clause-Tracy.txt")

if(NOT ICLFORGE_HEARTH_NOTICES_FILE)
    message(FATAL_ERROR
        "notices: ICLFORGE_HEARTH_NOTICES_FILE is not set. apps/hearth/CMakeLists.txt sets it before "
        "add_subdirectory(ui) and include()ing this file, precisely so ui/'s own install() "
        "rules and this generator agree on the same path without either having to run first.")
endif()
iclforge_generate_notices("${ICLFORGE_HEARTH_NOTICES_FILE}"
    # One directory for all three programs: the trademark paragraph and the Qt section (bundled
    # verbatim, tokenised - cmake/Notices.cmake's header says why it is shared rather than
    # copied) are the same text for every application that includes them, and hearth-header
    # and hearth-fonts are Hearth's own.
    FRAGMENT_DIR "${CMAKE_SOURCE_DIR}/notices/fragments"
    FRAGMENTS ${ICLFORGE_HEARTH_NOTICE_FRAGMENTS}
    TOKENS ${ICLFORGE_HEARTH_NOTICE_TOKENS}
    FILES ${ICLFORGE_HEARTH_NOTICE_FILES})
message(STATUS "Hearth notices : sections: ${ICLFORGE_HEARTH_NOTICE_FRAGMENTS}")
