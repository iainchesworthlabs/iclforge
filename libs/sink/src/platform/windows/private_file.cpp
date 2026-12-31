#include "iclforge/sink/private_file.hpp"

#include <filesystem>
#include <fstream>
#include <ios>
#include <string_view>
#include <system_error>

namespace iclforge::inline v1::sink {

// A new file takes the access list of its directory, and a user's data directory lets in that user,
// the system and the administrators only.
bool replace_private_file(const std::filesystem::path& path, std::string_view text) {
    const std::filesystem::path temporary = std::filesystem::path(path).concat(".new");
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out << text;
        if (!out.flush()) {
            return false;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    return !error;
}

}  // namespace iclforge::sink
