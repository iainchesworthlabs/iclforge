#pragma once

#include <filesystem>
#include <string_view>

// A file with keys in it: a sink's store (store.hpp) and the test server's keep theirs with this. Each
// platform has its own way to keep a file from other users, so it is written in src/platform/.

namespace iclforge::inline v1::sink {

// Puts `text` in `path`, in place of what it held. The text goes to a new file beside it, which is
// renamed over it, so a crash never leaves half a file. On a file system with permissions, that file is
// its owner's alone from the moment it exists. False if it cannot be written, and `path` is then as it
// was.
[[nodiscard]] bool replace_private_file(const std::filesystem::path& path, std::string_view text);

}  // namespace iclforge::sink
