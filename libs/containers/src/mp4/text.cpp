#include "iclforge/containers/mp4/text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/containers/timed_text.hpp"

namespace iclforge::inline v1::containers::mp4 {

namespace {

[[nodiscard]] constexpr std::uint32_t fourcc(const char (&name)[5]) {
    return (std::uint32_t{static_cast<unsigned char>(name[0])} << 24U) |
           (std::uint32_t{static_cast<unsigned char>(name[1])} << 16U) |
           (std::uint32_t{static_cast<unsigned char>(name[2])} << 8U) |
           std::uint32_t{static_cast<unsigned char>(name[3])};
}

// The most of a moov box that is held: an hour of two-minute-long tables is well under it.
constexpr std::uint64_t kMaxMoov = std::uint64_t{128} << 20U;

using Bytes = std::span<const std::byte>;

// A big-endian field, 0 past the end: a short box says nothing rather than something else.
[[nodiscard]] std::uint64_t field(Bytes body, std::size_t at, std::size_t width) {
    if (at > body.size() || width > body.size() - at) {
        return 0;
    }
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < width; ++i) {
        value = (value << 8U) | std::to_integer<std::uint8_t>(body[at + i]);
    }
    return value;
}
[[nodiscard]] std::uint32_t u32(Bytes body, std::size_t at) {
    return static_cast<std::uint32_t>(field(body, at, 4));
}

// The first child of `body` of that type, without its header; nothing where there is none.
[[nodiscard]] std::optional<Bytes> child(Bytes body, std::uint32_t type, std::size_t& from) {
    while (body.size() - from >= 8) {
        std::uint64_t size = u32(body, from);
        std::size_t header = 8;
        const std::uint32_t name = u32(body, from + 4);
        if (size == 1) {
            size = field(body, from + 8, 8);
            header = 16;
        } else if (size == 0) {
            size = body.size() - from;
        }
        if (size < header || size > body.size() - from) {
            return std::nullopt;
        }
        const Bytes payload =
            body.subspan(from + header, static_cast<std::size_t>(size) - header);
        from += static_cast<std::size_t>(size);
        if (name == type) {
            return payload;
        }
    }
    return std::nullopt;
}
[[nodiscard]] Bytes child(Bytes body, std::uint32_t type) {
    std::size_t from = 0;
    return child(body, type, from).value_or(Bytes{});
}

// A full box's version, and the entries of its table after the 4 bytes of version and flags: no more
// than the box has room for.
[[nodiscard]] std::uint32_t version(Bytes body) {
    return static_cast<std::uint32_t>(field(body, 0, 1));
}
[[nodiscard]] std::size_t entries(Bytes body, std::size_t count_at, std::size_t width) {
    const std::size_t first = count_at + 4;
    if (body.size() < first) {
        return 0;
    }
    return std::min<std::size_t>(u32(body, count_at), (body.size() - first) / width);
}

// ISO/IEC 14496-12 section 8.4.2: three letters of five bits.
[[nodiscard]] std::string language_of(std::uint32_t packed) {
    std::string out;
    for (const unsigned shift : {10U, 5U, 0U}) {
        const std::uint32_t letter = (packed >> shift) & 0x1FU;
        if (letter == 0 || letter > 26) {
            return "und";
        }
        out.push_back(static_cast<char>('a' + static_cast<char>(letter - 1)));
    }
    return out;
}

struct Sample {
    std::uint64_t offset = 0;
    std::uint32_t size = 0;
};

// Where each sample is, from stsc (samples in a chunk), stco or co64 (where a chunk is) and stsz or
// stz2 (a sample's size). Up to `most` of them.
[[nodiscard]] std::vector<Sample> sample_places(Bytes stbl, std::size_t most) {
    std::vector<std::uint32_t> sizes;
    if (const Bytes stsz = child(stbl, fourcc("stsz")); !stsz.empty()) {
        const std::uint32_t same = u32(stsz, 4);
        const std::size_t count =
            same != 0 ? std::size_t{u32(stsz, 8)} : entries(stsz, 8, 4);
        sizes.resize(std::min(count, most), same);
        for (std::size_t i = 0; same == 0 && i < sizes.size(); ++i) {
            sizes[i] = u32(stsz, 12 + (4 * i));
        }
    } else if (const Bytes stz2 = child(stbl, fourcc("stz2")); !stz2.empty()) {
        const std::size_t bits = static_cast<std::size_t>(field(stz2, 7, 1));
        if (bits != 4 && bits != 8 && bits != 16) {
            return {};
        }
        const std::size_t room = stz2.size() < 12 ? 0 : (stz2.size() - 12) * 8 / bits;
        sizes.resize(std::min({std::size_t{u32(stz2, 8)}, room, most}));
        for (std::size_t i = 0; i < sizes.size(); ++i) {
            const std::uint64_t at = field(stz2, 12 + (i * bits / 8), bits == 16 ? 2 : 1);
            sizes[i] = static_cast<std::uint32_t>(
                bits != 4 ? at : (i % 2 == 0 ? at >> 4U : at & 0x0FU));
        }
    }
    const Bytes stsc = child(stbl, fourcc("stsc"));
    const Bytes stco = child(stbl, fourcc("stco"));
    const bool wide = stco.empty();
    const Bytes chunks = wide ? child(stbl, fourcc("co64")) : stco;
    const std::size_t width = wide ? 8 : 4;
    const std::size_t chunk_count = entries(chunks, 4, width);
    const std::size_t runs = entries(stsc, 4, 12);

    std::vector<Sample> out;
    out.reserve(sizes.size());
    for (std::size_t run = 0; run < runs; ++run) {
        const std::size_t first = u32(stsc, 8 + (12 * run));
        const std::size_t next =
            run + 1 < runs ? std::size_t{u32(stsc, 8 + (12 * (run + 1)))} : chunk_count + 1;
        const std::size_t per_chunk = u32(stsc, 12 + (12 * run));
        if (next <= first) {
            return out;  // the runs go forwards: a table that does not would be walked again and again
        }
        for (std::size_t chunk = first; chunk != 0 && chunk < next && chunk <= chunk_count; ++chunk) {
            std::uint64_t at = field(chunks, 8 + (width * (chunk - 1)), width);
            for (std::size_t i = 0; i < per_chunk; ++i) {
                if (out.size() == sizes.size()) {
                    return out;
                }
                const std::uint32_t size = sizes[out.size()];
                out.push_back(Sample{.offset = at, .size = size});
                at += size;
            }
        }
    }
    return out;
}

// The edit list as one shift, in milliseconds: the empty edits before the media delay it, and the
// media time the first edit starts at is cut off.
[[nodiscard]] double edit_shift_ms(Bytes elst, std::uint32_t movie_scale, std::uint32_t timescale) {
    const bool wide = version(elst) == 1;
    const std::size_t width = wide ? 20 : 12;
    const std::size_t count = entries(elst, 4, width);
    double shift = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t at = 8 + (width * i);
        const std::uint64_t duration = field(elst, at, wide ? 8 : 4);
        const std::int64_t media =
            wide ? static_cast<std::int64_t>(field(elst, at + 8, 8))
                 : std::int64_t{static_cast<std::int32_t>(u32(elst, at + 4))};
        if (media >= 0) {
            return shift - (static_cast<double>(media) * 1000.0 / timescale);
        }
        shift += static_cast<double>(duration) * 1000.0 / movie_scale;
    }
    return shift;
}

[[nodiscard]] std::int64_t milliseconds(double ms) {
    constexpr double kMost = 366.0 * 86'400'000.0;
    return static_cast<std::int64_t>(std::clamp(ms + 0.5, 0.0, kMost));
}

}  // namespace

std::vector<TextTrack> read_text_tracks(const ReadAt& read, std::uint64_t file_size,
                                        const TextReadLimits& limits) {
    std::vector<TextTrack> tracks;
    // The moov box, wherever it is among the file's own.
    std::vector<std::byte> moov;
    std::uint64_t at = 0;
    while (file_size - at >= 8) {
        std::vector<std::byte> head(16);
        const std::size_t got = read(at, head);
        const Bytes header = Bytes(head).first(std::min(got, head.size()));
        std::uint64_t size = u32(header, 0);
        std::uint64_t header_size = 8;
        if (header.size() < 8) {
            return tracks;
        }
        if (size == 1) {
            size = field(header, 8, 8);
            header_size = 16;
        } else if (size == 0) {
            size = file_size - at;
        }
        if (size < header_size || size > file_size - at) {
            return tracks;
        }
        if (u32(header, 4) == fourcc("moov")) {
            if (size > kMaxMoov) {
                return tracks;
            }
            moov.resize(static_cast<std::size_t>(size - header_size));
            if (!moov.empty() && read(at + header_size, moov) != moov.size()) {
                return tracks;
            }
            break;
        }
        at += size;
    }

    const Bytes mvhd = child(moov, fourcc("mvhd"));
    const std::uint32_t movie_scale = std::max<std::uint32_t>(u32(mvhd, version(mvhd) == 1 ? 20 : 12), 1);
    std::size_t cues = 0;
    std::size_t total = 0;
    std::size_t from = 0;
    while (const auto trak = child(moov, fourcc("trak"), from)) {
        const Bytes mdia = child(*trak, fourcc("mdia"));
        const Bytes stbl = child(child(mdia, fourcc("minf")), fourcc("stbl"));
        const std::uint32_t entry = u32(child(stbl, fourcc("stsd")), 12);
        TextTrack track;
        if (entry == fourcc("tx3g")) {
            track.codec = "tx3g";
        } else if (entry == fourcc("wvtt")) {
            track.codec = "wvtt";
        } else if (entry == fourcc("text")) {
            track.codec = "text";
        } else {
            continue;
        }
        if (tracks.size() == limits.max_tracks) {
            break;
        }
        const Bytes tkhd = child(*trak, fourcc("tkhd"));
        track.id = u32(tkhd, version(tkhd) == 1 ? 20 : 12);
        const Bytes mdhd = child(mdia, fourcc("mdhd"));
        const bool wide = version(mdhd) == 1;
        track.timescale = std::max<std::uint32_t>(u32(mdhd, wide ? 20 : 12), 1);
        track.language =
            language_of(static_cast<std::uint32_t>(field(mdhd, wide ? 32 : 20, 2)));
        const double shift = edit_shift_ms(child(child(*trak, fourcc("edts")), fourcc("elst")),
                                           movie_scale, track.timescale);

        const std::vector<Sample> samples = sample_places(stbl, limits.max_cues);
        const Bytes stts = child(stbl, fourcc("stts"));
        const std::size_t runs = entries(stts, 4, 8);
        std::size_t next = 0;
        double time = 0.0;
        for (std::size_t run = 0; run < runs && next < samples.size(); ++run) {
            const std::uint32_t count = u32(stts, 8 + (8 * run));
            const double length =
                static_cast<double>(u32(stts, 12 + (8 * run))) * 1000.0 / track.timescale;
            for (std::uint32_t i = 0; i < count && next < samples.size(); ++i, ++next) {
                const Sample& sample = samples[next];
                const double start = time;
                time += length;
                if (sample.size > limits.max_cue_bytes || sample.offset > file_size ||
                    sample.size > file_size - sample.offset || time + shift <= 0.0) {
                    continue;
                }
                total += sample.size;
                if (++cues > limits.max_cues || total > limits.max_total_bytes) {
                    next = samples.size();
                    break;
                }
                TextCue cue;
                cue.start_ms = milliseconds(start + shift);
                cue.end_ms = milliseconds(time + shift);
                cue.data.resize(sample.size);
                if (!cue.data.empty() && read(sample.offset, cue.data) != cue.data.size()) {
                    next = samples.size();
                    break;
                }
                track.cues.push_back(std::move(cue));
            }
        }
        tracks.push_back(std::move(track));
    }
    return tracks;
}

}  // namespace iclforge::containers::mp4
