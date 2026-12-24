# Live AC-4 demo (WASM)

This page encodes and decodes AC-4 in your browser. It uses `iclforge::ac4`, compiled to WebAssembly. This is the same C++ code as in `forge`. No server does the work, and the page uploads nothing.

<!-- The iframe and the link are raw HTML, which mkdocs passes through as written, so both are relative to
     this page's own built URL (wasm-ac4-demo/index.html). The link is not markdown because the tree has
     no copy of this demo for mkdocs --strict to find: docs.yml builds it into docs/assets/. -->
<div style="border:1px solid var(--md-default-fg-color--lightest); border-radius:0.4em; overflow:hidden;">
  <iframe
    src="../assets/wasm-ac4-demo/index.html"
    title="ICL Forge WASM AC-4 demo"
    style="width:100%; height:900px; border:0; display:block;"
    loading="lazy">
  </iframe>
</div>

<a href="../assets/wasm-ac4-demo/index.html" target="_blank">Open the demo in its own tab</a>

## What this demonstrates

**Encode the example.** The page makes four parts from plain tones: a stereo music bed, two dialogues and an audio description. It encodes them as four substreams in one stream. Each presentation of the stream names the substreams that a player mixes. The player can thus change the language, or add the description, and the stream stays the same.

**Encode a file.** Drop a mono, stereo or 5.1 `.wav` file on the page. The browser converts it to 48 kHz, and the page encodes it at the bit rate that you select.

**Play a file.** Drop an `.ac4` file on the page. The page shows the presentations of the stream, and tells you which of them the decoder can play.

**Settings of the decoder.** You can select the presentation, a stereo, 5.1 or mono output, the DRC mode and the gain of the dialogue. The stream sets the maximum of this gain.

The page does not encode objects. The module can do that, and [WebAssembly](platforms/wasm.md#ac-4-module) describes it.

## Third-party notices

The module contains the Emscripten runtime and its C and C++ standard libraries, each with its own licence.

## Source and how it's built

- The page: [`apps/demos/wasm/ac4/`](https://github.com/iainchesworthlabs/iclforge/tree/main/apps/demos/wasm/ac4)
- The module: [`apps/demos/wasm/ac4_bindings.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/demos/wasm/ac4_bindings.cpp)

CI builds this demo from source for each deployment from `main`. The repository has no copy of the built demo, so a local `mkdocs serve` shows an empty frame until you [build it](platforms/wasm.md#build-and-run).
