#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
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

#include "platform/process.hpp"

#include "iclforge/sendspin/clock_sync.hpp"
#include "iclforge/sendspin/handshake.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/noise.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"
#include "iclforge/sendspin/player_session.hpp"
#include "iclforge/sendspin/server_host.hpp"
#include "iclforge/sendspin/server_store.hpp"
#include "iclforge/sendspin/session_driver.hpp"
#include "iclforge/sendspin/websocket.hpp"
#include "sink.hpp"

// ServerHost's dialling against a test sink in process over loopback, with mDNS off: what the host
// says when a dial fails, that a second connection to a client it already holds does not report
// the client gone, and the case Hearth's Network page is built around - a sink another server
// already holds (Music Assistant keeps a connection to every Sendspin player it has found) refuses
// a connection that asks for nothing (connection.md, Multiple servers), while a dial to pair is
// admitted, takes the sink from that server, and pairs by the code the sink shows.

namespace {

namespace fs = std::filesystem;
namespace m = iclforge::sendspin::messages;
namespace ss = iclforge::sendspin;
namespace testsink = iclforge::hearth::testsink;
using namespace std::chrono_literals;

std::string scratch_pid_suffix() { return iclforge::test::platform::process_id(); }

class CodeLog final : public testsink::SinkLog {
   public:
    void line(std::string_view text) override {
        const std::lock_guard lock(mutex_);
        lines_.emplace_back(text);
        const std::size_t at = text.find("PAIRING CODE ");
        if (at != std::string_view::npos) {
            std::string digits;
            for (const char c : text.substr(at + 13)) {
                if (c >= '0' && c <= '9') {
                    digits.push_back(c);
                }
            }
            code_ = digits;
            ++codes_;
        }
    }

    std::optional<std::string> code() {
        const std::lock_guard lock(mutex_);
        return code_;
    }

    // How many codes the sink has shown.
    std::size_t codes() {
        const std::lock_guard lock(mutex_);
        return codes_;
    }

    // Everything the sink has said, for a failure's message.
    std::string all() {
        const std::lock_guard lock(mutex_);
        std::string out;
        for (const std::string& one : lines_) {
            out += one + " | ";
        }
        return out;
    }

   private:
    std::mutex mutex_;
    std::optional<std::string> code_;
    std::size_t codes_ = 0;
    std::vector<std::string> lines_;
};

// Everything a host reports, for a test to wait on.
class Events final : public ss::ServerHostEvents {
   public:
    void on_client(const ss::ClientView& client) override { note([&] { clients_[client.client_id] = client; }); }
    void on_client_gone(const std::string& client_id) override { note([&] { gone_.push_back(client_id); }); }
    void on_dial_failed(const std::string& url, bool answered) override {
        note([&] { failed_.emplace_back(url, answered); });
    }
    void on_client_goodbye(const std::string& client_id, m::GoodbyeReason reason) override {
        note([&] { goodbyes_[client_id] = reason; });
    }
    void on_pairing_code_wanted(const std::string& /*client_id*/) override {}
    void on_paired(const std::string& client_id) override { note([&] { paired_.push_back(client_id); }); }
    void on_pairing_ended(const std::string& /*client_id*/,
                          std::optional<ss::pairing_messages::AbortReason> /*reason*/) override {}
    void on_log(std::string_view line) override { note([&] { log_.emplace_back(line); }); }

    // Waits until `predicate(*this)` holds, under the lock, or `timeout` passes.
    template <class Predicate>
    bool wait(Predicate&& predicate, std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, timeout, [&] { return predicate(*this); });
    }

    // What `reader(*this)` returns, read under the lock.
    template <class Reader>
    auto read(Reader&& reader) {
        const std::lock_guard lock(mutex_);
        return reader(*this);
    }

    std::map<std::string, ss::ClientView> clients_;
    std::vector<std::string> gone_;
    std::vector<std::pair<std::string, bool>> failed_;
    std::map<std::string, m::GoodbyeReason> goodbyes_;
    std::vector<std::string> paired_;
    std::vector<std::string> log_;

   private:
    template <class Change>
    void note(Change&& change) {
        {
            const std::lock_guard lock(mutex_);
            change();
        }
        changed_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable changed_;
};

std::unique_ptr<ss::ServerHost> start_host(ss::ServerStore& store, Events& events, std::string name) {
    std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    auto host = ss::ServerHost::start({.identity = *identity,
                                       .name = std::move(name),
                                       .languages = {"en"},
                                       .address = "127.0.0.1",
                                       .port = std::nullopt,
                                       .advertise = false,
                                       .browse = false,
                                       .mdns_interfaces = {}},
                                      store, events);
    REQUIRE(host.has_value());
    return std::move(*host);
}

std::unique_ptr<testsink::Sink> start_sink(const fs::path& directory, CodeLog& log) {
    testsink::SinkOptions options;
    options.name = "Held sink";
    options.address = "127.0.0.1";
    options.port = 0;
    options.state_directory = directory / "state";
    options.advertise = false;
    // As a Hearth sink: no unpaired access, a dynamic code.
    options.unpaired_access = false;
    options.code_method = testsink::CodeMethod::kDynamic;
    auto sink = testsink::Sink::start(options, log);
    REQUIRE(sink.has_value());
    // The operator has opened a pairing window on it.
    (*sink)->open_window();
    return std::move(*sink);
}

// A player that dials the host, as Hearth's player page does: an unpaired one, which connects and
// says hello.
class DialInPlayer final : public ss::PlayerListener {
   public:
    DialInPlayer(const ss::noise::KeyPair& identity, std::uint16_t port) {
        config_.identity = identity;
        config_.name = "Phone";
        config_.player_support = {.supported_formats = {{.codec = m::Codec::kPcm,
                                                         .channels = 2,
                                                         .sample_rate = 48000,
                                                         .bit_depth = 16}},
                                  .buffer_capacity = 4U << 20U};
        config_.pair_methods = {{.method = m::PairMethod::kPairingPsk,
                                 .locations = {},
                                 .out_channels = {},
                                 .formats = {}}};
        auto connection = ss::transport::websocket::connect(
            "ws://127.0.0.1:" + std::to_string(port) + "/sendspin");
        REQUIRE(connection.has_value());
        session_ = std::make_unique<ss::PlayerSession>(config_, keys_, pairing_, *this, clock_);
        driver_ = std::make_unique<ss::SessionDriver>(
            std::move(*connection),
            ss::DrivenSession{
                .receive =
                    [this](const ss::transport::Frame& frame) { return session_->receive(frame); },
                .tick = [this] { return session_->tick(); },
                .next_tick_us = [this] { return session_->next_tick_us(); },
                .ended = [this] { ended_ = true; }});
        driver_->start(session_->open());
    }
    ~DialInPlayer() override {
        driver_->close();
        driver_->join();
    }
    DialInPlayer(const DialInPlayer&) = delete;
    DialInPlayer& operator=(const DialInPlayer&) = delete;
    DialInPlayer(DialInPlayer&&) = delete;
    DialInPlayer& operator=(DialInPlayer&&) = delete;

    // Whether the host has closed the connection, waited for.
    [[nodiscard]] bool ended() const {
        const auto until = std::chrono::steady_clock::now() + 15s;
        while (!ended_ && std::chrono::steady_clock::now() < until) {
            std::this_thread::sleep_for(10ms);
        }
        return ended_;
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
    void on_audio(std::span<const std::uint8_t> /*frame*/, std::int64_t /*local_time*/) override {}
    void on_burst(const ss::BurstChunk& /*chunk*/, std::int64_t /*local_time*/) override {}
    void on_command(const m::PlayerCommandMessage& /*command*/) override {}
    void on_group(const m::GroupUpdate& /*update*/) override {}
    void on_unpaired(const ss::crypto::Key32& /*server_key*/) override {}
    void on_pairing_code(const ss::pairing_flow::Code& /*code*/) override {}
    void on_pairing_held_back() override {}
    void on_paired(const ss::crypto::Key32& /*server_key*/,
                   const ss::crypto::Key32& /*long_term_psk*/) override {}
    void on_pairing_ended(std::optional<ss::pairing_messages::AbortReason> /*reason*/) override {}

   private:
    class NoKeys final : public ss::handshake::ClientKeyring {
       public:
        [[nodiscard]] std::optional<ss::handshake::PskCandidate> find(
            const ss::crypto::Digest32& /*id*/,
            ss::handshake::PskCategory /*category*/) const override {
            return std::nullopt;
        }
        [[nodiscard]] bool holds_record() const override { return false; }
    };

    ss::SteadyClock clock_;
    NoKeys keys_;
    ss::pairing_flow::ClientPairingState pairing_;
    ss::PlayerConfig config_;
    std::atomic<bool> ended_ = false;
    std::unique_ptr<ss::PlayerSession> session_;
    std::unique_ptr<ss::SessionDriver> driver_;
};

}  // namespace

TEST_CASE("server host: a dial nothing answers is reported as failed", "[hearth][server-host][websocket]") {
    ss::MemoryServerStore store;
    Events events;
    const std::unique_ptr<ss::ServerHost> host = start_host(store, events, "Test host");
    // Port 1 on loopback: refused at once.
    const std::string url = "ws://127.0.0.1:1/sendspin";
    REQUIRE(host->dial_to_pair(url, m::PairMethod::kDynamicCode, m::CodeFormat::kDigits));
    REQUIRE(events.wait([&](const Events& e) { return !e.failed_.empty(); }, 15s));
    CHECK(events.read([](const Events& e) { return e.failed_.front(); }) == std::pair<std::string, bool>{url, false});
    // The pairing method the page cannot take, and no URL, are refused outright.
    CHECK_FALSE(host->dial_to_pair(url, m::PairMethod::kPairingPsk, std::nullopt));
    CHECK_FALSE(host->dial_to_pair("", m::PairMethod::kDynamicCode, m::CodeFormat::kDigits));
}

TEST_CASE("server host: a second connection to a client it already holds leaves the client connected",
          "[hearth][server-host][websocket]") {
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("server_host_second_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    CodeLog log;
    std::unique_ptr<testsink::Sink> sink = start_sink(scratch, log);
    const std::string client_id = sink->client_id();
    const std::string url = "ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin";

    ss::MemoryServerStore store;
    Events events;
    std::unique_ptr<ss::ServerHost> host = start_host(store, events, "Test host");
    host->dial(url);
    REQUIRE(events.wait([&](const Events& e) { return e.clients_.contains(client_id); }, 15s));
    host->dial(url);
    REQUIRE(events.wait(
        [](const Events& e) {
            for (const std::string& line : e.log_) {
                if (line.find("a second connection, closed") != std::string::npos) {
                    return true;
                }
            }
            return false;
        },
        15s));
    // The second connection is gone; the client is not.
    std::this_thread::sleep_for(300ms);
    CHECK(events.read([](const Events& e) { return e.gone_.empty(); }));
    CHECK(host->client(client_id).has_value());

    // Once the sink itself goes, the client is gone, once.
    sink.reset();
    REQUIRE(events.wait([](const Events& e) { return !e.gone_.empty(); }, 15s));
    std::this_thread::sleep_for(300ms);
    CHECK(events.read([](const Events& e) { return e.gone_; }) == std::vector<std::string>{client_id});
    host.reset();
}

TEST_CASE("server host: a pairing attempt cancelled can be asked for again on the same connection",
          "[hearth][server-host][websocket]") {
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("server_host_again_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    CodeLog log;
    const std::unique_ptr<testsink::Sink> sink = start_sink(scratch, log);
    const std::string client_id = sink->client_id();
    const std::string url = "ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin";

    ss::MemoryServerStore store;
    Events events;
    std::unique_ptr<ss::ServerHost> host = start_host(store, events, "Hearth");
    host->dial(url);
    REQUIRE(events.wait([&](const Events& e) { return e.clients_.contains(client_id); }, 15s));

    const auto attempt_running = [&](bool running) {
        return [&, running](const Events& e) {
            const auto found = e.clients_.find(client_id);
            return found != e.clients_.end() && found->second.pairing_attempt == running &&
                   found->second.wants_code == running;
        };
    };
    // Waits until the sink has shown `count` codes in all.
    const auto codes_shown = [&](std::size_t count) {
        const auto until = std::chrono::steady_clock::now() + 15s;
        while (log.codes() < count && std::chrono::steady_clock::now() < until) {
            std::this_thread::sleep_for(20ms);
        }
        return log.codes() >= count;
    };
    // The first attempt, reported as it waits for the code, then cancelled once the sink shows
    // its code (so that code is not taken for the next attempt's) - reported too.
    REQUIRE(host->pair(client_id, m::PairMethod::kDynamicCode, m::CodeFormat::kDigits));
    REQUIRE(events.wait(attempt_running(true), 15s));
    REQUIRE(codes_shown(1));
    REQUIRE(host->cancel_pairing(client_id));
    REQUIRE(events.wait(attempt_running(false), 15s));

    // Asked for again: a new attempt runs on the same connection, shows a new code, and pairs.
    REQUIRE(host->pair(client_id, m::PairMethod::kDynamicCode, m::CodeFormat::kDigits));
    REQUIRE(events.wait(attempt_running(true), 15s));
    REQUIRE(codes_shown(2));
    REQUIRE(host->enter_code(client_id, *log.code()));
    INFO("host: " << events.read([](const Events& e) {
        std::string all;
        for (const std::string& line : e.log_) {
            all += line + " | ";
        }
        return all;
    }));
    INFO("sink: " << log.all());
    REQUIRE(events.wait(
        [&](const Events& e) {
            const auto found = e.clients_.find(client_id);
            return found != e.clients_.end() && found->second.playing &&
                   found->second.psk == ss::handshake::PskCategory::kLongTerm;
        },
        20s));
    host.reset();
}

TEST_CASE("server host: a code that does not match is asked for again, and the view counts each request",
          "[hearth][server-host][websocket]") {
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("server_host_rounds_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    CodeLog log;
    const std::unique_ptr<testsink::Sink> sink = start_sink(scratch, log);
    const std::string client_id = sink->client_id();
    const std::string url = "ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin";

    ss::MemoryServerStore store;
    Events events;
    std::unique_ptr<ss::ServerHost> host = start_host(store, events, "Hearth");
    host->dial(url);
    REQUIRE(events.wait([&](const Events& e) { return e.clients_.contains(client_id); }, 15s));
    CHECK(events.read([&](const Events& e) { return e.clients_.at(client_id).code_requests; }) == 0U);

    const auto asked = [&](std::uint32_t requests) {
        return [&, requests](const Events& e) {
            const auto found = e.clients_.find(client_id);
            return found != e.clients_.end() && found->second.wants_code && found->second.code_requests == requests;
        };
    };
    REQUIRE(host->pair(client_id, m::PairMethod::kDynamicCode, m::CodeFormat::kDigits));
    REQUIRE(events.wait(asked(1), 15s));
    const auto until = std::chrono::steady_clock::now() + 15s;
    while (!log.code() && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(20ms);
    }
    REQUIRE(log.code());
    const std::string right = *log.code();
    std::string wrong = right;
    wrong[0] = wrong[0] == '9' ? '0' : static_cast<char>(wrong[0] + 1);

    // Refused: the sink starts another round under the same code, and asks for it again - the
    // second request, which is how a caller that entered the code tells it did not match.
    REQUIRE(host->enter_code(client_id, wrong));
    INFO("sink: " << log.all());
    REQUIRE(events.wait(asked(2), 15s));
    REQUIRE(host->enter_code(client_id, right));
    REQUIRE(events.wait(
        [&](const Events& e) {
            const auto found = e.clients_.find(client_id);
            return found != e.clients_.end() && found->second.playing &&
                   found->second.psk == ss::handshake::PskCategory::kLongTerm;
        },
        20s));
    host.reset();
}

TEST_CASE("server host: a sink another server holds refuses a waiting connection and admits a dial to pair",
          "[hearth][server-host][websocket]") {
    const fs::path scratch = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("server_host_held_" + scratch_pid_suffix());
    fs::remove_all(scratch);
    CodeLog log;
    const std::unique_ptr<testsink::Sink> sink = start_sink(scratch, log);
    const std::string client_id = sink->client_id();
    const std::string url = "ws://127.0.0.1:" + std::to_string(sink->port()) + "/sendspin";

    // The other server holds the sink first, asking for nothing: a Music Assistant that has found
    // it but neither paired it nor played to it.
    ss::MemoryServerStore other_store;
    Events other_events;
    std::unique_ptr<ss::ServerHost> other = start_host(other_store, other_events, "Other server");
    other->dial(url);
    REQUIRE(other_events.wait([&](const Events& e) { return e.clients_.contains(client_id); }, 15s));
    std::this_thread::sleep_for(300ms);
    REQUIRE(other_events.read([](const Events& e) { return e.goodbyes_.empty(); }));

    // A second server's connection asking for nothing is refused: concurrent_attempt, then gone.
    ss::MemoryServerStore store;
    Events events;
    std::unique_ptr<ss::ServerHost> host = start_host(store, events, "Hearth");
    host->dial(url);
    REQUIRE(events.wait([&](const Events& e) { return e.goodbyes_.contains(client_id); }, 15s));
    CHECK(events.read([&](const Events& e) { return e.goodbyes_.at(client_id); }) == m::GoodbyeReason::kConcurrentAttempt);
    REQUIRE(events.wait([&](const Events& e) { return !e.gone_.empty(); }, 15s));

    // A dial to pair is admitted: its first activation is the pairing, which outranks the other
    // server's connection and takes the sink from it.
    REQUIRE(host->dial_to_pair(url, m::PairMethod::kDynamicCode, m::CodeFormat::kDigits));
    REQUIRE(other_events.wait([&](const Events& e) { return e.goodbyes_.contains(client_id); }, 15s));
    CHECK(other_events.read([&](const Events& e) { return e.goodbyes_.at(client_id); }) ==
          m::GoodbyeReason::kAnotherServer);
    const auto shown = std::chrono::steady_clock::now() + 15s;
    while (!log.code() && std::chrono::steady_clock::now() < shown) {
        std::this_thread::sleep_for(20ms);
    }
    REQUIRE(log.code().has_value());
    const auto wanted = std::chrono::steady_clock::now() + 10s;
    bool entered = false;
    while (!entered && std::chrono::steady_clock::now() < wanted) {
        entered = host->enter_code(client_id, *log.code());
        if (!entered) {
            std::this_thread::sleep_for(20ms);
        }
    }
    REQUIRE(entered);
    REQUIRE(events.wait(
        [&](const Events& e) {
            const auto found = e.clients_.find(client_id);
            return found != e.clients_.end() && found->second.playing &&
                   found->second.psk == ss::handshake::PskCategory::kLongTerm;
        },
        20s));
    CHECK(store.paired(events.read([&](const Events& e) { return e.clients_.at(client_id).client_key; })));

    host.reset();
    other.reset();
}

// A new connection is one the host's other threads find at once: a group that looks for a member
// while it plays, or a page that lists the clients.
TEST_CASE("server host: the clients can be read while connections come in", "[hearth][server-host][websocket]") {
    const std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    ss::MemoryServerStore store;
    Events events;
    const auto host = ss::ServerHost::start({.identity = *identity,
                                             .name = "Test host",
                                             .languages = {"en"},
                                             .address = "127.0.0.1",
                                             .port = 0,
                                             .advertise = false,
                                             .browse = false,
                                             .mdns_interfaces = {}},
                                            store, events);
    REQUIRE(host.has_value());
    const std::string url = "ws://127.0.0.1:" + std::to_string((*host)->port().value()) + "/sendspin";
    std::atomic<bool> done = false;
    std::size_t clients = 0;
    std::thread reader([&] {
        while (!done) {
            clients += (*host)->clients().size();
        }
    });
    std::size_t connected = 0;
    for (int i = 0; i < 200; ++i) {
        connected += ss::transport::websocket::connect(url).has_value() ? 1U : 0U;
    }
    done = true;
    reader.join();
    CHECK(connected == 200);
    // None of them said hello.
    CHECK(clients == 0);
}

TEST_CASE(
    "server host: listens and stops while it runs, and a player that connects again replaces "
    "itself",
    "[hearth][server-host][websocket]") {
    ss::MemoryServerStore store;
    Events events;
    const std::unique_ptr<ss::ServerHost> host = start_host(store, events, "Hearth");
    CHECK_FALSE(host->port().has_value());
    REQUIRE(
        host->listen(0, {{.path = "/", .content_type = "text/html", .content = "<p>player</p>"}}));
    const std::uint16_t port = host->port().value();
    CHECK_FALSE(host->listen(0));

    // The port is taken for another host too.
    ss::MemoryServerStore other_store;
    Events other_events;
    const std::unique_ptr<ss::ServerHost> other = start_host(other_store, other_events, "Other");
    CHECK_FALSE(other->listen(port));
    CHECK_FALSE(other->port().has_value());

    const std::optional<ss::noise::KeyPair> identity = ss::noise::KeyPair::generate();
    REQUIRE(identity.has_value());
    const auto connections = [&](std::size_t count) {
        return [&, count](const Events& e) {
            return static_cast<std::size_t>(
                       std::ranges::count_if(e.log_, [](const std::string& line) {
                           return line.find("connected again") != std::string::npos;
                       })) == count;
        };
    };
    DialInPlayer first(*identity, port);
    REQUIRE(events.wait([](const Events& e) { return e.clients_.size() == 1; }, 15s));
    const std::string client_id =
        events.read([](const Events& e) { return e.clients_.begin()->first; });
    CHECK(host->client(client_id)->url.empty());

    // The page was loaded again before the host found the first connection gone.
    DialInPlayer second(*identity, port);
    REQUIRE(events.wait(connections(1), 15s));
    CHECK(first.ended());
    std::this_thread::sleep_for(300ms);
    CHECK(events.read([](const Events& e) { return e.gone_.empty(); }));
    CHECK(host->clients().size() == 1);

    host->stop_listening();
    CHECK_FALSE(host->port().has_value());
    CHECK(second.ended());
    REQUIRE(events.wait([](const Events& e) { return !e.gone_.empty(); }, 15s));
    CHECK(host->clients().empty());
    CHECK_FALSE(
        ss::transport::websocket::connect("ws://127.0.0.1:" + std::to_string(port) + "/sendspin")
            .has_value());

    // And again, on the same port.
    CHECK(host->listen(port));
}
