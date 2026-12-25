// What the AC-4 and TrueHD demo pages share: the file picker, the status line, playback, downloads
// and WAV files. The codecs themselves are the pages' own modules.

export const el = (id) => document.getElementById(id);

export function setStatus(text, isError = false) {
    const status = el('status');
    status.textContent = text;
    status.classList.toggle('error', isError);
}

/** Lets the page draw and answer between two pieces of a long encode or decode. */
export const breathe = () => new Promise((resolve) => setTimeout(resolve, 0));

/**
 * Runs `task` with the page's buttons off, and reports what it throws. Two tasks never overlap: a
 * file dropped while one runs is not taken.
 */
let busy = false;
export async function run(task) {
    if (busy) return;
    busy = true;
    const enabled = [...document.querySelectorAll('button, input, select')].filter((control) => !control.disabled);
    enabled.forEach((control) => { control.disabled = true; });
    try {
        await task();
    } catch (error) {
        setStatus(String(error.message || error), true);
    } finally {
        enabled.forEach((control) => { control.disabled = false; });
        busy = false;
    }
}

/** Calls `onFile` for a file picked in #fileInput or dropped on #dropZone. */
export function wireFilePicker(onFile) {
    const input = el('fileInput');
    const zone = el('dropZone');
    const take = (file) => { if (file) void run(() => onFile(file)); };
    input.addEventListener('change', () => {
        take(input.files[0]);
        input.value = ''; // so that the same file can be picked again
    });
    zone.addEventListener('dragover', (event) => {
        event.preventDefault();
        zone.classList.add('drag');
    });
    zone.addEventListener('dragleave', () => zone.classList.remove('drag'));
    zone.addEventListener('drop', (event) => {
        event.preventDefault();
        zone.classList.remove('drag');
        take(event.dataTransfer.files[0]);
    });
}

export function download(parts, name) {
    const url = URL.createObjectURL(new Blob(parts, { type: 'application/octet-stream' }));
    const link = document.createElement('a');
    link.href = url;
    link.download = name;
    link.click();
    // The download has the blob once the click is handled; revoking it any later only leaks it.
    setTimeout(() => URL.revokeObjectURL(url), 0);
}

export function joinBytes(chunks) {
    const out = new Uint8Array(chunks.reduce((total, chunk) => total + chunk.length, 0));
    let at = 0;
    for (const chunk of chunks) {
        out.set(chunk, at);
        at += chunk.length;
    }
    return out;
}

/** Rows of [heading, text] as the body of a table. Text only: what a stream says is not markup. */
export function fillTable(table, rows) {
    const body = document.createElement('tbody');
    for (const cells of rows) {
        const row = body.insertRow();
        cells.forEach((text, column) => {
            const cell = document.createElement(column === 0 && cells.length === 2 ? 'th' : 'td');
            cell.textContent = text;
            row.append(cell);
        });
    }
    table.tBodies[0]?.remove();
    table.append(body);
}

export const formatSeconds = (seconds) => `${seconds.toFixed(2)} s`;
export const formatKbps = (bytes, seconds) => `${Math.round((bytes * 8) / seconds / 1000).toLocaleString('en')} kbps`;

// --- Playback ----------------------------------------------------------------

let audioContext = null;
let source = null;

export function stopPlayback() {
    source?.stop();
    source = null;
}

/** Plays planar channels, in the L R C LFE Ls Rs order that both codecs and Web Audio use. */
export async function play(channels, sampleRate, onEnded) {
    stopPlayback();
    audioContext ??= new AudioContext();
    await audioContext.resume();
    const buffer = audioContext.createBuffer(channels.length, channels[0].length, sampleRate);
    channels.forEach((channel, index) => buffer.copyToChannel(channel, index));
    const node = audioContext.createBufferSource();
    node.buffer = buffer;
    node.connect(audioContext.destination);
    node.onended = () => {
        if (source === node) {
            source = null;
            onEnded();
        }
    };
    source = node;
    node.start();
}

// --- WAV files ---------------------------------------------------------------

/**
 * A WAV file of integer PCM as its own integers, which decodeAudioData() would turn into resampled
 * floats: { sampleRate, channels, bits, pcm } with `pcm` interleaved in an Int32Array.
 */
export function readIntegerWav(bytes) {
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const tag = (at) => String.fromCharCode(...bytes.subarray(at, at + 4));
    if (bytes.length < 12 || tag(0) !== 'RIFF' || tag(8) !== 'WAVE') {
        throw new Error('this is not a WAV file');
    }
    let format = null;
    for (let at = 12; at + 8 <= bytes.length;) {
        const size = view.getUint32(at + 4, true);
        const body = at + 8;
        if (tag(at) === 'fmt ' && size >= 16 && body + size <= bytes.length) {
            const code = view.getUint16(body, true);
            format = {
                // WAVE_FORMAT_EXTENSIBLE keeps the format code at the head of its GUID.
                code: code === 0xfffe && size >= 26 ? view.getUint16(body + 24, true) : code,
                channels: view.getUint16(body + 2, true),
                sampleRate: view.getUint32(body + 4, true),
                bits: view.getUint16(body + 14, true),
            };
        } else if (tag(at) === 'data' && format) {
            if (format.code !== 1 || (format.bits !== 16 && format.bits !== 24)) {
                throw new Error('a lossless encode needs a WAV file of 16-bit or 24-bit integer PCM');
            }
            const width = format.bits / 8;
            const frame = width * format.channels;
            const frames = Math.floor(Math.min(size, bytes.length - body) / frame);
            const pcm = new Int32Array(frames * format.channels);
            for (let i = 0; i < pcm.length; i++) {
                const p = body + i * width;
                pcm[i] = width === 2
                    ? view.getInt16(p, true)
                    : (view.getInt8(p + 2) << 16) | view.getUint16(p, true);
            }
            return { sampleRate: format.sampleRate, channels: format.channels, bits: format.bits, pcm };
        }
        at = body + size + (size & 1);
    }
    throw new Error('this WAV file has no audio in it');
}

/** Interleaved 24-bit samples as a WAV file. */
export function writeWav(pcm, channels, sampleRate) {
    const out = new Uint8Array(44 + pcm.length * 3);
    const view = new DataView(out.buffer);
    const tag = (at, text) => [...text].forEach((c, i) => { out[at + i] = c.charCodeAt(0); });
    tag(0, 'RIFF');
    view.setUint32(4, out.length - 8, true);
    tag(8, 'WAVEfmt ');
    view.setUint32(16, 16, true);
    view.setUint16(20, 1, true);
    view.setUint16(22, channels, true);
    view.setUint32(24, sampleRate, true);
    view.setUint32(28, sampleRate * channels * 3, true);
    view.setUint16(32, channels * 3, true);
    view.setUint16(34, 24, true);
    tag(36, 'data');
    view.setUint32(40, pcm.length * 3, true);
    pcm.forEach((sample, i) => {
        view.setUint16(44 + i * 3, sample & 0xffff, true);
        view.setInt8(46 + i * 3, sample >> 16);
    });
    return out;
}
