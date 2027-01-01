# ---------------------------------------------------------------------------
# The Windows installers: one for Forge, one for Hearth and one for Crucible.
#
# cmake/CPackProjectConfig.cmake includes this file when cpack makes an NSIS package. One run of cpack
# makes one installer, and ICLFORGE_INSTALLER says which:
#
#   cpack --preset pack-windows-msvc -G NSIS -D ICLFORGE_INSTALLER=hearth
#
# Each installer:
#   - is for all users, in "%ProgramFiles%\ICL <application>", so it asks for administrator rights.
#     The .zip of the application is the way without them;
#   - makes a Start Menu folder and an entry in "Installed apps";
#   - removes the version that is there first. The folder and the registry key have no version in
#     them, so it finds each earlier one. It does not find the installers up to 1.0.0-rc.1, which
#     had Forge and Hearth in one and wrote the version in the key.
#
# The values go straight to CPack's NSIS.template.in, so "$INSTDIR" and the others are variables of NSIS.
# ---------------------------------------------------------------------------

# cpack sets no policies, and if(IN_LIST) needs one.
cmake_policy(VERSION 3.28)

set(_components_forge runtime)
set(_programs_forge forge)
set(_file_forge iclforge)

set(_components_hearth hearth hearth_player)
set(_programs_hearth hearth hearth-player)
set(_file_hearth iclforge-hearth)

set(_components_crucible crucible)
set(_programs_crucible crucible)
set(_file_crucible iclforge-crucible)

if(NOT ICLFORGE_INSTALLER MATCHES "^(forge|hearth|crucible)$")
    message(FATAL_ERROR "Name the application of the installer: -D ICLFORGE_INSTALLER=forge, hearth or "
        "crucible (it is '${ICLFORGE_INSTALLER}').")
endif()
foreach(_program IN LISTS _programs_${ICLFORGE_INSTALLER})
    if(NOT _program IN_LIST CPACK_ICLFORGE_PROGRAMS)
        message(FATAL_ERROR "This build has no ${_program}, so it cannot make the installer of "
            "${ICLFORGE_INSTALLER}. It has: ${CPACK_ICLFORGE_PROGRAMS}")
    endif()
endforeach()

# The components of this application and no others, in one package without a page to select them.
list(GET CPACK_INSTALL_CMAKE_PROJECTS 0 _build_directory)
list(GET CPACK_INSTALL_CMAKE_PROJECTS 1 _project)
set(CPACK_MONOLITHIC_INSTALL ON)
set(CPACK_INSTALL_CMAKE_PROJECTS "")
foreach(_component IN LISTS _components_${ICLFORGE_INSTALLER})
    list(APPEND CPACK_INSTALL_CMAKE_PROJECTS "${_build_directory}" "${_project}" "${_component}" "/")
endforeach()

set(CPACK_PACKAGE_FILE_NAME "${_file_${ICLFORGE_INSTALLER}}-${CPACK_ICLFORGE_FILE_SUFFIX}")
# "Installed apps" shows it, so a prerelease has its full name there.
set(CPACK_PACKAGE_VERSION "${CPACK_ICLFORGE_VERSION_FULL}")

string(SUBSTRING "${ICLFORGE_INSTALLER}" 0 1 _first)
string(SUBSTRING "${ICLFORGE_INSTALLER}" 1 -1 _rest)
string(TOUPPER "${_first}" _first)
set(_label "${_first}${_rest}")
set(_name "ICL ${_label}")

set(CPACK_PACKAGE_INSTALL_DIRECTORY "${_name}")
set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "${_name}")
set(CPACK_NSIS_PACKAGE_NAME "${_name}")
set(CPACK_NSIS_DISPLAY_NAME "${_name}")
set(CPACK_NSIS_BRANDING_TEXT "${_name} ${CPACK_PACKAGE_VERSION}")
set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
set(CPACK_NSIS_MODIFY_PATH OFF)
set(CPACK_NSIS_COMPRESSOR "/SOLID lzma")
set(CPACK_NSIS_CONTACT "${CPACK_PACKAGE_CONTACT}")
set(CPACK_NSIS_HELP_LINK "${CPACK_PACKAGE_HOMEPAGE_URL}")
set(CPACK_NSIS_URL_INFO_ABOUT "${CPACK_PACKAGE_HOMEPAGE_URL}")
set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_LIST_DIR}/../apps/shared/theme/assets/icons/iclforge.ico")
set(CPACK_NSIS_MUI_UNIICON "${CPACK_NSIS_MUI_ICON}")

# CPack makes the Start Menu entries from this list of programs and labels, and removes them again.
if(ICLFORGE_INSTALLER STREQUAL "forge")
    set(_window forge-gui)
else()
    set(_window "${ICLFORGE_INSTALLER}")
endif()
if(_window IN_LIST CPACK_ICLFORGE_PROGRAMS)
    set(CPACK_PACKAGE_EXECUTABLES "${_window}" "${_label}")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\${_window}.exe")
else()
    set(CPACK_PACKAGE_EXECUTABLES "")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\forge.exe")
endif()

if(ICLFORGE_INSTALLER STREQUAL "forge")
    # A shortcut to forge.exe would open a console and close it again, so its entry is a command
    # prompt with forge on PATH. A shortcut starts in the directory of the last SetOutPath.
    set(CPACK_NSIS_CREATE_ICONS_EXTRA [[
  SetOutPath "$INSTDIR\bin"
  CreateShortCut "$SMPROGRAMS\$STARTMENU_FOLDER\Forge command prompt.lnk" "$SYSDIR\cmd.exe" '/K "set PATH=$INSTDIR\bin;%PATH%"' "$INSTDIR\bin\forge.exe" 0
  SetOutPath "$INSTDIR"]])
    set(CPACK_NSIS_DELETE_ICONS_EXTRA [[
  Delete "$SMPROGRAMS\$MUI_TEMP\Forge command prompt.lnk"]])
endif()

# File types. Hearth plays an .ac3 or .ec3 file when the user opens it. Forge is only in the list of
# "Open with", so the two installers do not compete. An uninstaller takes back only its own values.
# SHChangeNotify (0x8000000) makes Explorer read them again without a new logon.
if(ICLFORGE_INSTALLER STREQUAL "hearth")
    set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS [[
  WriteRegStr HKCR "IclForge.Stream" "" "AC-3 / E-AC-3 Stream"
  WriteRegStr HKCR "IclForge.Stream\DefaultIcon" "" "$INSTDIR\bin\hearth.exe,0"
  WriteRegStr HKCR "IclForge.Stream\shell\open\command" "" '"$INSTDIR\bin\hearth.exe" "%1"'
  WriteRegStr HKCR ".ac3" "" "IclForge.Stream"
  WriteRegStr HKCR ".ec3" "" "IclForge.Stream"
  System::Call 'Shell32::SHChangeNotify(i 0x8000000, i 0, i 0, i 0)']])
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [[
  ReadRegStr $0 HKCR ".ac3" ""
  StrCmp $0 "IclForge.Stream" 0 +2
  DeleteRegValue HKCR ".ac3" ""
  ReadRegStr $0 HKCR ".ec3" ""
  StrCmp $0 "IclForge.Stream" 0 +2
  DeleteRegValue HKCR ".ec3" ""
  DeleteRegKey HKCR "IclForge.Stream"
  System::Call 'Shell32::SHChangeNotify(i 0x8000000, i 0, i 0, i 0)']])
elseif(ICLFORGE_INSTALLER STREQUAL "forge" AND _window IN_LIST CPACK_ICLFORGE_PROGRAMS)
    set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS [[
  WriteRegStr HKCR "IclForge.ForgeStream" "" "AC-3 / E-AC-3 Stream"
  WriteRegStr HKCR "IclForge.ForgeStream\DefaultIcon" "" "$INSTDIR\bin\forge-gui.exe,0"
  WriteRegStr HKCR "IclForge.ForgeStream\shell\open\command" "" '"$INSTDIR\bin\forge-gui.exe" "%1"'
  WriteRegStr HKCR ".ac3\OpenWithProgids" "IclForge.ForgeStream" ""
  WriteRegStr HKCR ".ec3\OpenWithProgids" "IclForge.ForgeStream" ""
  System::Call 'Shell32::SHChangeNotify(i 0x8000000, i 0, i 0, i 0)']])
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [[
  DeleteRegValue HKCR ".ac3\OpenWithProgids" "IclForge.ForgeStream"
  DeleteRegValue HKCR ".ec3\OpenWithProgids" "IclForge.ForgeStream"
  DeleteRegKey HKCR "IclForge.ForgeStream"
  System::Call 'Shell32::SHChangeNotify(i 0x8000000, i 0, i 0, i 0)']])
endif()
