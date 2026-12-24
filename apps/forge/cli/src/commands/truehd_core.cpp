#include <fmt/base.h>
#include <fmt/format.h>
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>  // IWYU pragma: keep (stderr: libc++/MSVC want it, libstdc++ finds it elsewhere)
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "../exit_codes.hpp"
#include "../support.hpp"
#include "iclforge/ac3/encoder/plan.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "truehd.hpp"
#include "truehd_wrap.hpp"

// truehd-core=: the AC-3 stream that a Blu-ray TrueHD track carries between its access units, for a
// player with no TrueHD decoder (libs/containers/ERRATA.md, C9). It is the programme over again at
// 48 kHz, so it is either an AC-3 file the user has made or one encoded here from the TrueHD
// stream's own presentation of up to 5.1, as `transcode` would.

namespace forge_cli::commands {

namespace {

namespace wrap = iclforge::apps::truehd_wrap;

// The whole of `spec` as a number of kbit/s; anything else is a path.
std::optional<std::uint32_t> as_bitrate(std::string_view spec) {
    std::uint32_t kbps = 0;
    const auto [end, error] = std::from_chars(spec.data(), spec.data() + spec.size(), kbps);
    if (error != std::errc{} || end != spec.data() + spec.size()) {
        return std::nullopt;
    }
    return kbps;
}

std::expected<std::vector<std::byte>, int> encode_core(std::span<const std::byte> stream,
                                                       std::string_view in_path, std::uint32_t kbps,
                                                       const Options& meta) {
    const auto scratch = claim_scratch_file(".ac3");
    if (!scratch) {
        return std::unexpected(kExitRuntime);
    }
    Options core_options;
    core_options.command = meta.command;
    const bool was_quiet = quiet_mode();
    const bool was_verbose = verbose_mode();
    set_verbosity(true, false);
    const int coded = run_transcode_truehd(stream, in_path, scratch->string(), kbps, "",
                                           core_options, iclforge::ac3::plan::Codec::kAc3);
    set_verbosity(was_quiet, was_verbose);
    std::vector<std::byte> core;
    if (coded == kExitOk) {
        core = read_all(scratch->string());
    }
    std::error_code ignored;
    std::filesystem::remove(*scratch, ignored);
    if (coded != kExitOk) {
        return std::unexpected(coded);
    }
    return core;
}

}  // namespace

int check_core_output(const Options& meta, std::string_view out_path) {
    if (meta.thd_core.empty() || wrap::container_of(out_path) == wrap::Container::kM2ts) {
        return kExitOk;
    }
    fmt::println(stderr,
                 "error: truehd-core= puts an AC-3 core in a Blu-ray track, which is an .m2ts file "
                 "- not '{}'",
                 out_path);
    return kExitUsage;
}

std::expected<Ac3Core, int> load_ac3_core(std::span<const std::byte> stream,
                                          std::string_view in_path, const Options& meta) {
    Ac3Core core;
    const auto kbps = as_bitrate(meta.thd_core);
    if (kbps) {
        auto coded = encode_core(stream, in_path, *kbps, meta);
        if (!coded) {
            return std::unexpected(coded.error());
        }
        core.bytes = std::move(*coded);
    } else {
        core.bytes = read_all(meta.thd_core);
        if (core.bytes.empty()) {
            fmt::println(stderr, "error: cannot read the AC-3 core {}", meta.thd_core);
            return std::unexpected(kExitInput);
        }
    }
    const auto scanned = iclforge::ac3::io::scan(core.bytes);
    if (!scanned) {
        fmt::println(stderr, "error: the AC-3 core {}: {}", meta.thd_core,
                     iclforge::ac3::io::describe(scanned.error()));
        return std::unexpected(kExitInput);
    }
    // The frames are told apart from access units by an AC-3 header of 48 kHz (iclforge::apps::
    // strip_ac3_core, and libs/truehd's ElementaryReader), and the writer times them at that rate.
    if (scanned->kind != iclforge::ac3::io::StreamKind::kAc3 ||
        iclforge::ac3::sample_rate_hz(scanned->sample_rate) != 48000) {
        fmt::println(stderr, "error: the core of a TrueHD track is AC-3 at 48 kHz, and {} is not",
                     kbps ? "this stream's" : meta.thd_core);
        return std::unexpected(kExitInput);
    }
    core.frames.assign(scanned->access_units.begin(), scanned->access_units.end());
    core.channels = scanned->channels;
    return core;
}

}  // namespace forge_cli::commands
