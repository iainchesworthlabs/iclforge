import QtQuick
import QtTest

import ForgeGui

// AC-4 from a capture device: a live session and a recording, run on ALSA's software devices
// (../live_null.conf.in), where the default capture replays the tones each test writes. What a
// take holds is read back by this build's own forge. A receiver leg needs a card's IEC 958
// device, which no software device stands in for, so passthrough stays off here.
TestCase {
    id: testCase
    name: "LiveAc4"
    when: windowShown

    Component {
        id: mainWindowComponent
        Main {}
    }

    property var win: null
    readonly property url folder: audioFixtures.folder()

    function init() {
        verify(audioFixtures.writeCapture(60, [440, 1000]));
        EncoderController.refreshCaptureDevices();
        verify(EncoderController.captureDevices.length > 0, "no capture device");
        EncoderController.addCaptureDevice(0);
        win = createTemporaryObject(mainWindowComponent, testCase);
        verify(win !== null);
        win.inputMode = "live";
        EncoderController.codecIndex = 2;
        EncoderController.applyChannelPreset("stereo");
        EncoderController.containerIndex = 0;
        EncoderController.bitrateKbps = 128;
        EncoderController.ac4Dialnorm = 31;
        EncoderController.ac4DrcIndex = 0;
        EncoderController.ac4MeasureDialnorm = false;
        EncoderController.ac4Crc = true;
    }

    function cleanup() {
        EncoderController.stopLiveSession();
        EncoderController.stopRecording();
        tryCompare(EncoderController, "liveActive", false, 10000);
        tryCompare(EncoderController, "recording", false, 10000);
        EncoderController.atmosEnabled = false;
        EncoderController.ac4MeasureDialnorm = false;
        EncoderController.codecIndex = 0;
    }

    function takeUrl(name) {
        return folder + "/" + name;
    }

    function runLive(name, monitor) {
        EncoderController.startLiveSession(0, monitor, -1, true, takeUrl(name));
        compare(EncoderController.liveActive, true, EncoderController.status);
        tryVerify(() => EncoderController.liveFramesEncoded > 60 || !EncoderController.liveActive,
                  20000);
        compare(EncoderController.liveActive, true, EncoderController.status);
        EncoderController.stopLiveSession();
        tryCompare(EncoderController, "liveActive", false, 20000);
    }

    // Decodes a raw AC-4 file with forge and holds both channels to the captured tones' level.
    // A take can stop on the crest of a tone, and the codec overshoots that edge: 0.144 for these
    // tones of 0.1. The upper limit leaves room for it and is still below twice the level.
    function checkDecodes(name) {
        compare(cliRunner.run("forge decode " + name + " decoded.wav", folder), 0);
        for (let c = 0; c < 2; c++) {
            const peak = audioFixtures.channelPeak(takeUrl("decoded.wav"), c);
            verify(peak > 0.08 && peak < 0.17, "channel " + c + " peaks at " + peak);
        }
    }

    function test_liveSessionWritesAnAc4StreamAndMonitorsIt() {
        runLive("live.ac4", true);
        checkDecodes("live.ac4");
    }

    function test_liveSessionWritesEachContainer_data() {
        return [
            {tag: "S/PDIF", container: 2, file: "live.wav", unwrap: "unspdif"},
            {tag: "MPEG-TS", container: 5, file: "live.ts", unwrap: "demux"}
        ];
    }

    function test_liveSessionWritesEachContainer(data) {
        EncoderController.containerIndex = data.container;
        runLive(data.file, false);
        compare(cliRunner.run("forge " + data.unwrap + " " + data.file + " unwrapped.ac4", folder),
                0);
        checkDecodes("unwrapped.ac4");
    }

    function test_liveSessionWritesACmafFolder() {
        EncoderController.containerIndex = 4;
        runLive("live_fmp4", false);
        verify(cliRunner.size(takeUrl("live_fmp4/init.mp4")) > 0);
        verify(cliRunner.size(takeUrl("live_fmp4/segment1.m4s")) > 0);
    }

    function test_recordingWritesAc4_data() {
        return [
            {tag: "elementary", container: 0, file: "take.ac4", unwrap: ""},
            {tag: "MP4", container: 3, file: "take.mp4", unwrap: "demux"},
            {tag: "MPEG-TS", container: 5, file: "take.ts", unwrap: "demux"}
        ];
    }

    function test_recordingWritesAc4(data) {
        EncoderController.containerIndex = data.container;
        EncoderController.startRecording(0, takeUrl(data.file));
        compare(EncoderController.recording, true, EncoderController.status);
        tryVerify(() => EncoderController.recordedSeconds > 2 || !EncoderController.recording,
                  20000);
        EncoderController.stopRecording();
        tryCompare(EncoderController, "busy", false, 20000);
        if (data.unwrap.length > 0) {
            compare(cliRunner.run("forge " + data.unwrap + " " + data.file + " unwrapped.ac4",
                                  folder), 0);
            checkDecodes("unwrapped.ac4");
        } else {
            checkDecodes(data.file);
        }
    }

    function test_aTakeRefusesWhatItCannotWrite() {
        const refused = (words) => {
            EncoderController.startLiveSession(0, false, -1, true, takeUrl("refused.ac4"));
            compare(EncoderController.liveActive, false);
            verify(EncoderController.status.indexOf(words) >= 0, EncoderController.status);
        };
        EncoderController.containerIndex = 1;
        refused("Matroska registers no AC-4 codec ID");
        EncoderController.containerIndex = 3;
        refused("fragmented MP4");
        EncoderController.containerIndex = 0;
        EncoderController.ac4MeasureDialnorm = true;
        refused("a measured dialnorm");
        EncoderController.ac4MeasureDialnorm = false;
        EncoderController.ac4Crc = false;
        refused("without a CRC");
        EncoderController.ac4Crc = true;
        EncoderController.atmosEnabled = true;
        refused("written as E-AC-3");
    }

    // The command bar's line is `forge live`'s own: run on the same device, it writes a stream
    // that decodes to the same level.
    function test_theEchoedLineIsOneForgeLiveTakes() {
        EncoderController.ac4Dialnorm = 27;
        EncoderController.ac4DrcIndex = 3;
        verify(win.cliLine.indexOf("codec=ac4") > 0, win.cliLine);
        verify(win.cliLine.indexOf("dialnorm=27 drc=music-standard") > 0, win.cliLine);
        verify(win.cliLine.indexOf(" out.ac4 0 10 128 ") > 0, win.cliLine);
        compare(cliRunner.run(win.cliLine, folder), 0);
        checkDecodes("out.ac4");
    }
}
