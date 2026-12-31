# TrueHD and MLP

This page explains **TrueHD** and **MLP** as ICL Forge implements them. Read the
[AC-3 & E-AC-3](ac3-eac3.md) page first. It explains the ideas that all multichannel formats use:
channels, the LFE, bit rate and frames.

## A lossless codec

AC-3, E-AC-3 and AC-4 are lossy. They remove the parts of the sound that a listener is least likely to
notice, and a decoder gives back something near the original. TrueHD and MLP are **lossless**. A
decoder gives back exactly the samples that the encoder received, bit for bit.

The disadvantage is the
size. The bit rate is much higher than that of E-AC-3, and it changes with the material. The default
maximum of the encoder is 18 Mbps, which is the Blu-ray maximum.

The two names are one family. **MLP** (Meridian Lossless Packing) is the older format, for DVD-Audio.
**TrueHD** is Dolby's version, for Blu-ray and HD DVD.

They have the same structure. The difference is a
marker at the start of the stream: `0xF8726FBA` for TrueHD and `0xF8726FBB` for MLP. The library reads
both and writes TrueHD.

```mermaid
graph LR
    PCM["PCM audio<br/>(up to 24 bit, 192 kHz)"] --> SH["Output shift<br/>drop low bits that are always zero"]
    SH --> MX["Matrices<br/>decorrelate channels"]
    MX --> FL["Prediction filters<br/>guess each sample from the last ones"]
    FL --> RS["Residual<br/>what the guess missed"]
    RS --> HF["Huffman or raw coding"]
    HF --> AU["Access units<br/>with a restart header now and then"]
```

Each step is exactly reversible, so a decoder does the steps in the opposite order. When the filters
predict well, the residual is small. This is how the codec makes the stream smaller.

## Access units, restarts and substreams

A TrueHD stream is a sequence of **access units**. Each access unit holds a fixed number of samples for
each channel: 40 at 44.1 and 48 kHz, 80 at 96 kHz, and 160 at 192 kHz. It starts with a short header
that gives its length and a check value.

Some access units start with a **major sync**, which gives the sample rate, the channels and the
substreams. A **restart header** resets the filters. If a decoder starts in the middle of a stream, it
gives no output until the next major sync and the next restart header. The default encoder setting puts
a restart in the stream every 128 access units. With a shorter interval, a player can seek more
quickly, but the stream is larger.

The stream divides the channels into a maximum of four **substreams**. Each substream adds to the
channels of the substreams before it.

The first substream carries a 2 channel presentation. The second
increases it to 6 channels, and the third to 8. Thus a player that plays only stereo reads only the
first substream. A fourth substream carries 16 channels. As a default, the decoder reads the first
three.

Each access unit has parity and CRC checks. Each restart interval has a **lossless check**, which is a
value that the decoder compares with the samples that it reconstructed. If one of these checks fails,
the stream is damaged. The decoder then reports the error and does not guess the samples.

## No published standard

ATSC and ETSI publish the standards for AC-3, E-AC-3 and AC-4. There is no such publication for TrueHD
and MLP. ICL Forge's TrueHD library, `iclforge::truehd`, comes from a specification that the owner of
the project supplied. This specification is not in the repository.

In some places the specification does not agree with itself or with real streams. In other places it
gives no information. The library records each of these places in
[`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md).
If a stream makes a decision necessary, the library does the same as FFmpeg's decoder. Thus the
clean-room statement for the other codecs does not apply to this codec
([Why this project exists](index.md#why-this-project-exists)).

It is easy to check a lossless codec. The decoded samples are equal to the source samples, or the
result is incorrect. FFmpeg's `truehd` and `mlp` encoders and its decoder are the independent check
([Validation: TrueHD](../verification.md#truehd-and-mlp)).

## Where a TrueHD stream travels

| Carriage | What ICL Forge does |
|---|---|
| A bare `.thd` or `.mlp` file | Reads and writes TrueHD and MLP |
| MP4 | An `mlpa` sample entry with a `dmlp` box, in both directions |
| Matroska | An `A_TRUEHD` track, in both directions |
| MPEG-2 transport stream | Blu-ray's `stream_type` `0x83`, in both directions |
| HDMI and S/PDIF | **MAT** (Metadata-enhanced Audio Transport): one burst of IEC 61937 data type 22 holds 24 access units. The library packs and unpacks the bursts. One receiver, an Onkyo TX-RZ740, played them from a Raspberry Pi and from a Shield. There is no recorded run on Windows or macOS |

The specification gives no byte layout for these containers. The library writes the same layout as
FFmpeg's muxer, so each container has one external reference.
[TrueHD in the containers](../library/muxing-and-sinks.md#truehd-in-the-containers) gives the details.

## Atmos in TrueHD

TrueHD and E-AC-3 carry Dolby Atmos in different ways. E-AC-3 carries Atmos as [JOC side
information](atmos-joc.md) in the usual stream. TrueHD carries it as a 16 channel substream and an
**evolution frame**. The evolution frame holds the object audio metadata, and it can also hold a content
signature.

ICL Forge decodes the 16 channel substream, and it reads the positions of the objects from the evolution
frame. `forge decode` can write the objects to files or put them on a speaker layout. `forge
truehd-atmos` writes an Atmos stream with a 7.1 bed and a maximum of 16 object channels.

This part is experimental. The open-source `truehdd` decoder reads the objects of our streams, but a
licensed decoder can refuse them. The owner's specification gives two different layouts for the evolution
frame. Substream 3 of the owner's discs decodes at 48 kHz, but we did not test 96 and 192 kHz. See
[Capabilities](../library/capabilities.md#truehd-and-mlp) for the parts that are complete and the parts
that are not.

## Where to go next

- [TrueHD and MLP in the library](../library/truehd.md): the decoder and encoder API and the checks.
- [Capabilities](../library/capabilities.md#truehd-and-mlp): what the library does and does not do.
- [Development status](../library/development-status.md#truehd-mlp): the status of each feature.
