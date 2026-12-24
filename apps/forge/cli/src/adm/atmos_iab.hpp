#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/objects/motion.hpp"
#include "iclforge/audio/audio_backend.hpp"

// IAB reader bridge, phase 3 - the narrow seam
// between main.cpp's 'atmos-iab' command and iclforge::iab/iclforge::adm, exactly the same
// "library-linked-or-not is a build-time FILE choice, never a preprocessor conditional" shape
// adm/atmos_adm.hpp already uses for 'atmos-adm' - see that header's own top comment for the full
// reasoning (tools/checks/check_platform_macros.ps1's own #ifdef ban is what rules out the obvious
// alternative). 'atmos-iab' needs iclforge::adm specifically (its own IAB mapping, gated by
// ICLFORGE_BUILD_ADM the same as everything else in that module - see
// libs/adm/CMakeLists.txt's own header comment) - NOT ICLFORGE_BUILD_IAB alone, which
// defaults ON and is not the gating question here: iclforge::iab by itself has nothing that can
// drive AtmosEncoder, only iclforge::adm's build_iab() does that, and that function only
// exists when ICLFORGE_BUILD_ADM turned iclforge::adm on. So this command reuses
// adm/atmos_adm.hpp's own Needs::kAdm/adm_capability() gate rather than asking a new question - the
// availability test is identical either way.
//
// apps/forge/cli/CMakeLists.txt adds exactly one of adm/enabled/atmos_iab.cpp or
// adm/disabled/atmos_iab.cpp to the forge target; main.cpp calls load_iab_atmos_source below
// completely unconditionally either way, the same pattern atmos_adm.hpp's own
// load_adm_atmos_source already establishes.
namespace forge_cli {

// Everything run_atmos_iab (apps/forge/cli/src/commands/atmos.cpp) needs from one
// parsed-and-bridged IAB source, expressed purely in iclforge::oba terms - the same shape
// AdmAtmosSource (atmos_adm.hpp) already uses for ADM, for the identical reason: main.cpp never
// needs iclforge::iab::IabError or iclforge::adm::BridgeError, only text to print. `handle` owns
// whatever `pcm`'s spans actually borrow from - for IAB this is the IabBridgeResult itself
// (iclforge::adm::build_iab), since its own `pcm` is OWNED storage rather than a borrow from
// a separate document object (see iclforge/adm/iab_bridge.hpp's own top comment on why); keep an
// IabAtmosSource alive for exactly as long as its `pcm` spans are read.
struct IabAtmosSource {
    std::uint32_t sample_rate = 0;
    std::vector<bool> is_bed;                 // parallel to paths/pcm; true = bed speaker feed
    std::vector<bool> is_lfe;                 // parallel to paths/pcm; true = the bed's LFE, which
                                              // is no object: run_atmos_iab moves it out of these
                                              // lists to the encoder's LFE feed (take_lfe_channels)
    std::vector<iclforge::objects::oba::ObjectPath>
        paths;  // pass directly to iclforge::objects::oba::evaluate_placements
    std::vector<std::span<const float>> pcm;  // one mono span per channel; see `handle` above
    std::shared_ptr<void> handle;             // opaque - owns the bridged result, if any
    std::vector<std::string> warnings;        // one line per channel whose IAB metadata the Atmos
                                              // encode carries only approximately or not at all

    [[nodiscard]] std::size_t channel_count() const { return paths.size(); }
};

// Reads `path` - a bare elementary `.iab` file or a real MXF IAB Track File, sniffed by its first
// byte (an MXF Partition Pack Key starts 06h; an elementary IABitstream's own PreambleTag is 01h -
// see the enabled implementation's own comment) - and bridges it onto AtmosEncoder's input shape
// (iclforge::adm::build_iab), or a single diagnostic string already run through both
// IabError's and BridgeError's own describe() - so main.cpp never needs either error enum's type.
// The source may have up to iclforge::adm::kMasterObjectSlots channels besides the LFE; the caller
// brings that down to what its encoder carries (commands/object_reduction.hpp).
[[nodiscard]] std::expected<IabAtmosSource, std::string> load_iab_atmos_source(std::string_view path);

}  // namespace forge_cli
