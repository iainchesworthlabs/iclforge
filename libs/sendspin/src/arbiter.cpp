#include "iclforge/sendspin/arbiter.hpp"

#include <algorithm>
#include <mutex>
#include <optional>
#include <vector>

#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/messages.hpp"

namespace iclforge::inline v1::sendspin {

namespace {

[[nodiscard]] bool has(const std::vector<messages::Activity>& activities, messages::Activity activity) {
    return std::find(activities.begin(), activities.end(), activity) != activities.end();
}

}  // namespace

Arbiter::Rank Arbiter::rank_of(const std::vector<messages::Activity>& activities) {
    if (has(activities, messages::Activity::kPlayback)) {
        return Rank::kPlayback;
    }
    return has(activities, messages::Activity::kPairing) ? Rank::kPairing : Rank::kNone;
}

Arbiter::Rank Arbiter::rank_of(const Held& connection) {
    return connection.playback ? Rank::kPlayback : connection.pairing ? Rank::kPairing : Rank::kNone;
}

Arbiter::Arbiter(std::optional<crypto::Key32> last_playback) : last_playback_(last_playback) {}

bool Arbiter::wins(const Held& arriving, bool provisional, const Held& other) const {
    if (provisional && arriving.server == other.server) {
        return true;
    }
    if (other.attempt) {
        return false;
    }
    const Rank rank = rank_of(arriving);
    if (rank == Rank::kNone && rank_of(other) == Rank::kNone) {
        return last_playback_ == arriving.server && last_playback_ != other.server;
    }
    return rank >= rank_of(other);
}

Arbiter::Verdict Arbiter::activation(Id connection, const crypto::Key32& server,
                                     const std::vector<messages::Activity>& activities, bool first) {
    const std::lock_guard lock(mutex_);
    const auto own = std::find_if(held_.begin(), held_.end(), [&](const Held& held) { return held.id == connection; });
    const bool provisional = own == held_.end();
    if (provisional && !first) {
        // One already rejected or displaced.
        return {};
    }
    const Held arriving{.id = connection,
                        .server = server,
                        .playback = has(activities, messages::Activity::kPlayback),
                        .pairing = has(activities, messages::Activity::kPairing),
                        .attempt = !provisional && own->attempt};
    Verdict verdict{.admit = true, .displaced = {}};
    for (const Held& other : held_) {
        if (other.id == connection) {
            continue;
        }
        const bool shares = (arriving.playback && other.playback) || (arriving.pairing && other.pairing);
        // Side by side only when each declares something the other does not.
        const bool beside = !shares && rank_of(arriving) != Rank::kNone && rank_of(other) != Rank::kNone;
        const bool conflicts = shares || (provisional && (!beside || arriving.server == other.server));
        if (!conflicts) {
            continue;
        }
        if (!wins(arriving, provisional, other)) {
            // The rejected connection closes.
            std::erase_if(held_, [&](const Held& held) { return held.id == connection; });
            return {};
        }
        verdict.displaced.push_back(other.id);
    }
    std::erase_if(held_, [&](const Held& held) {
        return std::find(verdict.displaced.begin(), verdict.displaced.end(), held.id) != verdict.displaced.end();
    });
    const auto slot = std::find_if(held_.begin(), held_.end(), [&](const Held& held) { return held.id == connection; });
    if (slot == held_.end()) {
        held_.push_back(arriving);
    } else {
        *slot = arriving;
    }
    if (arriving.playback) {
        last_playback_ = server;
    }
    return verdict;
}

void Arbiter::attempt(Id connection, bool in_progress) {
    const std::lock_guard lock(mutex_);
    for (Held& held : held_) {
        if (held.id == connection) {
            held.attempt = in_progress;
        }
    }
}

void Arbiter::ended(Id connection) {
    const std::lock_guard lock(mutex_);
    std::erase_if(held_, [&](const Held& held) { return held.id == connection; });
}

void Arbiter::forget(const crypto::Key32& server) {
    const std::lock_guard lock(mutex_);
    if (last_playback_ == server) {
        last_playback_.reset();
    }
}

std::optional<crypto::Key32> Arbiter::last_playback() const {
    const std::lock_guard lock(mutex_);
    return last_playback_;
}

const Arbiter::Held* Arbiter::holder() const {
    const auto playing = std::find_if(held_.begin(), held_.end(), [](const Held& held) { return held.playback; });
    if (playing != held_.end()) {
        return &*playing;
    }
    return held_.empty() ? nullptr : &held_.front();
}

std::optional<Arbiter::Id> Arbiter::admitted() const {
    const std::lock_guard lock(mutex_);
    const Held* first = holder();
    return first != nullptr ? std::optional<Id>(first->id) : std::nullopt;
}

std::optional<Arbiter::Id> Arbiter::beside() const {
    const std::lock_guard lock(mutex_);
    const Held* first = holder();
    for (const Held& held : held_) {
        if (&held != first) {
            return held.id;
        }
    }
    return std::nullopt;
}

}  // namespace iclforge::sendspin
