# Python bindings

The Python package `iclforge` uses the C++ classes directly, with pybind11 (`bindings/python/src/iclforge_ext/bindings.cpp`). It does not use the C API. It has these classes:

- `iclforge::ac3::FrameEncoder`, `iclforge::ac3::FrameDecoder` and `iclforge::ac3::Eac3Decoder`
- `iclforge::ac3::eac3::FrameEncoder` and `iclforge::ac3::eac3::AccessUnitEncoder`
- `iclforge::ac3::oba::AtmosEncoder`
- `iclforge::ac4::Decoder` and `iclforge::ac4::Encoder`, in `iclforge.ac4`
- the decoder and the encoder of `iclforge::truehd`, in `iclforge.truehd`.

Install it from PyPI:

```bash
pip install iclforge
```

The first release with this name is 0.11.0b1. It has wheels for Python 3.10 to 3.14 on Windows x64, macOS (Apple Silicon and Intel) and Linux (x86_64 and aarch64). The wheels include the AC-4 and TrueHD modules. PyPI has no source archive. On a different platform, install from a checkout of this repository:

```bash
pip install ./bindings/python
```

The older pre-releases 0.9.0b1 and 0.10.0b1 have the name `ac3forge` ([Renamed](../renamed.md#what-a-release-carries)). They have no AC-4 module.

- [`bindings/python/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/python/README.md) has the structure of the package, the build and more examples.
- `iclforge.__version__` is the version in the PEP 440 format. `setuptools_scm` makes it from the nearest git tag. For the tag `v0.8.0-beta.1`, it is `0.8.0b1`, and between releases it is, for example, `0.8.0b2.dev1+...` ([Releasing](../releasing.md#versioning)).

## Encoding AC-3

```python
import iclforge as ac3

encoder = ac3.FrameEncoder(ac3.EncoderConfig(bitrate_kbps=448, acmod=ac3.Acmod.k3_2, lfe=True))
stream = bytearray()
for frame in range(31):
    channels = [build_channel(tone, frame) for tone in TONES_HZ]  # 6 numpy float32 arrays
    stream += encoder.encode_frame(channels)
```

Full program: [`examples/python/encode_decode_roundtrip.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/python/encode_decode_roundtrip.py).

`encode_frame` returns one syncframe as `bytes`. It takes one of these:

- a 2-D array `(n_channels, n_samples)`
- a sequence of 1-D arrays, one for each channel. An array can be anything that `numpy` can change to `float32`, for example a list.

The channels have the **AC-3 sequence** (Table 5.8, with the LFE last), as in the [C++ API](index.md#conventions). Each has exactly `ac3.SAMPLES_PER_FRAME` (1536) samples. Refer also to [Zero-copy numpy and buffer reuse](#zero-copy-numpy-and-buffer-reuse).

`ac3.EncoderConfig` has these fields of the C++ structure: `sample_rate`, `bitrate_kbps`, `dialnorm`, `dialnorm2`, `chbwcod`, `acmod`, `lfe`, `coupling`, `cplbegf`, `cplendf`, `fast_mdct`, `drc`, `heavy`, `drc2`, `heavy2`, `cmixlev` and `surmixlev`. It does not have `fgaincod`, `dither`, `delta_allocation`, `search`, `info`, `alternate_bsi` and `trace`.

Give the fields that you want to change as keywords. An unknown keyword raises `TypeError`:

```python
config = ac3.EncoderConfig(
    acmod=ac3.Acmod.k2_0,
    bitrate_kbps=192,
    drc=ac3.profile_for(ac3.ProfileId.kFilmLight),
    heavy=ac3.HeavyConfig(peak_ceiling_dbfs=-1.0),
)
```

`ac3.profile_for(id)` gives the usual Dolby DRC curves. For a curve of your own, use `ac3.Profile(...)`.

## Decoding

```python
decoder = ac3.FrameDecoder()
for frame_bytes in ac3.split_frames(stream):
    decoded = decoder.decode_frame(frame_bytes)
    print(decoded.channel_labels, decoded.channels[0].shape)
```

- `decoded.channels` is a list of `numpy.float32` arrays, one for each channel. Each is a read-only *view* of the memory of `decoded`, and not a copy.
- `decoded.channel_labels` has the names of the channels, for example `["L", "C", "R", "Ls", "Rs", "LFE"]`. The C++ structures do not have this.
- `ac3.split_frames` and `ac3.split_access_units` divide an elementary stream into syncframes or access units.

### Output controls

`DecoderConfig` has the fields of the C++ structure ([Decoding](decoding.md)), and they apply to `FrameDecoder` and `Eac3Decoder`:

```python
config = ac3.DecoderConfig(
    output=ac3.OutputConfig(target=ac3.DownmixTarget.kLoRo, apply_dialnorm=True),
    concealment=ac3.ConcealmentPolicy.kRepeatFade,
)
decoder = ac3.FrameDecoder(config)
decoded = decoder.decode_frame(frame_bytes)
print(decoded.channel_labels)            # ['L', 'R']
if decoded.concealed is not None:
    print(decoded.concealed.error, decoded.concealed.action)
```

- `output` selects the downmix (`kAsCoded`, `kLoRo`, `kLtRt` or `kMono`) and the operating mode (`kCustom`, `kLine` or `kRf`). `mix_override` replaces the mix levels of the stream. `ac3.automatic_stereo_target()` selects the downmix that the producer prefers.
- After a downmix, `channels` and `channel_labels` are those of the downmix, and `acmod` stays the layout in the stream. `output_latency_samples` is the delay of an Lt/Rt downmix.
- `concealment` replaces a frame that does not decode. Without it, the decoder raises `Ac3DecodeError`.
- `programme` selects one programme of an E-AC-3 stream by its `substreamid`. `decode_access_unit()` returns `None` for the units of the others.
- `drc_boost_scale`, `fast_imdct`, `fast_mdct`, `joc_domain`, `skip_reconstruction` and `skip_object_reconstruction` are as in C++.
- The karaoke fields are a part of `output` in C++. If you set `output` later, it replaces them.

The decoded frames also have the metadata of the stream: `info`, `alternate_bsi`, `cmixlev`, `surmixlev` and, for E-AC-3, `mixing`.

## Karaoke streams and lyrics

An AC-3 stream with `bsmod` 7 and more than one channel is an Annex C karaoke stream. It has L and R, a guide melody M in the centre, and one or two vocals V1 and V2 in the surrounds ([Karaoke](../karaoke/index.md)). By default, `FrameDecoder` plays the channels as they are in the stream. The configuration can change this:

```python
config = ac3.DecoderConfig(
    karaoke=ac3.KaraokeReproduction.kCapable,   # kOff (default), kAware or kCapable
    karaoke_vocals=ac3.KaraokeVocals.kV1,       # kNone, kV1, kV2 or kBoth; kCapable only
    karaoke_melody_db=-6.0,                     # against Table C.2.3; kCapable only
)
decoder = ac3.FrameDecoder(config)
decoded = decoder.decode_frame(frame_bytes)
if decoded.karaoke_reproduced:
    # three channels (four with the LFE): L, C, R where five were coded.
    print(decoded.output_acmod, decoded.channel_labels)   # Acmod.k3_0 ['L', 'C', 'R']
```

| Reproduction | Result |
|---|---|
| `kOff` | No change |
| `kAware` (C.2.3.1, Table C.2.2) | L, C, R, with the melody in the centre and the vocals at the surround level of the stream |
| `kCapable` (C.2.3.2, Table C.2.3) | The listener selects the vocals and the level of each part |

**Levels.** `karaoke_melody_db`, `karaoke_vocal1_db` and `karaoke_vocal2_db` are in dB relative to Table C.2.3. They have the same range and defaults as Hearth and `forge decode karaoke-melody=`.

- 0 gives exactly the values of the table. `ac3.KARAOKE_MIN_LEVEL_DB` (-24) is off, and `ac3.KARAOKE_MAX_LEVEL_DB` (12) is the maximum.
- A value out of the range becomes the nearest limit, and a value that is not a number becomes 0 dB.
- If one part is very loud, the others become quieter, because the sum of the coefficients of an output is a maximum of 1.

**Results.**

- `decoded.acmod` is the layout in the stream.
- **`decoded.output_acmod`**, `output_lfe` and `channel_labels` are the layout of `channels`.
- `is_karaoke` and `bsmod` give the type of the stream, and `karaoke_reproduced` is true if the decoder changed the layout.
- A frame that is not karaoke does not change. The output is 3/0. `Eac3Decoder` does the same for a programme of one substream without objects, and it gives only `channel_labels`. AC-4 does not have this function.

**Lyrics.** `ac3.lyrics` reads the words of a song and their times. It identifies the format from the contents of the file:

- LRC in UTF-8, or in UTF-16 with a byte-order mark. It can have word times (`<mm:ss.xx>`) and the `V1:` and `V2:` marks of a duet.
- SubRip `.srt`, Advanced SubStation Alpha `.ass` and MIDI karaoke `.kar`.

```python
lyrics = ac3.lyrics.read("song.lrc", duration_ms=180_000)   # or lyrics.parse(bytes_or_str)
print(lyrics.title, lyrics.has_singers, len(lyrics.lines))
for line in lyrics.lines:
    print(line.start_ms, line.singer, line.text)
    for word in line.words:            # empty for a line timed as a line only
        print("   ", word.start_ms, word.end_ms, word.text)

at = lyrics.position(playing_ms, delay_ms=0)   # stateless: a seek is only another position
if at.line is not None and at.in_line:
    print(at.line, at.word, at.fraction)
```

- Times are in milliseconds from the start of the song, with the `[offset:]` of the file.
- `position()` has a `delay_ms`. A positive value shows the words later.
- `word_state()` is `kSung`, `kBeingSung` or `kNotYetSung`.
- `ac3.lyrics.find_file()` finds the file next to a media file: `name.lrc`, then `.srt`, `.ass` and `.kar`.
- An empty file, a code page (Latin-1, Windows-1255) or UTF-32 raises `ValueError` with the reason.
- A build without `iclforge::lyrics` does not have this module.

## Zero-copy numpy and buffer reuse

**Encode.** The encoder reads your array directly if it is `float32` and C-contiguous, which is the default for a new `numpy` array. It converts other arrays one time. This applies to `encode_frame`, `encode_access_unit` and the `objects` of `AtmosEncoder`.

**Decode.** `.channels` and `.object_audio` are read-only views of the memory of the decoded object. The view keeps that object alive. You cannot write to it, because that would change the state of the decoder.

**Threads.** During an encode, Python releases the GIL, and other threads can run. Do not change the array from a different thread until the call returns.

**Your own buffers.** To use the same memory for each frame, use `FrameDecoder.decode_frame_into` or `Eac3Decoder.decode_access_unit_into`:

```python
import numpy as np

decoder = ac3.FrameDecoder()
out = np.zeros((ac3.MAX_AC3_CHANNELS, ac3.SAMPLES_PER_FRAME), dtype=np.float32)
for frame_bytes in ac3.split_frames(stream):
    decoded = decoder.decode_frame_into(frame_bytes, out)  # decoded.channels stays empty
    n = ac3.fullbw_channel_count(decoded.acmod) + (1 if decoded.lfe else 0)
    print(decoded.channel_labels, out[:n])
```

`out` is a 2-D array `(buffers, ac3.SAMPLES_PER_FRAME)`, or a sequence of 1-D arrays. They must be `float32`, C-contiguous and writeable.

- You need **a minimum of** `ac3.MAX_AC3_CHANNELS` (6) buffers for `decode_frame_into`, and `ac3.eac3.MAX_RENDER_CHANNELS` (16) for `decode_access_unit_into`. The number of channels is known only after the decode. The decoder does not change the buffers that it does not need.
- An incorrect buffer raises `TypeError` or `ValueError`. The decoder does not make a hidden copy.
- `.channels` of the result is empty. Read the PCM from `out`.

## Scanning a stream

`ac3.scan()` reads the structure of a stream and does not decode the audio. It gives the layout, the programmes and the access units:

```python
result = ac3.scan(stream)
print(result.kind, result.acmod, result.lfe, result.channels)
print(f"{len(result.access_units)} access units, {ac3.stream_duration_seconds(result):.2f}s")

decoder = ac3.FrameDecoder()  # or Eac3Decoder, for an E-AC-3/kAc3CoreEac3Extension stream
for unit in result.access_units:
    decoded = decoder.decode_frame(unit)
```

- `result.access_units` has the access units of the first programme, ready for `Eac3Decoder.decode_access_unit` or `FrameDecoder.decode_frame`.
- `result.kind` is `kAc3`, `kEac3` or `kAc3CoreEac3Extension`. The last is an AC-3 core with E-AC-3 extensions (§E2.3.1.2).
- The other fields also describe the first programme. A stream with more programmes, for example other languages, has one entry for each in `result.programmes`.
- For the time of the access units, use `ac3.access_unit_timing(result, index)`, `stream_duration_samples`, `stream_duration_seconds`, `access_unit_at_sample`, `access_unit_at_seconds` and `uniform_access_unit_samples`.
- `ac3.read_frame_header` reads the header of one syncframe only.
- A damaged stream raises `ac3.Ac3ScanError` ([Errors](#errors)).

## Research trace export

`DecoderConfig(trace=...)` and `DecoderConfig(eac3_trace=...)` record data during a decode, for each block of each stream. The data are the exponents, the bit allocation pointers, the masking curve of §7.2.2.6 and the SNR offset. `ac3.verify.trace_to_csv` and `trace_to_json_lines` write them as text. Each row has a frame, substream, block, stream, kind, index and value:

```python
trace = ac3.verify.FrameTrace()
decoder = ac3.FrameDecoder(ac3.DecoderConfig(trace=trace))

csv_text = ac3.verify.trace_csv_header()
for frame in range(FRAME_COUNT):
    decoder.decode_frame(frame_bytes[frame])
    # decode_frame refills `trace` from scratch each call - read it back out
    # once per frame rather than accumulated across the loop.
    csv_text += ac3.verify.trace_to_csv(trace, frame_index=frame)
```

Full program: [`examples/python/trace_export.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/python/trace_export.py).

The `kind` tells you the meaning of the index. `exponent` and `bap` are for each *bin*, `mask` is for each *band*, and `snr_offset` is for the stream. To read the text, use `pandas.read_csv` or `read_json(lines=True)`. For Parquet, use `.to_parquet()` in pandas. `iclforge/ac3/verify/trace_export.hpp` tells you why the library does not write Parquet.

## Encoding E-AC-3

E-AC-3 is in the module `ac3.eac3`, because its `FrameEncoder` has the same name as that of AC-3. C++ has the same structure.

```python
config = ac3.eac3.FrameConfig(bitrate_kbps=192, acmod=ac3.Acmod.k2_0)
encoder = ac3.eac3.FrameEncoder(config)
frame = encoder.encode_frame(channels)  # channels: encoder.channel_count arrays, AC-3 order
```

`ac3.eac3.FrameConfig` has these fields of the C++ structure:

- the sample rate (also the three reduced rates of `fscod2`), the bit rate, `numblkscod`, `acmod` and `lfe`
- the Annex E tools (`auto_tools`, and flags such as `coupling`, `spx` and `aht`)
- the substream (`strmtyp`, `substreamid`, `chanmap`, `last_dependent`)
- `drc`, `heavy`, `drc2` and `heavy2`
- the metadata groups `mixing` (`meta.MixMetadata`) and `info` (`meta.BsiInfo`)
- `vbr` (`eac3.VbrConfig`), which replaces the constant bit rate
- `search`, `fgaincod`, `delta_allocation`, `dither` and `ac3_frmsizecod`.

```python
config = ac3.eac3.FrameConfig(
    acmod=ac3.Acmod.k3_2,
    lfe=True,
    vbr=ac3.eac3.VbrConfig(quality=0.6, max_kbps=640),
    mixing=ac3.meta.MixMetadata(dmixmod=ac3.meta.DownmixMode.kLoRo, lfemixlevcod=10),
    info=ac3.meta.BsiInfo(copyrightb=True),
)
```

- For a mean bit rate, use `VbrConfig(abr=eac3.AbrConfig(target_kbps=384))`. The encoder then does not use `quality`.
- `ac3.meta.valid_mix_metadata()` and `valid_bsi_info()` tell you if each value fits its field. The encoder refuses a value that does not fit.
- For a short frame, set `numblkscod` to 0, 1 or 2. Each encoder has `samples_per_frame`, the number of samples that it takes for each channel.
- `ac3.EncoderConfig` has `info`, and `alternate_bsi` for the alternate syntax of Annex D. [Metadata](metadata.md) describes the fields.

### Wide layouts: `ac3.eac3.AccessUnitEncoder`

A layout wider than 5.1 needs an independent substream and dependent substreams. `ac3.eac3.access_unit_config_for_layout()` makes the configuration from the name of the layout:

```python
config = ac3.eac3.access_unit_config_for_layout(ac3.eac3.LayoutId.k71, bitrate_kbps=448)
encoder = ac3.eac3.AccessUnitEncoder(config)
unit = encoder.encode_access_unit(channels)  # channels: encoder.channel_count arrays
stream += unit.bytes
```

- `ac3.eac3.LayoutId` has eight layouts: `kMono`, `kStereo`, `kDualMono`, `k51`, `k71`, `k512`, `k514` and `k714`.
- `dependent_bitrate_kbps` is the bit rate of each dependent. The default is half of `bitrate_kbps`.
- For other layouts, make an `AccessUnitConfig` yourself. Its `independent` is a `FrameConfig`, and its `dependents` is a list of them. Its `additional` is a list of `eac3.ProgrammeConfig`, for more programmes (I1 to I7).
- The result is an `ac3.eac3.AccessUnit`. `.bytes` is the full access unit. `.substream_bytes` has the length of each substream, with the independent one first.

Full program: [`examples/python/encode_eac3.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/python/encode_eac3.py).

## E-AC-3 and Atmos objects

`ac3.Eac3Decoder.decode_substream` and `decode_access_unit` return `None` if the transient pre-noise processing (§3.7) holds the PCM of a frame. At the end of the stream, call `.flush()` one time to get it.

```python
encoder = ac3.AtmosEncoder(ac3.AtmosConfig(bitrate_kbps=448), objects=2)
placements = [
    ac3.ObjectPlacement(position=ac3.Position(x=0.2, y=0.5, z=0.0)),
    ac3.ObjectPlacement(position=ac3.Position(x=0.8, y=0.5, z=0.5)),
]

decoder = ac3.Eac3Decoder()
unit = encoder.encode_frame([object0_pcm, object1_pcm], placements)
decoded = decoder.decode_access_unit(unit)
if decoded is not None and decoded.object_metadata is not None:
    for obj, audio in zip(decoded.object_metadata.objects, decoded.object_audio):
        print(obj.position.x, obj.position.y, obj.position.z, obj.gain_db, audio.shape)
```

`decoded.object_metadata` is the decoded OAMD (`ac3.DecodedProgram`), with `.program` and a list `.objects` of `ac3.DynamicObject`. `decoded.object_audio` is the audio that JOC reconstructed. The two lists have the same sequence. In a stream with bed channels, `decoded.object_indices` gives the position of each waveform in the full programme, with the bed channels first.

## Metadata edits

You can read and change the metadata of a complete AC-3 or E-AC-3 stream. The coded audio stays the same, and the library calculates the check words again.

```python
edited, summary = ac3.edit_stream_metadata(stream, ac3.MetadataEdit(dialnorm=24))
print(summary.changed, "of", summary.syncframes)

print(ac3.read_frame_metadata(ac3.split_frames(edited)[0]).dialnorm)

result = ac3.insert_stream_metadata(stream, ac3.MetadataEdit(compr=0x20))
print(len(result.bytes), result.grown, result.added_bytes)
```

- `edit_stream_metadata()` changes only the fields that each frame has. `insert_stream_metadata()` can also add one.
- An AC-3 frame has a fixed size. With `Ac3InsertSize.kNextBitRate`, each frame goes one bit rate up if there is no space.
- A failure raises `ac3.Ac3EditError`, with the reason in `.error` (`ac3.EditError`).

## Errors

In C++, a function returns a `std::expected`. In Python, an error raises an exception:

| Exception | Raised by | `.error` |
|---|---|---|
| `ac3.Ac3EncodeError` | The `encode_frame` of `FrameEncoder`, `AtmosEncoder` and `ac3.eac3.FrameEncoder`, and `ac3.eac3.AccessUnitEncoder.encode_access_unit` | `ac3.FrameError` |
| `ac3.Ac3DecodeError` | The decode functions of `FrameDecoder` and `Eac3Decoder`, and `ac3.split_frames`, `split_access_units` and `stream_bsid` | `ac3.DecodeError` |
| `ac3.Ac3ScanError` | `ac3.scan`, `ac3.read_frame_header` | `ac3.ScanError` |
| `ac3.Ac3EditError` | `ac3.read_frame_metadata`, `edit_stream_metadata`, `insert_stream_metadata` | `ac3.EditError` |

- All of them are from `ac3.Ac3Error(RuntimeError)`. The message has a prefix, such as `iclforge encode failed:`, and the text of the C++ `describe()`. `ac3.describe` gives the same text without an exception.
- An array with an incorrect number of channels or samples raises `ValueError`, because this is an error in your program. The same applies to `out` in the `_into` functions. An incorrect type of data raises `TypeError`.

## Latency

`FrameEncoder.latency`, `AtmosEncoder.latency`, `eac3.FrameEncoder.latency` and `eac3.AccessUnitEncoder.latency` return an `ac3.LatencyBudget`. `AtmosEncoder.bed_latency` is for the 5.1 bed that an older decoder plays.

- The parts are `frame_samples`, `transform_samples`, `lookahead_samples` and `holdback_samples` ([Encoding AC-3](encoding-ac3.md#latency)). `total_samples` is their sum, and `milliseconds(sample_rate)` gives the time.
- The encoders, `FrameDecoder`, `Eac3Decoder` and `ac4.Decoder` also have `latency_samples`.
- The constants are `ac3.SAMPLES_PER_FRAME`, `ac3.BLOCKS_PER_FRAME` (6) and `ac3.TRANSFORM_DELAY_SAMPLES` (256).

## Enums and result types

The enums have the same names as in C++, for example `ac3.Acmod.k3_2`. The result types are read-only.

| Names | Use |
|---|---|
| `Acmod`, `SampleRate`, `StreamType`, `StreamKind`, `ProfileId`, `CentreMixLevel`, `SurroundMixLevel` | Configurations and results. `ac3.sample_rate_hz(rate)` gives the rate in hertz, `ac3.fullbw_channel_count(acmod)` gives the number of full-bandwidth channels, and `ac3.profile_name(id)` gives the name of a profile. |
| `FrameError`, `DecodeError`, `ScanError` | The `.error` of an exception ([Errors](#errors)) |
| `FrameHeader`, `ScannedStream`, `ScannedProgramme`, `SubstreamService`, `AccessUnitTiming` | The results of `ac3.read_frame_header`, `ac3.scan` and `ac3.access_unit_timing`. The last has the start and the duration in samples, in seconds, or in a timescale. |
| `Program`, `DecodedProgram`, `DynamicObject`, `Position`, `ObjectPlacement` | [E-AC-3 and Atmos objects](#e-ac-3-and-atmos-objects). `AtmosEncoder.program` and `DecodedProgram.program` are a `Program`, with `dynamic_only`, `lfe`, `bed` and `dynamic_objects`. |
| `DownmixTarget`, `OperatingMode`, `OutputConfig`, `MixLevelOverride`, `ConcealmentPolicy`, `ConcealmentAction`, `Concealment`, `JocDomain` | [Output controls](#output-controls) |
| `FrameMetadata`, `WireMixMetadata`, `EditSummary`, `InsertedStream`, `Ac3InsertSize` | [Metadata edits](#metadata-edits) |
| `SearchCriterion` | The `search` of the encoders: `kNone`, `kDistortion` or `kPerceptual` |
| `meta.BsiInfo`, `MixMetadata`, `AlternateBsi`, and the types of their fields | The metadata of a stream, with the names of C++ ([Metadata](metadata.md)) |
| `eac3.LayoutId`, `eac3.FrameMetadata` | [Encoding E-AC-3](#encoding-e-ac-3). `eac3.FrameEncoder.encode_frame(channels, metadata=None, aux=b"")` takes the values of §7.7 as `eac3.FrameMetadata` (`dynrng`, `compr`, `dynrng2`, `compr2`), and an EMDF payload as `aux`. |
| `meta.QcPresetId`, `QcLoudnessLimit`, `QcPreset`, `QcVerdict` | `meta.qc_preset(id)` returns the limits: `target_lkfs`, `tolerance_lu`, `max_true_peak_dbtp`, `loudness_limit` and `source`. `meta.evaluate_qc_gate` returns the result for each limit, and `passed`. |
| `signing.VerifySummary`, `KeyringSummary`, `GateSummary` | The number of frames for each result of `verify_atmos_stream`, `verify_atmos_stream_any` and `gate_atmos_stream` |
| `containers.TsCodec`, `TsProfile` | The codec of a `TsTrack` (`kAc3`, `kEac3`, `kAc4`) and the profile of `mux_mpegts` (`kDvb`, `kAtsc`) |

These types are in `iclforge.ac4` ([AC-4](ac4.md)):

| Names | Contents |
|---|---|
| `Speaker`, `ObjectKind`, `DownmixTarget`, `DrcMode`, `AssociatedType`, `ConcealmentPolicy`, `ConcealmentAction`, `DecodingMode`, `CodecMode`, `RateMode`, `BedChannel`, `ObjectCoding`, `AjocDownmix`, `AdditionalPair`, `DecodeError`, `EncodeError` | The enums of `iclforge::ac4` |
| `OutputConfig` | `output_level_dbfs`, `drc`, `headphones`, `dialogue_enhancement_db`, `downmix`, `mix_lfe`, `dialogue_gain_db`, `associated_gain_db` |
| `PresentationChoice` | `presentation_id`, `index`, `language`, `associated`, `associated_type`, `headphones` |
| `DecoderConfig` | `output`, `concealment`, `presentation`, `level`, `decoding` |
| `DecodedFrame` | The samples and the objects, and `sample_rate_hz`, `sequence_counter`, `presentation_index`, `presentation_id` and `concealed` |
| `Concealment` | The `error` and the `action`, for a frame that did not decode |
| `PresentationInfo` | `index`, `presentation_id`, `md_compat`, `enabled`, `alternative`, `pre_virtualized`, `name`, `language`, `decodable`, `selectable`, `speakers` |
| `LoudnessInfo` | `dialnorm_dbfs`, `integrated_lkfs`, `true_peak_dbtp`, `loudness_range_lu`. A value is `None` until the stream has it. |
| `EncodedFrame` | `data`, `samples`, `iframe` |

## Containers, metering, QC and signing

**`iclforge.containers`** writes and reads full files as bytes:

- `mux_matroska`, `mux_mp4` and `mux_mpegts` take a `MatroskaTrack`, `Mp4Track` or `TsTrack`. `demux_matroska`, `demux_mp4` and `demux_mpegts` return the frames.
- For a [protected file](../concepts/protected-files.md), give the three `demux_` functions your keys as text: `demux_mp4(data, keys=Path("keys.txt").read_text())`. Without the correct key, the error is a `ValueError` that names the track and the key ID.
- `Mp4Track.codec_config` takes the `dac3` or `dec3` box from `iclforge.build_codec_config_box(stream)`, which reads the bitstream.
- For AC-4 in MPEG-TS, use `containers.TsCodec.kAc4` (DVB only).
- For AC-4 in MP4, use `Mp4Track(codec_id="ac-4", codec_config=...)` with the box from `ac4.Encoder.toc.build_dac4()`. Each sample is then a sync sample. This function cannot write 29.97, 59.94 or 119.88 frames per second, because the length of their frames changes. For those, use `forge` or C++.
- The `Reader` and `Writer` classes for streams, fragmented MP4, HLS and DASH are only in C++.

**`iclforge.meta`** has the `LoudnessMeter` (BS.1770), `qc_preset()` and `evaluate_qc_gate()`, which `forge qc` also uses. A measurement is `None` until there is sufficient audio.

**`iclforge.signing`** signs and verifies Atmos objects:

| Name | Function |
|---|---|
| `SigningKey` | Your key, as base64 or as raw bytes |
| `sign_atmos_stream` | Returns a signed copy of the stream |
| `has_authenticity_tag` | Tells you if there is a tag. It does not need a key. |
| `verify_atmos_stream` | Compares the tags with one key |
| `verify_atmos_stream_any` | Compares them with a list of keys |
| `gate_atmos_stream` | Returns the stream without the objects of each frame that has an incorrect tag, and a `GateSummary` |

**`Eac3Decoder` as a context manager.** At the end of `with iclforge.Eac3Decoder() as d:`, the decoder discards the PCM that it holds (§3.7). To keep it, call `flush()`.

The type stubs in `__init__.pyi` have all of these names. The step `stubtest` in wheels.yml compares them with the compiled module.

## AC-4

`iclforge.ac4` is in a build with `ICLFORGE_BUILD_AC4`, and all the wheels have it. The modules `containers`, `signing` and `truehd` are also optional in the same way. This module uses `iclforge::ac4::Decoder` and `iclforge::ac4::Encoder` directly (ETSI TS 103 190-1 V1.4.1, TS 103 190-2 V1.3.1). It has a part of their functions:

| | In the module | Not in the module |
|---|---|---|
| Decoder | The output configuration, the presentation, the concealment, the PCM, the speakers, the objects with their updates, and the loudness | The syntax trace, and the details of DRC, dialogue enhancement and downmix |
| Encoder | All of `EncoderConfig`, `encode`, `flush`, and a `Toc` for containers | The syntax trace |

The encoder writes mono, stereo, 5.0, 5.1, 5.0.4 and 5.1.4, and objects ([Encoding objects](#encoding-objects)). `DecodedFrame.objects` has the objects of a stream.

```python
ac4 = ac3.ac4

config = ac4.EncoderConfig(channels=6, bitrate_kbps=256)  # 5.1: L R C LFE Ls Rs
encoder = ac4.Encoder.create(config)
decoder = ac4.Decoder()

for frame in encoder.encode(channels):  # 6 arrays of any equal length
    decoded = decoder.decode(frame.data)  # None: no output yet, not an error
    if decoded is not None:
        print(decoded.speakers, decoded.channels[0].shape)
```

**The encoder:**

- `Encoder.create` raises `Ac4EncodeError` with the first rule that the configuration does not follow. `Encoder.refusal_reason(config)` gives the same text.
- `encode` takes a 2-D array or a sequence of 1-D arrays, one for each channel. They can have any length, but all must have the same one. The encoder divides them into frames.
- `flush()` completes the last frame and returns the remaining output.
- `toc` is a `Toc` for a container, with `build_dac4()`, `dac4_refusal()`, `media_timing()` and `samples_per_frame()`.
- `ac4.sync_frame(raw_frame, crc)` prepares a raw frame for an `.ac4` file or MPEG-2 TS.
- `codec_mode` is the mode that `kAuto` selected. `delay_samples` and `decoder_delay_samples` give the position of an input sample in the output.

**The decoder:**

- `decode(frame_bytes)` returns `None` if there is no output yet. This is not an error.
- `.channels` and `.objects[].samples` are read-only views, as for AC-3. The encode and the decode release the GIL.
- `presentations` reads the table of contents of the last frame, and `metadata_loudness` reads the loudness of the selected presentation.
- `set_output()` and `set_presentation()` apply from the next frame.
- `refusal_reason`, `latency_samples` and `reset()` are the same as in C++.

### Substreams and presentations

`EncoderConfig.substreams` lists the parts of the programme, and `presentations` lists the mixes that a player can select. This stream has a dialogue in two languages:

```python
Content = ac4.ContentClassifier

config = ac4.EncoderConfig(
    bitrate_kbps=384,
    substreams=[
        ac4.SubstreamConfig(channels=2, content=Content.kMusicAndEffects),
        ac4.SubstreamConfig(channels=1, content=Content.kDialogue, language="en"),
        ac4.SubstreamConfig(channels=1, content=Content.kDialogue, language="de"),
    ],
    presentations=[  # config 0: music and effects with dialogue; indices into `substreams`
        ac4.PresentationConfig(config=0, substreams=[0, 1], presentation_id=1),
        ac4.PresentationConfig(config=0, substreams=[0, 2], presentation_id=2),
    ],
)
encoder = ac4.Encoder.create(config)  # encode() takes four channels: L, R, English, German
german = ac4.Decoder(ac4.DecoderConfig(presentation=ac4.PresentationChoice(presentation_id=2)))
```

- `loudness`, `drc`, `downmix` and `dialogue` are the metadata groups of the stream. A presentation can have its own `loudness`, `drc` and `downmix`, and a substream has its own `dialogue`.
- If the source of a `DialogueConfig` is `DialogueSource.kStem`, call `encode(pcm, dialogue=...)`. The second argument has the dialogue only.
- `config.substreams`, `config.presentations` and the metadata groups return copies. To change one, assign a full value.

[AC-4](ac4.md#encoding-a-stream) describes the same fields in C++.

### Encoding objects

The object substream is experimental. Set `EncoderConfig.objects` to an `ObjectsConfig`, and set `experimental.objects`:

- `ObjectsConfig` has a list of `ObjectConfig`, one for each input channel. That is a bed object, a dynamic object or the LFE, with its initial `ObjectProperties`.
- `coding` is A-JOC (the default) or direct-coded. There are also `downmix`, `downmix_signals`, `decorrelation`, `parameter_bands` and others.
- `ObjectProperties` is the same class as `DecodedObject.properties`. The docstring of each field gives its range and its steps. The defaults are priority 1, depth exponent 1 and the centre of the room.

```python
objects = ac4.ObjectsConfig(
    objects=[
        ac4.ObjectConfig(properties=ac4.ObjectProperties(x=0.1, y=0.2, gain_db=-3.0)),
        ac4.ObjectConfig(lfe=True),
        ac4.ObjectConfig(bed=ac4.BedChannel.kLeft),
    ],
)
config = ac4.EncoderConfig(
    bitrate_kbps=256, experimental=ac4.Experimental(objects=True), objects=objects
)
encoder = ac4.Encoder.create(config)

# One channel of PCM per object, and the changes to the objects' metadata with the input they
# belong to: from input sample 5000 of this call, object 0 moves over 1024 samples.
move = ac4.ObjectMetadataUpdate(
    object=0, sample=5000, ramp_samples=1024, properties=ac4.ObjectProperties(x=0.75, gain_db=-12.0)
)
frames = encoder.encode(pcm, updates=[move])
```

**The limits:**

- 1 to 64 objects. A maximum of one is the LFE, and one or more are not.
- Only `frame_rate_index` 13 (frames of 2048 samples).
- The A-JOC downmix has 1 to 11 signals, and not more than the number of full-band objects. It can also be a static 5.0 or 5.1 bed.
- Direct-coded objects are dynamic objects and the LFE, without bed objects.

If you set `objects`, the encoder ignores `channels`, and `codec_mode` is that of the object substream. `config.objects` returns a copy. To change it, assign a full `ObjectsConfig`.

The decoder has its own sequence: first the LFE, then the bed objects, then the dynamic objects. In each group, the sequence is that of the configuration. `DecodedObject.updates` lists the changes in the frame, with the output sample, `ramp_samples` and `properties`.

### Exceptions

An AC-4 error raises a subclass of `ac3.Ac4Error`, which is from `ValueError`. It is not a subclass of `Ac3Error`, which is from `RuntimeError`.

| Exception | Raised by | `.error` |
|---|---|---|
| `Ac4DecodeError` | `Decoder.decode()`, if `DecoderConfig.concealment` does not replace the frame | `ac4.DecodeError` |
| `Ac4EncodeError` | `Encoder.create()`, `encode()` and `flush()` | `ac4.EncodeError` |

The message is the text of `iclforge::ac4::describe()`, or the reason of the refusal for `create()`. An argument that is not a correct array raises an ordinary `ValueError`.

**Tests.** The files are in `bindings/python/tests/`:

- `test_ac4_roundtrip.py`: stereo and 5.1, the presentation, the delay, the refusal of a channel count, and the sync word.
- `test_ac4_objects.py`: an A-JOC scene and a direct-coded one, their objects and updates, the limits and the experimental flags.
- `test_ac4_presentations.py`: the metadata, the substreams, the presentations and the dialogue signal. A decoder plays each presentation.
- `test_ac4_errors.py`: the exceptions.

## TrueHD and MLP

`iclforge.truehd` has the lossless decoder for TrueHD and MLP, and the encoder. It also gives the length, the timing and the seek points of a stream. The PCM is an `int32` array with the shape `(samples, channels)`. Each value has 24 bits, and those of a 16-bit stream are multiples of 256. The channels have the sequence of the stream, and `speakers` names them if the major sync does.

```python
import iclforge as ac3

stream = open("film.thd", "rb").read()

info = ac3.truehd.probe(stream)                 # kind, sample_rate, substreams, channels per substream, ...
decoded = ac3.truehd.decode(stream)             # the whole stream: .pcm, .sample_rate, .channels, .speakers
scan = ac3.truehd.scan(stream)                  # .samples, .duration_seconds, .restarts, ...

# Seek: the restart is the granule. Decode from the last one at or before the sample you want.
restart = scan.restart_for_sample(scan.sample_at_seconds(90.0))
joined = ac3.truehd.decode(stream[restart.offset:])
frame = joined.pcm[scan.sample_at_seconds(90.0) - scan.unit_start_sample(restart.unit)]
```

**`decode(data, presentation=Presentation.kBest, lenient=False)`** reads a full stream.

- By default, a unit with a failed check raises `TruehdError`. The checks are the check nibble, the CRCs, the parity and the lossless check. With `lenient=True`, the decoder counts the failure and continues.
- `Presentation` selects the substreams: `kBest` (the highest of 0 to 2), `k2ch`, `k6ch`, `k8ch` or `kAll`.

**`truehd.Decoder`** takes one full access unit at a time, for example from a container. It returns `None` until it gets a restart header. After you lose data, call `lost_data()`, and it waits for the next one. `access_units(data)` divides a stream into units.

**`scan(data, restart_spacing=256)`** reads the stream one time. A decoder can start only at a unit with a major sync. The scan keeps these units at a distance of `restart_spacing` or more, and 0 or 1 keeps all of them. `restart_for_sample()` gives the last one at or before a sample. `samples` does not include the padding at the end.

An error raises `TruehdError`, which is a `ValueError`, with the type in `.kind` (`truehd.ErrorKind`).

### Encoding TrueHD

```python
config = ac3.truehd.EncoderConfig(sample_rate=48000, channels=6, bits=24)
config.downmix = ac3.truehd.DownmixMode.kStandard
encoder = ac3.truehd.Encoder.create(config)

units = encoder.encode(pcm) + encoder.flush()  # pcm: an integer array (samples, channels)
open("film.thd", "wb").write(b"".join(unit.data for unit in units))
```

- Each value of the input is a signed integer with 16, 20 or 24 `bits`, and is not shifted to the left.
- The encoder keeps one restart interval, so most calls of `encode()` return an empty list. `flush()` encodes the remaining samples and ends the stream.
- `has_major_sync` is true for a unit where a decoder can start. A container needs this value.
- With `verify=True`, the library decodes each unit and compares it with the input. `stats` gives the numbers for the stream.
- `Encoder.refusal_reason(config)` tells you why `create()` refuses a configuration.
- For MLP, use `kind="mlp"`, with a maximum of 6 channels. MLP has no marker for the end, so the zeros that fill the last unit stay in the stream.

An error raises `TruehdEncodeError`, which is a `TruehdError`, with the type in `.kind` (`truehd.EncodeErrorKind`). After `kBadInput`, you can continue. After a different error, make a new encoder. [TrueHD and MLP](truehd.md) describes the options.

### TrueHD Atmos

With `EncoderConfig.atmos`, the encoder also writes a substream of up to 16 object channels. If `lfe` is true, the first of them is the LFE.

```python
config = ac3.truehd.EncoderConfig(channels=8, atmos=ac3.truehd.AtmosConfig(channels=12))
encoder = ac3.truehd.Encoder.create(config)     # encoder.input_channels is 20: 7.1, then the objects

placements = [ac3.ObjectPlacement(position=ac3.Position(x=0.5, y=0.0, z=0.0))] * encoder.dynamic_objects
encoder.place_objects(placements)               # from the next sample on
units = encoder.encode(pcm)

objects = ac3.truehd.decode(stream, presentation=ac3.truehd.Presentation.kAll)
for update in objects.object_metadata.updates:
    print(update.sample, update.ramp, update.objects[0].position.x)
```

- With `ObjectLayout.kBedMatrices`, the input has only the object channels, and the encoder makes the other presentations from them.
- `place_objects()` takes one placement for each object channel except the LFE. The objects stay there until the next call.
- `object_metadata` has the names of the bed channels, and the position, the gain and the time of each object. A `DecodedUnit` has it for one unit.
- With `max_shape_bits` more than 0, the objects are not lossless if the bit rate is too small. `stats.shaped_intervals` gives the number of these intervals.

### Metadata of a TrueHD stream

`probe(stream).channel_meaning` gives the levels and the controls of each presentation. The encoder writes the values in `EncoderConfig.channel_meaning`. `edit_channel_meaning()` changes a complete stream, and the audio stays the same:

```python
edit = ac3.truehd.ChannelMeaningEdit(sixch_dialogue_norm=24)
edited, summary = ac3.truehd.edit_channel_meaning(stream, edit)
print(summary.changed, "of", summary.major_syncs)
```

A field that is `None` stays as it is.

## What isn't exposed

**Internal tools.** The `trace` of the encoders, and `bed()` and `parameters()` of `AtmosEncoder`, are for the tests of the library. The `trace` and `eac3_trace` of `DecoderConfig` are different, and you can use them.

**Channel maps.** `DecodedAccessUnit` and `DecodedSubstream` do not have `chanmap`, `location_map()` and `layout`. Use `channel_labels`.

**Hooks of the decoder.** `ac3.DecoderConfig` does not have `syntax`, `diagnostics` and `executor`. They are pointers to C++ objects.

**`decode_substream_into`.** It does not exist, because C++ does not have it. Only `FrameDecoder.decode_frame_into` and `Eac3Decoder.decode_access_unit_into` write into your buffers.

**Scenes.** `iclforge::objects::oba::ObjectScene` is not in the module ([Spatial & Atmos objects](spatial-and-atmos.md#the-scene-iclforgeobjectsobaobjectscene)). We do not want to make an experimental type part of a stable interface. Read and write the JSON in Python, and give the placements to the encoder.

---

See also: [Encoding AC-3](encoding-ac3.md), [Decoding](decoding.md) and [Spatial & Atmos objects](spatial-and-atmos.md) for the C++ API, and [Releasing](../releasing.md#publishing-to-pypi) for the release on PyPI.
