import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import ForgeGui

// Settings — a modal on the standard backdrop, squared corners, three
// columns: appearance, what happens when the app opens (plus files and
// runs), and the defaults a new encode starts from (plus capture and the
// command line). Values live in the Settings object Main.qml owns
// (`settings`); this dialog edits a working copy and writes it back on Save,
// so Cancel genuinely cancels. Every row here is wired to real behaviour —
// nothing is a checkbox for a feature that does not exist.
//
// The window calls this "Settings", as Crucible and Hearth do. The file, the
// component and the prefs* object names kept the name they were written with
// (the tests, the catalogues' context and docs/forge/gui/localisation.md
// all name them), and none of it is shown to anyone. Why it keeps Save and
// Cancel when the other two apply at once: docs/forge/gui/index.md, "Settings".
Dialog {
    id: root

    // Main.qml's Settings instance. Save fires the Dialog's own applied()
    // signal (declaring a fresh `signal applied()` here would collide with
    // that inherited signal - Qt flags it as an invalid override).
    property var settings

    // About Forge…: Main.qml opens the AboutDialog over this one. An act, not
    // a setting, so it runs on the press and leaves the working copy below as
    // it is - Cancel and Save still mean what they did when it closes again.
    signal showAbout()

    modal: true
    anchors.centerIn: parent
    width: Math.min(1100, parent ? parent.width - 60 : 1100)
    padding: Theme.space6
    title: ""

    background: Rectangle {
        color: Theme.bg
        border.color: Theme.text
        border.width: 2
    }

    // The working copy.
    property string themeChoice: "system"
    property string textScaleChoice: "100"
    property string motionChoice: "system"
    property string paletteChoice: "signal"
    property string controlsChoice: "guided"
    property string meterChoice: "coded"
    property bool explanationsChoice: true
    property bool warnCodecChoice: false
    property bool restoreSessionChoice: true
    property bool restoreScreenChoice: false
    property string outputFolderChoice: ""
    property string namePatternChoice: "{source}.{ext}"
    property bool keepPartialChoice: true
    property bool cliVisible: true
    property int containerChoice: 0
    property bool vbrDefault: false
    property int bitrateChoice: 448
    property int vbrQualityChoice: 75
    property int drcChoice: 0
    property bool measureChoice: true
    property bool autoMonitorChoice: true
    property bool askRecordNameChoice: false

    onAboutToShow: {
        themeChoice = settings.theme;
        textScaleChoice = settings.textScale;
        motionChoice = settings.motion;
        paletteChoice = settings.palette;
        controlsChoice = settings.controlsOnOpen;
        meterChoice = settings.meterMode;
        explanationsChoice = settings.showExplanations;
        warnCodecChoice = settings.warnCodecChange;
        restoreSessionChoice = settings.restoreSession;
        restoreScreenChoice = settings.restoreScreen;
        outputFolderChoice = settings.outputFolder;
        namePatternChoice = settings.namePattern;
        keepPartialChoice = settings.keepPartial;
        cliVisible = settings.showCli;
        containerChoice = settings.defaultContainerIndex;
        vbrDefault = settings.defaultVbr;
        bitrateChoice = settings.defaultBitrateKbps;
        vbrQualityChoice = settings.defaultVbrQuality;
        drcChoice = settings.defaultDrcIndex;
        measureChoice = settings.defaultMeasureDialnorm;
        autoMonitorChoice = settings.autoMonitor;
        askRecordNameChoice = settings.askRecordName;
    }

    FolderDialog {
        id: outputFolderDialog
        title: qsTr("Choose the output folder")
        onAccepted: root.outputFolderChoice = selectedFolder.toString()
    }

    // Applied at once and not with Save, as the language is: the keys are not one of this dialog's
    // staged choices.
    FileDialog {
        id: decryptionKeyDialog
        title: qsTr("Choose the file of decryption keys")
        nameFilters: [qsTr("Text files (*.txt)"), qsTr("All files (*)")]
        onAccepted: decryptionKeySetting.choose(selectedFile)
    }

    // Where the diagnostics file goes. selectedFile is set before open(), so
    // the suggested name and folder appear in the dialog - the same shape as
    // the Crucible's own Settings page, and the same defaultSuffix, so a
    // support file from either window looks the same to whoever reads it.
    FileDialog {
        id: diagnosticsDialog
        objectName: "diagnosticsDialog"
        title: qsTr("Save diagnostics")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: [qsTr("Text files (*.txt)"), qsTr("All files (*)")]
        onAccepted: EncoderController.exportDiagnostics(selectedFile.toString())
    }

    component PrefsKicker: PlainText {
        font.pixelSize: Theme.fontMicro
        font.letterSpacing: 1.5
        color: Theme.textMuted
    }
    component PrefsLabel: PlainText {
        font.pixelSize: Theme.fontSmall
        color: Theme.text
    }
    component PrefsNote: PlainText {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.pixelSize: Theme.fontMono
        color: Theme.textMuted
    }

    contentItem: ColumnLayout {
        spacing: Theme.space4

        // A Popup/Dialog is not itself an Item ("Accessible must be
        // attached to an Item or an Action" at runtime otherwise) - its
        // contentItem is, and is what a screen reader actually reaches
        // when the dialog opens. title is "" (a styled Text below draws
        // the visible "Settings" heading instead), so Dialog's own
        // title-derived accessible name has nothing to read without this.
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Settings")

        Text {
            text: qsTr("Settings")
            font.pixelSize: Math.round(20 * Theme.fontScale)
            font.family: Theme.headingFamily
            font.weight: Font.ExtraBold
            color: Theme.text
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8

            // ---- Appearance ------------------------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                spacing: Theme.space3

                PrefsKicker { text: qsTr("APPEARANCE") }

                PrefsLabel { text: qsTr("Theme") }
                SegmentedControl {
                    accessibleName: qsTr("Theme")
                    model: [
                        { value: "light", label: qsTr("Light") },
                        { value: "dark", label: qsTr("Dark") },
                        { value: "system", label: qsTr("System") },
                    ]
                    currentValue: root.themeChoice
                    onSelected: (value) => root.themeChoice = value
                }
                PrefsNote {
                    text: qsTr("Light and dark are each hand-tuned per palette; the level thresholds never move.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsLabel { text: qsTr("Text size") }
                SegmentedControl {
                    objectName: "prefsTextSize"
                    accessibleName: qsTr("Text size")
                    // The same five choices, spelled the same way, that the
                    // Crucible offers - see Main.qml's applyTextScale() for
                    // what each one becomes.
                    model: [
                        { value: "100", label: "100%" },
                        { value: "125", label: "125%" },
                        { value: "150", label: "150%" },
                        { value: "175", label: "175%" },
                        { value: "system", label: qsTr("System") },
                    ]
                    currentValue: root.textScaleChoice
                    onSelected: (value) => root.textScaleChoice = value
                }
                PrefsNote {
                    text: qsTr("Every size in the window follows this. 100% is the size of the "
                               + "design. System takes the text size of the desktop, and counts 9 "
                               + "pt as 100%. If that size is larger, the window is also larger. "
                               + "Some panels have a fixed height and can clip the largest sizes — "
                               + "docs/forge/gui/accessibility.md lists them.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsLabel { text: qsTr("Motion") }
                SegmentedControl {
                    objectName: "prefsMotion"
                    accessibleName: qsTr("Motion")
                    model: [
                        { value: "system", label: qsTr("System") },
                        { value: "reduced", label: qsTr("Reduced") },
                        { value: "full", label: qsTr("Full") },
                    ]
                    currentValue: root.motionChoice
                    onSelected: (value) => root.motionChoice = value
                }
                PrefsNote {
                    text: qsTr("Reduced draws the waiting mark as three still squares instead of a turning spinner, and holds the Guided wizard's movement preview still. System follows the desktop's own setting for animation.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsLabel { text: qsTr("Palette") }
                ComboBox {
                    objectName: "prefsPalette"
                    Accessible.name: qsTr("Palette")
                    Layout.fillWidth: true
                    model: [
                        { value: "signal", label: qsTr("Signal — the design system's red") },
                        { value: "ink", label: qsTr("Ink — a cooler blue") },
                        { value: "console", label: qsTr("Console — studio amber") },
                        { value: "system", label: qsTr("System — the desktop's accent colour") },
                    ]
                    textRole: "label"
                    valueRole: "value"
                    currentIndex: {
                        const values = ["signal", "ink", "console", "system"];
                        return Math.max(0, values.indexOf(root.paletteChoice));
                    }
                    onActivated: root.paletteChoice = currentValue
                }
                PrefsNote {
                    text: qsTr("System follows the accent colour of the desktop. Windows, macOS "
                               + "and KDE have one. On other desktops, it uses the highlight "
                               + "colour. If you change it in the OS Settings, it changes here "
                               + "immediately.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsLabel {
                    text: qsTr("Language")
                    Accessible.ignored: true
                }
                PlainComboBox {
                    id: langCombo
                    objectName: "prefsLanguage"
                    Layout.fillWidth: true
                    // Takes effect immediately (not staged behind Save, and
                    // not part of `settings` below) - languageManager
                    // persists and applies it itself, the same immediate,
                    // cancel-has-nothing-to-cancel shape CountdownSolver's
                    // own SettingsPage.qml uses for the identical control.
                    // Guarded against a null languageManager - see this
                    // dialog's own onAboutToShow/Save split for why a
                    // context property can momentarily be unset in a QML
                    // test harness that doesn't install one.
                    model: languageManager ? languageManager.availableLanguages() : []
                    textRole: "name"
                    valueRole: "code"
                    onActivated: {
                        if (languageManager) languageManager.setLanguage(currentValue);
                    }
                    Component.onCompleted: {
                        currentIndex = languageManager
                            ? indexOfValue(languageManager.currentLanguage) : -1;
                    }
                    Connections {
                        target: languageManager
                        function onCurrentLanguageChanged() {
                            if (languageManager) {
                                langCombo.currentIndex =
                                    langCombo.indexOfValue(languageManager.currentLanguage);
                            }
                        }
                    }
                    Accessible.name: qsTr("Language")
                    Accessible.description: qsTr("Switches the app's own text; Arabic, Hebrew and Yiddish also mirror the whole window right-to-left.")
                }
                PrefsNote {
                    // Both halves of what this used to say were made false on
                    // 2026-09-06: the six catalogues were filled, so nothing
                    // falls back to English any more.
                    //
                    // Word for word what Crucible's language note says
                    // (apps/crucible/ui/assets/qml/SettingsPage.qml), on purpose: the
                    // two windows sit under the same picker, offer the same
                    // six languages from the same pipeline, and carry the same
                    // caveat. One sentence between them means one rendering
                    // per language to keep right, and a reader who uses both
                    // is told the same thing twice rather than two things.
                    text: qsTr("System follows the language the desktop is set to. The "
                               + "translations are machine-made, and no speaker checked them.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsLabel { text: qsTr("Meters — show") }
                SegmentedControl {
                    accessibleName: qsTr("Meters — show")
                    model: [
                        { value: "coded", label: qsTr("Every coded channel") },
                        { value: "rendered", label: qsTr("Only speakers a receiver drives") },
                    ]
                    currentValue: root.meterChoice
                    onSelected: (value) => root.meterChoice = value
                }
                PrefsNote {
                    text: qsTr("A stream can carry channels no speaker plays — silent beds under objects, or positions a dependent substream replaces. Showing every coded channel tells you what is in the file; showing rendered speakers tells you what a listener hears.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsKicker { text: qsTr("EXPLANATIONS") }
                CheckBox {
                    text: qsTr("Show the plain-language notes beside controls")
                    checked: root.explanationsChoice
                    onToggled: root.explanationsChoice = checked
                    font.pixelSize: Theme.fontSmall
                }
                CheckBox {
                    text: qsTr("Warn before a choice changes the codec")
                    checked: root.warnCodecChoice
                    onToggled: root.warnCodecChoice = checked
                    font.pixelSize: Theme.fontSmall
                }
                PrefsNote {
                    text: qsTr("The codec always follows the channels either way — the warning only makes the moment it changes a deliberate one.")
                }
            }

            // ---- When Forge opens / files and runs ----------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                spacing: Theme.space3

                PrefsKicker { text: qsTr("WHEN FORGE OPENS") }

                PrefsLabel { text: qsTr("Controls") }
                ComboBox {
                    Accessible.name: qsTr("Controls")
                    Layout.fillWidth: true
                    model: [
                        { value: "guided", label: qsTr("Guided — one step at a time") },
                        { value: "advanced", label: qsTr("Advanced — all the format controls") },
                        { value: "expert", label: qsTr("Expert — coding tools and broadcast metadata") },
                        { value: "last", label: qsTr("Whatever I used last") },
                    ]
                    textRole: "label"
                    valueRole: "value"
                    currentIndex: {
                        const values = ["guided", "advanced", "expert", "last"];
                        return Math.max(0, values.indexOf(root.controlsChoice));
                    }
                    onActivated: root.controlsChoice = currentValue
                }
                PrefsNote {
                    text: qsTr("Guided asks a question per step and applies the constraints for you. Advanced shows the format, channels and objects at once. Expert adds the Annex E tools and the metadata panel.")
                }

                CheckBox {
                    text: qsTr("Reopen the last session's sources and assignments")
                    checked: root.restoreSessionChoice
                    onToggled: root.restoreSessionChoice = checked
                    font.pixelSize: Theme.fontSmall
                }
                CheckBox {
                    text: qsTr("Start on the last screen I was on")
                    checked: root.restoreScreenChoice
                    onToggled: root.restoreScreenChoice = checked
                    font.pixelSize: Theme.fontSmall
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsKicker { text: qsTr("FILES AND RUNS") }

                PrefsLabel { text: qsTr("Output folder") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2

                    PlainText {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: root.outputFolderChoice.length > 0
                              ? root.outputFolderChoice.replace("file:///", "")
                              : qsTr("Beside the first source")
                        elide: Text.ElideMiddle
                        font.pixelSize: Theme.fontSmall
                        font.family: Theme.monoFamily
                        color: Theme.text
                    }
                    Button {
                        text: qsTr("Choose…")
                        onClicked: outputFolderDialog.open()
                    }
                    Button {
                        visible: root.outputFolderChoice.length > 0
                        text: qsTr("Reset")
                        flat: true
                        onClicked: root.outputFolderChoice = ""
                    }
                }

                PrefsLabel { text: qsTr("Decryption keys") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2

                    PlainText {
                        objectName: "prefsDecryptionKeyFile"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: !decryptionKeySetting ? ""
                              : decryptionKeySetting.file.length > 0 ? decryptionKeySetting.file
                              : decryptionKeySetting.active ? qsTr("From the environment")
                              : qsTr("None")
                        elide: Text.ElideMiddle
                        font.pixelSize: Theme.fontSmall
                        font.family: Theme.monoFamily
                        color: Theme.text
                    }
                    Button {
                        text: qsTr("Choose…")
                        Accessible.name: qsTr("Choose the file of decryption keys")
                        onClicked: decryptionKeyDialog.open()
                    }
                    Button {
                        objectName: "prefsDecryptionKeyReset"
                        visible: decryptionKeySetting !== null && decryptionKeySetting.file.length > 0
                        text: qsTr("Reset")
                        Accessible.name: qsTr("Use no file of decryption keys")
                        flat: true
                        onClicked: decryptionKeySetting.clear()
                    }
                }
                PrefsNote {
                    objectName: "prefsDecryptionKeyError"
                    visible: text.length > 0
                    text: decryptionKeySetting ? decryptionKeySetting.error : ""
                    color: Theme.accentInk
                }
                PrefsNote {
                    text: qsTr("A text file with the keys for encrypted MP4, WebM and transport streams, which you must already have. It applies at once, to files that you open after this. Forge keeps the path, and not the keys.")
                }

                PrefsLabel { text: qsTr("Name new files") }
                TextField {
                    objectName: "prefsNamePattern"
                    Accessible.name: qsTr("Name new files")
                    Layout.fillWidth: true
                    text: root.namePatternChoice
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.fontSmall
                    onTextEdited: root.namePatternChoice = text
                }
                PrefsNote {
                    text: qsTr("{source} is the first source's own name, {ext} the suffix the plan derives — a pattern with neither would name every encode identically.")
                }

                CheckBox {
                    text: qsTr("Keep partial output when a run fails")
                    checked: root.keepPartialChoice
                    onToggled: root.keepPartialChoice = checked
                    font.pixelSize: Theme.fontSmall
                }
                PrefsNote {
                    text: qsTr("A failed or cancelled run's frames are kept beside the intended output as <name>.partial.<ext> — named, never silently discarded.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                // At once, not with the dialog's OK: it is not a saved preference.
                PrefsKicker { text: qsTr("PROFILING") }
                CheckBox {
                    objectName: "prefsProfiling"
                    text: qsTr("Let a Tracy profiler connect")
                    enabled: profilingSetting ? profilingSetting.available : false
                    checked: profilingSetting ? profilingSetting.on : false
                    onToggled: profilingSetting.on = checked
                    font.pixelSize: Theme.fontSmall
                }
                PrefsNote {
                    text: qsTr("To look into a performance problem. While it is on, other programs on this computer can read this program's timings and memory. It goes off when this program closes.")
                }
                PrefsNote {
                    objectName: "prefsProfilingStatus"
                    visible: text.length > 0
                    text: profilingSetting ? profilingSetting.statusText : ""
                }
            }

            // ---- Defaults / capture / command line -------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                spacing: Theme.space3

                PrefsKicker { text: qsTr("DEFAULTS FOR A NEW ENCODE") }

                PrefsLabel { text: qsTr("Container") }
                PlainComboBox {
                    Accessible.name: qsTr("Container")
                    Layout.fillWidth: true
                    model: EncoderController.containerNames
                    currentIndex: root.containerChoice
                    onActivated: root.containerChoice = currentIndex
                }

                PrefsLabel { text: qsTr("Rate mode") }
                SegmentedControl {
                    accessibleName: qsTr("Rate mode")
                    model: [
                        { value: "cbr", label: qsTr("Constant") },
                        { value: "vbr", label: qsTr("Variable") },
                    ]
                    currentValue: root.vbrDefault ? "vbr" : "cbr"
                    onSelected: (value) => root.vbrDefault = value === "vbr"
                }

                PrefsLabel { text: qsTr("Bit rate") }
                ComboBox {
                    id: prefsBitrateBox
                    Accessible.name: qsTr("Bit rate")
                    Layout.fillWidth: true
                    model: EncoderController.bitrates
                    displayText: qsTr("%1 kbps").arg(root.bitrateChoice)
                    delegate: ItemDelegate {
                        required property var modelData
                        width: prefsBitrateBox.width
                        text: qsTr("%1 kbps").arg(Theme.plain(modelData))
                        onClicked: {
                            root.bitrateChoice = modelData;
                            prefsBitrateBox.popup.close();
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    PrefsLabel { text: qsTr("VBR quality") }
                    Item { Layout.fillWidth: true }
                    PlainText {
                        text: root.vbrQualityChoice
                        font.pixelSize: Theme.fontSmall
                        font.family: Theme.monoFamily
                        color: Theme.text
                    }
                }
                Slider {
                    objectName: "prefsVbrQuality"
                    Accessible.name: qsTr("VBR quality")
                    Accessible.description: String(root.vbrQualityChoice)
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    stepSize: 1
                    value: root.vbrQualityChoice
                    onMoved: root.vbrQualityChoice = Math.round(value)
                }

                PrefsLabel { text: qsTr("DRC profile") }
                PlainComboBox {
                    Accessible.name: qsTr("DRC profile")
                    Layout.fillWidth: true
                    model: EncoderController.drcNames
                    currentIndex: root.drcChoice
                    onActivated: root.drcChoice = currentIndex
                }

                CheckBox {
                    text: qsTr("Measure loudness and set dialnorm from it")
                    checked: root.measureChoice
                    onToggled: root.measureChoice = checked
                    font.pixelSize: Theme.fontSmall
                }
                PrefsNote {
                    text: qsTr("The codec is not a default — it follows the channels you pick, and there is no default channel layout for the same reason. Variable rate applies to Dolby Digital Plus files only.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsKicker { text: qsTr("CAPTURE") }
                CheckBox {
                    text: qsTr("Start monitoring as soon as a device is chosen")
                    checked: root.autoMonitorChoice
                    onToggled: root.autoMonitorChoice = checked
                    font.pixelSize: Theme.fontSmall
                }
                CheckBox {
                    text: qsTr("Ask for a filename before recording")
                    checked: root.askRecordNameChoice
                    onToggled: root.askRecordNameChoice = checked
                    font.pixelSize: Theme.fontSmall
                }
                PrefsNote {
                    text: qsTr("Left unticked, Record writes straight to the output folder under a timestamped take name — the run strip and status line always say where.")
                }

                Item { Layout.preferredHeight: Theme.space2 }

                PrefsKicker { text: qsTr("COMMAND LINE") }
                CheckBox {
                    text: qsTr("Keep the forge line visible")
                    checked: root.cliVisible
                    onToggled: root.cliVisible = checked
                    font.pixelSize: Theme.fontSmall
                }

                Item { Layout.preferredHeight: Theme.space2 }

                // An act, not a setting, so it runs on the press rather than
                // waiting behind Save - the same immediate shape the Language
                // combo above already has, and Cancel has nothing to cancel.
                PrefsKicker { text: qsTr("DIAGNOSTICS") }
                PrefsNote {
                    text: qsTr("A plain-text file for a bug report. It has the versions, the "
                               + "platform, the loaded files, the settings and the last messages "
                               + "of the window. It has no audio, no part of your files, no "
                               + "signing key and no value of an environment variable. It only "
                               + "says if the two signing variables have a value.")
                }
                Button {
                    objectName: "prefsDiagnosticsButton"
                    text: qsTr("Save diagnostics…")
                    Accessible.description: qsTr("Writes a plain-text support file where you choose. Nothing is sent anywhere.")
                    onClicked: {
                        diagnosticsDialog.selectedFile = EncoderController.suggestedDiagnosticsFile();
                        diagnosticsDialog.open();
                    }
                }
                PrefsNote {
                    objectName: "prefsDiagnosticsMessage"
                    visible: EncoderController.diagnosticsMessage.length > 0
                    text: EncoderController.diagnosticsMessage
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 2; color: Theme.divider }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3

            Button {
                objectName: "prefsAboutButton"
                text: qsTr("About Forge…")
                onClicked: root.showAbout()
            }

            Item { Layout.fillWidth: true }

            Button {
                objectName: "prefsCancelButton"
                text: qsTr("Cancel")
                onClicked: root.reject()
            }
            Button {
                objectName: "prefsSaveButton"
                text: qsTr("Save")
                highlighted: true
                onClicked: {
                    settings.theme = root.themeChoice;
                    settings.textScale = root.textScaleChoice;
                    settings.motion = root.motionChoice;
                    settings.palette = root.paletteChoice;
                    settings.controlsOnOpen = root.controlsChoice;
                    settings.meterMode = root.meterChoice;
                    settings.showExplanations = root.explanationsChoice;
                    settings.warnCodecChange = root.warnCodecChoice;
                    settings.restoreSession = root.restoreSessionChoice;
                    settings.restoreScreen = root.restoreScreenChoice;
                    settings.outputFolder = root.outputFolderChoice;
                    settings.namePattern = root.namePatternChoice.length > 0
                                           ? root.namePatternChoice : "{source}.{ext}";
                    settings.keepPartial = root.keepPartialChoice;
                    settings.showCli = root.cliVisible;
                    settings.defaultContainerIndex = root.containerChoice;
                    settings.defaultVbr = root.vbrDefault;
                    settings.defaultBitrateKbps = root.bitrateChoice;
                    settings.defaultVbrQuality = root.vbrQualityChoice;
                    settings.defaultDrcIndex = root.drcChoice;
                    settings.defaultMeasureDialnorm = root.measureChoice;
                    settings.autoMonitor = root.autoMonitorChoice;
                    settings.askRecordName = root.askRecordNameChoice;
                    root.applied();
                    root.accept();
                }
            }
        }
    }
}
