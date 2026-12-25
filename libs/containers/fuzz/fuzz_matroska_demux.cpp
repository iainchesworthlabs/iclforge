#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "iclforge/containers/matroska/reader.hpp"
#include "iclforge/containers/matroska/text.hpp"
#include "protected_keys.hpp"

// iclforge::containers::matroska::demux and iclforge::containers::matroska::Reader are the first
// thing to touch a container nobody has vetted: a disc rip, a broadcast capture, an HTTP download.
// Every length in an EBML file is self-declared, so this is the entry point where a hostile input
// gets to ask for an out-of-bounds read (a lace whose declared sizes overrun its block), an
// unbounded allocation (an element claiming to be gigabytes) or unbounded recursion (masters nested
// until a walker's stack gives out). None of those may do anything but return an error.
//
// Both entry points run, on the same bytes, because they are NOT the same
// code path at the boundaries: demux() sees the whole input at once, while
// Reader::push() has to keep parse state across chunk edges that can fall
// anywhere - inside an id, inside a size vint, inside a frame. The
// chunking below is driven by the input's own first byte so the mutation
// engine can steer where those edges land.
namespace {

void run(const std::uint8_t* data, std::size_t size,
         const iclforge::containers::matroska::ReadOptions& options) {
    const std::span<const std::byte> bytes{reinterpret_cast<const std::byte*>(data), size};

    // Batch, zero-copy: frames come back as views into `bytes`.
    if (const auto out = iclforge::containers::matroska::demux(bytes, options)) {
        for (const auto& frame : out->frames) {
            // Touch every frame: a span that escaped its buffer is only a
            // bug if something reads it, and ASan only reports it then.
            volatile std::byte sink{};
            for (const auto b : frame) {
                sink = b;
            }
            (void)sink;
        }
    }

    // The text tracks, by a walk of their own over a file that is read at offsets it names.
    const auto read_at = [bytes](std::uint64_t offset, std::span<std::byte> out) {
        if (offset >= bytes.size()) {
            return std::size_t{0};
        }
        const auto from = bytes.subspan(static_cast<std::size_t>(offset));
        const std::size_t take = std::min(out.size(), from.size());
        std::copy_n(from.begin(), take, out.begin());
        return take;
    };
    for (const auto& track : iclforge::containers::matroska::read_text_tracks(read_at, size)) {
        for (const auto& cue : track.cues) {
            volatile std::byte last{};
            for (const auto b : cue.data) {
                last = b;
            }
            (void)last;
        }
    }

    // Incremental, over chunk boundaries the input itself picks.
    const std::size_t chunk = size == 0 ? 1 : (static_cast<std::size_t>(data[0]) % 64) + 1;
    iclforge::containers::matroska::Reader reader{options};
    const auto sink = [](std::span<const std::byte> frame) {
        volatile std::byte last{};
        for (const auto b : frame) {
            last = b;
        }
        (void)last;
    };
    for (std::size_t offset = 0; offset < size; offset += chunk) {
        const auto take = chunk < size - offset ? chunk : size - offset;
        if (!reader.push(bytes.subspan(offset, take), sink)) {
            return;  // a rejected file is the expected outcome, not a finding
        }
    }
    (void)reader.finish();
}

}  // namespace

// Once as a reader with no keys, which refuses a protected track, and once with the keys of the
// protected seeds (protected_keys.hpp), which reads it. The track is then asked for by its number:
// the encrypted seed is Opus, which the reader does not select.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    run(data, size, {});
    run(data, size, {.track_number = 1, .keys = iclforge::fuzz::protected_keys()});
    return 0;
}
