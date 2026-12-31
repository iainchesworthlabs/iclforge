#include "../control_input.hpp"

#include <algorithm>
#include <charconv>
#include <condition_variable>
#include <chrono>
#include <deque>
#include <iterator>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>
#include <IOKit/hid/IOHIDLib.h>

// macOS: CoreMIDI sources and IOKit's HID manager. The GameController framework would name the
// buttons itself, but it delivers through the main thread's run loop, which a command-line program
// does not run; IOHIDManager runs on whichever run loop it is given, here the reading thread's.

namespace iclforge::inline v1::audio::control {

namespace {

constexpr std::string_view kMidiPrefix = "coremidi:";
constexpr std::string_view kPadPrefix = "hid:";

template <typename Number>
std::optional<Number> number_after(std::string_view id, std::string_view prefix) {
    if (!id.starts_with(prefix)) {
        return std::nullopt;
    }
    id.remove_prefix(prefix.size());
    Number value = 0;
    const auto [at, error] = std::from_chars(id.data(), id.data() + id.size(), value);
    return error == std::errc{} && at == id.data() + id.size() ? std::optional{value}
                                                               : std::nullopt;
}

std::string utf8(CFStringRef text) {
    if (text == nullptr) {
        return {};
    }
    std::string out(static_cast<std::size_t>(CFStringGetMaximumSizeForEncoding(
                        CFStringGetLength(text), kCFStringEncodingUTF8)) +
                        1,
                    '\0');
    if (!CFStringGetCString(text, out.data(), static_cast<CFIndex>(out.size()),
                            kCFStringEncodingUTF8)) {
        return {};
    }
    out.resize(std::char_traits<char>::length(out.c_str()));
    return out;
}

std::optional<MIDIEndpointRef> midi_source(SInt32 unique_id) {
    for (ItemCount i = 0; i < MIDIGetNumberOfSources(); ++i) {
        const auto source = MIDIGetSource(i);
        SInt32 id = 0;
        if (MIDIObjectGetIntegerProperty(source, kMIDIPropertyUniqueID, &id) == noErr &&
            id == unique_id) {
            return source;
        }
    }
    return std::nullopt;
}

int hid_number(IOHIDDeviceRef device, CFStringRef key) {
    const auto property = IOHIDDeviceGetProperty(device, key);
    int value = 0;
    if (property != nullptr && CFGetTypeID(property) == CFNumberGetTypeID()) {
        CFNumberGetValue(static_cast<CFNumberRef>(property), kCFNumberIntType, &value);
    }
    return value;
}

// A manager that matches gamepads and joysticks. The caller releases it.
IOHIDManagerRef pad_manager() {
    const auto manager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
    const int page = kHIDPage_GenericDesktop;
    CFTypeRef matches[2]{};
    const int usages[2]{kHIDUsage_GD_GamePad, kHIDUsage_GD_Joystick};
    for (std::size_t i = 0; i < std::size(usages); ++i) {
        const auto page_number = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &page);
        const auto usage_number = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &usages[i]);
        const void* keys[2]{CFSTR(kIOHIDDeviceUsagePageKey), CFSTR(kIOHIDDeviceUsageKey)};
        const void* values[2]{page_number, usage_number};
        matches[i] =
            CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2, &kCFTypeDictionaryKeyCallBacks,
                               &kCFTypeDictionaryValueCallBacks);
        CFRelease(page_number);
        CFRelease(usage_number);
    }
    const auto array = CFArrayCreate(kCFAllocatorDefault, matches, 2, &kCFTypeArrayCallBacks);
    IOHIDManagerSetDeviceMatchingMultiple(manager, array);
    CFRelease(array);
    CFRelease(matches[0]);
    CFRelease(matches[1]);
    return manager;
}

std::vector<IOHIDDeviceRef> pads(IOHIDManagerRef manager) {
    std::vector<IOHIDDeviceRef> out;
    if (const auto set = IOHIDManagerCopyDevices(manager)) {
        std::vector<const void*> found(static_cast<std::size_t>(CFSetGetCount(set)));
        CFSetGetValues(set, found.data());
        for (const auto* device : found) {
            out.push_back(static_cast<IOHIDDeviceRef>(const_cast<void*>(device)));
        }
        CFRelease(set);  // the manager keeps the devices for as long as it lives
    }
    std::ranges::sort(out, {}, [](IOHIDDeviceRef device) {
        return hid_number(device, CFSTR(kIOHIDLocationIDKey));
    });
    return out;
}

}  // namespace

bool supported() {
    return true;
}

std::vector<ControlInput> midi_devices() {
    std::vector<ControlInput> out;
    for (ItemCount i = 0; i < MIDIGetNumberOfSources(); ++i) {
        const auto source = MIDIGetSource(i);
        SInt32 id = 0;
        CFStringRef name = nullptr;
        if (MIDIObjectGetIntegerProperty(source, kMIDIPropertyUniqueID, &id) != noErr) {
            continue;
        }
        MIDIObjectGetStringProperty(source, kMIDIPropertyDisplayName, &name);
        out.push_back({.id = std::string{kMidiPrefix} + std::to_string(id), .name = utf8(name)});
        if (name != nullptr) {
            CFRelease(name);
        }
    }
    return out;
}

std::vector<ControlInput> gamepad_devices() {
    std::vector<ControlInput> out;
    const auto manager = pad_manager();
    for (const auto device : pads(manager)) {
        const auto product = IOHIDDeviceGetProperty(device, CFSTR(kIOHIDProductKey));
        const bool named = product != nullptr && CFGetTypeID(product) == CFStringGetTypeID();
        out.push_back({.id = std::string{kPadPrefix} +
                             std::to_string(hid_number(device, CFSTR(kIOHIDLocationIDKey))),
                       .name = named ? utf8(static_cast<CFStringRef>(product)) : "controller"});
    }
    CFRelease(manager);
    return out;
}

struct MidiDevice::Impl {
    MIDIClientRef client = 0;
    MIDIPortRef port = 0;
    SInt32 unique_id = 0;
    std::mutex mutex;
    std::condition_variable arrived;
    std::deque<std::uint8_t> bytes;

    // On CoreMIDI's own receive thread.
    static void receive(const MIDIPacketList* list, void* context, void* /*source*/) {
        auto& self = *static_cast<Impl*>(context);
        {
            const std::lock_guard lock(self.mutex);
            const auto* packet = &list->packet[0];
            for (UInt32 i = 0; i < list->numPackets; ++i) {
                self.bytes.insert(self.bytes.end(), packet->data, packet->data + packet->length);
                packet = MIDIPacketNext(packet);
            }
        }
        self.arrived.notify_one();
    }
};

MidiDevice::MidiDevice() : impl_(std::make_unique<Impl>()) {}
MidiDevice::~MidiDevice() {
    close();
}

std::expected<void, PositionSourceError> MidiDevice::open(const std::string& id) {
    close();
    const auto unique_id = number_after<SInt32>(id, kMidiPrefix);
    const auto source = unique_id ? midi_source(*unique_id) : std::nullopt;
    if (!source) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    impl_->unique_id = *unique_id;
    if (MIDIClientCreate(CFSTR("Forge"), nullptr, nullptr, &impl_->client) != noErr ||
        MIDIInputPortCreate(impl_->client, CFSTR("Object positions"), &Impl::receive, impl_.get(),
                            &impl_->port) != noErr ||
        MIDIPortConnectSource(impl_->port, *source, nullptr) != noErr) {
        close();
        return std::unexpected(PositionSourceError::kDeviceFailed);
    }
    return {};
}

void MidiDevice::close() {
    if (impl_->port != 0) {
        MIDIPortDispose(impl_->port);
        impl_->port = 0;
    }
    if (impl_->client != 0) {
        MIDIClientDispose(impl_->client);
        impl_->client = 0;
    }
    const std::lock_guard lock(impl_->mutex);
    impl_->bytes.clear();
}

std::expected<std::size_t, PositionSourceError> MidiDevice::read(std::span<std::uint8_t> out,
                                                                 std::uint32_t timeout_ms) {
    std::unique_lock lock(impl_->mutex);
    if (!impl_->arrived.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                                 [this] { return !impl_->bytes.empty(); })) {
        lock.unlock();
        // A connected port says nothing when its source is removed.
        if (!midi_source(impl_->unique_id)) {
            return std::unexpected(PositionSourceError::kNoDevice);
        }
        return 0;
    }
    const auto count = std::min(out.size(), impl_->bytes.size());
    const auto end = impl_->bytes.begin() + static_cast<std::ptrdiff_t>(count);
    std::copy(impl_->bytes.begin(), end, out.begin());
    impl_->bytes.erase(impl_->bytes.begin(), end);
    return count;
}

struct GamepadDevice::Impl {
    IOHIDManagerRef manager = nullptr;
    IOHIDDeviceRef device = nullptr;  // owned by the manager
    CFRunLoopRef loop = nullptr;      // the reading thread's, once it has read
    GamepadState now{};
    bool gone = false;
    // HID gives buttons numbers, not names. Sony's pads count square, cross, circle, triangle; the
    // rest, over Bluetooth, follow the Xbox order with two numbers left out.
    std::uint32_t button_release = 2;
    std::uint32_t button_previous = 7;
    std::uint32_t button_next = 8;

    static void value(void* context, IOReturn /*result*/, void* /*sender*/, IOHIDValueRef value) {
        auto& self = *static_cast<Impl*>(context);
        const auto element = IOHIDValueGetElement(value);
        const auto page = IOHIDElementGetUsagePage(element);
        const auto usage = IOHIDElementGetUsage(element);
        const auto reading = IOHIDValueGetIntegerValue(value);
        if (page == kHIDPage_GenericDesktop) {
            const auto low = IOHIDElementGetLogicalMin(element);
            const auto high = IOHIDElementGetLogicalMax(element);
            if (high <= low) {
                return;
            }
            const double axis =
                2.0 * static_cast<double>(reading - low) / static_cast<double>(high - low) - 1.0;
            if (usage == kHIDUsage_GD_X) {
                self.now.left_x = axis;
            } else if (usage == kHIDUsage_GD_Y) {
                self.now.left_y = -axis;  // HID's axes point down
            } else if (usage == kHIDUsage_GD_Rz) {
                self.now.right_y = -axis;
            }
        } else if (page == kHIDPage_Button && reading != 0) {
            self.now.release += usage == self.button_release ? 1U : 0U;
            self.now.previous += usage == self.button_previous ? 1U : 0U;
            self.now.next += usage == self.button_next ? 1U : 0U;
        }
    }

    static void removed(void* context, IOReturn /*result*/, void* /*sender*/) {
        static_cast<Impl*>(context)->gone = true;
    }
};

GamepadDevice::GamepadDevice() : impl_(std::make_unique<Impl>()) {}
GamepadDevice::~GamepadDevice() {
    close();
}

std::expected<void, PositionSourceError> GamepadDevice::open(const std::string& id) {
    close();
    const auto location = number_after<int>(id, kPadPrefix);
    if (!location) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    *impl_ = Impl{};
    impl_->manager = pad_manager();
    for (const auto device : pads(impl_->manager)) {
        if (hid_number(device, CFSTR(kIOHIDLocationIDKey)) == *location) {
            impl_->device = device;
            break;
        }
    }
    if (impl_->device == nullptr) {
        close();
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    if (IOHIDDeviceOpen(impl_->device, kIOHIDOptionsTypeNone) != kIOReturnSuccess) {
        impl_->device = nullptr;
        close();
        return std::unexpected(PositionSourceError::kDeviceFailed);
    }
    constexpr int kSony = 0x054C;
    if (hid_number(impl_->device, CFSTR(kIOHIDVendorIDKey)) == kSony) {
        impl_->button_release = 3;
        impl_->button_previous = 5;
        impl_->button_next = 6;
    }
    return {};
}

void GamepadDevice::close() {
    if (impl_->device != nullptr) {
        if (impl_->loop != nullptr) {
            IOHIDDeviceRegisterInputValueCallback(impl_->device, nullptr, nullptr);
            IOHIDDeviceRegisterRemovalCallback(impl_->device, nullptr, nullptr);
            IOHIDDeviceUnscheduleFromRunLoop(impl_->device, impl_->loop, kCFRunLoopDefaultMode);
        }
        IOHIDDeviceClose(impl_->device, kIOHIDOptionsTypeNone);
        impl_->device = nullptr;
    }
    if (impl_->loop != nullptr) {
        CFRelease(impl_->loop);
        impl_->loop = nullptr;
    }
    if (impl_->manager != nullptr) {
        CFRelease(impl_->manager);
        impl_->manager = nullptr;
    }
}

std::expected<void, PositionSourceError> GamepadDevice::read(GamepadState& state,
                                                             std::uint32_t timeout_ms) {
    if (impl_->device == nullptr) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    if (impl_->loop == nullptr) {
        // open() may run on another thread; callbacks have to arrive on this one.
        impl_->loop = static_cast<CFRunLoopRef>(const_cast<void*>(CFRetain(CFRunLoopGetCurrent())));
        IOHIDDeviceRegisterInputValueCallback(impl_->device, &Impl::value, impl_.get());
        IOHIDDeviceRegisterRemovalCallback(impl_->device, &Impl::removed, impl_.get());
        IOHIDDeviceScheduleWithRunLoop(impl_->device, impl_->loop, kCFRunLoopDefaultMode);
    }
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, timeout_ms / 1000.0, false);
    if (impl_->gone) {
        return std::unexpected(PositionSourceError::kNoDevice);
    }
    state.left_x = impl_->now.left_x;
    state.left_y = impl_->now.left_y;
    state.right_y = impl_->now.right_y;
    state.next += std::exchange(impl_->now.next, 0U);
    state.previous += std::exchange(impl_->now.previous, 0U);
    state.release += std::exchange(impl_->now.release, 0U);
    return {};
}

}  // namespace iclforge::audio::control
