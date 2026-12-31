#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/messages.hpp"

// Admission between the servers connected to one client (connection.md, Multiple servers
// (server-initiated)): which connections the client holds, which it rejects, and which ones an
// activation displaces.
//
// A client holds at most one connection that declares playback and at most one that declares
// pairing; one connection may declare both. A connection is provisional until its first admissible
// server/activate, and this client admits a second connection only to pair beside one that plays, or
// the other way round. Every activation is compared with the connections it conflicts with: those
// that already declare one of its activities and, while it is provisional, all the others too. It
// must win against each, by the highest activity declared (playback above pairing above none), equal
// or higher winning. Three exceptions: a provisional connection takes the place of one from the same
// server; one with a pairing attempt in progress is not displaced; and when neither declares
// anything, the activating one wins only if it comes from the last-playback server and the other does
// not.
//
// The arbiter only decides. Its owner makes the sessions act on the verdicts - a rejected
// session refuses its activation and closes, a displaced one is told to leave with
// PlayerSession::displace() - and persists last_playback(). It has a lock of its own, so the
// sessions' listeners may call it from any thread.

namespace iclforge::inline v1::sendspin {

class Arbiter {
   public:
    using Id = std::uint64_t;

    enum class Rank : std::uint8_t { kNone, kPairing, kPlayback };
    [[nodiscard]] static Rank rank_of(const std::vector<messages::Activity>& activities);

    struct Verdict {
        bool admit = false;
        // The connections this admission displaces, which the owner tells to leave.
        std::vector<Id> displaced;
    };

    explicit Arbiter(std::optional<crypto::Key32> last_playback = std::nullopt);

    // An admissible server/activate on `connection` from `server`, declaring `activities`; `first`
    // when it is the connection's first.
    [[nodiscard]] Verdict activation(Id connection, const crypto::Key32& server,
                                     const std::vector<messages::Activity>& activities, bool first);
    // A pairing attempt began or ended on `connection`.
    void attempt(Id connection, bool in_progress);
    // `connection` closed.
    void ended(Id connection);
    // The client's operator forgot its pairing with `server`: it is not the last-playback server
    // any more, if it was, so it no longer takes the client from a holder that declares nothing.
    void forget(const crypto::Key32& server);

    // The server that most recently held an admitted connection while declaring playback.
    [[nodiscard]] std::optional<crypto::Key32> last_playback() const;
    // The connection the client is held by: the one that plays, or the first admitted.
    [[nodiscard]] std::optional<Id> admitted() const;
    // The connection held beside that one.
    [[nodiscard]] std::optional<Id> beside() const;

   private:
    struct Held {
        Id id = 0;
        crypto::Key32 server{};
        bool playback = false;
        bool pairing = false;
        bool attempt = false;
    };

    [[nodiscard]] static Rank rank_of(const Held& connection);
    // Whether `arriving`, provisional or already held, wins against `other`.
    [[nodiscard]] bool wins(const Held& arriving, bool provisional, const Held& other) const;
    [[nodiscard]] const Held* holder() const;

    mutable std::mutex mutex_;
    // At most two, in the order they were admitted.
    std::vector<Held> held_;
    std::optional<crypto::Key32> last_playback_;
};

}  // namespace iclforge::sendspin
