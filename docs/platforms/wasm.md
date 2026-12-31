# WebAssembly (browser demos and package)

ICL Forge compiles to WebAssembly (WASM) and runs in a browser. There are six parts:

| Part | Source | Function |
|---|---|---|
| Decode demo | `apps/demos/wasm/` | A static page that decodes an AC-3 or E-AC-3 file and plays it. It shows the energy of each channel and the position of each Atmos object. You can listen to one object alone. [Live decode demo](../wasm-demo.md) |
| Encode demo | `apps/demos/wasm/encode/` | A static page that encodes a `.wav` file or the microphone as AC-3 or E-AC-3. It measures the loudness, and plays the result through the decode module. [Live encode demo](../wasm-encode-demo.md) |
| Atmos page | `apps/demos/wasm/atmos/` | You move audio objects in a room while the page encodes. Each movement becomes an OAMD position in an E-AC-3 + JOC stream |
| npm package | [`bindings/js/`](https://github.com/iainchesworthlabs/iclforge/tree/main/bindings/js) | `iclforge-wasm-decoder`: a frame API, a real-time AudioWorklet pipeline and an hls.js/MSE bridge. It is **not published** ([Publishing](#publishing)) |
| AC-4 demo | `apps/demos/wasm/ac4/` | A static page that encodes a `.wav` file or an example as AC-4, and plays the presentation that you select. [Live AC-4 demo](../wasm-ac4-demo.md) |
| TrueHD demo | `apps/demos/wasm/truehd/` | A static page that encodes a `.wav` file as TrueHD and compares each sample. It also plays TrueHD and MLP. [Live TrueHD demo](../wasm-truehd-demo.md) |

The package exists because a browser cannot always decode E-AC-3. For example, [Chrome reports a decoder error](https://github.com/videojs/http-streaming/issues/1297) for an E-AC-3 track in an MPD file.

The demos show that the codec operates correctly in a browser. They are not general-purpose tools. [bindings/js/README.md](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/js/README.md) has the API of the package. For the core library and the desktop platforms, see [Building from source](../building.md).

## Status

| | |
|---|---|
| Decode demo | [Published](../wasm-demo.md) |
| Encode demo and Atmos page | [Published](../wasm-encode-demo.md) |
| AC-4 demo | [Published](../wasm-ac4-demo.md) |
| TrueHD demo | [Published](../wasm-truehd-demo.md) |
| `iclforge-wasm-decoder` npm package | **Not in npm.** It is ready to publish, and contains the compiled modules. Build it from `bindings/js/` |
| AC-3 module | Encodes AC-3 and E-AC-3 to 5.1, and changes the metadata of a stream. CI runs the compiled module in Node |
| AC-4 module | Decodes and encodes AC-4, with objects, substreams and presentations. CI runs the compiled module in Node and in Chromium |
| TrueHD module | Decodes, probes, scans and encodes TrueHD and MLP, with Atmos objects. Changes the metadata of TrueHD. CI runs the compiled module in Node and in Chromium, and compares the decoded samples with FFmpeg |
| Correctness | CI checks properties of the streams and measurements of known signals. It does not compare the samples of the WASM decoder with the samples of the native decoder |
| Hardware | Not applicable, because the target is the browser |

--8<-- "docs-snippets/generated/platform-browser.md"

## Size and speed

These figures are from 31 December 2026, with Emscripten 7.0.5.

**Size.** A browser gets the gzip size:

| Module | Raw | gzip |
|---|---|---|
| Decode | 781 KiB | 317 KiB |
| Encode | 713 KiB | 272 KiB |
| AC-4 | 1,952 KiB | 698 KiB |
| TrueHD | 549 KiB | 208 KiB |

`tools/ci/check_download_sizes.py` contains a limit for each module. The `build-wasm` job fails if a module is larger than its limit.

**Speed.** This is one thread in Node 22 (V8, as in Chromium), on a 2.3 GHz server processor, against real time:

| Format | Encode | Decode |
|---|---|---|
| AC-3 5.1 | 97 times | 270 times |
| E-AC-3 5.1 | 79 times | 290 times |
| E-AC-3 with 4 Atmos objects | 52 times | 94 times |
| AC-4 5.1, 448 kbit/s | 29 times | 85 times |
| AC-4 5.1, 128 kbit/s | 25 times | 81 times |
| AC-4 5.1.4, 256 kbit/s | 13 times | 45 times |
| AC-4 with 16 objects, 512 kbit/s | 4 times | 27 times |
| TrueHD 5.1, 48 kHz | 17 times | 174 times |
| TrueHD 5.1, 96 kHz | 6 times | 92 times |

To measure again, build the target `iclforge_wasm_bench`, and run it in Node:

```bash
cmake --build build/config-wasm-emscripten --target iclforge_wasm_bench
node build/config-wasm-emscripten/bin/wasm_bench/iclforge_bench.js
```

**No WASM SIMD.** The modules do not use it. In a test, SIMD made the Atmos decode 38% faster and the AC-4 5.1 decode 24% faster. The AC-3 and E-AC-3 encoders became 5% to 24% faster.

But SIMD made the TrueHD decode 20% to 38% slower. A browser without SIMD (for example, Safari before 16.4) cannot load such a module at all. All the formats are faster than real time without it.

## Encode module

`apps/demos/wasm/encoder_bindings.cpp` contains the AC-3 encoder, the E-AC-3 encoder, the Atmos/JOC encoder and the loudness meter in one module.

**Speed.** The encoders do not need `pthreads` or `SharedArrayBuffer` ([Size and speed](#size-and-speed)). They have sufficient speed for a slower mobile processor, and for the microphone.

**Loudness.** The page uses `iclforge::ac3::meta::LoudnessMeter` and `evaluate_qc_gate`, the same functions as `forge qc`. The integrated loudness is for the full programme, so the pass or fail result is available only at the end. `momentaryLkfs()` and `shortTermLkfs()` give live values.

## AC-3 module

`apps/demos/wasm/ac3_bindings.cpp` makes the module `iclforge_wasm_ac3` (`iclforge_ac3.js` and `.wasm`, `createIclForgeAc3Module`), for the package. It has no demo page. It contains the two frame encoders, with all their metadata, the variable bit rate and the short frames of E-AC-3. It also contains `read_frame_metadata`, `edit_stream_metadata` and `insert_stream_metadata`.

The wide layouts and the Atmos encoder are only in the encode module. That module has an interface for its pages, and the package does not contain it.

The package exports the wrapper `bindings/js/src/ac3.ts` as `./ac3`. The `build-wasm` job builds the module into `bin/wasm_ac3_module/`. `bindings/js/tests/ac3.test.js` tests the wrapper with a test double. `ac3-wasm.test.js` runs the compiled module, if `ICLFORGE_AC3_WASM` gives its path.

## Microphone in the decode demo

If the stream is a karaoke stream, the decode demo shows a **Microphone** card. The card compares the pitch of a singer with the tune. It uses `libs/pitch`, the same library as the microphone of Hearth.

| Piece | Where | Function |
|---|---|---|
| `PitchTracker` | `pitch_bindings.cpp` | The McLeod pitch tracker. It gives a frame (centre sample, Hz, clarity, level) each 10 ms |
| `ReferenceBuilder`, `ReferenceContour` | `pitch_bindings.cpp` | The tune, from one channel, as a line and as notes |
| `PitchScorer` | `pitch_bindings.cpp` | The part of the time when the voice is near the tune, in any octave. It scores one line or all lines, and tells if the voice is early or late |
| `MicrophoneSession`, `readReference` | `mic.js` | `getUserMedia`, the capture worklet, the time of each frame, the headphones question and the summary |
| The card | `index.html`, `demo.js` | The button, the meter, the ribbon and the score |

**The mark of a line.** After each line, the lyric view shows three dots and a percentage (`●●○ 62 %`):

- Three dots are for 75 % and more, two dots for 45 % and more, and one dot for less. Hearth uses the same limits.
- "Not sung" is for a line where there was a voice for less than one fifth of the time of its notes.
- A line with no notes in the tune has no mark.
- There are no marks if the microphone is off, or if the person did not answer the headphones question.

`MicrophoneSession.lineResult(startMs, endMs)` gives the result of a line.

**The channel of the tune.** The page uses the guide melody (M) if the stream has a centre channel (Annex C, Table C.2.1). If not, it uses the first vocal. A stream with neither shows the pitch and no score.

**The time of a voice frame.** Playback and the microphone use the same `AudioContext`, so they have the same clock:

```
item ms = (frame time − input latency − output latency − playback start) × 1000 + the person's timing
```

- The input latency is the `latency` setting of the track, if the browser gives it. If not, the person sets it with the slider.
- The output latency is `AudioContext.outputLatency`, or `baseLatency` if the first is not available.
- If the worklet misses some samples, the tracker starts again after the gap.
- The page does not score during a pause.

**The tests** (`apps/demos/wasm/tests/microphone.spec.js`) use the test device of Chromium, not a microphone. They make sure of these rules:

- The page asks for the microphone only when the person presses the button. It asks for echo cancellation, and for no noise suppression and no gain control.
- There is no score before the person answers the headphones question.
- The page sends nothing. The test fails for each request that is not a GET of a file of the page.
- When the person closes the microphone, each track ends.
- If a step of the start fails, the tracks that are open end also.
- If another stream loads while the browser waits for the permission, the page cancels the request.

Other tests use synthetic voices. They check the tracker at 44.1, 48 and 96 kHz, the notes of the tune and the octave rule. They also check the time of a frame, a gap in the samples, and each type of line mark.

**Not covered:**

- There is no recorded test with a real microphone in a room.
- The tests use Chromium only, not Firefox or Safari.
- Browsers give different latency values, or none, so the delay slider can be necessary.
- The page cannot record. Hearth can.

The page reads the tune on its main thread, in parts of two seconds.

## AC-4 module

`apps/demos/wasm/ac4_bindings.cpp` makes the module `iclforge_wasm_ac4` (`iclforge_ac4.js` and `.wasm`, `createIclForgeAc4Module`). It contains `iclforge::ac4::Decoder` and `iclforge::ac4::Encoder` in one module, because the two share most of their code.

**Encoder.** It has all the configuration of the C++ encoder ([Encoding a stream](../library/ac4.md#encoding-a-stream)): the channels, the metadata, the substreams, the presentations and one object substream.

- The constructor of `Ac4Encoder` takes one JS object with the options. The names are those of the C++ fields in camel case. If a field is missing, the C++ default applies.
- If the configuration is not permitted, there is no encoder, and `constructionError` gives the rule. The limits are 1 to 64 objects, a maximum of one LFE object, `frameRateIndex` 13, and 1 to 11 signals in an A-JOC downmix.
- `encode()` takes the PCM and the changes to the object metadata (`{object, sample, rampSamples, properties}`).
- `encodeDialogue()` takes the PCM and the dialogue in it, if the dialogue enhancement uses a separate signal.

**Decoder.** It gives the properties of each object, with the updates in the frame. The order is the LFE first, then the bed objects, and then the dynamic objects.

**Files.** `syncFrame()` puts a raw frame into a sync frame, and `scanSyncFrames()` finds the frames of an `.ac4` file.

**The JS wrapper** is `bindings/js/src/ac4.ts`, with the classes `Ac4Decoder` and `Ac4Encoder`. The package exports it as `./ac4` (`import { Ac4Encoder } from "iclforge-wasm-decoder/ac4"`). It does not use a Worker. The module also runs in Node.

**Build and tests.** `ICLFORGE_BUILD_AC4` controls the module, and is on by default. The `build-wasm` job builds it into `bin/wasm_ac4_demo/`. There are three tests:

- `bindings/js/tests/ac4.test.js` tests the wrapper in Node with a test double for the module.
- `bindings/js/tests/ac4-wasm.test.js` runs the compiled module, if `ICLFORGE_AC4_WASM` gives its path. It encodes the metadata, the substreams, the presentations and a separate dialogue signal, and decodes the result.
- `apps/demos/wasm/tests/ac4.spec.js` uses the demo page in Chromium.

## TrueHD module

`apps/demos/wasm/truehd_bindings.cpp` makes the module `iclforge_wasm_truehd` (`iclforge_truehd.js` and `.wasm`, `createIclForgeTruehdModule`). It contains these functions of `iclforge::truehd`:

- `probe_stream`
- `ElementaryReader`, which divides a stream into access units
- `scan_stream`, which gives the length of a stream and the points where a decoder can start
- `Decoder`
- `Encoder`, with the same options as the [C API](../library/c-api.md#truehd-encoding), and the placements of the objects
- `edit_channel_meaning`, which changes the metadata of a complete stream.

It is a separate module, so a page that plays AC-3 does not load it. The Python and Rust bindings have the same functions.

The module also runs in Node (`-sENVIRONMENT=web,node`), so that a test can run it. If a call fails, it returns `{ error, message, detail }`, and `bindings/js/src/truehd.ts` changes that into a `TruehdError` or a `TruehdEncodeError` with the error type of the library. All results are copies, so a decoded unit stays valid after the next call.

The package exports the wrapper as `./truehd`. `ICLFORGE_BUILD_TRUEHD` controls the module, and is on by default. The `build-wasm` job builds it into `bin/wasm_truehd_demo/`. There are three tests:

- `bindings/js/tests/truehd.test.js` tests the wrapper with a test double.
- `bindings/js/tests/truehd-wasm.test.js` runs the compiled module, if `ICLFORGE_TRUEHD_WASM` gives its path. Each file in `testdata/truehd` must decode to the SHA-256 of the strict FFmpeg decode. The test also checks the probe, the scan, a start in the middle of a stream, and a damaged unit. It encodes the fixtures again, and the decoded samples must be equal to the source.
- `apps/demos/wasm/tests/truehd.spec.js` uses the demo page in Chromium.

## Build and run

There are two builds. Emscripten makes the modules, and npm makes the JS and TS files that the pages import.

1. Put an [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) on `PATH` (`source <emsdk>/emsdk_env.sh`, or `emsdk_env.bat` or `.ps1`).
2. Build the modules:

```bash
cmake --preset config-wasm-emscripten
cmake --build build/config-wasm-emscripten
```

3. Build `bindings/js/`, and copy it to the demos that use it. The `build-wasm` job in `.github/workflows/_build.yml` does the same:

```bash
cd bindings/js && npm ci && npm run build && cd ../..
for demo in decode ac4 truehd; do
  mkdir -p build/config-wasm-emscripten/bin/wasm_${demo}_demo/package
  cp -r bindings/js/dist/. build/config-wasm-emscripten/bin/wasm_${demo}_demo/package/
done
```

4. Start a web server:

```bash
cd build/config-wasm-emscripten/bin/wasm_decode_demo   # or .../wasm_encode_demo, wasm_ac4_demo, wasm_truehd_demo
python3 -m http.server 8000   # fetch()/WASM streaming need http(s), not file://
```

5. Open `http://localhost:8000/`.

Each demo directory is complete, so you can serve it alone. `wasm_encode_demo/` has its own copy of the decode module.

**The real-time section of the decode demo** uses `SharedArrayBuffer`. For that, the server must send the headers `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`. `python3 -m http.server` does not send them, so that section stays off. All other parts operate. `apps/demos/wasm/tests/serve.js` is a small Node server that sends the headers.

## What's reused, what's new

**The library.** The demos link `iclforge::ac3` with no change, as any other program does. `apps/demos/wasm/` is a usual CMake directory, which the build includes when `EMSCRIPTEN` is set. There is no WASM backend for `iclforge::audio`, because the page plays sound through the Web Audio API.

**The decode module** (`decoder_bindings.cpp`) has two main items:

- `scanStream()` gives the type of a stream. It calls `iclforge::ac3::io::scan`.
- `PushDecoder` contains one `iclforge::ac3::Eac3Decoder`, which decodes AC-3 and E-AC-3. It allocates its buffers one time, at the start. It can also give a stereo fold from `iclforge::ac3::OutputStage`, together with the coded channels.

**Karaoke.** `PushDecoder` has two options for the karaoke output of Annex C (`OutputConfig::karaoke` and `karaoke_vocals`). It finds a karaoke stream from the header of the syncframe, and gives `karaoke` in each result. The page then shows a vocals control. The as-coded output has three channels (four with an LFE), and the stereo output is the 2/0 output of Annex C.

**Words.** `lyrics_bindings.cpp` puts the lyrics reader of Hearth, Crucible and the sink firmware (`libs/lyrics`) into the decode module. `parseLyrics(bytes, durationMs)` gives a `LyricsDocument`:

- `describe()` gives the lines and the words.
- `position(ms, delayMs)` and `wordState(line, word, ms)` give the current word.

The **Words** panel of the page opens an LRC, SubRip, ASS or MIDI karaoke file. It shows the current line and word and the names of the singers, and has a delay slider.

**The package** (`bindings/js/`) has these files:

| File | Function |
|---|---|
| `push-decoder.ts` | The typed wrapper of the decode module |
| `decode-file.ts` | Decodes a full file. It keeps the channels, the energy, and the positions and the audio of the objects |
| `ring-buffer.ts`, `decoder-worker.ts`, `worklet-processor.ts`, `decoder-node.ts` | The real-time pipeline. A Worker decodes, and the audio thread only reads a `SharedArrayBuffer` ring |
| `fmp4.ts`, `hls-bridge.ts` | The hls.js/MSE bridge |

The package also contains the compiled decode, AC-3, AC-4 and TrueHD modules, in `wasm/`, with the licences of the parts in them. `npm run embed-wasm` copies them from a build. The repository does not contain them. Each API takes the factory function of a module, or a URL to it, so the user decides where to host the module.

**The decode page** (`index.html`, `demo.js`) uses the package, and has no decode code of its own. Its room view shows each JOC output, as `iclforge::objects::oba::describe_objects()` describes it. A dynamic object has its own position, size and gain. A bed channel has the position of its speaker, and its label is on the button that plays it alone.

**The encode page** (`encode/index.html`, `encode/app.js`) works in this sequence:

1. The browser converts the file to the selected sample rate.
2. The page puts the channels of a mono, stereo or 5.1 file in the AC-3 order (Table 5.8). For 7.1, 5.1.4 and 7.1.4, `iclforge::ac3::plan::route` and `render` place the channels, as in `forge`.
3. The page measures the full programme, and calculates the `dialnorm` (§5.4.2.8) from the integrated loudness.
4. It encodes the programme with that `dialnorm`.

For the microphone, the page first measures about 1.5 s of sound to get the `dialnorm`. It then encodes that sound also, so nothing is lost.

**The AC-4 and TrueHD pages** (`ac4/`, `truehd/`) use the package, as the decode page does. They share `common/page.css` and `common/page.js`, which have the file selection, the playback and the WAV files.

**The Atmos page** (`apps/demos/wasm/atmos/`) is in a directory of the encode demo, and uses the same modules. It sends one set of object positions to `AtmosBedEncoder` for each frame of 1,536 samples, in real time.

**Committed copies.** `docs/assets/wasm-decode-demo/` and `docs/assets/wasm-encode-demo/` contain committed copies of the modules and the package. Only the docs deployment builds them again, so a local `mkdocs serve` can show older modules. When you refresh one of the copies, refresh all of them at the same time. The AC-4 and TrueHD demos have no committed copy.

## Toolchain

This preset does not use vcpkg. The three third-party libraries are {fmt}, nlohmann/json and fast_float. They are header-only, and CMake gets their source with `FetchContent` (`cmake/Fmt.cmake`, `cmake/NlohmannJson.cmake`, `cmake/FastFloat.cmake`). The toolchain file `cmake/toolchains/wasm.emscripten.toolchain.cmake` uses the `Emscripten.cmake` file of the SDK.

The tests used **Emscripten 6.0.6**, and the figures above used 7.0.5. The toolchain file does not pin a version, and uses the SDK in `$EMSDK`. CI uses the default version of the `setup-emscripten` action from icl-common-infra.

## Publishing

`iclforge-wasm-decoder` is **not in npm**. CI builds and tests the package, runs `npm pack`, and uploads the result as an Actions artefact. It does this each night, and after a merge to `main` that changes `bindings/js/`.

The package is ready to publish. `npm run check-package` packs it, installs it in an empty project and runs its modules there. CI does this in the `build-wasm` job, and `npm publish` does it first.

To use the package now, build it from source ([Install](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/js/README.md#install)). If you only want to see the decoder, use the [live decode demo](../wasm-demo.md).

These two items must be complete before a release can publish the package:

1. A person must set up the trusted publisher on npmjs.com ([Publishing to npm](../releasing.md#publishing-to-npm)).
2. The `publish` job must accept a tag. Now it runs only on a manual `workflow_dispatch` against a `v*` tag. Thus a release cannot make a new public package by accident. First make sure that a manual run works. Then remove `github.event_name == 'workflow_dispatch'` from the `if:` of the job.

The package gets its version from the release tag, the same as the `iclforge` package on PyPI. `package.json` has the placeholder `0.0.0-dev`, and `npm.yml` replaces it.

## Release / CI

**The `build-wasm` job** (`.github/workflows/_build.yml`) runs each night, and after a merge that changes `apps/demos/wasm/` or `bindings/js/`. First it builds and tests `bindings/js/`. Then it builds the modules and runs the browser tests.

**The published demos come from current source.** The `site` job of `.github/workflows/docs.yml` runs on a push to `main`. It builds `apps/demos/wasm/`, and puts the four demos in `docs/assets/` before it publishes the site. The two jobs use the same Emscripten version.

**The committed copies** of the decode and encode demos let you build the site without Emscripten. The `build` job of `docs.yml` runs for each pull request that changes the docs or the WASM source. It compares the page files with their originals in `apps/demos/wasm/`:

- `index.html`, `demo.js`, the favicon files and `assets/demo.ec3` of the decode demo
- `encode/index.html`, `encode/app.js` and the favicon files of the encode demo
- `index.html` and `app.js` of the Atmos page.

It does not compare the `.js` and `.wasm` files that Emscripten makes. There is no committed copy of the AC-4 and TrueHD demos.

`docs.yml` also starts on a change of `apps/demos/wasm/**`, `CMakeLists.txt`, `CMakePresets.json`, the WASM toolchain file or `docs.yml`.

## What has and has not been verified

**Automatic tests in CI.** `apps/demos/wasm/tests/` has browser tests for headless Chromium (Playwright). `build-wasm` runs them:

| Test | What it checks |
|---|---|
| `decode.spec.js` | The decode of the supplied file: `48000 Hz, 6 channels, 3 Atmos objects, 8.0s`. An object has different positions in the first and last frame. The AudioWorklet pipeline gives sound |
| `encode.spec.js` | The encode of a 997 Hz tone. The true peak and each loudness result agree with the known signal, and the decode module reads the stream |
| `ac4.spec.js` | The encode of the example and of a 5.1 file. Each presentation has the tones of its own parts, and no others |
| `truehd.spec.js` | The encode of the example and of a file, with the same samples after the decode. The committed TrueHD and MLP streams, and a damaged one |
| `microphone.spec.js` | The pitch functions and the microphone card, with the test device of Chromium |

The Node tests of `bindings/js/` check the fMP4 reader against a file from FFmpeg, the ring buffer, and the `MediaSource` part of the bridge.

**Manual tests in a browser.** These items were checked by a person, and have no automatic test:

- playback in the decode page, the speaker rings, the room view and the seek bar
- "Solo object N": the sound is the audio of that object, and is different from the bed and the other objects
- the drop zone and the download button of the encode page
- mono and 5.1 WAV files. CI checks stereo and 7.1.4.

!!! warning "Not yet verified"
    - There is no recorded build on macOS.
    - There is no recorded test with a real microphone.
    - The movement of an object with the pointer on the Atmos page has only a manual test. CI uses the automatic orbit.
    - **The hls.js/MSE bridge** (`bindings/js/src/hls-bridge.ts`) has unit tests for its parts. There is no recorded test with a real hls.js player and an E-AC-3 stream ([README](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/js/README.md#whats-verified)).
    - **A hidden tab.** The real-time section of the decode demo uses `setTimeout` to supply data. Chrome slows that timer in a hidden tab, and the page can then show "buffer underrun". Only the demo has this limit, not the AudioWorklet pipeline.
