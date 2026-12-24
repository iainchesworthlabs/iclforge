// The TrueHD demo page: encodes a WAV file or a made-up 5.1 mix and proves the result lossless, and
// plays a TrueHD or MLP stream. The codec is iclforge::truehd in WebAssembly, used through
// iclforge-wasm-decoder/truehd (`./package/` is bindings/js/dist/, docs/platforms/wasm.md).

import {
    loadTruehdModule, TruehdDecoder, TruehdEncoder, TruehdPresentation, truehdProbe, truehdScanUnits,
    TruehdScannedStream,
} from './package/truehd.js';
import {
    breathe, download, el, fillTable, formatKbps, formatSeconds, joinBytes, play, readIntegerWav, run,
    setStatus, stopPlayback, wireFilePicker, writeWav,
} from './page.js';

const PIECE = 24000; // frames of PCM an encoder is given between two redraws
const UNITS_A_TURN = 1200; // access units decoded between two redraws: a second at 48 kHz
const FULL_SCALE = 2 ** 23;

// By substream, the presentation that ends at it.
const PRESENTATIONS = [
    { presentation: TruehdPresentation.TwoChannel, label: 'The first substream' },
    { presentation: TruehdPresentation.SixChannel, label: 'The second substream' },
    { presentation: TruehdPresentation.EightChannel, label: 'The third substream' },
];

let module = null;
let stream = null; // { name, bytes, info, choices }

// --- Encoding ----------------------------------------------------------------

/** Encodes `source` ({ sampleRate, channels, bits, pcm }), and decodes the result to compare it. */
async function encode(name, source) {
    const { sampleRate, channels, bits, pcm } = source;
    const encoder = new TruehdEncoder(module, {
        sampleRate, channels, bits, downmix: el('fold').checked,
    });
    const chunks = [];
    let units = 0;
    try {
        const take = (made) => {
            units += made.length;
            chunks.push(...made.map(({ data }) => data));
        };
        for (let at = 0; at < pcm.length; at += PIECE * channels) {
            take(encoder.encode(pcm.subarray(at, at + PIECE * channels)));
            setStatus(`Encoding: ${Math.round((100 * at) / pcm.length)}%`);
            await breathe();
        }
        take(encoder.flush());
    } finally {
        encoder.close();
    }
    const bytes = joinBytes(chunks);
    showStream(name, bytes);

    const decoded = await decode(TruehdPresentation.Best);
    const shift = 2 ** (24 - bits); // the decoder gives 24-bit values, a narrower source in the high bits
    const same = decoded.pcm.length === pcm.length && decoded.pcm.every((sample, i) => sample === pcm[i] * shift);
    const sourceBytes = pcm.length * (bits / 8);
    const seconds = pcm.length / channels / sampleRate;
    fillTable(el('encodeTable'), [
        ['Source', `${channels} channels, ${bits}-bit, ${sampleRate.toLocaleString('en')} Hz, ${formatSeconds(seconds)}`],
        ['PCM', `${sourceBytes.toLocaleString('en')} bytes, ${formatKbps(sourceBytes, seconds)}`],
        ['TrueHD', `${bytes.length.toLocaleString('en')} bytes, ${formatKbps(bytes.length, seconds)}, ` +
            `${units.toLocaleString('en')} access units`],
        ['Size', `${((100 * bytes.length) / sourceBytes).toFixed(1)}% of the PCM`],
        ['Decoded again', same ? 'every sample is the source\'s' : 'the samples differ from the source'],
    ]);
    const verdict = el('encodeTable').rows[4].cells[1];
    verdict.id = 'verdict';
    verdict.className = same ? 'pass' : 'fail';
    el('encodePanel').hidden = false;
    setStatus(`Encoded ${name}: ${formatSeconds(seconds)} in ${bytes.length.toLocaleString('en')} bytes.`, !same);
}

/** Five seconds of 5.1 at 24 bits: a phrase that goes round the room, over a low bed. */
function example() {
    const sampleRate = 48000;
    const channels = 6;
    const seconds = 5;
    const round = [0, 2, 1, 5, 4]; // L C R Rs Ls: once a beat, clockwise
    const notes = [392, 440, 523.3, 587.3, 659.3];
    const pcm = new Int32Array(seconds * sampleRate * channels);
    for (let n = 0; n < seconds * sampleRate; n++) {
        const t = n / sampleRate;
        const beat = Math.floor(t * 2.5);
        const into = t * 2.5 - beat;
        const bed = 0.08 * Math.sin(2 * Math.PI * 110 * t);
        const note = 0.3 * Math.min(1, into * 40) * Math.exp(-4 * into)
            * Math.sin(2 * Math.PI * notes[beat % notes.length] * t);
        for (let c = 0; c < channels; c++) {
            const own = c === 3 ? 0.15 * Math.sin(2 * Math.PI * 55 * t) : bed;
            const sample = own + (c === round[beat % round.length] ? note : 0);
            pcm[n * channels + c] = Math.round(sample * (FULL_SCALE - 1));
        }
    }
    return { sampleRate, channels, bits: 24, pcm };
}

// --- The stream --------------------------------------------------------------

function showStream(name, bytes) {
    stopPlayback();
    const probed = truehdProbe(module, bytes);
    const scanned = new TruehdScannedStream(module, bytes);
    const { info } = scanned;
    const seekPoints = scanned.restarts().length;
    scanned.close();

    const choices = PRESENTATIONS.slice(0, Math.min(probed.substreams, 3))
        .map(({ presentation, label }, substream) => ({
            presentation, label, channels: probed.channels[substream],
        }));
    stream = { name, bytes, info, choices };
    fillTable(el('streamTable'), [
        ['Codec', probed.isMlp ? 'MLP' : 'TrueHD'],
        ['Length', formatSeconds(info.durationSeconds)],
        ['Sample rate', `${info.sampleRate.toLocaleString('en')} Hz`],
        ['Substreams', String(info.substreams)],
        ['Object audio', info.hasObjectSubstream ? 'yes; this page plays the channel presentations' : 'no'],
        ['Access units', `${info.units.toLocaleString('en')} of ${info.samplesPerUnit} samples`],
        ['Rate', `${info.variableRate ? 'variable' : 'constant'}, ${formatKbps(info.unitBytes, info.durationSeconds)}`],
        ['Places to seek to', seekPoints.toLocaleString('en')],
        ['Bytes in no unit', info.skippedBytes.toLocaleString('en')],
    ]);
    const choice = el('presentation');
    choice.replaceChildren(...choices.map(({ label, channels }, index) =>
        new Option(`${label} (${channels} ${channels === 1 ? 'channel' : 'channels'})`, String(index))));
    choice.value = String(choices.length - 1);
    fillTable(el('decodeTable'), []);
    el('encodePanel').hidden = true;
    el('streamPanel').hidden = false;
    el('playPanel').hidden = false;
    setStatus(`${name}: ${formatSeconds(info.durationSeconds)} of ${probed.isMlp ? 'MLP' : 'TrueHD'}.`);
}

/** The whole stream through a decoder: interleaved 24-bit samples. */
async function decode(presentation) {
    const decoder = new TruehdDecoder(module, { presentation, lenient: true });
    try {
        const { units } = truehdScanUnits(module, stream.bytes);
        const pieces = [];
        let last = null;
        for (const [index, unit] of units.entries()) {
            const decoded = decoder.decode(unit);
            if (decoded) {
                last = decoded;
                pieces.push(decoded.pcm);
            }
            if (index % UNITS_A_TURN === 0) {
                setStatus(`Decoding: ${Math.round((100 * index) / units.length)}%`);
                await breathe();
            }
        }
        if (!last) throw new Error('cannot decode this stream: no unit gives audio');
        const pcm = new Int32Array(pieces.reduce((total, piece) => total + piece.length, 0));
        let at = 0;
        for (const piece of pieces) {
            pcm.set(piece, at);
            at += piece.length;
        }
        return { pcm, channels: last.channels, sampleRate: last.sampleRate, layout: last.layout, counters: decoder.counters() };
    } finally {
        decoder.close();
    }
}

/** Decodes the choice at `index` and says what the decoder's own checks found. */
async function decodeChoice(index) {
    const decoded = await decode(stream.choices[index].presentation);
    const { counters, layout, pcm, channels } = decoded;
    const failures = counters.losslessCheckFailures + counters.checkFailures;
    fillTable(el('decodeTable'), [
        ['Decoded', `${layout.join(' ') || `${channels} channels`}, ${(pcm.length / channels).toLocaleString('en')} samples a channel`],
        ['Lossless checks', `${counters.losslessChecksOk.toLocaleString('en')} passed, ` +
            `${counters.losslessCheckFailures.toLocaleString('en')} failed`],
        ['Other checks', `${counters.checkFailures.toLocaleString('en')} failed`],
    ]);
    el('decodeTable').rows[1].cells[1].className = failures === 0 ? 'pass' : 'fail';
    return decoded;
}

const chosen = () => Number(el('presentation').value);

async function decodeAndPlay() {
    let index = chosen();
    // Web Audio has no speaker positions for eight channels; the substream before it is the 5.1.
    if (stream.choices[index].channels > 6 && index > 0) index -= 1;
    const { pcm, channels, sampleRate, layout } = await decodeChoice(index);
    const planar = Array.from({ length: channels }, (_, c) =>
        Float32Array.from({ length: pcm.length / channels }, (_unused, n) => pcm[n * channels + c] / FULL_SCALE));
    const what = `${stream.name} (${layout.join(' ') || `${channels} channels`})`;
    await play(planar, sampleRate, () => setStatus(`Played ${what}.`));
    setStatus(`Playing ${what}.`);
}

// --- The page ----------------------------------------------------------------

el('exampleBtn').addEventListener('click', () => run(() => encode('example', example())));
el('playBtn').addEventListener('click', () => run(decodeAndPlay));
el('stopBtn').addEventListener('click', () => {
    stopPlayback();
    setStatus('Stopped.');
});
el('streamBtn').addEventListener('click', () => {
    download([stream.bytes], `${stream.name}.${stream.info.isMlp ? 'mlp' : 'thd'}`);
});
el('wavBtn').addEventListener('click', () => run(async () => {
    const { pcm, channels, sampleRate } = await decodeChoice(chosen());
    download([writeWav(pcm, channels, sampleRate)], `${stream.name}.wav`);
    setStatus(`Wrote ${stream.name}.wav.`);
}));
wireFilePicker(async (file) => {
    const bytes = new Uint8Array(await file.arrayBuffer());
    if (/\.wav$/i.test(file.name)) {
        await encode(file.name.replace(/\.wav$/i, ''), readIntegerWav(bytes));
    } else {
        showStream(file.name.replace(/\.(thd|mlp)$/i, ''), bytes);
    }
});

run(async () => {
    setStatus('Loading the codec...');
    module = await loadTruehdModule(new URL('iclforge_truehd.js', import.meta.url).href);
    setStatus('Ready.');
});
