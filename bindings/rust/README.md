# ICL Forge Rust bindings

These bindings use the C API, `iclforge_c/iclforge.h`. There are two crates:

| Crate | Content |
|---|---|
| **`iclforge-sys`** | The declarations of the C functions. `build.rs` makes them from the header with `bindgen` in each build, so they always agree with the library. |
| **`iclforge`** | A safe Rust interface: `Result` and `Option`, automatic release of memory, and slices |

For the functions with examples, see the [Rust API](https://iainchesworthlabs.com/forge/docs/library/rust-api/).

## Why this lives in-tree

The bindings and the header must come from the same commit. Thus the crates are in this repository, and the job `build-rust` in `_build.yml` tests them. As with the Android demo, the root `CMakeLists.txt` does not include them.

## Building

You need these tools on `PATH`:

- CMake, with the minimum version of this project
- A C++23 compiler
- libclang, for bindgen. If bindgen does not find it, set `LIBCLANG_PATH`. On Windows, it is next to `clang.exe`.

You do not need vcpkg. `build.rs` builds the C API with AC-4, TrueHD and the containers, and without the programs and the tests. CMake downloads {fmt} if necessary (`cmake/Fmt.cmake`).

```bash
cargo build --workspace
cargo test --workspace
cargo run --example encode_decode_ac3 -p iclforge
cargo run --example encode_decode_eac3 -p iclforge
```

The first build compiles the codec, which takes some minutes. A later build compiles only the changes.

### How linking works

The crate links one shared library, `forge_c_shared`, which contains the full codec. `build.rs` copies `iclforge_c.dll`, `libiclforge_c.so` or the `.dylib` next to the program in `target/<profile>/`. On Windows, it also copies it into `deps/` and `examples/`. On Unix, it sets an rpath. Thus `cargo test` and `cargo run --example` operate without `LD_LIBRARY_PATH` or `PATH`.

This is only for development. If you distribute an application, you must include the shared library.

## What's covered

| Module | Content |
|---|---|
| `iclforge::ac3` | `Encoder`, `EncoderConfig`, `Decoder`, `DecodedFrame`. `Decoder::with_karaoke` has the karaoke reproduction of Annex C. |
| `iclforge::ac3::eac3` | `Eac3Encoder`, `Eac3FrameConfig`, `Eac3Decoder`, `DecodedSubstream`, and `AccessUnitEncoder` and `AccessUnit` for the wide layouts |
| `atmos` | `AtmosEncoder`, `AtmosConfig`, `ObjectPlacement` |
| `iclforge::ac4` | `Encoder`, `EncoderConfig`, `Decoder`, `DecodedFrame`, with objects, substreams and presentations |
| `truehd` | `probe`, `scan`, `ScannedStream`, `Decoder`, `Decoded`, `Encoder`, `EncoderConfig`, `AtmosConfig`, `edit_channel_meaning` |
| `metadata` | `BsiInfo`, `MixMetadata`, `AlternateBsi`, `edit_stream`, `insert_stream`, `read_frame` |
| `containers`, `iec61937` | `mux`, `Muxer`, `demux`, `Demuxer`, `BurstPacker`, `unwrap` |
| `iclforge::lyrics` | Lyrics with times |
| `stream` | `split_frames`, `split_access_units`, `stream_bsid`, `scan`, `ScannedStream` |
| `meter` | `LoudnessMeter`, `dialnorm_from_lkfs` |

To make a configuration, start with `Default::default()`, and then change the fields that you need. It calls the `_config_init` function of the C API, so the defaults are those of the library.

### Coverage

| Part | Test | Notes |
|---|---|---|
| Wide layouts (7.1, 5.1.2, 5.1.4, 7.1.4) | `tests/completeness.rs` | It encodes 5.1.2 and decodes it again. |
| Atmos objects | `tests/completeness.rs` | `has_object_metadata`, `dynamic_object` and `object_audio` read the objects back. |
| Karaoke and lyrics | `tests/karaoke.rs` | It uses the karaoke examples of the repository. |
| `stream` | `tests/completeness.rs`, `tests/atmos_meter_stream.rs` | The results are slices of your buffer, so the compiler makes sure that the buffer stays valid. |
| TrueHD | `tests/truehd_api.rs` | It compares all the files of `testdata/truehd` with the strict decode of FFmpeg. With `ICLFORGE_FORGE`, it also compares them with `forge decode`. It encodes and decodes at each width. |
| Metadata, variable bit rate, short frames | `tests/metadata.rs` | Each field goes through an encoder and a decoder. The edits decode again. |
| Containers and bursts | `tests/containers.rs` | It writes and reads each container, whole and in pieces, and reads an encrypted file of `testdata/protected`. |
| AC-4 channels | `tests/ac4_roundtrip.rs` | Stereo and 5.1, damaged frames, `Toc` and `sync_frame`. There is no test of the concealment report and the loudness metadata. |
| AC-4 objects | `tests/ac4_objects.rs` | The object substream, the lists of I-frames and the changes of the metadata |
| AC-4 presentations | `tests/ac4_presentations.rs` | The metadata groups, the substreams, the presentations, the EMDF payloads and a dialogue signal |

- The `truehd::Decoder` gets one full access unit at a time. `ScannedStream` gives the length and the start positions (`restart_for_sample`, `stream_from`). An error is `Error::Truehd(truehd::ErrorKind)`.
- The AC-4 module is always there. If the library does not have AC-4 (`ICLFORGE_BUILD_AC4`), its functions return `ICLFORGE_ERROR_UNSUPPORTED`.
- The `truehd::Encoder` gets interleaved integers. `flush` ends the stream. An error is `Error::TruehdEncode(truehd::EncodeErrorKind)`.

The bindings also do not have the `_into` forms of the decoder, the level meter (`iclforge_level_meter_t`) and the QC checks. [What is not wrapped](https://iainchesworthlabs.com/forge/docs/library/rust-api/#what-is-not-wrapped) has the full list.

## Header defects found while building this

This work found four problems of the C header:

| Problem | Status |
|---|---|
| `iclforge_object_placement_t` had no `_init()` function, so a structure of zeros gave a silent object (`gain = 0.0`). | Corrected. `iclforge_object_placement_init()` sets a gain of 1.0 and the centre of the room (0.5, 0.5, 0.0). |
| The comments of four functions did not say how long their pointer is valid. | Corrected. |
| bindgen gives C enums the type `i32` on MSVC and `u32` on Unix. | This is not an error of the header. `Error::Other(u32)` converts the value with `as`. |
| The header does not say that an enum can get new values in a later version. | Open. For this reason, `iclforge::Error` has `Error::Other(u32)` for an unknown value. |

## What .NET, Node N-API and an Android AAR would need

- **Link `forge_c_shared`**, and not `forge_c_static`. The static library needs all its dependencies.
- **Call the `_config_init` functions.** A structure of zeros is not correct. For example, a `dialnorm` of 0 is not valid (§5.4.2.8).
- **Accept unknown enum values.** In Node, use a string union with a default. In .NET, use an `int` with constants. In Kotlin, use a sealed class with `Unknown(Int)`.
