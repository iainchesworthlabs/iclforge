#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "iclforge/render/layout.hpp"

// Where a sink's decoded audio goes (docs/hearth/player.md): an output device at one rate, given
// frames of one speaker layout, behind the least the scheduler needs of it. The platform's device
// (make_audio_device(), over iclforge::audio) is one; the null device below is another, which plays
// in real time to nowhere, so the loopback test and a machine with no speakers run the whole path.

namespace iclforge::inline v1::sink {

class FrameDevice {
   public:
    FrameDevice() = default;
    virtual ~FrameDevice() = default;
    FrameDevice(const FrameDevice&) = delete;
    FrameDevice& operator=(const FrameDevice&) = delete;
    FrameDevice(FrameDevice&&) = delete;
    FrameDevice& operator=(FrameDevice&&) = delete;

    // Opens the device for float frames of `layout`'s slots, in slot order, at `sample_rate`; false
    // if it cannot. Which of the device's channels each slot goes to is the device's to work out.
    [[nodiscard]] virtual bool open(std::uint32_t sample_rate,
                                    const render::OutputLayout& layout) = 0;
    virtual void close() = 0;
    // Queues interleaved frames; false, taking none, when the device's queue is full.
    [[nodiscard]] virtual bool submit(std::span<const float> interleaved) = 0;
    // The frames handed over and not heard yet: the device's queue and whatever delay the platform
    // adds after it. A frame submitted now is heard this many frames from now.
    [[nodiscard]] virtual std::uint64_t pending_frames() const = 0;
    // The part of pending_frames() that is after the device's queue, and is there however little is
    // queued: the platform's buffer, which it fills with silence, and the delay it states. A frame
    // submitted later than this before it is due is late. 0 where the device has none.
    [[nodiscard]] virtual std::uint64_t delay_frames() const { return 0; }
    // Drops what was queued and not yet played.
    virtual void flush() = 0;
    // Periods the device played with nothing queued, since open().
    [[nodiscard]] virtual std::uint64_t underruns() const = 0;
    // The device is open and has not gone away.
    [[nodiscard]] virtual bool running() const = 0;
};

// A device that consumes what it is given at the stream's rate, by the steady clock, and keeps
// nothing. Its queue holds `capacity_frames`.
class NullDevice final : public FrameDevice {
   public:
    explicit NullDevice(std::uint64_t capacity_frames = 48000);

    [[nodiscard]] bool open(std::uint32_t sample_rate, const render::OutputLayout& layout) override;
    void close() override;
    [[nodiscard]] bool submit(std::span<const float> interleaved) override;
    [[nodiscard]] std::uint64_t pending_frames() const override;
    void flush() override;
    [[nodiscard]] std::uint64_t underruns() const override { return underruns_; }
    [[nodiscard]] bool running() const override { return open_; }

   private:
    using Clock = std::chrono::steady_clock;
    // Moves the play position to now.
    void advance() const;

    std::uint64_t capacity_;
    std::uint32_t rate_ = 0;
    std::size_t channels_ = 0;
    bool open_ = false;
    // Mutable: pending_frames() is a question about the time, which has passed.
    mutable Clock::time_point at_{};
    mutable double queued_ = 0.0;
    mutable bool starved_ = false;
    mutable std::uint64_t underruns_ = 0;
};

struct DeviceEntry {
    std::string id;
    std::string name;
    bool is_default = false;
    // The device's own width and the layout its speakers make (device_layout()), where the platform
    // says: 0 and empty where it does not.
    std::uint16_t channels = 0;
    std::string layout;
};

// The machine's render endpoints, none where this build has no audio backend.
[[nodiscard]] std::vector<DeviceEntry> list_devices();
// The platform's shared-mode device `id` names; empty for the default endpoint. A stereo stream is
// handed to the platform as stereo, which spreads or folds it as it does every program's. A wider
// one is opened at the device's own width, each slot at the output that is its speaker
// (audio::PcmOutput), and a slot whose speaker the device does not have is not heard.
[[nodiscard]] std::unique_ptr<FrameDevice> make_audio_device(std::string id);
// The layout the speakers of device `id` (empty for the default endpoint) make, in the layout
// grammar: "2.0", "5.1", "7.1.4". Stereo where the platform does not say which speakers there are,
// or names ones the grammar has no layout for: the layout every device plays.
[[nodiscard]] std::string device_layout(const std::string& id);
// The same for a channel mask and a width (audio::RenderDeviceInfo's `speakers` and `channels`);
// empty where they do not say.
[[nodiscard]] std::string layout_of_speakers(std::uint32_t speakers, std::uint16_t channels);

}  // namespace iclforge::sink
