#include "device_events.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <string_view>

namespace iclforge::inline v1::alsa {

namespace {

// One card makes several nodes, and udev then gives the user access to each
// of them. The list is read when they have stopped arriving, and at the
// latest after kSettleLimit; a node whose access comes later still is another
// event.
constexpr std::chrono::milliseconds kSettle{100};
constexpr std::chrono::milliseconds kSettleLimit{1000};

constexpr std::uint32_t kNodeChanges =
    IN_CREATE | IN_DELETE | IN_ATTRIB | IN_MOVED_TO | IN_MOVED_FROM | IN_ONLYDIR;

}  // namespace

void DeviceEvents::Descriptor::reset() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

bool DeviceEvents::start(const std::filesystem::path& directory, List list, Deliver deliver) {
    stop();
    directory_ = directory;
    list_ = std::move(list);
    deliver_ = std::move(deliver);
    notify_ = Descriptor{::inotify_init1(IN_NONBLOCK | IN_CLOEXEC)};
    wake_ = Descriptor{::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)};
    if (notify_.get() < 0 || wake_.get() < 0) {
        return false;
    }
    // The parent too: a machine whose only card is a USB one has no /dev/snd
    // until it is plugged in, and may lose the directory with it.
    parent_watch_ = ::inotify_add_watch(notify_.get(), directory_.parent_path().c_str(),
                                        IN_CREATE | IN_MOVED_TO | IN_ONLYDIR);
    if (parent_watch_ < 0) {
        return false;
    }
    watch_directory();
    // Watched first, listed second: a change between the two is an event, and
    // the comparison it causes finds whatever this list missed.
    known_ = list_();
    thread_ = std::thread([this] { run(); });
    return true;
}

void DeviceEvents::stop() {
    if (thread_.joinable()) {
        const std::uint64_t one = 1;
        while (::write(wake_.get(), &one, sizeof one) < 0 && errno == EINTR) {
        }
        thread_.join();
    }
    notify_.reset();
    wake_.reset();
    parent_watch_ = -1;
}

void DeviceEvents::watch_directory() {
    // Fails when the directory is not there, which the parent's watch then
    // answers for.
    (void)::inotify_add_watch(notify_.get(), directory_.c_str(), kNodeChanges);
}

bool DeviceEvents::drain() {
    bool relevant = false;
    alignas(inotify_event) std::array<char, 4096> buffer{};
    for (;;) {
        const ssize_t got = ::read(notify_.get(), buffer.data(), buffer.size());
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            return relevant;
        }
        for (std::size_t at = 0; at + sizeof(inotify_event) <= static_cast<std::size_t>(got);) {
            inotify_event event{};
            std::memcpy(&event, buffer.data() + at, sizeof event);
            if (event.len > static_cast<std::size_t>(got) - at - sizeof event) {
                // inotify gives whole events, so this is not one: only a new list can say what
                // happened.
                relevant = true;
                break;
            }
            // The name is padded with nulls, so it reads as a C string.
            const std::string_view name = event.len > 0
                                              ? std::string_view{buffer.data() + at + sizeof event}
                                              : std::string_view{};
            if (event.wd != parent_watch_) {
                // A node of a card, or the queue overflowing (wd -1), after
                // which only a new list can say what happened.
                relevant = true;
            } else if (name == directory_.filename().native()) {
                watch_directory();
                relevant = true;
            }
            at += sizeof event + event.len;
        }
    }
}

void DeviceEvents::run() {
    using Clock = std::chrono::steady_clock;
    std::array<pollfd, 2> waiting{{{.fd = notify_.get(), .events = POLLIN, .revents = 0},
                                   {.fd = wake_.get(), .events = POLLIN, .revents = 0}}};
    bool pending = false;
    Clock::time_point first_change;
    for (;;) {
        const int ready = ::poll(waiting.data(), waiting.size(),
                                 pending ? static_cast<int>(kSettle.count()) : -1);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        if (waiting[1].revents != 0) {
            return;
        }
        if (waiting[0].revents != 0 && drain() && !pending) {
            pending = true;
            first_change = Clock::now();
        }
        if (!pending || (ready > 0 && Clock::now() - first_change < kSettleLimit)) {
            continue;
        }
        pending = false;
        DeviceSet now = list_();
        for (const auto& event : device_changes(known_, now)) {
            deliver_(event);
        }
        known_ = std::move(now);
    }
}

}  // namespace iclforge::alsa
