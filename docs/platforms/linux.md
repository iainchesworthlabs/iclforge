# Linux

CI builds and tests ICL Forge on Linux with GCC and Clang, for the CLI and the GUI. Each pull request runs Linux GCC. The other legs run after a merge to main or in the nightly run ([CI for many agents](../ci-agentic.md)).

This page has the facts that are specific to Linux. For all presets, options and troubleshooting, see [Building from source](../building.md). The Linux host tools of Crucible have their own page, [`apps/crucible/linux/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/crucible/linux/README.md).

## Status

| | |
|---|---|
| What runs here | The library, `forge`, `forge-gui` and Crucible. Hearth (`hearth`) builds and has packages, but there is no recorded run of its window on Linux |
| Build | GCC and Clang on x64, and GCC on arm64, after each merge to main. Clang on arm64, the two sanitizer legs and the AppImage run each night |
| GUI | Optional at build time (`-DICLFORGE_BUILD_GUI=ON`). It is off by default |
| Audio backends | ALSA or PipeWire. You select one when you configure. Crucible must have PipeWire |
| Bitstream to a receiver | Confirmed on one Raspberry Pi 4B: over ALSA on 2026-08-20, over PipeWire on 2026-09-05, and TrueHD over both on 2026-11-01 |
| Other Linux hardware | There is no recorded test. The Pi results do not show that all Linux hardware works |
| AC-4 | `forge` and `forge-gui` decode and encode it, and Hearth decodes it. ALSA carries AC-4 bursts (IEC 61937-14), tested with the null device of ALSA. PipeWire has no AC-4 codec, and no receiver is known to accept AC-4. See [AC-4](#ac-4) |
| Packages | TGZ, DEB and RPM, and an x86_64 AppImage. See [Packaging](#packaging) |

This table shows x86_64 and aarch64, and the source of the evidence. The aarch64 entries that are confirmed on hardware come from one Raspberry Pi 4B.

--8<-- "docs-snippets/generated/platform-linux.md"

## Toolchains

CI uses **GCC 16** and **Clang 23.1** on **Ubuntu 26.04**. The local development environment is Ubuntu 26.04 on WSL2. The `gcc-16` package of Ubuntu 26.04 is a pre-release snapshot in the `universe` component, which the shared `setup-gcc` action enables. The archive of Ubuntu 26.04 does not have Clang 23, so CI installs it from [apt.llvm.org](https://apt.llvm.org/).

The code does not need those exact versions. The pinned versions make CI results repeatable. The toolchain files (`cmake/toolchains/linux.{gcc,llvm}.toolchain.cmake`) look for these compilers, in this order:

- GCC: `gcc-16`, `gcc-15`, `gcc-14`, `gcc-13`, `gcc`
- Clang: `clang-23`, `clang`, `clang-22`, `clang-21`, `clang-20`.

Thus the build finds an older compiler if it has one of those names. The [Raspberry Pi run](raspberry-pi.md#verified-configuration) passed the full suite with GCC 14.2 and Clang 19.1.7. At that time, `clang-19` was also in the list ([Raspberry Pi requirements](raspberry-pi.md#requirements)).

The presets `config-linux-gcc` and `config-linux-llvm`, and their `-debug` versions, use this list. They do not use the first compiler on `PATH`.

## Audio backend: ALSA, or PipeWire

On Linux, one of two backends does live capture (`forge devices` and `record`), monitor playback (`forge monitor`) and IEC 61937 passthrough (`forge outputs` and `play`):

- **ALSA**, if its headers are available.
- **PipeWire**, through its native `pw_stream` API, if its headers are available and the ALSA headers are not.

All other functions use files only, and do not need an audio backend. For example, `forge spdif` writes a WAV that a player can send to a receiver, and `forge unspdif` reads such a WAV.

An S/PDIF or HDMI **input** can also carry a bitstream. ALSA and PipeWire give those samples as usual PCM, and do not identify the codec. `forge record` finds the IEC 61937 bursts, and writes the elementary stream. `forge live` finds the bursts and stops. There is no recorded test of this with capture hardware, but the burst format agrees with the `spdif` muxer of FFmpeg in the two directions.

The two dependencies are optional. For ALSA:

```bash
sudo apt-get install libasound2-dev
```

(`alsa-lib-devel` on Fedora, `alsa-lib` on Arch). For PipeWire:

```bash
sudo apt-get install libpipewire-0.3-dev
```

(`pipewire-devel` on Fedora). If the headers of both are available, the build uses ALSA. You do not need PulseAudio headers or a vcpkg port.

If no headers are available, configure continues and the build has no audio backend. Its functions return `kNoBackend`, and the usage text of `forge` marks the affected commands as `UNAVAILABLE HERE`. `ICLFORGE_WITH_ALSA` and `ICLFORGE_WITH_PIPEWIRE` have the default `AUTO`. Set one to `ON` to stop configure if its headers are missing. Package builds must do this.

### Why ALSA still comes first

The two backends do capture and monitor playback in the same way. Passthrough is the difference.

On Linux, a program opens a bitstream as 16-bit stereo PCM. The IEC 60958 **channel status** tells the receiver that the data is not audio (AES0 bit 1). ALSA puts that bit in the device name (`iec958:CARD=PCH,DEV=0,AES0=0x06,…`). This always works if the hardware is compatible.

PipeWire has a native mechanism, `SPA_MEDIA_SUBTYPE_iec958`. But a PipeWire sink offers a compressed codec only if the session manager sets the `iec958.codecs` property of the sink. WirePlumber sets it from the EDID of the display. On the test Pi, the HDMI sink had `[PCM, DTS, AC3, EAC3, TrueHD, DTS-HD]` with no manual configuration.

If the sink gives no EDID data, or the session manager does not read it, a person must set the codec list. The library cannot do that. For this reason, ALSA is first when both are available. [Why ALSA still comes first](../building.md#why-alsa-still-comes-first) has the full reason, and the option that selects PipeWire.

### AC-4

For ALSA, AC-4 bursts (IEC 61937-14) are the same as AC-3 bursts: the channel status says "not audio" for each codec. `PassthroughSink` sends AC-4 at the content rate, and AC-4 HBR4 at four times the content rate. An AC-4 burst has the length of its frame, so the sink accepts bursts of different lengths at the 1000/1001 frame rates.

PipeWire must have a name for the codec. Its IEC 958 codec list (`spa/param/audio/iec958.h`, 1.6) has no AC-4, so the PipeWire backend refuses AC-4 with `kUnsupportedFormat`. The two backends refuse AC-4 HBR16, which must have the eight-channel high-bit-rate link.

The ALSA code is tested with the `null` device (`libs/audio/tests/test_alsa_null_backend.cpp`). No receiver is known to accept AC-4, so there is no receiver test.

Thus the commands do this with AC-4:

| Command | Result |
|---|---|
| `forge play` | Decodes the stream and plays PCM, the same as `monitor` |
| `forge live` with `codec=ac4` | Sends 5.1 AC-3 to a bitstream output |
| `forge spdif` and `unspdif` | Write the AC-4 bursts to a WAV, and read them |
| `forge record` | Finds AC-4 bursts in a capture and writes the AC-4 stream. Tested with synthetic input only |

### TrueHD (MAT)

!!! success "Run on one receiver: ALSA and PipeWire, from a Raspberry Pi 4B into an Onkyo TX-RZ740"
    The runs were on 2026-11-01, over HDMI. The receiver reported TrueHD for each of them:

    - A WAV from `forge spdif`, played with `aplay` over ALSA, with 48 kHz and 96 kHz content. The display showed "DD DTHD 2.0", and the network status was "Dolby Audio - TrueHD, 48 kHz, 5.1 ch".
    - The `PassthroughSink` of this library over ALSA and over PipeWire, for 26 seconds each, with no underruns.

    The receiver took 1.5 to 4.8 seconds to lock, so the link must start before the first burst. There is no recorded test on other Linux hardware or with another receiver.

A MAT burst has 3,840 frames of eight 16-bit channels, which is 61,440 bytes. The link rate is 192 kHz for content in the 48 kHz family, and 176.4 kHz for the 44.1 kHz family. This carrier decision is provisional ([libs/containers/ERRATA.md](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md), question 7). `apps/hearth/engine/src/mat_status.hpp` lists the recorded runs for each platform.

`PassthroughSink` opens TrueHD (`BitstreamFormat::kMat`) as 16-bit PCM with **eight channels**. The channel status has the non-audio bit and the link rate (`AES3=0x0e` for 192 kHz, `0x0c` for 176.4 kHz). Only an HDMI output has eight channels at 192 kHz, so a S/PDIF output does not accept TrueHD. The sink refuses a stereo device (`kFormatRejected`), because a MAT burst on two channels is noise.

The capability data of a sink has a MAT entry (CEA-861 audio format code 12), together with AC-3 and E-AC-3. It comes from the ELD with ALSA, and from the `iec958.codecs` list with PipeWire. PipeWire uses the `TRUEHD` codec of SPA at the link rate.

The automatic tests check the device names, the channel status, the codec list and the ELD data. They also write a burst to the `null` and `file` devices of ALSA, and compare the eight-channel output with the input (`libs/audio/tests/test_alsa_null_backend.cpp`).

### What has and has not been verified

!!! note "ALSA and PipeWire are each hardware-confirmed once, on one Raspberry Pi"
    The local development environment (WSL2) has no sound devices and no PipeWire session. The full suite passes there with ALSA, without ALSA, with PipeWire, and with the address and undefined-behaviour sanitizers. The `null` device of ALSA tests the ALSA backend from start to stop.

    The hardware results come from one Pi 4B and one receiver:

    - **ALSA, 2026-08-20.** The receiver identified AC-3, E-AC-3 and Atmos streams correctly over HDMI. See [the Raspberry Pi page](raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver).
    - **PipeWire, 2026-09-05.** The display showed "5.1 DD+" for an E-AC-3 file, and "Atmos/DD+" at 7.1 for the live engine of Crucible with an object.
    - **TrueHD, 2026-11-01**, over the two backends. See [TrueHD (MAT)](#truehd-mat).

    Each output accepts different formats. `forge outputs` examines each one and shows the result. With PipeWire, it shows a bitstream format only if the `iec958.codecs` list of the sink has that format.

## Crucible requires PipeWire

`forge` and `forge-gui` use ALSA or PipeWire ([Forge](../forge/index.md)). [Crucible](../crucible/index.md) must have PipeWire to capture the sound of each application, and its build refuses an ALSA configuration.

As a result, Crucible cannot use the `iec958` device names of ALSA. Its passthrough depends on the `iec958.codecs` property, which the session manager sets. See [the plan](../crucible/design/promotion.md#alsa-or-pipewire).

### What a tap follows

A tap takes each output stream of the process, and also the streams that the process opens later. The tap makes its own links. It does not ask the session manager for a target. If the target of a capture stream goes away, WirePlumber connects the stream to the default source, which is usually a microphone. While the application has no stream, the tap gives silence.

The test used PipeWire 1.0.5 and WirePlumber 0.4.17 with software devices. There is no recorded test on a desktop with a sound card.

## Reading a sink's own EDID/ELD

If you give `forge play` a `device_index`, it reads which formats the sink accepts before it selects a format ([Following the sink](../forge/cli/commands.md#following-the-sink)). `iclforge::audio::read_sink_capabilities()` does this:

- **ALSA.** The HD-audio kernel driver puts the CEA-861 Short Audio Descriptors of each HDMI and DisplayPort sink in `/proc/asound/<card>/eld#<dev>.<port>`. The function finds the card and the device in the same way as `enumerate_render_devices()` (`libs/audio/src/backend/alsa/candidates.hpp`), and reads that file.
- **PipeWire.** WirePlumber sets `iec958.codecs` on an HDMI or S/PDIF node from the ELD of the sink. The function gives those codecs. The property has no channel count or sample rates for PCM. If a node does not have the property, the result is "no descriptor".

If there is no descriptor, `play` uses the same live check as `outputs`.

**There is no recorded hardware test of the ALSA file path.** The unit tests use example text in the format of `/proc/asound` (`libs/audio/tests/backend/alsa/test_alsa_eld_parsing.cpp`). If a card has more than one HDMI port, the function identifies a port only by the device index in the ALSA name. This has no test with such hardware.

## GUI: opt-in, not on by default

The Linux presets set `ICLFORGE_BUILD_GUI` to **OFF**, because many Linux computers have no Qt kit. The GUI builds on Linux, and passes its `--smoke` run in CI. `cmake/icl/FindQt6.cmake` finds the Qt kit. Install Qt 6.5 or later, and then set the option:

```bash
cmake --preset config-linux-gcc-debug -DICLFORGE_BUILD_GUI=ON
```

On Debian and Ubuntu, install these packages:

```bash
sudo apt install qt6-base-dev qt6-base-dev-tools qt6-declarative-dev qt6-declarative-dev-tools
```

Other distributions have packages with other names (Fedora: `qt6-qtbase-devel` and `qt6-qtdeclarative-devel`).

The windows of Hearth and Crucible need Qt 6.8 or later. With an older kit, the build gives a warning and does not build them. Hearth builds by default if Qt is available. Crucible needs `-DICLFORGE_BUILD_CRUCIBLE=ON` and PipeWire.

CMake can give warnings about QML plugins that are not linked. You can ignore them ([GUI on Linux](../building.md#gui-on-linux)).

## Building

```bash
export ICL_VCPKG_STORE=$HOME/.cache/icl/vcpkg   # once; or VCPKG_ROOT=/path/to/vcpkg
cmake --preset config-linux-gcc-debug
cmake --build --preset build-linux-gcc-debug
ctest --preset test-linux-gcc-debug
```

To build with Clang, use `linux-llvm` in the place of `linux-gcc`. To build `forge-gui`, install Qt and add `-DICLFORGE_BUILD_GUI=ON` to the configure command.

A vcpkg checkout is necessary. `ICL_VCPKG_STORE` makes one at the first configure, or `VCPKG_ROOT` gives the path of yours ([which vcpkg](../building.md#which-vcpkg-a-configure-uses)). It supplies these packages:

- Catch2 and {fmt}
- mbedTLS, cpp-httplib, libFLAC, Opus and mdns, through the `hearth` feature that the desktop presets select
- Tracy, through the `profiling` feature, which the presets select.
- Boost, only if you select the `adm` feature.

## Packaging

```bash
cpack --preset pack-linux-gcc
```

For the Clang build, use `pack-linux-llvm`. For arm64, add `-arm64` to the preset name. The command makes a tarball. If the packaging tools are on `PATH`, it also makes a DEB and an RPM. A local package contains the parts that you configured, so it has the GUI only if you selected it.

A release uses `pack-linux-gcc` and `pack-linux-gcc-arm64` with the GUI on. These are the packages:

| Package | Content |
|---|---|
| `iclforge` | `forge` and `forge-gui` |
| `libiclforge1` | The shared library |
| `libiclforge-dev` (`iclforge-devel` as an RPM) | The headers and the development files |
| `iclforge-hearth` | Hearth |
| `iclforge-crucible` | Crucible, from a separate PipeWire build |

v0.11.0-beta.1 has all of them for x86_64 and aarch64, and the x86_64 AppImage. Crucible has no RPM. See [Packaging](../building.md#packaging).

A package with the GUI also installs these files from `apps/forge/gui/packaging/linux/`:

- `com.iainchesworthlabs.forge-gui.desktop`
- an AppStream metadata file
- a MIME file for `audio/ac3` (`*.ac3`) and `audio/eac3` (`*.ec3`).

Hearth is the default application for these two types, so only `com.iainchesworthlabs.hearth.desktop` has the `MimeType` line (`apps/hearth/ui/packaging/linux/`). No package declares a type for AC-4.

The desktop files, the AppStream ids and the application ids of the windows have the form `com.iainchesworthlabs.<program>`. Each desktop file also has a `StartupWMClass=` line, which connects an X11 window to its launcher. CI builds these packages. There is no recorded test of a person who installs one and opens an `.ac3` file from the desktop.

## Names of the files

| File | x86_64 | 64-bit ARM |
|---|---|---|
| Archive | `iclforge-<version>-linux-x86_64.tar.gz` | `iclforge-<version>-linux-arm64.tar.gz` |
| Debian package | `iclforge_<version>_amd64.deb` | `iclforge_<version>_arm64.deb` |
| RPM package | `iclforge-<version>-1.x86_64.rpm` | `iclforge-<version>-1.aarch64.rpm` |
| AppImage | `iclforge-<version>-linux-x86_64.AppImage` | None |

Hearth, hearth-player and Crucible have the same pattern, with their own name at the start. Releases up to v1.0.0-rc.1 have other names, and a `.zip` beside each `.tar.gz`.

## AppImage

The `.deb` and `.rpm` packages use the Qt 6 of the distribution. They do not install if that Qt is older than 6.5 or if its QML packages are different. The AppImage of `forge-gui` contains its own Qt 6 and QML modules, so it does not have this limit.

**The project uses AppImage and not Flatpak.** `forge-gui` must have direct access to audio devices for IEC 61937 passthrough. The sandbox of Flatpak prevents that access, unless the package removes most of the sandbox. A Flatpak also adds a Flathub review and a second Qt 6 runtime. An AppImage has no sandbox, so ALSA and PipeWire work as they do for an installed program.

### Build recipe

```bash
cmake --preset config-linux-gcc -DICLFORGE_BUILD_GUI=ON
cmake --build --preset build-linux-gcc
cmake --install build/config-linux-gcc --prefix AppDir/usr --component runtime
# plus --component library/libruntime too, only if `ldd` on the built forge-gui binary
# shows it dynamically linking a project .so (BUILD_SHARED_LIBS=ON) - see the
# linux-appimage CI job for the check.
linuxdeploy-x86_64.AppImage --appdir AppDir \
  --executable AppDir/usr/bin/forge-gui \
  --desktop-file AppDir/usr/share/applications/com.iainchesworthlabs.forge-gui.desktop \
  --icon-file AppDir/usr/share/icons/hicolor/256x256/apps/forge-gui.png \
  --plugin qt --output appimage
```

The install rules in `apps/forge/gui/CMakeLists.txt` make the directory layout that [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy) uses. The `--install --component runtime` step does the CMake part, and there is no separate package target.

### The actual glibc floor

The AppImage must have **glibc 2.35 or later** on the computer that runs it. CI builds it in an `ubuntu:22.04` container, which has glibc 2.35. The other Linux legs use `ubuntu:26.04`. With the older glibc, the AppImage can run on more distributions.

- GCC 16 comes from the PPA that the shared `setup-gcc` action adds. The action writes the apt source and its pinned key, and does not use the Launchpad API.
- Qt comes from `jurplel/install-qt-action`, so its version does not depend on the container.
- The AppImage contains `libstdc++` and `libgcc_s` (`linuxdeploy --library`). By default, `linuxdeploy` does not include them. But GCC 16 has a newer `libstdc++` than most distributions.

### How this is verified

The `linux-appimage` job in `.github/workflows/_build.yml` builds the AppImage in the nightly run and in a release. Then it runs `forge-gui --smoke` from the AppImage in a second container, `debian:12-slim`, with `QT_QPA_PLATFORM=offscreen`. That container has no Qt and no build tools. The job passes only if the exit code is 0. There is no recorded test on a desktop.

The job installs one package in the second container: `libasound2`. The `.deb` and `.rpm` packages also declare it as a dependency. ALSA uses plugins and configuration files of the host computer. A copy of `libasound.so.2` in the AppImage can load and then find no devices.

## CI

| Run | Linux legs |
|---|---|
| Pull request | `linux-gcc` |
| After a merge to main | `linux-gcc`, `linux-llvm`, `linux-gcc-arm64` |
| Nightly | All of the above, `linux-llvm-arm64`, `linux-llvm-asan-ubsan`, `linux-llvm-tsan`, `linux-appimage` |

The first three legs install Qt 6, and build and run `forge-gui` ([CI for many agents](../ci-agentic.md#the-tiers)).

**Sanitizer legs.** `linux-llvm-asan-ubsan` uses AddressSanitizer and UndefinedBehaviorSanitizer. `linux-llvm-tsan` uses ThreadSanitizer, and runs only the tests with the `concurrency` label. These are `libs/audio/tests/` and `apps/forge/cli/tests/test_cli_live.cpp`. Clang refuses `-fsanitize=address,thread`, so there are two presets. The two legs build the CLI only, because a Qt install takes too much time.

**Nightly parts of the usual legs.** Some slow parts run only each night (`deep_only` in `.github/ci/legs.jsonc`):

- the pass without ALSA on `linux-gcc` and `linux-gcc-arm64`
- the float32 and fixed-point variants on `linux-gcc`
- the shared-library pass on `linux-llvm`.

**arm64 legs.** `linux-gcc-arm64` and `linux-llvm-arm64` run on ARM hardware (the `ubuntu-24.04-arm` runner of GitHub), not on QEMU. [Raspberry Pi](raspberry-pi.md) has the hardware results for this architecture. `linux-llvm-arm64` also builds Crucible, runs its Qt Quick tests and makes its `.deb`.

**ALSA tests.** The ALSA backend has tests of its own: `libs/audio/tests/backend/alsa/`, `libs/audio/tests/test_alsa_null_backend.cpp` and `apps/forge/cli/tests/test_cli_live_alsa.cpp`. They run only in a build that uses ALSA. If the GUI is on and `libasound2-dev` is not there, a Linux build runs the same suite as Windows, without these tests.

To run the full suite, use `ctest --preset test-linux-gcc-debug`, or the preset for your build. [Verified configuration](../building.md#verified-configuration) has the full CI matrix.
