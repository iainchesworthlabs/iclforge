#include "output_watch.hpp"

#include <algorithm>
#include <utility>

// See output_watch.hpp. std::thread and a flag, not std::jthread, for the reason
// libs/audio/src/render_devices.cpp gives: the engine is built for platforms whose C++ library has
// no <stop_token>.

namespace iclforge::inline v1::hearth {

namespace {

[[nodiscard]] bool same(const OutputWatch::Descriptor& a, const OutputWatch::Descriptor& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    if (!a) {
        return a.error() == b.error();
    }
    return a->pcm == b->pcm && a->ac3 == b->ac3 && a->eac3 == b->eac3 && a->mat == b->mat &&
           a->max_pcm_channels == b->max_pcm_channels &&
           a->pcm_sample_rates_hz == b->pcm_sample_rates_hz;
}

}  // namespace

OutputWatch::OutputWatch(Options options, Sources sources, std::function<void()> changed)
    : options_(options),
      descriptor_(sources.descriptor ? std::move(sources.descriptor)
                                     : [](const std::string& id) {
                                           return audio::read_sink_capabilities(id);
                                       }),
      changed_(std::move(changed)) {
    worker_ = std::thread([this] { run(); });
    if (sources.platform_events) {
        // A backend with no events refuses, and the descriptors are then all there is.
        (void)watcher_.start([this](const audio::DeviceChangeEvent& event) {
            // Where sound is recorded from is nothing to an output.
            if (event.change != audio::DeviceChange::kDefaultCaptureChanged) {
                notify();
            }
        });
    }
}

OutputWatch::~OutputWatch() {
    watcher_.stop();
    {
        const std::scoped_lock lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void OutputWatch::watch(std::vector<std::string> ids, std::string absent) {
    const std::scoped_lock lock(mutex_);
    ids_ = std::move(ids);
    absent_ = std::move(absent);
}

void OutputWatch::notify() {
    {
        const std::scoped_lock lock(mutex_);
        ++events_;
    }
    wake_.notify_all();
}

bool OutputWatch::read_descriptors() {
    std::vector<std::string> ids;
    std::string absent;
    {
        const std::scoped_lock lock(mutex_);
        ids = ids_;
        absent = absent_;
    }
    std::map<std::string, Descriptor> now;
    bool differs = false;
    for (std::string& id : ids) {
        Descriptor reading = descriptor_(id);
        const auto before = read_.find(id);
        differs = differs || (before != read_.end() ? !same(before->second, reading)
                                                    : id == absent && reading.has_value());
        now.insert_or_assign(std::move(id), std::move(reading));
    }
    read_ = std::move(now);
    return differs;
}

void OutputWatch::run() {
    std::uint64_t reported = 0;
    for (;;) {
        std::uint64_t seen = 0;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, options_.poll, [&] { return stopping_ || events_ != reported; });
            if (stopping_) {
                return;
            }
            seen = events_;
        }
        if (!read_descriptors() && seen == reported) {
            continue;
        }
        // Until nothing has happened for `settle`, so that one receiver is one change.
        for (bool quiet = false; !quiet;) {
            std::unique_lock lock(mutex_);
            const bool woken = wake_.wait_for(lock, options_.settle,
                                              [&] { return stopping_ || events_ != seen; });
            if (stopping_) {
                return;
            }
            seen = events_;
            lock.unlock();
            quiet = !read_descriptors() && !woken;
        }
        reported = seen;
        changed_();
    }
}

}  // namespace iclforge::hearth
