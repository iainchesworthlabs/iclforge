# Capabilities and limitations

This page tells you what the library encodes, decodes, examines and measures, with the section of the standard for each function. It also gives the limits that have an effect on how you can use the output. This page and [Validation](../verification.md) are the reference ([Contributing](../contributing.md)). A new function or a new limit must be here first, and the other pages only give a summary.

- For a short view of what is complete, partial or not started, refer to [Development status](development-status.md). It also has a list of open differences from the standards ([Standards cross-check](development-status.md#standards-cross-check)).
- For the functions of each application, refer to [Application coverage](application-coverage.md).

This page includes `iclforge::ac3` and the other libraries, and `iclforge::audio`, which is never installed. [Forge](../forge/index.md) (`forge` and `forge-gui`) and [Crucible](../crucible/index.md) use the codecs through the public API ([What it is](index.md)), and link `iclforge::audio` directly.

## What it does

### Encoding

This table is for AC-3 and E-AC-3. The AC-4 encoder is in [Other](#other), and the TrueHD encoder in [TrueHD and MLP](#truehd-and-mlp).

| | AC-3 (bsid 8) | E-AC-3 (bsid 16) |
|---|---|---|
| Coding modes | 1+1 dual mono, 1/0, 2/0, 3/0, 2/1, 3/1, 2/2, 3/2, with or without LFE (1+1 has none) | The same, and also 7.1, 5.1.2, 5.1.4 and 7.1.4 with dependent substreams |
| Programmes in a stream | One | A maximum of eight independent substreams (I0 to I7, §E2.3.1.2). Each has its own layout, dialnorm and metadata (`programmeN=`). All have the same sample rate and number of blocks. |
| Sample rates | 48, 44.1, 32 kHz | 48, 44.1, 32 kHz, and also 24, 22.05 and 16 kHz (`fscod2`) |
| Bit rates | Constant: the 19 rates of Table 5.18, 32 to 640 kbit/s | Constant (the same 19 for each substream), or variable with a quality and optional limits |
| Transform | Long (512 points) or short (2 x 256 points) blocks with a KBD window. A transient detector (§8.2.2) selects them for each block and channel. | The same |
| Exponents | D15, D25 or D45, selected for each block (§8.2.8) | The same rule, written as a code of Table E2.10 (`expstre` 0) or for each block (`expstre` 1) |
| Coupling | Yes (§7.4). The frequencies are automatic, or you set them. | Yes (§E3.3) |
| Selection of the tools | Rematrixing and delta bit allocation are automatic | `auto` selects coupling, spectral extension and AHT for each frame, from the bit rate **and** the spectrum ([How `auto` chooses](encoding-eac3.md#how-auto-chooses)) |
| Bit allocation parameters | Those of §8.2.12, but with a `dbpbcod` of 3 because of our measurements | The same. The encoder sends them (`bamode` 1, 17 bits in a frame), because the defaults of Table E1.4 are different. |
| Delta bit allocation | Automatic (§7.2.2.6) | Automatic |
| Dither | `dithflag` for each channel and block, from the content (§7.3.4) | The same, but not in a frame with spectral extension |
| Rematrixing | Yes, for 2/0 (§7.5.3) | Yes, for 2/0, in the bands of Table 7.25 below coupling and spectral extension |
| Annex E tools | None | Spectral extension (§E3.6), enhanced coupling (§E3.5), adaptive hybrid transform with GAQ (§E3.4), transient pre-noise processing (§3.7) |
| Objects | In a 5.1 bed, without metadata | OAMD and JOC in an EMDF container (TS 103 420) |

**The coding mode of a WAV.** The number of channels is not sufficient. Three channels can be 3/0 (FL FR FC) or 2/1 (FL FR BC). Four can be 2/2 (FL FR BL BR) or 3/1 (FL FR FC BC). The `dwChannelMask` in the header tells the encoder which one it is.

- The downmix then uses the coefficients of that mode (§7.8).
- `decode` writes the mask for three or more channels. Thus its output encodes to the same mode again.
- Without a mask, the number of channels gives the layout: L R C, L R Ls Rs, L R C Ls Rs, or 5.1. For a different mode, use a list from Table E2.5 (`layout=L,R,Cs`).

**44.1 kHz.** A constant bit rate needs frames with a size that is not a full number. The AC-3 encoder uses the two sizes of Table 5.18 in turn, and the mean rate is exact. E-AC-3 does not need this, because `frmsiz` gives the size.

**Block switching.** The detector of §8.2.2 has a high-pass filter at 8 kHz, and compares the peaks of 256, 128 and 64 samples. It examines each block of each full-bandwidth channel, and not the LFE. A channel that switches in a frame has no coupling in that frame. The other channels continue to use coupling (`chincpl`).

**Dither.** The decoder makes the value of a bin that has no bits (§7.3.4). It is zero, or a random value at the level of the exponent. A row of zeros is a hole in the spectrum, but dither in a silent bin is additional noise. Thus the encoder compares the energy that is lost with the energy of the dither. It selects dither only if the lost energy is the same or more.

- Digital silence never has dither.
- A channel that switched its block has none, because the noise would go across the transient. In the reference stream in `testdata/external-baseline/`, the encoder of Dolby does the same.
- An E-AC-3 frame with spectral extension has none, because the encoder must know the exact output of the decoder there.

**Delta bit allocation.** The encoder compares the masking curve from the exponents with that from the real coefficients. It corrects each band with a difference of 6 dB or more (one step of Table 5.17). This includes the coupling channel, but not the LFE.

- An AHT stream has no corrections. Our measurements were worse with them at each point.
- E-AC-3 encodes the frame with and without the corrections, and keeps the better SNR offset.
- The decoder accepts corrections on each channel.

### Metadata

These fields are for AC-3 and E-AC-3. For AC-4, refer to [What the decoder reports](ac4.md#what-the-decoder-reports) and [Encoding a stream](ac4.md#encoding-a-stream).

| Field | Section | Function here |
|---|---|---|
| `dynrng` | §7.7.1 | The DRC for each block, from a compressor with an RMS detector. There are five profiles: `film-standard`, `film-light`, `music-standard`, `music-light` and `speech`. A/52 gives no curve. The profiles are those of ETSI TS 103 190-1 Table 162. How fast the gain follows the level is from this project. |
| `compr` | §7.7.2 | Heavy compression. It is a limiter for the peak of the mono downmix (§7.8). The code is always rounded down, to stay below the limit. The detector includes the MDCT overlap of the previous frame. |
| `dialnorm` | §5.4.2.8 | From a measurement with ITU-R BS.1770-4, or your own value. A/52 gives no method. |
| Downmix levels | Tables 5.9, 5.10, E1.2, D2.2 to D2.6 | `cmixlev` and `surmixlev` of AC-3. Separate levels for Lt/Rt and Lo/Ro, and the preferred downmix, in `mixmdate` of E-AC-3 and `xbsi1` of AC-3 Annex D. |
| Programme mixing | Table E1.2, §E2.3.1.12 to §E2.3.1.61 | The remainder of `mixmdate`: the gains for the programme and the other programme, the `mixdef` block, the pan, and the values for each block. `AssociatedServiceMixer` uses them to mix an audio description or a commentary. |
| Service and production | §5.4.2.2 to §5.4.2.28, Table E1.2 | `bsmod`, `dsurmod`, `dsurexmod`, `dheadphonmod`, `adconvtyp`, the mixing level and the room type, `copyrightb`, `origbs`, `langcod`, the time code, and `sourcefscod` of E-AC-3. AC-3 has these in its bsi, and some only with Annex D. E-AC-3 has them in `infomdat`. |
| Annex D alternate syntax | Annex D, `bsid` 6 | `xbsi1` and `xbsi2` replace the two time code fields of AC-3, which nobody used as planned (§D1). The encoder and the decoder have them. An older decoder reads them as a time code and ignores them (§D3.2). |

### Decoding

This section is for AC-3 and E-AC-3. The AC-4 decoder is in [Other](#other), and the TrueHD decoder in [TrueHD and MLP](#truehd-and-mlp).

The decoder uses the same tables, bit allocation, exponents and IMDCT as the encoder. It reads:

- AC-3 (bsid 8 or less) and E-AC-3 (bsid 11 to 16)
- dependent substreams with their `chanmap`, and the render of §E3.8.2
- one programme of a stream with more than one (`DecoderConfig::programme`). `AssociatedServiceMixer` can mix a second one into it (§E3.10).
- all the Annex E tools in the [table above](#encoding), alone or together, in each layout up to 7.1.4.

**Transient pre-noise processing** adds a delay of 1536 samples for each substream that uses it. `Eac3Decoder::decode_access_unit` waits for the substreams with this delay, and always puts the correct ones together.

**The output stage** (`iclforge/ac3/decoder/output.hpp`) is off by default. It has:

- the normalization of the dialnorm to −31 dBFS (§5.4.2.8)
- the Lo/Ro, Lt/Rt and mono downmixes of §7.8 with the levels of the stream, with or without the LFE. The surround of Lt/Rt has a shift of 90°.
- the line and RF modes of §7.7, with a protection from overload in RF mode
- wide layouts, which it first changes to the nearest AC-3 mode.

We compared it with the `-ac 2` output of FFmpeg.

**Error concealment** (§7.10) is optional. It replaces a damaged frame with a repeat that fades, or with silence, and the result tells you this. If a *dependent* substream is damaged, the decoder gives the bed.

**`DecoderConfig::diagnostics`** is a function that the decoder calls for an incorrect CRC or an unknown EMDF payload id (§H.2.2). It allocates nothing, and is also in the minimum-footprint profile.

### TrueHD and MLP

`iclforge::truehd` reads and decodes TrueHD and MLP without loss ([TrueHD and MLP](truehd.md)). We wrote it from the TrueHD (MLP) Reference Specification v3.9. `libs/truehd/ERRATA.md` tells you where the specification and the streams do not agree.

| Function | Status | Compared with |
|---|---|---|
| Access units, major sync (CRC-16), substream directory, restart header (CRC-8), segment parity and CRC-8 | Read and written | The strict decode of FFmpeg |
| Substreams 0 to 2 (a maximum of 8 channels), 44.1 to 192 kHz, 16 and 24 bits, MLP and TrueHD | Decoded | FFmpeg: 25 streams, sample for sample |
| FIR prediction, Huffman and raw residuals, one matrix set, quantizer step, output shift, lossless check | Decoded | FFmpeg |
| IIR filter, LSB bypass, more than one matrix, a different `ch_assign`, an output shift (also negative), 16-bit MLP words, block data length | Decoded | FFmpeg with streams that we made, sample for sample (`verify_truehd_interop.py --handbuilt`). FFmpeg does not apply the negative shift and the low bits of 16-bit MLP. |
| Extra data, and the DRC word of the directory | Decoded. The extra data stays as bytes. | **Nothing**. FFmpeg decodes the streams, but does not show these fields. |
| End-of-stream marker in each unit, the two types of terminator, substream 3 with 16 channels | Decoded | **Nothing**. FFmpeg does not decode these streams. |
| Noise generator 0 (`0x31EA`) | Decoded | FFmpeg with a stream that we made, sample for sample (provisional) |
| Noise generator 1 (`0x31EB`), the table of TH spec §17.4, a matrix noise shift, LSB bypass | Decoded | FFmpeg with our streams at 48, 96 and 192 kHz (ERRATA entry 44, question 43) |
| Other bytes before the first major sync | Ignored (a maximum of 64 KiB), with a warning | Two streams with such bytes |
| Heavy DRC in the restart header | Not read | The specification does not put it there |
| Encoder: 1 to 8 channels, 44.1 to 192 kHz, 16, 20 and 24 bits, FIR prediction, matrices, extra data, self-check | Written (`forge truehd-encode`, `iclforge_truehd_encoder_*`) | FFmpeg, sample for sample (43 cases and a fuzz test) |
| Encoder: MLP, 1 to 6 channels in one substream, 44.1 to 192 kHz, 16, 20 and 24 bits | Written (`forge truehd-encode` with a `.mlp` output, C++ library, C API and the bindings) | FFmpeg, sample for sample (11 cases) |
| Encoder: the presentations with 2 and 6 channels as downmixes (`DownmixMode::kStandard`) | Written | FFmpeg for the full presentation. There is no reference for the downmix. |
| Encoder: IIR filter, LSB bypass, negative output shift, heavy DRC, noise | Refused with a reason | No reference |
| Containers: MP4, Matroska, MPEG-TS (Blu-ray), IEC 61937 MAT | Written and read | FFmpeg, bit for bit. There is no reference to read MAT. |
| `forge`: `decode`, `probe`, `levels`, `loudness`, `mkv`, `mp4`, `ts`, `spdif`, `unspdif`, `demux`, `remux`, `truehd-encode`, `truehd-atmos` | Available | FFmpeg, in three CI checks |
| `forge`: `metadata`, `normalize`, `qc`, and the channel meaning in `probe` and `truehd-encode` (TH spec §14) | Available, provisional | FFmpeg for the audio. There is no reference for the meaning of the values. |
| `forge`: `play`, `monitor`, `transcode` (to AC-3, E-AC-3 or AC-4), and project files | Available. `play` sends MAT to a receiver, or plays the decode. | The tests of `forge`. There is no recorded run of `play` with a receiver. |
| `forge`: `fmp4` | Refused (exit status 1) with a reason | No reference |
| C API: decode and encode | `iclforge_truehd_*` | The SHA-256 of FFmpeg |
| Atmos: substream 3 (16 channels), the object metadata and the evolution frame | Provisional. Refer to the text below. | The lossless check of the stream, a Python version, and FFmpeg for the bed. The object channels of three streams from Dolby's encoder are the same as the output of the Dolby Reference Player. The open-source `truehdd` decoder reads the objects and the positions that our encoder writes (`libs/truehd/ERRATA.md` entries 60 to 69, and 104). |
| A tag in the evolution frame | Available (`iclforge::truehd::signing`, and `sign-objects`, `verify-objects` and `gate-objects` in `forge`), with your own key. It is not the method of Dolby ([Object signing](../concepts/object-signing.md#sibling-truehd-evolution)). | A Python version that writes the same bytes |
| The content signature of the specification | Not available | The specification does not confirm the layout ([Signing](signing.md#the-seam-for-other-codecs)) |
| `mlpa` tracks with Common Encryption | Read with your key, with the code for the other codecs ([Protected files](../concepts/protected-files.md)) | Files that this project encrypted |
| Python, JavaScript (WebAssembly) and Rust | Probe, scan, decode and encode, with MLP, the Atmos objects and the metadata edits. | The tests of each binding |
| Forge GUI | Plays, examines and encodes TrueHD. Plays and examines MLP. | The tests of the GUI |
| Hearth | Plays TrueHD and MLP. Sends MAT to a receiver through ALSA and PipeWire, and access units to sinks. | One receiver, an Onkyo TX-RZ740, from a Raspberry Pi 4B |
| Hearth for Android | Sends MAT to the receiver, or decodes the stream if the receiver refuses it | For MAT, one run, from a Shield Pro to an Onkyo TX-RZ740 |
| Crucible | A TrueHD 5.1 output mode, which you select | Simulated devices, and no receiver |
| ESP32-P4 and ESP32-S3 | Available with `CONFIG_ICLFORGE_TRUEHD`, and in the published images since v0.13.0-beta.1. The P4 plays to 5.1, and the S3 only 2.0. | Runs on boards |

**Atmos in TrueHD.** The decoder gives substream 3 as 16 channels, and reads the evolution frame. `forge decode truehd-presentation=all` writes the channels, the objects (`objects_dir`, `adm_out`), and a render to speakers (`truehd-render=`). `forge truehd-atmos` and `AtmosConfig::object_channels` write a 7.1 bed and a maximum of 16 object channels. At 48 kHz, substream 3 of the commercial discs that we have decodes, and each lossless check passes. We did not test 96 and 192 kHz.

### Inspection

`iclforge::ac3::io::probe` (`forge probe`) describes a stream, and makes no audio. It shows:

- the bsid, the sample rate, the layout, `bsmod`, `chanmap`, the substreams and `numblkscod`
- the number of frames and units, the duration, the bit rate and its variation
- `dialnorm`, `compr` and `dynrng`, with their ranges
- the EMDF payloads, and the OAMD and JOC data with the number of objects
- if a tag is present, the CRC of each frame, and how frequently each tool is used.

It has two steps. First, `iclforge::ac3::io::read_frame_header` reads the header of each syncframe, also of a stream that the decoder refuses. Then the decoder reads all the fields with `DecoderConfig::skip_reconstruction`. An optional list shows the tools and the exponent strategies of each block, as `tools/references/eac3_parse.py` does.

`json=1` gives a JSON document with a stable format ([Commands](../forge/cli/commands.md)). The memory does not increase with the length of the stream.

### Research trace export

`iclforge::ac3::verify::FrameTrace` and `Eac3AccessUnitTrace` (`iclforge/ac3/verify/mirror.hpp`, `eac3_mirror.hpp`) contain the data of each block: the exponents, the bit allocation, the masking curve (§7.2.2.6) and the SNR offset. Attach one to `DecoderConfig::trace` or `eac3_trace`.

`append_trace_csv` and `append_trace_json_lines` (`iclforge/ac3/verify/trace_export.hpp`) write it as a table, with one line for each value: frame, substream, block, stream, kind, index, value. `kind` is `exponent`, `bap`, `mask` or `snr_offset`.

In Python, use `ac3.verify.trace_to_csv` or `trace_to_json_lines`. For Parquet, read the result with `pandas` and call `.to_parquet()`.

### Other

**The AC-3 and E-AC-3 tools:**

| Component | Function |
|---|---|
| `iclforge::ac3::io::scan` | Finds the access units of a stream and describes it, for each programme. `iclforge::ac3::io::read_frame_header` does this for one syncframe. |
| `iclforge::ac3::io::probe` | The description of the stream (`forge probe`), as a table or as JSON. |
| `iclforge::ac3::io::strip_objects` | Removes the JOC and OAMD data without a decode. The audio of the bed stays the same, bit for bit. It reads each E-AC-3 frame that the decoder can read, and also Blu-ray 7.1 streams with an AC-3 core. Use it for the 5.1 version of an Atmos stream (`forge strip-objects`). |
| `iclforge::ac3::analysis` | Peak and RMS meters, and the energy vector of Gerzon on the ring of BS.775. |
| `iclforge::ac3::meta::qc` | Loudness QC (`forge qc`). It decodes a stream and measures it with BS.1770-4 and EBU Tech 3342. Then it compares the result with the `dialnorm` and `compr` of the stream. It can also compare with a specification: EBU R 128 s2, ATSC A/85, Netflix or Apple Music Atmos. |

**AC-4** ([AC-4](ac4.md), [Validation](../verification.md#ac-4)). `iclforge::ac4` uses nothing from `iclforge::ac3`, and has three parts:

- **The inspector** reads the sync frames, the TOC, the presentations and the substream groups, from a buffer or from a stream in parts. It makes the `dac4` box, the codec string and the values for HLS and DASH. It gives the audio and the OAMD substreams only as positions. `forge probe` uses it.
- **The decoder** decodes mono to 7.1, 7.0.4 to 9.1.4, 22.2 and objects, at each frame rate:
    - It has the output level, DRC, dialogue enhancement, the downmix, concealment and the mix of a presentation.
    - It refuses core decoding of 22.2, and a render of 22.2 to a different layout. At 96 and 192 kHz, it has only the SIMPLE mode with the output level and the downmix.
    - It can use `float` for a processor with a floating-point unit (`ICLFORGE_DECODE_SCALAR=float`). On all the committed streams, this agrees with `double` to 109 dB or better below the A-SPX crossover. Above it, the value is 37 dB or better (`testdata/ac4/scalar-agreement.json`).
    - The GUI and Hearth use it. The ESP32-P4 and the ESP32-S3 play AC-4 with `CONFIG_ICLFORGE_AC4`, and the P4 also places objects ([ESP32-P4](../platforms/bare-metal/esp32-p4.md#ac-4), [ESP32-S3](../platforms/bare-metal/esp32-s3.md#ac-4)).
- **The encoder** writes mono, stereo, 5.0, 5.1, 5.0.4 and 5.1.4, and more layouts and objects as experimental options ([Encoding objects](ac4.md#encoding-objects)):
    - It has a constant, average or variable bit rate, the metadata, and more than one substream and presentation.
    - `Encoder::refusal_reason()` tells you why it refuses a configuration.
    - The AC-4 tab of the GUI shows the `forge ac4-encode` command that writes the same bytes ([Format and channels](../forge/gui/format-and-channels.md#ac-4)).

**The AC-4 content signature** ([Signing](signing.md#ac-4-content-signing)). `iclforge::base::crypto` and `io/content_signature.hpp` of `iclforge::ac4` sign and verify a raw `.ac4` stream with ECDSA P-256 and SHA-256:

- You supply the private key and the certificates. The library contains none, and never saves yours.
- A signature is `kValid` only if you trust a certificate, a fingerprint or a key in it.
- It does not sign MP4 (CS spec v2.6 §8.3.2). There is no second signature, no check for cancelled certificates, and no digest other than SHA-256.
- **A signature with your key does not connect to the root of Dolby or PACE.** Thus a licensed Dolby decoder does not accept it as one from Dolby ([Object signing](../concepts/object-signing.md#sibling-ac-4)).

**Containers** ([Muxing & sinks](muxing-and-sinks.md)). These modules know no codec, and link nothing from `iclforge::ac3`:

| Component | Function |
|---|---|
| `iclforge::containers::matroska` | Writes and reads Matroska with one track. There is no codec ID for AC-4, or for an AC-3 core with E-AC-3 dependents, and the module refuses these. The reader decrypts a track with WebM encryption, if you supply the key. It decompresses a track that uses zlib or header stripping. |
| `iclforge::containers::mp4` | Writes and reads MP4. Refer to the list below. |
| `iclforge::containers::mp4::fragment`, `hls.hpp`, `dash.hpp` | Fragmented MP4 (CMAF) with the manifests for HLS and DASH, with the correct codec strings and the Atmos data. A playlist can have an Atmos and a 5.1 version. AC-4 follows TS 103 190-2 Annex H. `forge fmp4` uses this. |
| `iclforge::containers::mpegts` | Writes and reads an MPEG-2 transport stream with one programme, in the DVB, the ATSC or the Blu-ray profile. The Blu-ray profile can write an `.m2ts` file, and an AC-3 core with TrueHD. AC-4 is only in DVB. The reader gives the service data of the PMT, and descrambles DVB-CISSA and HLS SAMPLE-AES if you supply the key. A multiplex with more services is [out of scope](https://github.com/iainchesworthlabs/iclforge/blob/main/ROADMAP.md#out-of-scope). |
| `iclforge::containers::iec61937` | Bursts for S/PDIF and HDMI. AC-3 is the same as FFmpeg, byte for byte. We compared E-AC-3 with FFmpeg and with the documentation of Microsoft. AC-4 is from IEC 61937-14, and no device that we have accepts it. |
| `iclforge::containers`, TrueHD | MP4, Matroska, MPEG-TS and MAT, in the layouts of FFmpeg ([TrueHD in the containers](muxing-and-sinks.md#truehd-in-the-containers)). One receiver played MAT. No disc player read the files. |
| `iclforge::containers::iamf` | Writes and reads IAMF v2.0.0. Refer to the list below. |

In `iclforge::containers::mp4`:

- `iclforge::ac3::io::build_codec_config_box` makes the `dac3` or `dec3` box from the bitstream, with the Atmos data and `chan_loc` (ETSI TS 102 366 Annex F). `iclforge::ac4::build_dac4()` makes the `dac4` box.
- By default, the `dec3` box is for the first programme. For a track with all of them, use `build_codec_config_box(stream, BoxProgrammes::kAll)` and `iclforge::ac3::io::all_programme_access_units()`. `extract_programme()` makes one programme a separate stream.
- `demux()` reads a buffer, `Reader` a stream, and `demux_seekable()` a file with little memory.
- The reader decrypts a track with Common Encryption if you supply the key ([Protected files](../concepts/protected-files.md)). Without the key, it refuses the track (`DemuxError::kProtectedTrack`). The writers do not encrypt.

In `iclforge::containers::iamf` ([IAMF](iamf.md)):

- It writes PCM as channels (`mux()`, 7.1.4) and as objects that move (`mux_objects()`), to MP4, a raw stream or fragments (`FragmentedWriter`). It reads all three.
- It reads scalable channel elements and makes their layers again (`reconstruct_channels()`).
- It can contain Opus, AAC-LC and FLAC packets from your encoder (`mux_coded()`), but does not encode or decode them.
- IAMF does not permit E-AC-3. `examples/mux_iamf.cpp` decodes E-AC-3 to PCM for it.
- It does not render, and refuses a protected track.

**Masters:**

| Component | Function |
|---|---|
| `iclforge::iab` | Reads and writes the Immersive Audio Bitstream (SMPTE ST 2098-2), as `.iab` or in an MXF track file (ST 2067-201). This includes the lossless DLC audio. It also writes the IMF package around the track file (CPL, PKL and Asset Map). It is on by default ([IAB reading](iab.md)). |
| `iclforge::adm` | Reads and writes BW64 and RF64 with the Audio Definition Model (ITU-R BS.2088-1, BS.2076-2). It changes the beds and objects into the input of `iclforge::ac3::oba::AtmosEncoder`, and lists what it cannot keep (`forge atmos-adm`, [ADM bridging](adm-bridge.md)). It is off by default (`-DICLFORGE_BUILD_ADM=ON`), because it needs Boost, libbw64 and libadm. |

**Audio devices** (`iclforge::audio`):

| Component | Function |
|---|---|
| Capture | Records an input or the output of a device: WASAPI, ALSA, PipeWire, or CoreAudio (only inputs). |
| `iclforge::audio::PassthroughSink` | Sends a bitstream to a receiver, with WASAPI, ALSA, PipeWire, CoreAudio, or an `AudioTrack` on Android. AC-3 and E-AC-3 are on all of them. AC-4 is only on ALSA and Android. TrueHD (MAT) ran on ALSA, PipeWire and Android. Windows, Android and the Raspberry Pi have a test with a real receiver, and CoreAudio has none. |
| `iclforge::audio::MonitorSink` | Plays decoded PCM on a usual output. We tested it on real Windows hardware. |
| `iclforge::audio::LivePositionSource` | Gets object positions from OSC over UDP, a MIDI input or a game controller. `forge live mode=atmos positions=` and the live session of the GUI use it. By default, it accepts OSC only from the same computer, and `osc:any:<port>` or the "any interface" option accepts the network. MIDI and game controllers operate on Linux, Windows and macOS (`libs/audio/src/control`), and on Android with the devices that the application passes on (`iclforge/audio/android_controls.hpp`). There is no recorded test with a MIDI or game controller device. Refer to the [threat model](../threat-model.md#trust-boundary). |

## What it does not do

[Validation](../verification.md) has the full data about the tests, the quality and the hardware. These limits are the most important:

!!! warning "Objects will not decode as objects in Dolby's decoder"
    A Dolby decoder plays the objects of a DD+ JOC stream only with a correct tag (HMAC-SHA-256) in the EMDF `protection` field. The key is in the decoder, and the standard does not describe the tag. The streams of this project follow the specification:

    - FFmpeg accepts them, and the bed decodes bit for bit.
    - The parser of Dolby reports `atmos=true`.

    But this project has no key. Thus, by default, a Dolby decoder plays the 5.1 bed. If you have a key, you can sign the stream ([Object signing](signing.md)). We do not try to imitate the tag of Dolby. The tag is not content protection. It encrypts nothing, and has no relation to Common Encryption or DRM.

    We tested the reconstruction itself: the calculation of §6.6.6 for each band restores each object to better than −20 dB.

!!! warning "Linux audio output has reached a real receiver on one machine only"
    That computer is a Raspberry Pi 4B with an Atmos receiver on HDMI:

    - **ALSA:** all the formats from plain AC-3 to signed Atmos were correct ([Raspberry Pi](../platforms/raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver)).
    - **PipeWire**, on 2026-09-05: the receiver showed "5.1 DD+" for a 5.1 stream, and "Atmos/DD+" at 7.1 for the live output of Crucible ([the record](../crucible/design/promotion.md)).

    PipeWire needs the codec in the list of the output. There, WirePlumber set it from the EDID of the receiver. We tested no other Linux computer, sound card or receiver.

!!! warning "TrueHD has one main independent reference"
    FFmpeg is the only independent reference. Our decoder gives the same samples as FFmpeg, and FFmpeg decodes the output of our encoder to its input. The container layouts are also those of FFmpeg, because the specification has none. There is no reference to read MAT. One receiver, an Onkyo TX-RZ740, played MAT from Hearth. The Dolby Reference Player accepted the streams that we tried ([Roadmap](https://github.com/iainchesworthlabs/iclforge/blob/main/ROADMAP.md)).

    We tested the extra data and the end-of-stream marker only with streams that we made. Heavy DRC and the content signature are not available. The Atmos substream is provisional.

!!! warning "AC-4 objects have no second decoder, and no receiver has taken AC-4"
    We wrote some parts from only the text, because we have no stream from a different source that uses them:

    - the speech spectral frontend and the efficient high frame rate mode
    - the 9.X.4 and 22.2 modes
    - 96 and 192 kHz.

    There is no reference for objects. librempeg refuses them, and DEE writes no A-JOC from our masters. We tested A-JOC with streams that we made and with one other file, `ac4-ajoc.ac4` from Chromium, which is not in the repository. The objects of our encoder are experimental, and no other program read them.

    AC-4 over IEC 61937 is from the standard. No device that we have accepts AC-4, and thus no receiver got it. Of the microcontrollers, only the ESP32-P4 and the ESP32-S3 play AC-4.

**Enhanced coupling** has no external reference decoder, because FFmpeg cannot read it. The CI check in `tools/ci/quality_race.py` uses our own decoder ([Validation](../verification.md#where-the-oracles-dont-reach)). On one film mix, it was *better* than standard coupling at each bit rate and layout. On 11 other clips, there was no difference on average ([Encoding E-AC-3](encoding-eac3.md#what-auto-will-not-choose)). It is not in `auto`, because FFmpeg must be able to read those streams.

**Transient pre-noise processing** has a partial reference. FFmpeg reads its streams, but does not apply the correction. The gold-reference check also has a stream of the Dolby Encoding Engine with this tool.

In the samples that it changes, it was 6.5 to 24 dB worse than without it, and you cannot hear a difference. Thus `auto` does not use it. [Encoding E-AC-3](encoding-eac3.md#what-auto-will-not-choose) has the two measurements, and tells you which of them is older than a correction. Its delay of 1536 samples is correct, and not an error ([Decoding](decoding.md)).

**Variable bit rate** is only for E-AC-3, because the size of an AC-3 frame comes from Table 5.18.
