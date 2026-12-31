#include "iclforge/sink/frame_device.hpp"

#include <algorithm>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/audio/monitor.hpp"
#include "iclforge/audio/passthrough.hpp"
#include "iclforge/audio/pcm_output.hpp"
#include "iclforge/audio/speakers.hpp"
#include "iclforge/render/layout.hpp"

namespace iclforge::inline v1::sink {

NullDevice::NullDevice(std::uint64_t capacity_frames) : capacity_(capacity_frames) {}

bool NullDevice::open(std::uint32_t sample_rate, const render::OutputLayout& layout) {
    if (sample_rate == 0 || layout.slots() == 0) {
        return false;
    }
    rate_ = sample_rate;
    channels_ = layout.slots();
    open_ = true;
    at_ = Clock::now();
    queued_ = 0.0;
    starved_ = false;
    underruns_ = 0;
    return true;
}

void NullDevice::close() {
    open_ = false;
}

void NullDevice::advance() const {
    const Clock::time_point now = Clock::now();
    const double played = std::chrono::duration<double>(now - at_).count() * rate_;
    at_ = now;
    if (played >= queued_) {
        // Ran dry: one underrun for the stretch, not one for every look at it.
        if (!starved_ && queued_ > 0.0) {
            ++underruns_;
            starved_ = true;
        }
        queued_ = 0.0;
    } else {
        queued_ -= played;
    }
}

bool NullDevice::submit(std::span<const float> interleaved) {
    if (!open_) {
        return false;
    }
    advance();
    const std::uint64_t frames = interleaved.size() / channels_;
    if (queued_ + static_cast<double>(frames) > static_cast<double>(capacity_)) {
        return false;
    }
    queued_ += static_cast<double>(frames);
    starved_ = false;
    return true;
}

std::uint64_t NullDevice::pending_frames() const {
    if (!open_) {
        return 0;
    }
    advance();
    return static_cast<std::uint64_t>(queued_);
}

void NullDevice::flush() {
    advance();
    queued_ = 0.0;
    // Dropping the queue is not the device running dry.
    starved_ = true;
}

namespace {

// Whether `layout` is a left and a right speaker and nothing else, which the platform's own mixer
// places on whatever the device has.
[[nodiscard]] bool is_stereo(const render::OutputLayout& layout) {
    return layout.slots() == 2 && layout.slot(0).location == base::Location::kLeft &&
           layout.slot(1).location == base::Location::kRight;
}

class AudioDevice final : public FrameDevice {
   public:
    explicit AudioDevice(std::string id) : id_(std::move(id)) {}
    ~AudioDevice() override { close(); }

    [[nodiscard]] bool open(std::uint32_t sample_rate,
                            const render::OutputLayout& layout) override {
        close();
        slots_ = layout.slots();
        stereo_ = is_stereo(layout);
        if (stereo_) {
            return monitor_.start(id_, sample_rate, 2).has_value();
        }
        planar_.assign(slots_, {});
        spans_.assign(slots_, {});
        return output_.start(id_, sample_rate, layout).has_value();
    }
    void close() override {
        monitor_.stop();
        output_.stop();
    }
    [[nodiscard]] bool submit(std::span<const float> interleaved) override {
        if (stereo_) {
            return monitor_.submit(interleaved);
        }
        if (slots_ == 0) {
            return false;
        }
        const std::size_t frames = interleaved.size() / slots_;
        for (std::size_t slot = 0; slot < slots_; ++slot) {
            std::vector<float>& plane = planar_[slot];
            if (plane.size() < frames) {
                plane.resize(frames);
            }
            for (std::size_t frame = 0; frame < frames; ++frame) {
                plane[frame] = interleaved[(frame * slots_) + slot];
            }
            spans_[slot] = std::span<const float>(plane).first(frames);
        }
        return output_.submit(spans_, frames);
    }
    [[nodiscard]] std::uint64_t pending_frames() const override {
        const std::optional<audio::MonitorPosition> position =
            stereo_ ? monitor_.position() : output_.position();
        return position ? position->frames_queued + position->latency_frames : 0;
    }
    [[nodiscard]] std::uint64_t delay_frames() const override {
        const std::optional<audio::MonitorPosition> position =
            stereo_ ? monitor_.position() : output_.position();
        return position ? position->frames_in_device + position->latency_frames : 0;
    }
    void flush() override {
        if (stereo_) {
            monitor_.flush();
        } else {
            output_.flush();
        }
    }
    [[nodiscard]] std::uint64_t underruns() const override {
        return stereo_ ? monitor_.stats().underruns : output_.stats().underruns;
    }
    [[nodiscard]] bool running() const override {
        return stereo_ ? monitor_.running() : output_.running();
    }

   private:
    std::string id_;
    std::size_t slots_ = 0;
    bool stereo_ = true;
    audio::MonitorSink monitor_;
    audio::PcmOutput output_;
    std::vector<std::vector<float>> planar_;
    std::vector<std::span<const float>> spans_;
};

}  // namespace

std::string layout_of_speakers(std::uint32_t speakers, std::uint16_t channels) {
    const std::uint32_t mask = speakers != 0 && audio::speaker_count(speakers) == channels
                                   ? speakers
                                   : audio::default_speakers(channels);
    if (mask == 0) {
        return {};
    }
    const std::vector<base::Location> locations = audio::locations_of(mask);
    if (locations.size() != channels) {
        return {};
    }
    // The name of the layout that holds the same speakers, whatever order the device lists them in.
    for (const char* const name : {"1.0", "2.0", "2.1", "3.0", "3.1", "4.0", "5.0", "5.1", "5.1.2",
                                   "5.1.4", "7.0", "7.1", "7.1.2", "7.1.4"}) {
        const std::optional<render::OutputLayout> named = render::OutputLayout::parse(name);
        if (named && named->slots() == locations.size() &&
            std::ranges::all_of(locations, [&](base::Location location) {
                return named->index_of(location) >= 0;
            })) {
            return name;
        }
    }
    return {};
}

std::vector<DeviceEntry> list_devices() {
    std::vector<DeviceEntry> entries;
    const auto devices = audio::enumerate_render_devices();
    if (!devices) {
        return entries;
    }
    for (const audio::RenderDeviceInfo& device : *devices) {
        entries.push_back({.id = device.id,
                           .name = device.name,
                           .is_default = device.is_default,
                           .channels = device.channels,
                           .layout = layout_of_speakers(device.speakers, device.channels)});
    }
    return entries;
}

std::string device_layout(const std::string& id) {
    for (const DeviceEntry& entry : list_devices()) {
        if ((id.empty() ? entry.is_default : entry.id == id) && !entry.layout.empty()) {
            return entry.layout == "1.0" ? "2.0" : entry.layout;
        }
    }
    return "2.0";
}

std::unique_ptr<FrameDevice> make_audio_device(std::string id) {
    return std::make_unique<AudioDevice>(std::move(id));
}

}  // namespace iclforge::sink
