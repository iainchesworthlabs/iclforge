#include "hearth_player.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <fmt/format.h>

#include "iclforge/render/layout.hpp"
#include "platform/computer.hpp"

namespace iclforge::hearth::player {

std::expected<std::unique_ptr<Player>, std::string> Player::start(PlayerOptions options, PlayerLog& log,
                                                                  DeviceFactory device) {
    if (options.name.empty()) {
        options.name = default_player_name();
    }
    if (options.layout == "auto") {
        options.layout = sink::device_layout(options.device);
    }
    const std::optional<render::OutputLayout> layout = render::OutputLayout::parse(options.layout);
    if (!layout) {
        return std::unexpected("\"" + options.layout + "\" is not a speaker layout");
    }
    options.output_count = static_cast<std::int32_t>(layout->slots());
    options.pcm_channels = sink::pcm_widths(*layout);
    auto outputs = std::make_unique<sink::PlayingOutputs>(sink::PlayingOutputs::Settings{
        .device = device ? std::move(device) : sink::device_factory(options.device),
        .layout = *layout,
        .gain = static_cast<float>(std::pow(10.0, options.gain_db / 20.0))});
    std::unique_ptr<Player> player(new Player(std::move(outputs)));
    auto core = sink::Sink::start(std::move(static_cast<sink::Options&>(options)), *player->outputs_, log);
    if (!core) {
        return std::unexpected(std::move(core.error()));
    }
    player->core_ = std::move(*core);
    return player;
}

Player::Player(std::unique_ptr<sink::PlayingOutputs> outputs) : outputs_(std::move(outputs)) {}
Player::~Player() = default;

std::uint16_t Player::port() const { return core_->port(); }
std::string Player::client_id() const { return core_->client_id(); }
std::string Player::pairing_token() const { return core_->pairing_token(); }
void Player::open_window() { core_->open_window(); }
void Player::reset_rounds() { core_->reset_rounds(); }
void Player::cancel_pairing() { core_->cancel_pairing(); }
sink::Sink::Totals Player::totals() const { return core_->totals(); }
PlayerStatus Player::status() const { return outputs_->status(); }
std::string Player::layout() const {
    return std::string(outputs_->layout().text());
}
sink::LyricFrame Player::lyric_frame() const {
    return core_->lyric_frame(0, sink::kScreenStageOptions);
}

std::string Player::status_line() const {
    const PlayerStatus s = status();
    return fmt::format("{} {} ch={} objects={}{} bursts_pending={}f underruns={} invalid={} sync={:+.1f}ms worst={:+.1f}ms "
                       "corrected={}",
                       s.state, s.codec.empty() ? "-" : s.codec, s.channels, s.objects,
                       s.objects > 0 ? (s.objects_placed ? " placed" : " not-placed") : "", s.play.pending_frames,
                       s.play.underruns, s.invalid, static_cast<double>(s.play.sync_error_us) / 1000.0,
                       static_cast<double>(s.play.worst_sync_error_us) / 1000.0, s.play.corrected);
}

std::string default_player_name() {
    std::string host = platform::computer_name();
    if (host.empty()) {
        host = "pc";
    }
    std::ranges::transform(host, host.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return "hearth-pc-" + host;
}

std::filesystem::path default_state_directory() {
    return platform::data_directory() / "hearth-player";
}

}  // namespace iclforge::hearth::player
