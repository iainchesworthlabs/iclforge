import QtQuick
import QtTest

import Hearth

import "HearthTestHelpers.js" as H

// Text that a network device, a stream or a file gave must not reach Qt as HTML: a Text gets the
// images that the HTML names. Each case shows a name with an image in it, and Qt writes "Cannot open"
// when it tries to get that image. The first case makes sure that it does so for a Text on its own.
// tools/checks/check_qml_plain_text.py makes sure that the window's own files use these types.
TestCase {
    id: testCase
    name: "PlainText"
    when: windowShown
    width: 400
    height: 200

    readonly property string image: Qt.resolvedUrl("no-such-image.png").toString()
    readonly property string hostile: "<img src=\"" + image + "\">Kitchen"

    Component { id: stockComponent; Text { width: 300 } }
    Component { id: plainComponent; PlainText { width: 300 } }
    Component { id: markupComponent; Text { width: 300; textFormat: Text.StyledText } }
    Component { id: buttonComponent; AppButton { } }
    Component { id: comboComponent; AppComboBox { width: 300 } }
    Component { id: cardComponent; Card { width: 300 } }

    function init() {
        failOnWarning(/Cannot open/);
    }

    function test_text_on_its_own_opens_the_image() {
        ignoreWarning(/Cannot open.*no-such-image/);
        const item = createTemporaryObject(stockComponent, testCase, { text: hostile });
        waitForRendering(item);
    }

    function test_plain_text_shows_the_string() {
        const item = createTemporaryObject(plainComponent, testCase, { text: hostile });
        waitForRendering(item);
        compare(item.textFormat, Text.PlainText);
        compare(item.text, hostile);
    }

    function test_plain_can_go_into_markup_data() {
        return [
            { tag: "a tag", text: hostile },
            { tag: "after a line", text: "Kitchen\n" + hostile },
            { tag: "after an entity", text: "&lt; " + hostile },
            { tag: "after an open tag", text: "<b " + hostile }
        ];
    }
    function test_plain_can_go_into_markup(data) {
        const item = createTemporaryObject(markupComponent, testCase, { text: "<b>" + Theme.plain(data.text) + "</b>" });
        waitForRendering(item);
        compare(Theme.plain(data.text).replace(/\u2060/g, ""), data.text);
    }

    function test_shared_controls_show_the_string() {
        waitForRendering(createTemporaryObject(buttonComponent, testCase, { text: hostile }));
        waitForRendering(createTemporaryObject(cardComponent, testCase, { title: hostile, summary: hostile }));
        const combo = createTemporaryObject(comboComponent, testCase, { model: [hostile, "Hall"] });
        waitForRendering(combo);
        combo.popup.open();
        tryVerify(function() { return combo.popup.opened; });
        const row = H.find(combo.popup.contentItem, function(item) { return item.text === hostile; });
        verify(row !== null, "the list does not show the name");
    }
}
