# The signal path

Crucible uses **two** audio devices. If you confuse them, you usually get no sound or double sound. This page
explains the two devices.

## Three stations

```
    applications play to  →  Crucible  →  you hear it on
      the silent device                    a receiver, a TV,
      (nobody hears it)                    headphones, speakers
```

**Station 1 is where the applications play.** It must be a device that you cannot hear. Crucible taps each
application there. If the device is a real one, you hear each application directly *and* through Crucible.

**Station 2 is Crucible.** It puts each application at the position that you set, and encodes the room as one
stream.

**Station 3 is what you hear.** It is one endpoint: a receiver on HDMI, a TV, headphones or speakers. Only this
station makes sound.

The window shows the three stations. If a station is not correct, the window shows a warning and one button to
correct it.

## Why it is two devices and not one

The tap of an application does not mute it. On Windows and Linux, the sound of an application goes to the default
output, with or without a tap. Thus the applications must play to a silent device, and Crucible must use a
*different* device for its output.

For this reason, Crucible changes your default output. It sets the previous one again when it quits.

## How the stations differ per platform

### Windows

Station 1 is the **"Crucible Silent Output" driver** (`IclForgeNullSink`), a virtual device that discards its
input. Crucible can make it the default output, and sets the previous default output again when it quits.

The driver is test-signed, so Windows loads it only if test signing is on. Until Microsoft attestation signs the
driver, a normal computer has no silent device. The Settings page tells you this.

### Linux

Station 1 is a PipeWire node with the name **"Crucible (silent)"**. Crucible makes it, and it goes away when
Crucible quits. You install nothing, and you do not need a password.

Crucible makes it the default sink through the `default.audio.sink` metadata of PipeWire. This is the same key
that `wpctl set-default` writes. When Crucible quits, it sets the previous default sink again.

### macOS

**There is no silent device.** A macOS process tap can mute an application when it captures it. Thus Crucible does
not change the default output.

The window still draws station 1, and its button is disabled. The text of the station tells you that there is
nothing to install, and that macOS mutes each application at the tap. The source and the Qt Quick tests
show this, but there is no recorded run on a Mac.

## What the mode line means

Station 3 shows the mode that Crucible selected, and the reason:

| Mode | When Crucible selects it | What your positions become |
|---|---|---|
| **Atmos** (E-AC-3 JOC) | an endpoint accepts E-AC-3 exclusively **and** there is a signing key | objects |
| **DD+ 5.1** | the same, but there is no signing key | panned into the bed |
| **DD 5.1** (AC-3) | an endpoint accepts AC-3 but not E-AC-3 | panned into the bed |
| **TrueHD 5.1** | only when you pin it, and an endpoint accepts TrueHD as a bitstream | panned into the bed, lossless from 24-bit values, no objects |
| **PCM surround** | an endpoint has 6 or 8 channels and no bitstream format | encoded, then decoded and rendered |
| **Headphones** | spatial sound is on for the endpoint, and there is a signing key | objects that go to the renderer of the operating system |
| **Stereo** | none of the modes above is possible | encoded, then decoded and folded to stereo |

Crucible tries the modes in the order of the table and uses the first one that an endpoint can carry. It does not
try TrueHD 5.1. It has no AC-4 mode.

You can **pin** a mode, so that Crucible does not change it. You can also **select the endpoint**. If you pin a mode
that no endpoint can carry, Crucible uses its automatic selection and shows the reason.

**Without a signing key you get DD+ 5.1, not Atmos.** The positions pan, but the height has no effect. Some decoders
refuse an unsigned object container, so Crucible sends no object metadata.

**The Headphones mode is only for Windows.** It needs an object renderer in the operating system. Linux and macOS
do not have one that Crucible can use, so Crucible decodes the stream and folds it to stereo. The mode also needs
a signing key, because the decoder gets the objects only from a signed stream.

**TrueHD 5.1 is a mode that you must pin.** It has these properties:

- It sends the same 5.1 bed as DD+ 5.1, with no objects, also when there is a key. MAT bursts carry the stream.
- It is lossless from 24-bit integers. The mix of Crucible has floating-point values. Crucible rounds them to the nearest
  24-bit value, and to the even value if two are equally near. The stream decodes to exactly those values.
- MAT needs eight channels at 192 kHz. ALSA can carry it. PipeWire can carry it on a sink that has TrueHD in its
  list of codecs. WASAPI can carry it on an endpoint that accepts the MAT 1.0 format of Microsoft in exclusive
  mode.
- Its LFE channel is the sum, at unity gain, of the LFE channels of the 5.1 and 7.1 applications in the bed. If
  no application in the bed has an LFE channel, it is silent. Crucible discards the LFE of an object.
  (`AtmosEncoder::encode_frame` gets this sum in its `lfe` span.)

!!! warning "On macOS, decrease the volume before you pin TrueHD 5.1"
    Core Audio has no TrueHD format. Crucible thus accepts an output that has eight channels of 16-bit linear PCM
    at the necessary rate. Apple does not document this use. The receiver can read the link as eight-channel PCM
    and play the bursts as loud noise.

The tests of the engine compare the TrueHD stream bit for bit on simulated devices. There is no recorded playback
on a receiver. Thus we do not know if an endpoint accepts the stream, or if a receiver locks on it.

## What the TrueHD mode costs

This section is about the pinned TrueHD 5.1 mode only.

**The start is later.** Crucible collects a minimum of 150 ms of audio (eight bursts) before it sends the first
burst. After that, it sends each burst when it is ready. This start delay occurs each time that you change to the
mode, the engine restarts, or the endpoint changes. On a Windows desktop, the first bursts went out at 334 ms, and
at 147 ms without this stock.

**Why the stock is necessary.** The encoder holds a restart interval of 128 access units (107 ms). It also holds 90
more access units (75 ms), because their times come from the units after them. It then releases five or six bursts
at once (100 or 120 ms of audio), every third or fourth frame (96 or 128 ms). Without a stock, the device
has almost no audio when the next batch comes, and a late batch makes a gap in the stream.

The hidden test `[truehd_headroom]` sends the bursts, at the speed of real time, to a model of a device. The model
plays one burst each 20 ms. These are the results of three runs on each computer:

| Computer | Without the stock | With the stock |
|---|---|---|
| Windows desktop | a gap of 70 to 90 ms at the start, then one gap of 5 ms or less | no recorded value |
| Raspberry Pi 4B | five or six gaps in each run, the longest 75 to 76 ms. One to three of them were after the first second | no gap. The sink had a minimum of 73, 107 and 107 ms of audio after the first second |

This is a model, and not a measurement of a device. A test with a receiver must show if 150 ms is more than
necessary. The test `truehd leg: the pre-roll leaves the device no gap at the pace the engine feeds it` examines the
same condition in each build. It fails if there is a gap, or if there is less than 60 ms of audio at any time.

The stock is in the output stage of Crucible, above the sink, so it is the same on PipeWire, ALSA and WASAPI. It
does not change the other modes. To send each burst immediately, set `OutputStageConfig::truehd_prefill_ms` to 0.

**The processor load is not even.** Most frames cost almost nothing, and one frame in three carries the full
encode. The hidden test `[truehd_cost]` measures it in a Release build, with the 5.1 programme material of the
repository and frames of 1,536 samples (32 ms):

| Computer | Mean | Median | Worst frame |
|---|---|---|---|
| Windows desktop | 2.3 ms | no recorded value | 10 ms |
| Raspberry Pi 4B (4 cores, 1.8 GB, Debian 13, GCC 14) | 9.2 ms | 0.11 ms | 36.5 ms |

On the Raspberry Pi, the mean is 29 % of one core. The worst frame is longer than the 32 ms of a frame, but the two
frames after it cost almost nothing. The taps set the speed of the engine, not the encoder, so this delays one batch
by some milliseconds and does not lose audio. There is no recorded run with live taps on the Raspberry Pi.

## The Signal path page

![The Signal path page: the three stations, what you hear it as, and the endpoint table with Hear it here](screenshots/crucible-signal-path.png)

*The page on a computer with one output and no silent device.*

The page has five blocks.

| Block | What it contains |
|---|---|
| **01 SIGNAL PATH** | the two devices, in one paragraph |
| **02 WHAT YOU HEAR IT AS** | the mode and the reason, and the **Pin** list: Automatic, Atmos, Dolby Digital Plus 5.1, Dolby Digital 5.1, TrueHD 5.1, PCM surround, Headphones (if the operating system has a renderer) and Stereo |
| **03 ENDPOINTS** | the result of the last probe for each endpoint. It gives the bitstream formats (E-AC-3, AC-3, TrueHD), the number of PCM channels, and the spatial sound setting. **Hear it here** selects that endpoint. **Automatic** lets Crucible select. **Send applications here** makes it the default output |
| **04 WHERE APPLICATIONS PLAY** | the default output, the button that changes it to the silent device or sets the previous one, **Open Sound settings**, and **Re-probe** |
| **05 CODEC PATH** | **Bypass the codec on headphones and PCM**. When it is off, headphones, PCM and stereo play a decode of the E-AC-3 stream. When it is on, headphones render the objects of the engine, and PCM and stereo use its 5.1 bed |

Crucible probes the endpoints again each time that a device changes. If an output device goes away and comes back,
the next probe finds it, and Crucible starts the output again. **Re-probe** does this immediately.

## The one rule that is not obvious

You can probe an endpoint safely. **You cannot always open one safely.**

Crucible can ask an endpoint at any time if it accepts a format. But on Windows, you cannot open an endpoint
exclusively while other applications play to it. Windows refuses, and it also makes their streams invalid. The
applications stop, and the taps then give silence.

Thus, on each platform, Crucible uses a bitstream mode only on an endpoint that is not the default output. First the
default output must change to the silent device. If Crucible does not use your receiver, an application possibly
still plays to it.

## Nothing is tapped until there is somewhere to play

Crucible opens no tap while station 3 has no endpoint. If the endpoint goes away, Crucible releases all its taps.
This condition also occurs for a short time at the start, because the first probe is not complete.

On Windows and Linux, a tap does not change what you hear. On macOS it does, because the tap mutes the application.
If a tap was open without an endpoint, you would hear nothing. Thus, if Crucible finds no output on a Mac, your
applications continue to play to your speakers.
