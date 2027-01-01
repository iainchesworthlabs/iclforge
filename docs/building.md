# Building ICL Forge

This page describes how to build, test and package the project. [Verified configuration](#verified-configuration) lists the systems on which we ran these commands.

## Requirements

| Tool | Version | Notes |
|---|---|---|
| Compiler | MSVC (Visual Studio 2026, toolset 14.5x), clang-cl 23, GCC 16, Clang 23, or the LLVM of Homebrew on macOS | The code is C++23. CI uses GCC 16, LLVM 23 and MSVC 14.5. The Linux toolchain files also accept GCC 15. |
| CMake | ≥ 3.28 | `cmake_minimum_required(VERSION 3.28...4.3)` |
| Ninja | A recent version | All the presets use it. |
| vcpkg | A checkout that contains the commit in `builtin-baseline` of `vcpkg.json` | It supplies fmt, Catch2, fast-float and nlohmann-json. The feature `hearth` adds cpp-httplib, mbedTLS, libFLAC, Opus and mdns, and is on in each desktop preset. The features `adm` (Boost) and `profiling` (Tracy) are optional. See [Which vcpkg a configure uses](#which-vcpkg-a-configure-uses). |
| Qt | 6.5 or later for `forge-gui`, 6.8 or later for `hearth` and Crucible | Only for the graphical programs. CI uses 6.12.0. **Do not get Qt from vcpkg.** See [Qt](#qt). |
| ALSA (`libasound2-dev`) | A recent version | Optional, for audio on Linux. See [Linux audio](#linux-audio). |
| PipeWire (`libpipewire-0.3-dev`) | A recent version | Optional, for audio on Linux. Crucible needs it. |
| libxcb (`libxcb1-dev`) | A recent version | Optional. Crucible uses it to detect full-screen windows on X11. |
| Python 3 and numpy | 3.10 or later | Only for the scripts in `tools/` |
| FFmpeg | 8.x | Only for the validation scripts |

For the other targets, see [WebAssembly](platforms/wasm.md) (Emscripten), [Bare metal](platforms/bare-metal/index.md) (ESP-IDF v6.1.1, or `arm-none-eabi` GCC with QEMU) and [Android](platforms/android.md) (the NDK).

## The short version

First set `ICL_VCPKG_STORE` ([Which vcpkg a configure uses](#which-vcpkg-a-configure-uses)). Then run these commands in any shell. You do not need a Developer PowerShell.

```bash
cmake --preset config-windows-msvc-debug
```

```bash
cmake --build --preset build-windows-msvc-debug
```

```bash
ctest --preset test-windows-msvc-debug
```

For a Release build, remove `-debug` from the three names. For clang-cl, replace `msvc` with `llvm`. `cmake --workflow --preset ci-windows-msvc` does the three steps in one command, for Release only.

For GCC and Clang, see [Building on Linux](#building-on-linux).

## The compiler is pinned, not PATH-found

Each Windows preset uses `cmake/toolchains/windows.msvc.toolchain.cmake`, or `windows.llvm.toolchain.cmake` for clang-cl. The file finds the compiler and the linker in the MSVC directory, and does not use `PATH`. Thus a different LLVM, or the `link.exe` of Git, cannot cause an error.

- In a Developer PowerShell, the file uses `VCToolsInstallDir` and `INCLUDE`.
- In a different shell, `cmake/toolchains/windows.msvc.environment.cmake` finds the newest Visual Studio with `vswhere`. It then runs `vcvarsall.bat` and uses the result.

The paths go into the compile and link commands, so you can run `cmake --build` in any shell later.

If there is no Visual Studio with the C++ tools, the configure step stops with a clear error. Install the Visual Studio Build Tools with the workload "Desktop development with C++".

## Which vcpkg a configure uses

`cmake/VcpkgRoot.cmake` selects the vcpkg checkout before `project()`. The first item that exists wins:

1. `CMAKE_TOOLCHAIN_FILE`, if you set it. A toolchain that is not from vcpkg stays as it is.
2. `ICLFORGE_VCPKG_ROOT`, a checkout that you manage. A different commit gives only a warning.
3. A shared **store**: `ICLFORGE_VCPKG_STORE`, and then `ICL_VCPKG_STORE`. We recommend this one.
4. `VCPKG_ROOT` in the environment. CI uses this.

If there is none, a preset for the desktop stops and lists these options. A configure without a preset, such as `cmake -S . -B build`, continues without vcpkg.

### The shared store

If all your worktrees use one vcpkg checkout, a change of its commit breaks the other builds. The error is `no version database entry` or `failed to git show versions/baseline.json`. A store has one directory for each commit and never changes an existing one. Set it one time on each computer:

```sh
# Windows (new terminals and Visual Studio pick it up after a restart)
setx ICL_VCPKG_STORE C:\Repos\common\vcpkg
# Linux/macOS: put this in your shell profile
export ICL_VCPKG_STORE=$HOME/.cache/icl/vcpkg
```

`ICL_VCPKG_STORE` applies to all the repositories of Iain Chesworth Labs. `ICLFORGE_VCPKG_STORE` applies only to this one.

The first configure clones `https://github.com/iainchesworthlabs/vcpkg.git` into `<store>/mirror`. It then makes the directory `<store>/<first 12 characters of the commit>` with `git worktree add`. All the builds with the same commit use this directory. A new commit gets a new directory. To delete an old one, use `git -C <store>/mirror worktree remove <dir>`.

If you have a full clone, set `ICL_VCPKG_MIRROR` or `ICLFORGE_VCPKG_MIRROR` to it, and the store does not clone again. `ICLFORGE_VCPKG_URL` sets a different source.

A build directory keeps its first vcpkg. After a change of the commit or of the settings above, run `cmake --fresh --preset <name>`. To share the downloads and the built packages, use `VCPKG_DOWNLOADS`, `VCPKG_BINARY_SOURCES` and `VCPKG_INSTALLED_DIR` of vcpkg.

## Presets

`CMakePresets.json` has only settings that do not depend on your computer. Each preset is a combination of hidden parts:

| Part | Content |
|---|---|
| `core` | Ninja, `ICLFORGE_BUILD_CLI` and `ICLFORGE_BUILD_TESTS` on, the vcpkg feature `hearth`, and the triplets and ports in `cmake/vcpkg/` |
| `debug`, `release` | `CMAKE_BUILD_TYPE` |
| One part for each platform and compiler | The vcpkg triplet and the toolchain file. It shows only on the correct operating system. `ICLFORGE_BUILD_GUI` is on for `windows-msvc` and `windows-llvm`, and off for the others. |
| `wasm-emscripten` | The browser demos. It does not use `core` or vcpkg ([WebAssembly](platforms/wasm.md)). |
| `sanitize-asan-ubsan`, `sanitize-tsan`, `coverage`, `shared-libs`, `minimal-decoder`, `minimal-encoder` | The special builds below |

Each platform has a configure, a build and a test preset, for Release and Debug:

| Platform | Compiler | Configure preset | Build preset | Test preset |
|---|---|---|---|---|
| Windows | MSVC | `config-windows-msvc[-debug]` | `build-windows-msvc[-debug]` | `test-windows-msvc[-debug]` |
| Windows (arm64) | MSVC | `config-windows-msvc-arm64[-debug]` | `build-windows-msvc-arm64[-debug]` | `test-windows-msvc-arm64[-debug]` |
| Windows | clang-cl | `config-windows-llvm[-debug]` | `build-windows-llvm[-debug]` | `test-windows-llvm[-debug]` |
| Linux | GCC 16 | `config-linux-gcc[-debug]` | `build-linux-gcc[-debug]` | `test-linux-gcc[-debug]` |
| Linux | Clang 23 | `config-linux-llvm[-debug]` | `build-linux-llvm[-debug]` | `test-linux-llvm[-debug]` |
| Linux (arm64) | GCC 16 | `config-linux-gcc-arm64[-debug]` | `build-linux-gcc-arm64[-debug]` | `test-linux-gcc-arm64[-debug]` |
| Linux (arm64) | Clang 23 | `config-linux-llvm-arm64[-debug]` | `build-linux-llvm-arm64[-debug]` | `test-linux-llvm-arm64[-debug]` |
| macOS | Homebrew LLVM | `config-macos-llvm[-debug]` | `build-macos-llvm[-debug]` | `test-macos-llvm[-debug]` |
| macOS (x64) | Homebrew LLVM | `config-macos-llvm-x64[-debug]` | `build-macos-llvm-x64[-debug]` | `test-macos-llvm-x64[-debug]` |

The arm64 presets use the same toolchain files with a different triplet. [Raspberry Pi](platforms/raspberry-pi.md) is the hardware for the Linux arm64 tests. To see the presets for your computer, use `cmake --list-presets`, `cmake --build --list-presets` or `ctest --list-presets`.

There are 11 workflow presets `ci-<platform>`: one for each row above, and two for the sanitizers. Each does the configure, build and test steps. CI does not use them, because its jobs add their own options.

**Sanitizers.** ASan and UBSan cannot be in the same build as TSan. The presets are only for Debug, with Clang (`ICLFORGE_SANITIZERS`, see `cmake/Sanitizers.cmake`). MSVC refuses this option.

| Name in the presets | What it finds | Tests |
|---|---|---|
| `linux-llvm-asan-ubsan` | Memory and arithmetic errors in one thread | All, without the label `Performance` |
| `linux-llvm-tsan` | Data races between threads | Only the label `concurrency`: the audio library, the live commands of the CLI, and the threads of Crucible and Hearth |

```bash
cmake --preset config-linux-llvm-tsan
cmake --build --preset build-linux-llvm-tsan -- -k 0
ctest --preset test-linux-llvm-tsan
```

- The ASan build uses `-O1`, because `-O0` takes about four times as long (118 minutes and 27 minutes for all the tests).
- In these builds, `iclforge::test::kSanitized` (`tests/support/sanitized.hpp`) is true. The slow AC-4 tests then use fewer frames, but all the code paths. If you write a slow test, do the same.
- A test that reads the recording of a software audio device must read it in blocks. The recording of one second can have 100 to 200 MB of silence.
- `tsan.supp` has the suppressions. Keep it almost empty.
- `iclforge-membench` is not in the TSan build, because the two replace `operator new`.

**The minimum-footprint profiles.** These presets build only the decoder or the encoder library with its probe. They have no test preset. See [Minimum-footprint decoder profile](#minimum-footprint-decoder-profile).

| Preset | Content |
|---|---|
| `config-linux-gcc-minimal`, `config-linux-llvm-minimal`, `config-arm-none-eabi-minimal` | The decoder |
| `config-linux-gcc-minimal-encoder`, `config-arm-none-eabi-minimal-encoder` | The encoder |
| `config-linux-gcc-minimal-ac4`, `config-arm-none-eabi-minimal-ac4` | The decoder with AC-4 |
| The `arm-none-eabi` names with `-icount` | The same, with a clock that counts instructions in QEMU |

**Coverage.** `linux-gcc-coverage` is a Debug build with `ICLFORGE_ENABLE_COVERAGE=ON` (`cmake/Coverage.cmake`), the ADM module and Hearth. `tools/checks/coverage_report.sh` then compares the line and branch coverage of each component with its limit. It also prints the coverage of each command of `apps/forge/cli/src`.

```bash
cmake --preset config-linux-gcc-coverage
cmake --build --preset build-linux-gcc-coverage -- -k 0
ctest --preset test-linux-gcc-coverage -LE Performance
./tools/checks/coverage_report.sh -g gcov-16
```

A program in the report must link `iclforge::coverage` itself. If it does not, its files have no data.

The three Qt windows have a separate report, because they need a Qt kit. It counts only the C++ code, and not the QML:

```bash
cmake --preset config-linux-gcc-coverage-qt        # with a Qt kit found as in the Qt section below
cmake --build --preset build-linux-gcc-coverage-qt -- -k 0
ctest --preset test-linux-gcc-coverage-qt
./tools/checks/coverage_report.sh -q -g gcov-16
```

CI runs the two reports each night (`coverage` and `coverage-qt` in `_ci-core.yml`). There are also these reports:

- `windows-llvm-coverage` measures Crucible on Windows. `tools/checks/coverage_crucible.ps1` reads the result.
- The `python-coverage` job of `wheels.yml` measures the Python binding.

On a Linux computer without Qt and vcpkg, `tools/dev/qt-sandbox-setup.sh PREFIX` installs the Qt kit and the dependencies of Hearth, and prints the configure command.

**Shared libraries.** `linux-llvm-shared` is a Debug build with `BUILD_SHARED_LIBS=ON`. All the programs, tests and examples then use the `.so` files. `tools/checks/check_shared_forge_binding.sh` makes sure that the test program uses `libiclforge_ac3.so` and has no copy of the codec. Some tests use internal functions, and are only in the static build.

**Your own settings.** Put them in `CMakeUserPresets.json`, which git ignores:

```json
{
  "version": 6,
  "configurePresets": [
    {
      "name": "local",
      "hidden": true,
      "environment": {
        "VCPKG_DOWNLOADS": "D:/vcpkg-downloads",
        "VCPKG_BINARY_SOURCES": "clear;files,D:/vcpkg-cache,readwrite"
      },
      "cacheVariables": {
        "VCPKG_INSTALL_OPTIONS": "--x-buildtrees-root=D:/vcpkg-buildtrees;--x-packages-root=D:/vcpkg-packages"
      }
    },
    { "name": "dev", "inherits": [ "local", "debug", "windows-msvc", "core" ] }
  ],
  "buildPresets": [ { "name": "dev", "configurePreset": "dev" } ],
  "testPresets": [
    { "name": "dev", "configurePreset": "dev", "output": { "outputOnFailure": true } }
  ]
}
```

`dev` must inherit all four parts. Without `core` or the platform part, CMake uses a different generator and writes into the source directory. This example also keeps the large directories of vcpkg off the system disk.

## Running the tests

Each project has one Catch2 program, `iclforge-<project>-tests`, with its source in the `tests/` directory of the project. The target `iclforge-tests` builds all of them. Each test case is one ctest entry. Its Catch2 tags and the name of its project are ctest labels.

```bash
ctest --preset test-linux-gcc-debug -L ac4 -L decoder  # the cases tagged [ac4] and [decoder], through ctest
ctest --preset test-linux-gcc-debug -N -L ac4           # list what a label selects, run nothing
build/config-linux-gcc-debug/bin/iclforge-ac4-tests "[ac4][decoder]"    # the same cases, through the Catch2 binary
build/config-linux-gcc-debug/bin/iclforge-ac4-tests --list-tags   # every tag in that binary and how many cases carry it
```

The tags give the component, such as `ac4`, `cli` or `hearth`, and the subject, such as `decoder`, `oba` (objects), `simd` or `concurrency`. `--list-tags` shows the tags of a program.

These tests are not in the programs above:

| Tests | Label | When they exist |
|---|---|---|
| `iclforge-perf`, the speed limits | `Performance`. Use `ctest -LE Performance` to skip them. | Always |
| `iclforge-settings-tests` | `app-preferences` | With Qt |
| `hearth_controller_tests` | | With Qt |
| The Qt Quick tests, one entry for each `tst_*.qml` | `gui`, `hearth-ui` or `crucible-ui` | With the related program |

`ctest -R <name>` selects tests by name. `ctest --rerun-failed --output-on-failure` runs the failed tests again. Do not use it after a run with `-E`, because the numbers of the tests are different. In that case, use `-R '^<name>$'`.

## Options

**The programs and their tests:**

| Option | Default | Effect |
|---|---|---|
| `ICLFORGE_BUILD_CLI` | `ON` | It builds `forge`. |
| `ICLFORGE_BUILD_GUI` | `ON` in the presets `windows-msvc` and `windows-llvm`, and `OFF` in the others | It builds `forge-gui`, which needs Qt 6.5 or later. |
| `ICLFORGE_BUILD_CRUCIBLE` | `OFF` | It builds Crucible. On Linux it needs PipeWire ([Crucible installation](crucible/install.md#linux)). |
| `ICLFORGE_BUILD_HEARTH` | `ON` | It builds `iclforge::sendspin`, the engine of Hearth, `hearth`, `hearth-testsink`, `hearth-testserver` and `hearth-render`. Without Qt 6.8, it builds all of them except `hearth`. See [Hearth](hearth/index.md). |
| `ICLFORGE_BUILD_HEARTH_APPS` | `ON` | `OFF` builds only `iclforge::sendspin` and `iclforge::sink`. Hearth for Android uses this. |
| `ICLFORGE_BUILD_TESTS` | `ON` | It builds the tests, which need Catch2. |
| `ICLFORGE_BUILD_EXAMPLES` | `ON` | It builds `examples/` and runs them as tests. |
| `ICLFORGE_BUILD_FUZZERS` | `OFF` | It builds the fuzzers, with Clang only. Use `tools/fuzz/run.sh`, which sets it ([fuzzing](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/fuzz/README.md)). |
| `ICLFORGE_BUILD_FIRMWARE_HOST_TESTS` | `OFF` | It builds the tests of the TrueHD player of the ESP-IDF component for a computer. |

**The libraries:**

| Option | Default | Effect |
|---|---|---|
| `ICLFORGE_BUILD_MATROSKA`, `ICLFORGE_BUILD_MP4`, `ICLFORGE_BUILD_MPEGTS` | `ON` | The three containers. `OFF` is possible only without the CLI, the GUI, the tests and the examples. |
| `ICLFORGE_BUILD_IAB` | `ON` | `iclforge::iab`, the SMPTE ST 2098-2 reader and writer |
| `ICLFORGE_BUILD_IAMF` | `ON` | `iclforge::containers::iamf`, the IAMF v2.0 reader and writer |
| `ICLFORGE_BUILD_AC4` | `ON` | `iclforge::ac4` ([AC-4](library/ac4.md)). `OFF` is possible only without the CLI, the GUI, the tests and the programs of Hearth. |
| `ICLFORGE_BUILD_TRUEHD` | `ON` | `iclforge::truehd` ([TrueHD and MLP](library/truehd.md)). `OFF` is possible only without the CLI and the programs of Hearth. The functions `iclforge_truehd_*` of the C API then return `ICLFORGE_ERROR_UNSUPPORTED`. |
| `ICLFORGE_BUILD_CAPI` | `ON` | `iclforge::c` ([C API](library/c-api.md)) |
| `ICLFORGE_BUILD_PYTHON` | `OFF` | The Python module. `pip install` turns it on through `bindings/python/pyproject.toml`. |
| `ICLFORGE_BUILD_ADM` | `OFF` | `iclforge::adm` ([ADM / BW64 reading](library/adm.md)). It downloads libbw64 and libadm, and also needs `-DVCPKG_MANIFEST_FEATURES=adm` for Boost. |
| `ICLFORGE_INSTALL_BOTH_LINKAGES` | `ON` | It installs the static and the shared libraries. `OFF` installs only the type of `BUILD_SHARED_LIBS`. The vcpkg port and the Conan recipe use `OFF` ([Releasing](releasing.md#vcpkg-port)). |

**The dependencies:**

| Option | Default | Effect |
|---|---|---|
| `ICLFORGE_FETCH_FMT` | `ON` | If there is no {fmt} 11.1.0 or later, CMake downloads v12.2.0. |
| `ICLFORGE_FETCH_FAST_FLOAT` | `ON` | If there is no fast_float 8 or 9, CMake downloads v8.2.10. |
| `ICLFORGE_FETCH_NLOHMANN_JSON` | `ON` | If there is no nlohmann/json 3.12.0 or later, CMake downloads v3.12.0. |
| `ICLFORGE_FETCH_CATCH2` | `ON` | If there is no Catch2 3, CMake downloads v3.15.3. |
| `ICLFORGE_QT_ROOT` | Empty | The path of a Qt kit or of the Qt directory. See [Qt](#qt). |
| `ICLFORGE_WITH_ALSA` | `AUTO` | Linux only. `AUTO` uses ALSA if its headers are there, `ON` stops without them, and `OFF` never uses it. ALSA has priority over PipeWire ([Linux audio](#linux-audio)). |
| `ICLFORGE_WITH_PIPEWIRE` | `AUTO` | Linux only. `AUTO` uses PipeWire if its headers are there and ALSA is not in use. |
| `ICLFORGE_CRUCIBLE_X11` | `AUTO` | Linux only. The full-screen detection of Crucible on X11. Without it, the Room page says that the rule is off. |
| `ICLFORGE_ALLOW_OLD_NDK` | `OFF` | It permits an Android NDK before r28. |

**The arithmetic and the CPU:**

| Option | Default | Effect |
|---|---|---|
| `ICLFORGE_SIMD` | `auto` | The type of vector code: `generic`, `x86_64` or `aarch64`. `auto` uses the target architecture ([SIMD kernels](#simd-kernels-and-the-architecture-tree)). |
| `ICLFORGE_AVX2` | `ON` | x86-64 only. It adds AVX2 code, which the program selects when it runs ([Runtime AVX2 dispatch](#runtime-avx2-dispatch)). |
| `ICLFORGE_DECODE_SCALAR` | `double` | The arithmetic of the decoders: `double`, `float` or `fixed` (`Fixed32`, for a chip without an FPU). The compile of one AC-4 file then takes 5 to 14 seconds more. See [Gaps](#gaps). |
| `ICLFORGE_ENCODE_SCALAR` | `double` | The arithmetic of the AC-3 and E-AC-3 encoders: `double` or `float`. The AC-4 encoder always uses `double`. |

**The small builds and the analysis:**

| Option | Default | Effect |
|---|---|---|
| `ICLFORGE_MINIMAL_DECODER` | `OFF` | It builds **only** a small decoder library, for a target without an operating system. GCC and Clang only. |
| `ICLFORGE_MINIMAL_ENCODER` | `OFF` | The same for the AC-3 and E-AC-3 encoders. You cannot use the two together. |
| `ICLFORGE_MINIMAL_AC4` | `OFF` | It adds the AC-4 decoder to the small decoder. The ESP-IDF component sets it from `CONFIG_ICLFORGE_AC4`. |
| `ICLFORGE_MINIMAL_TRUEHD` | `OFF` | It adds the TrueHD decoder to the small decoder. |
| `ICLFORGE_STAGE_TIMERS` | `OFF` | Small builds only. It calls two functions of your program at the start and end of each stage, to measure the time. |
| `ICLFORGE_SANITIZERS` | Empty | The value of `-fsanitize=`. Use the sanitizer presets. |
| `ICLFORGE_ENABLE_COVERAGE` | `OFF` | The coverage. Use the coverage presets. |
| `ICLFORGE_ENABLE_TRACY` | `ON` with the vcpkg feature `profiling`, which the presets select | The Tracy profiler is in the programs. It runs only when you turn it on ([Profiling](profiling.md)). Always `OFF` with a sanitizer. |

The ESP-IDF component and the bare-metal probes have more settings. See `firmware/esp-idf/iclforge/Kconfig` and the [README of the component](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esp-idf/iclforge/README.md).

This command builds only the library and `forge`:

```bash
cmake --preset config-windows-msvc-debug -DICLFORGE_BUILD_GUI=OFF -DICLFORGE_BUILD_TESTS=OFF -DICLFORGE_BUILD_HEARTH=OFF
```

To build without vcpkg, do not use a preset. Set the generator and the build type yourself. CMake then downloads fmt, Catch2, fast-float and nlohmann-json.

## Minimum-footprint decoder profile

This profile makes a small decoder library for set-top boxes, receivers and DSPs. CI measures its size and memory.

```bash
# Cross-compile for arm-none-eabi and run on QEMU's mps2-an385 (Cortex-M3, no OS)
tools/checks/run_baremetal_probe.sh

# The same profile natively, no emulator
tools/checks/run_baremetal_probe.sh --host
```

You can also use the presets `config-arm-none-eabi-minimal`, `config-linux-gcc-minimal` and `config-linux-llvm-minimal`.

### What the profile changes

| Change | Effect |
|---|---|
| Only the decoder files | The encoder, the containers, the WAV functions and the analysis are not there. `libs/ac3/minimal.cmake` lists the files and the reason for each one. |
| No tables for the direct transform | This saves **1,900,544 bytes** of static memory. |
| `-fno-exceptions -fno-rtti` | The codec uses `std::expected`, so it does not need exceptions. |
| `-ffunction-sections -fdata-sections`, `--gc-sections` | The linker removes the functions that your program does not use. |

The direct transform calculates the formulas of the standard (§8.2.3.2 and §7.9.4.2) without a fast algorithm. Its tables use static memory in each program, also if the program never uses them:

| Table | Bytes | Use |
|---|---|---|
| `ForwardCosTable<512>` | 1,048,576 | Forward transform, long block (encoder) |
| `ForwardCosTable<256>` × 2 | 524,288 | Forward transform, short blocks (encoder) |
| `InnerSumTable` | 262,144 | Inverse transform, long block (decoder) |
| `InnerSumPairTable` | 65,536 | Inverse transform, short blocks (decoder) |
| **Total** | **1,900,544** | |
| *(all the tables of the fast transform)* | *~12,600* | |

Without them, `DecoderConfig::fast_imdct = false` returns `DecodeError::kNoReferenceTransform`. It does not use the fast transform instead, because the option exists to compare the two.

### The probe

`firmware/baremetal/probe.cpp` decodes six frames of fourteen test rows, from ten streams. Four rows are AC-3, and ten are E-AC-3 with Atmos. They include the downmix, the Annex E tools, 7.1.4 and the objects.

The probe compares the level of each channel with `testdata/baremetal/fixture.hpp` and prints `key=value` lines. `tools/checks/run_baremetal_probe.sh` examines them. It is not a unit test, because the profile has no tests. It shows that the library links alone, gives the correct audio on a 32-bit target without an FPU, and what it costs.

To make the fixtures again, run `python tools/generators/gen_baremetal_fixture.py --forge <path>`. To add a test row, do these steps:

1. Add the stream to `STREAMS`, or the layout to `LAYOUTS`, in that script.
2. Add the row to `kEac3Fixtures` or `kAc3Fixtures` in `probe.cpp`.

The fixtures do not change when the encoder changes, and no check finds this. They test only the decoder.

### The encode direction

`ICLFORGE_MINIMAL_ENCODER` makes a small library with the AC-3 and E-AC-3 encoders. Its probe is `firmware/baremetal/encode_probe.cpp`:

```bash
tools/checks/run_baremetal_probe.sh --encoder          # arm-none-eabi under QEMU
tools/checks/run_baremetal_probe.sh --encoder --host   # natively
```

You cannot build the encoder and the decoder together. An ESP32-S3 has 277,400 bytes of free internal SRAM, and each combination needs more:

| | Largest heap (bytes) |
|---|---|
| Decoder, with Atmos objects | 233,546 |
| AC-3 encoder | 201,770 |
| E-AC-3 encoder | 243,770 |
| The two encoders at the same time | 440,420 |

A program can use the two encoders one after the other.

### What the encode direction costs

Each row encodes six frames of the same signal. The instructions are for the Cortex-M3 with `-Os` and without an FPU. `ICOUNT_CEILING_ENCODE` in `run_baremetal_probe.sh` has the limits.

| Row | Largest heap | Allocations for each frame | Instructions for each frame | Limit | Decoder instructions |
|---|---:|---:|---:|---:|---:|
| `ac3_stereo` 2/0, 192 kbit/s | 52,707 | 34 | 9,136,000 | 16,000,000 | 3,550,000 |
| `eac3_stereo` 2/0, 192 kbit/s, no tools | 79,894 | 76 | 12,683,000 | 30,000,000 | 4,858,000 |
| `eac3_tools` 2/0, 192 kbit/s, cpl + spx + AHT | 143,037 | 47 | 16,920,000 | 31,000,000 | - |
| `eac3_ecpl` 2/0, 192 kbit/s, §E3.5 | 130,887 | 87 | 48,217,000 | 104,000,000 | 28,863,000 |
| `ac3` 5.1, 448 kbit/s | 110,918 | 67 | 24,866,000 | 43,000,000 | 10,228,000 |
| `eac3` 5.1, 384 kbit/s | 158,602 | 173 | 33,207,000 | 78,000,000 | 12,965,000 |

The encoder needs 1.7 to 2.6 times the instructions of the decoder. The search for the bit allocation causes most of the difference. The [ESP32-S3 page](platforms/bare-metal/esp32-s3.md#encoding) has the times on a real board.

The largest free block of an ESP32-S3 has 241,664 bytes. Thus it can encode one substream at a time: 5.1 without tools, or 2/0 with all the tools. This table shows the heap of other configurations, measured on a computer:

| Configuration | Largest heap | Does it fit? |
|---|---:|---|
| 5.1 at 256 kbit/s, only spectral extension | 205,718 | Yes |
| 5.1 at 256 kbit/s, only standard coupling | 289,202 | No |
| 5.1 at 256 kbit/s, only AHT | 312,744 | No |
| 5.1 at 256 kbit/s, all three | 369,790 | No |
| 5.1 at 384 kbit/s, §E3.5 enhanced coupling | 343,483 | No |
| 7.1.4 at 640 kbit/s with `AccessUnitEncoder` (14 coded channels) | 601,954 | No |
| The Atmos object encoder | About 300,000 (an estimate) | No, and the profile does not have it |

The `eac3_tools` row sets the band limits (`cplbegf` 0, `spxbegf` 7). With the default limits, §E3.3.1 turns off the coupling.

The encoder probe is different from the decoder probe:

- **It calculates its input**, because the PCM needs 221,184 bytes. The signal has six sines, and each IEEE computer calculates the same samples.
- **It compares a checksum** with the result of a computer. The two agree exactly, so the encoder is bit-exact between x86-64 and `arm-none-eabi` without an FPU.

The encoder makes 34 to 173 heap allocations for each frame, and the limit is 260. `encode_frame` returns a `std::vector<std::byte>`, and there is no form that writes into your own memory.

The measurements are in [the footprint table](performance-trend.md#minimum-footprint-decoder). The `esp` lane of CI runs the probes after a related merge and each night ([CI lane partitions](ci-lanes.md)).

### The AC-4 decoder in the profile

`ICLFORGE_MINIMAL_AC4=ON`, with `ICLFORGE_MINIMAL_DECODER`, builds the AC-4 decoder without exceptions and RTTI (`libs/ac4/minimal.cmake`), in `float`. Its probe is `firmware/baremetal/ac4_probe.cpp`:

```bash
tools/checks/run_baremetal_probe.sh --ac4              # arm-none-eabi under QEMU
tools/checks/run_baremetal_probe.sh --ac4 --host       # natively
tools/checks/run_baremetal_probe.sh --ac4 --icount     # instructions per frame, gated
```

The probe decodes six streams. For each stream, it examines the level of each channel, the size of the program, the heap, the stack and the allocations. With `--icount`, it also counts the instructions. [The AC-4 table](performance-trend.md#the-ac-4-decoder) has the results. The ESP-IDF component does not build AC-4 by default.

### Gaps

**The decoders still allocate heap memory in each frame.** They write the PCM into your own memory, and there is no leak. These are the allocations for each frame:

| Stream | Allocations |
|---|---:|
| AC-3 5.1 | 3 |
| AC-3 2/0 and 1/0 | 1 |
| E-AC-3, also with enhanced coupling | 12 |
| E-AC-3 2/0 | 10 |
| Atmos, only the bed | 20 |
| Atmos with objects | 31 |
| 7.1.4 | 35 |

They come from the `std::vector` members of `DecodedFrame` and `DecodedSubstream`, and from the EMDF payloads. A correction needs a change of these public types. The limit in the check is 100.

**No memory for exceptions, but the program can still stop.** The codec does not use `throw`. If `std::vector` cannot get memory, a build with `-fno-exceptions` calls `std::terminate`.

**Enhanced coupling keeps some memory.** The decoder keeps 23,552 bytes in a `thread_local` buffer (§E3.5). On a device, the thread never ends, so call `iclforge::ac3::eac3::release_ecpl_scratch()` to release the memory. After that, 12 bytes stay in use, and the limit is 1,024.

**The arithmetic of the decoder** (`ICLFORGE_DECODE_SCALAR`):

| Value | Use |
|---|---|
| `double` | The usual build |
| `float` | This profile, and each chip with a single-precision FPU |
| `fixed` | A chip without an FPU, such as the ESP32-C3 or a Cortex-M3 |

With `float`, the DRC gain and the coefficients of the output stage are still `double`. The object reconstruction of JOC is `float` in each build. The QMF bank keeps its history in `double`.

With `fixed`, the type is `Fixed32` (`libs/base/internal/iclforge/base/arithmetic/fixed32.hpp`), a 32-bit integer in the format Q7.24. These are its properties:

- Each block has its own exponent (`libs/ac3/src/decoder/block_norm.hpp`), so a quiet signal keeps all its bits.
- The transform (`libs/ac3/src/core/mdct_fixed.hpp`) does not scale its values. Only the 512-point DFT of enhanced coupling does.
- Enhanced coupling needs 10.1 million instructions on the Cortex-M3, and 28.9 million in `float`.
- The result is the same on each computer. CI compares it with `testdata/fixed-probe-pcm-hashes.json`.
- Two self-checks of the encoder in the Catch2 tests fail with `fixed`, because their limits are for the `double` decoder.

These are the differences from the `double` decoder, on the worst channel:

| Arithmetic | `gold.ac3` | `gold.ec3` | `gold_cpl.ec3` | Limit |
|---|---:|---:|---:|---:|
| `float` | 138.85 dB | 139.05 dB | 138.98 dB | 120 dB |
| `fixed` | 121 dB | 122 dB | 122 dB | See `tools/checks/check_decode_scalar_snr.py` |

With `fixed`, no channel of thirteen external streams was below 111 dB. Each night, CI also runs the gold-reference gate with the two decoders.

**The arithmetic of the encoder** (`ICLFORGE_ENCODE_SCALAR`) is a separate option. With `float`, almost all the analysis of the AC-3 and E-AC-3 encoders is in single precision. The adaptive hybrid transform and the masking model stay in `double`. The `log2` and `exp` functions are our own (`scalar_math.hpp`), because the C libraries give different last bits.

`tools/checks/check_encode_scalar_quality.py` compares the `float` encoder with the `double` encoder. The limit is 0.5 dB on the worst channel, and the measured difference is less than 0.01 dB. `testdata/bitstream-hashes.json` has the hashes of its streams, with the name `encfloat`. The [ESP32-S3 page](platforms/bare-metal/esp32-s3.md#encoding) has the times.

## Building on Linux

`config-linux-gcc` uses GCC 16, and `config-linux-llvm` uses Clang 23. The two have a `-debug` form.

```bash
export ICL_VCPKG_STORE=$HOME/.cache/icl/vcpkg   # once; see "Which vcpkg a configure uses"
cmake --preset config-linux-gcc-debug
cmake --build --preset build-linux-gcc-debug
ctest --preset test-linux-gcc-debug
```

To build with Clang, replace `linux-gcc` with `linux-llvm`. The selection of vcpkg is the same as on Windows.

### GUI on Linux

The Linux presets do not build the GUI, because not all Linux computers have Qt. After you install Qt 6.5 or later, turn the GUI on:

```bash
cmake --preset config-linux-gcc-debug -DICLFORGE_BUILD_GUI=ON
```

This command installs Qt on Debian and Ubuntu. On Fedora, the packages are `qt6-qtbase-devel` and `qt6-qtdeclarative-devel`.

```bash
sudo apt install qt6-base-dev qt6-base-dev-tools qt6-declarative-dev qt6-declarative-dev-tools
```

**Ignore the CMake warnings about `qmlshapesplugin`, `labsmodelsplugin` and `qmlfolderlistmodelplugin`.** They say that the plugins "will not be linked". The Qt packages of a Linux distribution do not have the CMake targets for static plugins. The plugins themselves are installed, and the program loads them when it runs.

### Linux audio

Three functions use the sound hardware:

| Function | Commands of `forge` |
|---|---|
| Capture | `devices`, `record`, `live` |
| Playback | `monitor`, `identify` |
| IEC 61937 bitstream to a receiver | `outputs`, `play` |

`play` decodes AC-4 and plays it as PCM. `spatial` is only for Windows. All the other commands work without audio hardware. `forge spdif` writes a WAV file that contains the bitstream.

The build uses **ALSA** if its headers are there, and **PipeWire** if only its headers are there. To install the headers of ALSA:

```bash
sudo apt-get install libasound2-dev
```

The package is `alsa-lib-devel` on Fedora and `alsa-lib` on Arch. You do not need the headers of PulseAudio. The ALSA device `default` uses PipeWire or PulseAudio automatically if one of them is in operation.

To install the headers of PipeWire (`pipewire-devel` on Fedora):

```bash
sudo apt-get install libpipewire-0.3-dev
```

The configure step shows its selection:

```
-- ALSA 1.2.15.3: live capture, monitor playback and IEC 61937 passthrough enabled
--   Audio backend  : alsa
```

```
-- PipeWire 1.6.2: live capture and monitor playback enabled; IEC 61937 passthrough negotiates
   for real but needs a compressed codec enabled on the target node by the session manager first
   - see libs/audio/src/backend/pipewire/passthrough.cpp
--   Audio backend  : pipewire
```

If there are no headers, the build continues without audio, and `forge` shows `UNAVAILABLE HERE` for the related commands. For a package, use `-DICLFORGE_WITH_ALSA=ON` or `-DICLFORGE_WITH_PIPEWIRE=ON`. The configure step then stops if the headers are not there.

#### Why ALSA still comes first

The two backends do capture and playback equally well. The bitstream is the difference:

- **ALSA** sends the bitstream as 16-bit stereo PCM. A bit in the IEC 60958 channel status tells the receiver that it is not music. ALSA sets this bit in the device name (`iec958:CARD=PCH,DEV=0,AES0=0x06,…`), so no configuration is necessary.
- **PipeWire** accepts a codec only if the session manager put it in the property `iec958.codecs` of the output. WirePlumber does this from the EDID of the display. On 2026-09-05, it did so on a Raspberry Pi with its usual settings, and an Atmos receiver then played E-AC-3 through PipeWire. If the output does not show its codecs, you must configure WirePlumber yourself.

To use PipeWire when the two are there, set `-DICLFORGE_WITH_ALSA=OFF -DICLFORGE_WITH_PIPEWIRE=ON`.

#### What has and has not been verified

| Test | ALSA | PipeWire |
|---|---|---|
| Full test suite on WSL2 with Ubuntu 26.04, GCC 15.2 and Clang 22.1 | Passed, also with ASan and UBSan | Passed with 1.6.2, but there was no PipeWire session |
| Device functions without hardware | Passed with the `null` device | An empty device list, without an error |
| Real hardware | A Raspberry Pi 4B with an Atmos receiver on HDMI | The same |

See [Raspberry Pi](platforms/raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver) for the receiver tests and [Linux](platforms/linux.md#what-has-and-has-not-been-verified) for the details. `forge outputs` tells you which outputs of your computer accept a bitstream.

## Qt

**Use a Qt kit that is already built, and not the vcpkg port.** A build of Qt through vcpkg takes hours.

`cmake/icl/FindQt6.cmake` searches the usual directories and uses the newest kit:

| System | Directories |
|---|---|
| Windows | `C:/Qt`, `%USERPROFILE%/Qt`, `D:/Qt` |
| Linux and macOS | `~/Qt`, `/opt/Qt`, and the directories of Homebrew and MacPorts |

If your kit is in a different directory, give its path:

```bash
cmake --preset config-windows-msvc-debug -DICLFORGE_QT_ROOT=D:/Qt/6.8.3/msvc2022_64
```

You can also set one of the environment variables `ICLFORGE_QT_ROOT`, `ICL_QT_ROOT`, `QT_ROOT_DIR` or `QTDIR`. `-DCMAKE_PREFIX_PATH=...` and `-DQt6_DIR=...` have priority over all of these.

The presets for Linux and macOS do not build the GUI. Add `-DICLFORGE_BUILD_GUI=ON` to build it. On Windows, `-DICLFORGE_BUILD_GUI=OFF` removes the need for Qt.

## Packaging

`cmake/Packaging.cmake` makes the packages with CPack. It makes ZIP archives on Windows and macOS, and TGZ archives on Linux. It makes the other formats only if their tool is on `PATH`: DEB and RPM on Linux, and DragNDrop on macOS. The Windows installers need one more command for each application ([Windows](platforms/windows.md#packaging)).

```bash
cmake --preset config-windows-msvc
```

```bash
cmake --build --preset build-windows-msvc
```

```bash
cpack --preset pack-windows-msvc
```

Each platform in [Presets](#presets) has a preset `pack-<platform>`, except the Debug builds. The packages go into `packages/`. In an IDE, build the target `pack-iclforge`. On Linux and macOS, the package has the GUI only if you turned it on in the configure step.

There are separate packages for the programs (`runtime`) and for the libraries (`library` and `libruntime`, in `iclforge-dev-*`). On Linux, the libraries are also DEB and RPM packages. `iclforge::audio` is not in a package. See [Using the libraries](library/index.md) and [What gets published](releasing.md#what-gets-published).

**CI** makes the packages of `windows-msvc` and `windows-msvc-arm64` in each run that builds them, and the packages of macOS each night. A push of a `vX.Y.Z` tag starts `release.yml`, which builds, signs and publishes the packages. These are for Windows and Linux (x64 and arm64), with a universal `.dmg` for each application on macOS.

Each beta release from v0.2.0-beta.1 used this procedure. See [Releasing](releasing.md).

**The vcpkg port** is in `packaging/vcpkg-port/iclforge/`. It is not in the registry of Microsoft: pull request #53470 is a draft.

The port installs only the codec. Its features add the other libraries: `matroska`, `mp4`, `mpegts`, `capi`, `ac4`, `truehd`, `iab` and `iamf`. Use `vcpkg install iclforge[ac4,mp4]`, for example. The Conan recipe in `packaging/conan/` has equivalent options. See [vcpkg port](releasing.md#vcpkg-port).

## The standards documents

The build does not need the standards, because their tables are already in the source. You need them only to run the generators in `tools/`. We cannot distribute them, so git ignores `spec/`. They are free to download:

| Document | Content |
|---|---|
| ATSC A/52:2018 | The primary standard. Annex E is E-AC-3. |
| ETSI TS 102 366 | The EMDF metadata format (Annex H) |
| ETSI TS 103 420 | Joint Object Coding |
| `ts_103420v010201p0.zip` | The archive of TS 103 420. The JOC Huffman tables are only in its file `ts_103420_tables.c`, and not in the PDF. |
| ETSI TS 103 190-1 (V1.4.1) | AC-4 part 1: the syntax, the decoding process and the tables |
| `ts_10319001v010401p0.zip` | The archive of TS 103 190-1, with the Huffman tables in `ts_103190_tables.c`. Extract it to `spec/ts_10319001_attach/`. |
| ETSI TS 103 190-2 (V1.3.1) | AC-4 part 2: the immersive and personalized audio tools, A-JCC and A-JOC |
| `ts_10319002v010301p0.zip` | The archive of TS 103 190-2, with `ts_103190_tables_part2.c` (the A-JCC and A-JOC tables, and the rendering matrices). Extract it to `spec/ts_10319002_attach/`. |

Extract the text of each PDF into a file next to it, with the line `===== PDF PAGE n =====` between the pages. The generators find the tables by page. `gen_ac4_tables.py` and `gen_ac4_reference_tables.py` read `ts_10319001v010401p.txt`, `ts_10319002v010301p.txt` and the archives. They read them from `--spec-dir`, which is `spec/` by default.

## Verified configuration

The configure, build and test steps of this page passed on these computers:

| | Windows | Linux |
|---|---|---|
| Operating system | Windows 11 Pro for Workstations 10.0.26200 | Ubuntu 26.04 (WSL2) |
| Compiler | MSVC 14.51.36231 (Visual Studio 2026 Community), and clang-cl | GCC 15.2.0 and Clang 22.1.x. CI uses GCC 16. |
| CMake | ≥ 3.28 with Ninja | ≥ 3.28 with Ninja |
| Qt | 6.8.3 msvc2022_64 | 6.10.2 from apt |
| Audio | WASAPI | ALSA, PipeWire 1.6.2, and a build without the two |
| FFmpeg, Python | 8.0.1, 3.14.6 | - |

On Linux, `forge-gui --smoke` also passed without a display (`QT_QPA_PLATFORM=offscreen`). The number of tests changes with the options: ALSA, PipeWire and the GUI each add their own tests.

**macOS** runs only in CI, because the project has no Mac. The configure, build and test steps pass there, with the GUI and the CoreAudio backend. There is no recorded test with a real audio device ([macOS](platforms/macos.md#ci-what-has-and-has-not-been-verified)). Two settings are necessary for the GUI tests on macOS: `QSG_RENDER_LOOP=basic` and the `Fusion` style (`apps/forge/gui/tests/qml.cmake`).

**The arm64 builds** run on real ARM computers in CI. We also ran them on a [Raspberry Pi 4B](platforms/raspberry-pi.md#verified-configuration).

A pull request runs the gate in `pr-gate.yml`. The other builds run after the merge. `.github/ci/legs.jsonc` has the list ([CI for many agents](ci-agentic.md#the-legs)):

| When | Builds |
|---|---|
| After each merge (`t2`) | windows-msvc, windows-llvm, linux-gcc, linux-llvm, linux-gcc-arm64, macos-llvm |
| Each night, in addition | windows-msvc-arm64, linux-llvm-arm64, linux-llvm-asan-ubsan, linux-llvm-tsan, macos-llvm-x64 |

These other checks use the build:

| Check | When | Purpose |
|---|---|---|
| Android, WebAssembly, Rust and ESP32 | After a merge that changes their files, and each night | They build and test these targets. |
| `adm-validate`, `hearth-validate` and the performance trend | After each merge | The ADM module, Hearth, and the speed and memory limits |
| `linux-appimage` | Each night | It builds the AppImage on Ubuntu 22.04, and starts it in a container without Qt ([AppImage](platforms/linux.md#appimage)). |
| `ffmpeg-validate` | Each night | FFmpeg decodes each layout, tool and metadata option ([Oracles](https://github.com/iainchesworthlabs/iclforge/blob/main/CONTRIBUTING.md#oracles)). |
| Coverage | Each night | The limit of each component (`tools/checks/coverage_report.sh`) |
| clang-tidy (`static-analysis.yml`) | Each night | A finding opens a `nightly-analysis` issue. |
| `compare`, `performance-gate`, `memory-gate` | In the merge queue, when library code changes | A build that is twice as slow, or allocates twice as much, stops the merge. A label can approve it. |
| `ABI gate` | In the merge queue, when library code or CMake changes, and each night | It compares the shared libraries with the last release (`abidiff`) and with the list of exported symbols. |

The ABI check only reports its result, because `ABI_ENFORCE` is `'false'`. The [interface freeze](library/api-stability.md) will turn it on. After that, a change to the exported symbols without a change to the list will fail. From `v1.0.0`, an incompatible change will also fail.

Before a push, `python tools/ci/precheck.py` runs the static checks that do not need a build.

## SIMD kernels and the architecture tree

The slow parts of the codec use vector instructions. CMake selects the vector types from one directory of `libs/base/variants/`: `arch-generic/`, `arch-x86_64/` or `arch-aarch64/`. Each one has the file `iclforge/base/detail/simd.hpp`. The source has no `#ifdef` for this, and `tools/checks/check_platform_macros.ps1` makes sure of it.

`ICLFORGE_SIMD` selects the directory. `auto` gives these results:

| Target | Directory |
|---|---|
| x86-64 | `x86_64` (SSE2) |
| arm64 | `aarch64` (NEON) |
| All others: 32-bit x86, WebAssembly, and a universal macOS build | `generic` (no vector instructions) |

`generic` is complete, and is the reference for the other two. If two computers give different results, first compare them with `-DICLFORGE_SIMD=generic`. The configure step and `forge --version` show the selected directory.

On macOS, `auto` uses `CMAKE_OSX_ARCHITECTURES`, and not the processor of the computer. A universal build compiles each file for the two architectures, so it uses `generic`. For a universal program with SSE2 and NEON, build the two separately and join them with `lipo`.

**The parts that use vector instructions.** The types have 128 bits: `f64x2` has two doubles, and `i32x4` has four integers.

| Part | File | AVX2 also? |
|---|---|---|
| The complex multiplications before and after the DCT-IV | `libs/ac3/src/core/mdct.cpp` | Yes |
| The same for the inverse transform | `libs/ac3/src/core/mdct.cpp` | Yes |
| The analysis window (512 multiplications) | `libs/ac3/src/core/mdct.cpp` | Yes |
| The scale factor of `dft512` | `libs/dsp/src/fft.cpp` | No |
| Exponent to PSD, §7.2.2.2 | `libs/ac3/src/core/bitalloc.cpp` | No |
| `to_fixed25_block` | `libs/ac3/src/core/exponents.cpp` | No |

These parts do not use them:

- **The FFT** (`libs/dsp/include/iclforge/dsp/detail/fft_stockham.hpp`). All the codecs use this one, a Stockham FFT with radix 4.
- **The direct transform** (`mode=reference`) and `band_energy`. Their sums would have a different order, which changes the result. The direct transform is the reference for the fast one.
- **The excitation function and the masking curve** of the bit allocation. Each step needs the result of the step before it.

**The result is bit-exact.** Each vector operation is one IEEE-754 addition, subtraction or multiplication for each value, in the same order as the scalar code. This is important, because a difference in the last bit can change an exponent, and thus the level by 6.02 dB. Two checks examine it:

- `libs/ac3/tests/core/test_simd_kernels.cpp` compares each operation with the scalar code, bit for bit.
- `tools/ci/run_codec_matrix.sh` must give the same files with a `generic` build:

```bash
cmake -S . -B build/simd-generic -DICLFORGE_SIMD=generic
```

```bash
./tools/ci/run_codec_matrix.sh build/config-linux-gcc/bin/forge /tmp/mx-simd && ./tools/ci/run_codec_matrix.sh build/simd-generic/bin/forge /tmp/mx-generic && diff <(cd /tmp/mx-simd && find . -type f | sort | xargs sha256sum) <(cd /tmp/mx-generic && find . -type f | sort | xargs sha256sum)
```

## Runtime AVX2 dispatch

Not all x86-64 computers have AVX2. With `ICLFORGE_AVX2` (`ON` by default), the build has the SSE2 code and the AVX2 code. The program selects one of them at its start, with `iclforge::internal::cpu::has_avx2()` (`libs/base/include/iclforge/base/detail/cpu_features.hpp`). The function examines the CPU and also the operating system, which must save the AVX registers.

The environment variable `ICLFORGE_SIMD_TIER` changes the selection:

| Value | Effect |
|---|---|
| `auto`, or not set | The program examines the computer. |
| `sse2` | It always uses SSE2. |
| `avx2` | It always uses AVX2. If the computer does not have AVX2, the program stops with a message. |

**The build.** Only the target `forge_simd_avx2` uses `-mavx2` or `/arch:AVX2`. It exists only when `ICLFORGE_SIMD` is `x86_64`. Two rules apply to it:

- Do not add `-mfma` ([Floating-point contraction](#floating-point-contraction)).
- Keep the link-time optimisation off. If it is on, AVX2 code can move into a function that runs on each computer.

**The tests.** All the x86-64 builds compile the AVX2 code. The tests with the tag `[avx2]` run it, and show a clear `SKIP` on a computer without AVX2. With `ICLFORGE_REQUIRE_AVX2=1`, they fail there. CI sets this in the `linux-llvm-asan-ubsan` build.

This command runs the codec matrix with SSE2 and then with AVX2, and compares the files. CI runs it in the same build. Without AVX2, it prints a message and skips the second run.

```bash
ICLFORGE_CROSS_TIER_CHECK=1 ./tools/ci/run_codec_matrix.sh build/config-linux-llvm/bin/forge
```

**Measure before you add AVX2 code.** `perf record` showed 15 to 20% fewer cycles for the window and the complex multiplications. The measurement error is 2 to 4%. For the other three parts in the table, there was no difference above that error, so they have no AVX2 code. Compare the cycles of one function, and not the time of the full program. The position of the code in memory also changes that time.

### Batching across transforms, and where the transpose tax lands

The program can also calculate four transforms of the same size at the same time, one in each part of an AVX2 register. The functions are `imdct512_windowed_batch4` and `mdct512_forward_batch4` (`mdct.hpp`). JOC and the two encoders use them. Without AVX2, they do four usual transforms, so the caller does not examine the CPU.

The four signals must be interleaved for this. The position of that work is important:

| Method | Result |
|---|---|
| Interleave in the kernel, one value at a time | About 1% slower than the scalar code |
| Interleave in the memory of the caller | About 7% slower than the first method, because the cache misses doubled |
| 4 × 4 transpose at the start and end of the kernel (`transpose4x4`) | Faster than the scalar code. This is the current method. |

**FMA3 is not in use.** It makes the code about 1% faster, but one of thirteen decoded object files was different. The program must give the same bitstream on each CPU.

The `[avx2]` tests do not find this difference, because the two sides of their comparison use the same AVX2 code. If you do this test again, compare the decoded PCM.

### What the transform work was actually worth

| Measurement | Improvement |
|---|---|
| `joc_reconstruct_mdct_4obj` | About 18% |
| Decode of 12 objects with `joc-domain=mdct` | A few percent |
| Encode | 0.9% to 2.2% |

The transforms are only about 2.3% of the time of an E-AC-3 encode, so more vector code there does not help. Two changes to other parts gave much more ([Performance trend](performance-trend.md)).

## Floating-point contraction

All the builds use `-ffp-contract=off` (`/fp:precise` with MSVC). Do not change this.

Without it, GCC and Clang can join a multiplication and an addition into one FMA instruction, which rounds only once. All arm64 processors have this instruction. The x86-64 builds do not use it. Thus the same source would give different results on the two, and the vector code would not agree with the scalar code. The setting has no cost on x86-64. On arm64, the transforms cannot use FMA.

**The open question: 6.02 dB on arm64.** The [gold-reference gate](#gold-reference-correctness-gate) measures about 61.8 dB on arm64 and 67.8 dB on x86-64. The difference is exactly one AC-3 exponent step. It occurs only in the decoder, on real arm64 hardware, and we do not know the cause. It occurs only in channels that agree better than 67 dB, where rounding is the only difference that remains.

These causes are not possible:

| Possible cause | Result of the test |
|---|---|
| FMA | The difference is the same with `-ffp-contract=off`. |
| `sin` and `cos` of the C library | The 2,170 values in the tables are identical on x86-64 and on arm64 in emulation (`qemu-user`). |
| The arm64 instructions | The 32 checks of the gate give identical results in emulation. |
| The vector code of FFmpeg | With `-cpuflags 0`, the SNR of FFmpeg changes by less than 0.01 dB. |
| Our encoder | Its streams are byte-identical on the two architectures. |

[Why arm64 and x86-64 disagree](verification.md#why-arm64-and-x86-64-disagree) has the measurements. A test of the remaining causes needs the real arm64 computers.

### Real programme material in the hash gate

`tools/checks/check_cross_platform_hash.py` compares the SHA-256 of the encoded streams with `testdata/bitstream-hashes.json`. Thus a change of one bit in the encoder fails CI. The check uses 19 streams:

| Streams | Source |
|---|---|
| 3 | The synthetic 5.1 file of the gold-reference gate |
| 13 | The CC0 music and speech in `testdata/audio`, 30 seconds each, with the AC-3 and E-AC-3 tools |
| 3 | The synthetic 5.1 file with `spx`, `aht` and `all` |

Real music is necessary, because it brings the encoder near the limits of its decisions. A small difference between two compilers then changes the stream.

The results are identical with MSVC, clang-cl, GCC and Clang, on Windows, Linux and macOS, and on x86-64 and arm64. To keep this, do not use a library function that can select between equal values, such as `std::ranges::nth_element`. The C++ libraries select differently. Use a stable sort.

The hashes of the `float` encoder (`encfloat`) are only for the SSE2 build. On 2026-10-09, they did not agree with a new GCC 16 build of `main`. There is no recorded investigation of this.

## Gold-reference correctness gate

`tools/checks/verify_gold_reference.sh` compares our decoder with FFmpeg. CI runs it in each build except `linux-llvm-asan-ubsan`. It does these steps:

1. Encode the 5.1 file `testdata/audio/reference_51.wav`, which `tools/generators/gen_gold_reference_wav.py` made without our codec.
2. Decode the stream with FFmpeg, with `-err_detect crccheck+bitstream+buffer+explode`. The script reads the messages of FFmpeg, because its exit code is 0 also after a CRC error.
3. Decode the stream with `forge`.
4. Compare the two results with `tools/checks/compare_wav.py`, which calculates the SNR of each channel. The limit is 55 dB, and each channel also has its own limit near its measured value.
5. Compare the hashes of the streams ([Real programme material in the hash gate](#real-programme-material-in-the-hash-gate)).

The comparison uses the SNR and not the exact bits, because the compilers and the architectures round differently.

This gate measures the quality of one file on each system. It does not examine all the options. `ffmpeg-validate` does that on Linux, with `tools/checks/check_matrix_coverage.py` and the `ci` mode of `tools/ci/quality_race.py` ([Verification](verification.md)).
