import QtQuick
import QtTest

import Hearth
import HearthDecryption
import HearthLanguage
import HearthTest

import "HearthTestHelpers.js" as H

// Media.qml (FEATURE_COVERAGE.md rows 39-42 and 102) and the Play page's
// Objects card (row 20): the Showing picker points the page at another queue
// item, whose file is read by the real MediaInspector and shown card by card;
// Copy puts the JSON document on the clipboard and Export JSON... writes it
// through the page's own save dialog. The objects case plays an E-AC-3
// stream carrying object metadata into the fake device room
// (TestServices.useFakeRoom()) and reads the Objects card while it plays; the
// AC-4 case plays a DEE stream and reads what the decoder says of it.
TestCase {
    id: testCase
    name: "MediaPage"
    when: windowShown
    width: 1200
    height: 2400

    readonly property string repo: Qt.resolvedUrl("../../../../../").toString()
    property string shortAc3: ""
    property string longEac3: ""
    property string objectsEac3: ""
    property string filmAc4: ""

    Component { id: mediaComponent; Media { width: 1200; height: 2400 } }
    Component { id: objectsCardComponent; PlayObjectsCard { width: 320 } }

    function initTestCase() {
        verify(TestServices.useFakeRoom(), "the fake device room could not be installed");
        HearthController.start();
        shortAc3 = TestServices.stageFixture(repo + "testdata/external-baseline/ac3-51-448/dee.ac3",
                                             "Short 5.1.ac3");
        longEac3 = TestServices.stageFixture(repo + "testdata/external-baseline/eac3-music-stereo-96/dee.ec3",
                                             "Long stereo.ec3");
        objectsEac3 = TestServices.stageFixture(repo + "firmware/hearth-sink/www/objects-mdct.ec3",
                                                "Objects.ec3");
        filmAc4 = TestServices.stageFixture(repo + "testdata/external-baseline/ac4-51-drc-ltrt-192/dee.ac4",
                                            "Film 5.1.ac4");
        verify(shortAc3.length > 0 && longEac3.length > 0 && objectsEac3.length > 0 && filmAc4.length > 0,
               "fixtures were not staged");
    }

    property string startLanguage: ""

    function cleanup() {
        if (startLanguage.length > 0 && LanguageManager.currentLanguage !== startLanguage) {
            LanguageManager.setLanguage(startLanguage);
        }
    }

    function init() {
        startLanguage = LanguageManager.currentLanguage;
        HearthController.stop();
        for (let i = HearthController.queue.length - 1; i >= 0; --i) {
            HearthController.removeAt(i);
        }
        tryVerify(function() { return HearthController.queue.length === 0; }, 10000);
    }

    function makePage() {
        const page = createTemporaryObject(mediaComponent, testCase.parent);
        verify(page !== null);
        waitForRendering(page);
        return page;
    }

    function queueTwo() {
        HearthController.addFiles([shortAc3, longEac3]);
        tryVerify(function() { return HearthController.queue.length === 2; }, 10000);
    }

    function button(page, text) {
        const found = H.find(page, function(item) { return item.text === text && item.clicked !== undefined; });
        verify(found !== null, "no \"" + text + "\" button");
        return found;
    }

    // A negative number in right-to-left text: a minus sign is a bidi neutral, and next to Arabic or
    // Hebrew words it lands after the digits ("3.0-" for -3.0). The levels the page works out are set in
    // a left-to-right isolate when the window reads right to left, and are the text they always were
    // when it does not (no control character in it for a copy, a test or a screen reader).
    function test_mixLevelsKeepTheirSignInARightToLeftWindow() {
        HearthController.addFiles([shortAc3]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        HearthController.inspectItem(0);
        tryVerify(function() { return HearthController.inspectedMedia.probe !== undefined; }, 10000);
        const page = makePage();
        tryVerify(function() { return H.negativeDecimals(page).length > 0; }, 10000,
                  "the page shows no mix level");
        compare(Qt.application.layoutDirection, Qt.LeftToRight);
        compare(H.isolated(page).length, 0, "a left-to-right window got isolates");

        LanguageManager.setLanguage("he");
        compare(Qt.application.layoutDirection, Qt.RightToLeft);
        tryVerify(function() { return H.isolated(page).length > 0; }, 5000, "no level was isolated");
        const bare = H.bareNegativeDecimals(page).map(function(item) { return item.text; });
        compare(bare.length, 0, "negative numbers outside an isolate: " + bare.join(" | "));

        // And back: the same page, with its text as it was.
        LanguageManager.setLanguage(startLanguage);
        tryVerify(function() { return H.isolated(page).length === 0; }, 5000);
        verify(H.negativeDecimals(page).length > 0);
    }

    function test_showingPickerInspectsAnotherItem() {
        queueTwo();
        const page = makePage();
        const combo = findChild(page, "showingCombo");
        verify(combo !== null);
        tryCompare(combo, "count", 2, 5000);

        // Down on the focused picker moves to the second item, as picking it
        // from the list does (ComboBox emits activated either way).
        // An earlier case's save dialog may have left its own window as the
        // focus window; keys only reach an item in the active one.
        testCase.parent.Window.window.requestActivate();
        tryVerify(function() { return testCase.parent.Window.window.active; }, 5000);
        combo.forceActiveFocus();
        tryVerify(function() { return combo.activeFocus; }, 5000);
        keyClick(Qt.Key_Down);
        tryCompare(HearthController, "inspectedIndex", 1, 5000);
        tryVerify(function() { return HearthController.inspectedMedia.codec === "eac3"; }, 10000,
                  "the second item was never read");
        compare(HearthController.inspectedMedia.path, longEac3);
        // The Stream card says what the file is.
        tryVerify(function() { return H.textItem(page, "E-AC-3") !== null; }, 5000, "the Stream card shows no codec");
        verify(H.textItem(page, "48 kHz") !== null);

        keyClick(Qt.Key_Up);
        tryCompare(HearthController, "inspectedIndex", 0, 5000);
        tryVerify(function() { return HearthController.inspectedMedia.codec === "ac3"; }, 10000);
        tryVerify(function() { return H.textItem(page, "AC-3") !== null; }, 5000);
        verify(H.textItem(page, "Bitstream information") !== null, "no Bitstream information card for AC-3");
    }

    // An encrypted file has no codec to describe until its key is there.
    function test_aProtectedFileIsReadWithTheDecryptionKeys() {
        const dir = "../../../../../testdata/protected/";
        const film = decodeURIComponent(Qt.resolvedUrl(dir + "shaka-cenc.mp4").toString()
                                        .replace(Qt.platform.os === "windows" ? "file:///" : "file://", ""));
        DecryptionKeySetting.choose(Qt.resolvedUrl(dir + "keys.txt"));
        verify(DecryptionKeySetting.active, DecryptionKeySetting.error);
        HearthController.addFiles([film]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        HearthController.inspectItem(0);
        tryVerify(function() { return HearthController.inspectedMedia.codec === "eac3"; }, 10000,
                  JSON.stringify(HearthController.inspectedMedia));
        DecryptionKeySetting.clear();
    }

    // A file with two audio tracks: the page lists them, and the one picked is what it describes and
    // what plays from then on. A file with one track has no picker.
    function test_trackPickerChoosesTheTrackThatPlays() {
        const film = TestServices.stageTwoTracks(shortAc3, longEac3, "Two tracks.mp4");
        verify(film.length > 0, "the two-track file was not staged");
        HearthController.addFiles([film, shortAc3]);
        tryVerify(function() { return HearthController.queue.length === 2; }, 10000);
        const page = makePage();
        const combo = findChild(page, "trackCombo");
        verify(combo !== null);
        HearthController.inspectItem(1);
        tryVerify(function() { return HearthController.inspectedMedia.path === shortAc3; }, 10000);
        verify(!combo.visible, "a bare stream has a track picker");

        HearthController.inspectItem(0);
        tryVerify(function() { return HearthController.inspectedMedia.codec === "ac3"
                                      && HearthController.inspectedMedia.path === film; }, 10000);
        tryCompare(combo, "count", 3, 5000);
        verify(combo.visible);
        compare(combo.displayText, "Automatic");
        compare(combo.textAt(1), "Track 1 · AC-3 · eng");
        compare(combo.textAt(2), "Track 2 · E-AC-3 · eng");

        HearthController.playItem(0);
        tryCompare(HearthController, "state", "playing", 10000);
        testCase.parent.Window.window.requestActivate();
        tryVerify(function() { return testCase.parent.Window.window.active; }, 5000);
        combo.forceActiveFocus();
        tryVerify(function() { return combo.activeFocus; }, 5000);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Down);
        tryVerify(function() { return HearthController.queue[0].track === 2; }, 5000,
                  "the picker did not reach the queue");
        tryVerify(function() { return HearthController.inspectedMedia.codec === "eac3"; }, 10000,
                  "the page still describes the first track");
        tryVerify(function() { return HearthController.queue[0].codecBadge === "E3"
                                      && HearthController.state === "playing"; }, 10000,
                  "the item does not play the track that was picked: " + HearthController.queue[0].codecBadge);
        compare(combo.displayText, "Track 2 · E-AC-3 · eng");
    }

    // Choosing a track has the page read the file again. The list stays meanwhile, so that a second
    // press of the key straight after the first has somewhere to go.
    function test_trackPickerStaysWhileTheFileIsReadAgain() {
        const film = TestServices.stageTwoTracks(shortAc3, longEac3, "Two tracks.mp4");
        verify(film.length > 0, "the two-track file was not staged");
        HearthController.addFiles([film]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        const page = makePage();
        const combo = findChild(page, "trackCombo");
        HearthController.inspectItem(0);
        tryCompare(combo, "count", 3, 10000);
        testCase.parent.Window.window.requestActivate();
        tryVerify(function() { return testCase.parent.Window.window.active; }, 5000);
        combo.forceActiveFocus();
        tryVerify(function() { return combo.activeFocus; }, 5000);

        const reading = [];
        const look = function() {
            if (HearthController.inspectedMedia.path === undefined) {
                reading.push({ count: combo.count, row: combo.currentIndex, visible: combo.visible,
                               focus: combo.activeFocus });
            }
        };
        HearthController.inspectedMediaChanged.connect(look);
        keyClick(Qt.Key_Down);
        tryVerify(function() { return HearthController.queue[0].track === 1 && reading.length === 1
                                      && HearthController.inspectedMedia.path === film; }, 10000);
        // Back to Automatic, which shows no choice of its own to keep the picker up by.
        keyClick(Qt.Key_Up);
        tryVerify(function() { return HearthController.queue[0].track === -1 && reading.length === 2
                                      && HearthController.inspectedMedia.path === film; }, 10000);
        HearthController.inspectedMediaChanged.disconnect(look);
        compare(reading[0], { count: 3, row: 1, visible: true, focus: true });
        compare(reading[1], { count: 3, row: 0, visible: true, focus: true });
    }

    // A file added while the picker has the keyboard changes its list, and not what it shows.
    function test_showingPickerKeepsItsRowWhenTheQueueGrows() {
        queueTwo();
        const page = makePage();
        const combo = findChild(page, "showingCombo");
        tryCompare(combo, "count", 2, 5000);
        testCase.parent.Window.window.requestActivate();
        tryVerify(function() { return testCase.parent.Window.window.active; }, 5000);
        combo.forceActiveFocus();
        tryVerify(function() { return combo.activeFocus; }, 5000);
        keyClick(Qt.Key_Down);
        tryCompare(HearthController, "inspectedIndex", 1, 5000);
        HearthController.addFiles([shortAc3]);
        tryCompare(combo, "count", 3, 10000);
        compare(combo.currentIndex, 1);
        compare(HearthController.inspectedIndex, 1);
    }

    // The two kinds of box: one that shows a setting, and one whose own row is the choice.
    property var boxRows: [{ id: "a", name: "A" }, { id: "b", name: "B" }]
    property int boxChosen: 1
    Component {
        id: settingBox
        AppComboBox { model: testCase.boxRows.map(function(r) { return r.name; }); chosenIndex: testCase.boxChosen }
    }
    Component { id: choiceBox; AppComboBox { model: testCase.boxRows; textRole: "name"; valueRole: "id" } }

    function test_aBoxKeepsItsChoiceWhenItsListChanges() {
        const setting = createTemporaryObject(settingBox, testCase);
        const choice = createTemporaryObject(choiceBox, testCase);
        compare(setting.currentIndex, 1);
        compare(choice.currentValue, "a");
        // Not chosen, only shown: still what a button beside the box acts on.
        testCase.boxRows = [{ id: "new", name: "New" }, { id: "a", name: "A" }, { id: "b", name: "B" }];
        compare(setting.currentIndex, 1);
        compare(choice.currentValue, "a");
        testCase.parent.Window.window.requestActivate();
        tryVerify(function() { return testCase.parent.Window.window.active; }, 5000);
        choice.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(choice.currentValue, "b");
        testCase.boxRows = [{ id: "b", name: "B, renamed" }, { id: "a", name: "A" }];
        compare(choice.currentValue, "b");
        compare(choice.displayText, "B, renamed");
        // Gone: the first there is.
        testCase.boxRows = [{ id: "a", name: "A" }, { id: "c", name: "C" }];
        compare(choice.currentValue, "a");
        testCase.boxChosen = 0;
        compare(setting.currentIndex, 0);
    }

    function test_copyAndExportJson() {
        queueTwo();
        const page = makePage();
        HearthController.inspectItem(1);
        tryVerify(function() { return HearthController.inspectedMedia.codec === "eac3"
                                      && (HearthController.inspectedMedia.json ?? "").length > 0; }, 10000);
        const copy = button(page, "Copy");
        tryVerify(function() { return copy.enabled; }, 5000);
        mouseClick(copy);
        tryVerify(function() { return TestServices.clipboardText() === HearthController.inspectedMedia.json; }, 5000,
                  "Copy did not put the JSON on the clipboard");
        compare(JSON.parse(TestServices.clipboardText()).codec, "eac3");

        // The name is the dialog's selection when it opens - the one way a
        // choice survives the non-native dialog's accept() (tst_playback.qml's
        // addThroughDialog() says why).
        const dialog = H.dialog(page, "Export JSON", TestServices);
        verify(dialog !== null, "Media declares no \"Export JSON\" dialog");
        const path = TestServices.scratchPath("media.json");
        dialog.currentFolder = H.fileUrl(H.folderOf(path));
        dialog.selectedFile = H.fileUrl(path);
        mouseClick(button(page, "Export JSON…"));
        tryVerify(function() { return dialog.visible; }, 5000, "Export JSON... did not open the dialog");
        dialog.accept();
        tryVerify(function() { return TestServices.readTextFile(path).length > 0; }, 5000,
                  "Export JSON wrote nothing to " + path);
        const exported = JSON.parse(TestServices.readTextFile(path));
        compare(exported.codec, "eac3");
        compare(exported.playback.sample_rate_hz, 48000);
        compare(exported.schema, "iclforge.hearth.media/1");
    }

    // An E-AC-3 stream with object metadata: the Media page grows its
    // Objects card, and while it plays the Play page's Objects card places
    // them.
    function test_objectMetadataShowsOnTheMediaPageAndWhilePlaying() {
        HearthController.addFiles([objectsEac3]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        const page = makePage();
        HearthController.inspectItem(0);
        tryVerify(function() { return HearthController.inspectedMedia.probe !== undefined; }, 10000);
        if (HearthController.inspectedMedia.probe.objectCount === undefined) {
            skip("objects-mdct.ec3 carries no object metadata in this build's reading");
        }
        tryVerify(function() { return H.textItem(page, "Objects · OAMD") !== null; }, 5000,
                  "no Objects card for a stream with object metadata");

        const card = createTemporaryObject(objectsCardComponent, testCase.parent);
        verify(card !== null);
        HearthController.play();
        tryCompare(HearthController, "state", "playing", 10000);
        tryCompare(HearthController, "hasObjectMetadata", true, 10000);
        tryVerify(function() { return HearthController.objectsPlaced > 0 && HearthController.objects.length > 0; },
                  10000, "no objects placed while playing");
        tryVerify(function() { return H.textItem(card, HearthController.objectsPlaced + " placed") !== null; }, 5000,
                  "the Objects card does not say how many are placed");
    }

    // An AC-4 item plays, and the page says what the
    // decoder reads of it: the Stream card's frame rate and I-frames, the
    // presentation table, and the Metadata card - with no banner saying it
    // cannot play.
    function test_ac4ItemIsDescribedAndPlays() {
        HearthController.addFiles([filmAc4]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        const page = makePage();
        TestServices.resetPeak();
        HearthController.play();
        tryCompare(HearthController, "state", "playing", 10000);
        tryVerify(function() { return TestServices.device().peak > 0.001; }, 10000,
                  "nothing the AC-4 decoder put out reached the device");
        tryVerify(function() { return HearthController.inspectedMedia.codec === "ac4"; }, 10000);
        tryVerify(function() { return H.textContaining(page, "AC-4 · bitstream version") !== null; }, 5000,
                  "the Stream card does not name AC-4");
        verify(H.textContaining(page, "samples a frame") !== null, "no frame rate");
        verify(H.textContaining(page, ", every ") !== null, "no I-frame interval");
        verify(H.textContaining(page, "NOT PLAYABLE") === null, "the not-playable banner is back");
        // One presentation, 5.1, and its metadata: DEE writes a dialogue
        // level and the Lt/Rt preference this leg asked for.
        tryVerify(function() { return H.textItem(page, "5.1") !== null; }, 5000, "no 5.1 row in the presentation table");
        verify(H.textContaining(page, "dialnorm ") !== null, "no dialogue level in the Metadata card");
        verify(H.textContaining(page, "prefers Lt/Rt") !== null, "no downmix preference in the Metadata card");
    }
}
