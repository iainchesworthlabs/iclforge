#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/audio/ring_buffer.hpp"

// Live audio capture. On Windows this is WASAPI in shared mode: either a
// real input endpoint (microphone, line in), a render endpoint opened in
// loopback mode, which captures whatever the machine is playing, or - roadmap
// UX11 - a process-loopback tap, which captures what one process (and its
// children) renders and nothing else, whichever endpoint it renders to.
//
// The capture thread only ever writes interleaved float samples into a
// RingBuffer; callers pull from that buffer at their own pace. Nothing on the
// capture side allocates, locks or blocks.

namespace iclforge::inline v1::audio {

enum class CaptureError : std::uint8_t {
    kNoBackend,          // built without a platform capture backend
    kComFailure,         // COM/WASAPI call failed
    kDeviceNotFound,
    kFormatUnsupported,  // endpoint delivers a format we cannot convert
    kAlreadyRunning,
    // start_process_loopback() only, where this machine or this call cannot
    // use a tap: Windows before 10 build 20348, macOS before 14.2, PipeWire
    // asked for kExcludeProcessTree (which it has no way to express), and
    // ALSA always - it has no per-application concept at all. The posix and
    // Android backends refuse with kNoBackend instead, having no capture
    // backend to refuse from.
    kProcessLoopbackUnavailable,
    // start_process_loopback() only: no process has that id, or, on PipeWire,
    // the process is playing nothing. Checked here
    // because the OS does not: a tap on an id nobody owns activates, starts,
    // and delivers zeros forever.
    kProcessNotFound,
};

[[nodiscard]] std::string_view describe(CaptureError error);

enum class DeviceKind : std::uint8_t {
    kInput,     // microphone, line in
    kLoopback,  // what the machine is playing (a render endpoint)
};

struct DeviceInfo {
    std::string id;    // endpoint id; stable across sessions
    std::string name;  // friendly name for a UI
    DeviceKind kind = DeviceKind::kInput;
    std::uint32_t sample_rate = 0;  // the endpoint's mixer rate
    std::uint16_t channels = 0;
    bool is_default = false;
};

// Every active input endpoint, plus every active render endpoint offered as
// a loopback source.
[[nodiscard]] std::expected<std::vector<DeviceInfo>, CaptureError> enumerate_devices();

// Whether start_process_loopback() can work on the machine this is running
// on - not the one it was built on. Three backends have a tap and each asks
// the machine a different question: Windows a build-number test (10.0.20348
// introduced the activation), macOS an OS version test (Core Audio's process
// tap arrived in 14.2), PipeWire whether a session is reachable right now.
// The ALSA, posix and Android backends have no per-application concept at all
// and answer a constant false.
// audio_backend().process_loopback says the same thing as a Capability.
[[nodiscard]] bool process_loopback_available();

enum class ProcessLoopbackMode : std::uint8_t {
    kIncludeProcessTree,  // only what this process and its children render
    kExcludeProcessTree,  // everything except this process and its children
};

// The shape a process-loopback tap delivers. There is no endpoint whose
// mixer format could be asked for - the tap is not a device - so the caller
// states what it wants and the audio engine converts to it. 48 kHz float
// stereo is the shape a live encoder wants; eight channels is granted too,
// and is how a surround-rendering application's tap reaches a bed intact.
//
// That is WASAPI's account of it, and it is the widest of the three. Core
// Audio has no converter behind a tap at all: its mixdown descriptions are
// mono and stereo, and a mixdown runs at the rate of the device it mixes down
// to rather than one the caller picks. So the macOS backend accepts channels
// of 1 or 2 and refuses anything else with kFormatUnsupported, and refuses a
// sample_rate its tap does not already deliver rather than resampling to it -
// which is how start_process_loopback()'s "at exactly `format`" below stays
// true there. See docs/platforms/macos.md, and
// libs/audio/src/backend/macos/capture.cpp's own header comment, for the rest
// of that platform's narrower contract.
//
// PipeWire takes 1, 2, 4, 6 or 8 channels in WAVEFORMATEXTENSIBLE's order, and
// refuses another count with kFormatUnsupported. Its tap is the process alone,
// not its children - each process with a stream is an application of its own
// there - and covers every stream it has, including one opened later.
struct ProcessLoopbackFormat {
    std::uint32_t sample_rate = 48000;
    std::uint16_t channels = 2;
};

struct CaptureStats {
    std::uint64_t frames_captured = 0;
    // Frames of silence synthesised to cover a loopback gap. A render
    // endpoint in loopback mode delivers nothing at all while the machine is
    // silent, so a continuous timeline has to be filled in. A process tap
    // behaves the same way while its process is quiet.
    std::uint64_t frames_silence_filled = 0;
    std::uint64_t frames_dropped = 0;  // ring buffer overruns (consumer too slow)
};

// When a packet of captured audio was captured. A score and
// a take both need to know where in the playback a voice was sung, and that is the capture time of
// its samples on the clock the playback position is read on, not the time a consumer got round to
// them.
//
// The time is in nanoseconds on std::chrono::steady_clock's clock (on Windows the performance
// counter the packet's own position is read from, in the same epoch), so a consumer compares it
// with a playback position it took from that clock. `frame` is counted from the first frame the
// capture put in buffer() since start(), silence fill included, so it indexes the same stream a
// consumer reads. capture_timeline.hpp turns a run of stamps into the time of any frame.
//
// A loopback packet's time is when the render endpoint will play it, which is a little after the
// packet arrives, not when it was "captured".
struct CaptureStamp {
    std::uint64_t frame = 0;
    std::int64_t time_ns = 0;
};

using StampRing = BasicRingBuffer<CaptureStamp>;

// What the platform told the capture about its own timing, in frames at sample_rate(), or 0 where
// it did not say. Not a promise about the path from a sound to the microphone: the device and its
// driver add delay this cannot see.
struct CaptureTiming {
    // How often a packet arrives.
    std::uint32_t period_frames = 0;
    // The size of the endpoint's buffer.
    std::uint32_t buffer_frames = 0;
};

struct CaptureOptions {
    std::size_t ring_capacity_samples = 1u << 18;
    // The packet period asked for, in frames at the endpoint's rate; 0 takes the device's default.
    // Where the platform has a smaller shared-mode period than its default, a smaller request is
    // given the nearest it offers. A platform that cannot honour the request takes its default, and
    // says what it did in timing().
    std::uint32_t period_frames = 0;
};

class Capture {
public:
    Capture();
    ~Capture();
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    // Opens `device_id` (empty selects the default endpoint of `kind`) and
    // starts the capture thread. Samples land in buffer(), interleaved, at
    // sample_rate() x channels().
    [[nodiscard]] std::expected<void, CaptureError> start(const std::string& device_id,
                                                          DeviceKind kind,
                                                          std::size_t ring_capacity_samples = 1u
                                                                                              << 18);

    // As above, with the options a microphone wants: a requested packet period. timing() says what
    // was given.
    [[nodiscard]] std::expected<void, CaptureError> start(const std::string& device_id,
                                                          DeviceKind kind,
                                                          const CaptureOptions& options);

    // WASAPI loopback tap. Taps what `process_id` (and, in kIncludeProcessTree
    // mode, its child processes) renders, whichever endpoint that is, and
    // starts the capture thread; samples land in buffer() at exactly
    // `format`. Refuses with kProcessLoopbackUnavailable where the platform
    // has no such tap (see process_loopback_available()), and with
    // kProcessNotFound when no process has that id.
    //
    // Two things the tap does NOT do, both found the hard way
    // (apps/crucible/spikes/README.md, S1): it does not survive the
    // process's audio session being muted - the tap sits after session
    // volume, so a muted session taps as silence - and it does not end when
    // the process does. A tap outlives its process delivering zeros, so a
    // caller that wants to know the process stopped playing has to watch
    // the audio session list, not this capture.
    [[nodiscard]] std::expected<void, CaptureError> start_process_loopback(
        std::uint32_t process_id,
        ProcessLoopbackMode mode = ProcessLoopbackMode::kIncludeProcessTree,
        ProcessLoopbackFormat format = {},
        std::size_t ring_capacity_samples = 1u << 18);

    void stop();

    [[nodiscard]] bool running() const;
    [[nodiscard]] std::uint32_t sample_rate() const;
    [[nodiscard]] std::uint16_t channels() const;
    [[nodiscard]] CaptureStats stats() const;

    // Valid while running; the consumer reads from here.
    [[nodiscard]] RingBuffer* buffer();

    // One stamp per packet, as above; the consumer drains them with read() and keeps what it wants
    // (a CaptureTimeline). Valid while running. Null on a platform that gives no capture times,
    // which is every one but Windows so far; a consumer then has no time for a frame and has to say
    // so.
    [[nodiscard]] StampRing* stamps() { return stamps_.get(); }

    // Valid from a successful start() until the next.
    [[nodiscard]] CaptureTiming timing() const { return timing_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    // Kept here and not in Impl so that a platform without stamps needs no code for them.
    std::unique_ptr<StampRing> stamps_;
    CaptureTiming timing_{};
    std::uint32_t requested_period_frames_ = 0;
};

inline std::expected<void, CaptureError> Capture::start(const std::string& device_id, DeviceKind kind,
                                                        const CaptureOptions& options) {
    requested_period_frames_ = options.period_frames;
    return start(device_id, kind, options.ring_capacity_samples);
}

}  // namespace iclforge::audio
