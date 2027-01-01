# Hearth for Android

Hearth for Android is a Sendspin sink for Android TV. It pairs with the [desktop player](desktop-player.md) and gets a stream from it. If the AV receiver on the HDMI output accepts the format, the app sends it the AC-3, E-AC-3 or TrueHD stream as a bitstream. If not, the app decodes the stream. If the item is a karaoke stream with a lyrics file, the app shows the words in time on the TV.

!!! note "Status on 2026-12-27"
    We tested the bitstream output on a Shield. There is no test on a TV box of the decode on the device, or of PCM, FLAC and Opus. On an emulator, the app decoded an AC-3 stream and played PCM. CI builds the app and runs its tests on an emulator. Each release from v0.13.0-beta.1 has the APK. The app is not in an app store.

    The app lists TrueHD if the HDMI output accepts the eight-channel track. It then sends the access units to the receiver as MAT. In one test, on 2026-11-04, a Shield sent a stereo 48 kHz stream, and an Onkyo TX-RZ740 showed TrueHD.

The tests of the app made the pictures on this page at 1080p. They are not photographs of a television.

## What you need

- **An Android TV box.** An AV receiver on its HDMI output that decodes Dolby formats gets the bitstream. If there is only a TV, or the receiver refuses a format, the app decodes. We tested it on an NVIDIA Shield TV (2019, Android 11) with an Onkyo TX-RZ740.
- **A computer with Hearth** on the same network, to pair with the app and send a stream.
- **To build it:** a [vcpkg](https://github.com/microsoft/vcpkg) checkout, the Android SDK with NDK 28.2.13676358 and CMake 3.31.6, and `adb`.

## Build and install

Download `iclforge-hearth-<version>-android-arm64.apk` (`iclforge-hearth-android-v<version>.apk` up to v1.0.0-rc.1) from the [releases page](https://github.com/iainchesworthlabs/iclforge/releases), and install it with `adb install -r`. To build it:

```sh
export VCPKG_ROOT=/path/to/vcpkg
cd apps/hearth/android
./gradlew :app:assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

The first build also builds the native libraries, which takes about 25 minutes. The cache of vcpkg keeps them for the next build. The [README of the app](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/hearth/android/README.md) has more data about the build and the tests.

## Pair and play

![The idle screen of a sink with a pairing code: the sink's name, its address and port, and the six-digit code large in the accent colour](screenshots/android-status-idle-code.png)

*The idle screen with the code for a server.*

1. Start the app on the box. The screen shows the name of the sink (`Hearth on <the box's name>`), its address and its port. It also tells you that the sink is not paired.
2. On the TV, select <!-- ste-off -->**Allow pairing**<!-- ste-on --> and press OK. A server can pair during the next five minutes, and the sink does not play during that time.
3. In Hearth, open the [Network page](desktop-player.md#network), select the sink and click **Pair with this computer**. The TV shows a code of six digits. If the server asks for a QR code, the TV also shows one.
4. Type the code in Hearth. Do not use a code that shows when you did not select <!-- ste-off -->**Allow pairing**<!-- ste-on -->.
5. On the Network page, make a group with this sink in it. A group can have only one sink. Without a group, Hearth cannot play to the sink, and the idle screen tells you so.
6. Select the group in the [output picker](desktop-player.md#where-it-plays) of Hearth, and play a file.

![The idle screen of a paired sink that has not played yet: "To play, add this sink to a group on Hearth's Network page"](screenshots/android-idle-first-run.png)

*A paired sink before its first stream.*

![The idle screen with the pairing code drawn as a QR on a light card at the right, with the token under it](screenshots/android-idle-qr.png)

*The pairing code as a QR code.*

## What it plays

| Hearth sends | What happens |
|---|---|
| AC-3 or E-AC-3, and the output accepts it | The app sends it to the receiver as IEC 61937 bursts, each at its correct time. The receiver decodes it and shows the format. |
| TrueHD, and the output accepts the eight-channel track | The app sends it to the receiver as MAT |
| AC-3, E-AC-3 or TrueHD, and the output refuses it | The app decodes it, and puts the objects on the speakers |
| AC-4 | The app decodes it. We did not find a receiver that decodes AC-4 through this path. |
| PCM, FLAC or Opus | The app plays it |
| A karaoke stream, with a selection of vocals in Hearth | The app decodes it, because a receiver plays all the vocals in the stream |

The app renders what it decodes to the PCM that the HDMI output accepts: 7.1, 5.1 or stereo. It examines the output when no stream plays, and tells each server when the server connects. PCM with more than two channels goes to the HDMI output with 16 bits.

If you select vocals while the receiver gets the bitstream, the app starts to decode that stream. There is a short gap while Android opens the other output. If you then remove the selection, the next stream goes to the receiver again.

While a stream plays, the bottom of the screen shows its format and how it goes to the output. An example is "Dolby Digital 5.1 · Passing through". If the app decodes, the text has "Decoded here".

## The lyric screen

![The lyric screen: the words already sung in the accent colour, the word being sung filling from the left and underlined, the rest of the line muted](screenshots/android-lyric-singing.png)

*The current line.*

For a karaoke item with a lyrics file, Hearth sends the words and the position of the sound. The sink then follows them with its own clock. The screen shows the line before, the current line with a colour that fills each word, and the next lines.

- **A duet:** each line has the name of its singer.
- **An instrumental break:** four dots count the time to the next line.
- **Hebrew, Yiddish or Arabic:** the line goes from right to left.
- **A file with times for lines only:** the screen shows one full line at a time.
- **A file with no times:** the screen shows the text, which you can scroll.

For an item with no lyrics, the header shows the name from Hearth, with the position and the length.

![The lyric screen for a duet: each line carries its singer's name, and the second vocal's lines are indented](screenshots/android-lyric-duet.png)

*A duet.*

### The controls

![The controls sheet over the lyric screen: the lyric delay with minus and plus, the vocals row with Both, V1, V2 and None, and the text size S, M and L](screenshots/android-lyric-sheet-vocals.png)

*The controls sheet. To open it, press the centre button of the remote control.*

The four directions move the focus, and the centre button operates a control. **Back** closes the sheet, and it also closes after eight seconds.

- **Lyric delay:** shows the words later or earlier, in steps of 50 ms, with a maximum of one second. If the sheet is closed, the left and right buttons change it.
- **Vocals:** Both, V1, V2 or None, while a stream plays. The app sends this selection to Hearth, and Hearth makes the decision. If Hearth accepts it, each sink of the group that decodes obeys it. This app then decodes the stream.
- **Text size:** S, M or L.

The app keeps the delay and the text size.

## When something needs attention

| Screen | When it shows | What it tells you |
|---|---|---|
| **Starting** | The sink did not start yet, or the box has no network address | The name, what the app waits for, and what to examine |
| **Idle** | Nothing plays | The name, the address and the paired server. A pairing code, while you permit pairing. The formats that the output accepts, or that the app decodes all formats |
| **Attention** | The sink did not start, or the receiver refused a stream. Also if the HDMI link stopped and did not come back in 20 seconds. | What occurred and what to do, in one sentence. Above lyrics, it is a banner at the bottom. |

![An attention banner at the foot of the lyric screen, with the line being sung dimmed above it](screenshots/android-status-attention.png)

*An attention banner on the lyric screen.*

If nothing on the screen changes for two minutes, the screen dims and moves slowly. This protects an OLED panel. Press a button to make it bright again.

## What has been run

On 2026-10-12, an NVIDIA Shield TV (2019) with an Onkyo TX-RZ740 played two programmes from `hearth-testserver`. We read the format from the receiver:

| Programme | The receiver showed | Bursts played | Underruns |
|---|---|---|---|
| AC-3 5.1, 448 kbit/s, 121 s | Dolby Audio - DD, 48 kHz, 5.1 ch | 3,790 of 3,792 | 0 |
| E-AC-3 5.1, 256 kbit/s, 121 s | Dolby Audio - DD+, 48 kHz, 5.1 ch | 3,792 of 3,792 | 0 |

On 2026-12-31, the app decoded two AC-3 streams of 80 s on an Android 16 emulator, and all the bursts were in time ([the results](../player-performance.md#hearth-for-android)). To see the timing on a box, read logcat with the tag `HearthOutput` after the stream ends.

There is no test on a TV box of the decode on the device, or of PCM, FLAC and Opus. There is no recorded test with the desktop window as the source, an Atmos stream or a different receiver. There is also none with a telephone that reads the QR code. The [README of the app](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/hearth/android/README.md#a-run-on-a-shield-and-a-receiver-phase-1e) has all the data of the tests, and the effect of an HDMI link that stops.

## What it does not do

- **Send AC-4 to a receiver.** The app decodes it.
- **Render to more speakers than 7.1.** The HDMI output of Android accepts no wider PCM here. Thus the app puts height objects on the 7.1 speakers. A receiver that gets the bitstream does its own rendering.
- **Use a microphone.** The microphone and the pitch score are in the [desktop player](../karaoke/index.md#sing-into-a-microphone).
- **Come from an app store.** You install it with `adb`.
