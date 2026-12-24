# API stability and the road to v1.0

This page tells you what "stable" will mean from `v1.0.0`, and what we must do before that. All the releases up to now are `0.x.y` prereleases. They do not promise compatibility between two versions ([Versioning](../releasing.md#versioning)).

## Header tiers

The [header map](header-map.md) lists the headers that you usually use. This page tells you which of them the promise of `v1.0.0` includes. Some installed headers are only for our own libraries. We install them because a divided installation is more complex than the problem.

| Tier | Meaning |
|---|---|
| **Public** | The stable interface from `v1.0.0`. An incompatible change then needs a new major version. |
| **Experimental** | Installed and tested, but not a part of the promise ([Experimental modules](#experimental-modules)). |
| **Internal** | Installed, because `iclforge_ac3_objects` uses them. There is no promise, and they can change in any release. |
| **Diagnostic** | For tests and examination. These are real symbols, but the promise and the bindings do not include them. |
| **In-tree only** | Not installed (`iclforge::audio`). |

| Headers | Tier |
|---|---|
| `iclforge/ac3/core/types.hpp`, `tables.hpp` | Public. `SampleRate`, `Acmod` and the frame constants are in public functions. `silent_frame.hpp` uses Table 5.18. |
| `iclforge/ac3/core/eac3_tables.hpp` | Public. `chanmap` and `ChannelPlan` are in the interface of `plan.hpp`. |
| `iclforge/base/layout.hpp`, `downmix_target.hpp` | Public. `Location`, `Layout` and `DownmixTarget` are in public functions. |
| `iclforge/base/karaoke.hpp` | Public. `KaraokeReproduction` and `KaraokeVocals` are fields of `OutputConfig`. The header exports no symbol. |
| `iclforge/base/bitreader.hpp`, `bitwriter.hpp` | Internal. These read and write bits. |
| `iclforge/ac3/core/mdct.hpp`, `window.hpp` | Internal. These are parts of the transform. |
| `iclforge/ac3/core/bitalloc.hpp`, `exponents.hpp`, `mantissas.hpp` | Internal. The encoder and the decoder share this code (§7.1 to §7.3). |
| `iclforge/ac3/core/coupling.hpp`, `eac3_tools.hpp` | Internal. `plan::Tools`, the encoder or the bitstream selects these tools. |
| `iclforge/ac3/core/crc16.hpp`, `fft.hpp`, `aht_tables.hpp`, `bitalloc_tables.hpp`, `oba/joc_tables.hpp` | Internal. |
| `iclforge/ac3/encoder/encoder.hpp`, `eac3_frame.hpp`, `silent_frame.hpp`, `plan.hpp`, `assignment.hpp` | Public. |
| `iclforge/ac3/encoder/transient.hpp`, `bandwidth.hpp` | Internal. The encoder uses these tools (`bandwidth.hpp` selects `chbwcod`). |
| `iclforge/ac3/decoder/decoder.hpp`, `output.hpp`, `diagnostics.hpp` | Public. `DecoderConfig` has a field for `diagnostics.hpp`. |
| `iclforge/render/pcm_block.hpp` | Public. `PcmBlock` and `BlockSink` are the decode by block of `decoder.hpp`. |
| `iclforge/ac3/decoder/syntax_trace.hpp` | Diagnostic. |
| `iclforge/ac3/decoder/transient_prenoise.hpp` | Internal. `Eac3Decoder` uses it automatically. |
| `iclforge/ac3/decoder/serving.hpp` | **Experimental**. It selects the configuration of the decoder for the layout of the renderer. The ESP32 player and Hearth share it. |
| `iclforge/ac3/io/elementary.hpp`, `stream_accumulator.hpp`, `metadata_edit.hpp`, `probe.hpp`, `object_strip.hpp`, `dec3.hpp`, `wav.hpp` | Public. |
| `iclforge/ac3/meta/bsi.hpp`, `drc.hpp`, `loudness.hpp`, `mixing.hpp`, `qc.hpp` | Public. |
| `iclforge/render/spatial.hpp` | Public. |
| `iclforge/render/layout.hpp`, `render.hpp`, `routing.hpp`, `trim_delay.hpp`, `identify.hpp`, `float_biquad.hpp` | **Experimental**. The ESP32 player and Hearth share the renderer and the speaker management, and Hearth can still change them. |
| `iclforge/ac3/oba/atmos.hpp`, `joc.hpp`, `oamd.hpp`, `motion.hpp`, `reduce.hpp`, `scene.hpp`, `scene_osc.hpp` | Public. This includes `iclforge::objects::oba::joc`. |
| `iclforge/objects/joc_domain.hpp` | Public. `AtmosConfig` and `reconstruct()` use `joc::Domain`. |
| `iclforge/objects/emdf.hpp` | Public. |
| `iclforge/ac3/emdf/frame_layout.hpp` | Internal. `strip_objects` and `iclforge::ac3::signing` use it to read a frame. |
| `iclforge/objects/placement.hpp` | Public. `AtmosEncoder::encode_frame` takes an `ObjectPlacement`. |
| `iclforge/containers/iec61937/iec61937.hpp` | Public. |
| `iclforge/dsp/qmf.hpp` | Public. `AtmosConfig` can select `oba::joc::Domain::kQmf`. |
| `iclforge/dsp/biquad.hpp`, `resampler.hpp` | Public. You can use `dsp::resample` and `resample_planar` in your program. |
| `iclforge/ac3/analysis/levels.hpp`, `iclforge/base/levels.hpp`, `iclforge/base/loudness.hpp` | Public. The names in the AC-3 headers stay as aliases for one release. |
| `iclforge/ac3/quality/distortion.hpp`, `perceptual.hpp` | Public. |
| `iclforge/ac3/latency.hpp` | Public. |
| `iclforge/ac3/verify/mirror.hpp`, `selfcheck.hpp`, `eac3_mirror.hpp`, `eac3_selfcheck.hpp`, `trace_export.hpp`, `bap_census.hpp` | Diagnostic. |
| `ac3/audio/*` | In-tree only. |
| The headers of `matroska/`, `mp4/` and `mpegts/` | Public. |
| `iclforge/adm/ac3adm.hpp`, `model.hpp` | Public, in a module that you must turn on (`-DICLFORGE_BUILD_ADM=ON`). |
| `iclforge/adm/bridge.hpp`, `iab_bridge.hpp`, `coordinates.hpp` | Public, in the same module. |
| `iclforge/iab/ac3iab.hpp`, `model.hpp`, `mxf.hpp` | **Experimental**, but installed and on by default. |
| `iclforge/containers/iamf/iamf.hpp` | **Experimental**, because the module is new. It is installed and on by default. |
| `iclforge/ac4/core/toc.hpp`, `iclforge/ac4/decoder/decoder.hpp`, `iclforge/ac4/encoder/encoder.hpp` | **Experimental**, but installed and on by default. |
| `iclforge/ac4/core/syntax.hpp` | Diagnostic. This is the syntax trace of AC-4. |
| `iclforge_c/iclforge.h` | Public, with the limits in [C API](c-api.md). |
| `iclforge/base/crypto/signing_key.hpp`, `iclforge/ac3/signing/emdf_atmos_signer.hpp` | Public. |
| `iclforge/base/crypto/sha256.hpp`, `hmac_sha256.hpp` | Internal. Use `emdf_atmos_signer.hpp` to sign and to verify. |

**The `detail` namespace.** There is no promise for the contents of a `namespace detail`, in a header of any tier. Five public headers have one: `silent_frame.hpp`, `meta/drc.hpp`, `core/tables.hpp`, `core/window.hpp` and `core/crc16.hpp`. A `detail/` directory has the same meaning, and is not installed.

## SemVer and deprecation policy

From `v1.0.0`, the project uses standard SemVer:

- A patch release corrects the operation, and does not change the Public interface.
- A minor release adds to it.
- Only a major release can make an incompatible change to it. The ABI is compatible only in one major version ([SOVERSION](#soversion)).

Before `v1.0.0`, each `0.x` version can make an incompatible change, and some did.

Each export header has a macro for a symbol that we will remove, for example `ICLFORGE_DEPRECATED` or `ICLFORGE_ADM_DEPRECATED`. `DEFINE_NO_DEPRECATED` turns it off, because there is no stable symbol yet. This is the policy:

- **Before `v1.0.0`,** `DEFINE_NO_DEPRECATED` stays. `CHANGELOG.md` describes an incompatible change as it does all others.
- **From `v1.0.0`,** `cmake/IclforgeLibrary.cmake`, which makes all the libraries, does not use `DEFINE_NO_DEPRECATED`. It examines the major version. `iclforge::ac3_minimal` keeps it, because it has no `SOVERSION`.
- **To remove a symbol,** we first release its replacement, and mark the old symbol in the same minor release. The old symbol stays for one more minor release or longer. Only a major release removes it.

## SOVERSION

The `SOVERSION` of each library follows the version, and `cmake/IclforgeLibrary.cmake` has the rule. While the major version is 0, it is the full `PROJECT_VERSION`, because two releases have no compatible ABI.

From `v1.0.0`, it is only the major version. This is a promise: a program that you linked with 1.0.0 also operates with `libiclforge_ac3.so.1` from 1.3.0. CI must first enforce the ABI check (`abidiff` and `check_abi_symbols.py`), which now only gives a report. If not, an incompatible change can go into a release between the two steps.

The sequence is:

1. This page divides the headers into tiers. This step is complete.
2. We make the release candidate of `v1.0.0` with only the Public tier, and the `abi-gate` job becomes mandatory.
3. The pull request that prepares `v1.0.0` runs `tools/release/freeze_abi.py`, which also changes `ABI_ENFORCE` to `'true'`.

## Inline namespace for ABI tagging

An inline namespace (`namespace iclforge { inline namespace v1 { ... } }`) lets two major versions of a library operate in one process. The linker then sees `iclforge::v1::ac3::FrameEncoder`, and your code continues to use `iclforge::ac3::FrameEncoder`.

We do not have one before the release, because it changes the names of all the exported C++ symbols. `tools/release/freeze_abi.py` adds it for `v1.0.0`. In one run, the script:

1. puts each `namespace iclforge` block in the inline namespace, also in the programs, the firmware and the generators. If it did not change a block, the name would be ambiguous.
2. changes the mangled names in build files and scripts.
3. changes the symbol allowlists in `tools/ci/abi-allowlist/`.
4. sets `ABI_ENFORCE` to `'true'` in `_ci-core.yml`, which makes the ABI gate mandatory.

Without options, the script shows what it would change. Use `--apply` in the pull request that prepares `v1.0.0`. In the same pull request, change the package name `libiclforge0` to `libiclforge1` (`cmake/Packaging.cmake` and `notices/forge/notices.cmake`). The script does not do that.

**The test of 2026-12-24.** We used a copy of the source with version `1.0.0`, shared libraries and Clang 22 on Linux x64. The codec libraries, the C API, `forge`, the examples and their tests built, and all 4,355 tests passed. Each library had a `SONAME` with `.so.1` at the end, and all the exported `iclforge` symbols were in `v1`. We did not build Hearth, Crucible, the Qt programs, the ADM module, the Python package, the files for Windows, macOS and Android, or the firmware.

Six of the ten allowlists are not up to date, and the script does not cause this. For example, `libiclforge_ac3.so.txt` contains `build_codec_config_box`, which is not in the source now. Before the gate becomes mandatory, make them again with `tools/ci/check_abi_symbols.py --update` from the CI build.

## C API compile-time version

- `iclforge_version()` in `iclforge_c/iclforge.h` gives the version of the library that is linked.
- `iclforge_c/version.h` gives the version that you compiled against: `ICLFORGE_C_VERSION_MAJOR`, `_MINOR`, `_PATCH`, and one number `ICLFORGE_C_VERSION` for `#if`.
- `ICLFORGE_HAS_AC4` and `ICLFORGE_HAS_TRUEHD` are in the same header, if the library has these codecs.

CMake makes `version.h` from `version.h.in`, and `iclforge.h` includes it.

## C config struct growth

No `iclforge_*_config_t` structure has a reserved field or a size field. Your program supplies the memory of the structure, and thus its size is constant in your compiled program.

After `v1.0.0`, a new field in such a structure needs one of these:

- a new major version
- a second structure and function, for example `iclforge_encoder_config_v2_t` with a `_v2` function.

We examined a `struct_size` field, as in Vulkan, and did not select it. It adds a branch to each function, and a major version solves the same problem.

## Experimental modules

An installed module that is on by default can be outside the promise of `v1.0.0`. A new module starts as Experimental, and a decision on this page is necessary to change that. These modules are Experimental now:

- **`iclforge::iab`** (`ICLFORGE_BUILD_IAB`), the reader for SMPTE ST 2098-2. `forge atmos-iab` uses it through `iclforge::adm`, and the GUI does not. We continue to add to its model. For example, it reads MXF and does not write it ([Header map](header-map.md)).
- **`iclforge::truehd`** (`ICLFORGE_BUILD_TRUEHD`), and the `iclforge_truehd_*` functions of the C API. For the full interoperability tests (`IM6`), we need MLP and FBA material that is not public.
- **`iclforge::ac4`**, with its inspector, decoder and encoder ([AC-4](ac4.md)). We made its interface for channels, and then added fields for the immersive layouts, core decoding and objects. The code that the decoder and the encoder share has private headers, and thus no tier.
- **`iclforge::render`**, which started in the ESP32 player, and is now also in the desktop player. Its speaker management is new.
- **`iclforge::containers::iamf`**, the reader and writer for IAMF.

`iclforge::adm` is off by default (`-DICLFORGE_BUILD_ADM=ON`), but is Public. The bridge from ADM to Atmos uses it, and its interface did not change after the ADM writer and the scene timeline. A module that is off by default can be stable.

## Release criteria

We release `v1.0.0` when these are true:

1. Each header has a tier, and each new header in `ac3/` got its tier in the review. CI cannot do this check.
2. The `abi-gate` job is mandatory, and the inline namespace is there. `tools/release/freeze_abi.py` does the two ([Inline namespace](#inline-namespace-for-abi-tagging)).
3. The `### Known gaps` in `CHANGELOG.md` do not include an incomplete Public interface. A gap in the tests on real hardware is acceptable, for example for exclusive passthrough on one platform. The maintainer makes this decision for the release.
4. The C API and the Python bindings are complete, or this page or the known gaps show what is missing.

The npm package `iclforge-wasm-decoder` goes out for the first time with `v1.0.0`, after the release is complete ([Publishing to npm](../releasing.md#publishing-to-npm)).

The npm package `iclforge-wasm-decoder` is published for the first time with `v1.0.0`, after the
release is complete ([Publishing to npm](../releasing.md#publishing-to-npm)).

## Cadence and governance

There are no fixed dates for releases, and a tag starts a release ([Releasing](../releasing.md)). With fixed dates, a release can come before the criteria are true.

`v1.0.0` is a decision of the maintainer with the list above. A large number of `0.x` releases does not cause it. Until then, each version is a prerelease.
