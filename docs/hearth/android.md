# Hearth for Android

Hearth for Android is a Sendspin sink for Android TV. It is advertised on the network, pairs with
the [desktop player](desktop-player.md), and plays the stream Hearth sends it. Where the AV receiver on
the box's HDMI output takes the format, the receiver gets the bitstream as it is. Where it does not,
the app decodes the stream itself. When the item is a karaoke stream with a lyrics file, it shows the
words in time on the TV.

!!! note "Status as of 2026-12-24: no release carries it yet"
    Passing AC-3, E-AC-3 and TrueHD to a receiver has been run on a Shield. Decoding on the device,
    and playing PCM, FLAC and Opus, have not been run on a TV box. On an emulator the app decoded an
    AC-3 stream and played PCM. CI builds the app
    and runs its tests on an emulator. The release workflow makes an APK, and no release has carried
    one yet; the app is not in an app store.

The pictures on this page are the app's own drawing at 1080p, written by its tests. They are not
photographs of a television.

## What you need

- **An Android TV box.** An AV receiver on its HDMI output that decodes Dolby formats gets the
  bitstream. With a TV alone, or with a receiver that refuses a format, the app decodes. It has been
  run on an NVIDIA Shield TV (2019, Android 11) into an Onkyo TX-RZ740.
- **A computer running Hearth** on the same network, to pair with it and send it a stream.
- **To build it:** a [vcpkg](https://github.com/microsoft/vcpkg) checkout, the Android SDK with
  NDK 28.2.13676358 and CMake 3.31.6, and `adb`.

## Build and install

A release that carries the app has it as `iclforge-hearth-android-<version>.apk`. Install it with
`adb install -r`. To build it:

```sh
export VCPKG_ROOT=/path/to/vcpkg
cd apps/hearth/android
./gradlew :app:assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

The first build compiles the native libraries' dependencies, which takes about 25 minutes; vcpkg's
cache keeps them for the next. The
[app's README](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/hearth/android/README.md)
has the build's details and its tests.

## Pair and play

![The idle screen of a sink with a pairing code: the sink's name, its address and port, and the six-digit code large in the accent colour](screenshots/android-status-idle-code.png)

*The idle screen with the code a server asked for.*

1. **Start the app on the box.** The screen shows the sink's name, `Hearth on <the box's name>`,
   with its address and port, and says it is not paired yet.
2. **Pair it from Hearth.** On the desktop player's [Network page](desktop-player.md#network),
   select the sink and press **Pair with this computer**. The TV shows a six-digit code; type it
   into Hearth. A server that asks for the code as a QR is shown one beside the name.
3. **Put it in a group.** A paired sink is not played to until it is in a group, and the idle
   screen says so until its first stream: on the Network page, create a group with this sink in it.
   A group of one plays to a single sink.
4. **Play.** Choose the group in Hearth's [output picker](desktop-player.md#where-it-plays) and
   play a file.

![The idle screen of a paired sink that has not played yet: "To play, add this sink to a group on Hearth's Network page"](screenshots/android-idle-first-run.png)

*A paired sink before its first stream.*

![The idle screen with the pairing code drawn as a QR on a light card at the right, with the token under it](screenshots/android-idle-qr.png)

*The pairing code as a QR.*

## What it plays

| Hearth sends | What happens |
|---|---|
| AC-3, E-AC-3 or TrueHD, and the HDMI route takes the format | Passed to the receiver as IEC 61937 bursts, each in the time slot it is due in. The receiver decodes it, and its display names the format |
| AC-3, E-AC-3 or TrueHD, and the route refuses the format | Decoded by the app, with any objects placed on the speakers |
| AC-4 | Decoded by the app. No receiver here has decoded AC-4 over this route |
| PCM, FLAC or Opus | Played by the app |
| A karaoke stream, when a choice of vocals is set in Hearth | Decoded by the app, because a receiver plays every vocal in the stream |

What the app decodes is rendered to the PCM the HDMI route takes: 7.1, 5.1 or stereo. The app reads
the route when no stream plays, and tells each server when the server connects. PCM wider than stereo
is sent to the HDMI output with 16 bits.

A choice of vocals that is made while a stream passes through moves that stream to the decoder. There
is a short gap while Android opens the other output. The next stream goes to the receiver again if the
choice has been taken away.

While a stream plays, the foot of the screen names its format and how it leaves the sink, for
example "Dolby Digital 5.1 · Passing through" or "Dolby Digital 5.1 · Decoded here".

## The lyric screen

![The lyric screen: the words already sung in the accent colour, the word being sung filling from the left and underlined, the rest of the line muted](screenshots/android-lyric-singing.png)

*A line being sung.*

When Hearth plays a karaoke item that has a lyrics file, it sends the sink the words and where the
sound is in them, and the sink follows them on its own clock. The screen shows the line before, the
line being sung with the colour running through it word by word, and the lines to come. A duet's
lines carry each singer's name, an instrumental break counts in with four dots, and a line in
Hebrew, Yiddish or Arabic runs right to left. A file timed by line and not by word is shown a line
at a time, and a file with no times is shown as text to scroll.

An item with no lyrics is named in the header by what Hearth says is playing, with its position
and length.

![The lyric screen for a duet: each line carries its singer's name, and the second vocal's lines are indented](screenshots/android-lyric-duet.png)

*A duet.*

### The controls

![The controls sheet over the lyric screen: the lyric delay with minus and plus, the vocals row with Both, V1, V2 and None, and the text size S, M and L](screenshots/android-lyric-sheet-vocals.png)

*The controls sheet, opened with the remote's centre button.*

The remote's centre button opens a sheet over the foot of the screen. The four directions move the
focus, the centre presses, **Back** closes it, and it closes itself after eight seconds.

- **Lyric delay**: shows the words later or sooner, in steps of 50 ms up to a second either way.
  With the sheet closed, left and right nudge it.
- **Vocals**: Both, V1, V2 or None, while a stream plays. This asks Hearth for that choice, and Hearth
  decides. When Hearth agrees, every sink of the group that decodes follows it, and this app decodes
  the stream to do so.
- **Text size**: S, M or L.

The delay and the text size are kept.

## When something needs attention

| Screen | When | What it says |
|---|---|---|
| **Starting** | The sink is not up, or the box has no network address | The name, what it is waiting for, and what to check |
| **Idle** | Nothing is playing | The name, the address, who it is paired with, a pairing code when a server has asked for one, and the formats the route passes through, or that the app decodes every format |
| **Attention** | The sink did not start, the receiver would not take a stream, or the HDMI link dropped and did not come back within 20 seconds | One sentence of what happened and what to do; over a lyric it is a banner at the foot |

![An attention banner at the foot of the lyric screen, with the line being sung dimmed above it](screenshots/android-status-attention.png)

*An attention banner over a lyric.*

After two minutes with nothing changing on the screen, it dims and moves slowly, to spare an OLED
panel. Any key brings it back.

## What has been run

On 2026-10-12 an NVIDIA Shield TV (2019) on an Onkyo TX-RZ740 played two programmes sent by
`hearth-testserver`, the development server, with the receiver queried for what it was decoding:

| Programme | The receiver said | Bursts played | Underruns |
|---|---|---|---|
| AC-3 5.1, 448 kbit/s, 121 s | Dolby Audio - DD, 48 kHz, 5.1 ch | 3,790 of 3,792 | 0 |
| E-AC-3 5.1, 256 kbit/s, 121 s | Dolby Audio - DD+, 48 kHz, 5.1 ch | 3,792 of 3,792 | 0 |

On 2026-11-04 a Shield Pro was sent stereo 48 kHz TrueHD for 40 seconds, and the same receiver
reported TrueHD.

Not run: decoding on the device and PCM, FLAC or Opus on a TV box, the desktop window playing to the
box (the runs used the test server), an Atmos stream, another receiver, and a phone scanning the QR. The
[app's README](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/hearth/android/README.md#a-run-on-a-shield-and-a-receiver-phase-1e)
has the runs in full, with what a dropped HDMI link costs.

## What it does not do

- **Send AC-4 to a receiver.** The app decodes it.
- **Render to more speakers than 7.1.** Android's HDMI output takes no wider PCM here, so height
  objects are placed on the 7.1 bed. A receiver that takes the bitstream does its own rendering.
- **Take a microphone.** The microphone and the pitch score are in the
  [desktop player](../karaoke/index.md#sing-into-a-microphone).
- **Come from an app store.** It is installed with `adb`.
