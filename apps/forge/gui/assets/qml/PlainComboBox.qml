import QtQuick
import QtQuick.Controls

import ForgeGui

// A ComboBox whose list shows each row as it is. The rows can be names from a stream, an audio device
// or a file, and the stock delegate reads one with a tag in it as HTML (PlainText.qml). The delegate
// is the Fusion style's own, except for Theme.plain().
ComboBox {
    id: control

    delegate: MenuItem {
        required property var model
        required property int index

        width: ListView.view.width
        text: Theme.plain(model[control.textRole])
        font.weight: control.currentIndex === index ? Font.DemiBold : Font.Normal
        highlighted: control.highlightedIndex === index
        hoverEnabled: control.hoverEnabled
    }
}
