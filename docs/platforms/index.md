# Platforms

This page shows where ICL Forge runs, and which page has the detail. If this page and a platform page disagree, the platform page is correct.

The first tables compare products across platform families. [Which page](#which-page) is for the hardware that you have. [Which interface](#which-interface) is for the way that you want to call the code. The claims do not all have the same strength. [Reading the evidence](#reading-the-evidence) describes the four levels.

## Feature support at a glance

This table compares the main features across platform families.

- **Source** means that the feature is available to code or applications that you build from this tree.
- **Limited** means that the variants in the family are different.
- The evidence line gives the source of the claim: hardware, CI, an experimental CI leg, a build only, or emulation.

Select a platform heading to see its table of variants.

--8<-- "docs-snippets/generated/platform-feature-overview.md"

## Product availability at a glance

- **Published** means that you can download a package now.
- **Next release** means that the packaging is ready, but no tagged release has the package.
- **Source** and **In development** do not promise an application that you can download.

The [home-page selector](../index.md) gives the release or the build instructions for a product, a platform and a variant.

--8<-- "docs-snippets/generated/platform-product-overview.md"

## Which page

| You have | Read | What runs there | Current status |
|---|---|---|---|
| **A Windows PC** (x64 or ARM64; there is no test of ARM64 with sound) | [Windows](windows.md) | The library, `forge`, `forge-gui`, Hearth and Crucible | CI builds and tests MSVC and clang-cl. Live capture, monitor playback, `spatial` output and exclusive-mode passthrough (AC-3, E-AC-3 and signed Atmos) are confirmed on hardware. The receiver was an Onkyo TX-RZ740 over HDMI. WASAPI has no IEC 61937 format for AC-4, so AC-4 goes to an output as decoded PCM. |
| **A Linux PC** (x64 or arm64) | [Linux](linux.md) | The library, `forge`, `forge-gui` and Crucible. Hearth builds and has packages, but there is no recorded run of its window | CI builds and tests GCC and Clang. The audio backend is ALSA or PipeWire. `forge-gui` is optional at build time (`-DICLFORGE_BUILD_GUI=ON`). Bitstream output is confirmed from [one machine](raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver) to a receiver. AC-4 bursts go out over ALSA only, and no receiver is known to accept AC-4. |
| **A Mac** (Apple Silicon or Intel) | [macOS](macos.md) | The library, `forge` and `forge-gui`. Hearth and Crucible have packages, but no recorded run | CI builds and tests Apple Silicon and Intel. The project has no Mac, so nothing on macOS has a recorded capture or playback. The [Core Audio process tap](macos.md#per-application-capture-the-core-audio-process-tap) is off by default, because its one run on Apple Silicon did not return. Core Audio has no AC-4 format, so AC-4 can go to an output only as decoded PCM. |
| **A Raspberry Pi 4B** | [Raspberry Pi](raspberry-pi.md) | All that Linux arm64 runs. There is no code that is only for the Pi | The full suite passed on a Pi 4B on 2026-08-15 with two compilers, with the real-time encode gate. Atmos and TrueHD went over HDMI to a receiver. The Pi 5 has no recorded run, and the Pi 3 is not a supported target. There is no recorded run of the AC-4 code on a Pi. |
| **An NVIDIA Shield** (Android TV) | [Android](android.md) | Shield Atmos Demo and Hearth for Android. `forge` and `forge-gui` do not run there | The demo encodes Atmos live, and sends it through HDMI passthrough to a receiver. A game controller moves the objects. This is confirmed on 2017 Shield hardware. You sideload the applications; they are not in the Play Store. |
| **A browser** | [WebAssembly](wasm.md) | Decode and encode modules for AC-3, E-AC-3, AC-4 and TrueHD, with demo pages, and an Atmos object page. Also the [player page of Hearth](../hearth/web-player.md), which plays in a group | The demo pages are [published](../wasm-demo.md). npm does not have the `iclforge-wasm-decoder` package. To get it, build it from `bindings/js/`. CI tests the player page, which plays to 7.1, in Chromium. There is no recorded run of it on a phone. |
| **An ESP32-S3** (ESP-IDF, FreeRTOS) | [ESP32-S3](bare-metal/esp32-s3.md) | `iclforge::ac3_minimal` as an ESP-IDF component, for decode or for encode, and the Hearth sink | AC-3 and E-AC-3 decode is correct, and is in real time for each fixture at 240 MHz ([Timing](bare-metal/esp32-s3.md#timing)). AC-3 and E-AC-3 stereo encode is in real time; 5.1 encode is not. AC-4 plays 2.0 and 5.1, with its state in PSRAM. The Hearth sink must have a board with 8 MB of PSRAM. See [What the part can and cannot do](bare-metal/esp32-s3.md#what-the-part-can-and-cannot-do). |
| **An ESP32-C3** (ESP-IDF, FreeRTOS) | [ESP32-C3](bare-metal/esp32-c3.md) | The same component, which decodes in the fixed-point tier because the part has no floating-point unit | CI runs a probe under QEMU. Twelve of the fourteen fixtures decode, with PCM that is identical to the PCM of the x86 host. The two 7.1.4 fixtures do not fit in the SRAM. There is no recorded speed on a C3 board. AC-4 builds, but does not fit in the memory of the part. |
| **An ESP32-C6** (ESP-IDF, FreeRTOS) | [ESP32-C6](bare-metal/esp32-c6.md) | The same component in the fixed-point tier, on one 160 MHz RISC-V core with 512 KB of SRAM | Measured on a board, without a network and with Wi-Fi in use. The PCM of all fourteen fixtures is identical to the PCM of the host. With Wi-Fi in use, AC-3 5.1 takes 0.82 of real time and E-AC-3 5.1 takes 0.96. E-AC-3 7.1 takes 1.09, which is too slow. The AC-4 decoder does not fit beside Wi-Fi. |
| **An ESP32-P4** (ESP-IDF, FreeRTOS) | [ESP32-P4](bare-metal/esp32-p4.md) | The same component in the float tier, with the AC-4 decoder, and the Hearth sink | Measured on boards at 360 MHz. All fourteen AC-3 and E-AC-3 fixtures decode correctly and in real time. AC-4 plays 2.0, 5.1, 5.1.4 and a maximum of 7 objects in real time ([AC-4](bare-metal/esp32-p4.md#ac-4)). QEMU does not emulate the part, so CI builds the firmware and does not run it. |
| **An ESP32 development kit for a Hearth sink** | [ESP32 build profiles](bare-metal/build-profiles.md) | `hearth_sink`, from one locked ESP-IDF configuration for each board and codec set | CI builds each profile, and stops if the build is different from the profile. CI plays the ESP32-S3 release profile under QEMU. The figures for the ESP32-C6 and the ESP32-P4 come from boards. |
| **A board with no operating system** | [Bare metal](bare-metal/cortex-m3.md) | `iclforge::ac3_minimal`: one static library for decode or for encode, with no exceptions and no RTTI | CI runs it on the `mps2-an385` machine of QEMU (Cortex-M3, no FPU). A probe checks the levels, the image size and the memory use of fourteen fixtures. CI runs the default arithmetic and the fixed-point tier. A third probe decodes six AC-4 streams, with PCM that is identical to the PCM of the x86-64 host. There is no recorded run on a real board. |

**Windows kernel driver.** On Windows, Crucible uses a kernel driver for its silent output device. The Crucible archive has the scripts that install the driver, but does not have the driver. You build the driver from source.

The driver has a **test signature only**, so a Windows machine with default settings does not load it. To run Crucible without the driver, see [Crucible's install page](../crucible/install.md#without-the-driver). [The null-sink driver on ACX](windows-driver-acx.md) has the detail. [The Windows demo page](windows-demo.md) is the record of the demo that came before Crucible.

## Which interface

| You want to call it from | Where that runs | Read |
|---|---|---|
| **A shell** (`forge`) | Windows, Linux (also the Pi) and macOS | [CLI reference](../forge/cli/index.md), [Forge](../forge/index.md) |
| **A window** (`forge-gui`) | Windows, Linux and macOS, with packages for all three. From source, only the Windows presets build it by default. On the others, set `-DICLFORGE_BUILD_GUI=ON`. Qt is necessary on all of them | [GUI guide](../forge/gui/index.md) |
| **A desktop application** (Crucible) | Windows and Linux, with packages in each release. macOS has a package in each release from v0.12.0-beta.1. There is no recorded run on macOS | [Crucible](../crucible/index.md) |
| **A desktop player** (`hearth`) | Windows and Linux, with packages in each release, and macOS with a package in each release from v0.12.0-beta.1. There is a recorded run of the window only on Windows | [Hearth](../hearth/index.md) |
| **A Hearth sink** (`hearth_sink`) | The ESP32-S3, as one player or as two boards in a group. The ESP32-C6, in stereo only ([setup guide](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#on-the-esp32-c6)). The ESP32-P4, chip revisions v1.x and v3.x. The v3.x image has a lyric screen for a 7-inch panel | [Hearth](../hearth/index.md), [An ESP32-S3 sink](../hearth/sink-esp32-s3.md), [An ESP32-P4 sink](../hearth/sink-esp32-p4.md) |
| **C++** | Each desktop platform above, WebAssembly and [bare metal](bare-metal/index.md) | [Library conventions](../library/index.md) |
| **C** | Each place where the C++ library builds | [C API](../library/c-api.md) |
| **Python** | `pip install iclforge`. There are wheels for Windows x64, macOS (Apple Silicon and Intel) and Linux (x86_64 and aarch64) | [Python bindings](../library/python-api.md) |
| **Rust** | In the tree at `bindings/rust/`, on the C API. It is not published to crates.io | [Rust bindings](../library/rust-api.md) |
| **An ESP-IDF component** | ESP32-S3 (decode or encode), ESP32-C3 and ESP32-C6 (fixed-point decode) and ESP32-P4 (float decode). The AC-4 decoder is an option, `CONFIG_ICLFORGE_AC4`, with timing from a P4 and an S3. ESP-IDF controls the build, so there is no ICL Forge preset | [ESP32-S3](bare-metal/esp32-s3.md), [ESP32-C3](bare-metal/esp32-c3.md), [ESP32-C6](bare-metal/esp32-c6.md), [ESP32-P4](bare-metal/esp32-p4.md) |
| **An ESPHome component** | AC-3 and E-AC-3 through the media player of ESPHome | [ESPHome](bare-metal/esphome.md) |
| **JavaScript** | A browser, through WebAssembly. The npm package is not published | [WebAssembly](wasm.md) |
| **Shield Atmos Demo** | An NVIDIA Shield, by sideload | [Android](android.md) |

## Reading the evidence

These tables use four levels of evidence:

- **Confirmed on hardware.** A person connected the hardware, and it worked. Examples are the Windows passthrough, the Pi 4B with a receiver, and the Shield with a receiver.
- **Built and tested in CI.** The code builds and its tests pass on hosted runners. [CI for many agents](../ci-agentic.md#the-stages) shows which legs run in each stage. This is the level of all macOS code that has a test. It is also the level of each desktop platform for code that does not use sound hardware. In the tables, "experimental CI" is a leg whose failure does not stop a run.
- **Built, and run under emulation.** The [bare-metal profile](bare-metal/cortex-m3.md), the ESP32-C3 build and the ESP32-S3 build decode correctly on QEMU. Emulation gives no data about speed. The times for the ESP32-S3, the ESP32-C6 and the ESP32-P4 come from boards.
- **Written, with no complete run.** Examples are capture through the macOS process tap, and the Crucible application on macOS. The code compiles, and tests check some of its parts.

One target can have different levels for different features. For example, macOS has the second level for its build and the fourth level for its process tap. Read the platform page before you depend on a feature.

[Testing and benchmarking the ESP32 boards](bare-metal/board-bench.md) shows which checks run on the host, under QEMU, in CI and on a board. It also has the measurements from the boards.

## Codec detail

[Capabilities and limitations](../library/capabilities.md) lists each coding mode, layout, sample rate, metadata field and Annex E tool, with its specification reference. Desktop and WebAssembly builds have the full AC-3 and E-AC-3 codec, and the AC-4 decoder and encoder ([AC-4 decoding and encoding](../library/ac4.md)).

Minimum-footprint and fixed-point builds have fewer features, because of memory, arithmetic and speed limits. The tables of variants and the bare-metal pages record those limits. [ESP32 memory layout](bare-metal/memory-layout.md) compares the flash and RAM of three ESP32 kits.

The AC-4 decoder is an option of the ESP-IDF component (`CONFIG_ICLFORGE_AC4`, for parts with an FPU). It has measurements on the ESP32-P4 and the ESP32-S3. The [application coverage matrix](../library/application-coverage.md) shows which library features each application uses.
