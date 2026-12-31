#include "truehd_core.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/truehd/io/access_unit.hpp"
#include "iclforge/truehd/io/major_sync.hpp"

namespace iclforge::inline v1::apps {

namespace th = iclforge::truehd;

std::optional<CoreStrip> strip_ac3_core(std::span<const std::byte> stream) {
    CoreStrip out;
    int substreams = 0;  // from the first major sync; 0 until one has been seen
    std::size_t pos = 0;
    while (pos + 4 <= stream.size()) {
        const auto rest = stream.subspan(pos);
        if (std::to_integer<std::uint8_t>(rest[0]) == 0x0B &&
            std::to_integer<std::uint8_t>(rest[1]) == 0x77) {
            const auto frame = iclforge::ac3::io::read_frame_header(rest);
            if (frame && frame->kind == iclforge::ac3::io::StreamKind::kAc3 &&
                frame->bytes <= rest.size()) {
                ++out.frames;
                out.frame_bytes += frame->bytes;
                pos += frame->bytes;
                continue;
            }
        }
        const std::size_t length = th::access_unit_length_bytes(rest);
        const bool major_sync = rest.size() >= 8 && th::starts_with_major_sync(rest.subspan(4));
        if (length >= 4 && length <= rest.size() && (substreams > 0 || major_sync)) {
            if (const auto unit = th::parse_access_unit(rest.first(length), substreams, true)) {
                if (unit->major_sync) {
                    substreams = unit->major_sync->num_substreams;
                }
                out.bytes.insert(out.bytes.end(), rest.begin(),
                                 rest.begin() + static_cast<std::ptrdiff_t>(length));
                pos += length;
                continue;
            }
        }
        if (substreams == 0) {
            ++out.leading_bytes;
            ++pos;
            continue;
        }
        out.bytes.insert(out.bytes.end(), rest.begin(), rest.end());
        pos = stream.size();
    }
    if (out.frames == 0) {
        return std::nullopt;
    }
    return out;
}

}  // namespace iclforge::apps
