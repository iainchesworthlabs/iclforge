#!/usr/bin/env python3
"""Assert the Hearth package carries a window that can start,
and the notices for what it ships.

The archive cpack produces for the `hearth` component (cmake/Packaging.cmake)
is Hearth's release asset - the desktop reference player.
Its failure mode is not an
empty file - it is a plausible-looking archive holding hearth.exe with no
Qt beside it, which installs and then does not start, because the Qt deploy
script (apps/hearth/ui/CMakeLists.txt) was filed under the wrong CPack
component or did not run. That is what this checks, from CI
(.github/workflows/_ci-windows.yml, _ci-macos.yml, _ci-linux.yml) and from a
local `cpack --preset pack-windows-msvc` run just the same:

    python tools/ci/check_hearth_package.py packages/iclforge-hearth-*.zip
    python tools/ci/check_hearth_package.py packages/iclforge-hearth-*-linux-*.tar.gz
    python tools/ci/check_hearth_package.py packages/iclforge-hearth-*-macos-*.zip

An iclforge-hearth-player-* archive is held to rules of its own (check_player()).

The layout it expects is the one qt_generate_deploy_qml_app_script()
produces - the same mechanism apps/crucible uses and
tools/ci/check_crucible_package.py already checks: on Windows, the binary in
bin/ beside a qt.conf whose `Prefix = ..` sends Qt to the sibling plugins/,
qml/ and translations/ directories; on macOS, Qt deployed inside
hearth.app itself (Contents/Frameworks/, Contents/PlugIns/ and
Contents/Resources/qml/).

The second thing it checks is the content of NOTICES.txt
(notices/hearth/notices.cmake). Hearth's notices are simpler than
Crucible's - no driver, no Quick 3D room, no platform that gets its own
extra third-party library - but carry the same failure mode: a file whose Qt
section is missing where the platform bundles Qt (Windows, macOS - a Qt
LGPL-compliance gap PR #816 fixed once already) or present where it does not
(Linux, which links the system's Qt and ships none), or whose cpp-httplib/
Mbed TLS/mdns/libFLAC/Opus/Sendspin-time-filter sections exist but carry an
unfilled version because the vcpkg SPDX lookup that fills them silently
returned nothing.

The third is a negative, forward-looking rather than presently exercised:
apps/hearth/ui/CMakeLists.txt runs no StripQtTestDeployment pass yet, because
there is no hearth_qmltests target for Qt's qmlimportscanner to pull
QtTest in for (see that file's own comment). apps/crucible/CMakeLists.txt hit
exactly this leak once qmlimportscanner had a tst_*.qml to find, and
cmake/StripQtTestDeployment.cmake is what removes it there - see
check_crucible_package.py's own comment on FORBIDDEN_WINDOWS_QT_TEST_QML for
the mechanism. Hearth runs no such pass yet because it has nothing yet to
strip; this is asserted anyway, now, so the day a qmltests target lands (the
same windeployqt-chain comment in apps/hearth/ui/CMakeLists.txt that already
expects it), this check is already watching rather than something an audit
discovers later.
"""

from __future__ import annotations

import re
import sys
import tarfile
import zipfile

NOTICES_TXT = "NOTICES.txt"

# hearth-player's own package (cmake/Packaging.cmake's hearth_player component,
# iclforge-hearth-player-<version>-<system>): the program and what it is licensed
# under, in one layout on every platform. It has no Qt, so neither a file nor its
# notices may name one, and no firmware.
PLAYER_DOC = "share/doc/iclforge-hearth-player/"
PLAYER_PROGRAMS = ("bin/hearth-player", "bin/hearth-player.exe")

# What has to be there for the window to exist and start at all: itself, the
# qt.conf that makes the layout resolve, and the Windows platform plugin
# without which Qt aborts on launch. Then the notices and the licence, at
# the archive root beside bin/ (apps/hearth/ui/CMakeLists.txt's install
# rules) - no driver, no console runner: Hearth has neither.
REQUIRED = (
    "bin/hearth.exe",
    "bin/qt.conf",
    "plugins/platforms/qwindows.dll",
    NOTICES_TXT,
    "LICENSE.txt",
)

# Qt's test module is not in the package - forward-looking, unlike the rest
# of this file (see the module docstring's third paragraph). Nothing
# currently pulls it in, so this rule cannot yet fail a real build; it is
# here so it does not have to be invented later, under pressure, once
# something does.
FORBIDDEN_WINDOWS_QT_TEST_QML = "qml/QtTest/"
FORBIDDEN_WINDOWS_QT_TEST_DLLS = ("qt6test.dll", "qt6testd.dll",
                                  "qt6quicktest.dll", "qt6quicktestd.dll")

# Quick 3D's leftovers. windeployqt deploys every plugin in plugins/qmltooling/,
# and the Quick 3D profiler's backend imports Qt6Quick3DUtils.dll, which holds
# meshoptimizer and xatlas. Hearth has no Quick 3D view, so its NOTICES.txt has
# no Quick 3D section for that code and neither file belongs in the package -
# unlike this file's Qt Test rule above, this one fails a real build the day
# cmake/StripQtTestDeployment.cmake stops removing them (measured 2026-10-13:
# both were in the Qt 6.12.0 Hearth zip before it did). Crucible's package
# carries Quick 3D and its section, so check_crucible_package.py has no such rule.
FORBIDDEN_WINDOWS_QUICK3D_DLLS = ("qt6quick3dutils.dll", "qt6quick3dutilsd.dll",
                                  "qmldbg_quick3dprofiler.dll", "qmldbg_quick3dprofilerd.dll")

# The Linux archive is a different shape and a different claim, the same
# split check_crucible_package.py's own REQUIRED_LINUX documents: no bundled
# Qt - the system's own loader finds it - so nothing about qt.conf or a
# platform plugin applies. What has to be there is the binary under bin/ and
# what a freedesktop menu needs under share/: the launcher, the AppStream
# record, and the icon in the hicolor theme at the two sizes the window
# embeds; and under share/doc/<package>/ the notices, the licence, and the
# notices once more as `copyright`, the file dpkg and lintian expect and
# CPack's DEB generator never writes. The .tar.gz mirrors the install tree
# the .deb and .rpm carry, the same reason check_crucible_package.py reads
# it rather than either of those.
NOTICES_LINUX_MEMBER = "share/doc/iclforge-hearth/NOTICES.txt"
REQUIRED_LINUX = (
    "bin/hearth",
    "share/applications/com.iainchesworthlabs.hearth.desktop",
    "share/metainfo/com.iainchesworthlabs.hearth.metainfo.xml",
    "share/icons/hicolor/256x256/apps/hearth.png",
    "share/icons/hicolor/32x32/apps/hearth.png",
    NOTICES_LINUX_MEMBER,
    "share/doc/iclforge-hearth/LICENSE.txt",
    "share/doc/iclforge-hearth/copyright",
)

# The macOS archive is a bundle rather than a folder of DLLs: no qt.conf, no
# plugins/ beside bin/ - Qt is deployed inside hearth.app itself
# (Contents/Frameworks/, Contents/PlugIns/ and Contents/Resources/qml/, the
# same layout crucible.app uses - see check_crucible_package.py's own
# REQUIRED_MACOS). QtCore.framework stands in for "Qt was actually deployed
# into Frameworks/": every Qt6 application links Core, so its absence means
# the deploy step did not run - the same role libqcocoa.dylib plays for
# PlugIns/.
REQUIRED_MACOS = (
    "hearth.app/Contents/MacOS/hearth",
    "hearth.app/Contents/Info.plist",
    "hearth.app/Contents/PlugIns/platforms/libqcocoa.dylib",
    "hearth.app/Contents/Frameworks/QtCore.framework/QtCore",
    NOTICES_TXT,
    "LICENSE.txt",
)

# Qt's test module leaking into a macOS bundle - the same forward-looking
# rule as FORBIDDEN_WINDOWS_QT_TEST_QML above and by the same reasoning; see
# check_crucible_package.py's own comment on FORBIDDEN_MACOS_QT_TEST_QML for
# the three shapes this can take.
FORBIDDEN_MACOS_QT_TEST_QML = "hearth.app/Contents/Resources/qml/QtTest/"
FORBIDDEN_MACOS_QT_TEST_FILES = ("libquicktestplugin.dylib",)
FORBIDDEN_MACOS_QT_TEST_FRAMEWORKS = ("QtTest.framework/", "QtQuickTest.framework/")

# The same Quick 3D leftovers in a macOS bundle's shape - see
# FORBIDDEN_WINDOWS_QUICK3D_DLLS above. Written from Qt's layout, not from a
# macOS artifact, like the Qt Test frameworks rule.
FORBIDDEN_MACOS_QUICK3D_FILES = ("libqmldbg_quick3dprofiler.dylib",)
FORBIDDEN_MACOS_QUICK3D_FRAMEWORKS = ("QtQuick3DUtils.framework/",)

# What NOTICES.txt has to say everywhere: notices/hearth/notices.cmake
# includes these fragments (notices/fragments/) on every
# platform alike - cpp-httplib, Mbed TLS, mdns, libFLAC and Opus each carry a
# version token read from vcpkg's SPDX record, and Sendspin's time filter
# carries none (it is pinned to a source commit, not a port version), so it
# gets a plain presence check instead. A bare name is a weak check on its
# own - it would still pass a section whose version token substituted to
# nothing, the same silent-empty-string failure
# check_crucible_package.py's own QT_VERSION_PATTERN comment describes for
# Qt - so each pattern anchors the name to a digit immediately after it
# rather than just asking that the name appear somewhere in the file.
THIRDPARTY_VERSIONED = (
    ("cpp-httplib", re.compile(r"cpp-httplib \d")),
    ("Mbed TLS", re.compile(r"Mbed TLS \d")),
    ("mdns", re.compile(r"mdns \d")),
    ("libFLAC", re.compile(r"libFLAC \d")),
    ("Opus", re.compile(r"Opus \d")),
)
TIME_FILTER_MARKER = "Sendspin time filter"
# The page for players in a web browser, which the window serves and hearth-player does not have
# (notices/fragments/sendspin-js.txt, its version from the package's own lockfile).
PLAYER_PAGE_PATTERN = re.compile(r"sendspin-js \d")
# What the ESP32 sink firmware images carry, which Hearth's releases ship and whose notices are
# Hearth's (notices/fragments/hearth-lvgl.txt, hearth-fonts.txt and hearth-firmware.txt): LVGL, the
# Greek and Cyrillic face with its own copyright line, and ESP-IDF with the third-party components
# it links (the texts of notices/licences/ESP-IDF-components.txt). None is in a desktop binary, so
# no version token stands guard over them and a fragment dropped from the list would otherwise go
# unseen.
FIRMWARE_MARKERS = (
    "LVGL",
    "Noto Sans Greek and Cyrillic",
    "ESP-IDF",
    "FreeRTOS kernel",
    "picolibc",
)

# The Qt section (notices/fragments's qt-bundled entry comes
# from notices/fragments/qt-bundled.txt, shared rather than
# copied - that file's own header says why): present with a filled version
# and a source URL exactly where the package bundles Qt (Windows, macOS -
# PR #816 fixed this section going missing there), and absent on Linux,
# which links the system's Qt and ships none
# (notices/hearth/notices.cmake's own `if(... AND (WIN32 OR APPLE))`
# guard on inserting the qt-bundled fragment - mirrored here as the
# `qt_bundled` parameter below so the two cannot silently drift apart).
NOTICES_QT_REQUIRED = ("GNU LESSER GENERAL PUBLIC LICENSE", "download.qt.io/archive/qt/")
QT_VERSION_PATTERN = re.compile(r"Qt 6\.\d+")


def check_notices(text: str, qt_bundled: bool, firmware: bool = True) -> list[str]:
    """One problem per rule the notices text breaks.

    `firmware` is false for hearth-player, whose notices have neither the ESP32 images nor the
    player page that the window serves.

    `qt_bundled` is whether this platform's package carries Qt at all
    (Windows, macOS) or not (Linux) - there is no payload to cross-check it
    against the way check_crucible_package.py cross-checks Quick 3D, because
    Hearth's Qt bundling is a platform decision, not a per-build one.
    """
    problems = [
        f"NOTICES.txt does not mention {name} with a filled version - either the section is "
        "missing or its version token substituted to nothing"
        for name, pattern in THIRDPARTY_VERSIONED if not pattern.search(text)
    ]
    if TIME_FILTER_MARKER not in text:
        problems.append(f"NOTICES.txt does not mention {TIME_FILTER_MARKER!r}")
    if firmware and not PLAYER_PAGE_PATTERN.search(text):
        problems.append("NOTICES.txt does not mention sendspin-js with a filled version")
    problems += [
        f"NOTICES.txt does not mention {marker!r}, which the ESP32 sink firmware images carry"
        for marker in FIRMWARE_MARKERS if firmware and marker not in text
    ]
    if qt_bundled:
        problems += [
            f"NOTICES.txt does not mention {phrase!r}"
            for phrase in NOTICES_QT_REQUIRED if phrase not in text
        ]
        if not QT_VERSION_PATTERN.search(text):
            problems.append(
                "NOTICES.txt names no Qt 6.x version - the configure-time token was not filled"
            )
    else:
        problems += [
            f"NOTICES.txt mentions {phrase!r}, but this platform's package bundles no Qt"
            for phrase in NOTICES_QT_REQUIRED if phrase in text
        ]
        if QT_VERSION_PATTERN.search(text):
            problems.append(
                "NOTICES.txt names a Qt 6.x version, but this platform's package bundles no Qt - "
                "notices/hearth/notices.cmake should not have inserted the qt-bundled "
                "fragment here"
            )
    return problems


def check_linux(path: str) -> int:
    # CPack may or may not put a top-level package directory in the tarball
    # (CPACK_INCLUDE_TOPLEVEL_DIRECTORY; the component archives here do
    # not). Normalise to an install prefix either way - the same fix
    # check_crucible_package.py's own check_linux() carries, and the same
    # reason: stripping unconditionally turned bin/hearth into hearth
    # and reported everything missing on a correct archive.
    install_dirs = ("bin/", "share/", "lib/", "include/", "libexec/")
    with tarfile.open(path) as archive:
        names = []
        notices = None
        for member in archive.getmembers():
            name = member.name.removeprefix("./")
            if not name.startswith(install_dirs) and "/" in name:
                name = name.split("/", 1)[1]
            names.append(name)
            if name == NOTICES_LINUX_MEMBER and member.isfile():
                stream = archive.extractfile(member)
                if stream is not None:
                    notices = stream.read().decode("utf-8")
        total_mb = round(sum(m.size for m in archive.getmembers()) / 1048576)
    print(f"{path}: {len(names)} entries, {total_mb} MB unpacked")
    problems = [f"missing {name}" for name in REQUIRED_LINUX if name not in names]
    if notices is not None:
        problems += check_notices(notices, qt_bundled=False)
    for problem in problems:
        print(f"::error::{problem}")
    if problems:
        return 1
    print("ok: the Linux package holds the window, the menu entry and a notices file written for "
          "it, and bundles no Qt of its own")
    return 0


def check_windows(path: str) -> int:
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        total_mb = round(sum(info.file_size for info in archive.infolist()) / 1048576)
        notices = archive.read(NOTICES_TXT).decode("utf-8") if NOTICES_TXT in names else None

    print(f"{path}: {len(names)} entries, {total_mb} MB unpacked")

    problems = [f"missing {name}" for name in REQUIRED if name not in names]
    problems += [
        f"the package carries Qt's test module ({name}): nothing a user runs loads it - "
        "apps/hearth/ui/CMakeLists.txt has no hearth_qmltests target yet, so nothing should "
        "have pulled this in (see this script's own header for what to check once one lands)"
        for name in names
        if name.startswith(FORBIDDEN_WINDOWS_QT_TEST_QML)
        or name.rsplit("/", 1)[-1].lower() in FORBIDDEN_WINDOWS_QT_TEST_DLLS
    ]
    problems += [
        f"the package carries Quick 3D's leftovers ({name}): Hearth has no Quick 3D view, so "
        "its notices have no section for the third-party code in it - "
        "cmake/StripQtTestDeployment.cmake removes both after the Qt deploy script"
        for name in names
        if name.rsplit("/", 1)[-1].lower() in FORBIDDEN_WINDOWS_QUICK3D_DLLS
    ]
    if notices is not None:
        problems += check_notices(notices, qt_bundled=True)
    for problem in problems:
        print(f"::error::{path}: {problem}")
    if problems:
        return 1
    print("ok: the Windows package holds the window, its Qt, the licence and a notices file "
          "written for it, and no Qt Test or Quick 3D leftovers")
    return 0


def check_macos(path: str) -> int:
    # Still a ZIP - cmake/Packaging.cmake's CPACK_GENERATOR starts with
    # "ZIP" on every platform, DragNDrop (the .dmg) is a macOS-only addition
    # to it and only ever carries the whole, monolithic, every-app installer
    # image, never this component alone (cmake/CPackProjectConfig.cmake
    # forces it monolithic) - see check_crucible_package.py's own
    # check_macos() for the same reasoning. main() tells this apart from the
    # Windows zip by the bundle inside, not the extension.
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        total_mb = round(sum(info.file_size for info in archive.infolist()) / 1048576)
        notices = archive.read(NOTICES_TXT).decode("utf-8") if NOTICES_TXT in names else None

    print(f"{path}: {len(names)} entries, {total_mb} MB unpacked")

    problems = [f"missing {name}" for name in REQUIRED_MACOS if name not in names]
    problems += [
        f"the package carries Qt's test module ({name}): nothing a user runs loads it - "
        "apps/hearth/ui/CMakeLists.txt has no hearth_qmltests target yet, so nothing should "
        "have pulled this in (see this script's own header for what to check once one lands)"
        for name in names
        if name.startswith(FORBIDDEN_MACOS_QT_TEST_QML)
        or name.rsplit("/", 1)[-1].lower() in FORBIDDEN_MACOS_QT_TEST_FILES
        or any(f"/Frameworks/{fw}" in name for fw in FORBIDDEN_MACOS_QT_TEST_FRAMEWORKS)
    ]
    problems += [
        f"the package carries Quick 3D's leftovers ({name}): Hearth has no Quick 3D view, so "
        "its notices have no section for the third-party code in it - "
        "cmake/StripQtTestDeployment.cmake removes both after the Qt deploy script"
        for name in names
        if name.rsplit("/", 1)[-1] in FORBIDDEN_MACOS_QUICK3D_FILES
        or any(f"/Frameworks/{fw}" in name for fw in FORBIDDEN_MACOS_QUICK3D_FRAMEWORKS)
    ]
    if notices is not None:
        problems += check_notices(notices, qt_bundled=True)
    for problem in problems:
        print(f"::error::{path}: {problem}")
    if problems:
        return 1
    print("ok: the macOS package holds the window, its Qt, the licence and a notices file "
          "written for it, and no Qt Test or Quick 3D leftovers")
    return 0


def read_archive(path: str) -> dict[str, bytes]:
    """Every file of a .zip or .tar.gz by its path from the install prefix."""
    members: dict[str, bytes] = {}
    if path.endswith(".zip"):
        with zipfile.ZipFile(path) as archive:
            members = {
                name: archive.read(name) for name in archive.namelist() if not name.endswith("/")
            }
    else:
        with tarfile.open(path) as archive:
            for member in archive.getmembers():
                stream = archive.extractfile(member) if member.isfile() else None
                if stream is not None:
                    members[member.name.removeprefix("./")] = stream.read()
    return members


def check_player(path: str) -> int:
    members = read_archive(path)
    linux = not path.endswith(".zip")
    total_mb = round(sum(map(len, members.values())) / 1048576)
    print(f"{path}: {len(members)} files, {total_mb} MB unpacked")
    problems = []
    if not any(name in members for name in PLAYER_PROGRAMS):
        problems.append("missing bin/hearth-player")
    documents = ["NOTICES.txt", "LICENSE.txt"] + (["copyright"] if linux else [])
    problems += [
        f"missing {PLAYER_DOC}{name}" for name in documents if PLAYER_DOC + name not in members
    ]
    problems += [
        f"carries Qt ({name}), which hearth-player does not use"
        for name in members
        if name.rsplit("/", 1)[-1].lower().startswith(("qt6", "libqt6"))
    ]
    notices = members.get(PLAYER_DOC + "NOTICES.txt")
    if notices is not None:
        problems += check_notices(notices.decode("utf-8"), qt_bundled=False, firmware=False)
    for problem in problems:
        print(f"::error::{path}: {problem}")
    if problems:
        return 1
    print("ok: the package holds hearth-player, the licence and a notices file written for it, "
          "and no Qt")
    return 0


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(f"usage: {argv[0]} <archive>", file=sys.stderr)
        return 2
    path = argv[1]
    if path.replace("\\", "/").rsplit("/", 1)[-1].startswith("iclforge-hearth-player-"):
        return check_player(path)
    if path.endswith((".tar.gz", ".tgz", ".tar.xz")):
        return check_linux(path)
    # Windows and macOS are both this shape - cmake/Packaging.cmake names
    # them iclforge-hearth-<version>-<system>.zip alike, CPACK_SYSTEM_NAME
    # being the only difference (windows-<processor> vs macos-<processor>) - so what
    # tells them apart is a top-level "*.app/" entry, the bundle only a
    # macOS archive carries, not the filename.
    with zipfile.ZipFile(path) as archive:
        is_macos = any(name.split("/", 1)[0].endswith(".app") for name in archive.namelist())
    return check_macos(path) if is_macos else check_windows(path)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
