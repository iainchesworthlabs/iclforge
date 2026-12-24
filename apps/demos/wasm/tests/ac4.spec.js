// @ts-check
'use strict';

const fs = require('fs');
const { test, expect } = require('@playwright/test');

// The AC-4 demo page, driven as a person drives it: what the page says and what it downloads, with
// the compiled module and the package behind it. bindings/js/tests/ac4-wasm.test.js holds the codec.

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

/** A 16-bit WAV file with a tone of its own in each channel. */
function wav(channels, seconds) {
    const rate = 48000;
    const frames = rate * seconds;
    const out = Buffer.alloc(44 + frames * channels * 2);
    out.write('RIFF', 0);
    out.writeUInt32LE(out.length - 8, 4);
    out.write('WAVEfmt ', 8);
    out.writeUInt32LE(16, 16);
    out.writeUInt16LE(1, 20);
    out.writeUInt16LE(channels, 22);
    out.writeUInt32LE(rate, 24);
    out.writeUInt32LE(rate * channels * 2, 28);
    out.writeUInt16LE(channels * 2, 32);
    out.writeUInt16LE(16, 34);
    out.write('data', 36);
    out.writeUInt32LE(frames * channels * 2, 40);
    for (let i = 0; i < frames * channels; i++) {
        const c = i % channels;
        const hz = 200 + 150 * c;
        out.writeInt16LE(Math.round(6000 * Math.sin((2 * Math.PI * hz * Math.floor(i / channels)) / rate)), 44 + i * 2);
    }
    return { name: 'tones.wav', mimeType: 'audio/wav', buffer: out };
}

/**
 * Holds what the page hands to Web Audio, as the level of each frequency asked for in its first
 * channel: a test that something played says nothing about which presentation did.
 */
async function levelsPlayed(page, frequencies) {
    await page.evaluate(() => {
        // @ts-ignore
        window.played = [];
        const start = AudioBufferSourceNode.prototype.start;
        AudioBufferSourceNode.prototype.start = function (...args) {
            // @ts-ignore
            window.played.push(this.buffer);
            return start.apply(this, args);
        };
    });
    return async () => {
        await page.click('#playBtn');
        await expect(page.locator('#status')).toHaveText(/^Playing /, { timeout: 25_000 });
        const levels = await page.evaluate((wanted) => {
            // @ts-ignore
            const buffer = window.played.at(-1);
            const samples = buffer.getChannelData(0);
            return {
                channels: buffer.numberOfChannels,
                levels: wanted.map((hz) => {
                    let re = 0;
                    let im = 0;
                    samples.forEach((sample, n) => {
                        const phase = (2 * Math.PI * hz * n) / buffer.sampleRate;
                        re += sample * Math.cos(phase);
                        im += sample * Math.sin(phase);
                    });
                    return (2 * Math.hypot(re, im)) / samples.length;
                }),
            };
        }, frequencies);
        await page.click('#stopBtn');
        await expect(page.locator('#status')).toHaveText('Stopped.');
        return levels;
    };
}

test('the example has four presentations, and each plays its own parts', async ({ page }) => {
    await page.click('#exampleBtn');
    await expect(page.locator('#status')).toHaveText(/^example: 8\.\d\d s, 4 presentations\.$/, { timeout: 25_000 });
    await expect(page.locator('#presentationTable tbody tr')).toHaveCount(4);
    await expect(page.locator('#presentationTable tbody tr').nth(1)).toContainText('Deutsch');
    await expect(page.locator('#presentation option')).toHaveText([
        'English - en', 'Deutsch - de', 'English, described - en', 'Music and effects',
    ]);

    // One pitch of each part: the bed, the two dialogues and the description.
    const play = await levelsPlayed(page, [110, 523.3, 698.5, 1318.5]);
    const heard = async (label) => {
        await page.selectOption('#presentation', { label });
        const { channels, levels } = await play();
        expect(channels).toBe(2);
        return levels.map((level) => level > 1e-3);
    };
    expect(await heard('English - en')).toEqual([true, true, false, false]);
    expect(await heard('Deutsch - de')).toEqual([true, false, true, false]);
    expect(await heard('English, described - en')).toEqual([true, true, false, true]);
    expect(await heard('Music and effects')).toEqual([true, false, false, false]);

    // Dialogue enhancement raises the dialogue and leaves the bed.
    await page.selectOption('#presentation', { label: 'English - en' });
    await page.selectOption('#drc', { label: 'Off' });
    const plain = await play();
    await page.selectOption('#dialogue', { label: '9 dB' });
    const raised = await play();
    const db = (part) => 20 * Math.log10(raised.levels[part] / plain.levels[part]);
    expect(db(1)).toBeGreaterThan(6);
    expect(Math.abs(db(0))).toBeLessThan(0.5);
});

test('a 5.1 WAV is encoded, downloaded as .ac4 and opened again', async ({ page }) => {
    await page.fill('#bitrate', '384');
    await page.setInputFiles('#fileInput', wav(6, 2));
    await expect(page.locator('#status')).toHaveText(/^tones: 2\.\d\d s, 1 presentation\.$/, { timeout: 25_000 });
    await expect(page.locator('#presentationTable tbody')).toContainText('L R C LFE Ls Rs');
    await expect(page.locator('#streamTable')).toContainText('384 kbps');

    const [saved] = await Promise.all([page.waitForEvent('download'), page.click('#downloadBtn')]);
    expect(saved.suggestedFilename()).toBe('tones.ac4');
    const bytes = fs.readFileSync(await saved.path());
    expect(bytes.readUInt16BE(0)).toBe(0xac41);

    const table = await page.locator('#streamTable').innerText();
    await page.reload();
    await expect(page.locator('#status')).toHaveText('Ready.');
    await page.setInputFiles('#fileInput', { name: 'again.ac4', mimeType: '', buffer: bytes });
    await expect(page.locator('#status')).toHaveText(/^again: 2\.\d\d s, 1 presentation\.$/);
    expect(await page.locator('#streamTable').innerText()).toBe(table);

    await page.selectOption('#downmix', { label: '5.1' });
    const play = await levelsPlayed(page, [200, 350]);
    const { channels, levels } = await play();
    expect(channels).toBe(6);
    expect(levels[0]).toBeGreaterThan(0.1);
    expect(levels[1]).toBeLessThan(0.01);

    // A file cut short plays, and the page says where it stops.
    await page.setInputFiles('#fileInput', {
        name: 'cut.ac4', mimeType: '', buffer: bytes.subarray(0, bytes.length - 10),
    });
    await expect(page.locator('#status')).toContainText('stops being AC-4 at byte');
});

test('the page says what it cannot open or encode, and goes on', async ({ page }) => {
    const status = page.locator('#status');
    await page.setInputFiles('#fileInput', { name: 'noise.ac4', mimeType: '', buffer: Buffer.alloc(400, 7) });
    await expect(status).toHaveText(/not an AC-4 elementary stream/);
    await expect(status).toHaveClass('error');
    await page.setInputFiles('#fileInput', wav(3, 1));
    await expect(status).toHaveText(/the file has 3 channels/);
    await page.fill('#bitrate', '1');
    await page.setInputFiles('#fileInput', wav(2, 1));
    await expect(status).toHaveText(/^cannot encode this: /);
    await page.fill('#bitrate', '128');
    await page.setInputFiles('#fileInput', wav(2, 1));
    await expect(status).toHaveText(/^tones: /);
    await expect(status).not.toHaveClass('error');
});
