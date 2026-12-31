#pragma once

// What the panel knows of the song a server says is playing: the
// title, the artist, the album and its year, and where in the song it is. A server tells a client that
// lists metadata@v1 in server/state, whose every object is the whole state (roles/metadata/v1.md): a field
// left out is one the server does not know, whatever the last object said of it. Standard library only, so
// that the host tests it (libs/device/tests/test_title_card.cpp); the Sendspin types are turned into a
// TitleUpdate by the sink (firmware/hearth-sink/main/sendspin/player/sendspin.cpp).
//
// The strings keep their capacity (they are reserved to their limits when the store is made), so that
// applying an update, and the panel's five reads a second, allocate nothing from the heap a decoder
// leaves little of.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace iclforge::inline v1::nowview {

// One object of what is playing. A text left empty is not known.
struct TitleUpdate {
    struct Progress {
        std::int64_t position_ms = 0;
        // 0 for an unknown or unlimited duration.
        std::int64_t duration_ms = 0;
        // The speed times 1,000: 1,000 normal, 0 paused.
        std::int32_t speed = 1000;
    };

    // Server clock time the update takes effect at, microseconds: the time the progress is the position at.
    std::int64_t timestamp_us = 0;
    std::string_view title = {};
    std::string_view artist = {};
    std::string_view album = {};
    std::optional<std::int32_t> year = std::nullopt;
    std::optional<Progress> progress = std::nullopt;
};

class TitleStore {
   public:
    // What is kept of a longer text: a card draws a title in two rows and the others in one, and a server's
    // text is as long as it likes.
    static constexpr std::size_t kTitleBytes = 256;
    static constexpr std::size_t kArtistBytes = 160;
    static constexpr std::size_t kAlbumBytes = 160;

    struct Progress {
        // The position at `at_us` on the server's clock.
        std::int64_t at_us = 0;
        std::int64_t position_ms = 0;
        std::int64_t duration_ms = 0;
        std::int32_t speed = 1000;
    };

    TitleStore() {
        title_.reserve(kTitleBytes);
        artist_.reserve(kArtistBytes);
        album_.reserve(kAlbumBytes);
    }

    void apply(const TitleUpdate& update) {
        bool changed = put(title_, update.title, kTitleBytes);
        changed |= put(artist_, update.artist, kArtistBytes);
        changed |= put(album_, update.album, kAlbumBytes);
        if (year_ != update.year) {
            year_ = update.year;
            changed = true;
        }
        progress_.reset();
        if (update.progress) {
            progress_ = Progress{.at_us = update.timestamp_us,
                                 .position_ms = std::max<std::int64_t>(update.progress->position_ms, 0),
                                 .duration_ms = std::max<std::int64_t>(update.progress->duration_ms, 0),
                                 .speed = std::max<std::int32_t>(update.progress->speed, 0)};
        }
        if (changed) {
            ++revision_;
        }
    }

    void clear() {
        const bool had = !title_.empty() || !artist_.empty() || !album_.empty() || year_;
        title_.clear();
        artist_.clear();
        album_.clear();
        year_.reset();
        progress_.reset();
        if (had) {
            ++revision_;
        }
    }

    // A title card needs a title: an artist with none is not a card.
    [[nodiscard]] bool known() const { return !title_.empty(); }
    [[nodiscard]] const std::string& title() const { return title_; }
    [[nodiscard]] const std::string& artist() const { return artist_; }
    [[nodiscard]] const std::string& album() const { return album_; }
    [[nodiscard]] std::optional<std::int32_t> year() const { return year_; }
    [[nodiscard]] const std::optional<Progress>& progress() const { return progress_; }
    // Bumped whenever a text or the year changed, so that a reader copies the strings only then.
    [[nodiscard]] std::uint32_t revision() const { return revision_; }

    // Where the song is at `server_now_us` on the server's clock, by the role's calculation
    // (metadata::position_ms): the position advanced at the speed, held between nought and the duration
    // when there is one. Nothing without a progress.
    [[nodiscard]] std::optional<std::int64_t> position_ms(std::int64_t server_now_us) const {
        if (!progress_) {
            return std::nullopt;
        }
        const double moved = static_cast<double>(server_now_us - progress_->at_us) *
                             static_cast<double>(progress_->speed) / 1'000'000.0;
        const double calculated = static_cast<double>(progress_->position_ms) + moved;
        const double upper = progress_->duration_ms > 0 ? static_cast<double>(progress_->duration_ms) : 9.0e18;
        return static_cast<std::int64_t>(std::clamp(calculated, 0.0, upper));
    }

    // The song's length, when the server says one.
    [[nodiscard]] std::optional<std::int64_t> length_ms() const {
        if (progress_ && progress_->duration_ms > 0) {
            return progress_->duration_ms;
        }
        return std::nullopt;
    }

   private:
    // `from` cut to `limit` bytes without cutting a UTF-8 sequence in two (the screen's fonts draw a
    // half of one as a box).
    [[nodiscard]] static std::string_view cut(std::string_view from, std::size_t limit) {
        if (from.size() <= limit) {
            return from;
        }
        std::size_t end = limit;
        while (end > 0 && (static_cast<unsigned char>(from[end]) & 0xC0U) == 0x80U) {
            --end;
        }
        return from.substr(0, end);
    }

    // Whether `to` changed.
    [[nodiscard]] static bool put(std::string& to, std::string_view value, std::size_t limit) {
        const std::string_view kept = cut(value, limit);
        if (to == kept) {
            return false;
        }
        to.assign(kept.data(), kept.size());
        return true;
    }

    std::string title_;
    std::string artist_;
    std::string album_;
    std::optional<std::int32_t> year_;
    std::optional<Progress> progress_;
    std::uint32_t revision_ = 0;
};

}  // namespace iclforge::nowview
