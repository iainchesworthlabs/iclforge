#pragma once

// Private to the C API's container functions (containers.cpp and one file per container): what the
// four files share. Never installed.
//
// containers.cpp has the C functions. Each container is a Format, from one of two source files that
// libs/capi/CMakeLists.txt chooses: containers_<name>.cpp, or containers_<name>_absent.cpp for a
// build without that container.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/base/crypto/decryption_keys.hpp"
#include "iclforge_c/iclforge.h"

struct iclforge_container_contents {
    struct Other {
        iclforge_container_other_track_t info{};
        std::string codec_id{};
        std::string language{};
    };

    iclforge_container_track_info_t info{};
    std::string codec_id{};
    std::string language{};
    std::vector<std::byte> codec_config{};
    std::vector<iclforge_container_edit_t> edits{};
    std::optional<iclforge_ts_service_t> service{};
    std::vector<Other> others{};
};

namespace iclforge_c::containers {

using Bytes = std::vector<std::byte>;
using Contents = iclforge_container_contents;

// A status, and a sentence that can say more of it than iclforge_status_message() does.
struct Failure {
    iclforge_status_t status = ICLFORGE_ERROR_INTERNAL;
    std::string detail{};
};

template <typename T>
using Result = std::expected<T, Failure>;

[[nodiscard]] inline std::unexpected<Failure> fail(iclforge_status_t status,
                                                   std::string detail = {}) {
    return std::unexpected(Failure{.status = status, .detail = std::move(detail)});
}

[[nodiscard]] inline std::string text_or(const char* text, const char* fallback) {
    return text != nullptr ? text : fallback;
}

// The frames of iclforge_mux(), with one keyframe flag for each.
struct Frames {
    std::vector<std::span<const std::byte>> data{};
    std::vector<bool> key{};
};

// iclforge_demux_options_t with its keys read.
struct ReadRequest {
    iclforge_demux_options_t options{};
    std::shared_ptr<const iclforge::base::crypto::DecryptionKeys> keys{};

    [[nodiscard]] bool wants(iclforge_container_codec_t codec) const {
        return options.codecs == 0 || (options.codecs & (1U << static_cast<unsigned>(codec))) != 0;
    }
    [[nodiscard]] bool wants_truehd() const {
        return wants(ICLFORGE_CONTAINER_CODEC_TRUEHD) || wants(ICLFORGE_CONTAINER_CODEC_MLP);
    }
};

struct ReadFile {
    Contents contents{};
    std::vector<std::span<const std::byte>> frames{};
    std::vector<Bytes> storage{};  // what `frames` views and the file does not hold
};

// The frames of one push, end to end, with the end of each.
struct FrameSink {
    Bytes bytes{};
    std::vector<std::size_t> ends{};

    void add(std::span<const std::byte> frame) {
        bytes.insert(bytes.end(), frame.begin(), frame.end());
        ends.push_back(bytes.size());
    }
    void clear() {
        bytes.clear();
        ends.clear();
    }
};

class FileWriter {
   public:
    FileWriter() = default;
    FileWriter(const FileWriter&) = delete;
    FileWriter& operator=(const FileWriter&) = delete;
    virtual ~FileWriter() = default;

    [[nodiscard]] virtual Bytes header() const { return {}; }
    [[nodiscard]] virtual Result<Bytes> push(std::span<const std::byte> frame, bool key) = 0;
    [[nodiscard]] virtual Result<void> push_core(std::span<const std::byte>) {
        return fail(ICLFORGE_ERROR_MUX_NO_CORE);
    }
    [[nodiscard]] virtual Result<Bytes> finish() = 0;
};

class FileReader {
   public:
    FileReader() = default;
    FileReader(const FileReader&) = delete;
    FileReader& operator=(const FileReader&) = delete;
    virtual ~FileReader() = default;

    [[nodiscard]] virtual Result<void> push(std::span<const std::byte> chunk, FrameSink& sink) = 0;
    [[nodiscard]] virtual Result<void> finish(FrameSink& sink) = 0;
    [[nodiscard]] virtual std::optional<Contents> contents() const = 0;
};

// One container. `container` tells the two forms of an MP4 or a transport stream apart.
struct Format {
    Result<Bytes> (*mux)(iclforge_container_t container, const iclforge_container_track_t& track,
                         const iclforge_mux_options_t& options, const Frames& frames);
    Result<std::unique_ptr<FileWriter>> (*make_writer)(iclforge_container_t container,
                                                       const iclforge_container_track_t& track,
                                                       const iclforge_mux_options_t& options);
    Result<ReadFile> (*demux)(std::span<const std::byte> file, const ReadRequest& request);
    std::unique_ptr<FileReader> (*make_reader)(const ReadRequest& request);
};

// Null for a container that is not in this build.
[[nodiscard]] const Format* matroska_format();
[[nodiscard]] const Format* mp4_format();
[[nodiscard]] const Format* mpegts_format();

}  // namespace iclforge_c::containers
