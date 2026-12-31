#include "iclforge/audio/live_positions.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "control/control_input.hpp"
#include "control/control_mapping.hpp"
#include "iclforge/objects/scene_osc.hpp"
#include "net/udp_socket.hpp"

namespace iclforge::inline v1::audio {

std::string_view describe(PositionSourceError error) {
    switch (error) {
        case PositionSourceError::kBadAddress:
            return "not a valid IPv4 dotted-quad address";
        case PositionSourceError::kSocketFailed:
            return "the socket layer failed";
        case PositionSourceError::kBindFailed:
            return "bind failed - the port may already be in use";
        case PositionSourceError::kAlreadyRunning:
            return "already listening";
        case PositionSourceError::kUnsupported:
            return "MIDI and game controllers are not supported on this platform";
        case PositionSourceError::kNoDevice:
            return "no such device";
        case PositionSourceError::kDeviceFailed:
            return "the device could not be opened - another program may have it, or this user may "
                   "not have access to it";
    }
    return "unknown error";
}

namespace {

// The largest legal UDP payload (65,507 bytes for IPv4) rounded up to a
// round number - UDP's own 16-bit length field means nothing legal is ever
// larger, which is what UdpSocket::recv's own "cannot silently truncate"
// contract relies on.
constexpr std::size_t kRecvBufferSize = 65535;
// How often the receiver thread wakes to re-check whether it should stop,
// while nothing has arrived - short enough that stop() returns promptly
// (see LivePositionSource::stop's own comment), long enough not to spin.
constexpr std::uint32_t kRecvTimeoutMs = 250;
// How often a controller's sticks are read. An encoder frame is 32 ms at 48 kHz, so every frame
// finds a position newer than the last.
constexpr std::uint32_t kControllerPollMs = 10;
// The longest step a controller may move an object by, whatever the scheduler did in between.
constexpr double kMaxControllerStep = 0.1;
// How often an unplugged device is tried again.
constexpr int kReopenIntervalMs = 500;

PositionSourceError map_error(UdpSocketError error) {
    switch (error) {
        case UdpSocketError::kBadAddress:
            return PositionSourceError::kBadAddress;
        case UdpSocketError::kSocketFailed:
            return PositionSourceError::kSocketFailed;
        case UdpSocketError::kBindFailed:
            return PositionSourceError::kBindFailed;
    }
    return PositionSourceError::kSocketFailed;
}

}  // namespace

struct LivePositionSource::Impl {
    explicit Impl(std::size_t objects) : pending(objects), recv_buffer(kRecvBufferSize) {}

    UdpSocket socket;
    std::thread thread;
    std::atomic_bool running{false};

    // Everything below is touched by both the receiver thread (merging a
    // parsed packet in) and drain_into (reading and clearing it) - guarded
    // by the same mutex the GUI's own live_object_mutex_ uses for the
    // identical writer-thread/frame-reader-thread shape
    // (apps/forge/gui/src/encoder_controller.hpp), just with the roles that precedent
    // already establishes generalised to a network source instead of a
    // Q_INVOKABLE call from the GUI thread.
    mutable std::mutex mutex;
    // One slot per object, sized ONCE here - never grown, so drain_into
    // never allocates. A slot holds whatever fields have arrived and not
    // yet been applied: a gain/lfe-only update stays pending (not applied,
    // not dropped) until a position finally arrives for the same object,
    // per iclforge::objects::oba::apply's own contract.
    std::vector<std::optional<iclforge::objects::oba::SceneOscUpdate>> pending;
    PositionSourceStats stats;

    // Reused every recv() call rather than allocated per datagram - this is
    // the receiver thread, not the render path, but there is no reason to
    // allocate here either.
    std::vector<std::byte> recv_buffer;

    void merge(const iclforge::objects::oba::SceneOscUpdate& update) {
        // Not locked here - the caller (run()) already holds `mutex` for the
        // whole batch a single datagram produced, so one packet's messages
        // are merged atomically with respect to a concurrent drain_into.
        if (update.object >= pending.size()) {
            ++stats.messages_dropped;  // an address this session has no slot for
            return;
        }
        if (update.release) {
            pending[update.object] = iclforge::objects::oba::SceneOscUpdate{.object = update.object, .release = true};
            return;
        }
        auto& slot = pending[update.object];
        if (!slot || slot->release) {
            slot = iclforge::objects::oba::SceneOscUpdate{.object = update.object};
        }
        if (update.position) {
            slot->position = update.position;
        }
        if (update.gain) {
            slot->gain = update.gain;
        }
        if (update.lfe_send) {
            slot->lfe_send = update.lfe_send;
        }
    }

    void run() {
        while (running.load(std::memory_order_relaxed)) {
            const auto got = socket.recv(recv_buffer, kRecvTimeoutMs);
            if (!got) {
                continue;  // timeout - loop back and re-check `running`
            }
            // Allocates (parse_osc_packet's own vector) - fine here, this is
            // the receiver thread, never the audio/encode path drain_into
            // runs on.
            iclforge::objects::oba::OscParseStats parse_stats;
            const auto updates = iclforge::objects::oba::parse_osc_packet(
                std::span{recv_buffer}.first(*got), &parse_stats);

            const std::lock_guard<std::mutex> lock(mutex);
            ++stats.datagrams;
            stats.packets_rejected += parse_stats.packets_rejected;
            stats.messages_dropped += parse_stats.messages_dropped;
            for (const auto& update : updates) {
                merge(update);
            }
        }
    }

    std::vector<iclforge::objects::oba::Position> starts(
        std::span<const iclforge::objects::oba::Position> initial) const {
        std::vector<iclforge::objects::oba::Position> out(pending.size(),
                                                          {.x = 0.5, .y = 0.5, .z = 0.0});
        std::ranges::copy(initial.first(std::min(initial.size(), out.size())), out.begin());
        return out;
    }

    // Reads `device` until told to stop, opening it again whenever it goes away. `take` returns
    // false once a read has failed.
    void run_device(auto& device, const std::string& id, auto take) {
        while (running.load(std::memory_order_relaxed)) {
            if (take()) {
                continue;
            }
            {
                const std::lock_guard<std::mutex> lock(mutex);
                stats.connected = false;
            }
            bool open = false;
            for (int waited = 0; !open && running.load(std::memory_order_relaxed); waited += 50) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                open = waited % kReopenIntervalMs == 0 && device.open(id).has_value();
            }
            if (open) {
                const std::lock_guard<std::mutex> lock(mutex);
                stats.connected = true;
            }
        }
        device.close();
    }

    void run_midi(control::MidiDevice& device, const std::string& id,
                  control::MidiPositionMap map) {
        control::MidiParser parser;
        std::array<std::uint8_t, 256> bytes{};
        run_device(device, id, [&] {
            const auto got = device.read(bytes, kRecvTimeoutMs);
            if (!got) {
                parser = {};  // whatever arrives next is not the rest of this message
                return false;
            }
            const std::lock_guard<std::mutex> lock(mutex);
            for (const auto byte : std::span{bytes}.first(*got)) {
                const auto change = parser.push(byte);
                if (!change) {
                    continue;
                }
                ++stats.datagrams;
                if (const auto update = map.apply(*change)) {
                    merge(*update);
                } else {
                    ++stats.messages_dropped;
                }
            }
            return true;
        });
    }

    void run_controller(control::GamepadDevice& device, const std::string& id,
                        control::GamepadPositionMap map) {
        control::GamepadState state;
        auto last = std::chrono::steady_clock::now();
        run_device(device, id, [&] {
            if (!device.read(state, kControllerPollMs)) {
                // The sticks of a controller that has gone are not still pushed over. The press
                // counts stay: only a change in them means anything.
                state.left_x = 0.0;
                state.left_y = 0.0;
                state.right_y = 0.0;
                return false;
            }
            const auto now = std::chrono::steady_clock::now();
            const double seconds = std::chrono::duration<double>(now - last).count();
            last = now;
            const auto update = map.step(state, std::min(seconds, kMaxControllerStep));
            const std::lock_guard<std::mutex> lock(mutex);
            stats.selected_object = map.selected();
            if (update) {
                ++stats.datagrams;
                merge(*update);
            }
            return true;
        });
    }
};

std::vector<ControlInput> midi_inputs() {
    return control::midi_devices();
}
std::vector<ControlInput> game_controllers() {
    return control::gamepad_devices();
}

std::optional<ControlInput> find_control_input(std::span<const ControlInput> inputs,
                                               std::string_view selector) {
    if (selector.empty()) {
        return std::nullopt;
    }
    if (selector.starts_with('/')) {
        return ControlInput{.id = std::string{selector}, .name = std::string{selector}};
    }
    std::size_t index = 0;
    const char* const end = selector.data() + selector.size();
    if (const auto [at, error] = std::from_chars(selector.data(), end, index);
        error == std::errc{} && at == end) {
        return index < inputs.size() ? std::optional{inputs[index]} : std::nullopt;
    }
    if (const auto exact = std::ranges::find(inputs, selector, &ControlInput::id);
        exact != inputs.end()) {
        return *exact;
    }
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    const auto named = std::ranges::find_if(inputs, [&](const ControlInput& input) {
        return !std::ranges::search(input.name, selector, {}, lower, lower).empty();
    });
    return named != inputs.end() ? std::optional{*named} : std::nullopt;
}

LivePositionSource::LivePositionSource(std::size_t objects)
    : impl_(std::make_unique<Impl>(objects)) {}

LivePositionSource::~LivePositionSource() { stop(); }

std::expected<void, PositionSourceError> LivePositionSource::start(std::string_view bind_address,
                                                                    std::uint16_t port) {
    if (impl_->running.load(std::memory_order_relaxed)) {
        return std::unexpected(PositionSourceError::kAlreadyRunning);
    }
    const auto bound = impl_->socket.bind(bind_address, port);
    if (!bound) {
        return std::unexpected(map_error(bound.error()));
    }
    impl_->running.store(true, std::memory_order_relaxed);
    impl_->thread = std::thread{[this] { impl_->run(); }};
    return {};
}

std::expected<void, PositionSourceError> LivePositionSource::start_midi(
    const std::string& id, std::span<const iclforge::objects::oba::Position> initial) {
    if (running()) {
        return std::unexpected(PositionSourceError::kAlreadyRunning);
    }
    auto device = std::make_unique<control::MidiDevice>();
    if (const auto opened = device->open(id); !opened) {
        return std::unexpected(opened.error());
    }
    impl_->running.store(true, std::memory_order_relaxed);
    impl_->thread = std::thread{[this, id, device = std::move(device),
                                 map = control::MidiPositionMap{impl_->starts(initial)}] {
        impl_->run_midi(*device, id, map);
    }};
    return {};
}

std::expected<void, PositionSourceError> LivePositionSource::start_game_controller(
    const std::string& id, std::span<const iclforge::objects::oba::Position> initial) {
    if (running()) {
        return std::unexpected(PositionSourceError::kAlreadyRunning);
    }
    auto device = std::make_unique<control::GamepadDevice>();
    if (const auto opened = device->open(id); !opened) {
        return std::unexpected(opened.error());
    }
    impl_->running.store(true, std::memory_order_relaxed);
    impl_->thread = std::thread{[this, id, device = std::move(device),
                                 map = control::GamepadPositionMap{impl_->starts(initial)}] {
        impl_->run_controller(*device, id, map);
    }};
    return {};
}

void LivePositionSource::stop() {
    // exchange(false) rather than a plain store(): this must be safe to call
    // unconditionally (the destructor does, whether or not start() ever
    // succeeded), and only actually joins when a thread was really started.
    if (impl_->running.exchange(false, std::memory_order_relaxed) && impl_->thread.joinable()) {
        // The receiver thread notices within kRecvTimeoutMs (its recv()
        // call returns on timeout and re-checks `running`), so this joins
        // in well under a second rather than needing a wakeup datagram or a
        // socket shutdown() trick.
        impl_->thread.join();
    }
    impl_->socket.close();
}

bool LivePositionSource::running() const {
    return impl_->running.load(std::memory_order_relaxed);
}

std::uint16_t LivePositionSource::local_port() const { return impl_->socket.local_port(); }

PositionSourceStats LivePositionSource::stats() const {
    const std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->stats;
}

void LivePositionSource::drain_into(iclforge::objects::oba::SceneCursor& cursor, double time_s) {
    const std::lock_guard<std::mutex> lock(impl_->mutex);
    for (std::size_t i = 0; i < impl_->pending.size(); ++i) {
        auto& slot = impl_->pending[i];
        if (!slot) {
            continue;
        }
        if (slot->release) {
            cursor.release(i);
            slot.reset();
            continue;
        }
        // ALREADY rotated (ObjectScene::evaluate's own contract) - passed to
        // apply() as the base whose gain/lfe_send/extent carry through, and
        // NEVER as the position to push; see apply()'s own header comment
        // for why reusing it there would rotate the scene's orientation
        // onto a live object twice.
        const auto base = cursor.scene().evaluate(i, time_s);
        if (const auto merged = iclforge::objects::oba::apply(*slot, base)) {
            cursor.push({.object = i, .placement = *merged});
            ++impl_->stats.updates_applied;
            // Consumed: the cursor now holds this value durably (it keeps
            // reporting it until release()d or overwritten), so there is
            // nothing left to reapply next frame. A slot that stays pending
            // (gain/lfe with no position yet) is deliberately left alone -
            // it is retried, not dropped, on the next call.
            slot.reset();
        }
    }
}

}  // namespace iclforge::audio
