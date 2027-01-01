# ---------------------------------------------------------------------------
# The Visual C++ runtime, beside the programs in the Windows packages.
#
# The programs link the runtime as DLLs (msvcp140.dll, vcruntime140.dll and
# others), and Windows does not have these DLLs until some other installer
# brings them. The packages used to carry vc_redist.x64.exe only, which
# windeployqt puts there and which nothing starts: on a computer without the
# runtime, no program of the package started. Microsoft permits a copy of the
# DLLs in the program's own directory, and that needs no administrator.
#
# Each component gets the DLLs, because each one is a .zip of its own. The
# installer of Hearth has two components, and writes the same files again.
#
# tools/ci/check_windows_runtime.py examines the packages.
# ---------------------------------------------------------------------------
if(NOT WIN32 OR NOT MSVC)
    return()
endif()

set(_iclforge_runtime_components "")
if(ICLFORGE_BUILD_CLI OR TARGET forge-gui)
    list(APPEND _iclforge_runtime_components runtime)
endif()
foreach(_iclforge_program IN ITEMS crucible hearth)
    if(TARGET ${_iclforge_program})
        list(APPEND _iclforge_runtime_components ${_iclforge_program})
    endif()
endforeach()
if(TARGET hearth-player)
    list(APPEND _iclforge_runtime_components hearth_player)
endif()
if(NOT _iclforge_runtime_components)
    return()
endif()

# The redistributable directory is beside the tools directory that
# cmake/toolchains/windows.msvc.environment.cmake found:
#   <VS>/VC/Tools/MSVC/<version>  and  <VS>/VC/Redist/MSVC/<version>/<arch>/
# The two versions are not always equal. The newest runtime is correct for each
# toolset from Visual Studio 2015, thus take the newest directory.
set(_iclforge_redist_roots "")
if(DEFINED ENV{VCToolsRedistDir})
    file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" _iclforge_redist)
    string(REGEX REPLACE "/+$" "" _iclforge_redist "${_iclforge_redist}")
    list(APPEND _iclforge_redist_roots "${_iclforge_redist}")
endif()
if(ICLFORGE_MSVC_TOOLS_DIR)
    file(GLOB _iclforge_redist LIST_DIRECTORIES true
        "${ICLFORGE_MSVC_TOOLS_DIR}/../../../Redist/MSVC/[0-9]*")
    list(SORT _iclforge_redist COMPARE NATURAL ORDER DESCENDING)
    list(APPEND _iclforge_redist_roots ${_iclforge_redist})
endif()

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^([Aa][Rr][Mm]64|aarch64)$")
    set(_iclforge_redist_arch arm64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(_iclforge_redist_arch x64)
else()
    set(_iclforge_redist_arch x86)
endif()

set(_iclforge_runtime_dlls "")
foreach(_iclforge_root IN LISTS _iclforge_redist_roots)
    file(GLOB _iclforge_runtime_dlls
        "${_iclforge_root}/${_iclforge_redist_arch}/Microsoft.VC*.CRT/*.dll")
    # Microsoft's arm64 directory has a vcruntime140_1.dll for x64 code. An arm64
    # program cannot load it. If a program links it, the check of the packages fails.
    if(_iclforge_redist_arch STREQUAL "arm64")
        list(FILTER _iclforge_runtime_dlls EXCLUDE REGEX "/vcruntime140_1\\.dll$")
    endif()
    if(_iclforge_runtime_dlls)
        break()
    endif()
endforeach()

if(_iclforge_runtime_dlls)
    list(GET _iclforge_runtime_dlls 0 _iclforge_runtime_directory)
    cmake_path(GET _iclforge_runtime_directory PARENT_PATH _iclforge_runtime_directory)
    foreach(_iclforge_component IN LISTS _iclforge_runtime_components)
        install(FILES ${_iclforge_runtime_dlls}
            DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT ${_iclforge_component})
    endforeach()
    message(STATUS "Visual C++ runtime for the packages: ${_iclforge_runtime_directory}")
else()
    message(WARNING
        "The Visual C++ runtime DLLs were not found (${_iclforge_redist_arch}, looked in "
        "'${_iclforge_redist_roots}'). A package of this build starts only on a computer "
        "that has the Visual C++ Redistributable.")
endif()

unset(_iclforge_redist)
unset(_iclforge_redist_roots)
unset(_iclforge_redist_arch)
unset(_iclforge_runtime_dlls)
unset(_iclforge_runtime_directory)
unset(_iclforge_runtime_components)
