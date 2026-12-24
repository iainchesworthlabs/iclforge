// The compiled AC-4 module (apps/demos/wasm's `iclforge_wasm_ac4`): that every option of ac4.ts
// reaches the library's encoder under the name ac4_bindings.cpp reads, and that what it writes
// decodes to what was asked for. It is the one test where ac4.ts, ac4_bindings.cpp and the library
// meet; ac4.test.js checks ac4.ts alone over a stand-in.
//
// It needs the module built, which a plain `npm test` has not done, so it runs when
// ICLFORGE_AC4_WASM names the glue (`iclforge_ac4.js`, written by the wasm-emscripten preset to
// bin/wasm_ac4_demo/) and is skipped, with that said, when it does not.

import { test } from "node:test";
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { resolve } from "node:path";
import {
  Ac4CodecMode,
  Ac4ContentClassifier,
  Ac4Decoder,
  Ac4DialogueGating,
  Ac4DialogueMethod,
  Ac4DialogueSource,
  Ac4DrcProfile,
  Ac4Encoder,
  Ac4HeightDownmix,
  Ac4LoudnessPractice,
  Ac4PreferredDownmix,
  scanSyncFrames,
  syncFrame,
} from "../dist/ac4.js";

const glue = process.env.ICLFORGE_AC4_WASM;
const skip = glue ? false : "ICLFORGE_AC4_WASM does not name the built iclforge_ac4.js";

const RATE = 48000;
const SAMPLES = 24000;

let module = null;

async function load() {
  if (module === null) {
    module = await createRequire(import.meta.url)(resolve(glue))();
  }
  return module;
}

/** One channel of a steady tone for each frequency. */
function tones(frequencies, amplitude = 0.1) {
  return frequencies.map((hz) =>
    Float32Array.from({ length: SAMPLES }, (_, n) => amplitude * Math.sin((2 * Math.PI * hz * n) / RATE)),
  );
}

function encode(m, options, channels, dialogue = null) {
  const encoder = new Ac4Encoder(m, options);
  assert.equal(encoder.constructionError, "");
  const frames = dialogue ? encoder.encodeDialogue(channels, dialogue) : encoder.encode(channels);
  assert.equal(encoder.error, "");
  frames.push(...encoder.flush());
  assert.equal(encoder.error, "");
  encoder.close();
  assert.ok(frames.length > 0);
  return frames;
}

/** The first channel of what a decoder makes of the frames. */
function firstChannel(m, frames, options = {}) {
  const decoder = new Ac4Decoder(m, options);
  const samples = [];
  for (const { data } of frames) {
    const decoded = decoder.decodeFrame(data);
    assert.ok(decoded, decoder.refusalReason);
    samples.push(...decoded.channels[0]);
  }
  decoder.close();
  return samples;
}

/** The amplitude of `hz` in the middle of a signal, by a Hann-windowed sum. */
function level(samples, hz) {
  const middle = samples.slice(8000, 20000);
  let re = 0;
  let im = 0;
  let weight = 0;
  middle.forEach((sample, n) => {
    const window = 0.5 - 0.5 * Math.cos((2 * Math.PI * n) / middle.length);
    const phase = (2 * Math.PI * hz * n) / RATE;
    re += window * sample * Math.cos(phase);
    im += window * sample * Math.sin(phase);
    weight += window;
  });
  return (2 * Math.hypot(re, im)) / weight;
}

/** Each change to `base` gives a stream of its own, and one that decodes. */
function eachReachesTheStream(m, base, channels, changes) {
  const bytes = (options) => {
    const frames = encode(m, options, channels);
    firstChannel(m, frames);
    return Buffer.concat(frames.map(({ data }) => data));
  };
  const plain = bytes(base());
  for (const [what, change] of Object.entries(changes)) {
    const options = base();
    change(options);
    assert.ok(!bytes(options).equals(plain), `${what} changed nothing`);
  }
}

const MUSIC = 331;
const ENGLISH = 1117;
const GERMAN = 1373;
const DESCRIPTION = 1531;

/** Stereo music and effects, mono dialogue in two languages and audio description. */
const broadcast = () => ({
  bitrateKbps: 448,
  dialnormDb: -27,
  substreams: [
    { channels: 2, bitrateKbps: 192, content: Ac4ContentClassifier.MusicAndEffects },
    {
      channels: 1,
      bitrateKbps: 96,
      content: Ac4ContentClassifier.Dialogue,
      language: "en",
      dialogueMix: { maxGainDb: 6, panDegrees: [0] },
      emdf: [{ id: 3, bytes: Uint8Array.of(9, 8) }],
    },
    { channels: 1, bitrateKbps: 96, content: Ac4ContentClassifier.Dialogue, language: "de" },
    { channels: 1, bitrateKbps: 64, content: Ac4ContentClassifier.VisuallyImpaired, language: "en" },
  ],
  presentations: [
    { config: 0, substreams: [0, 1], presentationId: 1 },
    { config: 0, substreams: [0, 2], presentationId: 2, name: "Deutsch", dialnormDb: -20 },
    {
      config: 3,
      substreams: [0, 1, 3],
      presentationId: 3,
      gainsDb: [-6, 0, 0],
      associated: { mainDb: -6, panDegrees: 0 },
    },
    { substreams: [0], presentationId: 9 },
    { substreams: [3], presentationId: 10, enabled: false },
  ],
});
const broadcastInput = () => tones([MUSIC, 457, ENGLISH, GERMAN, DESCRIPTION]);

test("each presentation plays its own substreams", { skip }, async () => {
  const m = await load();
  const frames = encode(m, broadcast(), broadcastInput());

  const decoder = new Ac4Decoder(m);
  decoder.decodeFrame(frames[0].data);
  const presentations = decoder.presentations;
  decoder.close();
  assert.deepEqual(
    presentations.map(({ presentationId }) => presentationId),
    [1, 2, 3, 9, 10],
  );
  assert.equal(presentations[1].name, "Deutsch");
  assert.equal(presentations[0].language, "en");
  assert.equal(presentations[4].enabled, false);

  const play = (presentationId) => firstChannel(m, frames, { presentation: { presentationId } });
  const SILENT = 1e-4;
  const [english, german, described, alone] = [1, 2, 3, 9].map(play);
  assert.ok(level(english, ENGLISH) > 0.03 && level(english, GERMAN) < SILENT);
  assert.ok(level(german, GERMAN) > 0.03 && level(german, ENGLISH) < SILENT);
  assert.ok(level(described, DESCRIPTION) > 0.03);
  assert.ok(level(alone, ENGLISH) < SILENT && level(alone, DESCRIPTION) < SILENT);
  // Music and effects at -6 dB in its group and -6 dB under the associated audio.
  const ratio = level(described, MUSIC) / level(alone, MUSIC);
  assert.ok(Math.abs(ratio - 0.25) < 0.005, String(ratio));
});

test("every field of a substream and of a presentation reaches the stream", { skip }, async () => {
  const m = await load();
  const payload = (options) => options.substreams[1].emdf[0];
  eachReachesTheStream(m, broadcast, broadcastInput(), {
    bitrateKbps: (o) => {
      delete o.substreams[0].bitrateKbps;
      o.substreams[1].bitrateKbps = 80;
    },
    codecMode: (o) => (o.substreams[0].codecMode = Ac4CodecMode.Aspx),
    content: (o) => (o.substreams[3].content = Ac4ContentClassifier.Commentary),
    language: (o) => (o.substreams[2].language = "fr"),
    "a substream's dialogue": (o) => (o.substreams[1].dialogue = {}),
    "dialogueMix.maxGainDb": (o) => (o.substreams[1].dialogueMix.maxGainDb = 9),
    "dialogueMix.panDegrees": (o) => (o.substreams[1].dialogueMix.panDegrees = [30]),
    "a payload's id": (o) => (payload(o).id = 4),
    "a payload's bytes": (o) => (payload(o).bytes = Uint8Array.of(1)),
    sampleOffset: (o) => (payload(o).sampleOffset = 17),
    duration: (o) => (payload(o).duration = 512),
    groupId: (o) => (payload(o).groupId = 4),
    codecData: (o) => (payload(o).codecData = 200),
    "a payload's processing": (o) =>
      Object.assign(payload(o), { discardUnknown: false, frameAligned: true, priority: 5, processingAllowed: 2 }),
    "a presentation's substreams": (o) => (o.presentations[0].substreams = [0, 2]),
    presentationId: (o) => (o.presentations[0].presentationId = 7),
    mdCompat: (o) => (o.presentations[0].mdCompat = 3),
    enabled: (o) => (o.presentations[4].enabled = true),
    preVirtualized: (o) => (o.presentations[0].preVirtualized = true),
    name: (o) => (o.presentations[1].name = "German"),
    dialnormDb: (o) => (o.presentations[1].dialnormDb = -24),
    "a presentation's loudness": (o) => (o.presentations[0].loudness = { integratedLkfs: -23 }),
    "a presentation's drc": (o) => (o.presentations[0].drc = {}),
    gainsDb: (o) => (o.presentations[2].gainsDb = [-6, -1, 0]),
    associated: (o) => (o.presentations[2].associated = { mainCentreDb: -3, mainFrontDb: -1.5 }),
    "a presentation's payloads": (o) => (o.presentations[0].emdf = [{ id: 1, bytes: new Uint8Array(0) }]),
  });
});

test("every field of the loudness, DRC, downmix and dialogue metadata reaches the stream", { skip }, async () => {
  const m = await load();
  const surround = tones([331, 457, 613, 47, 787, 953]);
  const of51 = (more) => ({ channels: 6, bitrateKbps: 384, ...more });

  const loudness = () =>
    of51({ loudness: { practice: Ac4LoudnessPractice.EbuR128, speechGatedLkfs: -22.4, loudnessRangeLu: 7.5 } });
  eachReachesTheStream(m, loudness, surround, {
    practice: (o) => (o.loudness.practice = Ac4LoudnessPractice.AtscA85),
    correctedWithGating: (o) => (o.loudness.correctedWithGating = Ac4DialogueGating.Manual),
    correctedInRealTime: (o) => (o.loudness.correctedInRealTime = true),
    integratedLkfs: (o) => (o.loudness.integratedLkfs = -23),
    speechGatedLkfs: (o) => delete o.loudness.speechGatedLkfs,
    speechGating: (o) => (o.loudness.speechGating = Ac4DialogueGating.LeftCentreRight),
    maxShortTermLufs: (o) => (o.loudness.maxShortTermLufs = -18.5),
    maxTruePeakDbtp: (o) => (o.loudness.maxTruePeakDbtp = -1.2),
    loudnessRangeLu: (o) => (o.loudness.loudnessRangeLu = 8.5),
    loudnessRangeV2: (o) => (o.loudness.loudnessRangeV2 = false),
    maxMomentaryLufs: (o) => (o.loudness.maxMomentaryLufs = -16.3),
  });

  const drc = () => of51({ drc: { modes: [{ id: 0 }, { id: 1 }] }, experimental: { drcGains: true } });
  eachReachesTheStream(m, drc, surround, {
    profile: (o) => (o.drc.profile = Ac4DrcProfile.Speech),
    "no modes": (o) => (o.drc.modes = []),
    "a mode's profile": (o) => (o.drc.modes[1].profile = Ac4DrcProfile.MusicLight),
    repeatOf: (o) => (o.drc.modes[1].repeatOf = 0),
    gainsConfig: (o) => (o.drc.modes[1].gainsConfig = 0),
    "the output levels": (o) => o.drc.modes.push({ id: 5, outputLevelFromDb: -20, outputLevelToDb: -12 }),
  });

  eachReachesTheStream(m, () => of51({ downmix: {} }), surround, {
    loroCentreDb: (o) => (o.downmix.loroCentreDb = 0),
    loroSurroundDb: (o) => (o.downmix.loroSurroundDb = -Infinity),
    ltrtCentreDb: (o) => (o.downmix.ltrtCentreDb = -4.5),
    ltrtSurroundDb: (o) => (o.downmix.ltrtSurroundDb = -6),
    lfeDb: (o) => (o.downmix.lfeDb = -10.5),
    preferred: (o) => (o.downmix.preferred = Ac4PreferredDownmix.LtRt),
    loroCorrectionDb2: (o) => (o.downmix.loroCorrectionDb2 = 1.5),
    ltrtCorrectionDb2: (o) => (o.downmix.ltrtCorrectionDb2 = -2),
  });

  const height = () => ({ channels: 10, bitrateKbps: 512, downmix: { height: Ac4HeightDownmix.Front } });
  eachReachesTheStream(m, height, tones([331, 457, 613, 47, 787, 953, 1117, 1373, 1531, 1699]), {
    height: (o) => (o.downmix.height = Ac4HeightDownmix.Surround),
    heightDb: (o) => (o.downmix.heightDb = -4.5),
  });

  eachReachesTheStream(m, () => of51({ dialogue: {} }), surround, {
    "left and right": (o) => Object.assign(o.dialogue, { left: true, right: true }),
    maxGainDb: (o) => (o.dialogue.maxGainDb = 12),
  });
});

test("a dialogue stem goes with the programme, and a decoder raises it alone", { skip }, async () => {
  const m = await load();
  const options = {
    bitrateKbps: 192,
    codecMode: Ac4CodecMode.Simple,
    dialogue: {
      method: Ac4DialogueMethod.Mid,
      source: Ac4DialogueSource.Stem,
      left: true,
      right: true,
      centre: false,
    },
  };
  const stem = tones([1000, 1000]);
  const programme = tones([90, 9000]).map((channel, c) => channel.map((sample, n) => sample + stem[c][n]));
  const frames = encode(m, options, programme, stem);

  const decoder = new Ac4Decoder(m);
  decoder.setOutput({ dialogueEnhancementDb: 9 });
  const raised = frames.flatMap(({ data }) => [...decoder.decodeFrame(data).channels[0]]);
  decoder.close();
  const db = 20 * Math.log10(level(raised, 1000) / level(firstChannel(m, frames), 1000));
  assert.ok(Math.abs(db - 9) < 0.5, String(db));

  // The stem is given where one is configured, and only there, in the programme's channels.
  const encoder = new Ac4Encoder(m, options);
  assert.deepEqual(encoder.encode(programme), []);
  assert.notEqual(encoder.error, "");
  assert.deepEqual(encoder.encodeDialogue(programme, stem.slice(1)), []);
  assert.notEqual(encoder.error, "");
  encoder.close();
  const plain = new Ac4Encoder(m);
  assert.deepEqual(plain.encodeDialogue(programme, stem), []);
  assert.notEqual(plain.error, "");
  plain.close();
});

test("a hybrid enhancement's waveform goes in a substream of its own", { skip }, async () => {
  const m = await load();
  const hybrid = () => ({
    substreams: [
      {
        bitrateKbps: 128,
        dialogue: {
          method: Ac4DialogueMethod.Mid,
          left: true,
          right: true,
          centre: false,
          hybrid: true,
          waveformShare: 8 / 31,
        },
      },
      { bitrateKbps: 48, enhances: 0 },
    ],
    presentations: [{ config: 1, substreams: [0, 1] }],
  });
  eachReachesTheStream(m, hybrid, tones([997, 997]), {
    waveformShare: (o) => (o.substreams[0].dialogue.waveformShare = 1),
  });
});

test("the experimental flags are off until set", { skip }, async () => {
  const m = await load();
  const refusal = (options) => {
    const encoder = new Ac4Encoder(m, options);
    const reason = encoder.constructionError;
    encoder.close();
    return reason;
  };
  for (const [options, experimental] of [
    [{ channels: 14, bitrateKbps: 768 }, { nineX4: true }],
    [{ channels: 24, bitrateKbps: 1024 }, { twentyTwoTwo: true }],
    [{ channels: 6, bitrateKbps: 384, drc: { modes: [{ id: 0, gainsConfig: 0 }] } }, { drcGains: true }],
  ]) {
    assert.notEqual(refusal(options), "");
    assert.equal(refusal({ ...options, experimental }), "");
  }
  assert.equal(refusal({ experimental: { noiseFill: true, frameRateFraction: 1 } }), "");
  assert.notEqual(refusal({ experimental: { frameRateFraction: 3 } }), "");

  const three = broadcast();
  three.substreams[0].channels = 6;
  three.substreams[1].channels = 3;
  delete three.substreams[1].dialogueMix;
  assert.notEqual(refusal(three), "");
  assert.equal(refusal({ ...three, experimental: { threeZero: true } }), "");
});

test("the constructor names the rule or the option it refuses", { skip }, async () => {
  const m = await load();
  const refusal = (options) => new Ac4Encoder(m, options).constructionError;
  const unplayed = broadcast();
  unplayed.presentations = [];
  assert.notEqual(refusal(unplayed), "");
  assert.match(refusal({ loudness: { practice: 7 } }), /practice/);
  assert.match(refusal({ loudness: { correctedWithGating: 4 } }), /correctedWithGating/);
  assert.match(refusal({ drc: { modes: [{ id: 0, profile: 6 }] } }), /profile/);
  assert.match(refusal({ downmix: { height: 3 } }), /height/);
  assert.match(refusal({ dialogue: { method: 3 } }), /method/);
  assert.match(refusal({ substreams: [{ content: 8 }] }), /content/);
});

test("scanSyncFrames gives back the frames syncFrame wrapped, and says where the data stops being frames", { skip }, async () => {
  const m = await load();
  const raw = encode(m, {}, tones([331, 457])).map(({ data }) => data);
  for (const crc of [false, true]) {
    const file = new Uint8Array(Buffer.concat(raw.map((frame) => syncFrame(m, frame, crc))));
    const whole = scanSyncFrames(m, file);
    assert.equal(whole.stoppedAt, null);
    assert.deepEqual(
      whole.frames.map(({ rawFrame }) => Uint8Array.from(rawFrame)),
      raw,
    );
    assert.ok(whole.frames.every(({ crcOk }) => crcOk === (crc ? true : null)));

    const last = whole.frames.at(-1).rawFrame.byteOffset;
    const cut = scanSyncFrames(m, file.subarray(0, file.length - 5));
    assert.equal(cut.frames.length, raw.length - 1);
    assert.ok(cut.stoppedAt < last && cut.stoppedAt > cut.frames.at(-1).rawFrame.byteOffset);
  }
  assert.deepEqual(scanSyncFrames(m, new Uint8Array(64)), { frames: [], stoppedAt: 0 });
});
