#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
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
#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/noise.hpp"
#include "iclforge/sendspin/pairing_flow.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"
#include "iclforge/sendspin/player_session.hpp"
#include "iclforge/sendspin/server_host.hpp"
#include "iclforge/sendspin/server_store.hpp"
#include "iclforge/sendspin/session_driver.hpp"
#include "iclforge/sendspin/transport.hpp"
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

constexpr std::size_t kBurstFrames = 1536;  // 32 ms, an AC-3 frame
constexpr std::size_t kBurstBytes = 2000;

// A player's pairing record, if it has one.
class Keys final : public ss::handshake::ClientKeyring {
   public:
    void hold(const ss::crypto::Key32& psk, const ss::crypto::Key32& server_key) {
        record_ = {.psk = psk, .category = ss::handshake::PskCategory::kLongTerm, .server_key = server_key};
    }
    [[nodiscard]] std::optional<ss::handshake::PskCandidate> find(
        const ss::crypto::Digest32& id, ss::handshake::PskCategory category) const override {
        return record_ && category == record_->category && ss::handshake::psk_id(record_->psk) == id
                   ? record_
                   : std::nullopt;
    }
    [[nodiscard]] bool holds_record() const override { return record_.has_value(); }

   private:
    std::optional<ss::handshake::PskCandidate> record_;
};

class Player final : public ss::PlayerListener {
   public:
    struct Chunk {
        std::int64_t arrived = 0;
        std::int64_t plays = 0;
        std::size_t frames = 0;
    };

    // With `coded`, it lists _iclforge_player@v1 for AC-3 too, which a host then plays to it.
    Player(std::string name, std::int32_t required_lead_ms, std::int32_t min_buffer_ms, bool coded = false) {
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
        if (coded) {
            config.supported_roles = {std::string(ss::player::kRole), std::string(m::kPlayerRole)};
            ss::player::Support& support = config.iclforge_support.emplace();
            support.data_types = {ss::player::DataType::kAc3};
            support.sample_rates = {48000};
            support.buffer_capacity = 4U << 20U;
            config.iclforge_state.min_buffer_ms = min_buffer_ms;
            config.iclforge_state.required_lead_time_ms = required_lead_ms;
        }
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

    // Pairs with the host of `store` and `server_key`, before it connects.
    void pair(ss::ServerStore& store, const ss::crypto::Key32& server_key) {
        ss::crypto::Key32 psk{};
        REQUIRE(ss::crypto::random_bytes(psk));
        keys_.hold(psk, server_key);
        REQUIRE(store.store_record(config_.identity.public_key(), psk));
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
    void on_burst(const ss::BurstChunk& /*chunk*/, std::int64_t local_time) override {
        const std::int64_t now = clock_.now_us();
        const std::lock_guard lock(mutex_);
        chunks_.push_back({.arrived = now, .plays = local_time, .frames = kBurstFrames});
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
    Keys keys_;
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
    void on_log(std::string_view line) override {
        const std::lock_guard lock(mutex_);
        log_ += std::string(line) + '\n';
    }

    // Whether the host's log has `text`.
    [[nodiscard]] bool said(std::string_view text) {
        const std::lock_guard lock(mutex_);
        return log_.find(text) != std::string::npos;
    }

    // The client of that name once it can play, waited for.
    std::string ready(const std::string& name) {
        std::unique_lock lock(mutex_);
        std::string id;
        const bool found = changed_.wait_for(lock, 20s, [&] {
            return std::ranges::any_of(clients_, [&](const auto& entry) {
                const ss::ClientView& client = entry.second;
                if (client.name != name || !client.playing || !client.available ||
                    (!client.player_state && !client.iclforge_state)) {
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
    std::string log_;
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

// The bytes a second a slow link carries now; 0 for no limit.
using LinkRate = std::atomic<std::int64_t>;

// A connection that says who its peer is only after a time.
class HesitantConnection final : public ss::transport::Connection {
   public:
    HesitantConnection(std::unique_ptr<ss::transport::Connection> inner, std::chrono::milliseconds wait)
        : inner_(std::move(inner)), wait_(wait) {}

    [[nodiscard]] std::optional<ss::transport::Frame> receive() override { return inner_->receive(); }
    bool send_text(std::string_view text) override { return inner_->send_text(text); }
    bool send_binary(std::span<const std::uint8_t> bytes) override { return inner_->send_binary(bytes); }
    void close() override { inner_->close(); }
    [[nodiscard]] std::string peer() const override {
        std::this_thread::sleep_for(wait_);
        return inner_->peer();
    }

   private:
    std::unique_ptr<ss::transport::Connection> inner_;
    std::chrono::milliseconds wait_;
};

// A connection that takes what is sent no faster than its link's rate.
class SlowConnection final : public ss::transport::Connection {
   public:
    SlowConnection(std::unique_ptr<ss::transport::Connection> inner, const LinkRate& rate)
        : inner_(std::move(inner)), rate_(rate) {}

    [[nodiscard]] std::optional<ss::transport::Frame> receive() override { return inner_->receive(); }
    bool send_text(std::string_view text) override { return carry(text.size()) && inner_->send_text(text); }
    bool send_binary(std::span<const std::uint8_t> bytes) override {
        return carry(bytes.size()) && inner_->send_binary(bytes);
    }
    void close() override { inner_->close(); }
    [[nodiscard]] std::string peer() const override { return inner_->peer(); }

   private:
    // The driver's one writer thread sends, so the link's time needs no lock.
    bool carry(std::size_t bytes) {
        if (const std::int64_t rate = rate_.load(); rate > 0) {
            free_at_ = std::max(free_at_, std::chrono::steady_clock::now() - 20ms) +
                       std::chrono::microseconds(static_cast<std::int64_t>(bytes) * 1'000'000 / rate);
            std::this_thread::sleep_until(free_at_);
        }
        return true;
    }

    std::unique_ptr<ss::transport::Connection> inner_;
    const LinkRate& rate_;
    std::chrono::steady_clock::time_point free_at_{};
};

struct Rig {
    // `slow_rate`, when given, is the link to the first player that connects.
    explicit Rig(const LinkRate* slow_rate = nullptr) {
        std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
        REQUIRE(identity.has_value());
        host = ss::ServerHost::start({.identity = *identity,
                                      .name = "Test host",
                                      .languages = {"en"},
                                      .address = "127.0.0.1",
                                      .port = std::nullopt,
                                      .advertise = false,
                                      .browse = false,
                                      .mdns_interfaces = {},
                                      .connect = [this, slow_rate](const std::string& url)
                                          -> std::expected<std::unique_ptr<ss::transport::Connection>,
                                                           ss::transport::websocket::ConnectError> {
                                          auto dialled = ss::transport::websocket::connect(url);
                                          if (dialled && slow_rate != nullptr && !slowed.exchange(true)) {
                                              return std::make_unique<SlowConnection>(std::move(*dialled), *slow_rate);
                                          }
                                          if (dialled && hesitation.load() > 0ms) {
                                              return std::make_unique<HesitantConnection>(std::move(*dialled),
                                                                                          hesitation.load());
                                          }
                                          return dialled;
                                      }},
                                     store, events)
                   .value();
        server_key = identity->public_key();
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

    // The same until `done` holds, however long a busy computer takes; false when it never does.
    // `play_some` plays for the time it is given.
    template <class Done, class PlaySome>
    [[nodiscard]] bool play_until(const Done& done, const PlaySome& play_some) {
        const auto until = std::chrono::steady_clock::now() + 60s;
        while (!done()) {
            if (std::chrono::steady_clock::now() >= until) {
                return false;
            }
            play_some(20ms);
        }
        return true;
    }
    template <class Done>
    [[nodiscard]] bool play_until(const Done& done) {
        return play_until(done, [this](std::chrono::milliseconds length) { play(length); });
    }

    // The same with AC-3 bursts, of which the players here look at no more than the syncword.
    void play_bursts(std::chrono::milliseconds length) {
        std::vector<std::uint8_t> payload(kBurstBytes, 0);
        payload[0] = 0x0B;
        payload[1] = 0x77;
        const auto until = std::chrono::steady_clock::now() + length;
        while (std::chrono::steady_clock::now() < until) {
            if (group->push_burst({.pc = 1,
                                   .pd = static_cast<std::uint16_t>(kBurstBytes * 8),
                                   .payload = payload,
                                   .frame = burst_frame,
                                   .frames = kBurstFrames})) {
                burst_frame += static_cast<std::int64_t>(kBurstFrames);
            } else {
                std::this_thread::sleep_for(1ms);
            }
        }
    }

    ss::crypto::Key32 server_key{};
    std::int64_t burst_frame = 0;
    std::atomic<bool> slowed = false;
    // How long each connection dialled from now on takes to name its peer.
    std::atomic<std::chrono::milliseconds> hesitation = 0ms;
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
    REQUIRE(rig.play_until([&] { return !drops.chunks().empty(); }));

    drops.drop();
    rig.events.gone("Drops");
    if (pushed_meanwhile) {
        rig.play(1000ms);
    }
    const std::size_t before = drops.chunks().size();
    const std::int64_t returned = ss::SteadyClock().now_us();
    if (pushed_meanwhile) {
        rig.host->dial(drops.url());
    } else {
        rig.connect(drops, "Drops");
    }
    // Chunks come again, and in time to play. Not every one of them: a computer that is busy can
    // hold this thread, or the player's, for longer than the group's lead.
    REQUIRE(rig.play_until([&] {
        const std::vector<Player::Chunk> chunks = drops.chunks();
        return std::count_if(chunks.begin() + static_cast<std::ptrdiff_t>(before), chunks.end(),
                             [](const Player::Chunk& chunk) { return chunk.plays > chunk.arrived; }) > 20;
    }));
    // With nobody else to play to, the programme waited for the player: its first chunk is not for
    // a time that had gone by when it came back.
    if (alone) {
        CHECK(drops.chunks().at(before).plays > returned);
    }
    rig.group->stop();
}

// A link can be slower than the programme for some seconds. What was sent into it then waits, and
// all of it comes late once the wait is longer than the group's lead. The member must be back in
// step soon after the link is, even if the link is then only a little faster than the programme;
// the other member must notice nothing.
TEST_CASE("group: a member whose link was slow for a time catches up, and the others play on",
          "[hearth][group][websocket]") {
    const bool coded = GENERATE(false, true);
    CAPTURE(coded);
    const std::int64_t programme_rate =
        coded ? static_cast<std::int64_t>(kBurstBytes * 48000 / kBurstFrames) : 48000 * 4;
    LinkRate rate = 0;
    Player slow("Slow", 0, 0, coded);
    Player steady("Steady", 0, 0, coded);
    Rig rig(&rate);
    if (coded) {
        // Bursts go to paired players only.
        slow.pair(rig.store, rig.server_key);
        steady.pair(rig.store, rig.server_key);
    }
    rig.group->add(rig.connect(slow, "Slow"));
    rig.group->add(rig.connect(steady, "Steady"));
    REQUIRE(rig.group->start(
        coded ? ss::Group::Programme{.pcm = std::nullopt,
                                     .bursts = ss::player::StreamStart{.data_type = ss::player::DataType::kAc3,
                                                                       .sample_rate = 48000},
                                     .buffered = true}
              : ss::Group::Programme{.pcm = kPcm, .bursts = std::nullopt, .buffered = true}));
    const auto play = [&](std::chrono::milliseconds length) {
        if (coded) {
            rig.play_bursts(length);
        } else {
            rig.play(length);
        }
    };
    // The breaks in what a player was sent.
    const auto breaks = [](const std::vector<Player::Chunk>& chunks) {
        std::size_t count = 0;
        for (std::size_t i = 1; i < chunks.size(); ++i) {
            const auto length = static_cast<std::int64_t>(chunks[i - 1].frames * 1'000'000 / 48000);
            count += std::abs(chunks[i].plays - chunks[i - 1].plays - length) < 5'000 ? 0U : 1U;
        }
        return count;
    };

    play(500ms);
    rate = programme_rate / 20;
    play(2500ms);
    rate = programme_rate * 5 / 4;
    const std::size_t before = slow.chunks().size();
    // It leaves out what it has no time for, which a wait that is only worked off never does, and
    // then what it gets is in time again.
    REQUIRE(rig.play_until(
        [&] {
            const std::vector<Player::Chunk> chunks = slow.chunks();
            return chunks.size() > before + 20 && breaks(chunks) > 0 &&
                   std::all_of(chunks.end() - 20, chunks.end(),
                               [](const Player::Chunk& chunk) { return chunk.plays > chunk.arrived; });
        },
        play));

    // The other member was sent every chunk, in time. A computer that is busy can hold it up for so
    // long that it falls behind too, on its own account.
    const std::vector<Player::Chunk> others = steady.chunks();
    CHECK(median_lead_ms(others, 0) > 0);
    CHECK((breaks(others) == 0 || rig.events.said("Steady has fallen behind")));
    rig.group->stop();
}

// At every push the group looks each member up among the host's connections, and for one that is
// away it looks at them all, the one the host is just adding on another thread among them. Here that
// takes long enough for many pushes.
TEST_CASE("group: a programme plays on while the host takes a lost member's new connection",
          "[hearth][group][websocket]") {
    Player stays("Stays", 0, 200);
    Player drops("Drops", 0, 200);
    Rig rig;
    rig.group->add(rig.connect(stays, "Stays"));
    rig.group->add(rig.connect(drops, "Drops"));
    REQUIRE(rig.group->start({.pcm = kPcm, .bursts = std::nullopt, .buffered = true}));
    rig.play(100ms);
    drops.drop();
    rig.events.gone("Drops");

    rig.hesitation = 300ms;
    rig.host->dial(drops.url());
    rig.play(600ms);
    CHECK_FALSE(rig.events.ready("Drops").empty());
    rig.play(100ms);
    CHECK(rig.group->members_playing() == 2);
    rig.group->stop();
}
