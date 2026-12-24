# ---------------------------------------------------------------------------
# The NOTICES.txt of the sinks that are programs of their own: hearth-player's package
# (apps/hearth/player/CMakeLists.txt) and Hearth for Android's APK
# (apps/hearth/android/app/src/main/cpp/CMakeLists.txt). They carry what common.cmake lists, and no
# Qt, no typeface but Android's, and no firmware.
#
#   iclforge_hearth_sink_notices(<output> VERSION <version> [FONTS])
#
# FONTS adds the shared theme's typefaces, which the Android app draws with.
# ---------------------------------------------------------------------------
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/Notices.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")

function(iclforge_hearth_sink_notices out)
    cmake_parse_arguments(PARSE_ARGV 1 S "FONTS" "VERSION" "")
    set(fragments hearth-header ${ICLFORGE_HEARTH_COMMON_FRAGMENTS})
    set(tokens "VERSION=${S_VERSION}" ${ICLFORGE_HEARTH_COMMON_TOKENS})
    set(files ${ICLFORGE_HEARTH_COMMON_FILES})
    if(S_FONTS)
        list(APPEND fragments hearth-fonts)
        list(APPEND tokens "FONT_USER=Hearth")
        list(APPEND files "OFL=${ICLFORGE_HEARTH_NOTICES_ROOT}/apps/shared/theme/assets/fonts/OFL.txt")
    endif()
    if(ICLFORGE_ENABLE_TRACY)
        list(APPEND fragments tracy)
        if(Tracy_VERSION)
            list(APPEND tokens "TRACY_VERSION=${Tracy_VERSION}")
        else()
            list(APPEND tokens "TRACY_VERSION=(version not reported by the Tracy package)")
        endif()
        list(APPEND tokens "TRACY_USERS=Hearth's programs")
        list(APPEND files "TRACY_BSD=${ICLFORGE_HEARTH_NOTICES_ROOT}/notices/licences/BSD-3-Clause-Tracy.txt")
    endif()
    list(APPEND fragments trademarks)
    iclforge_generate_notices("${out}"
        FRAGMENT_DIR "${ICLFORGE_HEARTH_NOTICES_ROOT}/notices/fragments"
        FRAGMENTS ${fragments}
        TOKENS ${tokens}
        FILES ${files})
endfunction()
