# Inspect objects

This dialog opens an **encoded** `.ec3` file and shows the Dolby Atmos data that the decoder gets from it. It shows the object
metadata (OAMD), and plays the audio of each object (JOC). It also opens [AC-4 files](#ac-4). To make objects, use the
[Objects tab](objects-and-motion.md).

## Opening it

Click **Inspect objects…** in the header. You can do this at any time, because the dialog does not use the source in the workbench.

Click **Choose file…** and select a file. The file dialog has filters for `*.ac3`/`*.ec3`, `*.ac4`, **Containers**
(`*.mkv *.webm *.mp4 *.m4a *.mov *.ts *.m2ts`) and **All files**. Forge reads the contents of the file, and does not use its
extension. The decode starts immediately.

Forge refuses these files and tells you why:

- An AC-3 file without E-AC-3 substreams, because only E-AC-3 can carry objects.
- An E-AC-3 file without OAMD.

Forge can read an AC-3 core with E-AC-3 dependent substreams (A/52 §E2.3.1.2, the 7.1 form of Blu-ray). The objects are in
the dependent substream. If a stream has more than one programme, the dialog shows the objects of the first one.

## The report

After the decode, the dialog shows:

- **A summary line**: the codec, the objects, the sample rate, the number of frames and the duration. For example,
  `E-AC-3 · 3 dynamic object(s) + LFE · 48000 Hz · 62 frame(s) · 1.98 s`.
- **A time bar** with **Play** and **Pause**. It goes through each access unit that has OAMD. The dialog shows the decoded positions
  of that frame, and does not calculate positions between the frames.
- **The room, in plan and elevation**. These are the same views, with the same coordinates, as on the
  [Objects tab](objects-and-motion.md): `x` and `y` from 0 to 1, and `z` from −1 to 1 (§4.2.1). Each object is a dot with a number. You
  cannot move the dots.
- **The object list**, with a row for each dynamic object. It shows `x`, `y`, `z` and the gain (dB) for the current frame, and an
  **Audition** button.

## Audition

**Audition** plays the audio of one object on your usual output (`iclforge::audio::MonitorSink`). The object has a highlight in the
room. The button becomes **Stop**. If you do not stop it, the object plays to its end.

JOC makes this audio from parameters, so it is not the same as the original source. See
[Spatial audio & Dolby Atmos](../../library/spatial-and-atmos.md).

## AC-4

The dialog also opens a raw AC-4 file (`*.ac4`) or AC-4 in an MP4 file, and shows the results of `iclforge::ac4::Decoder`.

**Presentations** lists the presentations from the table of contents. Each one has its channels, its language and its
`presentation_id`. A mark shows the one that the decoder selects when there is no preference. Below the list is the number of bed
objects and dynamic objects in that presentation.

- A presentation with object audio shows its objects in the room and in the list, for each frame, from the Annex F properties. A bed
  object has the name of its speaker.
- A presentation with channels only has no objects to show.

You cannot export from this dialog. To write a WAV file for each object, use **Export objects…** in [Open stream](open-stream.md).

The dialog also reads the AC-4 files that Forge makes, from the Objects tab or with `forge atmos-encode … codec=ac4`.

## What it does not do

The dialog does not use or change the encode in the workbench. To open the file of a completed run directly, use **More… > Inspect
objects** on the run. See [Open stream](open-stream.md#from-a-finished-run).
