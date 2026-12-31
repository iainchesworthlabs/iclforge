# IAMF reading and writing: `iclforge::containers::iamf`

`iclforge::containers::iamf`, a part of `iclforge::containers`, reads and writes IAMF v2.0.0. IAMF (Immersive Audio Model and Formats) is the format of AOM for Eclipsa Audio. This part does not use `iclforge::ac3`, and does not know AC-3, E-AC-3 or JOC. Its input is PCM.

**What you can put in IAMF.** The codecs of IAMF are Opus, AAC-LC, FLAC and LPCM. It cannot contain E-AC-3. Thus there are two methods:

- **Channels.** Decode a stream with a 7.1.4 layout (`iclforge::ac3::plan::LayoutId::k714`). `iclforge::ac3::Eac3Decoder::decode_access_unit` gives you the 12 channels. Change their sequence, and give them to this library as PCM.
- **Objects** (v2.0). Give the library mono PCM and positions for each object.

**A different route is ADM.** The `iamf-tools` encoder of AOM reads ADM files from [`write_bw64()`](adm.md). That route needs a second encoder, and applies only to what our ADM writer can write (programmes with only dynamic objects, and Cartesian positions).

**The build.** `ICLFORGE_BUILD_IAMF` is on by default, because this part needs no other library. In the vcpkg port and the Conan recipe, it is off by default. To add it, use `vcpkg install iclforge[iamf]`, or `-o "iclforge/*:iamf=True"` ([Using the libraries](index.md)).

## Layers

| Header | Contents |
|---|---|
| `iamf.hpp` | The usual functions, in the next table |
| `model.hpp` | The elements as plain data: `Sequence` (the Descriptors and the Temporal Units), `CodecConfig`, `AudioElement`, `MixPresentation`, `ParameterBlock`, `AudioFrame` with its trim, and `Metadata`. The Q7.8 gains and the positions have the values of the bitstream. |
| `sequence.hpp` | The bytes of the OBUs. `write_sequence()` and `read_sequence()` are for a raw OBU stream, and there are functions for the Descriptors and for one Temporal Unit. `layout_info()` and `expanded_layout_info()` give the sequence of the substreams for each layout. |
| `container.hpp` | ISO-BMFF: `write_isobmff()`, `read_isobmff()` (the first IA track), `read_isobmff_tracks()` (all IA tracks) and `FragmentedWriter` |

These are the functions in `iamf.hpp`:

| Function | Use |
|---|---|
| `mux()` | Write a 7.1.4 programme |
| `mux_objects()` | Write objects |
| `mux_coded()` | Write packets from your Opus, AAC-LC or FLAC encoder. `opus_decoder_config()`, `aac_lc_decoder_config()` and `flac_decoder_config()` make the configuration. |
| `build_sequence()`, `build_object_sequence()`, `build_coded_sequence()` | Get the `Sequence` of each, without a file |
| `decode_pcm()` | Read the audio of an element. `DecodeOptions` selects a layer. |
| `reconstruct_channels()` | Make the channels again from substreams that your codec decoded |

```cpp
iclforge::containers::iamf::AudioTrack track{.samples_per_frame = iclforge::ac3::kSamplesPerFrame};
std::vector<iclforge::containers::iamf::Frame> frames;
// ... frames.push_back(...) for each temporal unit ...

const auto file = iclforge::containers::iamf::mux(track, frames);
if (!file) {
    fmt::printf("iclforge::containers::iamf::mux failed: %.*s\n", static_cast<int>(iclforge::containers::iamf::describe(file.error()).size()),
                iclforge::containers::iamf::describe(file.error()).data());
    return 1;
}
```

Full programs:

- [`examples/mux_iamf.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_iamf.cpp) encodes a 7.1.4 E-AC-3 access unit and decodes it with `iclforge::ac3::Eac3Decoder`. Then it changes the channel sequence and writes the IAMF file.
- [`examples/iamf_objects.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/iamf_objects.cpp) writes objects as a file, a raw OBU stream and fragments, and reads each of them.

## The permutation a caller does (7.1.4)

`iclforge::containers::iamf::Frame::channels` has the sequence of IAMF §3.6.2 (`loudspeaker_layout` = 7, "7.1.4ch"): **L, C, R, Lss, Rss, Lrs, Rrs, Ltf, Rtf, Ltb, Rtb, LFE**. The channels of `iclforge::ac3::DecodedAccessUnit` have the sequence of the *bits* in Table E2.5 (`DecodedAccessUnit::layout`). This is also different from WAV. To convert them, call `layout.index_of(Location::kX)` one time for each IAMF channel:

```cpp
constexpr std::array<Location, 12> kIamf714Order{
    Location::kLeft,   Location::kCentre, Location::kRight,
    Location::kLeftSurround, Location::kRightSurround,
    Location::kLrs,    Location::kRrs,
    Location::kVhl,    Location::kVhr,   // Table E2.5's front-height pair = IAMF's Ltf/Rtf
    Location::kLts,    Location::kRts,   // Table E2.5's rear-height pair  = IAMF's Ltb/Rtb
    Location::kLfe,
};
```

This table is in the example and not in the library, because the library does not know the codec. In the same way, the caller makes the `codec_config` for `iclforge::containers::mp4::AudioTrack` (with `iclforge::ac3::io::build_codec_config_box`).

## What gets written

Each field is from the IAMF v2.0.0 specification, and the code in `libs/containers/src/iamf/` names the structure. This is the clean-room rule of the project. We used `libiamf`, FFmpeg and the Open Audio Renderer of AOM only to examine the output.

| Part | Contents |
|---|---|
| **IA Sequence Header OBU** | The Simple Profile for 7.1.4, and Base-Advanced for objects (a maximum of 18 channels). With `model.hpp`, you can set any profile. |
| **Codec Config OBU** | `ipcm` with 16, 24 or 32 bits, at the sample rates of the LPCM configuration. `Opus`, `mp4a` and `fLaC` have their `decoder_config` bytes ([Carrying Opus, AAC-LC and FLAC](#carrying-opus-aac-lc-and-flac)). |
| **Audio Element OBU** | Channels (one or more layers), Ambisonics (mono and projection), and objects (one mono object or a stereo pair in a substream). `mux()` writes one layer of 7.1.4ch: seven substreams, of which five are pairs. |
| **Mix Presentation OBU** | Sub-mixes, the rendering configuration, the mix gains, the layouts with `LoudnessInfo()`, the tags and the optional fields. For objects, the rendering configuration defines the position parameters. |
| **Parameter Block OBUs** | Mix gain, demixing, recon gain, the six types of position and the momentary loudness, with all five types of animation. The blocks can have constant or listed durations. A static object needs no block. |
| **Audio Frame OBUs** | One for each substream in each Temporal Unit, with the trim fields. The first 18 substreams use the short types `OBU_IA_Audio_Frame_ID0..17`. |
| **Temporal Delimiter OBUs** | With `is_not_key_frame`, only in a raw OBU stream |
| **Metadata OBUs** | ITU-T T.35 and IAMF tags, in the Descriptors and in a Temporal Unit |

- **Loudness.** The library does not measure it. You supply the values in `AudioTrack::stereo_loudness` and `layout_714_loudness`.
- **Shared parameters.** Two or more definitions can use one `parameter_id` if they have the same type and the same `ParamDefinition`. One Parameter Block then applies to all of them. If the definitions are not the same, `write_descriptors()` gives `kBadDescriptor`. Each recon gain definition must have its own `parameter_id`.
- **Unknown parameters.** The reader ignores a block with an unknown `parameter_id` or animation type, as the specification tells it to do.
- **Trim.** `AudioTrack::trim_start_samples` and `trim_end_samples` become the trim of the Audio Frames, shorter IA Samples, and an `edts`/`elst` box. If a programme does not fill its last frame, the writer adds samples and trims them.

**The three outputs:**

- **ISO-BMFF** (`write_isobmff()`): a file with the brand `iamf` and one `trak` (6.2.1). It has an `iamf` sample entry with an `iacb` box for the Descriptors, and one IA Sample for each Temporal Unit. If necessary, it also has an `stss` box, the `roll` sample group for Opus and AAC-LC (6.2.2), and 64-bit offsets and sizes. `IsobmffOptions::large_mdat` selects the 64-bit header for a small file.
- **Fragments** (`FragmentedWriter`): an initialization segment, and then one `moof` and `mdat` for each call. You can use each fragment immediately.
- **A raw OBU stream** (`write_sequence()`): the Descriptors, and then each Temporal Unit, with Temporal Delimiters if the units have them.

## What gets read

**`read_isobmff()`** reads files from this library and from other programs:

- sample tables, or `moof`/`trun` fragments with all their types of offset, size, duration and flag
- `co64`, `stss`, 32 and 64-bit `mdat` sizes, `edts`/`elst` and the `mdhd` timescale.

It reads the first IA track, and ignores the other tracks. `read_isobmff_tracks()` returns each IA track as a `Sequence`. A track can have Common Encryption (`enca` with the original format `iamf`). To read it, supply its key in `IsobmffReadOptions::keys` ([Protected files](../concepts/protected-files.md)). Without the key, the error is `kProtected`.

**`read_sequence()`** reads a raw OBU stream. It divides the Temporal Units at the Temporal Delimiters. If there are none, a new unit starts when a substream occurs again.

The two functions ignore redundant copies of the Descriptors, reserved OBUs, and unknown bytes at the end of an OBU. They stop at a second IA Sequence. For incorrect data, the error is `Error::kTruncated`, `kBadLeb128` or `kBadObu`. The remaining bytes set a limit for the memory that they use.

**`decode_pcm()`** changes an `ipcm` element into float channels, and applies the trim. It reads these elements:

- channels, with one layer in any layout of `layout_info()` or `expanded_layout_info()`
- channels with a maximum of six layers (refer to the next section)
- objects
- Ambisonics in mono mode.

## Scalable channel audio

An element with more than one layer has a base layout. Each subsequent Channel Group adds what the next layout needs, and the decoder calculates the other channels. `decode_pcm()` and `reconstruct_channels()` do the three steps of IAMF section 7.2. `DecodeOptions::layer` selects the layer, and the default is the last one, with the full layout:

1. **Gain** (7.2.1). The `output_gain` of each Channel Group applies to the channels in its `output_gain_flags`, as 10^(output_gain / (20 x 256)).
2. **De-mixer** (7.2.2). S1to2, S2to3, S3to5 and S5to7 make the surround channels. TF2toT2 and T2to4 make the height channels.
3. **Recon Gain** (7.2.3). The `recon_gain` applies to the channels in `recon_gain_flags`.

**The de-mixer** takes alpha, beta, gamma and delta from the `dmixp_mode` of the frame, and w(k) from `wIdx(k)`. If a frame has no demixing block, it uses `default_dmixp_mode` and `default_w`. The channels of a group and their sequence are from 3.6.2.2 and 3.6.2.3. If the layers do not follow the rule of 3.6.2.1, or the number of substreams is incorrect, the error is `kBadDescriptor`.

**The recon gain** has a moving average (N = 7) and a Hann window. The window has 60 samples for `Opus` and 64 for `mp4a`, as the specification recommends. For `ipcm` and `fLaC` there is no recommendation, and we use 12, which is what libiamf does. A channel without a flag does not change. `DecodeOptions::apply_recon_gain = false` gives the output of the de-mixer.

`decode_pcm()` reads only `ipcm`. For Opus, AAC-LC and FLAC, decode each substream with your own codec. Then give all the frames, without a trim, to `reconstruct_channels()`. It returns the same `DecodedElement`.

## Carrying Opus, AAC-LC and FLAC

The library does not encode or decode these codecs. Your encoder makes the packets, and the library writes all the other parts:

```cpp
iclforge::containers::iamf::CodedTrack track;
track.codec = iclforge::containers::iamf::CodedCodec::kOpus;
track.loudspeaker_layout = 1;      // Stereo: one coupled Audio Substream
track.trim_start_samples = 312;    // the encoder's pre-skip, also written into the Codec Config
std::vector<iclforge::containers::iamf::CodedFrame> frames;
// ... frames.push_back({{opus_packet_for_substream_0, ...}}) for each 20 ms ...
const auto file = iclforge::containers::iamf::mux_coded(track, frames);
```

- **The Codec Config** (3.13). `opus_decoder_config()` makes the ID Header of Opus. `aac_lc_decoder_config()` makes a DecoderConfigDescriptor for two channels and frames of 1024 lines. `flac_decoder_config()` makes a STREAMINFO with a constant block size.
- **`audio_roll_distance`** (3.5). It is -ceil(3840 / frame length) for Opus, -1 for AAC-LC and 0 for FLAC. An ISO-BMFF file has the applicable `roll` sample group.
- **One packet for each substream** in each Temporal Unit, in the sequence of `layout_info()` (pairs first).
- **The checks.** The library does not decode the packets, but examines these points. An Opus packet has one frame of `samples_per_frame` samples. A FLAC frame agrees with the STREAMINFO. An AAC packet is not empty. If not, the error is `kBadCodedPacket`.
- **One layer.** `build_coded_sequence()` writes one layer of channels, with `loudspeaker_layout` 0 to 8. For layers, Ambisonics or objects with these codecs, build the `Sequence` yourself.
- **To read a file,** use `read_isobmff()`, which puts the packets in `AudioFrame::data`. Decode them, and give the PCM to `reconstruct_channels()`. `examples/iamf_coded.cpp` shows all the steps with FLAC.
- **`codecs_string()`** gives the RFC 6381 string of 6.4, for example `iamf.000.000.Opus` or `iamf.000.000.mp4a.40.2`.

## What it does not cover

- **Encode or decode of Opus, AAC-LC or FLAC.** Use your own codec.
- **Rendering.** The Mix Presentations and the animated parameters are only data here. The Open Audio Renderer applies them (section 7.4).
- **Encryption of the output** (Common Encryption, 6.3). The library reads a protected track with your key, but does not write one. A packager can encrypt the file after this library writes it.
- **More than one IA track in the output.** An IA Sequence is one track (6.2.1), and the writers write one. `read_isobmff_tracks()` reads more than one.

## Checked against

**Channels, with FFmpeg 7.0.2.** We examined full, trimmed, fragmented and raw files. The demuxer reads the Audio Element, the Mix Presentation and each substream, and can write the file again. The first substream decodes to the input samples, to 24 bits. The trim is also correct: 46,400 of 48,000 samples stay after a trim of 1,500 and 100.

**Objects, with `libiamf`** (commit 67eaf12, `ipcm` only). `iamfdec` reads our files with objects, as raw OBUs and as MP4, and the two outputs are the same. The files contained objects at 0, 30 and −110 degrees, a pair, a raised object and an object in orbit. One file contained three elements in one mix. Each object comes out of the correct speakers at the correct level. The positions were polar.

**The other parts of v2.0.** No other program examined these: the Cartesian positions, and the structures that `iamfdec` does not show. The tests in `libs/containers/tests/iamf/` make OBU bytes by hand from the syntax, and write and read a Sequence with each structure. FFmpeg 7.0.2 reads only IAMF v1.0.0.

**Opus, AAC-LC and FLAC, with FFmpeg 8.0.1.** The programmes were stereo and 5.1. The packets were from `libopus`, the AAC encoder of FFmpeg and a simple FLAC packer. The decode of the IAMF file gives the same samples as the decode of the original files, with the correct trim. The FLAC samples are the same as the source.

In FFmpeg, use `-map 0:g:0` for the stream group. With `-map 0:<n>`, a dependent substream gives only one frame.

**Layers, with `libiamf`** (commit b276f43, built with `-DENABLE_BUILD_CODECS=OFF`, thus `ipcm` only). We decoded the same raw streams with `iamfdec -s<system> -disable_limiter` and with `decode_pcm()`, at the layout of each layer. The test had ten sequences of layers, all seven values of `dmixp_mode`, an output gain on two groups, and a recon gain on four channels.

All channels agree to 24 bits, except in the first 12 samples of each frame. There, libiamf applies the window to the de-mixed channels, also when the stream has no recon gain. The level then decreases by up to 6.8%. Our library applies the window only to channels with a flag, and thus a lossless stream stays exact. We had no other IAMF decoder for a comparison.

---

See also: [ADM / BW64 reading and writing](adm.md) for the other route to IAMF, [Muxing & sinks](muxing-and-sinks.md) for MP4 and Matroska, and [Decoding](decoding.md) for `iclforge::ac3::Eac3Decoder`.
