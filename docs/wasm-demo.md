# Live decode demo (WASM)

This page decodes an E-AC-3 stream in your browser. It uses the decoder of `iclforge::ac3`, compiled to WebAssembly. This is the same C++ code as in `forge decode`. No server decodes the stream, and the page uploads nothing.

<!-- The iframe src below is raw HTML (md_in_html), which mkdocs passes through
     verbatim rather than rewriting the way it rewrites real markdown links -
     it has to be relative to this PAGE's own built URL (wasm-demo/index.html,
     directory URLs are on), hence "../". The markdown link further down is
     the opposite case: mkdocs rewrites markdown-syntax links itself, relative
     to this SOURCE file's own location (docs/wasm-demo.md, at the docs root),
     so it does NOT get a "../" even though it points at the same target. -->
<div style="border:1px solid var(--md-default-fg-color--lightest); border-radius:0.4em; overflow:hidden;">
  <iframe
    src="../assets/wasm-decode-demo/index.html"
    title="ICL Forge WASM decode demo"
    style="width:100%; height:1300px; border:0; display:block;"
    loading="lazy">
  </iframe>
</div>

[Open the demo in its own tab](assets/wasm-decode-demo/index.html){ target="_blank" }

## What this demonstrates

- **Speaker rings.** They show the energy of each bed channel. The solid ring is at ear level, and the dashed ring is the ceiling.
- **Room view.** For an Atmos stream, it shows the decoded position (OAMD) of each object from above and from the side.
- **Solo object.** This control plays the audio of one object, from the JOC data in the stream.

To decode another file, drop an `.ac3`, `.ec3` or `.eac3` file on the page. A stream without Atmos has no objects.

The page decodes AC-3 and E-AC-3 only. The AC-4 decoder is a separate module, `iclforge_wasm_ac4`, and has no demo page ([AC-4 module](platforms/wasm.md#ac-4-module)).

## Sing along (karaoke streams)

A karaoke stream (Annex C) has a guide melody in the centre channel, and the vocals in the surround channels. `examples/karaoke/` in the repository has two examples. When you open such a stream, the page shows a **Microphone** card. The card shows how near your pitch is to the tune:

- **The tune** comes from the guide melody. The page draws it as a ribbon of notes, with your voice as a line above it.
- **The microphone is off until you set it to on.** The browser asks for your permission. The page records nothing and sends nothing.
- **The score needs headphones.** Without headphones, the microphone also hears the music, and the score is too high. Thus the page shows a score only after you say that you wear headphones.
- **The score is the part of the time when your pitch is within a semitone of the tune, in any octave.** It does not include timing, words or feeling.
- **Each line gets a mark**: three dots and a percentage, or "not sung". A line without notes has no mark.
- **The delay slider** corrects the latency of the microphone. **The timing slider** moves your timing.

The page uses `libs/pitch`, the same library as Hearth, so the scores have the same meaning. [Microphone in the decode demo](platforms/wasm.md#microphone-in-the-decode-demo) describes the design and the tests.

## Third-party notices

The module on this page contains **{fmt}** (version 12.2.0, from `cmake/Fmt.cmake`), which has the MIT licence. The text is in [`notices/licences/MIT-fmt.txt`](https://github.com/iainchesworthlabs/iclforge/blob/main/notices/licences/MIT-fmt.txt). The module also contains the Emscripten runtime and its C++ standard library, each with its own licence.

The demo directory has no `NOTICES.txt` file, so this section gives the notices.

## Source and how it's built

The source is in [`apps/demos/wasm/`](https://github.com/iainchesworthlabs/iclforge/tree/main/apps/demos/wasm). [WebAssembly](platforms/wasm.md) describes the build and the toolchain. CI builds this demo from source for each deployment from `main` ([Release / CI](platforms/wasm.md#release-ci)).

This page uses the `iclforge-wasm-decoder` package ([`bindings/js/`](https://github.com/iainchesworthlabs/iclforge/tree/main/bindings/js)). The decode, the §7.8 fold and the AudioWorklet pipeline all come from it.

**`iclforge-wasm-decoder` is not in npm.** [Publishing](platforms/wasm.md#publishing) gives the two items that must be complete first. To use the package, build it from source:

1. Clone the repository.
2. Run `cd bindings/js && npm ci && npm run build`.
3. Use `bindings/js/dist/` in your project.
4. Build the decoder module from `apps/demos/wasm/` ([WebAssembly](platforms/wasm.md#build-and-run)). The package contains no `.wasm` file.

`decodeFile()` and `PushDecoder` take the module as their first argument, and `IclForgeDecoderNode` takes a `wasmGlueUrl`. The [README](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/js/README.md) has the API.

The package exists because a browser cannot always decode E-AC-3. For example, [Chrome reports a decoder error](https://github.com/videojs/http-streaming/issues/1297) for an E-AC-3 track in an MPD file.
