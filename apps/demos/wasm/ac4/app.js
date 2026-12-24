// The AC-4 demo page: encodes a WAV file or a made-up broadcast mix, and plays an AC-4 stream with
// the presentation and the output processing chosen. The codec is iclforge::ac4 in WebAssembly, used
// through iclforge-wasm-decoder/ac4 (`./package/` is bindings/js/dist/, docs/platforms/wasm.md).

import {
    Ac4ContentClassifier, Ac4Decoder, Ac4Encoder, loadAc4Module, scanSyncFrames, syncFrame,
} from './package/ac4.js';
import {
    breathe, download, el, fillTable, formatKbps, formatSeconds, joinBytes, play, run, setStatus,
    stopPlayback, wireFilePicker,
} from './page.js';

const SAMPLE_RATE = 48000;
const PIECE = 48000; // samples an encoder is given between two redraws
const FRAMES_A_TURN = 24; // frames decoded between two redraws

let module = null;
let stream = null; // { name, frames: Uint8Array[] of raw frames, seconds }

// --- Encoding ----------------------------------------------------------------

async function encode(name, options, channels) {
    const encoder = new Ac4Encoder(module, options);
    try {
        if (encoder.constructionError) throw new Error(`cannot encode this: ${encoder.constructionError}`);
        const frames = [];
        const take = (made) => {
            if (encoder.error) throw new Error(`cannot encode this: ${encoder.error}`);
            frames.push(...made.map(({ data }) => data));
        };
        const length = channels[0].length;
        for (let at = 0; at < length; at += PIECE) {
            take(encoder.encode(channels.map((channel) => channel.subarray(at, at + PIECE))));
            setStatus(`Encoding: ${Math.round((100 * Math.min(at + PIECE, length)) / length)}%`);
            await breathe();
        }
        take(encoder.flush());
        return showStream(name, frames);
    } finally {
        encoder.close();
    }
}

/** A tone with a soft start and end every `period` seconds, silent for the rest of it. */
function phrases(seconds, notes, period, sounding, amplitude) {
    return Float32Array.from({ length: seconds * SAMPLE_RATE }, (_, n) => {
        const t = n / SAMPLE_RATE;
        const into = t % period;
        if (into >= sounding) return 0;
        const hz = notes[Math.floor(t / period) % notes.length];
        const edge = Math.min(1, into / 0.02, (sounding - into) / 0.02);
        return amplitude * edge * Math.sin(2 * Math.PI * hz * t);
    });
}

/**
 * Four signals in place of a programme's parts, each at a pitch of its own so that the ear can tell
 * which of them a presentation plays: a stereo bed, two dialogues and an audio description.
 */
function exampleParts(seconds) {
    const bed = [[110, 146.8], [164.8, 220]].map(([low, high]) => {
        const a = phrases(seconds, [low], 2, 2, 0.12);
        const b = phrases(seconds, [high], 2, 2, 0.08);
        return a.map((sample, n) => sample + b[n]);
    });
    return [
        ...bed,
        phrases(seconds, [523.3, 587.3, 659.3], 0.5, 0.3, 0.25),
        phrases(seconds, [784, 698.5, 784], 0.5, 0.3, 0.25),
        phrases(seconds, [1318.5], 2, 0.4, 0.2),
    ];
}

const EXAMPLE = {
    bitrateKbps: 448,
    dialnormDb: -23,
    drc: { modes: [{ id: 0 }, { id: 1 }, { id: 2 }, { id: 3 }] },
    substreams: [
        { channels: 2, bitrateKbps: 192, content: Ac4ContentClassifier.MusicAndEffects },
        { channels: 1, bitrateKbps: 96, content: Ac4ContentClassifier.Dialogue, language: 'en',
          dialogue: { maxGainDb: 9 } },
        { channels: 1, bitrateKbps: 96, content: Ac4ContentClassifier.Dialogue, language: 'de',
          dialogue: { maxGainDb: 9 } },
        { channels: 1, bitrateKbps: 64, content: Ac4ContentClassifier.VisuallyImpaired, language: 'en' },
    ],
    presentations: [
        { config: 0, substreams: [0, 1], presentationId: 1, name: 'English' },
        { config: 0, substreams: [0, 2], presentationId: 2, name: 'Deutsch' },
        { config: 3, substreams: [0, 1, 3], presentationId: 3, name: 'English, described',
          associated: { mainDb: -6 } },
        { substreams: [0], presentationId: 4, name: 'Music and effects' },
    ],
};

async function encodeExample() {
    await encode('example', EXAMPLE, exampleParts(8));
}

async function encodeWav(file, bytes) {
    // The browser reads the file and resamples it to the rate the stream is coded at.
    const audio = await new OfflineAudioContext(1, 1, SAMPLE_RATE).decodeAudioData(bytes.buffer);
    const channels = Array.from({ length: audio.numberOfChannels }, (_, c) => audio.getChannelData(c));
    if (![1, 2, 6].includes(channels.length)) {
        throw new Error(`this page encodes mono, stereo and 5.1; the file has ${channels.length} channels`);
    }
    // A 5.1 WAV file's order is AC-4's: L R C LFE Ls Rs.
    await encode(file.name.replace(/\.wav$/i, ''), {
        channels: channels.length,
        bitrateKbps: Number(el('bitrate').value),
    }, channels);
}

// --- The stream --------------------------------------------------------------

function openAc4(file, bytes) {
    const { frames, stoppedAt } = scanSyncFrames(module, bytes);
    if (frames.length === 0) {
        throw new Error('this is not an AC-4 elementary stream (a file of sync frames)');
    }
    const damaged = frames.filter(({ crcOk }) => crcOk === false).length;
    showStream(file.name.replace(/\.ac4$/i, ''), frames.map(({ rawFrame }) => rawFrame));
    const notes = [];
    if (damaged > 0) notes.push(`${damaged} frames fail their CRC`);
    if (stoppedAt !== null) notes.push(`the file stops being AC-4 at byte ${stoppedAt.toLocaleString('en')}`);
    if (notes.length > 0) setStatus(`${el('status').textContent} Note: ${notes.join('; ')}.`);
}

function showStream(name, frames) {
    stopPlayback();
    const decoder = new Ac4Decoder(module);
    try {
        // Up to the first frame with output: a stream can be cut before its first I-frame.
        let first = null;
        for (const frame of frames) {
            first = decoder.decodeFrame(frame);
            if (first) break;
        }
        if (!first) throw new Error(`cannot decode this stream: ${decoder.refusalReason || 'no frame gives audio'}`);

        const seconds = (frames.length * first.samples) / first.sampleRate;
        const bytes = frames.reduce((total, frame) => total + frame.length, 0);
        stream = { name, frames, seconds };
        fillTable(el('streamTable'), [
            ['Length', formatSeconds(seconds)],
            ['Frames', frames.length.toLocaleString('en')],
            ['Sample rate', `${first.sampleRate.toLocaleString('en')} Hz`],
            ['Size', `${bytes.toLocaleString('en')} bytes, ${formatKbps(bytes, seconds)}`],
            ['Objects', String(first.objects.length)],
        ]);

        const presentations = decoder.presentations;
        fillTable(el('presentationTable'), presentations.map((p) => [
            p.presentationId ?? '-',
            p.name || '-',
            p.language || '-',
            p.speakers.join(' ') || '-',
            p.mdCompat ?? '-',
            !p.decodable ? 'not decodable here' : p.enabled ? 'enabled' : 'disabled',
        ]));
        const choice = el('presentation');
        choice.replaceChildren(...presentations.filter((p) => p.selectable).map((p) => {
            const label = [p.name || `Presentation ${p.presentationId ?? p.index}`, p.language].filter(Boolean);
            return new Option(label.join(' - '), String(p.index));
        }));
        choice.value = String(first.presentation);
        el('streamPanel').hidden = false;
        el('playPanel').hidden = false;
        setStatus(`${name}: ${formatSeconds(seconds)}, ${presentations.length} ` +
            `${presentations.length === 1 ? 'presentation' : 'presentations'}.`);
    } finally {
        decoder.close();
    }
}

/** The whole stream through a decoder with the page's settings: planar channels. */
async function decode() {
    const decoder = new Ac4Decoder(module, {
        presentation: { index: Number(el('presentation').value) },
    });
    decoder.setOutput({
        downmix: Number(el('downmix').value),
        drc: Number(el('drc').value),
        dialogueEnhancementDb: Number(el('dialogue').value),
    });
    try {
        const pieces = [];
        let sampleRate = 0;
        let speakers = [];
        let failed = 0;
        for (const [index, frame] of stream.frames.entries()) {
            const decoded = decoder.decodeFrame(frame);
            if (decoded && decoded.channels.length > 0) {
                ({ sampleRate, speakers } = decoded);
                // decodeFrame()'s channels are views that the next call writes over.
                pieces.push(decoded.channels.map((channel) => channel.slice()));
            } else {
                failed += 1;
            }
            if (index % FRAMES_A_TURN === 0) {
                setStatus(`Decoding: ${Math.round((100 * index) / stream.frames.length)}%`);
                await breathe();
            }
        }
        if (pieces.length === 0) throw new Error(`cannot decode this stream: ${decoder.refusalReason}`);
        const length = pieces.reduce((total, [first]) => total + first.length, 0);
        const channels = speakers.map((_, c) => {
            const out = new Float32Array(length);
            let at = 0;
            for (const piece of pieces) {
                if (piece[c]) out.set(piece[c], at);
                at += piece[0].length;
            }
            return out;
        });
        return { channels, sampleRate, speakers, failed };
    } finally {
        decoder.close();
    }
}

async function decodeAndPlay() {
    const { channels, sampleRate, speakers, failed } = await decode();
    const what = `${el('presentation').selectedOptions[0]?.text ?? 'the stream'} (${speakers.join(' ')})`;
    await play(channels, sampleRate, () => setStatus(`Played ${what}.`));
    setStatus(`Playing ${what}.${failed > 0 ? ` ${failed} frames gave no audio.` : ''}`);
}

// --- The page ----------------------------------------------------------------

el('exampleBtn').addEventListener('click', () => run(encodeExample));
el('playBtn').addEventListener('click', () => run(decodeAndPlay));
el('stopBtn').addEventListener('click', () => {
    stopPlayback();
    setStatus('Stopped.');
});
el('downloadBtn').addEventListener('click', () => {
    download([joinBytes(stream.frames.map((frame) => syncFrame(module, frame, true)))], `${stream.name}.ac4`);
});
wireFilePicker(async (file) => {
    const bytes = new Uint8Array(await file.arrayBuffer());
    if (/\.wav$/i.test(file.name)) {
        await encodeWav(file, bytes);
    } else {
        openAc4(file, bytes);
    }
});

run(async () => {
    setStatus('Loading the codec...');
    module = await loadAc4Module(new URL('iclforge_ac4.js', import.meta.url).href);
    setStatus('Ready.');
});
