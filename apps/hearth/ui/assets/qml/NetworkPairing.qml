import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Hearth

// The pairing view: a sink not paired with this computer. Pairing is asked for with
// the button here, never by selecting the row - selecting one only shows what
// it is, and asking takes the sink from whichever server holds it
// (network_sinks.hpp's own header comment). The sink shows a six-digit code
// only once pairing is allowed on the sink itself, which the page always says
// first: a code that shows without it can be another device's, relayed
// (Sendspin's pairing.md, Pairing Window). The person copies the code into the
// boxes. NetworkController.selectedSink.pairing says which step to show: "none"
// (the button), "requested" (reaching the sink), "waiting" (the sink waits for
// its own operator) and "code"/"active" (the boxes).
RowLayout {
    id: root
    anchors.fill: parent
    spacing: Theme.gap * 2

    readonly property var sink: NetworkController.selectedSink
    readonly property string step: root.sink.pairing ?? "none"
    readonly property bool typing: root.step === "code" || root.step === "active"
    // A code that did not match leaves the boxes for the next one, empty.
    readonly property string error: NetworkController.pairingError
    onErrorChanged: {
        if (root.error.length > 0) {
            root.clearCode();
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 2
        spacing: Theme.gap

        Card {
            ordinal: "02"
            title: qsTr("Pair %1").arg(root.sink.name ?? "")

            PlainText {
                Layout.fillWidth: true
                // Every wrapped or elided Text in a fillWidth Layout needs
                // this, or its default minimum (its full, single-line width)
                // can force the whole column wider than intended - found the
                // hard way when one sentence in NetworkSinkList.qml's own
                // footer swallowed most of the page (its own comment there
                // has the full story).
                Layout.minimumWidth: 0
                text: qsTr("%1 is not paired with this computer. Pairing makes a key that both "
                           + "keep. After that, the sink accepts streams from Hearth without a "
                           + "code.")
                          .arg(root.sink.name ?? "")
                color: Theme.text
                wrapMode: Text.WordWrap
            }

            PlainText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: (root.sink.notice ?? "").length > 0 && !root.typing
                text: qsTr("%1 Pairing takes it from the other server.").arg(root.sink.notice ?? "")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }

            PlainText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                objectName: "networkPairingInstruction"
                text: root.sink.dialledIn === true
                      ? qsTr("Pair, and then type the six-digit code that the web page shows.")
                      : (root.sink.pageUrl ?? "").length > 0
                      ? qsTr("First, allow pairing on the sink: on its screen, on its own page (%1) or on "
                            + "its console. Then type the six-digit code that it shows. Do not use a "
                            + "code that shows when you did not allow pairing on the sink.").arg(root.sink.pageUrl)
                      : qsTr("First, allow pairing on the sink: on its screen, on its own page or on its "
                            + "console. Then type the six-digit code that it shows. Do not use a code "
                            + "that shows when you did not allow pairing on the sink.")
                color: Theme.text
                wrapMode: Text.WordWrap
            }

            // --- 1: ask ----------------------------------------------------
            RowLayout {
                visible: root.step === "none"
                spacing: Theme.gap

                AppButton {
                    objectName: "networkPairingStart"
                    text: qsTr("Pair with this computer")
                    enabled: root.sink.canPair === true
                    onClicked: NetworkController.pairSink(root.sink.id)
                }
            }

            // --- 2: reaching the sink, and waiting for its operator --------
            RowLayout {
                visible: root.step === "requested" || root.step === "waiting"
                spacing: Theme.gap

                BusyMark {
                    implicitWidth: 24
                    implicitHeight: 24
                    running: visible
                }
                PlainText {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    objectName: "networkPairingWaiting"
                    text: root.step === "waiting"
                          ? qsTr("%1 waits until you allow pairing on it.").arg(root.sink.name ?? "")
                          : qsTr("Asking %1 to pair…").arg(root.sink.name ?? "")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                }
                AppButton {
                    text: qsTr("Cancel")
                    onClicked: NetworkController.cancelPairing(root.sink.id)
                }
            }

            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                objectName: "networkPairingSinkMessage"
                visible: root.step === "waiting" && (root.sink.pairingMessage ?? "").length > 0
                // Plain text: an unpaired device wrote it.
                textFormat: Text.PlainText
                text: qsTr("The sink says: “%1”").arg(root.sink.pairingMessage ?? "")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }

            // --- 3: the code -----------------------------------------------
            Text {
                visible: root.typing
                text: qsTr("THE CODE THE SINK SHOWS")
                color: Theme.textMuted
                font.pixelSize: Theme.fontMicro
                font.bold: true
            }

            RowLayout {
                visible: root.typing
                spacing: Theme.gap / 2

                Repeater {
                    id: digitFields
                    model: NetworkController.pairingDigitCount

                    property var digits: []

                    delegate: TextField {
                        id: digitField
                        required property int index
                        objectName: "networkPairingDigit-" + index
                        implicitWidth: 48
                        implicitHeight: 48
                        horizontalAlignment: Text.AlignHCenter
                        font.family: Theme.monoFamily
                        font.pixelSize: Theme.fontTitle
                        maximumLength: 1
                        validator: RegularExpressionValidator { regularExpression: /[0-9]/ }
                        Accessible.name: qsTr("Digit %1 of %2").arg(index + 1).arg(digitFields.model)

                        onTextChanged: {
                            if (text.length === 1 && index + 1 < digitFields.count) {
                                digitFields.itemAt(index + 1).forceActiveFocus();
                            }
                            root.updateCode();
                        }
                        Keys.onPressed: function(event) {
                            if (event.key === Qt.Key_Backspace && text.length === 0 && index > 0) {
                                digitFields.itemAt(index - 1).forceActiveFocus();
                            }
                        }
                    }
                }
            }

            PlainText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: text.length > 0
                text: NetworkController.pairingError
                color: Theme.bad
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }

            RowLayout {
                visible: root.typing
                spacing: Theme.gap

                AppButton {
                    objectName: "networkPairingPair"
                    text: qsTr("Pair")
                    enabled: root.codeComplete()
                    onClicked: NetworkController.submitPairingCode(root.sink.id, root.currentCode())
                }
                AppButton {
                    objectName: "networkPairingCancel"
                    text: qsTr("Cancel")
                    onClicked: NetworkController.cancelPairing(root.sink.id)
                }
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: qsTr("✓ The connection to the sink is encrypted before any code is typed.")
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        Item { Layout.fillHeight: true }
    }

    NetworkSinkInfo {
        // fillWidth, not just preferredWidth: a Layout item without it can
        // still grow past its preferredWidth ratio to its own content's
        // implicit size when there's room, which broke NetworkSinkList's
        // 300px column the same way (that file's own comment has the story)
        // - explicit fillWidth is what makes the 2:1 split with the
        // ColumnLayout on the left actually hold.
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        sink: root.sink
    }

    function currentCode() {
        let code = "";
        for (let i = 0; i < digitFields.count; ++i) {
            const field = digitFields.itemAt(i);
            code += field ? field.text : "";
        }
        return code;
    }
    function codeComplete() {
        return root.currentCode().length === NetworkController.pairingDigitCount;
    }
    function clearCode() {
        for (let i = digitFields.count - 1; i >= 0; --i) {
            const field = digitFields.itemAt(i);
            if (field) {
                field.text = "";
            }
        }
    }
    function updateCode() {
        // Nothing is submitted per keystroke - a pairing window admits 20
        // rounds of a dynamic code, so a partial guess sent early
        // would burn one for nothing. "Pair" enables once every box is full.
    }
}
