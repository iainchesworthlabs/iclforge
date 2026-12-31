#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "iclforge/sendspin/chunks.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sink/sink.hpp"

// A burst output that hands a stream to the receiver as it is coded where the receiver takes it,
// and decodes it here where it does not: Hearth for Android's, whose HDMI route may refuse a
// format, or have nothing behind it but the TV's own speakers.
//
// Which of the two a stream takes is settled when it starts:
//  - passed through, when the route takes its format and the link opens;
//  - decoded, when either is not so, and when a server has asked for a karaoke reproduction (with a
//    choice of vocals, or a level of a part), since a receiver plays the coded channels whatever is
//    asked.
// A settings command that changes the answer in the middle of a stream moves the stream to the
// other output: the one that is left drops what it holds, and the other is given the bursts that
// are still to be heard, which this class keeps for that, so what is lost is the time a device
// takes to open. A route that takes the format again is used from the next stream on.

namespace iclforge::inline v1::sink {

class RouteOutput final : public BurstStreamOutput {
   public:
    // Whether the receiver takes `stream`'s format now. Asked at each start.
    using RouteTakes = std::function<bool(const sendspin::player::StreamStart& stream)>;

    // `passthrough` hands the bits on and `decoded` plays them; both are owned. `now_us` is the
    // clock a burst's local time is on.
    RouteOutput(std::unique_ptr<BurstStreamOutput> passthrough,
                std::unique_ptr<BurstStreamOutput> decoded, RouteTakes route_takes,
                std::function<std::int64_t()> now_us);
    ~RouteOutput() override;

    bool start(const sendspin::player::StreamStart& stream) override;
    void clear() override;
    void end() override;
    void write(const sendspin::BurstChunk& chunk, std::int64_t local_time) override;
    void set_karaoke(sendspin::player::Karaoke reproduction, sendspin::player::KaraokeVocals vocals,
                     const std::array<double, 3>& levels_db) override;
    void set_volume(std::int32_t volume, bool muted) override;
    // Both outputs' together: a stream that moved was played by each in turn.
    [[nodiscard]] OutputCounts counts() const override;
    [[nodiscard]] const std::filesystem::path& file() const override;
    [[nodiscard]] const std::optional<sendspin::player::DecoderReport>& decoder() const override;
    [[nodiscard]] std::optional<sendspin::player::Output> output() const override;

   private:
    // A burst given to an output and not yet due.
    struct Held {
        sendspin::BurstChunk chunk;
        std::vector<std::uint8_t> data;
        std::int64_t local_time = 0;
    };

    [[nodiscard]] bool wants_decoding() const;
    // Starts stream_ on the output it is for now.
    bool open();
    void drop_played();
    [[nodiscard]] BurstStreamOutput& active() const {
        return decoding_ ? *decoded_ : *passthrough_;
    }

    std::unique_ptr<BurstStreamOutput> passthrough_;
    std::unique_ptr<BurstStreamOutput> decoded_;
    RouteTakes route_takes_;
    std::function<std::int64_t()> now_us_;
    std::deque<Held> held_;
    // The stream that is open, and which output has it.
    std::optional<sendspin::player::StreamStart> stream_;
    bool decoding_ = false;
    bool karaoke_ = false;
    std::uint32_t streams_ = 0;
};

}  // namespace iclforge::sink
