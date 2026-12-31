#include "iclforge/audio/audio_backend.hpp"

// ALSA: capture, passthrough, monitor playback and device events are real.
// capture.cpp reads from any ALSA PCM - including `default`, which on a
// desktop is PipeWire or PulseAudio -
// monitor.cpp plays ordinary PCM back through the same, and passthrough.cpp
// opens a card's S/PDIF or HDMI output directly with the IEC 60958 non-audio
// bit set. device_watcher.cpp hears of a card arriving or leaving from the
// kernel's own device nodes. None of the four carries a reason, because there
// is nothing to excuse.
//
// "Available" means the same thing here as it does on Windows: the library was
// built with a backend, not that this particular machine has hardware that
// will do it. Whether a given output can carry a bitstream is a per-device
// question, and enumerate_render_devices() is where it is answered - a machine
// with only an analog output enumerates it with supports_ac3_passthrough
// false. A machine with no sound card at all - a container, a CI runner -
// enumerates nothing and gets an empty list, not an error.

namespace iclforge::inline v1::audio {

const AudioBackend& audio_backend() {
    static constexpr AudioBackend kBackend{
        .capture = {.available = true, .reason = {}},
        .passthrough = {.available = true, .reason = {}},
        .monitor = {.available = true, .reason = {}},
        .spatial = {.available = false,
                   .reason = "this build has no spatial backend: "
                             "ISpatialAudioObjectRenderStream is a Windows-only API"},
        .process_loopback = {.available = false,
                             .reason = "per-process loopback capture needs a per-application tap "
                                       "this backend does not have. The PipeWire backend links "
                                       "a capture stream to one application node; Windows uses "
                                       "AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK; macOS has "
                                       "had Core Audio process taps since 14.2"},
        .device_watch = {.available = true, .reason = {}},
    };
    return kBackend;
}

}  // namespace iclforge::audio
