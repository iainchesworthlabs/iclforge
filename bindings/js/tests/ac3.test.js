// ac3.ts, run in Node over a stand-in for the Embind module (the compiled one is
// ac3-wasm.test.js's). What is checked here is what ac3.ts itself does: that the options reach the
// native calls as given, that a native `{ error, message, detail }` becomes the right exception,
// and that close() releases once. The glue loading is ac4.test.js's harness, with a data: URL in
// place of blob:, which Node cannot import.

import {test} from 'node:test';
import assert from 'node:assert/strict';
import {ac3EditStreamMetadata, ac3InsertStreamMetadata, ac3ReadFrameMetadata, Ac3EditError, Ac3EditErrorKind, Ac3EncodeError, Ac3EncodeErrorKind, Ac3Encoder, loadAc3Module,} from '../dist/ac3.js';

const GLUE_URL = 'https://example.test/wasm/iclforge_ac3.js';
const fetched = [];
const revoked = [];
let factoryArgs = null;
let fakeModule = null;

globalThis.__ac3FakeFactory = async (overrides) => {
    factoryArgs = overrides;
    return fakeModule;
};
globalThis.fetch = async (url) => {
    fetched.push(String(url));
    return {text: async () => 'var createIclForgeAc3Module = globalThis.__ac3FakeFactory;'};
};
const RealBlob = globalThis.Blob;
globalThis.Blob = class extends RealBlob {
    constructor(parts, options) {
        super(parts, options);
        this.source = parts.join('');
    }
};
URL.createObjectURL = (blob) =>
    `data:text/javascript;base64,${Buffer.from(blob.source).toString('base64')}`;
URL.revokeObjectURL = (url) => revoked.push(url);

/**
 * The native module ac3_bindings.cpp builds, scripted: what each call returns is set by the test.
 */
function makeFake(script = {}) {
    const log = {options: [], frames: [], calls: [], deleted: 0};
    const module = {
        Ac3Encoder: class {
            constructor(options) { log.options.push(options); } failure() {
                return script.createFailure ?? null;
            } encodeFrame(channels) {
                log.frames.push(channels);
                return script.frame ?? Uint8Array.of(0x0b, 0x77);
            } channelCount() { return 2; } samplesPerFrame() { return 1536; } latencySamples() {
                return 1792;
            } delete () { log.deleted += 1; }
        },
        readFrameMetadata(...args) {
            log.calls.push(['readFrameMetadata', ...args]);
            return script.read ?? {dialnorm: 27};
        },
        editStreamMetadata(...args) {
            log.calls.push(['editStreamMetadata', ...args]);
            return script.edit ?? {changed: 1};
        },
        insertStreamMetadata(...args) {
            log.calls.push(['insertStreamMetadata', ...args]);
            return script.insert ?? {grown: 1};
        },
    };
    return {module, log};
}

test(
    'loadAc3Module fetches the glue, resolves the wasm beside it, and returns the module',
    async () => {
        fakeModule = makeFake().module;
        assert.equal(await loadAc3Module(GLUE_URL), fakeModule);
        assert.deepEqual(fetched, [GLUE_URL]);
        assert.equal(
            factoryArgs.locateFile('iclforge_ac3.wasm'),
            'https://example.test/wasm/iclforge_ac3.wasm');
        assert.equal(revoked.length, 1);
    });

test('Ac3Encoder passes its options and its input on as given, and close releases once', () => {
    const {module, log} = makeFake();
    const options = {eac3: true, vbr: {quality: 0.4}};
    const encoder = new Ac3Encoder(module, options);
    assert.equal(log.options[0], options);
    assert.deepEqual(
        [encoder.channelCount, encoder.samplesPerFrame, encoder.latencySamples], [2, 1536, 1792]);
    const channels = [new Float32Array(1536), new Float32Array(1536)];
    assert.deepEqual(encoder.encodeFrame(channels), Uint8Array.of(0x0b, 0x77));
    assert.equal(log.frames[0], channels);
    encoder.close();
    encoder.close();
    assert.equal(log.deleted, 1);
    // A field left out keeps the C++ struct's default, so nothing is filled in here.
    assert.ok(new Ac3Encoder(module));
    assert.deepEqual(log.options[1], {});
});

test('options that are refused are thrown, and the native object released', () => {
    const {module, log} = makeFake({
        createFailure: {error: -1, message: 'invalid option', detail: 'vbr is for E-AC-3 only'},
    });
    assert.throws(
        () => new Ac3Encoder(module, {}),
        (error) => error instanceof Ac3EncodeError && error.name === 'Ac3EncodeError' &&
            error.kind === Ac3EncodeErrorKind.InvalidArgument &&
            error.message === 'invalid option: vbr is for E-AC-3 only',
    );
    assert.equal(log.deleted, 1);
});

test('a failure of kind 0 is still a failure, and one without detail says only its message', () => {
    const {module} = makeFake({frame: {error: 0, message: 'bit rate', detail: ''}});
    assert.throws(() => new Ac3Encoder(module).encodeFrame([]), {
        name: 'Ac3EncodeError',
        kind: Ac3EncodeErrorKind.InvalidBitrate,
        message: 'bit rate',
    });
});

test(
    'the metadata functions pass their arguments on, and an insert keeps the bit rate by default',
    () => {
        const {module, log} = makeFake();
        const bytes = Uint8Array.of(1);
        const edit = {dialnorm: 24};
        assert.deepEqual(ac3ReadFrameMetadata(module, bytes), {dialnorm: 27});
        assert.deepEqual(ac3EditStreamMetadata(module, bytes, edit), {changed: 1});
        assert.deepEqual(ac3InsertStreamMetadata(module, bytes, edit), {grown: 1});
        ac3InsertStreamMetadata(module, bytes, edit, {nextBitRate: true});
        assert.deepEqual(log.calls, [
            ['readFrameMetadata', bytes],
            ['editStreamMetadata', bytes, edit],
            ['insertStreamMetadata', bytes, edit, false],
            ['insertStreamMetadata', bytes, edit, true],
        ]);
    });

test('a failure of a metadata function is an Ac3EditError of its kind', () => {
    const failure = {error: Ac3EditErrorKind.FieldAbsent, message: 'absent', detail: ''};
    const {module} = makeFake({
        read: failure,
        edit: failure,
        insert: {error: -1, message: 'invalid option', detail: 'compr'}
    });
    const matches = (kind, message) => (error) => error instanceof Ac3EditError &&
        error.name === 'Ac3EditError' && error.kind === kind && error.message === message;
    const bytes = new Uint8Array(1);
    assert.throws(
        () => ac3ReadFrameMetadata(module, bytes), matches(Ac3EditErrorKind.FieldAbsent, 'absent'));
    assert.throws(
        () => ac3EditStreamMetadata(module, bytes, {}),
        matches(Ac3EditErrorKind.FieldAbsent, 'absent'));
    assert.throws(
        () => ac3InsertStreamMetadata(module, bytes, {}),
        matches(Ac3EditErrorKind.InvalidArgument, 'invalid option: compr'),
    );
});
