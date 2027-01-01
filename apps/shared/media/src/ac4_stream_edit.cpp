#include "ac4_stream_edit.hpp"

#include <fmt/format.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/ac4/core/syntax.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/decoder/config.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "iclforge/ac4/io/carriage.hpp"
#include "iclforge/ac4/io/content_signature.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/base/crc16.hpp"

namespace iclforge::inline v1::apps::ac4_edit {

namespace ac4 = iclforge::ac4;

namespace {

// sequence_counter (Part 1 clause 4.2.3.1): after bitstream_version's two bits, for the versions
// parse_raw_frame() reads, none of which is the 3 that extends the field.
constexpr std::size_t kCounterBit = 2;
constexpr unsigned kCounterBits = 10;

struct FieldShape {
    std::string_view name;
    unsigned bits;
};

constexpr std::array<FieldShape, kFieldCount> kFields{{
    {"dialnorm_bits", 7},
    {"drc_eac3_profile", 3},
    {"loro_centre_mixgain", 3},
    {"loro_surround_mixgain", 3},
    {"ltrt_centre_mixgain", 3},
    {"ltrt_surround_mixgain", 3},
    {"lfe_mixgain", 5},
    {"preferred_dmx_method", 2},
    {"loro_dmx_loud_corr", 5},
    {"ltrt_dmx_loud_corr", 5},
}};

void write_bits(std::span<std::byte> bytes, std::size_t at, unsigned bits, std::uint32_t value) {
    for (unsigned i = 0; i < bits; ++i) {
        const std::size_t bit = at + i;
        const auto mask = static_cast<std::byte>(0x80U >> (bit % 8));
        if (((value >> (bits - 1 - i)) & 1U) != 0) {
            bytes[bit / 8] |= mask;
        } else {
            bytes[bit / 8] &= ~mask;
        }
    }
}

// crc_word again, over the frame's size and content (Part 1 Annex G.4.2). `frame` is a whole sync
// frame that has one.
void rewrite_crc(std::span<std::byte> frame) {
    const std::uint16_t crc = iclforge::base::crc16(frame.subspan(2, frame.size() - 4));
    frame[frame.size() - 2] = static_cast<std::byte>(crc >> 8U);
    frame[frame.size() - 1] = static_cast<std::byte>(crc & 0xFFU);
}

int fraction_of(const ac4::Toc& toc) {
    int fraction = 1;
    for (const ac4::PresentationInfoV1& p : toc.presentations_v1) {
        fraction = std::max(fraction, p.frame_rate_fraction);
    }
    return fraction;
}

std::size_t presentation_count(const ac4::Toc& toc) {
    return toc.bitstream_version >= 2 ? toc.presentations_v1.size() : toc.presentations_v0.size();
}

}  // namespace

std::string_view field_name(Field field) noexcept {
    return kFields[static_cast<std::size_t>(field)].name;
}

bool Edit::empty() const noexcept {
    return std::ranges::none_of(codes, [](const auto& code) { return code.has_value(); });
}

std::optional<std::uint32_t> dialnorm_code(double dbfs) noexcept {
    const double code = -dbfs * 4.0;
    if (!(code >= 0.0 && code <= 127.0) || code != std::floor(code)) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(code);
}

std::optional<std::uint32_t> centre_code(double db) noexcept {
    if (std::isinf(db) && db < 0.0) {
        return 7;
    }
    const double code = (3.0 - db) / 1.5;
    if (!(code >= 0.0 && code <= 6.0) || code != std::floor(code)) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(code);
}

std::optional<std::uint32_t> surround_code(double db) noexcept {
    const std::optional<std::uint32_t> code = centre_code(db);
    return code && *code >= 2 ? code : std::nullopt;  // Table 149a reserves +3 and +1.5 dB
}

std::optional<std::uint32_t> lfe_code(double db) noexcept {
    const double code = 5.5 - db;
    if (!(code >= 0.0 && code <= 31.0) || code != std::floor(code)) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(code);
}

std::optional<std::uint32_t> correction_code(double db) noexcept {
    const double code = 15.0 - 2.0 * db;
    if (!(code >= 0.0 && code <= 30.0) || code != std::floor(code)) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(code);
}

std::expected<Stream, std::string> read_stream(std::span<const std::byte> stream) {
    const auto trailer = ac4::locate_signature_trailer(stream);
    if (!trailer) {
        return std::unexpected(trailer.error().message);
    }
    if (trailer->stray != 0) {
        return std::unexpected(fmt::format(
            "the sync frames stop at byte {}, with {} byte(s) after them that are not part of the "
            "stream",
            trailer->framing_ends, trailer->stray));
    }
    const std::span<const std::byte> content = stream.first(trailer->content_size);
    const ac4::ScanResult scan = ac4::scan(content);
    if (scan.stopped_at || scan.frames.empty()) {
        return std::unexpected(fmt::format("the sync frames stop at byte {}",
                                           scan.stopped_at ? scan.stopped_at_offset : 0));
    }
    Stream out;
    out.signature = trailer->present;
    out.frames.reserve(scan.frames.size());
    for (std::size_t i = 0; i < scan.frames.size(); ++i) {
        const ac4::SyncFrame& frame = scan.frames[i];
        if (frame.crc_ok == false) {
            return std::unexpected(fmt::format(
                "the CRC of frame {} does not match; run 'forge probe' on the stream first", i));
        }
        auto parsed = ac4::parse_raw_frame(frame.raw_ac4_frame);
        if (!parsed) {
            return std::unexpected(
                fmt::format("the table of contents of frame {} does not read: {}", i,
                            ac4::describe(parsed.error())));
        }
        ac4::Toc& toc = parsed->toc;
        const int fraction = fraction_of(toc);
        const std::size_t end =
            i + 1 < scan.frames.size() ? scan.frames[i + 1].offset : content.size();
        out.frames.push_back(
            Frame{.offset = frame.offset,
                  .length = end - frame.offset,
                  .raw = frame.raw_ac4_frame,
                  .crc = frame.crc_ok.has_value(),
                  .start = toc.b_iframe_global && toc.sequence_counter % fraction == 0});
        if (i == 0) {
            const auto rate = ac4::frame_rate(toc);
            if (!rate) {
                return std::unexpected("its frame rate is one the AC-4 tables do not define");
            }
            out.frames_per_second = rate->frames_per_second;
            out.unit_frames = fraction;
            out.toc = std::move(toc);
        }
    }
    return out;
}

std::vector<std::byte> as_splice(std::span<const std::byte> stream, const Frame& frame) {
    const std::span<const std::byte> whole = stream.subspan(frame.offset, frame.length);
    std::vector<std::byte> out(whole.begin(), whole.end());
    const auto raw_at = static_cast<std::size_t>(frame.raw.data() - whole.data());
    write_bits(std::span(out).subspan(raw_at), kCounterBit, kCounterBits, 0);
    if (frame.crc) {
        rewrite_crc(out);
    }
    return out;
}

std::expected<Summary, std::string> edit_metadata(
    std::vector<std::byte>& stream, const std::function<Edit(std::size_t presentation)>& edit_for) {
    const auto read = read_stream(stream);
    if (!read) {
        return std::unexpected(read.error());
    }

    // The records of the frame being read, only the elements an edit can name.
    struct Record {
        int substream = 0;
        std::size_t bit = 0;
        std::size_t field = 0;
        std::uint32_t value = 0;
    };
    std::vector<Record> records;
    ac4::DecoderConfig config;
    config.syntax = [&records](const ac4::SyntaxRecord& r) {
        for (std::size_t f = 0; f < kFieldCount; ++f) {
            if (r.name == kFields[f].name && r.bits == kFields[f].bits) {
                records.push_back(Record{.substream = r.substream,
                                         .bit = r.bit_offset,
                                         .field = f,
                                         .value = static_cast<std::uint32_t>(r.value)});
            }
        }
    };
    ac4::Decoder reader(config);

    // Every change is found before one is made, so a refusal leaves the stream as it was.
    struct Change {
        std::size_t frame = 0;
        std::size_t bit = 0;  // from the start of raw_ac4_frame
        std::size_t field = 0;
        std::uint32_t code = 0;
    };
    std::vector<Change> changes;
    Summary summary;
    summary.frames = read->frames.size();
    std::map<std::size_t, Edit> edits;  // by presentation
    // The presentations an edit was asked for that have a substream to carry their values, in any
    // frame: a table of contents can gain a presentation after the first frame.
    std::set<std::size_t> carried;

    for (std::size_t i = 0; i < read->frames.size(); ++i) {
        const Frame& frame = read->frames[i];
        // parse_raw_frame() read it once already, in read_stream().
        const auto located = ac4::parse_raw_frame(frame.raw);
        const ac4::Toc& toc = located->toc;
        if (fraction_of(toc) != 1) {
            return std::unexpected(
                "it is in the efficient high frame rate mode, which spreads each coded frame over "
                "several, and its metadata cannot be changed in place");
        }
        records.clear();
        if (!reader.parse(frame.raw)) {
            return std::unexpected(fmt::format("frame {} does not read", i));
        }

        // The edit of each substream that carries a presentation's values, and the presentation it
        // is of. A substream an error stopped short may still have sent its first fields, dialnorm
        // among them, and then it is as good as read.
        std::map<int, std::pair<std::size_t, Edit>> wanted;
        const std::size_t count = presentation_count(toc);
        for (std::size_t p = 0; p < count; ++p) {
            if (!edits.contains(p)) {
                edits.emplace(p, edit_for(p));
            }
            const Edit& edit = edits.at(p);
            if (toc.bitstream_version < 2) {
                if (edit != edits.at(0)) {
                    return std::unexpected(
                        "its presentations share the substreams that carry the metadata "
                        "(bitstream_version 0 or 1), so they cannot be given different values");
                }
                continue;
            }
            const auto& substream = toc.presentations_v1[p].presentation_substream_index;
            if (!substream || edit.empty()) {
                continue;  // EMDF payloads alone, which send none; or nothing asked for
            }
            carried.insert(p);
            const auto [at, added] = wanted.try_emplace(*substream, p, edit);
            if (!added && at->second.second != edit) {
                return std::unexpected(
                    fmt::format("presentations {} and {} share the substream that carries their "
                                "metadata, so they cannot be given different values",
                                at->second.first, p));
            }
        }
        if (toc.bitstream_version < 2 && count != 0 && !edits.at(0).empty()) {
            for (std::size_t s = 0; s < located->substreams.size(); ++s) {
                if (located->substreams[s].is_audio) {
                    wanted.try_emplace(static_cast<int>(s), 0, edits.at(0));
                }
            }
        }

        std::map<int, bool> has_dialnorm;
        for (const Record& record : records) {
            const auto target = wanted.find(record.substream);
            if (target == wanted.end()) {
                continue;
            }
            const auto& [presentation, edit] = target->second;
            if (record.field == static_cast<std::size_t>(Field::kDialnorm)) {
                has_dialnorm[record.substream] = true;
            }
            const std::optional<std::uint32_t>& code = edit.codes[record.field];
            if (!code) {
                continue;
            }
            auto& before = summary.before[presentation][record.field];
            if (!before) {
                before = record.value;
            }
            if (record.value != *code) {
                const auto& substream =
                    located->substreams[static_cast<std::size_t>(record.substream)];
                changes.push_back(Change{.frame = i,
                                         .bit = substream.offset * 8 + record.bit,
                                         .field = record.field,
                                         .code = *code});
            }
        }
        // Every frame carries dialnorm, so one it was not found in would keep the old value.
        for (const auto& [substream, target] : wanted) {
            if (target.second[Field::kDialnorm] && !has_dialnorm.contains(substream)) {
                return std::unexpected(fmt::format(
                    "the dialnorm of frame {} cannot be reached: substream {} does not read as far",
                    i, substream));
            }
        }
    }

    for (const auto& [presentation, edit] : edits) {
        for (std::size_t f = 0; f < kFieldCount; ++f) {
            const bool shared = read->toc.bitstream_version < 2 && presentation != 0;
            const bool audible =
                read->toc.bitstream_version < 2 || carried.contains(presentation);
            if (edit.codes[f] && audible && !shared && !summary.before[presentation][f]) {
                return std::unexpected(fmt::format(
                    "presentation {} sends no {}, and this writes over what a stream sends: it "
                    "adds no field",
                    presentation, kFields[f].name));
            }
        }
    }

    std::size_t last = read->frames.size();
    for (std::size_t c = 0; c < changes.size(); ++c) {
        const Change& change = changes[c];
        const Frame& frame = read->frames[change.frame];
        const std::span<std::byte> whole = std::span(stream).subspan(frame.offset, frame.length);
        const auto raw_at =
            static_cast<std::size_t>(frame.raw.data() - stream.data()) - frame.offset;
        write_bits(whole.subspan(raw_at), change.bit, kFields[change.field].bits, change.code);
        if (change.frame != last) {
            last = change.frame;
            ++summary.changed;
        }
        // The CRC once, after the frame's last change.
        if (frame.crc && (c + 1 == changes.size() || changes[c + 1].frame != change.frame)) {
            rewrite_crc(whole);
        }
    }
    return summary;
}

}  // namespace iclforge::apps::ac4_edit
