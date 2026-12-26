import QtQuick
import QtTest

import ForgeGui

// The file of decryption keys in Preferences, and what it is for: the stream player opens a
// protected MP4 with it, and says why it cannot without it. The files are Shaka Packager's and
// their keys (testdata/protected).
TestCase {
    id: testCase
    name: "DecryptionKeys"
    when: windowShown

    readonly property url keyFile: Qt.resolvedUrl("../../../../../testdata/protected/keys.txt")
    readonly property url notKeys: Qt.resolvedUrl("../../../../../testdata/protected/clear-ac3.ac3")
    readonly property url protectedFile:
        Qt.resolvedUrl("../../../../../testdata/protected/shaka-cenc.mp4")

    Component { id: mainWindowComponent; Main {} }

    function cleanup() {
        decryptionKeySetting.clear();
    }

    function open(url) {
        StreamPlayerController.openFile(url);
        tryCompare(StreamPlayerController, "busy", false, 15000);
    }

    function test_theKeyFileOpensAProtectedFile() {
        verify(!decryptionKeySetting.active);
        open(protectedFile);
        verify(!StreamPlayerController.hasResult);
        verify(StreamPlayerController.error.indexOf("no decryption key was given") >= 0,
               StreamPlayerController.error);

        decryptionKeySetting.choose(keyFile);
        verify(decryptionKeySetting.active);
        compare(decryptionKeySetting.error, "");
        open(protectedFile);
        compare(StreamPlayerController.error, "");
        verify(StreamPlayerController.hasResult);
        verify(StreamPlayerController.durationSeconds > 0);

        decryptionKeySetting.clear();
        verify(!decryptionKeySetting.active);
        open(protectedFile);
        verify(!StreamPlayerController.hasResult);
    }

    function test_preferencesShowTheFileAndWhatIsWrongWithIt() {
        const win = createTemporaryObject(mainWindowComponent, testCase);
        verify(win !== null);
        win.prefsDialog.open();
        tryVerify(() => win.prefsDialog.opened);
        const shown = findChild(win.prefsDialog.contentItem, "prefsDecryptionKeyFile");
        const error = findChild(win.prefsDialog.contentItem, "prefsDecryptionKeyError");
        const reset = findChild(win.prefsDialog.contentItem, "prefsDecryptionKeyReset");
        verify(shown !== null && error !== null && reset !== null);
        compare(shown.text, "None");
        verify(!error.visible);
        verify(!reset.visible);

        decryptionKeySetting.choose(keyFile);
        verify(shown.text.endsWith("keys.txt"), shown.text);
        verify(!error.visible);
        verify(reset.visible);

        decryptionKeySetting.choose(notKeys);
        verify(shown.text.endsWith("clear-ac3.ac3"), shown.text);
        verify(!decryptionKeySetting.active, "the keys of the file before are still in use");
        verify(error.visible);
        verify(error.text.length > 0);

        reset.clicked();
        compare(shown.text, "None");
        verify(!error.visible);
    }

    // The report names no key file and no key, though a message in it can.
    function test_theDiagnosticsDoNotNameTheKeyFile() {
        decryptionKeySetting.choose(keyFile);
        const report = EncoderController.diagnosticsReport();
        verify(report.indexOf("key file in Preferences: set") >= 0, report);
        verify(report.indexOf("keys.txt") < 0, report);
        verify(report.indexOf("00112233445566778899aabbccddeeff") < 0);
    }
}
