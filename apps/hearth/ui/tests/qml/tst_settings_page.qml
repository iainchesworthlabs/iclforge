import QtQuick
import QtTest

import Hearth
import HearthDecryption
import HearthLanguage
import HearthProfiling
import HearthTest

import "HearthTestHelpers.js" as H

// Settings.qml driven from its own controls (FEATURE_COVERAGE.md rows 78-86):
// every checkbox, segmented control and field writes through to
// HearthController and persists, and Save diagnostics... writes the report
// through the page's own save dialog. The pairing-records list and its
// Forget are exercised in tst_network_pairing.qml, where a real pairing
// makes a record to forget.
//
// Settings are persisted to the suite's own throwaway QSettings
// (qml_test_main.cpp), and every case puts back what it changed.
TestCase {
    id: testCase
    name: "SettingsPage"
    when: windowShown
    width: 1200
    height: 1600

    Component { id: settingsComponent; Settings { width: 1200; height: 1600 } }
    Component { id: spyComponent; SignalSpy {} }

    function initTestCase() {
        HearthController.start();
    }

    function makePage() {
        const page = createTemporaryObject(settingsComponent, testCase.parent);
        verify(page !== null);
        waitForRendering(page);
        return page;
    }

    function click(item, what) {
        verify(item !== null, "no control for " + what);
        mouseClick(item);
    }

    // The file of decryption keys: the page shows which one it is and what is wrong with it.
    // tst_media_page.qml opens a file with it.
    function test_theDecryptionKeyFileIsChosenAndForgotten() {
        const dir = "../../../../../testdata/protected/";
        const page = makePage();
        const shown = findChild(page, "settingsDecryptionKeyFile");
        const error = findChild(page, "settingsDecryptionKeyError");
        const reset = findChild(page, "settingsDecryptionKeyReset");
        verify(shown !== null && error !== null && reset !== null);
        compare(shown.text, "None");
        verify(!reset.visible);
        verify(!error.visible);

        DecryptionKeySetting.choose(Qt.resolvedUrl(dir + "clear-ac3.ac3"));
        verify(!DecryptionKeySetting.active);
        verify(error.visible);
        verify(error.text.length > 0);

        DecryptionKeySetting.choose(Qt.resolvedUrl(dir + "keys.txt"));
        verify(DecryptionKeySetting.active);
        verify(shown.text.indexOf("keys.txt") > 0, shown.text);
        verify(!error.visible);
        verify(HearthController.diagnosticsReport().indexOf("keys.txt") < 0);

        click(reset, "Reset");
        compare(shown.text, "None");
        verify(!DecryptionKeySetting.active);
    }

    // The switch for the Tracy profiler. A build without one shows it disabled, and says so.
    function test_theProfilerIsOnOnlyWhileTheSwitchIs() {
        const page = makePage();
        const check = findChild(page, "settingsProfiling");
        const status = findChild(page, "settingsProfilingStatus");
        verify(check !== null && status !== null);
        compare(check.checked, false);
        if (!ProfilingSetting.available) {
            verify(!check.enabled);
            verify(status.text.length > 0);
            return;
        }
        click(check, "Let a Tracy profiler connect");
        tryCompare(ProfilingSetting, "on", true, 5000);
        compare(check.checked, true);
        verify(status.text.indexOf("127.0.0.1") > 0, status.text);
        click(check, "Let a Tracy profiler connect");
        tryCompare(ProfilingSetting, "on", false, 5000);
        compare(check.checked, false);
        verify(status.text.length > 0);
    }

    function test_playbackCheckboxesAndFailurePolicy() {
        const page = makePage();
        const gaplessBefore = HearthController.gapless;
        click(findChild(page, "settingsGapless"), "Gapless between items");
        tryCompare(HearthController, "gapless", !gaplessBefore, 5000);
        compare(findChild(page, "settingsGapless").checked, !gaplessBefore);
        click(findChild(page, "settingsGapless"), "Gapless between items");
        tryCompare(HearthController, "gapless", gaplessBefore, 5000);

        const resumeBefore = HearthController.resumeQueue;
        click(findChild(page, "settingsResumeQueue"), "Pick up the queue");
        tryCompare(HearthController, "resumeQueue", !resumeBefore, 5000);
        click(findChild(page, "settingsResumeQueue"), "Pick up the queue");
        tryCompare(HearthController, "resumeQueue", resumeBefore, 5000);

        click(H.segment(page, "When an item fails", "stop"), "Stop on failure");
        tryCompare(HearthController, "onFailure", "stop", 5000);
        click(H.segment(page, "When an item fails", "skip"), "Skip on failure");
        tryCompare(HearthController, "onFailure", "skip", 5000);
    }

    function test_networkName() {
        const page = makePage();
        const before = HearthController.networkName;
        const field = findChild(page, "settingsNetworkName");
        verify(field !== null);
        mouseClick(field);
        field.selectAll();
        const typed = "Den";
        for (let i = 0; i < typed.length; ++i) {
            keyClick(typed.charAt(i));
        }
        keyClick(Qt.Key_Return);
        tryCompare(HearthController, "networkName", "Den", 5000);

        HearthController.networkName = before;
    }

    // Off, the players that are not paired go, and their connections with them.
    function test_theSearchForPlayersFollowsItsSetting() {
        compare(TestServices.startTestSink("Porch"), "");
        tryCompare(NetworkController, "discoveredCount", 1, 5000);
        tryVerify(function() { return NetworkController.sinks[0].connected; }, 15000);
        const page = makePage();
        const box = findChild(page, "settingsNetworkDiscover");
        verify(box.checked);
        click(box, "Look for Sendspin players");
        tryCompare(NetworkController, "lookForPlayers", false, 5000);
        verify(!box.checked);
        tryCompare(NetworkController, "discoveredCount", 0, 5000);
        click(box, "Look for Sendspin players");
        tryCompare(NetworkController, "lookForPlayers", true, 5000);
        verify(box.checked);
    }

    function test_webBrowsersMayPlayOnlyWhileTheSettingIsOn() {
        NetworkController.start();
        const page = makePage();
        const address = findChild(page, "settingsNetworkWebPlayerAddress");
        verify(address !== null);
        verify(!NetworkController.webPlayers);
        verify(!address.visible);
        compare(NetworkController.webPlayerUrls.length, 0);

        click(findChild(page, "settingsNetworkWebPlayers"), "Let web browsers play");
        tryCompare(NetworkController, "webPlayers", true, 5000);
        compare(NetworkController.webPlayerUrls.length, 1);
        verify(address.visible);
        verify(address.text.indexOf(NetworkController.webPlayerUrls[0]) >= 0, address.text);

        const url = NetworkController.webPlayerUrls[0];
        // The address is the page's: it answers, and stops when the setting goes off.
        const answers = function() {
            const request = new XMLHttpRequest();
            let status = -1;
            request.onreadystatechange = function() {
                if (request.readyState === XMLHttpRequest.DONE) {
                    status = request.status;
                }
            };
            request.open("GET", url);
            request.send();
            tryVerify(function() { return status >= 0; }, 5000);
            return status === 200;
        };
        verify(answers());
        click(findChild(page, "settingsNetworkWebPlayers"), "Let web browsers play");
        tryCompare(NetworkController, "webPlayers", false, 5000);
        compare(NetworkController.webPlayerUrls.length, 0);
        verify(!address.visible);
        verify(!answers());
    }

    function test_appearanceThemePaletteAndTextSize() {
        const page = makePage();
        click(H.segment(page, "Theme", "dark"), "Dark");
        tryCompare(HearthController, "theme", "dark", 5000);
        click(H.segment(page, "Palette", "ink"), "Ink");
        tryCompare(HearthController, "palette", "ink", 5000);
        click(H.segment(page, "Text size", "125"), "125%");
        tryCompare(HearthController, "textScale", "125", 5000);
        compare(H.segment(page, "Text size", "125").Accessible.checked, true);

        click(H.segment(page, "Theme", "system"), "System theme");
        tryCompare(HearthController, "theme", "system", 5000);
        click(H.segment(page, "Palette", "signal"), "Signal");
        tryCompare(HearthController, "palette", "signal", 5000);
        click(H.segment(page, "Text size", "100"), "100%");
        tryCompare(HearthController, "textScale", "100", 5000);
    }

    // Motion: System until the person says otherwise, then kept under
    // appearance/motion like the choices around it. A value the window does
    // not know reads back as System rather than as a fourth state.
    function test_appearanceMotion() {
        const page = makePage();
        compare(H.segment(page, "Motion", "system").Accessible.checked, true);
        click(H.segment(page, "Motion", "reduced"), "Reduced");
        tryCompare(HearthController, "motion", "reduced", 5000);
        compare(H.segment(page, "Motion", "reduced").Accessible.checked, true);
        click(H.segment(page, "Motion", "full"), "Full");
        tryCompare(HearthController, "motion", "full", 5000);
        HearthController.motion = "sparkle";
        compare(HearthController.motion, "system");

        click(H.segment(page, "Motion", "system"), "System motion");
        tryCompare(HearthController, "motion", "system", 5000);
    }

    // Down on the focused language box picks the first real language, as
    // choosing it from the list does (ComboBox emits activated either way);
    // Up goes back to System.
    function test_languageChoice() {
        const page = makePage();
        const combo = findChild(page, "settingsLanguage");
        verify(combo !== null);
        if (combo.count < 2) {
            skip("this build lists no language beyond System");
        }
        const before = LanguageManager.currentLanguage;
        let target = 1;
        while (target < combo.count && combo.valueAt(target) === before) {
            ++target;
        }
        if (target >= combo.count) {
            skip("every listed language is the one already in use");
        }
        combo.forceActiveFocus();
        for (let i = 0; i < target; ++i) {
            keyClick(Qt.Key_Down);
        }
        tryCompare(LanguageManager, "currentLanguage", combo.valueAt(target), 5000);
        // Home goes back to the first entry, System.
        keyClick(Qt.Key_Home);
        tryCompare(LanguageManager, "currentLanguage", before, 5000);
    }

    // Save diagnostics... opens a save dialog pre-filled with the suggested
    // file (HearthController.suggestedDiagnosticsFile(), in the Documents
    // folder - qml_test_main.cpp's QStandardPaths test mode points that at a
    // throwaway folder); accepting it writes the report there and the page
    // says so.
    function test_saveDiagnosticsWritesTheReport() {
        const page = makePage();
        const dialog = H.dialog(page, "Save diagnostics", TestServices);
        verify(dialog !== null, "Settings declares no \"Save diagnostics\" dialog");
        click(findChild(page, "settingsDiagnosticsButton"), "Save diagnostics...");
        tryVerify(function() { return dialog.visible; }, 5000, "Save diagnostics... did not open the dialog");
        // Pre-filled with the suggested name (timestamped, so read back off
        // the dialog rather than asked for again a second later).
        const suggested = dialog.selectedFile.toString();
        verify(suggested.indexOf("hearth-diagnostics-") >= 0 && suggested.indexOf(".txt") > 0,
               "the dialog was not pre-filled with the suggested file: " + suggested);
        dialog.accept();
        tryVerify(function() { return !dialog.visible; }, 5000);

        tryVerify(function() { return HearthController.diagnosticsMessage.length > 0; }, 5000,
                  "the export said nothing");
        const message = findChild(page, "settingsDiagnosticsMessage");
        tryVerify(function() { return message.visible && message.text === HearthController.diagnosticsMessage; }, 5000);
        const written = TestServices.readTextFile(suggested);
        verify(written.length > 0, "no diagnostics file at " + suggested + " (" + HearthController.diagnosticsMessage + ")");
        // The same report the controller composes: its first line.
        compare(written.split("\n")[0], HearthController.diagnosticsReport().split("\n")[0]);
        verify(TestServices.removeFile(suggested));
    }

    // Copy diagnostics puts the same report straight on the clipboard, with
    // no dialog - read back through TestServices.clipboardText(), the same
    // hook tst_media_page.qml's own Copy JSON case uses. Unlike that case
    // (which compares against inspectedMedia.json, a cached property),
    // diagnosticsReport() re-stamps "written: ..." with the current time on
    // every call, so comparing a second call against what the click already
    // put on the clipboard would race the clock down to the millisecond.
    // Drop just that line, the same reason test_saveDiagnosticsWritesTheReport
    // above steers around it by checking only the title line.
    function withoutWrittenLine(report) {
        return report.split("\n").filter(function(line) { return !line.startsWith("written: "); }).join("\n");
    }

    // About is reached from Settings, as it is in Forge and Crucible. The page
    // owns no dialog (Main.qml owns the one the keyboard reference's About...
    // also opens), so its card's button asks for it; tst_dialogs.qml's
    // test_settingsAboutOpensAboutAndItsLicences holds the window's side.
    function test_aboutCardAsksForTheAboutDialog() {
        const page = makePage();
        const asked = createTemporaryObject(spyComponent, testCase,
                                            { target: page, signalName: "showAbout" });
        verify(asked.valid, "Settings declares showAbout()");
        const button = findChild(page, "settingsAboutButton");
        compare(button.text, "About Hearth…");
        click(button, "About Hearth...");
        compare(asked.count, 1);
    }

    function test_copyDiagnosticsPutsTheReportOnTheClipboard() {
        const page = makePage();
        click(findChild(page, "settingsDiagnosticsCopyButton"), "Copy diagnostics");
        tryVerify(function() {
            return withoutWrittenLine(TestServices.clipboardText()) === withoutWrittenLine(HearthController.diagnosticsReport());
        }, 5000, "Copy diagnostics did not put the report on the clipboard");
    }
}
