#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/audio/live_positions.hpp"

namespace shield {

// Direct control: a MIDI input or a game controller that puts an object where it says and leaves it
// there, for every object of the scene. The demo's own input only pushes the lead object off its
// course, and the object goes back.
//
// The reading and the mapping are iclforge::audio::LivePositionSource's, the same as
// `forge live positions=midi:` and `positions=gamepad:` use. This holds one of those, and lays the
// objects it has moved over the course that the scene gives them.
class DirectControl {
   public:
    enum class Kind : std::uint8_t { kMidi, kGameController };

    // `positions` is where the objects are now: a control moves one axis, and the others stay as
    // they were. Any source that was running stops first.
    [[nodiscard]] std::expected<void, iclforge::audio::PositionSourceError> start(
        Kind kind, const std::string& id,
        std::span<const iclforge::objects::oba::Position> positions);
    void stop();

    // Once for each encoded frame, on the encode thread: replaces the placement of each object that
    // the source has moved and not handed back. Never waits for a device.
    void apply(std::span<iclforge::objects::oba::ObjectPlacement> placements);

    [[nodiscard]] std::optional<iclforge::audio::PositionSourceStats> stats() const;

   private:
    struct Session {
        explicit Session(iclforge::objects::oba::ObjectScene scene)
            : source(scene.object_count()),
              placed(scene.object_count()),
              cursor(std::move(scene)) {}
        iclforge::audio::LivePositionSource source;
        std::vector<iclforge::objects::oba::ObjectPlacement> placed;  // apply()'s
        iclforge::objects::oba::SceneCursor cursor;
    };

    std::mutex control_mutex_;  // start() and stop(), one at a time
    mutable std::mutex mutex_;  // session_, held for moments only
    std::unique_ptr<Session> session_;
};

DirectControl& direct_control();

}  // namespace shield
