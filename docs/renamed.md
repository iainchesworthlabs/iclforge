# Renamed

The earlier name of ICL Forge was AC3Forge, up to the pre-release 0.10.0-beta.1. Its programs were `ac3cli`, `ac3gui`, `ac3hearth` and `ac3crucible`. The programs, the libraries, the packages and the repository now have new names.

The old names do not operate, and there is no compatibility layer. This page gives the new name for each old name. Use it if you have a pre-release, or a script or a program that uses the old names.

The first release with the new names is `v0.11.0-beta.1`. The earlier releases keep their names.

## What a release carries

| | Releases up to `v0.10.0-beta.1` | The first release made after the rename, and later |
|---|---|---|
| Programs in the archives | `ac3cli`, `ac3gui` | `forge`, `forge-gui` |
| Release files | `ac3forge-<version>-<platform>.<ext>`, `ac3forge-dev-<version>-<platform>.<ext>`, `ac3gui-<version>-x86_64.AppImage`, `ac3forge-shield-v<version>.apk`, `ac3forge-signing-key.asc`, `ac3forge-<version>.spdx.json` | `iclforge-<version>-<platform>.<ext>`, `iclforge-dev-<version>-<platform>.<ext>`, `forge-gui-<version>-x86_64.AppImage`, `iclforge-shield-v<version>.apk`, `iclforge-signing-key.asc`, `iclforge-<version>.spdx.json` |
| Debian and RPM packages | `ac3forge`, `libac3forge0`, `libac3forge-dev` (RPM: `ac3forge-devel`) | `iclforge`, `libiclforge0`, `libiclforge-dev` (RPM: `iclforge-devel`); the Hearth and Crucible packages are `iclforge-hearth` and `iclforge-crucible` |
| PyPI | the project `ac3forge` (0.9.0b1 and 0.10.0b1), module `ac3forge` | the project `iclforge`, module `iclforge`; its description reads "formerly ac3forge" |
| Homebrew | the tap `iainchesworthlabs/ac3forge` (repository `homebrew-ac3forge`): formula `ac3forge`, cask `ac3gui` | the tap `iainchesworthlabs/iclforge` (repository `homebrew-iclforge`): formula and cask `iclforge`; the tap's `tap_migrations.json` maps the two old names to them |
| winget | not published: a submission under `iainchesworthlabs.ac3forge` was closed unmerged | `iainchesworthlabs.iclforge`, for a release that is submitted |
| npm, crates.io, the ESP Component Registry | not published | not published; the packages are `iclforge-wasm-decoder`, `iclforge` and `iclforge-sys` |

The names changed again after `v1.0.0-rc.1` ([Names of the files](releasing.md#names-of-the-files)).

The files of a pre-release keep their names, so a link to `ac3forge-0.10.0-win64.exe` is still correct. The pages of this site give the pattern of a file name, and link to the [releases page](https://github.com/iainchesworthlabs/iclforge/releases).

The repository is `iainchesworthlabs/iclforge`, and the documentation is at `https://iainchesworthlabs.com/forge/docs/`. Its earlier address was `https://iainchesworthlabs.github.io/iclforge/`, where each page now goes to its new address. GitHub redirects the old address of the repository, its clones and its releases. It does not redirect the first documentation site, `iainchesworthlabs.github.io/ac3forge`, which does not exist now.

## Programs

| Old | New |
|---|---|
| `ac3cli` | `forge` |
| `ac3gui` | `forge-gui` |
| `ac3hearth`, `ac3hearth-render`, `ac3hearth-testsink`, `ac3hearth-testserver` | `hearth`, `hearth-render`, `hearth-testsink`, `hearth-testserver` |
| `ac3crucible`, `ac3crucible-run` | `crucible`, `crucible-run` |
| `ac3tests`, `ac3probe`, `ac3perf`, `ac3bench`, `ac3membench`, `ac3kernelbench`, `ac3fuzz`, `ac3test` (built from the tree, not released) | `iclforge-tests`, `iclforge-probe`, `iclforge-perf`, `iclforge-bench`, `iclforge-membench`, `iclforge-kernelbench`, `iclforge-fuzz`, `iclforge-test` |

The other names agree with the name of the program: the man page (`forge.1`), the shell completions (`_forge` for zsh) and the winget aliases. The Windows file type `AC3Forge.Stream` is now `IclForge.Stream`.

The identifiers use the account of the repository. Only the Shield app and the desktop file `ac3gui.desktop` had an earlier name in a release.

| Identifier | Use |
|---|---|
| `com.iainchesworthlabs.forge-gui`, `com.iainchesworthlabs.hearth`, `com.iainchesworthlabs.crucible` | The macOS bundles, the Linux desktop files (`<id>.desktop`) and the AppStream metadata |
| `com.iainchesworthlabs.shield`, `com.iainchesworthlabs.hearth` | The Android apps |

`forge --version` prints `iclforge <version>`. `ac3cli --version` printed `ac3forge <version>`.

Foundry (the Ethereum tools) and Laravel Forge also have a command `forge`. The computer uses the first one on the `PATH`. If the wrong program answers, put the directory of ICL Forge first, or use its full path.

## Libraries and headers

| Old | New |
|---|---|
| C++ namespaces `ac3::`, `ac4::`, `mp4::`, `matroska::`, `mpegts::`, `iamf::`, `ac3iab::`, `ac3adm::` | `iclforge::ac3::` (the codec's own names, and its sub-namespaces `iclforge::ac3::eac3::`, `iclforge::ac3::io::`, `iclforge::ac3::meta::` and the rest), `iclforge::ac4::`, `iclforge::containers::mp4::`, `iclforge::containers::matroska::`, `iclforge::containers::mpegts::`, `iclforge::containers::iamf::`, `iclforge::iab::`, `iclforge::adm::` |
| Header roots `ac3/`, `ac4/`, `mp4/`, `matroska/`, `mpegts/`, `iamf/`, `ac3iab/`, `ac3adm/`, `ac4dec/`, `ac4enc/` | `iclforge/<library>/`: `iclforge/ac3/`, `iclforge/ac4/`, the containers' `iclforge/containers/mp4/` and so on; the [header map](library/header-map.md) lists them |
| The C API: `ac3forge_c/ac3forge.h`, `ac3forge_*`, `AC3FORGE_*`, `libac3forge_c` | `iclforge_c/iclforge.h`, `iclforge_*`, `ICLFORGE_*`, `libiclforge_c` |
| CMake package `find_package(ac3forge)` | `find_package(iclforge)` |
| CMake options and cache variables `AC3FORGE_*` (`AC3FORGE_BUILD_ADM`, `AC3FORGE_SIMD`, ...) | `ICLFORGE_*` |
| Kconfig symbols `CONFIG_AC3FORGE_*` | `CONFIG_ICLFORGE_*` |
| pkg-config `ac3forge`, `ac3signing`, `matroska`, `mp4`, `mpegts`, `iamf`, `ac3iab`, `ac3adm`, `admbridge`, `ac3forge_c`, `ac4`, `ac4dec`, `ac4enc`, `ac4core` | `iclforge-<library>`: `iclforge-ac3` (and the signer's), `iclforge-containers` (the five containers'), ..., `iclforge-c`; the four AC-4 names are one, `iclforge-ac4` |
| Library files `libac3forge`, `libac3forge_c`, `libmp4`, ... | `libiclforge_<library>`, with `_static` for the archive |

The codec library `ac3::forge` became one of the libraries under `libs/`. Its parts `base`, `dsp`, `objects` and `render` became different libraries, and `iec61937` is now a part of `iclforge::containers`.

If your program linked only `ac3::forge`, link `iclforge::ac3`, which also links the first four. For IEC 61937, also link `iclforge::containers`. The include paths of the headers that moved also changed. For example, `ac3/core/layout.hpp` is now `iclforge/base/layout.hpp`.

These are the CMake targets:

| Old | New |
|---|---|
| `ac3::forge`, `ac3::forge_static`, `ac3::forge_shared` | `iclforge::ac3`, `iclforge::ac3_static`, `iclforge::ac3_shared` |
| `ac3::forge_minimal` | `iclforge::ac3_minimal` |
| `ac3::forge_c` (`_static`, `_shared`) | `iclforge::c` (`iclforge::c_static`, `iclforge::c_shared`) |
| `ac3::audio`, `ac3::sendspin`, `ac3::signing`, `ac3::admbridge`, `ac3::arithmetic` | `iclforge::audio`, `iclforge::sendspin`, `iclforge::ac3` (the signer is a part of it), `iclforge::adm`, `iclforge::base_headers` |
| `matroska::matroska`, `mp4::mp4`, `mpegts::mpegts`, `iamf::iamf` | `iclforge::containers` |
| `ac3iab::ac3iab`, `ac3adm::ac3adm` | `iclforge::iab`, `iclforge::adm` |
| `ac4::ac4`, `ac4::decoder`, `ac4::encoder`, `ac4::core` | `iclforge::ac4` |

## Bindings and environment

| Old | New |
|---|---|
| Python: `import ac3forge`, the extension `_ac3forge` | `import iclforge`, `_iclforge` |
| Rust: the crates `ac3forge` and `ac3forge-sys` | `iclforge` and `iclforge-sys` |
| npm: `ac3forge-wasm-decoder`; the factories `createAc3ForgeModule`, `Ac3ForgeDecoderNode` | `iclforge-wasm-decoder`; `createIclForgeModule`, `IclForgeDecoderNode` |
| Environment variables `AC3FORGE_SIGNING_KEY`, `AC3FORGE_SIGNING_KEY_FILE`, `AC3FORGE_SIMD_TIER`, ... | `ICLFORGE_SIGNING_KEY`, `ICLFORGE_SIGNING_KEY_FILE`, `ICLFORGE_SIMD_TIER`, ... |
| A program's variables: `AC3CLI_*`, `AC3GUI_*` (and `AC3_GUI_*`), `AC3HEARTH_*`, `AC3CRUCIBLE_*` (and the desktop demo's `AC3DESK_*`) | `ICLFORGE_CLI_*`, `ICLFORGE_GUI_*`, `ICLFORGE_HEARTH_*`, `ICLFORGE_CRUCIBLE_*` |

## Strings that two sides read

| Old | New |
|---|---|
| The Sendspin extension role `_ac3forge_player@v1` | `_iclforge_player@v1` |
| The sink firmware's project name `ac3forge_hearth_sink` | `iclforge_hearth_sink` |
| `forge probe` JSON schema `ac3forge.probe/1`; Hearth's `ac3forge.hearth.media/1`; the scene file's `ac3forge_scene` | `iclforge.probe/1`, `iclforge.hearth.media/1`, `iclforge_scene` |
| The writing application of the MP4 and Matroska files `forge` writes: `ac3forge` | `iclforge` |
| The Windows silent device's driver: the hardware id `ROOT\Ac3ForgeNullSink`, the service `Ac3ForgeNullSink`, the files `Ac3ForgeNullSink.sys` and `.inf` and `ac3forgenullsink.cat` | `ROOT\IclForgeNullSink`, `IclForgeNullSink`, `IclForgeNullSink.sys` and `.inf` and `iclforgenullsink.cat` |
| The endpoint that driver shows, which Crucible finds by its name: "Speakers (Desktop Atmos)" | "Speakers (Crucible Silent Output)" |

**Write each ESP32 board one time through USB.** A board with firmware from before the change uses the old role name and the old project name. Hearth and the update tool look for the new names, so a network update is not possible. Use the browser installer or `esptool`. After that, network updates operate.

## Settings, and what the programs copy

`forge-gui`, Hearth and Crucible kept their settings under the organisation `ac3forge`. They now use `iclforge`, with the application names `forge-gui`, `Hearth` and `Crucible`.

At its first start, each program copies the old settings:

- The preferences, the session and the language.
- The paired sinks, the pairing keys and the server identity of Hearth.
- The first-run state of Crucible.
- The files in the old directories of the user, but not the cache of Qt.

A program does this only one time, if the new store is empty and the old store is not. It does not change or delete the old settings, so you can go back to a pre-release.

On Windows, the old keys stay under `HKCU\Software\ac3forge`. Qt can make this key empty on a computer that did not have it. You can delete the key.

Crucible also copies its filter for the silent device (**Settings**, **Advanced**). A filter with the text "Desktop Atmos" does not find the new device. Clear the filter to get the default. The old Windows driver was never in a release.

## Installed copies

**Windows.** The new installer does not replace the old files. Uninstall the old version yourself. Until you do this, the old file type and the old `ac3hearth` entry in the Start menu stay.

Hearth needs a Windows Firewall rule for each program. The rules with the old names have no effect, and you can remove them. `Get-NetFirewallRule -DisplayName '*(ac3hearth*'` lists them. `hearth.exe` asks for its own rule at its first start.

**Android.** The new Shield app has the application id `com.iainchesworthlabs.shield`. The releases from `v0.3.0-beta.1` to `v0.10.0-beta.1` have an app with the id `com.ac3forge.shield`. Android does not update that app, so uninstall it. The package name in the code is `com.iclforge.shield`, and you see it in stack traces.

**Homebrew.** The tap maps the old names to the formula and the cask `iclforge`. Use `brew install iclforge` for `forge`, and `brew install --cask iclforge` for `forge-gui.app`. A tap with the old name continues to get updates.

The new names operate only after the tap has a release from after the change. Until then, `brew install ac3forge` fails with a checksum error, because the name of the source archive changed. This does not affect the cask and the installed copies. [Releasing](releasing.md) gives the current status of the tap.
