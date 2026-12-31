// @ts-check
'use strict';

const fs = require('fs');
const os = require('os');
const path = require('path');
const { spawn } = require('child_process');
const { test, expect } = require('@playwright/test');

// The page is opened at an address of this machine that is not loopback, where it is not a secure
// context: what a phone on the network gets.
const HOST = Object.values(os.networkInterfaces())
    .flat()
    .find((address) => address && address.family === 'IPv4' && !address.internal)?.address;

/** The order for texts that are compared as sets. @param {string} a @param {string} b */
const byText = (a, b) => a.localeCompare(b);

/** @type {import('child_process').ChildProcess[]} */
let servers = [];

/**
 * A hearth-testserver that plays a tone to the page and to a test sink of its own.
 * @param {string} directory
 * @param {{ seconds: number, port?: number, channels?: number }} options
 */
async function serve(directory, { seconds, port = 0, channels = 2 }) {
    const codes = path.join(directory, 'codes.txt');
    fs.appendFileSync(codes, '');
    const server = spawn(
        /** @type {string} */ (process.env.HEARTH_TESTSERVER),
        ['--web', String(port), '--pcm', '--code-log', codes, '--sink', path.join(directory, 'sink'),
            '--tone', '--tone-bits', '16', '--tone-channels', String(channels), '--seconds', String(seconds), '--title', 'A tone',
            '--state', path.join(directory, 'state')],
        { stdio: ['ignore', 'pipe', 'pipe'] },
    );
    servers.push(server);
    let log = '';
    let report = '';
    server.stdout.on('data', (data) => (report += data));
    server.stderr.on('data', (data) => (log += data));
    const exited = new Promise((resolve) => server.on('exit', resolve));
    await expect.poll(() => log).toMatch(/player page on port \d+/);
    return {
        port: Number(/player page on port (\d+)/.exec(log)?.[1]),
        enter: (/** @type {string} */ code) => fs.appendFileSync(codes, `PAIRING CODE ${code}\n`),
        // Waits for the play to end; its report.
        async done() {
            const status = await exited;
            expect(status, log).toBe(0);
            return JSON.parse(report);
        },
    };
}

/** The difference between this machine's monotonic clock, which is the server's, and the page's, in ms.
 * @param {import('@playwright/test').Page} page */
async function clockOffset(page) {
    let best = { roundTrip: Infinity, offset: 0 };
    for (let i = 0; i < 100; ++i) {
        const before = Number(process.hrtime.bigint()) / 1e6;
        const now = await page.evaluate(() => performance.now());
        const after = Number(process.hrtime.bigint()) / 1e6;
        if (after - before < best.roundTrip) {
            best = { roundTrip: after - before, offset: (before + after) / 2 - now };
        }
    }
    return best.offset;
}

test.beforeEach(() => {
    expect(process.env.HEARTH_TESTSERVER, 'HEARTH_TESTSERVER names hearth-testserver').toBeTruthy();
    expect(HOST, 'this machine has a network address').toBeTruthy();
});
test.afterEach(() => {
    servers.forEach((server) => server.kill());
    servers = [];
});

test('the page pairs by its code, plays in time, and connects again without a code', async ({ page }, info) => {
    fs.mkdirSync(info.outputDir, { recursive: true });
    const server = await serve(info.outputDir, { seconds: 8 });
    // Every sound the page gives to the browser.
    await page.addInitScript(() => {
        const sounds = /** @type {any[]} */ ([]);
        const start = AudioBufferSourceNode.prototype.start;
        AudioBufferSourceNode.prototype.start = function (when = 0, ...rest) {
            const length = (this.buffer?.duration ?? 0) - (rest[0] ?? 0);
            sounds.push({ context: this.context, end: when + length / this.playbackRate.value });
            start.call(this, when, ...rest);
        };
        Object.assign(window, { sounds });
    });
    await page.goto(`http://${HOST}:${server.port}/`);
    expect(await page.evaluate(() => isSecureContext)).toBe(false);
    await page.getByLabel('Name of this player').fill('Test phone');
    await page.getByRole('button', { name: 'Start' }).click();

    const code = page.locator('#code');
    await expect(code).toHaveText(/^\d{6}$/);
    server.enter(await code.innerText());
    await expect(page.locator('#status')).toHaveText('Playing.');
    await expect(code).toBeHidden();
    await expect(page.locator('#title')).toHaveText('A tone');

    // The play is on, so the browser has its output's clock.
    await page.waitForTimeout(4000);
    const offset = await clockOffset(page);
    const output = await page.evaluate(() => {
        const { contextTime, performanceTime } = /** @type {any} */ (window).sounds.at(-1).context.getOutputTimestamp();
        return { contextTime, performanceTime };
    });
    const report = await server.done();
    expect(report.players.find((/** @type {any} */ player) => player.label === 'player page').name).toBe('Test phone');
    const end = await page.evaluate(() => Math.max(.../** @type {any} */ (window).sounds.map((/** @type {any} */ sound) => sound.end)));
    const heard = (end - output.contextTime) * 1000 + output.performanceTime + offset;
    const due = report.programme.start_server_us / 1000 + 8000;
    console.log(`the end of the tone: ${(heard - due).toFixed(2)} ms late`);
    // Two loudspeakers that far apart in time are as two that are 1.7 m apart.
    expect(Math.abs(heard - due)).toBeLessThan(5);

    // Hearth starts again on the same port: the pairing is kept, and the page needs nobody.
    const again = await serve(info.outputDir, { seconds: 3, port: server.port });
    await expect(page.locator('#status')).toHaveText('Playing.', { timeout: 30_000 });
    await expect(page.locator('#pairing')).toBeHidden();
    await again.done();
});

test('one tab plays at a time, and Stop ends the connection', async ({ context }, info) => {
    fs.mkdirSync(info.outputDir, { recursive: true });
    const server = await serve(info.outputDir, { seconds: 1 });
    const url = `http://${HOST}:${server.port}/`;
    const first = await context.newPage();
    await first.goto(url);
    await first.getByRole('button', { name: 'Start' }).click();
    await expect(first.locator('#status')).toContainText('Connected');

    const second = await context.newPage();
    await second.goto(url);
    await second.getByRole('button', { name: 'Start' }).click();
    await expect(second.locator('#status')).toContainText('Connected');
    await expect(first.locator('#stopped')).toHaveText('This player continues in another tab.');
    await expect(first.getByRole('button', { name: 'Start' })).toBeVisible();

    await second.getByRole('button', { name: 'Stop' }).click();
    await expect(second.getByRole('button', { name: 'Start' })).toBeFocused();
    await expect(second.locator('#stopped')).toBeHidden();
});

// The runners have no surround output, so the page is told of one. Which loudspeaker the browser gives
// each channel to is not in this test: see docs/hearth/web-player.md.
for (const [channels, choice, tones] of /** @type {[number, string | null, number[]][]} */ ([
    [8, null, [440, 660, 880, 220, 1540, 1760, 1100, 1320]],
    [6, '6', [440, 660, 880, 220, 1100, 1320]],
    [8, '2', [440, 660]],
])) {
    test(`${channels} channels to a page set to ${choice ?? 'the widest'}`, async ({ page }, info) => {
        fs.mkdirSync(info.outputDir, { recursive: true });
        const server = await serve(info.outputDir, { seconds: 2, channels });
        await page.addInitScript(() => {
            const heard = { width: 0, samples: /** @type {number[][]} */ ([]) };
            Object.defineProperty(AudioDestinationNode.prototype, 'maxChannelCount', { get: () => 8 });
            Object.defineProperty(AudioDestinationNode.prototype, 'channelCount', {
                set: (count) => {
                    heard.width = count;
                },
            });
            const start = AudioBufferSourceNode.prototype.start;
            AudioBufferSourceNode.prototype.start = function (...rest) {
                const buffer = this.buffer;
                if (buffer && buffer.length >= 480 && !heard.samples.length) {
                    heard.samples = Array.from({ length: buffer.numberOfChannels }, (_, channel) => [
                        ...buffer.getChannelData(channel).slice(0, 480),
                    ]);
                }
                start.apply(this, rest);
            };
            Object.assign(window, { heard });
        });
        await page.goto(`http://${HOST}:${server.port}/`);
        if (choice) {
            await page.getByLabel('Speakers', { exact: true }).selectOption(choice);
        }
        await page.locator('#start').click();
        const code = page.locator('#code');
        await expect(code).toHaveText(/^\d{6}$/);
        server.enter(await code.innerText());
        await server.done();
        const heard = await page.evaluate(() => /** @type {any} */ (window).heard);
        expect(heard.width).toBe(tones.length);
        // The loudest of the tones in each channel: 10 ms of it.
        const loudest = heard.samples.map((/** @type {number[]} */ samples) => {
            const level = (/** @type {number} */ hertz) => {
                const turn = (2 * Math.PI * hertz) / 48000;
                return Math.hypot(
                    samples.reduce((sum, sample, n) => sum + sample * Math.cos(turn * n), 0),
                    samples.reduce((sum, sample, n) => sum + sample * Math.sin(turn * n), 0),
                );
            };
            return [220, 440, 660, 880, 1100, 1320, 1540, 1760].reduce(
                (best, hertz) => (level(hertz) > level(best) ? hertz : best),
                220,
            );
        });
        expect(loudest).toEqual(tones);
    });
}

test('the page speaks the languages of Hearth', async ({ browser }, info) => {
    fs.mkdirSync(info.outputDir, { recursive: true });
    const server = await serve(info.outputDir, { seconds: 1 });
    const context = await browser.newContext({ locale: 'de-AT' });
    const page = await context.newPage();
    await page.goto(`http://${HOST}:${server.port}/`);
    const root = page.locator('html');
    await expect(root).toHaveAttribute('lang', 'de');
    await expect(page.getByLabel('Name dieses Players')).toHaveValue(/^Web-Player \(/);

    // The choice is kept, and the name that nobody typed follows it.
    await page.getByLabel('Sprache').selectOption('he');
    await expect(root).toHaveAttribute('dir', 'rtl');
    await page.reload();
    await expect(root).toHaveAttribute('lang', 'he');
    await expect(page.locator('#name')).toHaveValue(/^נגן אינטרנט \(/);
    await page.locator('#start').click();
    await expect(page.locator('#status')).toContainText('מחובר');
    // While it plays, too.
    await page.locator('#language').selectOption('en');
    await expect(root).toHaveAttribute('dir', 'ltr');
    await expect(page.locator('#status')).toContainText('Connected');
    await expect(page.locator('#machine')).toBeHidden();

    // Each language has each sentence of the page and of its script, and no other.
    const { marked, script, translations, codes } = await page.evaluate(async () => {
        const module = '/languages.js';
        const { translations, languages } = await import(module);
        return {
            marked: [...document.querySelectorAll('[data-text]')].map((item) => item.getAttribute('data-text') ?? ''),
            script: (
                await Promise.all(['/player.js', '/speakers.js'].map(async (file) => (await fetch(file)).text()))
            ).join('\n'),
            translations: /** @type {Record<string, Record<string, string>>} */ (translations),
            codes: Object.keys(languages),
        };
    });
    const said = [...script.matchAll(/"([A-Z][^"]*(?:\.|%1\)))"|(?:text|mark)\("([^"]+)"/g)].map((match) => match[1] ?? match[2]);
    const wanted = [...new Set([...marked, ...said])].sort(byText);
    expect(wanted).toContain('Playing.');
    expect(Object.keys(translations).sort(byText)).toEqual(codes.filter((code) => code !== 'en').sort(byText));
    for (const [code, sentences] of Object.entries(translations)) {
        expect(Object.keys(sentences).sort(byText), code).toEqual(wanted);
        for (const [english, sentence] of Object.entries(sentences)) {
            expect(sentence.includes('%1'), `${code}: ${english}`).toBe(english.includes('%1'));
        }
    }
    await context.close();
});
