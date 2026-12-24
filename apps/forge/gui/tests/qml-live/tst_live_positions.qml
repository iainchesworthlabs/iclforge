import QtQuick
import QtTest

import ForgeGui

// The live room's position sources, on ALSA's software devices (../live_null.conf.in). A MIDI port
// or a controller needs hardware, so a session driven by one is tested below the GUI
// (libs/audio/tests/test_control_nodes_linux.cpp); here is what a session does with the choice.
TestCase {
    id: testCase
    name: "LivePositions"
    when: windowShown

    function init() {
        verify(audioFixtures.writeCapture(60, [440, 1000]));
        EncoderController.refreshCaptureDevices();
        verify(EncoderController.captureDevices.length > 0, "no capture device");
        EncoderController.addCaptureDevice(0);
        EncoderController.codecIndex = 1;
        EncoderController.containerIndex = 0;
        EncoderController.bitrateKbps = 384;
        EncoderController.atmosEnabled = true;
    }

    function cleanup() {
        EncoderController.stopLiveSession();
        tryCompare(EncoderController, "liveActive", false, 10000);
        EncoderController.livePositionScheme = "";
        EncoderController.atmosEnabled = false;
        EncoderController.codecIndex = 0;
    }

    function start(name) {
        EncoderController.startLiveSession(0, false, -1, true, audioFixtures.folder() + "/" + name);
    }

    function test_oscSessionListens() {
        EncoderController.livePositionScheme = "osc";
        EncoderController.liveOscPort = 39517;
        start("osc.ec3");
        compare(EncoderController.liveActive, true, EncoderController.status);
        compare(EncoderController.livePositionsActive, true);
        tryVerify(() => EncoderController.liveFramesEncoded > 30, 20000);
        compare(EncoderController.livePositionConnected, true);
        compare(EncoderController.livePositionObject, -1);
        EncoderController.stopLiveSession();
        tryCompare(EncoderController, "liveActive", false, 20000);
        compare(EncoderController.livePositionsActive, false);
    }

    function test_noDeviceRefusesTheSession_data() {
        return [
            {tag: "midi", words: "a MIDI input: no such device"},
            {tag: "gamepad", words: "a game controller: no such device"}
        ];
    }

    // The session is refused rather than run without its input: the file would hold another scene.
    function test_noDeviceRefusesTheSession(data) {
        EncoderController.livePositionScheme = data.tag;
        if (EncoderController.livePositionDevices.length > 0)
            skip("this machine has one");
        start(data.tag + ".ec3");
        compare(EncoderController.liveActive, false);
        verify(EncoderController.status.endsWith(data.words), EncoderController.status);
        compare(EncoderController.livePositionsActive, false);
    }
}
