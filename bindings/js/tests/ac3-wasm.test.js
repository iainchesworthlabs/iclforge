// The compiled AC-3 module (apps/demos/wasm's `iclforge_wasm_ac3`): every option of the two
// encoders held to a change in the stream or to a field that is read back, and the metadata edits.
// It is the one test where ac3.ts, ac3_bindings.cpp and the library meet; ac3.test.js checks ac3.ts
// alone over a stand-in.
//
// It runs when ICLFORGE_AC3_WASM names the glue (`iclforge_ac3.js`, written by the wasm-emscripten
// preset to bin/wasm_ac3_module/) and is skipped, with that said, when it does not.

import {test} from 'node:test';
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {resolve} from 'node:path';
import {ac3EditStreamMetadata, ac3InsertStreamMetadata, ac3ReadFrameMetadata, Ac3Acmod, Ac3BitstreamMode, Ac3CentreMixLevel, Ac3DownmixMode, Ac3DrcProfile, Ac3EditErrorKind, Ac3EncodeError, Ac3EncodeErrorKind, Ac3Encoder, Ac3MixDefinition, Ac3MixLevel, Ac3RoomType, Ac3SearchCriterion, Ac3SurroundExMode, Ac3SurroundMixLevel, Ac3SurroundMode,} from '../dist/ac3.js';

const glue = process.env.ICLFORGE_AC3_WASM;
const skip = glue ? false : 'ICLFORGE_AC3_WASM does not name the built iclforge_ac3.js';

let module = null;

async function load() {
    if (module === null) {
        const factory = createRequire(import.meta.url)(resolve(glue));
        module = await factory();
    }
    return module;
}

/**
 * Frame `index` of a tone and a little noise, a pitch of its own to each channel, at the level that
 * `levelAt` gives for a position in the frame from 0 to 1.
 */
function tones(channels, samples, index, levelAt) {
    let state = index + 1;
    return Array.from(
        {length: channels},
        (_, channel) => Float32Array.from(
            {length: samples},
            (_, i) => {
                state = (Math.imul(state, 1103515245) + 12345) | 0;
                const tone = Math.sin((index * samples + i) * (0.03 + 0.021 * channel));
                return levelAt(i / samples) * (tone + state / 2 ** 33);
            }),
    );
}

/** Sound with an attack in the middle of each frame. */
const sound = (channels, samples, index) =>
    tones(channels, samples, index, (at) => (at > 0.5 ? 0.4 : 0.02));

/** The same at one level. An attack turns off coupling and the adaptive hybrid transform. */
const steady = (channels, samples, index) => tones(channels, samples, index, () => 0.2);

function encodeFrames(m, options, count = 3, source = sound) {
    const encoder = new Ac3Encoder(m, options);
    const frames = Array.from(
        {length: count},
        (_, index) =>
            encoder.encodeFrame(source(encoder.channelCount, encoder.samplesPerFrame, index)),
    );
    encoder.close();
    return frames;
}

const joined = (frames) => new Uint8Array(Buffer.concat(frames));

/** The syncframes of `stream`, by the length that each one states. */
function splitFrames(m, stream) {
    const frames = [];
    for (let at = 0; at < stream.length; at += frames.at(-1).length) {
        frames.push(stream.subarray(at, at + ac3ReadFrameMetadata(m, stream.subarray(at)).bytes));
    }
    return frames;
}

const SURROUND = {
    acmod: Ac3Acmod.Front3Surround2,
    lfe: true,
    bitrateKbps: 384
};

test('the defaults are those of the library', {skip}, async () => {
    const m = await load();
    for (const eac3 of [false, true]) {
        const encoder = new Ac3Encoder(m, {eac3});
        assert.equal(encoder.channelCount, 2);
        assert.equal(encoder.samplesPerFrame, 1536);
        assert.ok(encoder.latencySamples > 0);
        encoder.close();
        const [frame] = encodeFrames(m, {eac3}, 1);
        assert.equal(frame.length, 768, '192 kbit/s at 48 kHz');
        const read = ac3ReadFrameMetadata(m, frame);
        assert.equal(read.eac3, eac3);
        assert.equal(read.bytes, frame.length);
        assert.equal(read.sampleRate, 48000);
        assert.equal(read.acmod, Ac3Acmod.Stereo);
        assert.equal(read.lfe, false);
        assert.equal(read.dialnorm, 31);
        assert.equal(read.blocksPerFrame, 6);
        assert.equal(read.compr, null);
        assert.equal(read.mix, null);
    }
});

test('a frame that was returned stays as it is', {skip}, async () => {
    const m = await load();
    const encoder = new Ac3Encoder(m);
    const first = encoder.encodeFrame(sound(2, 1536, 0));
    const copy = Uint8Array.from(first);
    encoder.encodeFrame(sound(2, 1536, 1));
    encoder.close();
    assert.deepEqual(first, copy);
});

test('the fields of the header read back', {skip}, async () => {
    const m = await load();
    const [ac3] = encodeFrames(
        m,
        {
            ...SURROUND,
            sampleRate: 44100,
            dialnorm: 24,
            heavy: {},
            cmixlev: Ac3CentreMixLevel.Minus6dB,
            surmixlev: Ac3SurroundMixLevel.Silent,
            info: {bsmod: Ac3BitstreamMode.MusicAndEffects},
        },
        1,
    );
    const read = ac3ReadFrameMetadata(m, ac3);
    assert.equal(read.sampleRate, 44100);
    assert.equal(read.acmod, Ac3Acmod.Front3Surround2);
    assert.equal(read.lfe, true);
    assert.equal(read.dialnorm, 24);
    assert.notEqual(read.compr, null);
    assert.equal(read.cmixlev, Ac3CentreMixLevel.Minus6dB);
    assert.equal(read.surmixlev, Ac3SurroundMixLevel.Silent);
    assert.equal(read.bsmod, Ac3BitstreamMode.MusicAndEffects);

    const mixing = {
        dmixmod: Ac3DownmixMode.LoRo,
        ltrtcmixlev: Ac3MixLevel.Minus1_5dB,
        lorocmixlev: Ac3MixLevel.Minus4_5dB,
        ltrtsurmixlev: Ac3MixLevel.Silent,
        lorosurmixlev: Ac3MixLevel.Minus6dB,
        lfemixlevcod: 5,
    };
    const [eac3] = encodeFrames(m, {...SURROUND, eac3: true, mixing}, 1);
    assert.deepEqual(ac3ReadFrameMetadata(m, eac3).mix, mixing);

    const stereo = {bsmod: Ac3BitstreamMode.CompleteMain, dsurmod: Ac3SurroundMode.DolbySurround};
    const [two] = encodeFrames(m, {eac3: true, info: stereo}, 1);
    assert.equal(ac3ReadFrameMetadata(m, two).dsurmod, Ac3SurroundMode.DolbySurround);

    const dual = {acmod: Ac3Acmod.DualMono, dialnorm: 20, dialnorm2: 25, heavy: {}, heavy2: {}};
    for (const options of [dual, {...dual, eac3: true}]) {
        const both = ac3ReadFrameMetadata(m, encodeFrames(m, options, 1)[0]);
        assert.equal(both.dialnorm2, 25);
        assert.notEqual(both.compr2, null);
    }
});

/** Each of `cases` gives a stream that `base` does not. */
function changes(m, base, cases, source = sound) {
    const plain = joined(encodeFrames(m, base, 3, source));
    for (const [name, options] of Object.entries(cases)) {
        assert.notDeepEqual(joined(encodeFrames(m, {...base, ...options}, 3, source)), plain, name);
    }
}

test('every option that is common to the codecs reaches the library', {skip}, async () => {
    const m = await load();
    for (const eac3 of [false, true]) {
        const base = {...SURROUND, eac3};
        changes(m, base, {
            bitrateKbps: {bitrateKbps: 448},
            chbwcod: {chbwcod: 10},
            fgaincod: {fgaincod: 1},
            drc: {drc: Ac3DrcProfile.Speech},
            search: {search: Ac3SearchCriterion.Distortion},
            dither: {dither: false},
            info: {info: {copyrightb: true}},
            origbs: {info: {origbs: false}},
            audprod: {info: {audprod: {mixlevel: 25, roomtyp: Ac3RoomType.SmallRoomFlat}}},
        });
        const low = {...base, bitrateKbps: 224};
        changes(m, low, {coupling: {coupling: true}}, steady);
        changes(m, {...low, coupling: true}, {cplbegf: {cplbegf: 9}}, steady);
        changes(
            m, {...base, drc: Ac3DrcProfile.FilmStandard}, {drc: {drc: Ac3DrcProfile.FilmLight}});
        changes(
            m, {...base, heavy: {}},
            {heavy: {heavy: {dialogueTargetDbfs: -10, peakCeilingDbfs: -9}}});
        const dual = {eac3, acmod: Ac3Acmod.DualMono, dialnorm2: 31};
        changes(
            m, dual,
            {drc2: {drc2: Ac3DrcProfile.Speech}, audprod2: {info: {audprod2: {mixlevel: 3}}}});
    }
});

test('every option of AC-3 alone reaches the library', {skip}, async () => {
    const m = await load();
    changes(m, SURROUND, {
        timecod1: {info: {timecod1: {hours: 1, minutes: 2, eightSeconds: 3}}},
        timecod2: {info: {timecod2: {seconds: 1, frames: 2, sixtyFourths: 3}}},
        langcod: {info: {langcod: true}},
        alternateBsi: {alternateBsi: {mix: {}}},
    });
    changes(m, {...SURROUND, bitrateKbps: 224, coupling: true}, {cplendf: {cplendf: 8}}, steady);
    changes(m, {...SURROUND, alternateBsi: {mix: {}, extended: {}}}, {
        mix: {alternateBsi: {mix: {dmixmod: Ac3DownmixMode.LtRt}, extended: {}}},
        dsurexmod: {alternateBsi: {mix: {}, extended: {dsurexmod: Ac3SurroundExMode.SurroundEx}}},
        encinfo: {alternateBsi: {mix: {}, extended: {encinfo: true}}},
    });
});

test('every option of E-AC-3 alone reaches the library', {skip}, async () => {
    const m = await load();
    const base = {...SURROUND, bitrateKbps: 256, eac3: true};
    changes(m, base, {
        spx: {spx: true},
        autoTools: {autoTools: true},
        transientPrenoise: {transientPrenoise: true},
        sourcefscod: {info: {sourcefscod: true}},
    });
    changes(m, {...base, coupling: true}, {enhanced: {enhanced: true}}, steady);
    changes(m, {...base, spx: true}, {
        spxbegf: {spxbegf: 1},
        spxAtten: {spxAtten: false},
        spxattencod: {spxattencod: 20},
    });
    changes(m, base, {aht: {aht: true}}, steady);
    changes(m, {...base, aht: true}, {gaqmod: {gaqmod: 0}}, steady);

    // The mixing data, each member on top of the ones it needs.
    const mix = (mixing) => ({mixing});
    const extended = {mixdef: Ac3MixDefinition.Extended};
    changes(m, {...base, mixing: {}}, {
        pgmscl: mix({pgmscl: 48}),
        extpgmscl: mix({extpgmscl: 40}),
        premix: mix({
            mixing: {
                mixdef: Ac3MixDefinition.Premix,
                premix: {premixcmpsel: 1, drcsrc: 1, premixcmpscl: 3}
            }
        }),
        reserved: mix({mixing: {mixdef: Ac3MixDefinition.Reserved, reserved: 77}}),
        blkmixcfginfo: mix({blkmixcfginfo: [1, null, 2, null, null, 3]}),
    });
    changes(m, {...base, mixing: {mixing: {...extended, external: {}, speech: {}}}}, {
        external: mix({mixing: {...extended, external: {left: 3}, speech: {}}}),
        auxiliary: mix({mixing: {...extended, external: {auxiliary: [4, null]}, speech: {}}}),
        speech: mix({mixing: {...extended, external: {}, speech: {spchdat: 9}}}),
        additional: mix({
            mixing: {
                ...extended,
                external: {},
                speech: {additional: {spchdat1: 1, more: {spchdat2: 2}}}
            },
        }),
    });
    const mono = {eac3: true, acmod: Ac3Acmod.Mono, bitrateKbps: 96, mixing: {pan: {}}};
    changes(m, mono, {pan: mix({pan: {panmean: 60}})});
    const dual = {eac3: true, acmod: Ac3Acmod.DualMono, dialnorm2: 31, mixing: {pan: {}, pan2: {}}};
    changes(
        m, dual,
        {pan2: mix({pan: {}, pan2: {panmean: 60}}), pgmscl2: mix({pan: {}, pan2: {}, pgmscl2: 9})});
});

test('a variable bit rate follows the sound, and a mean bit rate is held', {skip}, async () => {
    const m = await load();
    const encoder = new Ac3Encoder(m, {eac3: true, vbr: {quality: 0.5, maxKbps: 640}});
    const loud = encoder.encodeFrame(sound(2, 1536, 0));
    const silence = [new Float32Array(1536), new Float32Array(1536)];
    encoder.encodeFrame(silence);
    assert.ok(encoder.encodeFrame(silence).length < loud.length);
    encoder.close();

    const size = (vbr) => joined(encodeFrames(m, {eac3: true, vbr}, 6, steady)).length;
    assert.ok(size({quality: 0.4}) > size({quality: 0.2}));
    assert.ok(size({quality: 0.4, maxKbps: 96}) < size({quality: 0.4}));
    assert.ok(size({quality: 0.1, minKbps: 448}) > size({quality: 0.1}));

    const count = 40;
    const bytes =
        joined(encodeFrames(m, {eac3: true, vbr: {abr: {targetKbps: 192, windowFrames: 8}}}, count))
            .length;
    const kbps = (bytes * 8 * 48000) / (count * 1536) / 1000;
    assert.ok(Math.abs(kbps - 192) < 20, `${kbps} kbit/s`);
});

test('a short frame has 256 samples for each block', {skip}, async () => {
    const m = await load();
    for (const blocksPerFrame of [1, 2, 3, 6]) {
        const encoder = new Ac3Encoder(m, {eac3: true, blocksPerFrame, bitrateKbps: 384});
        assert.equal(encoder.samplesPerFrame, 256 * blocksPerFrame);
        const frame = encoder.encodeFrame(steady(2, 256 * blocksPerFrame, 0));
        encoder.close();
        assert.equal(frame.length, 256 * blocksPerFrame);
        assert.equal(ac3ReadFrameMetadata(m, frame).blocksPerFrame, blocksPerFrame);
    }
});

test('options that cannot be written are refused by name or by kind', {skip}, async () => {
    const m = await load();
    const refused = (options, kind, detail) => assert.throws(
        () => new Ac3Encoder(m, options),
        (error) =>
            error instanceof Ac3EncodeError && error.kind === kind && error.detail.includes(detail),
        JSON.stringify(options),
    );
    const argument = Ac3EncodeErrorKind.InvalidArgument;
    refused({vbr: {}}, argument, 'vbr is for E-AC-3 only');
    refused({eac3: true, cmixlev: 0}, argument, 'cmixlev is for AC-3 only');
    refused({sampleRate: 12345}, argument, 'sampleRate');
    refused({acmod: 8}, argument, 'acmod');
    refused({dialnorm: 1.5}, argument, 'dialnorm');
    refused({dialnorm: NaN}, argument, 'dialnorm');
    refused({bitrateKbps: -1}, argument, 'bitrateKbps');
    refused({eac3: true, blocksPerFrame: 4}, argument, 'blocksPerFrame');
    refused({info: {audprod: {roomtyp: 3}}}, argument, 'info.audprod.roomtyp');
    refused({eac3: true, mixing: {blkmixcfginfo: [1]}}, argument, 'mixing.blkmixcfginfo');
    refused(
        {eac3: true, mixing: {blkmixcfginfo: [1, 1, 1, 1, 1, 0.5]}}, argument,
        'mixing.blkmixcfginfo.5');
    refused({bitrateKbps: 193}, Ac3EncodeErrorKind.InvalidBitrate, '');
    refused({dialnorm: 32}, Ac3EncodeErrorKind.InvalidDialnorm, '');
    refused({info: {audprod: {mixlevel: 32}}}, Ac3EncodeErrorKind.InvalidBsi, '');
    refused({eac3: true, mixing: {pgmscl: 64}}, Ac3EncodeErrorKind.InvalidBsi, '');
});

test('input of another shape is refused, and the encoder goes on', {skip}, async () => {
    const m = await load();
    const encoder = new Ac3Encoder(m);
    const argument = {kind: Ac3EncodeErrorKind.InvalidArgument};
    assert.throws(() => encoder.encodeFrame([new Float32Array(1536)]), argument);
    assert.throws(
        () => encoder.encodeFrame([new Float32Array(1536), new Float32Array(10)]), argument);
    assert.deepEqual(encoder.encodeFrame(sound(2, 1536, 0)), encodeFrames(m, {}, 1)[0]);
    encoder.close();
});

test('an edit changes the fields that a stream has, and the length stays', {skip}, async () => {
    const m = await load();
    const stream = joined(encodeFrames(m, {dialnorm: 27}, 4));
    const copy = Uint8Array.from(stream);
    const {data, syncframes, changed} =
        ac3EditStreamMetadata(m, stream, {dialnorm: 20, bsmod: 1, dsurmod: 2});
    assert.deepEqual(stream, copy, 'the data given stays as it is');
    assert.deepEqual([syncframes, changed, data.length], [4, 4, stream.length]);
    for (const frame of splitFrames(m, data)) {
        const read = ac3ReadFrameMetadata(m, frame);
        assert.deepEqual([read.dialnorm, read.bsmod, read.dsurmod], [20, 1, 2]);
    }
    // The edit back gives the first stream again, so nothing else changed.
    assert.deepEqual(
        ac3EditStreamMetadata(m, data, {dialnorm: 27, bsmod: 0, dsurmod: 0}).data, stream);
});

test('a missing field is an error for an edit, and an insert adds it', {skip}, async () => {
    const m = await load();
    const edit = {compr: 0x20};
    const eac3 = joined(encodeFrames(m, {eac3: true}));
    assert.throws(() => ac3EditStreamMetadata(m, eac3, edit), {kind: Ac3EditErrorKind.FieldAbsent});
    const inserted = ac3InsertStreamMetadata(m, eac3, edit);
    assert.deepEqual([inserted.syncframes, inserted.changed], [3, 3]);
    assert.equal(inserted.data.length, eac3.length + inserted.addedBytes);
    for (const frame of splitFrames(m, inserted.data)) {
        assert.equal(ac3ReadFrameMetadata(m, frame).compr, 0x20);
    }

    const raised =
        ac3InsertStreamMetadata(m, joined(encodeFrames(m, {})), edit, {nextBitRate: true});
    assert.equal(raised.grown, 3);
    assert.equal(splitFrames(m, raised.data)[0].length, 896, '224 kbit/s');
});

test('bad values and bad data are refused', {skip}, async () => {
    const m = await load();
    const [stream] = encodeFrames(m, {}, 1);
    assert.throws(
        () => ac3EditStreamMetadata(m, stream, {dialnorm: 32}),
        {kind: Ac3EditErrorKind.OutOfRange});
    assert.throws(() => ac3EditStreamMetadata(m, stream, {compr: 256}), {
        kind: Ac3EditErrorKind.InvalidArgument,
        detail: 'compr is not a value of this field',
    });
    assert.throws(
        () => ac3InsertStreamMetadata(m, stream, {compr: -1}),
        {kind: Ac3EditErrorKind.InvalidArgument});
    assert.throws(
        () => ac3InsertStreamMetadata(m, stream, {dialnorm: 0}),
        {kind: Ac3EditErrorKind.OutOfRange});
    assert.throws(
        () => ac3ReadFrameMetadata(m, new Uint8Array(64)), {kind: Ac3EditErrorKind.BadSyncWord});
    assert.throws(
        () => ac3ReadFrameMetadata(m, stream.subarray(0, 100)), {kind: Ac3EditErrorKind.Truncated});
});
