# Using the libraries

`iclforge::ac3` is the C++23 codec library that Forge, Crucible and Hearth use. It encodes and decodes AC-3 and E-AC-3. This includes E-AC-3 streams with Dolby Atmos objects in Joint Object Coding (JOC). It also measures loudness, levels and quality.

It links four libraries that contain no codec: `iclforge::base`, `iclforge::dsp`, `iclforge::objects` and `iclforge::render`. AC-4 has its own library ([AC-4](ac4.md)), and so do TrueHD and MLP ([TrueHD and MLP](truehd.md)). These two link `iclforge::base` only, and share no codec code with `iclforge::ac3`.

Other targets read and write containers, IAB, ADM/BW64 and IAMF, sign objects, and give access to the audio devices. Each target has its own rules for the build and the link.

- [Capabilities](capabilities.md) gives the formats and their limits.
- [Development status](development-status.md) shows what is done, partial or not started.
- [Validation](../verification.md) tells you how we examine the output.

This page is for a program that links the C++ library. For other languages, refer to the [C API](c-api.md), [Python](python-api.md), [Rust](rust-api.md) and [WebAssembly](../platforms/wasm.md). [Releasing](../releasing.md#what-gets-published) has the packages.

## Targets and headers

Each library has its headers in `libs/<name>/include/iclforge/<name>/`, and an `#include` uses `iclforge/<name>/...`. The [header map](header-map.md) shows which header has which function. The headers of the three codecs are in the subdirectories `core/`, `io/`, `decoder/` and `encoder/`. AC-3 has some more.

| CMake target | Function |
|---|---|
| `iclforge::ac3` | Encodes and decodes AC-3 and E-AC-3, and signs the EMDF objects ([Object signing](signing.md)) |
| `iclforge::base` | Bit reader and writer, WAV files, the names of the speakers, the CPU probe, the signing key, and SHA-256 and HMAC-SHA-256 |
| `iclforge::dsp` | The FFT, the QMF bank and the sample-rate converter |
| `iclforge::objects` | The model of the audio objects, and the Object Audio Metadata payload |
| `iclforge::render` | Layouts, routing and the renderer |
| `iclforge::containers` | The containers, in the five parts below. This library does not know the codecs. |
| `iclforge::iab` | Reads and writes SMPTE ST 2098-2 IAB ([IAB](iab.md)) |
| `iclforge::adm` | Reads and writes ADM/BW64, and maps ADM objects to and from Atmos. It is off by default (`ICLFORGE_BUILD_ADM=ON`). |
| `iclforge::ac4` | Decodes and encodes AC-4, reads its sync frames, table of contents and presentations, and signs its content ([AC-4](ac4.md), [Signing](signing.md#ac-4-content-signing)) |
| `iclforge::truehd` | Reads and decodes TrueHD and MLP, and encodes TrueHD ([TrueHD and MLP](truehd.md)) |

These are the parts of `iclforge::containers`:

| Part | Function |
|---|---|
| `iclforge::containers::iec61937` | IEC 61937 bursts for AC-3, E-AC-3 and AC-4, and the MAT bursts of TrueHD. Each build has this part. |
| `iclforge::containers::matroska`, `::mp4`, `::mpegts` | Writers and readers for these containers, also for TrueHD |
| `iclforge::containers::iamf` | Reads and writes IAMF as OBUs, ISO-BMFF and fragments ([IAMF](iamf.md)) |

**ADM.** With vcpkg, a build of this repository needs the `adm` feature for `iclforge::adm` (`-DVCPKG_MANIFEST_FEATURES=adm`). The `iclforge` port in vcpkg does not contain it. Refer to [ADM](adm.md) and [ADM bridge](adm-bridge.md).

**AC-4.** The package has it as `iclforge::ac4_static` and `iclforge::ac4_shared`. The tables and transforms that its decoder and encoder share are in the library, and have no public headers ([AC-4](ac4.md#linking)).

**Not in the package:** `iclforge::base_headers` (headers only), `iclforge::audio` and `iclforge::sendspin`. [Audio devices](#audio-devices) has more about this.

## Link from the source tree

Use this if the repository is a git submodule, or if your build has it with `add_subdirectory`:

```cmake
target_link_libraries(your_target PRIVATE iclforge::ac3)
```

`BUILD_SHARED_LIBS` in your project selects the static or the shared library.

## Link from an installed package

Use an `iclforge-dev-*` package ([Releasing](../releasing.md#what-gets-published)), or the result of `cmake --install`:

```cmake
find_package(iclforge REQUIRED)
target_link_libraries(your_target PRIVATE iclforge::ac3_static)   # or iclforge::ac3_shared
```

An installed package cannot know your `BUILD_SHARED_LIBS`. Thus it exports the two variants, and you select one.

**Dependencies.** The package has no `find_dependency()` calls, and you do not have to find a system library or a different library. These three libraries are in the object files:

| Library | Used by | Version conflicts |
|---|---|---|
| {fmt} (`cmake/Fmt.cmake`) | `iclforge::ac3`, `iclforge::containers` | It is a private copy, in the inline namespace `fmt::ac3_private`. |
| nlohmann/json (`cmake/NlohmannJson.cmake`) | `iclforge::objects`, for object scene files | It is in one source file, and has its own ABI tag (`json_abi_v3_12_0_dp`). |
| fast_float (`cmake/FastFloat.cmake`) | `iclforge::base`, in `parse_double` | It is in one source file, as inline templates. |

Your program can use its own copy of these libraries, in any version. We do not link {fmt} as a library, because a static archive cannot contain a linked library. Each program that used the archive would then need the same major version of {fmt}.

**The C++ runtime.** A static library needs the C++ runtime from your link:

- In a CMake project, enable the CXX language: `project(your_project LANGUAGES C CXX)`. This is also necessary for a C program that uses `iclforge::c_static`. If only C is enabled, the link stops at symbols such as `operator new`.
- In other builds, use the `.pc` files ([pkg-config](#pkg-config)), or add `-lstdc++ -lm` (libstdc++) or `-lc++ -lm` (libc++).

**The exception is `iclforge::adm`.** The package has only its shared variant (`iclforge::adm_shared`, and the alias `iclforge::adm`), whatever the value of `ICLFORGE_INSTALL_BOTH_LINKAGES`. The library contains libbw64 and libadm (Apache-2.0), which the package does not install. A shared library can contain them, but a static archive would leave unresolved symbols. To build `iclforge::adm`, you need Boost. To use the installed library, you do not.

## vcpkg

The port is in [`packaging/vcpkg-port/iclforge/`](https://github.com/iainchesworthlabs/iclforge/tree/main/packaging/vcpkg-port/iclforge). It is not in the `microsoft/vcpkg` registry yet ([Releasing](../releasing.md#vcpkg-port)). Until then, use the registry [`iainchesworthlabs/vcpkg-registry`](https://github.com/iainchesworthlabs/vcpkg-registry), whose README has the configuration. You can also point vcpkg to a clone of this repository, with `--overlay-ports` or `VCPKG_OVERLAY_PORTS`:

```bash
vcpkg install iclforge --overlay-ports=/path/to/iclforge/packaging/vcpkg-port
```

```cmake
find_package(iclforge CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE iclforge::ac3)
```

By default, the port installs `iclforge::ac3`, the four libraries that it links, and `iclforge::containers` with its IEC 61937 part. The other libraries are features. None is on by default, because the registry does not permit default features that add public targets.

| Feature | Targets |
|---|---|
| `matroska` | `iclforge::containers::matroska` |
| `mp4` | `iclforge::containers::mp4` |
| `mpegts` | `iclforge::containers::mpegts` |
| `capi` | `iclforge::c`, the C API ([C API](c-api.md)) |
| `ac4` | `iclforge::ac4` ([AC-4](ac4.md)) |
| `truehd` | `iclforge::truehd` ([TrueHD and MLP](truehd.md)) |
| `iab` | `iclforge::iab` ([IAB](iab.md)) |
| `iamf` | `iclforge::containers::iamf` ([IAMF](iamf.md)) |

For example, `vcpkg install iclforge[matroska,mp4,mpegts]` adds the three container writers, and `iclforge[ac4]` adds AC-4 only. There is no feature for `iclforge::adm`.

## Conan

The recipe is in [`packaging/conan/`](https://github.com/iainchesworthlabs/iclforge/tree/main/packaging/conan). It is not in ConanCenter yet ([Releasing](../releasing.md#conan-recipe)). Until then, build it from a clone of this repository:

1. Run `conan create packaging/conan --version <tag>`. This puts the package in your local Conan cache.
2. In your `conanfile.txt` or `conanfile.py`, add `requires = "iclforge/<tag>"`.

The recipe has one option for each feature of the vcpkg port:

- `capi`, `ac4`, `truehd`, `iab` and `iamf` are off by default. To add one, use for example `-o "iclforge/*:ac4=True"`.
- `matroska`, `mp4` and `mpegts` are on by default, which is different from the port. To remove one, use for example `-o "iclforge/*:matroska=False"`.

`tools/checks/check_packaging_versions.sh` makes sure that the two recipes have the same components and `ICLFORGE_BUILD_<NAME>` options. The recipe installs the CMake package configuration of `iclforge`. Thus your CMakeLists.txt is the same as with vcpkg or an installed package.

## pkg-config

For a build without CMake, each installed library has a file `${libdir}/pkgconfig/iclforge-<name>.pc`. The names are `iclforge-base`, `-dsp`, `-objects`, `-render`, `-containers`, `-ac3`, `-ac4`, `-truehd`, `-iab`, `-adm` and `-c`:

```bash
pkg-config --cflags --libs iclforge-ac3
```

- The file names the shared library if that is installed, and the `_static` library if it is not.
- `Requires:` names the libraries that a library links. For `iclforge-ac3`, these are `iclforge-base`, `-dsp`, `-objects` and `-render`. For `iclforge-adm`, they are `iclforge-objects` and `iclforge-iab`.
- The `prefix=` line is relative to the position of the `.pc` file (`${pcfiledir}`). Thus it is also correct in an unpacked `iclforge-dev-*` archive.

**Static libraries only.** A vcpkg or Conan package has this structure. Use `--static`, which adds the contents of `Requires.private` and `Libs.private` to the link line:

```bash
cc consumer.c $(pkg-config --static --cflags --libs iclforge-c)
```

- `iclforge-c.pc` names `iclforge-ac3` in `Requires.private`, and also `iclforge-ac4` and `iclforge-truehd` if the build has them.
- A `.pc` file that names no other package lists the C++ runtime and libm in `Libs.private`. The names are those of the compiler that built the archives. On Linux, these are `-lstdc++ -lm` with libstdc++, and `-lc++ -lm` with libc++.

**Shared libraries.** The `.pc` file has neither field, because the library records what it needs. `libiclforge_c.so` contains its own copy of the codec, and does not load `libiclforge_ac3.so`.

**The two linkages together.** In this case, which includes the `iclforge-dev-*` packages, the `.pc` files name the shared libraries, and `--static` does not change that. To use the archives, name them yourself, with each library before the ones that it uses:

1. `-liclforge_c_static`
2. `iclforge_ac3_static`, `iclforge_render_static`, `iclforge_objects_static`, `iclforge_dsp_static`, `iclforge_containers_static`
3. `iclforge_ac4_static` and `iclforge_truehd_static`, if the build has them
4. `iclforge_base_static`
5. `-lstdc++ -lm`.

## Audio devices

`iclforge::audio` (`libs/audio/`) captures audio, plays it, and sends IEC 61937 to a receiver. The applications in this repository link it. It is not in the package, and `find_package(iclforge)` does not find it. If your program needs live audio, supply your own audio input and output, and give the PCM to the codec.

## In this section

Most code blocks in this section are from a program in [`examples/`](https://github.com/iainchesworthlabs/iclforge/tree/main/examples) ([Example programs](examples.md)). The build compiles these programs and `ctest` runs them. It does not examine the code blocks, and they can thus be older than the program. If the two are different, use the program at the "Full program" link.

**Status and examples**

- [Capabilities](capabilities.md): the functions, with the sections of the specifications and the limits.
- [Development status](development-status.md): the status of each codec and bitstream function.
- [Application coverage](application-coverage.md): which application has which function.
- [Example programs](examples.md): each program in `examples/`, and the page that describes it.

**AC-3 and E-AC-3**

- [Encoding AC-3](encoding-ac3.md): `iclforge::ac3::FrameEncoder` and `EncoderConfig`.
- [Encoding E-AC-3](encoding-eac3.md): `iclforge::ac3::eac3::FrameEncoder`, and `AccessUnitEncoder` for wide layouts.
- [Decoding](decoding.md): how to scan a stream with `iclforge::ac3::io::scan` and decode it.
- [Spatial & Atmos objects](spatial-and-atmos.md): objects in ordinary AC-3, and `iclforge::ac3::oba::AtmosEncoder`.
- [A worked scene — station broadcast](station-broadcast.md): a full Atmos scene of 115 seconds.
- [Channel plans & routing](channel-plans-and-routing.md): special sets of channels, and more than one source.
- [Metadata](metadata.md): loudness, DRC and downmix metadata.
- [Measuring quality](quality.md): `iclforge::ac3::quality`, the measurements that the encoder uses in its search.
- [Object signing](signing.md): `iclforge::ac3::signing`, the EMDF protection tag.

**Other codecs**

- [AC-4](ac4.md): the decoder and the encoder of `iclforge::ac4`, and the presentations.
- [TrueHD and MLP](truehd.md): the reader, the lossless decoder and the encoder of `iclforge::truehd`.

**Files and containers**

- [Muxing & sinks](muxing-and-sinks.md): Matroska, MP4, CMAF with HLS and DASH, metering, the audio outputs and capture.
- [File I/O](file-io.md): how to read and write WAV files.
- [IAB (SMPTE ST 2098-2) reading](iab.md): `iclforge::iab`, for `.iab` files and MXF Track Files (on by default).
- [ADM / BW64 reading](adm.md): the BW64/RF64 and Audio Definition Model parser of `iclforge::adm` (off by default).
- [ADM → Atmos bridging](adm-bridge.md): how `iclforge::adm` maps ADM to `iclforge::ac3::oba::AtmosEncoder`.
- [IAMF](iamf.md): `iclforge::containers::iamf`, a reader and a writer for channels, scalable layers and objects (on by default).

**Interfaces**

- [Header map](header-map.md): the headers that a program usually includes.
- [API stability](api-stability.md): the plan for v1.0, with the header tiers and the rules for versions.
- [C API](c-api.md): `iclforge::c`, for other languages and embedded use.
- [Rust bindings](rust-api.md): the crates `iclforge-sys` and `iclforge`, on the C API.
- [Python bindings](python-api.md): the `iclforge` package, with pybind11 directly on the C++ classes.
- [WebAssembly](../platforms/wasm.md): the decoder as WASM, with an AudioWorklet and an hls.js bridge. The package is not in the npm registry.

## Conventions

These rules apply to the full API.

**Errors are `std::expected`.** A problem in a stream or a configuration does not throw an exception.

| Type | Used for |
|---|---|
| `FrameError` | Encode |
| `DecodeError` | Decode |
| `ScanError` | Scan of a stream |
| `WavError` | WAV files |
| `MuxError` | Containers |

Each has a function `describe()` that returns a `std::string_view`. The AC-4 library has its own `iclforge::ac4::Error`, `DecodeError` and `EncodeError`, which are different types ([AC-4](ac4.md#errors)).

**Namespaces follow the libraries.** A library declares its names in the namespace with its name, for example `iclforge::ac4`. The container parts have one each, for example `iclforge::containers::mp4`. The containers and the readers do not know the codecs, and take frames as bytes.

- `iclforge::ac3` has these namespaces for its parts: `eac3`, `oba`, `io`, `meta`, `plan`, `verify`, `quality`, `signing` and `analysis`.
- `iclforge::ac3` also has an `oba`, an `emdf` and a `render` of its own. In that namespace, `oba::` without a prefix is the one of the codec. Thus write `iclforge::objects::oba::Position` for the type of the objects library.
- `iclforge::oba` and `iclforge::emdf` are old names for `iclforge::objects::oba` and `iclforge::objects::emdf`. We will remove them in a subsequent release.
- `BitReader`, `BitWriter` and `dft512` are in `iclforge` itself. `tools/checks/check_namespaces.py` examines the headers and lists these exceptions.

**E-AC-3 is in AC-3.** AC-3 is in `iclforge::ac3`, and the additions of E-AC-3 are in `iclforge::ac3::eac3`. Thus the two have a class with the name `FrameEncoder`. The Python package has the same structure.

**Audio is `float`, usually from -1 to 1.** The transform uses `double` in an ordinary build. `ICLFORGE_DECODE_SCALAR` and `ICLFORGE_ENCODE_SCALAR` select `float`, or fixed point for the decoder ([Building](../building.md)). The AC-4 decoder uses `double` or `float` (for `fixed`, it uses `double`), and the AC-4 encoder always uses `double`.

**Channels are `std::span<const std::span<const float>>`.** The memory of the inner spans must stay valid during the call. Make the outer vector one time, and fill the buffers again for each frame.

**The channel sequence is that of A/52 Table 5.8, and not that of WAV.** It is `L, C, R, SL, SR`, with the LFE last. In a WAV file, it is `FL, FR, FC, LFE, BL, BR`.

- To convert, use `iclforge::ac3::io::ac3_layout_for` and `iclforge::ac3::io::wav_channel_order`.
- A WAV file can also name its speakers (`WavData::channel_mask`). `iclforge::ac3::plan::wav_mask_locations` and `plan::route` use that ([File I/O](file-io.md)).
- AC-4 is different: `iclforge::ac4::Decoder` writes `L, R, C, LFE, Ls, Rs`, and then the other pairs. `DecodedFrame::speakers` names each channel. The AC-4 encoder uses the same sequence.

**An encoder or decoder has the state of one stream.** The encoders keep the MDCT overlap, the count for 44.1 kHz, and the DRC and heavy compression controllers. The decoders keep the overlap and the dither state.

- Use one object for each stream, and give it the frames in sequence.
- Do not call the same object from two threads at the same time. Different objects share nothing.

**`encode_frame` takes one full frame of PCM for each channel.** For AC-3, this is `iclforge::ac3::kSamplesPerFrame` (1536). For E-AC-3, it is `FrameEncoder::samples_per_frame()`. That is 1536, or 256, 512 or 768 if `FrameConfig::numblkscod` makes the syncframe shorter ([Encoding E-AC-3](encoding-eac3.md)). A smaller number of samples is a programming error, and the encoder does not report it.

**Classes hide their state.** A class with state has one private member, `std::unique_ptr<Impl> impl_`. This applies to the encoders, the decoders, the meters, the controllers and the `Wav*` classes. Thus a change in the state does not change the ABI of the shared library.

**Configurations are ordinary structures.** `EncoderConfig`, `DecoderConfig`, `AtmosConfig`, `FrameConfig`, `AccessUnitConfig` and those of AC-4 are not hidden, and you can use designated initializers.

- Their layout is part of the ABI. From release 1.0, a new field needs a new major version, a reserved field at the end, or a new structure.
- The `trace` and `syntax` pointers in some of them are for internal tests. They are not part of the stable interface, and we can change them at any time.
