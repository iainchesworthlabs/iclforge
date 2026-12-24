// @ts-check
'use strict';

const path = require('path');
const { defineConfig } = require('@playwright/test');

// WASM/mobile headless coverage(a): headless-browser coverage for the WASM demos -
// docs/platforms/wasm.md's "Not yet verified" section names every
// functional claim this closes. WASM_DEMO_DIR, WASM_ENCODE_DEMO_DIR, WASM_AC4_DEMO_DIR and
// WASM_TRUEHD_DEMO_DIR point at the directories apps/demos/wasm/CMakeLists.txt's build produces
// (${CMAKE_BINARY_DIR}/bin/wasm_decode_demo/, .../wasm_encode_demo/, ...);
// _build.yml's build-wasm job sets them. Defaulting to the
// config-wasm-emscripten preset's own build tree keeps `npx playwright test`
// runnable straight from a local build with no extra flags.
const decodeDemoDir = path.resolve(
    process.env.WASM_DEMO_DIR ||
        path.join(__dirname, '../../../../build/config-wasm-emscripten/bin/wasm_decode_demo'));
const encodeDemoDir = path.resolve(
    process.env.WASM_ENCODE_DEMO_DIR ||
        path.join(__dirname, '../../../../build/config-wasm-emscripten/bin/wasm_encode_demo'));
const ac4DemoDir = path.resolve(
    process.env.WASM_AC4_DEMO_DIR ||
        path.join(__dirname, '../../../../build/config-wasm-emscripten/bin/wasm_ac4_demo'));
const truehdDemoDir = path.resolve(
    process.env.WASM_TRUEHD_DEMO_DIR ||
        path.join(__dirname, '../../../../build/config-wasm-emscripten/bin/wasm_truehd_demo'));

const decodePort = 4173;
const encodePort = 4174;
const ac4Port = 4175;
const truehdPort = 4176;
const serveScript = path.join(__dirname, 'serve.js');

// Each demo is served from its *parent* directory and navigated to under its
// directory name, mirroring the published docs site (which embeds the demos
// as docs/assets/wasm-*-demo/ subdirectories) rather than the
// demo-dir-as-server-root layout of the local serve instructions. Root
// serving masks a whole bug class: a parent-relative asset path (the
// "../iclforge_decode.js" the encode page once used) clamps at the origin
// when the demo dir is the root, so it resolves anyway - and only 404s, as
// on the docs site, once the page actually sits in a subdirectory.
const decodeBase = `http://127.0.0.1:${decodePort}/${path.basename(decodeDemoDir)}/`;
const encodeBase = `http://127.0.0.1:${encodePort}/${path.basename(encodeDemoDir)}/`;
const ac4Base = `http://127.0.0.1:${ac4Port}/${path.basename(ac4DemoDir)}/`;
const truehdBase = `http://127.0.0.1:${truehdPort}/${path.basename(truehdDemoDir)}/`;

module.exports = defineConfig({
    testDir: __dirname,
    timeout: 30_000,
    retries: process.env.CI ? 1 : 0,
    reporter: process.env.CI ? 'line' : 'list',
    // Independent static servers, one per demo directory - each demo is
    // meant to be independently servable (see apps/demos/wasm/CMakeLists.txt's own
    // "any static file server" framing for each), so the test harness serves
    // them the same way rather than assuming one directory nests the other.
    webServer: [
        {
            command: `node "${serveScript}" "${path.dirname(decodeDemoDir)}" ${decodePort}`,
            url: `${decodeBase}index.html`,
            reuseExistingServer: !process.env.CI,
            timeout: 30_000,
        },
        {
            command: `node "${serveScript}" "${path.dirname(encodeDemoDir)}" ${encodePort}`,
            url: `${encodeBase}index.html`,
            reuseExistingServer: !process.env.CI,
            timeout: 30_000,
        },
        {
            command: `node "${serveScript}" "${path.dirname(ac4DemoDir)}" ${ac4Port}`,
            url: `${ac4Base}index.html`,
            reuseExistingServer: !process.env.CI,
            timeout: 30_000,
        },
        {
            command: `node "${serveScript}" "${path.dirname(truehdDemoDir)}" ${truehdPort}`,
            url: `${truehdBase}index.html`,
            reuseExistingServer: !process.env.CI,
            timeout: 30_000,
        },
    ],
    projects: [
        {
            name: 'decode',
            // Both specs drive the decode demo directory, so both belong to
            // this project - worklet.spec.js is the AudioWorklet/Worker/
            // SharedArrayBuffer pipeline over the same package/ and the same
            // bundled fixture, not a separate demo needing its own server.
            // A list, not a glob: an unmatched spec file is silently *no
            // tests*, not an error, and worklet.spec.js sat unrun from the
            // day it was added because the single-filename form here was
            // never extended. Naming each file keeps that failure mode loud
            // - a new spec that nothing lists shows up as a missing test in
            // the run summary the moment anyone looks.
            testMatch: ['decode.spec.js', 'worklet.spec.js'],
            use: { baseURL: decodeBase },
        },
        {
            // The decode demo's microphone card: the tracker and scorer in the module, and the
            // page's promises. Chromium's fake device supplies a beep of about 20 ms twice a second
            // (silence between: a level is something to wait for, not to sample) and the flags grant
            // the permission prompt, as the encode project's do: no real microphone is opened.
            name: 'microphone',
            testMatch: 'microphone.spec.js',
            use: {
                baseURL: decodeBase,
                launchOptions: {
                    args: [
                        '--use-fake-ui-for-media-stream',
                        '--use-fake-device-for-media-stream',
                    ],
                },
            },
        },
        {
            name: 'encode',
            testMatch: 'encode.spec.js',
            use: {
                baseURL: encodeBase,
                // The microphone-capture test needs a microphone: Chromium's
                // fake media stack supplies a synthetic device (a short beep
                // twice a second, silence between) and auto-grants the
                // getUserMedia permission prompt, so the test exercises the
                // real capture path headlessly.
                launchOptions: {
                    args: [
                        '--use-fake-ui-for-media-stream',
                        '--use-fake-device-for-media-stream',
                    ],
                },
            },
        },
        {
            // The Atmos authoring page ships as a subdirectory of the encode
            // demo (see apps/demos/wasm/CMakeLists.txt), so it is served by the
            // same server under the same base URL.
            name: 'atmos',
            testMatch: 'atmos.spec.js',
            use: { baseURL: encodeBase },
        },
        {
            name: 'ac4',
            testMatch: 'ac4.spec.js',
            use: { baseURL: ac4Base },
        },
        {
            name: 'truehd',
            testMatch: 'truehd.spec.js',
            use: { baseURL: truehdBase },
        },
    ],
});
