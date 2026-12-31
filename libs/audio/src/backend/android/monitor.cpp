#include "iclforge/audio/monitor.hpp"

// The Android monitor backend. CMake compiles this directory's monitor.cpp
// on Android and another platform directory's everywhere else, so there is
// no #ifdef - the file's path is what says "Android".
//
// This is genuine AAudio (the NDK's native audio API, <aaudio/AAudio.h>) -
// shared-mode float PCM playback needs nothing from Java, unlike
// passthrough.cpp in this same directory. See audio_backend.cpp for why
// that split exists.

#include <aaudio/AAudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <thread>
#include <vector>

#include "iclforge/audio/output_gain.hpp"
#include "iclforge/audio/playback_counter.hpp"
#include "iclforge/audio/ring_buffer.hpp"

namespace iclforge::inline v1::audio {

namespace {

// Frames pulled from the queue per AAudioStream_write() call. An arbitrary
// chunk size (~10ms @ 48kHz), not a driver requirement - AAudio's blocking
// write accepts any frame count and simply blocks until it is consumed or
// the timeout below elapses.
constexpr std::int32_t kFramesPerWrite = 480;
constexpr std::int64_t kWriteTimeoutNanos = 20'000'000;  // 20ms

// The clock AAudio is asked to give its timestamps by.
std::int64_t monotonic_now_ns() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (static_cast<std::int64_t>(now.tv_sec) * 1'000'000'000) + now.tv_nsec;
}

// How long to give AAudio to reach the state a pause or flush asked for.
// Every transition here is asynchronous - requestPause() returns while the
// stream is still PAUSING - and requestFlush() is only legal once the stream
// has actually reached PAUSED, so the worker has to wait for each one.
constexpr std::int64_t kStateChangeTimeoutNanos = 200'000'000;  // 200ms

// waitForStateChange() returns as soon as the stream is no longer in the
// transient state the request put it in, and reports where it ended up; a
// stream already at the destination returns immediately, so repeating a
// request is harmless. Each of these returns whether it got there.
bool pause_stream(AAudioStream* stream) {
    if (AAudioStream_requestPause(stream) != AAUDIO_OK) {
        return false;
    }
    aaudio_stream_state_t state = AAUDIO_STREAM_STATE_UNKNOWN;
    AAudioStream_waitForStateChange(stream, AAUDIO_STREAM_STATE_PAUSING, &state,
                                    kStateChangeTimeoutNanos);
    return state == AAUDIO_STREAM_STATE_PAUSED;
}

bool flush_stream(AAudioStream* stream) {
    if (AAudioStream_requestFlush(stream) != AAUDIO_OK) {
        return false;
    }
    aaudio_stream_state_t state = AAUDIO_STREAM_STATE_UNKNOWN;
    AAudioStream_waitForStateChange(stream, AAUDIO_STREAM_STATE_FLUSHING, &state,
                                    kStateChangeTimeoutNanos);
    return state == AAUDIO_STREAM_STATE_FLUSHED;
}

bool start_stream(AAudioStream* stream) {
    if (AAudioStream_requestStart(stream) != AAUDIO_OK) {
        return false;
    }
    aaudio_stream_state_t state = AAUDIO_STREAM_STATE_UNKNOWN;
    AAudioStream_waitForStateChange(stream, AAUDIO_STREAM_STATE_STARTING, &state,
                                    kStateChangeTimeoutNanos);
    return state == AAUDIO_STREAM_STATE_STARTED;
}

// Whether the stream has been cut off from its device - its route gone,
// headphones pulled - which AAudio reports once and no retry mends. Nothing
// is written while the stream is paused or will not start, so no write fails
// to say so; this asks instead. A wait of no time at all brings the stream's
// own idea of its state up to date with the service's before it is read, and
// its result can be the disconnection itself.
bool disconnected(AAudioStream* stream) {
    aaudio_stream_state_t state = AAUDIO_STREAM_STATE_UNKNOWN;
    const aaudio_result_t result =
        AAudioStream_waitForStateChange(stream, AAUDIO_STREAM_STATE_UNKNOWN, &state, 0);
    return result == AAUDIO_ERROR_DISCONNECTED || state == AAUDIO_STREAM_STATE_DISCONNECTED;
}

}  // namespace

std::string_view describe(MonitorError error) {
    switch (error) {
        case MonitorError::kNoBackend: return "no monitor backend on this platform";
        case MonitorError::kComFailure: return "an AAudio call failed";
        case MonitorError::kDeviceNotFound: return "AAudio could not open an output stream";
        case MonitorError::kFormatRejected:
            return "AAudio refused this sample rate or channel count";
        case MonitorError::kAlreadyRunning: return "monitor playback is already running";
        case MonitorError::kNotRunning: return "monitor playback is not running";
    }
    return "unknown monitor error";
}

struct MonitorSink::Impl {
    AAudioStream* stream = nullptr;
    std::unique_ptr<RingBuffer> queue;
    OutputGain gain;
    // std::thread + a manual stop flag, not std::jthread/std::stop_token:
    // NDK r26's bundled libc++ does not implement <stop_token> at all (see
    // docs/platforms/android.md) - the Windows/ALSA backends use jthread
    // because their libstdc++/MSVC STL both have it, but that is not
    // universal yet.
    std::thread worker;
    std::atomic_bool worker_stop_requested{false};
    // Raised by start(). Lowered by stop(), or by the worker itself when the
    // stream is cut off from its device (see the end of its loop).
    std::atomic_bool running{false};
    std::atomic<std::uint64_t> submitted{0};
    std::atomic<std::uint64_t> rendered{0};
    std::atomic<std::uint64_t> underruns{0};
    std::uint16_t channels = 0;
    // What the worker last saw of the stream's own counters, for position().
    // Only the worker calls AAudio - a stream is explicitly not thread-safe -
    // so a position() on the caller's thread reads the counter instead.
    TimedPlaybackCounter counter;
    // Frame counters survive a flush ("not reset by a flush; they may be
    // advanced", AAudio.h), so position() counting from the last flush needs
    // a baseline of its own rather than the raw counter.
    std::atomic<std::int64_t> frame_baseline{0};
    // Set by pause()/resume() and flush(); acted on by the worker, which owns
    // the stream and the queue's read side. `flushes` counts the flushes it
    // has completed, which is what flush() waits for, and `flush_mark` is how
    // far the queue had been written when the flush was asked for: what it
    // drops.
    std::atomic_bool paused{false};
    std::atomic_bool flushing{false};
    std::atomic<std::uint64_t> flushes{0};
    std::atomic<std::size_t> flush_mark{0};
};

MonitorSink::MonitorSink() : impl_(std::make_unique<Impl>()) {}

MonitorSink::~MonitorSink() {
    stop();
}

bool MonitorSink::running() const {
    return impl_->running.load(std::memory_order_acquire);
}

MonitorStats MonitorSink::stats() const {
    return {.frames_submitted = impl_->submitted.load(std::memory_order_relaxed),
            .frames_rendered = impl_->rendered.load(std::memory_order_relaxed),
            .underruns = impl_->underruns.load(std::memory_order_relaxed)};
}

std::optional<MonitorPosition> MonitorSink::position() const {
    if (!running() || !impl_->queue || impl_->channels == 0) {
        return std::nullopt;
    }
    const std::uint64_t queued_here = impl_->queue->available() / impl_->channels;
    // AAudio publishes no output-latency figure of its own, and none is
    // missing from the figures the counter holds: the played count comes from
    // the stream's presentation timestamp, which already counts the path to
    // the speaker. 0 latency here says there is nothing further to add, the
    // same value the field takes wherever a platform cannot say.
    return impl_->counter.position(queued_here, monotonic_now_ns());
}

void MonitorSink::flush() {
    if (!running()) {
        return;
    }
    // The worker owns the stream and the queue's read side, so it does the
    // work and this waits for it - long enough for a pause, a flush and the
    // state changes between them, and giving up after that rather than
    // blocking a caller on a stream that has stopped answering.
    const std::uint64_t done = impl_->flushes.load(std::memory_order_acquire);
    impl_->flush_mark.store(impl_->queue->write_mark(), std::memory_order_release);
    impl_->flushing.store(true, std::memory_order_release);
    for (int waited = 0; waited < 600; ++waited) {
        if (impl_->flushes.load(std::memory_order_acquire) != done || !running()) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // The worker did not get to it - a stream whose state transitions are not
    // settling. The flush is left for the worker to make when it next gets
    // there. It drops only what was queued before the mark, so audio
    // submitted after this call returned is kept. A disconnected stream has
    // ended the worker instead, which lowered `running` and ended the wait at
    // once.
}

std::expected<void, MonitorError> MonitorSink::pause() {
    if (!running()) {
        return std::unexpected(MonitorError::kNotRunning);
    }
    impl_->paused.store(true, std::memory_order_release);
    return {};
}

std::expected<void, MonitorError> MonitorSink::resume() {
    if (!running()) {
        return std::unexpected(MonitorError::kNotRunning);
    }
    impl_->paused.store(false, std::memory_order_release);
    return {};
}

bool MonitorSink::paused() const {
    // A pause is a property of a running stream, so one cut off from its
    // device is not paused either.
    return running() && impl_->paused.load(std::memory_order_acquire);
}

void MonitorSink::set_gain(float gain) {
    impl_->gain.set(gain);
}

bool MonitorSink::can_submit() const {
    if (!running() || !impl_->queue || impl_->channels == 0) {
        return false;
    }
    // Same ~20ms-of-room heuristic as the Windows backend; see that file's
    // comment on why submit() below re-checks against the actual chunk size
    // rather than trusting this fixed threshold alone.
    return impl_->queue->capacity() - impl_->queue->available() >
           static_cast<std::size_t>(impl_->channels) * 960;
}

bool MonitorSink::submit(std::span<const float> interleaved) {
    if (!running() || !impl_->queue || impl_->channels == 0 ||
        interleaved.size() % impl_->channels != 0) {
        return false;
    }
    if (impl_->queue->capacity() - impl_->queue->available() <= interleaved.size()) {
        return false;
    }
    const auto wrote = impl_->queue->write(interleaved);
    if (wrote != interleaved.size()) {
        return false;
    }
    impl_->submitted.fetch_add(interleaved.size() / impl_->channels, std::memory_order_relaxed);
    return true;
}

void MonitorSink::stop() {
    if (impl_->worker.joinable()) {
        impl_->worker_stop_requested.store(true, std::memory_order_release);
        impl_->worker.join();
    }
    if (impl_->stream != nullptr) {
        AAudioStream_requestStop(impl_->stream);
        AAudioStream_close(impl_->stream);
        impl_->stream = nullptr;
    }
    // A pause is a property of a running stream, so it does not outlive one.
    impl_->paused.store(false, std::memory_order_relaxed);
    impl_->flushing.store(false, std::memory_order_relaxed);
    impl_->running.store(false, std::memory_order_release);
}

std::expected<void, MonitorError> MonitorSink::start(const std::string& /*device_id*/,
                                                      std::uint32_t sample_rate,
                                                      std::uint16_t channels,
                                                      std::uint32_t /*channel_mask*/, bool /*low_latency*/) {
    // device_id and channel_mask are accepted (the interface is shared with
    // the WASAPI/ALSA backends) but unused: AAudio has no way to name a
    // render endpoint by string id the way WASAPI does, and no channel-mask
    // input below API 32. Shared-mode output is Android's current system
    // route, and AAudio reads a bare count as Android's own mask for it:
    // front left, front right, centre, LFE, back pair, side pair for six and
    // eight channels, which is the ascending order of default_speakers()'s
    // mask, the one a caller with no mask has used.
    if (running()) {
        return std::unexpected(MonitorError::kAlreadyRunning);
    }
    // A worker that ended because its stream was cut off is still joinable,
    // and assigning a new std::thread over it would end the process. stop()
    // joins it and closes the stream; with nothing started it does nothing.
    stop();
    if (channels == 0) {
        return std::unexpected(MonitorError::kComFailure);
    }

    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || builder == nullptr) {
        return std::unexpected(MonitorError::kComFailure);
    }
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSampleRate(builder, static_cast<std::int32_t>(sample_rate));
    AAudioStreamBuilder_setChannelCount(builder, static_cast<std::int32_t>(channels));
    // More than two channels are heard as such only on a direct output, HDMI's: the mixer that
    // takes the rest folds them to its own width. Android's audio policy looks for one that takes
    // the format exactly, and 16-bit PCM is the format an HDMI output declares, so that is what a
    // wide stream is opened at, and with no request for the fast mixer that a low latency is.
    const bool wide = channels > 2;
    AAudioStreamBuilder_setFormat(builder, wide ? AAUDIO_FORMAT_PCM_I16 : AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setPerformanceMode(
        builder, wide ? AAUDIO_PERFORMANCE_MODE_NONE : AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);

    AAudioStream* stream = nullptr;
    const aaudio_result_t open_result = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (open_result != AAUDIO_OK || stream == nullptr) {
        return std::unexpected(MonitorError::kDeviceNotFound);
    }

    // Room for roughly a second of samples, so a caller decoding slightly
    // ahead of real time never has to spin - same sizing rationale as the
    // Windows/ALSA backends.
    impl_->queue =
        std::make_unique<RingBuffer>(static_cast<std::size_t>(channels) * sample_rate);
    impl_->gain.settle();
    impl_->stream = stream;
    impl_->channels = channels;
    impl_->submitted.store(0, std::memory_order_relaxed);
    impl_->rendered.store(0, std::memory_order_relaxed);
    impl_->underruns.store(0, std::memory_order_relaxed);
    impl_->counter.restart(sample_rate);
    impl_->frame_baseline.store(0, std::memory_order_relaxed);
    impl_->paused.store(false, std::memory_order_relaxed);
    impl_->flushing.store(false, std::memory_order_relaxed);
    impl_->flushes.store(0, std::memory_order_relaxed);

    if (AAudioStream_requestStart(stream) != AAUDIO_OK) {
        AAudioStream_close(stream);
        impl_->stream = nullptr;
        return std::unexpected(MonitorError::kComFailure);
    }
    impl_->running.store(true, std::memory_order_release);
    impl_->worker_stop_requested.store(false, std::memory_order_relaxed);

    impl_->worker = std::thread([this, channels, wide] {
        std::vector<float> chunk(static_cast<std::size_t>(kFramesPerWrite) * channels);
        std::vector<std::int16_t> chunk16(wide ? chunk.size() : 0);
        bool device_running = true;
        // Set when the loop ends because the stream did - cut off from its
        // device, or taking nothing - rather than because stop() asked it to.
        bool lost = false;
        while (!impl_->worker_stop_requested.load(std::memory_order_acquire)) {
            // A pause stops the stream and leaves everything else standing:
            // the queue keeps what it holds and goes on taking frames. A
            // paused AAudio stream accepts no writes, so the loop sleeps
            // instead - and lets a flush through, which is only legal here.
            if (impl_->paused.load(std::memory_order_acquire)) {
                if (device_running) {
                    device_running = !pause_stream(impl_->stream);
                    impl_->counter.hold(monotonic_now_ns());
                }
                if (!impl_->flushing.load(std::memory_order_acquire)) {
                    if (disconnected(impl_->stream)) {
                        lost = true;
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }
            }
            // A flush drops both buffers. AAudio will only flush a paused
            // stream, so pause first whatever the caller asked for, and
            // start again below unless they had also asked for a pause.
            if (impl_->flushing.exchange(false, std::memory_order_acq_rel)) {
                if (device_running) {
                    device_running = !pause_stream(impl_->stream);
                }
                // Only a stream that actually reached PAUSED can be flushed;
                // asking a still-running one is AAUDIO_ERROR_INVALID_STATE.
                // What this sink holds is dropped either way - that half is
                // always in its gift - and the frames the stream still holds
                // are then heard out, the same limit the Core Audio backend
                // has for its own reason. Saying the device was flushed when
                // it refused would be the worse answer.
                if (!device_running) {
                    flush_stream(impl_->stream);
                }
                impl_->queue->discard_to(impl_->flush_mark.load(std::memory_order_acquire));
                // The frame counters carry on across a flush, so the new
                // zero is where they stand once the discarded frames have
                // been accounted for.
                impl_->frame_baseline.store(AAudioStream_getFramesWritten(impl_->stream),
                                            std::memory_order_relaxed);
                impl_->counter.restart();
                impl_->rendered.store(0, std::memory_order_relaxed);
                impl_->submitted.store(0, std::memory_order_relaxed);
                impl_->flushes.fetch_add(1, std::memory_order_release);
                continue;
            }
            if (!device_running) {
                if (!start_stream(impl_->stream)) {
                    // Nothing can be written to a stream that will not start,
                    // and hammering it would spin this thread; wait and try
                    // again, so a transient refusal recovers on its own. A
                    // stream cut off from its device never will.
                    if (disconnected(impl_->stream)) {
                        lost = true;
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }
                device_running = true;
            }
            const auto got = impl_->queue->read(chunk);
            impl_->counter.taking(kFramesPerWrite);
            if (got < chunk.size()) {
                // Nothing queued: emit silence for the remainder, counted
                // rather than hidden, matching the other backends' underrun
                // discipline.
                std::fill(chunk.begin() + static_cast<std::ptrdiff_t>(got), chunk.end(), 0.0f);
                impl_->underruns.fetch_add(1, std::memory_order_relaxed);
            }
            impl_->gain.apply(chunk, channels);
            if (wide) {
                std::ranges::transform(chunk, chunk16.begin(), [](float sample) {
                    return static_cast<std::int16_t>(
                        std::lround(std::clamp(sample, -1.0F, 1.0F) * 32767.0F));
                });
            }
            // A blocking write can return short when its timeout expires,
            // and what it did not take is still this thread's to deliver -
            // dropping the tail would lose decoded audio silently and leave a
            // discontinuity in the middle of a block. A negative result is a
            // dead stream (AAUDIO_ERROR_DISCONNECTED when a route changes or
            // headphones are pulled) and returns at once, so the loop must
            // end rather than spin on it.
            std::int32_t delivered = 0;
            for (int attempt = 0; attempt < 50 && delivered < kFramesPerWrite &&
                                   !impl_->worker_stop_requested.load(std::memory_order_acquire);
                 ++attempt) {
                const std::size_t from = static_cast<std::size_t>(delivered) * channels;
                const void* const samples = wide ? static_cast<const void*>(chunk16.data() + from)
                                                 : static_cast<const void*>(chunk.data() + from);
                const auto written = AAudioStream_write(
                    impl_->stream, samples, kFramesPerWrite - delivered, kWriteTimeoutNanos);
                if (written < 0) {
                    break;
                }
                delivered += written;
            }
            if (delivered > 0) {
                impl_->rendered.fetch_add(static_cast<std::uint64_t>(delivered),
                                          std::memory_order_relaxed);
            }
            if (delivered < kFramesPerWrite) {
                // A dead stream, or one that took nothing for a second: this
                // thread is done either way, and unless stop() is what cut
                // the write short, the stream has ended with it.
                lost = !impl_->worker_stop_requested.load(std::memory_order_acquire);
                break;
            }

            // The stream's own clock: the presentation timestamp, which is
            // the frame reaching the speaker now, and the same counter
            // getFramesWritten() reports against - so the difference is what
            // has been handed over and not yet heard. A stream that has just
            // started (or has just been flushed) has no timestamp to give
            // yet, and the frames its mixer has consumed are the closest
            // thing available until it does.
            // The time that goes with the frame is part of the answer: it is
            // as old as the mixer's last period, 20 ms and more on some.
            std::int64_t position = 0;
            std::int64_t nanos = 0;
            if (AAudioStream_getTimestamp(impl_->stream, CLOCK_MONOTONIC, &position, &nanos) !=
                AAUDIO_OK) {
                position = AAudioStream_getFramesRead(impl_->stream);
                nanos = monotonic_now_ns();
            }
            const std::int64_t handed_over = AAudioStream_getFramesWritten(impl_->stream);
            const std::int64_t baseline = impl_->frame_baseline.load(std::memory_order_relaxed);
            impl_->counter.report(
                static_cast<std::uint64_t>(std::max<std::int64_t>(0, handed_over - baseline)),
                position - baseline, nanos);
        }

        if (lost) {
            // As in the Windows and ALSA backends: the stream has ended, and
            // running() says so as a stop() would have it, so position(),
            // submit(), flush(), pause() and resume() answer at once. Only
            // the flag is touched; stop() still joins this thread, closes the
            // stream and lowers the caller's `paused` and `flushing`.
            impl_->running.store(false, std::memory_order_release);
        }
    });

    return {};
}

}  // namespace iclforge::audio
