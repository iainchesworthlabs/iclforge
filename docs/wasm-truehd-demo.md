# Live TrueHD demo (WASM)

This page encodes TrueHD, and decodes TrueHD and MLP, in your browser. It uses `iclforge::truehd`, compiled to WebAssembly. This is the same C++ code as in `forge`. No server does the work, and the page uploads nothing.

<!-- Raw HTML for the link as well as the iframe: see the comment in wasm-ac4-demo.md. -->
<div style="border:1px solid var(--md-default-fg-color--lightest); border-radius:0.4em; overflow:hidden;">
  <iframe
    src="../assets/wasm-truehd-demo/index.html"
    title="ICL Forge WASM TrueHD demo"
    style="width:100%; height:900px; border:0; display:block;"
    loading="lazy">
  </iframe>
</div>

<a href="../assets/wasm-truehd-demo/index.html" target="_blank">Open the demo in its own tab</a>

## What this demonstrates

**Encode a file.** Drop a `.wav` file on the page, or use the example. The page encodes the file, decodes the result, and compares each sample with the source. The codec is lossless, so all the samples must be equal. The table shows the size of the stream and of the PCM.

**Play a file.** Drop a `.thd` or `.mlp` file on the page. The page shows the sample rate, the presentations and the length, and the result of the checks in the stream.

**Presentations.** A 5.1 or 7.1 stream also has smaller presentations for players with fewer channels. By default, each is a downmix of the full mix. If you clear the checkbox, each has only the first channels of the source.

**Playback.** A browser plays a maximum of 5.1. For a 7.1 presentation, the page plays the 5.1 presentation of the stream. The 24-bit WAV file has all the channels.

The page does not encode Atmos objects, because the module does not have that function.

## Third-party notices

The module contains the Emscripten runtime and its C and C++ standard libraries, each with its own licence.

## Source and how it's built

- The page: [`apps/demos/wasm/truehd/`](https://github.com/iainchesworthlabs/iclforge/tree/main/apps/demos/wasm/truehd)
- The module: [`apps/demos/wasm/truehd_bindings.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/demos/wasm/truehd_bindings.cpp)

CI builds this demo from source for each deployment from `main`. The repository has no copy of the built demo, so a local `mkdocs serve` shows an empty frame until you [build it](platforms/wasm.md#build-and-run).
