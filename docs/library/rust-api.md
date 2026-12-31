# Rust bindings

There are two crates on [the C API](c-api.md), in [`bindings/rust/`](https://github.com/iainchesworthlabs/iclforge/tree/main/bindings/rust):

| Crate | Function |
|---|---|
| `iclforge-sys` | The raw declarations, which `bindgen` makes from `iclforge_c/iclforge.h`. Its build script compiles the C library from the same checkout and makes the declarations again at each build. Thus the two always agree. |
| `iclforge` | A safe interface, with `Result` and `Option`, slices, and handles that free themselves |

The safe crate has AC-3, E-AC-3, Atmos (OAMD and JOC), AC-4, TrueHD and MLP, and the containers. It does not have all the functions of the C API ([What is not wrapped](#what-is-not-wrapped)).

**The build.** Cargo is not part of the CMake build. The job `build-rust` in `.github/workflows/_build.yml` builds and tests the crates on Linux, Windows and macOS. It uses the toolchain in `bindings/rust/rust-toolchain.toml`. You need CMake, a C++23 compiler and libclang. [`bindings/rust/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/rust/README.md) gives the details, and tells you how a program finds the shared library.

```toml
[dependencies]
iclforge = { path = "path/to/iclforge/bindings/rust/iclforge" }
```

## Encoding

Each configuration type gets its defaults from the C function `iclforge_*_config_init()` through `Default::default()`. You set only the fields that you want to change. `ObjectPlacement::default()` is the centre of the room, with a gain of 1 and no LFE send.

```rust
let config = EncoderConfig {
    sample_rate: SampleRate::Hz48000,
    bitrate_kbps: 192,
    acmod: Acmod::Stereo,
    ..Default::default()
};
let mut encoder = Encoder::new(&config).expect("failed to create AC-3 encoder");
```

This is from [`bindings/rust/iclforge/examples/encode_decode_ac3.rs`](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/rust/iclforge/examples/encode_decode_ac3.rs). For E-AC-3, refer to [`encode_decode_eac3.rs`](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/rust/iclforge/examples/encode_decode_eac3.rs). To run them, use `cargo run --example <name> -p iclforge`.

`Eac3FrameConfig` has all the settings of the C structure. `vbr` is a variable or average bit rate, and `blocks` gives short frames. `mixing` and `info` are the service metadata, and the decoded types have functions with the same names:

```rust
use iclforge::eac3::{Eac3FrameConfig, FrameBlocks, VariableBitRate};
use iclforge::metadata::{DownmixMode, MixMetadata};

let config = Eac3FrameConfig {
    vbr: Some(VariableBitRate { quality: 0.6, max_kbps: Some(640), ..Default::default() }),
    blocks: FrameBlocks::Three, // 768 samples: see `samples_per_frame()`
    mixing: Some(MixMetadata { dmixmod: DownmixMode::LoRo, ..Default::default() }),
    ..Default::default()
};
```

## Decoding

`Decoder` and `Eac3Decoder` are the same as `iclforge_decoder_t` and `iclforge_eac3_decoder_t`. A slice from `channel_samples()` borrows from its frame, and the compiler does not let it live longer. The C header has the same rule as text ([C API](c-api.md#decoding)).

`Eac3Decoder::decode_substream` and `decode_access_unit` return `Result<Option<_>, Error>`. `None` is not an error. It means that the transient pre-noise processing holds the PCM of that frame. At the end of the stream, `flush()` gives it to you.

```rust
let decoded = decoder
    .decode_substream(&encoded)
    .expect("decode_substream failed")
    .expect("auto_tools without transient pre-noise never holds a frame back");
```

This is from `encode_decode_eac3.rs`.

## Karaoke and lyrics

`Decoder::with_karaoke(&DecoderConfig, &KaraokeConfig)` plays an Annex C karaoke stream as a karaoke-aware or karaoke-capable decoder. Such a stream has `bsmod` 7 and more than one channel: L and R, a guide melody, and one or two vocals. The defaults of `KaraokeConfig` are: off, the two vocals, and each level at 0 dB.

```rust
let karaoke = KaraokeConfig {
    reproduction: KaraokeReproduction::Capable,
    vocals: KaraokeVocals::V1,
    melody_db: -6.0, // against Table C.2.3; 0.0 is the table, KARAOKE_MIN_LEVEL_DB is off
    ..Default::default()
};
let mut decoder = Decoder::with_karaoke(&DecoderConfig::default(), &karaoke)?;
let frame = decoder.decode_frame(syncframe)?;
if frame.karaoke_reproduced() {
    // three channels (four with the LFE): L, C, R where five were coded.
    assert_eq!(frame.output_acmod(), Some(Acmod::Channels3_0));
}
```

| Function of `DecodedFrame` | Result |
|---|---|
| `acmod()` | The layout in the stream |
| `output_acmod()`, `output_lfe()` | The layout of the samples that you get |
| `is_karaoke()`, `bsmod()` | The type of the stream |
| `karaoke_reproduced()` | True if the decoder changed the layout |

The levels are only for the capable decoder. Their range is `KARAOKE_MIN_LEVEL_DB` (-24, which is off) to `KARAOKE_MAX_LEVEL_DB` (12), as in Hearth. The output is 3/0. `Eac3Decoder` and AC-4 do not have this function ([C API](c-api.md#karaoke-streams-annex-c)).

**Lyrics.** `iclforge::lyrics::Lyrics::parse(&bytes, duration_ms)` reads LRC (UTF-8 or UTF-16), SubRip, Advanced SubStation Alpha and MIDI karaoke. It identifies the format from the contents. For other data, the error is `LyricsError::Unreadable(reason)`.

- `lines()` and `Line::words()` borrow from the lyrics.
- `position(position_ms, delay_ms)` gives the line and the word at a time.
- `Word::state(position_ms)` tells you if the singer sang the word, sings it now, or did not sing it yet.
- Your program reads the file. The crate reads only the bytes.

## AC-4

`iclforge::ac4` is the safe interface to `iclforge_ac4_decoder_t` and `iclforge_ac4_encoder_t` (ETSI TS 103 190-1 V1.4.1, TS 103 190-2 V1.3.1). It has the same structure as the AC-3 part. There is no Cargo feature for it, and it is in each build of the crate. If the C library has no AC-4, each call gives `ICLFORGE_ERROR_UNSUPPORTED`, which is `Error::Other(4)`.

```rust
use iclforge::ac4::{Decoder, DecoderConfig, Encoder, EncoderConfig};

let config = EncoderConfig { channels: 6, bitrate_kbps: 256, ..Default::default() }; // 5.1
let mut encoder = Encoder::new(&config).expect("failed to create AC-4 encoder");
let mut decoder = Decoder::new(&DecoderConfig::default()).expect("failed to create AC-4 decoder");

for frame in encoder.encode(&channels).unwrap() {  // any equal-length spans, one per channel
    if let Some(decoded) = decoder.decode(frame.data()).unwrap() {  // None: no output yet, not an error
        println!("{:?} {}", decoded.speaker(0), decoded.channel_samples(0).len());
    }
}
```

[`bindings/rust/iclforge/tests/ac4_roundtrip.rs`](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/rust/iclforge/tests/ac4_roundtrip.rs) uses the same steps. There is no example program for AC-4.

**The encoder:**

- `encode` takes slices of any length, all with the same length. The encoder divides them into frames.
- `flush` completes the last frame and returns the remaining output.
- `toc()` returns a `Toc` for a container, with `build_dac4()`, `dac4_refusal()`, `media_timing()` and `samples_per_frame()`.
- `codec_mode()` is the mode that `kAuto` selected.
- `delay_samples()` and `decoder_delay_samples()` give the position of an input sample in the output.
- The function `iclforge::ac4::sync_frame()` adds the sync word of Annex G.3.1 and an optional CRC.

**The decoder:**

- `decode` returns `Result<Option<DecodedFrame>, Error>`. `None` means that there is no output yet.
- `samples_per_channel()` can be different for each stream, because the frame length of AC-4 follows the frame rate.
- `presentations()` reads the table of contents of the last frame, and `metadata_loudness()` reads the loudness of the selected presentation.
- `set_output()` and `set_presentation()` apply from the next frame.
- `refusal_reason()`, `latency_samples()` and `reset()` are the same as in C++.
- `DecodedFrame::objects()` lists the objects, and is empty for a stream with channels. Each `DecodedObject` has its `properties` at the first sample, and its `updates` in the frame.

**Errors.** Each `ICLFORGE_ERROR_AC4_*` has its own `Error`:

- `Ac4DecodeTruncated`, `Ac4DecodeInvalidToc`, `Ac4DecodeInvalidStream`, `Ac4DecodeUnsupported`, `Ac4DecodeMissingIFrame`
- `Ac4EncodeInvalidConfig`, `Ac4EncodeInvalidInput`. `Encoder::refusal_reason(&config)` gives the reason for the first.

### Substreams and presentations

`EncoderConfig::substreams` lists the parts of the programme, and `presentations` lists the mixes that a player can select. This stream has a dialogue in two languages:

```rust
use iclforge::ac4::{ContentClassifier, EncoderConfig, PresentationConfig, SubstreamConfig};

let part = |channels, content, language: &str| SubstreamConfig {
    channels,
    content: Some(content),
    language: language.into(),
    ..Default::default()
};
let mix = |substreams: &[i32]| PresentationConfig {
    config: Some(0), // music and effects with dialogue
    substreams: substreams.to_vec(),
    ..Default::default()
};
let config = EncoderConfig {
    bitrate_kbps: 384,
    substreams: vec![
        part(2, ContentClassifier::MusicAndEffects, ""),
        part(1, ContentClassifier::Dialogue, "en"),
        part(1, ContentClassifier::Dialogue, "de"),
    ],
    presentations: vec![mix(&[0, 1]), mix(&[0, 2])],
    ..EncoderConfig::default()
};
// Encoder::encode() now takes four channels: L, R, English, German.
```

`loudness`, `drc`, `downmix` and `dialogue` are the metadata groups of the stream. For a dialogue in a separate signal (`DialogueSource::Stem`), call `encode_dialogue()`. [AC-4](ac4.md#encoding-a-stream) describes the same fields in C++.

### Encoding objects

The object substream is experimental. Set `EncoderConfig::objects` to an `ObjectsConfig`, and set `experimental.objects`:

- `ObjectsConfig` has one `ObjectConfig` for each input channel. That is a bed object (`BedChannel`), a dynamic object or the LFE, with its initial `ObjectProperties`.
- It also has the type of code: `ObjectCoding`, `AjocDownmix`, `downmix_signals`, `decorrelation`, `parameter_bands` and others.
- The encoder and the decoder use the same `ObjectProperties`. The comment on each field gives its range and its steps. The defaults are those of C++ (priority 1, depth exponent 1, the centre of the room).
- `EncoderConfig` is `Clone` and not `Copy`, because it contains vectors.

```rust
use iclforge::ac4::{
    BedChannel, Encoder, EncoderConfig, Experimental, ObjectConfig, ObjectMetadataUpdate,
    ObjectProperties, ObjectsConfig,
};

let config = EncoderConfig {
    bitrate_kbps: 256,
    experimental: Experimental { objects: true, ..Default::default() },
    objects: Some(ObjectsConfig {
        objects: vec![
            ObjectConfig {
                properties: ObjectProperties { position: [0.1, 0.2, 0.0], gain_db: -3.0, ..Default::default() },
                ..Default::default()
            },
            ObjectConfig { lfe: true, ..Default::default() },
            ObjectConfig { bed: Some(BedChannel::Left), ..Default::default() },
        ],
        ..Default::default()
    }),
    ..Default::default()
};
let mut encoder = Encoder::new(&config)
    .unwrap_or_else(|_| panic!("{}", Encoder::refusal_reason(&config)));

// One slice of PCM per object, and the changes to the objects' metadata with the input they
// belong to: from input sample 5000 of this call, object 0 moves over 1024 samples.
let moves = [ObjectMetadataUpdate {
    object: 0,
    sample: 5000,
    ramp_samples: 1024,
    properties: ObjectProperties { position: [0.75, 0.25, 0.4], gain_db: -12.0, ..Default::default() },
}];
let frames = encoder.encode_objects(&pcm, &moves).unwrap();
```

**The limits:**

- 1 to `ICLFORGE_AC4_MAX_OBJECTS` (64) objects. A maximum of one is the LFE, and one or more are not.
- Only `frame_rate_index` 13.
- The A-JOC downmix has 1 to `ICLFORGE_AC4_MAX_DOWNMIX_SIGNALS` (11) signals, and not more than the number of full-band objects. It can also be a static 5.0 or 5.1 bed.
- Direct-coded objects are dynamic objects and the LFE, without bed objects.

The error is `Ac4EncodeInvalidInput` if an update names an unknown object, is before the first sample, or has a property out of its range.

The decoder has its own sequence: first the LFE, then the bed objects, then the dynamic objects. In each group, the sequence is that of the configuration.

**Tests.** The files are [`ac4_roundtrip.rs`](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/rust/iclforge/tests/ac4_roundtrip.rs), [`ac4_objects.rs`](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/rust/iclforge/tests/ac4_objects.rs) and [`ac4_presentations.rs`](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/rust/iclforge/tests/ac4_presentations.rs):

- The first encodes and decodes stereo and 5.1 tones. It examines the level, the speakers, a damaged frame, the `Toc`, the sync frame and the refusals.
- The second encodes an A-JOC scene and a direct-coded scene, with the crate and with the raw C calls. The bytes must be the same. It also decodes them, and compares the objects and the time of an update.
- The third encodes the metadata, the substreams, the presentations and a dialogue signal. It decodes each presentation.

## TrueHD and MLP

`iclforge::truehd` decodes and encodes TrueHD and MLP ([TrueHD and MLP](truehd.md)).

| Name | Function |
|---|---|
| `probe` | Reads the first major sync and the subsequent restart headers |
| `scan` | Divides a `.thd` or `.mlp` file into access units |
| `ScannedStream` | The length of a stream, and the points at which a decoder can start (`restart_for_sample`, `stream_from`) |
| `Decoder` | Decodes one full access unit at a time. After a failed check, the decoder can continue (`lost_data`, `reset`, `counters`, and a lenient mode). |
| `Decoded` | The samples as 24 bits in an `i32`, and the name of each channel |
| `Encoder`, `EncoderConfig` | Encodes interleaved integers of 16, 20 or 24 bits. `flush` ends the stream, and `stats` gives its numbers. |
| `EncodedUnit` | One access unit, and `has_major_sync` for a container |
| `EncoderConfig::kind` | `StreamKind::Mlp` writes MLP |
| `EncoderConfig::atmos`, `Encoder::place_objects` | The object channels of an Atmos stream, and their positions. This part is experimental ([TrueHD Atmos](c-api.md#truehd-atmos)). |
| `Decoded::object_metadata` | The positions of the objects, in a unit that has them |
| `edit_channel_meaning` | Changes the channel meaning of a complete stream in place |

```rust
use iclforge::truehd::{Downmix, Encoder, EncoderConfig};

let config = EncoderConfig { channels: 6, downmix: Downmix::Standard, ..Default::default() };
let mut encoder = Encoder::new(&config)?;
let mut units = encoder.encode(&pcm)?; // empty until a restart interval is full
units.extend(encoder.flush()?);
```

A failure of a read or a decode is `Error::Truehd(truehd::ErrorKind)`, and a failure of an encode is `Error::TruehdEncode(truehd::EncodeErrorKind)`. The test `truehd_api.rs` compares each fixture in `testdata/truehd` with the strict decode of FFmpeg. It also encodes and decodes at each width.

## Containers and bursts

`iclforge::containers` writes and reads Matroska, MP4, fragmented MP4 and MPEG-2 transport streams ([C API](c-api.md#containers)):

```rust
use iclforge::containers::{codec_config, demux, mux, Container, DemuxOptions, Track};

let scanned = iclforge::stream::scan(&stream)?;
let track = Track { codec_config: codec_config(&scanned)?.to_vec(), ..Default::default() };
let file = mux(Container::Mp4, &track, None, &frames, None)?;

let demuxed = demux(Container::Mp4, &file, &DemuxOptions::default())?;
assert_eq!(demuxed.contents().codec_id, "ec-3");
for frame in demuxed.frames() { /* a slice of `file` where possible */ }
```

- `Muxer` and `Demuxer` do the same in pieces.
- `DemuxOptions::keys` is the text of a key file, for encrypted tracks. A failure is a `DemuxError`, with a sentence in `detail`.
- `iclforge::iec61937` has `BurstPacker` and `unwrap`, for S/PDIF and HDMI.

## Metadata edits

`iclforge::metadata` has `edit_stream`, which changes the metadata of a complete AC-3 or E-AC-3 stream in place, `insert_stream`, which adds a field, and `read_frame` ([C API](c-api.md#ac-3-and-e-ac-3-metadata-edits)):

```rust
use iclforge::metadata::{edit_stream, MetadataEdit};

let summary = edit_stream(&mut stream, &MetadataEdit { dialnorm: Some(27), ..Default::default() })?;
```

## What is covered

| Module | Contents |
|---|---|
| `iclforge::ac3` | `Encoder`, `EncoderConfig` (with dual mono, DRC, heavy compression, the mix levels and the metadata), `Decoder`, `DecodedFrame`. For karaoke: `Decoder::with_karaoke`, `KaraokeConfig`, `KaraokeReproduction` and `KaraokeVocals`. |
| `iclforge::eac3` | `Eac3Encoder`, `Eac3FrameConfig` (all the settings), `VariableBitRate`, `FrameBlocks`, `Eac3FrameMetadata`, `AccessUnitEncoder` and `AccessUnit` for wide layouts, `Eac3Decoder`, `DecodedSubstream`, `DecodedAccessUnit` |
| `iclforge::atmos` | `AtmosEncoder`, `AtmosConfig`, `ObjectPlacement`, and the functions that read OAMD and JOC from `DecodedSubstream` and `DecodedAccessUnit` |
| `iclforge::ac4` | The encoder, the decoder, their configurations, the substreams and presentations, the objects, `PresentationInfo`, `LoudnessInfo`, `Toc` and `sync_frame` ([AC-4](#ac-4)) |
| `iclforge::truehd` | The decoder, the encoder, `probe` and `scan` ([TrueHD and MLP](#truehd-and-mlp)) |
| `iclforge::metadata` | `BsiInfo`, `MixMetadata`, `AlternateBsi`, and the edits of a complete stream ([Metadata edits](#metadata-edits)) |
| `iclforge::containers`, `iclforge::iec61937` | The files and the bursts ([Containers and bursts](#containers-and-bursts)) |
| `iclforge::lyrics` | `Lyrics::parse`, `LyricsError`, `Line`, `Word`, `Singer`, `WordState`, `LyricPosition` |
| `iclforge::stream` | `split_frames`, `split_access_units`, `stream_bsid`, `scan` and `ScannedStream`: the type, sample rate and layout of a stream, and a slice for each access unit |
| `iclforge::meter` | `LoudnessMeter` (for an `acmod` or a `chanmap` of BS.1770-5) and `dialnorm_from_lkfs` |
| `iclforge` | `Bytes` (an encoded buffer), `Error` and `version()` |

**Errors.** `iclforge::Error` is the same as `iclforge_status_t`, with `Error::Other(u32)` for a value that the crate does not know. Thus a newer library cannot cause a panic or an incorrect error. The scan errors of AC-3 (`ICLFORGE_ERROR_SCAN_*`) are also `Error::Other`.

**Tests.** The tests are in `bindings/rust/iclforge/tests/`. They encode and decode each `acmod` with and without the LFE, a 5.1.2 layout, and Atmos objects with their positions and audio.

## What is not wrapped

`iclforge-sys` declares each C function. The safe crate does not have these functions. To use them, call `iclforge_sys` directly:

- the decode into your own buffer (`iclforge_decoder_decode_frame_into`, `iclforge_eac3_decoder_decode_access_unit_into`)
- the level meter (`iclforge_level_meter_*`) and the QC limits (`iclforge_qc_*`, `iclforge_evaluate_qc_gate`)
- the programmes, the timing and the DVB and ATSC descriptors of a scanned stream, and its raw `bsmod`, `dsurmod` and `channel_map`
- the metadata of a decoded frame (`compr`, `dynrng`, `dialnorm2`), the `chanmap` of a substream, and the layout of an access unit
- `iclforge_latency_ms` and the functions with only the number of samples. `Latency::total_samples()` gives the sum.

Rust has the same limits as C ([What is deliberately out of scope](c-api.md#what-is-deliberately-out-of-scope)). Scene files (`iclforge::objects::oba::ObjectScene`) are not in the C API, and thus not here.

## Notes for the next binding

- Link the shared C library, which contains the codecs.
- Call the `_init` function of each configuration before you set a field. A structure with only zeros is incorrect for some of them. For example, a `dialnorm` of 0 is not permitted, and a `gain` of 0 in `iclforge_object_placement_t` is silent.
- The type of a C enum is different between compilers. `bindgen` uses `i32` on MSVC and `u32` on Unix. Convert the value in the two directions.
- Accept unknown values in each enum, because a later version can add some.
