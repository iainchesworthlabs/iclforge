# ---------------------------------------------------------------------------
# CPack packaging. Included once, from the top-level CMakeLists.txt, after
# every target's install() rules have been declared.
#
# A plain ZIP archive is always offered (needs no external tool). Platform-
# native formats are layered on top when the packaging tool for that format is
# actually available, so `cpack` degrades gracefully instead of failing
# outright. Which targets end up in a package is decided entirely by which
# install() rules ran - forge's runs unconditionally (ICLFORGE_BUILD_CLI
# defaults ON), forge-gui's only when ICLFORGE_BUILD_GUI is ON - so no extra
# gating is needed here for that.
#
# CMakePresets.json's packagePresets deliberately carry no "generators"
# field: `cpack --preset` passes that field to cpack as -G on the command
# line, which overrides the CPACK_GENERATOR list computed below.
# ---------------------------------------------------------------------------

set(CPACK_PACKAGE_NAME "iclforge")
set(CPACK_PACKAGE_VENDOR "Iain Chesworth Labs")
set(CPACK_PACKAGE_CONTACT "Iain Chesworth")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_PACKAGE_VERSION_MAJOR "${PROJECT_VERSION_MAJOR}")
set(CPACK_PACKAGE_VERSION_MINOR "${PROJECT_VERSION_MINOR}")
set(CPACK_PACKAGE_VERSION_PATCH "${PROJECT_VERSION_PATCH}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "iclforge")

# The version that dpkg and rpm compare. CPack's own default is M.M.P, which gives a prerelease the
# version of its final release: apt and dnf would then never replace 1.0.0-rc.1 with 1.0.0. In both
# formats "~" sorts before the end of the string, so 1.0.0~rc.1 is older than 1.0.0. "-" does not do
# this: in both formats it starts the package's own revision. The file names have "." for the "~",
# because GitHub makes that change to an asset's name, and SHA512SUMS must name the file as it is.
set(ICLFORGE_LINUX_PACKAGE_VERSION "${PROJECT_VERSION}")
if(NOT PROJECT_VERSION_PRERELEASE STREQUAL "")
    string(REPLACE "-" "." _iclforge_prerelease "${PROJECT_VERSION_PRERELEASE}")
    string(APPEND ICLFORGE_LINUX_PACKAGE_VERSION "~${_iclforge_prerelease}")
    unset(_iclforge_prerelease)
endif()
string(REPLACE "~" "." ICLFORGE_LINUX_FILE_VERSION "${ICLFORGE_LINUX_PACKAGE_VERSION}")

# The names of the files. Each one says the product, the full version, the system and the processor:
#
#   <product>-<version>-<system>-<processor>.<ext>     iclforge-hearth-1.0.0-windows-x86_64.exe
#   <product>_<version>_<processor>.deb                iclforge-hearth_1.0.0_amd64.deb
#   <product>-<version>-1.<processor>.rpm              iclforge-hearth-1.0.0-1.x86_64.rpm
#
# The last two are what dpkg and rpm call a package, with their own words for the processor. Virtual
# Serial Studio and ARINC Data Loader use the same pattern. .github/workflows/_build.yml writes the
# names of the files that CPack does not make (macOS, AppImage, Android), and release.yml refuses a
# release without one of the names that it lists.
if(WIN32)
    set(ICLFORGE_PACKAGE_SYSTEM "windows")
elseif(APPLE)
    set(ICLFORGE_PACKAGE_SYSTEM "macos")
else()
    string(TOLOWER "${CMAKE_SYSTEM_NAME}" ICLFORGE_PACKAGE_SYSTEM)
endif()
# macOS: the processor of the build, which is not always that of the host.
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(_iclforge_processor "${CMAKE_OSX_ARCHITECTURES}")
else()
    set(_iclforge_processor "${CMAKE_SYSTEM_PROCESSOR}")
endif()
string(TOLOWER "${_iclforge_processor}" _iclforge_processor)
if(_iclforge_processor MATCHES ";")
    set(ICLFORGE_PACKAGE_PROCESSOR "universal")
elseif(_iclforge_processor MATCHES "^(arm64|aarch64)$")
    set(ICLFORGE_PACKAGE_PROCESSOR "arm64")
elseif(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(ICLFORGE_PACKAGE_PROCESSOR "x86")
elseif(_iclforge_processor MATCHES "^(amd64|x86_64|x64)$")
    set(ICLFORGE_PACKAGE_PROCESSOR "x86_64")
else()
    set(ICLFORGE_PACKAGE_PROCESSOR "${_iclforge_processor}")
endif()
unset(_iclforge_processor)

set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
set(CPACK_VERBATIM_VARIABLES ON)

# A <package>.sha512 file beside every package, so a release can publish a
# checksum without a separate sha512sum pass over the packages/ directory.
set(CPACK_PACKAGE_CHECKSUM "SHA512")

# The archives are .tar.gz on Linux and .zip on the others.
if(LINUX)
    set(CPACK_GENERATOR "TGZ")
else()
    set(CPACK_GENERATOR "ZIP")
endif()

# Per-generator override, sourced by cpack itself once per generator in a
# multi-generator run - see cmake/CPackProjectConfig.cmake for why DragNDrop
# needs one (CPACK_COMPONENTS_GROUPING below is global CPack state, and
# DragNDrop reads the same value the archive generators use to split).
set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_CURRENT_LIST_DIR}/CPackProjectConfig.cmake")

if(WIN32)
    # The installers, one for each application, are made only when cpack gets the generator and the
    # application by name, because one cpack run makes one installer:
    #
    #   cpack --preset pack-windows-msvc -G NSIS -D ICLFORGE_INSTALLER=forge
    #   cpack --preset pack-windows-msvc -G NSIS -D ICLFORGE_INSTALLER=hearth
    #   cpack --preset pack-windows-msvc -G NSIS -D ICLFORGE_INSTALLER=crucible
    #
    # cmake/WindowsInstaller.cmake has their settings. cpack reads it when it runs, and it knows only
    # the variables whose names start with CPACK_.
    set(CPACK_ICLFORGE_VERSION_FULL "${PROJECT_VERSION_FULL}")
    set(CPACK_ICLFORGE_FILE_SUFFIX
        "${PROJECT_VERSION_FULL}-${ICLFORGE_PACKAGE_SYSTEM}-${ICLFORGE_PACKAGE_PROCESSOR}")
    set(CPACK_ICLFORGE_PROGRAMS "")
    foreach(_iclforge_program IN ITEMS forge forge-gui hearth hearth-player crucible)
        if(TARGET ${_iclforge_program})
            list(APPEND CPACK_ICLFORGE_PROGRAMS ${_iclforge_program})
        endif()
    endforeach()
    unset(_iclforge_program)
elseif(APPLE)
    list(APPEND CPACK_GENERATOR "DragNDrop")
elseif(UNIX)
    find_program(ICLFORGE_DPKG_DEB_EXECUTABLE dpkg-deb)
    if(ICLFORGE_DPKG_DEB_EXECUTABLE)
        list(APPEND CPACK_GENERATOR "DEB")
        set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${CPACK_PACKAGE_VENDOR}")
        set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
        set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
        set(CPACK_DEBIAN_PACKAGE_VERSION "${ICLFORGE_LINUX_PACKAGE_VERSION}")
        # For the names of the packages below. CPack asks dpkg the same question for the field.
        execute_process(
            COMMAND dpkg --print-architecture
            OUTPUT_VARIABLE ICLFORGE_DEB_ARCHITECTURE
            OUTPUT_STRIP_TRAILING_WHITESPACE
            COMMAND_ERROR_IS_FATAL ANY)

        # The QML modules forge-gui needs, declared by hand, because nothing
        # automatic can find them. Two separate gaps, and only the first is
        # the one usually talked about:
        #
        #   dpkg-shlibdeps reads a binary's DT_NEEDED entries and asks dpkg
        #   which *installed apt package* owns each .so. It resolves the Qt
        #   LIBRARIES that way when the kit is the distribution's own (the
        #   CI legs install qt6-base-dev/qt6-declarative-dev, so it does),
        #   and silently drops anything it cannot map - which is what
        #   happens with a private prebuilt kit from aqtinstall or a
        #   relocated archive. CountdownSolver hit that case in its own
        #   packaging (the comment in R:\CountdownSolver\cmake\Packaging.cmake)
        #   and works around it exactly this way.
        #
        #   A QML import is invisible to shlibdeps in EVERY case, distro kit
        #   or not. `import QtQuick.Controls` is resolved at run time by the
        #   QML engine walking its import paths for a qmldir and a plugin;
        #   none of that reaches the executable's ELF headers, so no
        #   library-level scan can ever see it. Debian and Ubuntu split
        #   those modules into one qml6-module-* package each, so a .deb
        #   without them installs cleanly and then dies at the first import
        #   - which is what the released .deb has been doing.
        #
        # The list is forge-gui's own imports, read off apps/forge/gui/assets/qml/*.qml, not
        # copied from the Crucible pass in .github/workflows/_build.yml: the
        # two windows import different things. forge-gui imports QtQuick,
        # QtQuick.Controls, QtQuick.Dialogs, QtQuick.Layouts, QtQuick.Window
        # and QtCore (Main.qml's Settings). Crucible additionally imports
        # QtQuick.Effects, Qt.labs.platform and QtQuick3D and none of those
        # belong here; crucible is its own component with its own Depends
        # further down. Four entries are named that no .qml file imports:
        #   qml6-module-qtquick-templates       what QtQuick.Controls is
        #                                       implemented on top of
        #   qml6-module-qtqml-models            named in QtQuick's own qmldir;
        #   qml6-module-qtqml-workerscript      the first is where the delegate
        #                                       model behind this window's
        #                                       ListView and its Repeaters
        #                                       comes from
        #   qml6-module-qt-labs-folderlistmodel QtQuick.Dialogs' non-native
        #                                       FileDialog/FolderDialog
        #                                       fallback, which is what runs
        #                                       where no XDG portal answers
        # Each of those is already pulled in by the package above it on
        # Ubuntu 26.04, so naming them changes nothing there. They are named
        # because this package should state what it needs rather than
        # inherit it from another package's Depends field, which that
        # package is free to change.
        #
        # Only when the GUI is in the package. A CLI-only .deb
        # (ICLFORGE_BUILD_GUI=OFF, still the default on every Linux preset in
        # CMakePresets.json) links no Qt at all, and pulling the whole QML
        # runtime onto a machine that asked for forge would be a regression.
        # The Qt libraries themselves stay with shlibdeps, which resolves
        # them from an apt kit; a private kit needs them added here too, and
        # the first gap above is the reason why.
        if(ICLFORGE_BUILD_GUI)
            set(ICLFORGE_GUI_QML_MODULES
                qml6-module-qtcore
                qml6-module-qtqml-models
                qml6-module-qtqml-workerscript
                qml6-module-qtquick
                qml6-module-qtquick-controls
                qml6-module-qtquick-dialogs
                qml6-module-qtquick-layouts
                qml6-module-qtquick-templates
                qml6-module-qtquick-window
                qml6-module-qt-labs-folderlistmodel)
            # Debian wants one comma-separated field and a CMake list is
            # semicolon-separated, so the join happens here rather than being
            # left to CPack - CPACK_VERBATIM_VARIABLES (top of this file)
            # passes the value through exactly as written. No version floors:
            # every one of these arrived with Qt 6 itself, and the Qt version
            # floor that does matter is already carried by the library
            # dependencies shlibdeps writes.
            list(JOIN ICLFORGE_GUI_QML_MODULES ", " CPACK_DEBIAN_RUNTIME_PACKAGE_DEPENDS)
        endif()

        # Component-aware packaging, OFF by default for the DEB generator -
        # without this, CPack ignores CPACK_COMPONENTS_ALL/GROUP entirely and
        # bundles every install()'d file (forge AND the full library SDK)
        # into one monolithic .deb, confirmed empirically against a real
        # `dpkg-deb -c` of this project's own pre-split output. Turning it on
        # is what makes runtime/library/libruntime become three independent
        # .deb files instead. CPACK_COMPONENTS_GROUPING's file-level default
        # (below) merges library+libruntime into one "dev" archive for ZIP/
        # TGZ - cmake/CPackProjectConfig.cmake overrides that back to IGNORE
        # for exactly the DEB/RPM passes, so those two stay three separate
        # packages instead of collapsing to the archives' two.
        set(CPACK_DEB_COMPONENT_INSTALL ON)

        # Package-name overrides: without these, CPack derives
        # <name>-<component> for every component once component install is
        # on (e.g. "iclforge-runtime"), which both renames today's existing
        # forge package and ignores Debian's own libFOO/libFOO-dev naming
        # convention for the library halves.
        set(CPACK_DEBIAN_RUNTIME_PACKAGE_NAME "iclforge")
        set(CPACK_DEBIAN_LIBRUNTIME_PACKAGE_NAME "libiclforge1")
        set(CPACK_DEBIAN_LIBRARY_PACKAGE_NAME "libiclforge-dev")
        # dpkg's own form, <name>_<version>_<arch>.deb. Without these, CPack adds the name of the
        # component to the name of the archive.
        foreach(_iclforge_component IN ITEMS RUNTIME LIBRUNTIME LIBRARY)
            set(CPACK_DEBIAN_${_iclforge_component}_FILE_NAME
                "${CPACK_DEBIAN_${_iclforge_component}_PACKAGE_NAME}_${ICLFORGE_LINUX_FILE_VERSION}_${ICLFORGE_DEB_ARCHITECTURE}.deb")
        endforeach()
        unset(_iclforge_component)
        # Crucible (Crucible cross-platform promotion): its own package, since it is its
        # own download everywhere else. shlibdeps resolves libpipewire-0.3 and
        # the Qt runtime from the binary; what it cannot see is that the
        # application needs the PipeWire *daemon* and a session manager
        # running, which is a Depends on the service packages, not a library.
        # No ALSA dependency, on purpose: apps/crucible/CMakeLists.txt refuses
        # to build against the ALSA backend at all.
        set(CPACK_DEBIAN_CRUCIBLE_PACKAGE_NAME "iclforge-crucible")
        set(CPACK_DEBIAN_CRUCIBLE_FILE_NAME
            "iclforge-crucible_${ICLFORGE_LINUX_FILE_VERSION}_${ICLFORGE_DEB_ARCHITECTURE}.deb")
        set(CPACK_DEBIAN_CRUCIBLE_PACKAGE_SECTION "sound")
        set(CPACK_DEBIAN_CRUCIBLE_PACKAGE_DEPENDS "pipewire, wireplumber | pipewire-media-session")
        # The extended Debian description for this component. The synopsis -
        # the first line, what `apt show` headlines - is the project-wide
        # CPACK_PACKAGE_DESCRIPTION_SUMMARY on every component's package, and
        # this CPack offers no per-component override of it that took effect
        # when tried (both CPACK_COMPONENT_<C>_DESCRIPTION and this variable
        # feed only the indented part). So the crucible .deb headlines as the
        # library and says what it is on the next line. Cosmetic, and noted in
        # docs/releasing.md rather than hidden. CPack puts one space before
        # every line of the value, so the lines carry none of their own: a
        # line that starts with a space comes out with two, which Debian
        # displays as preformatted text.
        set(CPACK_DEBIAN_CRUCIBLE_DESCRIPTION
            "Crucible captures each application separately and places it as an
object in a live Dolby Atmos scene. Drag an application to a place in the
room and the result streams to a receiver as E-AC-3 JOC, or as Dolby
Digital, multichannel PCM or stereo, following the hardware. It needs a
running PipeWire session; the silent device that applications play into is
a PipeWire node Crucible creates while it runs.")

        # The -dev package's headers/static-archives are useless without a
        # matching runtime .so to actually link and load - and since this
        # project makes no ABI-compatibility promise pre-1.0 (see
        # libs/ac3/CMakeLists.txt's SOVERSION comment), the pin has to be
        # exact, not a >= floor. libiclforge1 itself declares no such
        # dependency the other way: it is a plain .so with no headers or
        # symlink of its own, valid to have installed alone.
        # The version is the one that CPACK_DEBIAN_PACKAGE_VERSION gives the runtime package. Not
        # CPACK_PACKAGE_VERSION: include(CPack) computes that, further down this file, so here it
        # is still unset and the line would read "libiclforge1 (= )".
        set(CPACK_DEBIAN_LIBRARY_PACKAGE_DEPENDS "libiclforge1 (= ${ICLFORGE_LINUX_PACKAGE_VERSION})")

        # hearth, the desktop reference player (Hearth phase A7): its own
        # package, since like Crucible it is its own download
        # everywhere else - and unlike Crucible, this one ships DEB, RPM and
        # TGZ in CI,
        # with no local-only caveat, because there is no test-signed driver
        # or PipeWire dependency holding it back the way Crucible's own
        # comment further down explains for that component's RPM.
        if(TARGET hearth)
            set(CPACK_DEBIAN_HEARTH_PACKAGE_NAME "iclforge-hearth")
            set(CPACK_DEBIAN_HEARTH_FILE_NAME
                "iclforge-hearth_${ICLFORGE_LINUX_FILE_VERSION}_${ICLFORGE_DEB_ARCHITECTURE}.deb")
            set(CPACK_DEBIAN_HEARTH_PACKAGE_SECTION "sound")
            set(CPACK_DEBIAN_HEARTH_DESCRIPTION
                "Hearth is the desktop player. It plays AC-3, E-AC-3 (with Dolby
Atmos objects) and AC-4, decodes to a chosen speaker layout with each
format's decoder settings, and plays to a local device or to a group of
Sendspin network sinks. AC-3 and E-AC-3 streams can also be sent to a
receiver over HDMI or S/PDIF as a bitstream. In a group, the ESP32 sinks take
AC-3 and E-AC-3 only.")
            # The QML modules THIS window's own qml/*.qml files import today
            # (apps/hearth/ui/assets/qml/, plus the shared family components it
            # copies from apps/shared/theme/assets/qml/) - the same shlibdeps gap and the
            # same reasoning as CPACK_DEBIAN_RUNTIME_PACKAGE_DEPENDS's own
            # comment above: a QML import is invisible to a library-level
            # scan in every case, distro kit or not, so this states what the
            # window needs rather than inheriting it from forge-gui's own list,
            # which imports a different set (QtQuick.Window and QtCore among
            # them - this window imports neither yet). Two entries named
            # that no .qml file imports directly, for the same reason
            # forge-gui's own four are: qml6-module-qtquick-templates is what
            # QtQuick.Controls is implemented on top of, and
            # qml6-module-qt-labs-folderlistmodel is QtQuick.Dialogs'
            # non-native FileDialog fallback, which is what runs where no
            # XDG portal answers. Revisit this list as later A5 slices add
            # imports - the window's own settings page (QtCore's Settings),
            # its queue list (a ListView/Repeater, which is where
            # qml6-module-qtqml-models and qml6-module-qtqml-workerscript
            # would come from) and its speaker layout diagram are none of
            # them here yet.
            set(ICLFORGE_HEARTH_QML_MODULES
                qml6-module-qtquick
                qml6-module-qtquick-controls
                qml6-module-qtquick-dialogs
                qml6-module-qtquick-layouts
                qml6-module-qtquick-templates
                qml6-module-qt-labs-folderlistmodel)
            list(JOIN ICLFORGE_HEARTH_QML_MODULES ", " CPACK_DEBIAN_HEARTH_PACKAGE_DEPENDS)
        endif()

        # hearth-player, the sink with no window (docs/hearth/player.md): its own package, so that a
        # headless box takes it without Qt. shlibdeps finds what it links.
        if(TARGET hearth-player)
            set(CPACK_DEBIAN_HEARTH_PLAYER_PACKAGE_NAME "iclforge-hearth-player")
            set(CPACK_DEBIAN_HEARTH_PLAYER_FILE_NAME
                "iclforge-hearth-player_${ICLFORGE_LINUX_FILE_VERSION}_${ICLFORGE_DEB_ARCHITECTURE}.deb")
            set(CPACK_DEBIAN_HEARTH_PLAYER_PACKAGE_SECTION "sound")
            set(CPACK_DEBIAN_HEARTH_PLAYER_DESCRIPTION
                "hearth-player makes this computer a network sink. Hearth, or another
Sendspin server, plays to it, and it plays through the computer's sound
device at the same moment as the other rooms of the group. It takes AC-3,
E-AC-3 (with Dolby Atmos objects), AC-4, TrueHD, PCM, FLAC and Opus, renders
to a chosen speaker layout, and prints the words of a song as they are sung.
It runs in a terminal and has no window.")
        endif()
    endif()

    find_program(ICLFORGE_RPMBUILD_EXECUTABLE rpmbuild)
    if(ICLFORGE_RPMBUILD_EXECUTABLE)
        list(APPEND CPACK_GENERATOR "RPM")
        set(CPACK_RPM_PACKAGE_VERSION "${ICLFORGE_LINUX_PACKAGE_VERSION}")
        set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later")
        set(CPACK_RPM_PACKAGE_GROUP "Applications/Multimedia")
        set(CPACK_RPM_PACKAGE_AUTOREQPROV ON)

        # Same reasoning and the same three-way split as the DEB block above,
        # RPM's own equivalent switch and per-component variable names.
        # "-devel" rather than "-dev": Fedora/RHEL/openSUSE package-naming
        # convention for a development package, where Debian/Ubuntu use "-dev".
        set(CPACK_RPM_COMPONENT_INSTALL ON)
        set(CPACK_RPM_RUNTIME_PACKAGE_NAME "iclforge")
        # No QML Requires here, unlike the DEB block above, and that is the
        # one asymmetry between the two worth knowing. The RPM distributions
        # this generator targets do not split the QML modules out: Fedora and
        # RHEL ship QtQuick, Quick Controls, Dialogs, Layouts and the QtCore
        # QML module inside qt6-qtdeclarative, the same package that owns the
        # libQt6Qml.so.6/libQt6Quick.so.6 that forge-gui links - so
        # CPACK_RPM_PACKAGE_AUTOREQPROV's soname scan already pulls every one
        # of them in, and Debian's per-module qml6-module-* split is what
        # makes the .deb need a list by hand. Reasoned from the two
        # distributions' package layouts rather than measured: this project
        # has no RPM host, and `rpm -qp --requires` on a built package is
        # what would confirm it.
        #
        # The Crucible RPM is a local-only product, and deliberately so - the
        # three settings below produce one for `cpack` on a developer's
        # machine and never in CI. Written down here because the reason is not
        # what it looks like from this file, and an audit reading only this
        # block reasonably concluded the RPM generator was missing a tool:
        #
        #   - rpmbuild is NOT absent from the Linux image. .github/workflows/
        #     _build.yml's "Bootstrap container" step installs the `rpm`
        #     package, which is where rpmbuild comes from on Debian/Ubuntu,
        #     and the Package leg's upload allowlist already collects
        #     packages/*.rpm - the library and runtime components' RPMs are
        #     built and attached to releases today.
        #   - What excludes the Crucible is the Crucible pass's own cpack
        #     call, which names its generators on the command line:
        #     `cpack -D CPACK_COMPONENTS_ALL=crucible -G "TGZ;DEB"`. A -G on
        #     the command line overrides CPACK_GENERATOR computed here (the
        #     same override this file's header documents for packagePresets),
        #     so the RPM generator never runs in that pass however available
        #     rpmbuild is.
        #   - And the legs that DO run a full `cpack --preset pack-linux-*`,
        #     where CPACK_GENERATOR from this file applies in full, configure
        #     their build tree without -DICLFORGE_BUILD_CRUCIBLE=ON, so
        #     `crucible` is not in CPACK_COMPONENTS_ALL there at all (see the
        #     list(APPEND) further down).
        #
        # Nothing here is worth "fixing" by adding RPM to that pass: a .deb
        # exercises the same component install and the same install rules, the
        # runner is Debian-derived so only the .deb is installable on it, and
        # there is no RPM host in this project to test the result on - the
        # same gap CPACK_RPM_PACKAGE_AUTOREQPROV's reasoning above already
        # names. docs/releasing.md tells a release manager the same thing in
        # the reader's own words.
        set(CPACK_RPM_CRUCIBLE_PACKAGE_NAME "iclforge-crucible")
        set(CPACK_RPM_CRUCIBLE_FILE_NAME
            "iclforge-crucible-${ICLFORGE_LINUX_FILE_VERSION}-1.${CMAKE_SYSTEM_PROCESSOR}.rpm")
        set(CPACK_RPM_CRUCIBLE_PACKAGE_REQUIRES "pipewire, wireplumber")
        set(CPACK_RPM_LIBRUNTIME_PACKAGE_NAME "libiclforge1")
        set(CPACK_RPM_LIBRARY_PACKAGE_NAME "iclforge-devel")
        set(CPACK_RPM_LIBRARY_PACKAGE_REQUIRES "libiclforge1 = %{version}-%{release}")
        foreach(_iclforge_component IN ITEMS RUNTIME LIBRUNTIME LIBRARY)
            set(CPACK_RPM_${_iclforge_component}_FILE_NAME
                "${CPACK_RPM_${_iclforge_component}_PACKAGE_NAME}-${ICLFORGE_LINUX_FILE_VERSION}-1.${CMAKE_SYSTEM_PROCESSOR}.rpm")
        endforeach()
        unset(_iclforge_component)

        # hearth's RPM, the DEB block's own reasoning above - no per-QML-
        # module Requires here, the same asymmetry CPACK_RPM_PACKAGE_AUTOREQPROV's
        # own comment already names for forge-gui: AUTOREQPROV's soname scan
        # pulls the Qt Quick runtime in on Fedora/RHEL without a hand-written
        # list, unlike Debian's split QML packages.
        if(TARGET hearth)
            set(CPACK_RPM_HEARTH_PACKAGE_NAME "iclforge-hearth")
            set(CPACK_RPM_HEARTH_FILE_NAME
                "iclforge-hearth-${ICLFORGE_LINUX_FILE_VERSION}-1.${CMAKE_SYSTEM_PROCESSOR}.rpm")
        endif()
        if(TARGET hearth-player)
            set(CPACK_RPM_HEARTH_PLAYER_PACKAGE_NAME "iclforge-hearth-player")
            set(CPACK_RPM_HEARTH_PLAYER_FILE_NAME
                "iclforge-hearth-player-${ICLFORGE_LINUX_FILE_VERSION}-1.${CMAKE_SYSTEM_PROCESSOR}.rpm")
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# Library component(s): a second, separate download alongside the existing
# forge/forge-gui package - headers + .lib/.dll/.a/.so + CMake package config
# for a third party consuming iclforge::ac3/iclforge::containers via
# find_package(iclforge) (see cmake/InstallLibrary.cmake). Everything
# install()'d without an explicit COMPONENT falls into CPack's own
# "Unspecified" component, which is why forge/forge-gui and every
# InstallLibrary.cmake rule now carry one explicitly.
#
# Three components, not two: "runtime" (forge/forge-gui, unchanged), "library"
# (headers, static archives, CMake package config, and - on Unix - the
# unversioned .so namelink symlink you link against), and "libruntime" (just
# the versioned .so/.dylib a linked binary loads at runtime - see
# cmake/InstallLibrary.cmake's NAMELINK_COMPONENT comment for why that file
# alone is split out). library+libruntime are DELIBERATELY kept as one
# archive download below (a "-dev" ZIP/TGZ downloader wants both without
# knowing this split exists) but as three separate DEB/RPM packages
# (cmake/CPackProjectConfig.cmake overrides the grouping back to IGNORE for
# just those two generators) - that split is the entire point of shipping
# them as .deb/.rpm at all: apt/dnf can then pull in "the .so a linked binary
# needs" via libiclforge1 without the headers/static archives libiclforge-dev
# carries, the same libFOO/libFOO-dev shape every other Linux C library uses.
#
# CPACK_ARCHIVE_COMPONENT_INSTALL is specifically the Archive generator
# family's (ZIP/TGZ) own component-install switch - it does not affect
# NSIS/DragNDrop:
#   - NSIS: cmake/WindowsInstaller.cmake names the components of each installer.
#   - DragNDrop: no macOS host to build or verify this against at all (see
#     the DragNDrop branch above); cmake/CPackProjectConfig.cmake already
#     forces it monolithic regardless of the component/grouping state here.
# DEB/RPM get their own *_COMPONENT_INSTALL switch, set inside their own
# find_program() blocks above, now that the split is real work rather than
# a placeholder.
# The `runtime` component is forge/forge-gui plus the
# generated forge.1 man page and the bash/zsh/fish/PowerShell completion
# scripts - all install()'d with COMPONENT runtime from
# apps/forge/cli/CMakeLists.txt, so every generator below picks them up with the
# binary rather than needing a component of their own. They are absent only
# from a package built where the host cannot run the target's binary - they are
# produced by running the freshly built forge - which is a host/target
# comparison, not CMAKE_CROSSCOMPILING (see that file's own guard for why the
# difference matters: testing the flag instead left them out of every Linux and
# macOS package for as long as it stood).
set(CPACK_COMPONENTS_ALL runtime library libruntime)

# The Crucible as a fourth component, and so its own
# archive rather than part of the runtime one: on Windows and macOS it carries
# a second Qt deployment of its own (Linux leaves Qt to the system loader),
# and on Windows its null-sink driver is still test-signed, so someone
# downloading forge/forge-gui should not be handed it. Added only when it was
# actually built, since CPack would otherwise package an empty component;
# and it has an installer of its own (cmake/WindowsInstaller.cmake).
if(ICLFORGE_BUILD_CRUCIBLE AND (WIN32 OR LINUX OR APPLE))
    list(APPEND CPACK_COMPONENTS_ALL crucible)
endif()

# hearth (Hearth phase A7) as a fifth component, its own archive for the
# same reason as Crucible's above - it carries its own Qt deployment on
# Windows and macOS. TARGET, not
# ICLFORGE_BUILD_HEARTH, because apps/hearth/ui/CMakeLists.txt only WARNs
# and skips when Qt6 is not found rather than failing the configure -
# checking the option alone would try to package a component nothing built.
if(TARGET hearth)
    list(APPEND CPACK_COMPONENTS_ALL hearth)
endif()
# Built wherever Hearth is, whether or not Qt was found.
if(TARGET hearth-player)
    list(APPEND CPACK_COMPONENTS_ALL hearth_player)
endif()

set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)

# Default grouping (CPack's own ONE_PER_GROUP): one archive/package per
# CPACK_COMPONENT_<C>_GROUP, one per otherwise-ungrouped component. "runtime"
# stays ungrouped (its own archive, as always); "library"+"libruntime" share
# GROUP "dev" so the archive generators still merge them into the single
# "-dev" download documented in docs/releasing.md - the DEB/RPM split above
# is a per-generator override of this default, not a replacement for it.
set(CPACK_COMPONENT_LIBRARY_GROUP "dev")
set(CPACK_COMPONENT_LIBRUNTIME_GROUP "dev")

# Per-component/per-group filename overrides so the existing forge/forge-gui
# and library archives' names don't change now that they are formally
# "the runtime component"/"the dev group" rather than "everything". Without
# an override, an archive's default name appends the component or group's own
# name (e.g. -runtime/-dev) - the runtime override below exists purely to
# suppress that suffix and keep today's exact filename; the dev-group
# override chooses the name explicitly rather than accepting CPack's default
# "-dev" suffix, matching the iclforge-dev-* convention docs/releasing.md
# documents. CPACK_ARCHIVE_<NAME>_FILE_NAME keys off the GROUP name once one
# is assigned (library+libruntime share GROUP "dev" above), not the
# individual component name - CPACK_ARCHIVE_LIBRARY_FILE_NAME /
# CPACK_ARCHIVE_LIBRUNTIME_FILE_NAME would silently do nothing now.
#
# CPACK_SYSTEM_NAME and CPACK_PACKAGE_FILE_NAME are set here, before include(CPack), because that
# module computes them only if they are not set, and too late for the names below.
set(CPACK_SYSTEM_NAME "${ICLFORGE_PACKAGE_SYSTEM}-${ICLFORGE_PACKAGE_PROCESSOR}")
set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${PROJECT_VERSION_FULL}-${CPACK_SYSTEM_NAME}")

set(CPACK_ARCHIVE_RUNTIME_FILE_NAME "${CPACK_PACKAGE_FILE_NAME}")
# Named for what it is rather than taking CPack's "-crucible" suffix on the
# base name, the same reasoning as the dev group's override below.
set(CPACK_ARCHIVE_CRUCIBLE_FILE_NAME
    "iclforge-crucible-${PROJECT_VERSION_FULL}-${CPACK_SYSTEM_NAME}")
set(CPACK_ARCHIVE_DEV_FILE_NAME "iclforge-dev-${PROJECT_VERSION_FULL}-${CPACK_SYSTEM_NAME}")
set(CPACK_ARCHIVE_HEARTH_FILE_NAME
    "iclforge-hearth-${PROJECT_VERSION_FULL}-${CPACK_SYSTEM_NAME}")
set(CPACK_ARCHIVE_HEARTH_PLAYER_FILE_NAME
    "iclforge-hearth-player-${PROJECT_VERSION_FULL}-${CPACK_SYSTEM_NAME}")

include(CPack)

# Lets `cpack` be triggered from inside an IDE's target list (e.g. Visual
# Studio), not just the command line.
add_custom_target(pack-${PROJECT_NAME}
    COMMAND "${CMAKE_CPACK_COMMAND}" -C $<CONFIGURATION> --config "${CPACK_OUTPUT_CONFIG_FILE}"
    COMMENT "Running CPack. Please wait..."
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
set_target_properties(pack-${PROJECT_NAME} PROPERTIES EXCLUDE_FROM_DEFAULT_BUILD 1)
