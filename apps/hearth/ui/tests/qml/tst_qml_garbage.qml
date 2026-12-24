import QtQuick
import QtTest

// What an object declared in QML holds stays while the object is in use, also
// when Qt collects its garbage while the object is being made
// (apps/shared/theme/src/qml_garbage.hpp, which qml_test_main.cpp calls as
// main.cpp does). A window is a tree of hundreds of objects made in one go,
// long enough for a collection to go on in it. The tree here is one too, and
// each of its objects is asked for a value that Qt keeps in the collected
// memory. With Qt's own setting this fails within a second or two.
TestCase {
    id: testCase
    name: "QmlGarbage"

    // Not an Item: those are kept alive by the items in them as well.
    component Part: QtObject {
        property int value: 1
        function sum() { return value; }
    }
    component Row: Item {
        function sum() { return p0.sum() + p1.sum() + p2.sum() + p3.sum() + p4.sum() + p5.sum() + p6.sum() + p7.sum(); }
        Part { id: p0 }
        Part { id: p1 }
        Part { id: p2 }
        Part { id: p3 }
        Part { id: p4 }
        Part { id: p5 }
        Part { id: p6 }
        Part { id: p7 }
    }
    component Block: Item {
        function sum() { return r0.sum() + r1.sum() + r2.sum() + r3.sum() + r4.sum() + r5.sum() + r6.sum() + r7.sum(); }
        Row { id: r0 }
        Row { id: r1 }
        Row { id: r2 }
        Row { id: r3 }
        Row { id: r4 }
        Row { id: r5 }
        Row { id: r6 }
        Row { id: r7 }
    }
    component Page: Item {
        function sum() { return b0.sum() + b1.sum() + b2.sum() + b3.sum() + b4.sum() + b5.sum() + b6.sum() + b7.sum(); }
        Block { id: b0 }
        Block { id: b1 }
        Block { id: b2 }
        Block { id: b3 }
        Block { id: b4 }
        Block { id: b5 }
        Block { id: b6 }
        Block { id: b7 }
    }
    Component { id: pageComponent; Page { } }

    // What a collection looks at first is each function that waits for a signal. With enough of
    // them that takes longer than one step of Qt's own setting, and the collection is then in the
    // middle when it goes on in the making of a page.
    signal never()
    function initTestCase() {
        for (let i = 0; i < 40000; ++i) {
            never.connect(function() { return i; });
        }
    }

    function test_aTreeOfObjectsKeepsWhatItHolds() {
        for (let turn = 0; turn < 150; ++turn) {
            const page = createTemporaryObject(pageComponent, testCase);
            verify(page !== null);
            // The collection that started in there has ended by now, and freed what it missed.
            wait(20);
            compare(page.sum(), 512, "turn " + turn);
            page.destroy();
            wait(0);
        }
    }
}
