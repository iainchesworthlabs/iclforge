import QtQuick
import QtQuick.Controls
import QtTest

import ForgeGui

// The rows of a list can be names from a stream, such as the presentations of an AC-4 file, or from
// an audio device. A stock ComboBox gives them to Qt as HTML, and Qt gets the images that the HTML
// names: it writes "Cannot open" when it tries, and Qt 6.12.0 stops with a segmentation fault in a
// stock ItemDelegate, MenuItem or Button. So no case here shows the string in one without
// Theme.plain(). Hearth's tst_plain_text.qml tests the types that the windows share.
TestCase {
    id: testCase
    name: "PlainText"
    when: windowShown
    width: 400
    height: 300

    readonly property string hostile: "<img src=\"" + Qt.resolvedUrl("no-such-image.png") + "\">Commentary"

    Component { id: plainComponent; PlainComboBox { width: 300 } }
    Component { id: buttonComponent; Button { } }

    function init() {
        failOnWarning(/Cannot open/);
    }

    function test_a_plain_list_does_not() {
        const combo = createTemporaryObject(plainComponent, testCase, { model: ["Main", hostile] });
        combo.popup.open();
        tryVerify(function() { return combo.popup.opened; });
        waitForRendering(combo.popup.contentItem);
        const row = combo.popup.contentItem.itemAtIndex(1);
        compare(row.text, Theme.plain(hostile));
        combo.currentIndex = 1;
        compare(combo.currentText, hostile);
    }

    function test_a_button_with_plain_does_not() {
        waitForRendering(createTemporaryObject(buttonComponent, testCase, { text: Theme.plain(hostile) }));
    }
}
