#include "../control_input.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <linux/input.h>
#include <linux/joystick.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

// Linux: the kernel's own device nodes, /dev/snd/midiC*D* (raw MIDI bytes) and /dev/input/js* (the
// joystick interface, Documentation/input/joydev/joystick-api.rst), so neither needs a library and
// neither depends on which audio backend was built. A raw MIDI node is one hardware port. A program
// that only offers an ALSA sequencer port reaches it through the kernel's snd-virmidi module.

namespace iclforge::inline v1::audio::control {

namespace {

std::string first_line(const std::filesystem::path& path) {
    std::ifstream in{path};
    std::string line;
    std::getline(in, line);
    return line;
}

// The numbers in "<prefix><a><separator><b>", or in "<prefix><a>" when there is no separator.
struct NodeNumbers {
    int a = 0;
    int b = 0;
    auto operator<=>(const NodeNumbers&) const = default;
};
std::optional<NodeNumbers> node_numbers(std::string_view name, std::string_view prefix,
                                        char separator) {
    if (!name.starts_with(prefix)) {
        return std::nullopt;
    }
    name.remove_prefix(prefix.size());
    NodeNumbers out;
    const char* const end = name.data() + name.size();
    const auto first = std::from_chars(name.data(), end, out.a);
    const char* at = first.ptr;
    if (first.ec != std::errc{}) {
        return std::nullopt;
    }
    if (separator != '\0') {
        if (at == end || *at != separator) {
            return std::nullopt;
        }
        const auto second = std::from_chars(at + 1, end, out.b);
        if (second.ec != std::errc{}) {
            return std::nullopt;
        }
        at = second.ptr;
    }
    return at == end ? std::optional{out} : std::nullopt;
}

std::vector<std::pair<NodeNumbers, std::string>> nodes(const char* directory,
                                                       std::string_view prefix, char separator) {
    std::vector<std::pair<NodeNumbers, std::string>> found;
    std::error_code error;
    for (auto it = std::filesystem::directory_iterator{directory, error};
         !error && it != std::filesystem::directory_iterator{}; it.increment(error)) {
        if (const auto numbers = node_numbers(it->path().filename().string(), prefix, separator)) {
            found.emplace_back(*numbers, it->path().string());
        }
    }
    std::ranges::sort(found);  // directory order is not device order
    return found;
}

std::expected<int, PositionSourceError> open_node(const std::string& id) {
    const int fd = ::open(id.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        return fd;
    }
    const bool absent = errno == ENOENT || errno == ENODEV || errno == ENXIO;
    return std::unexpected(absent ? PositionSourceError::kNoDevice
                                  : PositionSourceError::kDeviceFailed);
}

// Bytes waiting on `fd`, 0 on a timeout, or an error once the device has gone. A node whose device
// was unplugged reports POLLERR/POLLHUP, or ENODEV or an end of file from read().
std::expected<std::size_t, PositionSourceError> read_node(int fd, void* out, std::size_t size,
                                                          std::uint32_t timeout_ms) {
    pollfd waiting{.fd = fd, .events = POLLIN, .revents = 0};
    const int ready = ::poll(&waiting, 1, static_cast<int>(timeout_ms));
    if (ready == 0 || (ready < 0 && errno == EINTR)) {
        return 0;
    }
    if (ready < 0) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    const auto got = ::read(fd, out, size);
    if (got > 0) {
        return static_cast<std::size_t>(got);
    }
    if (got < 0 && (errno == EAGAIN || errno == EINTR)) {
        return 0;
    }
    return std::unexpected(PositionSourceError::kNoDevice);
}

void close_node(int& fd) {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

}  // namespace

bool supported() {
    return true;
}

std::vector<ControlInput> midi_devices() {
    std::vector<ControlInput> out;
    for (auto& [numbers, path] : nodes("/dev/snd", "midiC", 'D')) {
        // The first line of /proc/asound/card<C>/midi<D> is the port's own name.
        auto name = first_line("/proc/asound/card" + std::to_string(numbers.a) + "/midi" +
                               std::to_string(numbers.b));
        out.push_back({.id = path, .name = name.empty() ? path : std::move(name)});
    }
    return out;
}

std::vector<ControlInput> gamepad_devices() {
    std::vector<ControlInput> out;
    for (auto& [numbers, path] : nodes("/dev/input", "js", '\0')) {
        auto name = first_line("/sys/class/input/js" + std::to_string(numbers.a) + "/device/name");
        out.push_back({.id = path, .name = name.empty() ? path : std::move(name)});
    }
    return out;
}

struct MidiDevice::Impl {
    int fd = -1;
};

MidiDevice::MidiDevice() : impl_(std::make_unique<Impl>()) {}
MidiDevice::~MidiDevice() {
    close();
}

std::expected<void, PositionSourceError> MidiDevice::open(const std::string& id) {
    close();
    const auto fd = open_node(id);
    if (!fd) {
        return std::unexpected(fd.error());
    }
    impl_->fd = *fd;
    return {};
}

void MidiDevice::close() {
    close_node(impl_->fd);
}

std::expected<std::size_t, PositionSourceError> MidiDevice::read(std::span<std::uint8_t> out,
                                                                 std::uint32_t timeout_ms) {
    return read_node(impl_->fd, out.data(), out.size(), timeout_ms);
}

struct GamepadDevice::Impl {
    int fd = -1;
    // What each numbered axis and button is, as the driver declares it. The values here are the
    // xpad driver's order, for a node that does not answer the question.
    std::array<std::uint8_t, ABS_CNT> axes{ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ};
    std::array<std::uint16_t, KEY_MAX - BTN_MISC + 1> buttons{BTN_SOUTH, BTN_EAST, BTN_NORTH,
                                                              BTN_WEST,  BTN_TL,   BTN_TR};
    std::uint8_t right_y = ABS_RY;
};

GamepadDevice::GamepadDevice() : impl_(std::make_unique<Impl>()) {}
GamepadDevice::~GamepadDevice() {
    close();
}

std::expected<void, PositionSourceError> GamepadDevice::open(const std::string& id) {
    close();
    const auto fd = open_node(id);
    if (!fd) {
        return std::unexpected(fd.error());
    }
    *impl_ = Impl{};
    impl_->fd = *fd;
    std::uint8_t axis_count = 0;
    auto axes = impl_->axes;
    if (::ioctl(*fd, JSIOCGAXES, &axis_count) >= 0 && ::ioctl(*fd, JSIOCGAXMAP, axes.data()) >= 0) {
        impl_->axes = axes;
        // A pad with no ABS_RY puts its right stick on Z and RZ (older HID pads do).
        const auto present = std::span{axes}.first(std::min<std::size_t>(axis_count, axes.size()));
        if (std::ranges::find(present, ABS_RY) == present.end()) {
            impl_->right_y = ABS_RZ;
        }
    }
    auto buttons = impl_->buttons;
    if (::ioctl(*fd, JSIOCGBTNMAP, buttons.data()) >= 0) {
        impl_->buttons = buttons;
    }
    return {};
}

void GamepadDevice::close() {
    close_node(impl_->fd);
}

std::expected<void, PositionSourceError> GamepadDevice::read(GamepadState& state,
                                                             std::uint32_t timeout_ms) {
    std::array<js_event, 32> events{};
    const auto got = read_node(impl_->fd, events.data(), sizeof(events), timeout_ms);
    if (!got) {
        return std::unexpected(got.error());
    }
    for (const auto& event : std::span{events}.first(*got / sizeof(js_event))) {
        // JS_EVENT_INIT marks the present state, sent once on opening: true of an axis, but a
        // button held at that moment is not a press.
        const bool initial = (event.type & JS_EVENT_INIT) != 0;
        const int type = event.type & ~JS_EVENT_INIT;
        if (type == JS_EVENT_AXIS && event.number < impl_->axes.size()) {
            const double value = event.value / 32767.0;
            const auto axis = impl_->axes[event.number];
            if (axis == ABS_X) {
                state.left_x = value;
            } else if (axis == ABS_Y) {
                state.left_y = -value;  // the kernel's axes point down
            } else if (axis == impl_->right_y) {
                state.right_y = -value;
            }
        } else if (type == JS_EVENT_BUTTON && !initial && event.value != 0 &&
                   event.number < impl_->buttons.size()) {
            const auto button = impl_->buttons[event.number];
            state.next += button == BTN_TR ? 1U : 0U;
            state.previous += button == BTN_TL ? 1U : 0U;
            state.release += button == BTN_EAST ? 1U : 0U;
        }
    }
    return {};
}

}  // namespace iclforge::audio::control
