#pragma once

#include <cstdint>

// Finds a WiFi link that is dead although the driver still reports it as good.
//
// The driver says when a station loses its access point, and the firmware joins
// again from that event. Two boards on the bench went deaf without the event: a
// connection that nobody read held all 32 of the driver's receive buffers, so no
// frame came in, but the driver still saw the access point's beacons. So the
// station also watches what it hears.
//
// The caller calls tick() at a fixed interval (kTickSeconds) and says what came
// since the last one (Heard). While the board hears nothing, each tick asks for a probe, which
// is an ARP request to the gateway. After kQuietTicks without a frame, the link
// is dead: first the station connects again, then it restarts, and at last the
// board does. A buffer that a connection holds comes back only when its owner
// lets go of it, which the first two cannot make it do.
//
// A gateway that never answered on this connection proves nothing by its
// silence. Until it answers once, any frame at all counts, a broadcast too, and
// the quiet time is longer (kUnprovenTicks): a network that carries nothing for
// that long costs an idle board one reconnect.
//
// Free of ESP-IDF, so libs/device/tests/test_link_watch.cpp checks it on the host.

namespace iclforge::inline v1 {

class LinkWatch {
   public:
    enum class Action : std::uint8_t {
        kNone,
        kProbe,      // Send an ARP request to the gateway.
        kReconnect,  // Leave the access point and join again.
        kRestart,    // Stop the station and start it.
        kReboot,     // Restart the board, when nothing plays. Asked for once.
    };

    static constexpr unsigned kTickSeconds = 10;
    // How many ticks in a row without a frame make a dead link.
    static constexpr unsigned kQuietTicks = 12;
    // The same while the gateway has not answered yet.
    static constexpr unsigned kUnprovenTicks = 30;
    // How many ticks a step has to bring an address before the next one.
    static constexpr unsigned kAwayTicks = 12;

    // What came since the last tick.
    struct Heard {
        bool any = false;      // A frame, a broadcast or multicast too.
        bool board = false;    // A frame addressed to this board.
        bool gateway = false;  // An ARP answer from the gateway.
    };

    // The board has an address.
    void joined() {
        *this = LinkWatch{};
        joined_ = true;
    }

    // The board lost its access point or its address, and says so itself. A
    // station that kRestart stopped counts as this, not as stopped().
    void dropped() {
        joined_ = false;
        away_ = 0;
    }

    // The station stopped.
    void stopped() { *this = LinkWatch{}; }

    [[nodiscard]] Action tick(Heard heard) {
        if (!joined_) {
            // A loss the driver reported is the station's own retries' to mend.
            if (last_ == Action::kNone || ++away_ < kAwayTicks) {
                return Action::kNone;
            }
            away_ = 0;
            return next_step();
        }
        proven_ = proven_ || heard.gateway;
        // A broadcast is no proof where the gateway answers: an access point sends
        // those to everyone, also when it has forgotten this board.
        if (heard.board || heard.gateway || (!proven_ && heard.any)) {
            quiet_ = 0;
            last_ = Action::kNone;
            return proven_ ? Action::kNone : Action::kProbe;
        }
        if (++quiet_ < (proven_ ? kQuietTicks : kUnprovenTicks)) {
            return Action::kProbe;
        }
        quiet_ = 0;
        return next_step();
    }

    // How long the quiet time is now, for the console.
    [[nodiscard]] unsigned quiet_seconds() const {
        return (proven_ ? kQuietTicks : kUnprovenTicks) * kTickSeconds;
    }

   private:
    Action next_step() {
        switch (last_) {
            case Action::kReconnect:
                last_ = Action::kRestart;
                return last_;
            case Action::kRestart:
                last_ = Action::kNone;
                return Action::kReboot;
            default:
                last_ = Action::kReconnect;
                return last_;
        }
    }

    bool joined_ = false;
    // The gateway answered a probe since the board joined.
    bool proven_ = false;
    // The last step tick() asked for, while nothing has been heard since.
    Action last_ = Action::kNone;
    unsigned quiet_ = 0;
    unsigned away_ = 0;
};

}  // namespace iclforge
