# API stability and the road to v1.0

This page tells you what "stable" will mean from `v1.0.0`, and what we must do before that. All the releases up to now are `0.x.y` prereleases. They do not promise compatibility between two versions ([Versioning](../releasing.md#versioning)).

## Header tiers

The [header map](header-map.md) lists the headers that you usually use. This page tells you which of them the promise of `v1.0.0` includes. Some installed headers are only for our own libraries. We install them because a divided installation is more complex than the problem.

| Tier | Meaning |
|---|---|
| **Public** | The stable interface from `v1.0.0`. An incompatible change then needs a new major version. |
| **Experimental** | Installed and tested, but not a part of the promise ([Experimental modules](#experimental-modules)). For a module, the row names its directory. |
| **Internal** | Installed, because `iclforge_ac3_objects` uses them. There is no promise, and they can change in any release. |
| **Diagnostic** | For tests and examination. These are real symbols, but the promise and the bindings do not include them. |
| **In-tree only** | Not installed (`iclforge::audio`). |

| Headers | Tier |
|---|---|
| `iclforge/ac3/core/types.hpp`, `tables.hpp` | Public. `SampleRate`, `Acmod` and the frame constants are in public functions. `silent_frame.hpp` uses Table 5.18. |
| `iclforge/ac3/core/eac3_tables.hpp` | Public. `chanmap` and `ChannelPlan` are in the interface of `plan.hpp`. |
| `iclforge/base/version.hpp`, `iclforge/ac3/version.hpp` | Public. The names in the AC-3 header are aliases. |
| `iclforge/base/layout.hpp`, `downmix_target.hpp`, `speaker.hpp` | Public. `Location`, `Layout`, `DownmixTarget` and `Speaker` are in public functions. |
| `iclforge/base/dynamic_range.hpp`, `iclforge/ac3/decoder/dynamic_range.hpp` | Public. A player applies the choice of its listener to `DecoderConfig` with them. |
| `iclforge/base/executor.hpp` | Public. `DecoderConfig` has a field for `Executor`. Your program implements the class, so a new virtual function is an incompatible change. |
| `iclforge/base/boxed_optional.hpp` | Public. The encoder and decoder configurations hold their optional settings in it. |
| `iclforge/base/wav.hpp` | Public. `iclforge/ac3/io/wav.hpp` uses its types. |
| `iclforge/base/karaoke.hpp` | Public. `KaraokeReproduction` and `KaraokeVocals` are fields of `OutputConfig`. The header exports no symbol. |
| `iclforge/base/bitreader.hpp`, `bitwriter.hpp`, `crc16.hpp` | Internal. These read, write and check bits. |
| `iclforge/base/number_parse.hpp` | Internal. It reads a decimal number without the locale. |
| `iclforge/base/syntax_trace.hpp` | Diagnostic. The syntax traces of the codecs use it. |
| `iclforge/ac3/core/mdct.hpp`, `window.hpp` | Internal. These are parts of the transform. |
| `iclforge/ac3/core/bitalloc.hpp`, `exponents.hpp`, `mantissas.hpp` | Internal. The encoder and the decoder share this code (§7.1 to §7.3). |
| `iclforge/ac3/core/coupling.hpp`, `eac3_tools.hpp` | Internal. `plan::Tools`, the encoder or the bitstream selects these tools. |
| `iclforge/ac3/core/crc16.hpp`, `aht_tables.hpp`, `bitalloc_tables.hpp`, `oba/joc_tables.hpp` | Internal. |
| `iclforge/ac3/encoder/encoder.hpp`, `eac3_frame.hpp`, `silent_frame.hpp`, `plan.hpp`, `assignment.hpp` | Public. |
| `iclforge/ac3/encoder/transient.hpp`, `bandwidth.hpp` | Internal. The encoder uses these tools (`bandwidth.hpp` selects `chbwcod`). |
| `iclforge/ac3/decoder/decoder.hpp`, `output.hpp`, `diagnostics.hpp` | Public. `DecoderConfig` has a field for `diagnostics.hpp`. |
| `iclforge/ac3/decoder/associated_service.hpp` | Public. It mixes a main programme with an associated service. |
| `iclforge/render/pcm_block.hpp` | Public. `PcmBlock` and `BlockSink` are the decode by block of `decoder.hpp`. |
| `iclforge/ac3/decoder/syntax_trace.hpp` | Diagnostic. |
| `iclforge/ac3/decoder/transient_prenoise.hpp` | Internal. `Eac3Decoder` uses it automatically. |
| `iclforge/ac3/decoder/serving.hpp` | **Experimental**. It selects the configuration of the decoder for the layout of the renderer. The ESP32 player and Hearth share it. |
| `iclforge/ac3/io/elementary.hpp`, `stream_accumulator.hpp`, `metadata_edit.hpp`, `probe.hpp`, `object_strip.hpp`, `dec3.hpp`, `wav.hpp` | Public. |
| `iclforge/ac3/meta/bsi.hpp`, `drc.hpp`, `loudness.hpp`, `mixing.hpp`, `qc.hpp` | Public. |
| `iclforge/render/spatial.hpp` | Public. |
| The other headers of `iclforge/render/` | **Experimental**. The ESP32 player and Hearth share the renderer and the speaker management, and Hearth can still change them. |
| `iclforge/ac3/oba/atmos.hpp`, `joc.hpp` | Public. This includes `iclforge::objects::oba::joc`. |
| `iclforge/objects/oamd.hpp`, `motion.hpp`, `reduce.hpp`, `scene.hpp`, `scene_osc.hpp` | Public. |
| `iclforge/objects/aliases.hpp` | Internal. It keeps the old names `iclforge::oba` and `iclforge::emdf`, and we can remove them in any release. Use `iclforge::objects::oba` and `iclforge::objects::emdf`. |
| `iclforge/objects/joc_domain.hpp` | Public. `AtmosConfig` and `reconstruct()` use `joc::Domain`. |
| `iclforge/objects/emdf.hpp` | Public. |
| `iclforge/ac3/emdf/frame_layout.hpp` | Internal. `strip_objects` and `iclforge::ac3::signing` use it to read a frame. |
| `iclforge/objects/placement.hpp` | Public. `AtmosEncoder::encode_frame` takes an `ObjectPlacement`. |
| `iclforge/containers/iec61937/iec61937.hpp` | Public. |
| `iclforge/containers/iec61937/mat.hpp` | **Experimental**, with TrueHD. |
| `iclforge/containers/timed_text.hpp` | Public. The readers for the text in Matroska and MP4 give its types. |
| `iclforge/dsp/qmf.hpp` | Public. `AtmosConfig` can select `oba::joc::Domain::kQmf`. |
| `iclforge/dsp/biquad.hpp`, `resampler.hpp`, `stream_resampler.hpp` | Public. You can use `dsp::resample`, `resample_planar` and `StreamResampler` in your program. |
| `iclforge/dsp/fft.hpp` | Internal. The transforms of the codecs use it. |
| `iclforge/dsp/spectrum.hpp` | In-tree only. It uses a header of `detail/`. |
| `iclforge/ac3/analysis/levels.hpp`, `iclforge/base/levels.hpp`, `iclforge/base/loudness.hpp` | Public. The names from `base` in the AC-3 headers are aliases. |
| `iclforge/ac3/quality/distortion.hpp`, `perceptual.hpp` | Public. |
| `iclforge/ac3/latency.hpp` | Public. |
| `iclforge/ac3/verify/mirror.hpp`, `selfcheck.hpp`, `eac3_mirror.hpp`, `eac3_selfcheck.hpp`, `trace_export.hpp`, `bap_census.hpp` | Diagnostic. |
| `ac3/audio/*` | In-tree only. |
| `iclforge/containers/matroska/`, `iclforge/containers/mp4/`, `iclforge/containers/mpegts/` | Public. |
| `iclforge/adm/ac3adm.hpp`, `model.hpp` | Public, in a module that you must turn on (`-DICLFORGE_BUILD_ADM=ON`). |
| `iclforge/adm/bridge.hpp`, `iab_bridge.hpp`, `coordinates.hpp` | Public, in the same module. |
| `iclforge/iab/` | **Experimental**, but installed and on by default. |
| `iclforge/containers/iamf/` | **Experimental**, because the module is new. It is installed and on by default. |
| `iclforge/ac4/core/syntax.hpp` | Diagnostic. This is the syntax trace of AC-4. |
| The other headers of `iclforge/ac4/` | **Experimental**, but installed and on by default. |
| `iclforge/truehd/` | **Experimental**, but installed and on by default. |
| `iclforge_c/iclforge.h`, `iclforge_c/version.h` | Public, with the limits in [C API](c-api.md). |
| `iclforge/base/crypto/signing_key.hpp`, `decryption_keys.hpp`, `iclforge/ac3/signing/emdf_atmos_signer.hpp` | Public. |
| `iclforge/base/crypto/content_signature.hpp`, `credentials.hpp`, `chain.hpp`, `x509.hpp`, `ecdsa_p256.hpp` | **Experimental**, with AC-4. Only the content signature of AC-4 uses them. |
| `iclforge/base/crypto/der.hpp`, `pem.hpp`, `sha1.hpp`, `thrift_binary.hpp` | Internal. The content signature uses these formats. |
| `iclforge/base/crypto/sha256.hpp`, `hmac_sha256.hpp`, `aes.hpp` | Internal. Use `emdf_atmos_signer.hpp` to sign and to verify, and the container readers to decrypt. |

**The `detail` namespace.** There is no promise for the contents of a `namespace detail`, in a header of any tier. Five public headers have one: `silent_frame.hpp`, `meta/drc.hpp`, `core/tables.hpp`, `core/window.hpp` and `core/crc16.hpp`. A `detail/` directory has the same meaning, and is not installed.

## SemVer and deprecation policy

From `v1.0.0`, the project uses standard SemVer:

- A patch release corrects the operation, and does not change the Public interface.
- A minor release adds to it.
- Only a major release can make an incompatible change to it. The ABI is compatible only in one major version ([SOVERSION](#soversion)).

Before `v1.0.0`, each `0.x` version can make an incompatible change, and some did.

Each export header has a macro for a symbol that we will remove, for example `ICLFORGE_DEPRECATED` or `ICLFORGE_ADM_DEPRECATED`. `DEFINE_NO_DEPRECATED` turns it off, because there is no stable symbol yet. This is the policy:

- **Before `v1.0.0`,** `DEFINE_NO_DEPRECATED` stays. `CHANGELOG.md` describes an incompatible change as it does all others.
- **From `v1.0.0`,** `cmake/IclforgeLibrary.cmake` does not set `DEFINE_NO_DEPRECATED`, because the major version is more than 0. `iclforge::ac3_minimal` keeps it, because it has no `SOVERSION`.
- **To remove a symbol,** we first release its replacement, and mark the old symbol in the same minor release. The old symbol stays for one more minor release or longer. Only a major release removes it.

## SOVERSION

`cmake/IclforgeLibrary.cmake` sets the `SOVERSION` of each library from the version:

- While the major version is 0, it is the full `PROJECT_VERSION`, because two `0.x` releases have no compatible ABI.
- From `v1.0.0`, it is only the major version. This is a promise: a program that you linked with 1.0.0 also operates with `libiclforge_ac3.so.1` from 1.3.0.

CI must enforce the ABI check (`abidiff` and `check_abi_symbols.py`) from the same moment. If not, an incompatible change can go into a release. The script in the next section does the two together.

## Inline namespace for ABI tagging

From `v1.0.0`, each symbol is in `inline namespace v1`. The linker sees `iclforge::v1::ac3::FrameEncoder`, and your code continues to use `iclforge::ac3::FrameEncoder`. Thus two major versions of a library can operate in one process.

We do not have the namespace before that release, because it changes the names of all the symbols. `tools/release/freeze_abi.py` adds it. The script does these steps:

1. It puts each `namespace iclforge` block in the inline namespace, also in the programs, the firmware and the generators. If it does not change one block, the compiler finds two possible names and stops.
2. It changes the symbol names in the build files and the scripts.
3. It changes the lists of symbols in `tools/ci/abi-allowlist/`.
4. It sets `ABI_ENFORCE` to `'true'` in `_abi.yml`, and thus the ABI gate becomes mandatory. The gate runs in the merge queue and each night. It fails if the exported symbols do not agree with the lists. It also fails for an incompatible change against the last release, but only from `v1.0.0`. A `0.x` release and a release candidate make no promise.

Without options, the script only shows the changes. Use `--apply` in the pull request for `v1.0.0`. In the same pull request, change the package name `libiclforge0` to `libiclforge1` in `cmake/Packaging.cmake` and `notices/forge/notices.cmake`. The script does not do this.

**The test of the script.** On 2026-12-24, we used it on a copy of the source, with the version `1.0.0`, shared libraries and Clang 22 on Linux x64. The codec libraries, the C API, `forge` and the examples built, and all 4,355 tests of that build passed. The `SONAME` of each library had `.so.1` at its end, and each exported `iclforge` symbol was in `v1`. We did not build these parts: Hearth, Crucible, the Qt programs, the ADM module, the Python package, the firmware, and the files for Windows, macOS and Android.

**The lists of symbols are not up to date.** Six of the ten lists do not agree with the source, and the script is not the cause. For example, `libiclforge_ac3.so.txt` has `build_codec_config_box`, which is not in the source now. Before the gate becomes mandatory, make the lists again with `tools/ci/check_abi_symbols.py --update` and the libraries from CI.

## C API compile-time version

- `iclforge_version()` in `iclforge_c/iclforge.h` gives the version of the library that is linked.
- `iclforge_c/version.h` gives the version that you compiled against: `ICLFORGE_C_VERSION_MAJOR`, `_MINOR`, `_PATCH`, and one number `ICLFORGE_C_VERSION` for `#if`.
- `ICLFORGE_HAS_AC4` and `ICLFORGE_HAS_TRUEHD` are in the same header, if the library has these codecs.

CMake makes `version.h` from `version.h.in`, and `iclforge.h` includes it.

## C config struct growth

Your program supplies the memory of an `iclforge_*_config_t` structure, and thus its size is constant in your compiled program.

At the end of these structures there are 8 words of 64 bits for later use (`ICLFORGE_CONFIG_RESERVED_WORDS`): `iclforge_encoder_config_t`, `iclforge_eac3_frame_config_t`, `iclforge_decoder_config_t`, `iclforge_atmos_config_t`, and the encoder and decoder configurations of AC-4 and TrueHD. The formats of AC-3 and E-AC-3 are complete, but the encoders and the decoders can get more settings.

- A `1.x` version can use a reserved word for a new field. The value 0 of the new field always has the same effect as before.
- The `_init()` functions set the words to 0. A library that does not know a new field refuses a configuration that uses it, with `ICLFORGE_ERROR_INVALID_ARGUMENT`.

`iclforge_ac4_experimental_t` is Experimental, but it is a part of `iclforge_ac4_encoder_config_t`. Thus its size is constant: a new flag takes one of its `reserved` fields. The same applies to `EncoderConfig::Experimental` in C++.

The other structures do not have these words. After `v1.0.0`, a new field in one of them needs one of these:

- a new major version
- a second structure and function, for example `iclforge_encoder_config_v2_t` with a `_v2` function.

We examined a `struct_size` field, as in Vulkan, and did not select it. It adds a branch to each function, and a major version solves the same problem.

## Experimental modules

An installed module that is on by default can be outside the promise of `v1.0.0`. A new module starts as Experimental, and a decision on this page is necessary to change that. These modules are Experimental now:

- **`iclforge::iab`** (`ICLFORGE_BUILD_IAB`), the reader and writer for SMPTE ST 2098-2. `forge atmos-iab` uses it through `iclforge::adm`, and the GUI does not. It writes the bitstream, the MXF track file and, new in this version, the IMF package ([Header map](header-map.md)). We continue to add to its model.
- **`iclforge::truehd`** (`ICLFORGE_BUILD_TRUEHD`), and the `iclforge_truehd_*` functions of the C API. For the full interoperability tests (`IM6`), we need MLP and FBA material that is not public.
- **`iclforge::ac4`**, with its inspector, decoder and encoder ([AC-4](ac4.md)). We made its interface for channels, and then added fields for the immersive layouts, core decoding and objects. The code that the decoder and the encoder share has private headers, and thus no tier.
- **`iclforge::render`**, which started in the ESP32 player, and is now also in the desktop player. Its speaker management is new.
- **`iclforge::containers::iamf`**, the reader and writer for IAMF.

`iclforge::adm` is off by default (`-DICLFORGE_BUILD_ADM=ON`), but is Public. The bridge from ADM to Atmos uses it, and its interface did not change after the ADM writer and the scene timeline. A module that is off by default can be stable.

## Release criteria

We release `v1.0.0` when these are true:

1. Each installed header has a tier in the table. CI checks this (`tools/checks/test_header_tiers.py`), and the review checks that the tier is correct.
2. The ABI gate is mandatory, and the inline namespace is in the source ([Inline namespace for ABI tagging](#inline-namespace-for-abi-tagging)).
3. The `### Known gaps` in `CHANGELOG.md` do not include an incomplete Public interface. A gap in the tests on real hardware is acceptable, for example for exclusive passthrough on one platform. The maintainer makes this decision for the release.
4. The C API and the Python bindings are complete, or this page or the known gaps show what is missing.

The first version of the npm package `iclforge-wasm-decoder` is `1.0.0`. We publish it when the release is complete ([Publishing to npm](../releasing.md#publishing-to-npm)).

## Cadence and governance

There are no fixed dates for releases, and a tag starts a release ([Releasing](../releasing.md)). With fixed dates, a release can come before the criteria are true.

`v1.0.0` is a decision of the maintainer with the list above. A large number of `0.x` releases does not cause it. Until then, each version is a prerelease.
