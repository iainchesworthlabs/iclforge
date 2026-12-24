import QtQuick
import QtQuick.Layouts

import Hearth

// The selected sink's name, for the person to change where the sink lets this
// computer do so (NetworkController.selectedSink.canRename). The sink keeps
// the name, so every server shows it. An empty field puts the name back.
RowLayout {
    id: root
    spacing: Theme.gap
    visible: root.sink.canRename ?? false

    readonly property var sink: NetworkController.selectedSink
    readonly property string sinkName: root.sink.name ?? ""

    // Not a binding: what the person types ends one.
    onSinkNameChanged: if (!nameField.activeFocus) { nameField.text = root.sinkName; }
    Component.onCompleted: nameField.text = root.sinkName

    Text {
        text: qsTr("Name")
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall
    }
    AppTextField {
        id: nameField
        objectName: "networkSinkName"
        Layout.fillWidth: true
        // The most a Sendspin name holds, in bytes; the engine cuts a longer one.
        maximumLength: 64
        onEditingFinished: {
            const typed = text.trim();
            if (typed.length === 0) {
                text = root.sinkName;
            } else if (typed !== root.sinkName) {
                NetworkController.renameSink(root.sink.id, typed);
            }
        }
    }
}
