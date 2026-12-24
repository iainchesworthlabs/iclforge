# Atmos & JOC

[Concepts](index.md) tells you that Dolby Atmos is E-AC-3 (see [AC-3 & E-AC-3](ac3-eac3.md)) with a
layer of objects. This page explains what an "object" is, how a usual E-AC-3 stream carries this layer,
and two limits of the technique. AC-4 has different methods to code objects, which the [AC-4](ac4.md)
page explains.

## Channels vs. objects

In a channel-based mix, the mix engineer puts each sound in a fixed speaker, or between two or more
fixed speakers. For example, a sound that goes to left-surround stays there. The number of speakers that
the listener has makes no difference.

An **object** is a sound and a position in 3D space: left/right, front/back and up/down. The position
can change with time. The mix carries the sound and its position, but not the speaker that plays it. The
**decoder/renderer** selects the speakers during playback. It divides the sound of the object between the
speakers that the listener has, for example 5.1, 7.1.4, a soundbar or headphones.

```mermaid
graph LR
    subgraph "Channel-based (traditional)"
        S1[Sound source] --> F1["Fixed speaker feed<br/>(L, C, R, LS, RS, ...)"]
    end
    subgraph "Object-based (Atmos)"
        S2["Sound source +<br/>x, y, z position"] --> R2[Renderer]
        R2 --> F2["Whatever speakers<br/>are actually playing"]
    end
```

## How Atmos actually rides inside E-AC-3

Atmos in E-AC-3 is not a second bitstream. It is one E-AC-3 stream, and the encoder makes it in two
parts:

1. The encoder **pans each object into the usual 5.1 bed**. The bed has the same five directional
   channels and LFE as a plain E-AC-3 stream. A receiver that does not know about objects plays the bed
   and gives a good 5.1 mix.
2. At the same time, **JOC** (Joint Object Coding) calculates side information for each frequency band.
   These coefficients describe how the encoder panned each object into the bed. A decoder with JOC uses
   them to get the audio of each object from the bed.

```mermaid
graph LR
    O["Object audio + position"] --> P["Panned into 5.1 bed"]
    O --> J["JOC side info<br/>(per-band coefficients)"]
    P --> E["E-AC-3 bitstream<br/>(bed audio + hidden side info)"]
    J --> E
    E --> D1[Ordinary decoder] --> B1["5.1 bed only"]
    E --> D2["JOC-aware decoder"] --> B2["Bed + reconstructed objects"]
```

The two parts go into the same E-AC-3 bitstream. The result depends on the decoder, which must know how
to find the side information.

## Which domain the matrix lives in

The JOC coefficients are gains for each band, so the encoder and the decoder must use the same
definition of a "band". TS 103 420 §7.1 gives the definition. The reconstruction uses a **64-subband
complex QMF**, which is an oversampled complex filterbank. It does not use the MDCT, which the codec uses
for its own audio.

§6.6.6 is a matrix multiplication for each subband and each timeslot.

This difference is important. The MDCT is *critically sampled and real*, and each of its blocks contains
time-domain aliasing. The overlap of adjacent blocks removes the aliasing, but only if the two blocks
receive the same changes. A JOC matrix is different for each band and changes in each frame. If you apply
it to MDCT bins, the aliasing stays in the output.

A complex filterbank with 2× oversampling does not have this problem. A gain on a band is only a gain. It
also applies the ramp of the matrix in finer steps: 24 timeslots in each frame, against six blocks for the
MDCT.

Before this project had a filterbank, it calculated and applied the matrix on 256 MDCT bins, with four
bins to a subband. This encoder and this decoder agree with each other in that mode, but they do not
agree with other decoders. A licensed decoder has no such setting and always uses the QMF. This table
gives the mean SNR of the objects for four placements:

| estimated in ↓ / reconstructed in → | MDCT-band | QMF |
|---|---|---|
| **MDCT-band** | 22.8 dB | 23.5 dB |
| **QMF** | 27.7 dB | **28.6 dB** |

The QMF column is the important one, because it is the only domain of a licensed decoder. With the old
encoder method, the objects have an SNR of 23.5 dB. With the QMF method, they have 28.6 dB.

Most of this 5.1 dB comes from the *estimate*, not from the reconstruction. The magnitude of an MDCT
coefficient depends on the position of the tone against the block boundary. Thus the power that it gives
for a band has noise. The magnitude of a complex subband does not have this problem. For objects that
move, the finer ramp also helps, and the change is from 20.2 dB to 26.5 dB.

The QMF is now the default in the encoder and the decoder. To make the same output as an older version,
use `AtmosConfig::joc_domain` and `DecoderConfig::joc_domain` (`joc-domain=mdct` in the CLI).
`mode=performance` does not select the MDCT method. That option changes two transform settings that affect
only the speed, but the two JOC domains give different results.

There is one change for callers. In the QMF domain, the audio of the reconstructed objects is 576 samples
behind the bed. In the MDCT domain, it is 256 samples behind. The 576 samples are the delay of the
filterbank pair (a 640-tap window minus one 64-sample hop), and you cannot decrease them. The function
`oba::joc::reconstruction_delay(domain)` gives the two values.

The filterbank is `iclforge::dsp::QmfAnalysis` and `QmfSynthesis`. This project designed its prototype
filter, because §7.1 does not publish coefficients. §7.1 gives only the *shape*: 64 subbands, complex,
odd-stacked. The design must have exact perfect reconstruction, so analysis and then synthesis give back
the input bit for bit at the float boundary. With that condition, the design has the best possible
selectivity. `tools/generators/gen_qmf_prototype.py` contains the calculation.

## OAMD

**OAMD** (Object Audio MetaData) holds the position, size and motion of each object through time. It is
the "x, y, z position" in the first diagram. A renderer reads it to know where to put each object.

OAMD also carries these properties of an object:

- **Extent**: a width, a depth and a height. For example, the sound of rain can be as large as a wall.
- **Priority**: the objects that a renderer must put accurately when it does not have sufficient speakers.
- **Zone constraints**: the parts of the room that the renderer can use. Examples are only the screen,
  only the surrounds, and with or without the height layer.
- **Channel lock**: the renderer puts the object in its nearest speaker and does not pan it between two.

This project reads all of these properties when it decodes, and writes them when it encodes. See
[Spatial & Atmos objects](../library/spatial-and-atmos.md) for the API.

Two facts about OAMD are important when you read streams from *other sources*:

- **A programme does not always have objects.** OAMD can also describe a *bed*, for example a fixed 7.1.4
  speaker layout. The coding is the same as for objects, but each one stays at a speaker. Most
  channel-based immersive (CBI) Atmos content has this form. JOC reconstructs its eleven non-LFE channels
  from the 5.1 downmix.

    `forge atmos-cbi` makes this form from a WAV file with a 5.1.4, 7.1.4 or 9.1.6 bed. See
    [Spatial & Atmos objects](../library/spatial-and-atmos.md#channel-based-immersive-cbi-beds) for the
    API and [CLI commands](../forge/cli/commands.md) for the command.

    This is not the same as `bed51`. `atmos-cbi` writes the OAMD and JOC container (`program.bed != 0`), and
    a decoder with JOC reconstructs the object layer. `bed51` does not write the container.

- **A frame can have more than one metadata update.** Each update block starts at its own offset in the
  frame. It can also give positions as steps from the previous block. Thus an object can have more than one
  position in 32 ms.

## EMDF

**EMDF** (Extensible Metadata Delivery Format) is the container format for the OAMD and the JOC side
information. It is in the auxiliary data and in the skip field of each block. The standard tells older
decoders to skip these parts of the E-AC-3 bitstream.

This is *how* the format stays compatible with older decoders. An old decoder skips the EMDF container and
plays the 5.1 bed.

## Taking the object layer back out

It is also easy to remove the object layer. The bed **is** the full mix, and the object layer is only in
skip fields. To change a DD+ JOC stream back to a plain DD+ 5.1 stream, you remove the container. This
does not decode or encode the audio again, and the quality does not change. The command is `forge
strip-objects in.ec3 out.ec3`. The result decodes to the same PCM samples (see
[Object-layer strip](../library/decoding.md#object-layer-strip)).

This is useful for delivery. Apple's HLS authoring rules ask for an equivalent 5.1 bitstream with each
Atmos rendition, in the same `#EXT-X-MEDIA` group. A client that cannot render objects can then select
the 5.1 stream. `forge fmp4 … fallback-51` writes the two from one source stream.

## The fallback rule: objects, or nothing

A stream **carries objects, or it does not have the container**. The container must not be empty, and a
stream without a container must not say that it has objects. Two different parts of the stream show that
there is an object layer, and they must agree:

- The **EMDF container**. Some decoders *validate* the protection field of the container. If such a
  decoder finds the sync word of the container, it expects to decode objects. If the field is not correct,
  it can refuse the full stream and not play the bed. Thus an empty container is worse than no container.
  Without a container, that decoder plays the usual 5.1.

    `forge atmos ... bed51` and `AtmosConfig::emit_object_metadata` are for this condition. Receivers are
    not all the same. In the
    [Raspberry Pi test](../platforms/raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver), the Atmos
    receiver played the 5.1 bed of a stream with an unsigned container.

- The **`addbsi` object marker**, which is some bits in the bitstream header. ETSI TS 103 420 calls them
  `flag_ec3_extension_type_a` (§8.3.1) and `complexity_index_type_a` (§8.3.2.2). A *reader*, which does not
  decode the audio, has only this marker. These parts use it:
    - the report of `iclforge::ac3::io::scan`
    - the Dolby Atmos extension of the MP4 `dec3` box
    - the HLS `CHANNELS="<N>/JOC"` attribute
    - FFmpeg, when it reports "Dolby Digital Plus + Dolby Atmos".

    If a stream has the marker but no container, it tells other software about an object layer that is
    not there.

Thus the encoder writes the marker and the container, or it writes neither. `strip-objects` removes the
two for the same reason. A 5.1 fallback from an Atmos encode also has no container.

## Two limitations

Object coding has two important limits.

**JOC cannot fully divide objects that have the same direction.** It reconstructs each object as a
combination of the five bed channels. Two objects with the same direction but different heights have the
same gains in the bed. No matrix can divide them into two signals again. The reconstruction divides their
total energy between them by power.

All parametric object coding has this limit, and it is not a defect in this encoder. The side information
tells the decoder *how much* energy came from each direction. It is not a recording of each object.

**Dolby's own decoder also checks an authenticity tag, and you must supply the key for that tag.** The
specification does not include this check. A Dolby-licensed decoder looks for a keyed HMAC in the EMDF
protection field before it decodes objects. If the tag is not there, or is not valid, the decoder plays
only the 5.1 bed. A stream from this encoder agrees with the specification, independent tools validate it,
and the bed decodes correctly. The check is about authenticity, not about correctness.

The signer that makes the tag is in this repository (`iclforge::ac3::signing`). Its HMAC construction and
the layout of the signed data are clean-room work. You supply **only** the key, at runtime. The project
never contains a key.

If your key agrees with the key of the decoder, the decoder reconstructs the
objects. If not, the stream continues to be a valid Atmos stream that plays as 5.1 on that decoder. See
[Object signing](object-signing.md) for the full explanation and the procedure.

!!! example "See it in code"
    - [Spatial & Atmos objects](../library/spatial-and-atmos.md)
    - [Object signing](object-signing.md): the EMDF protection tag and how to supply a key
    - [CLI commands](../forge/cli/commands.md): the `atmos`, `atmos-encode` and `atmos-cbi`
      commands
    - [Objects & motion (GUI)](../forge/gui/objects-and-motion.md)

---

Go back to [AC-3 & E-AC-3](ac3-eac3.md), or to the [Concepts overview](index.md).
