#include "iclforge/audio/device_watcher.hpp"

#include <alsa/asoundlib.h>

#include <atomic>
#include <cstdint>
#include <utility>

#include "alsa_support.hpp"
#include "candidates.hpp"
#include "device_events.hpp"
#include "device_names.hpp"

// The ALSA device watcher: device_events.hpp says how it hears of a change,
// and this file supplies the list it compares - the ids the two enumerations
// report, from the same card walk, without opening a single PCM. An
// enumeration opens every one to learn its formats, which here would take a
// device away from an application about to use it.
//
// Two of the five events never come from here. A capture default does not
// move, because it is always ALSA's own `default` PCM. And an endpoint has no
// state to change: it is in the list or it is not.

namespace iclforge::inline v1::audio {

namespace {

alsa::DeviceSet list_devices(int preferred_card) {
    alsa::DeviceSet devices;
    const auto candidates = alsa::find_candidates(alsa::Include::kEveryPlaybackPcm);
    for (const auto& candidate : candidates) {
        devices.render.push_back(candidate.name);
    }
    if (const auto index = alsa::default_candidate(candidates, preferred_card)) {
        devices.default_render = candidates[*index].name;
    }
    alsa::for_each_pcm(SND_PCM_STREAM_CAPTURE, [&devices](const alsa::PcmEntry& entry) {
        devices.capture.push_back(alsa::hw_device_name(entry.card_id, entry.device));
    });
    return devices;
}

}  // namespace

std::string_view describe(DeviceWatchError error) {
    switch (error) {
        case DeviceWatchError::kNoBackend:
            return "no device-notification backend on this platform";
        case DeviceWatchError::kComFailure:
            return "the kernel refused to watch the sound devices";
        case DeviceWatchError::kAlreadyRunning:
            return "the device watcher is already running";
    }
    return "unknown device watch error";
}

struct DeviceWatcher::Impl {
    Callback callback;
    std::atomic_bool running{false};
    std::atomic<std::uint64_t> events_delivered{0};
    // Last, so that its thread has ended before what the callback uses goes.
    alsa::DeviceEvents events;
};

DeviceWatcher::DeviceWatcher() : impl_(std::make_unique<Impl>()) {}

DeviceWatcher::~DeviceWatcher() {
    stop();
}

std::expected<void, DeviceWatchError> DeviceWatcher::start(Callback callback) {
    if (running()) {
        return std::unexpected(DeviceWatchError::kAlreadyRunning);
    }
    impl_->callback = std::move(callback);
    impl_->events_delivered.store(0, std::memory_order_relaxed);
    // Read once, here: alsa-lib's configuration tree is not safe to load from
    // the watching thread while the caller enumerates, and a card arriving
    // does not change it.
    const int preferred_card = alsa::default_card();
    Impl* impl = impl_.get();
    if (!impl_->events.start(
            "/dev/snd", [preferred_card] { return list_devices(preferred_card); },
            [impl](const DeviceChangeEvent& event) {
                impl->events_delivered.fetch_add(1, std::memory_order_relaxed);
                if (impl->callback) {
                    impl->callback(event);
                }
            })) {
        return std::unexpected(DeviceWatchError::kComFailure);
    }
    impl_->running.store(true, std::memory_order_release);
    return {};
}

void DeviceWatcher::stop() {
    // Joins the watching thread, so no callback is in flight once it returns.
    impl_->events.stop();
    impl_->running.store(false, std::memory_order_release);
}

bool DeviceWatcher::running() const {
    return impl_->running.load(std::memory_order_acquire);
}

DeviceWatchStats DeviceWatcher::stats() const {
    return {.events_delivered = impl_->events_delivered.load(std::memory_order_relaxed)};
}

}  // namespace iclforge::audio
