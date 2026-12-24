# Hearth for Android

This application is a Sendspin **sink** for Android TV. Hearth finds it on the network, pairs with it and sends it audio. For its use, see [the user guide](../../../docs/hearth/android.md).

| Function | Status |
|---|---|
| AC-3 and E-AC-3 | If the route accepts the format, the app sends the bitstream to the receiver. If not, it decodes the stream. [A run on a Shield and a receiver](#a-run-on-a-shield-and-a-receiver-phase-1e) has the results. |
| TrueHD | The app lists `truehd` only if `isLinkSupported()` is true for the HDMI route. `libs/sink` packs 24 access units into one MAT burst. On 2026-11-04, a Shield Pro played stereo TrueHD at 48 kHz for 40 s, and an Onkyo TX-RZ740 reported TrueHD. |
| Lyrics and karaoke | [The lyric screen](#the-lyric-screen-phase-2) shows the words. While the server asks for a karaoke reproduction, the app decodes the stream (phase 4), because a receiver plays all the vocals. |
| PCM, FLAC and Opus (`player@v1`) | The app plays them (phase 5). |
| AC-4 | The app decodes it. No receiver is known to decode it through this route. |

**The decode on the device (phases 4 and 5, 2026-12-24).** `RouteOutput` in `libs/sink` selects the output when a stream starts. If a karaoke selection changes during a stream, it moves the stream, and gives the bursts that are not played yet to the other output. The decoded samples go to an AAudio stream through `libs/audio`. The scheduler is that of [hearth-player](../../../docs/hearth/player.md).

The layout is 7.1, 5.1 or 2.0, as `PassthroughBridge.pcmChannels()` finds it. The service reads it when no stream plays, and tells each server when the server connects. A pass-through track keeps the HDMI device, and thus the app releases it before it opens the PCM stream.

There is no run of this on a Shield. On 2026-12-24, the debug app ran on an Android 11 emulator with no HDMI route. It decoded and played an AC-3 5.1 stream from `hearth-testserver`, and it played PCM. It got all 79 bursts, but 53 of them were late, because the emulator had no hardware acceleration.

The code is in these places:

| Part | Where |
|---|---|
| The sink: connections, pairing and the roles | `libs/sink` (`iclforge::sink`), on `libs/sendspin` |
| The bitstream output and its tests | `libs/sink` (`iclforge::sink_passthrough`) |
| The native library of the app (JNI) | `app/src/main/cpp` |
| The service, the announcement on the network (`NsdManager`), the audio focus and the screen | `app/src/main/java/com/iclforge/hearth` |
| The `AudioTrack` | `PassthroughBridge.kt`. The backend in `libs/audio` calls it by name. |
| The colours and sizes of the design | `Tokens.kt`, a generated file |

## Build

The build needs a vcpkg checkout and the NDK:

```sh
export VCPKG_ROOT=/path/to/vcpkg          # a checkout of the commit tools/ci pins
cd apps/hearth/android
./gradlew :app:assembleDebug              # app/build/outputs/apk/debug/app-debug.apk
```

The first build takes about 25 minutes, because it compiles the packages. `app/build.gradle.kts` sets the versions of the NDK (28.2) and CMake (3.31.6). `local.properties` has the path of the SDK, and is not in the repository. The APK has `assets/NOTICES.txt`, the third-party notices that CMake writes when it configures the native part (`notices/hearth/sink.cmake`).

`:app:assembleRelease` makes the release APK, for `arm64-v8a` only and without the test harness. The four `ANDROID_KEY*` variables give the keystore that signs it. Without them, the debug keystore signs it. A release run of CI publishes it as `iclforge-hearth-android-<version>.apk`.

To install the app, use `adb install -r app/build/outputs/apk/debug/app-debug.apk`. The name of the sink is `Hearth on <the name of the device>`. The pairing code shows on the screen, and in logcat with the tag `HearthSink`.

## Tests

The end-to-end tests send Dolby streams from a Sendspin server to the sink on the same device. They compare each burst at the output with the original, byte for byte. They need no HDMI connection.

| Where | How |
|---|---|
| A computer | `ctest -L end-to-end` (`libs/sink/tests/test_end_to_end.cpp`), with five files |
| A device or an emulator | `./gradlew :app:connectedDebugAndroidTest` (`PassthroughPathInstrumentedTest`), with three files |
| A device without Gradle | Copy `iclforge-sink-tests` with `adb`. Set `ICLFORGE_FIXTURE_ROOT` to a directory with `external-baseline/` and `object-fixture/`. |

`PairingHoldInstrumentedTest` runs the sink of the app with models of the output devices. While a pairing window is open, it makes sure that PCM, a bitstream for the receiver and a decoded stream are silent. When the window closes, it makes sure that they play.

The debug build has the ABIs `arm64-v8a` and `x86_64`. To build only one, use `-Pandroid.injected.build.abi=arm64-v8a`.

## The status screens (phase 3c)

If there are no words to show, `StatusScreens.choose()` selects one of these screens:

| Screen | When | Content |
|---|---|---|
| **S10 attention** | The sink did not start, the receiver refused a stream, or the connection was lost for 20 s | What occurred, and what you can do. If there are lyrics, it is a banner below them. |
| **S0 starting** | The sink did not start, or there is no network address | The name, the item that it waits for, and what to examine |
| **S1 idle** | In all other conditions | The name, the address, the port and the network. It also shows the paired server, the formats of the receiver (or "Decodes every format here"), and **the pairing code** while you permit pairing. |

The data comes from `Sink::status()` (`NativeSink.statusJson()`), `ConnectivityManager`, `AudioTrack.isDirectPlaybackSupported` (two times each second) and `LinkHealth`. The idle screen has the controls <!-- ste-off -->**Allow pairing**<!-- ste-on --> and **Quit**. The other screens have only **Quit**.

**The first run.** The idle screen tells a new user what to do. Without a pairing, it says that you must first choose <!-- ste-off -->**Allow pairing**<!-- ste-on -->, and then pair the sink on the Network page of Hearth. After the pairing, it says that you must add the sink to a group. This text goes away after the first stream (`has_played`).

![A paired sink that has never played: "To play, add this sink to a group on Hearth's Network page" under the formats it passes through](../../../docs/hearth/screenshots/android-idle-first-run.png)

![The idle screen: the sink's name, its address, the code a server asked for in the accent, and Quit](../../../docs/hearth/screenshots/android-status-idle-code.png)
![The starting screen: the name and what it is waiting for](../../../docs/hearth/screenshots/android-status-starting.png)
![An attention banner over the dimmed lyric](../../../docs/hearth/screenshots/android-status-attention.png)

`StatusScreenTest` examines the selection, the 20 seconds, the data from the native library, and the pixels of each screen at 1080p.

<!-- ste-off -->**Allow pairing (S1).**<!-- ste-on --> A server can pair with a code only after you choose this control. The time is five minutes, for one pairing (`sink::Sink::open_window()`). The sink does not play or show the data of a server during that time, and the control is then **Cancel pairing**. If a server asks at a different time, it waits, and the screen says "A server asks to pair".

**The pairing code as a QR (S1).** A server can ask for the QR form of the code, the `SP:1` token. The screen then shows a QR code, with the token below it. `QrCode.kt` makes the code: byte mode, error correction level M, versions 1 to 6 (106 bytes maximum). If a token is too long, the screen shows only the text.

`tools/hearth/check_qr_matrices.py` decodes the results of `QrCodeTest` with OpenCV, and all 16 were correct. The full picture of the screen also decodes, at 100%, 50% and 35% of its size. **There is no recorded test** with the camera of a phone, or with a real server and the QR code.

![The idle screen with the pairing code as a QR: the name and address at the left, the code on a light card at the right and the token under it](../../../docs/hearth/screenshots/android-idle-qr.png)

## The lyric screen (phase 2)

When there are lyrics, or when a stream plays, the app shows this screen (S2 to S8 of the design):

- The line before, the current line with its colour that moves through the words, and the next lines
- The two vocals of a duet, each with its name
- Four dots that count down in a gap
- Lines without word times, and plain text
- "No lyrics", after one second
- Each line in its own direction, from left to right or from right to left

The screen draws the `LyricFrame` of the sink library (`NativeSink.lyricFrame(delayMs)`). It asks for it 30 times each second during a word, 5 times during a line and one time in all other conditions. The library calculates the position from the clock of the server and the delay setting. The unit of size, `u`, is 1/600 of the height. The fonts are Archivo, Noto Sans Hebrew and Noto Sans Arabic, and the system font for the other scripts.

![The line being sung: the words before it in the accent, the word being sung filled from the left and underlined, the rest muted, with the line before and after](../../../docs/hearth/screenshots/android-lyric-singing.png)
![A duet: each vocal's line carries its singer's name, the second vocal indented](../../../docs/hearth/screenshots/android-lyric-duet.png)
![An instrumental gap: four dots that go out one a second, the line before above and the next line under](../../../docs/hearth/screenshots/android-lyric-count-in.png)
![A Hebrew line: right-aligned, its words flowing right to left](../../../docs/hearth/screenshots/android-lyric-hebrew.png)

**Controls** (S9). The centre key of the remote, or a touch, opens the controls. They close with Back, or after eight seconds.

| Control | Effect |
|---|---|
| Lyric delay | -1,000 to +1,000 ms, in steps of 50 ms. The app keeps the value. When the controls are closed, the left and right keys also change it. |
| Text size | S, M or L. The app keeps the value. |
| Vocals | It asks the server for Both, V1, V2 or None (see below). |

If the text has no times, there is no delay control, and the up and down keys move the text.

**The vocals row (D8).** The row shows while a stream is open. It sends a `client/command` to the server (`NativeSink.requestVocals`). V1, V2 and None ask for the capable reproduction, and Both asks for the aware reproduction.

A receiver plays all the vocals of the bitstream that it gets. Thus, when the server accepts the request, this sink takes the stream from the receiver and decodes it. While the receiver gets the bitstream, a text next to the buttons tells the user about this. The server accepts the request only if the sink is in the group that plays. There is no recorded test with a real server.

![The controls sheet with the vocals row: Both, V1 filled as asked, V2 and None, and beside them the note that the server decides and the stream is then decoded here](../../../docs/hearth/screenshots/android-lyric-sheet-vocals.png)

![The controls sheet: the delay's minus and plus, the three text sizes with the large one filled and the focus ring on it, the line being sung above](../../../docs/hearth/screenshots/android-lyric-sheet.png)

**The route and the format (D6).** While a stream is open, the bottom of the screen shows the format and the route. For example, the text is "Dolby Digital Plus 5.1 + objects · Passing through". When the app decodes, the text is "Decoded here".

The sink reads the format from the first frame, and sends the `output` and `decoder` states to the server. If the output did not accept the stream, there is no text. `iclforge-sink-tests` and `LyricViewRenderTest` examine this. There is no recorded test with a real server and a Shield.

![The footer's format chip: "Dolby Digital 5.1 · Passing through" before the line's place in the song](../../../docs/hearth/screenshots/android-lyric-format.png)

![The footer's route chip: "Passing through" before the line's place in the song](../../../docs/hearth/screenshots/android-lyric-route.png)

**How it is checked.** `LyricViewRenderTest` (`src/androidTest`) draws the karaoke examples at 1920 by 1080, without a display or a server. It examines the pixels and writes the pictures to `lyric-renders/`. It operates on an emulator, and also on a TV device that is in standby:

```sh
./gradlew :app:assembleDebug :app:assembleDebugAndroidTest '-Pandroid.injected.build.abi=arm64-v8a'
adb install -r -t app/build/intermediates/apk/debug/app-debug.apk
adb install -r -t app/build/intermediates/apk/androidTest/debug/app-debug-androidTest.apk
adb shell am instrument -w -e class com.iclforge.hearth.LyricViewRenderTest \
    com.iainchesworthlabs.hearth.test/androidx.test.runner.AndroidJUnitRunner
adb pull /sdcard/Android/data/com.iainchesworthlabs.hearth/files/lyric-renders
```

The id of the application is `com.iainchesworthlabs.hearth`, and the package of the code is `com.iclforge.hearth`. The test package and the data directory use the id. The name of a test class uses the package.

**Conformance (2c).** `libs/sink/tests/lyric-frames/cases.txt` lists test documents with positions and delays, and `golden.txt` has the 48 correct frames. The documents include lines of different lengths, gaps, and text in Hebrew, Yiddish, Arabic, Japanese, Cyrillic and Greek.

`iclforge-sink-tests` and `LyricConformanceTest` (on the device) compare their results with `golden.txt`. `ICLFORGE_UPDATE_LYRIC_FRAMES=1` writes the file again, so examine the differences carefully. On the Shield, the test also examines the fonts and the five sizes of long lines (72, 64, 56, 48 and 40 u).

![Arabic, Japanese, Cyrillic and Greek lines: each in its own script, the Arabic right-aligned and shaped](../../../docs/hearth/screenshots/android-lyric-scripts.png)

**The idle guard.** This function prevents burn-in on an OLED TV. If the screen does not change for two minutes, its brightness goes to 40% and the picture moves slowly in a small circle. A key or a touch restores it (`IdleGuard`).

**The title and the time (D7).** The sink gets the title, the artist, the album and the position from the server (`metadata@v1`). If the server does not send them, the sink uses the `[ti:]`, `[ar:]` and `[al:]` tags of the lyrics. Thus the screen can show the title and the time of an item without lyrics. The time shows some seconds after the start, when the clock of the sink agrees with that of the server.

Hearth sends the tags of the lyrics file, or else only the name in its queue. It does not read tags from the stream. `iclforge-sink-tests` and `LyricViewRenderTest` examine this. There is no recorded test with a real server and a Shield.

![An item with no lyrics, named in the header by what the server says is playing, over the sentence](../../../docs/hearth/screenshots/android-lyric-no-lyrics-titled.png)

![An item with no lyrics, with the server's clock in the header, 1:00 of 4:00, and a quarter of the hairline filled](../../../docs/hearth/screenshots/android-lyric-no-lyrics-clock.png)

**To see the lyrics with audio**, run `hearth-testserver` with `--lyrics examples/karaoke/auld-lang-syne/auld-lang-syne.lrc`, `--play examples/karaoke/auld-lang-syne/auld-lang-syne.ac3` and `--player ws://<the Shield>:8928/sendspin`. With `--sink <directory>` instead of `--player`, the server uses a sink in its own process and prints the lines that it showed. There is no recorded test of this on a Shield. The pictures on this page come from the tests, and not from a TV.

## A run on a Shield and a receiver (phase 1e)

This test was on 2026-10-12. An NVIDIA Shield TV (2019, Android 11) was connected to an HDMI input of an Onkyo TX-RZ740 with a TV. `hearth-testserver` ran on a Windows computer in the same network. We asked the receiver for its status over the network (`!1IFAQSTN`, port 60128).

| Programme | Status of the receiver | Bursts played | Underruns | Late bursts |
|---|---|---|---|---|
| AC-3 5.1, 448 kb/s, 121 s | `HDMI 6, Dolby Audio - DD, 48 kHz, 5.1 ch`, after about 2 s and until the end | 3790 of 3792 | 0 | 2 |
| E-AC-3 5.1, 256 kb/s, 121 s | `HDMI 6, Dolby Audio - DD+, 48 kHz, 5.1 ch`, after about 2 s and until the end | 3792 of 3792 | 0 | 0 |

- **Late bursts.** Ten AC-3 runs and one E-AC-3 run had no underrun. In three of the AC-3 runs, the output discarded two or three bursts after about 9 s. The receiver continued to play. We do not know the cause. If the clock moves by more than 8 ms, logcat shows `time offset moved` with the tag `HearthPassthrough`.
- **A lost connection.** When the TV was off, the receiver interrupted the HDMI input for about 3 s, each 20.5 s. The app opened the output again each time. It played 1089 of 1422 bursts and counted 333 as dropped.
- **Open.** A second run with the same `--state` directory did not complete its pairing. Use a new directory for each run.
- **There is no recorded test** of Atmos on the receiver, a different receiver, or a change of the input.

To do the test again, write the logcat of the app (the `HearthSink` lines) to a file, and run this command:

```sh
hearth-testserver --player ws://<the Shield>:8928/sendspin --label shield --code-log <that file> \
    --play testdata/external-baseline/ac3-51-448/dee.ac3 --seconds 120 --state <a new directory> \
    --report report.json
adb shell input keyevent KEYCODE_DPAD_CENTER   # Allow pairing, when the server says that the sink waits
```

The server reads the pairing code from the first new `PAIRING CODE` line in that file. If the line comes too early, the server does not see it, so add a delay of half a second. The last line has the result: `N bursts played of M, K underruns, L late, D dropped`.

## What else is checked

`tools/checks/check_android_jni.py` compares the package, the `external fun` declarations and the native functions. It needs no device. The CI job `build-android-hearth` builds the APK (`.github/workflows/_build.yml`).
