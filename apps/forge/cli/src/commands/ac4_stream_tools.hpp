#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include "../support.hpp"

// `cut`, `cat`, `metadata` and `normalize` of an AC-4 elementary stream (ac4_stream_tools.cpp). The
// commands of the same names (stream_tools.cpp) come here when the stream they read is AC-4.

namespace forge_cli::commands {

int run_cut_ac4(std::span<const std::byte> stream, std::string_view in_path,
                std::string_view out_path, std::string_view start_seconds,
                std::string_view duration_seconds, const Options& meta);

int run_cat_ac4(std::string_view out_path, std::span<const std::string_view> in_paths,
                const Options& meta);

int run_metadata_ac4(std::vector<std::byte> stream, std::string_view in_path,
                     std::string_view out_path, const Options& meta);

// Of a line whose stream is AC-3 or E-AC-3: refuses the values that only AC-4 has, kExitOk where
// there are none.
[[nodiscard]] int refuse_ac4_metadata(std::string_view in_path, const Options& meta);

int run_normalize_ac4(std::vector<std::byte> stream, std::string_view in_path,
                      std::string_view out_path, const Options& meta);

}  // namespace forge_cli::commands
