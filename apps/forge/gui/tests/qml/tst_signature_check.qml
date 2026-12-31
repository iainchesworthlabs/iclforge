import QtQuick
import QtTest

import ForgeGui

// The check of an AC-4 content signature in the QC dialog, on streams that `forge ac4-sign` wrote.
// The certificates name "ICL Forge Test", and the private keys were thrown away.
TestCase {
    id: testCase
    name: "SignatureCheck"
    when: windowShown

    Component {
        id: mainWindowComponent
        Main {}
    }

    property var win: null
    property var dialog: null

    function fixture(name) {
        return Qt.resolvedUrl("../fixtures/" + name);
    }

    function init() {
        SignatureCheck.clearTrust();
        SignatureCheck.atSignedDate = false;
        win = createTemporaryObject(mainWindowComponent, testCase);
        verify(win !== null);
        dialog = findChild(win, "qcDialog");
        verify(dialog !== null);
        dialog.open();
        tryCompare(dialog, "opened", true);
    }

    function cleanup() {
        tryCompare(SignatureCheck, "busy", false, 15000);
        tryCompare(QcController, "busy", false, 15000);
        dialog.close();
    }

    // As a file chosen in the dialog.
    function open(name) {
        tryCompare(QcController, "busy", false, 15000);
        findChild(win, "qcFileDialog").selectedFile = fixture(name);
        findChild(win, "qcFileDialog").accepted();
        tryCompare(QcController, "busy", false, 15000);
        tryCompare(SignatureCheck, "busy", false, 15000);
    }

    function trust(name) {
        findChild(win, "qcTrustDialog").selectedFile = fixture(name);
        findChild(win, "qcTrustDialog").accepted();
        tryCompare(SignatureCheck, "busy", false, 15000);
    }

    function item(name) {
        const found = findChild(dialog, name);
        verify(found !== null, name);
        return found;
    }

    function test_aSignerIsValidOnlyOnceTrusted() {
        open("ac4-signed.ac4");
        compare(QcController.hasResult, true);
        verify(item("qcSignature").visible);
        compare(SignatureCheck.outcome, "untrusted");
        verify(item("qcSignatureVerdict").text.indexOf("nothing that you trust") > 0);
        verify(item("qcSignatureSigner").text.indexOf("CN=ICL Forge Test Signer") > 0);
        verify(item("qcSignatureSigner").text.indexOf(SignatureCheck.signedDate) > 0);

        trust("ac4-signer-root.pem");
        compare(SignatureCheck.outcome, "valid");
        compare(item("qcSignatureTrustName").text, "ac4-signer-root.pem");
        compare(item("qcSignatureVerdict").color, Theme.good);
        compare(SignatureCheck.findings, "");
        verify(SignatureCheck.anchor.indexOf("ICL Forge Test Root") > 0);

        item("qcSignatureClearTrust").clicked();
        tryCompare(SignatureCheck, "busy", false, 15000);
        compare(SignatureCheck.outcome, "untrusted");
        compare(item("qcSignatureClearTrust").visible, false);
    }

    function test_aPublicKeyIsTrustedToo() {
        open("ac4-signed.ac4");
        trust("ac4-signer-public-key.pem");
        compare(SignatureCheck.outcome, "valid");
        // Another signer's key replaces it, and vouches for nothing here.
        trust("ac4-other-public-key.pem");
        compare(SignatureCheck.outcome, "untrusted");
    }

    function test_aFileThatIsNeitherChangesNothing() {
        open("ac4-signed.ac4");
        trust("ac4-signer-root.pem");
        trust("speakers-2-1.wav");
        verify(item("qcSignatureTrustError").visible);
        verify(SignatureCheck.trustError.indexOf("speakers-2-1.wav") === 0);
        compare(SignatureCheck.trustName, "ac4-signer-root.pem");
        compare(SignatureCheck.outcome, "valid");
    }

    function test_anAlteredStreamIsNotValid() {
        trust("ac4-signer-root.pem");
        open("ac4-signed-altered.ac4");
        compare(SignatureCheck.outcome, "content-altered");
        verify(item("qcSignature").visible);
        verify(item("qcSignatureVerdict").text.indexOf("Not valid") === 0);
        compare(item("qcSignatureVerdict").color, Theme.bad);
        verify(item("qcSignatureFindings").text.indexOf("content digest: ") >= 0);
    }

    // The certificate was valid when it signed in 2020, and is not now.
    function test_theDateOfSigningIsJudgedOnlyWhenAsked() {
        trust("ac4-signer-expired-root.pem");
        open("ac4-signed-expired.ac4");
        compare(SignatureCheck.outcome, "chain-rejected");
        const box = item("qcSignatureAtSignedDate");
        box.toggle();
        box.toggled();
        tryCompare(SignatureCheck, "busy", false, 15000);
        compare(SignatureCheck.outcome, "valid");
    }

    function test_anUnsignedStreamSaysSo() {
        open("ac4-unsigned.ac4");
        compare(SignatureCheck.outcome, "no-signature");
        verify(item("qcSignature").visible);
        compare(item("qcSignatureFindings").visible, false);
        compare(item("qcSignatureTrustButton").visible, false);
    }

    function test_noOtherStreamShowsASignature() {
        open("ac4-signed.ac4");
        open("one-block-frames.ec3");
        compare(SignatureCheck.hasResult, false);
        compare(item("qcSignature").visible, false);
    }
}
