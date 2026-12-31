package com.iclforge.shield

import android.content.Context
import android.hardware.input.InputManager
import android.media.midi.MidiDevice
import android.media.midi.MidiDeviceInfo
import android.media.midi.MidiManager
import android.media.midi.MidiOutputPort
import android.media.midi.MidiReceiver
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.InputDevice
import java.io.IOException

/**
 * The MIDI ports and game controllers that are connected, passed to the native library
 * (iclforge/audio/android_controls.hpp), which reads both as object positions.
 *
 * Android gives an app no device nodes, so this is the part that the library cannot do itself. It
 * tells the library what comes and goes, and passes on the MIDI bytes. [InputController] has the
 * events of the controllers, and passes on those.
 *
 * Every MIDI device is opened while the demo is on the screen, because only an open port has data.
 * USB and virtual devices are listed. A Bluetooth MIDI device is listed only when another app has
 * connected it, because connecting one needs permissions that this app does not ask for.
 */
class ControlInputs(private val context: Context) {

    /** One line of the settings panel: a device that can move the objects. */
    data class Source(val midi: Boolean, val id: String, val name: String)

    /** Called on the main thread when a device came or went. */
    var onChanged: (() -> Unit)? = null

    private class OpenMidi(val device: MidiDevice, val ports: List<Pair<MidiOutputPort, String>>)

    private val handler = Handler(Looper.getMainLooper())
    private var running = false

    private var midiManager: MidiManager? = null
    private val openMidi = HashMap<Int, OpenMidi>()

    private var inputManager: InputManager? = null
    private val controllerIds = HashMap<Int, String>()

    private val midiCallback = object : MidiManager.DeviceCallback() {
        override fun onDeviceAdded(info: MidiDeviceInfo) = openMidiDevice(info)
        override fun onDeviceRemoved(info: MidiDeviceInfo) = closeMidiDevice(info.id)
    }

    private val inputListener = object : InputManager.InputDeviceListener {
        override fun onInputDeviceAdded(deviceId: Int) = addController(deviceId)
        override fun onInputDeviceRemoved(deviceId: Int) = removeController(deviceId)
        override fun onInputDeviceChanged(deviceId: Int) {
            // The settings of a device changed, not the device. Only one that has become a
            // controller, or stopped being one, matters here.
            if (isController(InputDevice.getDevice(deviceId))) {
                addController(deviceId)
            } else {
                removeController(deviceId)
            }
        }
    }

    /** Call from Activity.onResume. */
    @Suppress("DEPRECATION") // the forms with a transport need API 33, and list the same devices
    fun start() {
        if (running) return
        running = true
        inputManager = context.getSystemService(Context.INPUT_SERVICE) as? InputManager
        inputManager?.registerInputDeviceListener(inputListener, handler)
        InputDevice.getDeviceIds().forEach { addController(it) }

        // Null on a device without android.software.midi.
        midiManager = context.getSystemService(Context.MIDI_SERVICE) as? MidiManager
        midiManager?.registerDeviceCallback(midiCallback, handler)
        midiManager?.devices?.forEach { openMidiDevice(it) }
    }

    /**
     * Call from Activity.onPause. A source that has one of the devices keeps its objects where they
     * are, and finds the device again after the next [start].
     */
    fun stop() {
        if (!running) return
        running = false
        inputManager?.unregisterInputDeviceListener(inputListener)
        midiManager?.unregisterDeviceCallback(midiCallback)
        controllerIds.keys.toList().forEach { removeController(it) }
        openMidi.keys.toList().forEach { closeMidiDevice(it) }
    }

    /** What is connected now, MIDI first. */
    fun sources(): List<Source> = listOf(true, false).flatMap { midi ->
        NativeBridge.nativeListControls(midi).toList().chunked(2)
            .map { (id, name) -> Source(midi, id, name) }
    }

    /** The library's id for a controller, or null for a device that is not one. */
    fun controllerId(deviceId: Int): String? = controllerIds[deviceId]

    private fun isController(device: InputDevice?): Boolean {
        val sources = device?.sources ?: return false
        return (sources and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
            (sources and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
    }

    private fun addController(deviceId: Int) {
        val device = InputDevice.getDevice(deviceId)
        if (device == null || !isController(device) || controllerIds.containsKey(deviceId)) return
        // The descriptor is the same when a controller connects again. The device id is not.
        val id = unused(device.descriptor, controllerIds.values)
        controllerIds[deviceId] = id
        NativeBridge.nativeAddControl(false, id, device.name)
        Log.i(TAG, "controller ${device.name} can move the objects")
        onChanged?.invoke()
    }

    private fun removeController(deviceId: Int) {
        val id = controllerIds.remove(deviceId) ?: return
        NativeBridge.nativeRemoveControl(false, id)
        onChanged?.invoke()
    }

    private fun openMidiDevice(info: MidiDeviceInfo) {
        if (info.outputPortCount == 0 || openMidi.containsKey(info.id)) return
        midiManager?.openDevice(info, { device -> onMidiOpened(info, device) }, handler)
    }

    private fun onMidiOpened(info: MidiDeviceInfo, device: MidiDevice?) {
        if (device == null) {
            Log.w(TAG, "MIDI device ${info.id} did not open")
            return
        }
        // It can open after stop(), or twice when the callback and the list both had it.
        if (!running || openMidi.containsKey(info.id)) {
            close(device)
            return
        }
        val base = midiName(info)
        val taken = openMidi.values.flatMap { open -> open.ports.map { it.second } }
        val ports = info.ports
            .filter { it.type == MidiDeviceInfo.PortInfo.TYPE_OUTPUT }
            .mapNotNull { portInfo ->
                val port = device.openOutputPort(portInfo.portNumber) ?: return@mapNotNull null
                val id = unused("${midiIdentity(info)}/${portInfo.portNumber}", taken)
                val name = listOf(base, portInfo.name.orEmpty())
                    .filter { it.isNotEmpty() }.distinct().joinToString(" ")
                NativeBridge.nativeAddControl(true, id, name)
                port.connect(object : MidiReceiver() {
                    override fun onSend(msg: ByteArray, offset: Int, count: Int, timestamp: Long) =
                        NativeBridge.nativeReceiveMidi(id, msg, offset, count)
                })
                Log.i(TAG, "MIDI input $name can move the objects")
                port to id
            }
        openMidi[info.id] = OpenMidi(device, ports)
        onChanged?.invoke()
    }

    private fun closeMidiDevice(deviceId: Int) {
        val open = openMidi.remove(deviceId) ?: return
        open.ports.forEach { (port, id) ->
            NativeBridge.nativeRemoveControl(true, id)
            close(port)
        }
        close(open.device)
        onChanged?.invoke()
    }

    private fun close(what: java.io.Closeable) {
        try {
            what.close()
        } catch (e: IOException) {
            Log.w(TAG, "closing a MIDI device failed", e)
        }
    }

    private fun midiName(info: MidiDeviceInfo): String =
        listOf(MidiDeviceInfo.PROPERTY_NAME, MidiDeviceInfo.PROPERTY_PRODUCT)
            .firstNotNullOfOrNull { info.properties.getString(it)?.ifEmpty { null } } ?: "MIDI"

    // What a device says of itself, which is the same when it connects again. MidiDeviceInfo.id is
    // a new number each time.
    private fun midiIdentity(info: MidiDeviceInfo): String = listOf(
        MidiDeviceInfo.PROPERTY_MANUFACTURER,
        MidiDeviceInfo.PROPERTY_PRODUCT,
        MidiDeviceInfo.PROPERTY_NAME,
        MidiDeviceInfo.PROPERTY_SERIAL_NUMBER,
    ).joinToString("/") { info.properties.getString(it).orEmpty() }

    // Two devices of one kind can say the same of themselves.
    private fun unused(id: String, taken: Collection<String>): String =
        generateSequence(1) { it + 1 }
            .map { if (it == 1) id else "$id#$it" }
            .first { it !in taken }

    private companion object {
        const val TAG = "ShieldAtmosDemo"
    }
}
