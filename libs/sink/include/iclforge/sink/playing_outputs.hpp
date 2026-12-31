#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "iclforge/render/layout.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sink/decoding_output.hpp"
#include "iclforge/sink/frame_device.hpp"
#include "iclforge/sink/scheduled_sink.hpp"
#include "iclforge/sink/sink.hpp"

// The outputs of a sink that plays what it is sent through an output device: hearth-player on
// Windows, Linux and macOS, and Hearth for Android. The coded streams are decoded by
// DecodingBurstOutput and rendered to the layout; PCM, FLAC and Opus are decoded as player@v1 says;
// and both are played, each frame at the time the server gave it, by a ScheduledPcmSink over a
// FrameDevice.
//
// player@v1's channels: the specification counts them and does not say which speakers they are. One
// is played on both front speakers and two are left and right. Wider streams:
//  - PCM of as many channels as the layout has slots is the layout's own slots, in slot order,
//  which is
//    what Hearth's server renders for a sink that states a layout.
//  - PCM of six or eight channels to another layout is Hearth's fold to 5.1 or 7.1, in the slot
//  order of
//    that name.
//  - FLAC of three to eight channels is in the order RFC 9639 section 9.1.3 gives each count.
// A stream that is not in the layout's own slots is rendered to the layout as a coded stream's bed
// is.

namespace iclforge::inline v1::sink {

// Makes the device one stream plays to.
using DeviceFactory = std::function<std::unique_ptr<FrameDevice>()>;

// The device `id` names: the platform's (empty for its default endpoint), or for "null" one that
// plays to nowhere in real time.
[[nodiscard]] DeviceFactory device_factory(std::string id);

// The channel counts of PCM and FLAC to list for a sink that renders to `layout`
// (Options::pcm_channels): stereo first, which a server that takes the first format it knows then
// sends, then the layout's own width, and 5.1 and 7.1 where the layout is as wide.
[[nodiscard]] std::vector<std::int32_t> pcm_widths(const render::OutputLayout& layout);

// What the outputs are doing, for a status line or a screen.
struct PlayingStatus {
    // idle, playing, cleared or refused.
    std::string state = "idle";
    // pcm, flac, opus, ac3, eac3, ac4 or truehd; empty until something has played.
    std::string codec;
    // The channels of the stream's own, where the decoder says, or else the output's.
    std::int32_t channels = 0;
    std::int32_t objects = 0;
    bool objects_placed = false;
    PlayStats play;
    std::uint64_t invalid = 0;
};

class PlayingOutputs final : public Outputs {
   public:
    struct Settings {
        DeviceFactory device;
        render::OutputLayout layout = render::OutputLayout::stereo();
        // Linear gain on every sample played, under the volume a server sets.
        float gain = 1.0F;
        // The Outputs::hold() of the outputs the sink was given, for a program whose own Outputs
        // hands these on. Null where the sink was given these.
        const sendspin::pairing_flow::OutputHold* hold = nullptr;
        // Told how each output played when it goes, from the thread that lets it go: for a log.
        std::function<void(const PlayStats&)> ended = {};
    };

    explicit PlayingOutputs(Settings settings);
    ~PlayingOutputs() override;

    // The layout of the outputs made from now on; the ones there are keep theirs.
    void set_layout(const render::OutputLayout& layout);
    [[nodiscard]] render::OutputLayout layout() const;

    [[nodiscard]] std::unique_ptr<StreamOutput> stream(std::uint64_t connection) override;
    [[nodiscard]] std::unique_ptr<BurstStreamOutput> bursts(std::uint64_t connection) override;

    // Another source holds the device, or has given it back: every output stops and carries on
    // (ScheduledPcmSink::set_paused()), and one made meanwhile waits.
    void set_paused(bool paused);
    // Whether any connection has a stream open on an output.
    [[nodiscard]] bool streaming() const;
    [[nodiscard]] PlayingStatus status() const;

   private:
    class Pcm;
    class Bursts;

    [[nodiscard]] std::unique_ptr<ScheduledPcmSink> make_sink(
        const render::OutputLayout& layout) const;
    // An output's sink, for the status and the pause, from when it is made until it goes.
    void watch(ScheduledPcmSink* sink);
    void forget(ScheduledPcmSink* sink);
    void note(const std::string& state, const std::string& codec, std::int32_t channels);
    void note_decoder(const sendspin::player::DecoderReport& report);
    void note_invalid(std::uint64_t count);
    void note_streaming(const ScheduledPcmSink* sink, bool streaming);

    struct Watched {
        ScheduledPcmSink* sink = nullptr;
        bool streaming = false;
    };

    Settings settings_;
    mutable std::mutex mutex_;
    PlayingStatus status_;
    std::vector<Watched> sinks_;
    // The counts of the outputs that have gone.
    PlayStats ended_;
    bool paused_ = false;
};

}  // namespace iclforge::sink
