# Loading a source

The left rail, "the signal", shows the audio that comes in. It has three blocks with numbers, and you always see them.

## 01 · Input

Use the **File / Live capture** selector to choose between files and audio devices. The two give the encoder the same thing: a list of
sources, with channels that go to the output layout.

### File

Click **Choose WAV…** to load a file. You can also drag a WAV file onto any part of the window. Each source has a row with these items:

- the name, the number of channels and the duration
- the use of its channels, for example `feeds the bed`, `2 objects · 4 to the bed` or `unassigned`
- a **Start offset** field
- a small level meter
- a **Remove** button.

Below the list is a total, for example `RATE 48 000 · SOURCES 2 · 8 ch · LENGTH 0:02`:

![A 6-channel WAV loaded, guided tier](screenshots/loading-a-source-loaded.png)

**Encoded files.** An `.ac3` or `.ec3` file does not become a source. If you drag one onto the window, it opens in the
[stream player](open-stream.md). `forge-gui` obeys the same rule for a file on its command line (`forge-gui recording.wav`,
`forge-gui mix.ec3`). It uses the extension of the file, and reads an `.ac4` file as a WAV source and refuses it. To open an `.ac4` file,
use **Open stream…**.

Forge does not open when you double-click an `.ac3` or `.ec3` file, because [Hearth](../../hearth/index.md) opens these files. The
[window overview](index.md#first-run) gives the details for each platform.

**The output layout.** You select the layout on the [Format tab](format-and-channels.md), and it can be different from the source. When you
load a file, Forge sets a first layout:

- If the WAV file states its speakers (a `WAVE_FORMAT_EXTENSIBLE` channel mask), Forge selects that bed. For example, a file with front left,
  front right and back centre gives a 2/1 bed. `forge decode` writes a mask for three channels or more.
- If the file does not state its speakers, Forge uses the number of channels.

If the source has fewer channels than the layout, the other channels are silent. If it has more, Forge folds it down (§7.8) with the downmix
levels on the [Metadata tab](metadata.md). This applies only when there is one source.

**The level meter** on a file row shows the peak and the RMS of the full file, for all its channels together. It does not change with the
layout. The meters in **02 · Levels** show the channels of the output. A live source has no level meter here.

**Start offset** adds silence before a source, in seconds. All the channels of the source move together. It is the same as the `offset=` token
of `forge` ([CLI options and grammars](../cli/metadata-options.md)). The Objects tab shows the same offset as a band that you can drag
([Objects & motion](objects-and-motion.md#per-source-offsets-and-keyframe-timing)). `LENGTH` includes the offsets.

**+ Add files…** adds more sources. If the sample rate of a source is different from that of the first one, Forge resamples it with a
high-quality windowed-sinc filter. The row then shows a label such as `44.1→48 k`. If AC-3 does not permit the rate of the first source, Forge
refuses to add a file.

With two or more sources, there is no automatic fold-down. You must give each channel a destination in the
[assignment table](source-assignment.md). Click **Assign** to go there.

### Live capture

The list shows the devices that you selected, with the name, `N ch · 48 000 Hz` and a **Remove** button. Click **Add input…** to select a
microphone, or the loopback of a playback device. The default device of the system has the mark `[default]`. **The maximum is two devices.**
**Refresh** reads the devices of the system again.

The first device is the **master**, and it controls the timing of the session. The second device is the **slave**. Forge resamples it to agree
with the clock of the master. See [Two-device capture](live-session.md#two-device-capture-clock-master-model).

You can start here in two ways. The two use only the master:

- **Monitor** starts a session that writes no file. The meters and the soundfield show the signal after the encode and the decode. A
  `monitoring 12.4 s` line shows the time, and the button becomes **Stop**.
- **Record…** writes the capture to a file. The file goes to the output folder, with a name that includes the time. The status line shows
  where it is. A [setting](index.md#settings) can make Forge ask for a name first.

To use a receiver, or to use a receiver and a file together, go to the [Live session tab](live-session.md).

A live source has the same format, layout and metadata controls as a file. With two devices, only the channels of the master go to the bed. The
channels of the two devices can go to the objects in a live Atmos session.

!!! note "Platform backend"
    Live capture needs the audio backend of the platform: WASAPI on Windows, Core Audio on macOS, or ALSA on Linux. If the build has no
    backend, the block tells you. The [platform notes](../../platforms/index.md) show what has a test on real hardware.

## 02 · Levels

There is one meter for each **coded** channel of the output, in the order of A/52 Table 5.8 and Annex E. The scale is from −60 to 0 dB, and the
heading is the name of the layout:

![7.1.4 plan fed by a 6-channel source, after a run](screenshots/channel-levels-live.png)

**The meters show the output, not the file.** When you load a source, Forge renders it through the layout and the
[assignments](source-assignment.md). It then shows the peak and the RMS of the full programme for each channel. If you change the layout or an
assignment, the meters change. A channel without a source is dim and shows `-∞`. The line below the meters gives the number of channels with a
source, for example `8 of 12 coded channels fed by the assignments.`

**Coded / Rendered** selects the channels that you see. **Coded** shows each channel in the stream. **Rendered** shows only the channels that a
receiver plays. The two are different if a dependent substream replaces part of the bed (§E3.8.2), and in object mode.

During a run, a red dot and the word **live** appear, and the meters change 30 times each second. After the run, they show the exact peak and RMS
of the file.

**CLIP** stays on after a channel clips. To clear one channel, click it. When you start an encode, a recording, a live session or a preview,
Forge clears all of them.

## 03 · Soundfield

This block shows the speaker positions from above: **Ear level**, and **Ceiling** if the layout has height channels. Each position has a dot at its
correct angle:

- A **solid** dot has a source. It becomes brighter with the level.
- A **hollow** dot is a silent channel in the stream.

The view also shows the energy vector of the sound. The LFE has no direction, so a line of text below the view tells you about it:
`one low-frequency channel · no direction`, or `two independent low-frequency channels` for 7.2.4.

For a `1+1` dual-mono bed, there are two programme cards and no soundfield. See [Dual mono](format-and-channels.md#dual-mono).

## Next

[Format & channels](format-and-channels.md): how to select the output format.
