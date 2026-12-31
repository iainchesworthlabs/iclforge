import QtQuick
import QtTest

import ForgeGui

// The AC-4 page's layouts, substreams, presentations and signing, end to end. Each case writes a
// file from the page and runs the line the command bar echoes through this build's forge, beside
// copies of the sources; the two files must be the same bytes. A signature holds a nonce, so the
// signed stream is checked by `forge ac4-verify` instead.
TestCase {
    id: testCase
    name: "E2eAc4Substreams"
    when: windowShown

    Component {
        id: mainWindowComponent
        Main {}
    }

    property var win: null
    readonly property url folder: audioFixtures.folder()

    function at(name) {
        return folder + "/" + name;
    }

    function initTestCase() {
        if (!cliRunner.available()) {
            skip("this build has no forge to run the echoed line through");
        }
    }

    function cleanup() {
        while (EncoderController.sourceModel.length > 0) {
            EncoderController.removeSource(EncoderController.sourceModel.length - 1);
        }
        EncoderController.resetEncodeSettings();
        EncoderController.ac4Sign = false;
        EncoderController.codecIndex = 0;
        EncoderController.containerIndex = 0;
        EncoderController.bitrateKbps = 192;
    }

    function open(sources) {
        win = createTemporaryObject(mainWindowComponent, testCase);
        verify(win !== null);
        EncoderController.loadSourceFile(sources[0]);
        tryCompare(EncoderController, "sourceReady", true, 10000, EncoderController.status);
        EncoderController.codecIndex = 2;
        for (let i = 1; i < sources.length; i++) {
            EncoderController.addSourceFile(sources[i]);
        }
        compare(EncoderController.sourceModel.length, sources.length);
        win.tier = "expert";
        win.currentTab = "ac4";
    }

    function control(name) {
        let found = null;
        tryVerify(() => {
            found = findChild(win.contentItem, name);
            return found !== null;
        }, 5000, "no object called " + name);
        return found;
    }

    function type(name, text) {
        const field = control(name);
        field.Window.window.requestActivate();
        tryVerify(() => field.Window.window.active, 5000);
        field.forceActiveFocus();
        tryCompare(field, "activeFocus", true);
        field.selectAll();
        for (const c of text) {
            keyClick(c);
        }
        compare(field.text, text);
        keyClick(Qt.Key_Return);
    }

    function choose(name, index) {
        const box = control(name);
        box.currentIndex = index;
        box.activated(index);
    }

    function refused(words) {
        EncoderController.encodeTo(at("refused.ac4"));
        compare(EncoderController.busy, false);
        verify(EncoderController.status.indexOf(words) >= 0, EncoderController.status);
    }

    // Encodes on the page, runs the echoed line, and compares the two files.
    function encodeBothWays(suffix) {
        const line = win.cliLine;
        verify(audioFixtures.remove(at("page" + suffix)));
        verify(audioFixtures.remove(at("out" + suffix)));
        EncoderController.encodeTo(at("page" + suffix));
        tryCompare(EncoderController, "busy", false, 60000);
        verify(EncoderController.status.indexOf("Wrote ") === 0, EncoderController.status);
        compare(cliRunner.run(line, folder), 0, line);
        verify(cliRunner.sameBytes(at("page" + suffix), at("out" + suffix)), line);
        return line;
    }

    function test_layouts_data() {
        return [
            {tag: "5.1.4", channels: 10, tool: "", shape: "5.1.4", rate: 512},
            {tag: "7.1", channels: 8, tool: "7x-wide", shape: "7.1, 5/2/0", rate: 512},
            {tag: "7.1.4", channels: 12, tool: "back-pair", shape: "7.1.4", rate: 768},
            {tag: "9.1.4", channels: 14, tool: "nine-x-4", shape: "9.1.4", rate: 768}
        ];
    }

    function test_layouts(data) {
        open([audioFixtures.writeLayout("layout.wav", data.channels, 0.5)]);
        EncoderController.bitrateKbps = data.rate;
        if (data.tool.length > 0) {
            refused("allow experimental layouts");
            control("ac4ExperimentalLayouts").toggle();
            control("ac4ExperimentalLayouts").toggled();
            compare(EncoderController.ac4ExperimentalLayouts, true);
        }
        if (data.channels === 8) {
            choose("ac4SevenX", 1);
        }
        compare(EncoderController.channelShapeName, data.shape);
        compare(control("ac4HeightDownmix").enabled, data.channels === 10 || data.channels === 12);
        if (data.channels === 10) {
            choose("ac4HeightDownmix", 3);
            choose("ac4HeightGain", 3);
        }
        const line = encodeBothWays(".ac4");
        compare(line.indexOf("experimental=" + data.tool) > 0, data.tool.length > 0, line);
        compare(line.indexOf("height-downmix=front-and-surround height-gain=-3") > 0,
                data.channels === 10, line);
        compare(cliRunner.run("forge decode page.ac4 decoded.wav", folder), 0);
        for (let c = 0; c < data.channels; c++) {
            verify(audioFixtures.channelPeak(at("decoded.wav"), c) > 0.02, "channel " + c);
        }
    }

    function test_substreamsAndPresentations() {
        open([audioFixtures.writeLayout("music.wav", 6, 0.5),
              audioFixtures.writeTones("english talk.wav", 48000, 0.5, [1117]),
              audioFixtures.writeTones("described.wav", 48000, 0.5, [1531])]);
        EncoderController.bitrateKbps = 448;
        refused("need a presentation");
        choose("ac4SubstreamContent-1", 2);
        choose("ac4SubstreamContent-2", 5);
        choose("ac4SubstreamContent-3", 3);
        type("ac4SubstreamLanguage-2", "en-AU");
        // Not a language tag: the field goes back to what it had.
        type("ac4SubstreamLanguage-3", "en AU!");
        compare(control("ac4SubstreamLanguage-3").text, "");
        EncoderController.setAc4SubstreamBitrate(1, 64);
        for (let i = 0; i < 3; i++) {
            control("ac4AddPresentation").clicked();
            compare(EncoderController.ac4Presentations.length, i + 1);
        }
        choose("ac4PresentationConfig-1", 1);
        type("ac4PresentationSubstreams-1", "1,2");
        choose("ac4PresentationConfig-2", 3);
        type("ac4PresentationSubstreams-2", "1,2,3");
        type("ac4PresentationSubstreams-3", "1");
        type("ac4PresentationName-3", "Music only");
        type("ac4PresentationSubstreams-3", "1,x");
        compare(control("ac4PresentationSubstreams-3").text, "1");

        const line = encodeBothWays(".ac4");
        for (const token of ["substream1-content=music-and-effects",
                             "substream2=\"english talk.wav\"", "substream2-language=en-AU",
                             "substream2-bitrate=64", "presentation1=1,2 presentation1-config=0",
                             "presentation2=1,2,3 presentation2-config=3",
                             "presentation3=1 presentation3-name=\"Music only\""]) {
            verify(line.indexOf(token) > 0, token + " in " + line);
        }
        EncoderController.containerIndex = 3;
        encodeBothWays(".mp4");

        // The player lists the three.
        StreamPlayerController.openFile(at("page.ac4"));
        tryCompare(StreamPlayerController, "busy", false, 15000);
        compare(StreamPlayerController.error, "");
        compare(StreamPlayerController.presentationNames.length, 3);

        // Without its second source, what named it goes, and the third is the second.
        EncoderController.removeSource(1);
        compare(EncoderController.ac4Presentations.map(p => p.substreams).join(" "), "1 1,2 1");
        compare(EncoderController.ac4Substreams[1].contentIndex, 3);
    }

    function test_dialogueStemPayloadsAndGains() {
        open([audioFixtures.writeLayout("programme.wav", 6, 0.5),
              audioFixtures.writeTones("described.wav", 48000, 0.5, [1531])]);
        EncoderController.bitrateKbps = 448;
        control("ac4AddPresentation").clicked();
        choose("ac4PresentationConfig-1", 2);
        type("ac4PresentationSubstreams-1", "1,2");
        choose("ac4SubstreamContent-2", 3);

        // A method that follows a stem needs one, and the stem is the programme's in shape.
        choose("ac4DialogueMethod", 2);
        control("ac4DialogueCentre").toggle();
        control("ac4DialogueCentre").toggled();
        refused("measured from a dialogue stem");
        EncoderController.setAc4DialogueStem(
            audioFixtures.writeTones("mono talk.wav", 48000, 0.5, [900]));
        compare(control("ac4DialogueStemName").text, "mono talk.wav");
        refused("mono talk.wav has 1 channels");
        EncoderController.setAc4DialogueStem(at("no such stem.wav"));
        refused("could not be read");
        EncoderController.setAc4DialogueStem(audioFixtures.writeLayout("talk stem.wav", 6, 0.5));
        control("ac4DialogueCentre").toggle();
        control("ac4DialogueCentre").toggled();

        type("ac4SubstreamEmdf-1", "3:0a0b 9:");
        type("ac4SubstreamEmdf-2", "3:0a0");
        compare(control("ac4SubstreamEmdf-2").text, "");
        type("ac4PresentationGains-1", "0,-2.5");
        type("ac4PresentationMainGain-1", "-3");
        type("ac4PresentationMainCentreGain-1", "off");
        type("ac4PresentationMainFrontGain-1", "6");
        compare(control("ac4PresentationMainFrontGain-1").text, "");
        type("ac4PresentationMainFrontGain-1", "-6");
        type("ac4PresentationEmdf-1", "4:ff");

        const line = encodeBothWays(".ac4");
        for (const token of ["dialogue-stem=\"talk stem.wav\" dialogue-method=cross",
                             "substream1-emdf=3:0a0b substream1-emdf=9:",
                             "presentation1-gains=0,-2.5 presentation1-main-gain=-3",
                             "presentation1-main-centre-gain=off presentation1-main-front-gain=-6",
                             "presentation1-emdf=4:ff"]) {
            verify(line.indexOf(token) > 0, token + " in " + line);
        }

        // The stem is in the stream: without it the bytes are others.
        verify(audioFixtures.remove(at("other.ac4")));
        choose("ac4DialogueMethod", 0);
        control("ac4ClearDialogueStem").clicked();
        compare(control("ac4DialogueStemName").text, "No stem chosen");
        EncoderController.encodeTo(at("other.ac4"));
        tryCompare(EncoderController, "busy", false, 60000);
        verify(cliRunner.size(at("other.ac4")) > 0, EncoderController.status);
        verify(!cliRunner.sameBytes(at("page.ac4"), at("other.ac4")));

        // The gain of a source that goes away goes with it.
        EncoderController.removeSource(1);
        compare(EncoderController.ac4Presentations[0].gains, "0");
    }

    function test_sourcesOfDifferentLengthsAreRefused() {
        open([audioFixtures.writeTones("a.wav", 48000, 0.5, [440]),
              audioFixtures.writeTones("b.wav", 48000, 0.25, [660])]);
        EncoderController.addAc4Presentation();
        refused("not as long as the first source");
    }

    function test_theStreamIsSignedWithTheOperatorsKey() {
        verify(audioFixtures.writeSigningFiles());
        open([audioFixtures.writeTones("signed.wav", 48000, 0.5, [440, 660])]);
        control("ac4Sign").toggle();
        control("ac4Sign").toggled();
        refused("needs your private key");
        EncoderController.setAc4SignKey(at("signer.key"));
        refused("needs the certificates");
        EncoderController.setAc4SignChain(at("root.pem"));
        refused("cannot be signed");
        EncoderController.setAc4SignChain(at("chain.pem"));
        type("ac4SignPublisher", "123e4567-e89b-42d3-a456-426614174000");
        verify(win.cliLine.endsWith("sign-content content-key=signer.key content-chain=chain.pem "
                                    + "publisher-uuid=123e4567-e89b-42d3-a456-426614174000"),
               win.cliLine);
        EncoderController.encodeTo(at("signed.ac4"));
        tryCompare(EncoderController, "busy", false, 60000);
        verify(EncoderController.status.indexOf("signed by ") > 0, EncoderController.status);
        compare(cliRunner.run("forge ac4-verify signed.ac4 trust-anchor=root.pem", folder), 0);
        compare(cliRunner.run(win.cliLine, folder), 0);
        compare(cliRunner.run("forge ac4-verify out.ac4 trust-anchor=root.pem", folder), 0);

        EncoderController.containerIndex = 3;
        EncoderController.encodeTo(at("refused.mp4"));
        verify(EncoderController.status.indexOf("no place for a content signature") > 0,
               EncoderController.status);
        // A project keeps none of it.
        verify(EncoderController.ac4OptionTokens.join(" ").indexOf("content-") < 0);
    }
}
