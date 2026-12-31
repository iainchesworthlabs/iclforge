#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

#include "iclforge/objects/export.hpp"
#include "iclforge/objects/motion.hpp"

// Fewer objects from many. A cinema or music master names up to 128 bed channels and objects; a
// stream carries fewer (E-AC-3 Atmos fifteen and the LFE, TS 103 420 §8.3.2.2). This mixes the
// sources that are close to each other into shared objects and moves each shared object to where
// its loudest sources are, so that the encoder is handed no more than it can carry.
//
// No standard says how to do this: TS 103 420 only caps the count. The method is this project's
// own:
//
//   - Time is cut into blocks (one encoded frame by default). In each block a source has a place
//     (its position, extent and rendering flags) and a weight (its level raised to the power 0.3,
//     as loudness grows with intensity). A bed channel weighs four times as much as an object of
//     its level, because it is meant for one loudspeaker.
//   - Every source belongs to exactly one output object in a block. The assignment minimises the
//     weighted sum of squared distances between each source and the weighted mean of its object. It
//     starts from the previous block's and changes only for a gain above a threshold, so that a
//     source does not hop between two objects that are as near as each other.
//   - A weight looks one block ahead, so an object is in place before a source starts, and falls
//     slowly after it stops.
//   - A source that does change object is cross-faded over the block, the interval over which the
//     encoder ramps its positions too.
//
// Audio is neither lost nor added: the output objects, each at its gain, sum to the sum of the
// sources, each at its own. What is lost is separation: sources that share an object share its
// position, extent and flags, and `mean_displacement` says how far they moved for it.
namespace iclforge::inline v1::objects::oba {

struct ReduceOptions {
    std::size_t max_objects = 15;
    std::uint32_t sample_rate = 48000;
    // How often the assignment and the positions are decided. One frame of the encoder that follows
    // is the natural choice: 1536 samples for E-AC-3, 2048 for AC-4.
    std::size_t block_samples = 1536;
};

enum class ReduceError : std::uint8_t {
    kNoObjects,     // no source at all
    kSizeMismatch,  // paths, pcm and is_bed do not describe the same number of sources
    kBadOptions,    // max_objects, sample_rate or block_samples is zero
};

[[nodiscard]] ICLFORGE_OBJECTS_EXPORT std::string_view describe(ReduceError error);

struct ReducedObjects {
    std::vector<ObjectPath> paths;        // pass directly to evaluate_placements
    std::vector<std::vector<float>> pcm;  // one per path, all as long as the longest source
    std::vector<std::vector<std::size_t>> sources;  // per object: the sources it carried at any
                                                    // time while they were audible, ascending
    // How far a source was from the object that carried it, in room units (the room is 1 wide and
    // 1 deep), averaged over the programme by weight. 0 when nothing had to move.
    double mean_displacement = 0.0;
};

// Reduces the sources to at most `options.max_objects`. Sources that already fit come back one for
// one with their paths and samples unchanged. Otherwise each source's gain is applied to its
// samples and the output paths have gain 1. An object whose mix would pass full scale is scaled
// down by whole decibels (OAMD's step, so that the gain is sent exactly) and its path's gain gives
// them back.
//
// Leave the LFE out: it has no position, and an encoder feeds it apart from its objects. `is_bed`
// is parallel to `paths` and marks the bed speaker feeds.
[[nodiscard]] ICLFORGE_OBJECTS_EXPORT std::expected<ReducedObjects, ReduceError> reduce_objects(
    std::span<const ObjectPath> paths, std::span<const std::span<const float>> pcm,
    const std::vector<bool>& is_bed, const ReduceOptions& options = {});

}  // namespace iclforge::objects::oba
