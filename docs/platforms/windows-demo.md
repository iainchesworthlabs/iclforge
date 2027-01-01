# Windows (Desktop Atmos Demo)

!!! info "This page is a record"
    This page is the design and work record of the Windows demo, from 2026-09-03 and 2026-09-04. The demo became [Crucible](../crucible/index.md), which runs on Windows and Linux. For the application of today, read the Crucible guide. For the change from demo to product, read [the promotion plan](../crucible/design/promotion.md).

    The source comments refer to the design sections of this page, because the engine of Crucible still uses that design.

!!! info "Names"
    The demo had other names. [Renamed](../renamed.md) has the full list. This table has the names of the demo:

    | Name in the demo | Name now |
    |---|---|
    | `ac3desk` (the window) | `crucible` |
    | `ac3windemo` (the console runner) | `crucible-run` |
    | `apps/crucible/windows/{engine,runner,ui,translations,spikes}` | the same directories in `apps/crucible/` |
    | `tests/windemo/` | `apps/crucible/engine/tests/` |
    | `AC3FORGE_BUILD_WINDEMO` | `ICLFORGE_BUILD_CRUCIBLE` |
    | `ac3forge-desktop-atmos-<version>-win64.zip` | `iclforge-crucible-<version>-windows-x86_64.zip` |
    | `tools/ci/check_windemo_package.py` | `tools/ci/check_crucible_package.py` |
    | `Ac3ForgeNullSink`, "Speakers (Desktop Atmos)" (the driver) | `IclForgeNullSink`, "Speakers (Crucible Silent Output)" ([the rename](windows-driver-acx.md#the-rename-2026-10-01)) |

!!! note "Status: built, one item open"
    All phases are complete, with one exception. The driver has a **test signature only**, so a Windows computer with default settings refuses it. This item closes when the project has an EV certificate and an attestation signature ([The driver, and its licence](#the-driver-and-its-licence)).

The demo becomes the output device of the PC, as FxSound does. It takes the sound of each application, and you drag each application to a position in the room. The output is a live E-AC-3 JOC (Atmos) stream over HDMI, where each application is an object. A full-screen application goes to the bed.

The purpose was to use parts of the library that the Shield demo does not use:

- capture for each application
- a number of objects that changes
- a headphone output
- a change of output while the stream runs
- the exclusive-mode bitstream output of Windows.

## How it works

1. Install the application, and the virtual output device if you want it.
2. Set the virtual device as the default output of Windows. The application can do this for you. All applications now play to a device that you do not hear.
3. The room view shows an icon for each application that plays sound. The list comes from the same data as the Volume Mixer.
4. Drag an icon to a position in the room. The application becomes an object at that position. Drag it back to the tray, and it goes back to the bed.
5. Applications with no position, and the full-screen application, go to the 5.1 bed.
6. The output agrees with the hardware ([Output modes](#output-modes-and-hot-switching)). A change of the hardware changes the output mode without a restart.
7. Minimise the window, and the application continues in the tray.

## What's reused, what's new

Most of the parts were in the library before the demo:

| Part | Where |
|---|---|
| The E-AC-3 JOC encoder, with a 5.1 bed and a maximum of 15 objects | `AtmosEncoder` |
| The position data for each frame | `SceneCursor`, `libs/objects/include/iclforge/objects/scene.hpp` |
| The 5.1 panner for an AC-3 receiver | `BedRenderer` |
| The IEC 61937 burst format | `libs/containers/include/iclforge/containers/iec61937/iec61937.hpp` |
| The bitstream output, the PCM output and the Windows Spatial Sound output | `PassthroughSink`, `MonitorSink`, `SpatialObjectSink` in `libs/audio` |
| The decoder with its §7.8 downmix | `OutputStage`, `libs/ac3/include/iclforge/ac3/decoder/output.hpp` |

The demo added these parts:

| Part | Where |
|---|---|
| Capture of one process | `Capture::start_process_loopback`, in the library |
| Messages when an output device appears or goes away | `DeviceWatcher`, in the library |
| The list of applications that play sound | the engine of the application |
| The silent output device | `apps/crucible/windows/driver/` |
| The selection and the change of the output mode | the engine |
| The low-latency mode | the engine, with options that the library had |
| The window and the tray | Qt Quick |

The codec library did not change.

## Routing: separation and silencing

There are two different problems, with two different solutions.

**Separation.** Windows build 20348 and later can capture the sound of one process tree (`AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK`). The engine opens one capture for each application. `IAudioSessionManager2` gives the process id, the name and the icon of each application. The unit is an application, not a browser tab.

**Silencing.** An application that the engine captures also continues to play on its own output. These methods cannot make it silent:

- **Mute in the mixer.** The capture is after the volume control, so it becomes silent also.
- **Exclusive mode on the same output.** Windows refuses it (`AUDCLNT_E_DEVICE_IN_USE`), and also stops the streams of the applications.

The solution is a **virtual output device that discards the sound**. Applications play to that device, and the engine captures each one. The device offers **7.1 at 48 kHz**, so a game that makes surround sound sends all its channels.

### The driver-free mode

The application must work without the driver, because the driver is the most difficult part to install. In this mode:

- You select an output that you cannot hear, or you accept that you hear the direct sound also.
- The capture, the positions and all output modes work.
- The window tells you why you can hear the direct sound, and what to do.

### Rerouting: explicit, like FxSound

The application changes the default output of Windows after a confirmation, and puts the old default back when it stops. Windows has no documented API for this. The application uses `IPolicyConfig::SetDefaultEndpoint`, as FxSound, SoundSwitch and EarTrumpet do. If the call fails, the application opens the Sound settings, and `DeviceWatcher` finds the change.

The application does **not** change the output of one application, because the interface for that (`IAudioPolicyConfigFactory`) is not documented and not much used.

## Objects and the bed

The encoder has a constant number of objects, so the engine uses **15 slots** from the start. A slot with no application gets silence.

**The bed uses five of the slots.** The encoder makes its 5.1 bed from the objects. Thus the bed is five objects at the L, R, C, Ls and Rs positions, with `snap` set, and `lfe_send` for the LFE. **10 slots remain for applications with a position.**

**One object for each application** is the default. The engine folds the channels of an application to mono. With **split**, a stereo application uses two slots, one for each side. If there are not sufficient slots, the engine refuses the split and the window tells you.

These applications go to the bed:

- each application that has no position
- the full-screen application in the foreground, also if it has a position.

The engine mixes the bed as follows:

| Input | Result |
|---|---|
| Stereo | The L and R slots |
| 5.1 | Each channel to its slot, and the LFE to the LFE input of the encoder |
| 7.1 | The same as 5.1, with the side and rear pairs folded into Ls and Rs |
| LFE of an application with a position | Discarded |

**Positions.** `x` is 0 at the left wall and 1 at the right wall. `y` is 0 at the front and 1 at the back. `z` is -1 at the floor and +1 at the ceiling. The engine moves an object through some frames, because a sudden change makes a click.

## Output modes and hot switching

| Mode | When | The positions | Output |
|---|---|---|---|
| **Atmos** (E-AC-3 JOC) | The device accepts E-AC-3 in exclusive mode, and there is a signing key | Objects | `PassthroughSink`, E-AC-3 |
| **DD+ 5.1** (E-AC-3 without objects) | The same, but no signing key | In the bed | `PassthroughSink`, E-AC-3 |
| **DD 5.1** (AC-3) | The device accepts AC-3, but not E-AC-3 | In the bed | `PassthroughSink`, AC-3 |
| **PCM surround** | The device has 6 or 8 shared-mode channels, and no bitstream format | Encoded, decoded and rendered | `MonitorSink`, 5.1 or 7.1 |
| **Headphones** | The device has a spatial format, for example Windows Sonic | Encoded and decoded. Windows renders the objects | `SpatialObjectSink` |
| **Stereo** | No other mode is possible | Encoded, decoded and folded to Lo/Ro | `MonitorSink`, 2 channels |

No mode sends AC-4. `PassthroughSink` refuses AC-4 on Windows ([Windows](windows.md#audio-backend-wasapi)).

**Detection.** The engine asks each device which formats it accepts (`enumerate_render_devices()`, `probe_spatial_capability()`). Windows does not give the EDID audio data to applications.

**A change of the hardware.** When a device appears or goes away, or the default changes, the engine asks again. If a better mode is available, it stops the old output and starts the new one. The encoder continues. You can pin a mode to prevent this.

**The probe is safe, but the open is not.** The engine can ask for an exclusive format at any time. But it must not open a device in exclusive mode while other applications play to that device, because their streams then stop. Thus the engine opens HDMI only after the default output moves to the silent device.

**The headphone and PCM modes decode the encoded stream.** Thus all modes use the codec. A bypass option on the Output page lets you compare.

### Low-latency mode

This mode changes these items:

| Item | Normal | Low latency |
|---|---|---|
| E-AC-3 frame (`AtmosConfig::numblkscod`) | 6 blocks, 32 ms | 1 block, 5.3 ms |
| Capture buffer | 20 ms | 10 ms, or the minimum of Windows |
| Output queue at the start | two frames | one frame |
| Bitrate | 448 kb/s | 1,536 kb/s. The metadata of 15 objects does not fit a 1-block frame at 640 kb/s |

**End to end, measured (2026-09-03, spike S5).** `apps/crucible/spikes/s5_latency` plays tone bursts into the silent device, and records the output of the engine. The output was stereo on the Realtek device, with 77 bursts for each row:

| Configuration | Measured | Without the measurement delay | Output queue |
|---|---|---|---|
| Normal, with the codec | 127 ms | about 108 ms | 32 ms |
| Normal, with bypass | 128 ms | about 109 ms | 36 ms |
| Low latency, with the codec | 110 ms | about 91 ms | 12 ms |
| Low latency, with bypass | 110 ms | about 91 ms | 22 ms |

Two equal runs can be about 15 ms different.

These are the parts of the latency:

| Part | Size | Can it be smaller? |
|---|---|---|
| Capture of the application by Windows | about 15 ms | No |
| The frame | 32 ms or 5.3 ms | It is at its minimum in the low-latency mode |
| The encoder | 1 to 2 ms | It has no effect on the total |
| The output queue | two frames | No. A limit of one frame dropped audio two times each second |
| The shared-mode period of the Realtek device | 10 ms, with a 22 ms buffer | Only with exclusive-mode PCM output, which the library does not have |

The bitstream output has no shared-mode buffer and no PCM queue. The decode time of the receiver is not measured.

The measurement caused two changes in the engine. It clears the captures when an output starts or changes. It also limits the output queue, and drops audio if the queue is too long.

## Object signing

The rule is the same as for the Shield demo ([Object signing](../concepts/object-signing.md)). A decoder that checks the signature can refuse an unsigned object container. Thus, **with no key, the engine sets `emit_object_metadata = false` and sends 5.1**.

- The key comes from a path in the settings, or from the environment variables that `forge` reads. It never comes from a file next to the program or from an installer.
- The settings keep the path of the key file, not the key. The key never goes to a log.
- A change of the key starts the encoder again.

## UI

The window is Qt Quick, and uses the theme and the room components of `forge-gui`.

- **Room.** A plan view and an elevation view. Each application is an icon with a level ring. The bed is a tray at the bottom.
- **Output.** The mode, the device and the reason for the selection, with a pin and the bypass option. The control for the default output is here also.
- **Settings.** Latency, codec, signing key, silent device, appearance and behaviour. The [settings page](../crucible/settings.md) of Crucible describes the current options.
- **Tray.** A menu with the mode, the pin and a quit command. The engine continues when you close the window. When you quit, the old default output comes back.

The 3D room came later ([Phase 5](#phase-5-fast-follows)).

## Structure

This was the structure of the demo, with its old names:

```
apps/crucible/windows/
  CMakeLists.txt                  in-tree, behind option(AC3FORGE_BUILD_WINDEMO) and if(WIN32)
  engine/                         headless, namespace ac3::windemo, no Qt
    slots.{hpp,cpp}               the plan: 10 positioned + 5 bed slots, full-screen rule   [landed]
    bed_mixer.{hpp,cpp}           stereo/5.1/7.1 taps -> mono object or the 5 bed slots      [landed]
    placement.{hpp,cpp}           UI targets -> per-frame ObjectPlacement, smoothed          [landed]
    output_policy.{hpp,cpp}       probe facts + pin -> mode, endpoint, reason (the S1 rule)  [landed]
    audio_devices.hpp             the AudioDevices seam: endpoints, sinks and taps as interfaces [landed]
    tap_pool.{hpp,cpp}            one Capture::start_process_loopback per application  [landed]
    output_stage.{hpp,cpp}        probe, policy, sink ownership, the five routes        [landed]
    signing_hook.{hpp,cpp}        runtime key resolution, the Shield rule               [landed]
    engine.{hpp,cpp}              the frame loop and the UI's command/status surface    [landed]
    platform/windows/             the half that talks to Windows, this directory only
      session_monitor             IAudioSessionManager2 -> applications by process tree [landed]
      default_device              read/move/restore the default output (IPolicyConfig) [landed]
      foreground                  SHQueryUserNotificationState + foreground window      [landed]
      wasapi_devices.cpp          the production AudioDevices over the library's WASAPI classes [landed]
      driver_tools.{hpp,cpp}      code-integrity state, the driver folder, elevated install/remove [landed]
  runner/main.cpp                 ac3windemo, the console runner (Phase 2's exit)       [landed]
  ui/                             ac3desk: main.cpp, desk_controller, qml/ (module Ac3ForgeDesk) [landed]
    qml/shared/                   generated at configure time from apps/gui/qml, git-ignored
    tests/                        ac3desk_qmltests: five Qt Quick Test suites, ctest label desk [landed]
  translations/                   ac3desk_{fr,de,es,ar,he,yi}.ts, the GUI's language set    [landed]
  spikes/                         Phase 0 programs, kept as documented experiments
  driver/                         the null-sink driver, separately licensed (see below)
  driver-vm/                      the throwaway VMware guest: create, test and verify scripts
tests/windemo/                    Catch2, on every CI leg, ungated: the four pure modules, and the
                                  tap pool and output stage over the fakes (fake_devices.hpp,
                                  wasapi_devices_stub.cpp)
```

The parts without Windows code compile into the tests on each platform. The Windows part is in `platform/windows/`.

The library got two additions in `libs/audio` on 2026-09-03: `Capture::start_process_loopback` and `DeviceWatcher`. `audio_backend()` reports them as `process_loopback` and `device_watch`. The list of applications, the change of the default output and the full-screen check are in the application, because they are rules of the application.

### The driver, and its licence

`apps/crucible/windows/driver/` comes from a Microsoft sample, with one output device that discards its input. The sample has the Microsoft Public License (MS-PL), which is not compatible with the GPL. The driver is a separate work: it shares no code with the application, and the application uses it only through public Windows APIs. The directory has its own `LICENSE` and `README`. The driver of FxSound has the AGPL licence, and was not used.

The signature has two stages:

1. A test signature, for a computer with test signing on and memory integrity off.
2. An EV certificate and an attestation signature, for all other computers. **This stage is not done**, so the packages do not contain the driver.

## Phases

### Phase 0: spikes

The spikes are small programs in `apps/crucible/spikes/`. Each one answers one question. [Their README](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/crucible/spikes/README.md) has the full results.

| Spike | Question | Result |
|---|---|---|
| **S1 taps** | Can we capture many processes at the same time? | Yes. 16 captures were fully separate, at 48 kHz float. A muted application gives silence. Exclusive mode on the device of the applications is refused and stops them |
| **S2 bitstream** | Does a receiver lock to the E-AC-3 and AC-3 output? | Yes, with `forge` ([Windows](windows.md#audio-backend-wasapi)). There is no recorded run of the application with a receiver on Windows |
| **S3 headphones** | Can you hear height and rear movement with Windows Sonic? | There is no recorded listening test |
| **S4 throughput** | Can 15 objects and 16 captures run in real time? | Yes. For 99 % of the frames, the time was less than 1.8 ms of 32 ms. In the low-latency mode, it was less than 0.7 ms of 5.3 ms |
| **S5 latency** | What is the total latency? | See [Low-latency mode](#low-latency-mode) |

### Phase 1: library additions

Done on 2026-09-03. `s1_library_tap` captured the tone of one process through the library, at the correct level and frequency. The library refused a process id that does not exist.

### Phase 2: engine

Done on 2026-09-03. The engine has these rules:

- It groups the sessions into applications by process tree, and leaves out its own process.
- It uses the device where the applications play only if no other device can carry sound.
- It takes its speed from the captures.
- If an eleventh application gets a position, it waits for a free slot.

The console runner tested the engine on the workstation. A tone player was found, captured, moved to a slot and moved back, with no underruns. A change of mode has no fade: the old output stops, and the new one starts.

`crucible-run` reads commands from stdin. [Its source](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/crucible/runner/src/main.cpp) has the options and the commands, for example `list`, `status`, `pos <app> x y z`, `bed <app>`, `pin <mode>|off` and `quit`.

### Phase 3: UI

Done on 2026-09-03. The window has options for screenshots: `--shot <png>`, `--page room|output|settings|room3d` and `--place Name=x,y,z[,split]`. CMake rewrites the shared QML files at configure time, so a change of `apps/shared/theme/assets/qml/Theme.qml` goes to the two applications. The window has the same six languages as `forge-gui`, by machine translation.

### Phase 4: driver

Done on 2026-09-03 with a PortCls driver. [An ACX driver](windows-driver-acx.md) replaced it on 2026-09-04, with the same names, format and behaviour.

**The test guest.** The driver loads only with test signing on and memory integrity off. Thus the tests use a VMware guest with Windows 11, which `apps/crucible/windows/driver-vm/` makes from a Microsoft ISO. If the driver has a defect, only the guest stops. These facts can help you with the scripts:

- The VMX file must have the PCIe root ports (`pciBridge4` to `7`).
- The scripts change the ISO, so that it does not wait for "Press any key to boot from CD or DVD".
- `guest_console.py` takes screenshots and sends keys through VNC, before the VMware Tools are installed.

**Driver quality, the WDK standard.** There are two sets of tests, each with a script:

| Set | Script | Contents |
|---|---|---|
| Static | `apps/crucible/windows/driver/Analyze-Driver.ps1` | Code Analysis with the driver rules, CodeQL (`mustfix` and `recommended`), and the Driver Verification Log |
| Dynamic | `apps/crucible/windows/driver-vm/Verify-Driver.ps1` | Driver Verifier and the KMDF verifier in the guest, during the installation, playback, restarts and removal. `-Kasan` uses a KASAN build and kernel |

The PortCls driver passed the two sets. Code Analysis first found 157 defects in the sample code, and all were corrected.

**A lesson.** One correction removed a step of the sample that looked unnecessary. The device then did not start (`CM_PROB_FAILED_START`, `0xC000000D`). Install the driver in the guest after each change, also after a change that a static tool asks for.

**KASAN, and the proof that it is live.** A build with a deliberate read error stopped the guest with `0x1F2`, `KASAN_ILLEGAL_ACCESS`. Thus the checks operate.

**Coverage.** There is no public tool that measures code coverage in the kernel. The dynamic tests use the start, the stop, the removal, the streams and the format selection of the driver. The unit tests of the ACX driver include its position clock.

### Phase 5: fast follows

All five items were done on 2026-09-03.

**Test remediation first.**

1. *Qt Quick tests* of the window use the true controller and a separate settings store.
2. *Coverage on Windows* uses clang-cl and `llvm-cov` (`config-windows-llvm-coverage`, `tools/checks/coverage_crucible.ps1`).
3. *Interfaces in the engine* (`AudioDevices`) let the tests replace the audio devices with test doubles. The capture and output code now has tests on each platform.

The first measurement gave **72 % of the lines and 60 % of the branches** (2,227 lines, 1,004 branches). The files with low figures need a special condition: a signing key, a full-screen game, a receiver or the elevation prompt.

**End-to-end latency, measured.** See [Low-latency mode](#low-latency-mode).

**Split per application.** A split application uses two consecutive slots. The engine puts the two objects on the two sides of the position, at 0.15 of the room width. For 5.1 and 7.1, each side gets its front channel, its surround channels at -3 dB and the centre at -3 dB. An application that cannot get two slots waits in the bed.

![A split application: Music holds slots 2 and 3 as a pair at the placed position](screenshots/windows-demo-room-split.png)

**The 3D room.** `Room3DView.qml` shows the room, the listener, the bed speakers and each application as a sphere. Drag to turn the view, and use the wheel to zoom. If the Qt kit has no Qt Quick 3D, the control for this view is not shown.

![The 3D room: Music as a pair front-left, Game elevated at the rear right](screenshots/windows-demo-room-3d.png)

**Per-application size.** A slider sets the size of an object from 0 (a point) to 1 (the full room), in the OAMD data (TS 103 420 §5.6.1.2). Only the receiver uses it. The 5.1 bed of the encoder treats each object as a point.

### The application review, 2026-09-03

Iain used the window for the first time, and his comments caused these changes:

| Subject | Change |
|---|---|
| The list of applications | It shows the true icons and names. It shows each application with a visible window, also when it plays no sound. Background processes are hidden, and a setting shows them |
| A silent application | It keeps its position while its process runs |
| The size of the window | The pages adapt to the width. The minimum is 960 by 620 |
| The Settings page | The items are in the sequence that a new user needs. The driver tools are under Advanced |
| No signing key | The Room page says that objects are off. The elevation view is dimmed, with "height: objects only" |
| A split application | You can move each of the two objects |
| The signal path | The window shows three numbered steps: where applications play, the application, and where you hear it. Each step has a warning and an action if it is not correct |
| The output device | You can select the device with "Hear it here". The engine uses the best mode of that device |
| The frame time | The status line shows the time of the encoder (1 to 2 ms) and the time between frames |
| The About box | It has the correct repository link, the licences and the version of the build |

These changes corrected the speed problems:

- **A drag lost its press.** The window made the full list again at each poll, eight times each second. Now each application is one object that changes in place.
- **The worst frame was 290 ms.** The list of sessions took 48 ms on the frame thread. It now has its own thread, and the worst frame is 74 ms. [Tracy](https://github.com/wolfpld/tracy) found this.
- **The window moved behind the pointer.** It now uses the basic render loop of Qt Quick.

In the 3D room, the names of the speakers always turn to the camera, and a press selects the nearest application. On the first display, the markers go directly to their positions.

**The full test in the guest.** On 2026-09-03, `Test-Driver.ps1` installed the driver, and `Deploy-Desk.ps1` started the window. With the usual device as the default, the first step showed a warning. After the change to the silent device, the warning went away.

### Phase 6: docs, CI, release

- **CI builds, tests and packages the application** on the Windows legs. A leg fails if the window or Qt Quick 3D is missing. `tools/ci/check_crucible_package.py` checks that the archive has the programs, the driver scripts, the Qt files and the QML modules.
- **CI builds the driver** in the `windows-driver` job, with the WDK from NuGet. The job makes a test signature, and fails if Code Analysis finds a defect. CodeQL and the tests in the guest are manual.
- **The driver is not in a release**, and the installer of Crucible does not contain it, because the driver has a test signature only.

**What remains** is the EV certificate and the attestation. After that, the installer can install and remove the driver, and the Settings page does not need its install buttons.

## What it looks like

These pictures are from the test guest on 2026-09-04, with the driver and a signing key. They show the names of that date. The French picture is from the workstation.

![The room: a placed application with height, two idle applications in the bed, the real Desktop Atmos endpoint as the default and a signing key loaded](screenshots/windows-demo-room.png)

![The 3D room, same session: the placed application as an elevated sphere between the right and right-surround bed speakers](screenshots/windows-demo-room-3d-driver.png)

![The Output page: the mode table, the endpoint probe and the codec path, with the signing key loaded and the codec running E-AC-3 JOC](screenshots/windows-demo-output.png)

![The Settings page: the virtual output device confirmed installed and in use, the signing key loaded, latency, codec, appearance, behaviour](screenshots/windows-demo-settings.png)

![The room in French, one of the six mechanically translated languages](screenshots/windows-demo-room-fr.png)

## What has and has not been verified

The spikes and the phase records above show what was checked on the workstation and in the guest. For the demo on Windows, there is no recorded test of these items:

- a person who listens to the spatial output
- the application with a receiver. `forge` confirmed the same `PassthroughSink`, and `forge spatial` used the same `SpatialObjectSink` ([Windows](windows.md#audio-backend-wasapi))
- a change of the output when a device appears.

## Open questions this plan does not settle

- How does the engine know that all sessions left HDMI, before it opens HDMI in exclusive mode? The list of sessions for each device can show this, but its speed after a change is not known.
- Which full-screen check is better: `SHQueryUserNotificationState` or the size of the window? The demo uses the first.

## Deliberately not in scope

- Separate positions for the tabs or streams of one application.
- A headphone renderer (HRTF) in this repository. Windows does this.
- A change of the output of one application.
- The scenes, the phone remote, the path recording and the rumble of the Shield demo.
- The Microsoft Store. An MSIX package cannot contain the driver.
