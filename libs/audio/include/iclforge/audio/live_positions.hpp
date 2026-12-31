#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/objects/scene.hpp"

// A live object-position source: OSC over UDP, a MIDI input port or a game controller, read on
// its own thread and feeding an iclforge::objects::oba::SceneCursor once per encoder frame.
// This is the socket-and-thread half; the OSC 1.0 wire form itself
// (iclforge::objects::oba::parse_osc_packet/apply, libs/ac3) is pure and portable, and
// lives in the distributed library instead - see that header's own comment
// for why the split falls where it does.
//
// MIDI and a game controller produce the same updates OSC does (src/control/), so all three are
// merged and applied by the one path below.
//
// The seam both front ends share: `forge live mode=atmos positions=`
// (apps/forge/cli/src/commands/live_audio.cpp) and the GUI's live room
// (apps/forge/gui/src/encoder_controller.cpp) each construct one of these and call
// drain_into() once per encode frame, exactly the way the GUI's live room
// already drains its own mutex-guarded manual-placement snapshot every
// frame - this generalises that established pattern rather than inventing a
// new one.

namespace iclforge::inline v1::audio {

enum class PositionSourceError : std::uint8_t {
    kBadAddress,      // bind_address did not parse as an IPv4 dotted-quad
    kSocketFailed,    // the OS socket layer itself failed
    kBindFailed,      // the OS refused the bind (port in use, permission, ...)
    kAlreadyRunning,  // start() called on an instance that is already listening
    kUnsupported,     // this build has no MIDI or game-controller layer
    kNoDevice,        // no such MIDI port or controller, or it has been unplugged
    kDeviceFailed,    // the OS refused to open it (in use, permission, ...)
};

[[nodiscard]] std::string_view describe(PositionSourceError error);

// Counters for a status line - see apps/forge/cli/src/commands/live_audio.cpp's
// `positions:` line and the GUI's liveOscDatagrams/Updates/Dropped
// properties for what reads these. Never a reason to stop listening: a
// malformed or unaddressed datagram is exactly what these count, not a
// fault the session needs to know about any other way.
struct PositionSourceStats {
    // What has arrived: UDP datagrams, MIDI control changes, or steps of a controller that moved
    // or released an object.
    std::uint64_t datagrams = 0;
    std::uint64_t packets_rejected =
        0;  // iclforge::objects::oba::OscParseStats::packets_rejected, summed
    std::uint64_t messages_dropped =
        0;  // iclforge::objects::oba::OscParseStats::messages_dropped, summed
    std::uint64_t updates_applied = 0;    // SceneCursor::push calls this source has made
    // Which object the controller is moving; nullopt for the other two sources, which name the
    // object in every message.
    std::optional<std::size_t> selected_object{};
    // False while a MIDI port or controller is unplugged. The source keeps trying to open it, and
    // every object keeps the last position it was given.
    bool connected = true;
};

// A MIDI input port or a game controller, as midi_inputs() and game_controllers() list it.
struct ControlInput {
    std::string id;    // names it to the operating system
    std::string name;  // names it to a person
};

[[nodiscard]] std::vector<ControlInput> midi_inputs();
[[nodiscard]] std::vector<ControlInput> game_controllers();

// Which of `inputs` a person's words name: its place in the list ("0"), its id, or part of its name
// in either case, the first that matches. An absolute path names a device node that is not listed.
[[nodiscard]] std::optional<ControlInput> find_control_input(std::span<const ControlInput> inputs,
                                                             std::string_view selector);

// Owns a UDP socket or a device, and a receiver thread. Objects are addressed 0-based, up
// to `objects - 1` (the count the session was built with - the same fixed
// slot budget `live mode=atmos` resolves once at session start, per
// resolve_object_slots' own comment on why that count cannot change
// mid-session); an OSC message naming an index outside that range is
// dropped the same as any other unusable message, counted in
// messages_dropped.
class LivePositionSource {
public:
    explicit LivePositionSource(std::size_t objects);
    ~LivePositionSource();
    LivePositionSource(const LivePositionSource&) = delete;
    LivePositionSource& operator=(const LivePositionSource&) = delete;
    LivePositionSource(LivePositionSource&&) = delete;
    LivePositionSource& operator=(LivePositionSource&&) = delete;

    // Binds and starts the receiver thread. bind_address is a dotted-quad
    // IPv4 literal ("127.0.0.1", "0.0.0.0") - never a hostname, so this
    // never blocks on DNS. port == 0 asks the OS for an ephemeral port;
    // local_port() reads back what it actually got, which is how a
    // hermetic test binds without racing a fixed port number.
    [[nodiscard]] std::expected<void, PositionSourceError> start(std::string_view bind_address,
                                                                  std::uint16_t port);

    // As start(), from a MIDI input port (midi_inputs()) or a game controller (game_controllers()).
    // `initial` is where each object is before anything moves it: a control moves one axis at a
    // time, and the others have to come from somewhere. An object past its end starts at the centre
    // of the room.
    //
    // MIDI channel n is object n - 1. Controllers 16, 17 and 18 are x, y and z over the room's own
    // range (48, 49 and 50 are their least significant halves), 19 the LFE send, 7 the gain, and
    // 121 (Reset All Controllers) hands the object back.
    //
    // A game controller moves one object at a time: the left stick moves it across the room, the
    // right stick up and down, the shoulder buttons choose the object, and the right-hand face
    // button hands it back.
    [[nodiscard]] std::expected<void, PositionSourceError> start_midi(
        const std::string& id, std::span<const iclforge::objects::oba::Position> initial);
    [[nodiscard]] std::expected<void, PositionSourceError> start_game_controller(
        const std::string& id, std::span<const iclforge::objects::oba::Position> initial);

    // Joins the receiver thread and closes the socket or the device. Safe to call whether
    // or not start() succeeded; the destructor calls this too.
    void stop();

    [[nodiscard]] bool running() const;
    [[nodiscard]] std::uint16_t local_port() const;
    [[nodiscard]] PositionSourceStats stats() const;

    // Once per encode frame, before sampling `cursor` - the sampling
    // boundary this whole type exists to define. Merges whatever this
    // source has received since the last call onto `cursor`'s objects and
    // pushes the result; an object with a pending gain/lfe-only update and
    // no position yet is left pending rather than applied (see
    // iclforge::objects::oba::apply's own comment) and is retried on the next call, not
    // dropped. Allocates nothing: the pending-update slots are sized once,
    // at construction, to `objects`.
    void drain_into(iclforge::objects::oba::SceneCursor& cursor, double time_s);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace iclforge::audio
