#include "native_sink.hpp"

#include <android/log.h>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "audio_link.hpp"
#include "iclforge/lyrics/stage.hpp"
#include "iclforge/render/layout.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/session_driver.hpp"
#include "iclforge/sink/frame_device.hpp"
#include "iclforge/sink/lyric_frame.hpp"
#include "iclforge/sink/passthrough.hpp"
#include "iclforge/sink/playing_outputs.hpp"
#include "iclforge/sink/route_output.hpp"
#include "iclforge/sink/sink.hpp"
#include "iclforge/sink/status_json.hpp"

namespace iclforge::inline v1::hearth_android {

namespace {

constexpr const char* kTag = "HearthSink";
// The most lines kept for the screen to read: it polls, and a pairing code is one line.
constexpr std::size_t kMaxKeptLines = 400;

// What the sink says, kept for the screen and written to logcat.
class LogBuffer final : public sink::Log {
   public:
    void line(std::string_view text) override {
        __android_log_print(ANDROID_LOG_INFO, kTag, "%.*s", static_cast<int>(text.size()), text.data());
        const std::lock_guard lock(mutex_);
        lines_.emplace_back(text);
        if (lines_.size() > kMaxKeptLines) {
            lines_.pop_front();
        }
    }

    [[nodiscard]] std::vector<std::string> drain() {
        const std::lock_guard lock(mutex_);
        std::vector<std::string> out(lines_.begin(), lines_.end());
        lines_.clear();
        return out;
    }

   private:
    std::mutex mutex_;
    std::deque<std::string> lines_;
};

// The half of the extension role's output that hands the stream on as it is, through the process's
// one AudioTrack. It keeps its link in a base, so that the link is made before the output that
// refers to it and outlives it, and tells the app's outputs when it is made and gone, for audio
// focus.
class AppOutputs;

struct LinkHolder {
    explicit LinkHolder(std::unique_ptr<sink::BurstLink> held) : link(std::move(held)) {}
    std::unique_ptr<sink::BurstLink> link;
};

class AppBurstOutput final : private LinkHolder, public sink::PassthroughOutput {
   public:
    AppBurstOutput(AppOutputs& owner, std::unique_ptr<sink::BurstLink> link);
    ~AppBurstOutput() override;

   private:
    AppOutputs* owner_;
};

// The platform's output device (AAudio), for a stream decoded here. It has the pass-through track
// let the route go before it opens.
class RouteDevice final : public sink::FrameDevice {
   public:
    explicit RouteDevice(std::shared_ptr<SharedAudio> audio)
        : audio_(std::move(audio)), device_(sink::make_audio_device({})) {}

    [[nodiscard]] bool open(std::uint32_t sample_rate,
                            const render::OutputLayout& layout) override {
        audio_->release();
        delay_ms_ = 0;
        rate_ = sample_rate;
        open_ = device_->open(sample_rate, layout);
        return open_;
    }
    void close() override {
        if (open_) {
            __android_log_print(
                ANDROID_LOG_INFO, "HearthOutput",
                "decoded output closed: %u Hz, device delay %llu ms, %llu underruns", rate_,
                static_cast<unsigned long long>(delay_ms_),
                static_cast<unsigned long long>(device_->underruns()));
            open_ = false;
        }
        device_->close();
    }
    [[nodiscard]] bool submit(std::span<const float> interleaved) override {
        return device_->submit(interleaved);
    }
    [[nodiscard]] std::uint64_t pending_frames() const override {
        return device_->pending_frames();
    }
    [[nodiscard]] std::uint64_t delay_frames() const override {
        const std::uint64_t frames = device_->delay_frames();
        if (rate_ != 0) {
            delay_ms_ = std::max(delay_ms_, frames * 1000 / rate_);
        }
        return frames;
    }
    void flush() override { device_->flush(); }
    [[nodiscard]] std::uint64_t underruns() const override { return device_->underruns(); }
    [[nodiscard]] bool running() const override { return device_->running(); }

   private:
    std::shared_ptr<SharedAudio> audio_;
    std::unique_ptr<sink::FrameDevice> device_;
    bool open_ = false;
    std::uint32_t rate_ = 0;
    // The most delay the device stated while it was open, for the log.
    mutable std::uint64_t delay_ms_ = 0;
};

// How a decoded stream kept its time.
void log_played(const sink::PlayStats& stats) {
    __android_log_print(
        ANDROID_LOG_INFO, "HearthOutput",
        "decoded stream ended: %llu bursts, %llu corrected, last error %lld us, worst "
        "error %lld us, %llu frames dropped, %llu of silence, %llu trimmed",
        static_cast<unsigned long long>(stats.measured),
        static_cast<unsigned long long>(stats.corrected),
        static_cast<long long>(stats.sync_error_us),
        static_cast<long long>(stats.worst_sync_error_us),
        static_cast<unsigned long long>(stats.dropped_frames),
        static_cast<unsigned long long>(stats.silence_frames),
        static_cast<unsigned long long>(stats.trimmed_frames));
}

// The box's own devices, which share its one route.
[[nodiscard]] AudioDevices box_devices() {
    auto audio = std::make_shared<SharedAudio>();
    return {.make_link = [audio] { return audio->make_link(); },
            .routes = [audio] { return audio->routes(); },
            .device = [audio] { return std::make_unique<RouteDevice>(audio); }};
}

[[nodiscard]] std::int64_t steady_now_us() {
    static const sendspin::SteadyClock clock;
    return clock.now_us();
}

// player@v1's streams are decoded and played. The extension role's go to the receiver as they are
// where the route takes them, and are decoded and played where it does not, and for a karaoke
// reproduction.
class AppOutputs final : public sink::Outputs {
   public:
    explicit AppOutputs(AudioDevices devices)
        : devices_(std::move(devices)),
          playing_({.device = devices_.device,
                    .layout = render::OutputLayout::stereo(),
                    .hold = &hold(),
                    .ended = log_played}) {}

    [[nodiscard]] std::unique_ptr<sink::StreamOutput> stream(std::uint64_t connection) override {
        return playing_.stream(connection);
    }
    [[nodiscard]] std::unique_ptr<sink::BurstStreamOutput> bursts(
        std::uint64_t connection) override {
        auto coded = std::make_unique<AppBurstOutput>(*this, devices_.make_link());
        coded->run();
        return std::make_unique<sink::RouteOutput>(
            std::move(coded), playing_.bursts(connection),
            [routes = devices_.routes](const sendspin::player::StreamStart& stream) {
                return std::ranges::contains(routes(), stream.data_type);
            },
            steady_now_us);
    }

    // The channels of PCM the route takes, which decides what the outputs of the next connections
    // render to: eight is 7.1, six is 5.1 and anything else is stereo, which every route plays.
    void set_pcm_channels(std::int32_t channels) {
        const std::optional<render::OutputLayout> layout =
            render::OutputLayout::parse(channels >= 8   ? "7.1"
                                        : channels >= 6 ? "5.1"
                                                        : "2.0");
        if (layout) {
            playing_.set_layout(*layout);
        }
    }
    [[nodiscard]] sink::Options::Rendering rendering() const {
        const render::OutputLayout layout = playing_.layout();
        return {.layout = std::string(layout.text()),
                .output_count = static_cast<std::int32_t>(layout.slots()),
                .pcm_channels = sink::pcm_widths(layout)};
    }

    // Another source holds the device (audio focus), or has given it back.
    void set_paused(bool paused) {
        playing_.set_paused(paused);
        const std::lock_guard lock(mutex_);
        paused_ = paused;
        for (AppBurstOutput* output : live_) {
            output->set_paused(paused);
        }
    }

    // Whether any connection has a stream open on the device: what audio focus is taken for.
    [[nodiscard]] bool streaming() const {
        if (playing_.streaming()) {
            return true;
        }
        const std::lock_guard lock(mutex_);
        return std::ranges::any_of(live_, [](const AppBurstOutput* output) { return output->streaming(); });
    }

    void add(AppBurstOutput* output) {
        const std::lock_guard lock(mutex_);
        live_.push_back(output);
        if (paused_) {
            output->set_paused(true);
        }
    }
    void remove(AppBurstOutput* output) {
        const std::lock_guard lock(mutex_);
        std::erase(live_, output);
    }

   private:
    AudioDevices devices_;
    sink::PlayingOutputs playing_;
    mutable std::mutex mutex_;
    std::vector<AppBurstOutput*> live_;
    bool paused_ = false;
};

[[nodiscard]] sink::PassthroughOptions app_options(const AppOutputs& owner) {
    sink::PassthroughOptions options;
    options.hold = &owner.hold();
    options.note = [](std::string_view text) {
        __android_log_print(ANDROID_LOG_INFO, "HearthPassthrough", "%.*s", static_cast<int>(text.size()), text.data());
    };
    return options;
}

AppBurstOutput::AppBurstOutput(AppOutputs& owner, std::unique_ptr<sink::BurstLink> link)
    : LinkHolder(std::move(link)), PassthroughOutput(*this->link, steady_now_us, app_options(owner)), owner_(&owner) {
    owner_->add(this);
}

AppBurstOutput::~AppBurstOutput() {
    owner_->remove(this);
}

}  // namespace

class NativeSink::Impl {
   public:
    explicit Impl(AudioDevices devices) : outputs(std::move(devices)) {}

    mutable std::mutex mutex;
    // The log and the outputs, which have the devices, outlive the sink, which refers to both.
    LogBuffer log;
    AppOutputs outputs;
    std::unique_ptr<sink::Sink> sink;
};

NativeSink::NativeSink() : NativeSink(box_devices()) {}

NativeSink::NativeSink(AudioDevices devices) : impl_(std::make_unique<Impl>(std::move(devices))) {}

NativeSink::~NativeSink() {
    stop();
}

std::string NativeSink::start(const std::string& state_directory, const std::string& name, std::uint16_t port) {
    stop();
    sink::Options options;
    options.name = name;
    options.product_name = "hearth-android";
    options.address = "0.0.0.0";
    options.port = port;
    options.state_directory = state_directory;
    // NsdManager advertises (the service's own), and a pairing code is shown, not typed on the box.
    options.advertise = false;
    options.code_method = sink::CodeMethod::kDynamic;
    options.pairing_gesture = "On the TV, choose Allow pairing.";
    options.unpaired_access = false;
    // PCM first, which a server on the same network sends without loss and without work.
    options.codecs = {sendspin::messages::Codec::kPcm, sendspin::messages::Codec::kFlac,
                      sendspin::messages::Codec::kOpus};
    // Every coded format: the receiver has it where the route takes it, and this app decodes it
    // where the route does not.
    options.extension_role = true;
    options.data_types = {sendspin::player::DataType::kAc3, sendspin::player::DataType::kEac3,
                          sendspin::player::DataType::kAc4, sendspin::player::DataType::kTruehd};
    options.karaoke = true;
    options.karaoke_eac3 = true;
    // The HDMI output changes under the app, so each connection is told what the route is when it
    // is made.
    options.rendering_now = [outputs = &impl_->outputs] { return outputs->rendering(); };
    options.buffer_capacity = 8ULL * 1024 * 1024;
    // The first burst can be placed once the track has been opened, eight bursts queued (it does not
    // move before that) and its position has begun to report: about 0.5 s on a Shield. A server that
    // starts a stream with the lead the test sink asks for (0.5 s) has its first bursts due before
    // that, and they are dropped; 0.8 s leaves the margin that the first run showed was needed.
    options.required_lead_time_ms = 800;
    // The words of a karaoke item are held and followed on the sink's own clock, and drawn
    // (lyric_frame()): the most a server may send one message of.
    options.lyrics_max_bytes = sendspin::player::kMaxLyricsBytes;
    // What the server says is playing (metadata@v1), so an item with no lyrics still has a title on
    // the screen (D7). The sink keeps it per connection and Sink::lyric_frame() reads it.
    options.other_roles = {"metadata@v1"};
    // What the remote may ask the server for (D8): the reproduction and which vocals.
    options.requests = {"karaoke", "karaoke_vocals"};

    std::expected<std::unique_ptr<sink::Sink>, std::string> started =
        sink::Sink::start(std::move(options), impl_->outputs, impl_->log);
    if (!started) {
        return started.error();
    }
    const std::lock_guard lock(impl_->mutex);
    impl_->sink = std::move(*started);
    return {};
}

void NativeSink::set_external_source(bool external) {
    const std::lock_guard lock(impl_->mutex);
    if (impl_->sink) {
        impl_->sink->set_external_source(external);
    }
    impl_->outputs.set_paused(external);
}

sink::Outputs& NativeSink::outputs() {
    return impl_->outputs;
}

void NativeSink::set_pcm_channels(std::int32_t channels) {
    impl_->outputs.set_pcm_channels(channels);
}

bool NativeSink::streaming() const {
    return impl_->outputs.streaming();
}

void NativeSink::stop() {
    std::unique_ptr<sink::Sink> stopping;
    {
        const std::lock_guard lock(impl_->mutex);
        stopping = std::move(impl_->sink);
    }
    // Destroyed outside the lock: its threads may be reporting through the log.
    stopping.reset();
}

bool NativeSink::running() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->sink != nullptr;
}

std::uint16_t NativeSink::port() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->sink ? impl_->sink->port() : std::uint16_t{0};
}

std::string NativeSink::client_id() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->sink ? impl_->sink->client_id() : std::string{};
}

SinkTotals NativeSink::totals() const {
    const std::lock_guard lock(impl_->mutex);
    SinkTotals out;
    if (!impl_->sink) {
        return out;
    }
    const sink::Sink::Totals totals = impl_->sink->totals();
    out.connections = totals.connections;
    out.streams = totals.streams;
    out.chunks = totals.chunks;
    out.frames = totals.frames;
    out.burst_streams = totals.burst_streams;
    out.bursts = totals.bursts;
    out.burst_frames = totals.burst_frames;
    return out;
}

std::vector<std::string> NativeSink::drain_log() {
    return impl_->log.drain();
}

void NativeSink::request_vocals(std::int32_t vocals) {
    namespace player = sendspin::player;
    // 0 is none, 1 and 2 the voices, anything else both (the sheet's row order).
    const player::KaraokeVocals choice = vocals == 0   ? player::KaraokeVocals::kNone
                                         : vocals == 1 ? player::KaraokeVocals::kV1
                                         : vocals == 2 ? player::KaraokeVocals::kV2
                                                       : player::KaraokeVocals::kBoth;
    const std::lock_guard lock(impl_->mutex);
    if (impl_->sink) {
        impl_->sink->send_request(sink::vocals_request(choice));
    }
}

void NativeSink::allow_pairing() {
    const std::lock_guard lock(impl_->mutex);
    if (impl_->sink) {
        impl_->sink->open_window();
    }
}

void NativeSink::cancel_pairing() {
    const std::lock_guard lock(impl_->mutex);
    if (impl_->sink) {
        impl_->sink->cancel_pairing();
    }
}

std::string NativeSink::status_json() const {
    sink::Sink::Status status;
    {
        const std::lock_guard lock(impl_->mutex);
        if (impl_->sink) {
            status = impl_->sink->status();
        }
    }
    return sink::status_json(status);
}

std::string NativeSink::lyric_frame_json(std::int32_t delay_ms) const {
    const std::lock_guard lock(impl_->mutex);
    if (!impl_->sink) {
        return sink::lyric_frame_json(sink::LyricFrame{});
    }
    return sink::lyric_frame_json(impl_->sink->lyric_frame(delay_ms, sink::kScreenStageOptions));
}

}  // namespace iclforge::hearth_android
