#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/iab/export.hpp"

// The Interoperable Master Package around an IAB Track File: the three XML documents that make the
// MXF file of mxf.hpp something an IMF system can ingest.
//
//   Composition Playlist (CPL)   SMPTE ST 2067-3:2016, with the IABSequence of ST 2067-201 6.2 and
//                                the essence descriptor as a RegXML fragment (ST 2001-1, ST
//                                2067-2 6.8)
//   Packing List (PKL)           ST 2067-2:2020 7.3 and Annex J, the ST 429-8 document with a
//                                HashAlgorithm for each asset
//   Asset Map (ASSETMAP.xml)     ST 429-9:2014, Basic Map Profile v2 (Annex A). That edition has no
//                                VOLINDEX.xml, so none is written.
//
// ST 2067-2:2020 6.3 wants exactly one Main Image Virtual Track in a Composition, and this project
// writes no pictures. So there are two kinds of package:
//
//   - With PackageOptions::base_cpl, the CPL is a new version of a composition that has pictures:
//     the base's own text, with the IAB Virtual Track added. The package holds the new CPL and the
//     IAB Track File only (a supplemental package); the pictures stay in the package they came in.
//   - Without it, the CPL holds the IAB Virtual Track alone. It is well formed and every reference
//     in it resolves, but it is not a complete Composition, and PackageResult::has_main_image
//     says so.

namespace iclforge::inline v1::iab {

using ImfUuid = std::array<std::uint8_t, 16>;

// "urn:uuid:" and the usual 36 characters, in lower case.
[[nodiscard]] ICLFORGE_IAB_EXPORT std::string to_urn(const ImfUuid& id);

enum class PackageError : std::uint8_t {
    kCannotOpen,       // the track file or the base CPL could not be read
    kNotMxf,           // the track file does not start with an MXF header partition (ST 377-1 7.1)
    kBadMetadata,      // its Header Metadata breaks ST 377-1's structure, or ends early
    kNoIabDescriptor,  // no File Package has an IAB Essence Descriptor (ST 2067-201 5.8)
    kNoDuration,       // the descriptor has no Sample Rate or Container Duration
    kBadFileName,  // the track file's name is not one ST 429-9 A.2 allows in an Asset Map: up to
                   // 100 characters out of a-z, A-Z, 0-9, '-', '_' and '.'
    kBadText,      // an option is not UTF-8, or has a control character XML cannot carry
    kBadApplicationId,  // an application identifier is not a URI (it is empty or has a space in it)
    kPackageExists,     // the directory already has an ASSETMAP.xml
    kCannotWrite,       // a document could not be written
    kBaseNotXml,        // the base CPL is not well-formed UTF-8 XML, or has a DOCTYPE
    kBaseNotCpl,        // it is not a CompositionPlaylist of ST 2067-3:2016
    kBaseNoMainImage,   // a Segment of it has no Main Image sequence
    kBaseEditRate,      // the IAB's rate is not a whole multiple of the picture's (ST 2067-201 6.2)
    kBaseDuration,      // the IAB is not as long as the composition
};

[[nodiscard]] ICLFORGE_IAB_EXPORT std::string_view describe(PackageError error);

// What a package needs to know of an IAB Track File, read from its Header Metadata.
struct IabTrackFileInfo {
    // The material number of the File Package's Package UID, which names the file in the CPL, the
    // PKL and the Asset Map (ST 2067-2:2020 6.5 and 7.3.1).
    ImfUuid id{};
    std::int32_t edit_rate_num = 0;
    std::int32_t edit_rate_den = 0;
    std::uint64_t duration = 0;   // in Edit Units, which are IAB frames
    std::string title;            // MCATitle, empty when absent
    std::string spoken_language;  // RFC5646SpokenLanguage, empty when absent
    // The IAB Essence Descriptor and its SubDescriptors as one RegXML element (ST 2001-1).
    std::string essence_descriptor;
    // Items of the descriptor whose UL this reader does not know. ST 2001-1 has no form for them,
    // so they are not in `essence_descriptor`.
    std::size_t unknown_items = 0;
};

[[nodiscard]] ICLFORGE_IAB_EXPORT std::expected<IabTrackFileInfo, PackageError>
read_iab_track_file_info(const std::string& path);
[[nodiscard]] ICLFORGE_IAB_EXPORT std::expected<IabTrackFileInfo, PackageError>
read_iab_track_file_info(std::istream& in);

struct PackageOptions {
    // The title of the composition. Empty keeps a base CPL's title; without one it takes the track
    // file's MCATitle, or the file's name without its extension.
    std::string content_title;
    std::string annotation;  // left out when empty
    std::string issuer = "iclforge";
    std::string creator = "iclforge IMF package writer";

    // ST 2067-3:2016 6.1.8 Tables 3 and 4 name the kinds ("feature", "episode", "trailer", "test",
    // "documentary" and others). Empty leaves the element out. Not used with a base CPL, which has
    // its own.
    std::string content_kind;

    // RFC 5646 tags for the LocaleList. Empty takes the track file's spoken language. Not used with
    // a base CPL.
    std::vector<std::string> languages;

    // ApplicationIdentification (ST 2067-2:2020 6.1): the applications the composition conforms to,
    // as URIs. All of the published ones constrain a picture, so nothing is assumed and the element
    // is left out when this is empty. Not used with a base CPL, which has its own.
    std::vector<std::string> application_ids;

    // The path of a composition to add the IAB track to; see the top of this header. Every Segment
    // gets an IABSequence that lasts as long as its pictures. The result has its own Id and issue
    // date. Its ContentVersionList, Signer and Signature are left out, because they speak for the
    // document it was made from.
    std::optional<std::string> base_cpl;

    // Now when unset.
    std::optional<std::chrono::sys_seconds> issue_date;
    // Seeds the UUIDs. The same seed, date and track file give the same documents; unset draws one
    // from std::random_device.
    std::optional<std::uint64_t> uid_seed;
};

struct PackageResult {
    IabTrackFileInfo track_file;
    std::string cpl_file;  // the name of each document in the directory
    std::string pkl_file;
    std::string asset_map_file;
    bool has_main_image = false;
};

// Writes the three documents into `directory`, beside a track file that is already there.
// `track_file` is a file name, not a path. The Asset Map is written last, so a directory with an
// ASSETMAP.xml is a complete package; when a document cannot be written, those before it are
// removed. A directory that already has an ASSETMAP.xml is refused.
[[nodiscard]] ICLFORGE_IAB_EXPORT std::expected<PackageResult, PackageError> write_imf_package(
    const std::string& directory, const std::string& track_file,
    const PackageOptions& options = {});

}  // namespace iclforge::iab
