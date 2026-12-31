#include "iclforge/sink/scheduled_sink.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

namespace iclforge::inline v1::sink {

namespace {

// Frames handed to the device at a time.
constexpr std::size_t kChunkFrames = 1024;
// Bursts the error is smoothed over, and the smoothed error (in frames, about a millisecond) from
// which the clock is followed.
constexpr double kSmoothing = 16.0;
constexpr double kTrimThresholdFrames = 48.0;

}  // namespace

ScheduledPcmSink::ScheduledPcmSink(std::unique_ptr<FrameDevice> device, Clock now_us, Options options)
    : device_(std::move(device)), now_us_(std::move(now_us)), options_(options) {
    if (options_.thread) {
        thread_ = std::thread([this] {
            while (!stopping_.load()) {
                (void)pump();
                std::this_thread::sleep_for(std::chrono::microseconds(options_.pump_interval_us));
            }
        });
    }
}

ScheduledPcmSink::~ScheduledPcmSink() {
    stopping_ = true;
    if (thread_.joinable()) {
        thread_.join();
    }
    device_->close();
}

bool ScheduledPcmSink::open(std::uint32_t sample_rate, std::uint16_t channels) {
    return channels == options_.layout.slots() && open(sample_rate, options_.layout);
}

bool ScheduledPcmSink::open(std::uint32_t sample_rate, const render::OutputLayout& layout) {
    const std::lock_guard lock(mutex_);
    if (sample_rate == 0 || layout.slots() == 0) {
        return false;
    }
    close_device_locked();
    failed_at_us_.reset();
    ended_ = false;
    finalized_ = false;
    stream_bursts_ = 0;
    smoothed_error_us_ = 0.0;
    rate_ = sample_rate;
    layout_ = layout;
    channels_ = layout.slots();
    // Nothing is playing for a ramp to be heard over.
    volume_now_ = volume_target_;
    pending_.clear();
    pending_offset_ = 0;
    next_frame_ = 0;
    written_frames_ = 0;
    cut_frames_ = 0;
    anchors_.clear();
    aligned_ = false;
    return true;
}

void ScheduledPcmSink::burst(std::int64_t local_time_us, std::uint64_t first_frame, std::uint64_t /*frames*/) {
    const std::lock_guard lock(mutex_);
    anchors_.push_back({first_frame - cut_frames_, local_time_us});
}

void ScheduledPcmSink::write(std::span<const float> interleaved) {
    const std::lock_guard lock(mutex_);
    if (channels_ == 0) {
        return;
    }
    const std::size_t from = pending_.size();
    pending_.insert(pending_.end(), interleaved.begin(), interleaved.end());
    if (options_.gain != 1.0F) {
        std::for_each(pending_.begin() + static_cast<std::ptrdiff_t>(from), pending_.end(),
                      [gain = options_.gain](float& sample) { sample *= gain; });
    }
    written_frames_ += interleaved.size() / channels_;
}

void ScheduledPcmSink::clear(std::uint64_t /*frames*/) {
    const std::lock_guard lock(mutex_);
    // What is queued is dropped; frames still to be written carry on from the stream's count, and
    // the next burst's anchor places them.
    next_frame_ = written_frames_;
    pending_.clear();
    pending_offset_ = 0;
    anchors_.clear();
    aligned_ = false;
    stream_bursts_ = 0;
    smoothed_error_us_ = 0.0;
    if (device_open_) {
        device_->flush();
    }
}

void ScheduledPcmSink::clear_from(std::int64_t local_time_us) {
    const std::lock_guard lock(mutex_);
    if (rate_ == 0) {
        return;
    }
    // The first frame waiting is due when the device has played what it holds, or by the anchor it is
    // at; each later anchor times the frames from it on.
    const std::int64_t rate = rate_;
    std::uint64_t cut = written_frames_;
    Anchor from{.first_frame = next_frame_, .due_us = now_us_()};
    if (device_open_) {
        from.due_us += static_cast<std::int64_t>(device_->pending_frames()) * 1'000'000 / rate;
    }
    const auto cut_between = [&](const Anchor& start, std::uint64_t end) {
        const std::int64_t before = std::max<std::int64_t>(0, local_time_us - start.due_us) * rate / 1'000'000;
        const std::uint64_t frame = start.first_frame + static_cast<std::uint64_t>(before);
        if (frame < end) {
            cut = std::min(cut, std::max(frame, next_frame_));
        }
    };
    for (const Anchor& anchor : anchors_) {
        if (anchor.first_frame > next_frame_) {
            cut_between(from, anchor.first_frame);
        }
        from = anchor;
    }
    cut_between(from, written_frames_);
    std::erase_if(anchors_, [cut](const Anchor& anchor) { return anchor.first_frame >= cut; });
    pending_.resize(pending_offset_ + (static_cast<std::size_t>(cut - next_frame_) * channels_));
    cut_frames_ += written_frames_ - cut;
    written_frames_ = cut;
}

// The stream ended: what is waiting is still played, then the device is let go.
void ScheduledPcmSink::close() {
    const std::lock_guard lock(mutex_);
    ended_ = true;
}

PlayStats ScheduledPcmSink::stats() const {
    const std::lock_guard lock(mutex_);
    PlayStats stats = stats_;
    stats.underruns = total_underruns_ + (device_open_ && !finalized_ ? counted_underruns() : 0);
    stats.pending_frames = channels_ == 0 ? 0 : (pending_.size() - pending_offset_) / channels_;
    return stats;
}

bool ScheduledPcmSink::idle() const {
    const std::lock_guard lock(mutex_);
    return pending_.size() == pending_offset_;
}

bool ScheduledPcmSink::pump() {
    const std::lock_guard lock(mutex_);
    return pump_locked();
}

void ScheduledPcmSink::set_volume(std::int32_t volume, bool muted) {
    const std::lock_guard lock(mutex_);
    const double level = static_cast<double>(std::clamp(volume, 0, 100)) / 100.0;
    volume_target_ = muted ? 0.0F : static_cast<float>(std::pow(level, 1.5));
}

void ScheduledPcmSink::set_paused(bool paused) {
    const std::lock_guard lock(mutex_);
    if (paused_ == paused) {
        return;
    }
    paused_ = paused;
    if (paused) {
        close_device_locked();
    } else {
        failed_at_us_.reset();
        drop_due_locked();
    }
}

bool ScheduledPcmSink::open_device_locked() {
    if (device_open_) {
        return true;
    }
    const std::int64_t now = now_us_();
    if (failed_at_us_ && now - *failed_at_us_ < options_.reopen_period_us) {
        return false;
    }
    if (!device_->open(rate_, layout_)) {
        failed_at_us_ = now;
        return false;
    }
    failed_at_us_.reset();
    device_open_ = true;
    return true;
}

void ScheduledPcmSink::close_device_locked() {
    if (device_open_) {
        if (!finalized_) {
            total_underruns_ += counted_underruns();
        }
        device_->close();
        device_open_ = false;
    }
    ignored_underruns_ = 0;
    idle_ = false;
    // The next burst played places the stream again.
    aligned_ = false;
    stream_bursts_ = 0;
    smoothed_error_us_ = 0.0;
}

void ScheduledPcmSink::drop_due_locked() {
    if (channels_ == 0) {
        return;
    }
    const std::int64_t now = now_us_();
    while (!anchors_.empty() && anchors_.front().due_us <= now) {
        anchors_.pop_front();
    }
    const std::uint64_t to =
        anchors_.empty() ? written_frames_ : std::max(next_frame_, anchors_.front().first_frame);
    pending_offset_ += static_cast<std::size_t>(to - next_frame_) * channels_;
    next_frame_ = to;
}

bool ScheduledPcmSink::submit_locked(std::span<const float> frames) {
    if (!open_device_locked()) {
        return false;
    }
    if (volume_now_ == volume_target_ && volume_now_ == 1.0F) {
        return device_->submit(frames);
    }
    const float step = 1.0F / std::max(1.0F, static_cast<float>(options_.volume_ramp_us) *
                                                 static_cast<float>(rate_) / 1e6F);
    scaled_.assign(frames.begin(), frames.end());
    float gain = volume_now_;
    for (std::size_t at = 0; at < scaled_.size(); at += channels_) {
        gain = gain < volume_target_ ? std::min(volume_target_, gain + step)
                                     : std::max(volume_target_, gain - step);
        for (std::size_t channel = 0; channel < channels_; ++channel) {
            scaled_[at + channel] *= gain;
        }
    }
    if (!device_->submit(scaled_)) {
        return false;
    }
    volume_now_ = gain;
    return true;
}

std::uint64_t ScheduledPcmSink::counted_underruns() const {
    const std::uint64_t all = device_->underruns();
    return all - ignored_underruns_ - (idle_ ? all - idle_mark_ : 0);
}

std::int64_t ScheduledPcmSink::horizon_locked() {
    // A device that has just been opened, or flushed, has none to state yet.
    if (const std::uint64_t delay = device_open_ ? device_->delay_frames() : 0; delay != 0) {
        device_delay_us_ = static_cast<std::int64_t>(delay * 1'000'000 / rate_);
    }
    return std::max(options_.horizon_us,
                    std::min(device_delay_us_ + options_.min_queue_us, options_.max_horizon_us));
}

bool ScheduledPcmSink::pump_locked() {
    bool worked = false;
    if (paused_) {
        drop_due_locked();
    } else if (device_open_ && !device_->running()) {
        // The device went away under the stream: its queue went with it.
        close_device_locked();
        failed_at_us_ = now_us_();
    }
    if (!device_open_ && failed_at_us_) {
        drop_due_locked();
    }
    if (device_open_ && idle_ && pending_.size() > pending_offset_) {
        ignored_underruns_ += device_->underruns() - idle_mark_;
        idle_ = false;
    }
    const std::size_t channels = channels_;
    const std::int64_t horizon = channels == 0 ? options_.horizon_us : horizon_locked();
    while (!paused_ && channels != 0 && pending_.size() > pending_offset_) {
        const std::int64_t now = now_us_();
        const std::size_t available = (pending_.size() - pending_offset_) / channels;
        if (!anchors_.empty() && anchors_.front().first_frame <= next_frame_) {
            const Anchor anchor = anchors_.front();
            // Not before it is within the horizon: the device would be holding it.
            if (anchor.due_us - now > horizon) {
                break;
            }
            // Opened now, so that the delay it adds is in the measure; the silence or the frames
            // that follow are queued at once.
            if (!open_device_locked()) {
                break;
            }
            const std::uint64_t held = device_->pending_frames();
            const std::int64_t heard_at = now + static_cast<std::int64_t>(held * 1'000'000 / rate_);
            // Frames that an earlier burst's correction dropped are past, and not this one's
            // lateness.
            const std::int64_t due =
                anchor.due_us +
                static_cast<std::int64_t>((next_frame_ - anchor.first_frame) * 1'000'000 / rate_);
            const std::int64_t error = heard_at - due;
            // The first burst of a stream has the device's start-up in it, and the next few are
            // the device settling: they place the stream, and the worst error is of the rest.
            const bool counted = stream_bursts_ >= options_.settle_bursts;
            // The stream's first burst is placed exactly; later ones within the tolerance are left.
            const std::int64_t tolerance = aligned_ ? options_.tolerance_us : 1'000;
            if (aligned_) {
                stats_.sync_error_us = error;
                if (counted && std::llabs(error) > std::llabs(stats_.worst_sync_error_us)) {
                    stats_.worst_sync_error_us = error;
                }
            }
            ++stream_bursts_;
            aligned_ = true;
            ++stats_.measured;
            if (std::llabs(error) > tolerance) {
                // A burst off its time once the stream has settled is a fault.
                stats_.corrected += counted ? 1 : 0;
                if (error > 0) {
                    // Late: skip what has already gone by.
                    const auto late = std::min<std::size_t>(
                        available, static_cast<std::size_t>(error * static_cast<std::int64_t>(rate_) / 1'000'000));
                    pending_offset_ += late * channels;
                    next_frame_ += late;
                    stats_.dropped_frames += late;
                } else {
                    const auto early = static_cast<std::size_t>(
                        std::min(-error, options_.max_silence_us) * static_cast<std::int64_t>(rate_) / 1'000'000);
                    const std::vector<float> silence(early * channels, 0.0F);
                    if (!submit_locked(silence)) {
                        break;
                    }
                    stats_.silence_frames += early;
                    worked = true;
                }
            }
            if (!counted || std::llabs(error) > tolerance) {
                smoothed_error_us_ = 0.0;
            } else {
                // Within the tolerance: follow the device's clock a frame or two at a time, from
                // the error smoothed over some bursts, so that its period does not move it.
                smoothed_error_us_ += (static_cast<double>(error) - smoothed_error_us_) / kSmoothing;
                const double off_frames = smoothed_error_us_ * rate_ / 1e6;
                if (std::fabs(off_frames) >= kTrimThresholdFrames) {
                    const auto step = static_cast<std::size_t>(std::min(4.0, std::ceil(std::fabs(off_frames) / 24.0)));
                    const double step_us = static_cast<double>(step) * 1e6 / rate_;
                    if (off_frames > 0) {
                        const std::size_t drop = std::min(step, available);
                        pending_offset_ += drop * channels;
                        next_frame_ += drop;
                        stats_.trimmed_frames += drop;
                        smoothed_error_us_ -= step_us;
                    } else {
                        const std::vector<float> silence(step * channels, 0.0F);
                        if (submit_locked(silence)) {
                            stats_.trimmed_frames += step;
                            smoothed_error_us_ += step_us;
                            worked = true;
                        }
                    }
                }
            }
            anchors_.pop_front();
            continue;
        }
        // Up to the next anchor, or a chunk.
        std::size_t frames = std::min(available, kChunkFrames);
        if (!anchors_.empty()) {
            frames = std::min<std::size_t>(frames, anchors_.front().first_frame - next_frame_);
        }
        const std::span<float> chunk(pending_.data() + pending_offset_, frames * channels);
        if (options_.hold != nullptr && options_.hold->held(now)) {
            std::fill(chunk.begin(), chunk.end(), 0.0F);
        }
        if (!submit_locked(chunk)) {
            break;
        }
        pending_offset_ += frames * channels;
        next_frame_ += frames;
        worked = true;
    }
    if (device_open_ && !idle_ && worked && pending_.size() == pending_offset_) {
        idle_ = true;
        idle_mark_ = device_->underruns();
    }
    if (ended_ && device_open_ && pending_.size() == pending_offset_) {
        if (!finalized_) {
            total_underruns_ += counted_underruns();
            finalized_ = true;
        }
        if (device_->pending_frames() == 0) {
            device_->close();
            device_open_ = false;
        }
    }
    if (pending_offset_ > 0 && pending_offset_ == pending_.size()) {
        pending_.clear();
        pending_offset_ = 0;
    } else if (pending_offset_ > (1U << 20)) {
        pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(pending_offset_));
        pending_offset_ = 0;
    }
    return worked;
}

}  // namespace iclforge::sink
