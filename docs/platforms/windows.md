# Windows

CI builds and tests ICL Forge on Windows with MSVC and clang-cl, for the CLI and the GUI. The merge queue runs MSVC, and the run after a merge to main runs the two of them ([CI for many agents](../ci-agentic.md)).

This page has the facts that are specific to Windows. For all presets, options and troubleshooting, see [Building from source](../building.md). The kernel driver of Crucible and its virtual machine have their own page, [`apps/crucible/windows/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/crucible/windows/README.md).

## Status

| | |
|---|---|
| What runs here | The library, `forge`, `forge-gui`, Hearth (`hearth`) and Crucible |
| Build | MSVC and clang-cl on x64, with the GUI. The GUI is on by default |
| Capture and monitor playback | Confirmed on hardware (a Realtek device), from live microphone capture to playback |
| Windows Spatial Sound (`forge spatial`) | Confirmed on hardware with Windows Sonic. There is no recorded listening test of the object positions. E-AC-3 objects only |
| IEC 61937 passthrough output | Confirmed on hardware. An Onkyo TX-RZ740 over HDMI identified AC-3 (Dolby Digital 5.1), E-AC-3 (Dolby Digital Plus 5.1) and signed Atmos (JOC objects, decoded to 5.0.4) |
| AC-4 | `forge` and `forge-gui` decode and encode it, and Hearth decodes it. A live session of `forge-gui` can encode AC-4 to 5.1. WASAPI has no IEC 61937 subformat for AC-4, so `PassthroughSink` refuses it, and `forge play` decodes it to PCM |
| TrueHD output (MAT) | Written and tested without a device. There is no recorded run with a receiver on Windows |
| Passthrough capture | **There is no recorded test** with an HDMI or S/PDIF capture card |
| Null sink of Crucible | A kernel driver with a **test signature only**. A computer with default settings refuses to load it. See [the driver page](windows-driver-acx.md) |
| ARM64 | One nightly CI leg, which builds and tests all the programs. Releases have the CLI since v0.10.0-beta.1. Releases since v1.0.0-rc.1 also have `forge-gui`, Hearth and Crucible. **There is no test on a computer with sound** ([ARM64](#arm64)) |

This table shows x64 and ARM64. The package status and the runtime evidence are separate. A package can exist when there is no hardware test of some of its functions.

--8<-- "docs-snippets/generated/platform-windows.md"

## Toolchains

CI uses **MSVC 14.51** (the Visual Studio 2026 Build Tools) and **clang-cl 23.1**. The development workstation has Windows 11 (build 26200).

Each Windows preset uses a toolchain file that finds `cl.exe` or `clang-cl.exe`, and `link.exe`. It uses `vswhere` and `vcvarsall.bat` for this. Thus you can configure from any shell, and a Developer Command Prompt is not necessary. See [The compiler is pinned, not PATH-found](../building.md#the-compiler-is-pinned-not-path-found).

clang-cl has the same ABI as MSVC, so it links the same vcpkg packages and the same Qt kit.

## Audio backend: WASAPI

Five parts of the library use **WASAPI** on Windows:

| Part | Function | Accepts | Does not accept |
|---|---|---|---|
| Capture (`iclforge::audio`) | Live input and loopback, through a lock-free ring | PCM from an input, from the loopback of an output device, or from one process tree | |
| `iclforge::containers::iec61937::PassthroughDetector` | Finds IEC 61937 bursts in that capture | AC-3, E-AC-3 and AC-4 bursts | |
| `iclforge::audio::MonitorSink` | Shared-mode PCM playback | Decoded AC-3, E-AC-3 (the bed of an Atmos stream) and AC-4 (objects rendered to speakers) | A bitstream |
| `iclforge::audio::PassthroughSink` | Exclusive-mode bitstream output | AC-3, E-AC-3 with its JOC objects, and TrueHD as MAT | AC-4 (`kUnsupportedFormat`) |
| `iclforge::audio::SpatialObjectSink` | Object output through `ISpatialAudioObjectRenderStream` | E-AC-3 object streams: dynamic objects, and a static LFE | AC-4 objects |

**AC-4 passthrough.** WASAPI selects a compressed format by its `KSDATAFORMAT_SUBTYPE_IEC61937_*` value. The Windows SDK (`ksmedia.h`, 10.0.26100) has no value for AC-4. Thus `forge monitor` and `forge play` decode AC-4 and use `MonitorSink`.

**Spatial output.** `forge spatial` sends each decoded Atmos object to its OAMD position. The LFE of the bed is a static object, because it is never a JOC output (TS 103 420 §6.3.2.2). With this output, the renderer of Dolby can use the objects without a signing key ([Object signing](../concepts/object-signing.md)). An AVR is not necessary, but the output device must have a spatial format. `forge spatial` refuses an AC-4 stream with "not a valid E-AC-3 stream" and exit code 2.

The hardware evidence is different for each part:

!!! note "MonitorSink is confirmed on hardware"
    `forge monitor` and the monitor output of `forge live` played AC-3 and E-AC-3 through a Realtek output in real time. One of the streams was the 5.1 bed of an Atmos stream. A live session from the microphone, through the encoder, to the monitor also worked.

!!! note "MonitorSink: a format refusal is told apart from a WASAPI failure, and any rate plays"
    `MonitorSink::start()` gives `MonitorError::kFormatRejected` when WASAPI answers `AUDCLNT_E_UNSUPPORTED_FORMAT` (`0x88890008`). All other failures give `kComFailure`.

    In shared mode, WASAPI accepts only the rate and the channel count of the device, unless the program asks for a conversion. `start()` sets `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM` and `AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY`, so WASAPI converts other formats. For example, a 44.1 kHz file plays on a device that runs at 48 kHz.

    The low-latency path (`IAudioClient3`) does no conversion. If it refuses the format, `start()` uses the usual path. The `"[monitor-live]"` tests play silence at 44.1, 48 and 96 kHz on the default output. The `"[hearth-device]"` tests do the same through the output of Hearth.

!!! note "Playback position, pause and flush are confirmed; a multichannel patch is not"
    `iclforge-audio-tests "[monitor-live]"` tested these functions on the default Realtek output. It is a hidden test, because it needs a sound card and makes a sound:

    - The position moves with the clock of the device.
    - A pause holds the position while the queue accepts frames.
    - A flush clears the two buffers, and the count starts again.

    `forge identify` played its tone on each speaker of that stereo output, and also with the pair exchanged.

    There is no recorded test of a **multichannel** patch, because the outputs of that computer are stereo. The test needs an 8-channel output, for example an AVR over HDMI with LPCM. Run `forge identify 0 7.1.4 3`, and compare each speaker with the printed line. Then exchange two channels in the patch, and make sure that only those two speakers change.

!!! note "SpatialObjectSink is confirmed against a real spatial endpoint"
    `forge spatial` played an Atmos stream (4 moving objects, 8 s) on the default Realtek output with Windows Sonic for Headphones. It sent 250 access units with no underruns.

    Without a spatial format on the device, the sink refuses with `kNoSpatialFormat`. This is confirmed on two devices.

    There is no recorded test of these two items:

    - A person who listens and compares the sound with the OAMD positions.
    - Bed channels other than the LFE as static objects. The encoder of this project makes streams with dynamic objects only, so a third-party stream with a bed and objects is necessary.

!!! note "Exclusive-mode passthrough bitstreaming is confirmed against a real receiver on Windows"
    An Onkyo TX-RZ740 was connected to the HDMI audio of an Nvidia GPU ("AV Receiver (NVIDIA High Definition Audio)"). `IsFormatSupported` accepted `KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_DIGITAL` and `..._DOLBY_DIGITAL_PLUS`. With `forge play`, the receiver identified these streams:

    - AC-3 as Dolby Digital 5.1
    - E-AC-3 as Dolby Digital Plus 5.1
    - signed Atmos (`forge atmos ... sign-objects`) as **Atmos/DD+, 48 kHz in, 5.0.4 out**, with audible movement of the object and 0 underruns.

    The Shield application gave the same result on this receiver ([Android](android.md)).

    The AC-3 bursts are byte-exact against the `spdif` muxer of FFmpeg. The E-AC-3 bursts have data type 0x15, 24,576 bytes and four times the carrier rate. They agree with FFmpeg and with the Microsoft document "Representing Formats for IEC 61937 Transmissions".

!!! note "An endpoint that goes away mid-stream"
    A stream becomes invalid when a person removes the cable, sets the receiver to off, or disables the device. WASAPI then answers `AUDCLNT_E_DEVICE_INVALIDATED`, or stops the event that the render thread waits for. In the two cases the sink stops:

    - `running()` becomes false.
    - `position()` gives nothing.
    - `submit()` refuses.

    When the device is available again, `start()` opens it. A call to `stop()` is not necessary. Three hidden tests in `iclforge-audio-tests` guide a person through this:

    | Test | Result |
    |---|---|
    | `"[passthrough-unplug]"` | **Confirmed** with the receiver above. The sink stopped when the cable was removed. A second `start()` played after the cable was back |
    | `"[monitor-unplug]"` | No recorded result with a receiver. The test opens the *default* output |
    | `"[spatial-unplug]"` | No recorded run on hardware |

    `SpatialObjectSink` finds the loss in one of two ways. `BeginUpdatingAudioObjects` fails, or a wait reaches its time limit and the sink then reads `GetMaxDynamicObjectCount` from `ISpatialAudioClient`. Microsoft says not to call `GetAvailableDynamicObjectCount` while a stream runs.

!!! note "No EDID/ELD backend on Windows"
    On ALSA and PipeWire, `forge play` can read which formats a sink accepts ([Following the sink](../forge/cli/commands.md#following-the-sink), [Linux](linux.md#reading-a-sinks-own-edideld)). WASAPI answers if a device accepts a format (`IsFormatSupported`), but does not give the Short Audio Descriptors of the sink. There is no documented public API for them. `play` uses `IsFormatSupported`.

    The WMI monitor classes (`WmiMonitorID`, `WmiMonitorDescriptor` in `root\wmi`) give EDID data, but only for displays that Windows uses as a desktop. On the test computer, they did not list the Onkyo TX-RZ740, although its HDMI audio device worked.

### TrueHD (MAT)

!!! warning "No recorded run on Windows"
    TrueHD over HDMI (MAT) is **written, and tested without a device**. There is no recorded run with a receiver on Windows. The same receiver accepted TrueHD from [Linux](linux.md#truehd-mat) and Android. `apps/hearth/engine/src/mat_status.hpp` lists the recorded runs.

A MAT burst has 3,840 frames of eight 16-bit channels, which is 61,440 bytes. The link rate is 192 kHz for content in the 48 kHz family, and 176.4 kHz for the 44.1 kHz family. This carrier decision is provisional ([libs/containers/ERRATA.md](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md), question 7).

In exclusive mode, the sink asks for `KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_MLP` (`{0000000c-0cea-0010-8000-00aa00389b71}`). A test compares this value with `ksmedia.h` of the 10.0.26100 SDK. The format has **eight channels** of 16 bits at the link rate, the 7.1 speaker mask, and the content rate in the encoded fields.

No driver has a recorded answer to the mask and the encoded fields. For this reason, the format code is in its own header (`libs/audio/src/backend/windows/iec61937_format.hpp`), and `test_windows_formats.cpp` tests each field. `enumerate_render_devices` calls `IsFormatSupported` for this format, and sets `supports_mat_passthrough` if the answer is yes.

### When a packet was captured, and a requested period

Some applications must know *when* the microphone captured each sample, for example to compare a recording with a playback position. `Capture` gives this information in a separate path:

- **`Capture::stamps()`** is a second lock-free ring, with one `CaptureStamp` for each packet. A stamp has the index of the first frame of the packet, and the capture time in nanoseconds on `std::chrono::steady_clock`. The time comes from the QPC position of `GetBuffer`. If the driver marks the time as incorrect, there is no stamp. For a loopback, the stamp is the time when the device will play the packet.
- **`CaptureTimeline`** (`capture_timeline.hpp`) converts a frame index to a time, and a time to a frame index. It fits a line through the last 64 stamps, which is more accurate than one stamp. It also gives the true rate of the device.
- **`Capture::start(device, kind, CaptureOptions)`** can ask for a packet period in frames. If the device supports shared-mode periods (`IAudioClient3`), the stream opens at the nearest one. If not, it opens at the default period. **`Capture::timing()`** gives the period and the buffer size.

The stamps do *not* include the delay between the sound and the stamp, which comes from the device and its driver. On the development workstation, a click reached the application through the microphone after about 130 ms, with a variation of less than 1 ms. The smallest shared-mode period of the two devices is 10 ms, so a shorter period was not available. An application that needs this delay must measure it.

### Per-process loopback and device notifications

Two more WASAPI functions are in the shared audio layer. [Crucible](../crucible/index.md) uses them:

- **`Capture::start_process_loopback(pid, mode, format)`** captures the sound of one process tree on any output device, in the format that the caller gives. It must have Windows 10 build 20348 or later (`process_loopback_available()` reports this). Two and eight channels of 48 kHz float are confirmed. When the process is silent, the function fills the gap with silence. It refuses a process id that does not exist (`kProcessNotFound`), because Windows accepts such an id and gives zeros.
- **`DeviceWatcher`** reports device changes through `IMMNotificationClient`, on a worker thread. It reports a new default device for the console role only, which is the role that all outputs in this tree use. It does not report changes of properties, such as the volume or the name.

!!! note "Both confirmed on the development workstation, 2026-09-03"
    The tests were on Windows 11 build 26200, first with WASAPI directly (`apps/crucible/spikes/README.md`, S1) and then with these library functions. Sixteen taps at the same time gave fully separate sound. In CI, `libs/audio/tests/test_audio_backend.cpp` starts and stops a watcher, and tests nothing more of these functions.

**Low latency.** `MonitorSink::start` has a `low_latency` option. It gets the smallest shared-mode period from `IAudioClient3::GetSharedModeEnginePeriod`, and opens the stream at that period. If this is not possible, it uses the default period. The other backends ignore the option.

On the Realtek device of the workstation, the option changes nothing. The default, fundamental, minimum and maximum periods are all 480 frames (10 ms), as `period_probe` shows (`apps/crucible/spikes/s5_latency/`). The "minimum 3 ms" period of `IAudioClient` is for exclusive mode.

### Passthrough capture

An HDMI or S/PDIF capture card can give IEC 61937 bursts in the place of PCM. The loopback of an output device can also do this, if an application sends a bitstream to it. WASAPI gives the bursts as PCM16 samples, and does not identify the codec. `Capture` converts them to float with a division by 32768, which loses no data.

`iclforge::containers::iec61937::PassthroughDetector` finds the bursts in those samples. It looks for a `Pa`/`Pb` preamble at a constant period. A sync word must be after the preamble: `0x0B77` for AC-3 and E-AC-3, or the AC-4 sync word. `carrier_from_capture` converts the samples back to PCM16, and is exact for all 65,536 values.

| Command | Result |
|---|---|
| `forge record` | Writes the elementary stream |
| `forge live` | Stops with an error |
| `forge unspdif` | Does the same work as `record`, on a file |

!!! warning "Passthrough capture has never been confirmed against a real capture device"
    No capture card, and no loopback of a player that sends a bitstream, was available for a test. These items are confirmed without hardware:

    - The burst code is byte-exact in the two directions against the wrapper of this project and the `spdif` muxer of FFmpeg. This is for AC-3 and E-AC-3, with the two 16-bit word orders.
    - The conversion from float to PCM16 is exact.
    - The detector finds no bitstream in music or silence.

    It is not known if the samples of a real device arrive with no change. A shared-mode device that converts the rate or mixes sounds destroys the bursts. The detector then finds nothing.

## Qt (the windows: GUI, Hearth, Crucible)

`forge-gui` must have a **prebuilt Qt kit, 6.5 or later**. `cmake/icl/FindQt6.cmake` finds it. Qt never comes from vcpkg. The windows of Hearth and Crucible need Qt 6.8 or later. With an older kit, the build gives a warning, and builds only their engines. CI uses the version in `.github/toolchain-versions.json`.

`ICLFORGE_BUILD_GUI` is **ON** by default on Windows. `FindQt6.cmake` looks in `C:/Qt`, `%USERPROFILE%/Qt` and `D:/Qt`. To select a kit:

```bash
cmake --preset config-windows-msvc-debug -DICLFORGE_QT_ROOT=D:/Qt/6.8.3/msvc2022_64
```

[Qt](../building.md#qt) has the full search order and the options.

## Building

```bash
cmake --preset config-windows-msvc-debug
cmake --build --preset build-windows-msvc-debug
ctest --preset test-windows-msvc-debug
```

For a Release build, remove `-debug`. Hearth builds by default (`ICLFORGE_BUILD_HEARTH` is on). To build Crucible, add `-DICLFORGE_BUILD_CRUCIBLE=ON`. To build with clang-cl, use `llvm` in the place of `msvc`:

```bash
cmake --preset config-windows-llvm-debug
cmake --build --preset build-windows-llvm-debug
ctest --preset test-windows-llvm-debug
```

A vcpkg checkout is necessary. `ICL_VCPKG_STORE` makes one at the first configure, or `VCPKG_ROOT` gives the path of yours ([which vcpkg](../building.md#which-vcpkg-a-configure-uses)). It supplies these packages:

- Catch2 and {fmt}
- mbedTLS, cpp-httplib, libFLAC, Opus and mdns, through the `hearth` feature that the desktop presets select
- Tracy, through the `profiling` feature, which the presets select.
- Boost, only if you select the `adm` feature.

[Presets](../building.md#presets) has the full table. The workflow presets `ci-windows-msvc` and `ci-windows-llvm` do the three steps with one command.

## Packaging

```bash
cpack --preset pack-windows-msvc
```

This makes the ZIP archives. For clang-cl, use `pack-windows-llvm`. For ARM64, use `pack-windows-msvc-arm64`.

Each application has its own installer. To make one, NSIS (`makensis`) must be on `PATH`:

```bash
cpack --preset pack-windows-msvc -G NSIS -D ICLFORGE_INSTALLER=forge
```

The other values are `hearth` and `crucible`. `cmake/WindowsInstaller.cmake` has the settings of the three installers.

CI packages `windows-msvc` and `windows-msvc-arm64` in each run that builds them, as a test of the packaging. These legs install NSIS, and fail if one of the three installers is missing. A release packages all `release_package` legs: Windows x64 and ARM64, Linux x64 and arm64, and macOS. See [Packaging](../building.md#packaging) and [the winget manifest](../releasing.md#winget-manifest).

**The Visual C++ runtime.** Each package has the DLLs of the runtime beside its programs, so the computer does not need the Visual C++ Redistributable. `cmake/WindowsRuntime.cmake` copies them from Visual Studio. `tools/ci/check_windows_runtime.py packages/*.zip` finds a package without them.

**The installers.** For ARM64, the names have `windows-arm64`.

| Installer | Programs | Start Menu |
|---|---|---|
| `iclforge-<version>-windows-x86_64.exe` | `forge`, `forge-gui` | Forge, and "Forge command prompt" with the `bin` folder on `PATH` |
| `iclforge-hearth-<version>-windows-x86_64.exe` | `hearth`, `hearth-player` | Hearth |
| `iclforge-crucible-<version>-windows-x86_64.exe` | `crucible`, `crucible-run` | Crucible |

You can install one, two or all three. Each has its own folder in `Program Files` and its own entry in **Installed apps** ("ICL Forge", "ICL Hearth", "ICL Crucible"). A newer installer of the same application first removes the older version. The installer of Crucible does not contain the driver, because the driver has a test signature only ([Crucible](../crucible/install.md#the-silent-device)).

**Releases up to 1.0.0-rc.1** had one installer, with Forge and Hearth. The new installers do not remove it. Uninstall it in **Installed apps** before you install a later release.

**The ZIP archives** are one for each component: the runtime, `iclforge-dev-*` (the library), `iclforge-hearth-*`, `iclforge-hearth-player-*` and `iclforge-crucible-*`. Each release from v0.13.0-beta.1 has all five for x64. Releases since v1.0.0-rc.1 have all five for ARM64.

**File types.** The installer of Hearth registers `.ac3` and `.ec3`, and opens them with `hearth.exe`. The installer of Forge only adds `forge-gui.exe` to the **Open with** list. The uninstallers remove their keys. Nothing registers `.ac4`.

The installers and their programs have no signature, because the project has no certificate. Thus SmartScreen can give a warning. `tools/ci/try_windows_installers.ps1` installs, upgrades and removes the three installers on a CI computer. The test of a file that opens from Explorer is manual.

## Windows Firewall

`hearth` and `hearth-testsink` each open a socket that Windows Firewall must permit. `hearth` looks for `_sendspin._tcp` players with mDNS. `hearth-testsink` has a Sendspin listener and an mDNS announcement.

`iclforge::sendspin::firewall::ensure_inbound_rule()` (`libs/sendspin/include/iclforge/sendspin/firewall.hpp`) adds the rule if there is no rule for that program and port. It uses the `INetFwPolicy2` COM object, as the Settings application does. A program must have administrator rights to add a rule:

- **If the program has the rights**, the function adds the rule.
- **If not, in a desktop session**, the function starts the same program again, with a UAC prompt (`--ac3-sendspin-firewall-helper`). That second process adds the rule and stops. The first process continues without administrator rights.
- **In a session without a desktop**, for example a service or a CI runner, the function does nothing. The prompt of Windows applies.

Each rule is only for the private and domain network profiles, and only for `LocalSubnet`. Thus it opens the program to the local network, and never to the internet.

A program that uses only the loopback address needs no rule, and does not call the function. This is the case for `hearth-testserver` and for the test programs of Sendspin and Hearth. On Linux and macOS, the two functions do nothing.

## ARM64

The `windows-msvc-arm64` leg runs on the `windows-11-vs2026-arm` runner of GitHub, which is an ARM64 computer. It uses the same files as the x64 legs, but a different vcpkg triplet and MSVC directory. The leg is mandatory: its failure makes the run fail. It runs each night and in a release (`.github/ci/legs.jsonc`).

**Toolchain.** The triplet is `cmake/vcpkg/triplets/arm64-windows-msvc.cmake`. The toolchain file looks for the compiler in this order:

1. `bin/Hostarm64/arm64`, the native ARM64 tools.
2. `bin/Hostx64/arm64`, the x64 tools that make ARM64 programs. Windows runs them with its x64 emulation.

`vcvarsall.bat` has the same two options (`arm64`, then `amd64_arm64`). The compiler and the libraries must agree, or the link fails.

The run of 2026-12-31 used the native tools, MSVC 14.52.37025. It passed all 5,970 tests of the libraries and programs, and all 84 tests of the windows. The tests of the AVX2 code are skipped, because that code is for x64. In `.github/actions/build-leg/action.yml`, the version check prints the version for this leg and does not compare it with the pinned version.

**The windows.** The leg builds `forge-gui`, Hearth and Crucible with the native ARM64 kit of Qt (`win64_msvc2022_arm64`, from the `windows_arm64` directory of the Qt archive). It runs the same tests as the x64 legs. To install the kit on an ARM64 computer:

```bash
aqt install-qt windows_arm64 desktop 6.12.0 win64_msvc2022_arm64 -m qtquick3d qtshadertools qttasktree
```

The version of `aqtinstall` is important. `.github/toolchain-versions.json` has the one that CI uses. Do not use the `win64_msvc2022_arm64_cross_compiled` kit on an ARM64 computer. Its tools are for x64.

**Packages.** This leg makes the same packages as the x64 leg, with `windows-arm64` in the names. `tools/ci/check_windows_runtime.py` makes sure that all the files of a package are for ARM64. `tools/ci/start_windows_packages.ps1` then starts each program from the packages, without the Qt of the build. Each window makes a picture of itself.

**What is not tested.** All of these results come from the runner, which has no sound device that we can listen to. **There is no test by a person on an ARM64 computer.** Thus we have no result for playback, capture, an HDMI output or the capture of an application on ARM64.

**The silent device of Crucible.** `windows-driver` also builds the driver for ARM64. There is no test that loads that driver. Windows does not emulate drivers, so the x64 driver cannot operate on ARM64.

**Gold-reference gate.** The `ffmpeg` package of Chocolatey is x64 only. This leg installs a static `win-arm64` build from [BtbN/FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds/releases). The version is pinned in the "Install ffmpeg (Windows ARM64)" step of `_ci-windows.yml`.

**No signature.** The programs of this leg have no signature, as on x64. SmartScreen gives a warning at installation.

## CI

| Run | Windows legs |
|---|---|
| Merge queue | `windows-msvc` |
| After a merge to main | `windows-msvc`, `windows-llvm` |
| Nightly | `windows-msvc-arm64` also |

All the legs test the CLI and the windows. [The stages](../ci-agentic.md#the-stages) and [Verified configuration](../building.md#verified-configuration) show the full matrix.

The `windows-driver` job builds the null-sink driver of Crucible for x64 and ARM64, with a test signature. It runs on `windows-latest` each time the Windows legs run. To run only this job, start `ci.yml` with `-f legs=windows-driver`. See [the driver page](windows-driver-acx.md).
