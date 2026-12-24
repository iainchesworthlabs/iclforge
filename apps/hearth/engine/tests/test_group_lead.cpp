#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "iclforge/sendspin/crypto.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/noise.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"
#include "iclforge/sendspin/player_session.hpp"
#include "iclforge/sendspin/server_host.hpp"
#include "iclforge/sendspin/server_store.hpp"
#include "iclforge/sendspin/session_driver.hpp"
#include "iclforge/sendspin/websocket.hpp"

// A group's lead follows what its members need while a programme plays (roles/player/v1.md, Server
// audio send constraints): a member that joins, or reports new timing, and needs more than the
// group has gets it. The members are bare player sessions over loopback WebSockets, which say what
// timing the case wants and note how long before its play time each chunk came. They share the
// host's clock, so that figure needs no allowance but the time filter's error.

namespace {

namespace ss = iclforge::sendspin;
namespace m = ss::messages;
namespace flow = ss::pairing_flow;
using namespace std::chrono_literals;

const m::AudioFormat kPcm{
    .codec = m::Codec::kPcm, .channels = 2, .sample_rate = 48000, .bit_depth = 16};
constexpr std::size_t kUnitFrames = 960;  // 20 ms, a PCM chunk

class NoKeys final : public ss::handshake::ClientKeyring {
   public:
    [[nodiscard]] std::optional<ss::handshake::PskCandidate> find(
        const ss::crypto::Digest32& /*id*/, ss::handshake::PskCategory /*category*/) const override {
        return std::nullopt;
    }
    [[nodiscard]] bool holds_record() const override { return false; }
};

class Player final : public ss::PlayerListener {
   public:
    struct Chunk {
        std::int64_t arrived = 0;
        std::int64_t plays = 0;
        std::size_t frames = 0;
    };

    Player(std::string name, std::int32_t required_lead_ms, std::int32_t min_buffer_ms) {
        std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
        REQUIRE(identity.has_value());
        ss::PlayerConfig& config = config_;
        config.identity = *identity;
        config.name = std::move(name);
        config.player_support = {.supported_formats = {kPcm}, .buffer_capacity = 4U << 20U};
        config.pair_methods = {{.method = m::PairMethod::kPairingPsk,
                                .locations = {},
                                .out_channels = {},
                                .formats = {}}};
        config.unpaired_access = true;
        state_ = {.volume = 50,
                  .muted = false,
                  .output_delay_ms = 0,
                  .required_lead_time_ms = required_lead_ms,
                  .min_buffer_ms = min_buffer_ms,
                  .supported_commands = std::vector<m::PlayerCommand>{},
                  .format = std::nullopt};
        config.player_state = state_;
        ss::transport::websocket::ListenerOptions options;
        options.address = "127.0.0.1";
        listener_ = ss::transport::websocket::Listener::start(
            options, [this](std::unique_ptr<ss::transport::Connection> connection) {
                // A connection after a lost one is a new session.
                drop();
                session_ = std::make_unique<ss::PlayerSession>(config_, keys_, pairing_, *this, clock_);
                auto driver = std::make_unique<ss::SessionDriver>(
                    std::move(connection),
                    ss::DrivenSession{
                        .receive = [this](const ss::transport::Frame& frame) { return session_->receive(frame); },
                        .tick = [this] { return session_->tick(); },
                        .next_tick_us = [this] { return session_->next_tick_us(); },
                        .ended = {}});
                driver->start(session_->open());
                const std::lock_guard lock(mutex_);
                driver_ = std::move(driver);
            });
        REQUIRE(listener_ != nullptr);
    }

    ~Player() override {
        listener_.reset();
        drop();
    }
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    Player(Player&&) = delete;
    Player& operator=(Player&&) = delete;

    [[nodiscard]] std::string url() const {
        return "ws://127.0.0.1:" + std::to_string(listener_->port()) + "/sendspin";
    }

    // Loses the connection, with no goodbye.
    void drop() {
        std::unique_ptr<ss::SessionDriver> driver;
        {
            const std::lock_guard lock(mutex_);
            driver = std::move(driver_);
        }
        if (driver) {
            driver->close();
            driver->join();
        }
    }

    // Reports a new minimum buffer, as a player does that has measured its network.
    void need_buffer(std::int32_t min_buffer_ms) {
        state_.min_buffer_ms = min_buffer_ms;
        (void)driver_->call([&] { return session_->set_state(state_); });
    }

    [[nodiscard]] std::vector<Chunk> chunks() const {
        const std::lock_guard lock(mutex_);
        return chunks_;
    }

    [[nodiscard]] bool on_activation(const ss::crypto::Key32& /*server_key*/,
                                     const m::Activate& /*activate*/, bool /*first*/) override {
        return true;
    }
    void on_pairing_attempt(bool /*in_progress*/) override {}
    void on_stream_start(const m::PlayerStream& /*stream*/) override {}
    void on_stream_clear() override {}
    void on_stream_clear_from(std::int64_t /*local_time*/) override {}
    void on_stream_end() override {}
    void on_audio(std::span<const std::uint8_t> frame, std::int64_t local_time) override {
        const std::int64_t now = clock_.now_us();
        const std::lock_guard lock(mutex_);
        const auto frame_bytes = static_cast<std::size_t>(kPcm.channels * (kPcm.bit_depth / 8));
        chunks_.push_back({.arrived = now, .plays = local_time, .frames = frame.size() / frame_bytes});
    }
    void on_command(const m::PlayerCommandMessage& /*command*/) override {}
    void on_group(const m::GroupUpdate& /*update*/) override {}
    void on_unpaired(const ss::crypto::Key32& /*server_key*/) override {}
    void on_pairing_code(const flow::Code& /*code*/) override {}
    void on_pairing_held_back() override {}
    void on_paired(const ss::crypto::Key32& /*server_key*/,
                   const ss::crypto::Key32& /*long_term_psk*/) override {}
    void on_pairing_ended(
        std::optional<ss::pairing_messages::AbortReason> /*reason*/) override {}

   private:
    ss::SteadyClock clock_;
    NoKeys keys_;
    flow::ClientPairingState pairing_;
    m::PlayerState state_;
    ss::PlayerConfig config_;
    mutable std::mutex mutex_;
    std::vector<Chunk> chunks_;
    std::unique_ptr<ss::PlayerSession> session_;
    std::unique_ptr<ss::SessionDriver> driver_;
    std::unique_ptr<ss::transport::websocket::Listener> listener_;
};

class Events final : public ss::ServerHostEvents {
   public:
    void on_client(const ss::ClientView& client) override {
        {
            const std::lock_guard lock(mutex_);
            clients_[client.client_id] = client;
        }
        changed_.notify_all();
    }
    void on_client_gone(const std::string& client_id) override {
        {
            const std::lock_guard lock(mutex_);
            clients_.erase(client_id);
        }
        changed_.notify_all();
    }
    void on_pairing_code_wanted(const std::string& /*client_id*/) override {}
    void on_paired(const std::string& /*client_id*/) override {}
    void on_pairing_ended(
        const std::string& /*client_id*/,
        std::optional<ss::pairing_messages::AbortReason> /*reason*/) override {}
    void on_log(std::string_view /*line*/) override {}

    // The client of that name once it can play, waited for.
    std::string ready(const std::string& name) {
        std::unique_lock lock(mutex_);
        std::string id;
        const bool found = changed_.wait_for(lock, 20s, [&] {
            return std::ranges::any_of(clients_, [&](const auto& entry) {
                const ss::ClientView& client = entry.second;
                if (client.name != name || !client.playing || !client.available ||
                    !client.player_state) {
                    return false;
                }
                id = client.client_id;
                return true;
            });
        });
        REQUIRE(found);
        return id;
    }

    // Waits until the client of that name has gone.
    void gone(const std::string& name) {
        std::unique_lock lock(mutex_);
        REQUIRE(changed_.wait_for(lock, 20s, [&] {
            return std::ranges::none_of(clients_, [&](const auto& entry) { return entry.second.name == name; });
        }));
    }

    // The client of that name once it has said hello, waited for.
    std::string greeted(const std::string& name) {
        std::unique_lock lock(mutex_);
        std::string id;
        const bool found = changed_.wait_for(lock, 20s, [&] {
            return std::ranges::any_of(clients_, [&](const auto& entry) {
                id = entry.second.client_id;
                return entry.second.name == name;
            });
        });
        REQUIRE(found);
        return id;
    }

   private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::map<std::string, ss::ClientView> clients_;
};

// How long before its play time the median of the chunks from `first` on came, in ms.
std::int64_t median_lead_ms(const std::vector<Player::Chunk>& chunks, std::size_t first) {
    std::vector<std::int64_t> leads;
    for (std::size_t i = first; i < chunks.size(); ++i) {
        leads.push_back(chunks[i].plays - chunks[i].arrived);
    }
    REQUIRE_FALSE(leads.empty());
    std::ranges::sort(leads);
    return leads[leads.size() / 2] / 1000;
}

struct Rig {
    Rig() {
        std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
        REQUIRE(identity.has_value());
        host = ss::ServerHost::start({.identity = *identity,
                                      .name = "Test host",
                                      .languages = {"en"},
                                      .address = "127.0.0.1",
                                      .port = std::nullopt,
                                      .advertise = false,
                                      .browse = false,
                                      .mdns_interfaces = {}},
                                     store, events)
                   .value();
        group = host->make_group("Lead");
    }

    // Dials `player` and has it approved and ready to play.
    std::string connect(const Player& player, const std::string& name) {
        host->dial(player.url());
        const std::string id = events.greeted(name);
        REQUIRE(host->approve(id, true));
        return events.ready(name);
    }

    // Pushes silence, 20 ms at a time and as soon as the group takes it, for `length`.
    void play(std::chrono::milliseconds length) {
        const std::vector<std::int32_t> unit(kUnitFrames * 2, 0);
        const auto until = std::chrono::steady_clock::now() + length;
        while (std::chrono::steady_clock::now() < until) {
            if (group->push(unit) == 0) {
                std::this_thread::sleep_for(1ms);
            }
        }
    }

    ss::MemoryServerStore store;
    Events events;
    std::unique_ptr<ss::ServerHost> host;
    std::shared_ptr<ss::Group> group;
};

}  // namespace

TEST_CASE("group: a live programme gains the lead a joining member needs, for every member",
          "[hearth][group][websocket]") {
    Player first("First", 0, 200);
    Player second("Second", 0, 900);
    Rig rig;
    rig.group->add(rig.connect(first, "First"));
    const std::string second_id = rig.connect(second, "Second");

    REQUIRE(rig.group->start({.pcm = kPcm, .bursts = std::nullopt, .buffered = false}));
    rig.play(1s);
    const std::optional<std::int64_t> began = rig.group->start_time();
    REQUIRE(began.has_value());
    const std::vector<Player::Chunk> alone = first.chunks();
    // 200 ms of buffer and 100 for the network.
    CHECK(median_lead_ms(alone, alone.size() / 2) > 250);
    CHECK(median_lead_ms(alone, alone.size() / 2) < 350);

    rig.group->add(second_id);
    rig.play(1500ms);
    CHECK(rig.group->members_playing() == 2);
    // The rest of the programme plays 700 ms later than it would have.
    CHECK(rig.group->start_time() == *began + 700'000);
    const std::vector<Player::Chunk> together = first.chunks();
    const std::vector<Player::Chunk> joined = second.chunks();
    REQUIRE(joined.size() > 20);
    CHECK(median_lead_ms(joined, 0) > 950);
    CHECK(median_lead_ms(together, alone.size() + 5) > 950);
    // One gap, and the members in step after it: their last chunks play at one time.
    std::size_t gaps = 0;
    for (std::size_t i = 1; i < together.size(); ++i) {
        gaps += together[i].plays - together[i - 1].plays > 100'000 ? 1U : 0U;
    }
    CHECK(gaps == 1);

    // Less lead once the member leaves would drop audio: the timeline stays.
    rig.group->remove(second_id);
    rig.play(200ms);
    CHECK(rig.group->start_time() == *began + 700'000);
    rig.group->stop();
}

TEST_CASE("group: a live programme gains the lead a member comes to need while it plays",
          "[hearth][group][websocket]") {
    Player only("Only", 0, 200);
    Rig rig;
    rig.group->add(rig.connect(only, "Only"));
    REQUIRE(rig.group->start({.pcm = kPcm, .bursts = std::nullopt, .buffered = false}));
    rig.play(500ms);
    const std::optional<std::int64_t> began = rig.group->start_time();
    REQUIRE(began.has_value());

    only.need_buffer(600);
    rig.play(1s);
    CHECK(rig.group->start_time() == *began + 400'000);
    const std::vector<Player::Chunk> chunks = only.chunks();
    REQUIRE(chunks.size() > 20);
    CHECK(median_lead_ms(chunks, chunks.size() - 20) > 650);
    rig.group->stop();
}

TEST_CASE("group: a buffered programme is read further ahead for a joining member, without a gap",
          "[hearth][group][websocket]") {
    Player first("First", 100, 100);
    Player second("Second", 4000, 100);
    Rig rig;
    rig.group->add(rig.connect(first, "First"));
    const std::string second_id = rig.connect(second, "Second");

    REQUIRE(rig.group->start({.pcm = kPcm, .bursts = std::nullopt, .buffered = true}));
    rig.play(500ms);
    const std::optional<std::int64_t> began = rig.group->start_time();
    REQUIRE(began.has_value());

    rig.group->add(second_id);
    rig.play(500ms);
    CHECK(rig.group->start_time() == *began);
    const std::vector<Player::Chunk> chunks = second.chunks();
    REQUIRE_FALSE(chunks.empty());
    // Its lead, the network's 100 ms and the 1.5 s a buffered source is read past them.
    CHECK((chunks.back().plays - chunks.back().arrived) / 1000 > 5000);
    const std::vector<Player::Chunk> all = first.chunks();
    for (std::size_t i = 1; i < all.size(); ++i) {
        REQUIRE(all[i].plays - all[i - 1].plays < 40'000);
    }
    rig.group->stop();
}

TEST_CASE("group: the end of a programme that fills no whole chunk is sent before it plays",
          "[hearth][group][websocket]") {
    constexpr std::size_t kRest = 100;
    Player only("Only", 0, 200);
    Rig rig;
    rig.group->add(rig.connect(only, "Only"));
    REQUIRE(rig.group->start({.pcm = kPcm, .bursts = std::nullopt, .buffered = true}));
    const auto push = [&](std::size_t frames) {
        const std::vector<std::int32_t> block(frames * 2, 0);
        const auto until = std::chrono::steady_clock::now() + 10s;
        while (rig.group->push(block) == 0) {
            REQUIRE(std::chrono::steady_clock::now() < until);
            std::this_thread::sleep_for(1ms);
        }
    };
    const auto received = [&](std::size_t count) {
        const auto until = std::chrono::steady_clock::now() + 10s;
        while (only.chunks().size() < count && std::chrono::steady_clock::now() < until) {
            std::this_thread::sleep_for(1ms);
        }
        return only.chunks();
    };

    push(kUnitFrames + kRest);
    CHECK(received(1).size() == 1);
    rig.group->finish();
    rig.group->finish();
    std::vector<Player::Chunk> chunks = received(2);
    REQUIRE(chunks.size() == 2);
    CHECK(chunks[1].frames == kRest);
    CHECK(chunks[1].plays > chunks[1].arrived);

    // An item added while the end is heard goes on from there.
    push(kUnitFrames + kRest);
    chunks = received(3);
    REQUIRE(chunks.size() == 3);
    CHECK(chunks[2].frames == kUnitFrames);
    const auto rest_us = static_cast<std::int64_t>(kRest * 1'000'000 / 48000);
    CHECK(std::abs(chunks[2].plays - chunks[1].plays - rest_us) < 2'000);

    // With its play time gone by, the rest is not sent at the stop: a player would count it late.
    while (ss::SteadyClock().now_us() < chunks[2].plays + 100'000) {
        std::this_thread::sleep_for(10ms);
    }
    rig.group->stop();
    std::this_thread::sleep_for(200ms);
    CHECK(only.chunks().size() == 3);
}

// A connection can be lost while a programme plays: a send to a player that has stopped reading runs
// out of time, or the network goes. The player connects again and is sent the rest of the programme.
TEST_CASE("group: a member that loses its connection plays on once it is back",
          "[hearth][group][websocket]") {
    Player stays("Stays", 0, 200);
    Player drops("Drops", 0, 200);
    Rig rig;
    const bool alone = GENERATE(true, false);
    const bool pushed_meanwhile = GENERATE(true, false);
    const bool buffered = GENERATE(true, false);
    CAPTURE(alone, pushed_meanwhile, buffered);
    if (!alone) {
        rig.group->add(rig.connect(stays, "Stays"));
    }
    rig.group->add(rig.connect(drops, "Drops"));
    REQUIRE(rig.group->start({.pcm = kPcm, .bursts = std::nullopt, .buffered = buffered}));
    rig.play(300ms);
    REQUIRE_FALSE(drops.chunks().empty());

    drops.drop();
    rig.events.gone("Drops");
    if (pushed_meanwhile) {
        rig.play(1000ms);
    }
    const std::size_t before = drops.chunks().size();
    if (pushed_meanwhile) {
        rig.host->dial(drops.url());
    } else {
        rig.connect(drops, "Drops");
    }
    rig.play(1500ms);
    const std::vector<Player::Chunk> chunks = drops.chunks();
    std::size_t late = 0;
    for (std::size_t i = before; i < chunks.size(); ++i) {
        late += chunks[i].plays <= chunks[i].arrived ? 1U : 0U;
    }
    CHECK(chunks.size() > before + 20);
    // A live programme nobody pushed for a time is late for every member that played on.
    if (alone || pushed_meanwhile || buffered) {
        CHECK(late == 0);
    }
    rig.group->stop();
}
