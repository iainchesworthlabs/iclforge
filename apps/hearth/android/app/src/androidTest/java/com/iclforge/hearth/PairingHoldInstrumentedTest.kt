package com.iclforge.hearth

import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

/**
 * The app is silent while "Allow pairing" has a pairing window open, and plays when it closes. The
 * app's own sink runs over models of the box's devices, so a stream takes the same path as a server's
 * from the outputs on: PCM, a coded stream handed to the receiver, and a coded stream decoded here.
 * It needs no HDMI route and no sound output.
 */
@RunWith(AndroidJUnit4::class)
class PairingHoldInstrumentedTest {
    @Test
    fun everyWayTheAppPlaysIsSilentWhileAPairingWindowIsOpen() {
        assertTrue("iclforge_hearth_jni did not load", NativeSink.available)
        val instrumentation = InstrumentationRegistry.getInstrumentation()
        val stream = instrumentation.context.assets.open("external-baseline/ac3-51-448/dee.ac3").use { it.readBytes() }
        val state = instrumentation.targetContext.cacheDir.resolve("pairing-hold").apply { deleteRecursively() }
        val line = Harness.playThroughPairing(stream, state.absolutePath)
        println("pairing hold: $line")
        val result = Harness.parse(line)
        assertEquals("the run did not complete: $line", "", result["error"])

        fun count(key: String): Long = result.getValue(key).toLong()
        for ((way, output) in listOf("pcm" to "pcm", "passthrough" to "passthrough", "decoded" to "pcm")) {
            assertEquals("$way took another output: $line", output, result["${way}_output"])
            for (part in listOf("open", "reopened")) {
                assertTrue("$way: the device was handed nothing, window $part: $line", count("${way}_${part}_units") > 0)
                assertEquals("$way: sound, window $part: $line", 0L, count("${way}_${part}_sound"))
            }
            assertTrue("$way: no sound with the window closed: $line", count("${way}_closed_sound") > 0)
        }
    }
}
