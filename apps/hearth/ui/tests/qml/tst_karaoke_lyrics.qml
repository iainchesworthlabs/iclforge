import QtQuick
import QtQuick.Window
import QtTest

import Hearth
import HearthTest

import "HearthTestHelpers.js" as H

// The lyrics of the Karaoke page and the singer view (LyricClock.qml,
// LyricView.qml, LyricScreen.qml).
//
// The reader and the cursor are tested where they live; what is held here is
// what a person sees from them: which word is in which of the three states and
// how far through the one being sung, what the view says when there is no file
// or no times, that the clock follows the poll and cannot run away from it, and
// that the page, the full-screen view and Settings reach the one controller.
TestCase {
    id: testCase
    name: "KaraokeLyrics"
    when: windowShown
    width: 1100
    height: 900

    property string words: ""       // the lyrics file's path
    property string item: ""        // the item it belongs to (same stem)
    property string hebrew: ""      // a word-timed file in Hebrew, and the item beside it
    property string hebrewItem: ""
    property string stream: ""      // a real AC-3 karaoke stream with its own file

    Component { id: mainComponent; Main { } }
    Component { id: viewComponent; LyricView { width: 900; height: 400; follow: false } }
    // The view in a window mirrored the way Main.qml mirrors itself for Arabic, Hebrew and Yiddish.
    Component {
        id: mirroredViewComponent
        Item {
            property alias view: inner
            width: 900
            height: 400
            LayoutMirroring.enabled: true
            LayoutMirroring.childrenInherit: true
            LyricView { id: inner; anchors.fill: parent; follow: false }
        }
    }
    Component { id: clockComponent; LyricClock { live: false; active: false; running: true } }

    // The first line is word-timed (five words, the last running to the next
    // line), the second only line-timed, the third word-timed again.
    function lyrics() {
        return ["[ti:Auld Lang Syne]",
                "[ar:Traditional]",
                "[00:01.00]<00:01.00>Should <00:01.50>auld <00:02.00>acquaintance <00:03.00>be <00:03.50>forgot,",
                "[00:05.00]And never brought to mind?",
                "[00:08.00]<00:08.00>For <00:08.50>auld <00:09.00>lang <00:09.50>syne",
                ""].join("\n");
    }

    function initTestCase() {
        verify(TestServices.useFakeRoom(), "the fake device room could not be installed");
        HearthController.firstRunSeen = true;
        words = TestServices.writeTextFile("words.lrc", lyrics());
        verify(words.length > 0, "the lyrics file could not be written");
        item = words.replace(/\.lrc$/, ".ac3");
        // Three Hebrew words, "shalom olam tov", each with the space written after it but the last.
        hebrew = TestServices.writeTextFile("hebrew.lrc",
                "[00:01.00]<00:01.00>\u05e9\u05dc\u05d5\u05dd <00:01.50>\u05e2\u05d5\u05dc\u05dd "
                + "<00:02.00>\u05d8\u05d5\u05d1\n[00:04.00]\u05e9\u05dc\u05d5\u05dd\n");
        verify(hebrew.length > 0, "the Hebrew lyrics file could not be written");
        hebrewItem = hebrew.replace(/\.lrc$/, ".ac3");
        stream = TestServices.writeAc3Stream("song.ac3", "karaoke-3/2");
        verify(stream.length > 0, "the stream could not be written");
        // Three 0.5 s words, then a line, inside the stream's ten seconds.
        verify(TestServices.writeTextFile("song.lrc",
               "[00:00.50]<00:00.50>La <00:01.00>la <00:01.50>la\n[00:03.00]A whole line\n").length > 0);
        HearthController.start();
        tryVerify(function() { return Object.keys(HearthController.decoderSettings).length > 0; }, 15000);
    }

    function cleanup() {
        HearthController.stop();
        for (let i = HearthController.queue.length - 1; i >= 0; --i) {
            HearthController.removeAt(i);
        }
        tryVerify(function() { return HearthController.queue.length === 0; }, 10000);
        KaraokeController.delayMs = 0;
        KaraokeController.preferPicture = false;
        KaraokeController.firstSingerName = "";
        KaraokeController.secondSingerName = "";
        KaraokeController.load("", 0);
    }

    function named(root, name) {
        const start = root.contentItem !== undefined ? root.contentItem : root;
        const found = H.find(start, function(item) { return item.objectName === name; });
        return found !== null ? found : findChild(root, name);
    }

    function loaded(view, at) {
        KaraokeController.load(item, 10000);
        view.positionMs = at;
        return view;
    }

    // The words of a file that has them inside it: a Matroska file of one WebVTT track with two cues,
    // "Should <00:00:01.000>auld" from 1 s to 3 s and "acquaintance" from 4 s to 5 s.
    function insideSong(name) {
        return TestServices.writeBinaryFile(name,
                "GkXfowEAAAAAAAASQoIBAAAAAAAACG1hdHJvc2thGFOAZwEAAAAAAAC8FlSuawEAAAAAAAAzrgEA" +
                "AAAAAAAq1wEAAAAAAAABAYMBAAAAAAAAARGGAQAAAAAAAA1TX1RFWFQvV0VCVlRUH0O2dQEAAAAA" +
                "AABx5wEAAAAAAAABAKABAAAAAAAAMaEBAAAAAAAAHYED6ABTaG91bGQgPDAwOjAwOjAxLjAwMD5h" +
                "dWxkmwEAAAAAAAACB9CgAQAAAAAAACShAQAAAAAAABCBD6AAYWNxdWFpbnRhbmNlmwEAAAAAAAAC" +
                "A+g=");
    }

    function test_the_words_inside_the_item_are_shown_and_a_file_beside_it_goes_first() {
        const song = insideSong("inside.mka");
        verify(song.length > 0, "the song could not be written");
        const view = newView();
        KaraokeController.load(song, 6000);
        tryCompare(KaraokeController, "status", "timed", 5000);
        compare(KaraokeController.fileName, "inside.mka");
        compare(KaraokeController.lines.length, 2);
        compare(KaraokeController.lines[0].text, "Should auld");
        compare(KaraokeController.wordTimed, true);
        view.positionMs = 2500;
        tryCompare(view, "currentLine", 0, 2000);
        compare(KaraokeController.cursor(2500).word, 1);

        // Another item before the reading has ended: nothing of it is shown.
        KaraokeController.load(song, 7000);
        KaraokeController.load(TestServices.scratchPath("none.ac3"), 7000);
        wait(200);
        compare(KaraokeController.status, "none");

        verify(TestServices.writeTextFile("inside.lrc", "[00:01.00]From beside it\n").length > 0);
        KaraokeController.load(song, 8000);
        compare(KaraokeController.status, "timed");
        compare(KaraokeController.fileName, "inside.lrc");
        compare(KaraokeController.lines[0].text, "From beside it");
    }

    function newView() {
        // Under the test case's parent: the test case itself is not visible, and
        // nothing under it would be.
        const view = createTemporaryObject(viewComponent, testCase.parent);
        verify(view !== null);
        return view;
    }

    function wordItem(view, index) {
        return H.find(view, function(item) { return item.objectName === "lyricWord-" + index; });
    }

    // --- the clock -------------------------------------------------------

    function test_clockIsTheReadingPlusTheTimeSinceItButNeverTwoPollsAhead() {
        const clock = createTemporaryObject(clockComponent, testCase);
        verify(clock !== null);
        clock.time = 1000;
        clock.poll(5000);
        compare(clock.positionMs, 5000);
        clock.time = 1050;
        compare(clock.positionMs, 5050);
        // The poll stalls: the words may not run away.
        clock.time = 1900;
        compare(clock.positionMs, 5000 + clock.maxAheadMs);
        // A poll snaps it to the reading, ahead of or behind where it ran to.
        clock.poll(5300);
        compare(clock.positionMs, 5300);
        clock.time = 1960;
        compare(clock.positionMs, 5360);
        clock.poll(5330);
        compare(clock.positionMs, 5330);
    }

    function test_clockStandsAtTheReadingWhilePausedAndSnapsOnASeek() {
        const clock = createTemporaryObject(clockComponent, testCase);
        clock.time = 2000;
        clock.poll(8000);
        clock.time = 2050;
        compare(clock.positionMs, 8050);
        // A pause: the reading, whatever time has passed.
        clock.running = false;
        clock.time = 3000;
        compare(clock.positionMs, 8000);
        // A seek while paused and one while playing are only another reading.
        clock.poll(1000);
        compare(clock.positionMs, 1000);
        clock.running = true;
        clock.time = 3040;
        compare(clock.positionMs, 1040);
        clock.poll(60000);
        compare(clock.positionMs, 60000);
    }

    // --- the three states of a word ---------------------------------------

    function test_wordsAreSungBeingSungAndNotYetSungByTime() {
        const view = loaded(newView(), 2500);
        compare(view.status, "timed");
        tryVerify(function() { return wordItem(view, 4) !== null; }, 5000);
        compare(view.currentLine, 0);
        compare(view.lineNumber, 1);
        compare(view.lineCount, 3);
        // "Should auld" are sung, half of "acquaintance" is, "be forgot," is not.
        compare(wordItem(view, 0).fill, 1);
        compare(wordItem(view, 1).fill, 1);
        fuzzyCompare(wordItem(view, 2).fill, 0.5, 0.001);
        compare(wordItem(view, 3).fill, 0);
        compare(wordItem(view, 4).fill, 0);
        // Only the one being sung is underlined, which is a cue that is not colour.
        const underlined = H.findAll(view, function(item) {
            return item.objectName === "lyricWordUnderline" && item.visible;
        }, []);
        compare(underlined.length, 1);
        compare(wordItem(view, 2).being, true);
        compare(wordItem(view, 1).being, false);
        // Its fill is cut at that fraction of the word's width.
        const fill = H.find(wordItem(view, 2), function(item) { return item.objectName === "lyricWordFill"; });
        verify(fill !== null);
        fuzzyCompare(fill.width, wordItem(view, 2).width * 0.5, wordItem(view, 2).width * 0.25);
        // The line after is shown, muted, and the one before the first is not.
        verify(H.find(view, function(item) { return item.objectName === "lyricNext"; }) !== null);
        compare(H.find(view, function(item) { return item.objectName === "lyricPast"; }), null);
    }

    // The words of a line are set out in the line's own direction, by its first strong letter, and
    // not in the window's. The report: under Hebrew the words of "Should auld acquaintance be
    // forgot," ran right to left, and a syllable-timed file's pieces of a word came out in reverse.
    function test_aLineIsSetOutInItsOwnDirectionWhateverWayTheWindowReads_data() {
        return [
            { tag: "English in a window read left to right", mirrored: false, hebrew: false },
            { tag: "English in a mirrored window", mirrored: true, hebrew: false },
            { tag: "Hebrew in a window read left to right", mirrored: false, hebrew: true },
            { tag: "Hebrew in a mirrored window", mirrored: true, hebrew: true }
        ];
    }

    function test_aLineIsSetOutInItsOwnDirectionWhateverWayTheWindowReads(data) {
        const host = data.mirrored ? createTemporaryObject(mirroredViewComponent, testCase.parent) : null;
        const view = data.mirrored ? host.view : newView();
        verify(view !== null);
        // "Should auld acquaintance be forgot," sung from 1 s on; the Hebrew line has three words.
        KaraokeController.load(data.hebrew ? hebrewItem : item, 10000);
        view.positionMs = data.hebrew ? 1750 : 2500;
        const count = data.hebrew ? 3 : 5;
        tryVerify(function() {
            return wordItem(view, count - 1) !== null && wordItem(view, count - 1).width > 0;
        }, 5000);
        waitForRendering(data.mirrored ? host : view);
        compare(view.currentRtl, data.hebrew);
        const flow = H.find(view, function(it) { return it.objectName === "lyricWords"; });
        compare(flow.layoutDirection, data.hebrew ? Qt.RightToLeft : Qt.LeftToRight);

        // Each word follows the one before it on the side the line runs to, and none is over another.
        for (let i = 1; i < count; ++i) {
            const before = wordItem(view, i - 1);
            const word = wordItem(view, i);
            if (data.hebrew) {
                verify(word.x + word.width <= before.x + 0.5, "word " + i + " is not left of word " + (i - 1));
            } else {
                verify(word.x >= before.x + before.width - 0.5, "word " + i + " is not right of word " + (i - 1));
            }
        }
        // The word sits at the end of its item the line begins at, and the space written after it is
        // between it and the next word.
        const first = wordItem(view, 0);
        const text = H.find(first, function(it) { return it.objectName === "lyricWordText"; });
        verify(text !== null);
        if (data.hebrew) {
            fuzzyCompare(text.x, first.width - text.implicitWidth, 0.5);
            verify(text.x > 0, "the space written after the word is not on its far side");
        } else {
            compare(text.x, 0);
        }
        // The part sung grows from the side the word begins at: here half of the word, the second.
        const second = wordItem(view, 1);
        const secondText = H.find(second, function(it) { return it.objectName === "lyricWordText"; });
        const fill = H.find(second, function(it) { return it.objectName === "lyricWordFill"; });
        fuzzyCompare(second.fill, data.hebrew ? 0.5 : 1.0, 0.001);
        if (data.hebrew) {
            fuzzyCompare(fill.x + fill.width, secondText.x + secondText.implicitWidth, 0.5);
            fuzzyCompare(fill.width, secondText.implicitWidth * 0.5, 0.5);
        } else {
            compare(fill.x, 0);
        }
    }

    function test_theFillAdvancesWithThePositionAndAWordIsSungOnceItEnds() {
        const view = loaded(newView(), 2250);
        tryVerify(function() { return wordItem(view, 2) !== null; }, 5000);
        fuzzyCompare(wordItem(view, 2).fill, 0.25, 0.001);
        view.positionMs = 2750;
        fuzzyCompare(wordItem(view, 2).fill, 0.75, 0.001);
        view.positionMs = 3000;
        compare(wordItem(view, 2).fill, 1);
        compare(wordItem(view, 3).being, true);
        // A seek back un-sings them: the view keeps nothing of where it was.
        view.positionMs = 1200;
        compare(wordItem(view, 0).being, true);
        compare(wordItem(view, 1).fill, 0);
        compare(wordItem(view, 2).fill, 0);
    }

    function test_aLineWithOnlyLineTimesIsEmphasisedWholeAndNoWordTimesAreInvented() {
        const view = loaded(newView(), 6000);
        compare(view.currentLine, 1);
        const whole = H.find(view, function(item) { return item.objectName === "lyricCurrentLine"; });
        verify(whole !== null);
        tryVerify(function() { return whole.visible; }, 5000);
        compare(whole.text, "And never brought to mind?");
        compare(whole.font.bold, true);
        compare(H.find(view, function(item) { return item.objectName === "lyricWords"; }).visible, false);
        // The first line is now behind it, in the sung colour.
        const past = H.find(view, function(item) { return item.objectName === "lyricPast"; });
        verify(past !== null);
        compare(past.text, "Should auld acquaintance be forgot,");
    }

    function test_nothingIsBeingSungBeforeTheFirstLineOrAfterTheLast() {
        const view = loaded(newView(), 200);
        compare(view.currentRow, -1);
        compare(view.lineNumber, 0);
        view.positionMs = 10500;
        compare(view.inLine, false);
        compare(view.currentRow, -1);
        compare(view.lineNumber, 3);
    }

    function test_theDelayShowsTheWordsLaterAndMovesTheFill() {
        const view = loaded(newView(), 2500);
        tryVerify(function() { return wordItem(view, 2) !== null; }, 5000);
        fuzzyCompare(wordItem(view, 2).fill, 0.5, 0.001);
        KaraokeController.delayMs = 500;
        // 2.5 s heard is 2.0 s of the words: the start of "acquaintance".
        compare(wordItem(view, 1).fill, 1);
        compare(wordItem(view, 2).fill, 0);
        compare(wordItem(view, 2).being, true);
        KaraokeController.delayMs = -500;
        fuzzyCompare(wordItem(view, 2).fill, 1.0, 0.001);
    }

    // A line that has been sung has a place for how it was sung. This suite never turns a
    // microphone on, so the place is there and holds nothing: no mark
    // appears for a singer who has not asked for one.
    function test_aSungLineHasAPlaceForItsMarkAndItIsEmptyWithTheMicrophoneOff() {
        const view = loaded(newView(), 6000);   // in the second line; the first is sung
        compare(MicrophoneController.on, false);
        tryVerify(function() { return findChild(view, "lyricPastMark") !== null; }, 5000);
        const mark = findChild(view, "lyricPastMark");
        compare(mark.shown, false);
        compare(mark.visible, false);
        compare(mark.height, 0);
    }

    // The mark asks for the line on the item's timeline: the lyrics' times with the nudge added,
    // since a nudge shows the words later and so puts the line later in the item.
    function test_aLineIsAskedForOnTheItemsTimelineWithTheNudgeAdded() {
        const view = loaded(newView(), 6000);
        tryVerify(function() { return view.lines.length >= 2; }, 5000);
        let window = view.itemWindowOf(1);
        compare(window.startMs, view.lines[1].startMs);
        compare(window.endMs, view.lines[1].endMs);
        KaraokeController.delayMs = 500;
        window = view.itemWindowOf(1);
        compare(window.startMs, view.lines[1].startMs + 500);
        compare(window.endMs, view.lines[1].endMs + 500);
        KaraokeController.delayMs = -250;
        compare(view.itemWindowOf(1).startMs, view.lines[1].startMs - 250);
    }

    // --- no file, no times, no UTF-8 --------------------------------------

    function test_noFileSaysWhereItLooks() {
        const view = newView();
        const missing = words.replace("words.lrc", "no_such_song.ac3");
        KaraokeController.load(missing, 5000);
        compare(view.status, "none");
        const message = H.find(view, function(item) { return item.objectName === "lyricMessage"; });
        verify(message !== null);
        tryVerify(function() { return message.visible; }, 5000);
        verify(message.text.indexOf("no_such_song.lrc") >= 0, message.text);
        // Nothing playing is its own sentence.
        KaraokeController.load("", 0);
        compare(message.text, qsTr("Nothing is playing."));
    }

    function test_aFileWithNoTimesIsShownWholeAndNotFollowed() {
        const plain = TestServices.writeTextFile("plain.lrc", "Should auld acquaintance be forgot\nAnd never brought to mind\n");
        verify(plain.length > 0);
        const view = newView();
        KaraokeController.load(plain.replace(/\.lrc$/, ".ac3"), 5000);
        compare(view.status, "plain");
        view.positionMs = 3000;
        compare(view.currentRow, -1);
        const flick = H.find(view, function(item) { return item.objectName === "lyricPlain"; });
        verify(flick !== null);
        tryVerify(function() { return flick.visible; }, 5000);
        const text = H.find(flick, function(item) { return item.text !== undefined && item.text.length > 0; });
        verify(text !== null);
        verify(text.text.indexOf("And never brought to mind") >= 0);
    }

    function test_aFileThatIsNotUtf8IsNotShownAndPlaybackIsSaidToBeUnaffected() {
        const broken = TestServices.writeTextFile("broken.lrc", "[00:01.00]café au lait\n", true);
        verify(broken.length > 0);
        const view = newView();
        KaraokeController.load(broken.replace(/\.lrc$/, ".ac3"), 5000);
        compare(view.status, "error");
        const message = H.find(view, function(item) { return item.objectName === "lyricMessage"; });
        tryVerify(function() { return message.visible; }, 5000);
        verify(message.text.indexOf("not UTF-8") >= 0, message.text);
        verify(message.text.indexOf(qsTr("Playback is not affected.")) >= 0, message.text);
    }

    // --- on the page, from a real stream -----------------------------------

    function play() {
        HearthController.setLayoutText("5.1");
        tryVerify(function() { return HearthController.speakerLabels.length === 6; }, 10000);
        HearthController.addFiles([stream]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        HearthController.playItem(0);
        tryCompare(HearthController, "state", "playing", 10000);
    }

    function openPage() {
        const win = createTemporaryObject(mainComponent, testCase);
        verify(win !== null);
        tryCompare(win, "visible", true);
        win.page = "karaoke";
        waitForRendering(win.contentItem);
        return win;
    }

    function test_theLyricsCardFollowsTheItemPlayingAndNamesTheFile() {
        const win = openPage();
        const view = named(win, "lyricsView");
        verify(view !== null);
        play();
        tryCompare(view, "status", "timed", 10000);
        compare(KaraokeController.fileName, "song.lrc");
        tryVerify(function() {
            return named(win, "lyricsFile").text.indexOf("song.lrc") >= 0
                   && named(win, "lyricsFile").text.indexOf(qsTr(", word-timed")) >= 0;
        }, 5000);
        // The song plays on the fake device in real time: the first word is
        // sung half a second in, and the cursor reaches it from the poll.
        tryVerify(function() { return view.currentLine >= 0; }, 15000, "the lyrics never started");
        compare(view.lineCount, 2);
        verify(view.lineNumber >= 1);
    }

    function test_theLyricsCardSaysNoLyricsForAStreamWithoutAFile() {
        const bare = TestServices.writeAc3Stream("bare.ac3", "karaoke-3/2");
        verify(bare.length > 0);
        const win = openPage();
        HearthController.setLayoutText("5.1");
        tryVerify(function() { return HearthController.speakerLabels.length === 6; }, 10000);
        HearthController.addFiles([bare]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        HearthController.playItem(0);
        const view = named(win, "lyricsView");
        tryCompare(view, "status", "none", 10000);
        // The Karaoke page's own view: the Play page carries two more (PlayLyricsCard.qml), hidden
        // for an item with no lyrics, and the first message found in the window would be theirs.
        const message = named(view, "lyricMessage");
        tryVerify(function() { return message.visible && message.text.indexOf("bare.lrc") >= 0; }, 5000);
    }

    // --- a duet ---------------------------

    function writeDuet() {
        const file = TestServices.writeTextFile("duet.lrc", [
            "[v1:Shantyman]", "[v2:Crew]",
            "[00:01.00]V1: Oh the times are hard",
            "[00:04.00]V2: Leave her, Johnny",
            "[00:07.00]V1+V2: Leave her",
            "[00:10.00]For nobody in particular",
            ""].join("\n"));
        verify(file.length > 0);
        return file.replace(/[.]lrc$/, ".ac3");
    }

    function test_aDuetLineSaysWhoSingsItAndSitsOnItsSide() {
        const duetItem = writeDuet();
        KaraokeController.firstSingerName = "";
        KaraokeController.secondSingerName = "";
        KaraokeController.load(duetItem, 20000);
        compare(KaraokeController.hasSingers, true);
        const view = newView();
        view.positionMs = 1500;
        // The line being sung is the shantyman's, at the left; nothing is playing, so there is
        // no guide to speak of and the tag is the name alone.
        compare(view.currentLine, 0);
        const current = named(view, "lyricCurrentSinger");
        verify(current !== null);
        tryVerify(function() { return current.visible; }, 5000);
        compare(current.text, "Shantyman");
        compare(named(view, "lyricCurrentLine").x, 0);
        // The next rows: the crew's, indented, and the two together.
        const tags = [];
        H.find(view, function(item) {
            if (item.objectName === "lyricNextSinger") { tags.push(item.text); }
            return false;
        });
        compare(tags[0], "Crew");
        compare(tags[1], "Shantyman + Crew");
        const next = H.find(view, function(item) { return item.objectName === "lyricNext"; });
        verify(next.x > 0, "the second singer's line is not indented");
        // A line the file does not mark has no tag at all.
        view.positionMs = 10500;
        compare(named(view, "lyricCurrentSinger").visible, false);
        // Typed names come first, per singer, and give the file's back when emptied.
        KaraokeController.firstSingerName = "Anna";
        view.positionMs = 1500;
        compare(named(view, "lyricCurrentSinger").text, "Anna");
        KaraokeController.firstSingerName = "";
        compare(named(view, "lyricCurrentSinger").text, "Shantyman");
    }

    function test_aPlainDuetFileSaysWhoSingsEachLineInWords() {
        const file = TestServices.writeTextFile("plainduet.lrc", [
            "[v1:Shantyman]", "[v2:Crew]",
            "V1: Oh the times are hard", "V2: Leave her, Johnny", "No one in particular", ""].join("\n"));
        verify(file.length > 0);
        KaraokeController.load(file.replace(/[.]lrc$/, ".ac3"), 20000);
        const view = newView();
        compare(view.status, "plain");
        const shown = named(view, "lyricPlainText").text;
        compare(shown, ["Shantyman: Oh the times are hard", "Crew: Leave her, Johnny", "No one in particular"].join("\n"));
    }

    function test_aSoloFileHasNoSingerTags() {
        const view = loaded(newView(), 1500);
        compare(KaraokeController.hasSingers, false);
        compare(view.duet, false);
        const current = named(view, "lyricCurrentSinger");
        verify(current !== null);
        compare(current.visible, false);
    }

    function test_theGuideAndYouFollowTheVocalsThatPlay() {
        writeDuet();
        const duetItem = TestServices.writeAc3Stream("duet.ac3", "karaoke-3/2");
        verify(duetItem.length > 0, "the stream could not be written");
        KaraokeController.firstSingerName = "";
        KaraokeController.secondSingerName = "";
        HearthController.setLayoutText("5.1");
        tryVerify(function() { return HearthController.speakerLabels.length === 6; }, 10000);
        HearthController.addFiles([duetItem]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        HearthController.playItem(0);
        tryCompare(HearthController, "state", "playing", 10000);
        tryVerify(function() { return HearthController.currentMedia.codec !== undefined; }, 10000);
        KaraokeController.load(duetItem, 20000);
        const view = newView();
        view.positionMs = 1500;

        function settle(values) {
            const next = Object.assign({}, HearthController.decoderSettings, values);
            HearthController.setDecoderSettings(next);
            tryVerify(function() {
                for (const key in values) {
                    if (HearthController.decoderSettings[key] !== values[key]) { return false; }
                }
                return true;
            }, 10000);
        }
        function cues() {
            // The tags of the line being sung and the two after it.
            const out = [named(view, "lyricCurrentSinger").text];
            H.find(view, function(item) {
                if (item.objectName === "lyricNextSinger") { out.push(item.text); }
                return false;
            });
            return out;
        }

        // Aware plays every vocal the stream has: all are the guide's.
        const win = openPage();
        const summary = function() { return named(win, "duetSummary").text; };
        settle({ karaoke: "aware", karaokeVocals: "both" });
        tryCompare(view, "karaokeStream", true, 10000);
        tryVerify(function() { return summary() === qsTr("Both vocals play, so %1 and %2 are both in the mix.")
                                                      .arg("Shantyman").arg("Crew"); }, 5000);
        tryVerify(function() { return cues()[0] === "Shantyman \u00b7 guide"; }, 5000);
        // Capable with the first vocal: the shantyman's lines are the guide's, the crew's are yours.
        settle({ karaoke: "capable", karaokeVocals: "v1" });
        tryVerify(function() { return cues()[0] === "Shantyman \u00b7 guide"; }, 5000);
        compare(cues()[1], "Crew \u00b7 you");
        compare(cues()[2], "Shantyman + Crew \u00b7 shared");
        tryVerify(function() { return summary() === qsTr("The vocal of %1 plays: you sing the lines of %2.")
                                                      .arg("Shantyman").arg("Crew"); }, 5000);
        // The second vocal: the other way round.
        settle({ karaokeVocals: "v2" });
        tryVerify(function() { return cues()[0] === "Shantyman \u00b7 you"; }, 5000);
        compare(cues()[1], "Crew \u00b7 guide");
        tryVerify(function() { return summary() === qsTr("The vocal of %1 plays: you sing the lines of %2.")
                                                      .arg("Crew").arg("Shantyman"); }, 5000);
        // No vocal: every line is yours.
        settle({ karaokeVocals: "none" });
        tryVerify(function() { return cues()[0] === "Shantyman \u00b7 you"; }, 5000);
        compare(cues()[1], "Crew \u00b7 you");
        compare(cues()[2], "Shantyman + Crew \u00b7 you");
        tryVerify(function() { return summary() === qsTr("No vocal plays: you sing the lines of %1 and of %2.")
                                                      .arg("Shantyman").arg("Crew"); }, 5000);
        settle({ karaoke: "aware", karaokeVocals: "both" });
    }

    function test_theKaraokePageNamesTheSingersAndSaysWhatTheChoiceLeavesForYou() {
        const duetItem = writeDuet();
        KaraokeController.firstSingerName = "";
        KaraokeController.secondSingerName = "";
        const win = openPage();
        KaraokeController.load(duetItem, 20000);
        const block = named(win, "duetBlock");
        verify(block !== null);
        tryVerify(function() { return named(win, "duetBlock").visible; }, 5000);
        // The file's names are what the fields suggest; nothing is typed.
        compare(named(win, "firstSingerField").placeholderText, "Shantyman");
        compare(named(win, "secondSingerField").placeholderText, "Crew");
        compare(named(win, "firstSingerField").text, "");
        // Typing a name is the controller's name, for the run.
        const field = named(win, "firstSingerField");
        field.text = "Anna";
        field.editingFinished();
        compare(KaraokeController.firstSingerName, "Anna");
        compare(KaraokeController.firstSingerLabel, "Anna");
        // Not a karaoke stream that is playing, so there is no guide to say anything of.
        compare(named(win, "duetSummary").text,
                qsTr("The lines are marked for %1 and for %2.").arg("Anna").arg("Crew"));
        KaraokeController.firstSingerName = "";
        compare(named(win, "firstSingerField").text, "");
    }

    // --- the picture of a CD+G disc ----------------------------------------------

    // One 24-byte CD+G packet as a string of byte values: command 9, the instruction, two parity
    // bytes, sixteen data bytes, four parity bytes.
    function cdgPacket(instruction, data) {
        const bytes = new Array(24).fill(0);
        bytes[0] = 9;
        bytes[1] = instruction;
        for (let i = 0; i < data.length; ++i) {
            bytes[4 + i] = data[i];
        }
        return String.fromCharCode.apply(null, bytes);
    }

    // Colour 1 is red and colour 2 green; the picture is red from the first packets and green from
    // the packet at one second (300 packets in). Base64, for TestServices.writeBinaryFile().
    function cdgDisc() {
        const colours = new Array(16).fill(0);
        colours[2] = 0x3C;
        colours[4] = 0x03;
        colours[5] = 0x30;
        let disc = cdgPacket(30, colours) + cdgPacket(1, [1]);
        for (let i = 2; i < 300; ++i) {
            disc += cdgPacket(0, []);
        }
        disc += cdgPacket(1, [2]);
        return Qt.btoa(disc);
    }

    function test_aCdgFileBesideAnItemIsShownAsItsPictureAgainstThePosition() {
        const disc = TestServices.writeBinaryFile("disc.cdg", cdgDisc());
        verify(disc.length > 0, "the CD+G file could not be written");
        const view = newView();
        KaraokeController.load(disc.replace(/\.cdg$/, ".ac3"), 10000);
        compare(view.status, "picture");
        const picture = H.find(view, function(item) { return item.objectName === "lyricPicture"; });
        verify(picture !== null);
        tryVerify(function() { return picture.visible; }, 5000);
        verify(picture.ready);
        // No words are drawn, and there is nothing to say: the picture is the lyrics.
        const message = H.find(view, function(item) { return item.objectName === "lyricMessage"; });
        verify(!message.visible);
        const stage = H.find(view, function(item) { return item.objectName === "lyricStage"; });
        verify(!stage.visible);

        // The picture is drawn at the middle of the view in the colour of its packets: red before
        // the packet at one second, green after it, and back to red on a seek back. The view
        // is 900 by 400, so the 300 by 216 picture is drawn once over, centred, with black round it.
        view.positionMs = 500;
        waitForRendering(picture);
        let image = grabImage(picture);
        compare(image.red(450, 200), 255);
        compare(image.green(450, 200), 0);
        compare(image.red(20, 20), 0);
        // Drawn once over (the view fits it at 1x, not 1.85x), so the picture spans x 300 to 599:
        // red just inside it and black just outside.
        compare(image.red(310, 200), 255);
        compare(image.red(590, 200), 255);
        compare(image.red(250, 200), 0);
        compare(image.red(650, 200), 0);
        view.positionMs = 1100;
        waitForRendering(picture);
        image = grabImage(picture);
        compare(image.red(450, 200), 0);
        compare(image.green(450, 200), 255);

        // The delay shows it later, as it does the words: the position stands still at 1100 ms,
        // and 400 ms of delay makes it the picture of 700 ms, which is red.
        KaraokeController.delayMs = 400;
        waitForRendering(picture);
        image = grabImage(picture);
        compare(image.red(450, 200), 255);
        KaraokeController.delayMs = 0;
        waitForRendering(picture);
        image = grabImage(picture);
        compare(image.green(450, 200), 255);
        // And a seek back is a seek back.
        view.positionMs = 500;
        waitForRendering(picture);
        image = grabImage(picture);
        compare(image.red(450, 200), 255);
    }

    function test_theLyricsCardNamesTheCdgFileAndSaysThereIsNoTextToFollow() {
        const disc = TestServices.writeAc3Stream("disc_song.ac3", "karaoke-3/2");
        verify(disc.length > 0);
        verify(TestServices.writeBinaryFile("disc_song.cdg", cdgDisc()).length > 0);
        const win = openPage();
        HearthController.setLayoutText("5.1");
        tryVerify(function() { return HearthController.speakerLabels.length === 6; }, 10000);
        HearthController.addFiles([disc]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        HearthController.playItem(0);
        const view = named(win, "lyricsView");
        tryCompare(view, "status", "picture", 10000);
        compare(KaraokeController.fileName, "disc_song.cdg");
        tryVerify(function() { return named(win, "lyricsFile").text === "disc_song.cdg"; }, 5000);
        tryVerify(function() { return named(win, "lyricsNote").text.indexOf("CD+G disc") >= 0; }, 5000);
        const picture = H.find(view, function(item) { return item.objectName === "lyricPicture"; });
        verify(picture !== null);
        verify(picture.visible);
    }

    // A lyrics file and a CD+G disc both beside the item: the words are the default and the singer
    // chooses the picture, for this run of the app (the owner's answer to C12).
    function test_aDiscBesideALyricsFileIsAChoiceAndTheWordsAreTheDefault() {
        const lrc = TestServices.writeTextFile("both.lrc", lyrics());
        verify(lrc.length > 0);
        verify(TestServices.writeBinaryFile("both.cdg", cdgDisc()).length > 0);
        const view = newView();
        KaraokeController.load(lrc.replace(/\.lrc$/, ".ac3"), 10000);
        view.positionMs = 500;
        const picture = H.find(view, function(item) { return item.objectName === "lyricPicture"; });
        const stage = H.find(view, function(item) { return item.objectName === "lyricStage"; });
        verify(picture !== null && stage !== null);

        // The words, by default: the lyrics file's status, its stage shown and the picture not.
        compare(view.status, "timed");
        compare(view.showingPicture, false);
        verify(stage.visible);
        verify(!picture.visible);

        // The choice shows the disc instead, against the same position, and takes the words
        // off the screen; the status stays the lyrics file's, so nothing else loses them.
        KaraokeController.preferPicture = true;
        tryVerify(function() { return picture.visible; }, 5000);
        verify(!stage.visible);
        compare(view.status, "timed");
        tryVerify(function() { return picture.ready; }, 5000);
        waitForRendering(picture);
        let image = grabImage(picture);
        compare(image.red(450, 200), 255);
        compare(image.green(450, 200), 0);
        view.positionMs = 1100;
        waitForRendering(picture);
        image = grabImage(picture);
        compare(image.red(450, 200), 0);
        compare(image.green(450, 200), 255);

        // And back to the words.
        KaraokeController.preferPicture = false;
        tryVerify(function() { return stage.visible; }, 5000);
        verify(!picture.visible);
    }

    // The Karaoke page offers the choice only where there is one, names the file that is shown,
    // and the singer view's bar offers it too.
    function test_theLyricsCardOffersWordsOrPictureOnlyWhereBothAreBesideTheItem() {
        const both = TestServices.writeAc3Stream("both_song.ac3", "karaoke-3/2");
        verify(both.length > 0);
        verify(TestServices.writeTextFile("both_song.lrc", lyrics()).length > 0);
        verify(TestServices.writeBinaryFile("both_song.cdg", cdgDisc()).length > 0);
        const win = openPage();
        HearthController.setLayoutText("5.1");
        tryVerify(function() { return HearthController.speakerLabels.length === 6; }, 10000);
        HearthController.addFiles([both]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        HearthController.playItem(0);
        const view = named(win, "lyricsView");
        tryCompare(view, "status", "timed", 10000);
        const row = named(win, "lyricsShowRow");
        verify(row !== null);
        tryVerify(function() { return row.visible; }, 5000);
        compare(KaraokeController.preferPicture, false);
        tryVerify(function() { return named(win, "lyricsFile").text.indexOf("both_song.lrc") >= 0; }, 5000);

        // Choosing Picture is a click on its segment: the disc is shown, its file is named, and the
        // note says what it is and how to get the words back.
        mouseClick(named(named(win, "lyricsShowChoice"), "seg-picture"));
        compare(KaraokeController.preferPicture, true);
        const picture = H.find(view, function(item) { return item.objectName === "lyricPicture"; });
        tryVerify(function() { return picture.visible; }, 5000);
        tryVerify(function() { return named(win, "lyricsFile").text === "both_song.cdg"; }, 5000);
        tryVerify(function() { return named(win, "lyricsNote").text.indexOf("beside the lyrics") >= 0; }, 5000);
        // The row stays: it is how the words come back.
        verify(row.visible);
        mouseClick(named(named(win, "lyricsShowChoice"), "seg-words"));
        compare(KaraokeController.preferPicture, false);
        tryVerify(function() { return !picture.visible; }, 5000);
        tryVerify(function() { return named(win, "lyricsFile").text.indexOf("both_song.lrc") >= 0; }, 5000);
    }

    function test_theLyricsCardHasNoChoiceForLyricsAloneOrADiscAlone() {
        const win = openPage();
        const view = named(win, "lyricsView");
        play();
        tryCompare(view, "status", "timed", 10000);
        compare(named(win, "lyricsShowRow").visible, false);
        HearthController.stop();

        const disc = TestServices.writeAc3Stream("alone_song.ac3", "karaoke-3/2");
        verify(disc.length > 0);
        verify(TestServices.writeBinaryFile("alone_song.cdg", cdgDisc()).length > 0);
        HearthController.addFiles([disc]);
        tryVerify(function() { return HearthController.queue.length === 2; }, 10000);
        HearthController.playItem(1);
        tryCompare(view, "status", "picture", 10000);
        compare(named(win, "lyricsShowRow").visible, false);
    }

    // --- Settings ------------------------------------------------------------

    function test_settingsHasALyricDelayThatIsKeptAndCanBeReset() {
        const win = openPage();
        win.page = "settings";
        waitForRendering(win.contentItem);
        const slider = named(win, "settingsLyricDelay");
        verify(slider !== null, "no lyric delay control in Settings");
        compare(KaraokeController.delayMs, 0);
        slider.value = 300;
        slider.moved();
        compare(KaraokeController.delayMs, 300);
        compare(named(win, "settingsLyricDelayValue").text, qsTr("%1 ms").arg("+300"));
        // The control cannot be taken past what the controller allows.
        compare(slider.to, KaraokeController.maxDelayMs);
        compare(slider.from, -KaraokeController.maxDelayMs);
        mouseClick(named(win, "settingsLyricDelayReset"));
        compare(KaraokeController.delayMs, 0);
        compare(slider.value, 0);
    }

    // --- the singer view -------------------------------------------------------

    function test_f11OpensTheSingerViewFullScreenAndEscapeLeavesIt() {
        const win = openPage();
        win.requestActivate();
        const screen = findChild(win, "lyricScreen");
        verify(screen !== null);
        compare(screen.visible, false);
        TestServices.keyClick(win, Qt.Key_F11);
        tryCompare(screen, "visible", true, 5000);
        tryCompare(win, "visibility", Window.FullScreen, 5000);
        // It shows the lyrics, large, from the same controller.
        const view = named(screen.contentItem, "lyricScreenView");
        verify(view !== null);
        compare(view.large, true);
        TestServices.keyClick(win, Qt.Key_Escape);
        tryCompare(screen, "visible", false, 5000);
        tryVerify(function() { return win.visibility !== Window.FullScreen; }, 5000);
    }

    function test_theLyricsCardButtonOpensTheSingerView() {
        const win = openPage();
        const screen = findChild(win, "lyricScreen");
        mouseClick(named(win, "lyricsFullScreenButton"));
        tryCompare(screen, "visible", true, 5000);
        win.toggleLyricScreen();
        tryCompare(screen, "visible", false, 5000);
    }

    function test_theSingerViewChoosesVocalsAndPausesFromItsOwnBar() {
        const win = openPage();
        play();
        tryVerify(function() { return HearthController.currentMedia.programmes !== undefined; }, 10000);
        const screen = findChild(win, "lyricScreen");
        win.openLyricScreen();
        tryCompare(screen, "visible", true, 5000);
        const v1 = named(screen.contentItem, "lyricScreenVocals-v1");
        verify(v1 !== null);
        tryVerify(function() { return v1.visible; }, 5000);
        // The song has lyrics and no disc: there is no words-or-picture choice on the bar.
        compare(named(screen.contentItem, "lyricScreenShow").visible, false);
        mouseClick(v1);
        tryCompare(HearthController.decoderSettings, "karaoke", "capable", 10000);
        compare(HearthController.decoderSettings.karaokeVocals, "v1");
        tryCompare(v1, "selected", true, 5000);
        // Pause is on the bar; Play follows.
        const toggle = named(screen.contentItem, "lyricScreenPlayPause");
        mouseClick(toggle);
        tryCompare(HearthController, "state", "paused", 10000);
        mouseClick(toggle);
        tryCompare(HearthController, "state", "playing", 10000);
        win.toggleLyricScreen();
        tryCompare(screen, "visible", false, 5000);
        HearthController.setDecoderSettings({ karaoke: "aware", karaokeVocals: "both" });
    }

    // Presses item until done() holds. The bar can still be settling when it is first pressed,
    // and a press that lands on nothing is lost (a loaded machine lost the first one for the five
    // seconds the next line waited). A press that lands is the choice, and pressing the chosen one
    // again changes nothing, so the second press cannot undo the first.
    function pressUntil(item, done, message) {
        tryVerify(function() {
            if (!done()) {
                mouseClick(item);
            }
            return done();
        }, 10000, message);
    }

    // The same choice on the singer view's bar, where the mouse is nearer than the page.
    function test_theSingerViewBarChoosesWordsOrPictureWhereBothAreBesideTheItem() {
        const both = TestServices.writeAc3Stream("bar_song.ac3", "karaoke-3/2");
        verify(both.length > 0);
        verify(TestServices.writeTextFile("bar_song.lrc", lyrics()).length > 0);
        verify(TestServices.writeBinaryFile("bar_song.cdg", cdgDisc()).length > 0);
        const win = openPage();
        HearthController.setLayoutText("5.1");
        tryVerify(function() { return HearthController.speakerLabels.length === 6; }, 10000);
        HearthController.addFiles([both]);
        tryVerify(function() { return HearthController.queue.length === 1; }, 10000);
        HearthController.playItem(0);
        tryCompare(named(win, "lyricsView"), "status", "timed", 10000);
        const screen = findChild(win, "lyricScreen");
        win.openLyricScreen();
        tryCompare(screen, "visible", true, 5000);
        // Opened, not only visible: a click during the popup's enter transition can miss.
        tryCompare(screen, "opened", true, 10000);
        const choice = named(screen.contentItem, "lyricScreenShow");
        const words = named(screen.contentItem, "lyricScreenShow-words");
        const picture = named(screen.contentItem, "lyricScreenShow-picture");
        verify(choice !== null && words !== null && picture !== null);
        tryVerify(function() { return choice.visible; }, 5000);
        compare(words.selected, true);
        compare(picture.selected, false);
        const view = named(screen.contentItem, "lyricScreenView");
        compare(view.showingPicture, false);

        pressUntil(picture, function() { return KaraokeController.preferPicture === true; },
                   "the Picture choice never took");
        tryCompare(picture, "selected", true, 5000);
        compare(words.selected, false);
        tryCompare(view, "showingPicture", true, 5000);
        pressUntil(words, function() { return KaraokeController.preferPicture === false; },
                   "the Words choice never took");
        tryCompare(view, "showingPicture", false, 5000);
        win.toggleLyricScreen();
        tryCompare(screen, "visible", false, 5000);
    }
}
