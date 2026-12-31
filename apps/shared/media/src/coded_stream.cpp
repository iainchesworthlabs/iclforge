#include "coded_stream.hpp"

#include <algorithm>
#include <array>
#include <limits>

#include "ac4_sync_word.hpp"
#include "iclforge/ac3/core/tables.hpp"

// See coded_stream.hpp.

namespace iclforge::inline v1::apps {

namespace {

namespace io = iclforge::ac3::io;

// More than any syncframe: 4,096 bytes is the most an E-AC-3 one takes. A header that does not read
// from this many bytes does not read from more.
constexpr std::size_t kFrameView = 8192;

// Whether a frame opens the period of the programme numbered `first`: an AC-3 frame, or that
// independent substream (A/52 §E2.3.1.2).
[[nodiscard]] bool opens_period(const io::FrameHeader& header, int first) {
    return header.kind == io::StreamKind::kAc3 ||
           (header.strmtyp != iclforge::ac3::eac3::StreamType::kDependent &&
            header.substreamid == first);
}

// Samples one access unit codes, from its independent substream's numblkscod (§E2.3.1.4). scan()
// gives them for the first programme alone.
[[nodiscard]] std::uint32_t unit_samples(std::span<const std::byte> unit) {
    const auto header = io::read_frame_header(unit);
    if (!header || header->kind != io::StreamKind::kEac3) {
        return static_cast<std::uint32_t>(iclforge::ac3::kSamplesPerFrame);
    }
    constexpr std::array<std::uint32_t, 4> kBlocks{1, 2, 3, 6};
    const auto code = static_cast<std::size_t>(std::clamp(header->numblkscod, 0, 3));
    return kBlocks[code] * static_cast<std::uint32_t>(iclforge::ac3::kSamplesPerBlock);
}

// Adds a period to what the ones before it said. As in scan(), the first unit of a programme
// describes it, and the first programme describes the stream.
void merge(Ac3Index& index, const io::ScannedStream& period, std::span<const std::byte> bytes,
           std::uint64_t offset) {
    io::ScannedStream& stream = index.stream;
    const auto described = [](io::ScannedStream from) {
        from.access_units.clear();
        from.access_unit_samples.clear();
        from.programmes.clear();
        return from;
    };
    if (stream.programmes.empty()) {
        stream = described(period);
    } else {
        if (period.programmes.front().substreamid < stream.programmes.front().substreamid) {
            io::ScannedStream lead = described(period);
            lead.sample_rate = stream.sample_rate;
            lead.independent_substreams = stream.independent_substreams;
            lead.associated_substreams = stream.associated_substreams;
            lead.programmes = std::move(stream.programmes);
            stream = std::move(lead);
        }
        if (period.kind == io::StreamKind::kAc3CoreEac3Extension) {
            stream.kind = period.kind;
        }
        stream.independent_substreams = static_cast<std::uint8_t>(stream.independent_substreams |
                                                                  period.independent_substreams);
        for (std::size_t i = 0; i < stream.associated_substreams.size(); ++i) {
            if (!stream.associated_substreams[i].present) {
                stream.associated_substreams[i] = period.associated_substreams[i];
            }
        }
    }
    for (const io::ScannedProgramme& programme : period.programmes) {
        auto known = std::ranges::lower_bound(stream.programmes, programme.substreamid, {},
                                              &io::ScannedProgramme::substreamid);
        const auto at = known - stream.programmes.begin();
        if (known == stream.programmes.end() || known->substreamid != programme.substreamid) {
            io::ScannedProgramme fresh = programme;
            fresh.access_units.clear();
            stream.programmes.insert(known, std::move(fresh));
            index.programmes.insert(index.programmes.begin() + at, IndexedProgramme{});
        }
        IndexedProgramme& units = index.programmes[static_cast<std::size_t>(at)];
        for (const std::span<const std::byte> unit : programme.access_units) {
            units.units.push_back(
                {.offset = offset + static_cast<std::uint64_t>(unit.data() - bytes.data()),
                 .size = static_cast<std::uint32_t>(unit.size())});
            units.samples.push_back(unit_samples(unit));
        }
    }
}

}  // namespace

std::expected<Ac3Index, io::ScanError> index_ac3(StreamWindow& stream) {
    // Why scan() refuses the bytes at `offset`, where a header did not read.
    const auto refusal = [&stream](std::uint64_t offset, io::ScanError read) {
        const auto scanned = io::scan(stream.view(offset, kFrameView));
        return std::unexpected(
            scanned || scanned.error() == io::ScanError::kTruncated ? read : scanned.error());
    };
    const std::uint64_t size = stream.size();
    auto header = io::read_frame_header(stream.view(0, kFrameView));
    if (!header) {
        return refusal(0, header.error());
    }
    const int first = header->substreamid;
    const io::StreamKind kind = header->kind;
    Ac3Index index;
    std::uint64_t start = 0;
    while (start < size) {
        // The period: from the frame that opens it to the next that opens one. scan() reads it
        // alone, so a frame it would refuse in the stream it refuses here.
        std::uint64_t end = start + header->bytes;
        while (end < size) {
            header = io::read_frame_header(stream.view(end, kFrameView));
            if (!header) {
                return refusal(end, header.error());
            }
            if (header->kind == kind && opens_period(*header, first)) {
                break;
            }
            end += header->bytes;
        }
        if (end > size || end - start > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected(io::ScanError::kTruncated);
        }
        const auto length = static_cast<std::size_t>(end - start);
        const auto bytes = stream.view(start, length);
        if (bytes.size() != length) {
            return std::unexpected(io::ScanError::kTruncated);
        }
        const auto period = io::scan(bytes);
        if (!period) {
            return std::unexpected(period.error());
        }
        merge(index, *period, bytes, start);
        start = end;
    }
    return index;
}

Ac4Walk walk_ac4(StreamWindow& stream, const Ac4FrameFn& frame) {
    Ac4Walk walk;
    const std::uint64_t size = stream.size();
    std::uint64_t at = 0;
    std::uint64_t last = 0;
    while (at + 4 <= size) {
        // Annex G.3.1: the sync word, a 16-bit frame_size and its 24-bit escape.
        const auto head = stream.view(at, 7);
        const auto byte = [&head](std::size_t i) {
            return std::to_integer<std::uint32_t>(head[i]);
        };
        if (head.size() < 4 || !is_ac4_stream(head)) {
            walk.stopped_at = iclforge::ac4::Error::kLostSync;
            break;
        }
        const bool crc = byte(1) == 0x41;
        std::uint64_t length = 4U + ((byte(2) << 8U) | byte(3)) + (crc ? 2U : 0U);
        if (byte(2) == 0xFF && byte(3) == 0xFF) {
            if (head.size() < 7) {
                walk.stopped_at = iclforge::ac4::Error::kTruncated;
                break;
            }
            length = 7U + ((byte(4) << 16U) | (byte(5) << 8U) | byte(6)) + (crc ? 2U : 0U);
        }
        if (length > size - at) {
            walk.stopped_at = iclforge::ac4::Error::kTruncated;
            break;
        }
        const CodedUnit unit{.offset = at, .size = static_cast<std::uint32_t>(length)};
        const auto bytes = stream.view(unit);
        iclforge::ac4::ScanResult scanned = iclforge::ac4::scan(bytes);
        if (scanned.frames.size() != 1) {
            // The source gave less than it said it holds.
            walk.stopped_at = iclforge::ac4::Error::kTruncated;
            break;
        }
        scanned.frames.front().offset = static_cast<std::size_t>(at);
        frame(unit, bytes, scanned.frames.front());
        ++walk.frames;
        last = at;
        at = unit.end();
    }
    const auto tail = stream.view(last, Ac4Walk::kMaxTail);
    walk.tail.assign(tail.begin(), tail.end());
    return walk;
}

}  // namespace iclforge::apps
