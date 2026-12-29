// @ts-check
'use strict';

const path = require('path');
const { defineConfig } = require('@playwright/test');

// Hearth's player page (apps/hearth/web) in Chromium, served and played to by hearth-testserver,
// which HEARTH_TESTSERVER names. On this harness's package, lockfile and Chromium, as the ESP32
// player's page is (device-ui.config.js).
module.exports = defineConfig({
    testDir: path.join(__dirname, 'hearth-player'),
    outputDir: path.join(__dirname, 'test-results', 'hearth-player'),
    timeout: 90_000,
    // The tests measure time.
    workers: 1,
    forbidOnly: !!process.env.CI,
    reporter: process.env.CI ? 'line' : 'list',
    use: {
        browserName: 'chromium',
        launchOptions: { args: ['--autoplay-policy=user-gesture-required'] },
    },
});
