import QtQuick

// A Text that shows its string as it is. Text on its own reads a string with a tag in it as HTML and
// gets the images that the HTML names, so all text that a QML file does not itself hold uses this
// type (tools/checks/check_qml_plain_text.py).
Text {
    textFormat: Text.PlainText
}
