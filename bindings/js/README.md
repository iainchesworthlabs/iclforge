# iclforge-wasm-decoder

This package decodes AC-3 and E-AC-3 (Dolby Digital and Dolby Digital Plus) in the browser. It uses [`iclforge::ac3`](https://github.com/iainchesworthlabs/iclforge) in WebAssembly. It exists because a browser cannot always decode E-AC-3. For example, [Chrome reports a decoder error](https://github.com/videojs/http-streaming/issues/1297) for an E-AC-3 track in an MPD file.

| Export | Content |
|---|---|
| `PushDecoder` | It decodes one frame at a time, without memory allocations in the C++ code. |
| `IclForgeDecoderNode` | An `AudioWorkletNode`. A Worker decodes the audio, and the audio thread only reads it from a `SharedArrayBuffer`. |
| `decodeFile` | It decodes a complete file. |
| `attachHlsAudioBridge` | A connection to hls.js, for browsers that cannot decode E-AC-3 |
| `iclforge-wasm-decoder/ac3` | An AC-3 and E-AC-3 encoder, and changes to the metadata of a stream ([Encode AC-3 and E-AC-3](#encode-ac-3-and-e-ac-3)) |
| `iclforge-wasm-decoder/ac4` | An AC-4 decoder and encoder ([AC-4](#ac-4)) |
| `iclforge-wasm-decoder/truehd` | A TrueHD and MLP decoder and encoder, with Atmos objects ([TrueHD and MLP](#truehd-and-mlp)) |

The output has all the channels, or the downmix of §7.8 (Lo/Ro, Lt/Rt or mono). The downmix is that of the library, `iclforge::ac3::OutputStage`.

The package contains the compiled modules `iclforge_decode`, `iclforge_ac3`, `iclforge_ac4` and `iclforge_truehd`, in its directory `wasm/`. Each module is a `.js` file and a `.wasm` file, and the package exports them as `iclforge-wasm-decoder/wasm/*`. Put the two files of a module in one directory on your own server. Each function here gets the factory of a module, or the URL of its `.js` file, as an argument.

## Install

The package is not in the npm registry. Build it from the repository, with an active [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html):

```bash
git clone https://github.com/iainchesworthlabs/iclforge
cd iclforge
cmake --preset config-wasm-emscripten
cmake --build build/config-wasm-emscripten
cd bindings/js
npm ci                  # TypeScript is the only dependency
npm run build           # compiles src/ to dist/
npm run embed-wasm -- ../../build/config-wasm-emscripten/bin   # copies the modules to wasm/
npm test                # optional: the unit tests, under the coverage floors listed below
npm run check-package   # optional: packs it, installs it in an empty project and runs it
```

Then, in your own project:

```bash
npm install /path/to/iclforge/bindings/js
```

## Loading the WASM module

Copy `iclforge_decode.js` and `iclforge_decode.wasm` from `node_modules/iclforge-wasm-decoder/wasm/` to your site. Load the first file as a classic script. It defines the global function `createIclForgeModule`.

```html
<script src="/path/to/iclforge_decode.js"></script>
```

```ts
const module = await createIclForgeModule();
```

## Whole-file decode

Use this for a complete file in memory, for example to go to a random position or to play one object:

```ts
import { decodeFile, DownmixTarget } from "iclforge-wasm-decoder";

const bytes = new Uint8Array(await (await fetch("clip.ec3")).arrayBuffer());
const program = decodeFile(module, bytes, {
  fold: { target: DownmixTarget.LoRo, applyDialnorm: true },
});
// program.channels: Float32Array[] (coded/rendered channels)
// program.fold: Float32Array[] (the §7.8 fold you asked for, e.g. 2ch Lo/Ro)
// program.objectPositions / program.objectAudio: OAMD positions and JOC-reconstructed audio,
// present if the stream carries Atmos objects
```

### Karaoke streams

A stream with `bsmod` 7 and a layout wider than mono is a karaoke stream (ETSI TS 102 366, Annex C). An E-AC-3 stream must also have only one independent substream. L and R have the backing, the centre has the melody guide, and the surrounds have one or two vocals.

`FoldOptions` selects the reproduction. `program.karaoke`, and `outcome.karaoke` for each frame, tells you if the stream is karaoke.

```ts
import { decodeFile, DownmixTarget, KaraokeReproduction, KaraokeVocals } from "iclforge-wasm-decoder";

// L, C and R (and the LFE): the melody in the centre, the vocals at the stream's own level.
const three = decodeFile(module, bytes, {
  fold: { target: DownmixTarget.AsCoded, karaoke: KaraokeReproduction.Aware },
});
// Stereo with only the first vocal heard: a stereo fold is Annex C's own 2/0 reproduction.
const lead = decodeFile(module, bytes, {
  fold: {
    target: DownmixTarget.LoRo,
    karaoke: KaraokeReproduction.Capable,
    karaokeVocals: KaraokeVocals.V1,
  },
});
```

The result is in `program.fold`: three channels (four with an LFE) for `AsCoded`, and two for `LoRo`. The option has no effect on a stream that is not karaoke. The samples are the same as those of `forge decode karaoke` and `channels=2 karaoke=v1`.

## Push-frame decode

Use this for a live source, such as your own transport or a demuxer:

```ts
import { PushDecoder, scanStream, DownmixTarget } from "iclforge-wasm-decoder";

const decoder = new PushDecoder(module, { target: DownmixTarget.AsCoded });
// unit: one AC-3 syncframe, or one E-AC-3 access unit (an independent substream plus its
// dependents) - exactly what scanStream()'s accessUnits give you for a whole file, or what
// your own demuxer already delimits for a live source.
const outcome = decoder.push(unit);
if (outcome.ok && !outcome.holdBack) {
  for (let ch = 0; ch < outcome.channelCount; ch++) {
    const pcm = decoder.channel(ch); // zero-copy view, valid until the next push()/flush() call
  }
}
decoder.close(); // release the underlying WASM object when done
```

## Realtime playback (AudioWorklet)

```ts
import { IclForgeDecoderNode, DownmixTarget } from "iclforge-wasm-decoder";

const audioContext = new AudioContext();
const node = await IclForgeDecoderNode.create(audioContext, {
  workletProcessorUrl: new URL("iclforge-wasm-decoder/worklet-processor", import.meta.url),
  workerUrl: new URL("iclforge-wasm-decoder/decoder-worker", import.meta.url),
  wasmGlueUrl: "/path/to/iclforge_decode.js",
  fold: { target: DownmixTarget.LoRo, applyDialnorm: true },
});
node.node.connect(audioContext.destination);
node.addEventListener("streaminfo", (e) => console.log(e.detail));
node.addEventListener("underrun", (e) => console.warn("underrun", e.detail));

// As access units arrive from your own transport:
node.pushAccessUnit(unit);
```

`workletProcessorUrl` and `workerUrl` must be URLs that your server supplies. A bundler converts `new URL("iclforge-wasm-decoder/...", import.meta.url)` automatically. Without a bundler, copy `node_modules/iclforge-wasm-decoder/dist/*` to your site and use the URLs of the files.

**The page must have cross-origin isolation**, because `SharedArrayBuffer` needs it. Set these response headers:

- `Cross-Origin-Opener-Policy: same-origin`
- `Cross-Origin-Embedder-Policy: require-corp`

Without them, `IclForgeDecoderNode.create()` throws a clear error.

## Encode AC-3 and E-AC-3

`iclforge-wasm-decoder/ac3` has the class `Ac3Encoder`, and functions that change the metadata of a complete stream. It uses the module `iclforge_ac3.js`, and `loadAc3Module(glueUrl)` loads it. The module also runs in Node.

```ts
import { Ac3Acmod, Ac3DownmixMode, Ac3Encoder, loadAc3Module } from "iclforge-wasm-decoder/ac3";

const module = await loadAc3Module("/wasm/iclforge_ac3.js");
const encoder = new Ac3Encoder(module, {
  eac3: true, // without this, AC-3
  acmod: Ac3Acmod.Front3Surround2,
  lfe: true,
  dialnorm: 27,
  vbr: { quality: 0.4, maxKbps: 640 },
  mixing: { dmixmod: Ac3DownmixMode.LoRo },
});
// A Float32Array of encoder.samplesPerFrame samples for each channel: L, C, R, Ls, Rs, LFE.
const frame = encoder.encodeFrame(channels);
encoder.close();
```

Each call gives one frame, and the frames together are the stream. The options have the names of the fields in A/52, and an option that you do not set has the default of the C++ library. `blocksPerFrame` makes short E-AC-3 frames of 1, 2 or 3 blocks. An error is an `Ac3EncodeError`.

The encoder writes 1 to 5.1 channels. It does not write the wider layouts or Atmos objects.

```ts
import { ac3EditStreamMetadata, ac3InsertStreamMetadata, ac3ReadFrameMetadata } from "iclforge-wasm-decoder/ac3";

const { data } = ac3EditStreamMetadata(module, bytes, { dialnorm: 24 }); // the audio stays the same
const { compr } = ac3ReadFrameMetadata(module, data); // null, if the frame does not have the field
const longer = ac3InsertStreamMetadata(module, data, { compr: 0x20 }); // adds a field that is not there
```

## AC-4

`iclforge-wasm-decoder/ac4` has the classes `Ac4Decoder` and `Ac4Encoder`. They use the module `iclforge_ac4.js`, and `loadAc4Module(glueUrl)` loads it. The module also runs in Node.

The encoder writes channels, or one object substream (A-JOC or direct-coded objects). You give the metadata of each object, and its changes, with the PCM. The decoder returns the properties of each object and their changes in a frame. If you do not set an option, it has the default of the C++ library.

```ts
import { Ac4Encoder, Ac4Decoder, loadAc4Module } from "iclforge-wasm-decoder/ac4";

const module = await loadAc4Module("/wasm/iclforge_ac4.js");
const encoder = new Ac4Encoder(module, {
  bitrateKbps: 256,
  experimental: { objects: true },
  objects: { objects: [{ properties: { position: [0.1, 0.2, 0], gainDb: -3 } }, { lfe: true }] },
});
if (encoder.constructionError) throw new Error(encoder.constructionError);
// One Float32Array per object; from sample 5000 of this call, object 0 moves over 1024 samples.
const frames = encoder.encode(pcm, [
  { object: 0, sample: 5000, rampSamples: 1024, properties: { position: [0.75, 0.25, 0.4] } },
]);
const decoder = new Ac4Decoder(module);
const decoded = decoder.decodeFrame(frames[0].data); // null until a frame has output
```

The options have all the fields of `iclforge::ac4::EncoderConfig`, with the names in camel case. This stream has music and effects, and a dialogue in two languages. The player selects the language:

```ts
import { Ac4ContentClassifier } from "iclforge-wasm-decoder/ac4";

const broadcast = new Ac4Encoder(module, {
  bitrateKbps: 384,
  substreams: [
    { channels: 2, bitrateKbps: 192, content: Ac4ContentClassifier.MusicAndEffects },
    { channels: 1, bitrateKbps: 96, content: Ac4ContentClassifier.Dialogue, language: "en" },
    { channels: 1, bitrateKbps: 96, content: Ac4ContentClassifier.Dialogue, language: "de" },
  ],
  // config 0: music and effects with dialogue. `substreams` are indexes into the list above.
  presentations: [
    { config: 0, substreams: [0, 1], presentationId: 1, name: "English" },
    { config: 0, substreams: [0, 2], presentationId: 2, name: "Deutsch" },
  ],
});
// encode() takes the channels of all the substreams: here L, R, English, German.
```

`loudness`, `drc`, `downmix` and `dialogue` are the metadata groups of the stream.

`decodeFrame` gets one raw frame: an MP4 sample, or the payload of a sync frame. The PCM is a view into the WASM memory, and is valid only until the next call.

| Class | Other members |
|---|---|
| `Ac4Decoder` | `setOutput()`, `setPresentation()`, `reset()`, `presentations`, `refusalReason`, `latencySamples` |
| `Ac4Encoder` | `encodeDialogue()` (for `Ac4DialogueSource.Stem`), `flush()`, `error`, `codecMode`, `delaySamples`, `decoderDelaySamples`, `buildDac4()`, `dac4Refusal()` |

`syncFrame()` puts a raw frame into a sync frame for an `.ac4` file, and `scanSyncFrames()` finds the frames of one. Call `close()` on each object at the end, because the browser does not release its memory automatically.

The [AC-4 demo](https://iainchesworthlabs.com/forge/docs/wasm-ac4-demo/) uses this module.

## TrueHD and MLP

`iclforge-wasm-decoder/truehd` has the decoder and the encoder of `iclforge::truehd`. It uses the module `iclforge_truehd.js`, and `loadTruehdModule(glueUrl)` loads it.

| Export | What it does |
|---|---|
| `truehdProbe` | It reads the first major sync. |
| `truehdScanUnits` | It divides a stream into its access units. |
| `TruehdScannedStream` | It gives the length of a stream and the positions where a decoder can start. |
| `TruehdDecoder` | It decodes one access unit at a time. |
| `TruehdEncoder` | It encodes PCM as a TrueHD or MLP stream, with Atmos objects if you want them. |
| `truehdEditChannelMeaning` | It changes the metadata of a complete TrueHD stream. |

The [TrueHD demo](https://iainchesworthlabs.com/forge/docs/wasm-truehd-demo/) uses this module.

```ts
import {
  loadTruehdModule,
  truehdScanUnits,
  TruehdDecoder,
  TruehdScannedStream,
} from "iclforge-wasm-decoder/truehd";

const module = await loadTruehdModule("/wasm/iclforge_truehd.js");
const bytes = new Uint8Array(await (await fetch("clip.thd")).arrayBuffer());

// Every unit, front to back.
const decoder = new TruehdDecoder(module);
for (const unit of truehdScanUnits(module, bytes).units) {
  const decoded = decoder.decode(unit); // null until a unit with a restart header has come
  if (decoded) play(decoded.pcm, decoded.channels, decoded.sampleRate);
}
decoder.close();

// Seek: decode from the last restart before the sample, and drop the samples ahead of it.
const stream = new TruehdScannedStream(module, bytes);
const sample = stream.sampleAtSeconds(90);
const restart = stream.restartForSample(sample); // null past the end
const from = stream.streamFrom(restart); // a view into `bytes`
// ... decode truehdScanUnits(module, from).units; the first unit starts at restart.unit * stream.info.samplesPerUnit
```

An error is a `TruehdError`, and its `kind` is the `TruehdErrorKind` of the library. If a unit comes before the first restart header, the result is `null`, and this is not an error.

`decode` returns copies, so a result stays valid after the next call. `pcm` is an interleaved `Int32Array` with 24-bit values. `TruehdDecoder` also has `lostData()`, `reset()` and `counters()`. Its options select the presentation (`TruehdPresentation`), and a lenient mode that counts the failed checks and keeps the unit.

A decoder can start only at an access unit with a major sync. The second argument of `TruehdScannedStream` is the minimum distance between the start positions that it keeps. The default is 256 units, or 0.21 s at 48 kHz. Call `close()` on a decoder, an encoder or a scanned stream at the end.

The encoder gets interleaved integers with 16, 20 or 24 `bits`, for 1 to 8 channels at 44.1 to 192 kHz:

```ts
import { TruehdEncoder } from "iclforge-wasm-decoder/truehd";

const encoder = new TruehdEncoder(module, { sampleRate: 48000, channels: 6, bits: 24, downmix: true });
const units = [...encoder.encode(pcm), ...encoder.flush()]; // the `data` of each is one access unit
encoder.close();
```

The encoder keeps one restart interval, so most calls of `encode()` return an empty list. With `downmix`, the smaller presentations are downmixes of all the channels. Without it, they have only the first channels. An error is a `TruehdEncodeError`, and its `kind` is a `TruehdEncodeErrorKind`. `isMlp` writes MLP, with 1 to 6 channels. `targetBitrateBps` limits the bit rate.

`atmos` adds an object layer at 48, 96 or 192 kHz. The input then has the channels of the presentations, and after them the object channels:

```ts
const encoder = new TruehdEncoder(module, { channels: 8, atmos: { channels: 4 } }); // an LFE and 3 objects
encoder.placeObjects([{ x: 0, y: 0 }, { x: 1, y: 0 }, { z: 1 }]); // encoder.dynamicObjects placements
const units = encoder.encode(pcm); // encoder.inputChannels is 12
```

A placement applies from the next sample of `encode()`, until you give another one. `x` goes from left to right, `y` from front to back, and `z` from the floor (-1) to the ceiling (1). With `bedMatrices: true` the input has only the object channels, and the encoder mixes the presentations from them.

`TruehdDecoder` gives the positions in `objectMetadata`. With `TruehdPresentation.All` it also gives the audio of the objects.

`truehdEditChannelMeaning` changes the levels, the source formats and the DRC gains in each major sync. The audio stays the same:

```ts
import { truehdEditChannelMeaning } from "iclforge-wasm-decoder/truehd";

const { data, changed } = truehdEditChannelMeaning(module, bytes, { sixchDialogueNorm: 24 });
```

`truehdProbe` gives the present values in `channelMeaning`. The encoder writes the values of its option `channelMeaning`.

## hls.js/MSE bridge

If the browser cannot decode E-AC-3, `MediaSource.addSourceBuffer('audio/mp4;codecs="ec-3"')` throws an error, and hls.js removes the audio track. `attachHlsAudioBridge` changes `MediaSource.isTypeSupported` and `addSourceBuffer`. Thus hls.js continues to load the audio, and this package decodes it.

```ts
import { attachHlsAudioBridge, IclForgeDecoderNode } from "iclforge-wasm-decoder";

const decoderNode = await IclForgeDecoderNode.create(audioContext, { /* ... */ });
decoderNode.node.connect(audioContext.destination);

// Install the shim BEFORE constructing Hls - it needs to see MediaSource.isTypeSupported
// report EC-3 as playable during hls.js's own codec-support checks.
const uninstall = attachHlsAudioBridge({ decoderNode });
const hls = new Hls();
hls.loadSource(manifestUrl);
hls.attachMedia(videoElement); // video still decodes natively; only audio is diverted
```

**The limits of the bridge:**

- It reads the access units from the fMP4 segments of hls.js. `fmp4.ts` is not a general MP4 reader.
- `syncTo()` aligns the audio with the video at a play, a pause and a seek. This is an **approximation**, and not exact to the sample.
- It calculates the `buffered` range from the times in the segments, and does not examine the result of the decoder.

## What's verified

| Part | Test |
|---|---|
| The frame API and the audio pipeline | Unit tests (`ring-buffer.test.js`), and full tests in Chromium (`apps/demos/wasm/tests/`) |
| `fmp4.ts` | `fmp4.test.js`, with an MP4 file from FFmpeg |
| The hls.js bridge | `hls-bridge.test.js` and `hls-bridge-attach.test.js`, with an artificial `MediaSource` |
| The TypeScript classes | Unit tests in Node with an artificial module (`tests/fake-embind.js`). The C++ tests examine the decoder itself. |
| The AC-4 classes | `ac4.test.js` and `package-exports.test.js`, with an artificial module, and `ac4-wasm.test.js` with the real one. The second test encodes the metadata, the presentations and a dialogue signal, and decodes them. It runs only when `ICLFORGE_AC4_WASM` names `iclforge_ac4.js`. |
| The AC-3 encoder and the metadata functions | `ac3.test.js` with an artificial module, and `ac3-wasm.test.js` with the real one, if `ICLFORGE_AC3_WASM` names `iclforge_ac3.js`. The second test makes sure that each option changes the stream. |
| The TrueHD classes | `truehd.test.js` with an artificial module, and `truehd-wasm.test.js` with the real one. The second test compares all the files of `testdata/truehd` with the strict decode of FFmpeg. It also encodes the files again. It runs only when `ICLFORGE_TRUEHD_WASM` names `iclforge_truehd.js`. |
| The AC-4 and TrueHD demo pages | `ac4.spec.js` and `truehd.spec.js` in Chromium (`apps/demos/wasm/tests/`) |
| The package | `npm run check-package`, which installs it in an empty project and runs its modules |
| The karaoke options | Unit tests with an artificial module. In one test with the real module, all eight cases were identical to `forge decode`. |

`npm test` fails if the coverage of `dist/` is less than 95% of the lines, 90% of the branches or 95% of the functions.

**Not tested:** the bridge with a real hls.js player and a live E-AC-3 stream. Test it with your version of hls.js before you use it.

## Loading assets safely

The worker loads the `glueUrl` and runs it as JavaScript. The `.wasm` file comes from the same location. **Use only a file on your own server.** Do not make the URL from user input, a query parameter or the address of a different site. If you do, an attacker can run code in your page.

## Versioning and publishing

**The package is not in npm.** Use it from `bindings/js/` ([Install](#install)). Its version will agree with the release tags of the repository, as the version of the PyPI package `iclforge` does ([Releasing](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/releasing.md)). `package.json` has only `0.0.0-dev`, and the `publish` job of `npm.yml` builds the modules and writes the version of the release.

## License

The licence is GPL-3.0-or-later. `THIRD-PARTY-NOTICES.txt` in the package has the licences of the other parts in the compiled modules.
