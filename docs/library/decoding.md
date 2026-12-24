# Decoding

This page is for AC-3 and E-AC-3. Two other codecs have their own decoders:

- AC-4: `iclforge::ac4::Decoder` ([AC-4](ac4.md))
- TrueHD and MLP: `iclforge::truehd::Decoder` ([TrueHD and MLP](truehd.md#decoding)). This codec is lossless, and does not have the output stage, the concealment or the programme functions of this page.

## Reading a stream: `iclforge::ac3::io::scan`

`iclforge/ac3/io/elementary.hpp` finds the access units in a stream, and tells you what the stream contains. A muxer needs this data, and the bitstream is the best source for it.

```cpp
// Spans in the result point into `stream`, so it has to outlive them.
const auto scanned = iclforge::ac3::io::scan(stream);
if (!scanned) {
    fmt::printf("scan failed: %.*s\n",
                static_cast<int>(iclforge::ac3::io::describe(scanned.error()).size()),
                iclforge::ac3::io::describe(scanned.error()).data());
    return 1;
}
fmt::printf("%s, %u Hz, %d channels, %zu access units\n",
            scanned->kind == iclforge::ac3::io::StreamKind::kAc3 ? "AC-3" : "E-AC-3",
            iclforge::ac3::sample_rate_hz(scanned->sample_rate), scanned->channels,
            scanned->access_units.size());
```

- **`ScannedStream::channels`** is the number of channels that the stream **renders**. For E-AC-3, this includes the `chanmap` of each dependent substream, and is not only the bed.
- **`access_units`** has one span for each AC-3 syncframe. For E-AC-3, a span is an independent substream with its dependents.
- **`iclforge::ac3::stream_bsid`** reads only the `bsid`, which is at bit 40 in the two formats. It tells you which format the frame has.
- **`whole_access_units`** is for a file with cut ends. `scan` refuses a stream that starts or stops in the middle of a frame. Call `whole_access_units(stream)` first, and give its `bytes` to `scan`. The result also has the number of bytes that it left out at the start (`skipped`) and at the end (`dropped`). If the last frame was not complete, `frame_cut_off` is true.

## A stream that arrives in pieces: `iclforge::ac3::io::AccessUnitAccumulator`

`scan`, `split_frames` and `split_access_units` need the full stream. `AccessUnitAccumulator` (`iclforge/ac3/io/stream_accumulator.hpp`) finds the same access units in a stream that arrives in parts, for example from HTTP or a flash memory. You supply the memory, and it allocates nothing. Add data through `writable()` and `commit()`, and get each access unit from `next()`.

```cpp
std::array<std::byte, iclforge::ac3::io::kRecommendedBuffer> storage;
iclforge::ac3::io::AccessUnitAccumulator accumulator{storage};
for (;;) {
    const auto next = accumulator.next();
    if (next.status == iclforge::ac3::io::AccessUnitAccumulator::Status::kNeedMoreInput) {
        const std::size_t got = read_from_somewhere(accumulator.writable());
        if (got == 0) {
            accumulator.finish();
        } else {
            accumulator.commit(got);
        }
        continue;
    }
    if (next.status != iclforge::ac3::io::AccessUnitAccumulator::Status::kUnit) {
        break;  // kEndOfStream, kBufferTooSmall or kError
    }
    // next.bytes is one access unit, valid until the next call
}
```

- **The last unit.** A unit ends where the next one starts. Thus call `finish()` at the end.
- **The buffer** must have space for the largest access unit and the start of the next frame. `kMinimumBuffer` (4160 bytes) is sufficient for one syncframe in each unit. `kRecommendedBuffer` (16384 bytes) is sufficient for an independent substream with three dependents. If the buffer is too small, the status is `kBufferTooSmall`.
- **Errors.** `error()` gives the `ScanError` of a `kError`. `resynchronised_bytes()` counts the bytes that it ignored before a sync word.

For AC-4, use `iclforge::ac4::SyncFrameSplitter` ([AC-4](ac4.md#the-inspector)).

## Where access unit *i* starts: `iclforge::ac3::io::access_unit_timing`

`ScannedStream::access_unit_samples` has the number of samples of each access unit. For AC-3, this is always 1536 (§5.3.1). For E-AC-3, it is 256, 512, 768 or 1536 (`numblkscod`, §E2.3.1.4), and one stream can have different lengths.

```cpp
const auto at = iclforge::ac3::io::access_unit_timing(*scanned, index);
at->start_sample;                     // samples from the start of the stream
at->duration_samples;
at->start_seconds();
at->start_in_timescale(90'000);       // MPEG-2 systems clock
at->duration_in_timescale(90'000);
```

The functions calculate each value from the **absolute** position in samples. The length of a frame is frequently not a full number of ticks in the time scale of a container. For example, 1536 samples at 44.1 kHz are 34.83 ms. A sum of rounded values becomes incorrect, but an absolute position is always correct to one tick. `duration_in_timescale` is the difference between two start times, and thus the sum of the durations agrees with them.

| Function | Result |
|---|---|
| `stream_duration_samples`, `stream_duration_seconds` | The total length |
| `access_unit_at_sample`, `access_unit_at_seconds` | The full unit that contains a position. You can cut a stream only between units. |
| `uniform_access_unit_samples` | The length of the units, if all are equal. If not, there is no result. |

The `AudioTrack` types of `iclforge::containers::mp4`, `iclforge::containers::mpegts` and `iclforge::containers::matroska` have only one `samples_per_frame`. Thus they cannot describe a stream with different lengths. `mkv`, `mp4`, `fmp4` and `ts` of `forge` refuse such a stream, because its timing would be incorrect.

## Changing metadata without re-encoding: `iclforge::ac3::io::metadata_edit`

`iclforge/ac3/io/metadata_edit.hpp` changes `dialnorm`, `compr`, `bsmod` and `dsurmod` in a completed stream. These fields are before the audio blocks, and do not change the coefficients. Thus a new encode, with its loss of quality, is not necessary.

```cpp
std::vector<std::byte> stream = /* an AC-3 or E-AC-3 elementary stream */;
const auto summary = iclforge::ac3::io::edit_stream_metadata(stream, {.dialnorm = 24, .bsmod = 2});
// summary->syncframes visited, summary->changed actually different afterwards
```

`read_frame_metadata` gives the metadata of one syncframe, and tells you which of these fields it has. This includes the `mixmdate` group of E-AC-3 and the two downmix levels of AC-3.

**A field that is not in the stream.** `edit_stream_metadata` only replaces a value. For a missing field, it returns `kFieldAbsent`. `compr` is there only if `compre` is set, and `bsmod` and `dsurmod` of E-AC-3 only with `infomdate`. `insert_stream_metadata` adds such a field:

```cpp
const auto grown = iclforge::ac3::io::insert_stream_metadata(stream, {.compr = 0x40, .bsmod = 2});
// grown->bytes is a new stream; grown->grown syncframes got longer, by grown->added_bytes
```

The E-AC-3 frames then become one or two words longer (`frmsiz`). The library copies the audio blocks bit for bit and calculates a new CRC. Thus the decoded samples are the same. It refuses (`kCannotInsert`) a frame with one of these:

- block start information (`blkstrtinfo`), because each position would be incorrect
- auxiliary data, because a decoder finds it from the end of the frame
- a substream that is not independent.

**AC-3.** `frmsizecod` sets the size of an AC-3 frame, and thus the frame cannot become longer. `compr` and `compr2` use one byte each of its padding: the zero bytes of a skip field, or the `auxbits` after the last block. AC-3 always has `bsmod` and `dsurmod`. About one frame in ten has less than one free byte, and the error is then `kNoSpareBits`. The library changes all of a stream or nothing, and thus it refuses most streams. For these, use the third argument:

```cpp
const auto moved = iclforge::ac3::io::insert_stream_metadata(
    stream, {.compr = 0x40}, iclforge::ac3::io::Ac3InsertSize::kNextBitRate);
```

This moves each AC-3 frame to the next bit rate of Table 5.18, for example from 448 to 512 kbit/s, and fills the new space with padding. The audio is the same, bit for bit. The library refuses a stream at 640 kbit/s, which has no next rate. Blocks 0 and 1 always stay in the first 5/8 of the frame (A/52 §5.3). A frame with an incorrect CRC gives `kCannotInsert`.

As an alternative, encode the stream again with the field. In the E-AC-3 encoder of this project, `eac3::FrameConfig::info` writes `infomdate`.

**The CRCs.** `crc2` is a usual CRC at the end. `crc1` of AC-3 is **before** the data that it protects (A/52 §7.10.1). `iclforge::ac3::solve_leading_crc` (`iclforge/ac3/core/crc16.hpp`) calculates it, also for the encoder. If you change the metadata with your own code, use `restamp_crc`.

**More rules:**

- **Dependent substreams** of E-AC-3 show no `compr`. There, the `compre` bit identifies the last dependent (§E3.8.5).
- **`strmtyp` 2** (converted from AC-3, §E2.3.1.1) operates as an independent substream. `strmtyp` 3 is reserved, and the library refuses it.
- **All or nothing.** If no syncframe has a field that you want to change, the function fails before it writes. The stream then does not change.

**For a container,** `ScannedStream` also has `bsid`, `bsmod` (with `bsmod_present`), `bit_rate_code`, `dsurmod`, `mix_metadata` and `oba_complexity_index`. For E-AC-3, it has `independent_substreams`, and a `SubstreamService` for the substreams 1 to 3. `iclforge::ac3::io::build_codec_config_box` and the descriptors of MPEG-TS use them ([Muxing & sinks](muxing-and-sinks.md#muxing-iclforgecontainersmpegtsmux)). `independent_substreams` only tells you which substreams there are. It does not change the access units.

## Object-layer strip

`iclforge/ac3/io/object_strip.hpp` removes the object data (EMDF, OAMD and JOC) from a Dolby Digital Plus stream, and does not decode it.

```cpp
const auto stripped = iclforge::ac3::io::strip_objects(joc_stream);
if (!stripped) {
    // describe(stripped.error()) says why
}
// stripped->bytes is a plain DD+ stream; the bed decodes identically.
```

A DD+ JOC stream is a 5.1 E-AC-3 stream with an EMDF container in the skip fields of its blocks. The bed has the **full mix**, with all the objects. Thus you get the 5.1 version if you remove the container:

- The library copies all the exponents and mantissas. The decoded PCM is the same, sample for sample. Our tests and FFmpeg confirm this.
- It removes the skip fields, and also the object marker in `addbsi` (TS 103 420 §8.3.1). Thus a `dec3` box or an HLS playlist does not announce objects.
- It calculates `frmsiz`, the padding and `crc2` again. E-AC-3 has no `crc1`.

**The frames that it reads.** It reads each E-AC-3 frame that the decoder can read: all channel modes, one, two or three blocks in a frame, and dependent substreams. In a Blu-ray 7.1 stream, the first substream is an AC-3 frame. The library copies it, and removes the objects from the E-AC-3 dependents after it. A frame with fewer than six blocks can have block start information (`blkstrtinfo`). Its positions are not correct after the change, and thus the library removes it too.

**The size.** Each frame gets the size of its contents (§E2.3.1.3). Thus the output is smaller, and its bit rate is not constant. The library copies a frame that has nothing to remove.

**No empty container.** The library removes the full container, because an empty one also announces objects ([Atmos & JOC](../concepts/atmos-joc.md)).

**Refused streams:**

- If a frame has object data but the decoder cannot read it, the error is `kUnsupportedFrame`. If its CRC is incorrect, the error is `kDamagedFrame`. If the library copied the frame, the objects would stay.
- For a stream of only AC-3 frames, the error is `kNotEac3`.

This needs no key. For the 5.1 frame of the Atmos encoder of this project, `iclforge::ac3::signing` uses the same function to read a frame (`iclforge::ac3::emdf::walk_frame`). For all other frames, the strip gets the positions from the decoder (`FrameSyntax`, `iclforge/ac3/decoder/syntax_trace.hpp`), and you cannot sign them. In the CLI, use `forge strip-objects in.ec3 out.ec3`. `forge fmp4 … fallback-51` uses it for the 5.1 version of an Atmos stream.

## Decoding

`iclforge/ac3/decoder/decoder.hpp` has a class for each format:

```cpp
// AC-3: one syncframe per access unit. For E-AC-3 use iclforge::ac3::Eac3Decoder and
// decode_access_unit, which applies the §E3.8.2 render across substreams.
iclforge::ac3::FrameDecoder decoder;
for (const auto unit : scanned->access_units) {
    const auto decoded = decoder.decode_frame(unit);
    if (!decoded) {
        fmt::printf("decode failed: %.*s\n",
                    static_cast<int>(iclforge::ac3::describe(decoded.error()).size()),
                    iclforge::ac3::describe(decoded.error()).data());
        return 1;
    }
    samples += decoded->channels.front().size();
}
```

Full program: [`examples/decode_stream.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/decode_stream.cpp).

- **Sequence.** The two decoders keep data from the previous frame. Thus give them the frames in sequence. `Eac3Decoder` keeps separate data for each `strmtyp` and `substreamid`. `decode_substream` for each syncframe gives the same audio as `decode_access_unit`.
- **Metadata.** `DecodedFrame` gives the metadata, and applies it only if you ask. Thus a test can examine the `dynrng` words, and also their effect.

| `DecoderConfig` | Default | Notes |
|---|---|---|
| `drc_scale` | 0.0 | The quantity of DRC (§7.7.1). 0 ignores `dynrng`, and 1 applies it fully. A/52 recommends 1 for a consumer decoder. The default here is 0, because this decoder is a reference. |
| `drc_boost_scale` | none | `std::optional<double>`: a different scale for only the boost. For example, 0 keeps quiet parts quiet, while `drc_scale` 1 decreases loud ones. It operates only with `OperatingMode::kCustom`, as `drc_scale` does. |
| `fast_imdct` | `true` | The fast inverse MDCT. Refer to the text below. |
| `heavy_compression` | `false` | §7.7.2: uses `compr` if a syncframe has it, and `dynrng` if not. |
| `output` | all off | The output stage of §7.8: dialnorm, downmix and operating mode ([The output stage](#the-output-stage)). |
| `concealment` | `kNone` | What to do with a damaged frame (§7.10). |
| `fast_mdct` | `true` | The fast *forward* MDCT, only for JOC with `oba::joc::Domain::kMdctBand`. |
| `joc_domain` | `oba::joc::Domain::kQmf` | The domain of the object reconstruction. `kQmf` is the filterbank of §7.1, as in a licensed decoder. `kMdctBand` uses less calculation, and is correct only if the encoder used it too (`AtmosConfig::joc_domain`). The delay is different (`oba::joc::reconstruction_delay(domain)`). |
| `trace`, `eac3_trace` | `nullptr` | For the [mirror self-check](#the-mirror-self-check), of AC-3 and of E-AC-3. |
| `programme` | none | `std::optional<int>`: the programme to decode (§E2.3.1.2), if the stream has more than one. The decoder ignores the units of the others. It has no effect on `decode_substream`. |
| `syntax` | `nullptr` | `FrameSyntax*` (`iclforge/ac3/decoder/syntax_trace.hpp`): the coding tools of each block, and the exponent strategies. The two decoders write it. If the decoder refuses a frame, it has all the data up to the error. |
| `skip_reconstruction` | `false` | Reads all the fields, but makes no audio. The metadata is the same, and `channels` and `object_audio` are empty. `forge probe` uses it. |
| `skip_object_reconstruction` | `false` | Decodes the bed, and not the audio of the objects. `object_audio` and `object_indices` are empty. The object data needs 147,504 bytes on a 32-bit processor, which is too large a block for an ESP32-S3. |
| `diagnostics`, `diagnostics_context` | `nullptr` | A function for events that are not errors: an incorrect CRC, or an unknown EMDF payload id. |

**The fast inverse MDCT** makes the decoder 4.5 to 4.7 times faster. Compared with the direct calculation on 180 s of audio, the SNR is 214.9 dB for AC-3 and 284.7 dB for E-AC-3. It is for all the inverse transforms of the decoder, and has no effect on an encoder. `false` selects the direct calculation, which is the reference for the tests. In `forge`, use `mode=performance` or `mode=reference`.

### Block-granular output

Each decoder gives its PCM in one of three forms:

| Functions | Form |
|---|---|
| `decode_frame`, `decode_access_unit` | Vectors, which the decoder allocates |
| `decode_frame_into`, `decode_access_unit_into` | Your own memory, one frame for each channel |
| `decode_frame_by_block`, `decode_access_unit_by_block` | A `BlockSink`, one `PcmBlock` of 256 samples at a time |

`BlockSink` refers to your function, and allocates nothing. The decoder calls it when the full frame or unit is complete, after the output stage. The samples are the same in the three forms. The spans are valid only during the call.

```cpp
iclforge::ac3::Eac3Decoder decoder;
const auto sink = [&](const iclforge::ac3::PcmBlock& block) {
    // block.index of block.blocks; block.channels[slot] is 256 samples of
    // the rendered layout's slot. Interleave it into a DMA ring one block deep.
    ring.push(block.channels);
};
for (const auto unit : scanned->access_units) {
    const auto decoded = decoder.decode_access_unit_by_block(unit, sink);
    if (!decoded) { /* as above */ }
}
```

Use this form if a full frame is too large. On an ESP32-S3, a 7.1.4 frame needs 73,728 bytes, and a DMA buffer needs only one block. For E-AC-3, the decoder makes no copy. For AC-3, it keeps one frame of six channels. The decoder does not call your function if there is no output, but does so for a replacement frame. The [test program for microcontrollers](../platforms/bare-metal/cortex-m3.md) uses these functions, and has no PCM buffer.

**Objects.** `PcmBlock::objects` has a view of the audio of each object, for the same block. `object_indices` and `object_metadata` are the same as in `DecodedAccessUnit`. They are empty for AC-3, without object data, and with `skip_object_reconstruction`. Thus a renderer needs no frame buffer. In the test program, `eac3_atmos_render` does this with `iclforge::spatial::pan_direction`.

## The output stage

`iclforge/ac3/decoder/output.hpp` changes the decoded channels into the output for the listener. It applies the dialnorm, the downmix of §7.8, and the two operating modes of §7.7. It is off by default. The decoder then gives the coded channels without a change, for the tests of the encoder.

```cpp
iclforge::ac3::FrameDecoder decoder{{
    .output = {.target = iclforge::ac3::DownmixTarget::kLoRo, .mode = iclforge::ac3::OperatingMode::kLine},
}};
// decoded->channels now holds two channels, Lo then Ro, at the -31 dBFS
// reference. acmod/lfe still describe what was CODED.
```

The samples are in the type of the decoder: `double`, or `float` in the [minimum-footprint profile](../building.md#minimum-footprint-decoder-profile). The gains and the coefficients are always `double`.

| `OutputConfig` | Default | Notes |
|---|---|---|
| `target` | `kAsCoded` | `kLoRo` (stereo, §7.8.1), `kLtRt` (compatible with Dolby Surround, §7.8.2), `kMono` (§7.8), or no downmix. |
| `mode` | `kCustom` | `kLine` (§7.7.1): dialnorm and the full `dynrng`. `kRf` (§7.7.2): `compr` with 11 dB more, or `dynrng` if there is no `compr`, with protection from overload. These two **replace** `drc_scale` and `heavy_compression`. |
| `apply_dialnorm` | `false` | Moves the dialogue to −31 dBFS (§5.4.2.8). The modes `kLine` and `kRf` always do this. |
| `mix_lfe` | `false` | Adds the LFE to the downmix, which is optional in §7.8. |
| `ltrt_phase_shift` | `true` | Shifts the surround of Lt/Rt by 90°. With `false`, it only changes the polarity. |
| `rf_ceiling` | `1.0` | The maximum sample value in `kRf`. |
| `mix_override` | not set | `MixLevelOverride`: your own mix levels, one field at a time. The LFE level is used only if the stream permits the LFE in the downmix. |

**The mix levels** come from the stream, unless you use `mix_override`. AC-3 has two (`cmixlev`, `surmixlev`). E-AC-3 has more in `mixmdate`: a centre and a surround level for Lt/Rt and for Lo/Ro, and an LFE level. `DecodedFrame` and `DecodedSubstream::mixing` show them, and tell you if they are missing. `iclforge::ac3::mix_levels()` calculates the coefficients. If the levels are missing, the values for the centre and the surround are:

- AC-3: -4.5 dB and -6 dB
- E-AC-3 without `mixmdate`: -3 dB and -3 dB, as in the decoder of Dolby.

**The preferred downmix.** `MixLevels::preferred` has `dmixmod` (Table D2.2), but the decoder always uses your `target`. To follow the stream, use `iclforge::ac3::automatic_stereo_target(acmod, preferred)` (A/52 §D3.1.1). It gives `kLtRt` if the stream prefers it, and `kLoRo` for all other values. For 1+1, 1/0 and 2/0, the field has no meaning, and the result is `kLoRo`. `downmix=auto` of `forge` uses this function.

**The level.** In §7.8.1, the sum of the coefficients for an output is a maximum of 1. Thus a downmix is never louder than the loudest coded sample, and no limiter is necessary. Lt/Rt *with* the phase shift is an exception, because the shift can increase the peak. For a limited output, use `ltrt_phase_shift = false` or `kRf`.

**The phase shift** uses a Hilbert filter of 127 taps, and adds a delay of 63 samples. `OutputStage::latency_samples()` gives the delay, which is zero for all other configurations. With `ltrt_phase_shift = false`, there is no delay, but the surround does not have the 90° shift.

**The protection in RF mode.** `compr` protects only the mono downmix from overload, and §7.8.1 does not include the LFE. Thus `kRf` adds a gain for each frame, which changes gradually, and also a hard limit. `OutputStage::rf_protection_db()` gives the present attenuation.

### RF mode's level

A/52 describes RF mode (§7.7.2.1) and `compr` (§5.4.2.10, §7.7.2.2), but gives no output level. The level comes from the practice of Dolby. The dialogue is at −31 dBFS in line mode. In RF mode, it is 11 dB higher, at −20 dBFS.

- `kRf` first moves `dialnorm` to −31 dBFS, as `kLine` does. Then it applies the `compr` word and 11 dB (`meta::kRfModeGainDb`).
- A syncframe without `compr` uses `dynrng` and gets no 11 dB. Thus a stream without `compr` has the same gain in the two modes.
- `kCustom` with `heavy_compression` applies only the gain of the word, as `heavy_compr` of FFmpeg does.
- In E-AC-3 with dependent substreams, the `compr` of the last dependent is for all of them (§E3.8.5). An AC-3 core (§E2.3.1.2) keeps its own.

We compared this with the decoder of the Dolby Reference Player (`dlbac3dec`, `drc-mode=rf` and `drc-mode=line`):

| Stream | Reference Player line / RF | this decoder line / RF |
|---|---|---|
| DEE AC-3 2.0 music, 192 kbit/s, dialnorm 19, `compr` 0xFF | −30.70 / −19.70 LUFS | −30.70 / −19.90 LUFS |
| DEE E-AC-3 2.0 music, 96 kbit/s, dialnorm 19, `compr` 0xFF | −30.70 / −19.70 LUFS | −30.70 / −19.90 LUFS |
| DEE AC-3 5.1, 448 kbit/s, dialnorm 11, `compr` 0xFF | −30.80 / −19.80 LUFS | −30.70 / −20.00 LUFS |
| DEE E-AC-3 5.1, 256 kbit/s, dialnorm 11, `compr` 0xFF | −30.80 / −19.80 LUFS | −30.70 / −20.00 LUFS |

The Reference Player also showed these facts:

- **Where the 11 dB apply.** In a syncframe with a word, its RF output is line mode plus 11 dB plus the word. In the others, it is equal to line mode.
- **The words of the Dolby encoder** agree with this. With the RF profile `none`, DEE writes 0xFF (−0.28 dB) for material at the dialogue level. It decreases the level only if the mono downmix would be above full scale. For clicks with a peak of −1.4 dBFS at dialnorm 28, this was 6.6 to 7.2 dB. `meta::HeavyCompressor` does the same.
- **7.1.** It applied the word of the last dependent substream to all eight channels (§E3.8.5). For 5.1 or 2.0 output, it used that of the independent substream.
- **Its calculation is different by a maximum of 0.3 dB.** Its gains are 2<sup>N</sup>·(1 + f), where N + f is the word as a signed 4.4 number of octaves plus 11/6. This is 11.29 dB above line mode for 0x00, and 10.98 dB for 0xFF. This decoder applies 11.00 and 10.72 dB.
- **The dialnorm.** For a dialnorm n dB above the reference, it divides by 2<sup>n/6</sup>. This decoder divides by 10<sup>n/20</sup>, as A/52 says. For dialnorm 20, the results are −11.04 dB and −11.00 dB.
- **Lo/Ro.** It does not use the normalization of §7.8.1. Thus a 3/2 stream with −3 dB for the centre and the surround is 7.66 dB louder than here, in the two modes.

**Wide E-AC-3 layouts.** §7.8 has a downmix only for the eight modes of AC-3, and not for a layout such as 7.1.4. Thus `OutputStage` first moves each channel to the nearest channel of an AC-3 mode, and then uses §7.8. For example, a top front left goes to the left. Two channels that share a position each get −3 dB. This is our own extension, and it does not change a plain AC-3 mode.

**Compared with FFmpeg** (`-ac 2`) for 3/2 with `cmixlev` −3 dB and `surmixlev` −6 dB, the SNR is 119 to 121 dB. The only difference is a constant factor of 1/2.20711. This is the normalization of §7.8.1 (1 + 0.7071 + 0.5), which FFmpeg does not apply.

**Annex D streams (`bsid` 6).** An AC-3 stream can have an `xbsi1` group with separate levels for Lt/Rt and Lo/Ro (Tables D2.3 to D2.6) and `dmixmod`. A decoder can ignore them (§D3), but `FrameDecoder` uses them (§D3.1.2, ETSI TS 102 366 clause D.2.1.2):

- Lt/Rt uses `ltrtcmixlev` and `ltrtsurmixlev`. Lo/Ro and mono use `lorocmixlev` and `lorosurmixlev`.
- Without `xbsi1`, the decoder uses `cmixlev` and `surmixlev`. A stream with `bsid` 6 also has these, for older decoders (§D4.2.1).
- `dmixmod` applies only to 3/0 and larger.
- A reserved surround level is −1.5 dB (§D2.3.1.4, §D2.3.1.6), and `DecodedFrame::alternate_bsi` shows this.
- Annex D has no LFE level. `mix_lfe` uses the +10 dB of §7.8.
- For your own downmix, use `iclforge::ac3::mix_levels(acmod, cmixlev, surmixlev, alternate_bsi)`.

**Karaoke streams (Annex C, informative).** `bsmod` 7 with an `acmod` larger than 1/0 is a karaoke programme (`iclforge::ac3::meta::is_karaoke`). The channels are L and R, a guide melody M in the centre, and the vocals V1 and V2 in the surrounds (Table C.2.1). `cmixlev` and `surmixlev` are their levels.

The *aware* reproduction is `OutputConfig::karaoke = KaraokeReproduction::kAware`, which is off by default. For two channels, it is the same as Lo/Ro. For three channels, use `DownmixTarget::kAsCoded`. The decoder then returns L, C, R and the LFE:

| coded | Lk | Ck | Rk |
|---|---|---|---|
| 3/2 (L M R V1 V2) | L + slev V1 | M | R + slev V2 |
| 3/1 (L M R V1) | L | M + slev V1 | R |
| 2/2 (L R V1 V2) | L + slev V1 | - | R + slev V2 |
| 2/1 (L R V1) | L | slev V1 | R |

- **Levels.** `slev` is the surround level for Lo/Ro (`mix_levels().loro_slev`). If the sum for an output is more than 1, all the outputs and the LFE decrease by the same factor. Thus the balance does not change.
- **The layout.** `DecodedFrame::acmod` and `lfe` describe the coded stream. For the output, use `output_channel_count(config, acmod, lfe, karaoke)` and `output_mode(config, acmod, lfe, karaoke)`. If not, a renderer puts the three channels in the positions of 3/2.
- **E-AC-3.** `Eac3Decoder` does the same for a programme with one independent substream, without dependents and objects (`is_karaoke_programme()`). A/52 does not describe this, but the decoder of Dolby does it. `DecodedAccessUnit::layout` continues to name the coded bed.
- **Not changed.** 3/0 and 2/0 stay as they are, and `kLtRt` stays an Lt/Rt downmix.

In `forge decode`, the option is `karaoke`.

The *capable* reproduction (C.2.3.2) lets the listener select the vocals. Use `KaraokeReproduction::kCapable`, and set `OutputConfig::karaoke_vocals` to `kNone`, `kV1`, `kV2` or `kBoth`. The coefficients are those of Table C.2.3:

| choice | 3/0 reproduction (`kAsCoded`) | 2/0 reproduction (`kLoRo`, `kMono`) |
|---|---|---|
| none | L, M in the centre, R | L + clev M, R + clev M |
| V1 | V1 in the centre with M | V1 at 0.7 in both, with M at clev |
| V2 | V2 in the centre with M | V2 at 0.7 in both, with M at clev |
| V1+V2 | V1 into L, V2 into R, at unity, M in the centre | V1 into L, V2 into R, at unity, with M at clev |

- `clev` is `mix_levels().loro_clev`, and "0.7" is 0.7071. The decoder does not read the surround level of the stream here.
- The 2/0 column replaces the Lo/Ro downmix. Mono is the sum of its left and right (C.2.3.1).
- If the stream does not have a vocal that you select, there is no sound for it.
- We have no karaoke stream from a different source. The tests compare each coefficient with the tables of the annex.

**The levels of the parts.** `OutputConfig::karaoke_melody_gain`, `karaoke_vocal1_gain` and `karaoke_vocal2_gain` are linear gains for M, V1 and V2, only with `kCapable`. The default of 1.0 is the table, and 0.0 is off. If you increase one part, the others can become quieter, because the sum stays at a maximum of 1. A value that is not a number, or is negative, turns the part off.

Hearth, the Sendspin extension (`karaoke_melody_db`, `karaoke_vocal1_db`, `karaoke_vocal2_db`) and the sinks use dB. `karaoke_gain_from_db()` converts these from `kKaraokeMinLevelDb` (-24, which is off) to `kKaraokeMaxLevelDb` (+12). Here, a value that is not a number becomes 0 dB. `karaoke_level_db()` keeps a level in this range.

**An AC-3 core in an E-AC-3 stream (§E2.3.1.2).** An AC-3 syncframe (`bsid` 8 or less) is then the independent substream 0. It has no `mixmdate`. Thus the downmix of the full programme uses its `cmixlev` and `surmixlev`, or its `xbsi1` group. `DecodedSubstream` and `DecodedAccessUnit` have the `bsid`, which tells you which levels are correct. The decoder never uses the `mixmdate` of a dependent substream.

**The Annex E tools.** The E-AC-3 decoder reads all of them, alone or together, in each layout up to 7.1.4:

- standard coupling (§E3.3) and enhanced coupling (§E3.5), with the default bands of Tables E2.12 and E2.13 and the interpolation of the angles (`ecplangleintrp`, §3.5.5.3)
- spectral extension (§E3.6)
- the adaptive hybrid transform with GAQ (§E3.4)
- transient pre-noise processing (§3.7).

**Transient pre-noise processing.** The decoder counts the position of a correction from the first new sample of block 0, which is 256 samples into the decoded frame. A correction can start 1528 samples before its transient, and the transient can be in a subsequent frame, up to 4092 samples after that position. The Dolby Encoding Engine does this at its low rates, and the decoder of Dolby uses the same position (`iclforge/ac3/decoder/transient_prenoise.hpp`).

If a stream uses this tool, `Eac3Decoder::decode_substream` keeps 1536 samples:

- It returns `std::nullopt` until it has these samples, and then each frame later.
- At the end of the stream, call `Eac3Decoder::flush()` one time to get the remainder.
- `decode_access_unit` waits until all the substreams of a unit are ready. It keeps those that are ready first, and thus always puts the correct ones together. `flush()` also gives these.
- A stream without this tool has no such delay.

**Block switching** (§8.2.2, §7.9). `DecodedFrame::blksw` and `DecodedSubstream::blksw` tell you which blocks used the short transform.

**Dual mono** (`acmod` 0, 1+1) is two independent programmes. The result has a second `dialnorm2` and `compr2`, and each channel uses its own DRC and dialnorm, also in the output stage. `DecodedAccessUnit::layout` is empty, and the channels are Ch1 and Ch2.

**Delta bit allocation** (§7.2.2.6) operates in the two decoders, also for the coupling channel. For the selection in the encoder, refer to [Encoding AC-3](encoding-ac3.md#delta-bit-allocation).

**Dither** (§7.3.4). A bin without bits is zero if `dithflag` is 0, and dither if it is 1. The bin has a `bap` of 0, or a `hebap` of 0 in a channel with the adaptive hybrid transform. In coupling, each channel gets its own dither after the decoupling. The generator continues from frame to frame, and thus the noise does not repeat.

**The low sample rates** (`fscod2`: 24, 22.05 and 16 kHz) use the bit allocation tables of the double rate (§E2.3.1.4).

## The object layer

An Atmos stream in DD+ has OAMD and JOC data in an EMDF container in a skip field. `Eac3Decoder` always reads it:

- **`DecodedSubstream::object_metadata`** has the programme. It is `std::nullopt` if there is no container, or if the decoder cannot read it. This never causes an error for the frame.
- **`object_audio`** has the audio of each object, from JOC.
- **`object_indices`** tells you what each audio is: a position in the sequence of the metadata (bed channels, ISF, dynamic objects). `oba::joc_object_indices()` calculates it. With only dynamic objects, as from our encoder, audio *i* is `object_metadata->objects[i]`. With a bed, `oba::bed_labels()` gives the name of the speaker.

`forge decode <in> <out.wav> <objects_dir>` writes one WAV for each object.

**The parsers read more than our encoder writes,** because real streams have more. In OAMD:

- any number of update blocks, at any position and with any ramp
- the size, zones, elevation, snap, screen reference, distance, priority and gain reuse (Table 18)
- positions relative to the previous block, and inactive objects
- more than one bed, and an intermediate spatial format
- the `trim_element`, and the `extended_object_element` with the divergence and the extended precision positions (§5.6.1.1.8 to §5.6.1.1.14, Tables 43 to 46).

An extended position is more accurate by up to two fifths of a step (1/62 for x and y, 1/15 for z). It is only for its own block. No stream from a different source has one. Thus we could test this only against the text.

If the decoder does not know an `oa_element`, it uses `oa_element_size` to go to the next, and puts the id in `DecodedProgram::skipped_elements`.

In JOC, the parser reads all five downmix configurations of Table 47 and any clip gain. For each object, it reads the number of bands, the quantizer, the sparse mode, the slope and the data points. `DecodedPayload::config` has the full configuration of the EMDF payload (§H.2.1.3). Real Dolby streams do not always follow the one form of TS 103 420 Table 56.

**What the parsers refuse:**

| Refused | Cause |
|---|---|
| `oa_md_version_bits` other than 0 | §5.6.0.1 has no layout for a different version. |
| `intermediate_spatial_format_idx` 6 or 7 | Table 11b reserves them, and the number of objects is not known. |
| `joc_dmx_config_idx` 5 to 7 | Table 48 gives no number of channels. |
| `joc_ext_config_idx` other than 0 | Table 49 reserves all the values. §6.2.1 gives no syntax and no length. |
| `emdf_version` other than 0 | §H.2.2.2 describes only version 0. |
| `protection_length_primary` = `0b00` | Table H.2.5 reserves it, and the width is not known. |

**The clip gain** (`joc_clipgain`, §6.3.3.2) is `1 + (y/32) * 2^(x-4)`, which agrees with the range of 1 to 8.75 in the clause. If you copy the text from the PDF, the "-4" can be missing. TS 103 420 does not tell where to apply this gain. A test with the Dolby Reference Player on 2026-09-22 showed that it applies to the audio of the *objects*, and never to the bed:

- the bed of the player agreed with ours at a correlation of 1.0000, for each clip gain
- the objects agreed with the formula to about 0.03 dB, with the limiter of the player off.

**The phase shift configurations.** Two configurations of Table 47 have a "90 degree phase shift". The decoder reconstructs them as those without it, because §6.6.6 does not tell it to remove the shift. A DEE stream of configuration 3 (`testdata/object-fixture/dee_joc_514.ec3`) gives each object in its own channel.

**The wide configurations.** `kDmxConfig7X` needs Lb and Rb, and `kDmxConfig5XPlus2` and `kDmxConfig5XPlus2PhaseShift` need Tfl and Tfr. These channels are in a dependent substream. Thus only `decode_access_unit` reconstructs the objects, in `Domain::kMdctBand`. With `decode_substream`, `object_audio` is empty, but the metadata is there.

## The mirror self-check

`iclforge/ac3/verify/mirror.hpp` and `iclforge/ac3/verify/eac3_mirror.hpp` compare the encoder with the decoder. The two must calculate the same number of bits for each mantissa. If they do not agree, the decoder reads at an incorrect position, and the error shows only some blocks later. The self-check compares the calculations for each block, stream and substream, and thus finds the first difference.

```cpp
// The driver most callers want: a drop-in for eac3::AccessUnitEncoder that also
// decodes every access unit it emits and diffs the two models.
iclforge::ac3::verify::Eac3MirrorEncoder encoder{config};
const auto checked = encoder.encode_access_unit(channels);
if (checked && !checked->ok()) {
    std::puts(encoder.last_report().c_str());
    // "frame 12 substream 1 block 3 channel 1: bap[87] encoder=5 decoder=4"
}
```

`iclforge::ac3::verify::MirrorEncoder` does this for AC-3. For E-AC-3, the check also includes the bit positions of the substreams, the AHT gains, and the coordinates of coupling and spectral extension. `forge eac3-encode … verify` does it for a full file.

- The two trace pointers are null by default. The cost is then one branch for each block.
- A trace never changes the output of the encoder.
- If the decoder refuses a frame, the trace has all the data up to the error.
- The delay of the transient pre-noise processing has no effect here, because the decoder writes the trace when it reads the frame.

## Recovering from a damaged frame

`iclforge::ac3::split_frames` finds the syncframes from the sync word and the size, and does not examine the CRC. Thus it finds all the frames, also if the contents of one are damaged. Decode one frame at a time, and continue after an error:

```cpp
const auto frames = iclforge::ac3::split_frames(stream);

iclforge::ac3::FrameDecoder decoder;
int recovered = 0;
int failed = 0;
for (std::size_t i = 0; i < frames->size(); ++i) {
    const auto decoded = decoder.decode_frame((*frames)[i]);
    if (!decoded) {
        const auto message = iclforge::ac3::describe(decoded.error());
        fmt::printf("frame %zu: decode failed (%.*s) - skipping\n", i,
                    static_cast<int>(message.size()), message.data());
        ++failed;
        continue;
    }
    ++recovered;
}
```

Full program: [`examples/decode_robustness.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/decode_robustness.cpp). It damages one of eight frames, and shows that the other seven decode.

### Concealing it instead: `DecoderConfig::concealment`

If you ignore a frame, there is a gap in the audio. `DecoderConfig::concealment` replaces the frame (§7.10):

```cpp
iclforge::ac3::FrameDecoder decoder{{.concealment = iclforge::ac3::ConcealmentPolicy::kRepeatFade}};
for (const auto unit : scanned->access_units) {
    const auto decoded = decoder.decode_frame(unit);
    if (!decoded) { /* only at the head of a stream - see below */ }
    if (decoded->concealed) {
        ++concealed;  // decoded->concealed->error says what went wrong
    }
}
```

| `ConcealmentPolicy` | Function |
|---|---|
| `kNone` | Returns the error. This is the default, because a decoder for tests must show a damaged frame. |
| `kRepeatFade` | Repeats the last good block. The level decreases by about 20 dB in the frame, and continues to decrease if more frames are missing. |
| `kMute` | Replaces the frame with silence. The end of the last good block plays, and thus there is a short fade. |

The two methods use the windows and the overlap of the codec. Thus the next good frame decodes correctly, without a click.

**The result.** A replacement frame is a **correct** result with `DecodedFrame::concealed`, `DecodedSubstream::concealed` or `DecodedAccessUnit::concealed`. The other fields are those of the last good frame, and `dynrng` is unity. There is no object data, because old positions would be incorrect.

**At the start of a stream,** an error stays an error, because there is no good frame yet.

**A damaged dependent substream.** The decoder then gives only the bed, and `ConcealmentAction::kBedOnly`. If the independent substream is damaged, it replaces the full unit.

In `forge decode` and `forge monitor`, use `conceal=repeat` or `conceal=mute`. They show the number of replaced frames.

`split_access_units` finds the units for `Eac3Decoder::decode_access_unit`. If a full access unit is lost, the library cannot restore it. Your transport must do this.

## Latency, from the decoder's side

[Encoding AC-3](encoding-ac3.md#latency) has the full latency. This is the part of the decoder:

| | Adds |
|---|---|
| `iclforge::ac3::FrameDecoder::latency_samples()` | Always **0** |
| `iclforge::ac3::Eac3Decoder::latency_samples()` | **0**, or 1536 if the stream uses the tool of §3.7 |

`decode_frame` returns all the 1536 samples of a frame immediately. The 256 samples of the transform are in the latency of the encoder.

For transient pre-noise processing, `Eac3Decoder` keeps 1536 samples. This is one frame of six blocks, or six frames of one block. The samples are the same and at the same position in the stream, but you get them later. Accept `std::nullopt` as no output, and call `flush()` at the end.

`latency_samples()` is 0 until a frame sets `transproce`. To calculate your buffers before the start, use `eac3::eac3_latency` of the encoder.

### Atmos objects lag the bed

The audio of the objects is **832** samples after the input, and that of the bed 256. JOC calculates the objects from the decoded bed in the QMF filterbank of TS 103 420 §7.1 (`iclforge/dsp/qmf.hpp`), which adds `dsp::kQmfDelay` (576 samples). Thus **the objects and the bed are not at the same time**. If you mix them, delay the bed by 576 samples.

- `oba::AtmosEncoder::latency()` gives the latency of the objects, and `bed_latency()` that of the bed. [`libs/ac3/tests/decoder/test_latency.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/ac3/tests/decoder/test_latency.cpp) measures the 832 samples.
- With `kMdctBand`, the delay is 256 samples and not 576. Delay the bed by 256.
- `iclforge::render::LayoutRenderer` delays the LFE, which is the only bed channel that it plays together with objects. Tell it the domain with `set_joc_domain()`. [`libs/render/tests/test_object_lfe_timing.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/render/tests/test_object_lfe_timing.cpp) measures this.

## Streams with more than one programme

A stream can have eight independent substreams (I0 to I7, §E2.3.1.2), for example for different languages. Each is a full programme, and a decoder plays one of them.

The programmes come in turn, one frame at a time. `split_access_units(stream)` gives the units of all of them. If you decode these in sequence, you mix parts of different programmes. Select one:

```cpp
const auto ids = iclforge::ac3::programme_ids(stream);          // e.g. {0, 1}
const auto units = iclforge::ac3::split_access_units(stream, ids->front());
```

`split_access_units(stream, programme)` gives only the units of that programme. If the result is empty, the stream does not have it, and this is not an error.

The decoder can also select the programme:

```cpp
iclforge::ac3::Eac3Decoder decoder{{.programme = 1}};
// A unit belonging to another programme returns std::nullopt, skipped before
// any decoding — no per-substream state advances for a programme you did not
// ask for. (std::nullopt also means the §3.7 hold-back; both call for the
// same thing from a caller: take nothing and go on to the next unit.)
```

Without `DecoderConfig::programme`, the decoder decodes each unit that you give it, and `DecodedAccessUnit::programme` tells you which programme it is.

For a muxer, `ScannedStream::programmes` describes each programme: the layout, the number of channels, `bsmod` and the units. `ScannedStream::access_units` has only the units of the **first** programme.

### Mixing an associated service: `iclforge::ac3::AssociatedServiceMixer`

`iclforge/ac3/decoder/associated_service.hpp` mixes a main programme with an associated service, for example an audio description or a commentary. The stream has the levels and the position (§E3.10), and the receiver does the mix. Decode each programme with its own `Eac3Decoder`, and give the two results to the mixer:

```cpp
iclforge::ac3::Eac3Decoder main_decoder{{.programme = 0}};
iclforge::ac3::Eac3Decoder description_decoder{{.programme = 1}};
iclforge::ac3::AssociatedServiceMixer mixer;  // one per pair of programmes

// For each frame period, once both programmes have produced their unit:
auto main = main_decoder.decode_access_unit(main_unit);
auto description = description_decoder.decode_access_unit(description_unit);
const auto applied = mixer.mix(**main, **description);  // the description joins the main, in place
// applied->main_gain_db, applied->associated_gain_db and applied->panmean say what was done
```

| Field | Applies to | Clause |
|---|---|---|
| `pgmscl`, and `pgmscl2` for the second channel of 1+1 | The programme that has it | §E3.10.1 |
| `extpgmscl` | The **other** programme. Thus a description can decrease the level of the main programme. | §E3.10.2 |
| `extpgmlscl`, `extpgmcscl`, `extpgmrscl`, `extpgmlsscl`, `extpgmrsscl`, `extpgmlfescl`, `extpgmaux1scl`, `extpgmaux2scl` | One channel of the other programme, in addition to `extpgmscl` (in dB) | §E3.10.6 |
| `dmixscl` | The other programme if it is already a stereo downmix, and **not** the values for each channel | §E3.10.7 |
| `panmean`, `panmean2` | The position of a **mono** service, with Table E3.15 for a stereo main programme and Tables E3.16 and E3.17 for 5.1. Without it, the position is the centre. | §E3.10.8 |

`meta::pgm_scale_gain()` and `meta::external_scale_gain()` change the codes into linear gains. A new gain changes gradually during the first block of the unit.

**Not applied.** `DecodedAccessUnit::mixing` shows these fields, but Annex E gives them no function:

- `premixcmpsel`, `drcsrc` and `premixcmpscl` (§E2.3.1.21, §E3.10.3)
- the fields for speech enhancement (§E2.3.1.45)
- `blkmixcfginfo`, and the reserved bits of `paninfo`.

**Our own decisions,** where the text has no rule:

- **Other layouts.** For 3.0, quad or 7.1, the mixer uses the tables for 5.1. If a speaker is missing, its part goes to the nearest one. Two speakers with the same position share the power. The heights and the LFE get nothing. The function is `pan_weights(panmean, locations)`, and the power is constant.
- **A stereo or wider service** does not use the pan. Each channel goes to the same channel of the main programme, or to the nearest.
- **The level.** The mixer applies only these gains. The dialnorm, the DRC and the downmix come from the configuration of each decoder, and there is no limiter. `AssociatedServiceMixConfig` tells the mixer which downmix each decoder made. Decode the service as it is coded, to use its pan. `associated_trim_db` is a volume control for the listener.

The two programmes have the same sample rate and number of blocks (§E2.3.1.2). If the units have different lengths or rates, `mix()` returns a `MixError`.

**Tests.** No program outside this project decodes two programmes together, and FFmpeg refuses such a stream. Thus our tests compare the results with a separate copy of Tables E3.15 to E3.17. They also encode, decode and mix a 5.1 programme with a mono description (`tests/decoder/test_associated_service*.cpp`). In the CLI, use `associated=` with `forge decode` and `forge monitor` ([Programme options](../forge/cli/metadata-options.md#programme-options-decode-qc-levels-programme)).

**Keep the units of the two decoders together.** A decoder with transient pre-noise processing gives its first unit later than the other. Thus count the units that you get, and not the calls. Keep the units of one side until the other has the same unit. When the service ends, play the remaining main programme without it.

`apps/shared/media/src/associated_mix.hpp` does this for `forge`. It also finds a service by its name from the `bsmod`.

## Decoding bytes you do not control

If the stream comes from a network or a user, read the [threat model](../threat-model.md) first. These are the main points:

- **Memory.** `scan`, `split_frames` and `split_access_units` need the full stream, and the library has no limit for its size. Set your own limit, decode one unit at a time, or use an `AccessUnitAccumulator` with your memory.
- **One frame** cannot use an unlimited quantity of memory or time, because its fields have a constant width. The decoder refuses an incorrect `frmsiz` with `kTruncated` or `kInvalidStream`.
- **After an error,** there is no audio, but the data in the decoder can be different. The contents of your buffer in the `_into` functions are then not known. If you need a clean start, make a new decoder.
- **The `_into` functions** examine the size of your buffers only with `assert`. A release build does no such check.

## Testing a decoder of your own

Each release has a [set of conformance vectors](../conformance-vectors.md). These are streams from this project with their source PCM, and a list of what each one tests. Use them to test your own decoder.

---

Refer also to:

- [Encoding AC-3](encoding-ac3.md) and [Encoding E-AC-3](encoding-eac3.md), for the encoders and the full latency
- [Muxing & sinks](muxing-and-sinks.md), for `iclforge::ac3::io::scan` with a muxer
- [Building](../building.md), for the small decoder profile.
