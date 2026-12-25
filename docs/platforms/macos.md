# macOS (Apple Silicon and Intel, Homebrew LLVM)

!!! note "Verified in CI only: no Mac host is available to this project"
    The project has no Mac. All results on this page come from two CI legs on GitHub runners:

    | Leg | Runner | Presets | When it runs |
    |---|---|---|---|
    | `macos-llvm` | `macos-latest` (Apple Silicon) | `config-macos-llvm`, `config-macos-llvm-debug` | After each merge to main |
    | `macos-llvm-x64` | `macos-15-intel` (Intel hardware, not Rosetta) | `config-macos-llvm-x64`, `config-macos-llvm-x64-debug` | Nightly |

    A release builds the two of them. If a leg fails, it opens the `main-red` or `main-red-nightly` issue ([CI for many agents](../ci-agentic.md#after-the-merge)).

    **One section has less evidence.** The code in [Per-application capture](#per-application-capture-the-core-audio-process-tap) compiles, but there is no recorded capture with it.

## Status

| | |
|---|---|
| What runs here | The library, `forge` and `forge-gui`. The window of Hearth builds. The macOS part of Crucible compiles and its tests run |
| Build | Two CI legs: Apple Silicon after each merge, and Intel each night |
| Minimum OS | macOS 14.4 (Sonoma), which is the minimum of Qt 6.12. `cmake/toolchains/macos.llvm.toolchain.cmake` sets it as the deployment target. The Homebrew cask can only say macOS 14 |
| Sound | **There is no recorded capture or playback on macOS.** A hosted runner has a virtual output device (`Apple Virtual Sound Device`), but no audio hardware |
| Core Audio process tap | Written, and **off by default**. In its one run on Apple Silicon, a Core Audio call did not return |
| Crucible | Compiles, and its tests run in CI. There is no recorded run of the application on a Mac |
| AC-4 | `forge` and `forge-gui` decode and encode it with the same code as on other platforms. Core Audio has no AC-4 format, so AC-4 can go to an output only as decoded PCM |
| Packages | A universal `.dmg` with `forge` and `forge-gui`, a Homebrew cask for the GUI and a source formula for the CLI. An automatic test installed the two on a macOS runner with v0.12.0-beta.1. There is no recorded test of the sound on a Mac. Hearth, [hearth-player](../hearth/player.md) and Crucible each have a universal zip from the next release. **The programs in the `.dmg` of v0.11.0-beta.1 do not start** ([Packaging](#packaging)) |

The two builds make one universal package. The entries **Source** and **In development** have no confirmation on sound hardware.

--8<-- "docs-snippets/generated/platform-macos.md"

## Toolchain

The build uses LLVM from Homebrew, not the clang of Apple (`cmake/toolchains/macos.llvm.toolchain.cmake`). The vcpkg triplet is `arm64-macos-llvm` for Apple Silicon and `x64-macos-llvm` for Intel. The toolchain file gets the architecture from `VCPKG_TARGET_ARCHITECTURE`, or from `uname -m`.

The LLVM version is not pinned, because the Homebrew `llvm` formula has no pinned version. CI installs the current version and reports it. The Intel job of CI is different, because Homebrew makes no binary packages for Intel Macs any more: `tools/ci/install_macos_intel_tools.sh` installs LLVM 23.1.0, the last one that Homebrew made for them. On your own Intel Mac, `brew install llvm` compiles LLVM, which takes some hours.

## Universal binaries

The macOS packages of a release are **universal (arm64 + x86_64)**: a `.dmg` with `forge` and `forge-gui`, a zip with Hearth, and a zip with Crucible. CI makes them in these steps:

1. `macos-llvm` and `macos-llvm-x64` each build for one architecture, and install a tree for each package.
2. The `package-macos-universal` job joins each Mach-O file of the two trees with `lipo -create` (`tools/ci/merge_macos_trees.py`). These files are the programs and the Qt libraries in each application.
3. The job signs each application again, without a certificate.
4. The job makes the image with `hdiutil`, and the zip files of Hearth and Crucible. It also joins `hearth-player`, and makes its zip file.
5. The job opens the packages, and starts `forge`, `forge-gui` and Hearth from them.

The script examines the result. It stops the release if a program does not have the two architectures or the execute permission. It also stops if a framework does not have its symbolic links.

v0.10.0-beta.1 (2026-09-01) was the first release from this job. The releases until v0.11.0-beta.1 have no package for Hearth, `hearth-player` or Crucible.

Each leg also makes a `.dmg` for its own architecture in the nightly run. This is a test of the packaging, and a release does not publish it. See [Packaging](#packaging) and [What gets published](../releasing.md#what-gets-published).

## Audio backend: CoreAudio

`libs/audio/src/backend/macos/` is the CoreAudio backend. It does capture, monitor playback and IEC 61937 passthrough through the Audio HAL (`AudioObjectID`, `AudioDeviceIOProc`).

**Passthrough of AC-3.** CoreAudio has no bitstream option when a program opens a device. The backend takes hog mode on a digital output, and changes its *physical* stream format (`kAudioStreamPropertyPhysicalFormat`) to `kAudioFormat60958AC3`. The header of `libs/audio/src/backend/macos/passthrough.cpp` describes this method. MythTV, mpv and VLC use the same method.

**Passthrough of E-AC-3.** The backend also looks for `kAudioFormatEnhancedAC3` in the physical formats of the stream. The Apple documentation says that Apple Silicon Macs can send Dolby Digital Plus over HDMI, but does not describe the HAL method. If the driver does not have that format, the backend reports that E-AC-3 passthrough is not available.

**Passthrough of AC-4.** This is not possible, because Core Audio (`CoreAudioBaseTypes.h`) has no format ID for AC-4. `PassthroughSink` refuses AC-4 with `kUnsupportedFormat`, and `supports_ac4_passthrough` is false on each device.

**Passthrough capture.** IEC 61937 bursts arrive as usual PCM samples, so capture does not need a special method. `iclforge::containers::iec61937::PassthroughDetector` finds the bursts:

- `forge record` writes the elementary stream.
- `forge live` stops, because the bursts are not audio.
- `forge unspdif` does the same work on a file.

This code is the same on all platforms. See [Windows](windows.md#passthrough-capture) for what is confirmed.

**Evidence.** CI runs the tests that do not need a device (`iclforge-audio-tests`): device lists on a computer with no devices, format selection and sample conversion. There is no recorded test with a digital output or a receiver.

**No EDID/ELD data.** On ALSA and PipeWire, `forge play` can read which formats a sink accepts ([Following the sink](../forge/cli/commands.md#following-the-sink), [Linux](linux.md#reading-a-sinks-own-edideld)). There is no documented method for this on macOS. CoreAudio and `IODisplayEDID` of IOKit do not document the Short Audio Descriptors of an HDMI audio device. `play` uses the live check of `enumerate_render_devices()`.

### TrueHD (MAT)

!!! warning "Written without a Mac, never run"
    **If this method does not work, the receiver plays the data as audio, which is loud noise. Set the receiver to its lowest volume before you try it.**

Core Audio has no format ID for TrueHD, and Apple documents no method to send it. Public reports say that macOS decodes TrueHD and sends PCM. The backend tries the one method that remains:

1. It looks for a physical format with **eight channels of packed, signed, little-endian 16-bit linear PCM**. The rate is 192 kHz, or 176.4 kHz for the 44.1 kHz family.
2. It sets the device to that format in hog mode, with mixing off.
3. It writes the MAT bursts as data, 16 bytes for each link frame.

`supports_mat_passthrough` is true when a device has that format. It means only that. These questions have no answer yet:

- Does a Mac offer this format on HDMI?
- Do the data words go through with no change?
- Does the link tell the receiver that the data is not audio?

The macOS CI legs compile this code and test the format selection (`libs/audio/tests/backend/macos/test_macos_support.cpp`). A hosted Mac has no HDMI output. `apps/hearth/engine/src/mat_status.hpp` keeps the status "not run" until a receiver shows TrueHD.

## Per-application capture: the Core Audio process tap

On macOS, `forge devices` shows no loopback entries, and the capture class refuses `DeviceKind::kLoopback`. The Audio HAL cannot capture the output of a device. [Windows](windows.md) and [PipeWire](linux.md#audio-backend-alsa-or-pipewire) can.

macOS 14.2 added a tap for each *process*, and `Capture::start_process_loopback(pid, mode, format)` uses it. The function calls `AudioHardwareCreateProcessTap` with a `CATapDescription`, and puts the tap in a private aggregate device. The `AudioDeviceIOProcID` of that device reads the samples.

`CATapDescription` is an Objective-C class. Thus `libs/audio/src/backend/macos/process_tap.mm` is the one Objective-C++ file of the library, with a C++ header, `process_tap.hpp`. Crucible has two more `.mm` files, for AppKit:

- `apps/crucible/engine/src/platform/macos/foreground.mm`
- `apps/crucible/ui/src/platform/macos/app_icon_provider.mm`.

The CMake files of the library and of Crucible each enable `OBJCXX`, with the same compiler as for C++. The toolchain file sets `CMAKE_OBJCXX_FLAGS_INIT`, so `.mm` files use the same libc++.

**The tap and Crucible.** The tap has `muteBehavior = CATapMutedWhenTapped`, so the application is silent while the tap is open. For this reason, [Crucible](../crucible/index.md) needs no silent device on macOS, and changes nothing in the sound settings.

An open tap makes an application silent, so the engine of Crucible is careful with it. The engine opens no tap while there is no output device, and closes all taps when the output device goes away (`Impl::sync_taps()` in `apps/crucible/engine/src/engine.cpp`).

**Differences from the Windows tap.** The API causes these differences:

- **One process, not a tree.** `kIncludeProcessTree` means "this process", and `kExcludeProcessTree` means "all except this process". The Windows tap includes the child processes. The PipeWire tap also uses one process.
- **Mono or stereo only.** Core Audio has no converter for a tap. `ProcessLoopbackFormat::channels` can be 1 or 2. The function refuses other values with `kFormatUnsupported`.
- **The rate of the device.** A tap has the sample rate of its output device. If that rate is not the rate that the caller asks for, the function refuses the tap.
- **No silence count.** `CaptureStats::frames_silence_filled` stays zero. The code expects the output device to supply the clock, also when the application is silent. No run confirms this. If it is incorrect, this backend must fill the silence by time, as the other two do.

**When the tap is available.** `process_loopback_available()` and `audio_backend().process_loopback` give the same answer, from `iclforge::coreaudio::system_audio_tap_refusal()`. There are two conditions:

1. **The OS version is 14.2 or later.** The constant is `kSystemAudioTapMinimumOs` in `libs/audio/src/backend/macos/coreaudio_names.hpp`. It agrees with the SDK (`API_AVAILABLE(macos(14.2))`). Some other documents say 14.4.
2. **The environment variable `ICLFORGE_MACOS_PROCESS_TAP` is set.** The program reads it once, at the first use. Without it, the function refuses the tap.

**Why the tap is off by default.** The code ran on the two CI legs on 2026-09-06:

| Leg | Result |
|---|---|
| Apple Silicon (macOS 26.6.2) | `AudioDeviceCreateIOProcID` on the aggregate device did not return in 300 seconds. It waited for an answer from `coreaudiod`. All other audio calls of the process then stopped also, so the application did not respond |
| Intel (macOS 15.7.9) | The same code did not stop |

The two legs have different OS versions and different processors, so the cause is not known. The run also gave these facts:

- `AudioHardwareCreateProcessTap` and `AudioHardwareCreateAggregateDevice` worked, and `kAudioTapPropertyFormat` gave a format. There was no consent prompt.
- The runner has a default output device, `Apple Virtual Sound Device` (two channels, 48 kHz). The tap uses it as its clock. It is a possible cause, but there is no proof.

No bundle in this tree declares `NSAudioCaptureUsageDescription`. That is a known gap.

**The claim.** The code compiles, and its version check works. On one hosted runner, all steps before `AudioDeviceCreateIOProcID` worked. There is no recorded sample from this code. The CI tests check the version condition, the agreement of the two reports, and the engine of Crucible when the tap is refused.

## Device notifications

`DeviceWatcher` (`iclforge/audio/device_watcher.hpp`) uses HAL property listeners on `kAudioObjectSystemObject`:

- `kAudioHardwarePropertyDevices` reports a change in the list of devices. Core Audio does not tell which device changed. The watcher keeps the old list of UIDs, and compares the lists to make `kAdded` and `kRemoved`.
- `kAudioHardwarePropertyDefaultOutputDevice` and `…DefaultInputDevice` report a new default device.

The watcher never sends `kStateChanged`. On Windows, a disabled device stays in the list. On macOS, it leaves the list, and the watcher reports `kRemoved`.

The callbacks arrive on a HAL thread that is not a real-time thread, so the watcher can read properties there. The watcher does **not** set `kAudioHardwarePropertyRunLoop`, and the comment in the file gives the reason. If callbacks do not arrive in a program with no run loop, change that property first.

Registration does not need a device, so `audio_backend().device_watch` is available on each Mac. A test in `libs/audio/tests/test_audio_backend.cpp` starts and stops the watcher two times, and refuses a second start. It passes on the two macOS legs. The device list of a runner does not change during a test, so no test receives a callback.

## Building

```bash
export ICL_VCPKG_STORE=$HOME/.cache/icl/vcpkg   # once; or VCPKG_ROOT=/path/to/vcpkg
cmake --preset config-macos-llvm-debug
cmake --build --preset build-macos-llvm-debug
ctest --preset test-macos-llvm-debug
```

On Intel, use `macos-llvm-x64` in the place of `macos-llvm`. For a Release build, remove `-debug` from the three preset names. The workflow presets `ci-macos-llvm` and `ci-macos-llvm-x64` do the three steps with one command.

Install LLVM first, with `brew install llvm`. A vcpkg checkout is also necessary. `ICL_VCPKG_STORE` makes one at the first configure, or `VCPKG_ROOT` gives the path of yours ([which vcpkg](../building.md#which-vcpkg-a-configure-uses)). It supplies these packages:

- Catch2 and {fmt}
- mbedTLS, cpp-httplib, libFLAC, Opus and mdns, through the `hearth` feature that the desktop presets select
- Boost and Tracy, only if you select the `adm` and `profiling` features.

`ICLFORGE_BUILD_GUI` is **OFF** by default, as on Linux.

## GUI on macOS

The GUI is off by default because many Macs have no Qt kit ([GUI on Linux](../building.md#gui-on-linux) has the same reason). `cmake/icl/FindQt6.cmake` looks in the Homebrew directories for Apple Silicon and Intel. Install Qt, and then set the option:

```bash
brew install qt
cmake --preset config-macos-llvm-debug -DICLFORGE_BUILD_GUI=ON
```

The `qt` formula of Homebrew installs all of Qt 6. Use it only for a build that stays on your computer. Its QML plugins are symbolic links into the Homebrew directory. When `cpack` copies them into the `.app`, the links do not work and the application cannot load its QML. For this reason, CI installs the official Qt kit (the "Install Qt (prebuilt)" step of `_ci-macos.yml`).

The application is a bundle, `build/config-macos-llvm/bin/forge-gui.app` (on Intel, `build/config-macos-llvm-x64/...`). The executable is in the bundle, at `forge-gui.app/Contents/MacOS/forge-gui`. `forge-gui --smoke` is the same check as on the other platforms ([Verified configuration](../building.md#verified-configuration)).

## Packaging

```bash
cpack --preset pack-macos-llvm       # or pack-macos-llvm-x64 on Intel
```

This makes a ZIP, and a `.dmg` if the packaging tool is available. The packages are for one architecture. The nightly run makes them as a test.

A release uses the `package-macos-universal` job, which publishes the universal packages ([Universal binaries](#universal-binaries), [What gets published](../releasing.md#what-gets-published)). All releases until now are beta releases. The install rules decide the content of a package, so a local `.dmg` contains `forge-gui` if `ICLFORGE_BUILD_GUI` is `ON`. See [Packaging](../building.md#packaging).

**Homebrew.** The tap `iainchesworthlabs/iclforge` is the `homebrew-iclforge` repository ([source](https://github.com/iainchesworthlabs/iclforge/tree/main/packaging/homebrew)). It has the formula `iclforge` for the CLI and the cask `iclforge` for the GUI. Run `brew tap iainchesworthlabs/iclforge`, and then `brew install iclforge` or `brew install --cask iclforge`. v0.11.0-beta.1 is the first release with these names. If the tap does not have them yet, use the formula `ac3forge` and the cask `ac3gui` ([Renamed](../renamed.md#what-a-release-carries)).

**v0.11.0-beta.1 does not start.** The files in its `.dmg` have no execute permission, and its Qt frameworks have no symbolic links. The two builds went through GitHub artifacts, which keep neither. The next release has the correction. To use `forge` now, build it from source.

The applications have no signature from Apple and no notarization, so Gatekeeper refuses them at the first start. To open one, use the context menu in Finder, or run `xattr -dr com.apple.quarantine` on it. An automatic test on a macOS runner removes the block with `xattr` and starts `forge-gui.app`. There is no recorded test in which a person opens it.

**File types.** `hearth.app` declares the types `.ac3` and `.ec3` in its own `Info.plist.in` (`apps/hearth/ui/`), with `LSHandlerRank Owner`. `forge-gui.app` does not declare them, because a type must have one owner. The `.dmg` does not contain Hearth, so it registers no handler. Nothing on macOS declares `.ac4`. There is no recorded test that opens an `.ac3` file from Finder.

## CI: what has and has not been verified

These checks pass on the hosted runners:

- the build and `ctest` ([Verified configuration](../building.md#verified-configuration) shows how the suite is different on each platform)
- the GUI tests, `forge_gui_qmltests`
- the [gold-reference correctness gate](../building.md#gold-reference-correctness-gate).

Two settings prevent a test that never completes on macOS. `QSG_RENDER_LOOP=basic` prevents a deadlock in the render loop of Qt Quick. The `Fusion` style prevents a problem with the native `ComboBox` (`apps/forge/gui/tests/qml.cmake`, `qml_test_main.cpp`).

**SNR and processor architecture.** The gold-reference gate gives about 61.8 dB on the Apple Silicon leg, and 67.76 to 67.82 dB on the Intel leg. The difference follows the processor architecture, not the OS or the C library. Each arm64 leg is about 6.0 dB below each x86 leg.

The encoder output is identical on the two architectures, so the difference is one bit of rounding in the decoder. The reason is not known ([Why arm64 and x86-64 disagree](../verification.md#why-arm64-and-x86-64-disagree)). The gate has a limit for each channel, from the lowest value of any leg ([One floor per channel](../verification.md#one-floor-per-channel-not-one-per-file)).

**Crucible on macOS.** The two legs build all of Crucible, with each `.mm` file and `bin/crucible.app/Contents/MacOS/crucible`, and run its Qt Quick tests. On 2026-09-06, eight of the eleven tests used the macOS platform code and not test doubles. Thus the session monitor, the foreground monitor, the default device, the virtual device and the output stage ran on the runner.

These tests found the process tap problem. On Apple Silicon, `crucible_qml_tests_firstrun`, `_room` and `_shell` stopped at the 300 s limit. They pass on the two legs now that the tap is off by default ([Per-application capture](#per-application-capture-the-core-audio-process-tap)). There is no recorded run of the application on either leg.

---

If you have a Mac, your results are useful to this project. CI shows only that `forge-gui` starts, loads its QML and encodes without a display. Build the project or start `forge-gui.app`, and then open an issue with your results.
