// The compiled TrueHD module (apps/demos/wasm's `iclforge_wasm_truehd`), held to the committed
// fixtures of testdata/truehd: every decoded sample to the SHA-256 of what FFmpeg's strict decode
// gives, and the scan and the seek to what the manifest states. It is the one test where
// truehd.ts, truehd_bindings.cpp and the library meet; truehd.test.js checks truehd.ts alone
// over a stand-in.
//
// It needs the module built, which a plain `npm test` has not done, so it runs when
// ICLFORGE_TRUEHD_WASM names the glue (`iclforge_truehd.js`, written by the wasm-emscripten preset
// to bin/wasm_truehd_demo/) and is skipped, with that said, when it does not. The module is built
// for Node as well as the web (apps/demos/wasm/CMakeLists.txt), which is what lets it run here.

import { test } from "node:test";
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { createRequire } from "node:module";
import { readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import {
  truehdProbe,
  truehdScanUnits,
  TruehdScannedStream,
  TruehdDecoder,
  TruehdEncoder,
  TruehdEncodeError,
  TruehdEncodeErrorKind,
  truehdDefaultChannelAssignment,
  truehdEditChannelMeaning,
  TruehdObjectZone,
  TruehdError,
  TruehdErrorKind,
  TruehdPresentation,
} from "../dist/truehd.js";

const glue = process.env.ICLFORGE_TRUEHD_WASM;
const skip = glue ? false : "ICLFORGE_TRUEHD_WASM does not name the built iclforge_truehd.js";

const fixtureDir = join(dirname(fileURLToPath(import.meta.url)), "..", "..", "..", "testdata", "truehd");
const manifest = JSON.parse(readFileSync(join(fixtureDir, "manifest.json"), "utf8"));

let module = null;

async function load() {
  if (module === null) {
    const factory = createRequire(import.meta.url)(resolve(glue));
    module = await factory();
  }
  return module;
}

const streamOf = (fixture) => new Uint8Array(readFileSync(join(fixtureDir, fixture.file)));

/** What FFmpeg's strict decode writes: 32-bit little-endian samples, the 24-bit value shifted left by 8. */
function ffmpegSha256(pcm) {
  const bytes = Buffer.alloc(pcm.length * 4);
  pcm.forEach((sample, i) => bytes.writeInt32LE(sample << 8, i * 4));
  return createHash("sha256").update(bytes).digest("hex");
}

/** Every access unit of `stream` through a decoder: the samples joined, and the channel count. */
function decodeAll(m, stream, options) {
  const decoder = new TruehdDecoder(m, options);
  const pcm = [];
  let channels = 0;
  for (const unit of truehdScanUnits(m, stream).units) {
    const decoded = decoder.decode(unit);
    if (decoded) {
      channels = decoded.channels;
      pcm.push(...decoded.pcm);
    }
  }
  decoder.close();
  return { pcm, channels };
}

test("there are fixtures to hold the binding to", { skip }, () => {
  assert.ok(manifest.fixtures.length >= 20);
  assert.ok(manifest.fixtures.some((fixture) => fixture.codec === "mlp"));
});

test("decode gives FFmpeg's samples for every fixture", { skip }, async () => {
  const m = await load();
  for (const fixture of manifest.fixtures) {
    const { pcm, channels } = decodeAll(m, streamOf(fixture));
    assert.equal(channels, fixture.channels, fixture.name);
    assert.equal(pcm.length, fixture.pcm_samples * fixture.channels, fixture.name);
    assert.equal(ffmpegSha256(pcm), fixture.pcm_sha256, fixture.name);
    assert.ok(
      pcm.every((sample) => sample >= -(1 << 23) && sample < 1 << 23),
      `${fixture.name}: 24 bits, sign-extended`,
    );
  }
});

test("probe and scan state what the manifest states", { skip }, async () => {
  const m = await load();
  for (const fixture of manifest.fixtures) {
    const stream = streamOf(fixture);
    const info = truehdProbe(m, stream);
    assert.equal(info.isMlp, fixture.codec === "mlp", fixture.name);
    assert.equal(info.sampleRate, fixture.sample_rate, fixture.name);
    assert.equal(info.accessUnits, fixture.access_units, fixture.name);
    assert.equal(info.channels[info.substreams - 1], fixture.channels, fixture.name);
    assert.equal(info.firstUnitOffset, 0, fixture.name);

    const { units, skippedBytes } = truehdScanUnits(m, stream);
    assert.equal(units.length, fixture.access_units, fixture.name);
    assert.equal(skippedBytes, 0, fixture.name);
    assert.equal(
      units.reduce((total, unit) => total + unit.length, 0),
      fixture.stream_bytes,
      fixture.name,
    );
    assert.deepEqual(Buffer.concat(units), Buffer.from(stream), fixture.name);

    const scanned = new TruehdScannedStream(m, stream, 0);
    assert.equal(scanned.info.sampleRate, fixture.sample_rate, fixture.name);
    assert.equal(scanned.info.units, fixture.access_units, fixture.name);
    assert.equal(scanned.info.samples, fixture.pcm_samples, fixture.name);
    assert.equal(scanned.info.skippedBytes, 0, fixture.name);
    assert.equal(scanned.info.leadingBytes, 0, fixture.name);
    assert.equal(
      scanned.info.samples + scanned.info.paddingSamples,
      scanned.info.units * scanned.info.samplesPerUnit,
      fixture.name,
    );
    assert.ok(Math.abs(scanned.info.durationSeconds - fixture.pcm_samples / fixture.sample_rate) < 1e-9, fixture.name);
    assert.deepEqual(scanned.restarts()[0], { unit: 0, offset: 0 }, fixture.name);
    scanned.close();
  }
});

test("a decode from the restart for a sample gives that sample", { skip }, async () => {
  const m = await load();
  for (const fixture of manifest.fixtures) {
    const stream = streamOf(fixture);
    const scanned = new TruehdScannedStream(m, stream, 1);
    const whole = decodeAll(m, stream);
    const last = scanned.info.samples;
    for (const sample of [0, 1, Math.floor(last / 3), Math.floor(last / 2) + 7, last - 1]) {
      const restart = scanned.restartForSample(sample);
      assert.ok(restart, fixture.name);
      const first = restart.unit * scanned.info.samplesPerUnit;
      assert.ok(first <= sample, fixture.name);
      const joined = decodeAll(m, scanned.streamFrom(restart));
      const at = (sample - first) * whole.channels;
      const want = sample * whole.channels;
      assert.deepEqual(
        joined.pcm.slice(at, at + whole.channels),
        whole.pcm.slice(want, want + whole.channels),
        `${fixture.name} sample ${sample}`,
      );
    }
    scanned.close();
  }
});

test("the scan places time and samples", { skip }, async () => {
  const m = await load();
  const fixture = manifest.fixtures.find((candidate) => candidate.name === "truehd_st48_s24");
  const scanned = new TruehdScannedStream(m, streamOf(fixture), 64);
  assert.deepEqual(
    scanned.restarts().map((restart) => restart.unit),
    [0, 64, 128, 192, 256],
  );
  assert.equal(scanned.info.samplesPerUnit, 40);
  assert.equal(scanned.restartForSample(scanned.info.samples), null);
  assert.equal(scanned.restartForSample(64 * 40).unit, 64);
  assert.equal(scanned.sampleAtSeconds(0.125), 6000);
  assert.equal(scanned.sampleAtSeconds(-2), 0);
  scanned.close();
  // A spacing of 0 keeps every unit with a major sync, as 1 does.
  const every = new TruehdScannedStream(m, streamOf(fixture), 0);
  assert.equal(every.restarts().length, 19);
  every.close();
});

test("a decoded unit owns its samples and names its channels", { skip }, async () => {
  const m = await load();
  const fixture = manifest.fixtures.find((candidate) => candidate.name === "truehd_m51_s24");
  const decoder = new TruehdDecoder(m);
  const [first, second] = truehdScanUnits(m, streamOf(fixture)).units;
  const one = decoder.decode(first);
  const copy = Int32Array.from(one.pcm);
  decoder.decode(second);
  assert.deepEqual(one.pcm, copy, "the next decode leaves an earlier unit alone");
  assert.equal(one.channels, 6);
  assert.equal(one.samples, 40);
  assert.equal(one.sampleRate, 48000);
  assert.equal(one.restarted, true);
  assert.equal(one.pcm.length, 6 * 40);
  assert.equal(one.layout.length, 6);
  assert.ok(one.layout.includes("LFE"), one.layout.join(","));
  decoder.close();
});

test("the presentation chooses the substreams decoded", { skip }, async () => {
  const m = await load();
  const fixture = manifest.fixtures.find((candidate) => candidate.name === "truehd_m51_s24");
  const stream = streamOf(fixture);
  assert.equal(decodeAll(m, stream, { presentation: TruehdPresentation.TwoChannel }).channels, 2);
  assert.equal(decodeAll(m, stream, { presentation: TruehdPresentation.Best }).channels, 6);
});

test("a decoder given a unit before a restart header gives nothing, and says so in its counters", { skip }, async () => {
  const m = await load();
  const fixture = manifest.fixtures.find((candidate) => candidate.name === "truehd_st48_s24");
  const units = truehdScanUnits(m, streamOf(fixture)).units;
  const decoder = new TruehdDecoder(m);
  // A unit with no major sync, with nothing decoded before it.
  const midStream = units.find((unit) => !(unit[4] === 0xf8 && unit[5] === 0x72 && unit[6] === 0x6f));
  assert.equal(decoder.decode(midStream), null);
  assert.equal(decoder.counters().unitsWaiting, 1);
  assert.equal(decoder.counters().unitsDecoded, 0);
  decoder.close();
});

test("data that is not a stream is a TruehdError of kind BadSync, in all three entry points", { skip }, async () => {
  const m = await load();
  const junk = new Uint8Array(512).fill(0x5a);
  for (const call of [() => truehdProbe(m, junk), () => truehdScanUnits(m, junk), () => new TruehdScannedStream(m, junk)]) {
    assert.throws(call, (error) => error instanceof TruehdError && error.kind === TruehdErrorKind.BadSync);
  }
});

test("a damaged unit fails a strict decode and is counted by a lenient one", { skip }, async () => {
  const m = await load();
  const fixture = manifest.fixtures.find((candidate) => candidate.name === "truehd_st48_s24");
  const units = truehdScanUnits(m, streamOf(fixture)).units.map((unit) => Uint8Array.from(unit));
  // The middle of a unit well past the first restart: its substream segment, not a header.
  const damaged = 5;
  units[damaged][Math.floor(units[damaged].length / 2)] ^= 0x55;

  const strict = new TruehdDecoder(m);
  let failure = null;
  units.forEach((unit, index) => {
    try {
      strict.decode(unit);
    } catch (error) {
      assert.equal(index, damaged, "only the damaged unit fails");
      failure = error;
    }
  });
  assert.ok(failure instanceof TruehdError);
  assert.notEqual(failure.message, "");

  const lenient = new TruehdDecoder(m, { lenient: true });
  for (const unit of units) {
    lenient.decode(unit);
  }
  assert.ok(lenient.counters().checkFailures > 0, JSON.stringify(lenient.counters()));
  strict.close();
  lenient.close();
});

test("after lost data a decoder waits for a restart header; reset forgets the stream", { skip }, async () => {
  const m = await load();
  const fixture = manifest.fixtures.find((candidate) => candidate.name === "truehd_st48_s24");
  const units = truehdScanUnits(m, streamOf(fixture)).units;
  const decoder = new TruehdDecoder(m);
  assert.ok(decoder.decode(units[0]));
  assert.ok(decoder.decode(units[1]));
  decoder.lostData();
  assert.equal(decoder.decode(units[2]), null, "no restart header yet");
  decoder.reset();
  assert.equal(decoder.counters().units, 0, "reset clears the counters");
  assert.ok(decoder.decode(units[0]), "a unit with a major sync starts it again");
  decoder.close();
});

/** Whole-number tones of `bits` bits, a pitch of its own to each channel, interleaved. */
function integerTones(channels, bits, frames) {
  const peak = 0.4 * 2 ** (bits - 1);
  return Int32Array.from({ length: frames * channels }, (_, i) => {
    const channel = i % channels;
    return Math.round(peak * Math.sin(((i - channel) / channels) * 0.031 * (channel + 1)));
  });
}

/** `pcm` in pieces through an encoder: the stream, its units and the encoder's statistics. */
function encodeAll(m, options, pcm) {
  const encoder = new TruehdEncoder(m, options);
  const piece = 1000 * (options.channels ?? 2);
  const units = [];
  for (let at = 0; at < pcm.length; at += piece) {
    units.push(...encoder.encode(pcm.subarray(at, at + piece)));
  }
  units.push(...encoder.flush());
  const stats = encoder.stats();
  encoder.close();
  return { stream: new Uint8Array(Buffer.concat(units.map(({ data }) => data))), units, stats };
}

test("a fixture encoded again gives its PCM", { skip }, async () => {
  const m = await load();
  for (const fixture of manifest.fixtures) {
    const { pcm } = decodeAll(m, streamOf(fixture));
    const options = { sampleRate: fixture.sample_rate, channels: fixture.channels, verify: true };
    const { stream, units, stats } = encodeAll(m, options, Int32Array.from(pcm));
    assert.equal(ffmpegSha256(decodeAll(m, stream).pcm), fixture.pcm_sha256, fixture.name);
    assert.equal(units[0].hasMajorSync, true, fixture.name);
    assert.equal(
      units.reduce((total, unit) => total + unit.samples - unit.paddingSamples, 0),
      fixture.pcm_samples,
      fixture.name,
    );
    assert.equal(stats.bytes, stream.length, fixture.name);
    assert.equal(stats.inputSamples, fixture.pcm_samples, fixture.name);
    assert.equal(stats.accessUnits, units.length, fixture.name);
    assert.equal(stats.verifiedUnits, units.length, fixture.name);
  }
});

test("the encoder is lossless at each width", { skip }, async () => {
  const m = await load();
  for (const [channels, bits, sampleRate] of [
    [1, 16, 44100],
    [6, 20, 96000],
    [8, 24, 48000],
  ]) {
    const pcm = integerTones(channels, bits, 6000);
    const decoded = decodeAll(m, encodeAll(m, { channels, bits, sampleRate }, pcm).stream);
    assert.equal(decoded.channels, channels);
    // The decoder gives 24-bit values, a narrower source in the high bits.
    assert.deepEqual(decoded.pcm, [...pcm.map((sample) => sample * 2 ** (24 - bits))]);
  }
});

test("every encoder option reaches the library", { skip }, async () => {
  const m = await load();
  const pcm = integerTones(6, 22, 6000);
  const encoded = (options) => encodeAll(m, { channels: 6, ...options }, pcm).stream;
  const stereo = (stream) => decodeAll(m, stream, { presentation: TruehdPresentation.TwoChannel }).pcm;

  const plain = encoded({});
  const front = [];
  for (let at = 0; at < pcm.length; at += 6) {
    front.push(pcm[at], pcm[at + 1]);
  }
  assert.deepEqual(stereo(plain), front, "without a downmix the 2.0 presentation is the first two channels");
  const folded = encoded({ downmix: true });
  assert.notDeepEqual(stereo(folded), front);
  for (const gain of ["centre", "surround", "lfe"]) {
    const changed = encoded({ downmix: true, downmixGains: { [gain]: 0.25 } });
    assert.notDeepEqual(stereo(changed), stereo(folded), gain);
    assert.deepEqual(decodeAll(m, changed).pcm, [...pcm], gain);
  }
  for (const [name, options] of Object.entries({
    channelAssignment: { channelAssignment: truehdDefaultChannelAssignment(m, 6) },
    default: {},
  })) {
    assert.deepEqual(encoded(options), plain, name);
  }
  for (const [name, options] of Object.entries({
    restartIntervalUnits: { restartIntervalUnits: 8 },
    peakDataRateBps: { peakDataRateBps: 12_000_000 },
    stereoMode: { stereoMode: 1 },
    maxFirOrder: { maxFirOrder: 0 },
    matrixSearch: { matrixSearch: false },
  })) {
    const changed = encoded(options);
    assert.notDeepEqual(changed, plain, name);
    assert.deepEqual(decodeAll(m, changed).pcm, [...pcm], name);
  }

  const wide = integerTones(8, 22, 6000);
  const six = (options) =>
    decodeAll(m, encodeAll(m, { channels: 8, downmix: true, ...options }, wide).stream, {
      presentation: TruehdPresentation.SixChannel,
    }).pcm;
  assert.notDeepEqual(six({ downmixGains: { rearToSurround: 0.25 } }), six({}));
});

test("a stream over its peak rate is an error, or is written and counted", { skip }, async () => {
  const m = await load();
  let state = 1;
  const noise = Int32Array.from({ length: 2 * 20000 }, () => {
    state = (Math.imul(state, 1103515245) + 12345) | 0;
    return state >> 8;
  });
  const options = { peakDataRateBps: 1_000_000 };
  assert.throws(() => encodeAll(m, options, noise), { kind: TruehdEncodeErrorKind.RateExceeded });
  const { stream, stats } = encodeAll(m, { ...options, allowRateViolations: true }, noise);
  assert.ok(stats.rateViolations > 0);
  assert.deepEqual(decodeAll(m, stream).pcm, [...noise]);
});

test("the encoder says what it refuses, and goes on after refused input", { skip }, async () => {
  const m = await load();
  assert.throws(
    () => new TruehdEncoder(m, { sampleRate: 32000 }),
    (error) =>
      error instanceof TruehdEncodeError && error.kind === TruehdEncodeErrorKind.InvalidConfig && error.detail !== "",
  );
  const encoder = new TruehdEncoder(m, { bits: 16 });
  assert.equal(encoder.samplesPerAccessUnit, 40);
  assert.equal(encoder.substreams, 1);
  assert.throws(() => encoder.encode(Int32Array.of(40000, 0)), { kind: TruehdEncodeErrorKind.BadInput });
  assert.throws(() => encoder.encode(Int32Array.of(1)), { kind: TruehdEncodeErrorKind.BadInput });
  const pcm = integerTones(2, 16, 500);
  const units = [...encoder.encode(pcm), ...encoder.flush()];
  encoder.close();
  const decoded = decodeAll(m, new Uint8Array(Buffer.concat(units.map(({ data }) => data)))).pcm;
  assert.deepEqual(decoded, [...pcm.map((sample) => sample * 256)]);
});

test("the encoder writes MLP", { skip }, async () => {
  const m = await load();
  for (const [channels, bits] of [
    [2, 16],
    [6, 24],
  ]) {
    const pcm = integerTones(channels, bits, 6001);
    const { stream } = encodeAll(m, { isMlp: true, channels, bits }, pcm);
    const info = truehdProbe(m, stream);
    assert.equal(info.isMlp, true);
    assert.equal(info.channelMeaning, null);
    // MLP has no end-of-stream marker, so the zeros that fill the last unit stay.
    const decoded = decodeAll(m, stream).pcm;
    assert.deepEqual(decoded.slice(0, pcm.length), [...pcm.map((sample) => sample * 2 ** (24 - bits))]);
    assert.ok(decoded.slice(pcm.length).every((sample) => sample === 0));
  }
  assert.throws(() => new TruehdEncoder(m, { isMlp: true, channels: 8 }), { kind: TruehdEncodeErrorKind.InvalidConfig });
});

test("the rate target and the major sync interval reach the library", { skip }, async () => {
  const m = await load();
  const pcm = integerTones(2, 16, 48000);
  const options = { bits: 16, restartIntervalUnits: 8, majorSyncIntervalUnits: 64, targetBitrateBps: 4_000_000 };
  const { stream, stats } = encodeAll(m, options, pcm);
  assert.deepEqual(decodeAll(m, stream).pcm, [...pcm.map((sample) => sample * 256)]);
  assert.ok(stats.minHeadroomUs >= 0);
  const scanned = new TruehdScannedStream(m, stream, 0);
  assert.ok(scanned.info.majorSyncs < stats.restartIntervals);
  scanned.close();
  assert.throws(() => new TruehdEncoder(m, { targetBitrateBps: 1000 }), { kind: TruehdEncodeErrorKind.InvalidConfig });
});

const MEANING = {
  heavyDrcStartUpGain: -32,
  drcStartUpGain: 63,
  twochControlEnabled: true,
  sixchControlEnabled: true,
  eightchControlEnabled: true,
  twochDialogueNorm: 63,
  twochMixLevel: 62,
  sixchDialogueNorm: 31,
  sixchMixLevel: 61,
  sixchSourceFormat: 30,
  eightchDialogueNorm: 29,
  eightchMixLevel: 60,
  eightchSourceFormat: 59,
};

test("the encoder writes the channel meaning, and an edit changes it without changing the audio", { skip }, async () => {
  const m = await load();
  const { stream } = encodeAll(m, { channelMeaning: MEANING }, integerTones(2, 24, 6000));
  assert.deepEqual(truehdProbe(m, stream).channelMeaning, MEANING);

  const fixture = manifest.fixtures.find((candidate) => candidate.name === "truehd_m51_s24");
  const source = streamOf(fixture);
  const copy = Uint8Array.from(source);
  const whole = truehdEditChannelMeaning(m, source, MEANING);
  assert.deepEqual(source, copy, "the data given stays as it is");
  assert.equal(whole.data.length, source.length);
  assert.equal(whole.units, fixture.access_units);
  assert.ok(whole.majorSyncs > 0);
  assert.equal(whole.changed, whole.majorSyncs);
  assert.equal(whole.distinctBefore, 1);
  assert.equal(whole.skippedBytes, 0);
  assert.deepEqual(whole.after, MEANING);
  assert.deepEqual(whole.before, truehdProbe(m, source).channelMeaning);
  assert.equal(ffmpegSha256(decodeAll(m, whole.data).pcm), fixture.pcm_sha256);

  // A field that is not named stays.
  const one = truehdEditChannelMeaning(m, whole.data, { sixchDialogueNorm: 24 });
  assert.deepEqual(one.after, { ...MEANING, sixchDialogueNorm: 24 });
});

test("a channel meaning outside its field is refused, and so is an edit of MLP", { skip }, async () => {
  const m = await load();
  assert.throws(
    () => new TruehdEncoder(m, { channelMeaning: { twochDialogueNorm: 300 } }),
    (error) => error.kind === TruehdEncodeErrorKind.InvalidConfig && /dialogue/.test(error.detail),
  );
  const stream = (name) => streamOf(manifest.fixtures.find((candidate) => candidate.name === name));
  assert.throws(() => truehdEditChannelMeaning(m, stream("truehd_m51_s24"), { sixchMixLevel: 64 }), {
    kind: TruehdErrorKind.BadParameter,
  });
  assert.throws(() => truehdEditChannelMeaning(m, stream("mlp_m51_s24"), { sixchMixLevel: 1 }), {
    kind: TruehdErrorKind.Unsupported,
  });
  assert.throws(() => truehdEditChannelMeaning(m, new Uint8Array(64), {}), { kind: TruehdErrorKind.BadSync });
});

/** The channels `from` up to `to` of interleaved `pcm`. */
function channelsOf(pcm, channels, from, to) {
  return [...pcm].filter((_, i) => i % channels >= from && i % channels < to);
}

test("the objects of an Atmos stream come back with their audio and their positions", { skip }, async () => {
  const m = await load();
  for (const sampleRate of [48000, 96000]) {
    const encoder = new TruehdEncoder(m, {
      sampleRate,
      channels: 8,
      atmos: { channels: 4, dialogueNorm: 27, mixLevel: 5 },
    });
    assert.equal(encoder.inputChannels, 12);
    assert.equal(encoder.dynamicObjects, 3);
    assert.equal(encoder.substreams, 4);

    const pcm = integerTones(12, 24, 24000);
    const moved = {
      y: 0,
      z: 1,
      snap: true,
      zone: TruehdObjectZone.BackExcluded,
      enableElevation: false,
      width: 1,
      depth: 1,
      height: 1,
    };
    encoder.placeObjects([{ x: 0 }, { gain: 0.5 }, {}]);
    const units = encoder.encode(pcm.subarray(0, 12000 * 12));
    encoder.placeObjects([{ x: 1, ...moved }, { gain: 0.5 }, { gain: 0 }]);
    units.push(...encoder.encode(pcm.subarray(12000 * 12)), ...encoder.flush());
    encoder.close();

    const stream = new Uint8Array(Buffer.concat(units.map(({ data }) => data)));
    assert.equal(truehdProbe(m, stream).hasObjectSubstream, true);
    assert.deepEqual(decodeAll(m, stream).pcm, channelsOf(pcm, 12, 0, 8));
    const all = { presentation: TruehdPresentation.All };
    assert.deepEqual(decodeAll(m, stream, all).pcm, channelsOf(pcm, 12, 8, 12));

    const decoder = new TruehdDecoder(m, all);
    const updates = [];
    let start = 0;
    for (const { data } of units) {
      const decoded = decoder.decode(data);
      if (decoded.objectMetadata) {
        assert.equal(decoded.objectMetadata.bedChannels, 1);
        assert.deepEqual(decoded.objectMetadata.bedLabels, ["LFE"]);
        assert.equal(decoded.objectMetadata.dynamicObjects, 3);
        updates.push(...decoded.objectMetadata.updates.map((update) => ({ ...update, sample: start + update.sample })));
      }
      start += decoded.samples;
    }
    decoder.close();
    const before = updates.filter(({ sample }) => sample < 12000);
    const after = updates.filter(({ sample }) => sample >= 12000);
    assert.ok(before.length > 0 && after.length > 0);
    assert.ok(before.every(({ objects }) => objects[0].x < 0.01));
    const last = after.at(-1).objects;
    assert.ok(last[0].x > 0.99 && last[0].y < 0.01 && last[0].z > 0.99);
    assert.ok(last[0].width > 0.99 && last[0].depth > 0.99 && last[0].height > 0.99);
    assert.equal(last[0].snap, true);
    assert.equal(last[0].zone, TruehdObjectZone.BackExcluded);
    assert.equal(last[0].enableElevation, false);
    assert.ok(Math.abs(last[1].gainDb + 6) < 0.6);
    assert.equal(last[2].active, false);
  }
});

test("the presentations can be mixes of the objects", { skip }, async () => {
  const m = await load();
  const encoder = new TruehdEncoder(m, { channels: 8, verify: true, atmos: { bedMatrices: true } });
  assert.equal(encoder.inputChannels, 12);
  const pcm = integerTones(12, 21, 6000);
  const units = [...encoder.encode(pcm), ...encoder.flush()];
  const stats = encoder.stats();
  encoder.close();
  assert.equal(stats.verifiedUnits, units.length);
  assert.equal(stats.shapedIntervals, 0);
  assert.equal(stats.maxShapeBits, 0);
  const stream = new Uint8Array(Buffer.concat(units.map(({ data }) => data)));
  assert.deepEqual(decodeAll(m, stream, { presentation: TruehdPresentation.All }).pcm, [...pcm]);
});

test("the object layer's settings and the placements are checked", { skip }, async () => {
  const m = await load();
  const badInput = { kind: TruehdEncodeErrorKind.BadInput };
  const plain = new TruehdEncoder(m);
  assert.equal(plain.inputChannels, 2);
  assert.equal(plain.dynamicObjects, 0);
  assert.throws(() => plain.placeObjects([]), badInput);
  plain.close();

  const silent = new TruehdEncoder(m, { channels: 8, atmos: { channels: 2, lfe: false, emitObjectMetadata: false } });
  assert.equal(silent.inputChannels, 10);
  assert.equal(silent.dynamicObjects, 0);
  const units = [...silent.encode(integerTones(10, 24, 400)), ...silent.flush()];
  const decoder = new TruehdDecoder(m);
  assert.equal(decoder.decode(units[0].data).objectMetadata, null);
  decoder.close();
  silent.close();

  const encoder = new TruehdEncoder(m, { channels: 8, atmos: { channels: 3 } });
  for (const placements of [[{}], [{}, { x: NaN }], [{}, { gain: -1 }], [{}, { zone: 6 }]]) {
    assert.throws(() => encoder.placeObjects(placements), badInput, JSON.stringify(placements));
  }
  encoder.placeObjects([{}, {}]);
  encoder.close();

  for (const atmos of [{ channels: 17 }, { channels: 1 }, { dialogueNorm: 32 }, { mixLevel: -1 }]) {
    assert.throws(
      () => new TruehdEncoder(m, { channels: 8, atmos }),
      { kind: TruehdEncodeErrorKind.InvalidConfig },
      JSON.stringify(atmos),
    );
  }
  assert.throws(() => new TruehdEncoder(m, { channels: 8, sampleRate: 44100, atmos: {} }));
});
