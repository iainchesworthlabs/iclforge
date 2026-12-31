#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "platform/process.hpp"

#include "iclforge/iab/imf_package.hpp"
#include "iclforge/iab/mxf.hpp"
#include "iclforge/iab/writer.hpp"

// forge's 'imf-package' command, run as a program. libs/iab/tests/test_imf_package.cpp holds the
// documents to the file they describe; this is about the command: what it puts where, what it says
// and what it refuses.

namespace fs = std::filesystem;
namespace iab = iclforge::iab;

namespace {

fs::path scratch(std::string_view name) {
    const auto dir = fs::path{ICLFORGE_TEST_SCRATCH_DIR} / ("cli_imf_" + std::string(name) + "_" +
                                                            iclforge::test::platform::process_id());
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

struct Run {
    int code = 0;
    std::string text;
};

std::string slurp(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::string quoted(const fs::path& path) {
    return "\"" + path.string() + "\"";
}

Run forge(const std::string& args, const fs::path& dir) {
    const auto log = dir / "log.txt";
    const std::string command =
        "\"" + std::string(ICLFORGE_CLI_EXE) + "\" " + args + " > \"" + log.string() + "\" 2>&1";
    const int code = iclforge::test::platform::run_shell(command);
    return {.code = code, .text = slurp(log)};
}

std::vector<iab::IABitstreamFrame> frames(std::size_t count, std::uint8_t bit_depth = 24) {
    iab::IaFrame frame;
    frame.version = 1;
    frame.sample_rate = 48000;
    frame.bit_depth = bit_depth;
    frame.frame_rate_code = 0x0;  // 24
    return std::vector<iab::IABitstreamFrame>(count, {.preamble = {}, .frame = frame});
}

std::size_t documents_in(const fs::path& dir) {
    std::size_t n = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        n += entry.path().extension() == ".xml" ? 1U : 0U;
    }
    return n;
}

std::string cpl_in(const fs::path& dir) {
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().filename().string().starts_with("CPL_")) {
            return slurp(entry.path());
        }
    }
    return {};
}

}  // namespace

TEST_CASE("forge imf-package wraps an .iab file and writes the documents beside it", "[cli][imf]") {
    const auto dir = scratch("iab");
    REQUIRE(iab::write_iabitstream((dir / "film.iab").string(), frames(4)));
    const auto out = dir / "made" / "here";
    const auto run =
        forge("imf-package " + quoted(dir / "film.iab") + " " + quoted(out) +
                  " \"imf-title=A Film\" imf-language=en-AU imf-language=fr imf-kind=trailer "
                  "imf-issuer=Me imf-app=http://example.com/app",
              dir);
    INFO(run.text);
    REQUIRE(run.code == 0);
    CHECK(run.text.find("4 IAB frames at 24/1") != std::string::npos);
    CHECK(run.text.find("must have pictures") != std::string::npos);
    CHECK(documents_in(out) == 3);
    CHECK(fs::exists(out / "ASSETMAP.xml"));

    const auto info = iab::read_iab_track_file_info((out / "film.mxf").string());
    REQUIRE(info);
    CHECK(info->title == "A Film");
    CHECK(info->spoken_language == "en-AU");
    // The items that only the 2026 edition of ST 2067-201 has are left out.
    CHECK(info->essence_descriptor.find("IABMaxObjectCount") == std::string::npos);

    const auto cpl = cpl_in(out);
    CHECK(cpl.find("<ContentTitle>A Film</ContentTitle>") != std::string::npos);
    CHECK(cpl.find("<ContentKind>trailer</ContentKind>") != std::string::npos);
    CHECK(cpl.find("<Issuer>Me</Issuer>") != std::string::npos);
    CHECK(cpl.find("<Language>fr</Language>") != std::string::npos);
    CHECK(cpl.find(">http://example.com/app<") != std::string::npos);

    // The same again: the directory has a package now.
    const auto again = forge("imf-package " + quoted(dir / "film.iab") + " " + quoted(out), dir);
    CHECK(again.code == 3);
    CHECK(again.text.find("already has an ASSETMAP.xml") != std::string::npos);
    CHECK(documents_in(out) == 3);
}

TEST_CASE("forge imf-package keeps an MXF track file as it is, in its place or copied",
          "[cli][imf]") {
    const auto dir = scratch("mxf");
    REQUIRE(iab::write_mxf_iab((dir / "track.mxf").string(), frames(2)));
    const auto original = slurp(dir / "track.mxf");

    const auto copied =
        forge("imf-package " + quoted(dir / "track.mxf") + " " + quoted(dir / "out"), dir);
    INFO(copied.text);
    REQUIRE(copied.code == 0);
    CHECK(slurp(dir / "out" / "track.mxf") == original);

    const auto in_place =
        forge("imf-package " + quoted(dir / "track.mxf") + " " + quoted(dir), dir);
    INFO(in_place.text);
    REQUIRE(in_place.code == 0);
    CHECK(documents_in(dir) == 3);
    CHECK(slurp(dir / "track.mxf") == original);

    // Something else has the track file's name.
    fs::create_directories(dir / "taken");
    std::ofstream(dir / "taken" / "track.mxf") << "mine";
    const auto taken =
        forge("imf-package " + quoted(dir / "track.mxf") + " " + quoted(dir / "taken"), dir);
    CHECK(taken.code == 3);
    CHECK(slurp(dir / "taken" / "track.mxf") == "mine");
    CHECK(documents_in(dir / "taken") == 0);
}

TEST_CASE("forge imf-package adds the track to a composition that has pictures", "[cli][imf]") {
    const auto dir = scratch("base");
    REQUIRE(iab::write_iabitstream((dir / "film.iab").string(), frames(4)));
    const auto base = [&](const std::string& pictures) {
        std::ofstream(dir / "base.xml", std::ios::binary)
            << "<CompositionPlaylist "
               "xmlns=\"http://www.smpte-ra.org/schemas/2067-3/2016\"><Id>i</Id>"
               "<IssueDate>d</IssueDate><ContentTitle>The Film</ContentTitle><EditRate>24 "
               "1</EditRate><SegmentList>"
               "<Segment><SequenceList><MainImageSequence "
               "xmlns=\"http://www.smpte-ra.org/ns/2067-2/2020\" "
               "xmlns:c=\"http://www.smpte-ra.org/schemas/2067-3/"
               "2016\"><c:ResourceList><c:Resource>"
               "<c:IntrinsicDuration>" +
                   pictures +
                   "</c:IntrinsicDuration></c:Resource></c:ResourceList></MainImageSequence></"
                   "SequenceList></Segment>"
                   "</SegmentList></CompositionPlaylist>";
    };
    const auto args = "imf-package " + quoted(dir / "film.iab") + " " + quoted(dir / "out") +
                      " \"imf-base=" + (dir / "base.xml").string() + "\"";

    base("5");
    const auto unfit = forge(args, dir);
    CHECK(unfit.code == 2);
    CHECK(unfit.text.find("base.xml: the IAB track is not as long as the base CPL's pictures") !=
          std::string::npos);
    CHECK(fs::is_empty(dir / "out"));  // the track file it had made is taken away

    const auto two_kinds = forge(args + " imf-kind=feature", dir);
    CHECK(two_kinds.code == 1);

    base("4");
    const auto run = forge(args, dir);
    INFO(run.text);
    REQUIRE(run.code == 0);
    CHECK(run.text.find("must have pictures") == std::string::npos);
    const auto cpl = cpl_in(dir / "out");
    CHECK(cpl.find("<ContentTitle>The Film</ContentTitle>") != std::string::npos);
    CHECK(cpl.find("MainImageSequence") < cpl.find("IABSequence"));
}

TEST_CASE("forge imf-package says what is wrong with its input", "[cli][imf]") {
    const auto dir = scratch("refuse");
    REQUIRE(iab::write_iabitstream((dir / "short.iab").string(), frames(2, 16)));
    REQUIRE(iab::write_iabitstream((dir / "my film.iab").string(), frames(2)));
    std::ofstream(dir / "words.iab") << "words";
    const auto out = quoted(dir / "out");
    const auto check = [&](const std::string& args, int code, std::string_view words) {
        const auto run = forge(args, dir);
        INFO(run.text);
        CHECK(run.code == code);
        CHECK(run.text.find(words) != std::string::npos);
        CHECK((!fs::exists(dir / "out") || fs::is_empty(dir / "out")));
    };
    check("imf-package " + quoted(dir / "none.iab") + " " + out, 2, "could not be read");
    check("imf-package " + quoted(dir / "words.iab") + " " + out, 2, "words.iab: ");
    check("imf-package " + quoted(dir / "short.iab") + " " + out, 2, "24");
    check("imf-package " + quoted(dir / "my film.iab") + " " + out, 1, "a-z, A-Z, 0-9");
    check("imf-package " + quoted(dir / "short.iab"), 1, "imf-package needs");
    check("silence " + quoted(dir / "x.ac3") + " imf-title=a", 1,
          "imf-title= goes with imf-package");
    check("imf-package " + quoted(dir / "my film.iab") + " " + out + " imf-title=", 1,
          "needs a value");
}
