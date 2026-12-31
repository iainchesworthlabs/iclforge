# Live capture & session

A live session captures audio, encodes it, and sends it to a file, a monitor output or a receiver. It is the GUI version of [`forge live`](../cli/commands.md#live-hardware).

## Starting a capture

First, set the [Input block](loading-a-source.md#01-input) to **Live capture** and select a maximum of two devices. In that block, there are two quick functions that use only the first device:

- **Monitor** starts a session that writes no file. Use it to examine the signal.
- **Record…** writes the capture to a file.

For a session with a file or a receiver, use the **Live session** tab:

1. Select a **Receiver**, or `No passthrough`.
2. Set **Monitor** to on or off. The default is on.
3. To write a file, set **Also write the take to disk** to on. You can then also select a **Raw-WAV safety copy**. See [Take durability](#take-durability).
4. Click **Start session**. If you write a file, Forge asks for its name first.

![The idle Live session card — receiver, monitor, write-to-disk and the highlighted Start session
button](screenshots/live-session-idle.png)

During the session, the card shows **Stop session** and the RUNNING, FRAMES and DROPPED counters. You cannot change the file option until the session stops.

### The VBR warning

A live session always uses a constant bit rate, because the bursts for a receiver (IEC 61937) have a fixed size. Thus [Rate mode](format-and-channels.md#rate-mode-constant-or-variable) does not appear with a live source. If you selected VBR before, a note on the card tells
you that Forge does not use it:

![The live-session VBR warning, now on the Live session tab's own
card](screenshots/live-session-vbr-note.png)

!!! note "No screenshot of an active session here"
    A picture of a session needs a live recording from a microphone. The text on this page about a session that runs comes from the code.

### AC-4

If the codec on the [Format tab](format-and-channels.md#ac-4) is AC-4, a live session and **Record…** encode AC-4 in mono, stereo, 5.0 or 5.1. **Monitor** decodes that AC-4 and plays it.

These rules apply:

- **The settings.** Forge uses the DRC profile of the AC-4 tab, and a dialnorm in full dB (1 to 31). It refuses the other settings of the tab before the session starts, and gives their names. `forge live` and `forge record` have no option for them.
- **Objects.** An object session writes AC-4 objects, without a bed. The AC-4 tab sets the coding, A-JOC or direct. **Monitor** plays the objects of the stream in 5.1. The meters show the 5.1 bed that the receiver gets. **Record…** writes channels only.
- **The file.** It can be a raw `.ac4`, an MPEG-TS, a folder with fragmented MP4, or an IEC 61937 WAV. **Record…** can also write an MP4. Forge refuses Matroska, which has no codec ID for AC-4.
- **The receiver.** It gets a parallel AC-3 stream with the channels of the bed. In an object session, it gets the objects as E-AC-3 if it accepts that. We found no receiver that accepts AC-4. See [Live & hardware](../cli/commands.md#live-hardware).

### TrueHD

Set **TrueHD (lossless)** to on in the **Live session** card. A live session and **Record…** then keep each sample of the device, at 24 bits.

These rules apply:

- **The settings.** The codec, the layout, the bit rate and the metadata of the page do not apply. The take has the channels of the device, from one to eight, at 44.1 or 48 kHz. With two devices, the file has only the channels of the master. An encode of a file does not change.
- **Objects.** Forge refuses them in a TrueHD take. To encode TrueHD with objects, use [`forge truehd-atmos`](../cli/commands.md).
- **The file.** It can be a raw `.thd`, Matroska, an MPEG-TS with the Blu-ray profile, or a WAV with IEC 61937 bursts (MAT). Forge refuses MP4 and fragmented MP4.
- **The receiver.** It gets the TrueHD stream in MAT bursts if its output accepts them. If not, it gets a parallel AC-3 stream at 640 kbps: mono, stereo or 5.1. The meters show the channels of this stream. There is no recorded run with a receiver.
- **The delay.** The encoder keeps 107 ms of audio at 48 kHz before it gives a part of the stream. **Monitor** decodes the stream, so it has this delay too.

## Two-device capture: clock-master model

The maximum is **two** devices. The first one in the list is the **master**, and the second one is the **slave**.

**The clocks.** The master controls the timing of the session. The two devices have no common clock, so the slave slowly becomes too early or too late. Forge corrects this by resampling the slave. The Live session tab shows the measured correction, for example
`slave −18 ppm`.

**The channels.** The channels of the slave come after those of the master: `Ch 1`… for the master, and `Dev2 Ch 1`… for the slave. In an Atmos session, you can connect each channel of the two devices to an object. In a session without objects, **only the master goes to the
bed**, because two devices together have no known speaker layout. Forge still captures the slave and shows its correction.

**Failures.** If Forge cannot open the slave, the session continues with the master only. If one of the devices gives no audio for three seconds, the session stops, and the message gives the name of the device.

The selection of the slave stays when you [change the layout](#switching-layout-mid-session). On the command line, use `capture2=<index>`. See [CLI options and grammars](../cli/metadata-options.md#capture2).

For developers, the correction has two parts (`libs/audio/include/iclforge/audio/resampler.hpp`). They do not allocate memory:

- **`iclforge::audio::ClockDriftEstimator`** calculates the ratio. It keeps the FIFO of the slave at one frame period. It is a proportional controller with a one-pole filter, so that the ratio changes in small steps. `ratio()` includes the nominal conversion
  (`master_rate / slave_rate`), and `drift_ppm()` is only the correction.
- **`iclforge::audio::DriftResampler`** resamples with linear interpolation. For a drift of tens of ppm, its error is much lower than the error of the codec. For a conversion from 44.1 to 48 kHz, it loses some accuracy at high frequencies.

For each frame period, the worker waits for the master, reads the available audio of the slave, and resamples exactly `kSamplesPerFrame` frames.

## The Live session tab

This tab appears when the live source is selected, in Advanced and Expert. It has these parts.

**The reconnection message** appears while the receiver locks to a new format, for example *"Renegotiating with Denon AVR-X3800H."* You lose one second of audio, more or less. **Skip** closes the message.

**The chain** shows three stages:

1. **Capture**: the device, with `2 ch · 48 000 Hz`.
2. **Live encode**: the format that you selected.
3. **Receiver leg — IEC 61937**: the format that the receiver gets.

**A message about the receiver leg** appears when the receiver gets less than the encode:

| Condition | What the receiver gets |
|---|---|
| Object mode, and the receiver accepts E-AC-3 | the 5.1 bed only |
| Object mode, and the receiver accepts only AC-3 | an AC-3 version of the bed ([parallel downmix](#parallel-downmix-receiver-leg)) |
| A layout larger than 5.1, and the receiver accepts only AC-3 | a 5.1 downmix |
| Forge could not open the receiver | nothing. The message gives the reason |

**The Live room** is for Atmos sessions. Drag an object to move it immediately. See [below](#objects-in-a-live-session).

**The Layout control** changes the layout during a session. See [Switching layout mid-session](#switching-layout-mid-session).

**The receiver report** shows **Format**, **Input**, Lock, Underruns and Monitor. The first two show the actual stream to the receiver, for example `DOLBY DIGITAL PLUS`, or `DOLBY DIGITAL` and `5.1` for a parallel downmix.

A session with a file or a receiver also has an item in the [run strip](index.md#the-run-strip). A session with only a monitor does not.

### Objects in a live session

When the session starts, Forge sets the number of object slots. It is the number of captured channels, with a minimum of 8 and a maximum of 15. You cannot change it during the session. At the start, slot *i* gets capture channel *i*.

You can change the channel of a slot at any time:

- **Add** connects a channel to the next free slot.
- **Reassign selected** changes the channel of the selected object.
- **Silence selected** disconnects the channel.

**OBJECTS IN THIS SESSION** shows the number, for example `N of M slots live`.

The table adjacent to the room shows x, y, z and the latency of the selected object. At first, the latency is an estimate of two frames (`~N ms est.`). After one second with the monitor on, it is a measurement from the capture to the monitor (`~N ms measured`).

## Live position input

In object mode, a different program or a device can move the objects. Select the source in the **Move objects with** list before you start the session:

| Source | Controls |
|---|---|
| **the mouse** (the default) | None |
| **OSC** | **port** is the UDP port. The default is 9000. **any interface** accepts messages from other computers. The default is off, so Forge accepts messages only from this computer. |
| **MIDI**, **a game controller** | A list of the connected devices. If you connect one later, click **Look again**. |

A change during a session has no effect until the next session. If the port is in use or the device is not there, Forge refuses the session and tells you why.

During the session, the **POSITIONS** counter shows the updates and the ignored messages. For a game controller, it shows the selected object and the updates. If the MIDI port or the controller disconnects, it shows `device unplugged`.

An object that the source controls is grey in the Live room, and you cannot drag it. You can drag the other objects. To give an object back to manual control, do one of these:

- Send `/object/<n>/release` (OSC).
- Send controller 121 (MIDI).
- Push the B (circle) button of the game controller.

The [command-line page](../cli/commands.md#live-hardware) gives the OSC addresses (`/object/<n>/xyz|gain|lfe|release`), the MIDI controllers and the functions of the game controller. It also gives the `positions=` grammar and the security note. They are the same for the window.

## Take durability

Forge writes the file during the session, and does not keep the full recording in memory. If the program stops suddenly, you keep the audio until that time. Forge opens the file or the folder before the session starts, so you know immediately if the path is incorrect.

- **Elementary stream** (`.ac3` / `.ec3`): Forge writes each frame.
- **Matroska** (`.mkv`): Forge writes one cluster each second, more or less. The file has no duration, and its segment has an unknown size, as is usual for a live Matroska file (`iclforge::containers::matroska::Writer`).
- **Fragmented MP4/CMAF**: Forge writes a folder with one segment for each 48 access units (1.5 s), named `segment<N>.m4s`. It also updates `audio.m3u8`, `master.m3u8` and `manifest.mpd` each time (`iclforge::containers::mp4::FragmentWriter`).

A server can use the CMAF folder during the session. The playlists have no `#EXT-X-ENDLIST`, and the MPD has `type="dynamic"`. When you stop, Forge writes the last segment and changes them to their final form. `init.mp4` appears with the first frame, because its `dac3` or `dec3` box comes from
the bitstream.

Forge writes the first two types to the disk each second, more or less.

**S/PDIF, MP4 and MPEG-TS** are not possible in an AC-3 or E-AC-3 live session of the window. If you select one of these, Forge writes the elementary stream. MP4 cannot operate this way, because it needs the position of each frame at the end. For S/PDIF and MPEG-TS, use **Record…**, or `forge live` with
`container=spdif` or `container=ts`. In the code, `EncoderController::openLiveOutputWriters` has only the Matroska and CMAF writers.

**Raw-WAV safety copy** also writes the captured PCM to a `.raw.wav` file, before the routing and the encode. It is available only if you write the take to disk. For CMAF, the file is adjacent to the folder. Forge updates the size in the WAV header each second, so that other programs can read the file after a sudden
stop. You can lose the last part of a second (`iclforge::ac3::io::WavStreamWriter`).

## Device-drop detection

If a device gives no audio for three seconds, the session stops with an error (`iclforge::audio::SilenceWatchdog`). The message gives the name of the device:

<!-- ste-off -->

> "Microphone (Logitech StreamCam)" stopped delivering audio - the capture device may have been
> disconnected. Wrote 212 frames before it went quiet.

<!-- ste-on -->

The message has a **Choose another device** button. The run has the status `failed` and its frame count. A session with only a monitor has no run, so you see only the status line.

## Receiver hot-swap

You can change the **Receiver** during a session. The capture and the encode continue, and only the receiver output stops for a short time. The reconnection message appears, and you lose one second of audio, more or less. If the new receiver refuses the format, Forge tells you why.

This is different from [a change of the layout](#switching-layout-mid-session), which starts a new session.

## Parallel downmix receiver leg

Some receivers accept AC-3 but not E-AC-3. For such a receiver, Forge makes a second encode: a 5.1 AC-3 stream, adjacent to the main one. The file and the meters still have the full format.

**When it operates.** All these conditions must be true:

- You selected a receiver.
- The session needs E-AC-3, because it has objects or a layout larger than 5.1.
- The receiver accepts AC-3 but not E-AC-3.

If the receiver accepts neither, Forge refuses it.

**What it contains.** All the layouts here have a 5.1 bed, and Forge already calculates that bed for the main encode, with `cmixlev` and `surmixlev`. The second encoder uses the same channels. Its bit rate is that of the session, or the nearest lower rate in Table 5.18, with a maximum of 640 kbps.

The label is `Dolby Digital · 5.1 · <name>`. There is only one receiver output in a session. If you change the receiver, Forge decides again if the second encode is necessary.

## Switching layout mid-session

The **Layout — switching re-locks the receiver** card has the presets 5.1, 7.1, 5.1.4 and 7.1.4. The presets on the Format tab do the same during a session. A new layout *stops the session and starts a new one* with the same devices and receiver.

A dot on a layout means that this receiver gets a 5.1 downmix of it, for example: *"Dotted layouts encode and meter fully — Denon AVR-X3800H bitstreams Dolby Digital only, so this receiver hears a 5.1 downmix of them."*

You cannot change the layout in these conditions:

- in object mode, because the bed is always 5.1
- in a TrueHD session, because it has the channels of the device
- when you write a file, because a new session would replace it.

## The command line

`forge record` and `forge live` have these functions too, with the same code where possible:

| Function | Command-line option |
|---|---|
| Layouts and E-AC-3 | [`layout=` and `codec=`](../cli/metadata-options.md#layout-and-codec) |
| Containers, with the same [durability](#take-durability) | [`container=raw\|mkv\|ts\|spdif\|fmp4`](../cli/metadata-options.md#container) |
| [Device-drop detection](#device-drop-detection) | `watchdog=<seconds>` (the default is 3, and `0` sets it to off) |
| Object slots | `live mode=atmos objects=<N>`, with `map=` |
| [Parallel downmix](#parallel-downmix-receiver-leg) | automatic. `downmix=off` stops it |
| Two devices | `capture2=<index>` |

**Only the window** can change the receiver during a session, and show the measured latency.

## Next

This is the last page about the usual work in the window. Go to [Concepts](../../concepts/index.md) for the standards, or to [Library](../../library/index.md) to use `iclforge::ac3` in your program.
