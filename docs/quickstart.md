# Quick start

Find your goal in this table:

| Goal | Instructions |
|---|---|
| Install the `forge` and `forge-gui` applications | [Install Forge](forge/index.md#installing) |
| Build the library, CLI, and tests from source | Read the next section |
| Install or build an ESP32 network player | To install a published image, see [Sink firmware](hearth/sink-firmware.md). To build an image, see [an ESP32-S3 sink](hearth/sink-esp32-s3.md) or [an ESP32-C6 sink](hearth/sink-esp32-c6.md) |
| Use another platform or interface | [Choose a platform](platforms/index.md) |

## Build from source

This procedure builds the library, CLI, and tests on Windows or Linux.
[Building from source](building.md) gives the procedure for macOS, all the presets and options, and
help with problems.

### Prerequisites

| | Version | Notes |
|---|---|---|
| A compiler | MSVC (VS 2026), clang-cl 22, GCC 16, or Clang 22 | The code is C++23. Each compiler has its own preset. |
| CMake | ≥ 3.28 | |
| Ninja | any recent | The presets always use the Ninja generator. |
| [vcpkg](https://github.com/microsoft/vcpkg) | any recent | Set `ICL_VCPKG_STORE`, and the first configure step makes a copy of vcpkg. As an alternative, set `VCPKG_ROOT` ([details](building.md#which-vcpkg-a-configure-uses)). vcpkg supplies fmt, Catch2 and the libraries of the default Hearth build. It supplies Boost and Tracy only for the optional `adm` and `profiling` features. |
| Qt | 6.5+ for the GUI, 6.8+ for Hearth's window and Crucible | The library and the CLI do not use Qt. Use a prebuilt Qt, not one from vcpkg ([details](building.md)). Without Qt 6.8+, the build does not include Hearth's window and Crucible. The Windows x64 presets build the GUI. If you do not have Qt, set `-DICLFORGE_BUILD_GUI=OFF`. |

### Configure, build, and test

=== "Windows"

    You can use any shell. A Developer PowerShell is not necessary, because the presets load the MSVC
    environment.

    ```bash
    cmake --preset config-windows-msvc-debug
    cmake --build --preset build-windows-msvc-debug
    ctest --preset test-windows-msvc-debug
    ```

    To build with clang-cl, replace `msvc` with `llvm`.

=== "Linux"

    ```bash
    export ICL_VCPKG_STORE=$HOME/.cache/icl/vcpkg   # once; or VCPKG_ROOT=/path/to/vcpkg
    cmake --preset config-linux-gcc-debug
    cmake --build --preset build-linux-gcc-debug
    ctest --preset test-linux-gcc-debug
    ```

    To build with Clang, replace `gcc` with `llvm`. The default Linux build does not include the GUI.
    To include it, set `-DICLFORGE_BUILD_GUI=ON`.

The vcpkg toolchain supplies fmt, Catch2 and Hearth's libraries. The preset selects the compiler.
`ctest` runs the tests and the compiled examples. The build puts the tools in `build/<preset>/bin/`.
[Building from source](building.md) tells you about release presets, workflow presets, and errors when
CMake looks for a compiler.

## Encode and decode from the command line

`forge` finds the format in the stream. Thus the same `decode` command decodes AC-3, E-AC-3, AC-4,
TrueHD and MLP. For these examples, `in.wav` is a 48 kHz stereo file:

```bash
forge encode in.wav out.ac3 448 couple
forge ac4-encode in.wav out.ac4 192
forge truehd-encode in.wav out.thd
forge probe out.ac4
forge decode out.ac4 out.wav
```

The TrueHD stream is lossless. `forge decode out.thd back.wav` writes a 24-bit WAV file that has the
same samples as the input.

`forge help` lists all the commands. `forge help <command>` gives the options of one command. The
[CLI reference](forge/cli/index.md) gives the syntax of the options.

## Call the library from C++

To encode a frame, you include two headers and write about 12 lines of code. This example is a part of
[`examples/encode_ac3.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_ac3.cpp).
It does not show the error handling.

```cpp
#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"

// Heap-allocated: FrameEncoder carries several KB of MDCT scratch/history state.
auto encoder = std::make_unique<iclforge::ac3::FrameEncoder>(iclforge::ac3::EncoderConfig{
    .bitrate_kbps = 448,
    .acmod = iclforge::ac3::Acmod::k3_2,  // L, C, R, SL, SR
    .lfe = true,
});

// Table 5.8 order, LFE last, exactly kSamplesPerFrame (1536) samples each.
std::vector<std::vector<float>> pcm(6, std::vector<float>(iclforge::ac3::kSamplesPerFrame));
// encode_frame takes a span of spans, so the views must outlive the call.
const std::vector<std::span<const float>> views{pcm.begin(), pcm.end()};

for (int frame = 0; frame < 31; ++frame) {
    fill_with_audio(pcm, frame, 48000.0);
    if (const auto encoded = encoder->encode_frame(views)) {
        write(stream, *encoded);  // one complete syncframe
    }
}
```

## Next steps

- [Library](library/index.md): the C++ API, the modules, and how to use the package.
- [CLI reference](forge/cli/index.md): how to encode, decode, inspect, and validate from a shell.
- [GUI guide](forge/gui/index.md): files and live audio, objects, metadata, and quality checks.
- [Crucible](crucible/index.md): how to capture desktop applications and put them in a scene.
- [Hearth](hearth/index.md): the desktop player, its ESP32 network sinks and the Android TV sink.
- [Karaoke](karaoke/index.md): how to play, time, sing and make karaoke streams.
