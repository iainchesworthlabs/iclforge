#include "performance_stream.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <fmt/format.h>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

#include "decoder_settings.hpp"
#include "iclforge/ac3/core/types.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/latency.hpp"
#include "iclforge/ac3/meta/bsi.hpp"
#include "iclforge/dsp/resampler.hpp"
#include "iclforge/dsp/stream_resampler.hpp"
#include "iclforge/sendspin/codec.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "item_lyrics.hpp"
#include "stream_decoder.hpp"

namespace iclforge::inline v1::hearth {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxParts = 5;
constexpr std::size_t kFrame = static_cast<std::size_t>(ac3::kSamplesPerFrame);
// What a decoder's output lags the encoder's input by.
constexpr std::size_t kEncoderDelay = static_cast<std::size_t>(ac3::kTransformDelaySamples);
// The frames a level is measured in: 20 ms at 48 kHz.
constexpr std::size_t kLevelBlock = 960;
// A level block this far below the loudest is a pause and is not counted.
constexpr double kPauseRatio = 0.001;  // 30 dB, in power
// Where an item has no vocal to match, the take is set this far below one channel of the backing.
constexpr double kBelowBackingDb = 3.0;
// How far a take is moved, and the peak it is held to, so that a sound near the microphone is not
// raised to full scale by a quiet voice.
constexpr double kMaxRaiseDb = 24.0;
constexpr double kMaxCutDb = 12.0;
constexpr double kPeak = 0.891;  // -1 dBFS

// The mean power of a part's blocks that are not pauses.
class LevelMeter {
   public:
    void add(std::span<const float> samples) {
        for (const float sample : samples) {
            const auto value = static_cast<double>(sample);
            energy_ += value * value;
            peak_ = std::max(peak_, std::abs(value));
            if (++filled_ == kLevelBlock) {
                blocks_.push_back(energy_ / static_cast<double>(kLevelBlock));
                energy_ = 0.0;
                filled_ = 0;
            }
        }
    }
    [[nodiscard]] double peak() const { return peak_; }
    // 0 for silence.
    [[nodiscard]] double power() const {
        const double loudest =
            blocks_.empty() ? 0.0 : *std::ranges::max_element(blocks_);
        double sum = 0.0;
        std::size_t count = 0;
        for (const double block : blocks_) {
            if (block > 0.0 && block >= loudest * kPauseRatio) {
                sum += block;
                ++count;
            }
        }
        return count == 0 ? 0.0 : sum / static_cast<double>(count);
    }

   private:
    std::vector<double> blocks_;
    double energy_ = 0.0;
    double peak_ = 0.0;
    std::size_t filled_ = 0;
};

// What the new stream is: its coding mode, and where in the parts walk_item() gives each of its
// channels comes from. kVoice is the take.
constexpr std::size_t kVoice = static_cast<std::size_t>(-1);
struct Plan {
    ac3::Acmod acmod = ac3::Acmod::k2_1;
    const char* mode = "2/1";
    std::vector<std::size_t> channels;
    // The item's own vocal that the take replaces, which its level is matched to.
    std::optional<std::size_t> replaced;
    // The item's channels are taken as they are coded.
    bool as_coded = false;
    std::uint32_t item_rate = 0;
    std::uint32_t rate = 48000;
    int dialnorm = 31;
    ac3::meta::CentreMixLevel centre = ac3::meta::CentreMixLevel::kMinus3dB;
    ac3::meta::SurroundMixLevel surround = ac3::meta::SurroundMixLevel::kMinus3dB;
};

// The rates AC-3 has; an item at another is converted to 48 kHz.
[[nodiscard]] std::optional<ac3::SampleRate> ac3_rate(std::uint32_t hz) {
    switch (hz) {
        case 48000:
            return ac3::SampleRate::k48000;
        case 44100:
            return ac3::SampleRate::k44100;
        case 32000:
            return ac3::SampleRate::k32000;
        default:
            return std::nullopt;
    }
}

// The plan of an AC-3 karaoke item, from the mode of its first frame (Table C.2.1's order: L, M, R,
// V1, V2, a part that the mode does not have left out).
[[nodiscard]] std::optional<Plan> karaoke_plan(ac3::Acmod acmod, SungPart part) {
    Plan plan;
    plan.as_coded = true;
    plan.acmod = acmod;
    const bool second = part == SungPart::kVocal2;
    switch (acmod) {
        case ac3::Acmod::k3_0:
            plan.acmod = ac3::Acmod::k3_1;
            plan.mode = "3/1";
            plan.channels = {0, 1, 2, kVoice};
            return plan;
        case ac3::Acmod::k2_1:
            plan.mode = "2/1";
            plan.channels = {0, 1, kVoice};
            plan.replaced = 2;
            return plan;
        case ac3::Acmod::k3_1:
            plan.mode = "3/1";
            plan.channels = {0, 1, 2, kVoice};
            plan.replaced = 3;
            return plan;
        case ac3::Acmod::k2_2:
            plan.mode = "2/2";
            plan.channels = {0, 1, second ? std::size_t{2} : kVoice,
                             second ? kVoice : std::size_t{3}};
            plan.replaced = second ? 3 : 2;
            return plan;
        case ac3::Acmod::k3_2:
            plan.mode = "3/2";
            plan.channels = {0, 1, 2, second ? std::size_t{3} : kVoice,
                             second ? kVoice : std::size_t{4}};
            plan.replaced = second ? 4 : 3;
            return plan;
        default:
            return std::nullopt;
    }
}

// The Karaoke flow's rates: about 77 kbit/s a channel, at a rate Table 5.18 has.
[[nodiscard]] std::uint32_t bitrate_for(std::size_t channels) {
    return channels <= 3 ? 256 : (channels == 4 ? 320 : 384);
}

using PartsFn = std::function<std::expected<void, std::string>(
    std::span<const std::span<const float>> parts, std::size_t frames)>;

[[nodiscard]] bool cancelled(const std::atomic<bool>* cancel) {
    return cancel != nullptr && cancel->load(std::memory_order_relaxed);
}

[[nodiscard]] std::unexpected<std::string> cancelled_error() {
    return std::unexpected(std::string{"The save was cancelled."});
}

// Every frame of an AC-3 item's part of its stream, as coded.
[[nodiscard]] std::expected<void, std::string> walk_as_coded(const LoadedItem& item,
                                                             const std::atomic<bool>* cancel,
                                                             const PartsFn& take) {
    const std::vector<std::byte> stream = read_item_bytes(item);
    const auto frames = ac3::split_frames(stream);
    if (!frames || frames->empty()) {
        return std::unexpected(std::string{"The song has no AC-3 frames that can be read."});
    }
    ac3::FrameDecoder decoder{ac3::DecoderConfig{}};
    const std::vector<float> silence(kFrame, 0.0F);
    std::uint64_t at = 0;
    const std::uint64_t from = item.skip_samples;
    const std::uint64_t to =
        item.play_samples ? from + *item.play_samples : std::uint64_t{frames->size()} * kFrame;
    for (const auto& bytes : *frames) {
        if (cancelled(cancel)) {
            return cancelled_error();
        }
        const auto decoded = decoder.decode_frame(bytes);
        const std::uint64_t start = std::max(at, from);
        const std::uint64_t end = std::min(at + kFrame, to);
        if (start < end) {
            const auto offset = static_cast<std::size_t>(start - at);
            const auto count = static_cast<std::size_t>(end - start);
            // A frame that does not decode is silence of its length, so that nothing after it moves.
            std::array<std::span<const float>, kMaxParts> parts;
            for (std::size_t part = 0; part < parts.size(); ++part) {
                const bool has = decoded && part < decoded->channels.size() &&
                                 decoded->channels[part].size() == kFrame;
                parts[part] = std::span<const float>(has ? decoded->channels[part] : silence)
                                  .subspan(offset, count);
            }
            if (auto done = take(parts, count); !done) {
                return done;
            }
        }
        at += kFrame;
    }
    return {};
}

// Every frame of any other item, mixed to two channels.
[[nodiscard]] std::expected<void, std::string> walk_mixed(const std::string& path,
                                                          const ItemLoader& loader,
                                                          const std::atomic<bool>* cancel,
                                                          const PartsFn& take) {
    auto session = Session::open(path, loader);
    if (!session) {
        return std::unexpected(session.error());
    }
    DecoderSettings settings;
    // The whole dynamic range, with the dialogue at -31 dBFS where the stream says where it is, which
    // is what the new stream's own dialnorm then says. A karaoke programme gives its backing and
    // guide and no vocals.
    settings.mode = ac3::OperatingMode::kCustom;
    settings.drc_cut = 0.0;
    settings.drc_boost = 0.0;
    settings.karaoke = ac3::KaraokeReproduction::kCapable;
    settings.karaoke_vocals = ac3::KaraokeVocals::kNone;
    // A heap object, because it is most of what was a 28 kB stack frame.
    const auto decoder = std::make_unique<StreamDecoder>(
        render::OutputLayout::named("2.0").value(), session->facts().sample_rate, settings);
    std::expected<void, std::string> result{};
    const StreamDecoder::BlockFn deliver = [&](std::span<const std::span<const float>> slots,
                                               std::size_t frames) {
        if (result) {
            result = take(slots.first(std::min<std::size_t>(slots.size(), 2)), frames);
        }
    };
    while (!session->finished()) {
        if (cancelled(cancel)) {
            return cancelled_error();
        }
        const std::uint64_t before = session->position_samples();
        const auto rendered = session->render(*decoder, deliver, kFrame);
        if (!result) {
            return result;
        }
        if (!rendered && !session->finished() && session->position_samples() == before) {
            // A unit that does not decode ends the call and the session goes on from the next, but
            // one that never moves is a stream that cannot be read.
            return std::unexpected(rendered.error());
        }
    }
    return {};
}

struct Take {
    std::vector<float> samples;
    std::uint32_t rate = 0;
};

// The take back from the FLAC that TakeRecorder wrote: the marker and STREAMINFO, 42 bytes, and
// its frames.
[[nodiscard]] std::expected<Take, std::string> read_take(const fs::path& path) {
    constexpr std::size_t kHeader = 42;
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
    if (bytes.size() <= kHeader) {
        return std::unexpected(std::string{"The take's file cannot be read."});
    }
    std::vector<std::uint8_t> data(bytes.size());
    std::ranges::transform(bytes, data.begin(), [](char c) { return static_cast<std::uint8_t>(c); });
    sendspin::messages::PlayerStream stream;
    stream.format.codec = sendspin::messages::Codec::kFlac;
    stream.format.channels = 1;
    // STREAMINFO: 20 bits of rate at byte 18.
    const std::uint32_t rate = (std::uint32_t{data[18]} << 12U) | (std::uint32_t{data[19]} << 4U) |
                               (std::uint32_t{data[20]} >> 4U);
    stream.format.sample_rate = static_cast<std::int32_t>(rate);
    stream.format.bit_depth = 24;
    stream.codec_header.assign(data.begin(), data.begin() + kHeader);
    const auto decoder = sendspin::codec::make_decoder(stream);
    if (!decoder || rate == 0) {
        return std::unexpected(std::string{"The take is not a recording that Hearth made."});
    }
    const auto decoded = decoder->decode(std::span<const std::uint8_t>(data).subspan(kHeader));
    if (!decoded || decoded->empty()) {
        return std::unexpected(std::string{"The take has no sound that can be read."});
    }
    Take take;
    take.rate = rate;
    take.samples.reserve(decoded->size());
    for (const std::int32_t sample : *decoded) {
        take.samples.push_back(static_cast<float>(sample) / 8388608.0F);
    }
    return take;
}

// The item's backing converted to the rate of the new stream, where it has another.
class RateConverter {
   public:
    RateConverter(std::uint32_t from, std::uint32_t to) : resampler_(from, to, kMaxParts) {}
    [[nodiscard]] std::expected<void, std::string> convert(
        std::span<const std::span<const float>> parts, std::size_t frames, const PartsFn& take) {
        for (std::vector<float>& channel : out_) {
            channel.clear();
        }
        resampler_.process(parts, frames, out_);
        std::array<std::span<const float>, kMaxParts> views;
        for (std::size_t i = 0; i < views.size(); ++i) {
            views[i] = out_[i];
        }
        return take(views, out_.front().size());
    }

   private:
    dsp::StreamResampler resampler_;
    std::vector<std::vector<float>> out_ = std::vector<std::vector<float>>(kMaxParts);
};

// A file that is removed again unless it is kept.
class PartialFile {
   public:
    explicit PartialFile(fs::path path) : path_(std::move(path)) {}
    PartialFile(const PartialFile&) = delete;
    PartialFile& operator=(const PartialFile&) = delete;
    ~PartialFile() {
        std::error_code error;
        fs::remove(path_, error);
    }
    [[nodiscard]] const fs::path& path() const { return path_; }

   private:
    fs::path path_;
};

// How far the take is moved, as a factor.
[[nodiscard]] double voice_gain(const LevelMeter& voice, double target_power) {
    const double power = voice.power();
    if (power <= 0.0 || target_power <= 0.0) {
        return 1.0;
    }
    const double db = std::clamp(10.0 * std::log10(target_power / power), -kMaxCutDb, kMaxRaiseDb);
    const double gain = std::pow(10.0, db / 20.0);
    return voice.peak() > 0.0 ? std::min(gain, std::max(kPeak / voice.peak(), 0.0)) : gain;
}

}  // namespace

SungPart sung_part(const std::string& reference) {
    return reference.find("(V2)") != std::string::npos ? SungPart::kVocal2 : SungPart::kVocal1;
}

std::expected<PerformanceStreamInfo, std::string> save_performance_stream(
    const PerformanceStreamRequest& request, const ItemLoader& loader,
    const std::atomic<bool>* cancel, const std::function<void(double)>& progress) {
    auto take = read_take(request.take);
    if (!take) {
        return std::unexpected(take.error());
    }

    // What the item is, and from that what the stream is.
    std::uint64_t total = 0;
    Plan plan;
    plan.channels = {0, 1, kVoice};
    LoadedItem coded;
    {
        const auto session = Session::open(request.item_path, loader);
        if (!session) {
            return std::unexpected("The song this was sung to cannot be opened: " + session.error());
        }
        plan.item_rate = session->facts().sample_rate;
        total = session->total_samples();
        if (session->facts().karaoke && session->facts().codec == ItemCodec::kAc3) {
            const auto first = ac3::FrameDecoder{ac3::DecoderConfig{}}.decode_frame(session->first_unit());
            auto as_coded = first ? karaoke_plan(first->acmod, request.part) : std::nullopt;
            if (as_coded) {
                as_coded->item_rate = plan.item_rate;
                as_coded->dialnorm = first->dialnorm;
                as_coded->centre = first->cmixlev.value_or(as_coded->centre);
                as_coded->surround = first->surmixlev.value_or(as_coded->surround);
                plan = std::move(*as_coded);
            }
        }
    }
    if (plan.item_rate == 0 || total == 0) {
        return std::unexpected(std::string{"The song this was sung to has no length."});
    }
    if (plan.as_coded) {
        auto loaded = loader(request.item_path);
        if (!loaded) {
            return std::unexpected(loaded.error());
        }
        coded = std::move(*loaded);
    }
    plan.rate = ac3_rate(plan.item_rate) ? plan.item_rate : 48000;
    // Two passes: the first is a quarter of the work, which has no encoder in it.
    std::uint64_t walked = 0;
    const auto walk = [&](double from, double share, const PartsFn& parts) {
        walked = 0;
        const PartsFn counted = [&](std::span<const std::span<const float>> views,
                                    std::size_t frames) -> std::expected<void, std::string> {
            walked += frames;
            if (progress) {
                progress(from + (share * std::min(1.0, static_cast<double>(walked) /
                                                           static_cast<double>(total))));
            }
            return parts(views, frames);
        };
        return plan.as_coded ? walk_as_coded(coded, cancel, counted)
                             : walk_mixed(request.item_path, loader, cancel, counted);
    };

    LevelMeter reference;
    if (auto done = walk(0.0, 0.25,
                         [&](std::span<const std::span<const float>> parts, std::size_t frames)
                             -> std::expected<void, std::string> {
                             const std::size_t part = plan.replaced.value_or(0);
                             if (part < parts.size()) {
                                 reference.add(parts[part].first(frames));
                             }
                             return {};
                         });
        !done) {
        return std::unexpected(done.error());
    }
    LevelMeter sung;
    sung.add(take->samples);
    const double gain = voice_gain(
        sung, reference.power() *
                  (plan.replaced ? 1.0 : std::pow(10.0, -kBelowBackingDb / 10.0)));
    std::vector<float> voice = dsp::resample(take->samples, take->rate, plan.rate);
    for (float& sample : voice) {
        sample = static_cast<float>(static_cast<double>(sample) * gain);
    }
    // Where the voice's first sample goes in the new stream, in its samples.
    const std::int64_t voice_at =
        request.item_start_ms * static_cast<std::int64_t>(plan.rate) / 1000;

    ac3::EncoderConfig config;
    config.sample_rate = *ac3_rate(plan.rate);
    config.bitrate_kbps = bitrate_for(plan.channels.size());
    config.acmod = plan.acmod;
    config.dialnorm = plan.dialnorm;
    config.cmixlev = plan.centre;
    config.surmixlev = plan.surround;
    config.info.bsmod = ac3::meta::BitstreamMode::kVoiceOverOrKaraoke;
    // Kilobytes of transform state: kept off the stack.
    const auto encoder = std::make_unique<ac3::FrameEncoder>(config);

    fs::path partial_name = request.out;
    partial_name += ".partial";
    const PartialFile partial(partial_name);
    std::ofstream out(partial.path(), std::ios::binary | std::ios::trunc);
    if (!out) {
        return std::unexpected(std::string{"The karaoke stream's file could not be created."});
    }

    std::vector<std::vector<float>> queued(plan.channels.size());
    const auto encode = [&]() -> std::expected<void, std::string> {
        std::array<std::span<const float>, kMaxParts> views;
        for (std::size_t channel = 0; channel < queued.size(); ++channel) {
            views[channel] = std::span<const float>(queued[channel]).first(kFrame);
        }
        const auto frame =
            encoder->encode_frame(std::span<const std::span<const float>>(views).first(queued.size()));
        if (!frame) {
            return std::unexpected(fmt::format("The AC-3 encoder refused a frame: {}.",
                                               ac3::describe(frame.error())));
        }
        out.write(reinterpret_cast<const char*>(frame->data()),
                  static_cast<std::streamsize>(frame->size()));
        if (!out) {
            return std::unexpected(std::string{"The karaoke stream could not be written."});
        }
        for (std::vector<float>& channel : queued) {
            channel.erase(channel.begin(), channel.begin() + static_cast<std::ptrdiff_t>(kFrame));
        }
        return {};
    };

    // The new stream decodes 256 samples behind what is encoded, so that much is left out of its
    // start, and the song and the words stay where they are in the item.
    std::uint64_t given = 0;
    const PartsFn queue = [&](std::span<const std::span<const float>> parts,
                              std::size_t frames) -> std::expected<void, std::string> {
        const std::uint64_t start = given;
        given += frames;
        const std::size_t skip = start < kEncoderDelay
                                     ? std::min(frames, static_cast<std::size_t>(
                                                            kEncoderDelay - start))
                                     : 0;
        for (std::size_t channel = 0; channel < queued.size(); ++channel) {
            std::vector<float>& samples = queued[channel];
            if (plan.channels[channel] != kVoice) {
                const std::size_t part = plan.channels[channel];
                if (part < parts.size()) {
                    samples.insert(samples.end(), parts[part].begin() + static_cast<std::ptrdiff_t>(skip),
                                   parts[part].begin() + static_cast<std::ptrdiff_t>(frames));
                } else {
                    samples.resize(samples.size() + (frames - skip), 0.0F);
                }
                continue;
            }
            for (std::size_t i = skip; i < frames; ++i) {
                const std::int64_t at = static_cast<std::int64_t>(start + i) - voice_at;
                samples.push_back(at >= 0 && static_cast<std::uint64_t>(at) < voice.size()
                                      ? voice[static_cast<std::size_t>(at)]
                                      : 0.0F);
            }
        }
        while (queued.front().size() >= kFrame) {
            if (auto done = encode(); !done) {
                return done;
            }
        }
        return {};
    };
    std::optional<RateConverter> converter;
    if (plan.rate != plan.item_rate) {
        converter.emplace(plan.item_rate, plan.rate);
    }
    if (auto done = walk(0.25, 0.75,
                         [&](std::span<const std::span<const float>> parts, std::size_t frames)
                             -> std::expected<void, std::string> {
                             return converter ? converter->convert(parts, frames, queue)
                                              : queue(parts, frames);
                         });
        !done) {
        return std::unexpected(done.error());
    }
    // The end: silence to a whole frame, and enough of it that the last sample comes out.
    const std::size_t left = queued.front().size() + kEncoderDelay;
    const std::size_t padded = ((left + kFrame - 1) / kFrame) * kFrame;
    for (std::vector<float>& channel : queued) {
        channel.resize(padded, 0.0F);
    }
    while (!queued.front().empty()) {
        if (auto done = encode(); !done) {
            return std::unexpected(done.error());
        }
    }
    out.close();
    std::error_code error;
    if (out) {
        fs::rename(partial.path(), request.out, error);
    }
    if (!out || error) {
        return std::unexpected(std::string{"The karaoke stream could not be written."});
    }

    PerformanceStreamInfo info;
    info.stream = request.out;
    info.mode = plan.mode;
    info.bitrate_kbps = config.bitrate_kbps;
    info.seconds = static_cast<double>(given) / static_cast<double>(plan.rate);
    info.voice_gain_db = 20.0 * std::log10(gain);
    // The words of the song are the words of the performance. A song without any, or with some that
    // cannot be read, is a stream without them.
    const auto milliseconds = static_cast<std::int64_t>(info.seconds * 1000.0);
    if (auto placed = place_item_lyrics(request.item_path, request.out, milliseconds)) {
        info.lyrics = std::move(*placed);
    }
    return info;
}

}  // namespace iclforge::hearth
