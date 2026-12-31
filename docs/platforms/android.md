# Android (NVIDIA Shield)

There are two Android applications in this repository:

- **Shield Atmos Demo** (`apps/demos/android/`) encodes an Atmos/JOC stream live, and sends it through the HDMI output of an NVIDIA Shield to an AV receiver. You move an object in the room with a controller or a remote. The demo shows the object audio of the encoder on consumer hardware. It is not a general-purpose encoder.
- **Hearth for Android** (`apps/hearth/android`) is a Sendspin sink for Android TV ([below](#hearth-for-android-the-app-phase-1b)).

`forge` and `forge-gui` do not run on Android. For the core library and the desktop platforms, see [Building from source](../building.md).

## Status

This table is for Shield Atmos Demo.

| | |
|---|---|
| Live Atmos over HDMI | Confirmed on a 2017 Shield with an AV receiver |
| Object movement from the controller | Confirmed. There is no recorded listening test of a sound that passes above the listener |
| Capture | None |
| AC-4 | None. The application does not decode, encode or play AC-4 ([AC-4](#ac-4)) |
| Distribution | **Sideload only**, with `adb install`. Each release since v0.3.0-beta.1 has the APK |
| CI | The `build-android` job runs each night, and after a merge that changes `apps/demos/android/`. CI cannot test the HDMI output |

--8<-- "docs-snippets/generated/platform-android.md"

The application is **not in the Play Store**, and this is a decision. You can build it with [object signing](#object-signing), and that build contains the key. Do not give a signed build to other persons.

![Live dashboard: 3D trail view, top-down and elevation panels, speaker-activity meter](screenshots/android-dashboard.png)

## Build and run

You must have an Android SDK with **NDK 28.2.13676358** (r28c) and **CMake 3.31.6**, with its path in `local.properties` as `sdk.dir`. You must also have a Shield TV, over the network or USB:

```bash
cd apps/demos/android
./gradlew assembleDebug --no-daemon
adb connect <shield-ip>:5555          # if not on USB
adb -s <shield-ip>:5555 install -r app/build/outputs/apk/debug/app-debug.apk
adb -s <shield-ip>:5555 shell am start -n com.iainchesworthlabs.shield/com.iclforge.shield.MainActivity
```

The application id is `com.iainchesworthlabs.shield`. The package of the code is `com.iclforge.shield`, so the command uses the full class name. [Building and running](#building-and-running) has the SDK setup and the signed build.

## What's reused, what's new

- **The library has no change.** `apps/demos/android/app/src/main/cpp/CMakeLists.txt` includes the repository root, and links `iclforge::ac3` and its libraries.
- **`iclforge::audio` has an Android backend**, `libs/audio/src/backend/android/`. CMake selects it with the `ANDROID` variable, with no `#ifdef` ([the backend tree](raspberry-pi.md#why-theres-no-raspberry-pi-specific-code)).
- **All other code is in `apps/demos/android/`**: the Gradle project, the JNI code, the encode loop, the input and the room view.

## Toolchain

| Item | Value and reason |
|---|---|
| NDK | **r28c (28.2.13676358)**, pinned in `app/build.gradle.kts` |
| CMake | **3.31.6**. The SDK manager has no 3.28.x package |
| STL | `c++_shared`. A static STL can make two copies of the global state |
| `minSdk` | 26 (Oreo). AAudio does not exist before this version |
| ABI | `arm64-v8a`. The debug build also has `x86_64`, for the emulator in CI |

**Text formatting.** The project uses [{fmt}](https://github.com/fmtlib/fmt) on all platforms, not `std::format` or `std::print`. NDK r26 did not have `<format>`. NDK r28c has it, but one library for all toolchains is simpler. `tools/checks/check_no_std_format.py` checks this rule.

**Numbers from text.** The libc++ of the NDK has no floating-point `from_chars`. The library calls `iclforge::base::parse_double` (`libs/base/src/number_parse.cpp`), which uses fast_float and gives the same answer on each platform.

**Missing library features in r28c.** These are `from_chars` for floating-point numbers, `std::views::enumerate`, `std::flat_map` and `std::atomic_ref`. `std::jthread` and `std::stop_token` need `-fexperimental-library`, which `cmake/AndroidExperimentalLibrary.cmake` sets.

### `std::expected` and tail padding

The libc++ of NDK r26 has a defect in `std::expected<T, E>`. For some types, the flag that shows "has a value" is in the padding of the value. A copy of the value then changes the flag, so a correct result becomes an error. On a Shield, this caused 15 test failures.

| | |
|---|---|
| Upstream | [llvm-project#68552](https://github.com/llvm/llvm-project/issues/68552) (corrected 2023-10-30) and [#70494](https://github.com/llvm/llvm-project/issues/70494) (corrected 2024-01-22) |
| NDK record | [android/ndk#1963](https://github.com/android/ndk/issues/1963) |
| r26 | The two defects |
| r27 | The first defect is corrected |
| r28 | The two defects are corrected |

Two rules prevent this problem:

- `cmake/AndroidNdkMinimum.cmake` refuses an Android Clang that is older than 19. To use an old NDK for a test, set `-DICLFORGE_ALLOW_OLD_NDK=ON`.
- The `[expected]` tests of `iclforge-base-tests` check the behaviour. They fail with r26 and pass with r28c on a device.

To find the affected types with a new toolchain, compile with `-Xclang -fdump-record-layouts`. Then look at the position of `__has_val_` in each `std::expected` record.

NDK r26 had two more defects, and the source does not depend on them now:

- `std::ranges::binary_search` gave incorrect answers ([llvm-project#61160](https://github.com/llvm/llvm-project/issues/61160)). `ac4::Encoder` uses `std::binary_search`.
- A temporary object in a range `for` statement ended before the first iteration. `iclforge-containers` now keeps the object in a variable.

## Audio backend: AAudio for monitor, JNI-bridged `AudioTrack` for passthrough

!!! warning "AAudio has no compressed/bitstream passthrough support at all"
    AAudio of the NDK is for PCM only. Passthrough on Android uses the **Java** class `android.media.AudioTrack` with a compressed encoding, as Kodi and ExoPlayer do. This application does the same through JNI. `AMediaCodec` decodes and encodes, but cannot send an encoded stream to the output.

The backend has these files:

| File | Function |
|---|---|
| `monitor.cpp` | PCM playback through AAudio |
| `passthrough.cpp` | `iclforge::audio::PassthroughSink`, through JNI. It copies each burst one time into a buffer from a small pool. `PassthroughBridge.kt` opens the `AudioTrack` with `ENCODING_IEC61937`, because the bursts already have their frame |
| `capture.cpp` | No function. The application does not capture |
| `audio_backend.cpp` | Reports what is available. At the start, it asks `AudioTrack.isDirectPlaybackSupported` for each format, because AC-3 and E-AC-3 have different carrier rates |
| `sink_capabilities.cpp` | Reports `kNoBackend`. The `AudioTrack` question gives sufficient information, and the hardware has one output |

### AC-4

**The application does nothing with AC-4.** Its library, `iclforge_jni`, does not link `libs/ac4`. The NDK build compiles the AC-4 library, only to make sure that it builds (`tools/checks/test_ac4_build_configurations.py`). The encode loop makes E-AC-3 only, and `play_file` refuses an AC-4 file.

The backend itself can send AC-4 (IEC 61937-14):

- AC-4 uses the same track as AC-3, and AC-4 HBR4 uses the same track as E-AC-3.
- The sink refuses AC-4 HBR16 with `kUnsupportedFormat`, because it needs eight channels.
- `supports_ac4_passthrough` has the same answer as for AC-3.

There is no recorded run of this on a device, and no receiver is known to decode AC-4.

### TrueHD (MAT)

!!! success "Run once on a Shield: TrueHD named by the receiver, within limits"
    On 2026-11-04, Hearth for Android on an NVIDIA Shield Pro received stereo TrueHD at 48 kHz from `hearth-testserver` for 40 s. An Onkyo TX-RZ740 reported "Dolby TrueHD SUR, 48 kHz, 2.0 ch" after 1.4 s and until the end, with no underruns.

    There is no recorded result for 7.1 content, other sample rates, the space between two items, or a lost HDMI link. There is also no record of the front panel.

Hearth for Android sends TrueHD in these steps:

1. `isLinkSupported(carrierRateHz, channels)` asks if the output accepts the track. The application offers `truehd` to the server only if the answer is yes.
2. The server sends TrueHD access units, 24 in each chunk.
3. `libs/sink` packs the access units into MAT bursts.
4. `openLink(carrierRateHz, channels)` opens an `ENCODING_IEC61937` track with eight channels (`CHANNEL_OUT_7POINT1_SURROUND`). The rate is 192 kHz, or 176.4 kHz for the 44.1 kHz family.

Shield Atmos Demo does not have these two methods, so its sink refuses MAT with `kUnsupportedFormat`. In a separate test with `ENCODING_DOLBY_TRUEHD`, the receiver stayed on PCM, and the cause is not known.

### Diagnostic file replay

`am start ... --es play_file /sdcard/Download/<file>.ec3` sends an E-AC-3 file through the same `PassthroughSink`, without the demo (`apps/demos/android/app/src/main/cpp/file_replay.cpp`). Use it with a commercial Dolby stream to find the source of a problem. If the receiver does not show Atmos for that stream, the problem is in the output configuration and not in the encoder.

The replay stops if the sink accepts nothing for five seconds.

### Partial `AudioTrack` writes are resumed from, not restarted

`AudioTrack.write` can accept only a part of a burst. The sink records how much the track accepted, and sends only the remaining part the next time. A burst that goes out two times causes a mute or a noise in the receiver.

## Lifecycle: the stream stops when the demo leaves the screen

- **The encode loop stops in `MainActivity.onStop`**, for example when you press HOME. It does not stop for the About screen, because a stop makes the receiver lock again.
- **The two drawing loops** (`RoomView`, `ChannelMeterView`) run only while the window is visible.
- **The screen stays on** (`FLAG_KEEP_SCREEN_ON`), because the demo waits for the next person.
- **BACK asks for a confirmation** before the demo ends.

If the native library does not load, `NativeBridge.available` is false and the application shows a screen that explains the failure.

## Real-time performance: `RelWithDebInfo`, and a real MDCT bug it uncovered

An Atmos frame is 32 ms, and the encoder must be faster than that. The `debug` build uses `-DCMAKE_BUILD_TYPE=RelWithDebInfo`, because an `-O0` build takes about 425 ms for each frame on the Tegra X1. The forward MDCT uses a table of cosines (`ForwardCosTable` in `libs/ac3/src/core/mdct.cpp`). With these two items, the Shield keeps 32.0 ms for each frame with no underruns.

To measure the encoder, use [Tracy](https://github.com/wolfpld/tracy) (`ICLFORGE_ENABLE_TRACY`). [Performance trend](../performance-trend.md) has the CI check that finds a slower encoder.

## Objects: one interactive lead, two ambient, all on pre-planned paths

There are three objects. Each one follows its own path from the current [scene](#scenes-and-a-demo-that-runs-itself), around the middle of the room (`trajectory_position()` in `live_cursor.cpp`).

- **The lead object** is the one that you move ([Input](#input-shield-controller-and-basic-remote-both)). Its sound is a loop of a helicopter, `assets/lead_voice_48k_mono_s16le.raw`. That sound has sharp starts and high frequencies, so you can hear its position more easily than the position of a pure tone. If the file is missing, the application makes a similar sound.
- **The two ambient objects** play tones that make an A major chord with the lead (`kToneHz`, `kToneGain`). Input does not move them.

**Distance.** An object is quieter when it is far from the listener (`distance_attenuation()`). It does not become fully silent.

## Scenes, and a demo that runs itself

| Scene | Purpose |
| --- | --- |
| **Orbit** | A circle around the listener, with a slow change of height. This is the first scene, and the best one for the controller |
| **Flyover** | From the front to the back and back again, with its highest point above the listener |
| **Overhead** | All three objects at the ceiling, for the height channels |
| **Elevator** | One object up and down above the listener, with the others silent |
| **Front / back** | Changes between front and back with no height. Use it to check the position of the speakers |

Each scene has three objects, because the encoder cannot change the number of objects during a stream. A scene makes an object silent with `gain_scale`. A change of scene moves the position and the gain slowly, so there is no jump or click.

**The guided tour.** After some time with no input, the demo shows each scene in sequence, with its name and what to listen for. The first input stops the tour, and the current scene stays.

## Record a path, and fly it back

**R2** changes between idle, recording and loop. The recording has the true position of the lead object in each frame. During the loop, you can still push the object, and it goes back to the recorded path.

The application ignores a recording of less than eight frames. A recording has a maximum of two minutes, and the loop then starts. This function is only on the controller.

## Rumble, on the crossings that need a second opinion

It is difficult to be sure of height by ear. `Haptics` makes the controller vibrate when the object goes above the seat, and more softly when it goes through the listening position. It uses the vibrator of the controller, not of the TV box. The application needs the `VIBRATE` permission for this.

## Settings, and a phone as a second controller

**L2**, **Guide** or **Settings** opens a panel for the D-pad. It has the scene, the ambient tones, the object layer, the [object control](#direct-control-objects-that-stay-where-you-put-them), the phone remote and the guided tour. The bitrate, the number of objects and the JOC domain are not in the panel, because a change needs a new encoder.

**The phone remote** (`WebRemote`) supplies one web page with a touch area, a height slider and scene buttons. A person in the room can move the object with a phone.

!!! warning "It is off by default, and that is not an oversight"
    The phone remote opens a network port, so it starts only when you set it to on in the panel. It stops when the application leaves the screen.

    **It has no authentication.** Each person who can connect to the port can move the object. The server has five fixed paths, reads no files, and limits each number to [-1, 1].

## The wire trace: a decoder reading back what went out

A second thread decodes the same access units that go to HDMI, after signing. The lower part of the elevation card shows the height of the lead object in the last seconds. One line is the intended height, and the other is the height that the decoder read.

**What it shows:**

- **The resolution of the format.** Height has a sign and four bits of magnitude, which is sixteen steps. Left and right have six bits. Thus the decoded height is a staircase next to a smooth line.
- **The presence of the object layer.** If the decoder finds no objects, the panel shows a gap. This confirms the function of [OBJECTS OFF](#objects-off-taking-the-object-layer-away-live).

**What it does not show.** It does not measure the quality of the reconstructed audio. The encoder and the decoder use the same filter prototype, which is not the prototype of Dolby. A measurement between them says nothing about a Dolby decoder.

**How it operates.** `DecoderConfig::skip_reconstruction` stops the decode before the audio steps, so each frame is independent. The two threads share a ring of 64 slots of 2 KB. The encode thread copies the access unit and its position, and never waits. If the ring is full, it drops the frame and counts it.

The trace runs only in a build with a signing key, because other builds have no object layer.

### Two measurements that came with it

- **`frame X.X/32ms (enc Y.Y)`** in the status line. `enc` is the time of `encode_frame()`. `frame` is the time of all the work for a frame, and is the important number.
- **The decode time on ARM**, in the header of the trace panel.

### Thread priorities

The encode thread has the audio priority, and the trace thread has the background priority. If Android refuses, the log shows it. The passthrough sink attaches each thread to the JVM one time, not for each burst.

## OBJECTS OFF: taking the object layer away, live

**X** on a controller, or **MENU** on a remote, removes the object layer from the stream (`iclforge::ac3::io::strip_objects()`). The bed does not change. The receiver then gets a plain Dolby Digital Plus stream, and shows Atmos again when you press the key again. The screen shows how many bytes the object layer uses.

- The application removes the objects after it signs the frame, because the signature is for the object container.
- If the removal fails, the application sends the frame with its objects.

!!! warning "Only does anything on a key-bearing build"
    A build with no signing key has no object layer ([Object signing](#object-signing)), so the key press changes nothing.

## Input: Shield Controller and basic remote, both

`InputController.kt` accepts the two devices at any time. The input **pushes the lead object away from its path**. When you release the control, the object goes back to its path in about 1.5 s.

| Control | Function |
|---|---|
| Analog sticks | Push the object. The right stick also controls the height |
| `L1`, `R1` | Change the height |
| D-pad left and right | Move left and right |
| D-pad up and down | Move in depth or in height, as the header of the top-down panel shows |
| Short press of D-pad centre, Enter or A | Change between depth and height. A basic remote has no other control for height |
| Long press of the same key | Put the object back on its path immediately |

- **Dead zone.** It is a circle, and the size comes from the device (`MotionRange.getFlat()`, or 0.15).
- **Height axis of the right stick.** The application asks the device for `AXIS_RZ`, then `AXIS_RY`, then `AXIS_Z`, and writes the result to the log.
- **A lost device.** If a controller disconnects while a key is down, the application releases the key. It does the same when the window loses the focus.
- **Rate.** There is a maximum of one JNI call for each screen frame.

## Direct control: objects that stay where you put them

**Object control** in the settings panel lets a MIDI device or a game controller place the objects. An object then stays in its position until you give it back. All three objects of the scene can move, and not only the lead object. The other setting, **push off course**, is the [usual input](#input-shield-controller-and-basic-remote-both).

| Device | Control | Function |
|---|---|---|
| MIDI, channel 1 to 3 | Controllers 16, 17 and 18 | Position from left to right, from front to back, and height. Channel 1 is the lead object |
| | Controller 7 | Gain |
| | Controller 121 | Give the object back to its path |
| Game controller | Left stick | Move the object across the room |
| | Right stick, up and down | Change the height |
| | `L1`, `R1` | Choose a different object |
| | `B` | Give the object back to its path |

The controls are the same as those of [`forge live positions=`](../forge/cli/commands.md), because the two use `iclforge::audio::LivePositionSource`. The other keys of the controller do not change. If the device disconnects, the objects stay where they are, and the application uses the device again when it comes back.

**How it operates.** An Android application cannot read the device nodes. Thus the library gets the devices from the application, through `iclforge/audio/android_controls.hpp`:

1. `ControlInputs.kt` finds the MIDI devices (`MidiManager`) and the controllers (`InputManager`). It tells the library when a device connects or disconnects.
2. It passes on the MIDI bytes. `InputController.kt` passes on the sticks and the buttons.
3. `direct_control.cpp` reads the source one time for each encoded frame, and replaces the positions of the scene.

A different application can use the library functions in the same way. Give each device an ID that is the same when the device connects again, such as `InputDevice.getDescriptor()`.

USB and virtual MIDI devices are in the list. A Bluetooth MIDI device is in the list only after a different application connects it.

## Visualization

`RoomView.kt` draws the room one time for each screen frame, from the position data of the encode loop (`NativeBridge.nativeGetObjectState()`). `Theme.kt` has the colours and the sizes.

- **3D track** (left). It shows the room at an angle, with the path of the lead object behind it and in front of it. Vertical lines from the path to the floor show the height. The header shows the encode data.
- **Top-down (X/Y)** and **elevation (X/Z)** (right). A ring marks the lead object, and a white diamond marks the listener. A dashed circle shows the planned path of the Orbit scene.
- **The soundfield arrow** (top-down panel). It shows the direction and the strength of the energy in the encoded 5.1 bed (`iclforge::ac3::analysis::energy_vector()`). It comes from the audio, not from the position data, so it is an independent check.
- **Measured loudness** (elevation panel). It shows the integrated LKFS of the bed and the dialnorm from it. It is empty until the meter has its first 400 ms block.
- **Speaker activity (bed)** (bottom left). It shows the level of each bed channel, with a peak line. The levels come from `iclforge::ac3::analysis::LevelMeter`.

Two messages can appear above the panels:

- **At the first start**, a message shows which direction is the front wall. It goes away with the first input or after 5 s.
- **After 14 s with no input**, "Press any button to take control" appears.

![First-launch orientation cue over the 3D track panel](screenshots/android-orientation-cue.png)

## HDMI receiver resilience: waiting, not crashing

If the receiver is off, the application shows "Waiting for receiver…". It starts the stream when the receiver is ready, and a restart is not necessary. `MainActivity.reconcileReceiverState()` checks the receiver on each `AudioManager.ACTION_HDMI_AUDIO_PLUG` message, and also each 2.5 s.

| State | Meaning |
|---|---|
| WAITING | The output does not accept E-AC-3 |
| STARTING | The application opened the stream, and waits for the result |
| READY | The sink is open and audio goes out (`nativeIsLiveCursorRunning()`) |

The waiting screen also shows what the output accepts: the encodings, the channel counts, and `ENCODING_E_AC3_JOC` for Atmos (`CapabilityProbe`). Thus you can see the difference between a receiver that is off and a receiver that does not accept E-AC-3.

![Waiting-for-receiver interstitial, shown until the AVR is detected](screenshots/android-waiting-for-receiver.png)

!!! warning "`AudioTrack.isDirectPlaybackSupported()` blocks indefinitely against your own active track"
    On a Shield, this call does not return if a direct `AudioTrack` is open or opens on the same output. The full application then stops.

    For this reason, the application asks only when no stream runs and no start is in progress (3 s, `START_ATTEMPT_GRACE_MS`). During a stream, it finds a lost receiver from the underrun count (`nativeGetUnderrunCount()`).

## Object signing

!!! warning "Object motion is audible even without this, but not as reconstructable objects"
    The encoder also puts each object into the 5.1 bed, so an unsigned build has audible movement on each decoder. The signature adds the *object* audio. A Dolby decoder reconstructs JOC objects only if the EMDF protection field has a correct HMAC. The key for it is not in this repository.

[Object signing](../concepts/object-signing.md) describes the signer, `iclforge::ac3::signing`. This section has only the facts for the application. `shield_signing_hook.{hpp,cpp}` signs each frame after `encode_frame()` and before the IEC 61937 step.

**The key is a file in the APK.** The file is `app/src/main/assets/signing.key`, in base64 or raw bytes. Git ignores it. CI writes it from the `ATMOS_SIGNING_KEY` secret, or you put your own file there.

**An unsigned build has no object container.** A decoder that checks the signature can refuse a stream with an unsigned container. Thus a build with no key uses the `bed51` mode, which each receiver can play.

To make a signed APK, put your `signing.key` in `app/src/main/assets/` and build as usual:

```bash
./gradlew assembleDebug --no-daemon
```

!!! danger "A signed APK contains the key"
    Each person who has a signed APK can get the key from it. Install it only on your own Shield with `adb install`, and never give it to other persons. A build without the key file is safe to share.

## Building and running

```bash
cd apps/demos/android
./gradlew assembleDebug --no-daemon
adb connect <shield-ip>:5555          # if not on USB
adb -s <shield-ip>:5555 install -r app/build/outputs/apk/debug/app-debug.apk
adb -s <shield-ip>:5555 shell am start -n com.iainchesworthlabs.shield/com.iclforge.shield.MainActivity
```

`local.properties` must have `sdk.dir`, the path of an Android SDK with NDK 28.2.13676358 and CMake 3.31.6. Install them with the SDK Manager of Android Studio or with `sdkmanager --install`. For a signed build, also add the key ([Object signing](#object-signing)).

### The native libraries Hearth for Android links

The Gradle project of the Shield demo has no vcpkg, so it cannot build `libs/sendspin`. This CMake preset builds it with the same NDK:

```bash
export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/28.2.13676358"
cmake --preset config-android-arm64
cmake --build --preset build-android-arm64
```

The preset builds `libs/lyrics`, `libs/sendspin` and `libs/sink` for `arm64-v8a`, with five packages from vcpkg (cpp-httplib, mbedTLS, libFLAC, Opus and mdns). It also links three test programs: `iclforge-lyrics-tests`, `iclforge-sendspin-tests` and `iclforge-sink-tests`.

The build does not run the tests, because they are arm64 programs. On 2026-10-12, the 83 lyrics tests and the 243 sendspin tests passed on a Shield, through `adb`. One test reads a file by a path of the build computer, so that file must be at the same relative path.

### Hearth for Android: the app (phase 1b)

`apps/hearth/android` is a Sendspin sink for Android TV, in its own Gradle project. Its native build uses vcpkg with the NDK toolchain (`app/src/main/cpp/CMakeLists.txt`):

```bash
export VCPKG_ROOT=/path/to/vcpkg
cd apps/hearth/android
./gradlew :app:assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

The project gives the NDK path to vcpkg with `ANDROID_NDK_HOME`. It does not build the desktop applications of Hearth (`ICLFORGE_BUILD_HEARTH_APPS=OFF`), and builds only the `iclforge_hearth_jni` target. The first build takes about 25 minutes, because it builds the packages. With a full cache it takes about 2 minutes. The debug APK is 4.3 MB, and the release APK is 3.5 MB.

These are the results of the first build on a 2017 Shield (Android 11) on 2026-10-12. For what the app plays now, see [Hearth for Android](../hearth/android.md):

- The application starts a foreground service, and announces `Hearth on SHIELD` as `_sendspin._tcp` on port 8928.
- `hearth-testserver` paired with it by the code on the screen, and played an AC-3 5.1 file two times. **158 of 158 bursts played, with no underruns and no late, dropped or invalid bursts.** That build counted the bursts and did not send them to HDMI.
- `iclforge-sink-tests` passed on the device.

[TrueHD (MAT)](#truehd-mat) has the later result with HDMI output.

**The passthrough test.** `iclforge::sink::harness::play_through` (`libs/sink`) sends a Dolby stream from a Sendspin server to the sink, and compares the output with the input. On 2026-10-12, five files (AC-3 5.1 and stereo, E-AC-3 5.1, Atmos JOC 5.1.4 and 9.1.6) were equal on the host (`ctest -L end-to-end`). All 20 sink tests passed on the Shield, with the files in `ICLFORGE_FIXTURE_ROOT`.

**An incorrect Gradle failure.** On this Shield, the instrumented tests report `3 tests, 0 failed`, but Gradle says <!-- ste-off -->"There were failing tests"<!-- ste-on -->. Read the report, not the exit status. The emulator in CI gives a correct exit status.

## Release / CI

**The `build-android` job** (`.github/workflows/_build.yml`) builds the **debug** APK each night, and after a merge that changes `apps/demos/android/`. It installs the exact NDK version. If it fails, the run fails.

**The signing key in CI.** If the `ATMOS_SIGNING_KEY` secret is available, the job puts the key only into the debug build, as a test of the signing code. CI does not upload that build. The job then deletes the key file, and checks that the release APK has no `signing.key`. Thus **a published `.apk` is always unsigned**, and uses the `bed51` mode.

**A release** (`release.yml`) also builds the **release** APK, `iclforge-shield-<version>.apk`. It gets a checksum, a GPG signature and a build attestation, the same as the other packages.

**The APK signature** is a different signature. It uses the release keystore from `ANDROID_KEYSTORE_BASE64`, or the debug keystore if that secret is not available (`releaseSigningAvailable` in `build.gradle.kts`). It only makes sure that an update can replace an installed version.

## What has and has not been verified

!!! note "Verified on real hardware"
    These results are for the Shield of the developer (Tegra X1) with an AV receiver over HDMI:

    - The encode loop keeps 32.0 ms for each frame with no underruns.
    - The controller and the D-pad move the correct object. The path, the return to the path, the long press and the depth or height mode all work.
    - **The receiver reconstructs the signed objects.** Its front panel showed **Atmos/DD+, 48kHz in, 5.0.4 out**, with audible movement. [Two limitations](../concepts/atmos-joc.md#two-limitations) still applies to an encoder that has no signing key.
    - The lead sound loads (`loaded lead voice asset: 192000 samples (4.00s)`), and the panels and the messages show correctly.
    - The application continues when the receiver starts late, and when the receiver goes off and on again.
    - An unsigned release build shows `object container: bed51 (omitted, unsigned build)` in the log.

!!! note "Automated in CI"
    `build-android` runs `NativeBridgeInstrumentedTest`, `PassthroughBridgeInstrumentedTest` and `DirectControlInstrumentedTest` on an x86_64 emulator (API 30). The emulator has no audio output. The tests check that the JNI and `AudioTrack` calls fail safely with no receiver. `DirectControlInstrumentedTest` sends MIDI messages through the MIDI service of Android, from a virtual device in the test package. The desktop tests in `libs/audio/tests/android_control/` check what those messages do to an object. The desktop tests in `libs/audio/tests/backend/android/` check the burst size, the carrier rate and the device data.

!!! note "The app now asks for two permissions"
    Android gives the two permissions at installation, with no question. `VIBRATE` is for the controller. `INTERNET` is for the port of the phone remote. The application sends no requests to the internet.

!!! warning "Added but not yet run on the hardware"
    There is no recorded test of these items on a Shield with a receiver:

    - **OBJECTS OFF.** The receiver must change from Atmos to DD+ and back. This needs a signed build.
    - **The height axis of the right stick.** Read the axis in the log if the height does not change.
    - **`AudioManager.getDevices` during a stream.** It is not known if this call can also block.
    - **The soundfield arrow, the level meter and the loudness value**, next to a sound that you can hear.
    - **All scenes other than Orbit.**
    - **Rumble.** The log shows if the controller has a vibrator.
    - **The phone remote**, from a phone.
    - **Direct control**, with a real MIDI device and with a real controller.
    - **The wire trace.** Its decode time on ARM is not known. A ring that drops frames for many minutes shows that the load is too high.
    - **The `frame` time.** The earlier value of 24.6 ms is for `encode` only.
    - **The thread priorities.** The log shows a refusal.
    - **A partial write.** The first one goes to the log.

!!! warning "Not yet verified"
    All receiver results are manual, for one Shield and one receiver. There is no recorded test of other Android TV hardware. [Raspberry Pi](raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver) and [Windows](windows.md#audio-backend-wasapi) are the other platforms with a receiver test.
