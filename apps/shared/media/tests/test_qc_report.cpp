#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <ios>
#include <string>

#include <nlohmann/json.hpp>

#include "platform/process.hpp"
#include "qc_report.hpp"

// The report files of `forge qc report=` and of the Forge GUI's QC panel (qc_report.hpp).

using iclforge::ac3::meta::QcPresetId;
using iclforge::apps::describe_qc_source;
using iclforge::apps::qc_outcome;
using iclforge::apps::qc_report_format;
using iclforge::apps::QcOutcome;
using iclforge::apps::QcReport;
using iclforge::apps::QcReportFormat;
using iclforge::apps::render_qc_report;

namespace {

QcReport measured_at(double lkfs) {
    return QcReport{.file_name = "mix.ec3",
                    .tool = "forge test",
                    .codec = "E-AC-3",
                    .layout = "3/2 + LFE",
                    .sample_rate_hz = 48000,
                    .units = 100,
                    .unit_label = "access unit(s)",
                    .seconds = 3.2,
                    .programmes = {{.method = "BS.1770 Annex 1",
                                    .integrated_lkfs = lkfs,
                                    .loudness_range_lu = 4.5,
                                    .true_peak_dbtp = -3.0,
                                    .dialnorm_lkfs = -23.0,
                                    .derived_dialnorm_lkfs = -23.0}}};
}

}  // namespace

TEST_CASE("a report's name chooses its format", "[qc][report]") {
    CHECK(qc_report_format("a.json") == QcReportFormat::kJson);
    CHECK(qc_report_format("dir.x/A.HTML") == QcReportFormat::kHtml);
    CHECK(qc_report_format("a.htm") == QcReportFormat::kHtml);
    CHECK_FALSE(qc_report_format("a.pdf").has_value());
    CHECK_FALSE(qc_report_format("json").has_value());
    CHECK_FALSE(qc_report_format("").has_value());
}

TEST_CASE("the outcome covers the gates and the integrity checks", "[qc][report]") {
    auto report = measured_at(-23.0);
    CHECK(qc_outcome(report) == QcOutcome::kNotGated);
    report.presets = {QcPresetId::kEbuR128S2};
    CHECK(qc_outcome(report) == QcOutcome::kPass);
    report.programmes[0].integrated_lkfs = -10.0;
    CHECK(qc_outcome(report) == QcOutcome::kFail);
    SECTION("a programme that is only measured is not judged") {
        report.programmes[0].gated = false;
        CHECK(qc_outcome(report) == QcOutcome::kNotGated);
    }
    SECTION("a failed check fails a report with no gates") {
        report.presets.clear();
        report.checks = {{.name = "Lossless check", .detail = "1 failed", .pass = false}};
        CHECK(qc_outcome(report) == QcOutcome::kFail);
        report.checks[0].pass = true;
        CHECK(qc_outcome(report) == QcOutcome::kPass);
    }
}

TEST_CASE("the JSON report holds the figures, the claims and the verdicts", "[qc][report]") {
    auto report = measured_at(-10.0);
    report.presets = {QcPresetId::kEbuR128S2, QcPresetId::kAtscA85};
    const auto json = nlohmann::json::parse(render_qc_report(report, QcReportFormat::kJson));
    CHECK(json.at("schema") == "iclforge.qc-report/1");
    CHECK(json.at("result") == "fail");
    CHECK(json.at("file").at("name") == "mix.ec3");
    CHECK(json.at("file").at("sha256").is_null());
    CHECK(json.at("stream").at("sample_rate_hz") == 48000);
    const auto& programme = json.at("programmes").at(0);
    CHECK(programme.at("measured").at("integrated_lkfs") == -10.0);
    CHECK(programme.at("embedded").at("dialnorm_lkfs") == -23.0);
    CHECK(programme.at("embedded").at("compr_db").is_null());
    CHECK(programme.at("dialnorm_check").at("delta_db") == 13.0);
    REQUIRE(programme.at("gates").size() == 2);
    const auto& gate = programme.at("gates").at(0);
    CHECK(gate.at("preset") == "ebu-r128-s2");
    CHECK_FALSE(gate.at("source").get<std::string>().empty());
    CHECK(gate.at("loudness").at("pass") == false);
    CHECK(gate.at("loudness").at("delta_lu") == 13.0);
    CHECK(gate.at("true_peak").at("pass") == true);
    CHECK(gate.at("pass") == false);
}

TEST_CASE("the HTML report is one page that escapes what it is given", "[qc][report]") {
    auto report = measured_at(-23.0);
    report.file_name = "<b>\"a&b\"</b>.ec3";
    report.presets = {QcPresetId::kEbuR128S2};
    report.notes = {"one < two"};
    const std::string page = render_qc_report(report, QcReportFormat::kHtml);
    CHECK(page.starts_with("<!DOCTYPE html>"));
    CHECK(page.ends_with("</html>\n"));
    CHECK(page.find("&lt;b&gt;&quot;a&amp;b&quot;&lt;/b&gt;.ec3") != std::string::npos);
    CHECK(page.find("<b>") == std::string::npos);
    CHECK(page.find("one &lt; two") != std::string::npos);
    CHECK(page.find("-23.00 LKFS") != std::string::npos);
    CHECK(page.find("ebu-r128-s2") != std::string::npos);
    CHECK(page.find("class=\"pass\"") != std::string::npos);
    CHECK(page.find("class=\"fail\"") == std::string::npos);
    // Nothing that a recipient's browser would fetch or run.
    CHECK(page.find("<script") == std::string::npos);
    CHECK(page.find("http") == std::string::npos);
}

TEST_CASE("a report names the file it is about and its hash", "[qc][report]") {
    // In a new build directory this can be the first test that uses the scratch directory.
    std::filesystem::create_directories(ICLFORGE_TEST_SCRATCH_DIR);
    const auto path = std::filesystem::path{ICLFORGE_TEST_SCRATCH_DIR} /
                      ("qc_report_" + iclforge::test::platform::process_id() + ".bin");
    {
        std::ofstream out{path, std::ios::binary};
        out << "abc";  // FIPS 180-4's own one-block message
    }
    QcReport report;
    REQUIRE(describe_qc_source(report, path));
    CHECK(report.file_name == path.filename().string());
    CHECK(report.file_bytes == 3);
    CHECK(report.sha256 == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(report.measured_at.size() == 20);
    CHECK(report.measured_at.ends_with("Z"));
    std::filesystem::remove(path);

    QcReport missing;
    CHECK_FALSE(describe_qc_source(missing, path));

    QcReport pipe;
    CHECK(describe_qc_source(pipe, "-"));
    CHECK_FALSE(pipe.file_bytes.has_value());
}
