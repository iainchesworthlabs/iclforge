# Encode TrueHD

**Encode TrueHD…** is a button in the **Open stream…** dialog. It encodes a WAV file as TrueHD, which is lossless: the stream
decodes to exactly the same samples. It does the same work as `forge truehd-encode`, and the dialog shows that command at the
bottom.

This is a separate dialog, because a lossless encode has no bit rate, coding mode or channel layout to select. It does not use the
source in the workbench.

1. Click **Choose WAV…** and select the source.
2. Change the **Save as…** name if necessary. The extension selects the file type: `.thd`, `.mlp`, `.mkv`, `.mp4`, `.ts` or `.m2ts` (Blu-ray packets).
3. Set the options that you want.
4. Click **Encode**.

A progress bar and a **Stop** button appear. If you stop the run, Forge writes no file. When the run is complete, the line below
the buttons shows the channels, the rate, the length, the access units and the restart intervals. It also compares the size with
the 24-bit PCM.

**The channels.** The channel mask of the WAV file gives the speakers. If the file has no mask, Forge uses the order
L R C LFE Ls Rs Lrs Rrs. If the speakers are not a TrueHD channel assignment, Forge refuses the file and tells you
why.

**MLP.** The name `.mlp` makes an MLP stream, the format of DVD-Audio. It has 1 to 6 channels. MLP has no field for the
folded-down mixes, the stereo presentation or the channel meaning. If you set one of these options, the encode stops with a message.

**The options:**

| Option | What it does | On the command line |
|---|---|---|
| **Verify** | decodes each access unit and compares it with the input. This is slower | `verify` |
| **Write the 2 and 6 channel presentations as folded-down mixes** | makes a downmix for the smaller presentations. If it is off, substream 0 carries the first two channels, and a 2-channel decode gives L and R with no change | `truehd-downmix=standard` |
| **Several sources…** | adds more WAV files. You set the place of each channel, and the start time of each source | `src=`, `map=`, `offset=` |
| **More options…** | sets the restart interval, the major syncs, the peak rate, the filter order, the matrix search and the downmix gains. An empty field uses the default of the encoder | the `truehd-` options |
| **Channel meaning…** | opens a table of the data about each presentation (TH spec section 14.1) | see below |

The gains of the downmix are provisional
([`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md), question 13).

**Channel meaning…** sets these options of `forge truehd-encode`:

- `truehd-dialnorm-2ch=`, `truehd-dialnorm-6ch=` and `truehd-dialnorm-8ch=`
- `truehd-mix-level-*`
- `truehd-source-format-6ch=` and `truehd-source-format-8ch=`
- `truehd-control-*` (default, on or off)
- `truehd-heavy-drc-start-up-gain=` and `truehd-drc-start-up-gain=`.

Each major sync of the stream carries the values. An empty field becomes zero, as in the streams of FFmpeg. If a value is not
permitted, a sentence below its field tells you, for example `truehd-dialnorm-6ch is a whole number from 0 to 31`. You cannot click
**Encode** until you correct it.

!!! note "The Channel meaning fields are provisional"
    No decoder in this project applies these fields. The specification gives no units for most of them, and we have no reference to
    compare them with
    ([`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md), questions 51 to 55).
    If you set one, the line below the buttons tells you this. **QC a stream…** shows the dialogue norm of each presentation.

A `.thd` file is a stream without a container. **Open stream…** plays it, and **QC a stream…** examines it. The other file types are
Matroska, MP4 and a Blu-ray transport stream.

You can save the full setup (the WAV files, their offsets and map, and the options) as a project with the codec `truehd`. `forge
project` can then run it. The project does not contain the file type. See [the format](projects.md).
