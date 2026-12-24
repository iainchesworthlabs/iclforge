#include "../atmos_iab.hpp"

#include <cstddef>
#include <expected>
#include <fstream>
#include <ios>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "iclforge/adm/iab_bridge.hpp"
#include "iclforge/iab/ac3iab.hpp"
#include "iclforge/iab/mxf.hpp"

// Compiled only when ICLFORGE_BUILD_ADM turned iclforge::iab/iclforge::adm on (see
// apps/forge/cli/CMakeLists.txt) - see ../atmos_iab.hpp's own top comment for why this file, rather
// than a preprocessor conditional inside main.cpp, is the mechanism.

namespace forge_cli {

namespace {

// Sniffs the first byte to choose which of iclforge::iab's two container readers applies,
// avoiding a fragile try-then-fallback double parse: a real MXF file's first KLV Key always opens
// with SMPTE ST 377-1 Table 4's fixed Object Identifier byte (06h - "06.0e.2b.34..."), while an
// elementary IABitstream's own Preamble segment opens with PreambleTag (01h, SMPTE ST 2098-2
// §8.1.1) - the two are unambiguous by construction, not merely by convention, since a Preamble
// segment beginning 06h or an MXF file beginning 01h would each already be malformed against its
// own governing standard.
[[nodiscard]] std::expected<std::vector<iclforge::iab::IABitstreamFrame>, std::string>
parse_iab_source(std::string_view path) {
    std::ifstream probe(std::string(path), std::ios::binary);
    if (!probe) {
        return std::unexpected(
            std::string(iclforge::iab::describe(iclforge::iab::IabError::kCannotOpen)));
    }
    const int first_byte = probe.get();
    probe.close();

    if (first_byte == 0x06) {
        auto frames = iclforge::iab::parse_mxf_iab(std::string(path));
        if (!frames) {
            return std::unexpected(std::string(iclforge::iab::describe(frames.error())));
        }
        return std::move(*frames);
    }

    auto frames = iclforge::iab::parse_iabitstream(std::string(path));
    if (!frames) {
        return std::unexpected(std::string(iclforge::iab::describe(frames.error())));
    }
    return std::move(*frames);
}

}  // namespace

std::expected<IabAtmosSource, std::string> load_iab_atmos_source(std::string_view path) {
    auto frames = parse_iab_source(path);
    if (!frames) {
        return std::unexpected(frames.error());
    }

    // Placed on the heap (not a stack local) before the caller reads IabAtmosSource::pcm - those
    // spans borrow straight out of this IabBridgeResult's own OWNED storage (see
    // iclforge/adm/iab_bridge.hpp's own top comment on why, unlike ADM's BridgeResult), and
    // IabAtmosSource::handle has to keep this exact object alive for as long as the caller keeps
    // reading them.
    auto bridged = std::make_shared<iclforge::adm::IabBridgeResult>();
    auto built = iclforge::adm::build_iab(*frames, iclforge::adm::kMasterObjectSlots);
    if (!built) {
        return std::unexpected(std::string(iclforge::adm::describe(built.error())));
    }
    *bridged = std::move(*built);

    IabAtmosSource out;
    out.sample_rate = bridged->sample_rate;
    out.is_bed = bridged->is_bed;
    out.is_lfe = bridged->is_lfe;
    out.paths = std::move(bridged->paths);
    out.pcm.reserve(bridged->pcm.size());
    for (const auto& channel : bridged->pcm) {
        out.pcm.emplace_back(channel);
    }
    for (std::size_t i = 0; i < bridged->unmapped.size(); ++i) {
        if (bridged->unmapped[i].empty()) {
            continue;
        }
        std::string line =
            bridged->channel_ids[i] + ": carried approximately or not at all in the Atmos encode:";
        for (const auto& feature : bridged->unmapped[i]) {
            line += ' ';
            line += feature;
            line += ',';
        }
        line.pop_back();
        out.warnings.push_back(std::move(line));
    }
    out.handle = std::move(bridged);  // shared_ptr<IabBridgeResult> -> shared_ptr<void>
    return out;
}

}  // namespace forge_cli
