#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <vector>

#include "iclforge/truehd/core/format.hpp"

// How a decoded TrueHD or MLP presentation is laid out in a WAV: `forge decode` and the Forge
// window's export write the same file.

namespace iclforge::inline v1::apps {

// The WAVE_FORMAT_EXTENSIBLE speaker bit of a TrueHD channel, 0 for one the format has no bit for.
[[nodiscard]] constexpr std::uint32_t truehd_speaker_bit(iclforge::truehd::Channel channel) {
    using iclforge::truehd::Channel;
    switch (channel) {
        case Channel::kL:
            return 0x1;
        case Channel::kR:
            return 0x2;
        case Channel::kC:
            return 0x4;
        case Channel::kLfe:
            return 0x8;
        case Channel::kLrs:
            return 0x10;
        case Channel::kRrs:
            return 0x20;
        case Channel::kLc:
            return 0x40;
        case Channel::kRc:
            return 0x80;
        case Channel::kCs:
            return 0x100;
        case Channel::kLs:
            return 0x200;
        case Channel::kRs:
            return 0x400;
        case Channel::kTs:
            return 0x800;
        case Channel::kLvh:
            return 0x1000;
        case Channel::kCvh:
            return 0x2000;
        case Channel::kRvh:
            return 0x4000;
        case Channel::kLsd:
        case Channel::kRsd:
        case Channel::kLw:
        case Channel::kRw:
        case Channel::kLfe2:
            break;
    }
    return 0;
}

struct TruehdWavLayout {
    // The speakers of the file, or 0 when it states none.
    std::uint32_t mask = 0;
    // The stream's channel at each place of the file.
    std::vector<std::size_t> order;
};

// A WAV lists its channels in the order of the mask's bits, so 7.1's back pair (Lrs Rrs) comes
// before its side pair (Ls Rs), and the stream has them the other way about. A layout with a
// speaker that the mask has no bit for, or one that `channels` does not match, keeps the stream's
// order and states no mask: the channel names are then in what the caller prints.
[[nodiscard]] inline TruehdWavLayout truehd_wav_layout(
    std::span<const iclforge::truehd::Channel> layout, int channels) {
    TruehdWavLayout out;
    out.order.resize(static_cast<std::size_t>(channels));
    std::iota(out.order.begin(), out.order.end(), std::size_t{0});
    if (layout.size() != out.order.size()) {
        return out;
    }
    std::uint32_t mask = 0;
    for (const auto channel : layout) {
        const std::uint32_t bit = truehd_speaker_bit(channel);
        if (bit == 0 || (mask & bit) != 0) {
            return out;
        }
        mask |= bit;
    }
    out.mask = mask;
    std::ranges::sort(out.order, {},
                      [layout](std::size_t at) { return truehd_speaker_bit(layout[at]); });
    return out;
}

}  // namespace iclforge::apps
