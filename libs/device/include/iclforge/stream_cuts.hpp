#pragma once

// stream/clear with a time, for a player whose chunks wait in a queue: the server takes back what plays
// from that time on, and what it sends next replaces it. A queue cannot be searched for the chunks to
// drop, so each chunk carries the count of cuts made before it was queued, and the task that plays asks
// here, as a chunk comes out, how much of it the later cuts left. Standard library only, so that the host
// tests it (libs/device/tests/test_stream_cuts.cpp).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace iclforge::inline v1 {

class StreamCuts {
   public:
    // How many cuts are remembered. A queue holds a few seconds of audio and a server cuts at a seek or a
    // skip; a chunk older than this many cuts is judged by the ones that are left.
    static constexpr std::uint16_t kRemembered = 4;

    // What plays from `at_us` on is taken back, of everything queued so far.
    void cut(std::int64_t at_us) {
        const std::lock_guard lock(mutex_);
        at_us_[count_ % kRemembered] = at_us;
        ++count_;
        known_ = std::min<std::uint16_t>(static_cast<std::uint16_t>(known_ + 1), kRemembered);
    }

    // For a chunk to carry: the cuts made before it was queued.
    [[nodiscard]] std::uint16_t count() const {
        const std::lock_guard lock(mutex_);
        return count_;
    }

    // How many of a chunk's `frames`, the first of which plays at `start_us`, still play.
    [[nodiscard]] std::size_t kept(std::uint16_t count, std::int64_t start_us, std::size_t frames,
                                   std::int32_t rate) const {
        const std::lock_guard lock(mutex_);
        const auto since = static_cast<std::uint16_t>(count_ - count);
        std::size_t kept = frames;
        for (std::uint16_t back = 1; back <= std::min(since, known_); ++back) {
            const std::int64_t before = at_us_[static_cast<std::uint16_t>(count_ - back) % kRemembered] - start_us;
            // To the nearest frame: a chunk that starts at the cut, give or take a rounding, is all gone.
            const std::int64_t whole = before <= 0 ? 0 : ((before * rate) + 500'000) / 1'000'000;
            kept = std::min(kept, static_cast<std::size_t>(whole));
        }
        return kept;
    }

   private:
    mutable std::mutex mutex_;
    std::array<std::int64_t, kRemembered> at_us_{};
    std::uint16_t count_ = 0;
    std::uint16_t known_ = 0;
};

}  // namespace iclforge
