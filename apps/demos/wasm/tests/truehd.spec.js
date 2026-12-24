// @ts-check
'use strict';

const fs = require('fs');
const path = require('path');
const { test, expect } = require('@playwright/test');

// The TrueHD demo page, driven as a person drives it: what the page says and what it downloads, with
// the compiled module and the package behind it. bindings/js/tests/truehd-wasm.test.js holds the codec.

const fixtures = path.join(__dirname, '../../../../testdata/truehd');

let pageErrors = [];

test.beforeEach(async ({ page }) => {
    pageErrors = [];
    page.on('pageerror', (error) => pageErrors.push(String(error)));
    await page.goto('index.html');
    await expect(page.locator('#status')).toHaveText('Ready.');
});

test.afterEach(() => {
    expect(pageErrors).toEqual([]);
});

/** Integer PCM as a WAV file, 16 or 24 bits, with a header of the plain or the extensible form. */
function wav({ channels, bits, frames, extensible = false, rate = 48000 }) {
    const width = bits / 8;
    const header = extensible ? 40 : 16;
    const data = Buffer.alloc(frames * channels * width);
    for (let i = 0; i < frames * channels; i++) {
        const c = i % channels;
        const sample = Math.round(0.4 * 2 ** (bits - 1) * Math.sin(Math.floor(i / channels) * 0.021 * (c + 1)));
        data.writeIntLE(sample, i * width, width);
    }
    const head = Buffer.alloc(28 + header);
    head.write('RIFF', 0);
    head.writeUInt32LE(head.length + data.length - 8, 4);
    head.write('WAVEfmt ', 8);
    head.writeUInt32LE(header, 16);
    head.writeUInt16LE(extensible ? 0xfffe : 1, 20);
    head.writeUInt16LE(channels, 22);
    head.writeUInt32LE(rate, 24);
    head.writeUInt32LE(rate * channels * width, 28);
    head.writeUInt16LE(channels * width, 32);
    head.writeUInt16LE(bits, 34);
    if (extensible) {
        head.writeUInt16LE(22, 36);
        head.writeUInt16LE(bits, 38);
        head.writeUInt16LE(1, 44);
    }
    head.write('data', 20 + header);
    head.writeUInt32LE(data.length, 24 + header);
    return { data, file: { name: 'tones.wav', mimeType: 'audio/wav', buffer: Buffer.concat([head, data]) } };
}

async function save(page, button) {
    const [saved] = await Promise.all([page.waitForEvent('download'), page.click(button)]);
    return { name: saved.suggestedFilename(), bytes: fs.readFileSync(await saved.path()) };
}

test('the example is encoded without loss, and plays', async ({ page }) => {
    await page.click('#exampleBtn');
    await expect(page.locator('#verdict')).toHaveText("every sample is the source's", { timeout: 25_000 });
    await expect(page.locator('#verdict')).toHaveClass('pass');
    await expect(page.locator('#presentation option')).toHaveText([
        'The first substream (2 channels)', 'The second substream (6 channels)',
    ]);
    await page.click('#playBtn');
    await expect(page.locator('#status')).toHaveText('Playing example (L R C LFE Ls Rs).');
    await expect(page.locator('#decodeTable')).toContainText(/Lossless checks\s*\d+ passed, 0 failed/);
    await page.click('#stopBtn');
    await expect(page.locator('#status')).toHaveText('Stopped.');
});

test('a WAV comes back from the stream byte for byte', async ({ page }) => {
    const { data, file } = wav({ channels: 8, bits: 24, frames: 20000, extensible: true });
    await page.setInputFiles('#fileInput', file);
    await expect(page.locator('#verdict')).toHaveClass('pass', { timeout: 25_000 });
    const stream = await save(page, '#streamBtn');
    expect(stream.name).toBe('tones.thd');

    await page.reload();
    await expect(page.locator('#status')).toHaveText('Ready.');
    await page.setInputFiles('#fileInput', { name: 'tones.thd', mimeType: '', buffer: stream.bytes });
    await expect(page.locator('#status')).toHaveText('tones: 0.42 s of TrueHD.');
    await expect(page.locator('#encodePanel')).toBeHidden();
    const back = await save(page, '#wavBtn');
    expect(back.name).toBe('tones.wav');
    expect(back.bytes.readUInt16LE(22)).toBe(8);
    expect(back.bytes.subarray(44).equals(data)).toBe(true);

    // Eight channels play as the stream's 5.1.
    await page.click('#playBtn');
    await expect(page.locator('#status')).toHaveText(/^(Playing|Played) tones \(L R C LFE Ls Rs\)\.$/);
});

test('without a downmix the first presentation is the first two channels', async ({ page }) => {
    const { data, file } = wav({ channels: 6, bits: 16, frames: 6000 });
    await page.uncheck('#fold');
    await page.setInputFiles('#fileInput', file);
    await expect(page.locator('#verdict')).toHaveClass('pass', { timeout: 25_000 });
    await page.selectOption('#presentation', '0');
    const { bytes } = await save(page, '#wavBtn');
    const front = Buffer.alloc(6000 * 6); // two channels of 24 bits, the source in the high 16
    for (let n = 0; n < 6000; n++) {
        data.copy(front, n * 6 + 1, n * 12, n * 12 + 2);
        data.copy(front, n * 6 + 4, n * 12 + 2, n * 12 + 4);
    }
    expect(bytes.subarray(44).equals(front)).toBe(true);
});

test('committed TrueHD and MLP streams open, and damage is reported', async ({ page }) => {
    const manifest = JSON.parse(fs.readFileSync(path.join(fixtures, 'manifest.json'), 'utf8'));
    for (const codec of ['truehd', 'mlp']) {
        const fixture = manifest.fixtures.find((entry) => entry.codec === codec);
        await page.setInputFiles('#fileInput', path.join(fixtures, fixture.file));
        await expect(page.locator('#streamTable')).toContainText(codec === 'mlp' ? 'MLP' : 'TrueHD');
        const { bytes } = await save(page, '#wavBtn');
        expect(bytes.length).toBe(44 + fixture.pcm_samples * fixture.channels * 3);
        await expect(page.locator('#decodeTable .pass')).toHaveCount(1);
    }

    const fixture = manifest.fixtures.find((entry) => entry.name === 'truehd_st48_s24');
    const damaged = fs.readFileSync(path.join(fixtures, fixture.file));
    damaged[Math.floor(damaged.length / 2)] ^= 0x55;
    await page.setInputFiles('#fileInput', { name: 'damaged.thd', mimeType: '', buffer: damaged });
    await page.click('#playBtn');
    await expect(page.locator('#decodeTable .fail')).toHaveCount(1);
});

test('the page says what it cannot open or encode', async ({ page }) => {
    const status = page.locator('#status');
    await page.setInputFiles('#fileInput', { name: 'noise.thd', mimeType: '', buffer: Buffer.alloc(400, 7) });
    await expect(status).toHaveClass('error');
    await page.setInputFiles('#fileInput', { name: 'noise.wav', mimeType: '', buffer: Buffer.alloc(400, 7) });
    await expect(status).toHaveText('this is not a WAV file');
    await page.setInputFiles('#fileInput', wav({ channels: 2, bits: 32, frames: 100 }).file);
    await expect(status).toHaveText(/16-bit or 24-bit integer PCM/);
    await page.setInputFiles('#fileInput', wav({ channels: 2, bits: 16, frames: 100, rate: 32000 }).file);
    await expect(status).toHaveClass('error');
    await page.setInputFiles('#fileInput', wav({ channels: 2, bits: 16, frames: 100 }).file);
    await expect(page.locator('#verdict')).toHaveClass('pass');
});
