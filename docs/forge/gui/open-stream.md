# Open stream

This dialog plays an **encoded** file: AC-3, E-AC-3, [AC-4](#ac-4), TrueHD or MLP. It does the same work as `forge monitor`, and it can
also export the decode, as `forge decode` does. It does not use the source in the workbench. To measure a stream, use
[QC a stream](qc.md). To see its Atmos metadata, use [Inspect objects](inspect-objects.md).

## Opening it

1. Click **Open stream…** in the header.
2. Click **Choose file…** and select a file. The file dialog has filters for `*.ac3`/`*.ec3`, `*.ac4`, `*.thd`/`*.mlp`, containers and **All files**.

The dialog also opens the first AC-3, E-AC-3, AC-4 or TrueHD track of a Matroska, MP4 or MPEG-TS file. For a
[protected file](../../concepts/protected-files.md), select your file of keys in **Settings** first.

Forge decodes an AC-3, E-AC-3 or AC-4 file immediately, and keeps the full decode in memory. You can continue to use the dialog during the
decode.

**TrueHD and MLP** are different, because the decode of a film can be 11 GB. Forge makes an index of the file, and decodes it in parts
while it plays. This uses only some megabytes. When you seek, the decode starts from the restart before that time. The meters show the
speakers of the best presentation. **Export decoded WAV** writes the same 24-bit WAV file as `forge decode`.

## The report

After the decode, the dialog shows:

- **A summary line**: the codec, the layout, the sample rate, the number of units and the duration. For example,
  `E-AC-3 · 3/2 + LFE · 48000 Hz · 62 frame(s) · 1.98 s`.
- **Play**, **Pause** and a time bar. The audio plays on your usual output (`iclforge::audio::MonitorSink`), not as a bitstream. To seek,
  drag the time bar.
- **Levels and soundfield**. These are the same [meters](loading-a-source.md#02-levels) and soundfield as in the workbench.
- **The picture of a karaoke disc**, if there is a `name.cdg` file with the name of the stream in the same folder (an "MP3+G" pair).

The picture is 300 by 216 pixels, and Forge draws it as large as possible in full steps, as
[Hearth](../../karaoke/index.md#a-cdg-disc) does. It follows the audio that you hear, also after a pause or a seek. The words are part of
the picture, so Forge cannot read them as text. If the file is not a CD+G file, the dialog tells you, and the stream continues.

For an Atmos stream, you hear **the 5.1 bed only**, as in `forge monitor`. To hear the objects, use **Export objects…** below or
[Inspect objects](inspect-objects.md).

An E-AC-3 stream can have more than one programme, for example a second language or an audio description. The dialog plays the first one.
The summary line shows which programme it is, and the others in the stream:
`E-AC-3 · 3/2 + LFE · 48000 Hz · 32 frame(s) · 1.02 s · programme 0 of 2 (0, 1)`. You cannot select a programme in this dialog. To get a
different one, use `forge decode out.ec3 commentary.wav programme=1`.

## AC-4

The dialog decodes a raw AC-4 file (`*.ac4`) with `iclforge::ac4::Decoder`, as `forge play` and Hearth do:

- The channels are in the WAV order that `forge decode` writes.
- The frames before the first I-frame are silent.
- If the layout changes in the stream, Forge refuses the file.

The summary line shows the channels as the stream codes them (`AC-4 · L R C LFE Ls Rs · 48000 Hz · …`).

For an AC-4 file, there is a **Presentation** list. The first item is the selection of the decoder. The other items are the presentations
from the table of contents, with their channels, language and `presentation_id`. If you select one, Forge decodes it, as
`forge play presentation=<n>` does. **Export objects…** appears if the presentation has A-JOC or direct-coded objects. **Export decoded
WAV…** writes the presentation that plays.

## Exporting

- **Export decoded WAV…** writes the full decode to a WAV file, as `forge decode` does.
- **Export objects…** writes one `object_NN.wav` file for each object into a folder, as the `objects_dir` argument of `forge decode` does.
  It is available for an Atmos stream, and for an AC-4 presentation with A-JOC or direct-coded objects.

**Encode TrueHD…** is also in this dialog. See [Encode TrueHD](truehd-encode.md).

## From a finished run

A completed run has a **More…** menu with **QC this run** and **Inspect objects**. They open [QC a stream](qc.md) or
[Inspect objects](inspect-objects.md) with the file of that run. There is no such item for this dialog. Use **Choose file…** to open the
file.

## What it does not do

The dialog does not use or change the encode in the workbench. It does not change the file that you open, and does not write metadata or
convert it to a different codec.
