# AC-4

This page explains **AC-4** as ICL Forge implements it. Read the [AC-3 & E-AC-3](ac3-eac3.md)
page first. It explains the ideas that the two families share: frames, transforms, channel beds and the
LFE.

## A different codec

ETSI TS 103 190 is the standard for AC-4. Part 1 is for channel-based coding, and Part 2 is for
immersive and personalized audio. AC-4 does not use the bitstream syntax of AC-3 or E-AC-3. Thus a
decoder for AC-3 and E-AC-3 cannot read an AC-4 stream. An AC-4 stream also contains no AC-3 or E-AC-3
stream that such a decoder can play as an alternative.

ICL Forge's AC-4 library, `iclforge::ac4`, comes from the two parts of the standard. It links nothing
from `iclforge::ac3`. [AC-4 decoding and encoding](../library/ac4.md) is the API reference.

## Frames and the table of contents

A raw AC-4 stream is a sequence of sync frames. Each sync frame starts with a sync word and a frame
size. The sync word is `0xAC40`, or `0xAC41` if a CRC word comes after the frame.

A frame can have the length of one video frame. There are 13 of these frame rates, from 23.976 to 120
fps. As an alternative, a frame has 2,048 samples at the sample rate (frame
rate index 13: 42.7 ms at 48 kHz). An AC-3 frame always has 1,536 samples. At all frame rates other
than index 13, the codec uses an internal sample rate, and a sample rate converter makes the 48 kHz
output.

Each frame starts with a **table of contents** (TOC). The TOC lists the presentations and the substream
groups of the frame, and gives the position of each substream. Only some frames, the **I-frames**, carry
the configuration that A-SPX and A-CPL (below) use. Thus, if a decoder starts in the middle of a
stream, it gives no output until the next I-frame. A stream in the SIMPLE mode is different: it decodes
one frame after the start. A `sequence_counter` of 0 shows a splice.

## Presentations and substreams

```mermaid
graph LR
    F["Frame<br/>sync word, table of contents"] --> P["Presentations<br/>ways to play the stream"]
    P --> G["Substream groups"]
    G --> S["Substreams<br/>channels, objects, object metadata"]
```

A **presentation** is one way to play some of the substreams together. These are examples:

- music and effects with English dialogue
- music and effects with German dialogue
- the main audio with audio description.

A stream can carry more than one presentation, and the decoder plays one of them. You can select it by
its `presentation_id` or by its position in the table of contents. If you do not, the decoder uses your
preferences for language, for the type of associated audio, and for headphones.

The decoder mixes the substreams of the presentation. One gain sets the dialogue against the music and
effects, and one gain sets the associated audio. Each presentation gives the minimum decoder level that
it needs (`md_compat`). This decoder reports level 7, "unrestricted", unless you set a lower level.

A **substream** is one coded part of a presentation:

- **Channels.** The substream has one channel element for one layout: mono, stereo, 3.0, 5.X, 7.X or
  the immersive element. The X is the optional LFE. The immersive element carries 7.X.4, a layout with
  height channels. The codec codes 5.1.4 as 7.X.4 without the back pair.
- **Objects.** There are two methods to code [objects](atmos-joc.md#channels-vs-objects). An **A-JOC**
  substream (advanced joint object coding) holds a coded downmix and the matrices that make the objects
  from it. This is the same idea as JOC in E-AC-3, with a different syntax.

    **Direct-coded** object substreams
    hold the audio of each object. An **OAMD** substream (object audio metadata) goes with them. It
    carries the positions, gains and sizes of the group through time.

## Coding tools

A channel element uses one of these modes. Each mode adds tools to the modes before it:

- **SIMPLE** codes the full spectrum as a waveform, through the MDCT.
- **ASPX** adds **A-SPX** (advanced spectral extension). A-SPX codes the waveform up to a crossover
  frequency. It makes the band above that frequency from the band below, and coded envelopes, noise
  and tones adjust the result. At low rates, the A-SPX modes also use companding.
- **ASPX_ACPL_1, 2 and 3** add **A-CPL** (advanced coupling). A-CPL codes a downmix, which has fewer
  channels. It makes the other channels from the level differences and the correlation in each band, and
  from decorrelators.
- The immersive element has five modes of its own:
    - SCPL and ASPX_SCPL have eleven waveform-coded tracks and a fixed matrix. ASPX_SCPL adds A-SPX.
    - ASPX_ACPL_1 and ASPX_ACPL_2 have seven tracks and A-CPL.
    - ASPX_AJCC has five tracks and **A-JCC** (advanced joint channel coding).

Part 2 of the standard has two types of decoding. In **full decoding**, A-CPL, A-JCC and A-JOC
reconstruct all the channels and objects. **Core decoding** is for playback with low complexity. It
does not use these tools, or it uses a simpler form of them, so an A-JOC substream decodes to its
downmix. This decoder has the two types.

The standard does not tell you how to render objects to loudspeakers. The decoder gives the audio and
the properties of each object to a renderer. The properties are position, gain, size, zone constraints,
divergence, snap and timing. ICL Forge renders the objects with the layout renderer that Hearth uses
for E-AC-3 objects.

Dolby's tools also write an **immersive stereo** (IMS) mode. The two parts of the standard do not use
this term. An IMS stream is one stereo A-SPX substream, and Part 2 gives no syntax for its presentation
version. This decoder reads it as stereo. The `b_pre_virtualized` flag identifies a presentation that
was rendered for headphones before the encoder received it. The decoder uses the flag only to select a
presentation.

## Loudness, dynamic range and downmix

- **Dialogue level.** The dialnorm of a stream is from 0 to -31.75 dBFS, in steps of 0.25 dB. The
  system selects an output level. The gain that moves the dialogue to that level is
  2^((output level - dialnorm) / 6). This gain can increase or decrease the level.
- **Dynamic range.** There are no line or RF modes, and no cut or boost scale factors. A stream carries
  a maximum of eight DRC decoder modes, and four of these have a meaning:
    - home theatre, for output levels of -31 to -27 dBFS
    - flat panel TV, for -26 to -17 dBFS
    - portable speakers, for -16 to 0 dBFS
    - portable headphones, for -16 to 0 dBFS.

    The output level selects the mode, unless the listener selects one.

- **Dialogue enhancement.** This increases the dialogue against the other parts of the mix. The stream
  sets the maximum increase to 3, 6, 9 or 12 dB.
- **Downmix.** The decoder makes Lo/Ro and Lt/Rt with the mixing gains in the stream. The stream can
  also give the method that it prefers.

## What the library covers

| | Decoder | Encoder |
|---|---|---|
| Channels | Mono, stereo, 3.0, 5.X and 7.X in SIMPLE, ASPX and the A-CPL modes, at every frame rate. The immersive element (7.X.4, which also codes 5.1.4) in full and core decoding | Mono, stereo, 5.0 and 5.1 in SIMPLE, ASPX and the A-CPL modes. The rate is 48 kHz at every frame rate, or 44.1 kHz in 2,048-sample frames. 5.0.4 and 5.1.4 in the immersive element |
| Objects | A-JOC in full and core decoding, and direct-coded objects, with each object's metadata | A-JOC and direct-coded objects, only at frame rate index 13, with a maximum of 64 objects and one LFE |
| Presentations | More than one, selected and mixed as above | More than one substream, and the presentations that use them |
| Not decoded, not written | 22.2 in core decoding, or to a layout other than the coded one (Part 2 does not specify these). Presentations that use more than one elementary stream. At 96 or 192 kHz, all codec modes other than SIMPLE. SIMPLE decodes at these rates with the output level and the downmix, but only the text of the standard supports that code | The speech spectral frontend, immersive stereo, 22.2 and 9.X.4, the efficient high frame rate mode, and presentations that use more than one elementary stream. 96 or 192 kHz coding (the encoder first converts such input to 48 kHz). The encoder writes 7.X, 3.0, ASPX_ACPL_1 and the 7.X.4 layouts only if you set experimental options |

No other decoder decodes the object streams that this encoder writes. The librempeg decoder refuses
object coding, and Dolby's encoder writes no streams of this type for a comparison. ICL Forge's own decoder is the only
check for these streams.

The standard has no conformance streams and no reference decoder. The project compares decoded output
with streams from Dolby's encoder, with a second transcription of the syntax, and with the formula for
each control. [Validation: AC-4](../verification.md#ac-4) gives the details.

A stream can be a raw `.ac4` file. It can also be in MP4 (with its `dac4` box), in MPEG-TS, or in
fragmented MP4 for HLS and DASH. Matroska has no registered codec ID for AC-4, so `forge mkv` refuses
it. IEC 61937-14 bursts carry AC-4 on S/PDIF and HDMI. `forge spdif` writes these bursts, and Hearth
sends them to network sinks that list AC-4. The project knows of no receiver that accepts them, so
playback decodes AC-4.

The [object signing](object-signing.md) tag is an E-AC-3 feature. The AC-4 encoder writes its EMDF
containers without protection bytes, and the decoder does not use a key.

!!! example "See it in code"
    - [AC-4 decoding and encoding](../library/ac4.md)
    - [CLI commands](../forge/cli/commands.md): `ac4-encode`, `probe`, `decode` and the other
      commands that read AC-4
    - [Hearth](../hearth/index.md#ac-4): the desktop player's AC-4 controls

---

Go back to the [Concepts overview](index.md), or read [AC-3 & E-AC-3](ac3-eac3.md).
