import QtQuick
import QtTest

import Hearth

// PlayPage.qml's queue interactions (issue #886): HearthController is a
// QML_SINGLETON shared by every test_* function in this file's one process,
// and Qt Quick Test runs test_* functions in ALPHABETICAL order, not
// declaration order - so every test here reads its OWN starting queue
// length before asserting, rather than assuming the queue starts empty, and
// removes whatever it added before returning, the same discipline
// apps/forge/gui/tests/qml/tst_guided_wizard.qml's own header comment (see
// [[gui-qml-test-function-alphabetical-order]]) had to add after the fact.
//
// addFiles()/addFolder() do not need the paths they are given to resolve to
// real, decodable audio: queue_row() (hearth_controller.cpp) reflects a
// freshly-added QueueItem's path/title immediately, before any probe has
// run - probing is what would later mark an item unplayable, and this file
// does not depend on that timing either way. Every assertion after a write
// still goes through tryVerify(), never a bare compare() - HearthController.queue
// is only republished by poll(), the same asynchronous shape
// tst_decoder_settings.qml's own header note describes.
TestCase {
    id: testCase
    name: "PlayQueue"
    when: windowShown
    width: 960
    height: 620

    Component { id: playPageComponent; PlayPage { width: 960; height: 620 } }
    // The page as Main.qml holds it in a language written right to left:
    // under a mirrored root whose children inherit it.
    Component {
        id: mirroredPlayPageComponent
        Item {
            width: 960
            height: 620
            LayoutMirroring.enabled: true
            LayoutMirroring.childrenInherit: true
            PlayPage { anchors.fill: parent }
        }
    }

    function init() {
        HearthController.start();
    }

    // Theme is one singleton for the whole process: a case that changed the
    // text size puts it back, whether or not it passed.
    function cleanup() {
        Theme.fontScale = 1.0;
    }

    function test_emptyQueueHintWrapsInsideTheQueueColumn_data() {
        return [
            { tag: "100%", scale: 1.0, mirrored: false },
            { tag: "175%", scale: 1.75, mirrored: false },
            { tag: "100%, right to left", scale: 1.0, mirrored: true },
            { tag: "175%, right to left", scale: 1.75, mirrored: true }
        ];
    }

    // The hint an empty queue shows names every kind of file the queue takes,
    // which makes its second line longer than the queue column is wide. It
    // wraps inside the list; it used to keep its own width, centred on the
    // list, with both ends cut off.
    function test_emptyQueueHintWrapsInsideTheQueueColumn(data) {
        // Whatever an earlier case left (alphabetical order, see this file's
        // header) goes first: the hint is only there for an empty queue.
        removeAllWithPaths(HearthController.queue.map(function(item) { return item.path; }));
        tryVerify(function() { return HearthController.queue.length === 0; }, 15000,
                  "the queue never emptied");

        Theme.fontScale = data.scale;
        const holder = createTemporaryObject(data.mirrored ? mirroredPlayPageComponent : playPageComponent,
                                             testCase.parent);
        verify(holder !== null);
        waitForRendering(holder);
        const queueList = findChild(holder, "queueList");
        verify(queueList !== null, "PlayPage carries no queueList child");
        const hint = findChild(holder, "queueEmptyHint");
        verify(hint !== null, "PlayPage carries no queueEmptyHint child");
        tryVerify(function() { return queueList.count === 0 && hint.visible; }, 15000,
                  "an empty queue does not show its hint");
        tryVerify(function() { return queueList.width > 0 && hint.width > 0; }, 5000);

        const origin = hint.mapToItem(queueList, 0, 0);
        verify(origin.x >= 0 && origin.x + hint.width <= queueList.width,
               "the hint spans " + origin.x + " to " + (origin.x + hint.width) + " of a list "
               + queueList.width + " wide");
        verify(hint.contentWidth <= queueList.width,
               "the hint's text is " + hint.contentWidth + " wide in a list " + queueList.width + " wide");
        verify(origin.y >= 0 && origin.y + hint.height <= queueList.height,
               "the hint spans " + origin.y + " to " + (origin.y + hint.height) + " of a list "
               + queueList.height + " high");
        // "Nothing in the queue." and then a sentence too long for one line.
        verify(hint.lineCount > 2, "the hint's second line did not wrap: " + hint.lineCount + " lines");
    }

    // Removes every queue row whose path is in `paths`, by PATH rather than
    // a remembered index: another test's own additions may still be sitting
    // earlier in the queue (alphabetical order, not declaration order - see
    // this file's header), so an index captured at add time can be stale by
    // the time cleanup runs. Takes the WHOLE list in one call rather than
    // one path at a time: HearthController.removeAt() is asynchronous
    // (posted to the engine, only visible once poll() republishes queue -
    // this file's own header note), so two separate calls each reading
    // HearthController.queue back to back both see the SAME pre-removal
    // snapshot - the second call's own index is then wrong once the first
    // removal actually lands, and removes whatever ends up sitting there
    // instead (or nothing, if that leaves the index out of range). Reading
    // one snapshot and removing every match from it, highest index first,
    // is what keeps each removeAt() call's own index valid against every
    // removal still ahead of it in the same pass.
    // The exact bug PlayPage.qml's Add files/Add folder dialogs and drag-drop
    // hit (issue tracked in the PR this test landed with): a FileDialog/
    // FolderDialog's own `url` value (selectedFiles/selectedFolder) or a
    // DropArea drop.urls entry has no toLocalFile() of its own once QML
    // hands it to JavaScript - only a real C++ QUrl does, which is what
    // marshalling it through urlToLocalFile()'s own QUrl parameter produces.
    // This is deliberately a unit test of that conversion, not the real
    // dialogs themselves: Qt Quick Dialogs' native FileDialog/FolderDialog
    // populate selectedFiles/selectedFolder from the OS's own picker, which
    // cannot be driven headlessly under -platform offscreen - exactly the
    // gap that let the original bug ship untested. Qt.resolvedUrl() gives a
    // real `url`-typed value here (resolved against this file's own file://
    // location), the same shape QML hands the invokable from a real dialog.
    function test_urlToLocalFileConvertsAUrlWithoutThrowing() {
        const fileName = testCase.name + "-urlToLocalFile.ac3";
        const url = Qt.resolvedUrl(fileName);
        const path = HearthController.urlToLocalFile(url);
        verify(path.length > 0, "urlToLocalFile() returned an empty path for " + url);
        verify(path.indexOf(fileName) >= 0,
               "urlToLocalFile() did not return the expected file name: " + path);
    }

    function removeAllWithPaths(paths) {
        for (let i = HearthController.queue.length - 1; i >= 0; --i) {
            if (paths.indexOf(HearthController.queue[i].path) >= 0) {
                HearthController.removeAt(i);
            }
        }
    }

    function test_addFilesAppendsRowsWithTitleFromTheFileName() {
        const startCount = HearthController.queue.length;
        const path1 = testCase.name + "-addFiles-1.ec3";
        const path2 = testCase.name + "-addFiles-2.ac3";

        HearthController.addFiles([path1, path2]);
        tryVerify(function() { return HearthController.queue.length === startCount + 2; }, 15000,
                  "addFiles() never grew the queue by 2");

        const row1 = HearthController.queue.find(function(item) { return item.path === path1; });
        const row2 = HearthController.queue.find(function(item) { return item.path === path2; });
        verify(row1 !== undefined, "no queue row for " + path1);
        verify(row2 !== undefined, "no queue row for " + path2);
        compare(row1.title, path1);
        compare(row2.title, path2);
        // Freshly added, not yet probed: playable() reads
        // facts.unplayable_because.empty(), true until a probe says
        // otherwise (queue_row()'s own comment).
        compare(row1.playable, true);
        compare(row2.playable, true);
        // current is deliberately NOT asserted here: Queue::add() (apps/hearth/engine/src/queue.cpp)
        // auto-selects the first item added to a previously-empty queue as current - real,
        // correct engine behaviour, not something this file's own title-from-filename test needs
        // to characterise (apps/hearth/engine/tests/test_queue.cpp already covers Queue::add()'s own
        // selection rule), and this test does not control whether the queue was empty before it
        // ran (another test's own leftover state, alphabetical order - see this file's header).

        removeAllWithPaths([path1, path2]);
        tryVerify(function() { return HearthController.queue.length === startCount; }, 15000);
    }

    // tryCompare()'s expected-value argument is read ONCE, when tryCompare
    // itself is called - not a live expression it re-evaluates every poll.
    // Right after addFiles()/removeAt(), HearthController.queue.length has
    // not caught up yet either (the same asynchronous poll() shape this
    // file's header describes), so passing it directly as the expected
    // value captures the STALE pre-change count and the call is satisfied
    // immediately, before queueList has actually caught up.
    //
    // queueList.count and HearthController.queue.length are bound together
    // (ListView model: HearthController.queue) and so always agree with
    // EACH OTHER on every poll tick, whether or not either has caught up
    // with a pending add/remove yet - confirmed the hard way: comparing
    // them to each other alone is trivially, immediately true regardless of
    // whether the change actually landed, which let a still-pending
    // removeAt() leak into the next test's own starting count. Checking
    // both against a baseline CAPTURED BEFORE the mutation (targetCount)
    // is what actually waits for the real change, the same "capture a
    // fixed target, then poll for it" shape every other tryVerify() in
    // this file already uses.
    function queueListMatches(queueList, targetCount) {
        return queueList.count === targetCount && HearthController.queue.length === targetCount;
    }

    function test_addFilesReflectedInThePageQueueList() {
        const page = createTemporaryObject(playPageComponent, testCase.parent);
        verify(page !== null);
        waitForRendering(page);
        const queueList = findChild(page, "queueList");
        verify(queueList !== null, "PlayPage carries no queueList child");
        const startCount = HearthController.queue.length;
        tryVerify(function() { return queueListMatches(queueList, startCount); }, 15000);

        const path = testCase.name + "-queueList.ec3";
        HearthController.addFiles([path]);
        tryVerify(function() { return queueListMatches(queueList, startCount + 1); }, 15000,
                  "queueList never reflected the added file");

        removeAllWithPaths([path]);
        tryVerify(function() { return queueListMatches(queueList, startCount); }, 15000,
                  "queueList never reflected the removal");
    }

    function test_playItemChangesCurrentIndex() {
        const startCount = HearthController.queue.length;
        const path = testCase.name + "-playItem.ec3";
        HearthController.addFiles([path]);
        tryVerify(function() { return HearthController.queue.length === startCount + 1; }, 15000);
        const index = HearthController.queue.findIndex(function(item) { return item.path === path; });
        verify(index >= 0);

        HearthController.playItem(index);
        tryVerify(function() { return HearthController.currentIndex === index; }, 15000,
                  "playItem() never moved currentIndex to " + index);
        tryVerify(function() { return HearthController.queue[index] !== undefined &&
                                       HearthController.queue[index].current === true; }, 15000);

        // Waited out, unlike an earlier draft of this test: a cleanup that
        // returns before its own removeAt() has actually landed leaves the
        // NEXT test's startCount (captured before this one's pending
        // removal resolves) too high by one, and whichever count that
        // removal actually lands against next reads as a mismatch there
        // instead - found the hard way as an apparently-flaky failure one
        // test further down the file, reliable under ctest's slower
        // back-to-back process startup and absent running this file alone.
        removeAllWithPaths([path]);
        tryVerify(function() { return HearthController.queue.length === startCount; }, 15000);
    }

    function test_removeAtShrinksTheQueue() {
        const startCount = HearthController.queue.length;
        const path1 = testCase.name + "-removeAt-1.ec3";
        const path2 = testCase.name + "-removeAt-2.ec3";
        HearthController.addFiles([path1, path2]);
        tryVerify(function() { return HearthController.queue.length === startCount + 2; }, 15000);

        const index1 = HearthController.queue.findIndex(function(item) { return item.path === path1; });
        verify(index1 >= 0);
        HearthController.removeAt(index1);
        tryVerify(function() { return HearthController.queue.length === startCount + 1; }, 15000);
        verify(HearthController.queue.find(function(item) { return item.path === path1; }) === undefined,
               "removeAt() left the removed row in the queue");
        verify(HearthController.queue.find(function(item) { return item.path === path2; }) !== undefined,
               "removeAt() removed the wrong row");

        removeAllWithPaths([path2]);
        tryVerify(function() { return HearthController.queue.length === startCount; }, 15000);
    }

    // The row's own remove control, by the pointer and by the keyboard. The rows' own click
    // area lies under it: a click on the control must take the item out, not play it.
    function test_rowRemoveControlTakesTheItemOut_data() {
        return [
            { tag: "click", how: function(control) { mouseClick(control); } },
            { tag: "Space", how: function(control) { control.forceActiveFocus(); keyClick(Qt.Key_Space); } },
            { tag: "Return", how: function(control) { control.forceActiveFocus(); keyClick(Qt.Key_Return); } }
        ];
    }

    function test_rowRemoveControlTakesTheItemOut(data) {
        removeAllWithPaths(HearthController.queue.map(function(item) { return item.path; }));
        tryVerify(function() { return HearthController.queue.length === 0; }, 15000);

        const page = createTemporaryObject(playPageComponent, testCase.parent);
        verify(page !== null);
        waitForRendering(page);
        const queueList = findChild(page, "queueList");
        const paths = ["first", "second", "third"].map(function(name) {
            return testCase.name + "-rowRemove-" + name + ".ec3";
        });
        HearthController.addFiles(paths);
        tryVerify(function() { return queueListMatches(queueList, 3); }, 15000);
        const playing = HearthController.currentIndex;

        let control = null;
        tryVerify(function() {
            control = findChild(queueList, "queueRemove-1");
            return control !== null && control.width > 0;
        }, 5000, "the second row has no remove control");
        waitForRendering(page);
        data.how(control);

        tryVerify(function() { return queueListMatches(queueList, 2); }, 15000,
                  "the remove control did not take the item out");
        compare(HearthController.queue[0].path, paths[0]);
        compare(HearthController.queue[1].path, paths[2]);
        compare(HearthController.currentIndex, playing, "removing a row changed the current item");

        removeAllWithPaths(paths);
        tryVerify(function() { return HearthController.queue.length === 0; }, 15000);
    }
}
