import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import Hearth
import HearthDecryption
import HearthLanguage
import HearthProfiling

// The Settings page: playback,
// network (with the pairing records A6's Sendspin server will start filling
// in), appearance, language and a diagnostics export - the same five cards
// the mockup shows, in the same order - and a sixth, About, whose one button
// opens the About dialog (the family reaches About from Settings). Playback
// and network are real engine settings, kept through HearthController's
// QSettingsStore (apps/hearth/ui/src/hearth_controller.cpp) the way
// apps/hearth/engine/src/settings_model.hpp says the window has to. Appearance
// writes straight to Theme, the way apps/crucible/ui/assets/qml/SettingsPage.qml's
// own theme/palette/textScale trio does - Main.qml binds Theme to it the
// same way.
ScrollView {
    id: root
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    // The label gutter settings.png measures: every control in both columns
    // starts 122 px after the card's content edge, which is this plus
    // Theme.gap. In pixels scaled by the text-size setting, since a label
    // that grows has to keep its column.
    readonly property int labelWidth: Math.round(110 * Theme.fontScale)

    // About Hearth…: Main.qml opens the AboutDialog over the page. About is
    // reached from Settings in all three programs; the keyboard reference's
    // own About… (ShortcutsDialog.qml) is still there beside it.
    signal showAbout()

    // Where the diagnostics file goes. selectedFile is set before open(), so
    // the suggested name and folder appear in the dialog - the same shape as
    // apps/forge/gui/assets/qml/PreferencesDialog.qml's own diagnosticsDialog.
    FileDialog {
        id: diagnosticsDialog
        title: qsTr("Save diagnostics")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: [qsTr("Text files (*.txt)"), qsTr("All files (*)")]
        onAccepted: HearthController.exportDiagnostics(selectedFile.toString())
    }

    FileDialog {
        id: decryptionKeyDialog
        title: qsTr("Choose the file of decryption keys")
        nameFilters: [qsTr("Text files (*.txt)"), qsTr("All files (*)")]
        onAccepted: DecryptionKeySetting.choose(selectedFile)
    }

    // The same report Save/Copy already produce, refreshed on a timer while
    // open - diagnosticsReport() is a plain invokable with no signal a
    // declarative binding could follow, so this re-invokes it itself rather
    // than binding to it once (which would freeze on whatever it returned at
    // page load). Laid out the same way LicencesDialog.qml already is.
    Dialog {
        id: liveDiagnosticsDialog
        objectName: "liveDiagnosticsDialog"
        modal: true
        focus: true
        onOpened: { root.refreshLiveDiagnostics(); liveDiagnosticsCloseButton.forceActiveFocus(); }
        anchors.centerIn: parent
        width: Math.min(760, parent ? parent.width - 60 : 760)
        height: Math.min(640, parent ? parent.height - 60 : 640)
        padding: Theme.space6
        title: ""
        background: Rectangle {
            color: Theme.bg
            border.color: Theme.text
            border.width: 2
        }

        contentItem: ColumnLayout {
            spacing: Theme.space2
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Live diagnostics")
            Text {
                text: qsTr("LIVE DIAGNOSTICS")
                font.pixelSize: Theme.fontMicro
                font.letterSpacing: 1.2
                color: Theme.textMuted
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                TextArea {
                    id: liveDiagnosticsText
                    objectName: "liveDiagnosticsText"
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.fontMono
                    color: Theme.text
                    background: null
                }
            }
            RowLayout {
                Layout.topMargin: Theme.space3
                Item { Layout.fillWidth: true }
                Button {
                    id: liveDiagnosticsCloseButton
                    objectName: "liveDiagnosticsCloseButton"
                    text: qsTr("Close")
                    highlighted: true
                    onClicked: liveDiagnosticsDialog.close()
                }
            }
        }

        Timer {
            interval: 500
            running: liveDiagnosticsDialog.visible
            repeat: true
            onTriggered: root.refreshLiveDiagnostics()
        }
    }

    function refreshLiveDiagnostics() {
        liveDiagnosticsText.text = HearthController.diagnosticsReport();
    }

    ColumnLayout {
        width: root.availableWidth
        implicitWidth: root.availableWidth
        spacing: Theme.gap * 2

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.pad
            spacing: Theme.gap * 2

            // --- left column: playback and network -----------------------
            ColumnLayout {
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: Theme.gap * 2

                Card {
                    ordinal: "01"
                    title: qsTr("Playback")
                    framed: true

                    AppCheckBox {
                        objectName: "settingsGapless"
                        Layout.fillWidth: true
                        text: qsTr("Gapless between items")
                        note: qsTr("Keeps the output open from one item to the next when both have the "
                                  + "same sample rate and speaker layout. When either changes, the "
                                  + "output reopens and the queue says so.")
                        checked: HearthController.gapless
                        onToggled: function(on) { HearthController.gapless = on; }
                    }

                    AppCheckBox {
                        objectName: "settingsResumeQueue"
                        Layout.fillWidth: true
                        text: qsTr("Pick up the queue where it was left")
                        note: qsTr("On the next start, at the item and position playing when Hearth closed.")
                        checked: HearthController.resumeQueue
                        onToggled: function(on) { HearthController.resumeQueue = on; }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("An item fails")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        SegmentedControl {
                            accessibleName: qsTr("When an item fails")
                            currentValue: HearthController.onFailure
                            model: [
                                { value: "skip", label: qsTr("Skip to the next") },
                                { value: "stop", label: qsTr("Stop") }
                            ]
                            onSelected: function(value) { HearthController.onFailure = value; }
                        }
                    }

                    // Karaoke: the nudge a
                    // singer most often needs, because a file's own times and
                    // a particular output path rarely agree to the frame.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("Lyric delay")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        AppSlider {
                            id: lyricDelaySlider
                            objectName: "settingsLyricDelay"
                            Layout.fillWidth: true
                            from: -KaraokeController.maxDelayMs
                            to: KaraokeController.maxDelayMs
                            stepSize: 10
                            snapMode: AppSlider.SnapAlways
                            value: KaraokeController.delayMs
                            onMoved: KaraokeController.delayMs = Math.round(lyricDelaySlider.value)
                            // A drag removes the binding on `value`.
                            Connections {
                                target: KaraokeController
                                function onDelayChanged() { lyricDelaySlider.value = KaraokeController.delayMs; }
                            }
                        }
                        PlainText {
                            objectName: "settingsLyricDelayValue"
                            text: qsTr("%1 ms").arg(Theme.ltr((KaraokeController.delayMs > 0 ? "+" : "")
                                                    + KaraokeController.delayMs))
                            color: Theme.text
                            font.family: Theme.monoFamily
                            font.pixelSize: Theme.fontSmall
                            horizontalAlignment: Text.AlignRight
                            Layout.preferredWidth: Math.round(72 * Theme.fontScale)
                        }
                        AppButton {
                            objectName: "settingsLyricDelayReset"
                            //: Button: set the lyric delay back to zero.
                            text: qsTr("Reset")
                            enabled: KaraokeController.delayMs !== 0
                            onClicked: KaraokeController.delayMs = 0
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Item { Layout.preferredWidth: root.labelWidth }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Shows the lyrics later (+) or sooner (-) than the music, on top of the "
                                      + "timing in the lyrics file. Nudge it when the words are off against "
                                      + "this output.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }

                    // The keys that the listener already has for encrypted files.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("Decryption keys")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        PlainText {
                            objectName: "settingsDecryptionKeyFile"
                            Layout.fillWidth: true
                            text: DecryptionKeySetting.file.length > 0 ? Theme.ltr(DecryptionKeySetting.file)
                                  : DecryptionKeySetting.active ? qsTr("From the environment")
                                  : qsTr("None")
                            color: Theme.text
                            font.family: Theme.monoFamily
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideMiddle
                        }
                        AppButton {
                            objectName: "settingsDecryptionKeyChoose"
                            text: qsTr("Choose…")
                            Accessible.description: qsTr("Choose the file of decryption keys")
                            onClicked: decryptionKeyDialog.open()
                        }
                        AppButton {
                            objectName: "settingsDecryptionKeyReset"
                            //: Button: use no file of decryption keys.
                            text: qsTr("Reset", "decryption keys")
                            visible: DecryptionKeySetting.file.length > 0
                            onClicked: DecryptionKeySetting.clear()
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        visible: DecryptionKeySetting.error.length > 0
                        Item { Layout.preferredWidth: root.labelWidth }
                        PlainText {
                            objectName: "settingsDecryptionKeyError"
                            Layout.fillWidth: true
                            text: DecryptionKeySetting.error
                            color: Theme.accentInk
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Item { Layout.preferredWidth: root.labelWidth }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("A text file with the keys for encrypted MP4, WebM and transport "
                                      + "streams, which you must already have. It applies at once, to "
                                      + "files that you open after this. Hearth keeps the path, and not the keys.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                Card {
                    ordinal: "02"
                    title: qsTr("Network")
                    framed: true

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("Name")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        AppTextField {
                            id: networkNameField
                            objectName: "settingsNetworkName"
                            Layout.preferredWidth: Math.round(320 * Theme.fontScale)
                            Accessible.name: qsTr("Name")
                            onEditingFinished: HearthController.networkName = text
                            // Re-read from the controller whenever it is not
                            // the one being edited, so that it shows what the
                            // engine kept and not what was typed.
                            Binding on text {
                                value: HearthController.networkName
                                when: !networkNameField.activeFocus
                                restoreMode: Binding.RestoreNone
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Item { Layout.preferredWidth: root.labelWidth }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("How sinks and players show this computer.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }

                    AppCheckBox {
                        objectName: "settingsNetworkDiscover"
                        Layout.fillWidth: true
                        text: qsTr("Look for Sendspin players on this network")
                        note: qsTr("Over mDNS. Off, the Network page lists only players already paired.")
                        checked: NetworkController.lookForPlayers
                        onToggled: function(on) { NetworkController.lookForPlayers = on; }
                    }

                    AppCheckBox {
                        objectName: "settingsNetworkWebPlayers"
                        Layout.fillWidth: true
                        text: qsTr("Let web browsers on this network play")
                        note: qsTr("A phone, a tablet or a computer with no Hearth can open a page and "
                                   + "play in a group. Each one must pair first.")
                        checked: NetworkController.webPlayers
                        onToggled: function(on) { NetworkController.webPlayers = on; }
                    }
                    PlainText {
                        objectName: "settingsNetworkWebPlayerAddress"
                        Layout.fillWidth: true
                        visible: NetworkController.webPlayers
                        text: NetworkController.webPlayerUrls.length > 0
                              ? qsTr("On the other device, open %1").arg(NetworkController.webPlayerUrls.join("  "))
                              : qsTr("Hearth cannot serve the page. Another program possibly uses port %1.")
                                    .arg(NetworkController.webPlayerPort)
                        color: NetworkController.webPlayerUrls.length > 0 ? Theme.text : Theme.bad
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: Theme.gap
                        spacing: Theme.gap / 2

                        Text {
                            text: qsTr("PAIRING RECORDS")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontMicro
                            font.bold: true
                            font.letterSpacing: Theme.trackingWide
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: HearthController.pairingRecords.length === 0
                            text: qsTr("There is no sink or player that is paired with this "
                                       + "computer.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }

                        // One bordered table with a rule under the header and
                        // between the rows, not a stack of loose rows - the
                        // shape settings.png draws (and the same one the
                        // output picker's device list wants).
                        Rectangle {
                            Layout.fillWidth: true
                            visible: HearthController.pairingRecords.length > 0
                            implicitHeight: pairingTable.implicitHeight
                            color: Theme.bg
                            border.color: Theme.divider
                            border.width: 1
                            radius: Theme.radius

                            ColumnLayout {
                                id: pairingTable
                                anchors.fill: parent
                                spacing: 0

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.margins: Theme.space2
                                    spacing: Theme.gap
                                    Text {
                                        Layout.fillWidth: true
                                        text: qsTr("SINK OR PLAYER")
                                        color: Theme.textMuted
                                        font.pixelSize: Theme.fontMicro
                                        font.bold: true
                                        font.letterSpacing: Theme.trackingWide
                                    }
                                    Text {
                                        Layout.preferredWidth: Math.round(132 * Theme.fontScale)
                                        text: qsTr("PAIRED")
                                        color: Theme.textMuted
                                        font.pixelSize: Theme.fontMicro
                                        font.bold: true
                                        font.letterSpacing: Theme.trackingWide
                                    }
                                    Item { Layout.preferredWidth: Math.round(64 * Theme.fontScale) }
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.divider
                                }

                                Repeater {
                                    model: HearthController.pairingRecords

                                    delegate: ColumnLayout {
                                        id: pairingRow
                                        required property var modelData
                                        required property int index
                                        Layout.fillWidth: true
                                        spacing: 0

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.margins: Theme.space2
                                            spacing: Theme.gap

                                            PlainText {
                                                Layout.fillWidth: true
                                                text: pairingRow.modelData.name.length > 0
                                                      ? pairingRow.modelData.name
                                                      : pairingRow.modelData.id.substring(0, 12)
                                                color: Theme.text
                                                font.pixelSize: Theme.fontNormal
                                                elide: Text.ElideRight
                                            }
                                            PlainText {
                                                Layout.preferredWidth: Math.round(132 * Theme.fontScale)
                                                text: pairingRow.modelData.pairedOn.length > 0
                                                      ? qsTr("paired %1").arg(pairingRow.modelData.pairedOn)
                                                      : ""
                                                color: Theme.textMuted
                                                font.family: Theme.monoFamily
                                                font.pixelSize: Theme.fontSmall
                                                elide: Text.ElideRight
                                            }
                                            AppButton {
                                                objectName: "pairingForget-" + pairingRow.index
                                                Layout.preferredWidth: Math.round(64 * Theme.fontScale)
                                                //: Button: forget this pairing record. The sink or player must pair again.
                                                text: qsTr("Forget")
                                                Accessible.description: qsTr("Forgets this pairing; it has to pair again with a new code.")
                                                onClicked: HearthController.forgetPairing(pairingRow.modelData.id)
                                            }
                                        }
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 1
                                            visible: pairingRow.index < HearthController.pairingRecords.length - 1
                                            color: Theme.divider
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Kept in this computer's settings folder, readable by your account only. "
                                      + "Forgetting one means pairing again with a new code.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            // --- right column: appearance, language, diagnostics ---------
            ColumnLayout {
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: Theme.gap * 2

                Card {
                    ordinal: "03"
                    title: qsTr("Appearance")
                    framed: true

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("Theme")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        SegmentedControl {
                            accessibleName: qsTr("Theme")
                            currentValue: HearthController.theme
                            model: [
                                //: Option: follow the desktop's own setting.
                                { value: "system", label: qsTr("System") },
                                { value: "light", label: qsTr("Light") },
                                { value: "dark", label: qsTr("Dark") }
                            ]
                            onSelected: function(value) { HearthController.theme = value; }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("Palette")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        SegmentedControl {
                            accessibleName: qsTr("Palette")
                            currentValue: HearthController.palette
                            model: [
                                //: Palette name. A product name: leave it as it is unless the language has an established rendering of its own.
                                { value: "signal", label: qsTr("Signal") },
                                //: Palette name, as "Signal" above.
                                { value: "ink", label: qsTr("Ink") },
                                //: Palette name, as "Signal" above.
                                { value: "console", label: qsTr("Console") },
                                { value: "system", label: qsTr("System") }
                            ]
                            onSelected: function(value) { HearthController.palette = value; }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("Text size")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        SegmentedControl {
                            objectName: "settingsTextSize"
                            accessibleName: qsTr("Text size")
                            currentValue: HearthController.textScale
                            model: [
                                { value: "100", label: "100%" },
                                { value: "125", label: "125%" },
                                { value: "150", label: "150%" },
                                { value: "175", label: "175%" },
                                { value: "system", label: qsTr("System") }
                            ]
                            onSelected: function(value) { HearthController.textScale = value; }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Item { Layout.preferredWidth: root.labelWidth }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Every size in the window follows this; 100% is the size it is drawn at. "
                                      + "System takes the text size the desktop reports and counts 9 pt as 100%.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("Motion")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        SegmentedControl {
                            objectName: "settingsMotion"
                            accessibleName: qsTr("Motion")
                            currentValue: HearthController.motion
                            model: [
                                { value: "system", label: qsTr("System") },
                                { value: "reduced", label: qsTr("Reduced") },
                                { value: "full", label: qsTr("Full") }
                            ]
                            onSelected: function(value) { HearthController.motion = value; }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Item { Layout.preferredWidth: root.labelWidth }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Reduced draws the waiting mark as three still squares instead of a turning spinner. "
                                      + "System follows the desktop's own setting for animation.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                Card {
                    ordinal: "04"
                    title: qsTr("Language")
                    framed: true

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Text {
                            text: qsTr("Language")
                            color: Theme.text
                            font.pixelSize: Theme.fontNormal
                            elide: Text.ElideRight
                            Layout.preferredWidth: root.labelWidth
                        }
                        AppComboBox {
                            id: languageBox
                            objectName: "settingsLanguage"
                            Layout.preferredWidth: Math.round(320 * Theme.fontScale)
                            // "System" first, then every language this build
                            // ships a catalogue for.
                            model: [{ code: "", name: qsTr("System") }]
                                   .concat(LanguageManager.availableLanguages())
                            textRole: "name"
                            valueRole: "code"
                            Accessible.name: qsTr("Language")
                            // Re-chosen from the manager's own state whenever
                            // the model is rebuilt (every retranslate rebuilds
                            // it) or the language changes, so a chosen
                            // language stays chosen - apps/crucible/ui/assets/qml/
                            // SettingsPage.qml's own box does the same.
                            function sync() {
                                currentIndex = LanguageManager.hasOverride()
                                    ? Math.max(0, indexOfValue(LanguageManager.currentLanguage)) : 0;
                            }
                            Component.onCompleted: sync()
                            onModelChanged: sync()
                            Connections {
                                target: LanguageManager
                                function onCurrentLanguageChanged() { languageBox.sync(); }
                            }
                            onActivated: currentValue === ""
                                         ? LanguageManager.useSystemLanguage()
                                         : LanguageManager.setLanguage(currentValue)
                        }
                        Item { Layout.fillWidth: true }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.gap
                        Item { Layout.preferredWidth: root.labelWidth }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("System follows the language the desktop is set to. "
                                       + "Applies at once. The translations are machine-made, and "
                                       + "no speaker checked them.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                Card {
                    ordinal: "05"
                    title: qsTr("Diagnostics")
                    framed: true

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("A text file of what Hearth did: outputs, streams, sinks "
                                   + "found and paired, and every error. It does not contain "
                                   + "pairing keys, codes or file paths.")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                        wrapMode: Text.WordWrap
                    }
                    RowLayout {
                        spacing: Theme.gap

                        AppButton {
                            objectName: "settingsDiagnosticsButton"
                            text: qsTr("Save diagnostics…")
                            Accessible.description: qsTr("Writes a plain-text support file where you choose. Nothing is sent anywhere.")
                            onClicked: {
                                diagnosticsDialog.selectedFile = HearthController.suggestedDiagnosticsFile();
                                diagnosticsDialog.open();
                            }
                        }
                        AppButton {
                            objectName: "settingsDiagnosticsLiveButton"
                            text: qsTr("View live…")
                            Accessible.description: qsTr("Opens the same report in a window that keeps itself up to date. Nothing is sent anywhere.")
                            onClicked: liveDiagnosticsDialog.open()
                        }
                        AppButton {
                            objectName: "settingsDiagnosticsCopyButton"
                            text: qsTr("Copy diagnostics")
                            Accessible.description: qsTr("Copies the same report to the clipboard. Nothing is sent anywhere.")
                            onClicked: {
                                diagnosticsClipboard.text = HearthController.diagnosticsReport();
                                diagnosticsClipboard.selectAll();
                                diagnosticsClipboard.copy();
                            }
                        }
                    }
                    // A hidden TextEdit is the portable way to reach the system
                    // clipboard from pure QML (Media.qml's own copyJson() carries
                    // the identical comment). Set just before each copy rather
                    // than bound to it, since diagnosticsReport() is a plain
                    // invokable with no signal a reactive binding could follow.
                    TextEdit {
                        id: diagnosticsClipboard
                        visible: false
                    }
                    PlainText {
                        objectName: "settingsDiagnosticsMessage"
                        Layout.fillWidth: true
                        visible: HearthController.diagnosticsMessage.length > 0
                        text: HearthController.diagnosticsMessage
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                    }

                    AppCheckBox {
                        objectName: "settingsProfiling"
                        Layout.fillWidth: true
                        enabled: ProfilingSetting.available
                        text: qsTr("Let a Tracy profiler connect")
                        note: qsTr("To look into a performance problem. While it is on, other programs on this computer can read this program's timings and memory. "
                                   + "It goes off when this program closes.")
                        checked: ProfilingSetting.on
                        onToggled: function(on) { ProfilingSetting.on = on; }
                    }
                    PlainText {
                        objectName: "settingsProfilingStatus"
                        Layout.fillWidth: true
                        visible: ProfilingSetting.statusText.length > 0
                        text: ProfilingSetting.statusText
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                    }
                }

                // Where About is reached from in the three programs: what
                // this is, its version and build, and the licences it carries.
                Card {
                    ordinal: "06"
                    title: qsTr("About")
                    framed: true

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("What this is, the version and build it came from, and the licences it carries.")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                        wrapMode: Text.WordWrap
                    }
                    AppButton {
                        objectName: "settingsAboutButton"
                        text: qsTr("About Hearth…")
                        onClicked: root.showAbout()
                    }
                }
            }
        }
    }
}
