# Concepts

This section explains the audio formats that ICL Forge uses. You do not have to know about codecs or
digital signal processing to read it.

This section explains only the ideas. The other parts of the documentation
([Library](../library/index.md), [CLI](../forge/cli/index.md), [GUI](../forge/gui/index.md)) show how
ICL Forge implements them in software.

## Why compress multichannel audio at all?

A CD track is stereo. It has two channels of **PCM** (pulse-code modulation) audio. PCM is a sequence
of sample values with no compression. The soundtrack of a film or a TV programme usually has more
channels: six for "5.1" surround, eight for "7.1", and sometimes more.

Six to eight channels of PCM are a large quantity of data. They use too much of the space on a DVD or
in a broadcast signal, and too much of the bandwidth of a video stream.

A compressed multichannel
format decreases these channels to a small part of their initial size. A decoder can decompress them
quickly enough to play them in real time. Thus a disc, a broadcast or a download can contain full
surround sound.

## One family, three names

The first three formats in ICL Forge are one family. Each format adds to the one before it:

- **AC-3** has the trademarked name **Dolby Digital**. It is the first format of the family, a standard
  from the 1990s for cinema, DVD and broadcast. It has a maximum of 5.1 channels: left, centre, right,
  left-surround, right-surround, and an LFE channel that contains only bass.
- **E-AC-3** ("Enhanced AC-3") has the trademarked name **Dolby Digital Plus**. It adds more channel
  layouts, 7.1 and larger. It also compresses more for the same audio quality, so it can put more
  channels in a lower bitrate.
- **Dolby Atmos in E-AC-3** is a layer of objects in an E-AC-3 stream. An *object* is a sound that has
  a position in three-dimensional space. **JOC** (Joint Object Coding) puts the object information in
  the E-AC-3 stream.

```mermaid
graph LR
    PCM["PCM audio<br/>(raw, uncompressed)"] --> AC3["AC-3<br/>a.k.a. Dolby Digital<br/>up to 5.1 channels"]
    AC3 --> EAC3["E-AC-3<br/>a.k.a. Dolby Digital Plus<br/>more channels, tighter compression"]
    EAC3 --> ATMOS["E-AC-3 + Atmos objects<br/>JOC side info<br/>adds 3D-positioned sounds"]
```

Each arrow adds something. E-AC-3 is AC-3 with more tools, and Atmos is E-AC-3 with a layer of
objects. A Dolby Digital Plus decoder that does not know about Atmos can also play an Atmos stream. It
plays the usual 5.1 mix and ignores the data that it does not know.

The [AC-3 & E-AC-3](ac3-eac3.md) page explains the first two formats, and [Atmos & JOC](atmos-joc.md)
explains the third.

## A separate codec: AC-4

**AC-4** is not a part of that family. ETSI TS 103 190 gives it a different bitstream syntax, so an
AC-3 or E-AC-3 decoder cannot read it. An AC-4 stream can contain more than one **presentation**, for
example for different languages or for audio description.

The playback system sets the output level,
and there are two methods to code objects. The [AC-4](ac4.md) page explains the format and shows which
parts of it ICL Forge implements.

## A lossless codec: TrueHD and MLP

**TrueHD** and **MLP** are a different family. TrueHD is Dolby's lossless format for Blu-ray, and MLP
is the older format on DVD-Audio. Their compression has no loss: a decoder gives back exactly the
samples that went in. The bit rate is much higher than that of E-AC-3 or AC-4.

These formats have no
openly published standard. ICL Forge reads and writes TrueHD and MLP from a specification that
its owner supplied. The [TrueHD and MLP](truehd.md) page explains the formats and shows which parts of
them ICL Forge implements.

!!! note "Trademarks and standards"
    "Dolby", "Dolby Digital", "Dolby TrueHD" and "Dolby Atmos" are trademarks of Dolby Laboratories.
    ICL Forge implements the openly published standards for AC-3, E-AC-3, Atmos and AC-4. These are ATSC
    A/52:2018 (E-AC-3 is its normative Annex E), ETSI TS 102 366, ETSI TS 103 420, and ETSI TS
    103 190 (AC-4). It implements TrueHD from a specification that the owner of the project supplied.
    The code and the documentation use the technical names AC-3, E-AC-3, AC-4 and TrueHD. ICL Forge is
    not affiliated with, endorsed by, or certified by Dolby Laboratories.

## Why this project exists

The purpose of ICL Forge is to understand these formats from first principles. To do this, it
implements the standards directly. It does not wrap or extend other tools.

The AC-3, E-AC-3 and AC-4 codecs are a clean-room implementation. Their only source is the published
standards above, not the code of a different codec. TrueHD has no published standard, so that codec
comes from the owner's specification. The project records each place where the specification and real
streams do not agree ([TrueHD and MLP](truehd.md#no-published-standard)).

ICL Forge links no other codec library, and it does not use FFmpeg to build or to run. The developers
use FFmpeg only as an independent check.

FFmpeg's decoder checks the output of the AC-3 and E-AC-3
encoders. FFmpeg's TrueHD encoder and decoder check the TrueHD codec
([Validation: TrueHD](../verification.md#truehd-and-mlp)). FFmpeg has no AC-4 decoder, so the project
uses other checks for AC-4 ([Validation: AC-4](../verification.md#ac-4)).

## Where to go next

- [AC-3 & E-AC-3](ac3-eac3.md): frames, channel layouts, bitrate, and the tools that E-AC-3 adds to
  AC-3.
- [Atmos & JOC](atmos-joc.md): how a usual E-AC-3 stream carries objects, and two limits of object
  coding.
- [Object signing](object-signing.md): the keyed EMDF protection tag that a licensed decoder checks
  before it reconstructs objects. This page also tells you why the project supplies the algorithm but
  not the key, and how to sign a stream.
- [Protected files](protected-files.md): how to read a file with encrypted audio, if you have its keys.
- [AC-4](ac4.md): a separate codec. The page explains frames, presentations and coding tools, and shows
  what the library decodes and encodes.
- [TrueHD and MLP](truehd.md): a lossless codec. The page explains access units, restarts, substreams
  and containers, and shows what the library decodes and encodes.

After you read these pages, see [Capabilities](../library/capabilities.md) for a list of the
implemented parts. [Forge](../forge/index.md), [Crucible](../crucible/index.md), and
[Hearth](../hearth/index.md) use the library to decode and encode.
