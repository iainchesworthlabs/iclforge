#include "iclforge/sink/route_output.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace iclforge::inline v1::sink {

namespace ac = sendspin::player;

RouteOutput::RouteOutput(std::unique_ptr<BurstStreamOutput> passthrough,
                         std::unique_ptr<BurstStreamOutput> decoded, RouteTakes route_takes,
                         std::function<std::int64_t()> now_us)
    : passthrough_(std::move(passthrough)),
      decoded_(std::move(decoded)),
      route_takes_(std::move(route_takes)),
      now_us_(std::move(now_us)) {}

RouteOutput::~RouteOutput() = default;

bool RouteOutput::wants_decoding() const {
    // The reproduction is defined for AC-3 and E-AC-3 (A/52 Annex C); another format is the same
    // either way.
    const bool reproduced =
        stream_->data_type == ac::DataType::kAc3 || stream_->data_type == ac::DataType::kEac3;
    return (karaoke_ && reproduced) || !route_takes_(*stream_);
}

bool RouteOutput::start(const ac::StreamStart& stream) {
    held_.clear();
    ++streams_;
    if (stream_) {
        // The stream changed in place, and may be the other output's now.
        const bool was_decoding = decoding_;
        stream_ = stream;
        if (wants_decoding() != was_decoding) {
            active().clear();
            active().end();
        }
    }
    stream_ = stream;
    return open();
}

bool RouteOutput::open() {
    decoding_ = wants_decoding();
    if (!decoding_) {
        if (passthrough_->start(*stream_)) {
            return true;
        }
        // The route said it takes the format and its link did not open.
        passthrough_->end();
        decoding_ = true;
    }
    if (decoded_->start(*stream_)) {
        return true;
    }
    stream_.reset();
    return false;
}

void RouteOutput::clear() {
    held_.clear();
    active().clear();
}

void RouteOutput::end() {
    held_.clear();
    active().end();
    stream_.reset();
}

void RouteOutput::drop_played() {
    const std::int64_t now = now_us_();
    while (!held_.empty() && held_.front().local_time < now) {
        held_.pop_front();
    }
}

void RouteOutput::write(const sendspin::BurstChunk& chunk, std::int64_t local_time) {
    if (!stream_) {
        return;
    }
    drop_played();
    held_.push_back(
        {.chunk = chunk,
         .data = std::vector<std::uint8_t>(chunk.chunk.data.begin(), chunk.chunk.data.end()),
         .local_time = local_time});
    active().write(chunk, local_time);
}

void RouteOutput::set_karaoke(ac::Karaoke reproduction, ac::KaraokeVocals vocals,
                              const std::array<double, 3>& levels_db) {
    decoded_->set_karaoke(reproduction, vocals, levels_db);
    karaoke_ = reproduction != ac::Karaoke::kOff;
    if (!stream_ || wants_decoding() == decoding_) {
        return;
    }
    active().clear();
    active().end();
    if (!open()) {
        held_.clear();
        return;
    }
    drop_played();
    for (Held& held : held_) {
        held.chunk.chunk.data = held.data;
        active().write(held.chunk, held.local_time);
    }
}

void RouteOutput::set_volume(std::int32_t volume, bool muted) {
    passthrough_->set_volume(volume, muted);
    decoded_->set_volume(volume, muted);
}

OutputCounts RouteOutput::counts() const {
    const OutputCounts coded = passthrough_->counts();
    const OutputCounts played = decoded_->counts();
    return {.streams = streams_,
            .units = coded.units + played.units,
            .frames = coded.frames + played.frames,
            .underruns = coded.underruns + played.underruns,
            .late = coded.late + played.late,
            .dropped = coded.dropped + played.dropped};
}

const std::filesystem::path& RouteOutput::file() const {
    return active().file();
}

const std::optional<ac::DecoderReport>& RouteOutput::decoder() const {
    return active().decoder();
}

std::optional<ac::Output> RouteOutput::output() const {
    return active().output();
}

}  // namespace iclforge::sink
