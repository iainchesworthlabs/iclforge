#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "platform/process.hpp"

#include "iclforge/ac3/core/eac3_tables.hpp"
#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/output.hpp"
#include "iclforge/ac3/decoder/serving.hpp"
#include "iclforge/containers/iec61937/iec61937.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac3/io/wav.hpp"
#include "iclforge/render/layout.hpp"
#include "iclforge/render/render.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/noise.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"
#include "iclforge/sendspin/server_host.hpp"
#include "iclforge/sendspin/server_store.hpp"
#include "iclforge/sendspin/state_roles.hpp"
#include "iclforge/sendspin/stream_roles.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "burst_output.hpp"
#include "file_writer.hpp"
#include "sink.hpp"

// A ServerHost and two test sinks in process over loopback WebSockets, with mDNS off: the host
// dials both and plays one programme to them as a group. Approved for unpaired access, they take
// player@v1, PCM to one and FLAC to the other; paired by their tokens, they take
// _iclforge_player@v1, and the programme is the Dolby Encoding Engine's E-AC-3 JOC fixture in
// bursts, rendered to their speaker layout with its objects. Each sink's WAV holds exactly what a
// local decode and render of the programme gives, and every chunk's logged play time puts the
// programme's first frame at the same local time on both sinks, within 1 ms: the group plays in
// step. A hidden case, [hearth-soak], plays the
// E-AC-3 programme for ten minutes. Sinks that list the other roles get the group's metadata,
// colours, transport, artwork and visualizer frames, and a controller's volume and mute reach every
// player in the group.
//
// It dials, so under ThreadSanitizer it needs what libs/sendspin/tests/test_websocket.cpp says.

namespace {

namespace fs = std::filesystem;
namespace m = iclforge::sendspin::messages;
namespace testsink = iclforge::hearth::testsink;
using namespace std::chrono_literals;

// See apps/forge/cli/tests/test_cli.cpp's own scratch_dir comment for why every
// TEST_CASE below folds this into its scratch leaf, on top of
// ICLFORGE_TEST_SCRATCH_DIR's build-tree rooting.
std::string scratch_pid_suffix() { return iclforge::test::platform::process_id(); }

class QuietLog final : public testsink::SinkLog {
   public:
    void line(std::string_view text) override {
        const std::lock_guard lock(mutex_);
        const std::size_t at = text.find("PAIRING CODE ");
        if (at != std::string_view::npos) {
            std::string digits;
            for (const char c : text.substr(at + 13)) {
                if (c >= '0' && c <= '9') {
                    digits.push_back(c);
                }
            }
            code_ = digits;
        }
        lines_.emplace_back(text);
    }

    // The last dynamic pairing code a sink showed, as digits.
    std::optional<std::string> code() {
        const std::lock_guard lock(mutex_);
        return code_;
    }

    // Whether any line a sink logged holds `text`.
    bool saw(std::string_view text) {
        const std::lock_guard lock(mutex_);
        return std::ranges::any_of(
            lines_, [&](const std::string& line) { return line.find(text) != std::string::npos; });
    }

   private:
    std::mutex mutex_;
    std::optional<std::string> code_;
    std::vector<std::string> lines_;
};

// A sink's log that can hold its sink where it logs that it has been activated for playback:
// inside the sink's session, with the activation taken and the client/state that answers it not
// yet sent.
class HeldLog final : public testsink::SinkLog {
   public:
    void line(std::string_view text) override {
        std::unique_lock lock(mutex_);
        if (!armed_ || text.find("activated for playback") == std::string_view::npos) {
            return;
        }
        armed_ = false;
        holding_ = true;
        changed_.notify_all();
        // Not for ever: a case that never lets go fails on what it checks, not by hanging here.
        changed_.wait_for(lock, 30s, [&] { return !holding_; });
        holding_ = false;
    }

    // The sink's next activation for playback is held until let_go().
    void hold_next() {
        const std::lock_guard lock(mutex_);
        armed_ = true;
    }

    // Waits until the sink is being held.
    bool wait_until_held(std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, timeout, [&] { return holding_; });
    }

    void let_go() {
        {
            const std::lock_guard lock(mutex_);
            holding_ = false;
        }
        changed_.notify_all();
    }

   private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool armed_ = false;
    bool holding_ = false;
};

class HostEvents final : public iclforge::sendspin::ServerHostEvents {
   public:
    void on_client(const iclforge::sendspin::ClientView& client) override {
        {
            const std::lock_guard lock(mutex_);
            clients_[client.client_id] = client;
        }
        changed_.notify_all();
    }
    void on_client_gone(const std::string& /*client_id*/) override {}
    void on_client_goodbye(const std::string& client_id, iclforge::sendspin::messages::GoodbyeReason reason) override {
        {
            const std::lock_guard lock(mutex_);
            goodbyes_[client_id] = reason;
        }
        changed_.notify_all();
    }
    void on_pairing_code_wanted(const std::string& /*client_id*/) override {}
    void on_paired(const std::string& /*client_id*/) override {}
    void on_pairing_ended(const std::string& /*client_id*/,
                          std::optional<iclforge::sendspin::pairing_messages::AbortReason> /*reason*/) override {}
    void on_log(std::string_view line) override {
        std::function<void(std::string_view)> heard;
        {
            const std::lock_guard lock(mutex_);
            heard = heard_;
        }
        if (heard) {
            heard(line);
        }
    }

    // Calls `heard` with each line the host logs from now on, on the thread that logs it and
    // before the host goes on; nothing when empty.
    void hear(std::function<void(std::string_view)> heard) {
        const std::lock_guard lock(mutex_);
        heard_ = std::move(heard);
    }

    struct Command {
        std::string group_id;
        std::string client_id;
        iclforge::sendspin::controller::CommandMessage command;
    };
    void on_controller_command(
        const std::string& group_id, const std::string& client_id,
        const iclforge::sendspin::controller::CommandMessage& command) override {
        const std::lock_guard lock(mutex_);
        commands_.push_back({.group_id = group_id, .client_id = client_id, .command = command});
    }

    template <class Predicate>
    bool wait(Predicate&& predicate, std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, timeout, [&] { return predicate(clients_); });
    }

    // The controller commands the host has passed on, in order.
    std::vector<Command> commands() {
        const std::lock_guard lock(mutex_);
        return commands_;
    }

    // _iclforge_player@v1's requests for the singer's karaoke choice (D8), in order.
    struct Request {
        std::string group_id;
        std::string client_id;
        iclforge::sendspin::player::Request request;
    };
    void on_sink_request(const std::string& group_id, const std::string& client_id,
                         const iclforge::sendspin::player::Request& request) override {
        const std::lock_guard lock(mutex_);
        requests_.push_back({.group_id = group_id, .client_id = client_id, .request = request});
    }
    std::vector<Request> requests() {
        const std::lock_guard lock(mutex_);
        return requests_;
    }

    // client/goodbye's own reason, once on_client_goodbye() has heard one for this client_id.
    std::optional<iclforge::sendspin::messages::GoodbyeReason> goodbye(
        const std::string& client_id) {
        const std::lock_guard lock(mutex_);
        const auto found = goodbyes_.find(client_id);
        return found == goodbyes_.end() ? std::nullopt : std::optional(found->second);
    }

    bool wait_for_goodbye(const std::string& client_id, std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, timeout, [&] { return goodbyes_.contains(client_id); });
    }

   private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::map<std::string, iclforge::sendspin::ClientView> clients_;
    std::vector<Command> commands_;
    std::vector<Request> requests_;
    std::map<std::string, iclforge::sendspin::messages::GoodbyeReason> goodbyes_;
    std::function<void(std::string_view)> heard_;
};

// Polls `predicate` until it holds or `timeout` passes.
template <class Predicate>
bool eventually(Predicate&& predicate, std::chrono::milliseconds timeout) {
    const auto until = std::chrono::steady_clock::now() + timeout;
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= until) {
            return false;
        }
        std::this_thread::sleep_for(20ms);
    }
    return true;
}

// Waits for `arrived`, which reads what `sinks` have taken, and gives up after 1,500 looks: 30 s or
// more. It counts looks and not time, so that a look a busy computer held up ends no wait. Nothing
// more comes to a sink whose connection has ended, so that fails the test at once.
template <class Predicate>
void taken_by_sink(Predicate&& arrived, std::initializer_list<const testsink::Sink*> sinks) {
    for (int look = 0; look < 1500; ++look) {
        // Read first: what came before the end is then in what `arrived` reads.
        const testsink::Sink* ended = nullptr;
        for (const testsink::Sink* sink : sinks) {
            ended = sink->totals().connections == 0 ? sink : ended;
        }
        if (arrived()) {
            return;
        }
        if (ended != nullptr) {
            const testsink::Sink::Totals totals = ended->totals();
            FAIL("the connection of the sink at port " << ended->port() << " has ended, after " << totals.frames
                 << " frames and " << totals.bursts << " bursts");
        }
        std::this_thread::sleep_for(20ms);
    }
}

std::unique_ptr<testsink::Sink> start_sink(const fs::path& directory, std::string name,
                                          m::Codec codec, testsink::SinkLog& log,
                                          bool unpaired_access = true) {
    testsink::SinkOptions options;
    options.name = std::move(name);
    options.address = "127.0.0.1";
    options.port = 0;
    options.state_directory = directory / "state";
    options.output_directory = directory / "out";
    options.advertise = false;
    options.unpaired_access = unpaired_access;
    options.codecs = {codec};
    options.pairing_gesture = "Press W.";
    auto sink = testsink::Sink::start(options, log);
    REQUIRE(sink.has_value());
    return std::move(*sink);
}

// The local time each logged chunk puts the stream's first frame at.
std::vector<double> first_frame_times(const fs::path& log) {
    REQUIRE(testsink::FileWriter::settle());
    std::vector<double> times;
    std::ifstream in(log);
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string local;
        std::string first;
        if (!std::getline(fields, local, ',') || !std::getline(fields, first, ',') || local == "clear") {
            continue;
        }
        times.push_back(std::stod(local) - (std::stod(first) * 1'000'000.0 / 48000.0));
    }
    return times;
}

// The only file in `directory` whose name starts with `prefix` and ends with `extension`.
fs::path only_file(const fs::path& directory, std::string_view prefix, std::string_view extension) {
    REQUIRE(testsink::FileWriter::settle());
    std::vector<fs::path> found;
    for (const fs::directory_entry& entry : fs::directory_iterator(directory)) {
        const std::string name = entry.path().filename().string();
        if (name.starts_with(prefix) && name.ends_with(extension)) {
            found.push_back(entry.path());
        }
    }
    REQUIRE(found.size() == 1);
    return found.front();
}

std::vector<std::byte> read_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    const std::string bytes{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    std::vector<std::byte> out(bytes.size());
    std::transform(bytes.begin(), bytes.end(), out.begin(), [](char c) { return static_cast<std::byte>(c); });
    return out;
}

struct PackedBurst {
    std::uint16_t pc = 0;
    std::uint16_t pd = 0;
    std::vector<std::uint8_t> payload;
    std::int64_t frame = 0;
};

// The bursts iclforge::containers::iec61937::Eac3BurstPacker makes of `stream`'s access units, `passes` times over as
// one programme: each with the Pc and Pd the packer writes, the access units it holds, and the
// programme frame of its first sample.
std::vector<PackedBurst> pack_bursts(const iclforge::ac3::io::ScannedStream& stream, int passes) {
    iclforge::containers::iec61937::Eac3BurstPacker packer;
    std::vector<PackedBurst> bursts;
    const std::uint64_t pass_samples = iclforge::ac3::io::stream_duration_samples(stream);
    PackedBurst pending;
    for (int pass = 0; pass < passes; ++pass) {
        for (std::size_t i = 0; i < stream.access_units.size(); ++i) {
            const std::span<const std::byte> unit = stream.access_units[i];
            if (pending.payload.empty()) {
                const std::optional<iclforge::ac3::io::AccessUnitTiming> timing = iclforge::ac3::io::access_unit_timing(stream, i);
                REQUIRE(timing.has_value());
                pending.frame = static_cast<std::int64_t>((pass_samples * static_cast<std::uint64_t>(pass)) +
                                                          timing->start_sample);
            }
            std::transform(unit.begin(), unit.end(), std::back_inserter(pending.payload),
                           [](std::byte b) { return std::to_integer<std::uint8_t>(b); });
            const auto burst = packer.push(unit);
            REQUIRE(burst.has_value());
            if (*burst) {
                // The carrier burst's words are little-endian: Pa, Pb, Pc, Pd, then the payload.
                const std::vector<std::byte>& words = **burst;
                const auto word = [&](std::size_t at) {
                    return static_cast<std::uint16_t>(std::to_integer<unsigned>(words[at]) |
                                                      (std::to_integer<unsigned>(words[at + 1]) << 8U));
                };
                pending.pc = word(4);
                pending.pd = word(6);
                bursts.push_back(std::move(pending));
                pending = PackedBurst{};
            }
        }
    }
    return bursts;
}

// A local decode and render of `stream`'s access units, `passes` times over, as the test sink's
// BurstOutput decodes and renders (burst_output.hpp): each block of `layout`'s slots to `consume`.
template <class Consume>
void decode_and_render(const iclforge::ac3::io::ScannedStream& stream, int passes, const iclforge::render::OutputLayout& layout,
                       Consume&& consume) {
    const iclforge::ac3::render::Serving serving = iclforge::ac3::render::serve(
        layout, iclforge::ac3::DownmixTarget::kLoRo, iclforge::ac3::render::ObjectsPolicy::kAuto);
    REQUIRE_FALSE(serving.fold.has_value());
    iclforge::ac3::DecoderConfig config;
    config.output.mode = iclforge::ac3::OperatingMode::kLine;
    iclforge::ac3::render::configure_decoder(serving, config);
    iclforge::ac3::Eac3Decoder decoder(config);
    iclforge::render::LayoutRenderer renderer(layout);
    const std::size_t slots = layout.slots();
    std::vector<std::array<float, iclforge::ac3::kSamplesPerBlock>> block(slots);
    std::vector<std::span<float>> spans;
    for (std::array<float, iclforge::ac3::kSamplesPerBlock>& slot : block) {
        spans.emplace_back(slot);
    }
    // Each unit's bed, taken by its first block whichever call delivers it.
    std::deque<iclforge::ac3::eac3::chanmap::Layout> beds;
    for (int pass = 0; pass < passes; ++pass) {
        for (const std::span<const std::byte> unit : stream.access_units) {
            const std::expected<iclforge::ac3::io::ScannedStream, iclforge::ac3::io::ScanError> scanned = iclforge::ac3::io::scan(unit);
            REQUIRE(scanned.has_value());
            beds.push_back(iclforge::ac3::eac3::chanmap::expand(scanned->channel_map));
            const auto decoded = decoder.decode_access_unit_by_block(unit, [&](const iclforge::ac3::PcmBlock& pcm) {
                if (pcm.index == 0) {
                    renderer.set_bed(beds.front());
                    beds.pop_front();
                    if (serving.reconstruct) {
                        renderer.set_objects(pcm.object_metadata, pcm.objects.size());
                    }
                }
                renderer.render(pcm, serving.reconstruct, 1.0F, spans);
                consume(std::span<const std::array<float, iclforge::ac3::kSamplesPerBlock>>(block),
                        pcm.channels.empty() ? std::size_t{0} : pcm.channels.front().size());
            });
            REQUIRE(decoded.has_value());
        }
    }
}

// Plays the Dolby Encoding Engine's E-AC-3 JOC fixture `passes` times over to two test sinks paired
// by their tokens, as one programme over _iclforge_player@v1 rendered to `layout_text`. Then each
// sink's WAV must be a local decode and render of the programme, sample for sample, and every
// burst's logged play time must put the first frame at the same local time on both, within 1 ms.
void play_joc_programme(const fs::path& scratch, const std::string& layout_text, int passes) {
    fs::remove_all(scratch);
    const std::optional<iclforge::render::OutputLayout> layout = iclforge::render::OutputLayout::parse(layout_text);
    REQUIRE(layout.has_value());
    const std::vector<std::byte> fixture = read_bytes(ICLFORGE_GOLDEN_OBJECT_DIR "/dee_joc_514.ec3");
    const std::expected<iclforge::ac3::io::ScannedStream, iclforge::ac3::io::ScanError> stream =
        iclforge::ac3::io::scan(fixture);
    REQUIRE(stream.has_value());
    const std::vector<PackedBurst> bursts = pack_bursts(*stream, passes);
    REQUIRE(bursts.size() == stream->access_units.size() * static_cast<std::size_t>(passes));

    QuietLog log;
    const auto make_sink = [&](const fs::path& directory, std::string name) {
        testsink::SinkOptions options;
        options.name = std::move(name);
        options.address = "127.0.0.1";
        options.port = 0;
        options.state_directory = directory / "state";
        options.output_directory = directory / "out";
        options.advertise = false;
        options.codecs = {m::Codec::kPcm};
        options.layout = layout_text;
        auto started = testsink::Sink::start(options, log);
        REQUIRE(started.has_value());
        return std::move(*started);
    };
    const std::unique_ptr<testsink::Sink> kitchen = make_sink(scratch / "kitchen", "Kitchen");
    const std::unique_ptr<testsink::Sink> lounge = make_sink(scratch / "lounge", "Lounge");

    std::optional<iclforge::sendspin::noise::KeyPair> identity = iclforge::sendspin::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    iclforge::sendspin::MemoryServerStore store;
    HostEvents events;
    auto host = iclforge::sendspin::ServerHost::start(
        {.identity = *identity, .name = "Test host", .languages = {"en"}, .address = "127.0.0.1", .port = std::nullopt,
         .advertise = false, .browse = false, .mdns_interfaces = {}},
        store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(kitchen->pairing_token()));
    REQUIRE((*host)->enter_pairing_token(lounge->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(kitchen->port()) + "/sendspin");
    (*host)->dial("ws://127.0.0.1:" + std::to_string(lounge->port()) + "/sendspin");

    // Paired, both play the extension role once their clocks converge.
    REQUIRE(events.wait(
        [](const auto& clients) {
            return clients.size() == 2 &&
                   std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       return entry.second.playing && entry.second.bursts &&
                              entry.second.available &&
                              entry.second.psk ==
                                  iclforge::sendspin::handshake::PskCategory::kLongTerm;
                   });
        },
        30s));

    std::shared_ptr<iclforge::sendspin::Group> group = (*host)->make_group("Downstairs");
    for (const iclforge::sendspin::ClientView& client : (*host)->clients()) {
        group->add(client.client_id);
    }
    REQUIRE(group->start({.pcm = std::nullopt,
                          .bursts = iclforge::sendspin::player::StreamStart{.data_type = iclforge::sendspin::player::DataType::kEac3,
                                                                         .sample_rate = 48000},
                          .buffered = true}));

    // As fast as the group takes them.
    std::size_t next = 0;
    const auto deadline = std::chrono::steady_clock::now() + 30s +
                          std::chrono::milliseconds(static_cast<std::int64_t>(bursts.size()) * 32 * 3 / 2);
    while (next < bursts.size() && std::chrono::steady_clock::now() < deadline) {
        const PackedBurst& burst = bursts[next];
        if (group->push_burst({.pc = burst.pc, .pd = burst.pd, .payload = burst.payload, .frame = burst.frame})) {
            ++next;
        } else {
            std::this_thread::sleep_for(5ms);
        }
    }
    REQUIRE(next == bursts.size());
    CHECK(group->members_playing() == 2);
    // What each sink's decoder found reaches the host in its state.
    const bool reported = events.wait(
        [](const auto& clients) {
            return clients.size() == 2 && std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       const std::optional<iclforge::sendspin::player::State>& state = entry.second.iclforge_state;
                       return state && state->decoder && state->decoder->objects > 0 && state->decoder->objects_placed;
                   });
        },
        10s);
    if (!reported) {
        for (const iclforge::sendspin::ClientView& client : (*host)->clients()) {
            const std::optional<iclforge::sendspin::player::State>& state = client.iclforge_state;
            UNSCOPED_INFO(client.name << ": decoder reported " << (state && state->decoder) << ", objects "
                                      << (state && state->decoder ? state->decoder->objects : -1));
        }
    }
    CHECK(reported);
    group->stop();

    // Both sinks have every burst.
    const auto received = [](const testsink::Sink& sink) { return sink.totals().bursts; };
    taken_by_sink([&] {
        return received(*kitchen) >= bursts.size() &&
               received(*lounge) >= bursts.size();
    }, {kitchen.get(), lounge.get()});
    REQUIRE(received(*kitchen) == bursts.size());
    REQUIRE(received(*lounge) == bursts.size());
    // A group must not outlive its host.
    group.reset();
    host->reset();

    // Each WAV is the local decode and render, sample for sample, both read a block at a time
    // against one decode.
    struct Played {
        iclforge::ac3::io::WavStreamReader wav;
        std::vector<std::vector<float>> samples;
        std::vector<std::span<float>> spans;
        std::uint64_t different = 0;
    };
    std::array<Played, 2> played;
    const std::array<fs::path, 2> directories{scratch / "kitchen", scratch / "lounge"};
    for (std::size_t i = 0; i < played.size(); ++i) {
        REQUIRE(played[i].wav.open(only_file(directories[i] / "out", "bursts-", ".wav").string()).has_value());
        REQUIRE(static_cast<std::size_t>(played[i].wav.channels()) == layout->slots());
        played[i].samples.assign(layout->slots(),
                                 std::vector<float>(iclforge::ac3::kSamplesPerBlock));
        played[i].spans.assign(played[i].samples.begin(), played[i].samples.end());
    }
    std::uint64_t frames = 0;
    decode_and_render(*stream, passes, *layout,
                      [&](std::span<const std::array<float, iclforge::ac3::kSamplesPerBlock>> block, std::size_t n) {
                          for (Played& sink_played : played) {
                              const std::expected<std::size_t, iclforge::ac3::io::WavError> got =
                                  sink_played.wav.read_planar(sink_played.spans, n);
                              REQUIRE(got.has_value());
                              REQUIRE(*got == n);
                              for (std::size_t slot = 0; slot < block.size(); ++slot) {
                                  for (std::size_t t = 0; t < n; ++t) {
                                      sink_played.different += block[slot][t] == sink_played.samples[slot][t] ? 0U : 1U;
                                  }
                              }
                          }
                          frames += n;
                      });
    CHECK(frames > 0);
    for (const Played& sink_played : played) {
        CHECK(sink_played.different == 0);
        CHECK(sink_played.wav.frame_count() == frames);
    }

    // Every burst on both sinks puts the first frame at the same local time, within 1 ms.
    std::vector<double> times = first_frame_times(only_file(scratch / "kitchen" / "out", "bursts-", ".times.csv"));
    const std::vector<double> lounge_times = first_frame_times(only_file(scratch / "lounge" / "out", "bursts-", ".times.csv"));
    CHECK(times.size() == bursts.size());
    CHECK(lounge_times.size() == bursts.size());
    times.insert(times.end(), lounge_times.begin(), lounge_times.end());
    const auto [earliest, latest] = std::minmax_element(times.begin(), times.end());
    CHECK(*latest - *earliest < 1000.0);
}

}  // namespace

TEST_CASE("group: two test sinks play one programme in step, in PCM and FLAC", "[hearth][group][websocket]") {
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    const std::unique_ptr<testsink::Sink> kitchen = start_sink(scratch / "kitchen", "Kitchen", m::Codec::kPcm, log);
    const std::unique_ptr<testsink::Sink> lounge = start_sink(scratch / "lounge", "Lounge", m::Codec::kFlac, log);

    std::optional<iclforge::sendspin::noise::KeyPair> identity = iclforge::sendspin::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    iclforge::sendspin::MemoryServerStore store;
    HostEvents events;
    auto host = iclforge::sendspin::ServerHost::start(
        {.identity = *identity, .name = "Test host", .languages = {"en"}, .address = "127.0.0.1", .port = std::nullopt,
         .advertise = false, .browse = false, .mdns_interfaces = {}},
        store, events);
    REQUIRE(host.has_value());
    (*host)->dial("ws://127.0.0.1:" + std::to_string(kitchen->port()) + "/sendspin");
    (*host)->dial("ws://127.0.0.1:" + std::to_string(lounge->port()) + "/sendspin");

    REQUIRE(events.wait([](const auto& clients) { return clients.size() == 2; }, 15s));
    for (const iclforge::sendspin::ClientView& client : (*host)->clients()) {
        CHECK_FALSE(client.playing);
        REQUIRE((*host)->approve(client.client_id, true));
    }
    // Approved, both play once their clocks converge.
    REQUIRE(events.wait(
        [](const auto& clients) {
            return clients.size() == 2 && std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       return entry.second.playing && entry.second.available;
                   });
        },
        20s));

    std::shared_ptr<iclforge::sendspin::Group> group = (*host)->make_group("Downstairs");
    for (const iclforge::sendspin::ClientView& client : (*host)->clients()) {
        group->add(client.client_id);
    }
    const m::AudioFormat source{.codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    REQUIRE(group->start({.pcm = source, .bursts = std::nullopt, .buffered = true}));

    // Two seconds of a tone, pushed in blocks as fast as the group takes them.
    std::vector<std::int32_t> programme;
    for (int frame = 0; frame < 96000; ++frame) {
        programme.push_back(static_cast<std::int32_t>(std::lround(9000.0 * std::sin(frame * 0.0575))));
        programme.push_back(static_cast<std::int32_t>(std::lround(9000.0 * std::sin(frame * 0.131))));
    }
    std::size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
        const std::size_t block = std::min<std::size_t>(4800 * 2, programme.size() - offset);
        const std::size_t taken = group->push(std::span<const std::int32_t>(programme).subspan(offset, block));
        if (taken == 0) {
            std::this_thread::sleep_for(10ms);
        }
        offset += taken * 2;
    }
    REQUIRE(offset == programme.size());
    CHECK(group->members_playing() == 2);
    group->stop();

    // Both sinks have played it all.
    const auto played = [](const testsink::Sink& sink) { return sink.totals().frames; };
    taken_by_sink([&] { return played(*kitchen) >= 96000 && played(*lounge) >= 96000; }, {kitchen.get(), lounge.get()});
    REQUIRE(played(*kitchen) == 96000);
    REQUIRE(played(*lounge) == 96000);
    // A group must not outlive its host.
    group.reset();
    host->reset();

    // Each WAV is the programme, sample for sample.
    REQUIRE(testsink::FileWriter::settle());
    for (const fs::path& directory : {scratch / "kitchen", scratch / "lounge"}) {
        const auto wav =
            iclforge::ac3::io::read_wav((directory / "out" / "stream-1-1.wav").string());
        REQUIRE(wav.has_value());
        REQUIRE(wav->frame_count() == 96000);
        std::size_t different = 0;
        for (std::size_t frame = 0; frame < 96000; ++frame) {
            for (std::size_t channel = 0; channel < 2; ++channel) {
                const float wanted = static_cast<float>(programme[(frame * 2) + channel]) / 32768.0F;
                different += wav->channels[channel][frame] == wanted ? 0U : 1U;
            }
        }
        CHECK(different == 0);
    }

    // Every chunk on both sinks puts the first frame at the same local time, within 1 ms.
    std::vector<double> times = first_frame_times(scratch / "kitchen" / "out" / "stream-1-1.times.csv");
    const std::vector<double> lounge_times = first_frame_times(scratch / "lounge" / "out" / "stream-1-1.times.csv");
    REQUIRE_FALSE(times.empty());
    REQUIRE_FALSE(lounge_times.empty());
    times.insert(times.end(), lounge_times.begin(), lounge_times.end());
    const auto [earliest, latest] = std::minmax_element(times.begin(), times.end());
    CHECK(*latest - *earliest < 1000.0);
}

TEST_CASE("group: a host pairs one test sink by its token and another by a dynamic code", "[hearth][group][websocket]") {
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_pairing_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog token_log;
    QuietLog code_log;
    const std::unique_ptr<testsink::Sink> by_token = start_sink(scratch / "token", "By token", m::Codec::kPcm, token_log, false);
    const std::unique_ptr<testsink::Sink> by_code = start_sink(scratch / "code", "By code", m::Codec::kPcm, code_log, false);

    std::optional<iclforge::sendspin::noise::KeyPair> identity = iclforge::sendspin::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    iclforge::sendspin::MemoryServerStore store;
    HostEvents events;
    auto host = iclforge::sendspin::ServerHost::start(
        {.identity = *identity, .name = "Test host", .languages = {"en"}, .address = "127.0.0.1", .port = std::nullopt,
         .advertise = false, .browse = false, .mdns_interfaces = {}},
        store, events);
    REQUIRE(host.has_value());

    // The operator enters the first sink's token before the host has even met it.
    REQUIRE((*host)->enter_pairing_token(by_token->pairing_token()));
    CHECK_FALSE((*host)->enter_pairing_token("SP:0NOTATOKEN"));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(by_token->port()) + "/sendspin");
    (*host)->dial("ws://127.0.0.1:" + std::to_string(by_code->port()) + "/sendspin");

    const auto playing = [](const std::string& id) {
        return [id](const auto& clients) {
            const auto found = clients.find(id);
            return found != clients.end() && found->second.playing &&
                   found->second.psk == iclforge::sendspin::handshake::PskCategory::kLongTerm;
        };
    };
    REQUIRE(events.wait(playing(by_token->client_id()), 20s));

    // The second waits unpaired until the operator pairs it by the code it shows.
    REQUIRE(events.wait([&](const auto& clients) { return clients.contains(by_code->client_id()); }, 15s));
    const std::optional<iclforge::sendspin::ClientView> waiting =
        (*host)->client(by_code->client_id());
    REQUIRE(waiting.has_value());
    CHECK_FALSE(waiting->playing);
    REQUIRE((*host)->pair(by_code->client_id(), m::PairMethod::kDynamicCode, m::CodeFormat::kDigits));
    // Which the sink holds back until a person there opens a pairing window, and the host says so.
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(by_code->client_id());
            return found != clients.end() && found->second.pairing_held_back;
        },
        15s));
    CHECK((*host)->client(by_code->client_id())->pairing_message == std::optional<std::string>("Press W."));
    by_code->open_window();
    const auto shown = std::chrono::steady_clock::now() + 15s;
    while (!code_log.code() && std::chrono::steady_clock::now() < shown) {
        std::this_thread::sleep_for(20ms);
    }
    REQUIRE(code_log.code().has_value());
    const auto wanted = std::chrono::steady_clock::now() + 10s;
    bool entered = false;
    while (!entered && std::chrono::steady_clock::now() < wanted) {
        entered = (*host)->enter_code(by_code->client_id(), *code_log.code());
        if (!entered) {
            std::this_thread::sleep_for(20ms);
        }
    }
    REQUIRE(entered);
    REQUIRE(events.wait(playing(by_code->client_id()), 20s));

    host->reset();
}

TEST_CASE("group: unpairing a sink delivers client/goodbye's own reason to the host",
          "[hearth][group][websocket]") {
    // server/unpair (ServerHost::unpair()) makes a paired test sink drop its record and answer
    // with client/goodbye kUnpaired (player_session.cpp's own "server/unpair" handler) - a real,
    // encrypted round trip that proves ServerListener::on_goodbye() now reaches
    // ServerHostEvents::on_client_goodbye() (HostConnection::on_goodbye(), server_host.cpp) rather
    // than being discarded, as issue #876 found it. The reasons NetworkSinks actually reads
    // meaning into (kAnotherServer, kConcurrentAttempt) are player_session.cpp's own admission
    // outcomes, covered end to end already by libs/sendspin/tests/test_sessions.cpp's "the owner
    // rejects an activation, or another server displaces the connection" - this test is only
    // for the plumbing between here and there, which kUnpaired reaches just as directly.
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_goodbye_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    const std::unique_ptr<testsink::Sink> sink = start_sink(scratch, "Study", m::Codec::kPcm, log, false);

    std::optional<iclforge::sendspin::noise::KeyPair> identity = iclforge::sendspin::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    iclforge::sendspin::MemoryServerStore store;
    HostEvents events;
    auto host = iclforge::sendspin::ServerHost::start(
        {.identity = *identity, .name = "Test host", .languages = {"en"}, .address = "127.0.0.1", .port = std::nullopt,
         .advertise = false, .browse = false, .mdns_interfaces = {}},
        store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(sink->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");

    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(sink->client_id());
            return found != clients.end() && found->second.playing &&
                   found->second.psk == iclforge::sendspin::handshake::PskCategory::kLongTerm;
        },
        20s));

    REQUIRE((*host)->unpair(sink->client_id()));
    REQUIRE(events.wait_for_goodbye(sink->client_id(), 15s));
    CHECK(events.goodbye(sink->client_id()) == m::GoodbyeReason::kUnpaired);

    host->reset();
}

TEST_CASE("group: test sinks' other roles get the group's metadata, colours, transport, artwork and visualizer",
          "[hearth][group][websocket][roles]") {
    namespace ss = iclforge::sendspin;
    namespace controller = iclforge::sendspin::controller;
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_roles_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    const auto make_sink = [&](const fs::path& directory, std::string sink_name, std::vector<std::string> listed) {
        testsink::SinkOptions options;
        options.name = std::move(sink_name);
        options.address = "127.0.0.1";
        options.port = 0;
        options.state_directory = directory / "state";
        options.advertise = false;
        options.unpaired_access = true;
        options.codecs = {m::Codec::kPcm};
        options.other_roles = std::move(listed);
        // What a sink with a vocals control may ask the server for (D8): the vocals, not the
        // reproduction.
        options.requests = {"karaoke_vocals"};
        options.artwork_channels.channels = {
            {.source = ss::artwork::Source::kAlbum, .format = ss::artwork::Format::kJpeg, .width = 300, .height = 300}};
        options.visualizer_request = {.types = {ss::visualizer::Type::kLoudness, ss::visualizer::Type::kBeat},
                                      .rate_max = 30,
                                      .spectrum = std::nullopt};
        auto started = testsink::Sink::start(options, log);
        REQUIRE(started.has_value());
        return std::move(*started);
    };
    // The kitchen pairs and plays the extension role with every other role but source; the lounge,
    // approved unpaired, plays player@v1 with a controller.
    const std::unique_ptr<testsink::Sink> kitchen =
        make_sink(scratch / "kitchen", "Kitchen", {"controller@v1", "metadata@v1", "color@v1", "artwork@v1", "visualizer@v1"});
    const std::unique_ptr<testsink::Sink> lounge = make_sink(scratch / "lounge", "Lounge", {"controller@v1"});
    const std::string kitchen_id = kitchen->client_id();
    const std::string lounge_id = lounge->client_id();

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start(
        {.identity = *identity, .name = "Test host", .languages = {"en"}, .address = "127.0.0.1", .port = std::nullopt,
         .advertise = false, .browse = false, .mdns_interfaces = {}},
        store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(kitchen->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(kitchen->port()) + "/sendspin");
    (*host)->dial("ws://127.0.0.1:" + std::to_string(lounge->port()) + "/sendspin");
    REQUIRE(events.wait([&](const auto& clients) { return clients.contains(lounge_id); }, 15s));
    REQUIRE((*host)->approve(lounge_id, true));

    const auto active = [](const ss::ClientView& client, std::string_view role) {
        return std::find(client.active_roles.begin(), client.active_roles.end(), role) != client.active_roles.end();
    };
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto k = clients.find(kitchen_id);
            const auto l = clients.find(lounge_id);
            return k != clients.end() && l != clients.end() && k->second.bursts && k->second.available &&
                   k->second.artwork_state && k->second.visualizer_state && active(k->second, controller::kRole) &&
                   active(k->second, ss::metadata::kRole) && active(k->second, ss::color::kRole) &&
                   active(k->second, ss::artwork::kRole) && active(k->second, ss::visualizer::kRole) &&
                   l->second.playing && !l->second.bursts && l->second.available && active(l->second, controller::kRole) &&
                   !active(l->second, ss::metadata::kRole);
        },
        30s));

    std::shared_ptr<ss::Group> group = (*host)->make_group("Downstairs");
    group->add(kitchen_id);
    group->add(lounge_id);

    // Metadata reaches the member with the role, and no other.
    ss::metadata::State metadata;
    metadata.title = "Spring";
    metadata.artist = "Hearth";
    metadata.album = "Seasons";
    metadata.year = 2026;
    metadata.track = 3;
    metadata.progress = ss::metadata::Progress{.track_progress_ms = 1000, .track_duration_ms = 180000, .playback_speed = 1000};
    group->set_metadata(metadata);
    REQUIRE(eventually([&] { return kitchen->roles().metadata == metadata; }, 10s));
    CHECK_FALSE(lounge->roles().metadata.has_value());

    // Colours go out at the contrast the role requires.
    const ss::color::State colours{.timestamp = 0,
                                   .background_dark = ss::color::Rgb{.r = 90, .g = 90, .b = 100},
                                   .background_light = std::nullopt,
                                   .primary = ss::color::Rgb{.r = 200, .g = 40, .b = 40},
                                   .accent = std::nullopt,
                                   .on_dark = ss::color::Rgb{.r = 120, .g = 120, .b = 120},
                                   .on_light = std::nullopt};
    REQUIRE_FALSE(ss::color::meets_contrast(colours));
    group->set_colors(colours);
    REQUIRE(eventually([&] { return kitchen->roles().colors == ss::color::with_contrast(colours); }, 10s));
    CHECK(ss::color::meets_contrast(*kitchen->roles().colors));

    // The transport, with the group's volume and mute from both players.
    group->set_transport(ss::Group::Transport{
        .commands = {controller::Command::kPlay, controller::Command::kPause, controller::Command::kNext,
                     controller::Command::kPrevious},
        .repeat = controller::Repeat::kOff,
        .shuffle = false,
        .seek_max_ms = std::nullopt});
    const auto shows = [](const testsink::Sink& sink, std::int32_t volume, bool muted) {
        const std::optional<controller::State> state = sink.roles().controller;
        const auto lists = [&](controller::Command command) {
            return std::find(state->supported_commands.begin(), state->supported_commands.end(), command) !=
                   state->supported_commands.end();
        };
        return state && state->volume == volume && state->muted == muted && lists(controller::Command::kVolume) &&
               lists(controller::Command::kMute) && lists(controller::Command::kNext) &&
               !lists(controller::Command::kShuffle);
    };
    REQUIRE(eventually([&] { return shows(*kitchen, 100, false) && shows(*lounge, 100, false); }, 10s));

    // A controller's volume and mute reach both players, over each one's playback role.
    lounge->send_controller_command(
        {.command = controller::Command::kVolume, .volume = 40, .mute = false, .position_ms = 0, .offset_ms = 0});
    REQUIRE(eventually([&] { return shows(*kitchen, 40, false) && shows(*lounge, 40, false); }, 10s));
    kitchen->send_controller_command(
        {.command = controller::Command::kMute, .volume = 0, .mute = true, .position_ms = 0, .offset_ms = 0});
    REQUIRE(eventually([&] { return shows(*kitchen, 40, true) && shows(*lounge, 40, true); }, 10s));
    const std::optional<ss::ClientView> kitchen_view = (*host)->client(kitchen_id);
    const std::optional<ss::ClientView> lounge_view = (*host)->client(lounge_id);
    REQUIRE(kitchen_view.has_value());
    REQUIRE(lounge_view.has_value());
    REQUIRE(kitchen_view->iclforge_state.has_value());
    REQUIRE(lounge_view->player_state.has_value());
    CHECK(kitchen_view->iclforge_state->volume == 40);
    CHECK(kitchen_view->iclforge_state->muted == true);
    CHECK(lounge_view->player_state->volume == 40);
    CHECK(lounge_view->player_state->muted == true);

    // The engine's commands go to the host's events; one the state does not list goes nowhere.
    lounge->send_controller_command(
        {.command = controller::Command::kShuffle, .volume = 0, .mute = false, .position_ms = 0, .offset_ms = 0});
    lounge->send_controller_command(
        {.command = controller::Command::kNext, .volume = 0, .mute = false, .position_ms = 0, .offset_ms = 0});
    REQUIRE(eventually([&] { return !events.commands().empty(); }, 10s));
    const std::vector<HostEvents::Command> commands = events.commands();
    REQUIRE(commands.size() == 1);
    CHECK(commands.front().group_id == group->id());
    CHECK(commands.front().client_id == lounge_id);
    CHECK(commands.front().command.command == controller::Command::kNext);

    // A request for the singer's karaoke choice reaches the host's events with the group the sink is
    // in, cut to the keys the sink listed; keys it did not list are not passed on (D8).
    iclforge::sendspin::player::Request ask;
    ask.decoder.karaoke_vocals = iclforge::sendspin::player::KaraokeVocals::kV1;
    ask.decoder.karaoke = iclforge::sendspin::player::Karaoke::kCapable;
    kitchen->send_request(ask);
    REQUIRE(eventually([&] { return !events.requests().empty(); }, 10s));
    const std::vector<HostEvents::Request> requests = events.requests();
    REQUIRE(requests.size() == 1);
    CHECK(requests.front().group_id == group->id());
    CHECK(requests.front().client_id == kitchen_id);
    CHECK(requests.front().request.decoder.karaoke_vocals == iclforge::sendspin::player::KaraokeVocals::kV1);
    CHECK_FALSE(requests.front().request.decoder.karaoke.has_value());

    // Artwork at the channel's source, format and size, in more than one part; then cleared.
    std::vector<std::uint8_t> image(100000);
    for (std::size_t i = 0; i < image.size(); ++i) {
        image[i] = static_cast<std::uint8_t>((i * 7U) & 0xFFU);
    }
    group->set_artwork(0, [image](ss::artwork::Source source, ss::artwork::Format format, std::int32_t width,
                                  std::int32_t height) -> std::optional<std::vector<std::uint8_t>> {
        if (source != ss::artwork::Source::kAlbum || format != ss::artwork::Format::kJpeg || width != 300 || height != 300) {
            return std::nullopt;
        }
        return image;
    });
    const auto image_on = [&](std::size_t bytes) {
        const testsink::Sink::Roles roles = kitchen->roles();
        const auto found = roles.images.find(0);
        return found != roles.images.end() && found->second.size() == bytes && (bytes == 0 || found->second == image);
    };
    REQUIRE(eventually([&] { return image_on(image.size()); }, 10s));
    group->set_artwork(0, {});
    REQUIRE(eventually([&] { return image_on(0); }, 10s));

    // The visualizer streams the types both the sink asked for and the engine analyses, at the lower
    // rate, and the frames of those types, once the group plays.
    REQUIRE(group->start({.pcm = m::AudioFormat{.codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16},
                          .bursts = std::nullopt,
                          .buffered = true}));
    group->set_visualizer({ss::visualizer::Type::kLoudness, ss::visualizer::Type::kSpectrum}, 20, false);
    REQUIRE(eventually([&] { return kitchen->roles().visualizer.has_value(); }, 10s));
    CHECK(kitchen->roles().visualizer->types == std::vector<ss::visualizer::Type>{ss::visualizer::Type::kLoudness});
    CHECK(kitchen->roles().visualizer->rate_max == 20);
    // Times still to come: a sink shows none whose time has passed.
    const std::int64_t shown_from = ss::SteadyClock{}.now_us() + 1'000'000;
    for (std::int64_t i = 0; i < 10; ++i) {
        group->push_visualizer({.type = ss::visualizer::Type::kLoudness,
                                .timestamp = shown_from + (i * 50'000),
                                .value = static_cast<std::uint16_t>(i * 1000),
                                .frequency = 0,
                                .downbeat = false,
                                .strength = 0,
                                .bins = {}});
    }
    REQUIRE(eventually([&] { return kitchen->roles().visualizer_frames == 10; }, 10s));

    // Leaving the group clears what it showed; so does the group going.
    const std::uint32_t states = kitchen->roles().states;
    group->remove(kitchen_id);
    REQUIRE(eventually(
        [&] {
            const testsink::Sink::Roles roles = kitchen->roles();
            return roles.states > states && !roles.metadata && !roles.colors && !roles.controller && !roles.visualizer;
        },
        10s));
    CHECK(lounge->roles().controller.has_value());
    group.reset();
    CHECK(eventually([&] { return !lounge->roles().controller.has_value(); }, 10s));
    host->reset();
}

TEST_CASE("group: the host sets a member's volume and mute directly, and the group's own, without a controller",
          "[hearth][group][websocket]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_host_volume_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    // The extension role (kitchen, paired) and player@v1 (lounge, approved
    // unpaired) - the same two shapes player_of() branches on, neither with
    // any other role that could complicate what "volume" reads.
    const std::unique_ptr<testsink::Sink> kitchen = start_sink(scratch / "kitchen", "Kitchen", m::Codec::kPcm, log, false);
    const std::unique_ptr<testsink::Sink> lounge = start_sink(scratch / "lounge", "Lounge", m::Codec::kFlac, log);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start(
        {.identity = *identity, .name = "Test host", .languages = {"en"}, .address = "127.0.0.1", .port = std::nullopt,
         .advertise = false, .browse = false, .mdns_interfaces = {}},
        store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(kitchen->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(kitchen->port()) + "/sendspin");
    (*host)->dial("ws://127.0.0.1:" + std::to_string(lounge->port()) + "/sendspin");
    REQUIRE(events.wait([&](const auto& clients) { return clients.contains(lounge->client_id()); }, 15s));
    REQUIRE((*host)->approve(lounge->client_id(), true));
    REQUIRE(events.wait(
        [](const auto& clients) {
            return clients.size() == 2 && std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       return entry.second.playing && entry.second.available;
                   });
        },
        30s));

    const std::string kitchen_id = kitchen->client_id();
    const std::string lounge_id = lounge->client_id();
    std::shared_ptr<ss::Group> group = (*host)->make_group("Downstairs");
    group->add(kitchen_id);
    group->add(lounge_id);

    // Nothing to read before a client is a member, or for one that never was.
    CHECK_FALSE(group->member_player("not-a-member").has_value());

    const auto member_shows = [&](const std::string& client_id, std::int32_t volume, bool muted) {
        const std::optional<ss::controller::Player> player = group->member_player(client_id);
        return player.has_value() && player->volume == volume && player->muted == muted;
    };
    REQUIRE(eventually([&] { return member_shows(kitchen_id, 100, false) && member_shows(lounge_id, 100, false); }, 10s));

    // The group's own volume redistributes across every member that
    // supports it - a DELTA applied to each player's own current volume
    // (100 -> 80 for both, since both started equal), not "set everyone to
    // exactly this value".
    group->set_group_volume(80);
    REQUIRE(eventually([&] { return member_shows(kitchen_id, 80, false) && member_shows(lounge_id, 80, false); }, 10s));

    // Setting one member's volume directly leaves the other alone - no
    // redistribution, unlike the group-wide command above.
    group->set_member_volume(kitchen_id, 30);
    REQUIRE(eventually([&] { return member_shows(kitchen_id, 30, false); }, 10s));
    CHECK(member_shows(lounge_id, 80, false));
    // Reaches the sink itself, not just this read-back.
    const std::optional<ss::ClientView> kitchen_after_member_set = (*host)->client(kitchen_id);
    REQUIRE(kitchen_after_member_set.has_value());
    REQUIRE(kitchen_after_member_set->iclforge_state.has_value());
    CHECK(kitchen_after_member_set->iclforge_state->volume == 30);

    // A member's mute is direct too.
    group->set_member_muted(lounge_id, true);
    REQUIRE(eventually([&] { return member_shows(lounge_id, 80, true); }, 10s));
    CHECK(member_shows(kitchen_id, 30, false));

    // The group's mute reaches every member unconditionally - unlike
    // volume, mute is not relative, so both are muted regardless of their
    // now-different volumes.
    group->set_group_muted(true);
    REQUIRE(eventually([&] { return member_shows(kitchen_id, 30, true) && member_shows(lounge_id, 80, true); }, 10s));

    group->remove(kitchen_id);
    CHECK_FALSE(group->member_player(kitchen_id).has_value());

    group.reset();
    host->reset();
}

TEST_CASE("group: a mixed group delivers PCM and bursts to their own members at once",
          "[hearth][group][websocket]") {
    // Every other group test in this file gives a group either all PCM/FLAC
    // members or all extension-role members, never both - this is the one
    // that proves server_host.hpp's own Programme comment for real ("a
    // member playing player@v1 gets the programme's PCM... and a member
    // playing _iclforge_player@v1 gets the coded stream's bursts, all on
    // one timeline"), ahead of Player growing a network-group output seam
    // that will need to feed both at once (issue #874's own follow-up).
    namespace ss = iclforge::sendspin;
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_mixed_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    const std::unique_ptr<testsink::Sink> kitchen = start_sink(scratch / "kitchen", "Kitchen", m::Codec::kPcm, log, false);
    const std::unique_ptr<testsink::Sink> lounge = start_sink(scratch / "lounge", "Lounge", m::Codec::kPcm, log);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start(
        {.identity = *identity, .name = "Test host", .languages = {"en"}, .address = "127.0.0.1", .port = std::nullopt,
         .advertise = false, .browse = false, .mdns_interfaces = {}},
        store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(kitchen->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(kitchen->port()) + "/sendspin");
    (*host)->dial("ws://127.0.0.1:" + std::to_string(lounge->port()) + "/sendspin");
    REQUIRE(events.wait([&](const auto& clients) { return clients.contains(lounge->client_id()); }, 15s));
    REQUIRE((*host)->approve(lounge->client_id(), true));
    REQUIRE(events.wait(
        [](const auto& clients) {
            return clients.size() == 2 && std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       return entry.second.playing && entry.second.available;
                   });
        },
        30s));

    // The burst feed: a real E-AC-3 stream, packed exactly as the JOC test's
    // own helper does.
    const std::vector<std::byte> fixture = read_bytes(ICLFORGE_GOLDEN_OBJECT_DIR "/dee_joc_514.ec3");
    const std::expected<iclforge::ac3::io::ScannedStream, iclforge::ac3::io::ScanError> stream =
        iclforge::ac3::io::scan(fixture);
    REQUIRE(stream.has_value());
    const std::vector<PackedBurst> bursts = pack_bursts(*stream, 1);
    REQUIRE_FALSE(bursts.empty());

    // The PCM feed: two seconds of a tone, exactly the shape the PCM/FLAC
    // test above uses - deliberately unrelated content to the bursts: this
    // test is about the plumbing carrying both at once, not about the two
    // members hearing "the same" programme (Player, once it has a
    // network-group seam, is what will make that true).
    std::vector<std::int32_t> programme;
    for (int frame = 0; frame < 96000; ++frame) {
        programme.push_back(static_cast<std::int32_t>(std::lround(9000.0 * std::sin(frame * 0.0575))));
        programme.push_back(static_cast<std::int32_t>(std::lround(9000.0 * std::sin(frame * 0.131))));
    }

    std::shared_ptr<ss::Group> group = (*host)->make_group("Mixed");
    group->add(kitchen->client_id());
    group->add(lounge->client_id());
    const m::AudioFormat pcm_format{.codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    REQUIRE(group->start({.pcm = pcm_format,
                          .bursts = ss::player::StreamStart{.data_type = ss::player::DataType::kEac3, .sample_rate = 48000},
                          .buffered = true}));

    std::size_t next_burst = 0;
    std::size_t pcm_offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while ((next_burst < bursts.size() || pcm_offset < programme.size()) && std::chrono::steady_clock::now() < deadline) {
        bool made_progress = false;
        if (next_burst < bursts.size()) {
            const PackedBurst& burst = bursts[next_burst];
            if (group->push_burst({.pc = burst.pc, .pd = burst.pd, .payload = burst.payload, .frame = burst.frame})) {
                ++next_burst;
                made_progress = true;
            }
        }
        if (pcm_offset < programme.size()) {
            const std::size_t block = std::min<std::size_t>(4800 * 2, programme.size() - pcm_offset);
            const std::size_t taken = group->push(std::span<const std::int32_t>(programme).subspan(pcm_offset, block));
            if (taken > 0) {
                pcm_offset += taken * 2;
                made_progress = true;
            }
        }
        if (!made_progress) {
            std::this_thread::sleep_for(5ms);
        }
    }
    REQUIRE(next_burst == bursts.size());
    REQUIRE(pcm_offset == programme.size());
    CHECK(group->members_playing() == 2);
    group->stop();

    // Both sinks have everything - kitchen its bursts, lounge its frames -
    // neither starved by the other sharing the same group.
    taken_by_sink([&] {
        return kitchen->totals().bursts >= bursts.size() &&
               lounge->totals().frames >= 96000;
    }, {kitchen.get(), lounge.get()});
    REQUIRE(kitchen->totals().bursts == bursts.size());
    REQUIRE(lounge->totals().frames == 96000);
    group.reset();
    host->reset();

    // Every chunk on both sinks puts its first frame at the same local
    // time, within 1 ms - the group's one shared timeline, proven across
    // both representations at once rather than only within one.
    std::vector<double> kitchen_times = first_frame_times(only_file(scratch / "kitchen" / "out", "bursts-", ".times.csv"));
    const std::vector<double> lounge_times = first_frame_times(scratch / "lounge" / "out" / "stream-1-1.times.csv");
    REQUIRE_FALSE(kitchen_times.empty());
    REQUIRE_FALSE(lounge_times.empty());
    kitchen_times.insert(kitchen_times.end(), lounge_times.begin(), lounge_times.end());
    const auto [earliest, latest] = std::minmax_element(kitchen_times.begin(), kitchen_times.end());
    CHECK(*latest - *earliest < 1000.0);
}

namespace {

// The frames in the biggest chunk a test sink's WAV log shows.
std::size_t largest_chunk_frames(const fs::path& times_csv) {
    std::ifstream in(times_csv);
    REQUIRE(in.good());
    std::string line;
    std::getline(in, line);  // the header
    std::size_t largest = 0;
    while (std::getline(in, line)) {
        if (line.starts_with("clear")) {
            continue;
        }
        const std::size_t last = line.rfind(',');
        REQUIRE(last != std::string::npos);
        largest = std::max(largest, static_cast<std::size_t>(std::stoul(line.substr(last + 1))));
    }
    return largest;
}

}  // namespace

// A paired Hearth sink is on _iclforge_player@v1, whose streams are bursts only, so a stream it
// does not list reaches it as nothing. ServerHost::use_pcm() moves it to player@v1 on the live
// connection and sizes its chunks to its limit.
TEST_CASE(
    "group: a paired sink that offers both roles plays PCM in small chunks when the host asks",
    "[hearth][group][websocket][iclforge]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_use_pcm_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    // The extension role is on by default, as a Hearth sink's is, and it is not given unpaired
    // access.
    const std::unique_ptr<testsink::Sink> board =
        start_sink(scratch / "board", "Board", m::Codec::kPcm, log, false);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(board->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(board->port()) + "/sendspin");

    const std::string id = board->client_id();
    const auto on_extension_role = [&](const auto& clients) {
        const auto found = clients.find(id);
        return found != clients.end() &&
               found->second.psk == ss::handshake::PskCategory::kLongTerm && found->second.bursts &&
               found->second.available && found->second.iclforge_state.has_value();
    };
    const auto on_pcm_role = [&](const auto& clients) {
        const auto found = clients.find(id);
        return found != clients.end() && found->second.playing && !found->second.bursts &&
               found->second.available && found->second.player_state.has_value();
    };
    REQUIRE(events.wait(on_extension_role, 30s));

    // 1000 bytes of audio a chunk is 250 frames of 16-bit stereo, where 20 ms would be 960.
    constexpr std::size_t kMaxChunkBytes = 1000;
    constexpr std::size_t kMaxChunkFrames = kMaxChunkBytes / 4;
    REQUIRE((*host)->use_pcm(id, true, kMaxChunkBytes));
    REQUIRE(events.wait(on_pcm_role, 30s));
    // Asked of a client that is not there, it says so.
    CHECK_FALSE((*host)->use_pcm("not-a-client", true));

    std::vector<std::int32_t> programme;
    for (int frame = 0; frame < 96000; ++frame) {
        programme.push_back(
            static_cast<std::int32_t>(std::lround(9000.0 * std::sin(frame * 0.0575))));
        programme.push_back(
            static_cast<std::int32_t>(std::lround(9000.0 * std::sin(frame * 0.131))));
    }
    std::shared_ptr<ss::Group> group = (*host)->make_group("Board only");
    group->add(id);
    const m::AudioFormat pcm_format{
        .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    REQUIRE(group->start({.pcm = pcm_format, .bursts = std::nullopt, .buffered = true}));
    std::size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
        const std::size_t block = std::min<std::size_t>(4800 * 2, programme.size() - offset);
        const std::size_t taken =
            group->push(std::span<const std::int32_t>(programme).subspan(offset, block));
        if (taken > 0) {
            offset += taken * 2;
        } else {
            std::this_thread::sleep_for(5ms);
        }
    }
    REQUIRE(offset == programme.size());
    CHECK(group->members_playing() == 1);
    group->stop();

    taken_by_sink([&] { return board->totals().frames >= 96000; }, {board.get()});
    CHECK(board->totals().frames == 96000);
    CHECK(board->totals().bursts == 0);
    // Whole chunks of at most the limit, so at least 384 of them for two seconds.
    CHECK(board->totals().chunks >= 96000 / kMaxChunkFrames);
    CHECK(largest_chunk_frames(only_file(scratch / "board" / "out", "stream-", ".times.csv")) <=
          kMaxChunkFrames);

    // And back: the host withdraws the request, and the sink is on the extension role again.
    REQUIRE((*host)->use_pcm(id, false));
    CHECK(events.wait(on_extension_role, 30s));
    group.reset();
    host->reset();
}

// A sink that says how large a chunk it takes (support.max_chunk_bytes, header included) is played
// PCM inside that, with no limit given by the caller, and says what layout it renders to
// (state.layout), which the host reads where it would otherwise keep what it last sent.
TEST_CASE("group: a sink that states its chunk limit and layout is played PCM inside the limit",
          "[hearth][group][websocket][iclforge]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_stated_limit_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    testsink::SinkOptions options;
    options.name = "Limit";
    options.address = "127.0.0.1";
    options.port = 0;
    options.state_directory = scratch / "state";
    options.output_directory = scratch / "out";
    options.advertise = false;
    options.unpaired_access = false;
    options.codecs = {m::Codec::kPcm};
    options.layout = "5.1";
    // 1,013 bytes with a 13-byte header is 1,000 bytes of audio: 250 frames of 16-bit stereo.
    options.max_chunk_bytes = 1013;
    auto started = testsink::Sink::start(options, log);
    REQUIRE(started.has_value());
    const std::unique_ptr<testsink::Sink> board = std::move(*started);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(board->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(board->port()) + "/sendspin");

    const std::string id = board->client_id();
    std::optional<std::uint32_t> stated_limit;
    std::optional<std::string> stated_layout;
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(id);
            if (found == clients.end() || !found->second.bursts || !found->second.available ||
                !found->second.iclforge_state || !found->second.iclforge_support) {
                return false;
            }
            stated_limit = found->second.iclforge_support->max_chunk_bytes;
            stated_layout = found->second.iclforge_state->layout;
            return true;
        },
        30s));
    CHECK(stated_limit == 1013);
    CHECK(stated_layout == "5.1");

    // No limit given: the group takes the sink's own.
    REQUIRE((*host)->use_pcm(id, true));
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(id);
            return found != clients.end() && found->second.playing && !found->second.bursts &&
                   found->second.available && found->second.player_state.has_value();
        },
        30s));

    std::vector<std::int32_t> programme;
    for (int frame = 0; frame < 48000; ++frame) {
        programme.push_back(
            static_cast<std::int32_t>(std::lround(9000.0 * std::sin(frame * 0.0575))));
        programme.push_back(
            static_cast<std::int32_t>(std::lround(9000.0 * std::sin(frame * 0.131))));
    }
    std::shared_ptr<ss::Group> group = (*host)->make_group("Stated limit");
    group->add(id);
    const m::AudioFormat pcm_format{
        .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    REQUIRE(group->start({.pcm = pcm_format, .bursts = std::nullopt, .buffered = true}));
    std::size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
        const std::size_t block = std::min<std::size_t>(4800 * 2, programme.size() - offset);
        const std::size_t taken =
            group->push(std::span<const std::int32_t>(programme).subspan(offset, block));
        if (taken > 0) {
            offset += taken * 2;
        } else {
            std::this_thread::sleep_for(5ms);
        }
    }
    REQUIRE(offset == programme.size());
    group->stop();

    taken_by_sink([&] { return board->totals().frames >= 48000; }, {board.get()});
    CHECK(board->totals().frames == 48000);
    // 250 frames at most a chunk, so 192 of them or more for one second.
    CHECK(board->totals().chunks >= 48000 / 250);
    CHECK(largest_chunk_frames(only_file(scratch / "out", "stream-", ".times.csv")) <= 250);
    group.reset();
    host->reset();
}

// A sink with a small buffer, as a board has: an ESP32-C6's ring is 48 KB, which is 167 ms of
// 24-bit stereo. The group counts each unit it has sent as held until it has played; counting
// every unit as lasting 150 ms, whatever it lasts, filled that model with units that had already
// played. The group then sent at real time's rate but each chunk after its play time, by the
// difference between that 150 ms and what the sink's buffer holds, and a board skips every chunk
// that arrives late.
//
// The same play is made to a sink whose buffer is deep (1 MiB, 5.5 s of 16-bit stereo), which is
// sent the default 20 ms units where the small one is sent 10 ms: a long unit stalls a shallow
// buffer more often than a short one.
TEST_CASE("group: a PCM sink with a small buffer is fed before play and not after",
          "[hearth][group][websocket]") {
    namespace ss = iclforge::sendspin;
    const std::size_t buffer_bytes = GENERATE(std::size_t{24} * 1024, std::size_t{1024} * 1024);
    CAPTURE(buffer_bytes);
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_small_buffer_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    testsink::SinkOptions options;
    options.name = "Small buffer";
    options.address = "127.0.0.1";
    options.port = 0;
    options.state_directory = scratch / "state";
    options.output_directory = scratch / "out";
    options.advertise = false;
    options.unpaired_access = true;
    options.codecs = {m::Codec::kPcm};
    options.extension_role = false;
    // 24 KB: three quarters of it, which the group fills to, is 96 ms of 16-bit stereo.
    options.buffer_capacity = buffer_bytes;
    auto started = testsink::Sink::start(options, log);
    REQUIRE(started.has_value());
    const std::unique_ptr<testsink::Sink> sink = std::move(*started);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");
    REQUIRE(
        events.wait([&](const auto& clients) { return clients.contains(sink->client_id()); }, 15s));
    REQUIRE((*host)->approve(sink->client_id(), true));
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(sink->client_id());
            return found != clients.end() && found->second.playing && found->second.available;
        },
        30s));

    constexpr std::size_t kFrames = 4 * 48000;
    std::vector<std::int32_t> programme;
    for (std::size_t frame = 0; frame < kFrames; ++frame) {
        const auto t = static_cast<double>(frame);
        programme.push_back(static_cast<std::int32_t>(std::lround(9000.0 * std::sin(t * 0.0575))));
        programme.push_back(static_cast<std::int32_t>(std::lround(9000.0 * std::sin(t * 0.131))));
    }
    std::shared_ptr<ss::Group> group = (*host)->make_group("Small buffer");
    group->add(sink->client_id());
    const m::AudioFormat pcm_format{
        .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    REQUIRE(group->start({.pcm = pcm_format, .bursts = std::nullopt, .buffered = true}));

    // One unit (20 ms) a push, so that what a push finds is the lead of one chunk: how long before
    // its play time it is handed to the sink. The group's clock is the steady clock.
    constexpr std::size_t kUnitFrames = 960;
    const ss::SteadyClock clock;
    std::vector<std::int64_t> leads_us;
    const auto begun = std::chrono::steady_clock::now();
    std::size_t offset = 0;
    const auto deadline = begun + 30s;
    while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
        const std::size_t block = std::min<std::size_t>(kUnitFrames * 2, programme.size() - offset);
        const std::int64_t first_frame = static_cast<std::int64_t>(offset / 2);
        const std::size_t taken =
            group->push(std::span<const std::int32_t>(programme).subspan(offset, block));
        if (taken > 0) {
            // From the second second of audio on, once the first units' lead has gone.
            if (const std::optional<std::int64_t> start = group->start_time();
                start && first_frame >= 48000) {
                const std::int64_t plays_us = *start + (first_frame * 1'000'000 / 48000);
                leads_us.push_back(plays_us - clock.now_us());
            }
            offset += taken * 2;
        } else {
            std::this_thread::sleep_for(1ms);
        }
    }
    REQUIRE(offset == programme.size());
    // The sink holds 96 ms, so a unit goes out about that long before it plays. Counted as lasting
    // 150 ms past its start, each went out about 50 ms after it should already have played.
    // The lead is what this thread found when it pushed, so a push this thread was descheduled
    // for (80 ms on a busy machine) is late by that much whatever the group did: the unit at the
    // tenth percentile is the one held to it, and the least is kept in the message.
    REQUIRE_FALSE(leads_us.empty());
    std::ranges::sort(leads_us);
    INFO("least lead " << leads_us.front() << " us, tenth percentile " << leads_us[leads_us.size() / 10]
                       << " us, median " << leads_us[leads_us.size() / 2] << " us, of "
                       << leads_us.size() << " units");
    CHECK(leads_us[leads_us.size() / 10] > 20'000);
    group->stop();

    taken_by_sink([&] { return sink->totals().frames >= kFrames; }, {sink.get()});
    CHECK(sink->totals().frames == kFrames);
    // A buffer under a second is sent units of at most 10 ms (480 frames), one over it 20 ms.
    const std::size_t largest =
        largest_chunk_frames(only_file(scratch / "out", "stream-", ".times.csv"));
    if (buffer_bytes < 256 * 1024) {
        CHECK(largest <= 480);
    } else {
        CHECK(largest > 480);
        CHECK(largest <= 960);
    }
    group.reset();
    host->reset();
}

// A sink that lists PCM and Opus is played what it lists first, and Opus when the host is asked
// for it (use_pcm's codec): the stream it starts says which, and every frame of it is decoded.
TEST_CASE("group: a sink that lists PCM and Opus is played Opus when asked for it",
          "[hearth][group][websocket]") {
    namespace ss = iclforge::sendspin;
    const bool ask_opus = GENERATE(false, true);
    CAPTURE(ask_opus);
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_opus_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    testsink::SinkOptions options;
    options.name = "Opus";
    options.address = "127.0.0.1";
    options.port = 0;
    options.state_directory = scratch / "state";
    options.output_directory = scratch / "out";
    options.advertise = false;
    options.unpaired_access = true;
    options.codecs = {m::Codec::kPcm, m::Codec::kOpus};
    options.extension_role = false;
    auto started = testsink::Sink::start(options, log);
    REQUIRE(started.has_value());
    const std::unique_ptr<testsink::Sink> sink = std::move(*started);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");
    REQUIRE(
        events.wait([&](const auto& clients) { return clients.contains(sink->client_id()); }, 15s));
    REQUIRE((*host)->approve(sink->client_id(), true));
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(sink->client_id());
            return found != clients.end() && found->second.playing && found->second.available;
        },
        30s));
    if (ask_opus) {
        REQUIRE((*host)->use_pcm(sink->client_id(), true, 0, 0, m::Codec::kOpus));
    }

    constexpr std::size_t kFrames = 2 * 48000;
    std::vector<std::int32_t> programme;
    for (std::size_t frame = 0; frame < kFrames; ++frame) {
        const auto t = static_cast<double>(frame);
        programme.push_back(static_cast<std::int32_t>(std::lround(9000.0 * std::sin(t * 0.0575))));
        programme.push_back(static_cast<std::int32_t>(std::lround(9000.0 * std::sin(t * 0.131))));
    }
    std::shared_ptr<ss::Group> group = (*host)->make_group("Opus");
    group->add(sink->client_id());
    const m::AudioFormat pcm_format{
        .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    REQUIRE(group->start({.pcm = pcm_format, .bursts = std::nullopt, .buffered = true}));
    std::size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
        const std::size_t block = std::min<std::size_t>(4800 * 2, programme.size() - offset);
        const std::size_t taken =
            group->push(std::span<const std::int32_t>(programme).subspan(offset, block));
        if (taken > 0) {
            offset += taken * 2;
        } else {
            std::this_thread::sleep_for(5ms);
        }
    }
    REQUIRE(offset == programme.size());
    group->stop();

    taken_by_sink([&] { return sink->totals().frames >= kFrames - 4800; }, {sink.get()});
    CHECK(log.saw(ask_opus ? "stream Opus 48000 Hz" : "stream PCM 48000 Hz"));
    CHECK_FALSE(log.saw(ask_opus ? "stream PCM" : "stream Opus"));
    // Every packet decoded: all of it but the last 100 ms, which a stop may cut.
    CHECK(sink->totals().frames >= kFrames - 4800);
    group.reset();
    host->reset();
}

// A group of sinks that render to different layouts is one programme at several widths. Each sink
// is played the width the host asked for (ServerHost::use_pcm's channels), where it lists more than
// one, and a sink whose player lists none of the widths is not started at all.
TEST_CASE("group: one programme at two widths goes to each sink at the width asked for",
          "[hearth][group][websocket][iclforge]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_widths_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    const auto make_sink = [&](const std::string& name, std::vector<std::int32_t> widths) {
        testsink::SinkOptions options;
        options.name = name;
        options.address = "127.0.0.1";
        options.port = 0;
        options.state_directory = scratch / name / "state";
        options.output_directory = scratch / name / "out";
        options.advertise = false;
        options.unpaired_access = false;
        options.codecs = {m::Codec::kPcm};
        options.pcm_channels = std::move(widths);
        auto started = testsink::Sink::start(options, log);
        REQUIRE(started.has_value());
        return std::move(*started);
    };
    // Lists stereo only; lists 5.1 first and stereo after it, asked once for each; lists 7.1 only.
    const std::unique_ptr<testsink::Sink> stereo = make_sink("stereo", {2});
    const std::unique_ptr<testsink::Sink> wide = make_sink("wide", {6, 2});
    const std::unique_ptr<testsink::Sink> narrowed = make_sink("narrowed", {6, 2});
    const std::unique_ptr<testsink::Sink> unfit = make_sink("unfit", {8});
    const std::array<const testsink::Sink*, 4> sinks{stereo.get(), wide.get(), narrowed.get(),
                                                     unfit.get()};

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    for (const testsink::Sink* sink : sinks) {
        REQUIRE((*host)->enter_pairing_token(sink->pairing_token()));
        (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");
    }
    REQUIRE(events.wait(
        [&](const auto& clients) {
            return std::all_of(sinks.begin(), sinks.end(), [&](const testsink::Sink* sink) {
                const auto found = clients.find(sink->client_id());
                return found != clients.end() && found->second.bursts && found->second.available &&
                       found->second.iclforge_state.has_value();
            });
        },
        30s));

    REQUIRE((*host)->use_pcm(stereo->client_id(), true));
    REQUIRE((*host)->use_pcm(wide->client_id(), true, 0, 6));
    REQUIRE((*host)->use_pcm(narrowed->client_id(), true, 0, 2));
    REQUIRE((*host)->use_pcm(unfit->client_id(), true));
    REQUIRE(events.wait(
        [&](const auto& clients) {
            return std::all_of(sinks.begin(), sinks.end(), [&](const testsink::Sink* sink) {
                const auto found = clients.find(sink->client_id());
                return found != clients.end() && found->second.playing && !found->second.bursts &&
                       found->second.available && found->second.player_state.has_value();
            });
        },
        30s));

    // The 5.1 render and the stereo render of one programme: every channel and frame of each has
    // its own value, and the two renders do not share one.
    constexpr std::size_t kFrames = 48000;
    std::vector<std::int32_t> surround;
    std::vector<std::int32_t> fold;
    for (std::size_t frame = 0; frame < kFrames; ++frame) {
        for (std::int32_t channel = 0; channel < 6; ++channel) {
            surround.push_back(((channel + 1) * 1000) + static_cast<std::int32_t>(frame % 100));
        }
        for (std::int32_t channel = 0; channel < 2; ++channel) {
            fold.push_back(-((channel + 1) * 3000) - static_cast<std::int32_t>(frame % 100));
        }
    }
    std::shared_ptr<ss::Group> group = (*host)->make_group("Two widths");
    for (const testsink::Sink* sink : sinks) {
        group->add(sink->client_id());
    }
    const m::AudioFormat wide_format{
        .codec = m::Codec::kPcm, .channels = 6, .sample_rate = 48000, .bit_depth = 16};
    m::AudioFormat narrow_format = wide_format;
    narrow_format.channels = 2;
    // Two variants of one width, another rate, and variants with no primary are all refused.
    CHECK_FALSE(
        group->start({.pcm = wide_format, .more_pcm = {wide_format}, .bursts = std::nullopt}));
    m::AudioFormat other_rate = narrow_format;
    other_rate.sample_rate = 44100;
    CHECK_FALSE(
        group->start({.pcm = wide_format, .more_pcm = {other_rate}, .bursts = std::nullopt}));
    CHECK_FALSE(
        group->start({.pcm = std::nullopt, .more_pcm = {narrow_format}, .bursts = std::nullopt}));
    REQUIRE(group->start({.pcm = wide_format,
                          .more_pcm = {narrow_format},
                          .bursts = std::nullopt,
                          .buffered = true}));

    // A call that does not give every width takes nothing, and neither does push() on this
    // programme.
    const std::span<const std::int32_t> surround_all(surround);
    const std::span<const std::int32_t> fold_all(fold);
    CHECK(group->push(surround_all.first(960 * 6)) == 0);
    const std::array<std::span<const std::int32_t>, 1> only_wide{surround_all.first(960 * 6)};
    CHECK(group->push_variants(only_wide) == 0);

    std::size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (offset < kFrames && std::chrono::steady_clock::now() < deadline) {
        const std::size_t block = std::min<std::size_t>(4800, kFrames - offset);
        const std::array<std::span<const std::int32_t>, 2> both{
            surround_all.subspan(offset * 6, block * 6), fold_all.subspan(offset * 2, block * 2)};
        const std::size_t taken = group->push_variants(both);
        if (taken > 0) {
            offset += taken;
        } else {
            std::this_thread::sleep_for(5ms);
        }
    }
    REQUIRE(offset == kFrames);
    CHECK(group->members_playing() == 3);
    group->stop();

    const auto all_played = [&] {
        return stereo->totals().frames >= kFrames && wide->totals().frames >= kFrames &&
               narrowed->totals().frames >= kFrames;
    };
    taken_by_sink(all_played, {stereo.get(), wide.get(), narrowed.get()});
    CHECK(stereo->totals().frames == kFrames);
    CHECK(wide->totals().frames == kFrames);
    CHECK(narrowed->totals().frames == kFrames);
    // The sink that lists no width the programme has is sent nothing.
    CHECK(unfit->totals().frames == 0);
    CHECK(unfit->totals().chunks == 0);
    group.reset();
    host->reset();

    // What each sink wrote is the width it was given, and that width's own samples.
    const auto matches = [&](const char* name, std::size_t channels,
                             const std::vector<std::int32_t>& source) {
        const auto wav = iclforge::ac3::io::read_wav(
            only_file(scratch / name / "out", "stream-", ".wav").string());
        REQUIRE(wav.has_value());
        CHECK(wav->channels.size() == channels);
        REQUIRE(wav->frame_count() == kFrames);
        std::size_t different = 0;
        for (std::size_t frame = 0; frame < kFrames; ++frame) {
            for (std::size_t channel = 0; channel < channels; ++channel) {
                const float wanted =
                    static_cast<float>(source[(frame * channels) + channel]) / 32768.0F;
                different += wav->channels[channel][frame] == wanted ? 0U : 1U;
            }
        }
        CHECK(different == 0);
    };
    matches("stereo", 2, fold);
    matches("wide", 6, surround);
    // It lists 5.1 first and was asked for stereo: the first it lists would have been 5.1.
    matches("narrowed", 2, fold);
}

// A player without the extension role says nothing of its speakers: it is sent the channels in the
// order the programme gives for such players, and none of a variant that has no order for them.
TEST_CASE("group: a player without the extension role takes channels in the order given for it",
          "[hearth][group][websocket]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_order_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    const auto make_sink = [&](const std::string& name, std::vector<std::int32_t> widths,
                               bool extension) {
        testsink::SinkOptions options;
        options.name = name;
        options.address = "127.0.0.1";
        options.port = 0;
        options.state_directory = scratch / name / "state";
        options.output_directory = scratch / name / "out";
        options.advertise = false;
        options.unpaired_access = false;
        options.extension_role = extension;
        options.codecs = {m::Codec::kPcm};
        options.pcm_channels = std::move(widths);
        auto started = testsink::Sink::start(options, log);
        REQUIRE(started.has_value());
        return std::move(*started);
    };
    const std::unique_ptr<testsink::Sink> hearth = make_sink("hearth", {6}, true);
    const std::unique_ptr<testsink::Sink> standard = make_sink("standard", {6}, false);
    // Lists the eight channels first, which are not for it, and stereo after them.
    const std::unique_ptr<testsink::Sink> wide = make_sink("wide", {8, 2}, false);
    const std::array<const testsink::Sink*, 3> sinks{hearth.get(), standard.get(), wide.get()};

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    for (const testsink::Sink* sink : sinks) {
        REQUIRE((*host)->enter_pairing_token(sink->pairing_token()));
        (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");
    }
    const auto all = [&](const auto& ready) {
        return events.wait(
            [&](const auto& clients) {
                return std::ranges::all_of(sinks, [&](const testsink::Sink* sink) {
                    const auto found = clients.find(sink->client_id());
                    return found != clients.end() && found->second.available &&
                           ready(found->second);
                });
            },
            30s);
    };
    REQUIRE(all([](const ss::ClientView&) { return true; }));
    REQUIRE((*host)->use_pcm(hearth->client_id(), true));
    REQUIRE(all([](const ss::ClientView& client) {
        return client.playing && !client.bursts && client.player_state.has_value();
    }));

    constexpr std::size_t kFrames = 4800;
    const std::array<std::int32_t, 3> widths{6, 8, 2};
    std::array<std::vector<std::int32_t>, 3> blocks;
    for (std::size_t variant = 0; variant < widths.size(); ++variant) {
        for (std::size_t sample = 0; sample < kFrames * static_cast<std::size_t>(widths[variant]);
             ++sample) {
            blocks[variant].push_back(static_cast<std::int32_t>(
                (variant * 10000) + ((sample % static_cast<std::size_t>(widths[variant])) * 1000) +
                1));
        }
    }
    const m::AudioFormat six{
        .codec = m::Codec::kPcm, .channels = 6, .sample_rate = 48000, .bit_depth = 16};
    m::AudioFormat eight = six;
    eight.channels = 8;
    m::AudioFormat two = six;
    two.channels = 2;
    const std::vector<std::uint8_t> order{0, 2, 1, 5, 3, 4};

    std::shared_ptr<ss::Group> group = (*host)->make_group("Orders");
    for (const testsink::Sink* sink : sinks) {
        group->add(sink->client_id());
    }
    // An order that does not fit its variant is refused.
    CHECK_FALSE(group->start({.pcm = six, .player_orders = {{{0, 1}}}, .bursts = std::nullopt}));
    CHECK_FALSE(group->start(
        {.pcm = six, .player_orders = {{{0, 1, 2, 3, 4, 6}}}, .bursts = std::nullopt}));
    REQUIRE(group->start({.pcm = six,
                          .more_pcm = {eight, two},
                          .player_orders = {order, std::nullopt},
                          .bursts = std::nullopt,
                          .buffered = true}));
    const std::array<std::span<const std::int32_t>, 3> variants{blocks[0], blocks[1], blocks[2]};
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    std::size_t taken = 0;
    while (taken == 0 && std::chrono::steady_clock::now() < deadline) {
        taken = group->push_variants(variants);
        std::this_thread::sleep_for(5ms);
    }
    REQUIRE(taken == kFrames);
    group->stop();
    taken_by_sink(
        [&] {
            return std::ranges::all_of(
                sinks, [](const testsink::Sink* sink) { return sink->totals().frames >= kFrames; });
        },
        {hearth.get(), standard.get(), wide.get()});
    group.reset();
    host->reset();

    // The first frame that each sink wrote.
    const auto first_frame = [&](const char* name) {
        const auto wav = iclforge::ac3::io::read_wav(
            only_file(scratch / name / "out", "stream-", ".wav").string());
        REQUIRE(wav.has_value());
        REQUIRE(wav->frame_count() > 0);
        std::vector<int> values;
        for (const auto& channel : wav->channels) {
            values.push_back(static_cast<int>(std::lround(channel[0] * 32768.0F)));
        }
        return values;
    };
    CHECK(first_frame("hearth") == std::vector{1, 1001, 2001, 3001, 4001, 5001});
    CHECK(first_frame("standard") == std::vector{1, 2001, 1001, 5001, 3001, 4001});
    CHECK(first_frame("wide") == std::vector{20001, 21001});
}

// A sink the host has asked to play PCM is on the extension role until the role moves, which takes
// a moment on the live connection. A programme that has bursts as well as PCM, as one for a mixed
// group does, must not start that sink's burst stream in the meantime.
TEST_CASE("group: a sink held for PCM is not started on bursts while its role moves",
          "[hearth][group][websocket][iclforge]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_held_for_pcm_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    const std::unique_ptr<testsink::Sink> board =
        start_sink(scratch / "board", "Board", m::Codec::kPcm, log, false);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(board->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(board->port()) + "/sendspin");
    const std::string id = board->client_id();
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(id);
            return found != clients.end() && found->second.bursts && found->second.available &&
                   found->second.iclforge_state.has_value();
        },
        30s));

    std::shared_ptr<ss::Group> group = (*host)->make_group("Held");
    group->add(id);
    const m::AudioFormat pcm_format{
        .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    const ss::Group::Programme programme_form{
        .pcm = pcm_format,
        .bursts =
            ss::player::StreamStart{.data_type = ss::player::DataType::kEac3, .sample_rate = 48000},
        .buffered = true};
    const auto on_extension_role = [&](const auto& clients) {
        const auto found = clients.find(id);
        return found != clients.end() && found->second.bursts && found->second.available &&
               found->second.iclforge_state.has_value();
    };
    const auto on_pcm_role = [&](const auto& clients) {
        const auto found = clients.find(id);
        return found != clients.end() && found->second.playing && !found->second.bursts &&
               found->second.available && found->second.player_state.has_value();
    };
    const std::vector<std::uint8_t> payload(64, 0);
    const std::vector<std::int32_t> block(960 * 2, 4000);

    // The window is the time between use_pcm() returning and the host's own thread moving the role,
    // so it is tried again and again: asked, the programme started and one burst and one block of
    // PCM offered at once, then the sink put back on the extension role for the next time.
    for (int attempt = 0; attempt < 40; ++attempt) {
        REQUIRE((*host)->use_pcm(id, true));
        REQUIRE(group->start(programme_form));
        (void)group->push_burst({.pc = 21, .pd = 512, .payload = payload, .frame = 0});
        (void)group->push(block);
        group->stop();
        REQUIRE(events.wait(on_pcm_role, 30s));
        REQUIRE((*host)->use_pcm(id, false));
        REQUIRE(events.wait(on_extension_role, 30s));
    }
    // It was never sent a burst stream while it was held for PCM.
    CHECK(board->totals().burst_streams == 0);

    // And a whole programme goes to it as PCM.
    REQUIRE((*host)->use_pcm(id, true));
    REQUIRE(group->start(programme_form));
    constexpr std::size_t kFrames = 24000;
    std::vector<std::int32_t> programme(kFrames * 2, 4000);
    std::size_t offset = 0;
    std::int64_t burst_frame = 0;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
        (void)group->push_burst({.pc = 21, .pd = 512, .payload = payload, .frame = burst_frame});
        burst_frame += 1536;
        const std::size_t amount = std::min<std::size_t>(4800 * 2, programme.size() - offset);
        const std::size_t taken =
            group->push(std::span<const std::int32_t>(programme).subspan(offset, amount));
        if (taken > 0) {
            offset += taken * 2;
        } else {
            std::this_thread::sleep_for(2ms);
        }
    }
    REQUIRE(offset == programme.size());
    CHECK(group->members_playing() == 1);
    group->stop();

    taken_by_sink([&] { return board->totals().frames >= kFrames; }, {board.get()});
    // It played the PCM, as asked, and was never sent a burst stream.
    CHECK(board->totals().frames > 0);
    CHECK(board->totals().burst_streams == 0);
    CHECK(board->totals().bursts == 0);
    group.reset();
    host->reset();
}

// A member the host has found takes the programme in neither form is held back: sent nothing, on
// whichever role it is on, while the rest of the group plays.
TEST_CASE("group: a held member is sent nothing and plays once it is let go",
          "[hearth][group][websocket][iclforge]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_hold_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    // One on the extension role (paired) and one a plain player: a hold stops both.
    const std::unique_ptr<testsink::Sink> paired =
        start_sink(scratch / "paired", "Paired", m::Codec::kPcm, log, false);
    const std::unique_ptr<testsink::Sink> plain =
        start_sink(scratch / "plain", "Plain", m::Codec::kPcm, log, true);
    const std::unique_ptr<testsink::Sink> other =
        start_sink(scratch / "other", "Other", m::Codec::kPcm, log, true);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(paired->pairing_token()));
    for (const testsink::Sink* sink : {paired.get(), plain.get(), other.get()}) {
        (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");
    }
    REQUIRE(events.wait([](const auto& clients) { return clients.size() == 3; }, 15s));
    REQUIRE((*host)->approve(plain->client_id(), true));
    REQUIRE((*host)->approve(other->client_id(), true));
    REQUIRE(events.wait(
        [](const auto& clients) {
            return clients.size() == 3 &&
                   std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       return entry.second.playing && entry.second.available;
                   });
        },
        30s));
    // The paired sink offers both roles and is on the extension role; the programme is PCM, so it
    // is asked for PCM: held, it is sent that nowhere.
    REQUIRE((*host)->use_pcm(paired->client_id(), true));

    std::shared_ptr<ss::Group> group = (*host)->make_group("Held");
    for (const testsink::Sink* sink : {paired.get(), plain.get(), other.get()}) {
        group->add(sink->client_id());
    }
    group->hold(paired->client_id(), true);
    group->hold(plain->client_id(), true);

    constexpr std::size_t kFrames = 24000;
    const std::vector<std::int32_t> programme(kFrames * 2, 3000);
    const m::AudioFormat format{
        .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    const auto play = [&] {
        REQUIRE(group->start({.pcm = format, .bursts = std::nullopt, .buffered = true}));
        std::size_t offset = 0;
        const auto deadline = std::chrono::steady_clock::now() + 30s;
        while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
            const std::size_t taken = group->push(std::span<const std::int32_t>(programme).subspan(
                offset, std::min<std::size_t>(4800 * 2, programme.size() - offset)));
            if (taken > 0) {
                offset += taken * 2;
            } else {
                std::this_thread::sleep_for(5ms);
            }
        }
        REQUIRE(offset == programme.size());
    };
    play();
    CHECK(group->members_playing() == 1);
    group->stop();
    taken_by_sink([&] { return other->totals().frames >= kFrames; }, {other.get()});
    CHECK(other->totals().frames == kFrames);
    CHECK(paired->totals().frames == 0);
    CHECK(paired->totals().bursts == 0);
    CHECK(plain->totals().frames == 0);

    // Let go, the next programme goes to everyone.
    group->hold(paired->client_id(), false);
    group->hold(plain->client_id(), false);
    // Pace off the sink's own role move: the paired sink is on player@v1 once use_pcm took.
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(paired->client_id());
            return found != clients.end() && found->second.playing && !found->second.bursts &&
                   found->second.available;
        },
        30s));
    play();
    CHECK(group->members_playing() == 3);
    group->stop();
    taken_by_sink([&] {
        return paired->totals().frames >= kFrames &&
               plain->totals().frames >= kFrames;
    }, {paired.get(), plain.get()});
    CHECK(paired->totals().frames == kFrames);
    CHECK(plain->totals().frames == kFrames);
    group.reset();
    host->reset();
}

// A sink the host has just asked for PCM (use_pcm) is still moving from the extension role to
// player@v1 when the programme starts, while another is ready at once. The group does not begin its
// timeline without the one that is moving: a member that joined after it had begun was sent only
// what came later, so the sink would play the programme from somewhere in its middle. Asked again
// and again, since the window is the time the role takes to move.
TEST_CASE("group: a programme waits for a sink the host has just moved to PCM",
          "[hearth][group][websocket][iclforge]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_moving_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    QuietLog log;
    // One on the extension role (paired), which the host moves, and one a plain player that is
    // ready at once.
    const std::unique_ptr<testsink::Sink> moved =
        start_sink(scratch / "moved", "Moved", m::Codec::kPcm, log, false);
    const std::unique_ptr<testsink::Sink> ready =
        start_sink(scratch / "ready", "Ready", m::Codec::kPcm, log, true);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(moved->pairing_token()));
    for (const testsink::Sink* sink : {moved.get(), ready.get()}) {
        (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");
    }
    REQUIRE(events.wait([](const auto& clients) { return clients.size() == 2; }, 15s));
    REQUIRE((*host)->approve(ready->client_id(), true));

    const std::string id = moved->client_id();
    const auto on_extension_role = [&](const auto& clients) {
        const auto found = clients.find(id);
        return found != clients.end() && found->second.bursts && found->second.available &&
               found->second.iclforge_state.has_value();
    };
    REQUIRE(events.wait(
        [&](const auto& clients) {
            return clients.size() == 2 && on_extension_role(clients) &&
                   std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       return entry.second.playing && entry.second.available;
                   });
        },
        30s));

    std::shared_ptr<ss::Group> group = (*host)->make_group("Moving");
    for (const testsink::Sink* sink : {moved.get(), ready.get()}) {
        group->add(sink->client_id());
    }
    const m::AudioFormat format{
        .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    constexpr std::size_t kFrames = 14400;
    const std::vector<std::int32_t> programme(kFrames * 2, 3000);
    // The frames a sink holds, once it has them all or nothing more comes.
    const auto frames_of = [](const testsink::Sink& sink, std::uint64_t wanted) {
        taken_by_sink([&] { return sink.totals().frames >= wanted; }, {&sink});
        return sink.totals().frames;
    };

    for (std::uint64_t attempt = 1; attempt <= 3; ++attempt) {
        // Asked, and the programme started and all of it offered at once: the role has not moved.
        REQUIRE((*host)->use_pcm(id, true));
        REQUIRE(group->start({.pcm = format, .bursts = std::nullopt, .buffered = true}));
        std::size_t offset = 0;
        const auto deadline = std::chrono::steady_clock::now() + 30s;
        while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
            const std::size_t taken = group->push(std::span<const std::int32_t>(programme).subspan(
                offset, std::min<std::size_t>(4800 * 2, programme.size() - offset)));
            if (taken > 0) {
                offset += taken * 2;
            } else {
                std::this_thread::sleep_for(1ms);
            }
        }
        REQUIRE(offset == programme.size());
        CHECK(group->members_playing() == 2);
        group->stop();

        // Both play the programme from its first frame, which is what the group keeps on its
        // timeline for every member.
        // The same bound for both: the moved sink is sent the same units at the same time, and a
        // slower leg (ASan, a runner with the whole suite going) gives it no less than the other.
        CHECK(frames_of(*ready, attempt * kFrames) == attempt * kFrames);
        CHECK(frames_of(*moved, attempt * kFrames) == attempt * kFrames);
        CHECK(moved->totals().bursts == 0);

        // And back to the extension role, for the next time.
        REQUIRE((*host)->use_pcm(id, false));
        REQUIRE(events.wait(on_extension_role, 30s));
    }
    group.reset();
    host->reset();
}

// The moment the case above reaches only by chance, reached on purpose. The moved sink is held
// inside its session with the activation for player@v1 taken and its client/state not yet sent.
// The group passes it over and starts the sink that is ready, and only then is the moved sink let
// go and its state waited for: so the state arrives after the group has looked at the moved sink
// to start it and before it decides whether to begin its timeline. A group that looked at the
// sink again to decide found it on player@v1 with its state, took a member it had not started for
// one that was not moving, and began without it: the sink was started at the next block and never
// sent the first.
TEST_CASE("group: a moved sink whose state arrives as the timeline would begin is waited for",
          "[hearth][group][websocket][iclforge]") {
    namespace ss = iclforge::sendspin;
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_arriving_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    HeldLog moved_log;
    QuietLog log;
    const std::unique_ptr<testsink::Sink> moved =
        start_sink(scratch / "moved", "Moved", m::Codec::kPcm, moved_log, false);
    const std::unique_ptr<testsink::Sink> ready =
        start_sink(scratch / "ready", "Ready", m::Codec::kPcm, log, true);

    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    HostEvents events;
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = "Test host",
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(moved->pairing_token()));
    for (const testsink::Sink* sink : {moved.get(), ready.get()}) {
        (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");
    }
    REQUIRE(events.wait([](const auto& clients) { return clients.size() == 2; }, 15s));
    REQUIRE((*host)->approve(ready->client_id(), true));

    const std::string id = moved->client_id();
    REQUIRE(events.wait(
        [&](const auto& clients) {
            const auto found = clients.find(id);
            return clients.size() == 2 && found != clients.end() && found->second.bursts &&
                   found->second.iclforge_state.has_value() &&
                   std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       return entry.second.playing && entry.second.available;
                   });
        },
        30s));

    // The moved sink first: the group looks at it before it starts the other.
    std::shared_ptr<ss::Group> group = (*host)->make_group("Arriving");
    for (const testsink::Sink* sink : {moved.get(), ready.get()}) {
        group->add(sink->client_id());
    }

    // The sink takes the activation for player@v1 and is held before it answers.
    moved_log.hold_next();
    REQUIRE((*host)->use_pcm(id, true));
    REQUIRE(moved_log.wait_until_held(30s));

    // The host logs that the ready sink joined from inside the group's pass over its members,
    // after it has passed the moved sink over: there the moved sink answers, and the host has its
    // state before the group goes on.
    bool arrived = false;
    events.hear([&](std::string_view line) {
        if (line.find("Ready joined group") == std::string_view::npos) {
            return;
        }
        moved_log.let_go();
        arrived = eventually(
            [&] {
                const std::optional<ss::ClientView> client = (*host)->client(id);
                return client && !client->bursts && client->player_state.has_value();
            },
            30s);
    });

    const m::AudioFormat format{
        .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
    constexpr std::size_t kFrames = 14400;
    const std::vector<std::int32_t> programme(kFrames * 2, 3000);
    REQUIRE(group->start({.pcm = format, .bursts = std::nullopt, .buffered = true}));
    std::size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + 60s;
    while (offset < programme.size() && std::chrono::steady_clock::now() < deadline) {
        const std::size_t taken = group->push(std::span<const std::int32_t>(programme).subspan(
            offset, std::min<std::size_t>(4800 * 2, programme.size() - offset)));
        if (taken > 0) {
            offset += taken * 2;
        } else {
            std::this_thread::sleep_for(1ms);
        }
    }
    events.hear({});
    REQUIRE(offset == programme.size());
    // The state did arrive where the case means it to.
    REQUIRE(arrived);
    CHECK(group->members_playing() == 2);
    group->stop();

    // Both play the programme from its first frame.
    const auto frames_of = [](const testsink::Sink& sink, std::uint64_t wanted) {
        taken_by_sink([&] { return sink.totals().frames >= wanted; }, {&sink});
        return sink.totals().frames;
    };
    CHECK(frames_of(*ready, kFrames) == kFrames);
    CHECK(frames_of(*moved, kFrames) == kFrames);
    CHECK(moved->totals().bursts == 0);
    group.reset();
    host->reset();
}

TEST_CASE("group: two paired test sinks play E-AC-3 JOC in step over the extension role",
          "[hearth][group][websocket][iclforge]") {
    play_joc_programme(fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_joc_" + scratch_pid_suffix()), "7.1.4", 2);
}

// A4's exit at its full length: ten minutes of the programme, rendered to four speakers to keep the
// WAV files near half a gigabyte each. Run by name.
TEST_CASE("group: ten minutes of E-AC-3 JOC in step on two test sinks", "[.][hearth-soak]") {
    play_joc_programme(fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_soak_" + scratch_pid_suffix()), "2.0.2", 298);
}

// D11: the Dolby Encoding Engine's 2.0 AC-4 stream at 48 kHz and frame_rate_index
// 13, the rate the decoder on main decodes, sent to a paired test sink over _iclforge_player@v1:
// each frame in its own AC-4 data-burst, with the Pc and Pd
// iclforge::containers::iec61937::Ac4BurstPacker writes and the frame's 2 048 samples on the
// group's timeline. The sink's WAV must be the local decode of the same frames rendered to its
// layout as its BurstOutput renders them, sample for sample; what its decoder found must reach the
// host; and every burst's logged play time must put the first frame at the same local time, within
// 1 ms.
TEST_CASE("group: a paired test sink decodes AC-4 sent over the extension role",
          "[hearth][group][websocket][iclforge][ac4]") {
    const fs::path scratch =
        fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("hearth_group_ac4_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    const std::string layout_text = "5.1";
    const std::optional<iclforge::render::OutputLayout> layout =
        iclforge::render::OutputLayout::parse(layout_text);
    REQUIRE(layout.has_value());

    const std::vector<std::byte> file =
        read_bytes(ICLFORGE_GOLDEN_EXTERNAL_BASELINE_DIR "/ac4-stereo-64/dee.ac4");
    const iclforge::ac4::ScanResult scanned = iclforge::ac4::scan(file);
    REQUIRE_FALSE(scanned.frames.empty());
    REQUIRE_FALSE(scanned.stopped_at.has_value());
    constexpr std::int64_t kFrameSamples = 2048;
    std::vector<PackedBurst> bursts;
    iclforge::containers::iec61937::Ac4BurstPacker packer;
    for (std::size_t i = 0; i < scanned.frames.size(); ++i) {
        const std::size_t begin = scanned.frames[i].offset;
        const std::size_t end =
            i + 1 < scanned.frames.size() ? scanned.frames[i + 1].offset : file.size();
        const std::span<const std::byte> sync_frame =
            std::span<const std::byte>(file).subspan(begin, end - begin);
        REQUIRE(packer.push(sync_frame).has_value());
        const iclforge::containers::iec61937::Ac4BurstPacker::Packed& packed = *packer.last();
        // IEC 61937-14 Tables 5 and 7: 2 048 IEC 60958 frames, code 13, at 48 kHz.
        REQUIRE(packed.period == 2048);
        REQUIRE(((packed.pc >> 8U) & 0x0FU) == 13U);
        PackedBurst burst{.pc = packed.pc,
                          .pd = packed.pd,
                          .payload = {},
                          .frame = static_cast<std::int64_t>(i) * kFrameSamples};
        std::transform(sync_frame.begin(), sync_frame.end(), std::back_inserter(burst.payload),
                       [](std::byte b) { return std::to_integer<std::uint8_t>(b); });
        REQUIRE(burst.payload.size() == packed.payload_bytes);
        bursts.push_back(std::move(burst));
    }

    QuietLog log;
    testsink::SinkOptions options;
    options.name = "Study";
    options.address = "127.0.0.1";
    options.port = 0;
    options.state_directory = scratch / "state";
    options.output_directory = scratch / "out";
    options.advertise = false;
    options.codecs = {m::Codec::kPcm};
    options.layout = layout_text;
    auto started = testsink::Sink::start(options, log);
    REQUIRE(started.has_value());
    const std::unique_ptr<testsink::Sink> sink = std::move(*started);

    std::optional<iclforge::sendspin::noise::KeyPair> identity =
        iclforge::sendspin::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    iclforge::sendspin::MemoryServerStore store;
    HostEvents events;
    auto host = iclforge::sendspin::ServerHost::start({.identity = *identity,
                                                  .name = "Test host",
                                                  .languages = {"en"},
                                                  .address = "127.0.0.1",
                                                  .port = std::nullopt,
                                                  .advertise = false,
                                                  .browse = false,
                                                  .mdns_interfaces = {}},
                                                 store, events);
    REQUIRE(host.has_value());
    REQUIRE((*host)->enter_pairing_token(sink->pairing_token()));
    (*host)->dial("ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin");
    REQUIRE(events.wait(
        [](const auto& clients) {
            return clients.size() == 1 &&
                   std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       return entry.second.playing && entry.second.bursts &&
                              entry.second.available &&
                              entry.second.psk ==
                                  iclforge::sendspin::handshake::PskCategory::kLongTerm;
                   });
        },
        30s));

    std::shared_ptr<iclforge::sendspin::Group> group = (*host)->make_group("Study");
    group->add(sink->client_id());
    REQUIRE(group->start(
        {.pcm = std::nullopt,
         .bursts =
             iclforge::sendspin::player::StreamStart{
                 .data_type = iclforge::sendspin::player::DataType::kAc4, .sample_rate = 48000},
         .buffered = true}));
    std::size_t next = 0;
    const auto deadline =
        std::chrono::steady_clock::now() + 30s +
        std::chrono::milliseconds(static_cast<std::int64_t>(bursts.size()) * 43 * 3 / 2);
    while (next < bursts.size() && std::chrono::steady_clock::now() < deadline) {
        const PackedBurst& burst = bursts[next];
        if (group->push_burst({.pc = burst.pc,
                               .pd = burst.pd,
                               .payload = burst.payload,
                               .frame = burst.frame,
                               .frames = kFrameSamples})) {
            ++next;
        } else {
            std::this_thread::sleep_for(5ms);
        }
    }
    REQUIRE(next == bursts.size());
    // What the sink's decoder found reaches the host in its state.
    const bool reported = events.wait(
        [](const auto& clients) {
            return clients.size() == 1 &&
                   std::all_of(clients.begin(), clients.end(), [](const auto& entry) {
                       const std::optional<iclforge::sendspin::player::State>& state =
                           entry.second.iclforge_state;
                       return state && state->decoder &&
                              state->decoder->data_type ==
                                  iclforge::sendspin::player::DataType::kAc4 &&
                              state->decoder->acmod == 2 && !state->decoder->lfe;
                   });
        },
        10s);
    CHECK(reported);
    group->stop();
    taken_by_sink([&] { return sink->totals().bursts >= bursts.size(); }, {sink.get()});
    REQUIRE(sink->totals().bursts == bursts.size());
    // A group must not outlive its host.
    group.reset();
    host->reset();

    // The WAV is the local decode, rendered as BurstOutput renders AC-4, sample for sample.
    iclforge::ac3::io::WavStreamReader wav;
    REQUIRE(wav.open(only_file(scratch / "out", "bursts-", ".wav").string()).has_value());
    REQUIRE(static_cast<std::size_t>(wav.channels()) == layout->slots());
    std::vector<std::vector<float>> played(layout->slots(),
                                           std::vector<float>(iclforge::ac3::kSamplesPerBlock));
    std::vector<std::span<float>> played_spans(played.begin(), played.end());
    std::vector<std::array<float, iclforge::ac3::kSamplesPerBlock>> rendered(layout->slots());
    std::vector<std::span<float>> rendered_spans;
    for (std::array<float, iclforge::ac3::kSamplesPerBlock>& slot : rendered) {
        rendered_spans.emplace_back(slot);
    }
    iclforge::ac4::Decoder decoder;
    iclforge::render::LayoutRenderer renderer(*layout);
    std::optional<iclforge::ac3::eac3::chanmap::Layout> bed_set;
    std::uint64_t frames = 0;
    std::uint64_t different = 0;
    for (const iclforge::ac4::SyncFrame& frame : scanned.frames) {
        const auto decoded = decoder.decode(frame.raw_ac4_frame);
        REQUIRE(decoded.has_value());
        if (!*decoded) {
            continue;
        }
        const iclforge::ac4::DecodedFrame& pcm = **decoded;
        const iclforge::ac3::eac3::chanmap::Layout bed = testsink::ac4_bed(pcm.speakers);
        if (!bed_set || bed_set->count != bed.count ||
            !std::equal(bed.begin(), bed.end(), bed_set->begin())) {
            renderer.set_bed(bed);
            bed_set = bed;
        }
        const std::size_t n = pcm.channels.front().size();
        std::vector<std::span<const float>> block_channels(pcm.channels.size());
        for (std::size_t at = 0; at < n; at += iclforge::ac3::kSamplesPerBlock) {
            const std::size_t m = std::min<std::size_t>(iclforge::ac3::kSamplesPerBlock, n - at);
            for (std::size_t c = 0; c < pcm.channels.size(); ++c) {
                block_channels[c] = std::span<const float>(pcm.channels[c]).subspan(at, m);
            }
            const iclforge::ac3::PcmBlock block{
                .index = static_cast<int>(at / iclforge::ac3::kSamplesPerBlock),
                .blocks = static_cast<int>((n + iclforge::ac3::kSamplesPerBlock - 1) /
                                           iclforge::ac3::kSamplesPerBlock),
                .channels = block_channels,
                .objects = {},
                .object_indices = {},
                .object_metadata = nullptr};
            renderer.render(block, false, 1.0F, rendered_spans);
            const std::expected<std::size_t, iclforge::ac3::io::WavError> got =
                wav.read_planar(played_spans, m);
            REQUIRE(got.has_value());
            REQUIRE(*got == m);
            for (std::size_t slot = 0; slot < layout->slots(); ++slot) {
                for (std::size_t t = 0; t < m; ++t) {
                    different += rendered[slot][t] == played[slot][t] ? 0U : 1U;
                }
            }
            frames += m;
        }
    }
    CHECK(frames == scanned.frames.size() * static_cast<std::uint64_t>(kFrameSamples));
    CHECK(different == 0);
    CHECK(wav.frame_count() == frames);

    // Every burst puts the first frame at the same local time, within 1 ms.
    const std::vector<double> times =
        first_frame_times(only_file(scratch / "out", "bursts-", ".times.csv"));
    CHECK(times.size() == bursts.size());
    REQUIRE_FALSE(times.empty());
    const auto [earliest, latest] = std::minmax_element(times.begin(), times.end());
    CHECK(*latest - *earliest < 1000.0);
}