import QtQuick
import QtQuick.Layouts

import ForgeGui

// A label, a rule filling the remaining width, and an optional right-aligned
// caption - Card's own title row (main-play.png's "02 NOW PLAYING ————"),
// factored out so a section that isn't inside a Card, like PlayPage.qml's
// Queue panel, can draw the identical header without duplicating it.
//
// The ordinal is its own run rather than part of the label: the design draws
// it in accent ink and a fixed-width face while the words beside it are
// full-strength text (sampled off main-play.png: "02" is #ae1800, which is
// accentInk in the signal light palette, and "NOW PLAYING" is #201e1d, which
// is text - not textMuted, which this header used to draw both in). Keeping
// it out of the label also keeps a bare number out of the translated string.
RowLayout {
    id: root

    property alias label: labelText.text
    property alias summary: summaryText.text
    // "01", "02"... Empty for a section the design does not number.
    property string ordinal: ""
    // The rule is the page-level header's; a card nested INSIDE one of those
    // sections carries a bare label instead (network-sink-decoder.png's
    // "DYNAMIC RANGE"). The spacer stays either way, so the summary keeps its
    // right edge and nothing else moves.
    property bool rule: true

    Layout.fillWidth: true
    spacing: Theme.gap
    visible: labelText.text.length > 0

    PlainText {
        id: ordinalText
        visible: root.ordinal.length > 0
        text: root.ordinal
        color: Theme.accentInk
        font.family: Theme.monoFamily
        font.pixelSize: Theme.fontSmall
        font.bold: true
    }

    // The title is the one of the three that may never be wider than the card
    // it heads, whatever the language or the text size, so it elides before
    // it overflows. It asks for its own width and no more; the caption beside
    // it is elided the same way.
    PlainText {
        id: labelText
        color: Theme.text
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.capitalization: Font.AllUppercase
        font.letterSpacing: Theme.trackingWide
        elide: Text.ElideRight
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.maximumWidth: Math.ceil(implicitWidth)
    }

    // Two pixels, not one: the card borders around it are single-pixel, and
    // the design draws this rule heavier than them on purpose (measured on
    // main-play.png).
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 2
        color: root.rule ? Theme.divider : "transparent"
    }

    // As wide as its words where the header has the room, and elided where
    // it has not: a header that could not shrink would set the least width
    // of the whole card under it. An elided Text asks for its whole width as
    // its least unless it is told otherwise, so minimumWidth: 0 is what lets
    // it go (the rule beside it asks for none, so it is this that gives way
    // first, after the title and its number have what they need).
    PlainText {
        id: summaryText
        visible: text.length > 0
        color: Theme.textMuted
        font.family: Theme.monoFamily
        font.pixelSize: Theme.fontSmall
        elide: Text.ElideRight
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.maximumWidth: Math.ceil(implicitWidth)
    }
}
