# Live encode demo (WASM)

This page encodes a `.wav` file, or sound from your microphone, as AC-3 or E-AC-3 in your browser. It uses the encoder of `iclforge::ac3`, compiled to WebAssembly. This is the same C++ code as in `forge encode`. No server encodes the sound, and the page uploads nothing.

The page also measures the loudness and the true peak (BS.1770), and compares them with five delivery presets, as `forge qc` does.

<!-- Same iframe/link relative-path split as wasm-demo.md's own comment explains: the iframe src is
     raw HTML mkdocs passes through verbatim (relative to this page's own built URL,
     wasm-encode-demo/index.html), the link below is markdown mkdocs rewrites itself (relative to
     this source file's own location, docs/wasm-encode-demo.md). -->
<div style="border:1px solid var(--md-default-fg-color--lightest); border-radius:0.4em; overflow:hidden;">
  <iframe
    src="../assets/wasm-encode-demo/index.html"
    title="ICL Forge WASM encode demo"
    style="width:100%; height:900px; border:0; display:block;"
    loading="lazy">
  </iframe>
</div>

[Open the demo in its own tab](assets/wasm-encode-demo/index.html){ target="_blank" }

[Atmos object page](assets/wasm-encode-demo/atmos/index.html){ target="_blank" }: move audio objects in a room, and encode the result live as E-AC-3 + JOC.

## What this demonstrates

When you drop a `.wav` file, the page does these steps:

1. The browser converts the file to the selected sample rate (32, 44.1 or 48 kHz).
2. The page measures the loudness, and calculates the dialnorm from it.
3. The page encodes the file with that dialnorm in each frame.
4. The page compares the measurements with the five delivery presets of [`forge qc`](forge/cli/commands.md). A file that is too loud fails each preset.

**Channels.** Mono, stereo and 5.1 files encode as AC-3 or E-AC-3. The 7.1, 5.1.4 and 7.1.4 layouts (8, 10 and 12 channels) need E-AC-3, which codes them as a 5.1 bed and dependent substreams.

**Microphone.** "Record from microphone" uses the same encoder live. It first measures about 1.5 seconds of sound to get the dialnorm.

**Preview.** The page decodes the new stream with the module of the [decode demo](wasm-demo.md) and plays it. Thus you can listen to the encoded stream.

The page encodes AC-3 and E-AC-3 only. The AC-4 encoder is in a separate module, `iclforge_wasm_ac4`, and has no demo page ([AC-4 module](platforms/wasm.md#ac-4-module)).

## Third-party notices

This page loads the encode module and the decode module. Each contains **{fmt}** (version 12.2.0, from `cmake/Fmt.cmake`), which has the MIT licence. The text is in [`notices/licences/MIT-fmt.txt`](https://github.com/iainchesworthlabs/iclforge/blob/main/notices/licences/MIT-fmt.txt). Each module also contains the Emscripten runtime and its C++ standard library, each with its own licence.

The demo directory has no `NOTICES.txt` file, so this section gives the notices.

## Source and how it's built

- The page: [`apps/demos/wasm/encode/`](https://github.com/iainchesworthlabs/iclforge/tree/main/apps/demos/wasm/encode)
- The module: [`apps/demos/wasm/encoder_bindings.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/demos/wasm/encoder_bindings.cpp)

[WebAssembly](platforms/wasm.md#encode-module) has the size and the speed of the module. CI builds this demo and the [decode demo](wasm-demo.md) from source for each deployment from `main` ([Release / CI](platforms/wasm.md#release-ci)).
