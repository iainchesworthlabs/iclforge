# Contributing to ICL Forge

## Build and test

[docs/building.md](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/building.md) describes the preparation. The short form operates in each shell. You do not need a Developer PowerShell.

```bash
cmake --preset config-windows-msvc-debug && cmake --build --preset build-windows-msvc-debug && ctest --preset test-windows-msvc-debug
```

There is no plain `debug` preset. Replace `windows-msvc` with the name for your computer: `windows-msvc-arm64`, `windows-llvm`, `linux-gcc`, `linux-llvm`, `linux-gcc-arm64`, `linux-llvm-arm64`, `macos-llvm` or `macos-llvm-x64`.

Before you push, run `python tools/ci/precheck.py`. In some seconds, it runs the static checks of the pull-request gate and prints what the gate will build. If a tool is not on your computer, the check says SKIP. `--unit` also runs the unit tests of the scripts in `tools/`.

All the tests must pass before you push. No test is expected to fail. Some tests skip themselves when the computer cannot run them, for example on a CPU without AVX2. If a test fails, your change or an earlier change caused it.

## Branches and pull requests

The project uses trunk-based development (GitHub Flow). `main` is the only permanent branch, and each topic branch merges directly into it.

The name of a topic branch is `<type>/<short-name>`:

- `<type>` is `feature`, `bugfix`, `hotfix`, `docs` or `chore`.
- `<short-name>` has only lowercase letters and digits, with single hyphens between them. Examples are `feature/eac3-decoder` and `chore/bump-packaging-manifests`.

The `Branch Name` check uses `^(feature|bugfix|hotfix|docs|chore)/[a-z0-9]+(-[a-z0-9]+)*$`. It does not apply to `dependabot/**`.

A pull request goes to `main`, and must pass three checks: `Branch Name`, `CI Status` and `Scan dependency diff`. CI has these stages:

| Stage | What runs |
|---|---|
| Pull request (`pr-gate.yml`) | The static checks, and a Linux GCC build with all the tests and the gold-reference gate |
| Merge queue | The same on the merged tree, with the Qt GUI and with Windows MSVC. For a change to the code of a library, also a comparison of the speed and the heap traffic. |
| After the merge | The other compilers and platforms, one run at a time |
| Each night | The sanitizers, the coverage, the FFmpeg validation and all the other builds |

The comparison fails if a workload takes two times as long, or if its heap traffic is two times as large. The labels `perf-regression-approved` and `memory-regression-approved` accept such a change.

If a merge breaks `main`, `main-health` opens a `main-red` issue with the merges since the last correct commit. If your change needs more tests before the merge, add the label `ci:deep` or start `ci.yml` on your branch. Do this for a change to ESP-IDF, Android or WASM code.

clang-tidy, CodeQL, MSVC PREfast and SonarCloud run each night on `main`. They open a `nightly-analysis` issue when they find something new.

For more information, see these pages:

- [CI for many agents](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/ci-agentic.md) describes the stages.
- [.github/branch-protection.md](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/branch-protection.md) describes the checks and the merge queue.
- [docs/releasing.md](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/releasing.md) describes the releases, which are tags on `main`.

## The clean-room rule

This is the most important rule of the project. If you break it, nobody can use the code.

- Write each table and algorithm from the published standard, and give its section or table number in a comment.
- Look at open-source encoders (FFmpeg, Aften and others) **only to learn about architecture**. Never copy their code. The standard contains all the tables.
- For AC-4, do not read the source code of a different decoder, such as librempeg. You can run it as a program and compare its output.
- If a standard is not clear, or contradicts itself, write your decision and its evidence in the `ERRATA.md` of the library, such as `libs/ac4/ERRATA.md`.

If you cannot give the source of something, do not add it.

These are the standards:

| Subject | Standard |
|---|---|
| AC-3 and E-AC-3 | ATSC A/52:2018 |
| The object layer | ETSI TS 103 420 and TS 102 366 |
| AC-4 | ETSI TS 103 190-1 and -2, and IEC 61937-14 for its bursts |

Some code files are a part of a standard, and you can use them. TS 103 420 has its JOC Huffman tables as a C file. TS 103 190 has the same for the Huffman codebooks of AC-4, the QMF window, and the A-JOC and A-JCC codebooks.

## Repository layout

**`libs/` is the library that you can install, and `apps/` uses it. The library never uses `apps/`.** `libs/` has 17 libraries. Each library is a directory with these items:

- A CMake target (`iclforge::<name>`).
- Public headers in `include/iclforge/<name>/`, and source files in `src/`.
- Tests in `tests/`, with their own program (`ctest -L <name>`).
- Fuzzer harnesses in `fuzz/`, with their seeds and the inputs that caused errors before.
- A row in `tools/checks/projects.json`, which lists the libraries that it can use.

Two checks keep this structure. `check_layering.py` fails if an include or a link is not in the row. The `tests/` and `fuzz/` directories can use all the libraries, but no program. `check_namespaces.py` fails if a header declares a name in the namespace of a different library, or in `iclforge` itself. Its table is `tools/checks/namespaces.json`.

These are the codecs and the libraries below them:

| Library | Content |
|---|---|
| `libs/ac3` | AC-3, E-AC-3 and Atmos, in `iclforge::ac3` |
| `libs/ac4` | AC-4, in `iclforge::ac4`. It uses nothing from `libs/ac3`. |
| `libs/truehd` | TrueHD and MLP, in `iclforge::truehd`. It uses only `libs/base`. |
| `libs/base` | Bit input and output, the names of the loudspeakers, the CPU detection, SHA-256 and the signing key. It also has the headers for `Fixed32`, the `float` functions and SIMD, which are not installed. |
| `libs/dsp` | The transforms that more than one library uses |
| `libs/objects` | The object model and the Object Audio Metadata payload |
| `libs/render` | The layouts, the routing and the renderer |
| `libs/containers` | IEC 61937 bursts, and the readers and writers for Matroska, MP4, MPEG-TS and IAMF |

A product is a directory of programs: `apps/forge/{cli,gui}`, `apps/hearth/{engine,ui,render,testsink,testserver}` and `apps/crucible/{engine,ui,runner}`. Each program has `src/`, `tests/`, and `assets/` if it has Qt resources. These directories are also important:

| Directory | Content |
|---|---|
| `apps/shared/{media,theme,preferences}` | Application code that more than one program compiles. It is not a library. |
| `apps/crucible/windows` | The null-sink driver, with its own licence, and its virtual machine |
| `apps/crucible/linux` | A virtual machine for the tray on Linux |
| `notices` | The licence notices for the packages |

Only one test in `libs/` uses code in `apps/`: `decoder/test_object_render.cpp` in `libs/ac4/tests`.

**The repository has four products:**

| Product | Directories |
|---|---|
| The library (`iclforge`) | `libs/` without `libs/audio` and `libs/sendspin`, `bindings/python/`, `bindings/js/`, `bindings/rust/`, `examples/` and `firmware/baremetal`. `apps/demos/android` and `apps/demos/wasm` are demonstrations of it. |
| Forge (`forge` and `forge-gui`) | `apps/forge` |
| Crucible | `apps/crucible` |
| Hearth | `apps/hearth`, `libs/sendspin` and `firmware/hearth-sink` |

All the products use `libs/audio`, `apps/shared`, `notices/`, `tests/`, `tools/`, `cmake/`, `packaging/` and the version number. [Renamed](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/renamed.md) gives the earlier names.

**The names in text and in code are different.** In text, "ICL Forge" is the family, and **Forge** is only the `forge` and `forge-gui` programs. Never write "ICL Forge Forge". In code, `iclforge` is the name of the library, its packages, its namespaces, its headers and its C symbols (`iclforge_`). Use `ICLFORGE_` for macros, options and environment variables. `forge --version` prints `iclforge <version>`, because that is the version of the library.

**The path of a header gives its library.** For example, `iclforge/ac3/decoder/decoder.hpp` is in `libs/ac3/include/iclforge/ac3/decoder/`. A library includes only the headers of the libraries in its row.

`base`, `dsp`, `objects`, `render`, `containers`, `adm` and `iab` do not use a codec, and this must not change. `libs/ac4/src/core` is for the AC-4 decoder and the encoder, and has no public headers.

**Each project has a row in `projects.json`.** This applies to the libraries, the shared code, the programs, the bindings, the firmware and the examples. These are the rules:

- A library uses only libraries. No project uses a program.
- A program can also use the shared code in `apps/shared/`, which is never installed.
- The `exceptions` in the table give the permitted differences, each with a reason. An exception that is not necessary fails.
- A project can include a header from the `include/` of a library, or from a directory that its row `exposes`, such as `libs/base/internal/`. Other includes fail, or are in `tools/checks/layering_debt/` until they are removed.
- The row also gives the CI lanes of the project (`lanes`). A new project must have them.

The headers of `capi` are in `include/iclforge_c/`, and not in `iclforge/`. The `iclforge/` tree is C++, and a C program must not include it by mistake.

**Each audio backend has its own directory, and CMake selects it.** The backends are in `libs/audio/src/backend/{alsa,pipewire,android,macos,posix,windows}`. For a new backend, add a directory and a CMake condition. Do not use `#ifdef`.

There are no preprocessor conditions in `libs/`, `apps/`, `tests/`, `external/`, `firmware/baremetal/` and `bindings/python/`. The only exception is `#ifdef __cplusplus` in the header of the C API. `firmware/esp-idf/` and `firmware/hearth-sink/` can use `#if CONFIG_*` of Kconfig. CI fails if you add a condition.

**A workflow with an underscore at the start of its name is reusable.** Examples are `_build.yml`, `_ci-core.yml` and `_static.yml`. Other workflows call it, and an event does not start it. All the other workflows start from an event of GitHub. `wheels.yml`, `npm.yml`, `esp-component.yml` and `manifest-bump.yml` can do the two.

## Code conventions

**Use C++23.** These are the usual tools:

- `std::expected` for a failure that the program can handle.
- `std::span` for data that a function does not own.
- Designated initializers for configuration structures.
- `constexpr` and `consteval` for values that the compiler can calculate. The window tables and some tables of the standards are `consteval`, so an incorrect table stops the build.

**Use `fmt::print` and `fmt::format` for output.** Do not use `std::print` or `std::format`, because their support is different in each toolchain. `tools/checks/check_no_std_format.py` finds them. Some old code uses `%` format strings, with `fmt::printf`.

**Use `iclforge::base::parse_double` to read a floating-point number** (`iclforge/base/number_parse.hpp`). It uses [fast_float](https://github.com/fastfloat/fast_float), and gives the same result on each platform. For text from a person, use the option `kUserNumber`, which also accepts a `+` or a space at the start.

Do not use these functions for a floating-point number:

| Function | Reason |
|---|---|
| `std::from_chars` for `double` | The NDK and older macOS versions do not have it. The functions for integers are correct. |
| `strtod`, `atof`, `std::stod` | They use the decimal point of the locale. A German locale reads `"1.5"` as 1. |

Two files use `strtod` for a reason that they give: `libs/render/include/iclforge/render/layout.hpp` and `libs/base/src/number_parse_libc.cpp`.

**Warnings are errors.** Each target of the project, and also `examples/`, links `iclforge::warnings`. This includes `-Wsign-conversion`. Add a `static_cast<std::size_t>` where it is necessary, and do not turn off the warning.

**Do not use exceptions for an error in a stream.** An incorrect bitstream, an incorrect configuration and a missing file are normal conditions, so return `std::expected`. For an error of the programmer, such as the wrong number of samples, you can use an assertion.

**Do not allocate memory in the render path.** This applies to `spatial::BedRenderer::render_block` and to the capture ring.

**Run `.clang-format`.** The file is in the repository.

## Comments explain why, with a citation

A good comment gives the part of the standard that the code implements, and the effect of an error. Do not repeat the code in a comment. Write down the decision.

This is a good comment:

```cpp
// A/52 §5.4.4.1 puts aux user data at the END of the auxbits field, immediately
// before auxdatal, "so a decoder can find and unpack the auxdatal user bits
// without knowing the value of nauxbits" - nauxbits being unknowable until the
// whole frame has been decoded. So the container is not appended after the
// padding; the padding is what gets pushed in front of it.
```

It gives the text of the standard, and explains a result that is not clear from the code.

This is not a useful comment:

```cpp
// Write the aux data.
```

If the code does less than the standard, say this and give the reason. See the first comment of `libs/ac4/include/iclforge/ac4/decoder/decoder.hpp`: it says what the decoder does, and then what it refuses. A clear refusal is a decision. A gap that nobody knows about is a defect.

## Validation discipline

If you do not follow these two rules, your tests can pass while the code is incorrect.

### Test with real audio, from frame 1 onward

**Silence is not a test signal.** With all SNR offsets at zero, §7.2.2.1.1 gives a bit allocation of zero, and the frame has no mantissas. Thus a silent frame does not use most of the encoder.

**Frame 0 alone is not a test.** The overlap buffer of the MDCT starts at zero, so the first frame is a special case. Many errors in the layout, the overlap or the bit rate start only at frame 2.

Use a minimum of three frames, with real audio content. If the test is about the order or the separation of channels, use a different signal in each channel.

### Prove the test can fail

After you write a regression test, do these steps:

1. Put the defect back into the code.
2. Make sure that the test fails.
3. Remove the defect again.

Always do this. Some tests in this repository passed with the defect that they had to find.

## Oracles

An oracle is an independent source for the correct result. This list starts with the strongest. Use the strongest one that applies to your change.

1. **The decoder in this repository.** It implements the full standard, and it is the only oracle for 7.1.4.
2. **FFmpeg.** It is independent. Always use its strict mode: `ffmpeg -v error -xerror -err_detect crccheck+bitstream+buffer+explode -i out.ac3 -f null -`. Without `-err_detect`, FFmpeg hides errors. Without `-xerror`, its exit code is 0 after an error.
3. **Bitstreams from other encoders.** They test the syntax that our encoder does not write. This method found five errors in the Annex E parser. Use it if you change the syntax of the decoder.
4. **The Python references in `tools/`.** They are a second version of the text of the standard. Two versions can have the same incorrect interpretation, so this oracle is weaker than a decoder.
5. **Dolby's Reference Player and Media Encoder**, for the syntax of the object layer.
6. **The tools of Dolby's Online Delivery Kit** (`streamdemuxer`, `mp4drop`), for the output of the MP4, DASH, HLS and TS writers. The `tools/checks/check_dolby_*.py` scripts use them on your computer. Do not commit the tools. See [docs/verification.md](https://iainchesworthlabs.github.io/iclforge/verification/#dolbys-online-delivery-kit-tools).

CI uses FFmpeg and the other streams in these jobs:

| Job | When | What it examines |
|---|---|---|
| Gold-reference gate (`tools/checks/verify_gold_reference.sh`) | In the pull-request gate and on each platform | It compares our decoder with FFmpeg, by SNR, on fixed streams. These include the six streams of other encoders in `testdata/external-baseline/`. See [docs/building.md](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/building.md#gold-reference-correctness-gate). |
| `ffmpeg-validate` | Each night, or with `ci:deep` | It tests all the options of the encoder (`tools/ci/run_codec_matrix.sh`), the metadata (`tools/checks/check_drc.py`, `check_coupling.py`, `check_coupling_level.py`) and the quality (`tools/ci/quality_race.py ci`). |
| `Interop` | Each night | `tools/checks/verify_fate_interop.py` decodes eight streams of commercial encoders from the FATE archive of FFmpeg. |
| `fuzz.yml` | Each night | It tests random configurations of the encoder with difficult signals (see below). |

To run the Python checks on your computer, you need `ffmpeg` on the `PATH`. Set `ICLFORGE_CLI` or `--cli` to your `forge` program.

**If you add a layout, an Annex E tool or a command, also add it to `run_codec_matrix.sh`.** `tools/checks/check_matrix_coverage.py` reads the options of the CLI and fails if the matrix does not use one of them. The header of the script gives its limits.

**The matrix does not test combinations of options.** Three scripts do this, with signals that change in the middle of a frame: `tools/ci/fuzz_encoder_space.py`, `tools/ci/fuzz_eac3_encoder_space.py` and `tools/ci/fuzz_ac4_encoder_space.py`. Each failure prints a seed, and `--replay <seed>` makes the same input again.

There are no free conformance streams for AC-3 and E-AC-3. Read [docs/verification.md](https://iainchesworthlabs.github.io/iclforge/verification/#third-party-bitstreams) before you change the syntax of the decoder.

**AC-4 has its own oracles.** [docs/verification.md](https://iainchesworthlabs.github.io/iclforge/verification/#ac-4) describes them. FFmpeg reads the frames of AC-4 and its MP4 track, but it has no AC-4 decoder.

| Part | Oracle |
|---|---|
| Decoder | The streams of Dolby Encoding Engine (DEE) from known sources, with `tools/checks/score_ac4_decode.py`. Some are in `testdata/external-baseline/ac4-*`, and a larger set is on the computer of the owner. |
| Gains and mix | The formulas of the standard (`gain_ac4_decode.py`, `mix_ac4_decode.py`) |
| Syntax | A second version in `tools/references/ac4_syntax.py`. Its trace must agree with the C++ code. |
| Encoder | The same trace, MediaInfo and the MP4 muxer of DEE (`check_ac4_encode_readers.py`), and a comparison with the streams of DEE (`score_ac4_encode.py`) |
| A second opinion | The decoder of librempeg, for the streams that it can read |

No external program decodes the immersive element and the objects, or reads the IEC 61937 bursts. For these, say so in the commit message. Compare the change with the tables and the formulas of the standard.

**TrueHD has its own oracles.** [docs/verification.md](https://iainchesworthlabs.github.io/iclforge/verification/#truehd-and-mlp) describes them. The codec is lossless, so each sample must agree with the source.

- FFmpeg decodes our streams, and we decode the streams of its `truehd` and `mlp` encoders (`tools/checks/verify_truehd_interop.py`, `verify_truehd_encode_interop.py`, `verify_truehd_containers.py`).
- `tools/references/truehd_syntax.py` is a second version of the syntax. `tools/references/truehd_writer.py` makes streams that no encoder writes.
- The DEE streams are only on the computer of the owner (`score_truehd_decode.py`).

The owner has the specification of TrueHD, and it is not in the repository. If it does not agree with a stream, write the decision in `libs/truehd/ERRATA.md`.

**The reconstruction of objects has no external oracle.** Dolby's decoder needs a key to decode objects, so it plays only the 5.1 bed of our streams. FFmpeg does not decode JOC. The `objects` mode of `tools/ci/quality_race.py` measures a scene with five objects each night ([Object quality trend](https://iainchesworthlabs.github.io/iclforge/object-quality-trend/)). If you change `iclforge::objects::oba::joc` or `iclforge::oba`, run it before and after your change. Put the two results in the commit message.

The [verification-gap table](https://iainchesworthlabs.github.io/iclforge/verification/#where-the-oracles-dont-reach) gives the parts without an oracle. If your change is in such a part, say so in the commit message and test it bit by bit.

## Documentation

The examples in [docs/library/](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/index.md) come from the programs in [`examples/`](https://github.com/iainchesworthlabs/iclforge/tree/main/examples), which CI builds and tests. If you change the public API, change the example. Do not add code to the documentation that is not in a compiled file.

If you add a function or find a new limit, change these pages:

- [docs/library/capabilities.md](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/capabilities.md), which says what the library does and does not do.
- [docs/verification.md](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/verification.md), for the oracles.

README.md must stay a summary. [docs/history.md](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/history.md) is a record of past work, and we do not update it.

A script makes the platform tables in `docs-snippets/generated/`. Edit `docs/assets/data/support-catalogue.json`, and then run `python tools/checks/generate_support_matrices.py`.

These commands test the documentation:

| Command | Function |
|---|---|
| `python tools/checks/check_doc_paths.py` | It examines each path in the text. |
| `python tools/ci/precheck.py` | It runs the two scripts above. |
| `python -m mkdocs build --strict` | It builds the pages of the site. `tools/docs/build_site.py --out site` also builds the [API reference](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/api-reference.md), and needs Doxygen. First run `pip install -r requirements/requirements-docs.txt`. |

**Language.** Write the documentation in ASD-STE100 Simplified Technical English (Issue 9). These are the rules that change a page the most:

- A sentence has a maximum of 25 words. An instruction has a maximum of 20 words.
- A paragraph has a maximum of 6 sentences and one topic.
- Give one instruction in each sentence. Start it with the verb: "Set the bitrate."
- Use the active voice. Use the simple present, the simple past or the future. Do not write `has changed` or `is running`.
- Use a word with one meaning only, and always use the same word for the same thing.
- Do not use contractions, or a dash that joins two sentences.
- Use a list when a sentence has more than two items or conditions.
- State the fact. Do not use marketing language. If two sentences say the same thing, keep one.

The names in the code, the standards and the user interface are technical nouns, so use them as they are: `frmsiz`, dependent substream, downmix. The operations of this subject are technical verbs: encode, decode, mux, demux, render, pan, quantize, stream, sign, build, link. Write the codecs as AC-3, E-AC-3 and AC-4, with the hyphen.

`python tools/checks/check_ste.py <page>` finds the errors that a program can measure. It does not contain the ASD-STE100 dictionary, which is ASD's copyright. You can get a copy of the standard from [asd-ste100.org](https://www.asd-ste100.org/).

The rules do not apply to `CHANGELOG.md`, to `docs/history.md`, to licence texts, or to quotations. The change to ASD-STE100 is not complete, so some pages still have the old style.

**Write for the reader.**

- The pages about Forge, Crucible and Hearth are for a person with technical knowledge who is not a developer. Explain each term of the subject on the page that uses it. Put a picture or an example near its description.
- The pages about the library, the build, the platforms and CI are for a developer who does not know this subject. This also applies to the `design/` records.

**Put information in one place.**

- README is the summary on GitHub. `docs/index.md` leads to the other pages.
- The index page of a product (`docs/*/index.md`) and `docs/library/capabilities.md` say **what a release contains today**. A usage page explains one task.
- A platform page gives the support and the evidence for an operating system or a device.
- `docs/concepts/` defines the terms of the subject.
- `docs/performance-quality.md` and its trend pages give the performance and the quality. Their scripts read data from the `quality-history` branch. Do not change the page paths, the element IDs or the data names, unless you also change the source of the data.
- `CHANGELOG.md` gives the changes for the user. **Do not edit it in a pull request.** Add one `changelog.d/<slug>.<type>.md` for each change ([`changelog.d/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/changelog.d/README.md)). The release puts them together.
- `ROADMAP.md` is the **status board** for work that is in progress, proposed, blocked or out of scope. Use names in plain English, and not new numbers (`EQ1`, `UX12`).
- The `design/` directory of a product has the detailed decisions. When the work is complete, add a changelog fragment, update the index page of the product, and shorten the row in the roadmap.

**Each product has the same structure.** `index.md` starts with the status: what is complete, what is not, and what ran on real hardware. The other pages have plain titles. For a new product, use [docs/crucible/design/promotion.md](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/crucible/design/promotion.md) and [docs/hearth/design/player-appliance.md](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/design/player-appliance.md) as examples.

**Discuss a large design in an issue or a pull request, and not in `docs/`.** `docs/` describes what exists. Write the page after the work is merged.

## Commits

**Never use a `Co-Authored-By` trailer.** This rule has no exceptions, and it applies to all tools.

Write in the subject line what the change does, and why if there is space. Use the existing log as an example:

```
cli: one command table, so an argv index cannot be quietly wrong
integration: drop the duplicate AC-3 channel map
```

If the change is about the standard, give the section in the body. If an oracle found the defect, give its name.

## Reporting a problem

Give the exact command, the result of the oracle, and the stream if you can. For a decode problem, give the name of the decoder. The decoder in this repository and FFmpeg refuse different things.
