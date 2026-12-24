# VcpkgRoot.cmake - decides which vcpkg checkout this configure uses.
#
# The rules, and the settings that change them, are in the shared module
# cmake/icl/IclVcpkgRoot.cmake (<P> is ICLFORGE there) and in docs/building.md.
# This file calls it, and keeps a shared store usable by both generations of
# the module: a finished checkout is marked .icl-ready by the shared module, and
# was marked .iclforge-ready by the copy that this repository had before. Each
# takes a checkout without its own marker for a half-made one and removes it, so
# worktrees on either side of the change would delete each other's vcpkg. Both
# markers are therefore written. Drop them, and call icl_resolve_vcpkg()
# directly, once no branch or worktree in use has the old copy.
#
# The chosen root is left in ICLFORGE_VCPKG_ROOT_DIR (cache, internal).

include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/icl/IclVcpkgRoot.cmake")

# Gives a checkout that has the marker `from` the marker `to` as well. The
# store's lock is held, so a checkout that another configure is still making is
# waited for rather than taken for a half-made one.
function(_iclforge_vcpkg_share_marker source_dir from to)
    _icl_vcpkg_setting(store ICLFORGE_VCPKG_STORE ICL_VCPKG_STORE)
    _icl_vcpkg_pin("${source_dir}" pin)
    if(NOT store OR NOT pin)
        return()
    endif()
    file(TO_CMAKE_PATH "${store}" store)
    string(SUBSTRING "${pin}" 0 12 short)
    set(dest "${store}/${short}")
    if(NOT EXISTS "${dest}" OR EXISTS "${dest}/${to}")
        return()
    endif()
    file(LOCK "${store}/.lock" GUARD FUNCTION TIMEOUT 3600 RESULT_VARIABLE lock_rc)
    if(lock_rc STREQUAL "0" AND EXISTS "${dest}/${from}" AND NOT EXISTS "${dest}/${to}")
        file(WRITE "${dest}/${to}" "${pin}\n")
    endif()
endfunction()

# Sets CMAKE_TOOLCHAIN_FILE (unless the caller supplied one) and
# ICLFORGE_VCPKG_ROOT_DIR. Must run before project().
function(iclforge_resolve_vcpkg source_dir)
    _iclforge_vcpkg_share_marker("${source_dir}" .iclforge-ready .icl-ready)
    icl_resolve_vcpkg("${source_dir}" ICLFORGE)
    _iclforge_vcpkg_share_marker("${source_dir}" .icl-ready .iclforge-ready)
endfunction()
