#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include <expected>
#include <fstream>
#include <istream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "iclforge/iab/imf_package.hpp"
#include "unicode.hpp"
#include "xml.hpp"

// The Header Metadata of an IAB Track File, for the IMF package: which File Package the file holds,
// and its IAB Essence Descriptor as RegXML (SMPTE ST 2001-1), the form ST 2067-2:2020 6.8 wants in
// a Composition Playlist.
//
// The names and types below are those of the SMPTE Metadata Registers (registry.smpte-ra.org:
// Elements, Groups and Types), for the classes ST 2067-201 5.8 and Annexes C and E use. The
// registers name some items differently from the standards: Container Duration is EssenceLength
// there, and Generation UID is LinkedGenerationID.

namespace iclforge::inline v1::iab {

namespace {

using Ul = std::array<std::uint8_t, 16>;
using Value = std::vector<std::uint8_t>;

consteval Ul ul(const char (&hex)[33]) {
    const auto nibble = [](char c) -> std::uint8_t {
        return static_cast<std::uint8_t>(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
    };
    Ul out{};
    for (std::size_t i = 0; i < 16; ++i) {
        out[i] = static_cast<std::uint8_t>(nibble(hex[2 * i]) << 4 | nibble(hex[2 * i + 1]));
    }
    return out;
}

// ST 336 and ST 377-1 6.3.2: byte 8 is the version of the register the label came from, and a
// reader ignores it.
bool same_label(const Ul& a, const Ul& b) {
    return std::equal(a.begin(), a.begin() + 7, b.begin()) &&
           std::equal(a.begin() + 8, a.end(), b.begin() + 8);
}

// --- What the registers say ---------------------------------------------------------------------

enum class Type : std::uint8_t {
    kUuid,
    kAuid,  // a label or a UUID
    kRational,
    kBoolean,
    kElectroSpatial,
    kInt8,
    kUInt8,
    kUInt16,
    kUInt32,
    kInt64,
    kUtf16,
    kIso7,
    kSubDescriptors,
};

struct Item {
    Ul label;
    std::string_view name;
    Type type;
};

constexpr Item kItems[] = {
    // InterchangeObject
    {ul("060e2b34010101010101150200000000"), "InstanceID", Type::kUuid},
    {ul("060e2b34010101020520070108000000"), "LinkedGenerationID", Type::kUuid},
    // EssenceDescriptor and FileDescriptor
    {ul("060e2b34010101090601010406100000"), "SubDescriptors", Type::kSubDescriptors},
    {ul("060e2b34010101010406010100000000"), "SampleRate", Type::kRational},
    {ul("060e2b34010101010406010200000000"), "EssenceLength", Type::kInt64},
    {ul("060e2b34010101020601010401020000"), "ContainerFormat", Type::kAuid},
    {ul("060e2b34010101020601010401030000"), "Codec", Type::kAuid},
    {ul("060e2b34010101050601010305000000"), "LinkedTrackID", Type::kUInt32},
    // SoundDescriptor
    {ul("060e2b34010101050402030101010000"), "AudioSampleRate", Type::kRational},
    {ul("060e2b34010101040402030104000000"), "Locked", Type::kBoolean},
    {ul("060e2b34010101010402010103000000"), "AudioReferenceLevel", Type::kInt8},
    {ul("060e2b34010101010402010101000000"), "ElectrospatialFormulation", Type::kElectroSpatial},
    {ul("060e2b34010101050402010104000000"), "ChannelCount", Type::kUInt32},
    {ul("060e2b34010101040402030304000000"), "QuantizationBits", Type::kUInt32},
    {ul("060e2b34010101050402070100000000"), "DialNorm", Type::kInt8},
    {ul("060e2b34010101020402040200000000"), "SoundCompression", Type::kAuid},
    {ul("060e2b340101010e0402010107000000"), "ReferenceAudioAlignmentLevel", Type::kInt8},
    {ul("060e2b340101010e0402010106000000"), "ReferenceImageEditRate", Type::kRational},
    // MCALabelSubDescriptor
    {ul("060e2b340101010e0103070101000000"), "MCALabelDictionaryID", Type::kAuid},
    {ul("060e2b340101010e0103070105000000"), "MCALinkID", Type::kUuid},
    {ul("060e2b340101010e0103070102000000"), "MCATagSymbol", Type::kUtf16},
    {ul("060e2b340101010e0103070103000000"), "MCATagName", Type::kUtf16},
    {ul("060e2b340101010e0103040a00000000"), "MCAChannelID", Type::kUInt32},
    {ul("060e2b340101010d0301010203150000"), "RFC5646SpokenLanguage", Type::kIso7},
    {ul("060e2b340101010e0105100000000000"), "MCATitle", Type::kUtf16},
    {ul("060e2b340101010e0105110000000000"), "MCATitleVersion", Type::kUtf16},
    {ul("060e2b340101010e0105120000000000"), "MCATitleSubVersion", Type::kUtf16},
    {ul("060e2b340101010e0105130000000000"), "MCAEpisode", Type::kUtf16},
    {ul("060e2b340101010e0104010500000000"), "MCAPartitionKind", Type::kUtf16},
    {ul("060e2b340101010e0104010600000000"), "MCAPartitionNumber", Type::kUtf16},
    {ul("060e2b340101010e0302010220000000"), "MCAAudioContentKind", Type::kUtf16},
    {ul("060e2b340101010e0302010221000000"), "MCAAudioElementKind", Type::kUtf16},
    {ul("060e2b340101010e0302010222000000"), "MCAContent", Type::kUtf16},
    {ul("060e2b340101010e0302010223000000"), "MCAUseClass", Type::kUtf16},
    {ul("060e2b340101010e0302010224000000"), "MCAContentSubtype", Type::kUtf16},
    {ul("060e2b340101010e0302010225000000"), "MCAContentDifferentiator", Type::kUtf16},
    {ul("060e2b340101010e0302010226000000"), "MCASpokenLanguageAttribute", Type::kIso7},
    {ul("060e2b340101010e0302010227000000"), "RFC5646AdditionalSpokenLanguages", Type::kIso7},
    {ul("060e2b340101010e0302010228000000"), "MCAAdditionalLanguageAttributes", Type::kIso7},
    // ST 2067-201:2026 Tables 3 and E.1
    {ul("060e2b340101010e0402030c01000000"), "IABBedMetaID", Type::kUInt32},
    {ul("060e2b340101010e0402030c02000000"), "IABChannelID", Type::kUInt32},
    {ul("060e2b340101010e0402030c03000000"), "IABAudioDescription", Type::kUInt8},
    {ul("060e2b340101010e0402030c04000000"), "IABAudioDescriptionText", Type::kUtf16},
    {ul("060e2b340101010e0402030c05000000"), "IABMaxObjectCount", Type::kUInt16},
};

constexpr Ul kIabDescriptor = ul("060e2b34025301010d01010101017b00");
constexpr Ul kSourcePackage = ul("060e2b34025301010d01010101013700");

constexpr std::pair<Ul, std::string_view> kSubDescriptorNames[] = {
    {ul("060e2b34025301010d01010101017c00"), "IABSoundfieldLabelSubDescriptor"},
    {ul("060e2b34025301010d01010101018115"), "IABChannelSubDescriptor"},
};

constexpr std::string_view kGroupNamespace = "http://www.smpte-ra.org/reg/395/2014/13/1/aaf";
constexpr std::string_view kElementNamespace = "http://www.smpte-ra.org/reg/335/2012";

constexpr std::uint16_t kInstanceTag = 0x3C0A;
constexpr std::uint16_t kPackageUidTag = 0x4401;
constexpr std::uint16_t kDescriptorTag = 0x4701;

// --- Reading KLV --------------------------------------------------------------------------------

// More than any real descriptor needs, and little enough to hold: a length in the file is a claim.
constexpr std::uint64_t kMaxSetBytes = 1ULL << 20;
constexpr std::uint64_t kMaxMetadataBytes = 64ULL << 20;

std::uint64_t be(std::span<const std::uint8_t> bytes) {
    std::uint64_t v = 0;
    for (const auto b : bytes) {
        v = (v << 8) | b;
    }
    return v;
}

bool read_exact(std::istream& in, std::span<std::uint8_t> out) {
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<std::size_t>(in.gcount()) == out.size();
}

struct Kl {
    Ul key{};
    std::uint64_t length = 0;
};

// ST 336 5.3: the short form, or the number of length bytes, up to 8 (ST 377-1 6.3.4).
std::optional<Kl> read_kl(std::istream& in) {
    Kl kl;
    std::array<std::uint8_t, 1> first{};
    if (!read_exact(in, kl.key) || !read_exact(in, first)) {
        return std::nullopt;
    }
    if (first[0] < 0x80) {
        kl.length = first[0];
        return kl;
    }
    const std::size_t count = first[0] & 0x7FU;
    std::array<std::uint8_t, 8> bytes{};
    if (count == 0 || count > bytes.size() || !read_exact(in, std::span(bytes).first(count))) {
        return std::nullopt;
    }
    kl.length = be(std::span(bytes).first(count));
    return kl;
}

bool skip(std::istream& in, std::uint64_t bytes) {
    // ignore() reads to the end of a short file, so a length past it is found by the next read.
    while (bytes > 0 && in) {
        const auto step = std::min<std::uint64_t>(bytes, 1ULL << 30);
        in.ignore(static_cast<std::streamsize>(step));
        bytes -= step;
    }
    return static_cast<bool>(in);
}

struct MetadataSet {
    Ul key{};
    std::vector<std::pair<std::uint16_t, Value>> items;

    [[nodiscard]] const Value* find(std::uint16_t tag) const {
        const auto it = std::ranges::find(items, tag, &std::pair<std::uint16_t, Value>::first);
        return it == items.end() ? nullptr : &it->second;
    }
};

struct Metadata {
    std::map<std::uint16_t, Ul> primer;
    std::map<Ul, MetadataSet> sets;  // by Instance ID
};

// ST 377-1 9.2: a Batch of a Local Tag and the label it stands for.
bool read_primer(const Value& value, Metadata& metadata) {
    if (value.size() < 8 || be(std::span(value).subspan(4, 4)) != 18 ||
        be(std::span(value).first(4)) * 18 != value.size() - 8) {
        return false;
    }
    for (std::size_t at = 8; at < value.size(); at += 18) {
        const auto entry = std::span(value).subspan(at, 18);
        Ul label{};
        std::ranges::copy(entry.subspan(2), label.begin());
        metadata.primer[static_cast<std::uint16_t>(be(entry.first(2)))] = label;
    }
    return true;
}

// ST 377-1 9.3: items of a 2-byte tag, a 2-byte length and the value.
bool read_set(const Ul& key, const Value& value, Metadata& metadata) {
    MetadataSet set{.key = key, .items = {}};
    auto rest = std::span(value);
    while (!rest.empty()) {
        if (rest.size() < 4) {
            return false;
        }
        const auto tag = static_cast<std::uint16_t>(be(rest.first(2)));
        const auto length = static_cast<std::size_t>(be(rest.subspan(2, 2)));
        if (rest.size() < 4 + length) {
            return false;
        }
        const auto item = rest.subspan(4, length);
        set.items.emplace_back(tag, Value(item.begin(), item.end()));
        rest = rest.subspan(4 + length);
    }
    const auto* const id = set.find(kInstanceTag);
    if (id != nullptr && id->size() == 16) {
        Ul instance{};
        std::ranges::copy(*id, instance.begin());
        metadata.sets[instance] = std::move(set);
    }
    return true;
}

std::expected<Metadata, PackageError> read_metadata(std::istream& in) {
    // ST 377-1 7.1: a Partition Pack key, byte 14 the kind (02h header) and byte 15 the status. No
    // Run-In, which ST 2067-5 5.1.1 does not allow.
    constexpr Ul kPartition = ul("060e2b34020501010d01020101000000");
    constexpr Ul kPrimer = ul("060e2b34020501010d01020101050100");
    constexpr Ul kFill = ul("060e2b34010101020301021001000000");
    const auto starts = [](const Ul& key, const Ul& with, std::size_t count) {
        return std::equal(key.begin(), key.begin() + 7, with.begin()) &&
               std::equal(key.begin() + 8, key.begin() + static_cast<std::ptrdiff_t>(count),
                          with.begin() + 8);
    };

    const auto header = read_kl(in);
    if (!header || !starts(header->key, kPartition, 13) || header->key[13] != 0x02) {
        return std::unexpected(PackageError::kNotMxf);
    }
    if (!skip(in, header->length)) {
        return std::unexpected(PackageError::kBadMetadata);
    }

    Metadata metadata;
    std::uint64_t held = 0;
    bool have_primer = false;
    for (;;) {
        const auto kl = read_kl(in);
        if (!kl) {
            // The file may end here only if it is broken: a footer partition is always there.
            return std::unexpected(PackageError::kBadMetadata);
        }
        if (same_label(kl->key, kPrimer)) {
            if (kl->length > kMaxSetBytes) {
                return std::unexpected(PackageError::kBadMetadata);
            }
            Value value(static_cast<std::size_t>(kl->length));
            if (!read_exact(in, value) || !read_primer(value, metadata)) {
                return std::unexpected(PackageError::kBadMetadata);
            }
            have_primer = true;
        } else if (starts(kl->key, ul("060e2b34025301010d01010100000000"), 12)) {
            held += kl->length;
            if (!have_primer || kl->length > kMaxSetBytes || held > kMaxMetadataBytes) {
                return std::unexpected(PackageError::kBadMetadata);
            }
            Value value(static_cast<std::size_t>(kl->length));
            if (!read_exact(in, value) || !read_set(kl->key, value, metadata)) {
                return std::unexpected(PackageError::kBadMetadata);
            }
        } else if (starts(kl->key, kPartition, 13) ||
                   starts(kl->key, ul("060e2b34010201010d01030100000000"), 12) ||
                   starts(kl->key, ul("060e2b34025301010d01020101100000"), 14)) {
            // The next partition, the essence or an Index Table Segment: the metadata has ended.
            return metadata;
        } else if (!same_label(kl->key, kFill) && !have_primer) {
            return std::unexpected(PackageError::kBadMetadata);
        } else if (!skip(in, kl->length)) {
            return std::unexpected(PackageError::kBadMetadata);
        }
    }
}

// --- RegXML
// ---------------------------------------------------------------------------------------

std::string hex_of(std::span<const std::uint8_t> bytes) {
    static constexpr std::string_view kDigits = "0123456789abcdef";
    std::string out;
    for (const auto b : bytes) {
        out.push_back(kDigits[b >> 4]);
        out.push_back(kDigits[b & 15]);
    }
    return out;
}

// ST 2029's "urn:smpte:ul:" form, four groups of eight digits.
std::string ul_urn(const Ul& label) {
    const auto hex = hex_of(label);
    return "urn:smpte:ul:" + hex.substr(0, 8) + "." + hex.substr(8, 8) + "." + hex.substr(16, 8) +
           "." + hex.substr(24, 8);
}

// ST 377-1 4.3: big-endian UTF-16. A terminator, which some writers add, ends the text.
std::string utf16_text(const Value& value) {
    std::string out;
    for (std::size_t i = 0; i + 1 < value.size(); i += 2) {
        char32_t c = static_cast<char32_t>(be(std::span(value).subspan(i, 2)));
        if (c == 0) {
            break;
        }
        if (c >= 0xD800 && c < 0xE000) {
            const auto low = i + 3 < value.size()
                                 ? static_cast<char32_t>(be(std::span(value).subspan(i + 2, 2)))
                                 : 0;
            if (c < 0xDC00 && low >= 0xDC00 && low < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                i += 2;
            } else {
                c = detail::kReplacementCharacter;
            }
        }
        detail::append_utf8(out, c);
    }
    return out;
}

std::string iso7_text(const Value& value) {
    std::string out;
    for (const auto b : value) {
        if (b == 0) {
            break;
        }
        out.push_back(b < 0x80 ? static_cast<char>(b) : '?');
    }
    return out;
}

// The register's ElectroSpatialFormulation enumeration (ST 377-1 F.4.1).
std::optional<std::string_view> electro_spatial_name(std::uint8_t v) {
    switch (v) {
        case 0:
            return "ElectroSpatialFormulation_Default";
        case 1:
            return "ElectroSpatialFormulation_TwoChannelMode";
        case 2:
            return "ElectroSpatialFormulation_SingleChannelMode";
        case 3:
            return "ElectroSpatialFormulation_PrimarySecondaryMode";
        case 4:
            return "ElectroSpatialFormulation_StereophonicMode";
        case 7:
            return "ElectroSpatialFormulation_SingleChannelDoubleSamplingFrequencyMode";
        case 8:
            return "ElectroSpatialFormulation_StereoLeftChannelDoubleSamplingFrequencyMode";
        case 9:
            return "ElectroSpatialFormulation_StereoRightChannelDoubleSamplingFrequencyMode";
        case 15:
            return "ElectroSpatialFormulation_MultiChannelMode";
        default:
            return std::nullopt;
    }
}

std::pair<std::int32_t, std::int32_t> rational_of(const Value& value) {
    return {
        static_cast<std::int32_t>(static_cast<std::uint32_t>(be(std::span(value).first(4)))),
        static_cast<std::int32_t>(static_cast<std::uint32_t>(be(std::span(value).subspan(4, 4))))};
}

// The text of an item that holds one value, or nullopt when the value does not have its type's
// form.
std::optional<std::string> text_of(Type type, const Value& value) {
    const auto sized = [&](std::size_t n) { return value.size() == n; };
    Ul id{};
    if (sized(16)) {
        std::ranges::copy(value, id.begin());
    }
    switch (type) {
        case Type::kUuid:
            return sized(16) ? std::optional(to_urn(id)) : std::nullopt;
        case Type::kAuid:
            // Every label starts 06 0E 2B 34. The labels of these items are all SMPTE's.
            return sized(16) && be(std::span(id).first(4)) == 0x060E2B34 ? std::optional(ul_urn(id))
                                                                         : std::nullopt;
        case Type::kRational: {
            if (!sized(8)) {
                return std::nullopt;
            }
            const auto [num, den] = rational_of(value);
            return std::to_string(num) + "/" + std::to_string(den);
        }
        case Type::kBoolean:
            return sized(1) ? std::optional<std::string>(value[0] != 0 ? "True" : "False")
                            : std::nullopt;
        case Type::kElectroSpatial: {
            const auto name = sized(1) ? electro_spatial_name(value[0]) : std::nullopt;
            return name ? std::optional(std::string(*name)) : std::nullopt;
        }
        case Type::kInt8:
            return sized(1) ? std::optional(std::to_string(static_cast<std::int8_t>(value[0])))
                            : std::nullopt;
        case Type::kUInt8:
            return sized(1) ? std::optional(std::to_string(value[0])) : std::nullopt;
        case Type::kUInt16:
            return sized(2) ? std::optional(std::to_string(be(value))) : std::nullopt;
        case Type::kUInt32:
            return sized(4) ? std::optional(std::to_string(be(value))) : std::nullopt;
        case Type::kInt64:
            return sized(8) ? std::optional(std::to_string(static_cast<std::int64_t>(be(value))))
                            : std::nullopt;
        case Type::kUtf16:
            return detail::xml_escape(utf16_text(value));
        case Type::kIso7:
            return detail::xml_escape(iso7_text(value));
        case Type::kSubDescriptors:
            break;
    }
    return std::nullopt;
}

const Item* item_for(const Metadata& metadata, std::uint16_t tag) {
    const auto label = metadata.primer.find(tag);
    if (label == metadata.primer.end()) {
        return nullptr;
    }
    const auto* const it = std::ranges::find_if(
        kItems, [&](const Item& i) { return same_label(i.label, label->second); });
    return it == std::ranges::end(kItems) ? nullptr : it;
}

class Fragment {
   public:
    Fragment(const Metadata& metadata, IabTrackFileInfo& info)
        : metadata_(&metadata), info_(&info) {}

    void write(const MetadataSet& set, std::string_view name, bool top) {
        auto& out = info_->essence_descriptor;
        out += "<r0:";
        out += name;
        if (top) {
            out += " xmlns:r0=\"";
            out += kGroupNamespace;
            out += "\" xmlns:r1=\"";
            out += kElementNamespace;
            out += '"';
        }
        out += '>';
        for (const auto& [tag, value] : set.items) {
            const auto* const item = item_for(*metadata_, tag);
            if (item == nullptr) {
                ++info_->unknown_items;
            } else if (item->type == Type::kSubDescriptors) {
                // A SubDescriptor has none of its own, so this goes one level down and no further.
                if (top) {
                    sub_descriptors(value);
                }
            } else if (const auto text = text_of(item->type, value)) {
                element(item->name, *text);
            } else {
                ++info_->unknown_items;
            }
        }
        out += "</r0:";
        out += name;
        out += '>';
    }

   private:
    void element(std::string_view name, std::string_view text) {
        auto& out = info_->essence_descriptor;
        out += "<r1:";
        out += name;
        out += '>';
        out += text;
        out += "</r1:";
        out += name;
        out += '>';
    }

    // An Array of strong references: a count, the size 16, and the Instance IDs.
    void sub_descriptors(const Value& value) {
        auto& out = info_->essence_descriptor;
        out += "<r1:SubDescriptors>";
        for (std::size_t at = 8; at + 16 <= value.size(); at += 16) {
            Ul id{};
            std::ranges::copy(std::span(value).subspan(at, 16), id.begin());
            const auto set = metadata_->sets.find(id);
            const auto* const name =
                set == metadata_->sets.end()
                    ? std::ranges::end(kSubDescriptorNames)
                    : std::ranges::find_if(kSubDescriptorNames, [&](const auto& n) {
                          return same_label(n.first, set->second.key);
                      });
            if (name == std::ranges::end(kSubDescriptorNames)) {
                ++info_->unknown_items;
            } else {
                write(set->second, name->second, false);
            }
        }
        out += "</r1:SubDescriptors>";
    }

    const Metadata* metadata_;
    IabTrackFileInfo* info_;
};

const Value* find_named(const Metadata& metadata, const MetadataSet& set, std::string_view name) {
    for (const auto& [tag, value] : set.items) {
        const auto* const item = item_for(metadata, tag);
        if (item != nullptr && item->name == name) {
            return &value;
        }
    }
    return nullptr;
}

}  // namespace

std::string to_urn(const ImfUuid& id) {
    auto text = hex_of(id);
    for (const std::size_t at : {8U, 13U, 18U, 23U}) {
        text.insert(at, 1, '-');
    }
    return "urn:uuid:" + text;
}

std::expected<IabTrackFileInfo, PackageError> read_iab_track_file_info(std::istream& in) {
    const auto metadata = read_metadata(in);
    if (!metadata) {
        return std::unexpected(metadata.error());
    }
    for (const auto& [id, package] : metadata->sets) {
        const auto* const reference = package.find(kDescriptorTag);
        const auto* const umid = package.find(kPackageUidTag);
        if (!same_label(package.key, kSourcePackage) || reference == nullptr ||
            reference->size() != 16 || umid == nullptr || umid->size() != 32) {
            continue;
        }
        Ul descriptor_id{};
        std::ranges::copy(*reference, descriptor_id.begin());
        const auto found = metadata->sets.find(descriptor_id);
        if (found == metadata->sets.end() || !same_label(found->second.key, kIabDescriptor)) {
            continue;
        }
        const auto& descriptor = found->second;

        IabTrackFileInfo info;
        std::copy(umid->begin() + 16, umid->end(), info.id.begin());
        const auto* const rate = find_named(*metadata, descriptor, "SampleRate");
        const auto* const length = find_named(*metadata, descriptor, "EssenceLength");
        if (rate == nullptr || rate->size() != 8 || length == nullptr || length->size() != 8) {
            return std::unexpected(PackageError::kNoDuration);
        }
        // ST 2067-201 5.9: the descriptor's Sample Rate is the Essence Track's Edit Rate.
        std::tie(info.edit_rate_num, info.edit_rate_den) = rational_of(*rate);
        const auto duration = static_cast<std::int64_t>(be(*length));
        if (info.edit_rate_num <= 0 || info.edit_rate_den <= 0 || duration <= 0) {
            return std::unexpected(PackageError::kNoDuration);
        }
        info.duration = static_cast<std::uint64_t>(duration);

        Fragment(*metadata, info).write(descriptor, "IABEssenceDescriptor", true);

        if (const auto* const subs = find_named(*metadata, descriptor, "SubDescriptors")) {
            for (std::size_t at = 8; at + 16 <= subs->size(); at += 16) {
                Ul sub_id{};
                std::ranges::copy(std::span(*subs).subspan(at, 16), sub_id.begin());
                const auto set = metadata->sets.find(sub_id);
                if (set == metadata->sets.end()) {
                    continue;
                }
                if (const auto* const title = find_named(*metadata, set->second, "MCATitle")) {
                    info.title = utf16_text(*title);
                }
                if (const auto* const language =
                        find_named(*metadata, set->second, "RFC5646SpokenLanguage")) {
                    info.spoken_language = iso7_text(*language);
                }
            }
        }
        return info;
    }
    return std::unexpected(PackageError::kNoIabDescriptor);
}

std::expected<IabTrackFileInfo, PackageError> read_iab_track_file_info(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected(PackageError::kCannotOpen);
    }
    return read_iab_track_file_info(in);
}

}  // namespace iclforge::iab
