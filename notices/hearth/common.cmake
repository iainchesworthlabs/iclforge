# ---------------------------------------------------------------------------
# What every one of Hearth's programs carries from others: the packages of vcpkg's "hearth" feature
# that libs/sendspin links, Sendspin's time filter, and what the iclforge libraries compile in. The
# licence texts are the copyright files vcpkg installs with each port, and the versions are those vcpkg
# recorded, so a notices file describes what its build links.
#
# notices.cmake (the desktop programs) and sink.cmake (hearth-player and Hearth for Android) include
# this and take from it:
#   ICLFORGE_HEARTH_COMMON_FRAGMENTS   the fragments of notices/fragments/, in order
#   ICLFORGE_HEARTH_COMMON_TOKENS      their {{TOKEN}} values
#   ICLFORGE_HEARTH_COMMON_FILES       their {{FILE:...}} texts
# It reads fmt_VERSION, nlohmann_json_VERSION and FastFloat_VERSION, or the ICLFORGE_*_VERSION of the
# pinned fallbacks (cmake/Fmt.cmake and its neighbours), from the scope it is included in.
# ---------------------------------------------------------------------------
get_filename_component(ICLFORGE_HEARTH_NOTICES_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(ICLFORGE_HEARTH_VCPKG_SHARE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")
if(NOT VCPKG_INSTALLED_DIR OR NOT VCPKG_TARGET_TRIPLET OR NOT IS_DIRECTORY "${ICLFORGE_HEARTH_VCPKG_SHARE}")
    message(FATAL_ERROR
        "notices: Hearth's notices read each dependency's version and licence from vcpkg's installed "
        "tree, and '${ICLFORGE_HEARTH_VCPKG_SHARE}' is not one. Build Hearth through vcpkg's \"hearth\" "
        "feature (-DVCPKG_MANIFEST_FEATURES=hearth).")
endif()

# A port's version as vcpkg recorded it in the port's SPDX document, without vcpkg's own
# port-version suffix ("#1"), which is not the library's.
function(hearth_port_version port out)
    set(spdx "${ICLFORGE_HEARTH_VCPKG_SHARE}/${port}/vcpkg.spdx.json")
    if(NOT EXISTS "${spdx}")
        message(FATAL_ERROR "notices: ${spdx} does not exist, so the ${port} section would name no version")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${spdx}")
    file(READ "${spdx}" json)
    string(JSON version GET "${json}" packages 0 versionInfo)
    string(REGEX REPLACE "#[0-9]+$" "" version "${version}")
    set(${out} "${version}" PARENT_SCOPE)
endfunction()

# {fmt}'s version, from its package or the pinned FetchContent fallback
# (cmake/Fmt.cmake) - the same fmt_VERSION/ICLFORGE_FMT_VERSION choice
# notices/crucible/notices.cmake makes for the identical shared fragment.
if(fmt_VERSION)
    set(ICLFORGE_HEARTH_FMT_VERSION "${fmt_VERSION}")
else()
    set(ICLFORGE_HEARTH_FMT_VERSION "${ICLFORGE_FMT_VERSION}")
endif()
# fast_float's, the same way (cmake/FastFloat.cmake): iclforge::base compiles it in.
if(FastFloat_VERSION)
    set(ICLFORGE_HEARTH_FAST_FLOAT_VERSION "${FastFloat_VERSION}")
else()
    set(ICLFORGE_HEARTH_FAST_FLOAT_VERSION "${ICLFORGE_FAST_FLOAT_VERSION}")
endif()
# nlohmann/json's, the same way (cmake/NlohmannJson.cmake): iclforge::objects compiles it in for
# the scene file's reader, and Hearth's programs link that library.
if(nlohmann_json_VERSION)
    set(ICLFORGE_HEARTH_JSON_VERSION "${nlohmann_json_VERSION}")
else()
    set(ICLFORGE_HEARTH_JSON_VERSION "${ICLFORGE_NLOHMANN_JSON_VERSION}")
endif()

set(ICLFORGE_HEARTH_COMMON_FRAGMENTS cpp-httplib mbedtls mdns libflac)
set(ICLFORGE_HEARTH_COMMON_TOKENS
    "FMT_VERSION=${ICLFORGE_HEARTH_FMT_VERSION}"
    "FMT_USERS=Hearth's programs"
    "JSON_VERSION=${ICLFORGE_HEARTH_JSON_VERSION}"
    "JSON_USERS=Hearth's programs"
    "FAST_FLOAT_VERSION=${ICLFORGE_HEARTH_FAST_FLOAT_VERSION}"
    "FAST_FLOAT_USERS=Hearth's programs")
set(ICLFORGE_HEARTH_COMMON_FILES
    "TIME_FILTER_APACHE=${ICLFORGE_HEARTH_NOTICES_ROOT}/external/time-filter/LICENSE"
    "FMT_MIT=${ICLFORGE_HEARTH_NOTICES_ROOT}/notices/licences/MIT-fmt.txt"
    "JSON_MIT=${ICLFORGE_HEARTH_NOTICES_ROOT}/notices/licences/MIT-nlohmann-json.txt"
    "FAST_FLOAT_MIT=${ICLFORGE_HEARTH_NOTICES_ROOT}/notices/licences/MIT-fast-float.txt")
foreach(port cpp-httplib mbedtls mdns libflac opus)
    hearth_port_version(${port} version)
    string(TOUPPER "${port}" key)
    string(REPLACE "-" "_" key "${key}")
    list(APPEND ICLFORGE_HEARTH_COMMON_TOKENS "${key}_VERSION=${version}")
    list(APPEND ICLFORGE_HEARTH_COMMON_FILES "${key}_COPYRIGHT=${ICLFORGE_HEARTH_VCPKG_SHARE}/${port}/copyright")
endforeach()
# libFLAC's port brings libogg with it, for Ogg FLAC.
if(EXISTS "${ICLFORGE_HEARTH_VCPKG_SHARE}/libogg/copyright")
    hearth_port_version(libogg version)
    list(APPEND ICLFORGE_HEARTH_COMMON_FRAGMENTS libogg)
    list(APPEND ICLFORGE_HEARTH_COMMON_TOKENS "LIBOGG_VERSION=${version}")
    list(APPEND ICLFORGE_HEARTH_COMMON_FILES "LIBOGG_COPYRIGHT=${ICLFORGE_HEARTH_VCPKG_SHARE}/libogg/copyright")
endif()
list(APPEND ICLFORGE_HEARTH_COMMON_FRAGMENTS opus time-filter fmt nlohmann-json fast-float)
