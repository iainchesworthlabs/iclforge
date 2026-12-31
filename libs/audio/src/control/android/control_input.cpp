#include "../control_input.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/audio/android_controls.hpp"

// Android: the devices the app has said are connected (iclforge/audio/android_controls.hpp), and
// what it has passed on from them. No system call is made here, so the tests of this directory run
// on every system (libs/audio/tests/android_control/).

namespace iclforge::inline v1::audio::control {

namespace {

// More than a second of MIDI 1.0 at its wire rate of 3125 bytes a second. The source reads every
// few milliseconds, so this fills only if its thread has stopped.
constexpr std::size_t kMaxQueuedBytes = 4096;

// One connected device. A device that is removed and added again is a new one, so a source that has
// the old one open finds out that it went.
struct Device {
    explicit Device(ControlInput named) : input(std::move(named)) {}

    ControlInput input;
    std::mutex mutex;
    std::condition_variable changed;
    bool gone = false;
    bool open = false;
    std::deque<std::uint8_t> bytes;  // MIDI
    GamepadState state;              // game controller
    bool moved = false;
};

class Registry {
   public:
    void add(const ControlInput& input) {
        const std::lock_guard lock(mutex_);
        if (const auto it = locate(input.id); it != devices_.end()) {
            const std::lock_guard device_lock((*it)->mutex);
            (*it)->input.name = input.name;
            return;
        }
        devices_.push_back(std::make_shared<Device>(input));
    }

    void remove(std::string_view id) {
        std::shared_ptr<Device> device;
        {
            const std::lock_guard lock(mutex_);
            const auto it = locate(id);
            if (it == devices_.end()) {
                return;
            }
            device = std::move(*it);
            devices_.erase(it);
        }
        {
            const std::lock_guard lock(device->mutex);
            device->gone = true;
        }
        device->changed.notify_all();
    }

    [[nodiscard]] std::shared_ptr<Device> find(std::string_view id) {
        const std::lock_guard lock(mutex_);
        const auto it = locate(id);
        return it == devices_.end() ? nullptr : *it;
    }

    [[nodiscard]] std::vector<ControlInput> list() {
        const std::lock_guard lock(mutex_);
        std::vector<ControlInput> out;
        out.reserve(devices_.size());
        for (const auto& device : devices_) {
            const std::lock_guard device_lock(device->mutex);
            out.push_back(device->input);
        }
        return out;
    }

   private:
    [[nodiscard]] std::vector<std::shared_ptr<Device>>::iterator locate(std::string_view id) {
        return std::ranges::find_if(devices_, [&](const auto& d) { return d->input.id == id; });
    }

    std::mutex mutex_;
    std::vector<std::shared_ptr<Device>> devices_;
};

Registry& midi() {
    static Registry registry;
    return registry;
}

Registry& controllers() {
    static Registry registry;
    return registry;
}

// One reader for each device, as a Windows MIDI port has. A second one would take bytes from the
// first.
std::expected<std::shared_ptr<Device>, PositionSourceError> open_device(Registry& registry,
                                                                        const std::string& id) {
    auto device = registry.find(id);
    if (!device) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    const std::lock_guard lock(device->mutex);
    if (device->open) {
        return std::unexpected(PositionSourceError::kDeviceFailed);
    }
    device->open = true;
    device->bytes.clear();
    return device;
}

void close_device(std::shared_ptr<Device>& device) {
    if (device) {
        const std::lock_guard lock(device->mutex);
        device->open = false;
    }
    device.reset();
}

}  // namespace

bool supported() {
    return true;
}

std::vector<ControlInput> midi_devices() {
    return midi().list();
}

std::vector<ControlInput> gamepad_devices() {
    return controllers().list();
}

struct MidiDevice::Impl {
    std::shared_ptr<Device> device;
};

MidiDevice::MidiDevice() : impl_(std::make_unique<Impl>()) {}
MidiDevice::~MidiDevice() {
    close();
}

std::expected<void, PositionSourceError> MidiDevice::open(const std::string& id) {
    close();
    auto device = open_device(midi(), id);
    if (!device) {
        return std::unexpected(device.error());
    }
    impl_->device = std::move(*device);
    return {};
}

void MidiDevice::close() {
    close_device(impl_->device);
}

std::expected<std::size_t, PositionSourceError> MidiDevice::read(std::span<std::uint8_t> out,
                                                                 std::uint32_t timeout_ms) {
    if (!impl_->device) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    auto& device = *impl_->device;
    std::unique_lock lock(device.mutex);
    device.changed.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                            [&] { return device.gone || !device.bytes.empty(); });
    if (device.bytes.empty() && device.gone) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    const auto count = std::min(out.size(), device.bytes.size());
    const auto end = device.bytes.begin() + static_cast<std::ptrdiff_t>(count);
    std::copy(device.bytes.begin(), end, out.begin());
    device.bytes.erase(device.bytes.begin(), end);
    return count;
}

struct GamepadDevice::Impl {
    std::shared_ptr<Device> device;
    // The counts already passed on: the reader's own state outlives the device it came from.
    GamepadState seen;
};

GamepadDevice::GamepadDevice() : impl_(std::make_unique<Impl>()) {}
GamepadDevice::~GamepadDevice() {
    close();
}

std::expected<void, PositionSourceError> GamepadDevice::open(const std::string& id) {
    close();
    auto device = open_device(controllers(), id);
    if (!device) {
        return std::unexpected(device.error());
    }
    impl_->device = std::move(*device);
    const std::lock_guard lock(impl_->device->mutex);
    impl_->seen = impl_->device->state;
    return {};
}

void GamepadDevice::close() {
    close_device(impl_->device);
}

std::expected<void, PositionSourceError> GamepadDevice::read(GamepadState& state,
                                                             std::uint32_t timeout_ms) {
    if (!impl_->device) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    auto& device = *impl_->device;
    std::unique_lock lock(device.mutex);
    device.changed.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                            [&] { return device.gone || device.moved; });
    if (device.gone) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    device.moved = false;
    state.left_x = device.state.left_x;
    state.left_y = device.state.left_y;
    state.right_y = device.state.right_y;
    state.next += device.state.next - impl_->seen.next;
    state.previous += device.state.previous - impl_->seen.previous;
    state.release += device.state.release - impl_->seen.release;
    impl_->seen = device.state;
    return {};
}

}  // namespace iclforge::audio::control

namespace iclforge::inline v1::audio::android {

void add_midi_input(const ControlInput& input) {
    control::midi().add(input);
}

void remove_midi_input(std::string_view id) {
    control::midi().remove(id);
}

void receive_midi(std::string_view id, std::span<const std::uint8_t> bytes) {
    const auto device = control::midi().find(id);
    if (!device) {
        return;
    }
    {
        const std::lock_guard lock(device->mutex);
        // All of it or none: part of what one call carries could end in the middle of a message.
        if (!device->open || bytes.size() > control::kMaxQueuedBytes - device->bytes.size()) {
            return;
        }
        device->bytes.insert(device->bytes.end(), bytes.begin(), bytes.end());
    }
    device->changed.notify_all();
}

void add_game_controller(const ControlInput& input) {
    control::controllers().add(input);
}

void remove_game_controller(std::string_view id) {
    control::controllers().remove(id);
}

void move_sticks(std::string_view id, float left_x, float left_y, float right_y) {
    const auto device = control::controllers().find(id);
    if (!device) {
        return;
    }
    const auto axis = [](float v) {
        return std::isfinite(v) ? std::clamp(static_cast<double>(v), -1.0, 1.0) : 0.0;
    };
    {
        const std::lock_guard lock(device->mutex);
        device->state.left_x = axis(left_x);
        device->state.left_y = -axis(left_y);
        device->state.right_y = -axis(right_y);
        device->moved = true;
    }
    device->changed.notify_all();
}

void press_button(std::string_view id, ControllerButton button) {
    const auto device = control::controllers().find(id);
    if (!device) {
        return;
    }
    {
        const std::lock_guard lock(device->mutex);
        auto& state = device->state;
        switch (button) {
            case ControllerButton::kLeftShoulder:
                ++state.previous;
                break;
            case ControllerButton::kRightShoulder:
                ++state.next;
                break;
            case ControllerButton::kRightFace:
                ++state.release;
                break;
        }
        device->moved = true;
    }
    device->changed.notify_all();
}

}  // namespace iclforge::audio::android
