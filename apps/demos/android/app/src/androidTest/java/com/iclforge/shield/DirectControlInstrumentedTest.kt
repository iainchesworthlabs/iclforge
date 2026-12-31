package com.iclforge.shield

import android.content.Context
import android.content.pm.PackageManager
import android.media.midi.MidiDevice
import android.media.midi.MidiManager
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.After
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import org.junit.runner.RunWith
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

/**
 * MIDI and game controllers from Android to the library. What a message does to an object has its
 * tests on the desktop (libs/audio/tests/android_control/), because no object moves here without a
 * receiver: these are about the way there, from MidiManager and from the events of an Activity.
 */
@RunWith(AndroidJUnit4::class)
class DirectControlInstrumentedTest {

    private val instrumentation = InstrumentationRegistry.getInstrumentation()

    @After
    fun stopDirectControl() {
        NativeBridge.nativeStopDirectControl()
        NativeBridge.nativeRemoveControl(true, ID)
        NativeBridge.nativeRemoveControl(false, ID)
    }

    private fun waitFor(what: String, limitMs: Long = 10_000, condition: () -> Boolean) {
        val deadline = SystemClock.elapsedRealtime() + limitMs
        while (!condition()) {
            assertTrue("timed out: $what", SystemClock.elapsedRealtime() < deadline)
            SystemClock.sleep(10)
        }
    }

    private fun state(): IntArray = NativeBridge.nativeGetDirectControlState()

    @Test
    fun aDeviceIsListedUntilItIsRemoved() {
        NativeBridge.nativeAddControl(true, ID, "Faders é 🎚")
        NativeBridge.nativeAddControl(false, ID, "Pad")
        assertArrayEquals(arrayOf(ID, "Faders é 🎚"), NativeBridge.nativeListControls(true))
        assertTrue(NativeBridge.nativeListControls(false).toList().containsAll(listOf(ID, "Pad")))
        NativeBridge.nativeRemoveControl(true, ID)
        assertEquals(0, NativeBridge.nativeListControls(true).size)
    }

    @Test
    fun aSourceNeedsItsDevice() {
        assertFalse(NativeBridge.nativeStartDirectControl(true, "nothing"))
        assertEquals(0, state().size)
        NativeBridge.nativeAddControl(true, ID, "Faders")
        assertTrue(NativeBridge.nativeStartDirectControl(true, ID))
        assertArrayEquals(intArrayOf(1, -1, 0, 0), state())
        // Again, with the device in use by the source that this replaces.
        assertTrue(NativeBridge.nativeStartDirectControl(true, ID))
        NativeBridge.nativeRemoveControl(true, ID)
        waitFor("the source sees that the device went") { state()[0] == 0 }
        NativeBridge.nativeStopDirectControl()
        assertEquals(0, state().size)
    }

    @Test
    fun onlyTheBytesInTheRangeAreRead() {
        NativeBridge.nativeAddControl(true, ID, "Faders")
        assertTrue(NativeBridge.nativeStartDirectControl(true, ID))
        val bytes = byteArrayOf(0x7F, 0xB0.toByte(), 16, 64, 0x7F)
        NativeBridge.nativeReceiveMidi(ID, bytes, 3, 9)
        NativeBridge.nativeReceiveMidi(ID, bytes, -1, 2)
        NativeBridge.nativeReceiveMidi(ID, bytes, 1, 3)
        waitFor("one control change") { state()[2] == 1 }
        assertEquals(0, state()[3])
    }

    @Test
    fun aControllerWithDirectControlGoesToTheLibrary() {
        NativeBridge.nativeAddControl(false, ID, "Pad")
        assertTrue(NativeBridge.nativeStartDirectControl(false, ID))
        waitFor("the first read") { state()[1] == 0 }
        instrumentation.runOnMainSync {
            val input = InputController()
            input.controllerId = { deviceId -> if (deviceId == DEVICE) ID else null }
            // Without direct control, B changes the scene. That is not a press for the library.
            val scene = NativeBridge.nativeGetScene()
            assertTrue(input.onKeyDown(KeyEvent.KEYCODE_BUTTON_B, key(KeyEvent.KEYCODE_BUTTON_B)))
            assertFalse(NativeBridge.nativeGetScene() == scene)
            NativeBridge.nativeSetScene(scene)

            input.directControllerId = ID
            assertTrue(input.onKeyDown(KeyEvent.KEYCODE_BUTTON_R1, key(KeyEvent.KEYCODE_BUTTON_R1)))
            assertTrue(
                input.onKeyDown(KeyEvent.KEYCODE_BUTTON_R1, key(KeyEvent.KEYCODE_BUTTON_R1, repeat = 1)),
            )
        }
        waitFor("the next object") { state()[1] == 1 }
        SystemClock.sleep(50)
        assertEquals("a held button is one press", 1, state()[1])

        val before = state()[2]
        instrumentation.runOnMainSync {
            val input = InputController()
            input.controllerId = { deviceId -> if (deviceId == DEVICE) ID else null }
            input.directControllerId = ID
            assertTrue(input.onGenericMotionEvent(sticks(1f)))
        }
        waitFor("steps of a pushed stick") { state()[2] > before }
        instrumentation.runOnMainSync {
            val input = InputController()
            input.directControllerId = ID
            input.clearMovement()
        }
        SystemClock.sleep(100)
        val still = state()[2]
        SystemClock.sleep(100)
        assertEquals("no movement after the window lost the focus", still, state()[2])
    }

    private fun key(code: Int, repeat: Int = 0): KeyEvent {
        val now = SystemClock.uptimeMillis()
        return KeyEvent(now, now, KeyEvent.ACTION_DOWN, code, repeat, 0, DEVICE, 0, 0,
            InputDevice.SOURCE_GAMEPAD)
    }

    private fun sticks(x: Float): MotionEvent {
        val now = SystemClock.uptimeMillis()
        val properties = arrayOf(MotionEvent.PointerProperties().apply { id = 0 })
        val coords = arrayOf(
            MotionEvent.PointerCoords().apply { setAxisValue(MotionEvent.AXIS_X, x) },
        )
        return MotionEvent.obtain(now, now, MotionEvent.ACTION_MOVE, 1, properties, coords, 0, 0,
            1f, 1f, DEVICE, 0, InputDevice.SOURCE_JOYSTICK, 0)
    }

    /**
     * The whole way: a device that the MIDI service lists, opened by [ControlInputs], sends a
     * control change that a source counts, before and after the demo was off the screen.
     */
    @Test
    @Suppress("DEPRECATION")
    fun midiReachesTheLibraryThroughTheMidiService() {
        val context = instrumentation.targetContext
        assumeTrue(context.packageManager.hasSystemFeature(PackageManager.FEATURE_MIDI))
        val manager = context.getSystemService(Context.MIDI_SERVICE) as MidiManager
        val handler = Handler(Looper.getMainLooper())
        val inputs = ControlInputs(context)
        val opened = CountDownLatch(1)
        var sender: MidiDevice? = null
        try {
            instrumentation.runOnMainSync { inputs.start() }
            // The MIDI service adds the device some time after the installation of this package,
            // which a slow emulator makes long.
            waitFor("the device is listed", 90_000) {
                inputs.sources().any { it.midi && PRODUCT in it.id }
            }
            val source = inputs.sources().first { it.midi && PRODUCT in it.id }
            assertTrue(source.name, source.name.contains("Test faders") || PRODUCT in source.name)
            assertTrue(NativeBridge.nativeStartDirectControl(true, source.id))

            val info = manager.devices.first { it.properties.getString("product") == PRODUCT }
            manager.openDevice(info, { sender = it; opened.countDown() }, handler)
            assertTrue(opened.await(10, TimeUnit.SECONDS))
            val port = sender!!.openInputPort(0)
            assertNotNull(port)
            val message = byteArrayOf(0xB0.toByte(), 16, 100)
            port.send(message, 0, message.size)
            waitFor("the control change") { state()[2] == 1 }
            assertEquals(0, state()[3])

            instrumentation.runOnMainSync { inputs.stop() }
            assertFalse(inputs.sources().any { it.midi })
            waitFor("the source sees that the device went") { state()[0] == 0 }
            instrumentation.runOnMainSync { inputs.start() }
            waitFor("the source has the device again") { state()[0] == 1 }
            port.send(message, 0, message.size)
            waitFor("the second control change") { state()[2] == 2 }
            port.close()
        } finally {
            instrumentation.runOnMainSync { inputs.stop() }
            sender?.close()
        }
    }

    private companion object {
        const val ID = "test"
        const val DEVICE = 77
        const val PRODUCT = "Loopback"
    }
}
