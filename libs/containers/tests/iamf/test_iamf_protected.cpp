#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <string_view>

#include "encrypted_files.hpp"
#include "iclforge/containers/iamf/container.hpp"
#include "iclforge/containers/iamf/sequence.hpp"

// IAMF in MP4 under Common Encryption (IAMF v2.0.0 section 6.3): the same IA Sequence as in the
// clear file, from GPAC's file and from the generator's.

namespace {

using namespace iclforge::containers::encrypted_files;
namespace iamf = iclforge::containers::iamf;

constexpr std::string_view kSecondKey =
    "0f1e2d3c4b5a69788796a5b4c3d2e1f0:ffeeddccbbaa99887766554433221100";

}  // namespace

TEST_CASE("IAMF reads a protected MP4 with its keys", "[iamf][protected][keys]") {
    const std::string_view name = GENERATE(as<std::string_view>{}, "gpac-iamf-cenc.mp4",
                                           "iamf-cbcs.mp4", "iamf-cbc1.mp4");
    CAPTURE(name);
    const Bytes file = protected_file(name);
    const std::string first = std::string{kKeyId} + ":" + std::string{kKey};

    const auto clear =
        iamf::read_isobmff(read_file(std::string{ICLFORGE_IAMF_SEED_DIR} + "/coded-opus-stereo.mp4"));
    REQUIRE(clear.has_value());
    const auto read =
        iamf::read_isobmff(file, {.keys = keys_of(first + " " + std::string{kSecondKey})});
    REQUIRE(read.has_value());
    CHECK(read->sequence.temporal_units.size() == 4);
    CHECK(iamf::write_sequence(read->sequence) == iamf::write_sequence(clear->sequence));

    const auto error_with = [&file](const Keys& keys) {
        const auto out = iamf::read_isobmff(file, {.keys = keys});
        REQUIRE_FALSE(out.has_value());
        return out.error();
    };
    CHECK(error_with(nullptr) == iamf::Error::kProtected);
    CHECK(error_with(keys_of("00000000000000000000000000000001:" + std::string{kKey})) ==
          iamf::Error::kMissingKey);
    CHECK(error_with(keys_of(std::string{kKeyId} + ":" + std::string{kWrongKey} + " " +
                             std::string{kSecondKey})) == iamf::Error::kWrongKey);
    if (name == "iamf-cbc1.mp4") {
        // The second fragment has the second key.
        CHECK(error_with(keys_of(first)) == iamf::Error::kMissingKey);
    }
}
