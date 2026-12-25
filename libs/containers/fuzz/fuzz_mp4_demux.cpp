#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

#include "iclforge/containers/mp4/reader.hpp"
#include "iclforge/containers/mp4/text.hpp"
#include "protected_keys.hpp"

// iclforge::containers::mp4::demux, iclforge::containers::mp4::Reader and
// iclforge::containers::mp4::demux_seekable over bytes nobody has vetted. An MP4 is a harder target than the Matroska sibling for one reason: its sample table is
// an INDEX rather than an in-line framing. stsc names chunks, stco names absolute file offsets and
// stsz names sizes, all self-declared and all resolved against each other before a single byte of
// audio is touched - so a hostile file gets to point a sample at an offset that does not exist,
// claim four billion of them, or describe a chunk map that walks off the end
// of the size table. None of that may do anything but return an error.
//
// All three entry points run on the same bytes, because they differ exactly where
// the bugs would be: demux() can reach any offset and resolves the table
// against the whole file, while Reader::push() carries parse state across
// chunk edges and has to decide, per sample, whether the bytes it names have
// arrived yet or are already gone. The chunk size comes from the input's own
// first byte so the mutation engine can steer where those edges land.
namespace {

void run(const std::uint8_t* data, std::size_t size,
         const iclforge::containers::mp4::ReadOptions& options) {
    const std::span<const std::byte> bytes{reinterpret_cast<const std::byte*>(data), size};

    if (const auto out = iclforge::containers::mp4::demux(bytes, options)) {
        for (const auto& sample : out->samples) {
            // Touch every byte: a span that escaped its buffer is only a bug
            // if something reads it, and ASan only reports it then.
            volatile std::byte sink{};
            for (const auto b : sample) {
                sink = b;
            }
            (void)sink;
        }
        // The parsed dac3/dec3 payload is attacker-controlled too.
        volatile int complexity = out->track.codec_config.oba_complexity_index.value_or(-1);
        (void)complexity;
    }

    // A protected track's sinf is attacker-controlled as well: its boxes nest inside a sample
    // entry whose own length is the file's say-so, and the words describe_refusal() builds from
    // them.
    if (const auto refused = iclforge::containers::mp4::list_refused_tracks(bytes, options)) {
        volatile std::size_t words = iclforge::containers::mp4::describe_refusal(*refused).size();
        (void)words;
    }

    const auto sink = [](std::span<const std::byte> sample) {
        volatile std::byte last{};
        for (const auto b : sample) {
            last = b;
        }
        (void)last;
    };

    // demux_seekable() reads the same bytes at offsets of its own choosing: the
    // box walk jumps over mdat by its declared length, a window grows toward the
    // box bound, and each sample is then read where the table says - so a window
    // size, a box length and a sample range all come from the file. The source
    // returns less than asked at its end, which is part of the contract.
    {
        const auto read_at = [bytes](std::uint64_t offset, std::span<std::byte> out) {
            if (offset >= bytes.size()) {
                return std::size_t{0};
            }
            const auto at = static_cast<std::size_t>(offset);
            const auto take = std::min(out.size(), bytes.size() - at);
            std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), take, out.begin());
            return take;
        };
        (void)iclforge::containers::mp4::demux_seekable(read_at, size, {}, sink, options);
        // The text tracks go through the sample tables the same way, by a parser of their own.
        for (const auto& track : iclforge::containers::mp4::read_text_tracks(read_at, size)) {
            for (const auto& cue : track.cues) {
                sink(cue.data);
            }
        }
    }

    const std::size_t chunk = size == 0 ? 1 : (static_cast<std::size_t>(data[0]) % 64) + 1;
    iclforge::containers::mp4::Reader reader{options};
    for (std::size_t offset = 0; offset < size; offset += chunk) {
        const auto take = chunk < size - offset ? chunk : size - offset;
        if (!reader.push(bytes.subspan(offset, take), sink)) {
            return;  // a rejected file is the expected outcome, not a finding
        }
    }
    (void)reader.finish();
    volatile std::size_t refused = reader.refused_tracks().size();
    (void)refused;
}

}  // namespace

// Once as a reader with no keys, which refuses a protected track, and once with the keys of the
// protected seeds (protected_keys.hpp), which reads it.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    run(data, size, {});
    run(data, size, {.keys = iclforge::fuzz::protected_keys()});
    return 0;
}
