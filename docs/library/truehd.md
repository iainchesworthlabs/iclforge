# TrueHD and MLP: `iclforge::truehd`

The library `iclforge::truehd` has a reader, a lossless decoder and an encoder for two types of elementary stream:

- Dolby TrueHD (`0xF8726FBA`), for Blu-ray and HD DVD
- MLP (`0xF8726FBB`), for DVD-Audio. The encoder writes one substream of 1 to 6 channels.

The main header is `iclforge/truehd/decoder/decoder.hpp`. The bitstream layer is in `iclforge/truehd/core/` and `iclforge/truehd/io/`. The code is from the *Dolby TrueHD (MLP) Reference Specification*, v3.9, of the project owner ("TH spec" in the code). The library links `iclforge::base` only. It decodes and writes the Atmos substream, but the settings for this are Experimental ([API stability](api-stability.md#experimental-modules)). `forge` handles the object audio metadata, with `iclforge::objects`.

In some places, the specification contradicts itself or the streams, or says nothing. [`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md) has an entry for each. It starts with the questions that only the owner of the specification can answer. If a stream made us select a different interpretation, the entry tells you so.

## What it decodes

The reader goes through the layers of a stream in this sequence:

1. **The access unit.** It has a header of four bytes: a check nibble, a length in 16-bit words, and `input_timing`. The nibbles of the header and the substream directory XOR to `0xF`. A unit can have a **major sync** (28 bytes, CRC-16). Then come the **substream directory**, the segments and the extra data.
2. **Each segment.** It has blocks, each with an optional **restart header** (CRC-8) and **block header**, and then the residuals. The residuals use one of three Huffman codebooks, or are raw. After the last block, there is a parity byte and a CRC-8.
3. **The reconstruction.** It uses the FIR and IIR prediction filters and the quantiser step. Then it uses the primitive matrices (with LSB bypass), `ch_assign` and the output shift. The next restart header has the lossless check of each restart interval.

Substreams 0 to 2 (2, 6 and 8 channels) and the generic 16-channel substream 3 decode in the same way. Each uses the channels of the earlier ones. The sample rates are 44.1 to 192 kHz, with 16 and 24 bits. The output is always 24 bits, in an `int32`.

## Decoding

```cpp
#include "iclforge/truehd/decoder/decoder.hpp"
#include "iclforge/truehd/io/elementary.hpp"

iclforge::truehd::ElementaryReader reader(stream);
iclforge::truehd::Decoder decoder;               // DecoderConfig: presentation, strictness
while (const auto unit = reader.next()) {
    auto result = decoder.decode(*unit);         // std::expected<std::optional<DecodedAccessUnit>, Error>
    if (result && *result) {
        // (*result)->pcm: samples x channels, interleaved; ->layout names the speakers when the major sync does
    }
}
```

**Bytes before the first access unit.** Some streams have these, for example a packet of 16 bytes in the timecode fixtures of the owner. `find_stream_start` and the reader look for the first position with a unit that has a correct major sync CRC. The next unit must also be correct, or be cut by the end of the data with a consistent header. The limit is `kMaxLeadingBytes` (64 KiB).

`ElementaryReader::leading_bytes()` gives the number of these bytes, and `forge truehd-decode` and `forge probe` show it as a warning. The library does not examine their contents.

**Units with no output.** `decode()` gives no samples and no error for a unit before the first major sync, or before the first restart header of a substream. This occurs when you join a stream after its start.

**The configuration** has two fields:

| Field | Values |
|---|---|
| `Presentation` | The substreams to read: `kBest` (0 to 2, the default), `k2ch`, `k6ch`, `k8ch` or `kAll` (also substream 3) |
| `Strictness` | `kStrict`: a failed check (check nibble, CRC, parity or lossless check) is an error. The decoder discards the unit, and the substream waits for its next restart header. `kLenient`: the decoder counts the failure (`DecoderCounters`) and continues. |

**The end of a stream.** If a stream does not end at the end of a unit, its last unit has an end-of-stream marker. The decoder removes the padding samples that the marker counts (`padding_samples`).

**Memory.** The constructor makes the buffers, and the decode does not allocate. The exceptions are a change of major sync, and an extra data field of more than 256 bytes.

### Length, timing and seeking

`scan_stream()` (`iclforge/truehd/io/scan.hpp`) reads a stream in memory one time and gives a `ScannedStream`. This has:

- the sample rate, the number of samples in a unit, and the units with their bytes
- the bytes that it did not use, with a separate count for those before the first unit
- the padding of the last unit, and the restarts.

All the units of a stream have the same number of samples: 40, 80 or 160. Thus the first sample of a unit is its number multiplied by that value.

A decoder can join a stream only at a unit with a major sync. The scan keeps the number and the offset of these units, at a distance of `restart_spacing` units or more. The default is 256 (about 0.2 s at 48 kHz), and 1 keeps all of them. A cut or a join can also start only at such a unit. To go to a sample, use `restart_for_sample()`, which gives the last restart at or before its unit. Decode from there, and discard the samples before the one that you want.

```cpp
const auto scan = iclforge::truehd::scan_stream(stream);          // std::expected<ScannedStream, Error>
if (scan) {
    const double seconds = scan->duration_seconds();               // samples() / sample_rate, padding left out
    const auto from = scan->restart_for_sample(scan->sample_at_seconds(90.0));  // nothing past the end
    // iclforge::truehd::ElementaryReader reader(std::span(stream).subspan(from->offset)); decode from there;
    // its first sample is scan->unit_start_sample(from->unit)
}
```

- The unit numbers count the units that the scan could read. If a stream lost bytes, the units after the loss continue the sequence.
- To find the padding, the scan decodes the last restart interval one time. If that interval does not decode to its end, the scan reports no padding.
- The scan needs the full stream in memory. Hearth has its own index for a file that it reads in parts (`apps/hearth/engine/src/truehd_index.hpp`).

### Extra data and the evolution frame

`decode()` does not interpret the extra data of a unit. `extra_data` gives its bytes, and `read_extra_data` and `read_evolution` (`iclforge/truehd/io/evolution.hpp`) read them into structures:

- They report the check nibble, the framing and the parity, but do not enforce them. The four nibbles of the header word XOR to 0xF (§16.2), and a header word of zero marks padding bytes.
- They read the evolution payload as the bit-level container of TH spec section 15.4. It has a version, a key id, payloads with their configuration and bytes, and the protection field, which they do not verify.
- `EvolutionFrame::oamd()` gives the bytes of payload id 11, which is the object audio metadata. A program with `iclforge::objects` can read it with `iclforge::objects::oba::parse_payload`.

`forge probe` shows this data. The interpretation is provisional (`libs/truehd/ERRATA.md`, questions 22 to 24). The owner thinks that this container is the outer one, and that one of its payloads contains the Thrift content signature. Thus the library keeps each payload as bytes, with its id and size.

**Writers.** `write_restart_header`, `write_block_header`, `write_major_sync` and `write_access_unit_prefix` do the opposite of the readers, and the encoder uses them. `write_major_sync` can also write the 16-channel extension of TH spec §14.2 (`MajorSync::extra`).

### Atmos: substream 3

`Presentation::kAll` decodes substream 3 (restart sync `0x31EC`, a maximum of 16 channels). Channel i is object i of the object audio metadata (`libs/truehd/ERRATA.md`, entry 61). The scale of the matrix coefficients is 2^-15, and thus a `frac_bits` of 15 is correct (entry 60).

Substream 3 has its own matrix section, and its coefficients change with time (entry 69 and question 65). With these rules, the discs of the owner decode at 48 kHz, and each lossless check passes. The object channels of three streams from Dolby's encoder are the same as the output of the Dolby Reference Player. We did not test 96 and 192 kHz.

`forge decode ... truehd-presentation=all` writes the channels, and `objects_dir`, `adm_out` and `truehd-render=` read them as objects ([Forge](../forge/cli/commands.md#truehd-and-mlp)). `forge` and `iclforge::render` read the metadata and put the objects in position. This library does not.

## Encoding

`iclforge/truehd/encoder/encoder.hpp` has `Encoder`, `EncoderConfig`, `EncodedAccessUnit` and `EncoderStats`:

- `create()` examines the configuration. `refusal_reason()` gives the same text without an encoder.
- `encode()` takes interleaved PCM and gives the access units that are complete.
- `flush()` encodes the remaining samples and adds zero samples to the last unit. It ends the stream with the marker.

```cpp
#include "iclforge/truehd/encoder/encoder.hpp"

iclforge::truehd::EncoderConfig config;
config.sample_rate = 48000;                       // 44.1, 48, 88.2, 96, 176.4 or 192 kHz
config.channels = 6;                              // 1 to 8
config.bits = 24;                                 // 16, 20 or 24: the width of the PCM given to encode()
auto encoder = iclforge::truehd::Encoder::create(config);   // std::expected<Encoder, EncodeError>
if (!encoder) { /* encoder.error().detail names the rule */ }
for (const auto& chunk : pcm_chunks) {            // interleaved int32
    auto units = encoder->encode(chunk);          // std::expected<std::vector<EncodedAccessUnit>, EncodeError>
    // append each unit's bytes to the .thd file
}
auto tail = encoder->flush();
```

The encoder keeps one restart interval of input before its output (128 access units by default, 107 ms at 48 kHz). In each interval, it does these steps:

1. It finds the low bits that are zero in all the samples. It writes them as the output shift and the quantiser step. A 16-bit source in 24 bits is shift 7, step 1.
2. It decorrelates pairs of adjacent channels with a primitive matrix, if this makes the stream smaller.
3. It predicts each channel with a FIR filter of up to order 8. At 176.4 and 192 kHz, the limit of the specification is order 4. Windowed autocorrelation and the Levinson-Durbin recursion find the filter.
4. It codes the residual of each block with the codebook, or the raw bits, that needs the fewest bits.

**Substreams.** The encoder divides the channels as FFmpeg does: two in substream 0, the next four in substream 1, and the last two in substream 2. At 176.4 and 192 kHz, stereo and mono are one substream, and 3 to 6 channels are two. The text of the specification says one for the latter (ERRATA entry 91, provisional).

**Downmix presentations.** With `DownmixMode::kStandard`, the 2 and 6 channel presentations are downmixes. Substream 0 has a stereo mix, and the matrices of the later substreams remove the added channels. A 7.1 stream folds its rear surrounds into the 5.1 of substream 1 in the same way.

- `EncoderConfig::downmix_gains` sets the gains. If a fold is larger than 24 bits, the encoder decreases its gains for that interval and counts it in `EncoderStats::downmix_reduced_intervals`.
- The full presentation is always exact. The specification gives no gains (`libs/truehd/ERRATA.md`, entry 38), and no decoder does a check of them.

**Channel meaning.** `EncoderConfig::channel_meaning` writes the fields of TH spec §14.1 into each major sync. Each presentation (2, 6 and 8 channels) has a dialogue norm, a mix level and a control bit. The 6 and 8 channel presentations also have a source format. There are also two DRC start-up gains.

- The initial value of each field is zero, as in the streams from FFmpeg.
- For a value that is too large, or for `extra_present`, the error is `EncodeErrorKind::kInvalidConfig` with the name of the field. `channel_meaning_problem()` gives the same text.
- **These fields are provisional.** We do not know the units, which presentation applies when, or the function of a control bit (`libs/truehd/ERRATA.md`, questions 51 to 55).

**To change these fields in a complete stream,** use `edit_channel_meaning(stream, edit)` (`iclforge/truehd/io/metadata_edit.hpp`). It takes a `ChannelMeaningEdit`, in which each member is optional, and `apply_edit()` examines the range. It changes the fields in each major sync and calculates its CRC-16 again. No other byte changes, and thus a decoder gives the same samples.

An MLP stream, a stream with no major sync, and a value out of range are errors, and the function then writes nothing. `forge metadata` and `forge normalize` use this function.

**The data rate.** The stream stays below the peak rate that it declares (18 Mbps by default, as for Blu-ray). It also stays in the 75 ms latency of the FIFO model in the specification:

- Each access unit arrives before its decode time.
- It starts a maximum of 75 ms before that time, and a minimum of one unit before it. A unit that takes longer to send starts earlier, and so do the units before it. To know this, the encoder keeps 75 ms.
- If a stream does not fit, the error is `EncodeErrorKind::kRateExceeded`. With `allow_rate_violations`, the encoder writes the stream and counts the violations.

**Other options:**

- `verify` decodes each unit with the decoder of this library and compares it with the input.
- `extra_data` puts a payload into the extra data of a unit, and does not examine it.
- The restart interval is 1 access unit, or 8 or more. A longer interval gives a smaller stream, and a shorter one gives a faster seek.

**Size of the streams.** We compared them with other encoders ([the table](../truehd-comparison.md)):

| Against | Ratio |
|---|---|
| The encoder of FFmpeg, 44.1 to 96 kHz | 0.85 to 0.96 |
| The encoder of FFmpeg, 192 kHz | 1.06 to 1.15 |
| DEE, 5.1 music | 0.966 |

The strict decode of FFmpeg gives the same samples as the input (`tools/checks/verify_truehd_encode_interop.py`, and with `--forge` through `forge truehd-encode`). `libs/truehd/ERRATA.md` (entries 30 to 38, questions 12 to 15) has each decision that the specification and the streams left open. `iclforge-truehd-encode-tool` (WAV to `.thd`) is the test tool of the interoperability checks.

### Atmos streams

With `AtmosConfig::object_channels` in `EncoderConfig::atmos`, the encoder writes an Atmos stream. The 7.1 bed is in substreams 0 to 2, and 1 to 16 object channels are in substream 3. That substream has the restart sync `0x31EC`, no matrix and FIR prediction. The major sync has the 16-channel extension. `forge truehd-atmos` supplies the metadata.

The substreams of the bed are the same, byte for byte, as in a 7.1 stream of the bed only. Thus the strict decode of FFmpeg, which ignores substream 3, gives the bed.

**This is experimental** (entry 63). The open-source `truehdd` decoder reads the default layout ([entry 104](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md)), but no licensed decoder did this. There are two layouts:

| `AtmosConfig::object_layout` | Structure |
|---|---|
| The default | The bed and the objects are separate. The discs of the owner predict one from the other. |
| `ObjectLayout::kBedMatrices` | The structure of the discs (entry 70). `min_chan` is 8, and the stream codes the channels from 8 up. Primitive matrices, with optional noise and one LSB bypass, make all 9 to 16 objects from the bed. The bed is a fixed render of the objects, and thus `encode()` takes only the objects. The render does not change in a restart interval. |

The sample rates are 48, 96 and 192 kHz, all with a 7.1 bed. At 192 kHz, this is more than the 6 channels that §9.6 and §21.6 give for an ordinary stream. The 96 and 192 kHz streams are provisional in these points: the ramp step (`object_ramp_step`: 6552, 3276, 1636), the rate model, the metadata frame (1536 samples at each rate) and the width of the scaled fine sum. The decoder reads all the rates.

## Forge

```
forge probe stream.thd [json=1]
forge decode stream.thd out.wav [truehd-presentation=best|2ch|6ch|8ch|all] [truehd-check=strict|lenient]
forge truehd-encode in.wav out.thd|out.mlp|out.mkv|out.mp4|out.ts [truehd-downmix=...] [truehd-restart=N] [verify] ...
forge levels|loudness|mkv|mp4|ts|spdif|unspdif|demux|remux  stream.thd ...
```

The last line shows commands that read a TrueHD or MLP stream in the same way as AC-3. The [command reference](../forge/cli/commands.md#truehd-and-mlp) has each command and option, and the commands that refuse TrueHD.

- `decode` writes a 24-bit PCM WAV file with a channel mask, and the channels are in the WAV sequence. For 7.1, this sequence has the back pair (Lrs Rrs) before the side pair (Ls Rs), and the stream has the side pair first. A layout with a speaker that has no WAV mask bit stays in the sequence of the stream, without a mask.
- A strict decode stops with exit status 2 at a failed check, or if the reader must look for the next unit. `truehd-check=lenient` counts these and continues.
- `probe` describes the stream and examines the header, the directory, the parity and the CRC of each unit. If one fails, the exit status is 1.

## What it is checked against

| Check | What it includes | Compared with |
|---|---|---|
| The strict decode of FFmpeg (`-err_detect crccheck+bitstream+buffer+explode`), for streams from its `truehd` and `mlp` encoders | 25 fixtures in `testdata/truehd/`: 1 to 6 channels, 44.1 to 192 kHz, 16, 20 and 24 bits, TrueHD and MLP. We used 19 more during the development of the decoder. | FFmpeg, sample for sample |
| The strict decode of FFmpeg, for streams from the **encoder** of this library (`tools/checks/verify_truehd_encode_interop.py`, the encode legs of the codec matrix, and the gold-reference gate) | 54 cases: 1 to 8 channels, 44.1 to 192 kHz, 16, 20 and 24 bits. Music, speech, 5.1 programmes, and difficult synthetic signals such as full-scale squares, impulses, silence and noise. Also the downmix presentations, restart intervals of 1, 8 and 128 units, and lengths that are not full units. 11 of the cases are MLP. | FFmpeg, sample for sample: 54 of 54 |
| `tools/ci/fuzz_truehd_encoder_space.py` (random configurations with difficult PCM), and the libFuzzer harness `fuzz_truehd_encode` | All the configurations of the encoder | FFmpeg, sample for sample |
| `tools/references/truehd_syntax.py`, an independent transcription | The same 25 fixtures, and the hand-built streams | Only the agreement of the two transcriptions |
| Hand-built streams (`tools/references/truehd_writer.py`, and `tools/checks/verify_truehd_interop.py --handbuilt`) | 33 streams with the functions below | FFmpeg: the full signal of 19 streams, and the bed of four more. The manifest tells you what FFmpeg does with the other 10. |
| Streams from DEE with known sources (`tools/checks/score_truehd_decode.py`, on the computer of the owner) | 142 legs. 13 of them are in `testdata/truehd-dee`: 11 pass, the two at 96 kHz are different from their sources because of the encoder, and none fail. | The sources: 87 PASS, 9 ALTER, 46 UNEXPLAINED, 0 FAIL |
| A Blu-ray of the owner (Atmos 7.1, four substreams), on the computer of the owner | Each lossless check of the 2, 6 and 8 channel presentations, and the 8 channel output | The lossless checks of the disc, and FFmpeg |

For the DEE streams, ALTER means that an option of DEE changes the audio. There are 46 UNEXPLAINED legs: 25 at 96 kHz, and 21 with stepped tones at 48 kHz. In these, the decode is what the encoder coded, and its lossless check passes.

**The hand-built streams** have these functions, which the encoders of FFmpeg do not write:

- an IIR filter with its `new_states`, and LSB bypass with each restart sync
- noise generators 0 and 1, at 48, 96 and 192 kHz
- output shifts: positive, negative, and on a channel that moved
- a 16-bit MLP stream, and the two types of terminator
- matrices with a changed `ch_assign`, also one that changes at each restart
- the block data check, the end-of-stream marker, the extra data, and the DRC word of the directory
- four substreams with a 16-channel one, and one at the limits of TH spec v3.6 for substream 3 (15 matrices, `huff_lsbs` 31).

**What FFmpeg does differently.** It refuses the 16-channel and limit streams, and a stream with a terminator. It does not apply a negative output shift. It sets the bits below bit 8 of a 16-bit MLP stream to zero. From one hand-built stream, it gives two of the twenty units, because each unit has an end-of-stream marker.

**What has no external check:** the layout of the extra data, the values of the DRC word and the block data CRC. The 16-channel substream and the end-of-stream marker in each unit also have none. [Validation](../verification.md#truehd-and-mlp) tells you what this means. The encoder of FFmpeg does not write 7.1, and thus the encoder of this library supplies that test.

## What it does not do

**In the decoder:**

- It does not enforce some rules of the specification (`libs/truehd/ERRATA.md`, entry 41). These are the saturation in the Huffman decode, a `coeff_q` below 8, the range of the filter coefficients and states, and an `output_shift` above `max_shift`. Others are the length of the extra data against the unit, and the restart gap.
- It does not read heavy DRC in the restart header (TH spec 12.2), because the streams do not show the position of its bits.
- It does not do a check of the block data CRC, but only of the length before it.
- It does not verify the signature and protection bytes of the evolution frame.
- We tested substream 3 of commercial discs only at 48 kHz (question 66). The object layer is provisional (entries 61 to 64).

**In the encoder:**

- It writes MLP (`EncoderConfig::kind`) with one substream only. It refuses a downmix, a stereo mode and a channel meaning for MLP. MLP has no end-of-stream marker, thus a decode can have zero samples at its end, to fill the last access unit. Entry 103 has the layouts, and the fields that come from the streams of FFmpeg.
- It does not write an IIR filter, a negative output shift, heavy DRC or a block data CRC. It writes LSB bypass and noise only with `kBedMatrices`.
- It has no model of the 30,000-byte FIFO of §18.1. If you ask for a restart interval of 1 unit, it uses that for the full stream, which §7.5 does not permit.
- Its streams are larger than those of FFmpeg in these conditions: 192 kHz (order 4 against the order 7 of FFmpeg), full-scale square waves, a restart interval of 1, and downmix presentations.

**The noise generators.** The decoder has the two, and the strict decode of FFmpeg gives the same samples for the hand-built streams:

- **Generator 0** (`0x31EA`, the default) uses the LFSR of the specification. Two noise channels follow the matrix channels, with ordinary matrix coefficients. `shr7` is 16 bits (§17.2).
- **Generator 1** (`0x31EB`) fills a buffer from the 256-entry table of TH spec §17.4 for each access unit. A matrix with a `matrix_noise_shift` that is not zero adds a value from it. The size of the buffer, the start index and the stride are from measurements against FFmpeg (ERRATA entry 44, question 43).

LSB bypass is independent of the generators (§10.2.1). It is one bit for each sample in the block data.

**Signatures.** The protection field of the evolution frame can have a tag for each frame, made with your own key. A gate can remove the object layer of the frames with an incorrect tag (`iclforge::truehd::signing`, [Object signing](../concepts/object-signing.md#sibling-truehd-evolution)). This function is from iclforge, and a licensed decoder does not accept it as authentic from Dolby. There is no signature for a full TrueHD stream. The specification describes one in the container of [AC-4 content signing](signing.md#ac-4-content-signing), but no stream that we examined has it ([other codecs](signing.md#the-seam-for-other-codecs)).

**Protected files.** The MP4 reader decrypts a protected `mlpa` track (Common Encryption) if you supply its key ([Protected files](../concepts/protected-files.md)). The tests use files that this project encrypted, because no other program that we have can encrypt an `mlpa` track.

**In the applications.** The Forge GUI, Hearth and Crucible use this library, and Hearth sends TrueHD to a receiver as MAT. `forge play` also sends TrueHD as MAT, or plays the decode. `forge live` and `forge record` encode what a device captures. `forge fmp4` refuses TrueHD. [Development status](development-status.md#truehd-mlp) has a row for each application, binding and container.
