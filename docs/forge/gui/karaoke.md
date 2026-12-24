# Karaoke

*This page is about the Forge GUI. The [Karaoke guide](../../karaoke/index.md) also covers Hearth, lyrics and the command line.*

**Karaoke** is the fourth item of the **Controls** switch. It makes a karaoke stream from separate recordings: a backing track, a
melody and one or two vocals. You can hear the result as a karaoke player decodes it before you save it. The stream is AC-3 (ETSI TS
102 366 Annex C), or E-AC-3 if you select it.

As [Guided](index.md#guided-advanced-expert) does, it changes the **same** data as the other tiers. The parts are
[sources](source-assignment.md), and each channel has an assignment. If you go to Expert after that, you see all the fields.

## What a karaoke stream is

A karaoke stream is an AC-3 main service with `bsmod` 7 and a coding mode above 1/0. Its channels are **parts**, and not speakers (Annex
C, Table C.2.1):

| Mode | Parts, in coded order |
|---|---|
| 3/0 | L M R |
| 2/1 | L R V1 |
| 3/1 | L M R V1 |
| 2/2 | L R V1 V2 |
| 3/2 | L M R V1 V2 |

- **L** and **R** are the backing music.
- **M** is a guide melody, in the position of the centre channel.
- **V1** and **V2** are the vocals, in the positions of the surround channels.

A player without karaoke functions plays the channels at their usual positions. Thus the vocals come from the rear speakers.

An E-AC-3 stream can have the same service type and the same parts. But ETSI TS 102 366 defines the karaoke playback only for AC-3. Hearth,
Forge and the reference decoder of Dolby use the same tables for E-AC-3. A different decoder possibly plays the vocals from the rear
speakers. For this reason, the default is AC-3.

## The four steps

### 1 · Parts

Select a file for each part: a stereo **Backing**, and optionally a mono **Melody guide**, **Vocal 1**, **Vocal 2** and **LFE**. The page shows
the coding mode of these parts, and a list of checks.

You can also select **One multichannel file**. Its WAV channel mask must state its speakers: `L R C`, `L R S`, `L R C S`, `L R Ls Rs` or
`L R C Ls Rs`. Each of these can have an `LFE`.

![The Karaoke flow's Parts step before any file is chosen: rows for the backing, the melody guide, two vocals and the LFE, and the coding mode under them](screenshots/karaoke-parts-empty.png)

*The Parts step without files. [The karaoke guide](../../karaoke/index.md#make-one-in-the-forge-gui) shows it with the parts of the example.*

**You cannot continue** if one of these is true:

- The backing is not stereo.
- A different part has more than one channel.
- There is a Vocal 2 but no Vocal 1.
- There is a backing only.
- A multichannel file does not state its speakers.

**You get a warning** if a part has a different sample rate or length. Forge resamples the part to the rate of the backing. A part that is too
short holds its last sample until the end.

**The LFE** does not change the coding mode. A 3/2 stream with an LFE is a 5.1 bed. Forge applies a 120 Hz low-pass filter to it, as it does for
each channel that you assign to the LFE ([Source assignment](source-assignment.md)). `forge encode` does not apply this filter. To get the same
bytes from the command line, give it a file that already has the filter. A karaoke player plays the LFE, but a stereo downmix does not contain it.

### 2 · Levels

Annex C reads two levels from the stream:

- The **centre level** (`cmixlev`) applies to the melody in a stereo downmix.
- The **surround level** (`surmixlev`) applies to the vocals.

If the coding mode does not have a level, the control is grey and a note gives the reason.

### 3 · Hear

Forge encodes the stream to a temporary file and plays it. Thus you hear the encoded stream, and not your source files. Select how to play it:

- **As coded** plays each channel at its usual position. The vocals come from the rear speakers.
- **Aware** is a karaoke-aware decoder (Table C.2.2). It plays L, C and R, with the vocals at the surround level.
- **Capable** is a karaoke-capable decoder (Table C.2.3). Select the vocals: **None**, **V1**, **V2** or **Both**. One vocal is in the centre with the
  melody. With **Both**, V1 is on the left and V2 is on the right.

With **Capable**, there is a slider for **Melody**, **Vocal 1** and **Vocal 2**. 0 dB is the level of Table C.2.3. The maximum is 12 dB more, and the
minimum is **off**. If you increase one part too much, Forge decreases the others so that no speaker clips.

**Reset levels** sets all three back to 0 dB.
Hearth and `forge decode karaoke-melody=` have the same range. When you move a slider, Forge decodes the stream again.

The **What plays** table shows which parts go to which speaker. If a part has the incorrect level, go back to Levels.

### 4 · Save

1. Select the **format**: AC-3 (the default) or E-AC-3. If you change it, Forge loads the parts again.
2. Select the file type: the raw `.ac3` or `.ec3` stream, Matroska, MP4 or MPEG-TS.
3. Select the bit rate. The default is 384 kbps for 3/2, 320 for 3/1 and 2/2, and 256 for 3/0 and 2/1.
4. Select a lyrics file if you have one.
5. Encode. The page also shows the equivalent `forge encode …` or `forge eac3-encode …` command.

**Lyrics.** Hearth looks for a lyrics file with the same name as the stream. If there is a file with the name of the backing (`.lrc`, `.srt`, `.ass` or
`.kar`), Forge suggests it. You can select a different one, or remove it.

Forge writes it as a UTF-8 `.lrc` file adjacent to the stream. It keeps the times
of the words, the singers of a duet, and the silence between subtitles. Forge does not replace a lyrics file that is already there.

**Code pages.** If the lyrics file is not UTF-8, the row tells you, and you must select its **Code page**. Forge then shows the first lines, so that you
can see if they are correct. If you select no code page, Forge saves the stream without lyrics. These are the code pages:

- Windows 1250 to 1258 and 874
- ISO 8859-1, -2 and -15
- DOS 437 and 850, KOI8-R and KOI8-U
- Shift-JIS, EUC-JP, GBK, GB18030, Big5 and EUC-KR.

On the command line, use `lyrics=` and [`lyrics-encoding=`](../cli/commands.md#lyrics-beside-the-stream-lyrics).

If you add, replace or remove a part, the start offsets and trims of the other parts stay.

## A project of the parts

**Project… > Save project…** writes a `.forgeproj` file with the parts, the levels, the bit rate and the playback selection. To load it, use **Open
project…** or drag it onto the window. See [Projects](projects.md). The
[Auld Lang Syne example](https://github.com/iainchesworthlabs/iclforge/tree/main/examples/karaoke/auld-lang-syne) has four parts, a project, the
stream and its words.

## The same from the command line

The last step shows the full command. For example, this makes a 3/1 stream with a backing, a melody and one vocal:

```text
forge encode backing.wav out.ac3 320 L,C,R,Cs src=melody.wav src=lead.wav map=0.0:L,0.1:R,1.0:C,2.0:Cs bsmod=voiceover
```

`bsmod=voiceover` is `bsmod` 7. With a coding mode above 1/0, it is the karaoke main service. [Hearth](../../hearth/index.md) plays the result in the same
three ways.

## Stream player

[Open stream](open-stream.md) plays a karaoke stream **as coded**. Its summary line shows the layout, for example `karaoke 3/1`. To select the vocals and
the levels, use the Hear step.

## What it does not do

- **It does not make or change lyrics.** It converts a file that you have. It does not keep the styles and positions of an ASS file.
- **It does not make AC-4.** The AC-4 specification has no karaoke mode.
