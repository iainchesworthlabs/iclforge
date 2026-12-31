import QtQuick
import QtTest

import ForgeGui

// TrueHD from a capture device: a live session and a recording, run on ALSA's software devices as
// tst_live_ac4.qml's are. A take has to hold the very samples of the capture, which this build's
// own forge decodes. MAT bursts need an eight-channel HDMI device, which no software device
// stands in for, so passthrough stays off here.
TestCase {
    id: testCase
    name: "LiveTruehd"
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
        // What a TrueHD take does not read: a layout, a codec and a rate it could not have.
        EncoderController.codecIndex = 1;
        EncoderController.applyChannelPreset("7.1.4");
        EncoderController.bitrateKbps = 768;
        EncoderController.containerIndex = 0;
        EncoderController.takeTruehd = true;
    }

    function cleanup() {
        EncoderController.stopLiveSession();
        EncoderController.stopRecording();
        tryCompare(EncoderController, "liveActive", false, 10000);
        tryCompare(EncoderController, "recording", false, 10000);
        tryCompare(EncoderController, "busy", false, 10000);
        EncoderController.takeTruehd = false;
        EncoderController.atmosEnabled = false;
        EncoderController.containerIndex = 0;
        EncoderController.applyChannelPreset("5.1");
        EncoderController.codecIndex = 0;
        EncoderController.bitrateKbps = 448;
    }

    function takeUrl(name) {
        return folder + "/" + name;
    }

    function checkLossless(file, unwrap) {
        let stream = file;
        if (unwrap.length > 0) {
            stream = "unwrapped.thd";
            compare(cliRunner.run("forge " + unwrap + " " + file + " " + stream, folder), 0);
        }
        compare(cliRunner.run("forge decode " + stream + " decoded.wav", folder), 0);
        verify(audioFixtures.matchesCapture(takeUrl("decoded.wav")), file + " lost samples");
    }

    function containers() {
        return [
            {tag: "raw", container: 0, file: "take.thd", unwrap: ""},
            {tag: "Matroska", container: 1, file: "take.mkv", unwrap: "demux"},
            {tag: "S/PDIF", container: 2, file: "take.wav", unwrap: "unspdif"},
            {tag: "MPEG-TS", container: 5, file: "take.ts", unwrap: "demux"}
        ];
    }

    function test_aSessionKeepsTheSamplesOfTheDevice_data() {
        return containers();
    }

    function test_aSessionKeepsTheSamplesOfTheDevice(data) {
        EncoderController.containerIndex = data.container;
        EncoderController.startLiveSession(0, true, -1, true, takeUrl(data.file));
        compare(EncoderController.liveActive, true, EncoderController.status);
        compare(EncoderController.liveMonitoring, true);
        compare(EncoderController.liveTruehdChannels, 2);
        // The meters show the device's two channels and not the page's twelve.
        compare(EncoderController.liveLegShapeName, "2/0 stereo");
        compare(EncoderController.channelNames.length, 2);
        EncoderController.switchLiveLayout("5.1");
        verify(EncoderController.status.indexOf("no layout to change") > 0,
               EncoderController.status);
        tryVerify(() => (EncoderController.liveFramesEncoded > 60
                         && EncoderController.liveLatencyMeasured)
                        || !EncoderController.liveActive, 20000);
        compare(EncoderController.liveActive, true, EncoderController.status);
        // The monitor waits for the interval that the encoder fills.
        verify(EncoderController.liveLatencyMs > 106, EncoderController.liveLatencyMs);
        EncoderController.stopLiveSession();
        tryCompare(EncoderController, "liveActive", false, 20000);
        compare(EncoderController.liveTruehdChannels, 0);
        checkLossless(data.file, data.unwrap);
    }

    function test_recordKeepsTheSamplesOfTheDevice_data() {
        return containers();
    }

    function test_recordKeepsTheSamplesOfTheDevice(data) {
        EncoderController.containerIndex = data.container;
        EncoderController.startRecording(0, takeUrl(data.file));
        compare(EncoderController.recording, true, EncoderController.status);
        tryVerify(() => EncoderController.recordedSeconds > 2 || !EncoderController.recording,
                  20000);
        EncoderController.stopRecording();
        tryCompare(EncoderController, "busy", false, 20000);
        checkLossless(data.file, data.unwrap);
    }

    function test_aTakeRefusesWhatItCannotWrite() {
        const refused = (words) => {
            verify(EncoderController.takeTruehdRefusal.indexOf(words) >= 0);
            compare(findChild(win, "takeTruehdNote").text.indexOf(words) >= 0, true);
            EncoderController.startLiveSession(0, false, -1, true, takeUrl("refused"));
            compare(EncoderController.liveActive, false);
            verify(EncoderController.status.indexOf(words) >= 0, EncoderController.status);
            EncoderController.startRecording(0, takeUrl("refused"));
            compare(EncoderController.recording, false);
            verify(EncoderController.status.indexOf(words) >= 0, EncoderController.status);
        };
        EncoderController.containerIndex = 3;
        refused("no MP4 form");
        EncoderController.containerIndex = 4;
        refused("no MP4 form");
        EncoderController.containerIndex = 0;
        EncoderController.atmosEnabled = true;
        refused("not objects");
        EncoderController.atmosEnabled = false;
        compare(EncoderController.takeTruehdRefusal, "");
        compare(cliRunner.size(takeUrl("refused")), 0);
    }

    function test_theBoxChangesTheTakeAndNotAFilesEncode() {
        const box = findChild(win, "takeTruehdCheck");
        verify(box !== null);
        compare(box.checked, true);
        verify(win.planLine.indexOf("TrueHD") === 0, win.planLine);
        verify(win.planLine.endsWith(".thd"), win.planLine);
        compare(EncoderController.takeSuffix(), "thd");
        compare(EncoderController.outputSuffix(), "ec3");
        win.inputMode = "file";
        verify(win.planLine.endsWith(".ec3"), win.planLine);
        win.inputMode = "live";
        box.toggle();
        box.toggled();
        compare(EncoderController.takeTruehd, false);
        compare(EncoderController.takeSuffix(), "ec3");
        verify(win.cliLine.indexOf("truehd") < 0, win.cliLine);
    }

    // The command bar's line is `forge live`'s own, in each container.
    function test_theEchoedLineIsOneForgeLiveTakes_data() {
        return [
            {tag: "raw", container: 0, file: "out.thd", unwrap: "", token: ""},
            {tag: "MPEG-TS", container: 5, file: "out.ts", unwrap: "demux", token: " container=ts"}
        ];
    }

    function test_theEchoedLineIsOneForgeLiveTakes(data) {
        EncoderController.containerIndex = data.container;
        verify(win.cliLine.indexOf(" " + data.file + " 0 10 640 ") > 0, win.cliLine);
        verify(win.cliLine.endsWith(" channels" + data.token + " codec=truehd"), win.cliLine);
        compare(cliRunner.run(win.cliLine, folder), 0);
        checkLossless(data.file, data.unwrap);
    }
}
