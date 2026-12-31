#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "iclforge/ac3/oba/atmos.hpp"
#include "audio_devices.hpp"
#include "output_policy.hpp"
#include "virtual_device.hpp"

// The output end of the engine (docs/platforms/windows-demo.md, "Output modes
// and hot switching"): probe what the machine has, let the policy choose,
// own whichever sink that means, and route each encoded access unit to it.
//
//   Atmos / DD+ 5.1  ->  Eac3BurstPacker -> PassthroughSink (E-AC-3)
//   DD 5.1           ->  FrameEncoder over the encoder's own bed -> wrap_frame
//                        -> PassthroughSink (AC-3)
//   TrueHD 5.1       ->  the encoder's own bed rounded to 24 bits -> truehd::Encoder
//                        -> MatPacker -> PassthroughSink (TrueHD). No objects, and
//                        pin-only (output_policy.hpp, kTrueHd51)
//   PCM surround     ->  Eac3Decoder -> MonitorSink, 5.1
//   headphones       ->  Eac3Decoder -> SpatialObjectSink (decoded objects)
//   stereo           ->  Eac3Decoder (Lo/Ro fold) -> MonitorSink, 2 channels
//
// The three decoded modes decode what was encoded, on purpose: they are
// what makes the demo's headphone and TV paths exercise the codec rather
// than bypass it. The bypass switch is the exception, there so the
// difference can be demonstrated: with it on, those modes take the engine's
// own objects and bed (RawFrame) and the decoder is out of the loop. A mode
// switch stops the old sink and starts the new one; the encoder upstream
// never notices.

namespace iclforge::inline v1::crucible {

struct OutputStageConfig {
    // Where endpoints and sinks come from; null means WASAPI.
    std::shared_ptr<AudioDevices> devices;
    // Headphones, PCM surround and stereo play the raw frame instead of a
    // decode of the stream.
    bool bypass_codec = false;
    // One-block frames: the PCM sinks ask for the platform's smallest
    // render period, since they are fed 5.3 ms at a time.
    bool low_latency = false;
    // The null sink is recognised by name (the driver's own, or a stand-in
    // such as FxSound's idle endpoint during development).
    // The default is the name the Windows driver advertises
    // (kWindowsSilentDeviceName, virtual_device.hpp); the engine passes its
    // own EngineConfig::null_sink_substring on.
    std::string null_sink_substring{kWindowsSilentDeviceName};
    std::optional<OutputMode> pinned;
    std::string preferred_endpoint_id{};  // the user's choice of endpoint; empty: automatic
    std::uint32_t sample_rate = 48000;
    std::uint32_t ac3_bitrate_kbps = 448;  // the DD 5.1 leg only
    // The TrueHD 5.1 leg only. Access units between restart headers (the
    // encoder takes 1 or at least 8): it sets how long the first burst of a
    // hot switch takes and how long a receiver that lost lock waits to regain
    // it. 128 is the encoder's own default and the one its tests and FFmpeg's
    // decode cover; 8 would cost about 3% more bytes for a 6.7 ms interval
    // and waits for a receiver to confirm it locks on it.
    int truehd_restart_interval_units = 128;
    // The rate the TrueHD stream is declared not to exceed. 18 Mbit/s is
    // Blu-ray's; the bed's raw PCM is 6.9 Mbit/s, so only a limit set far
    // lower than this makes the encoder refuse.
    std::uint32_t truehd_peak_data_rate_bps = 18'000'000;
    // The TrueHD 5.1 leg only. How much audio, in milliseconds, the leg holds back before it hands
    // the sink its first burst, and so how far ahead of the device it stays from then on. The
    // encoder emits a restart interval at once and then bursts in batches of five or six every
    // third or fourth frame, so a leg that handed every burst over as it came would have the
    // device waiting on the next batch: a gap on the link, which a receiver reads as a lost lock.
    // The bursts are held until at least this much is in hand (rounded up to whole 20 ms bursts)
    // and then handed over together. It is added start-up delay for this mode and no other; 0
    // hands every burst over as it comes.
    int truehd_prefill_ms = 150;
};

struct OutputStatus {
    OutputMode mode = OutputMode::kNone;
    std::string endpoint_id;
    std::string endpoint_name;
    std::string reason;
    bool running = false;
    std::uint64_t units_submitted = 0;
    std::uint64_t underruns = 0;
    std::vector<EndpointFacts> endpoints;  // what the last probe saw
    bool bypassed = false;                 // the last unit took the raw path
    // The PCM sink's queue depth after the last submit (0 for bitstream
    // and headphone modes): latency the output stage is adding.
    std::size_t sink_queue_frames = 0;
};

// The engine's own signal for one frame: every object slot's PCM with its
// placement, and the encoder's 5.1 bed in AC-3 coded order (L C R Ls Rs
// LFE). The DD 5.1 and TrueHD 5.1 legs read the bed; the bypass path reads
// all of it.
struct RawFrame {
    std::span<const std::span<const float>> objects;
    std::span<const iclforge::objects::oba::ObjectPlacement> placements;
    std::span<const std::span<const float>> bed;
};

class OutputStage {
public:
    explicit OutputStage(OutputStageConfig config);
    ~OutputStage();
    OutputStage(const OutputStage&) = delete;
    OutputStage& operator=(const OutputStage&) = delete;

    // Enumerates and probes every render endpoint, runs the policy, and if
    // the answer differs from what is running, switches. Cheap enough to
    // call on every device event and on demand.
    // Re-run the probe and act on it: enumerate(), then apply(). Kept as one
    // call for the tests and for callers that can afford to block.
    const OutputStatus& reprobe(bool signing_key_loaded);

    // The slow half, safe on any thread: ask every endpoint what it accepts.
    // Instant on Windows (IsFormatSupported); on PipeWire every answer is a
    // real connect with a timeout, and on a machine with two endpoints that
    // is several seconds - which, run on the frame thread, was a seven-second
    // first frame on the Raspberry Pi (docs/crucible/design/promotion.md, Phase 4).
    // Touches nothing the frame thread owns.
    [[nodiscard]] std::vector<EndpointFacts> enumerate() const;

    // The fast half, frame thread only: choose a mode and endpoint from the
    // facts and start or switch sinks accordingly.
    const OutputStatus& apply(std::vector<EndpointFacts> facts, bool signing_key_loaded);
    void set_pinned(std::optional<OutputMode> pinned);
    void set_preferred_endpoint(std::string id);
    void set_null_sink_substring(std::string substring);
    void set_bypass(bool on);

    // One E-AC-3 access unit from the encoder, with the raw frame it was
    // encoded from.
    void submit(std::span<const std::byte> unit, const RawFrame& raw);

    void stop();
    [[nodiscard]] const OutputStatus& status() const { return status_; }

private:
    struct Impl;
    [[nodiscard]] bool ensure_spatial(bool has_lfe, std::size_t objects);
    void submit_raw(const RawFrame& raw);
    void submit_truehd(const RawFrame& raw);
    // One whole MAT burst to the device, or to the pre-roll that it starts with.
    void submit_mat_burst(std::span<const std::byte> burst);
    std::unique_ptr<Impl> impl_;
    OutputStageConfig config_;
    OutputStatus status_;
};

}  // namespace iclforge::crucible
