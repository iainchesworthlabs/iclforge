#include "iclforge/sink/playing_outputs.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/ac3/core/eac3_tables.hpp"
#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/render/render.hpp"
#include "iclforge/sendspin/codec.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/session_driver.hpp"

namespace iclforge::inline v1::sink {

namespace {

namespace ac = sendspin::player;
namespace m = sendspin::messages;
using ac3::eac3::chanmap::Location;

// The channel counts a wide PCM or FLAC stream may have: FLAC's most is eight.
constexpr std::size_t kMaxPcmChannels = 8;

[[nodiscard]] std::int64_t steady_now_us() {
    static const sendspin::SteadyClock clock;
    return clock.now_us();
}

[[nodiscard]] std::string_view stream_name(ac::DataType type) {
    switch (type) {
        case ac::DataType::kAc3:
            return "ac3";
        case ac::DataType::kEac3:
            return "eac3";
        case ac::DataType::kAc4:
            return "ac4";
        case ac::DataType::kTruehd:
            return "truehd";
    }
    return "";
}

[[nodiscard]] std::string_view stream_name(m::Codec codec) {
    switch (codec) {
        case m::Codec::kPcm:
            return "pcm";
        case m::Codec::kFlac:
            return "flac";
        case m::Codec::kOpus:
            return "opus";
    }
    return "";
}

// RFC 9639 section 9.1.3: the speakers of a FLAC stream's channels, by their count. The back pair
// of four, five and six channels is the surrounds of such a layout.
[[nodiscard]] std::vector<Location> flac_locations(std::size_t channels) {
    using enum Location;
    switch (channels) {
        case 3:
            return {kLeft, kRight, kCentre};
        case 4:
            return {kLeft, kRight, kLeftSurround, kRightSurround};
        case 5:
            return {kLeft, kRight, kCentre, kLeftSurround, kRightSurround};
        case 6:
            return {kLeft, kRight, kCentre, kLfe, kLeftSurround, kRightSurround};
        case 7:
            return {kLeft, kRight, kCentre, kLfe, kCs, kLeftSurround, kRightSurround};
        case 8:
            return {kLeft, kRight, kCentre, kLfe, kLrs, kRrs, kLeftSurround, kRightSurround};
        default:
            return {};
    }
}

// The slots of the layout Hearth folds a wide stream to for a sink that lists the width: 5.1
// and 7.1.
[[nodiscard]] std::vector<Location> folded_locations(std::size_t channels) {
    if (channels != 6 && channels != 8) {
        return {};
    }
    const std::optional<render::OutputLayout> layout =
        render::OutputLayout::parse(channels == 6 ? "5.1" : "7.1");
    std::vector<Location> locations;
    for (const render::Speaker& speaker : layout->speakers()) {
        locations.push_back(*speaker.location);
    }
    return locations;
}

[[nodiscard]] OutputCounts with_play(OutputCounts counts, const PlayStats& stats,
                                     std::uint64_t undecodable) {
    counts.underruns = stats.underruns;
    counts.late = stats.corrected;
    counts.dropped = undecodable;
    return counts;
}

void add(PlayStats& to, const PlayStats& stats) {
    to.underruns += stats.underruns;
    to.corrected += stats.corrected;
    to.measured += stats.measured;
    to.dropped_frames += stats.dropped_frames;
    to.silence_frames += stats.silence_frames;
    to.trimmed_frames += stats.trimmed_frames;
    if (std::llabs(stats.worst_sync_error_us) > std::llabs(to.worst_sync_error_us)) {
        to.worst_sync_error_us = stats.worst_sync_error_us;
    }
}

}  // namespace

DeviceFactory device_factory(std::string id) {
    return [id = std::move(id)]() -> std::unique_ptr<FrameDevice> {
        if (id == "null") {
            return std::make_unique<NullDevice>();
        }
        return make_audio_device(id);
    };
}

std::vector<std::int32_t> pcm_widths(const render::OutputLayout& layout) {
    std::vector<std::int32_t> widths{2};
    const std::size_t slots = layout.slots();
    if (slots > 2 && slots <= kMaxPcmChannels) {
        widths.push_back(static_cast<std::int32_t>(slots));
    }
    for (const std::int32_t width : {8, 6}) {
        if (slots >= static_cast<std::size_t>(width) &&
            std::ranges::find(widths, width) == widths.end()) {
            widths.push_back(width);
        }
    }
    return widths;
}

// player@v1: PCM, FLAC or Opus decoded to float and played.
class PlayingOutputs::Pcm final : public StreamOutput {
   public:
    Pcm(PlayingOutputs& board, const render::OutputLayout& layout)
        : board_(&board), layout_(layout), sink_(board.make_sink(layout)) {
        board_->watch(sink_.get());
    }
    ~Pcm() override { board_->forget(sink_.get()); }

    bool start(const m::PlayerStream& stream) override {
        ++streams_;
        stream_frames_ = 0;
        decoder_ = sendspin::codec::make_decoder(stream);
        if (decoder_ &&
            !(stream.format.sample_rate > 0 && place(stream.format) &&
              sink_->open(static_cast<std::uint32_t>(stream.format.sample_rate),
                          renderer_ || channels_ > 2 ? layout_ : render::OutputLayout::stereo()))) {
            decoder_.reset();
        }
        board_->note(decoder_ ? "playing" : "refused",
                     std::string(stream_name(stream.format.codec)), stream.format.channels);
        board_->note_streaming(sink_.get(), decoder_ != nullptr);
        return decoder_ != nullptr;
    }
    void clear() override {
        sink_->clear(stream_frames_);
        board_->note("cleared", {}, 0);
    }
    void clear_from(std::int64_t local_time) override { sink_->clear_from(local_time); }
    void end() override {
        // What was sent before the end is played out.
        sink_->close();
        board_->note("idle", {}, 0);
        board_->note_streaming(sink_.get(), false);
    }
    void write(std::span<const std::uint8_t> frame, std::int64_t local_time) override {
        ++chunks_;
        if (!decoder_) {
            return;
        }
        const std::optional<std::vector<std::int32_t>> decoded = decoder_->decode(frame);
        if (!decoded) {
            ++undecodable_;
            board_->note_invalid(1);
            return;
        }
        const std::size_t frames = decoded->size() / channels_;
        const auto scale = static_cast<float>(std::ldexp(1.0, 1 - decoder_->bit_depth()));
        sink_->burst(local_time, stream_frames_, frames);
        if (renderer_) {
            write_rendered(*decoded, frames, scale);
        } else {
            // One channel is heard from both front speakers.
            const std::size_t copies = channels_ == 1 ? 2 : 1;
            samples_.resize(frames * channels_ * copies);
            for (std::size_t i = 0; i < samples_.size(); ++i) {
                samples_[i] = static_cast<float>((*decoded)[i / copies]) * scale;
            }
            sink_->write(samples_);
        }
        stream_frames_ += frames;
        frames_ += frames;
    }
    void set_volume(std::int32_t volume, bool muted) override { sink_->set_volume(volume, muted); }
    [[nodiscard]] OutputCounts counts() const override {
        return with_play({.streams = streams_, .units = chunks_, .frames = frames_}, sink_->stats(),
                         undecodable_);
    }
    [[nodiscard]] const std::filesystem::path& file() const override { return sink_->file(); }

   private:
    // Which speakers the format's channels are; false for a count this output cannot place.
    bool place(const m::AudioFormat& format) {
        renderer_.reset();
        if (format.channels < 1 || format.channels > static_cast<std::int32_t>(kMaxPcmChannels)) {
            return false;
        }
        channels_ = static_cast<std::size_t>(format.channels);
        if (channels_ <= 2 || (format.codec == m::Codec::kPcm && channels_ == layout_.slots())) {
            return true;
        }
        const std::vector<Location> locations = format.codec == m::Codec::kFlac
                                                    ? flac_locations(channels_)
                                                    : folded_locations(channels_);
        if (locations.empty()) {
            return false;
        }
        ac3::eac3::chanmap::Layout bed;
        for (const Location location : locations) {
            bed.items[static_cast<std::size_t>(bed.count++)] = location;
        }
        renderer_.emplace(layout_, static_cast<std::uint32_t>(format.sample_rate));
        renderer_->set_bed(bed);
        return true;
    }

    void write_rendered(const std::vector<std::int32_t>& decoded, std::size_t frames, float scale) {
        const std::size_t slots = layout_.slots();
        std::array<std::span<const float>, kMaxPcmChannels> in{};
        std::array<std::span<float>, render::OutputLayout::kMaxSlots> out{};
        for (std::size_t at = 0; at < frames; at += ac3::kSamplesPerBlock) {
            const std::size_t n = std::min<std::size_t>(ac3::kSamplesPerBlock, frames - at);
            for (std::size_t channel = 0; channel < channels_; ++channel) {
                for (std::size_t t = 0; t < n; ++t) {
                    coded_[channel][t] =
                        static_cast<float>(decoded[((at + t) * channels_) + channel]) * scale;
                }
                in[channel] = std::span<const float>(coded_[channel]).first(n);
            }
            for (std::size_t slot = 0; slot < slots; ++slot) {
                out[slot] = std::span<float>(rendered_[slot]).first(n);
            }
            const ac3::PcmBlock block{
                .index = 0,
                .blocks = 1,
                .channels = std::span<const std::span<const float>>(in.data(), channels_),
                .objects = {},
                .object_indices = {},
                .object_metadata = nullptr};
            renderer_->render(block, false, 1.0F,
                              std::span<const std::span<float>>(out.data(), slots));
            samples_.resize(n * slots);
            for (std::size_t t = 0; t < n; ++t) {
                for (std::size_t slot = 0; slot < slots; ++slot) {
                    samples_[(t * slots) + slot] = rendered_[slot][t];
                }
            }
            sink_->write(samples_);
        }
    }

    PlayingOutputs* board_;
    render::OutputLayout layout_;
    std::unique_ptr<ScheduledPcmSink> sink_;
    std::unique_ptr<sendspin::codec::Decoder> decoder_;
    // Renders a wide stream that is not in the layout's own slots.
    std::optional<render::LayoutRenderer> renderer_;
    std::array<std::array<float, ac3::kSamplesPerBlock>, kMaxPcmChannels> coded_{};
    std::array<std::array<float, ac3::kSamplesPerBlock>, render::OutputLayout::kMaxSlots>
        rendered_{};
    std::vector<float> samples_;
    std::size_t channels_ = 2;
    std::uint64_t chunks_ = 0;
    std::uint64_t frames_ = 0;
    std::uint64_t undecodable_ = 0;
    std::uint64_t stream_frames_ = 0;
    std::uint32_t streams_ = 0;
};

// _iclforge_player@v1: the bursts decoded and rendered by DecodingBurstOutput, and played.
class PlayingOutputs::Bursts final : public DecodingBurstOutput {
   public:
    // `pcm` is the sink the decoding output owns; `raw` is the same.
    Bursts(PlayingOutputs& board, const render::OutputLayout& layout,
           std::unique_ptr<ScheduledPcmSink> pcm, ScheduledPcmSink* raw)
        : DecodingBurstOutput(layout, std::move(pcm)),
          board_(&board),
          pcm_(raw),
          slots_(static_cast<std::int32_t>(layout.slots())) {
        board_->watch(pcm_);
    }
    ~Bursts() override { board_->forget(pcm_); }

    bool start(const ac::StreamStart& stream) override {
        const bool started = DecodingBurstOutput::start(stream);
        reported_.reset();
        board_->note(started ? "playing" : "refused", std::string(stream_name(stream.data_type)),
                     slots_);
        board_->note_streaming(pcm_, started);
        return started;
    }
    void clear() override {
        DecodingBurstOutput::clear();
        board_->note("cleared", {}, 0);
    }
    void end() override {
        DecodingBurstOutput::end();
        board_->note("idle", {}, 0);
        board_->note_streaming(pcm_, false);
    }
    void write(const sendspin::BurstChunk& chunk, std::int64_t local_time) override {
        const std::uint64_t before = undecodable();
        DecodingBurstOutput::write(chunk, local_time);
        if (undecodable() > before) {
            board_->note_invalid(undecodable() - before);
        }
        if (decoder() && decoder() != reported_) {
            reported_ = decoder();
            board_->note_decoder(*reported_);
        }
    }
    void set_volume(std::int32_t volume, bool muted) override { pcm_->set_volume(volume, muted); }
    [[nodiscard]] OutputCounts counts() const override {
        return with_play(DecodingBurstOutput::counts(), pcm_->stats(), undecodable());
    }

   private:
    PlayingOutputs* board_;
    ScheduledPcmSink* pcm_;
    std::int32_t slots_;
    std::optional<ac::DecoderReport> reported_;
};

PlayingOutputs::PlayingOutputs(Settings settings) : settings_(std::move(settings)) {
    if (!settings_.device) {
        settings_.device = device_factory({});
    }
}

PlayingOutputs::~PlayingOutputs() = default;

void PlayingOutputs::set_layout(const render::OutputLayout& layout) {
    const std::lock_guard lock(mutex_);
    settings_.layout = layout;
}

render::OutputLayout PlayingOutputs::layout() const {
    const std::lock_guard lock(mutex_);
    return settings_.layout;
}

std::unique_ptr<StreamOutput> PlayingOutputs::stream(std::uint64_t /*connection*/) {
    return std::make_unique<Pcm>(*this, layout());
}

std::unique_ptr<BurstStreamOutput> PlayingOutputs::bursts(std::uint64_t /*connection*/) {
    const render::OutputLayout rendered = layout();
    std::unique_ptr<ScheduledPcmSink> pcm = make_sink(rendered);
    ScheduledPcmSink* const raw = pcm.get();
    return std::make_unique<Bursts>(*this, rendered, std::move(pcm), raw);
}

std::unique_ptr<ScheduledPcmSink> PlayingOutputs::make_sink(
    const render::OutputLayout& layout) const {
    ScheduledPcmSink::Options options;
    options.gain = settings_.gain;
    options.layout = layout;
    options.hold = settings_.hold != nullptr ? settings_.hold : &hold();
    return std::make_unique<ScheduledPcmSink>(settings_.device(), steady_now_us, options);
}

void PlayingOutputs::set_paused(bool paused) {
    const std::lock_guard lock(mutex_);
    paused_ = paused;
    for (const Watched& watched : sinks_) {
        watched.sink->set_paused(paused);
    }
}

bool PlayingOutputs::streaming() const {
    const std::lock_guard lock(mutex_);
    return std::ranges::any_of(sinks_, &Watched::streaming);
}

PlayingStatus PlayingOutputs::status() const {
    const std::lock_guard lock(mutex_);
    PlayingStatus status = status_;
    status.play = ended_;
    for (const Watched& watched : sinks_) {
        const PlayStats stats = watched.sink->stats();
        add(status.play, stats);
        status.play.pending_frames += stats.pending_frames;
        if (watched.streaming) {
            status.play.sync_error_us = stats.sync_error_us;
        }
    }
    return status;
}

void PlayingOutputs::watch(ScheduledPcmSink* sink) {
    const std::lock_guard lock(mutex_);
    sinks_.push_back({.sink = sink, .streaming = false});
    if (paused_) {
        sink->set_paused(true);
    }
}

void PlayingOutputs::forget(ScheduledPcmSink* sink) {
    const PlayStats stats = sink->stats();
    {
        const std::lock_guard lock(mutex_);
        add(ended_, stats);
        std::erase_if(sinks_, [sink](const Watched& watched) { return watched.sink == sink; });
    }
    if (settings_.ended && stats.measured != 0) {
        settings_.ended(stats);
    }
}

void PlayingOutputs::note(const std::string& state, const std::string& codec,
                          std::int32_t channels) {
    const std::lock_guard lock(mutex_);
    status_.state = state;
    if (!codec.empty()) {
        status_.codec = codec;
        status_.channels = channels;
        status_.objects = 0;
        status_.objects_placed = false;
    }
}

void PlayingOutputs::note_decoder(const ac::DecoderReport& report) {
    const std::lock_guard lock(mutex_);
    status_.objects = report.objects;
    status_.objects_placed = report.objects_placed;
}

void PlayingOutputs::note_invalid(std::uint64_t count) {
    const std::lock_guard lock(mutex_);
    status_.invalid += count;
}

void PlayingOutputs::note_streaming(const ScheduledPcmSink* sink, bool streaming) {
    const std::lock_guard lock(mutex_);
    for (Watched& watched : sinks_) {
        if (watched.sink == sink) {
            watched.streaming = streaming;
        }
    }
}

}  // namespace iclforge::sink
