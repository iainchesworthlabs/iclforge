# QC a stream

This dialog does the same check as `forge qc`. It opens an **encoded** file, decodes it, and measures its loudness. Then it compares
the result with the `dialnorm` in the file, and with `compr` for AC-3 and E-AC-3. It does not use the source in the workbench.

## Opening it

1. Click **QC a stream…** in the header, adjacent to **Settings**.
2. Click **Choose file…** and select a file. The measurement starts immediately.

The file dialog has filters for `*.ac3`/`*.ec3`, `*.ac4`, `*.thd`/`*.mlp`, **Containers**
(`*.mkv *.webm *.mp4 *.m4a *.mov *.ts *.m2ts`) and **All files**. Forge reads the contents of the file, and does not use its extension.
You can continue to use the dialog while Forge measures a long file.

## The report

After the measurement, the dialog shows:

- **A summary line**: the codec, the layout, the sample rate, the number of units and the duration. For example,
  `AC-3 · 5.1 · 48000 Hz · 500 frame(s) · 16.00 s`. If an E-AC-3 stream has more than one programme, Forge measures the first one, and
  the line gives its name: `programme 0 of 2 (0, 1)`.
- **One card for each programme.** Usually there is one. A `1+1` dual-mono stream has two, because Ch1 and Ch2 are independent programmes
  (§E1.3).

Each card has these parts:

- **Three meters**: the integrated loudness, the loudness range and the true peak. If you select one delivery preset, the loudness meter
  shows the tolerance of the preset, and the true-peak meter shows its maximum. A meter changes to the accent colour when its value is
  out of limits. No preset has a limit for the loudness range.
- **A dialnorm check**: the loudness that `dialnorm` claims (in LKFS, §5.4.2.8), the difference from the measurement, and the `dialnorm`
  that agrees with the measurement. If the stream has `compr`, the card also shows it (§5.4.2.9/§7.7.2).
- **A result for each delivery preset**: PASS or FAIL for the loudness, for the true peak, and for the two together. The comments in
  `qc.hpp` give the source of each limit.

## Saving the report

**Save report…** writes the results to a file, as `forge qc report=` does:

- `.html` is a page for a person to read.
- `.json` is for a script (`iclforge.qc-report/1`).

The file has each programme, the measurement, the result of each preset, and the preset that you selected.

## TrueHD and MLP

Forge reads a TrueHD or MLP file in parts, so a long file does not use much memory. There is one card for each presentation (2, 6 and 8
channels), with the names of its speakers. The card also shows the dialogue norm from the major syncs. This value is provisional
([`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md), questions 51 to 55).

The **Integrity** line gives the result of these checks:

- the lossless check of each restart interval
- the other checks of the decode
- the data rate against the peak that the stream declares (TH spec section 18).

If one file contains two streams, one after the other, the check fails, as it does in `forge qc` (exit 6).

The file can be a `.thd` or `.mlp` stream, or a Matroska, MP4 or transport stream file that has a TrueHD track. The rules are those of
`forge qc`:

- If the file also has an AC-3, E-AC-3 or AC-4 track, Forge measures that track.
- Forge also measures the samples that an MP4 edit list removes.

Forge does not look for TrueHD in a transport stream of more than 1 GiB. For such a file, use `forge qc`, or use `forge demux` first.

## Delivery preset

This control selects the limits, as `preset=<name>|all` does in `forge qc`. The presets are **EBU R 128 s2**, **ATSC A/85**, **ATSC A/85
streaming**, **Netflix** and **Apple Music Atmos**. The list comes from `iclforge::ac3::meta::kQcPresetIds`.

- **All presets** is the default. It shows the result for each preset. The meters show no limits, because each preset has different ones.
- **One preset** shows only its result, and its limits on the meters. Thus you can see why a check passed or failed.

## AC-4

The dialog also measures a raw AC-4 file (`*.ac4`) or AC-4 in an MP4 file. It decodes the presentation as the stream codes it, with no
output level. Thus there is no DRC, dialogue enhancement or downmix. It measures the 1/0, 2/0, 3/0 or 3/2 bed. For a 7.X element, it
does not use the last pair.

The dialnorm check uses the dialnorm of AC-4, in steps of a quarter of a dB (ETSI TS 103 190-1 clause 4.3.12.2.1). If the stream states
its integrated loudness, the card also shows that. AC-4 has no `compr`.

Forge refuses a stream that decodes at 96 or 192 kHz (an HSF extension, Part 1 clause 4.2.4.3). The K-weighting of the meter is only for
44.1 and 48 kHz.

For an AC-4 file, there is a **Presentation** list. The first item is the selection of the decoder, which is also the default of
`forge qc`. The other items are the presentations from the table of contents, with their channels, language and `presentation_id`. To
measure a presentation, select it. This is the same as `forge qc presentation=<n>`.

### Content signature

For a raw `.ac4` file, the dialog also examines the [content signature](../../concepts/object-signing.md#sibling-ac-4), as
`forge ac4-verify` does. It shows the signer, the date of the signature and one of these results:

- **Valid**: the stream did not change after the signer signed it, and you trust the signer.
- **The file agrees with its signature, but nothing that you trust identifies the signer.** The stream did not change, but you do not
  know who signed it.
- **Not valid**, with the reason. The dialog shows this result also if the stream does not decode.
- **The file has no signature.**

To trust a signer, click **Trust a certificate or key…** and select a certificate (`trust-anchor=`) or a P-256 public key
(`trust-key=`). Forge keeps your selection until you close the window or click **Clear**. It does not write it to a project or to its
settings.

The certificates must be valid now. For a signature with certificates that are now too old, select **Judge at the date of signing**
(`verify-time=signed`). Then the result is only as reliable as the date that the signer wrote.

The options `pin=` and `expect-publisher-uuid=` are only on the command line. The saved report does not contain the signature.

## What it does not do

The dialog does not use or change the encode in the workbench. To measure the file of a completed run directly, use **More… > QC this
run** on the run. See [Open stream](open-stream.md#from-a-finished-run).
