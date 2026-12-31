import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import ForgeGui

// The AC-4 tab: the options of `forge ac4-encode` the page can express, each
// read from and written to EncoderController's AC-4 block. What it leaves to
// the command line (dialogue stems, a DRC profile per mode and the rest)
// is named at the foot of the tab and in ac4_encode_settings.hpp.
//
// In object mode (EncoderController.ac4Objects) the tab is `forge atmos-encode
// ... codec=ac4`'s instead: the coding of the objects, a dialnorm in whole dB
// and a raw stream's CRC. The frame rate is fixed at the native one, the rate is
// constant, and the loudness values, DRC, downmix and dialogue enhancement
// describe channels, so those controls are off (and the two cards that hold
// nothing else are hidden) rather than left to fail after Encode.
ColumnLayout {
    id: panel
    Layout.fillWidth: true
    spacing: Theme.gap

    readonly property bool idle: !EncoderController.busy
    readonly property bool objects: EncoderController.ac4Objects
    // The sources as substreams; the rows are the sources', so this follows them too.
    readonly property var substreams: {
        void EncoderController.sourceModel;
        return EncoderController.ac4Substreams;
    }

    // A text field under its label. `take` answers whether the text was taken; if not, the field
    // goes back to what is held.
    component LabelledField: ColumnLayout {
        id: labelled
        property string fieldName
        property string label
        property string description
        property string held
        property var take
        Layout.fillWidth: true
        spacing: 2

        PlainText {
            text: labelled.label
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
        }
        TextField {
            objectName: labelled.fieldName
            Accessible.name: labelled.description
            Layout.fillWidth: true
            enabled: panel.idle
            text: labelled.held
            onEditingFinished: {
                if (!labelled.take(text)) {
                    text = labelled.held;
                }
            }
        }
    }

    FileDialog {
        id: dialogueStemDialog
        objectName: "ac4DialogueStemDialog"
        title: qsTr("Choose the dialogue stem")
        nameFilters: [qsTr("WAV audio (*.wav)"), qsTr("All files (*)")]
        onAccepted: EncoderController.setAc4DialogueStem(selectedFile)
    }

    // The key and its certificates are read for each encode and kept nowhere: neither a
    // project nor the settings holds their paths.
    FileDialog {
        id: signKeyDialog
        objectName: "ac4SignKeyDialog"
        title: qsTr("Choose your private key")
        nameFilters: [qsTr("Keys (*.pem *.key *.der)"), qsTr("All files (*)")]
        onAccepted: EncoderController.setAc4SignKey(selectedFile)
    }
    FileDialog {
        id: signChainDialog
        objectName: "ac4SignChainDialog"
        title: qsTr("Choose the certificates for your key")
        nameFilters: [qsTr("Certificates (*.pem *.crt *.cer *.der)"), qsTr("All files (*)")]
        onAccepted: EncoderController.setAc4SignChain(selectedFile)
    }

    Text {
        Layout.fillWidth: true
        Layout.leftMargin: 24
        Layout.rightMargin: 24
        Layout.topMargin: Theme.space4
        text: panel.objects
              ? qsTr("AC-4 objects take the coding, the dialnorm in whole dB and a raw stream's CRC, as “forge atmos-encode … codec=ac4” does. They are written at the native frame rate, 2 048 samples, at a constant rate.")
              : qsTr("AC-4 encodes each source in its own layout to a raw stream or an MP4 file, as “forge ac4-encode” does. With more than one source, each is a substream, and the presentations say which of them play together.")
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }

    // What an object encode cannot do now, in the words Encode would refuse with.
    PlainText {
        objectName: "ac4TabRefusal"
        Layout.fillWidth: true
        Layout.leftMargin: 24
        Layout.rightMargin: 24
        text: {
            void EncoderController.sourceModel;
            return EncoderController.ac4ObjectsRefusal;
        }
        visible: panel.objects && text.length > 0
        color: Theme.accent700
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        Layout.leftMargin: 24
        Layout.rightMargin: 24
        spacing: 40

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: Theme.gap

            Card {
                title: qsTr("Frames and rate")

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: Theme.gap
                    rowSpacing: Theme.gap

                    Text {
                        id: frameRateLabel
                        text: qsTr("Frame rate")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4FrameRate"
                        Accessible.name: frameRateLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle && !panel.objects
                        model: EncoderController.ac4FrameRateNames
                        // Objects are written at index 13, whatever the channels' setting is.
                        currentIndex: panel.objects ? EncoderController.ac4FrameRateNames.length - 1
                                                    : EncoderController.ac4FrameRateIndex
                        onActivated: EncoderController.ac4FrameRateIndex = currentIndex
                    }

                    Text {
                        id: rateModeLabel
                        text: qsTr("Rate mode")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4RateMode"
                        Accessible.name: rateModeLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle && !panel.objects
                        model: EncoderController.ac4RateModeNames
                        currentIndex: EncoderController.ac4RateModeIndex
                        onActivated: EncoderController.ac4RateModeIndex = currentIndex
                    }

                    Text {
                        id: codecModeLabel
                        text: qsTr("Codec mode")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4CodecMode"
                        Accessible.name: codecModeLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle && !panel.objects
                        model: EncoderController.ac4CodecModeNames
                        currentIndex: EncoderController.ac4CodecModeIndex
                        onActivated: EncoderController.ac4CodecModeIndex = currentIndex
                    }

                    Text {
                        id: iframeLabel
                        text: qsTr("I-frame interval")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    SpinBox {
                        objectName: "ac4IframeInterval"
                        Accessible.name: iframeLabel.text
                        from: 1
                        to: 1000
                        editable: true
                        enabled: panel.idle && !panel.objects
                        value: EncoderController.ac4IframeInterval
                        onValueModified: EncoderController.ac4IframeInterval = value
                    }

                    CheckBox {
                        objectName: "ac4Crc"
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        text: qsTr("CRC on each raw sync frame")
                        // An MP4 sample is the frame alone, with no sync word
                        // and no CRC (TS 103 190-2 Annex E).
                        enabled: panel.idle && EncoderController.containerIndex !== 3
                        checked: EncoderController.ac4Crc
                        onToggled: EncoderController.ac4Crc = checked
                    }
                }
            }

            Card {
                title: qsTr("Loudness and DRC")

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: Theme.gap
                    rowSpacing: Theme.gap

                    Text {
                        id: dialnormLabel
                        text: qsTr("dialnorm (dB below full scale)")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    // Quarter-dB steps, 0 to 31.75 (TS 103 190-1 4.3.12.2.1):
                    // the SpinBox counts quarters and shows decibels. An object
                    // stream takes whole dB from 1 to 31, as atmos-encode's dialnorm=
                    // reads it, so there it counts whole decibels.
                    SpinBox {
                        objectName: "ac4Dialnorm"
                        Accessible.name: dialnormLabel.text
                        from: panel.objects ? 1 : 0
                        to: panel.objects ? 31 : 127
                        editable: true
                        enabled: panel.idle && !EncoderController.ac4MeasureDialnorm
                        value: panel.objects ? Math.round(EncoderController.ac4Dialnorm)
                                             : Math.round(EncoderController.ac4Dialnorm * 4)
                        textFromValue: function(value) {
                            return String(panel.objects ? value : value / 4);
                        }
                        valueFromText: function(text) {
                            return Math.round(Number(text) * (panel.objects ? 1 : 4));
                        }
                        onValueModified: EncoderController.ac4Dialnorm = panel.objects ? value : value / 4
                    }

                    CheckBox {
                        objectName: "ac4MeasureDialnorm"
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        text: qsTr("Measure dialnorm from the programme")
                        enabled: panel.idle
                        checked: EncoderController.ac4MeasureDialnorm
                        onToggled: EncoderController.ac4MeasureDialnorm = checked
                    }

                    Text {
                        id: loudnessLabel
                        text: qsTr("Loudness values")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4Loudness"
                        Accessible.name: loudnessLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle && !panel.objects
                        model: EncoderController.ac4LoudnessNames
                        currentIndex: EncoderController.ac4LoudnessIndex
                        onActivated: EncoderController.ac4LoudnessIndex = currentIndex
                    }

                    Text {
                        id: drcLabel
                        text: qsTr("DRC profile")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4Drc"
                        Accessible.name: drcLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle && !panel.objects
                        model: EncoderController.ac4DrcNames
                        currentIndex: EncoderController.ac4DrcIndex
                        onActivated: EncoderController.ac4DrcIndex = currentIndex
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: Theme.gap

            Card {
                title: qsTr("Objects")
                visible: panel.objects

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: Theme.gap
                    rowSpacing: Theme.gap

                    Text {
                        id: objectCodingLabel
                        text: qsTr("Coding")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4ObjectCoding"
                        Accessible.name: objectCodingLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle
                        model: EncoderController.ac4ObjectCodingNames
                        currentIndex: EncoderController.ac4ObjectCodingIndex
                        onActivated: EncoderController.ac4ObjectCodingIndex = currentIndex
                    }
                }
            }

            Card {
                title: qsTr("Layouts")
                visible: !panel.objects

                CheckBox {
                    objectName: "ac4ExperimentalLayouts"
                    Layout.fillWidth: true
                    text: qsTr("Use experimental layouts")
                    enabled: panel.idle
                    checked: EncoderController.ac4ExperimentalLayouts
                    onToggled: EncoderController.ac4ExperimentalLayouts = checked
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Mono, stereo, 5.0, 5.1, 5.0.4 and 5.1.4 do not need this. 3.0, "
                               + "7.0, 7.1, 7.0.4, 7.1.4, 9.0.4, 9.1.4 and 22.2 need it, because "
                               + "no other decoder checked those streams.")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WordWrap
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    visible: EncoderController.ac4SevenXAvailable

                    Text {
                        id: sevenXLabel
                        text: qsTr("Channels 7 and 8 are")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4SevenX"
                        Accessible.name: sevenXLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle && EncoderController.ac4ExperimentalLayouts
                        model: EncoderController.ac4SevenXNames
                        currentIndex: EncoderController.ac4SevenXIndex
                        onActivated: EncoderController.ac4SevenXIndex = currentIndex
                    }
                }
            }

            Card {
                title: qsTr("Stereo downmix")
                visible: !panel.objects

                // A 5.0 or 5.1 source alone has a stereo downmix to describe.
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: Theme.gap
                    rowSpacing: Theme.gap
                    enabled: EncoderController.ac4DownmixAvailable

                    Text {
                        id: centreLabel
                        text: qsTr("Centre (Lo/Ro)")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4Centre"
                        Accessible.name: centreLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle
                        model: EncoderController.ac4CentreNames
                        currentIndex: EncoderController.ac4CentreIndex
                        onActivated: EncoderController.ac4CentreIndex = currentIndex
                    }

                    Text {
                        id: surroundLabel
                        text: qsTr("Surround (Lo/Ro)")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4Surround"
                        Accessible.name: surroundLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle
                        model: EncoderController.ac4SurroundNames
                        currentIndex: EncoderController.ac4SurroundIndex
                        onActivated: EncoderController.ac4SurroundIndex = currentIndex
                    }

                    Text {
                        id: preferredLabel
                        text: qsTr("Preferred downmix")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4PreferredDownmix"
                        Accessible.name: preferredLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle
                        model: EncoderController.ac4PreferredDownmixNames
                        currentIndex: EncoderController.ac4PreferredDownmixIndex
                        onActivated: EncoderController.ac4PreferredDownmixIndex = currentIndex
                    }

                    Text {
                        id: heightLabel
                        text: qsTr("Height downmix to")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4HeightDownmix"
                        Accessible.name: heightLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle && EncoderController.ac4HeightAvailable
                        model: EncoderController.ac4HeightDownmixNames
                        currentIndex: EncoderController.ac4HeightDownmixIndex
                        onActivated: EncoderController.ac4HeightDownmixIndex = currentIndex
                    }

                    Text {
                        id: heightGainLabel
                        text: qsTr("Height gain")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4HeightGain"
                        Accessible.name: heightGainLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle && EncoderController.ac4HeightAvailable
                        model: EncoderController.ac4HeightGainNames
                        currentIndex: EncoderController.ac4HeightGainIndex
                        onActivated: EncoderController.ac4HeightGainIndex = currentIndex
                    }
                }
            }

            Card {
                title: qsTr("Dialogue enhancement")
                visible: !panel.objects

                // The channels that carry dialogue alone, which a decoder may
                // then raise.
                RowLayout {
                    spacing: Theme.gap

                    CheckBox {
                        objectName: "ac4DialogueLeft"
                        text: qsTr("Dialogue in %1").arg("L")
                        enabled: panel.idle
                        checked: EncoderController.ac4DialogueLeft
                        onToggled: EncoderController.ac4DialogueLeft = checked
                    }
                    CheckBox {
                        objectName: "ac4DialogueRight"
                        text: qsTr("Dialogue in %1").arg("R")
                        enabled: panel.idle
                        checked: EncoderController.ac4DialogueRight
                        onToggled: EncoderController.ac4DialogueRight = checked
                    }
                    CheckBox {
                        objectName: "ac4DialogueCentre"
                        text: qsTr("Dialogue in %1").arg("C")
                        enabled: panel.idle
                        checked: EncoderController.ac4DialogueCentre
                        onToggled: EncoderController.ac4DialogueCentre = checked
                    }
                }

                // Or the dialogue by itself in a file, where no channel carries it alone.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap

                    Button {
                        objectName: "ac4ChooseDialogueStem"
                        text: qsTr("Dialogue stem…")
                        enabled: panel.idle
                        onClicked: dialogueStemDialog.open()
                    }
                    PlainText {
                        objectName: "ac4DialogueStemName"
                        Layout.fillWidth: true
                        text: EncoderController.ac4DialogueStemName.length > 0
                              ? EncoderController.ac4DialogueStemName : qsTr("No stem chosen")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideMiddle
                    }
                    Button {
                        objectName: "ac4ClearDialogueStem"
                        text: qsTr("Remove")
                        Accessible.name: qsTr("Remove the dialogue stem")
                        visible: EncoderController.ac4DialogueStemName.length > 0
                        enabled: panel.idle
                        onClicked: EncoderController.setAc4DialogueStem("")
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: Theme.gap

                    Text {
                        id: dialogueMethodLabel
                        text: qsTr("What a decoder raises")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4DialogueMethod"
                        Accessible.name: dialogueMethodLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle
                        model: EncoderController.ac4DialogueMethodNames
                        currentIndex: EncoderController.ac4DialogueMethodIndex
                        onActivated: EncoderController.ac4DialogueMethodIndex = currentIndex
                    }

                    Text {
                        id: maxGainLabel
                        text: qsTr("Largest dialogue boost")
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4DialogueMaxGain"
                        Accessible.name: maxGainLabel.text
                        Layout.fillWidth: true
                        enabled: panel.idle
                        model: EncoderController.ac4DialogueMaxGainNames
                        currentIndex: EncoderController.ac4DialogueMaxGainIndex
                        onActivated: EncoderController.ac4DialogueMaxGainIndex = currentIndex
                    }
                }
            }
        }
    }

    Card {
        title: qsTr("Substreams")
        visible: !panel.objects && panel.substreams.length > 0
        Layout.fillWidth: true
        Layout.leftMargin: 24
        Layout.rightMargin: 24

        Repeater {
            model: panel.substreams
            delegate: RowLayout {
                id: substreamRow
                required property int index
                required property var modelData
                Layout.fillWidth: true
                spacing: Theme.gap

                PlainText {
                    Layout.preferredWidth: 220
                    text: qsTr("%1. %2 (%3)").arg(substreamRow.modelData.number)
                              .arg(substreamRow.modelData.name).arg(substreamRow.modelData.layout)
                    color: Theme.text
                    font.pixelSize: Theme.fontNormal
                    elide: Text.ElideMiddle
                }
                PlainComboBox {
                    objectName: "ac4SubstreamContent-" + substreamRow.modelData.number
                    Accessible.name: qsTr("Content of substream %1").arg(substreamRow.modelData.number)
                    Layout.fillWidth: true
                    enabled: panel.idle
                    model: EncoderController.ac4ContentNames
                    currentIndex: substreamRow.modelData.contentIndex
                    onActivated: EncoderController.setAc4SubstreamContent(substreamRow.index, currentIndex)
                }
                TextField {
                    objectName: "ac4SubstreamLanguage-" + substreamRow.modelData.number
                    Accessible.name: qsTr("Language of substream %1").arg(substreamRow.modelData.number)
                    Layout.preferredWidth: 110
                    enabled: panel.idle
                    placeholderText: qsTr("Language")
                    text: substreamRow.modelData.language
                    onEditingFinished: {
                        if (!EncoderController.setAc4SubstreamLanguage(substreamRow.index, text)) {
                            text = substreamRow.modelData.language;
                        }
                    }
                }
                SpinBox {
                    objectName: "ac4SubstreamBitrate-" + substreamRow.modelData.number
                    Accessible.name: qsTr("Rate of substream %1 in kbps").arg(substreamRow.modelData.number)
                    from: 0
                    to: 3000
                    stepSize: 8
                    editable: true
                    enabled: panel.idle
                    value: substreamRow.modelData.bitrateKbps
                    textFromValue: function(value) {
                        return value === 0 ? qsTr("Shared") : String(value);
                    }
                    valueFromText: function(text) {
                        const kbps = Number(text);
                        return isNaN(kbps) ? 0 : kbps;
                    }
                    onValueModified: EncoderController.setAc4SubstreamBitrate(substreamRow.index, value)
                }
                TextField {
                    objectName: "ac4SubstreamEmdf-" + substreamRow.modelData.number
                    Accessible.name: qsTr("EMDF payloads of substream %1").arg(substreamRow.modelData.number)
                    Layout.preferredWidth: 170
                    enabled: panel.idle
                    placeholderText: qsTr("EMDF, as 1:0a0b 2:ff")
                    text: substreamRow.modelData.emdf
                    onEditingFinished: {
                        if (!EncoderController.setAc4SubstreamEmdf(substreamRow.index, text)) {
                            text = substreamRow.modelData.emdf;
                        }
                    }
                }
            }
        }
    }

    Card {
        title: qsTr("Presentations")
        visible: !panel.objects && panel.substreams.length > 0
        Layout.fillWidth: true
        Layout.leftMargin: 24
        Layout.rightMargin: 24

        Text {
            Layout.fillWidth: true
            text: EncoderController.ac4Presentations.length > 0
                  ? qsTr("The substreams are numbers from the list above, in the order the kind names them. A gain is in dB, 0 or below, or off. A payload is its id and its bytes, as 1:0a0b.")
                  : qsTr("One source plays by itself. Several sources need a presentation.")
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: EncoderController.ac4Presentations
            delegate: ColumnLayout {
                id: presentationRow
                required property int index
                required property var modelData
                Layout.fillWidth: true
                spacing: Theme.gap / 2

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap

                    PlainText {
                        text: String(presentationRow.modelData.number)
                        color: Theme.text
                        font.pixelSize: Theme.fontNormal
                    }
                    PlainComboBox {
                        objectName: "ac4PresentationConfig-" + presentationRow.modelData.number
                        Accessible.name: qsTr("Kind of presentation %1").arg(presentationRow.modelData.number)
                        Layout.fillWidth: true
                        enabled: panel.idle
                        model: EncoderController.ac4PresentationConfigNames
                        currentIndex: presentationRow.modelData.configIndex
                        onActivated: EncoderController.setAc4PresentationConfig(presentationRow.index, currentIndex)
                    }
                    TextField {
                        objectName: "ac4PresentationSubstreams-" + presentationRow.modelData.number
                        Accessible.name: qsTr("Substreams of presentation %1").arg(presentationRow.modelData.number)
                        Layout.preferredWidth: 90
                        enabled: panel.idle
                        text: presentationRow.modelData.substreams
                        onEditingFinished: {
                            if (!EncoderController.setAc4PresentationSubstreams(presentationRow.index, text)) {
                                text = presentationRow.modelData.substreams;
                            }
                        }
                    }
                    TextField {
                        objectName: "ac4PresentationName-" + presentationRow.modelData.number
                        Accessible.name: qsTr("Name of presentation %1").arg(presentationRow.modelData.number)
                        Layout.preferredWidth: 160
                        enabled: panel.idle
                        placeholderText: qsTr("Name (optional)")
                        text: presentationRow.modelData.name
                        onEditingFinished: EncoderController.setAc4PresentationName(presentationRow.index, text)
                    }
                    Button {
                        objectName: "ac4RemovePresentation-" + presentationRow.modelData.number
                        text: qsTr("Remove")
                        Accessible.name: qsTr("Remove presentation %1").arg(presentationRow.modelData.number)
                        enabled: panel.idle
                        onClicked: EncoderController.removeAc4Presentation(presentationRow.index)
                    }
                }
                // Gains in dB, 0 or below, or "off".
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap

                    LabelledField {
                        fieldName: "ac4PresentationGains-" + presentationRow.modelData.number
                        label: qsTr("Substream gains")
                        description: qsTr("Gain of each substream of presentation %1").arg(presentationRow.modelData.number)
                        held: presentationRow.modelData.gains
                        take: (text) => EncoderController.setAc4PresentationGains(presentationRow.index, text)
                    }
                    LabelledField {
                        fieldName: "ac4PresentationMainGain-" + presentationRow.modelData.number
                        label: qsTr("Main gain")
                        description: qsTr("Gain of the main audio beside the associated audio of presentation %1").arg(presentationRow.modelData.number)
                        held: presentationRow.modelData.mainGain
                        take: (text) => EncoderController.setAc4PresentationMainGain(presentationRow.index, text)
                    }
                    LabelledField {
                        fieldName: "ac4PresentationMainCentreGain-" + presentationRow.modelData.number
                        label: qsTr("Main C gain")
                        description: qsTr("Gain of the main C beside the associated audio of presentation %1").arg(presentationRow.modelData.number)
                        held: presentationRow.modelData.mainCentreGain
                        take: (text) => EncoderController.setAc4PresentationMainCentreGain(presentationRow.index, text)
                    }
                    LabelledField {
                        fieldName: "ac4PresentationMainFrontGain-" + presentationRow.modelData.number
                        label: qsTr("Main L and R gain")
                        description: qsTr("Gain of the main L and R beside the associated audio of presentation %1").arg(presentationRow.modelData.number)
                        held: presentationRow.modelData.mainFrontGain
                        take: (text) => EncoderController.setAc4PresentationMainFrontGain(presentationRow.index, text)
                    }
                    LabelledField {
                        fieldName: "ac4PresentationEmdf-" + presentationRow.modelData.number
                        label: qsTr("EMDF payloads")
                        description: qsTr("EMDF payloads of presentation %1").arg(presentationRow.modelData.number)
                        held: presentationRow.modelData.emdf
                        take: (text) => EncoderController.setAc4PresentationEmdf(presentationRow.index, text)
                    }
                }
            }
        }

        Button {
            objectName: "ac4AddPresentation"
            text: qsTr("Add a presentation")
            enabled: panel.idle
            onClicked: EncoderController.addAc4Presentation()
        }
    }

    Card {
        title: qsTr("Content signature")
        Layout.fillWidth: true
        Layout.leftMargin: 24
        Layout.rightMargin: 24

        CheckBox {
            objectName: "ac4Sign"
            Layout.fillWidth: true
            text: qsTr("Sign the stream with your own key")
            // An MP4 file has no place for the signature.
            enabled: panel.idle && (EncoderController.ac4Sign || EncoderController.containerIndex !== 3)
            checked: EncoderController.ac4Sign
            onToggled: EncoderController.ac4Sign = checked
        }
        GridLayout {
            Layout.fillWidth: true
            visible: EncoderController.ac4Sign
            columns: 2
            columnSpacing: Theme.gap
            rowSpacing: Theme.gap

            Button {
                objectName: "ac4ChooseSignKey"
                text: qsTr("Private key…")
                enabled: panel.idle
                onClicked: signKeyDialog.open()
            }
            PlainText {
                Layout.fillWidth: true
                text: EncoderController.ac4SignKeyName.length > 0
                      ? EncoderController.ac4SignKeyName : qsTr("No key chosen")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideMiddle
            }
            Button {
                objectName: "ac4ChooseSignChain"
                text: qsTr("Certificates…")
                enabled: panel.idle
                onClicked: signChainDialog.open()
            }
            PlainText {
                Layout.fillWidth: true
                text: EncoderController.ac4SignChainName.length > 0
                      ? EncoderController.ac4SignChainName : qsTr("No certificates chosen")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideMiddle
            }
            Text {
                id: publisherLabel
                text: qsTr("Publisher UUID")
                color: Theme.text
                font.pixelSize: Theme.fontNormal
            }
            TextField {
                objectName: "ac4SignPublisher"
                Accessible.name: publisherLabel.text
                Layout.fillWidth: true
                enabled: panel.idle
                placeholderText: qsTr("A strict check refuses a signature without one")
                text: EncoderController.ac4SignPublisher
                onEditingFinished: EncoderController.ac4SignPublisher = text
            }
        }
    }

    Text {
        Layout.fillWidth: true
        Layout.leftMargin: 24
        Layout.rightMargin: 24
        visible: !panel.objects
        text: qsTr("Left to “forge ac4-encode”: hybrid dialogue enhancement, how a dialogue substream is mixed, a presentation's identifiers, a DRC profile per decoder mode and the LFE mix.")
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }

    Item { Layout.fillHeight: true }
}
