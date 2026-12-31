#include "iclforge/objects/reduce.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/objects/motion.hpp"
#include "iclforge/objects/placement.hpp"

// reduce.hpp describes the method. The names here: a "source" is an input object or bed channel, a
// "cluster" is an output object.

namespace iclforge::inline v1::objects::oba {

namespace {

// Loudness grows as intensity to the power 0.3 (Stevens). A plain energy weight would let one loud
// effect push every quieter source to the far side of the room.
constexpr double kLoudnessExponent = 0.3;
constexpr double kBedWeight = 4.0;
// Mean square of -90 dBFS: under this a source is silent.
constexpr double kSilence = 1.0e-9;
// What a silent source weighs. Not zero, so that silent sources are grouped by where they are and
// are in a sensible place when they start; small enough that no audible source moves for them.
constexpr double kSilentWeight = 1.0e-6;
// How a weight falls once its source stops, per block. In level this is 1.5 dB a block.
constexpr double kRelease = 0.9;
// A source changes cluster only when that brings it closer by more than this much squared distance.
constexpr double kHysteresis = 0.01;
// The dominant source of a cluster stays so until another outweighs it by this factor, so that the
// cluster's flags do not flicker between two sources of the same level.
constexpr double kDominance = 1.5;

// What makes two sources alike, as a point: distance in the room first, then the extent and the
// rendering flags, scaled to what a disagreement about each is worth in room units.
constexpr std::size_t kPositionDims = 3;
constexpr std::size_t kZones = 6;  // Table 20's presets
constexpr std::size_t kDims = kPositionDims + 3 + 4 + kZones;
constexpr double kSizeScale = 0.5;
constexpr double kFlagScale = 0.25;
using Feature = std::array<double, kDims>;

// A master's positions and samples come from a file. A NaN in one source must not reach the others
// through a shared mean.
double finite_or(double value, double fallback) {
    return std::isfinite(value) ? value : fallback;
}

Feature feature_of(const ObjectPlacement& p) {
    Feature f{};
    f[0] = finite_or(p.position.x, 0.5);
    f[1] = finite_or(p.position.y, 0.5);
    f[2] = finite_or(p.position.z, 0.0);
    f[3] = kSizeScale * finite_or(p.size.width, 0.0);
    f[4] = kSizeScale * finite_or(p.size.depth, 0.0);
    f[5] = kSizeScale * finite_or(p.size.height, 0.0);
    f[6] = kSizeScale * finite_or(p.divergence, 0.0);
    f[7] = p.snap ? kFlagScale : 0.0;
    f[8] = p.enable_elevation ? kFlagScale : 0.0;
    f[9] = p.screen_reference ? kFlagScale : 0.0;
    f[10 + std::min(static_cast<std::size_t>(p.zone), kZones - 1)] = kFlagScale;
    return f;
}

double squared_distance(const Feature& a, const Feature& b, std::size_t dims = kDims) {
    double sum = 0.0;
    for (std::size_t d = 0; d < dims; ++d) {
        sum += (a[d] - b[d]) * (a[d] - b[d]);
    }
    return sum;
}

// Under half a step of what OAMD codes an extent in (Table 17: 31 steps), a mean is a point.
// Without this a silent source's extent would have a cluster of point sources sent as a sized
// object.
double extent(double scaled) {
    const double value = scaled / kSizeScale;
    return value < 0.5 / 31.0 ? 0.0 : value;
}

struct Cluster {
    double weight = 0.0;
    std::size_t count = 0;
    Feature mean{};
};

// The cost of joining two groups, or of not having them apart: the increase in the weighted sum of
// squared distances to the mean when one mean replaces two (Ward's criterion).
double join_cost(double weight_a, double weight_b, double distance_sq) {
    return weight_a * weight_b / (weight_a + weight_b) * distance_sq;
}

// The assignment of every source to a cluster, carried from block to block.
class Assignment {
   public:
    Assignment(std::size_t sources, std::size_t clusters)
        : cluster_of_(sources, 0), clusters_(clusters) {}

    [[nodiscard]] std::size_t operator[](std::size_t source) const { return cluster_of_[source]; }
    [[nodiscard]] const std::vector<Cluster>& clusters() const { return clusters_; }

    // Improves the assignment for this block's features and weights. Every accepted change lowers
    // the cost by more than a positive amount, so this ends; the bound is for the pathological
    // case.
    void update(std::span<const Feature> features, std::span<const double> weights) {
        for (std::size_t c = 0; c < clusters_.size(); ++c) {
            recompute(c, features, weights);
        }
        const std::size_t limit = 4 * (cluster_of_.size() + clusters_.size());
        for (std::size_t round = 0; round < limit; ++round) {
            const bool moved = relocate(features, weights);
            const bool regrouped = regroup(features, weights);
            if (!moved && !regrouped) {
                break;
            }
        }
    }

   private:
    void recompute(std::size_t c, std::span<const Feature> features,
                   std::span<const double> weights) {
        Cluster next;
        for (std::size_t i = 0; i < cluster_of_.size(); ++i) {
            if (cluster_of_[i] != c) {
                continue;
            }
            next.weight += weights[i];
            ++next.count;
            for (std::size_t d = 0; d < kDims; ++d) {
                next.mean[d] += weights[i] * features[i][d];
            }
        }
        if (next.count > 0) {
            for (double& value : next.mean) {
                value /= next.weight;
            }
        }
        clusters_[c] = next;
    }

    // What taking source i out of its cluster saves.
    [[nodiscard]] double removal_gain(std::size_t i, std::span<const Feature> features,
                                      std::span<const double> weights) const {
        const Cluster& own = clusters_[cluster_of_[i]];
        const double rest = own.weight - weights[i];
        if (own.count < 2 || rest <= 0.0) {
            return 0.0;
        }
        return own.weight * weights[i] / rest * squared_distance(features[i], own.mean);
    }

    void move(std::size_t i, std::size_t to, std::span<const Feature> features,
              std::span<const double> weights) {
        const std::size_t from = cluster_of_[i];
        cluster_of_[i] = to;
        recompute(from, features, weights);
        recompute(to, features, weights);
    }

    // Moves single sources to the cluster that suits them better, an empty one included.
    bool relocate(std::span<const Feature> features, std::span<const double> weights) {
        bool moved = false;
        for (std::size_t i = 0; i < cluster_of_.size(); ++i) {
            const double gain = removal_gain(i, features, weights);
            double best_cost = std::numeric_limits<double>::infinity();
            std::size_t best = cluster_of_[i];
            for (std::size_t c = 0; c < clusters_.size(); ++c) {
                if (c == cluster_of_[i]) {
                    continue;
                }
                const Cluster& other = clusters_[c];
                const double cost = other.count == 0
                                        ? 0.0
                                        : join_cost(other.weight, weights[i],
                                                    squared_distance(features[i], other.mean));
                if (cost < best_cost) {
                    best_cost = cost;
                    best = c;
                }
            }
            if (gain - best_cost > kHysteresis * weights[i]) {
                move(i, best, features, weights);
                moved = true;
            }
        }
        return moved;
    }

    // Joins the two clusters that lose least by it and gives the freed one to the source that gains
    // most, when that is worth both moves. Single relocations cannot find this: each half alone
    // makes things worse.
    bool regroup(std::span<const Feature> features, std::span<const double> weights) {
        double join = std::numeric_limits<double>::infinity();
        std::size_t keep = 0;
        std::size_t freed = 0;
        for (std::size_t a = 0; a < clusters_.size(); ++a) {
            for (std::size_t b = a + 1; b < clusters_.size(); ++b) {
                if (clusters_[a].count == 0 || clusters_[b].count == 0) {
                    return false;  // relocate() has a free cluster to use
                }
                const double cost =
                    join_cost(clusters_[a].weight, clusters_[b].weight,
                              squared_distance(clusters_[a].mean, clusters_[b].mean));
                if (cost < join) {
                    join = cost;
                    // The lighter one moves: less audio is cross-faded.
                    const bool a_lighter = clusters_[a].weight < clusters_[b].weight;
                    keep = a_lighter ? b : a;
                    freed = a_lighter ? a : b;
                }
            }
        }
        double gain = 0.0;
        std::size_t mover = cluster_of_.size();
        for (std::size_t i = 0; i < cluster_of_.size(); ++i) {
            const double candidate = removal_gain(i, features, weights) - kHysteresis * weights[i];
            if (candidate > gain) {
                gain = candidate;
                mover = i;
            }
        }
        if (mover == cluster_of_.size() || gain <= join + kHysteresis * clusters_[freed].weight) {
            return false;
        }
        for (std::size_t& c : cluster_of_) {
            if (c == freed) {
                c = keep;
            }
        }
        cluster_of_[mover] = freed;
        for (std::size_t c = 0; c < clusters_.size(); ++c) {
            recompute(c, features, weights);
        }
        return true;
    }

    std::vector<std::size_t> cluster_of_;
    std::vector<Cluster> clusters_;
};

bool same_placement(const Keyframe& a, const Keyframe& b) {
    return a.position.x == b.position.x && a.position.y == b.position.y &&
           a.position.z == b.position.z && a.lfe_send == b.lfe_send &&
           a.size.width == b.size.width && a.size.depth == b.size.depth &&
           a.size.height == b.size.height && a.snap == b.snap && a.zone == b.zone &&
           a.enable_elevation == b.enable_elevation && a.divergence == b.divergence &&
           a.screen_reference == b.screen_reference && a.screen_factor == b.screen_factor &&
           a.depth_factor == b.depth_factor;
}

// Appends a keyframe, or extends the hold when the object has not moved for two of them already.
void append(std::vector<Keyframe>& keyframes, const Keyframe& next) {
    const std::size_t n = keyframes.size();
    if (n >= 2 && same_placement(keyframes[n - 1], next) &&
        same_placement(keyframes[n - 2], next)) {
        keyframes.back().time_s = next.time_s;
        return;
    }
    keyframes.push_back(next);
}

// Scales a mix that passes full scale down by whole decibels, and returns the gain that undoes it.
double fit_full_scale(std::vector<float>& mixed) {
    float peak = 0.0F;
    for (const float sample : mixed) {
        peak = std::max(peak, std::abs(sample));
    }
    if (!(peak > 1.0F) || !std::isfinite(peak)) {
        return 1.0;
    }
    const double gain =
        std::pow(10.0, std::ceil(20.0 * std::log10(static_cast<double>(peak))) / 20.0);
    for (float& sample : mixed) {
        sample = static_cast<float>(static_cast<double>(sample) / gain);
    }
    return gain;
}

// Adds a block of one source to a cluster, its gain ramped from `from` to `to`: the last sample is
// at `to`, where the next block starts.
void mix(std::span<const float> source, double from, double to, std::size_t block_samples,
         std::span<float> out) {
    if (from == 0.0 && to == 0.0) {
        return;
    }
    const double step = (to - from) / static_cast<double>(block_samples);
    for (std::size_t n = 0; n < source.size(); ++n) {
        const double gain = from + step * static_cast<double>(n + 1);
        out[n] += static_cast<float>(gain * static_cast<double>(source[n]));
    }
}

}  // namespace

std::string_view describe(ReduceError error) {
    switch (error) {
        case ReduceError::kNoObjects:
            return "there is no object to reduce";
        case ReduceError::kSizeMismatch:
            return "the paths, the audio and the bed marks are not of the same number of objects";
        case ReduceError::kBadOptions:
            return "the object limit, the sample rate and the block length must not be zero";
    }
    return "unknown iclforge::objects::oba::ReduceError";
}

std::expected<ReducedObjects, ReduceError> reduce_objects(
    std::span<const ObjectPath> paths, std::span<const std::span<const float>> pcm,
    const std::vector<bool>& is_bed, const ReduceOptions& options) {
    if (options.max_objects == 0 || options.sample_rate == 0 || options.block_samples == 0) {
        return std::unexpected(ReduceError::kBadOptions);
    }
    if (paths.size() != pcm.size() || paths.size() != is_bed.size()) {
        return std::unexpected(ReduceError::kSizeMismatch);
    }
    if (paths.empty()) {
        return std::unexpected(ReduceError::kNoObjects);
    }

    const std::size_t count = paths.size();
    std::size_t length = 0;
    for (const auto channel : pcm) {
        length = std::max(length, channel.size());
    }

    ReducedObjects out;
    if (count <= options.max_objects) {
        out.paths.assign(paths.begin(), paths.end());
        for (std::size_t i = 0; i < count; ++i) {
            out.pcm.emplace_back(pcm[i].begin(), pcm[i].end());
            out.pcm.back().resize(length, 0.0F);
            out.sources.push_back({i});
        }
        return out;
    }

    const std::size_t clusters = options.max_objects;
    const std::size_t block = options.block_samples;
    const std::size_t blocks = (length + block - 1) / block;
    const double block_s = static_cast<double>(block) / static_cast<double>(options.sample_rate);
    out.pcm.assign(clusters, std::vector<float>(length, 0.0F));

    // The part of source i that falls in block k; empty past its end.
    const auto samples_of = [&](std::size_t i, std::size_t k) {
        const std::size_t start = std::min(k * block, pcm[i].size());
        return pcm[i].subspan(start, std::min(block, pcm[i].size() - start));
    };
    // Its weight there, 0 when it is silent. The gain is the louder of the block's two ends.
    const auto loudness_of = [&](std::size_t i, std::size_t k) {
        if (k >= blocks) {
            return 0.0;
        }
        double energy = 0.0;
        for (const float sample : samples_of(i, k)) {
            energy += static_cast<double>(sample) * static_cast<double>(sample);
        }
        const double start_s = static_cast<double>(k) * block_s;
        const double gain =
            std::max(std::abs(finite_or(paths[i].evaluate(start_s).gain, 0.0)),
                     std::abs(finite_or(paths[i].evaluate(start_s + block_s).gain, 0.0)));
        const double level = finite_or(energy / static_cast<double>(block) * gain * gain, 0.0);
        if (level < kSilence) {
            return 0.0;
        }
        return std::pow(level, kLoudnessExponent) * (is_bed[i] ? kBedWeight : 1.0);
    };

    Assignment assignment(count, clusters);
    std::vector<std::vector<Keyframe>> keyframes(clusters);
    std::vector<std::vector<bool>> carried(clusters, std::vector<bool>(count, false));
    std::vector<ObjectPlacement> placed = evaluate_placements(paths, 0.0);
    std::vector<ObjectPlacement> previous = placed;
    std::vector<Feature> features(count);
    std::vector<double> now(count);
    std::vector<double> next(count);
    std::vector<double> held(count, 0.0);
    std::vector<double> weights(count);
    std::vector<std::size_t> was(count);
    std::vector<std::size_t> dominant(clusters, count);
    double displacement = 0.0;
    double displacement_weight = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        next[i] = loudness_of(i, 0);
    }

    for (std::size_t k = 0; k < blocks; ++k) {
        // Positions are read at the block's end, as every encode loop here reads them: the encoder
        // ramps from the last frame's to this one's.
        const double end_s = static_cast<double>(k + 1) * block_s;
        placed = evaluate_placements(paths, end_s);
        for (std::size_t i = 0; i < count; ++i) {
            now[i] = next[i];
            next[i] = loudness_of(i, k + 1);
            held[i] = std::max({now[i], next[i], held[i] * kRelease});
            weights[i] = std::max(held[i], kSilentWeight);
            features[i] = feature_of(placed[i]);
            was[i] = assignment[i];
        }
        assignment.update(features, weights);

        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t c = assignment[i];
            const std::size_t from = k == 0 ? c : was[i];
            const double gain_start = finite_or(previous[i].gain, 0.0);
            const double gain_end = finite_or(placed[i].gain, 0.0);
            const auto source = samples_of(i, k);
            if (from == c) {
                mix(source, gain_start, gain_end, block,
                    std::span{out.pcm[c]}.subspan(k * block, source.size()));
            } else {
                mix(source, gain_start, 0.0, block,
                    std::span{out.pcm[from]}.subspan(k * block, source.size()));
                mix(source, 0.0, gain_end, block,
                    std::span{out.pcm[c]}.subspan(k * block, source.size()));
            }
            if (now[i] > 0.0) {
                carried[c][i] = true;
                carried[from][i] = true;
                displacement +=
                    now[i] * std::sqrt(squared_distance(features[i], assignment.clusters()[c].mean,
                                                        kPositionDims));
                displacement_weight += now[i];
            }
        }

        for (std::size_t c = 0; c < clusters; ++c) {
            const Cluster& cluster = assignment.clusters()[c];
            if (cluster.count == 0) {
                // More clusters than places: nothing is mixed into this one. It holds still.
                Keyframe hold = keyframes[c].empty() ? Keyframe{} : keyframes[c].back();
                hold.time_s = end_s;
                append(keyframes[c], hold);
                continue;
            }
            std::size_t heaviest = count;
            double lfe_send = 0.0;
            for (std::size_t i = 0; i < count; ++i) {
                if (assignment[i] != c) {
                    continue;
                }
                if (heaviest == count || weights[i] > weights[heaviest]) {
                    heaviest = i;
                }
                lfe_send += weights[i] / cluster.weight * finite_or(placed[i].lfe_send, 0.0);
            }
            const std::size_t incumbent = dominant[c];
            if (incumbent == count || assignment[incumbent] != c ||
                weights[heaviest] > kDominance * weights[incumbent]) {
                dominant[c] = heaviest;
            }
            const ObjectPlacement& flags = placed[dominant[c]];
            append(keyframes[c],
                   {.time_s = end_s,
                    .position = {.x = cluster.mean[0], .y = cluster.mean[1], .z = cluster.mean[2]},
                    .gain = 1.0,
                    .lfe_send = lfe_send,
                    .size = {.width = extent(cluster.mean[3]),
                             .depth = extent(cluster.mean[4]),
                             .height = extent(cluster.mean[5])},
                    .snap = flags.snap,
                    .zone = flags.zone,
                    .enable_elevation = flags.enable_elevation,
                    .divergence = extent(cluster.mean[6]),
                    .screen_reference = flags.screen_reference,
                    .screen_factor = flags.screen_factor,
                    .depth_factor = flags.depth_factor});
        }
        std::swap(previous, placed);
    }

    for (std::size_t c = 0; c < clusters; ++c) {
        if (keyframes[c].empty()) {
            keyframes[c].emplace_back();  // no audio at all: an object that never sounds
        }
        const double gain = fit_full_scale(out.pcm[c]);
        for (Keyframe& keyframe : keyframes[c]) {
            keyframe.gain = gain;
        }
        // Never refused: there is a keyframe, and each is one block later than the last.
        auto path = KeyframePath::create(std::move(keyframes[c]));
        out.paths.emplace_back(std::move(*path));
        auto& sources = out.sources.emplace_back();
        for (std::size_t i = 0; i < count; ++i) {
            if (carried[c][i]) {
                sources.push_back(i);
            }
        }
    }
    out.mean_displacement = displacement_weight > 0.0 ? displacement / displacement_weight : 0.0;
    return out;
}

}  // namespace iclforge::objects::oba
