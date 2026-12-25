# AC-3 & E-AC-3

This page explains the two "core" formats of the family in [Concepts](index.md): **AC-3** (Dolby
Digital) and **E-AC-3** (Dolby Digital Plus). Dolby Atmos adds to E-AC-3 and has its own page,
[Atmos & JOC](atmos-joc.md).

## Frames

The two formats divide audio into short parts, which are called **frames**. Another name is
**syncframes**, because each frame starts with a sync pattern that a decoder can find. A decoder can
find a frame, decode it and start to play. It does not have to read the frames before it. Thus you can
seek to the middle of a stream, or tune to a broadcast after its start. The decoder waits for the next
syncframe.

In a frame, the audio goes through these steps:

```mermaid
graph LR
    A[PCM samples] --> B["Transform (MDCT)"]
    B --> C[Bit allocation]
    C --> D["Packed bitstream<br/>(syncframe)"]
```

- **Transform.** The encoder converts the waveform (sample values through time) into frequency
  information, which shows how much energy there is at each pitch. Audio compresses much better in this
  form, because many of the values are small or easy to predict. The tool is the **MDCT** (modified
  discrete cosine transform). You do not have to know its mathematics. It is only a *transform*, and it
  does not compress the audio.
- **Bit allocation.** The encoder decides how many bits to use for each part of the frequency
  information. It uses more bits where the human ear is more sensitive, and fewer where it is less
  sensitive.
- **Packed bitstream.** The encoder packs the results into the syncframe format of the standard. The
  stream is then ready for a disc, a broadcast or a network.

### Transients and block switching

The usual transform reads a long part of the audio at one time, about 10.7 ms. This gives good
frequency resolution, which is correct for a continuous sound.

But it has a disadvantage for a sudden
sound, for example a drum hit. The quantization error from that loud moment goes into all of the time
that the transform covers. Thus there is a quiet echo of the hit in the silence *before* it. The name
of this defect is **pre-echo**. You can hear it because there is no other sound to mask it.

The two formats correct this with a switch to two half-length transforms. The encoder makes this
decision for each channel in each block, when it detects a transient. Shorter transforms have less
frequency resolution but better time resolution. They keep the error in a much shorter time near the
transient.

The decoder does not have to know how the encoder detected the transient. One bit for each channel in
each block gives the length of the transform. After the transform, the format of the data is the same
for the two lengths.

## Channel beds and layout

Surround sound has names such as "5.1" and "7.1". The number before the dot is the number of usual,
directional speaker channels. The number after the dot is the number of **LFE** (low-frequency effects)
channels. An LFE channel contains only bass and has no direction, because humans cannot hear the
direction of very low frequencies.

**5.1** is five directional channels and one LFE channel. The five channels are left (L), centre (C),
right (R), left-surround (LS) and right-surround (RS). The mix engineer sets the sounds in these
channels before the encoder receives them. The name for such a fixed set of channels is the **bed**.

<figure markdown>
<svg viewBox="0 0 420 400" xmlns="http://www.w3.org/2000/svg" role="img"
     aria-labelledby="fig-51-title fig-51-desc"
     style="width:100%;max-width:380px;height:auto;display:block;margin:0 auto;">
  <title id="fig-51-title">Top-down diagram of a 5.1 speaker layout around a listener</title>
  <desc id="fig-51-desc">
    A room, from above. A listener is at the centre and looks at a screen at the top.
    The left, centre and right speakers are in front of the listener. The left-surround and
    right-surround speakers are behind the listener and to the sides. The LFE bass channel has no
    fixed position, and the diagram shows it near the listener.
  </desc>

  <!-- screen / front indicator -->
  <rect x="160" y="14" width="100" height="8" rx="2" fill="none" stroke="#888" stroke-width="2"/>
  <text x="210" y="10" text-anchor="middle" font-size="11" fill="currentColor">screen / front</text>

  <!-- room outline -->
  <circle cx="210" cy="212" r="172" fill="none" stroke="#888" stroke-width="1.5" stroke-dasharray="4 4"/>

  <!-- lines from listener to speakers -->
  <g stroke="#888" stroke-width="1" opacity="0.55">
    <line x1="210" y1="212" x2="210" y2="62"/>
    <line x1="210" y1="212" x2="135" y2="82.1"/>
    <line x1="210" y1="212" x2="285" y2="82.1"/>
    <line x1="210" y1="212" x2="69" y2="263.3"/>
    <line x1="210" y1="212" x2="351" y2="263.3"/>
  </g>

  <!-- listener -->
  <circle cx="210" cy="212" r="7" fill="#888"/>
  <text x="210" y="238" text-anchor="middle" font-size="11" fill="currentColor">listener</text>

  <!-- C -->
  <circle cx="210" cy="62" r="9" fill="#4C6EF5"/>
  <text x="210" y="48" text-anchor="middle" font-size="14" fill="currentColor">C</text>

  <!-- L -->
  <circle cx="135" cy="82.1" r="9" fill="#4C6EF5"/>
  <text x="115" y="78" text-anchor="middle" font-size="14" fill="currentColor">L</text>

  <!-- R -->
  <circle cx="285" cy="82.1" r="9" fill="#4C6EF5"/>
  <text x="305" y="78" text-anchor="middle" font-size="14" fill="currentColor">R</text>

  <!-- LS -->
  <circle cx="69" cy="263.3" r="9" fill="#7048E8"/>
  <text x="40" y="280" text-anchor="middle" font-size="14" fill="currentColor">LS</text>

  <!-- RS -->
  <circle cx="351" cy="263.3" r="9" fill="#7048E8"/>
  <text x="380" y="280" text-anchor="middle" font-size="14" fill="currentColor">RS</text>

  <!-- LFE -->
  <circle cx="238" cy="196" r="7" fill="#E8590C"/>
  <text x="272" y="192" text-anchor="middle" font-size="13" fill="currentColor">LFE</text>
  <text x="210" y="360" text-anchor="middle" font-size="10.5" fill="currentColor" opacity="0.85">
    LFE (the ".1") has no fixed direction, because bass has no direction
  </text>
</svg>
<figcaption>A 5.1 layout from above. L, C and R are in front. LS and RS are to the sides and the
rear. The LFE can be anywhere, because bass has no direction.</figcaption>
</figure>

E-AC-3 also has larger layouts, 7.1 and more. [What E-AC-3 adds over AC-3](#what-e-ac-3-adds-over-ac-3)
gives the details.

One coding mode is not a bed: **dual mono**, or **1+1**. It carries *two* independent programmes in one
syncframe, and each programme has one channel. An example is a second language track, or the comments of
a director. The encoder does not mix the two programmes. The listener selects the programme that the
receiver plays, or the receiver plays each programme to a different output. There is no diagram for
this mode, because it has no soundstage.

## Bitrate

**AC-3 has only CBR (constant bit rate).** Each frame of an AC-3 stream uses the same number of bits.
The standard gives 19 nominal rates, from 32 kbps to 640 kbps. The `frmsizecod` field is an index into
that table, so a stream cannot have a different rate. As with all lossy formats, a higher bitrate
usually gives better quality. It also gives a larger file or uses more of the broadcast bandwidth.

**E-AC-3 also supports VBR (variable bit rate).** E-AC-3 gives the frame size directly in `frmsiz`, an
11-bit word count. It does not use a table, so each frame can have a different size. ICL Forge's E-AC-3
encoder has three modes:

- **CBR** (the default): a fixed `bitrate_kbps` sets the size of each frame, as in AC-3.
- **VBR**: a *quality* target from 0 to 1 replaces the fixed rate. The size of each frame agrees with
  the content, so a quiet passage makes a smaller frame than a busy one. The optional `min_kbps` and
  `max_kbps` values set limits for the rate, as `-b` and `-B` do for the VBR mode of LAME.
- **ABR** (average bit rate): this mode has a *rate* target, but as an average for a long time. The
  encoder holds one SNR offset across frames and adjusts it to give that average. The frame sizes
  continue to change with the content. Use this mode for a streaming ladder or a DVB mux, which must
  know the rate but can accept frames of different sizes.

The quality value applies only to this encoder. The same value on a different encoder does not have the
same meaning. Quality is also **not linear with the number of bits**. For each fixed increase in
precision, the bit allocation uses about two times the bits. Thus the number of bits increases quickly
in the top part of the quality range.

For usual multichannel material, a high quality without a `max_kbps` value frequently needs more bits
than an E-AC-3 frame can hold. The encoder then reports an error and does not truncate the audio. The
usual procedure is to set a `max_kbps` value together with a high quality. AC-3 has no VBR and no ABR,
because its frame size cannot change.

## E-AC-3 rate control: what VBR and ABR are worth

`python tools/ci/quality_race.py vbr` measures how quickly the number of bits increases in the top part
of the quality range. For each quality target, it measures the rate. Then it encodes the *same programme
at the same rate* with CBR, with ABR, and with FFmpeg's E-AC-3 encoder. Thus each comparison is at equal
rates.

These are the conditions of the measurement:

- date: 2026-08-23, with a real build
- format: stereo, `tools=none`
- FFmpeg version: 8.0.1
- material: the synthesized programme that `quality_race.py` always uses. It has a chord, a sweep,
  filtered noise, speech-like content that is almost mono, and tone bursts.

| quality | measured kbps | SNR dB | LSD dB | MOS-LQO | vs CBR | vs ABR | vs FFmpeg |
|--------:|--------------:|-------:|-------:|--------:|-------:|-------:|----------:|
| 0.10 |    69.6 |  7.05 | 17.33 | 3.53 |  −1.26 |  +0.67 |  +1.38 |
| 0.20 |   106.6 | 22.97 |  8.28 | 4.20 |  −4.96 |  −6.56 | +16.23 |
| 0.30 |   166.2 | 39.96 |  6.45 | 4.30 |  +2.05 |  +2.22 |  +1.83 |
| 0.40 |   261.1 | 54.98 |  4.86 | 4.73 | +11.10 | +10.94 | +12.13 |
| 0.50 |   404.4 | 58.96 |  4.18 | 4.73 | +11.96 | +11.99 | +13.03 |
| 0.60 |   585.0 | 59.04 |  3.82 | 4.73 |  +2.39 |  +2.51 | +11.12 |
| 0.70 |   762.7 | 59.04 |  3.60 | 4.73 |  +0.15 |  +0.15 | +11.07 |
| 0.80 |   961.4 | 59.04 |  3.55 | 4.73 |  +0.01 |  +0.01 | +11.07 |
| 0.90 |  1025.5 | 59.04 |  3.54 | 4.73 |  +0.00 |  +0.00 | +11.07 |

The three "vs" columns give the SNR difference at the same rate. A positive number shows that VBR is
better. The table shows four results.

**VBR is better than CBR at the same rate, but only in the middle of the range.** From about 0.3 to 0.5,
the advantage is large, with a maximum of +12 dB. VBR can use more bits on the frames that need them,
and does not have to use fewer bits later. Below 0.3, VBR is *worse*: by 1.3 dB at quality 0.10, and by
5.0 dB at 0.20. At such a low quality target, VBR does not divide the bits well between the frames. The
constant frame size of CBR then gives a better result.

**The top of the range gives no more quality.** At 0.6 and above, all the results are 59.04 dB. Quality
0.5 gives 58.96 dB at 404 kbit/s. Quality 0.8 uses 961 kbit/s, 2.4 times the bits, for 0.08 dB more.
MOS-LQO stops at its maximum at 0.40. Above about 0.5, more bits do not help this encoder.

**ABR gives the same quality as CBR, not as VBR.** ABR must hold an average rate, which is almost the
same limit as CBR. An ABR stream is thus less than 0.2 dB from CBR at the same rate:

| rate | ABR | CBR |
|---:|---:|---:|
| ~166 kbit/s | 37.75 dB | 37.91 dB |
| ~261 kbit/s | 44.03 dB | 43.88 dB |
| ~404 kbit/s | 46.96 dB | 46.99 dB |

If the rate can change with the content, use VBR at 0.3 to 0.5 for the best quality. Use ABR when the
*rate* is important. ABR is 1.1% to 1.8% from its target, from 96 to 384 kbit/s, but the frame sizes
change by more than 3 times. A mux can use such a rate in its plan, but it cannot do this with VBR.

Do not make the ABR window much longer than the default. With a window of 64 frames, the result is 5 dB
below CBR. With 8 to 32 frames, the result is less than 1.5 dB from CBR.

**At the same rate, ICL Forge's VBR is better than FFmpeg's E-AC-3 encoder at all points.** The
difference is about 11 dB from quality 0.4 and up. FFmpeg has no E-AC-3 VBR mode, so this compares the
VBR of one encoder with the CBR of the other. Read it together with the CBR results in
[Landscape](../landscape.md).

E-AC-3 has a maximum rate, and it applies to all the rates in the table. `frmsiz` has 11 bits, so a
frame has a maximum of 2048 words, which is 1024 kbit/s at 48 kHz. This is why the last row shows
1025.5, and why the three modes give the same result there.

## What E-AC-3 adds over AC-3

E-AC-3 can do all that AC-3 can do, and it adds these features:

- **More channel layouts.** AC-3 supports 5.1 and smaller layouts. E-AC-3 also has 7.1, 5.1.2, 5.1.4
  and 7.1.4. It uses **dependent substreams** for this. A dependent substream is an extra layer that
  goes with the main 5.1 bed and adds channels, for example height or rear speakers.
- **Better compression tools.** The standard gives a name to each tool:
    - **Coupling** lets channels share high-frequency data. At high frequencies, the ear cannot easily
      tell *which* channel a sound comes from. Thus some channels can share one coded copy, and do not
      each need their own.
    - **Spectral extension** predicts the higher frequencies of a channel from its lower frequencies.
      This uses fewer bits than to code each high band.
    - **Adaptive hybrid transform** uses a transform with higher resolution for the parts of the signal
      that need more precision.
- **Lower sample rates.** AC-3 has 48, 44.1 and 32 kHz. E-AC-3 can also code at half of these rates: 24,
  22.05 and 16 kHz. Annex E adds a second sample-rate field (`fscod2`) for this. These rates are for
  material that does not need the full audio band.

Because of these features, E-AC-3 can put more channels and better quality into a given bitrate than
AC-3 can.

### Choosing which tools to use

Each of these tools has a disadvantage. Coupling loses the detail of each channel above the coupling
frequency. Spectral extension loses all the fine structure of the high band and makes a synthetic band
in its place. Each tool gives better quality below some bitrate, and worse quality above it. Thus the
encoder must select the tools. If you set `tools=auto`, this encoder selects them for you.

The encoder uses the bitrate, and it also measures each frame:

- It measures how much the quality of the high band decreases if one shared copy replaces the channels.
- It measures how much of the signal is in the band that spectral extension makes.

These measurements are necessary because the content is important. A bitrate that is sufficient for an
almost empty high band is not always sufficient for a busy one. If two channels are almost the same
above 8 kHz, coupling has almost no effect on the quality. If they are different, coupling has a larger
effect.

The automatic set does not include two of the tools:

- **Enhanced coupling** can sound *better* than usual coupling where the bitrate can carry its additional
  side information. Measurements on one film mix show this at all the bitrates and layouts that were
  measured. On 11 other clips, there was no difference on average. But FFmpeg cannot read it, and the
  automatic set must make streams that usual decoders can play. If you control the decoder, set it by name (`cpl+ecpl`).
- **Transient pre-noise processing** does not improve the quality. It replaces the audio immediately
  before a sharp attack with a copy of earlier audio. This hides the noise that the codec can add before
  the attack. But the measurements on these samples show that the copy is 6.5 to 24 dB further from the
  original than the output of the codec. This occurs at all bitrates, and the difference increases with
  the bitrate. The predicted scores of listeners do not change.

    The cause is that block switching already corrects the problem. The encoder makes its transform
    shorter near a transient, which limits the noise. The tool then replaces audio that has no damage.

    These measurements are from before a correction to the decoder. That correction moved each
    replacement one block later, onto the pre-noise. The project did not measure the tool again after
    the correction. The tool stays in the encoder to show the syntax, not to improve the quality.

!!! example "See it in code"
    - [Encoding AC-3](../library/encoding-ac3.md)
    - [Encoding E-AC-3](../library/encoding-eac3.md)
    - [CLI commands](../forge/cli/commands.md)

---

Next: [Atmos & JOC](atmos-joc.md) explains the layer of sound objects with 3D positions that Atmos adds to
E-AC-3.
