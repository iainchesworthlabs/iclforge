#include "iclforge/audio/speakers.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/base/layout.hpp"

namespace iclforge::inline v1::audio {

namespace {

struct Position {
    std::uint32_t speaker;
    Location location;
};

// Ascending by bit, which is the order an interleaved stream with a given mask
// carries its channels in. SPEAKER_BACK_LEFT and SPEAKER_BACK_RIGHT are listed
// as the surrounds of a 5.1 ring; locations_of() turns them into the rear
// surrounds when the mask names the sides as well. SPEAKER_TOP_BACK_CENTRE has
// no entry: Table E2.5 has no position above and behind the listener.
constexpr std::array<Position, 17> kPositions{{
    {kSpeakerFrontLeft, Location::kLeft},
    {kSpeakerFrontRight, Location::kRight},
    {kSpeakerFrontCentre, Location::kCentre},
    {kSpeakerLowFrequency, Location::kLfe},
    {kSpeakerBackLeft, Location::kLeftSurround},
    {kSpeakerBackRight, Location::kRightSurround},
    {kSpeakerFrontLeftOfCentre, Location::kLc},
    {kSpeakerFrontRightOfCentre, Location::kRc},
    {kSpeakerBackCentre, Location::kCs},
    {kSpeakerSideLeft, Location::kLeftSurround},
    {kSpeakerSideRight, Location::kRightSurround},
    {kSpeakerTopCentre, Location::kTs},
    {kSpeakerTopFrontLeft, Location::kVhl},
    {kSpeakerTopFrontCentre, Location::kVhc},
    {kSpeakerTopFrontRight, Location::kVhr},
    {kSpeakerTopBackLeft, Location::kLts},
    {kSpeakerTopBackRight, Location::kRts},
}};

[[nodiscard]] bool names_sides(std::uint32_t mask) {
    return (mask & (kSpeakerSideLeft | kSpeakerSideRight)) != 0;
}

[[nodiscard]] bool holds(std::span<const Location> locations, Location location) {
    return std::find(locations.begin(), locations.end(), location) != locations.end();
}

struct NamedPosition {
    std::uint32_t speaker;
    std::string_view name;
};

// WAVEFORMATEXTENSIBLE's own bit order, each with the abbreviation that names
// it - unlike kPositions above, there is no sides-vs-backs ambiguity here: an
// OUTPUT's own name does not depend on the company its mask keeps, only on
// which bit it is.
constexpr std::array<NamedPosition, 18> kNamedPositions{{
    {kSpeakerFrontLeft, "FL"},
    {kSpeakerFrontRight, "FR"},
    {kSpeakerFrontCentre, "FC"},
    {kSpeakerLowFrequency, "LFE"},
    {kSpeakerBackLeft, "BL"},
    {kSpeakerBackRight, "BR"},
    {kSpeakerFrontLeftOfCentre, "FLC"},
    {kSpeakerFrontRightOfCentre, "FRC"},
    {kSpeakerBackCentre, "BC"},
    {kSpeakerSideLeft, "SL"},
    {kSpeakerSideRight, "SR"},
    {kSpeakerTopCentre, "TC"},
    {kSpeakerTopFrontLeft, "TFL"},
    {kSpeakerTopFrontCentre, "TFC"},
    {kSpeakerTopFrontRight, "TFR"},
    {kSpeakerTopBackLeft, "TBL"},
    {kSpeakerTopBackCentre, "TBC"},
    {kSpeakerTopBackRight, "TBR"},
}};

}  // namespace

std::uint16_t speaker_count(std::uint32_t mask) {
    return static_cast<std::uint16_t>(std::popcount(mask));
}

std::optional<Location> location_of(std::uint32_t speaker) {
    if (!std::has_single_bit(speaker)) {
        return std::nullopt;
    }
    const auto found = std::find_if(kPositions.begin(), kPositions.end(),
                                    [&](const Position& position) { return position.speaker == speaker; });
    if (found == kPositions.end()) {
        return std::nullopt;
    }
    return found->location;
}

std::uint32_t speaker_of(Location location) {
    const auto found = std::find_if(kPositions.begin(), kPositions.end(),
                                    [&](const Position& position) { return position.location == location; });
    if (found != kPositions.end()) {
        return found->speaker;
    }
    // The rear surrounds share the back pair's bits with the 5.1 surrounds; a
    // mask that carries both resolves them in speakers_of().
    if (location == Location::kLrs) {
        return kSpeakerBackLeft;
    }
    if (location == Location::kRrs) {
        return kSpeakerBackRight;
    }
    return 0;
}

std::vector<Location> locations_of(std::uint32_t mask) {
    const bool rears = names_sides(mask);
    std::vector<Location> locations;
    locations.reserve(speaker_count(mask & kSpeakerAllPositions));
    for (const Position& position : kPositions) {
        if ((mask & position.speaker) == 0) {
            continue;
        }
        if (rears && position.speaker == kSpeakerBackLeft) {
            locations.push_back(Location::kLrs);
        } else if (rears && position.speaker == kSpeakerBackRight) {
            locations.push_back(Location::kRrs);
        } else {
            locations.push_back(position.location);
        }
    }
    return locations;
}

std::uint32_t speakers_of(std::span<const Location> locations) {
    const bool rears = holds(locations, Location::kLrs) || holds(locations, Location::kRrs);
    std::uint32_t mask = 0;
    for (const Location location : locations) {
        std::uint32_t speaker = speaker_of(location);
        if (rears && location == Location::kLeftSurround) {
            speaker = kSpeakerSideLeft;
        } else if (rears && location == Location::kRightSurround) {
            speaker = kSpeakerSideRight;
        }
        mask |= speaker;
    }
    return mask;
}

SpeakerOrder speaker_order(std::span<const Location> layout) {
    SpeakerOrder order;
    if (layout.empty()) {
        return order;
    }
    const std::uint32_t mask = speakers_of(layout);
    if (speaker_count(mask) != layout.size()) {
        return order;  // a location without a bit, or two on one
    }
    // The device takes the channels as locations_of() reads the mask back: the order of its bits
    // and, for the back pair, the company it keeps.
    const std::vector<Location> device = locations_of(mask);
    if (device.size() != layout.size()) {
        return order;
    }
    std::vector<std::size_t> source;
    source.reserve(layout.size());
    for (const Location want : device) {
        const auto found = std::find(layout.begin(), layout.end(), want);
        if (found == layout.end()) {
            return order;  // the mask reads a location differently than the stream names it
        }
        source.push_back(static_cast<std::size_t>(found - layout.begin()));
    }
    order.source = std::move(source);
    order.mask = mask;
    return order;
}

std::vector<std::size_t> device_order(std::uint32_t mask, std::span<const std::uint32_t> device) {
    if (device.empty() || (mask & ~kSpeakerAllPositions) != 0 ||
        speaker_count(mask) != device.size()) {
        return {};
    }
    std::uint32_t named = 0;
    for (const std::uint32_t speaker : device) {
        named |= speaker;
    }
    constexpr std::uint32_t kBacks = kSpeakerBackLeft | kSpeakerBackRight;
    constexpr std::uint32_t kSides = kSpeakerSideLeft | kSpeakerSideRight;
    // The one surround pair of a stream, where the device gives its one pair the other name.
    const bool backs_at_sides =
        (mask & (kBacks | kSides)) == kBacks && (named & (kBacks | kSides)) == kSides;
    const bool sides_at_backs =
        (mask & (kBacks | kSides)) == kSides && (named & (kBacks | kSides)) == kBacks;

    std::vector<std::size_t> order(device.size(), kNoStreamChannel);
    std::size_t channel = 0;
    for (std::uint32_t speaker = 1; speaker <= kSpeakerAllPositions; speaker <<= 1) {
        if ((mask & speaker) == 0) {
            continue;
        }
        std::uint32_t wanted = speaker;
        if (backs_at_sides && (speaker & kBacks) != 0) {
            wanted = speaker == kSpeakerBackLeft ? kSpeakerSideLeft : kSpeakerSideRight;
        } else if (sides_at_backs && (speaker & kSides) != 0) {
            wanted = speaker == kSpeakerSideLeft ? kSpeakerBackLeft : kSpeakerBackRight;
        }
        const auto at = std::find(device.begin(), device.end(), wanted);
        if (at == device.end()) {
            return {};
        }
        order[static_cast<std::size_t>(at - device.begin())] = channel;
        ++channel;
    }
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (order[i] != i) {
            return order;
        }
    }
    return {};
}

void reorder(std::span<float> interleaved, std::span<const std::size_t> order,
             std::span<float> frame) {
    const std::size_t channels = order.size();
    if (channels == 0 || frame.size() < channels) {
        return;
    }
    for (std::size_t at = 0; at + channels <= interleaved.size(); at += channels) {
        const std::span<float> samples = interleaved.subspan(at, channels);
        std::copy(samples.begin(), samples.end(), frame.begin());
        for (std::size_t i = 0; i < channels; ++i) {
            samples[i] = order[i] == kNoStreamChannel ? 0.0F : frame[order[i]];
        }
    }
}

std::uint32_t default_speakers(std::uint16_t channels) {
    // Only the widths one arrangement fits. Ten channels is 5.1.4 or 7.1.2 and
    // fourteen is 7.1.6 or 9.1.4; a device that does not say which cannot be
    // guessed at, and saying nothing is the honest answer.
    switch (channels) {
        case 1: return kSpeakersMono;
        case 2: return kSpeakersStereo;
        case 4: return kSpeakersQuad;
        case 6: return kSpeakers5_1;
        case 8: return kSpeakers7_1;
        case 12: return kSpeakers7_1_4;
        default: return 0;
    }
}

std::string describe_speakers(std::uint32_t mask) {
    std::string text;
    for (const Location location : locations_of(mask)) {
        if (!text.empty()) {
            text.push_back(' ');
        }
        text += iclforge::base::name(location);
    }
    const std::uint16_t named = speaker_count(mask & kSpeakerAllPositions);
    const auto placed = static_cast<std::uint16_t>(locations_of(mask).size());
    if (named > placed) {
        if (!text.empty()) {
            text.push_back(' ');
        }
        text += "+" + std::to_string(named - placed);
    }
    return text;
}

std::optional<std::string> mask_position_name(std::uint32_t speaker) {
    if (!std::has_single_bit(speaker)) {
        return std::nullopt;
    }
    const auto found =
        std::find_if(kNamedPositions.begin(), kNamedPositions.end(),
                     [&](const NamedPosition& position) { return position.speaker == speaker; });
    if (found == kNamedPositions.end()) {
        return std::nullopt;
    }
    return std::string(found->name);
}

std::vector<std::string> output_names(std::uint32_t mask, std::uint16_t outputs) {
    std::vector<std::string> names(outputs);
    const std::uint32_t effective = mask != 0 ? mask : default_speakers(outputs);
    if (effective == 0) {
        return names;
    }
    std::size_t index = 0;
    for (const NamedPosition& position : kNamedPositions) {
        if (index >= names.size()) {
            break;
        }
        if ((effective & position.speaker) == 0) {
            continue;
        }
        names[index] = std::string(position.name);
        ++index;
    }
    return names;
}

}  // namespace iclforge::audio
