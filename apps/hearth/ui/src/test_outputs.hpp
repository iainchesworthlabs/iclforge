#pragma once

#include <chrono>
#include <functional>
#include <memory>

#include "iclforge/audio/passthrough.hpp"
#include "bitstream_sink.hpp"
#include "output_selector.hpp"
#include "output_watch.hpp"
#include "pcm_sink.hpp"

// The outputs HearthController::start() and refreshOutputDevices() use in
// place of this machine's own, set only through
// HearthController::set_test_outputs() - the Qt Quick suites'
// qml_test_main.cpp, and the capture that plays to nothing (`hearth --sing`,
// silent_outputs.hpp), never a window a person runs. The same seam shape
// CrucibleController::set_test_services() gives the Crucible suites, for the
// same reason: a headless runner has no audio device to play into (no
// PipeWire daemon on a CI container, and a developer's own machine should
// not start sounding test tones), so a suite that wants to see the engine
// actually play - position advancing, meters moving, the output picker
// moving playback to another endpoint - hands the controller a fake device
// with a clock of its own, the way apps/hearth/engine/tests/test_engine.cpp's
// ClockedDevice stands in for one under iclforge-hearth-tests.
//
// Kept out of hearth_controller.hpp (which forward-declares it) for the
// reason that header gives for every iclforge::hearth type: pcm_sink.hpp reaches
// iclforge::render::OutputLayout, whose slots() collides with Qt's `slots` macro.

namespace iclforge::inline v1::hearth::ui {

struct TestOutputs {
    // Builds the engine's PCM sink - called once, from start().
    std::function<std::unique_ptr<iclforge::hearth::PcmSink>()> make_pcm;
    // Builds the engine's passthrough sink, in place of
    // make_passthrough_sink() - called once, from start(). Unset, the engine
    // is given none and decodes everything, whatever the endpoints say they
    // take.
    std::function<std::unique_ptr<iclforge::hearth::BitstreamSink>()> make_bitstream;
    // The render endpoints the engine's output decision reads
    // (EngineOutputs::endpoints), in place of device_endpoints().
    iclforge::hearth::EndpointSource endpoints;
    // What refreshOutputDevices() lists, in place of
    // iclforge::audio::enumerate_render_devices().
    std::function<decltype(iclforge::audio::enumerate_render_devices())()> enumerate;
    // What the watch on the outputs reads of one (OutputWatch::Sources::descriptor), in place of
    // iclforge::audio::read_sink_capabilities() and the platform's events. Unset, there is no
    // watch, and the outputs are read when the picker opens.
    std::function<iclforge::hearth::OutputWatch::Descriptor(const std::string& id)> descriptor;
    // How long play waits after start() for a kept network group to be ready
    // (HearthController::waitingForGroup()), in place of the window's own time.
    // None by default: the item is refused at once.
    std::chrono::milliseconds group_wait{0};
};

}  // namespace iclforge::hearth::ui
