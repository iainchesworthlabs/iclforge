#include "../control_input.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <condition_variable>
#include <chrono>
#include <deque>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>

// Windows: WinMM's MIDI input ports and XInput. XInput covers Xbox controllers and every pad that
// presents itself as one; a pad that speaks only its maker's HID protocol needs that maker's (or
// Steam's) XInput driver.

namespace iclforge::inline v1::audio::control {

namespace {

constexpr std::string_view kMidiPrefix = "winmm:";
constexpr std::string_view kPadPrefix = "xinput:";

std::optional<UINT> number_after(std::string_view id, std::string_view prefix) {
    if (!id.starts_with(prefix)) {
        return std::nullopt;
    }
    id.remove_prefix(prefix.size());
    UINT value = 0;
    const auto [at, error] = std::from_chars(id.data(), id.data() + id.size(), value);
    return error == std::errc{} && at == id.data() + id.size() ? std::optional{value}
                                                               : std::nullopt;
}

std::string utf8(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    out.pop_back();  // the terminator
    return out;
}

double stick(SHORT value) {
    return (std::max)(-1.0, value / 32767.0);
}

}  // namespace

bool supported() {
    return true;
}

std::vector<ControlInput> midi_devices() {
    std::vector<ControlInput> out;
    for (UINT i = 0; i < midiInGetNumDevs(); ++i) {
        MIDIINCAPSW caps{};
        if (midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            out.push_back(
                {.id = std::string{kMidiPrefix} + std::to_string(i), .name = utf8(caps.szPname)});
        }
    }
    return out;
}

std::vector<ControlInput> gamepad_devices() {
    std::vector<ControlInput> out;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        XINPUT_STATE state{};
        if (XInputGetState(i, &state) == ERROR_SUCCESS) {
            out.push_back({.id = std::string{kPadPrefix} + std::to_string(i),
                           .name = "Xbox controller " + std::to_string(i + 1)});
        }
    }
    return out;
}

struct MidiDevice::Impl {
    HMIDIIN handle = nullptr;
    std::mutex mutex;
    std::condition_variable arrived;
    std::deque<std::uint8_t> bytes;
    bool gone = false;

    // On a thread WinMM owns. It may not call back into WinMM, and does not.
    static void CALLBACK receive(HMIDIIN /*handle*/, UINT message, DWORD_PTR instance,
                                 DWORD_PTR first, DWORD_PTR /*second*/) {
        auto& self = *reinterpret_cast<Impl*>(instance);
        if (message == MIM_DATA) {
            // One short message, packed low byte first.
            const auto status = static_cast<std::uint8_t>(first & 0xFF);
            const auto kind = status & 0xF0;
            if (kind != 0xB0) {
                return;  // nothing but a control change is wanted, and that is always three bytes
            }
            {
                const std::lock_guard lock(self.mutex);
                self.bytes.push_back(status);
                self.bytes.push_back(static_cast<std::uint8_t>((first >> 8) & 0x7F));
                self.bytes.push_back(static_cast<std::uint8_t>((first >> 16) & 0x7F));
            }
            self.arrived.notify_one();
        } else if (message == MIM_CLOSE) {
            // Sent when the port is unplugged as well as for midiInClose.
            {
                const std::lock_guard lock(self.mutex);
                self.gone = true;
            }
            self.arrived.notify_one();
        }
    }
};

MidiDevice::MidiDevice() : impl_(std::make_unique<Impl>()) {}
MidiDevice::~MidiDevice() {
    close();
}

std::expected<void, PositionSourceError> MidiDevice::open(const std::string& id) {
    close();
    const auto number = number_after(id, kMidiPrefix);
    if (!number || *number >= midiInGetNumDevs()) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    impl_->gone = false;
    impl_->bytes.clear();
    const auto opened =
        midiInOpen(&impl_->handle, *number, reinterpret_cast<DWORD_PTR>(&Impl::receive),
                   reinterpret_cast<DWORD_PTR>(impl_.get()), CALLBACK_FUNCTION);
    if (opened != MMSYSERR_NOERROR) {
        impl_->handle = nullptr;
        return std::unexpected(opened == MMSYSERR_BADDEVICEID ? PositionSourceError::kNoDevice
                                                              : PositionSourceError::kDeviceFailed);
    }
    if (midiInStart(impl_->handle) != MMSYSERR_NOERROR) {
        close();
        return std::unexpected(PositionSourceError::kDeviceFailed);
    }
    return {};
}

void MidiDevice::close() {
    if (impl_->handle != nullptr) {
        midiInStop(impl_->handle);
        midiInReset(impl_->handle);
        midiInClose(impl_->handle);
        impl_->handle = nullptr;
    }
}

std::expected<std::size_t, PositionSourceError> MidiDevice::read(std::span<std::uint8_t> out,
                                                                 std::uint32_t timeout_ms) {
    std::unique_lock lock(impl_->mutex);
    impl_->arrived.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                            [this] { return impl_->gone || !impl_->bytes.empty(); });
    if (impl_->bytes.empty()) {
        if (impl_->gone) {
            return std::unexpected(PositionSourceError::kNoDevice);
        }
        return 0;
    }
    const auto count = (std::min)(out.size(), impl_->bytes.size());
    const auto end = impl_->bytes.begin() + static_cast<std::ptrdiff_t>(count);
    std::copy(impl_->bytes.begin(), end, out.begin());
    impl_->bytes.erase(impl_->bytes.begin(), end);
    return count;
}

struct GamepadDevice::Impl {
    DWORD index = 0;
    WORD buttons = 0;
};

GamepadDevice::GamepadDevice() : impl_(std::make_unique<Impl>()) {}
GamepadDevice::~GamepadDevice() = default;

std::expected<void, PositionSourceError> GamepadDevice::open(const std::string& id) {
    const auto number = number_after(id, kPadPrefix);
    XINPUT_STATE state{};
    if (!number || *number >= XUSER_MAX_COUNT || XInputGetState(*number, &state) != ERROR_SUCCESS) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    // A button held now is not a press.
    *impl_ = Impl{.index = *number, .buttons = state.Gamepad.wButtons};
    return {};
}

void GamepadDevice::close() {}

std::expected<void, PositionSourceError> GamepadDevice::read(GamepadState& state,
                                                             std::uint32_t timeout_ms) {
    Sleep(timeout_ms);  // XInput is polled; it has no event to wait on
    XINPUT_STATE now{};
    if (XInputGetState(impl_->index, &now) != ERROR_SUCCESS) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    state.left_x = stick(now.Gamepad.sThumbLX);
    state.left_y = stick(now.Gamepad.sThumbLY);  // XInput's axes already point up
    state.right_y = stick(now.Gamepad.sThumbRY);
    const auto pressed = static_cast<WORD>(now.Gamepad.wButtons & ~impl_->buttons);
    impl_->buttons = now.Gamepad.wButtons;
    state.next += (pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0 ? 1U : 0U;
    state.previous += (pressed & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0 ? 1U : 0U;
    state.release += (pressed & XINPUT_GAMEPAD_B) != 0 ? 1U : 0U;
    return {};
}

}  // namespace iclforge::audio::control
