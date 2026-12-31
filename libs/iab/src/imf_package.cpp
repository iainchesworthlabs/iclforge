#include "iclforge/iab/imf_package.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "sha1_stream.hpp"
#include "uid_source.hpp"
#include "xml.hpp"

// The Composition Playlist, Packing List and Asset Map of an Interoperable Master Package. The
// header names the standard behind each one; the comments here cite the clause of each choice.

namespace iclforge::inline v1::iab {

namespace {

namespace fs = std::filesystem;
using detail::xml_escape;
using detail::XmlElement;

constexpr std::string_view kCplNamespace = "http://www.smpte-ra.org/schemas/2067-3/2016";
constexpr std::string_view kCoreNamespace = "http://www.smpte-ra.org/ns/2067-2/2020";
constexpr std::string_view kIabNamespace =
    "http://www.smpte-ra.org/ns/2067-201/2019";  // ST 2067-201 Table 10
constexpr std::string_view kPklNamespace =
    "http://www.smpte-ra.org/schemas/2067-2/2016/PKL";  // ST 2067-2:2020 Annex J
constexpr std::string_view kAssetMapNamespace = "http://www.smpte-ra.org/schemas/429-9/2007/AM";
constexpr std::string_view kSha1Algorithm = "http://www.w3.org/2000/09/xmldsig#sha1";  // Table J.2
constexpr std::string_view kDsigNamespace = "http://www.w3.org/2000/09/xmldsig#";
constexpr std::string_view kXmlHeader = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

constexpr std::string_view kAssetMapName = "ASSETMAP.xml";  // ST 429-9:2014 A.4
constexpr std::size_t kMaxPathLength = 100;                 // A.2

// A composition with thousands of events and every descriptor written out is a few megabytes.
constexpr std::uintmax_t kMaxBaseBytes = 64U << 20;

using Digest = std::array<std::uint8_t, 20>;

// RFC 4648 4.
std::string base64(std::span<const std::uint8_t> bytes) {
    static constexpr std::string_view kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const auto n = std::min<std::size_t>(3, bytes.size() - i);
        std::uint32_t v = 0;
        for (std::size_t j = 0; j < 3; ++j) {
            v = (v << 8) | (j < n ? bytes[i + j] : 0U);
        }
        for (std::size_t j = 0; j < 4; ++j) {
            out.push_back(j <= n ? kAlphabet[(v >> (18 - 6 * j)) & 63U] : '=');
        }
    }
    return out;
}

// xs:dateTime in UTC.
std::string date_time(std::chrono::sys_seconds t) {
    const auto day = std::chrono::floor<std::chrono::days>(t);
    const std::chrono::year_month_day ymd{day};
    const std::chrono::hh_mm_ss hms{t - day};
    std::string out;
    const auto put = [&](std::int64_t v, std::size_t width, std::string_view after) {
        const auto digits = std::to_string(v);
        out.append(width > digits.size() ? width - digits.size() : 0, '0');
        out += digits;
        out += after;
    };
    put(static_cast<int>(ymd.year()), 4, "-");
    put(static_cast<unsigned>(ymd.month()), 2, "-");
    put(static_cast<unsigned>(ymd.day()), 2, "T");
    put(hms.hours().count(), 2, ":");
    put(hms.minutes().count(), 2, ":");
    put(hms.seconds().count(), 2, "Z");
    return out;
}

std::string rational(std::int32_t num, std::int32_t den) {
    return std::to_string(num) + " " + std::to_string(den);  // dcml:RationalType
}

// Indented elements, one a line.
class Writer {
   public:
    explicit Writer(std::size_t depth = 0) : depth_(depth) {}

    void open(std::string_view tag, std::string_view attributes = {}) {
        indent();
        out_ += '<';
        out_ += tag;
        out_ += attributes;
        out_ += ">\n";
        tags_.emplace_back(tag);
        ++depth_;
    }
    void close() {
        --depth_;
        indent();
        out_ += "</";
        out_ += tags_.back();
        out_ += ">\n";
        tags_.pop_back();
    }
    // `text` is escaped here.
    void leaf(std::string_view tag, std::string_view text, std::string_view attributes = {}) {
        indent();
        out_ += '<';
        out_ += tag;
        out_ += attributes;
        if (text.empty()) {
            out_ += "/>\n";
            return;
        }
        out_ += '>';
        out_ += xml_escape(text);
        out_ += "</";
        out_ += tag;
        out_ += ">\n";
    }
    // Markup as it is.
    void raw(std::string_view markup) {
        indent();
        out_ += markup;
        out_ += '\n';
    }
    [[nodiscard]] std::string take() { return std::move(out_); }

   private:
    void indent() { out_.append(2 * depth_, ' '); }

    std::string out_;
    std::vector<std::string> tags_;
    std::size_t depth_;
};

std::string xmlns(std::string_view uri, std::string_view prefix = {}) {
    std::string out = " xmlns";
    if (!prefix.empty()) {
        out += ':';
        out += prefix;
    }
    out += "=\"";
    out += uri;
    out += '"';
    return out;
}

std::string algorithm_attribute() {
    return " Algorithm=\"" + std::string(kSha1Algorithm) + "\"";
}

// --- The parts of the CPL that belong to the IAB track
// --------------------------------------------

struct TrackFile {
    IabTrackFileInfo info;
    Digest digest{};
    std::uint64_t size = 0;
};

// How much of the track file one Segment plays.
struct Span {
    std::uint64_t entry_point = 0;
    std::uint64_t duration = 0;
};

// ST 2067-3 6.1.10: an identifier of the CPL's own, and the fragment.
std::string essence_descriptor(const TrackFile& track, const ImfUuid& id, std::size_t depth,
                               bool own_namespace) {
    Writer w(depth);
    w.open("EssenceDescriptor", own_namespace ? xmlns(kCplNamespace) : std::string{});
    w.leaf("Id", to_urn(id));
    w.raw(track.info.essence_descriptor);
    w.close();
    return w.take();
}

// ST 2067-201 6.2: an IABSequence of TrackFileResourceType, at the track file's own Edit Rate.
std::string iab_sequence(const TrackFile& track, const Span& span, const ImfUuid& descriptor_id,
                         const ImfUuid& track_id, detail::UidSource& uids, std::size_t depth) {
    Writer w(depth);
    w.open("iab:IABSequence", xmlns(kIabNamespace, "iab") + xmlns(kCplNamespace));
    w.leaf("Id", to_urn(uids.uuid()));
    w.leaf("TrackId", to_urn(track_id));
    w.open("ResourceList");
    w.open("Resource", xmlns("http://www.w3.org/2001/XMLSchema-instance", "xsi") +
                           " xsi:type=\"TrackFileResourceType\"");
    w.leaf("Id", to_urn(uids.uuid()));
    w.leaf("EditRate", rational(track.info.edit_rate_num, track.info.edit_rate_den));
    w.leaf("IntrinsicDuration", std::to_string(track.info.duration));
    w.leaf("EntryPoint", std::to_string(span.entry_point));
    w.leaf("SourceDuration", std::to_string(span.duration));
    w.leaf("RepeatCount", "1");
    w.leaf("SourceEncoding", to_urn(descriptor_id));
    w.leaf("TrackFileId", to_urn(track.info.id));
    w.leaf("Hash", base64(track.digest));
    w.leaf("HashAlgorithm", "", algorithm_attribute());
    w.close();
    w.close();
    w.close();
    return w.take();
}

// ST 2067-3:2016 6.1.8: Table 4's kinds need their own scope; the others are in the default one.
std::string content_kind_scope(std::string_view kind) {
    if (kind == "supplemental" || kind == "documentary") {
        return " scope=\"http://www.smpte-ra.org/schemas/2067-3/2016#content-kind\"";
    }
    return {};
}

std::string new_cpl(const TrackFile& track, const PackageOptions& options, std::string_view title,
                    const ImfUuid& id, std::string_view date, detail::UidSource& uids) {
    const auto descriptor_id = uids.uuid();
    const auto track_id = uids.uuid();
    Writer w;
    w.open("CompositionPlaylist", xmlns(kCplNamespace));
    w.leaf("Id", to_urn(id));
    if (!options.annotation.empty()) {
        w.leaf("Annotation", options.annotation);
    }
    w.leaf("IssueDate", date);
    w.leaf("Issuer", options.issuer);
    w.leaf("Creator", options.creator);
    w.leaf("ContentTitle", title);
    if (!options.content_kind.empty()) {
        w.leaf("ContentKind", options.content_kind, content_kind_scope(options.content_kind));
    }
    w.open("EssenceDescriptorList");
    auto text = w.take() + essence_descriptor(track, descriptor_id, 2, false);
    w.close();
    w.leaf("EditRate", rational(track.info.edit_rate_num, track.info.edit_rate_den));
    auto languages = options.languages;
    if (languages.empty() && !track.info.spoken_language.empty()) {
        languages.push_back(track.info.spoken_language);
    }
    if (!languages.empty()) {
        w.open("LocaleList");
        w.open("Locale");
        w.open("LanguageList");
        for (const auto& language : languages) {
            w.leaf("Language", language);
        }
        w.close();
        w.close();
        w.close();
    }
    if (!options.application_ids.empty()) {
        std::string list;
        for (const auto& application : options.application_ids) {
            list += (list.empty() ? "" : " ") + application;
        }
        w.open("ExtensionProperties");
        w.leaf("cc:ApplicationIdentification", list, xmlns(kCoreNamespace, "cc"));
        w.close();
    }
    w.open("SegmentList");
    w.open("Segment");
    w.leaf("Id", to_urn(uids.uuid()));
    w.open("SequenceList");
    text += w.take() + iab_sequence(track, {.entry_point = 0, .duration = track.info.duration},
                                    descriptor_id, track_id, uids, 4);
    w.close();
    w.close();
    w.close();
    w.close();
    return std::string(kXmlHeader) + text + w.take();
}

// --- A new version of an existing CPL
// -------------------------------------------------------------

// Changes to a text, each at a place in the original.
class Edits {
   public:
    void replace(std::size_t begin, std::size_t end, std::string text) {
        edits_.push_back({.begin = begin, .end = end, .text = std::move(text)});
    }
    void insert(std::size_t at, std::string text) { replace(at, at, std::move(text)); }

    [[nodiscard]] std::string apply(std::string_view original) {
        std::ranges::stable_sort(edits_, {}, &Edit::begin);
        std::string out;
        std::size_t at = 0;
        for (const auto& edit : edits_) {
            out += original.substr(at, edit.begin - at);
            out += edit.text;
            at = edit.end;
        }
        out += original.substr(at);
        return out;
    }

   private:
    struct Edit {
        std::size_t begin = 0;
        std::size_t end = 0;
        std::string text;
    };
    std::vector<Edit> edits_;
};

class BaseCpl {
   public:
    BaseCpl(std::string_view text, std::vector<XmlElement> elements)
        : text_(text), elements_(std::move(elements)), children_(elements_.size()) {
        for (std::size_t i = 1; i < elements_.size(); ++i) {
            children_[elements_[i].parent].push_back(i);
        }
    }

    [[nodiscard]] const XmlElement& at(std::size_t i) const { return elements_[i]; }
    [[nodiscard]] const std::vector<std::size_t>& children(std::size_t i) const {
        return children_[i];
    }

    // The child of `parent` with this name in the CPL's namespace.
    [[nodiscard]] std::optional<std::size_t> child(std::size_t parent,
                                                   std::string_view name) const {
        const auto it = std::ranges::find_if(children_[parent], [&](std::size_t i) {
            return elements_[i].name == name && elements_[i].ns == kCplNamespace;
        });
        return it == children_[parent].end() ? std::nullopt : std::optional(*it);
    }

    // The text of an element that has no elements in it, without the space around it.
    [[nodiscard]] std::string_view content(std::size_t i) const {
        auto text = text_.substr(elements_[i].content_begin,
                                 elements_[i].content_end - elements_[i].content_begin);
        constexpr std::string_view kSpace = " \t\r\n";
        const auto first = text.find_first_not_of(kSpace);
        if (first == std::string_view::npos) {
            return {};
        }
        return text.substr(first, text.find_last_not_of(kSpace) - first + 1);
    }

   private:
    std::string_view text_;
    std::vector<XmlElement> elements_;
    std::vector<std::vector<std::size_t>> children_;
};

struct Rate {
    std::uint64_t num = 0;
    std::uint64_t den = 0;
    bool operator==(const Rate&) const = default;
};

std::optional<std::uint64_t> number(std::string_view text) {
    std::uint64_t v = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), v);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return v;
}

// dcml:RationalType, two integers with space between them. A rate past 32 bits is not a rate.
std::optional<Rate> rate_of(std::string_view text) {
    const auto space = text.find_first_of(" \t\r\n");
    if (space == std::string_view::npos) {
        return std::nullopt;
    }
    const auto num = number(text.substr(0, space));
    const auto den =
        number(text.substr(std::min(text.find_first_not_of(" \t\r\n", space), text.size())));
    constexpr std::uint64_t kMost = std::numeric_limits<std::uint32_t>::max();
    if (!num || !den || *num == 0 || *den == 0 || *num > kMost || *den > kMost) {
        return std::nullopt;
    }
    return Rate{.num = *num, .den = *den};
}

// The length of a Main Image sequence in its own Edit Units (ST 2067-3 7.3 and 7.4), and their
// rate.
std::expected<std::pair<std::uint64_t, Rate>, PackageError> sequence_length(
    const BaseCpl& cpl, std::size_t sequence, const Rate& composition_rate) {
    const auto bad = std::unexpected(PackageError::kBaseNotCpl);
    const auto list = cpl.child(sequence, "ResourceList");
    if (!list) {
        return bad;
    }
    std::optional<Rate> rate;
    std::uint64_t total = 0;
    for (const auto resource : cpl.children(*list)) {
        const auto field = [&](std::string_view name,
                               std::uint64_t absent) -> std::optional<std::uint64_t> {
            const auto element = cpl.child(resource, name);
            return element ? number(cpl.content(*element)) : std::optional(absent);
        };
        const auto edit_rate = cpl.child(resource, "EditRate");
        const auto this_rate =
            edit_rate ? rate_of(cpl.content(*edit_rate)) : std::optional(composition_rate);
        const auto intrinsic = field("IntrinsicDuration", 0);
        const auto entry = field("EntryPoint", 0);
        const auto repeat = field("RepeatCount", 1);
        if (!this_rate || !intrinsic || !entry || !repeat || *entry > *intrinsic) {
            return bad;
        }
        const auto source = field("SourceDuration", *intrinsic - *entry);
        // The limit keeps every product and sum here inside 64 bits: 2^31 frames is over two years.
        constexpr std::uint64_t kMost = 1ULL << 31;
        if (!source || *source > kMost || *repeat > kMost || *source * *repeat > kMost - total) {
            return bad;
        }
        // ST 2067-2 6.2 keeps the picture's rate the same in a composition.
        if (rate && *rate != *this_rate) {
            return bad;
        }
        rate = this_rate;
        total += *source * *repeat;
    }
    if (!rate || total == 0) {
        return bad;
    }
    return std::pair{total, *rate};
}

struct NewVersion {
    std::string text;
    std::string title;  // as written in the document, already escaped
};

std::expected<NewVersion, PackageError> add_to_cpl(std::string_view base, const TrackFile& track,
                                                   const PackageOptions& options,
                                                   std::string_view title, const ImfUuid& id,
                                                   std::string_view date, detail::UidSource& uids) {
    auto elements = detail::scan_xml(base);
    if (!elements) {
        return std::unexpected(PackageError::kBaseNotXml);
    }
    const BaseCpl cpl(base, std::move(*elements));
    if (cpl.at(0).name != "CompositionPlaylist" || cpl.at(0).ns != kCplNamespace) {
        return std::unexpected(PackageError::kBaseNotCpl);
    }
    const auto old_id = cpl.child(0, "Id");
    const auto old_date = cpl.child(0, "IssueDate");
    const auto old_title = cpl.child(0, "ContentTitle");
    const auto edit_rate = cpl.child(0, "EditRate");
    const auto segment_list = cpl.child(0, "SegmentList");
    if (!old_id || !old_date || !old_title || !edit_rate || !segment_list) {
        return std::unexpected(PackageError::kBaseNotCpl);
    }
    const auto composition_rate = rate_of(cpl.content(*edit_rate));
    if (!composition_rate) {
        return std::unexpected(PackageError::kBaseNotCpl);
    }

    Edits edits;
    const auto set_content = [&](std::size_t element, std::string text) {
        edits.replace(cpl.at(element).content_begin, cpl.at(element).content_end, std::move(text));
    };
    const auto remove = [&](std::string_view name, std::string_view ns = kCplNamespace) {
        for (const auto i : cpl.children(0)) {
            if (cpl.at(i).name == name && cpl.at(i).ns == ns) {
                edits.replace(cpl.at(i).begin, cpl.at(i).end, {});
            }
        }
    };
    set_content(*old_id, to_urn(id));
    set_content(*old_date, std::string(date));
    if (!title.empty()) {
        set_content(*old_title, xml_escape(title));
    }
    if (!options.annotation.empty()) {
        remove("Annotation");
        edits.insert(cpl.at(*old_id).end, "\n  <Annotation" + xmlns(kCplNamespace) + ">" +
                                              xml_escape(options.annotation) + "</Annotation>");
    }
    remove("Issuer");
    remove("Creator");
    remove("ContentVersionList");
    remove("Signer");
    remove("Signature", kDsigNamespace);
    Writer who(1);
    who.leaf("Issuer", options.issuer, xmlns(kCplNamespace));
    who.leaf("Creator", options.creator, xmlns(kCplNamespace));
    edits.insert(cpl.at(*old_date).end, "\n" + who.take());

    const auto descriptor_id = uids.uuid();
    if (const auto list = cpl.child(0, "EssenceDescriptorList");
        list && !cpl.children(*list).empty()) {
        edits.insert(cpl.at(cpl.children(*list).back()).end,
                     "\n" + essence_descriptor(track, descriptor_id, 2, true));
    } else {
        // The list goes before the CompositionTimecode, or the EditRate when there is none.
        if (list) {
            remove("EssenceDescriptorList");
        }
        const auto before = cpl.child(0, "CompositionTimecode").value_or(*edit_rate);
        edits.insert(cpl.at(before).begin, "<EssenceDescriptorList" + xmlns(kCplNamespace) + ">\n" +
                                               essence_descriptor(track, descriptor_id, 2, false) +
                                               "  </EssenceDescriptorList>\n  ");
    }

    // One IABSequence in every Segment, all with one TrackId (ST 2067-3 6.9.3), and each as long as
    // the Segment's pictures (7.2).
    const auto track_id = uids.uuid();
    std::uint64_t played = 0;
    std::size_t segments = 0;
    for (const auto segment : cpl.children(*segment_list)) {
        if (cpl.at(segment).name != "Segment" || cpl.at(segment).ns != kCplNamespace) {
            continue;
        }
        const auto list = cpl.child(segment, "SequenceList");
        if (!list) {
            return std::unexpected(PackageError::kBaseNotCpl);
        }
        // The Main Image sequence of any edition of ST 2067-2.
        const auto& sequences = cpl.children(*list);
        const auto image = std::ranges::find_if(sequences, [&](std::size_t i) {
            return cpl.at(i).name == "MainImageSequence" && cpl.at(i).ns.contains("/2067-2/");
        });
        if (image == sequences.end()) {
            return std::unexpected(PackageError::kBaseNoMainImage);
        }
        const auto length = sequence_length(cpl, *image, *composition_rate);
        if (!length) {
            return std::unexpected(length.error());
        }
        const auto& [units, rate] = *length;
        const auto up = static_cast<std::uint64_t>(track.info.edit_rate_num) * rate.den;
        const auto down = static_cast<std::uint64_t>(track.info.edit_rate_den) * rate.num;
        if (up % down != 0) {
            return std::unexpected(PackageError::kBaseEditRate);
        }
        const auto per_unit = up / down;
        if (units > (track.info.duration - played) / per_unit) {
            return std::unexpected(PackageError::kBaseDuration);
        }
        const Span span{.entry_point = played, .duration = units * per_unit};
        played += span.duration;
        ++segments;
        edits.insert(cpl.at(sequences.back()).end,
                     "\n" + iab_sequence(track, span, descriptor_id, track_id, uids, 4));
    }
    if (segments == 0) {
        return std::unexpected(PackageError::kBaseNotCpl);
    }
    if (played != track.info.duration) {
        return std::unexpected(PackageError::kBaseDuration);
    }
    return NewVersion{
        .text = edits.apply(base),
        .title = title.empty() ? std::string(cpl.content(*old_title)) : xml_escape(title)};
}

// --- The Packing List and the Asset Map
// -------------------------------------------------------------

struct Asset {
    ImfUuid id{};
    std::string file;
    std::string_view type;  // a media type (RFC 2046)
    Digest digest{};
    std::uint64_t size = 0;
};

// ST 2067-2:2020 7.3 and Annex J. `annotation` is already escaped.
std::string packing_list(const ImfUuid& id, std::span<const Asset> assets,
                         const PackageOptions& options, std::string_view annotation,
                         std::string_view date) {
    Writer w;
    w.open("PackingList", xmlns(kPklNamespace));
    w.leaf("Id", to_urn(id));
    w.raw("<AnnotationText>" + std::string(annotation) + "</AnnotationText>");
    w.leaf("IssueDate", date);
    w.leaf("Issuer", options.issuer);
    w.leaf("Creator", options.creator);
    w.open("AssetList");
    for (const auto& asset : assets) {
        w.open("Asset");
        w.leaf("Id", to_urn(asset.id));
        w.leaf("Hash", base64(asset.digest));
        w.leaf("Size", std::to_string(asset.size));
        w.leaf("Type", asset.type);
        w.leaf("OriginalFileName", asset.file);
        w.leaf("HashAlgorithm", "", algorithm_attribute());
        w.close();
    }
    w.close();
    w.close();
    return std::string(kXmlHeader) + w.take();
}

// ST 429-9:2014: one volume, one chunk an asset (5.4, 6.4).
std::string asset_map(const ImfUuid& id, const Asset& packing_list, std::span<const Asset> assets,
                      const PackageOptions& options, std::string_view date) {
    Writer w;
    w.open("AssetMap", xmlns(kAssetMapNamespace));
    w.leaf("Id", to_urn(id));
    w.leaf("Creator", options.creator);
    w.leaf("VolumeCount", "1");
    w.leaf("IssueDate", date);
    w.leaf("Issuer", options.issuer);
    w.open("AssetList");
    const auto asset = [&](const Asset& a, bool is_packing_list) {
        w.open("Asset");
        w.leaf("Id", to_urn(a.id));
        if (is_packing_list) {
            w.leaf("PackingList", "true");  // 6.3
        }
        w.open("ChunkList");
        w.open("Chunk");
        w.leaf("Path", a.file);
        w.leaf("VolumeIndex", "1");
        w.leaf("Offset", "0");
        w.leaf("Length", std::to_string(a.size));
        w.close();
        w.close();
        w.close();
    };
    asset(packing_list, true);
    for (const auto& a : assets) {
        asset(a, false);
    }
    w.close();
    w.close();
    return std::string(kXmlHeader) + w.take();
}

// --- Files
// --------------------------------------------------------------------------------------------

Digest digest_of(std::string_view text) {
    detail::Sha1Stream sha1;
    sha1.update(std::as_bytes(std::span(text)));
    return sha1.finish();
}

std::expected<TrackFile, PackageError> read_track_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected(PackageError::kCannotOpen);
    }
    auto info = read_iab_track_file_info(in);
    if (!info) {
        return std::unexpected(info.error());
    }
    TrackFile track{.info = std::move(*info), .digest = {}, .size = 0};
    in.clear();
    in.seekg(0);
    detail::Sha1Stream sha1;
    std::vector<std::byte> buffer(1U << 20);
    while (in) {
        in.read(reinterpret_cast<char*>(buffer.data()),
                static_cast<std::streamsize>(buffer.size()));
        const auto got = static_cast<std::size_t>(in.gcount());
        sha1.update(std::span(buffer).first(got));
        track.size += got;
    }
    if (in.bad() || track.size == 0) {
        return std::unexpected(PackageError::kCannotOpen);
    }
    track.digest = sha1.finish();
    return track;
}

std::expected<std::string, PackageError> read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return std::unexpected(PackageError::kCannotOpen);
    }
    const auto size = static_cast<std::streamoff>(in.tellg());
    if (size < 0) {
        return std::unexpected(PackageError::kCannotOpen);
    }
    if (static_cast<std::uintmax_t>(size) > kMaxBaseBytes) {
        return std::unexpected(PackageError::kBaseNotXml);
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    in.seekg(0);
    in.read(text.data(), static_cast<std::streamsize>(size));
    if (in.gcount() != size) {
        return std::unexpected(PackageError::kCannotOpen);
    }
    return text;
}

// Writes documents that are not there yet, and takes them away again unless keep() is called.
class NewFiles {
   public:
    explicit NewFiles(fs::path directory) : directory_(std::move(directory)) {}
    NewFiles(const NewFiles&) = delete;
    NewFiles& operator=(const NewFiles&) = delete;
    NewFiles(NewFiles&&) = delete;
    NewFiles& operator=(NewFiles&&) = delete;
    ~NewFiles() {
        for (const auto& path : written_) {
            std::error_code ignored;
            fs::remove(path, ignored);
        }
    }

    [[nodiscard]] bool write(std::string_view name, std::string_view text) {
        const auto path = directory_ / name;
        std::ofstream out(path, std::ios::binary | std::ios::noreplace);
        if (!out) {
            return false;
        }
        written_.push_back(path);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        return static_cast<bool>(out);
    }
    void keep() { written_.clear(); }

   private:
    fs::path directory_;
    std::vector<fs::path> written_;
};

// ST 429-9:2014 A.2. A name of only periods is a directory, not a file.
bool is_asset_file_name(std::string_view name) {
    return !name.empty() && name.size() <= kMaxPathLength &&
           name.find_first_not_of('.') != std::string_view::npos &&
           std::ranges::all_of(name, [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                      c == '-' || c == '_' || c == '.';
           });
}

std::optional<PackageError> check(const PackageOptions& options) {
    const auto text = [](const std::string& t) { return detail::is_xml_text(t); };
    if (!text(options.content_title) || !text(options.annotation) || !text(options.issuer) ||
        !text(options.creator) || !text(options.content_kind) ||
        !std::ranges::all_of(options.languages, text) ||
        !std::ranges::all_of(options.application_ids, text)) {
        return PackageError::kBadText;
    }
    // The element is a list separated by spaces.
    if (std::ranges::any_of(options.application_ids, [](const std::string& id) {
            return id.empty() || id.find_first_of(" \t\r\n") != std::string::npos;
        })) {
        return PackageError::kBadApplicationId;
    }
    return std::nullopt;
}

}  // namespace

std::string_view describe(PackageError error) {
    switch (error) {
        case PackageError::kCannotOpen:
            return "the file could not be read";
        case PackageError::kNotMxf:
            return "the track file is not an MXF file";
        case PackageError::kBadMetadata:
            return "the MXF header metadata is damaged";
        case PackageError::kNoIabDescriptor:
            return "the MXF file is not an IAB track file (it has no IAB essence descriptor)";
        case PackageError::kNoDuration:
            return "the IAB essence descriptor has no edit rate or no duration";
        case PackageError::kBadFileName:
            return "the track file's name must have at most 100 characters, out of a-z, A-Z, 0-9, "
                   "'-', '_' and '.'";
        case PackageError::kBadText:
            return "the text is not UTF-8, or has a character that XML cannot carry";
        case PackageError::kBadApplicationId:
            return "an application identifier must be a URI without spaces";
        case PackageError::kPackageExists:
            return "the directory already has an ASSETMAP.xml";
        case PackageError::kCannotWrite:
            return "a document of the package could not be written";
        case PackageError::kBaseNotXml:
            return "the base CPL is not a well-formed XML document in UTF-8";
        case PackageError::kBaseNotCpl:
            return "the base CPL is not a valid composition playlist of SMPTE ST 2067-3:2016";
        case PackageError::kBaseNoMainImage:
            return "a segment of the base CPL has no main image sequence";
        case PackageError::kBaseEditRate:
            return "the IAB frame rate is not a whole multiple of the base CPL's picture rate";
        case PackageError::kBaseDuration:
            return "the IAB track is not as long as the base CPL's pictures";
    }
    return "unknown error";
}

std::expected<PackageResult, PackageError> write_imf_package(const std::string& directory,
                                                             const std::string& track_file,
                                                             const PackageOptions& options) {
    if (!is_asset_file_name(track_file)) {
        return std::unexpected(PackageError::kBadFileName);
    }
    if (const auto refused = check(options)) {
        return std::unexpected(*refused);
    }
    const fs::path root(directory);
    std::error_code error;
    if (fs::exists(root / kAssetMapName, error)) {
        return std::unexpected(PackageError::kPackageExists);
    }
    const auto track = read_track_file(root / track_file);
    if (!track) {
        return std::unexpected(track.error());
    }

    // The constant keeps these apart from the UUIDs that write_mxf_iab() draws from the same seed.
    detail::UidSource uids(detail::UidSource::seed_or_random(options.uid_seed) ^
                           0x494D465061636B67ULL);
    const auto cpl_id = uids.uuid();
    const auto pkl_id = uids.uuid();
    const auto asset_map_id = uids.uuid();
    const auto date = date_time(options.issue_date.value_or(
        std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now())));

    auto title = options.content_title.empty() ? track->info.title : options.content_title;
    std::string cpl;
    std::string annotation;
    if (options.base_cpl) {
        const auto base = read_text(*options.base_cpl);
        if (!base) {
            return std::unexpected(base.error());
        }
        // An empty title keeps the base's own.
        auto version =
            add_to_cpl(*base, *track, options, options.content_title, cpl_id, date, uids);
        if (!version) {
            return std::unexpected(version.error());
        }
        cpl = std::move(version->text);
        annotation = std::move(version->title);
    } else {
        if (title.empty()) {
            title = track_file.substr(0, track_file.rfind('.'));
        }
        cpl = new_cpl(*track, options, title, cpl_id, date, uids);
        annotation = xml_escape(title);
    }

    PackageResult result;
    result.track_file = track->info;
    result.cpl_file = "CPL_" + to_urn(cpl_id).substr(9) + ".xml";
    result.pkl_file = "PKL_" + to_urn(pkl_id).substr(9) + ".xml";
    result.asset_map_file = kAssetMapName;
    result.has_main_image = options.base_cpl.has_value();

    const std::array assets{Asset{.id = track->info.id,
                                  .file = track_file,
                                  .type = "application/mxf",
                                  .digest = track->digest,
                                  .size = track->size},
                            Asset{.id = cpl_id,
                                  .file = result.cpl_file,
                                  .type = "text/xml",
                                  .digest = digest_of(cpl),
                                  .size = cpl.size()}};
    const auto pkl = packing_list(pkl_id, assets, options, annotation, date);
    const Asset pkl_asset{.id = pkl_id,
                          .file = result.pkl_file,
                          .type = "text/xml",
                          .digest = {},
                          .size = pkl.size()};

    NewFiles files(root);
    if (!files.write(result.cpl_file, cpl) || !files.write(result.pkl_file, pkl) ||
        !files.write(kAssetMapName, asset_map(asset_map_id, pkl_asset, assets, options, date))) {
        return std::unexpected(PackageError::kCannotWrite);
    }
    files.keep();
    return result;
}

}  // namespace iclforge::iab
