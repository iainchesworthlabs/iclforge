#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/sendspin/base64.hpp"
#include "iclforge/sendspin/iclforge_player.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/messages.hpp"

// The core messages. Each text is checked byte for byte against what messaging.md and
// roles/player/v1.md define, and every reader against the shapes it must refuse and the ones it
// must let through.

namespace {

namespace m = iclforge::sendspin::messages;
namespace json = iclforge::sendspin::json;

// A parsed message whose payload stays valid while the Parsed lives.
struct Parsed {
    std::string text;
    std::vector<json::Token> tokens;
    json::Document document;
    std::optional<m::Envelope> envelope;

    explicit Parsed(std::string message) : text(std::move(message)) {
        if (document.parse(text, tokens, 4096)) {
            envelope = m::read_envelope(document);
        }
    }
    // The document points into `text` and `tokens`.
    Parsed(const Parsed&) = delete;
    Parsed& operator=(const Parsed&) = delete;
    Parsed(Parsed&&) = delete;
    Parsed& operator=(Parsed&&) = delete;
    ~Parsed() = default;

    [[nodiscard]] json::Value payload() const {
        REQUIRE(envelope.has_value());
        return envelope->payload;
    }
};

// A stereo FLAC codec_header: the marker and a last STREAMINFO block that says `rate` and `bits`.
std::vector<std::uint8_t> flac_header(std::uint32_t rate, std::uint32_t bits) {
    std::vector<std::uint8_t> header(42, 0);
    const std::vector<std::uint8_t> marker{'f', 'L', 'a', 'C', 0x80, 0x00, 0x00, 0x22};
    std::ranges::copy(marker, header.begin());
    const std::uint32_t fields = (rate << 12U) | (1U << 9U) | ((bits - 1U) << 4U);
    for (std::size_t i = 0; i < 4; ++i) {
        header[18 + i] = static_cast<std::uint8_t>(fields >> (24U - (8U * i)));
    }
    return header;
}

}  // namespace

TEST_CASE("messages: the envelope", "[sendspin][messages]") {
    const Parsed ok(R"({"type":"server/hello","payload":{"name":"Hearth"}})");
    REQUIRE(ok.envelope.has_value());
    CHECK(ok.envelope->type == "server/hello");
    CHECK(ok.envelope->payload["name"].equals("Hearth"));

    CHECK_FALSE(Parsed(R"({"payload":{}})").envelope.has_value());
    CHECK_FALSE(Parsed(R"({"type":"server/hello"})").envelope.has_value());
    CHECK_FALSE(Parsed(R"({"type":"server/hello","payload":[]})").envelope.has_value());
    CHECK_FALSE(Parsed(R"({"type":7,"payload":{}})").envelope.has_value());
    CHECK_FALSE(Parsed(R"(["server/hello"])").envelope.has_value());
}

TEST_CASE("messages: server/hello", "[sendspin][messages]") {
    const std::string text = m::write_server_hello(
        {.name = "Hearth", .languages = {"en-GB", "cy"}, .source_codecs = {m::Codec::kFlac, m::Codec::kPcm}});
    CHECK(text.starts_with(R"({"type":"server/hello","payload":{"name":"Hearth","languages":["en-GB","cy"])"));
    const Parsed parsed(text);
    const auto hello = m::read_server_hello(parsed.payload());
    REQUIRE(hello.has_value());
    CHECK(hello->name == "Hearth");
    CHECK(hello->languages == std::vector<std::string>{"en-GB", "cy"});
    CHECK(hello->source_codecs == std::vector<m::Codec>{m::Codec::kFlac, m::Codec::kPcm});

    CHECK(m::write_server_hello({.name = "Hearth", .languages = {}, .source_codecs = {}}) ==
          R"({"type":"server/hello","payload":{"name":"Hearth"}})");
    CHECK_FALSE(m::read_server_hello(Parsed(R"({"type":"server/hello","payload":{}})").payload()));
    CHECK_FALSE(m::read_server_hello(
        Parsed(R"({"type":"server/hello","payload":{"name":"x","languages":"en"}})").payload()));
}

namespace {

m::ClientHello sample_hello() {
    m::ClientHello hello;
    hello.name = "Kitchen";
    hello.device_info.product_name = "Hearth sink";
    hello.supported_roles = {"_iclforge_player@v1", "player@v1"};
    hello.player_support = m::PlayerSupport{
        .supported_formats = {{.codec = m::Codec::kFlac, .channels = 2, .sample_rate = 48000, .bit_depth = 24},
                              {.codec = m::Codec::kOpus, .channels = 2, .sample_rate = 48000, .bit_depth = 16}},
        .buffer_capacity = 1048576,
    };
    hello.pair_methods = {
        {.method = m::PairMethod::kPairingPsk, .locations = {m::SecretLocation::kDevice}, .out_channels = {},
         .formats = {}},
        {.method = m::PairMethod::kDynamicCode, .locations = {}, .out_channels = {m::OutChannel::kDisplay},
         .formats = {m::CodeFormat::kDigits}},
    };
    return hello;
}

}  // namespace

TEST_CASE("messages: client/hello", "[sendspin][messages]") {
    const std::string text = m::write_client_hello(sample_hello());
    CHECK(text ==
          R"({"type":"client/hello","payload":{"name":"Kitchen","device_info":{"product_name":"Hearth sink"},)"
          R"("supported_roles":["_iclforge_player@v1","player@v1"],)"
          R"("player@v1_support":{"supported_formats":[{"codec":"flac","channels":2,"sample_rate":48000,"bit_depth":24},)"
          R"({"codec":"opus","channels":2,"sample_rate":48000,"bit_depth":16}],"buffer_capacity":1048576},)"
          R"("supported_pair_methods":{"pairing_psk":{"locations":["device"]},)"
          R"("dynamic_pairing_code":{"out_channels":["display"],"formats":["digits"]}},)"
          R"("unpaired_access":{"enabled":false}}})");

    const Parsed parsed(text);
    const auto hello = m::read_client_hello(parsed.payload());
    REQUIRE(hello.has_value());
    CHECK(hello->name == "Kitchen");
    CHECK(hello->device_info.product_name == "Hearth sink");
    CHECK(hello->supported_roles.size() == 2);
    REQUIRE(hello->player_support.has_value());
    CHECK(hello->player_support->supported_formats == sample_hello().player_support->supported_formats);
    CHECK(hello->player_support->buffer_capacity == 1048576);
    REQUIRE(hello->pair_methods.size() == 2);
    CHECK(hello->pair_methods[0].method == m::PairMethod::kPairingPsk);
    CHECK(hello->pair_methods[0].locations == std::vector<m::SecretLocation>{m::SecretLocation::kDevice});
    CHECK(hello->pair_methods[1].method == m::PairMethod::kDynamicCode);
    CHECK(hello->pair_methods[1].formats == std::vector<m::CodeFormat>{m::CodeFormat::kDigits});
    CHECK_FALSE(hello->unpaired_access);
}

TEST_CASE("messages: client/hello's pair methods follow pairing.md's rules for the unknown",
          "[sendspin][messages]") {
    const auto read = [](std::string_view methods) {
        const Parsed parsed(std::string(R"({"type":"client/hello","payload":{"name":"x","supported_roles":[],)"
                                         R"("unpaired_access":{"enabled":false},"supported_pair_methods":)") +
                            std::string(methods) + "}}");
        return m::read_client_hello(parsed.payload());
    };

    SECTION("an unknown method is ignored") {
        const auto hello = read(R"({"pairing_psk":{},"telepathy":{"strength":9}})");
        REQUIRE(hello.has_value());
        REQUIRE(hello->pair_methods.size() == 1);
        CHECK(hello->pair_methods[0].method == m::PairMethod::kPairingPsk);
    }
    SECTION("a dynamic code with no recognised format counts as unrecognised") {
        const auto hello = read(R"({"pairing_psk":{},"dynamic_pairing_code":{"out_channels":["display"],"formats":["hologram"]}})");
        REQUIRE(hello.has_value());
        CHECK(hello->pair_methods.size() == 1);
    }
    SECTION("unknown formats and channels are dropped from a usable descriptor") {
        const auto hello = read(
            R"({"dynamic_pairing_code":{"out_channels":["smell","speaker"],"formats":["qr_code","hologram"]}})");
        REQUIRE(hello.has_value());
        REQUIRE(hello->pair_methods.size() == 1);
        CHECK(hello->pair_methods[0].out_channels == std::vector<m::OutChannel>{m::OutChannel::kSpeaker});
        CHECK(hello->pair_methods[0].formats == std::vector<m::CodeFormat>{m::CodeFormat::kQrCode});
    }
    SECTION("a static code beside a dynamic one is read too") {
        const auto hello = read(
            R"({"static_pairing_code":{},"dynamic_pairing_code":{"out_channels":["display"],"formats":["digits"]}})");
        REQUIRE(hello.has_value());
        REQUIRE(hello->pair_methods.size() == 2);
        const auto offered = [&](m::PairMethod method) {
            return std::ranges::count(hello->pair_methods, method, &m::PairMethodDescriptor::method);
        };
        CHECK(offered(m::PairMethod::kDynamicCode) == 1);
        CHECK(offered(m::PairMethod::kStaticCode) == 1);
    }
    SECTION("the array form is not the specification's") {
        CHECK_FALSE(read(R"([{"method":"pairing_psk"}])").has_value());
    }
}

TEST_CASE("messages: client/hello refusals", "[sendspin][messages]") {
    const auto read = [](std::string_view payload) {
        const Parsed parsed(std::string(R"({"type":"client/hello","payload":)") + std::string(payload) + "}");
        return m::read_client_hello(parsed.payload());
    };
    const std::string_view base = R"("supported_pair_methods":{},"unpaired_access":{"enabled":false})";
    CHECK(read(std::string(R"({"name":"x","supported_roles":[],)") + std::string(base) + "}"));
    CHECK_FALSE(read(std::string(R"({"supported_roles":[],)") + std::string(base) + "}"));
    CHECK_FALSE(read(std::string(R"({"name":"x","supported_roles":"player@v1",)") + std::string(base) + "}"));
    CHECK_FALSE(read(R"({"name":"x","supported_roles":[],"supported_pair_methods":{}})"));
    // A support object whose format lacks a field is malformed; one with an unknown codec
    // only loses that entry.
    CHECK_FALSE(read(std::string(R"({"name":"x","supported_roles":["player@v1"],"player@v1_support":)"
                                 R"({"supported_formats":[{"codec":"pcm","channels":2,"sample_rate":48000}],"buffer_capacity":1},)") +
                         std::string(base) + "}"));
    const auto unknown_codec = read(
        std::string(R"({"name":"x","supported_roles":["player@v1"],"player@v1_support":)"
                    R"({"supported_formats":[{"codec":"mp3","channels":2,"sample_rate":48000,"bit_depth":16},)"
                    R"({"codec":"pcm","channels":2,"sample_rate":48000,"bit_depth":16}],"buffer_capacity":1},)") +
            std::string(base) + "}");
    REQUIRE(unknown_codec.has_value());
    CHECK(unknown_codec->player_support->supported_formats.size() == 1);
}

TEST_CASE("messages: server/activate", "[sendspin][messages]") {
    SECTION("playback with roles") {
        const m::Activate activate{.activities = {m::Activity::kPlayback},
                                   .active_roles = std::vector<std::string>{"player@v1"},
                                   .pairing = std::nullopt};
        const std::string text = m::write_activate(activate);
        CHECK(text == R"({"type":"server/activate","payload":{"activities":["playback"],"active_roles":["player@v1"]}})");
        const auto read = m::read_activate(Parsed(text).payload());
        REQUIRE(read.has_value());
        CHECK(read->activities == std::vector<m::Activity>{m::Activity::kPlayback});
        CHECK(read->active_roles == std::vector<std::string>{"player@v1"});
        CHECK_FALSE(read->pairing.has_value());
    }
    SECTION("a pairing object") {
        const m::Activate activate{
            .activities = {m::Activity::kPairing},
            .active_roles = std::vector<std::string>{},
            .pairing = m::PairingActivation{.method = m::PairMethod::kDynamicCode,
                                            .format = m::CodeFormat::kQrCode},
        };
        const std::string text = m::write_activate(activate);
        CHECK(text ==
              R"({"type":"server/activate","payload":{"activities":["pairing"],"active_roles":[],)"
              R"("pairing":{"method":"dynamic_pairing_code","format":"qr_code"}}})");
        const auto read = m::read_activate(Parsed(text).payload());
        REQUIRE(read.has_value());
        REQUIRE(read->pairing.has_value());
        CHECK(read->pairing->method == m::PairMethod::kDynamicCode);
        CHECK(read->pairing->format == m::CodeFormat::kQrCode);
    }
    SECTION("what a client must be able to answer") {
        const auto read = [](std::string_view payload) {
            return m::read_activate(
                Parsed(std::string(R"({"type":"server/activate","payload":)") + std::string(payload) + "}").payload());
        };
        CHECK_FALSE(read(R"({"activities":["management"]})").has_value());
        CHECK_FALSE(read(R"({"activities":["playback","playback"]})").has_value());
        CHECK_FALSE(read(R"({"activities":["pairing"]})").has_value());
        CHECK_FALSE(read(R"({"activities":"playback"})").has_value());
        // A pairing object without the pairing activity is ignored.
        const auto ignored = read(R"({"activities":[],"pairing":{"method":"pairing_psk"}})");
        REQUIRE(ignored.has_value());
        CHECK_FALSE(ignored->pairing.has_value());
    }
}

TEST_CASE("messages: client/time and server/time", "[sendspin][messages]") {
    const std::string client = m::write_client_time({.client_transmitted = -5});
    CHECK(client == R"({"type":"client/time","payload":{"client_transmitted":-5}})");
    CHECK(m::read_client_time(Parsed(client).payload())->client_transmitted == -5);

    const std::string server = m::write_server_time(
        {.client_transmitted = 1, .server_received = 9007199254740993, .server_transmitted = 3});
    CHECK(server ==
          R"({"type":"server/time","payload":{"client_transmitted":1,"server_received":9007199254740993,"server_transmitted":3}})");
    const auto time = m::read_server_time(Parsed(server).payload());
    REQUIRE(time.has_value());
    CHECK(time->server_received == 9007199254740993);
    CHECK_FALSE(m::read_server_time(
        Parsed(R"({"type":"server/time","payload":{"client_transmitted":1,"server_received":2}})").payload()));
    CHECK_FALSE(m::read_client_time(Parsed(R"({"type":"client/time","payload":{"client_transmitted":1.5}})").payload()));
}

TEST_CASE("messages: client/state's player object", "[sendspin][messages]") {
    const m::ClientState state{
        .available = true,
        .player = m::PlayerState{.volume = 40,
                                 .muted = false,
                                 .output_delay_ms = 120,
                                 .required_lead_time_ms = 45000,
                                 .min_buffer_ms = 250,
                                 .supported_commands = std::vector<m::PlayerCommand>{
                                     m::PlayerCommand::kVolume, m::PlayerCommand::kMute,
                                     m::PlayerCommand::kSetOutputDelay},
                                 .format = m::AudioFormat{.codec = m::Codec::kFlac,
                                                          .channels = 2,
                                                          .sample_rate = 48000,
                                                          .bit_depth = 24}},
        .iclforge = std::nullopt,
    };

    SECTION("round trip") {
        const std::string text = m::write_client_state(state);
        CHECK(text ==
              R"({"type":"client/state","payload":{"available":true,"player":{"volume":40,"muted":false,)"
              R"("output_delay_ms":120,"required_lead_time_ms":45000,"min_buffer_ms":250,)"
              R"("supported_commands":["volume","mute","set_output_delay"],)"
              R"("format":{"codec":"flac","channels":2,"sample_rate":48000,"bit_depth":24}}}})");
        const auto read = m::read_client_state(Parsed(text).payload());
        REQUIRE(read.has_value());
        CHECK(read->available);
        REQUIRE(read->player.has_value());
        CHECK(read->player->output_delay_ms == 120);
        CHECK(read->player->required_lead_time_ms == 45000);
        CHECK(read->player->supported_commands.size() == 3);
        CHECK(read->player->format == state.player->format);
    }
    SECTION("refusals") {
        const auto read = [](std::string_view payload) {
            return m::read_client_state(
                Parsed(std::string(R"({"type":"client/state","payload":)") + std::string(payload) + "}").payload());
        };
        CHECK(read(R"({"available":false})").has_value());
        CHECK_FALSE(read(R"({})").has_value());
        CHECK_FALSE(read(R"({"available":true,"player":{"volume":101,"output_delay_ms":0,"required_lead_time_ms":0,"min_buffer_ms":0,"supported_commands":[]}})"));
        CHECK_FALSE(read(R"({"available":true,"player":{"output_delay_ms":5001,"required_lead_time_ms":0,"min_buffer_ms":0,"supported_commands":[]}})"));
        CHECK_FALSE(read(R"({"available":true,"player":{"output_delay_ms":0,"min_buffer_ms":0,"supported_commands":[]}})"));
        // output_delay_ms is required.
        CHECK_FALSE(read(R"({"available":true,"player":{"static_delay_ms":0,"required_lead_time_ms":0,"min_buffer_ms":0,"supported_commands":[]}})"));
    }
}

TEST_CASE("messages: server/command's player object", "[sendspin][messages]") {
    const auto round_trip = [](const m::PlayerCommandMessage& player, std::string_view expected) {
        const std::string text = m::write_server_command(
            {.player = player, .iclforge = std::nullopt, .iclforge_refused = std::nullopt});
        CHECK(text == expected);
        const auto read = m::read_server_command(Parsed(text).payload());
        REQUIRE(read.has_value());
        REQUIRE(read->player.has_value());
        CHECK(read->player->command == player.command);
        return *read->player;
    };
    CHECK(round_trip({.command = m::PlayerCommand::kVolume, .volume = 70, .mute = false, .output_delay_ms = 0},
                     R"({"type":"server/command","payload":{"player":{"command":"volume","volume":70}}})")
              .volume == 70);
    CHECK(round_trip({.command = m::PlayerCommand::kMute, .volume = 0, .mute = true, .output_delay_ms = 0},
                     R"({"type":"server/command","payload":{"player":{"command":"mute","mute":true}}})")
              .mute);
    CHECK(round_trip({.command = m::PlayerCommand::kSetOutputDelay, .volume = 0, .mute = false, .output_delay_ms = 80},
                     R"({"type":"server/command","payload":{"player":{"command":"set_output_delay","output_delay_ms":80}}})")
              .output_delay_ms == 80);

    const auto read = [](std::string_view payload) {
        return m::read_server_command(
            Parsed(std::string(R"({"type":"server/command","payload":)") + std::string(payload) + "}").payload());
    };
    CHECK(read(R"({})").has_value());
    CHECK_FALSE(read(R"({"player":{"command":"volume"}})").has_value());
    CHECK_FALSE(read(R"({"player":{"command":"volume","volume":-1}})").has_value());
    // A command it does not know is no command, and no error.
    const auto unknown = read(R"({"player":{"command":"louder"}})");
    REQUIRE(unknown.has_value());
    CHECK_FALSE(unknown->player.has_value());
}

TEST_CASE("messages: stream/start, stream/clear and stream/end", "[sendspin][messages]") {
    const std::vector<std::uint8_t> header = flac_header(48000, 16);
    const m::StreamStart start{
        .server_transmitted = 123456789,
        .player = m::PlayerStream{.format = {.codec = m::Codec::kFlac, .channels = 2, .sample_rate = 48000, .bit_depth = 16},
                                  .codec_header = header},
        .iclforge = std::nullopt,
    };
    const std::string text = m::write_stream_start(start);
    CHECK(text ==
          R"({"type":"stream/start","payload":{"server_transmitted":123456789,"player":{"codec":"flac",)"
          R"("sample_rate":48000,"channels":2,"bit_depth":16,"codec_header":")" + iclforge::sendspin::base64::encode(header) + R"("}}})");
    const auto read = m::read_stream_start(Parsed(text).payload());
    REQUIRE(read.has_value());
    CHECK(read->server_transmitted == 123456789);
    REQUIRE(read->player.has_value());
    CHECK(read->player->codec_header == header);

    const auto start_read = [](std::string_view payload) {
        return m::read_stream_start(
            Parsed(std::string(R"({"type":"stream/start","payload":)") + std::string(payload) + "}").payload());
    };
    CHECK_FALSE(start_read(R"({"player":{"codec":"pcm","sample_rate":48000,"channels":2,"bit_depth":16}})"));
    CHECK_FALSE(start_read(R"({"server_transmitted":1,"player":{"codec":"mp3","sample_rate":48000,"channels":2,"bit_depth":16}})"));
    CHECK_FALSE(start_read(R"({"server_transmitted":1,"player":{"codec":"flac","sample_rate":48000,"channels":2,"bit_depth":16,"codec_header":"ZkxhQw"}})"));
    CHECK(start_read(R"({"server_transmitted":1})").has_value());

    const std::string clear = m::write_stream_clear(
        {.server_transmitted = 5, .from_timestamp = std::nullopt, .roles = std::vector<std::string>{"player"}});
    CHECK(clear == R"({"type":"stream/clear","payload":{"server_transmitted":5,"roles":["player"]}})");
    const auto whole = m::read_stream_clear(Parsed(clear).payload());
    REQUIRE(whole.has_value());
    CHECK(whole->roles == std::vector<std::string>{"player"});
    CHECK_FALSE(whole->from_timestamp.has_value());
    const auto part = m::read_stream_clear(Parsed(m::write_stream_clear({.server_transmitted = 5,
                                                                          .from_timestamp = 900,
                                                                          .roles = std::vector<std::string>{"player"}}))
                                               .payload());
    REQUIRE(part.has_value());
    CHECK(part->from_timestamp == 900);
    CHECK_FALSE(m::read_stream_clear(Parsed(R"({"type":"stream/clear","payload":{}})").payload()));

    CHECK(m::write_stream_end({.roles = std::nullopt}) == R"({"type":"stream/end","payload":{}})");
    // A key the message does not define is ignored.
    const auto end = m::read_stream_end(
        Parsed(R"({"type":"stream/end","payload":{"server_transmitted":7,"roles":["player","_iclforge_player"]}})")
            .payload());
    REQUIRE(end.has_value());
    CHECK(end->roles == std::vector<std::string>{"player", "_iclforge_player"});
}

TEST_CASE("messages: the extension role's objects in the messages that carry them", "[sendspin][messages][iclforge]") {
    namespace ac = iclforge::sendspin::player;

    // client/hello carries the support object; one the reader refuses leaves the
    // hello standing without it.
    m::ClientHello hello = sample_hello();
    ac::Support support;
    support.data_types = {ac::DataType::kEac3};
    support.sample_rates = {48000};
    support.outputs.count = 2;
    support.outputs.bit_depth = 32;
    support.outputs.bit_depths = {32};
    support.management.trim_db = {-12.0, 12.0};
    support.management.max_delay_ms = 20.0;
    support.management.crossover_hz = {40.0, 250.0};
    support.decoder_settings = {"mode"};
    support.buffer_capacity = 262144;
    hello.iclforge_support = support;
    const std::string hello_text = m::write_client_hello(hello);
    CHECK(hello_text.find(R"("_iclforge_player@v1_support":{"data_types":["eac3"],"sample_rates":[48000],)") !=
          std::string::npos);
    const auto hello_read = m::read_client_hello(Parsed(hello_text).payload());
    REQUIRE(hello_read.has_value());
    REQUIRE(hello_read->iclforge_support.has_value());
    CHECK(hello_read->iclforge_support->buffer_capacity == 262144);
    CHECK(hello_read->player_support.has_value());
    const auto without = m::read_client_hello(
        Parsed(
            R"({"type":"client/hello","payload":{"name":"x","supported_roles":["_iclforge_player@v1"],)"
            R"("_iclforge_player@v1_support":{"data_types":["mpegh"]},"supported_pair_methods":{},)"
            R"("unpaired_access":{"enabled":false}}})")
            .payload());
    REQUIRE(without.has_value());
    CHECK_FALSE(without->iclforge_support.has_value());

    // client/state
    m::ClientState state;
    state.available = true;
    ac::State extension;
    extension.output_delay_ms = 10;
    extension.required_lead_time_ms = 300;
    extension.min_buffer_ms = 150;
    extension.supported_commands = {ac::Command::kSettings};
    extension.settings_revision = 2;
    state.iclforge = extension;
    const std::string state_text = m::write_client_state(state);
    CHECK(state_text ==
          R"({"type":"client/state","payload":{"available":true,"_iclforge_player":{"output_delay_ms":10,)"
          R"("required_lead_time_ms":300,"min_buffer_ms":150,"supported_commands":["settings"],"settings_revision":2,)"
          R"("counters":{"bursts_played":0,"underruns":0,"late_chunks":0,"dropped_chunks":0,"invalid_chunks":0}}}})");
    const auto state_read = m::read_client_state(Parsed(state_text).payload());
    REQUIRE(state_read.has_value());
    REQUIRE(state_read->iclforge.has_value());
    CHECK(state_read->iclforge->settings_revision == 2);
    CHECK_FALSE(state_read->player.has_value());
    CHECK_FALSE(m::read_client_state(
        Parsed(R"({"type":"client/state","payload":{"available":true,"_iclforge_player":{}}})").payload()));

    // server/command, where a refused settings object leaves the message standing with the
    // revision it named.
    m::ServerCommand command;
    ac::CommandMessage settings;
    settings.command = ac::Command::kSettings;
    settings.settings.revision = 5;
    settings.settings.layout = "2.0";
    command.iclforge = settings;
    const std::string command_text = m::write_server_command(command);
    CHECK(command_text == R"({"type":"server/command","payload":{"_iclforge_player":{"command":"settings",)"
                          R"("settings":{"revision":5,"layout":"2.0","decoder":{}}}}})");
    const auto command_read = m::read_server_command(Parsed(command_text).payload());
    REQUIRE(command_read.has_value());
    REQUIRE(command_read->iclforge.has_value());
    CHECK(command_read->iclforge->settings.layout == "2.0");
    CHECK_FALSE(command_read->iclforge_refused.has_value());
    const auto refused = m::read_server_command(
        Parsed(R"({"type":"server/command","payload":{"_iclforge_player":{"command":"settings",)"
               R"("settings":{"revision":6,"decoder":{"drc_cut":2}}}}})")
            .payload());
    REQUIRE(refused.has_value());
    CHECK_FALSE(refused->iclforge.has_value());
    REQUIRE(refused->iclforge_refused.has_value());
    CHECK(refused->iclforge_refused->revision == 6);
    CHECK_FALSE(m::read_server_command(
        Parsed(R"({"type":"server/command","payload":{"_iclforge_player":{"command":"volume"}}})").payload()));

    // stream/start
    m::StreamStart start;
    start.server_transmitted = 42;
    start.iclforge = ac::StreamStart{.data_type = ac::DataType::kAc3, .sample_rate = 48000};
    const std::string start_text = m::write_stream_start(start);
    CHECK(start_text == R"({"type":"stream/start","payload":{"server_transmitted":42,)"
                        R"("_iclforge_player":{"data_type":"ac3","sample_rate":48000}}})");
    const auto start_read = m::read_stream_start(Parsed(start_text).payload());
    REQUIRE(start_read.has_value());
    REQUIRE(start_read->iclforge.has_value());
    CHECK(start_read->iclforge->data_type == ac::DataType::kAc3);
    CHECK_FALSE(start_read->player.has_value());
    CHECK_FALSE(m::read_stream_start(
        Parsed(R"({"type":"stream/start","payload":{"server_transmitted":1,)"
               R"("_iclforge_player":{"data_type":"mp3","sample_rate":48000}}})")
            .payload()));
}

TEST_CASE("messages: the client object and the command that renames the client", "[sendspin][messages]") {
    m::ClientState state;
    state.available = true;
    state.client = m::ClientObject{.supported_commands = {m::ClientLevelCommand::kSetName}, .name = "Kitchen"};
    const std::string state_text = m::write_client_state(state);
    CHECK(state_text == R"({"type":"client/state","payload":{"available":true,)"
                        R"("client":{"supported_commands":["set_name"],"name":"Kitchen"}}})");
    const auto read = m::read_client_state(Parsed(state_text).payload());
    REQUIRE(read.has_value());
    CHECK(read->client == state.client);
    const auto client_state = [](const std::string& object) {
        return m::read_client_state(
            Parsed(R"({"type":"client/state","payload":{"available":true,"client":)" + object + "}}").payload());
    };
    // Commands it does not know are left out, and both fields are required.
    const auto unknown = client_state(R"({"supported_commands":["reboot"],"name":"Kitchen"})");
    REQUIRE(unknown.has_value());
    CHECK(unknown->client->supported_commands.empty());
    CHECK_FALSE(client_state(R"({"supported_commands":["set_name"]})").has_value());
    CHECK_FALSE(client_state(R"({"name":"Kitchen"})").has_value());
    CHECK_FALSE(client_state(R"("Kitchen")").has_value());

    m::ServerCommand command;
    command.client = m::ClientLevelCommandMessage{.command = m::ClientLevelCommand::kSetName,
                                                  .name = std::string(63, 'x') + "\u00e9"};
    // A name over 64 bytes is cut between characters.
    const std::string command_text = m::write_server_command(command);
    CHECK(command_text == R"({"type":"server/command","payload":{"client":{"command":"set_name","name":")" +
                              std::string(63, 'x') + "\"}}}");
    const auto command_read = m::read_server_command(Parsed(command_text).payload());
    REQUIRE(command_read.has_value());
    REQUIRE(command_read->client.has_value());
    CHECK(command_read->client->name == std::string(63, 'x'));
    const auto client_command = [](const std::string& object) {
        return m::read_server_command(
            Parsed(R"({"type":"server/command","payload":{"client":)" + object + "}}").payload());
    };
    REQUIRE(client_command(R"({"command":"reboot"})").has_value());
    CHECK_FALSE(client_command(R"({"command":"reboot"})")->client.has_value());
    CHECK_FALSE(client_command(R"({"command":"set_name"})").has_value());
    CHECK_FALSE(client_command(R"({"name":"Attic"})").has_value());
    CHECK_FALSE(client_command(R"({"command":"set_name","name":")" + std::string(65, 'n') + "\"}").has_value());
}

TEST_CASE("messages: server/state and client/command", "[sendspin][messages][roles]") {
    iclforge::sendspin::metadata::State metadata;
    metadata.timestamp = 12;
    metadata.title = "Blue in Green";
    m::ServerState state;
    state.metadata = metadata;
    iclforge::sendspin::color::State colours;
    colours.timestamp = 12;
    colours.accent = iclforge::sendspin::color::Rgb{.r = 1, .g = 2, .b = 3};
    state.color = colours;
    const std::string text = m::write_server_state(state);
    CHECK(text == R"({"type":"server/state","payload":{"metadata":{"timestamp":12,"title":"Blue in Green"},)"
                  R"("color":{"timestamp":12,"accent":[1,2,3]}}})");
    const auto read = m::read_server_state(Parsed(text).payload());
    REQUIRE(read.has_value());
    CHECK(read->metadata == metadata);
    CHECK_FALSE(read->controller.has_value());
    CHECK(read->color == colours);
    // Each object is the role's whole state, so a null is malformed, for the object as for a field.
    CHECK_FALSE(m::read_server_state(Parsed(R"({"type":"server/state","payload":{"metadata":null}})").payload()));
    CHECK_FALSE(m::read_server_state(
        Parsed(R"({"type":"server/state","payload":{"metadata":{"timestamp":9,"artist":null}}})").payload()));
    // An object for a role that is not active is not read at all.
    const std::vector<std::string> roles{"color@v1"};
    const auto inactive =
        m::read_server_state(Parsed(R"({"type":"server/state","payload":{"metadata":7}})").payload(), m::RoleFilter(roles));
    REQUIRE(inactive.has_value());
    CHECK_FALSE(inactive->metadata.has_value());
    CHECK_FALSE(m::read_server_state(Parsed(R"({"type":"server/state","payload":{"color":{"accent":[1,2,3]}}})").payload()));

    m::ClientCommand command;
    command.controller = iclforge::sendspin::controller::CommandMessage{};
    command.controller->command = iclforge::sendspin::controller::Command::kSwitch;
    const std::string command_text = m::write_client_command(command);
    CHECK(command_text == R"({"type":"client/command","payload":{"controller":{"command":"switch"}}})");
    const auto command_read = m::read_client_command(Parsed(command_text).payload());
    REQUIRE(command_read.has_value());
    CHECK(command_read->controller == command.controller);
    // A command this side does not know is no command, and no error.
    const auto unknown =
        m::read_client_command(Parsed(R"({"type":"client/command","payload":{"controller":{"command":"louder"}}})").payload());
    REQUIRE(unknown.has_value());
    CHECK_FALSE(unknown->controller.has_value());

    // _iclforge_player@v1's request rides in the same message under the role's own key (D8), beside
    // a controller command or alone, and a malformed one is a malformed message.
    m::ClientCommand ask;
    ask.iclforge = iclforge::sendspin::player::Request{};
    ask.iclforge->decoder.karaoke_vocals = iclforge::sendspin::player::KaraokeVocals::kV1;
    const std::string ask_text = m::write_client_command(ask);
    CHECK(ask_text ==
          R"({"type":"client/command","payload":{"_iclforge_player":{"command":"decoder","decoder":{"karaoke_vocals":"v1"}}}})");
    const auto ask_read = m::read_client_command(Parsed(ask_text).payload());
    REQUIRE(ask_read.has_value());
    CHECK_FALSE(ask_read->controller.has_value());
    REQUIRE(ask_read->iclforge.has_value());
    CHECK(ask_read->iclforge->decoder.karaoke_vocals == iclforge::sendspin::player::KaraokeVocals::kV1);
    ask.controller = command.controller;
    const auto both = m::read_client_command(Parsed(m::write_client_command(ask)).payload());
    REQUIRE(both.has_value());
    CHECK(both->controller == command.controller);
    CHECK(both->iclforge.has_value());
    CHECK_FALSE(m::read_client_command(
        Parsed(R"({"type":"client/command","payload":{"_iclforge_player":{"command":"decoder","decoder":{}}}})").payload()));
}

TEST_CASE("messages: the source@v1 artwork@v1 and visualizer@v1 objects in the core messages", "[sendspin][messages][roles]") {
    namespace artwork = iclforge::sendspin::artwork;
    namespace visualizer = iclforge::sendspin::visualizer;
    namespace source = iclforge::sendspin::source;

    m::ClientHello hello = sample_hello();
    hello.supported_roles = {"source@v1", "visualizer@v1"};
    hello.player_support.reset();
    hello.visualizer_support = visualizer::Support{.buffer_capacity = 8192};
    const std::string hello_text = m::write_client_hello(hello);
    CHECK(hello_text.find(R"("visualizer@v1_support":{"buffer_capacity":8192},)") !=
          std::string::npos);
    const auto hello_read = m::read_client_hello(Parsed(hello_text).payload());
    REQUIRE(hello_read.has_value());
    REQUIRE(hello_read->visualizer_support.has_value());
    CHECK(hello_read->visualizer_support->buffer_capacity == 8192);

    m::ClientState state;
    state.available = true;
    state.source = source::State{.signal = source::Signal::kPresent};
    state.artwork = artwork::Channels{};
    state.artwork->channels = {{.source = artwork::Source::kAlbum, .format = artwork::Format::kPng, .width = 64, .height = 64}};
    state.visualizer = visualizer::State{};
    state.visualizer->types = {visualizer::Type::kPeak};
    state.visualizer->rate_max = 10;
    const std::string state_text = m::write_client_state(state);
    CHECK(state_text == R"({"type":"client/state","payload":{"available":true,"source":{"signal":"present"},)"
                        R"("artwork":{"channels":[{"source":"album","format":"png","width":64,"height":64}]},)"
                        R"("visualizer":{"types":["peak"],"rate_max":10}}})");
    const auto state_read = m::read_client_state(Parsed(state_text).payload());
    REQUIRE(state_read.has_value());
    CHECK(state_read->artwork == state.artwork);
    CHECK(state_read->visualizer == state.visualizer);
    REQUIRE(state_read->source.has_value());
    CHECK(state_read->source->signal == source::Signal::kPresent);
    CHECK_FALSE(m::read_client_state(
        Parsed(R"({"type":"client/state","payload":{"available":true,"visualizer":{"types":["spectrum"],"rate_max":10}}})").payload()));

    m::ServerCommand command;
    command.source = source::CommandMessage{.command = source::Command::kStart, .unsupported_format = {}};
    const std::string command_text = m::write_server_command(command);
    CHECK(command_text == R"({"type":"server/command","payload":{"source":{"command":"start"}}})");
    const auto command_read = m::read_server_command(Parsed(command_text).payload());
    REQUIRE(command_read.has_value());
    REQUIRE(command_read->source.has_value());
    CHECK(command_read->source->command == source::Command::kStart);

    m::StreamStart start;
    start.server_transmitted = 3;
    start.artwork = state.artwork;
    start.visualizer = visualizer::StreamStart{};
    start.visualizer->types = {visualizer::Type::kPeak};
    start.visualizer->rate_max = 10;
    const std::string start_text = m::write_stream_start(start);
    CHECK(start_text == R"({"type":"stream/start","payload":{"server_transmitted":3,)"
                        R"("artwork":{"channels":[{"source":"album","format":"png","width":64,"height":64}]},)"
                        R"("visualizer":{"types":["peak"],"rate_max":10}}})");
    const auto start_read = m::read_stream_start(Parsed(start_text).payload());
    REQUIRE(start_read.has_value());
    CHECK(start_read->artwork == start.artwork);
    CHECK(start_read->visualizer == start.visualizer);

    const std::vector<std::uint8_t> header = flac_header(44100, 24);
    const std::string client_start = m::write_client_stream_start(
        {.format = {.codec = m::Codec::kFlac, .channels = 2, .sample_rate = 44100, .bit_depth = 24}, .codec_header = header});
    CHECK(client_start == R"({"type":"client-stream/start","payload":{"source":{"codec":"flac","channels":2,)"
                          R"("sample_rate":44100,"bit_depth":24,"codec_header":")" + iclforge::sendspin::base64::encode(header) + R"("}}})");
    const auto client_read = m::read_client_stream_start(Parsed(client_start).payload());
    REQUIRE(client_read.has_value());
    REQUIRE(client_read->has_value());
    CHECK((*client_read)->format.sample_rate == 44100);
    CHECK((*client_read)->codec_header == header);
    // One with no source object starts nothing here.
    const auto other = m::read_client_stream_start(Parsed(R"({"type":"client-stream/start","payload":{}})").payload());
    REQUIRE(other.has_value());
    CHECK_FALSE(other->has_value());
    CHECK(m::write_client_stream_end() == R"({"type":"client-stream/end","payload":{"roles":["source"]}})");
    const auto ends = [](const std::string& payload) {
        return m::read_client_stream_end(Parsed(R"({"type":"client-stream/end","payload":)" + payload + "}").payload());
    };
    CHECK(ends("{}")->source);
    CHECK(ends(R"({"roles":["source"]})")->source);
    CHECK_FALSE(ends(R"({"roles":["_other"]})")->source);
    CHECK_FALSE(ends(R"({"roles":[]})").has_value());
}

TEST_CASE("messages: group/update", "[sendspin][messages]") {
    const std::string text = m::write_group_update(
        {.playback_state = m::PlaybackState::kPlaying, .group_id = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8", .group_name = "Downstairs"});
    CHECK(text ==
          R"({"type":"group/update","payload":{"playback_state":"playing","group_id":"AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8","group_name":"Downstairs"}})");
    CHECK(m::read_group_update(Parsed(text).payload()).has_value());

    // Every field is required, only two states exist, and an ID is 32 bytes in base64url.
    CHECK_FALSE(m::read_group_update(
        Parsed(R"({"type":"group/update","payload":{"playback_state":"playing","group_id":"g1","group_name":"n"}})")
            .payload()));
    CHECK_FALSE(m::read_group_update(Parsed(R"({"type":"group/update","payload":{"group_id":"AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8"}})").payload()));
    CHECK_FALSE(m::read_group_update(
        Parsed(R"({"type":"group/update","payload":{"playback_state":"paused","group_id":"AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8","group_name":"n"}})")
            .payload()));
}

TEST_CASE("messages: client/goodbye, client/leave and server/unpair", "[sendspin][messages]") {
    for (const m::GoodbyeReason reason :
         {m::GoodbyeReason::kAnotherServer, m::GoodbyeReason::kShutdown, m::GoodbyeReason::kRestart,
          m::GoodbyeReason::kUserRequest, m::GoodbyeReason::kUnauthorized, m::GoodbyeReason::kPairingRequired,
          m::GoodbyeReason::kConcurrentAttempt, m::GoodbyeReason::kUnpaired}) {
        const auto read = m::read_client_goodbye(Parsed(m::write_client_goodbye(reason)).payload());
        REQUIRE(read.has_value());
        CHECK(*read == reason);
    }
    CHECK(m::write_client_goodbye(m::GoodbyeReason::kConcurrentAttempt) ==
          R"({"type":"client/goodbye","payload":{"reason":"concurrent_attempt"}})");
    CHECK(m::read_client_goodbye(Parsed(R"({"type":"client/goodbye","payload":{"reason":"bored"}})").payload()) ==
          m::GoodbyeReason::kUnrecognized);
    CHECK_FALSE(m::read_client_goodbye(Parsed(R"({"type":"client/goodbye","payload":{}})").payload()).has_value());
    CHECK(m::write_client_leave() == R"({"type":"client/leave","payload":{}})");
    CHECK(m::write_server_unpair() == R"({"type":"server/unpair","payload":{}})");
}
