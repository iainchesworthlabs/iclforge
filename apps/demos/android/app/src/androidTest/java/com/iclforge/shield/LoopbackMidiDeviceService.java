package com.iclforge.shield;

import android.media.midi.MidiDeviceService;
import android.media.midi.MidiReceiver;
import java.io.IOException;

/**
 * A MIDI device that sends on its output port what it gets on its input port.
 *
 * <p>Java, because it runs in the process of the test package. The Kotlin runtime is in the app's
 * package only.
 */
public class LoopbackMidiDeviceService extends MidiDeviceService {
    @Override
    public MidiReceiver[] onGetInputPortReceivers() {
        return new MidiReceiver[] {
            new MidiReceiver() {
                @Override
                public void onSend(byte[] msg, int offset, int count, long timestamp)
                        throws IOException {
                    getOutputPortReceivers()[0].send(msg, offset, count, timestamp);
                }
            }
        };
    }
}
