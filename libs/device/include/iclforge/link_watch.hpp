#pragma once

#include <cstdint>

// Finds a WiFi link that is dead although the driver still reports it as good.
//
// The driver says when a station loses its access point, and the firmware joins
// again from that event. A board on the bench lost its network without the
// event: hours later the driver still had it associated with an address, and
// nothing reached it. So the station also watches what it hears.
//
// The caller calls tick() at a fixed interval (kTickSeconds) and says what came
// since the last one: a frame addressed to this board, and an ARP answer from
// the gateway. While the board hears nothing, each tick asks for a probe, which
// is an ARP request to the gateway. After kQuietTicks without a frame, the link
// is dead: first the station connects again, and if that does not help, the
// radio restarts.
//
// A gateway that never answered on this connection proves nothing by its
// silence, so the link is not judged until the gateway has answered once.
//
// Free of ESP-IDF, so libs/device/tests/test_link_watch.cpp checks it on the host.

namespace iclforge {

class LinkWatch {
   public:
    enum class Action : std::uint8_t {
        kNone,
        kProbe,      // Send an ARP request to the gateway.
        kReconnect,  // Leave the access point and join again.
        kRestart,    // Stop the station and start it.
    };

    static constexpr unsigned kTickSeconds = 10;
    // How many ticks in a row without a frame make a dead link.
    static constexpr unsigned kQuietTicks = 12;
    // How many ticks a reconnect has to bring an address before the restart.
    static constexpr unsigned kAwayTicks = 12;

    // The board has an address.
    void joined() {
        *this = LinkWatch{};
        joined_ = true;
    }

    // The board lost its access point or its address, and says so itself.
    void dropped() {
        joined_ = false;
        away_ = 0;
    }

    // The station stopped.
    void stopped() { *this = LinkWatch{}; }

    [[nodiscard]] Action tick(bool heard, bool gateway_answered) {
        if (!joined_) {
            // A loss the driver reported is the station's own retries' to mend.
            if (!reconnected_ || ++away_ < kAwayTicks) {
                return Action::kNone;
            }
            reconnected_ = false;
            return Action::kRestart;
        }
        proven_ = proven_ || gateway_answered;
        if (heard || gateway_answered) {
            quiet_ = 0;
            reconnected_ = false;
            return proven_ ? Action::kNone : Action::kProbe;
        }
        if (!proven_ || ++quiet_ < kQuietTicks) {
            return Action::kProbe;
        }
        quiet_ = 0;
        // Set still: the reconnect changed nothing, not even the driver's own
        // view of the link.
        const bool again = reconnected_;
        reconnected_ = !again;
        return again ? Action::kRestart : Action::kReconnect;
    }

   private:
    bool joined_ = false;
    // The gateway answered a probe since the board joined.
    bool proven_ = false;
    // tick() asked for a reconnect, and nothing has been heard since.
    bool reconnected_ = false;
    unsigned quiet_ = 0;
    unsigned away_ = 0;
};

}  // namespace iclforge
