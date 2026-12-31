#pragma once

#include <atomic>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "session.hpp"

// A performance saved as a karaoke stream: the item that was sung to, with a take (take_recorder.hpp)
// as a vocal of it, encoded as an AC-3 karaoke stream (ETSI TS 102 366 Annex C, bsmod 7) that any
// karaoke player plays as it plays the item. It does in one step what the Forge's Karaoke flow does
// from separate files: the take is placed where it was sung, brought to the rate of the item, set to
// a level that is heard with the backing, and made as long as the item.
//
// Which channels the stream has follows from the item (Table C.2.1):
//
//   - An AC-3 karaoke item keeps its parts as they are coded, and the take replaces the vocal that
//     the singer took: vocal 2 where the take was scored against it, and vocal 1 otherwise. The other
//     vocal, where there is one, stays. An item with a melody guide and no vocal (3/0) becomes 3/1.
//   - Any other item is mixed to two channels for the backing, with no vocals where it is an E-AC-3
//     karaoke stream, and the take is vocal 1: 2/1.
//
// The item is read twice, once for its level and once to encode it, so this is a job for a worker
// thread: `cancel` is looked at for every access unit.

namespace iclforge::inline v1::hearth {

enum class SungPart : std::uint8_t { kVocal1, kVocal2 };

struct PerformanceStreamRequest {
    // The item, as the queue holds it, and the take's audio (the FLAC that TakeRecorder wrote).
    std::string item_path;
    std::filesystem::path take;
    // Where in the item the first sample of the take was sung (TakeMetadata::item_start_ms).
    // Negative for a take that began before the item did.
    std::int64_t item_start_ms = 0;
    // The vocal the take replaces, where the item has two.
    SungPart part = SungPart::kVocal1;
    // The stream to write. A file that is there is written over.
    std::filesystem::path out;
};

struct PerformanceStreamInfo {
    std::filesystem::path stream;
    // The item's lyrics, written beside the stream as its own; empty when the item has none.
    std::filesystem::path lyrics;
    // "2/1", "3/1", "2/2" or "3/2".
    std::string mode;
    std::uint32_t bitrate_kbps = 0;
    double seconds = 0.0;
    // How far the take was raised or lowered.
    double voice_gain_db = 0.0;
};

// Writes the stream. `progress`, when given, is called from this thread with 0 to 1. The error is a
// sentence for the page, and nothing is left at `request.out` after one.
[[nodiscard]] std::expected<PerformanceStreamInfo, std::string> save_performance_stream(
    const PerformanceStreamRequest& request, const ItemLoader& loader,
    const std::atomic<bool>* cancel = nullptr, const std::function<void(double)>& progress = {});

// What a take's description calls the part it was scored against (ReferenceMelody::description), as
// the vocal it replaces.
[[nodiscard]] SungPart sung_part(const std::string& reference);

}  // namespace iclforge::hearth
