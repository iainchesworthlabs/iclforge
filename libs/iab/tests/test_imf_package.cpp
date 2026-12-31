#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "platform/process.hpp"

#include "iclforge/base/crypto/sha1.hpp"
#include "iclforge/iab/imf_package.hpp"
#include "iclforge/iab/mxf.hpp"

// The IMF package writer: what it reads out of an IAB Track File, the three documents against each
// other and against the file they describe, and the new version of a composition that has pictures.
//
// The RegXML fragment is compared with what a program that is not ours makes of the same file. The
// documents were also held to the SMPTE schemas and to Netflix Photon by hand; docs/verification.md
// has the commands.

namespace iab = iclforge::iab;
namespace fs = std::filesystem;

namespace {

constexpr std::uint8_t kRate24 = 0x0;
constexpr std::uint8_t kRate48 = 0x3;

// A directory of its own for each test case, empty at the start.
fs::path scratch(std::string_view name) {
    const auto dir = fs::path{ICLFORGE_TEST_SCRATCH_DIR} /
                     ("imf_" + std::string(name) + "_" + iclforge::test::platform::process_id());
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string slurp(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in);
    return {std::istreambuf_iterator<char>(in), {}};
}

void spit(const fs::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(out);
}

std::vector<iab::IABitstreamFrame> frames(std::size_t count, std::uint8_t rate) {
    iab::IaFrame frame;
    frame.version = 1;
    frame.sample_rate = 48000;
    frame.bit_depth = 24;
    frame.frame_rate_code = rate;
    return std::vector<iab::IABitstreamFrame>(count, {.preamble = {}, .frame = frame});
}

iab::MxfWriteOptions mxf_options() {
    iab::MxfWriteOptions options;
    options.timestamp =
        std::chrono::sys_seconds{std::chrono::seconds{1'767'225'600}};  // 2026-01-01T00:00:00Z
    options.uid_seed = 12345;
    options.title = "Caf\xC3\xA9 <1> & 2";
    options.spoken_language = "en-US";
    options.use_class = "FCMP";
    options.max_object_count = false;
    return options;
}

void write_track(const fs::path& path, std::size_t count = 3, std::uint8_t rate = kRate24) {
    REQUIRE(iab::write_mxf_iab(path.string(), frames(count, rate), mxf_options()));
}

iab::PackageOptions package_options() {
    iab::PackageOptions options;
    options.issue_date = std::chrono::sys_seconds{std::chrono::seconds{1'767'225'600}};
    options.uid_seed = 7;
    return options;
}

// The text between the first <tag...> at or after `from` and its end tag.
std::string between(std::string_view text, const std::string& tag, std::size_t from = 0) {
    auto start = text.find("<" + tag + ">", from);
    if (start == std::string_view::npos) {
        start = text.find("<" + tag + " ", from);
    }
    REQUIRE(start != std::string_view::npos);
    start = text.find('>', start) + 1;
    const auto end = text.find("</" + tag + ">", start);
    REQUIRE(end != std::string_view::npos);
    return std::string(text.substr(start, end - start));
}

std::size_t count_of(std::string_view text, std::string_view what) {
    std::size_t n = 0;
    for (auto at = text.find(what); at != std::string_view::npos;
         at = text.find(what, at + what.size())) {
        ++n;
    }
    return n;
}

std::string base64_sha1(std::string_view data) {
    const auto digest = iclforge::base::crypto::sha1(std::as_bytes(std::span(data)));
    static constexpr std::string_view kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string bits;
    for (const auto b : digest) {
        for (int i = 7; i >= 0; --i) {
            bits.push_back((std::to_integer<unsigned>(b) >> i & 1U) != 0 ? '1' : '0');
        }
    }
    bits.append(8, '0');  // 160 bits and 8 of padding make 28 characters, the last of them '='
    std::string out;
    for (std::size_t i = 0; i < 162; i += 6) {
        out.push_back(
            kAlphabet[static_cast<std::size_t>(std::stoul(bits.substr(i, 6), nullptr, 2))]);
    }
    return out + "=";
}

std::set<std::string> names_in(const fs::path& dir) {
    std::set<std::string> out;
    for (const auto& entry : fs::directory_iterator(dir)) {
        out.insert(entry.path().filename().string());
    }
    return out;
}

// --- A composition with pictures: a prefix for every element, two Segments ----------------------

struct Segment {
    std::string resource;  // the fields between IntrinsicDuration and SourceEncoding
};

std::string base_cpl(const std::vector<Segment>& segments, const std::string& edit_rate = "24 1",
                     const std::string& descriptors =
                         "<c:EssenceDescriptorList><c:EssenceDescriptor><c:Id>urn:uuid:5</c:Id></"
                         "c:EssenceDescriptor>"
                         "</c:EssenceDescriptorList>") {
    std::string text =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!-- <c:Id>not this one</c:Id> -->\n"
        "<c:CompositionPlaylist xmlns:c=\"http://www.smpte-ra.org/schemas/2067-3/2016\" "
        "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">\n"
        "  <c:Id>urn:uuid:old</c:Id>\n  <c:Annotation>old note</c:Annotation>\n"
        "  <c:IssueDate>2020-01-01T00:00:00Z</c:IssueDate>\n"
        "  <c:Issuer>Someone else</c:Issuer>\n  <c:Creator>Other tool</c:Creator>\n"
        "  <c:ContentTitle>Film &amp; more</c:ContentTitle>\n"
        "  "
        "<c:ContentVersionList><c:ContentVersion><c:Id>urn:v:1</c:Id></c:ContentVersion></"
        "c:ContentVersionList>\n  " +
        descriptors + "\n  <c:EditRate>" + edit_rate + "</c:EditRate>\n  <c:SegmentList>\n";
    for (const auto& segment : segments) {
        text +=
            "    <c:Segment><c:Id>urn:uuid:s</c:Id><c:SequenceList>"
            "<k:MainImageSequence "
            "xmlns:k=\"http://www.smpte-ra.org/ns/2067-2/2020\"><c:Id>urn:uuid:q</c:Id>"
            "<c:TrackId>urn:uuid:t</c:TrackId><c:ResourceList>"
            "<c:Resource xsi:type=\"c:TrackFileResourceType\">" +
            segment.resource +
            "</c:Resource></c:ResourceList></k:MainImageSequence></c:SequenceList></c:Segment>\n";
    }
    return text +
           "  </c:SegmentList>\n  <c:Signer/>\n"
           "  <d:Signature "
           "xmlns:d=\"http://www.w3.org/2000/09/xmldsig#\"><d:SignedInfo/></d:Signature>\n"
           "</c:CompositionPlaylist>\n";
}

std::string resource(const std::string& intrinsic, const std::string& rest = {}) {
    return "<c:IntrinsicDuration>" + intrinsic + "</c:IntrinsicDuration>" + rest;
}

std::expected<iab::PackageResult, iab::PackageError> with_base(const fs::path& dir,
                                                               std::string_view cpl) {
    const auto base = dir.parent_path() / (dir.filename().string() + "_base.xml");
    spit(base, cpl);
    auto options = package_options();
    options.base_cpl = base.string();
    auto result = iab::write_imf_package(dir.string(), "iab.mxf", options);
    fs::remove(base);
    return result;
}

}  // namespace

TEST_CASE("an IAB track file's identity, length and descriptor are read from its header",
          "[iab][imf]") {
    const auto dir = scratch("info");
    write_track(dir / "iab.mxf");
    const auto info = iab::read_iab_track_file_info((dir / "iab.mxf").string());
    REQUIRE(info);

    // The File Package's UMID is written with the file: 12 bytes of label, 13 00 00 00, the UUID.
    const auto bytes = slurp(dir / "iab.mxf");
    const std::string umid_label("\x06\x0A\x2B\x34\x01\x01\x01\x05\x01\x01\x0F\x20\x13\x00\x00\x00",
                                 16);
    std::set<std::string> material_numbers;
    for (auto at = bytes.find(umid_label); at != std::string::npos;
         at = bytes.find(umid_label, at + 1)) {
        material_numbers.insert(bytes.substr(at + 16, 16));
    }
    CHECK(material_numbers.size() == 2);  // the Material Package's, and the File Package's
    CHECK(material_numbers.contains(std::string(info->id.begin(), info->id.end())));

    CHECK(info->edit_rate_num == 24);
    CHECK(info->edit_rate_den == 1);
    CHECK(info->duration == 3);
    CHECK(info->title == "Caf\xC3\xA9 <1> & 2");
    CHECK(info->spoken_language == "en-US");
    CHECK(info->unknown_items == 0);

    // What regxmllib 1.2.0 (com.sandflow.smpte.tools.RegXMLDump -ed, with the SMPTE registers of
    // Photon 5.0.1) writes for this file, without the comments and the space between the tags.
    CHECK(iab::to_urn(info->id) == "urn:uuid:a011d1a9-5882-4122-adf8-13f7e5dc6e34");
    CHECK(
        info->essence_descriptor ==
        "<r0:IABEssenceDescriptor xmlns:r0=\"http://www.smpte-ra.org/reg/395/2014/13/1/aaf\" "
        "xmlns:r1=\"http://www.smpte-ra.org/reg/335/2012\">"
        "<r1:InstanceID>urn:uuid:24558fa2-d8dd-4e1b-ba88-eb4272590e70</r1:InstanceID>"
        "<r1:LinkedGenerationID>urn:uuid:1d72e680-bc57-4a1e-8a42-3f5c7e0e162d</"
        "r1:LinkedGenerationID>"
        "<r1:SubDescriptors>"
        "<r0:IABSoundfieldLabelSubDescriptor>"
        "<r1:InstanceID>urn:uuid:021ebddb-c373-4271-97ef-9b94aac0cece</r1:InstanceID>"
        "<r1:LinkedGenerationID>urn:uuid:1d72e680-bc57-4a1e-8a42-3f5c7e0e162d</"
        "r1:LinkedGenerationID>"
        "<r1:MCALabelDictionaryID>urn:smpte:ul:060e2b34.0401010d.03020221.00000000</"
        "r1:MCALabelDictionaryID>"
        "<r1:MCALinkID>urn:uuid:a6d0844b-b592-466f-921f-2bab3a045179</r1:MCALinkID>"
        "<r1:MCATagSymbol>IAB</r1:MCATagSymbol>"
        "<r1:MCATagName>IAB</r1:MCATagName>"
        "<r1:RFC5646SpokenLanguage>en-US</r1:RFC5646SpokenLanguage>"
        "<r1:MCATitle>Caf\xC3\xA9"
        " &lt;1&gt; &amp; 2</r1:MCATitle>"
        "<r1:MCAUseClass>FCMP</r1:MCAUseClass>"
        "</r0:IABSoundfieldLabelSubDescriptor>"
        "</r1:SubDescriptors>"
        "<r1:SampleRate>24/1</r1:SampleRate>"
        "<r1:EssenceLength>3</r1:EssenceLength>"
        "<r1:ContainerFormat>urn:smpte:ul:060e2b34.0401010d.0d010301.021d0101</r1:ContainerFormat>"
        "<r1:AudioSampleRate>48000/1</r1:AudioSampleRate>"
        "<r1:Locked>False</r1:Locked>"
        "<r1:ElectrospatialFormulation>ElectroSpatialFormulation_MultiChannelMode</"
        "r1:ElectrospatialFormulation>"
        "<r1:ChannelCount>0</r1:ChannelCount>"
        "<r1:QuantizationBits>24</r1:QuantizationBits>"
        "<r1:SoundCompression>urn:smpte:ul:060e2b34.04010105.0e090604.00000000</"
        "r1:SoundCompression>"
        "<r1:ReferenceImageEditRate>24/1</r1:ReferenceImageEditRate>"
        "<r1:ReferenceAudioAlignmentLevel>-20</r1:ReferenceAudioAlignmentLevel>"
        "</r0:IABEssenceDescriptor>");
}

TEST_CASE("the descriptor of an IMF package has the items that ST 2067-201:2026 added",
          "[iab][imf]") {
    auto all = frames(1, kRate24);
    iab::BedDefinition bed;
    bed.meta_id = 4;
    bed.channels.push_back(
        {.channel_id = 0x2, .audio_data_id = 1, .gain = 1.0, .decorrelation = std::nullopt});
    bed.description.dialog = true;
    bed.description.text = "main \xF0\x9F\x8E\xAC";
    all.front().frame.beds.push_back(bed);
    iab::AudioDataPcm pcm;
    pcm.audio_data_id = 1;
    pcm.samples.assign(*iab::sample_count(kRate24, false), 0.0F);
    all.front().frame.audio_pcm.push_back(pcm);
    const auto bytes = iab::write_mxf_iab(all);
    REQUIRE(bytes);
    std::istringstream in(std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    const auto info = iab::read_iab_track_file_info(in);
    REQUIRE(info);
    CHECK(info->unknown_items == 0);
    const auto sub = between(info->essence_descriptor, "r0:IABChannelSubDescriptor");
    CHECK(between(sub, "r1:IABBedMetaID") == "4");
    CHECK(between(sub, "r1:IABChannelID") == "2");
    CHECK(between(sub, "r1:IABAudioDescription") == "130");  // dialog, and a text follows
    CHECK(between(sub, "r1:IABAudioDescriptionText") == "main \xF0\x9F\x8E\xAC");
    CHECK(between(info->essence_descriptor, "r1:IABMaxObjectCount") == "0");
}

TEST_CASE("a file that is not an IAB track file is refused by what is wrong with it",
          "[iab][imf]") {
    const auto info_of = [](const std::string& bytes) {
        std::istringstream in(bytes);
        return iab::read_iab_track_file_info(in);
    };
    CHECK(iab::read_iab_track_file_info("no/such/file.mxf").error() ==
          iab::PackageError::kCannotOpen);
    CHECK(info_of("").error() == iab::PackageError::kNotMxf);
    CHECK(info_of("RIFF and so on, long enough").error() == iab::PackageError::kNotMxf);

    const auto dir = scratch("damaged");
    write_track(dir / "iab.mxf");
    const auto whole = slurp(dir / "iab.mxf");
    // Cut anywhere before the partition that follows the metadata, the file has no usable header.
    const std::string body_partition(
        "\x06\x0E\x2B\x34\x02\x05\x01\x01\x0D\x01\x02\x01\x01\x03\x04\x00", 16);
    const auto end = whole.find(body_partition);
    REQUIRE(end != std::string::npos);
    for (std::size_t cut = 0; cut <= end; cut += 7) {
        const auto info = info_of(whole.substr(0, cut));
        REQUIRE_FALSE(info.has_value());
        CHECK((info.error() == iab::PackageError::kNotMxf ||
               info.error() == iab::PackageError::kBadMetadata));
    }

    // The IAB descriptor's key changed to that of a Wave Audio Descriptor (48h).
    auto other = whole;
    const std::string descriptor("\x06\x0E\x2B\x34\x02\x53\x01\x01\x0D\x01\x01\x01\x01\x01\x7B\x00",
                                 16);
    const auto at = other.find(descriptor);
    REQUIRE(at != std::string::npos);
    other[at + 14] = '\x48';
    CHECK(info_of(other).error() == iab::PackageError::kNoIabDescriptor);

    // A length that claims far more than there is: no memory is taken for it.
    auto huge = whole;
    huge[at + 16] = '\x87';
    CHECK(info_of(huge).error() == iab::PackageError::kBadMetadata);
    huge[at + 16] = '\x89';  // nine length bytes, one more than ST 377-1 6.3.4 allows
    CHECK(info_of(huge).error() == iab::PackageError::kBadMetadata);

    // A Container Duration of -1, "unknown" (ST 377-1).
    auto endless = whole;
    const auto duration = endless.find(std::string("\x30\x02\x00\x08", 4), at);
    REQUIRE(duration != std::string::npos);
    endless.replace(duration + 4, 8, 8, '\xFF');
    CHECK(info_of(endless).error() == iab::PackageError::kNoDuration);
}

TEST_CASE("the documents of an IMF package describe the files beside them", "[iab][imf]") {
    const auto dir = scratch("package");
    write_track(dir / "iab.mxf", 5);
    auto options = package_options();
    options.content_kind = "documentary";
    options.languages = {"en-AU", "fr"};
    options.application_ids = {"http://example.com/a", "http://example.com/b"};
    options.annotation = "a < b";
    const auto result = iab::write_imf_package(dir.string(), "iab.mxf", options);
    REQUIRE(result);
    CHECK_FALSE(result->has_main_image);
    CHECK(names_in(dir) ==
          std::set<std::string>{"iab.mxf", result->cpl_file, result->pkl_file, "ASSETMAP.xml"});
    CHECK(result->asset_map_file == "ASSETMAP.xml");

    const auto mxf = slurp(dir / "iab.mxf");
    const auto cpl = slurp(dir / result->cpl_file);
    const auto pkl = slurp(dir / result->pkl_file);
    const auto map = slurp(dir / "ASSETMAP.xml");
    const auto mxf_id = iab::to_urn(result->track_file.id);
    const auto cpl_id = between(cpl, "Id");
    const auto pkl_id = between(pkl, "Id");
    CHECK(result->cpl_file == "CPL_" + cpl_id.substr(9) + ".xml");
    CHECK(result->pkl_file == "PKL_" + pkl_id.substr(9) + ".xml");

    // The playlist.
    CHECK(between(cpl, "Annotation") == "a &lt; b");
    CHECK(between(cpl, "IssueDate") == "2026-01-01T00:00:00Z");
    CHECK(between(cpl, "ContentTitle") == "Caf\xC3\xA9 &lt;1&gt; &amp; 2");
    CHECK(cpl.contains(
        "<ContentKind "
        "scope=\"http://www.smpte-ra.org/schemas/2067-3/2016#content-kind\">documentary<"));
    CHECK(between(cpl, "EditRate") == "24 1");
    CHECK(count_of(cpl, "<Language>") == 2);
    CHECK(between(cpl, "Language") == "en-AU");
    CHECK(between(cpl, "cc:ApplicationIdentification") ==
          "http://example.com/a http://example.com/b");
    CHECK(cpl.contains(result->track_file.essence_descriptor));
    const auto sequence = between(cpl, "iab:IABSequence");
    CHECK(between(sequence, "IntrinsicDuration") == "5");
    CHECK(between(sequence, "EntryPoint") == "0");
    CHECK(between(sequence, "SourceDuration") == "5");
    CHECK(between(sequence, "SourceEncoding") == between(between(cpl, "EssenceDescriptor"), "Id"));
    CHECK(between(sequence, "TrackFileId") == mxf_id);
    CHECK(between(sequence, "Hash") == base64_sha1(mxf));

    // The packing list: the track file, then the playlist.
    const auto mxf_asset = between(pkl, "Asset");
    const auto cpl_asset = between(pkl, "Asset", pkl.find("</Asset>"));
    CHECK(count_of(pkl, "<Asset>") == 2);
    CHECK(between(mxf_asset, "Id") == mxf_id);
    CHECK(between(mxf_asset, "Hash") == base64_sha1(mxf));
    CHECK(between(mxf_asset, "Size") == std::to_string(mxf.size()));
    CHECK(between(mxf_asset, "Type") == "application/mxf");
    CHECK(between(mxf_asset, "OriginalFileName") == "iab.mxf");
    CHECK(between(cpl_asset, "Id") == cpl_id);
    CHECK(between(cpl_asset, "Hash") == base64_sha1(cpl));
    CHECK(between(cpl_asset, "Size") == std::to_string(cpl.size()));
    CHECK(between(cpl_asset, "Type") == "text/xml");

    // The asset map: every file but itself, and only the packing list marked as one.
    CHECK(count_of(map, "<Asset>") == 3);
    CHECK(count_of(map, "<PackingList>") == 1);
    const auto first = between(map, "Asset");
    CHECK(between(first, "Id") == pkl_id);
    CHECK(between(first, "PackingList") == "true");
    CHECK(between(first, "Path") == result->pkl_file);
    CHECK(between(first, "Length") == std::to_string(pkl.size()));
    CHECK(map.contains("<Path>iab.mxf</Path>"));
    CHECK(map.contains("<Path>" + result->cpl_file + "</Path>"));

    // Every identifier that names a thing is its own.
    const std::set<std::string> ids{cpl_id,
                                    pkl_id,
                                    between(map, "Id"),
                                    mxf_id,
                                    between(sequence, "Id"),
                                    between(sequence, "TrackId"),
                                    between(sequence, "SourceEncoding"),
                                    between(between(sequence, "Resource"), "Id"),
                                    between(between(cpl, "Segment"), "Id")};
    CHECK(ids.size() == 9);
}

TEST_CASE("an IMF package takes its title from the track file, then from the file's name",
          "[iab][imf]") {
    const auto dir = scratch("title");
    auto options = mxf_options();
    options.title.reset();
    options.spoken_language.reset();
    REQUIRE(iab::write_mxf_iab((dir / "Reel_1.v2.mxf").string(), frames(2, kRate48), options));
    const auto result = iab::write_imf_package(dir.string(), "Reel_1.v2.mxf", package_options());
    REQUIRE(result);
    const auto cpl = slurp(dir / result->cpl_file);
    CHECK(between(cpl, "ContentTitle") == "Reel_1.v2");
    CHECK(between(cpl, "EditRate") == "48 1");
    CHECK_FALSE(cpl.contains("<LocaleList>"));
    CHECK_FALSE(cpl.contains("<ContentKind"));
    CHECK_FALSE(cpl.contains("ApplicationIdentification"));
}

TEST_CASE("the content kinds of ST 2067-3 get the scope of their table", "[iab][imf]") {
    const auto dir = scratch("kind");
    write_track(dir / "iab.mxf");
    const auto kind = [&](std::string_view name) {
        auto options = package_options();
        options.content_kind = name;
        const auto result = iab::write_imf_package(dir.string(), "iab.mxf", options);
        REQUIRE(result);
        const auto cpl = slurp(dir / result->cpl_file);
        for (const auto& file : {result->cpl_file, result->pkl_file, result->asset_map_file}) {
            fs::remove(dir / file);
        }
        return cpl;
    };
    CHECK(kind("supplemental").contains("#content-kind\">supplemental<"));
    CHECK(kind("feature").contains("<ContentKind>feature<"));
}

TEST_CASE("the same seed, date and track file give the same IMF package", "[iab][imf]") {
    const auto a = scratch("seed_a");
    const auto b = scratch("seed_b");
    const auto c = scratch("seed_c");
    for (const auto& dir : {a, b, c}) {
        write_track(dir / "iab.mxf");
    }
    auto other = package_options();
    other.uid_seed.reset();
    REQUIRE(iab::write_imf_package(a.string(), "iab.mxf", package_options()));
    REQUIRE(iab::write_imf_package(b.string(), "iab.mxf", package_options()));
    REQUIRE(iab::write_imf_package(c.string(), "iab.mxf", other));
    CHECK(names_in(a) == names_in(b));
    CHECK(names_in(a) != names_in(c));
    for (const auto& name : names_in(a)) {
        CHECK(slurp(a / name) == slurp(b / name));
    }
}

TEST_CASE("an IMF package that cannot be written leaves nothing behind", "[iab][imf]") {
    const auto dir = scratch("refused");
    write_track(dir / "iab.mxf");
    const auto error = [&](const std::string& name,
                           const std::function<void(iab::PackageOptions&)>& change = {}) {
        auto options = package_options();
        if (change) {
            change(options);
        }
        const auto result = iab::write_imf_package(dir.string(), name, options);
        REQUIRE_FALSE(result.has_value());
        CHECK_FALSE(iab::describe(result.error()).empty());
        CHECK(names_in(dir) == std::set<std::string>{"iab.mxf"});
        return result.error();
    };
    using enum iab::PackageError;
    CHECK(error("other.mxf") == kCannotOpen);
    CHECK(error("") == kBadFileName);
    CHECK(error("..") == kBadFileName);
    CHECK(error("../iab.mxf") == kBadFileName);
    CHECK(error("my file.mxf") == kBadFileName);
    CHECK(error(std::string(97, 'a') + ".mxf") == kBadFileName);
    CHECK(error(std::string(96, 'a') + ".mxf") == kCannotOpen);  // 100 characters: the name is good
    CHECK(error("iab.mxf", [](auto& o) { o.content_title = "\xFF"; }) == kBadText);
    CHECK(error("iab.mxf", [](auto& o) { o.issuer = std::string("a\x01", 2); }) == kBadText);
    CHECK(error("iab.mxf", [](auto& o) { o.languages = {"\xED\xA0\x80"}; }) ==
          kBadText);  // a surrogate
    CHECK(error("iab.mxf", [](auto& o) { o.application_ids = {"two words"}; }) ==
          kBadApplicationId);
    CHECK(error("iab.mxf", [](auto& o) { o.application_ids = {""}; }) == kBadApplicationId);
    CHECK(error("iab.mxf", [](auto& o) { o.base_cpl = "no/such.xml"; }) == kCannotOpen);

    // The packing list's name is taken by a directory, so the playlist has to be taken away again.
    const auto first = iab::write_imf_package(dir.string(), "iab.mxf", package_options());
    REQUIRE(first);
    CHECK(iab::write_imf_package(dir.string(), "iab.mxf", package_options()).error() ==
          kPackageExists);
    for (const auto& name : {first->cpl_file, first->pkl_file, first->asset_map_file}) {
        fs::remove(dir / name);
    }
    fs::create_directory(dir / first->pkl_file);
    CHECK(iab::write_imf_package(dir.string(), "iab.mxf", package_options()).error() ==
          kCannotWrite);
    CHECK(names_in(dir) == std::set<std::string>{"iab.mxf", first->pkl_file});
}

TEST_CASE("an IAB track is added to every segment of a composition that has pictures",
          "[iab][imf]") {
    const auto dir = scratch("base");
    write_track(dir / "iab.mxf", 96, kRate48);  // two IAB frames for each picture
    const auto base = base_cpl(
        {{resource("40", "<c:EntryPoint>2</c:EntryPoint><c:SourceDuration>30</c:SourceDuration>")},
         {resource("8", "<c:EntryPoint>2</c:EntryPoint><c:RepeatCount>3</c:RepeatCount>")}});
    const auto result = with_base(dir, base);
    REQUIRE(result);
    CHECK(result->has_main_image);
    const auto cpl = slurp(dir / result->cpl_file);

    CHECK("CPL_" + between(cpl, "c:Id", cpl.find("<c:Comp")).substr(9) + ".xml" ==
          result->cpl_file);
    CHECK(between(cpl, "c:IssueDate") == "2026-01-01T00:00:00Z");
    CHECK(between(cpl, "c:ContentTitle") == "Film &amp; more");
    CHECK(between(cpl, "c:Annotation") == "old note");
    CHECK(count_of(cpl, "Issuer") == 2);
    CHECK(between(cpl, "Issuer") == "iclforge");
    CHECK(count_of(cpl, "Creator") == 2);
    CHECK_FALSE(cpl.contains("ContentVersion"));
    CHECK_FALSE(cpl.contains("Sign"));
    CHECK(cpl.contains("not this one"));
    CHECK(count_of(cpl, "MainImageSequence") == 4);
    CHECK(count_of(cpl, "EssenceDescriptorList") == 2);
    CHECK(cpl.contains(result->track_file.essence_descriptor));

    // 30 pictures are 60 IAB frames, and 3 times 6 pictures are 36.
    CHECK(count_of(cpl, "<iab:IABSequence") == 2);
    const auto first = between(cpl, "iab:IABSequence");
    const auto second = between(cpl, "iab:IABSequence", cpl.find("</iab:IABSequence>"));
    CHECK(between(first, "EditRate") == "48 1");
    CHECK(between(first, "EntryPoint") == "0");
    CHECK(between(first, "SourceDuration") == "60");
    CHECK(between(second, "EntryPoint") == "60");
    CHECK(between(second, "SourceDuration") == "36");
    CHECK(between(first, "TrackId") == between(second, "TrackId"));
    CHECK(between(first, "Id") != between(second, "Id"));
    CHECK(between(slurp(dir / result->pkl_file), "AnnotationText") == "Film &amp; more");

    // Each one is inside a SequenceList, after the pictures.
    for (auto at = cpl.find("</iab:IABSequence>"); at != std::string::npos;
         at = cpl.find("</iab:IABSequence>", at + 1)) {
        const auto next = cpl.find_first_not_of(" \n", at + 18);
        CHECK(cpl.substr(next, 17) == "</c:SequenceList>");
    }
}

TEST_CASE("a composition with no descriptors gets a list of them", "[iab][imf]") {
    for (const auto& [name, descriptors] :
         {std::pair{"none", std::string{}},
          std::pair{"empty", std::string{"<c:EssenceDescriptorList/>"}}}) {
        CAPTURE(name);
        const auto dir = scratch(std::string("list_") + name);
        write_track(dir / "iab.mxf", 3);
        const auto result = with_base(dir, base_cpl({{resource("3")}}, "24 1", descriptors));
        REQUIRE(result);
        const auto cpl = slurp(dir / result->cpl_file);
        CHECK(count_of(cpl, "EssenceDescriptorList") == 2);
        CHECK(cpl.find("</EssenceDescriptorList>") < cpl.find("<c:EditRate>"));
        CHECK(
            between(cpl, "EssenceDescriptorList").contains(result->track_file.essence_descriptor));
    }
}

TEST_CASE("a base composition that the IAB does not fit is refused", "[iab][imf]") {
    const auto dir = scratch("unfit");
    write_track(dir / "iab.mxf", 6, kRate48);
    const auto error = [&](std::string_view cpl) {
        const auto result = with_base(dir, cpl);
        REQUIRE_FALSE(result.has_value());
        CHECK(names_in(dir) == std::set<std::string>{"iab.mxf"});
        return result.error();
    };
    using enum iab::PackageError;
    REQUIRE(with_base(dir, base_cpl({{resource("3")}})));
    for (const auto& name : names_in(dir)) {
        if (name != "iab.mxf") {
            fs::remove(dir / name);
        }
    }

    CHECK(error(base_cpl({{resource("4")}})) == kBaseDuration);
    CHECK(error(base_cpl({{resource("2")}})) == kBaseDuration);
    CHECK(error(base_cpl({{resource("3")}, {resource("1")}})) == kBaseDuration);
    CHECK(error(base_cpl({{resource("3")}}, "25 1")) == kBaseEditRate);
    CHECK(error(base_cpl({{resource("3")}}, "24000 1001")) == kBaseEditRate);
    // The Resource's own rate goes before the composition's.
    CHECK(error(base_cpl({{resource("3", "<c:EditRate>25 1</c:EditRate>")}})) == kBaseEditRate);

    CHECK(error(base_cpl({{resource("3")}}, "24")) == kBaseNotCpl);
    CHECK(error(base_cpl({{resource("3")}}, "0 1")) == kBaseNotCpl);
    CHECK(error(base_cpl({{resource("x")}})) == kBaseNotCpl);
    CHECK(error(base_cpl({{resource("3", "<c:EntryPoint>4</c:EntryPoint>")}})) == kBaseNotCpl);
    // Products and sums that would wrap round to a length that fits.
    CHECK(
        error(base_cpl({{resource("3", "<c:RepeatCount>18446744073709551615</c:RepeatCount>")}})) ==
        kBaseNotCpl);
    // One rate for all the pictures of a sequence (ST 2067-2 6.2).
    const std::string two_rates = "<c:EditRate>24 1</c:EditRate></c:Resource><c:Resource>" +
                                  resource("1", "<c:EditRate>12 1</c:EditRate>");
    CHECK(error(base_cpl({{resource("2", two_rates)}})) == kBaseNotCpl);
    CHECK(error(base_cpl({})) == kBaseNotCpl);

    const auto good = base_cpl({{resource("3")}});
    const auto changed = [&](std::string_view from, std::string_view to) {
        auto text = good;
        std::size_t hits = 0;
        for (auto at = text.find(from); at != std::string::npos;
             at = text.find(from, at + to.size())) {
            text.replace(at, from.size(), to);
            ++hits;
        }
        REQUIRE(hits > 0);
        return text;
    };
    CHECK(error(changed("MainImageSequence", "MainAudioSequence")) == kBaseNoMainImage);
    CHECK(error(changed("schemas/2067-3/2016", "schemas/2067-3/2013")) == kBaseNotCpl);
    CHECK(error(changed("c:IssueDate", "c:Issued")) == kBaseNotCpl);

    CHECK(error("") == kBaseNotXml);
    CHECK(error("plain words") == kBaseNotXml);
    CHECK(error(changed("</c:SegmentList>", "</c:SegmentLost>")) == kBaseNotXml);
    CHECK(error(changed("<c:Signer/>", "<c:Signer>")) == kBaseNotXml);
    CHECK(error(changed("<c:Signer/>", "<e:Signer/>")) == kBaseNotXml);  // a prefix nobody declared
    CHECK(error(changed("<c:Signer/>", "<c:Signer a=1/>")) == kBaseNotXml);
    CHECK(error(changed("<c:Signer/>", "<c:Signer a=\"<\"/>")) == kBaseNotXml);
    // A prefix goes out of use at the end of the element that declares it.
    CHECK(error(changed("<c:Signer/>", "<c:Signer xmlns:e=\"u\"/><e:Signer/>")) == kBaseNotXml);
    CHECK(error(changed("Film", "\xFF")) == kBaseNotXml);
    CHECK(error(changed("Film", "\xE0\x9F\xBF")) == kBaseNotXml);  // an overlong form
    CHECK(error(good + "<again/>") == kBaseNotXml);
    CHECK(error(good.substr(0, good.size() - 20)) == kBaseNotXml);
    CHECK(error("<!DOCTYPE x [<!ENTITY a \"b\">]>" + good.substr(good.find("<!--"))) ==
          kBaseNotXml);
    std::string deep;
    for (int i = 0; i < 100'000; ++i) {
        deep += "<a>";
    }
    CHECK(error(deep) == kBaseNotXml);
}
