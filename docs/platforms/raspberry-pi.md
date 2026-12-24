# Raspberry Pi

A Raspberry Pi is an **aarch64 Debian/Ubuntu Linux** target for ICL Forge. There is no code that is only for the Pi. This page has the facts that are specific to the arm64 target and its HDMI output.

For toolchains, the ALSA backend, the GUI and packages, see [Linux](linux.md) and [Building from source](../building.md). All of that information applies here, with the `-arm64` presets.

## Status

| | |
|---|---|
| What runs here | All that Linux arm64 runs |
| Pi 4 Model B | Confirmed on the board on 2026-08-15: 440 of 440 tests with two compilers, with the hard real-time encode gate. The suite is larger now (the arm64 CI leg ran 3,175 tests on 2026-09-29). This page has no later full run on the board |
| Bitstream to a receiver | Confirmed over HDMI to an Atmos receiver, over ALSA and over PipeWire. TrueHD is confirmed also ([Linux](linux.md#truehd-mat)) |
| AC-4 | The decoder and the encoder build in the aarch64 legs. There is no recorded run on a Pi. ALSA can carry AC-4 bursts ([Linux](linux.md#ac-4)), but no receiver is known to accept them |
| Pi 5 | There is no recorded run. The expected behaviour is the same as on the Pi 4 |
| Pi 3 | Not a supported target. Its slower CPU can fail the real-time encode gate |
| OS | 64-bit only (`aarch64`). There is no 32-bit ARM triplet |

The measurements come from the Pi 4B. The Pi 5 cells describe the shared Linux aarch64 code, and are marked as not run if there is no Pi 5 evidence.

--8<-- "docs-snippets/generated/platform-raspberry-pi.md"

## Why there's no Raspberry Pi-specific code

The backend tree is `libs/audio/src/backend/{windows,alsa,pipewire,posix,macos,android}/`. `libs/audio/CMakeLists.txt` selects the backend by **operating system**, not by processor or device. The code does not use `#ifdef` for this, and `tools/checks/check_platform_macros.ps1` makes sure of that in CI.

Thus a Pi uses the same `if(LINUX)` branch, ALSA backend and [HDMI and S/PDIF device-name code](linux.md#audio-backend-alsa-or-pipewire) as an x86_64 computer. The target adds only these items to the build:

- the `arm64-linux-{gcc,llvm}` vcpkg overlay triplets (`cmake/vcpkg/triplets/`)
- the `config-linux-{gcc,llvm}-arm64[-debug]` presets that use them.

## Supported hardware

| Model | Status |
|---|---|
| Raspberry Pi 4 Model B | Supported and confirmed on hardware. See [Verified configuration](#verified-configuration). |
| Raspberry Pi 5 | There is **no recorded test on Pi 5 hardware**. The Pi 5 uses the same family of processors and the same `vc4`/`v3d` drivers as the Pi 4. Thus the expected behaviour is the same. |
| Raspberry Pi 3 | **Not a supported target.** It uses the same arm64 build as the Pi 4, and you can build for it. But its Cortex-A53 is much slower than the Cortex-A72 of the Pi 4. The `iclforge-perf` suite has a hard real-time encode limit, and some layouts can fail that limit on this CPU. |

A 64-bit OS is necessary (`aarch64`, not `armhf` or `armv7`). The project has no 32-bit ARM triplet, and no plan for one.

## Requirements

The requirements are the same as for [Linux](linux.md#toolchains). But the package archive of Raspberry Pi OS (Debian 13 "Trixie") does not have the GCC 16 and Clang 23 versions that CI uses. The code does not need those exact versions. The toolchain files look for these compilers, in this order:

- GCC: `gcc-16`, `gcc-15`, `gcc-14`, `gcc-13`, `gcc`
- Clang: `clang-23`, `clang`, `clang-22`, `clang-21`, `clang-20`.

GCC 14 of Trixie is in the list. Clang 19 of Trixie is not in the list. The build finds it only if it has the name `clang`. [Verified configuration](#verified-configuration) shows the versions on the board.

```bash
sudo apt install build-essential cmake ninja-build pkg-config git \
    libasound2-dev \
    qt6-base-dev qt6-base-dev-tools qt6-declarative-dev qt6-declarative-dev-tools
```

For the LLVM preset, `clang-<N>` and **`clang-tools-<N>`** are also necessary. The second package contains `clang-scan-deps-<N>`. The Ninja generator of CMake uses that program for each C++20/23 file, also for files that do not use `import` or `export`:

```bash
sudo apt install clang-19 lld-19 clang-tools-19
```

The `clang-19` package does not make a command with the name `clang`. Make one with `update-alternatives`, as the shared `setup-llvm` action does in CI:

```bash
sudo update-alternatives --install /usr/bin/clang clang /usr/bin/clang-19 100
sudo update-alternatives --install /usr/bin/clang++ clang++ /usr/bin/clang++-19 100
```

There is no recorded run of these two steps on a Pi since the Clang version in CI changed to 22 on 2026-08-23. The run on this page is from before that date.

Without `clang-tools-<N>`, configure fails with errors that do not show the cause. Each `find_package` check that compiles code (Qt6, Threads, ALSA) fails, because `clang-scan-deps` is not there. If a later Raspberry Pi OS has a newer Clang, use its number in the place of `19`.

## Building

The steps are the same as in [Building on Linux](../building.md#building-on-linux), with `-arm64` at the end of the preset name:

```bash
export VCPKG_ROOT=/opt/vcpkg
cmake --preset config-linux-gcc-arm64-debug -DICLFORGE_BUILD_GUI=ON
cmake --build --preset build-linux-gcc-arm64-debug
ctest --preset test-linux-gcc-arm64-debug
```

To build with Clang, use `linux-llvm-arm64` in the place of `linux-gcc-arm64`. `VCPKG_ROOT` supplies the same packages as on other platforms. These are Catch2, {fmt}, and the packages for Hearth (mbedTLS, cpp-httplib, libFLAC, Opus and mdns). The presets select the `hearth` feature by default.

## HDMI output

The HDMI audio output of the Pi is an ALSA card. Its name is usually like `vc4-hdmi`, or `bcm2835` on older firmware and kernels. ICL Forge has no special case for this name. `classify_digital_output()` (`libs/audio/src/backend/alsa/device_names.hpp`) finds each ALSA PCM or card whose name contains `hdmi`. It then makes the device string with the IEC 60958 channel status.

To find the name on a Pi:

```bash
aplay -L
build/config-linux-gcc-arm64-debug/bin/forge outputs
```

[Verified configuration](#verified-configuration) shows the exact names on the test board.

## Packaging

```bash
cpack --preset pack-linux-gcc-arm64
```

This makes an arm64 `.tar.gz`. If the packaging tools are on `PATH`, it also makes a `.deb` (`Architecture: arm64`) and an `.rpm`. CPack gets the architecture from `dpkg --print-architecture`. See [Packaging](../building.md#packaging), and [What gets published](../releasing.md#what-gets-published) for the packages in a release.

## Verified configuration

This run was on 2026-08-15, over SSH:

| | |
|---|---|
| Board | Raspberry Pi 4 Model B rev 1.1 (2 GB) |
| OS | Raspberry Pi OS 13 "Trixie" (Debian 13.6 base), kernel 6.18.34+rpt-rpi-v8 |
| Compilers | GCC 14.2.0 and Clang 19.1.7, from the Trixie archive. On that date, the toolchain files looked for `clang-19`. They do not look for it now ([Requirements](#requirements)) |
| CMake | 3.31.6, Ninja 1.12.1 |
| Qt | 6.8.2, from apt (`qt6-base-dev`, `qt6-declarative-dev`) |
| ALSA | `libasound2-dev` 1.2.14 |
| vcpkg | checkout at `/opt/vcpkg` |

Results:

- `config-linux-gcc-arm64[-debug]` and `config-linux-llvm-arm64[-debug]` configured and built, and **440 of 440 tests passed with each compiler**.
- The `Performance` tests passed. The Atmos/JOC encoder and the 5.1 encoder stayed in their real-time limits.
- The GUI tests (`forge_gui_qmltests`) passed without a display. `forge-gui --smoke` encoded audio and made the QML channel meters.
- `cpack --preset pack-linux-gcc-arm64` made a `.deb` with `Architecture: arm64`. Its `Depends:` list had the correct Qt packages (`libqt6core6t64`, `libqt6gui6`, `libqt6qml6`, `libqt6quick6`, `libqt6quickcontrols2-6`) and `libasound2t64`.

Builds on this board are slow, because it has 2 GB of RAM and 4 cores. A full `-j2` build (CLI, GUI, tests and examples) takes about 17 to 22 minutes. `-j4` was not tried, because of the memory.

This run found two problems, and both are corrected:

1. GCC 14.2.0 at `-O2` and `-O3` gives an incorrect `-Wnull-dereference` warning in libstdc++, and `-Werror` makes it an error. GCC 16 gives a different incorrect warning, `-Warray-bounds`. `cmake/CompilerWarnings.cmake` stops the first for GCC versions before 15, and the second for GCC 16 and later.
2. The LLVM setup did not install `clang-tools-<N>`. The shared `setup-llvm` action of icl-common-infra now installs it for each Linux LLVM leg.

**ALSA HDMI device names on this board:**

```
hdmi:CARD=vc4hdmi0,DEV=0   # HDMI port 0
hdmi:CARD=vc4hdmi1,DEV=0   # HDMI port 1 (the 4B has two micro-HDMI outputs)
hw:CARD=Headphones,DEV=0   # bcm2835 analogue out, not HDMI
```

## Live HDMI passthrough to a real receiver

This test used the same Pi and checkout. An Atmos receiver was connected to HDMI port 0 and was on.

The test found a third problem, which is corrected. The vc4-hdmi driver gives each PCM the same name, `MAI PCM i2s-hifi-0`. Only the id and the name of the *card* contain `hdmi` (`vc4hdmi0`, `vc4-hdmi-0`). `classify_digital_output()` looked only at the PCM name, so `forge outputs` did not list the ports. The function now also looks at the card id and name, and `test_alsa_device_names.cpp` has a test for this case.

`forge outputs` then showed the two HDMI ports. This is the output of that build. The current build adds a `ch` column, and `speakers` and `rates` lines below each row:

```
idx  AC-3       E-AC-3     excl PCM   name
  0  yes        yes        no         vc4-hdmi-0: MAI PCM i2s-hifi-0  [default]
  1  no         no         no         vc4-hdmi-1: MAI PCM i2s-hifi-0
```

Port 1 shows `no` in each column because nothing was connected to it.

**The receiver identified each stream correctly:**

| Stream | Result |
|---|---|
| AC-3, 2/0 stereo | Dolby Digital, 2 channels |
| E-AC-3, 2/0 stereo | Dolby Digital Plus, 2 channels |
| E-AC-3, 5.1 (no object container) | Dolby Digital Plus, 5.1 |
| Atmos `bed51` (5.1 bed, no object container) | Dolby Digital Plus, 5.1 |
| Atmos `objects`, unsigned (object container, no EMDF tag) | Dolby Digital Plus, 5.1. This receiver plays the bed of an unsigned stream. Some decoders refuse such a stream ([object signing](../concepts/object-signing.md#desktop-cli)) |
| Atmos `objects`, signed with a Dolby encoder license key (the key and the signed files are not in this repository, see [object signing](../concepts/object-signing.md)) | Atmos on the display of the receiver, with 4 height channels active (5.0.4 layout) |

`forge play` recorded 0 underruns for each stream. Use a clip that is longer than 12 seconds, because the receiver can take some seconds to show the format.

This is the hardware confirmation for HDMI passthrough over ALSA on the [Linux](linux.md#audio-backend-alsa-or-pipewire) page.

### Still to check: decoded multichannel output

In the test above, the receiver does the decode. There is no recorded test of the other method, where the Pi decodes the stream and drives the speakers. These commands do that test:

```bash
build/config-linux-gcc-arm64-debug/bin/forge outputs
build/config-linux-gcc-arm64-debug/bin/forge identify 0 7.1.4 3
build/config-linux-gcc-arm64-debug/bin/forge identify 0 7.1.4 3 1,0,2,3,4,5,6,7,8,9,10,11
```

1. Run `outputs`. It prints a channel count and a speaker list for each endpoint, from the ALSA channel maps. "Not reported" is a permitted answer.
2. Run the first `identify` command. It plays pink noise on one channel at a time, and prints the speaker and the output for each burst.
3. Compare the speaker that you hear with the speaker that `identify` prints.
4. Run the second `identify` command. It exchanges the front pair only. This shows that the routing patch controls the position of a channel.
5. Do the same steps with PipeWire. ALSA and PipeWire report their channel positions through different calls.
