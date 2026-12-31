#include "item_lyrics.hpp"

#include <array>
#include <cstddef>
#include <fstream>
#include <ios>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

#include "iclforge/containers/matroska/text.hpp"
#include "iclforge/containers/mp4/text.hpp"
#include "iclforge/lyrics/cues.hpp"
#include "iclforge/lyrics/timing.hpp"

namespace iclforge::inline v1::hearth {

namespace {

[[nodiscard]] std::string text_of(std::span<const std::byte> bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

}  // namespace

std::optional<lyrics::Lyrics> read_embedded_lyrics(const std::string& path,
                                                   std::optional<std::int64_t> duration_ms,
                                                   const std::atomic<bool>* stop) {
    std::ifstream in(std::filesystem::path{path}, std::ios::binary);
    std::error_code error;
    const std::uint64_t size = std::filesystem::file_size(std::filesystem::path{path}, error);
    if (!in || error) {
        return std::nullopt;
    }
    const auto stopped = [stop] {
        return stop != nullptr && stop->load(std::memory_order_relaxed);
    };
    const containers::ReadAt read = [&](std::uint64_t offset,
                                        std::span<std::byte> out) -> std::size_t {
        if (stopped()) {
            return 0;
        }
        in.clear();
        in.seekg(static_cast<std::streamoff>(offset));
        in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
        return static_cast<std::size_t>(in.gcount());
    };
    // The kind of file is told by its first bytes, as the loader tells it: EBML's magic, or a box
    // whose type is 'ftyp'.
    std::array<std::byte, 8> head{};
    if (read(0, head) != head.size()) {
        return std::nullopt;
    }
    std::vector<containers::TextTrack> tracks;
    if (text_of(std::span(head).first(4)) == "\x1A\x45\xDF\xA3") {
        tracks = containers::matroska::read_text_tracks(read, size);
    } else if (text_of(std::span(head).subspan(4)) == "ftyp") {
        tracks = containers::mp4::read_text_tracks(read, size);
    }
    if (stopped()) {
        return std::nullopt;
    }
    for (const containers::TextTrack& track : tracks) {
        if (!lyrics::reads_cues_of(track.codec) || track.cues.empty()) {
            continue;
        }
        std::vector<lyrics::TimedCue> cues;
        cues.reserve(track.cues.size());
        for (const containers::TextCue& cue : track.cues) {
            cues.push_back(lyrics::TimedCue{
                .start_ms = cue.start_ms, .end_ms = cue.end_ms, .data = text_of(cue.data)});
        }
        if (auto read_lyrics = lyrics::lyrics_from_cues(track.codec, text_of(track.header),
                                                        track.timescale, cues, duration_ms)) {
            return std::move(*read_lyrics);
        }
    }
    return std::nullopt;
}

void EmbeddedLyricsReader::start(const std::string& path, std::optional<std::int64_t> duration_ms) {
    cancel();
    stop_ = false;
    done_ = false;
    worker_ = std::thread([this, path, duration_ms] {
        result_ = read_embedded_lyrics(path, duration_ms, &stop_);
        done_.store(true, std::memory_order_release);
    });
}

void EmbeddedLyricsReader::cancel() {
    stop_ = true;
    if (worker_.joinable()) {
        worker_.join();
    }
    result_.reset();
}

std::optional<std::optional<lyrics::Lyrics>> EmbeddedLyricsReader::take() {
    if (!worker_.joinable() || !done_.load(std::memory_order_acquire)) {
        return std::nullopt;
    }
    worker_.join();
    return std::exchange(result_, std::nullopt);
}

std::optional<std::filesystem::path> place_item_lyrics(const std::string& item_path,
                                                       const std::filesystem::path& stream_path,
                                                       std::optional<std::int64_t> duration_ms) {
    if (const auto beside = lyrics::find_lyrics_file(item_path)) {
        lyrics::Placement placed = lyrics::place_lyrics_beside(*beside, stream_path, duration_ms);
        if (placed.status == lyrics::PlacementStatus::kWritten ||
            placed.status == lyrics::PlacementStatus::kExists) {
            return std::move(placed.path);
        }
        return std::nullopt;
    }
    const auto inside = read_embedded_lyrics(item_path, duration_ms);
    if (!inside) {
        return std::nullopt;
    }
    std::filesystem::path target = stream_path;
    target.replace_extension(".lrc");
    std::error_code error;
    if (std::filesystem::exists(target, error)) {
        return target;
    }
    const std::string text = lyrics::write_lrc(*inside, {.mark_gaps = true});
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    if (!out) {
        std::filesystem::remove(target, error);
        return std::nullopt;
    }
    return target;
}

}  // namespace iclforge::hearth
