#pragma once

#include <atomic>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>

#include "iclforge/lyrics/lyrics.hpp"

// An item's lyrics where they are inside its file: a text track of a Matroska or an MP4 file. A
// lyrics file beside the item (lyrics::find_lyrics_file) goes before these, because it is what a
// person put there, and what the timing window writes.

namespace iclforge::inline v1::hearth {

// The lyrics of the first text track in `path` that has some, or nothing: for a file of another
// kind, a file without such a track, and one whose text cannot be read. `stop`, when set by another
// thread, ends the reading with nothing.
[[nodiscard]] std::optional<lyrics::Lyrics> read_embedded_lyrics(
    const std::string& path, std::optional<std::int64_t> duration_ms = std::nullopt,
    const std::atomic<bool>* stop = nullptr);

// read_embedded_lyrics() on a thread of its own, for a caller that may not wait: the text of a long
// film is spread over the whole of its file. One reading at a time; a new one, or the end of this
// object, stops the one before.
class EmbeddedLyricsReader {
   public:
    EmbeddedLyricsReader() = default;
    ~EmbeddedLyricsReader() { cancel(); }
    EmbeddedLyricsReader(const EmbeddedLyricsReader&) = delete;
    EmbeddedLyricsReader& operator=(const EmbeddedLyricsReader&) = delete;

    void start(const std::string& path, std::optional<std::int64_t> duration_ms);
    void cancel();
    // Whether a reading was started and take() has not yet given its result.
    [[nodiscard]] bool reading() const { return worker_.joinable(); }
    // The result once it is there, and once only: the outer optional is "not yet", the inner one "the
    // file has none".
    [[nodiscard]] std::optional<std::optional<lyrics::Lyrics>> take();

   private:
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> done_{false};
    std::optional<lyrics::Lyrics> result_;
};

// Writes the item's lyrics, from beside it or from inside it, as `stream_path`'s own `.lrc`
// (lyrics::place_lyrics_beside), and returns its path. Nothing where the item has none that can be
// read, or they could not be written; an `.lrc` that is there already is left as it is and is the
// answer.
[[nodiscard]] std::optional<std::filesystem::path> place_item_lyrics(
    const std::string& item_path, const std::filesystem::path& stream_path,
    std::optional<std::int64_t> duration_ms = std::nullopt);

}  // namespace iclforge::hearth
