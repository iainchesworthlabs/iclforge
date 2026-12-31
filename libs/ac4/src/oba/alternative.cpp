#include "oba/alternative.hpp"

#include <algorithm>
#include <array>
#include <limits>

#include "decoder/syntax/context.hpp"
#include "oba/objects.hpp"

namespace iclforge::inline v1::ac4::detail {
namespace {

// Table 67: a category's bit in target_device_category, whose first bit sent, index 0, is the
// highest.
[[nodiscard]] constexpr int category_bit(TargetDevice device) noexcept {
    return 0b1000 >> static_cast<int>(device);
}

// Table 97.
[[nodiscard]] double alternative_gain(int code) noexcept {
    return code >= 63 ? -std::numeric_limits<double>::infinity() : 14.0 - code;
}

}  // namespace

std::optional<TargetDevice> device_of_layout(DownmixTarget downmix,
                                             std::optional<int> channel_mode) noexcept {
    switch (downmix) {
        case DownmixTarget::kStereo:
        case DownmixTarget::kLoRo:
        case DownmixTarget::kLtRt:
            return TargetDevice::k1D;
        case DownmixTarget::kMono:
            return std::nullopt;
        case DownmixTarget::k5X:
        case DownmixTarget::k7X0:
            return TargetDevice::k2D;
        case DownmixTarget::k7X4:
        case DownmixTarget::k7X2:
        case DownmixTarget::k5X4:
        case DownmixTarget::k5X2:
            return TargetDevice::k3D;
        case DownmixTarget::kAsCoded:
            break;
    }
    if (!channel_mode) {
        return TargetDevice::k3D;
    }
    if (*channel_mode == ch_mode::kStereo) {
        return TargetDevice::k1D;
    }
    if (*channel_mode < ch_mode::k5_0 || *channel_mode >= ch_mode::k22_2) {
        return std::nullopt;
    }
    return *channel_mode >= ch_mode::k7_0_322 ? TargetDevice::k3D : TargetDevice::k2D;
}

const PresentationTarget* target_for(std::span<const PresentationTarget> targets,
                                     std::optional<TargetDevice> device, int level) noexcept {
    if (!device) {
        return nullptr;
    }
    const auto first = [&](TargetDevice category) -> const PresentationTarget* {
        const auto it = std::ranges::find_if(targets, [&](const PresentationTarget& target) {
            return target.target_level <= level &&
                   (target.target_device_category & category_bit(category)) != 0;
        });
        return it == targets.end() ? nullptr : &*it;
    };
    if (*device == TargetDevice::kPortable) {
        return first(TargetDevice::kPortable);
    }
    using enum TargetDevice;
    constexpr std::array<std::array<TargetDevice, 3>, 3> kOrder = {
        {{k1D, k2D, k3D}, {k2D, k3D, k1D}, {k3D, k2D, k1D}}};
    for (const TargetDevice category : kOrder[static_cast<std::size_t>(*device)]) {
        if (const PresentationTarget* const found = first(category)) {
            return found;
        }
    }
    return nullptr;
}

TargetUse use_of(const PresentationTarget* target, std::size_t position) noexcept {
    if (target == nullptr || position >= target->alt_data_set_index.size()) {
        return {};
    }
    const std::optional<std::uint64_t>& index = target->alt_data_set_index[position];
    return {.active = index.has_value(), .data_set = index.value_or(0)};
}

void AlternativeSets::update(std::span<const AltDataSet> sent) {
    sets_.resize(sent.size());
    for (std::size_t s = 0; s < sent.size(); ++s) {
        if (!sent[s].b_keep) {
            sets_[s] = sent[s];
        }
    }
}

ObjectProperties AlternativeSets::apply(std::uint64_t data_set, std::size_t object, bool dynamic,
                                        const ObjectProperties& own) const {
    ObjectProperties p = own;
    if (!own.active || data_set == 0 || data_set > sets_.size()) {
        return p;
    }
    const std::optional<AltDataSet>& set = sets_[static_cast<std::size_t>(data_set - 1)];
    if (!set || set->points.empty()) {
        return p;
    }
    // One point is every object's: b_common_data, or an intermediate spatial format's.
    const std::size_t at = set->points.size() == 1 ? 0 : object;
    if (at >= set->points.size()) {
        return p;
    }
    const AltDataPoint& point = set->points[at];
    if (point.alt_obj_gain) {
        p.gain_db = alternative_gain(*point.alt_obj_gain);
    }
    if (point.b_alt_position && dynamic) {
        ExtPrecPos ext;
        if (object < set->ext_prec_alt_pos.size() && set->ext_prec_alt_pos[object]) {
            ext = *set->ext_prec_alt_pos[object];
        }
        // 6.3.9.4.10 to 6.3.9.4.13.
        const double x = point.alt_pos3d_x + extended_precision(ext.ext_prec_pos3d_x) / 5.0;
        const double y = point.alt_pos3d_y + extended_precision(ext.ext_prec_pos3d_y) / 5.0;
        const double z = point.alt_pos3d_z + extended_precision(ext.ext_prec_pos3d_z) / 5.0;
        p.position = {std::clamp(x / 62.0, 0.0, 1.0), std::clamp(y / 62.0, 0.0, 1.0),
                      std::clamp((point.alt_pos3d_z_sign != 0 ? z : -z) / 15.0, -1.0, 1.0)};
    }
    return p;
}

ObjectProperties silent_object() {
    ObjectProperties p;
    p.active = false;
    p.gain_db = -std::numeric_limits<double>::infinity();
    p.priority = 0.0;
    p.enable_elevation = false;
    return p;
}

}  // namespace iclforge::ac4::detail
