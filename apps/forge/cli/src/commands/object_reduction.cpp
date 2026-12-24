#include "object_reduction.hpp"

#include <cstddef>
#include <cstdio>
#include <fmt/base.h>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/objects/motion.hpp"
#include "iclforge/objects/reduce.hpp"

namespace forge_cli::commands {

bool reduce_to_fit(std::string_view in_path, const iclforge::objects::oba::ReduceOptions& options,
                   std::vector<bool>& is_bed,
                   std::vector<iclforge::objects::oba::ObjectPath>& paths,
                   std::vector<std::span<const float>>& pcm,
                   std::vector<std::vector<float>>& mixed) {
    if (paths.size() <= options.max_objects) {
        return true;
    }
    const std::size_t before = paths.size();
    auto reduced = iclforge::objects::oba::reduce_objects(paths, pcm, is_bed, options);
    if (!reduced) {
        fmt::println(stderr, "error: {}: {}", in_path,
                     iclforge::objects::oba::describe(reduced.error()));
        return false;
    }
    paths = std::move(reduced->paths);
    mixed = std::move(reduced->pcm);
    pcm.assign(mixed.begin(), mixed.end());
    is_bed.assign(paths.size(), false);
    fmt::println(
        stderr,
        "warning: {}: {} bed channels and objects are mixed into the {} objects the stream "
        "carries besides its LFE; on average, weighted by loudness, a source plays {:.3f} "
        "of the room's width from its place",
        in_path, before, paths.size(), reduced->mean_displacement);
    return true;
}

}  // namespace forge_cli::commands
