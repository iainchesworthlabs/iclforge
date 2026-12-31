#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "byte_source.hpp"

namespace iclforge::inline v1::hearth {

// The file at `path`, read by offset as the player plays it, so that no more than a window of a
// film's track is held in memory. `size` is the file's length, which the caller has asked for.
// Null when the file cannot be opened.
//
// An item keeps its source for as long as it plays, and the engine's thread lets go of it some
// time after the window's stop or remove has returned. So an open source must not stop anybody
// from deleting or renaming the file. That is how POSIX systems work, but on Windows a file has to
// be opened for it: exactly one platform/<os>/file_source.cpp defines this.
[[nodiscard]] std::shared_ptr<apps::ByteSource> open_file_source(const std::string& path,
                                                                 std::uint64_t size);

}  // namespace iclforge::hearth
