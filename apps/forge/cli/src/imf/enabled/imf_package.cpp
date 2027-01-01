#include "../imf_package.hpp"

#include <cstdio>  // IWYU pragma: keep (stderr: libc++/MSVC want it, libstdc++ finds it elsewhere)
#include <expected>
#include <filesystem>
#include <fmt/base.h>
#include <fstream>
#include <ios>
#include <string>
#include <string_view>
#include <system_error>

#include "../../exit_codes.hpp"
#include "../../support.hpp"
#include "iclforge/audio/audio_backend.hpp"
#include "iclforge/iab/ac3iab.hpp"
#include "iclforge/iab/imf_package.hpp"
#include "iclforge/iab/mxf.hpp"

namespace forge_cli {

namespace {

namespace fs = std::filesystem;
namespace iab = iclforge::iab;

int fail(int code, std::string_view where, std::string_view what) {
    fmt::println(stderr, "error: {}: {}", where, what);
    return code;
}

// Puts the track file in the package: an elementary stream is wrapped, and an MXF file is copied
// byte for byte, so that it keeps its identity.
int place_track_file(const ImfPackageRequest& request, bool is_mxf, const fs::path& target) {
    if (is_mxf) {
        std::error_code error;
        fs::copy_file(fs::path(request.input), target, error);
        return error ? fail(kExitOutput, target.string(), error.message()) : kExitOk;
    }
    const auto frames = iab::parse_iabitstream(request.input);
    if (!frames) {
        return fail(kExitInput, request.input, iab::describe(frames.error()));
    }
    iab::MxfWriteOptions options;
    // Without the two items that are new in ST 2067-201:2026, so that a tool for the 2021 edition
    // reads the file without an error. It conforms to the 2026 edition too: both items are
    // optional.
    options.channel_sub_descriptors = false;
    options.max_object_count = false;
    if (!request.title.empty()) {
        options.title = request.title;
    }
    if (!request.languages.empty()) {
        options.spoken_language = request.languages.front();
    }
    if (const auto written = iab::write_mxf_iab(target.string(), *frames, options); !written) {
        return written.error() == iab::MxfWriteError::kCannotOpen
                   ? fail(kExitOutput, target.string(), iab::describe(written.error()))
                   : fail(kExitInput, request.input, iab::describe(written.error()));
    }
    return kExitOk;
}

int exit_code_of(iab::PackageError error) {
    switch (error) {
        case iab::PackageError::kPackageExists:
        case iab::PackageError::kCannotWrite:
            return kExitOutput;
        case iab::PackageError::kBadFileName:
        case iab::PackageError::kBadText:
        case iab::PackageError::kBadApplicationId:
            return kExitUsage;
        default:
            return kExitInput;
    }
}

}  // namespace

const iclforge::audio::Capability& iab_capability() {
    static constexpr iclforge::audio::Capability kAvailable{.available = true, .reason = ""};
    return kAvailable;
}

int run_imf_package(const ImfPackageRequest& request) {
    if (!request.base_cpl.empty() &&
        (!request.kind.empty() || !request.languages.empty() || !request.applications.empty())) {
        fmt::println(stderr,
                     "error: imf-kind=, imf-language= and imf-app= do not go with imf-base=: the "
                     "base has its own");
        return kExitUsage;
    }
    std::ifstream probe(request.input, std::ios::binary);
    if (!probe) {
        return fail(kExitInput, request.input, "the file could not be read");
    }
    // An MXF file starts with the 06h of its first key, and an IABitstream with a Preamble's 01h.
    const bool is_mxf = probe.get() == 0x06;
    probe.close();

    const fs::path directory(request.directory);
    std::error_code error;
    fs::create_directories(directory, error);
    if (error) {
        return fail(kExitOutput, request.directory, error.message());
    }
    if (fs::exists(directory / "ASSETMAP.xml", error)) {
        return fail(kExitOutput, request.directory,
                    iab::describe(iab::PackageError::kPackageExists));
    }

    auto name = fs::path(request.input).filename();
    if (!is_mxf) {
        name.replace_extension(".mxf");
    }
    const auto target = directory / name;
    // A track file that is in the directory already is used where it is.
    const bool in_place = is_mxf && fs::exists(target, error) &&
                          fs::equivalent(fs::path(request.input), target, error);
    if (!in_place) {
        if (fs::exists(target, error)) {
            return fail(kExitOutput, target.string(), "the file is already there");
        }
        if (const int refused = place_track_file(request, is_mxf, target); refused != kExitOk) {
            return refused;
        }
    }

    iab::PackageOptions options;
    options.content_title = request.title;
    options.content_kind = request.kind;
    options.languages = request.languages;
    options.application_ids = request.applications;
    if (!request.issuer.empty()) {
        options.issuer = request.issuer;
    }
    if (!request.base_cpl.empty()) {
        options.base_cpl = request.base_cpl;
    }
    const auto package = iab::write_imf_package(request.directory, name.string(), options);
    if (!package) {
        if (!in_place) {
            fs::remove(target, error);
        }
        const auto code = package.error();
        const bool about_base =
            code == iab::PackageError::kBaseNotXml || code == iab::PackageError::kBaseNotCpl ||
            code == iab::PackageError::kBaseNoMainImage ||
            code == iab::PackageError::kBaseEditRate || code == iab::PackageError::kBaseDuration;
        return fail(exit_code_of(code), about_base ? request.base_cpl : request.input,
                    iab::describe(code));
    }

    const auto& track = package->track_file;
    status_println(stdout, "wrote an IMF package to {}", request.directory);
    status_println(stdout, "  {} ({} IAB frames at {}/{}, {})", name.string(), track.duration,
                   track.edit_rate_num, track.edit_rate_den, iab::to_urn(track.id));
    status_println(stdout, "  {}", package->cpl_file);
    status_println(stdout, "  {}", package->pkl_file);
    status_println(stdout, "  {}", package->asset_map_file);
    if (track.unknown_items > 0) {
        fmt::println(stderr,
                     "warning: {}: the CPL leaves out {} item(s) of the essence descriptor that "
                     "this program does not know",
                     request.input, track.unknown_items);
    }
    if (!package->has_main_image) {
        status_println(stdout,
                       "  The CPL has the IAB track only. An IMF composition must have pictures: "
                       "use imf-base= to add "
                       "the track to one.");
    }
    return kExitOk;
}

}  // namespace forge_cli
