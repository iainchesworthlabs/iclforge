#include "qc_report.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/chrono.h>  // IWYU pragma: keep - the time_point formatter
#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include "iclforge/base/crypto/sha256.hpp"

namespace iclforge::apps {

namespace {

namespace meta = iclforge::ac3::meta;

std::string_view outcome_token(QcOutcome outcome) {
    switch (outcome) {
        case QcOutcome::kPass:
            return "pass";
        case QcOutcome::kFail:
            return "fail";
        case QcOutcome::kNotGated:
            break;
    }
    return "not-gated";
}

meta::QcVerdict verdict_of(const QcReportProgramme& programme, meta::QcPresetId id) {
    return meta::evaluate_qc_gate(meta::qc_preset(id), programme.integrated_lkfs,
                                  programme.true_peak_dbtp);
}

// The JSON form of a figure that may be missing: null, never left out, so that a reader can tell
// "not measured" from a report of another version.
nlohmann::ordered_json json_of(const std::optional<double>& value) {
    return value ? nlohmann::ordered_json(*value) : nlohmann::ordered_json(nullptr);
}

nlohmann::ordered_json gate_json(const QcReportProgramme& programme, meta::QcPresetId id) {
    const meta::QcPreset preset = meta::qc_preset(id);
    const meta::QcVerdict verdict = verdict_of(programme, id);
    const bool ceiling = preset.loudness_limit == meta::QcLoudnessLimit::kCeiling;
    nlohmann::ordered_json gate;
    gate["preset"] = meta::qc_preset_name(id);
    gate["source"] = preset.source;
    gate["loudness"] = {{"limit", ceiling ? "ceiling" : "band"},
                        {"target_lkfs", preset.target_lkfs},
                        {"tolerance_lu", ceiling ? nlohmann::ordered_json(nullptr)
                                                 : nlohmann::ordered_json(preset.tolerance_lu)},
                        {"delta_lu", json_of(verdict.loudness_delta_lu)},
                        {"pass", verdict.loudness_pass}};
    gate["true_peak"] = {{"max_dbtp", preset.max_true_peak_dbtp},
                         {"margin_db", json_of(verdict.true_peak_margin_dbtp)},
                         {"pass", verdict.true_peak_pass}};
    gate["pass"] = verdict.pass();
    return gate;
}

std::string render_json(const QcReport& report) {
    nlohmann::ordered_json root;
    root["schema"] = "iclforge.qc-report/1";
    root["tool"] = report.tool;
    root["measured_at"] = report.measured_at;
    root["result"] = outcome_token(qc_outcome(report));
    root["file"] = {{"name", report.file_name},
                    {"bytes", report.file_bytes ? nlohmann::ordered_json(*report.file_bytes)
                                                : nlohmann::ordered_json(nullptr)},
                    {"sha256", report.sha256.empty() ? nlohmann::ordered_json(nullptr)
                                                     : nlohmann::ordered_json(report.sha256)}};
    root["stream"] = {{"codec", report.codec},
                      {"layout", report.layout},
                      {"sample_rate_hz", report.sample_rate_hz},
                      {"units", report.units},
                      {"unit", report.unit_label},
                      {"seconds", report.seconds}};
    root["notes"] = report.notes;
    auto& checks = root["integrity"] = nlohmann::ordered_json::array();
    for (const QcReportCheck& check : report.checks) {
        checks.push_back({{"check", check.name}, {"detail", check.detail}, {"pass", check.pass}});
    }
    auto& programmes = root["programmes"] = nlohmann::ordered_json::array();
    for (const QcReportProgramme& programme : report.programmes) {
        nlohmann::ordered_json entry;
        entry["label"] = programme.label;
        entry["method"] = programme.method;
        entry["measured"] = {{"integrated_lkfs", json_of(programme.integrated_lkfs)},
                             {"loudness_range_lu", json_of(programme.loudness_range_lu)},
                             {"true_peak_dbtp", json_of(programme.true_peak_dbtp)}};
        entry["embedded"] = {{"dialnorm_lkfs", json_of(programme.dialnorm_lkfs)},
                             {"compr_db", json_of(programme.compr_db)},
                             {"stated_lkfs", json_of(programme.stated_lkfs)}};
        std::optional<double> delta;
        if (programme.integrated_lkfs && programme.dialnorm_lkfs) {
            delta = *programme.integrated_lkfs - *programme.dialnorm_lkfs;
        }
        entry["dialnorm_check"] = {{"delta_db", json_of(delta)},
                                   {"derived_dialnorm_lkfs", json_of(programme.derived_dialnorm_lkfs)}};
        auto& gates = entry["gates"] = nlohmann::ordered_json::array();
        if (programme.gated) {
            for (const meta::QcPresetId id : report.presets) {
                gates.push_back(gate_json(programme, id));
            }
        }
        programmes.push_back(std::move(entry));
    }
    // A file name is bytes on POSIX and need not be UTF-8, which dump() would otherwise throw on.
    return root.dump(2, ' ', false, nlohmann::ordered_json::error_handler_t::replace) + "\n";
}

// Text in an HTML element. A file name is whatever its sender called it.
std::string escaped(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
            case '&':
                out += "&amp;";
                break;
            case '<':
                out += "&lt;";
                break;
            case '>':
                out += "&gt;";
                break;
            case '"':
                out += "&quot;";
                break;
            default:
                out += c;
        }
    }
    return out;
}

std::string figure(const std::optional<double>& value, std::string_view unit, bool sign = true) {
    if (!value) {
        return "n/a";
    }
    return sign ? fmt::format("{:+.2f} {}", *value, unit) : fmt::format("{:.2f} {}", *value, unit);
}

void row(std::string& out, std::string_view name, std::string_view value) {
    out += fmt::format("<tr><th scope=\"row\">{}</th><td>{}</td></tr>\n", escaped(name),
                       escaped(value));
}

std::string mark(bool pass) {
    return pass ? "<span class=\"pass\">PASS</span>" : "<span class=\"fail\">FAIL</span>";
}

void html_programme(std::string& out, const QcReport& report, const QcReportProgramme& programme) {
    out += fmt::format("<h2>{}</h2>\n",
                       programme.label.empty() ? "Programme"
                                               : fmt::format("Programme {}", escaped(programme.label)));
    out += "<table>\n";
    row(out, "Integrated loudness",
        programme.integrated_lkfs ? figure(programme.integrated_lkfs, "LKFS")
                                  : std::string{"not measured, or no audio above the -70 LKFS gate"});
    row(out, "Loudness range", figure(programme.loudness_range_lu, "LU", false));
    row(out, "True peak", figure(programme.true_peak_dbtp, "dBTP"));
    row(out, "Method", programme.method);
    row(out, "Embedded dialnorm",
        programme.dialnorm_lkfs ? figure(programme.dialnorm_lkfs, "LKFS") : std::string{"absent"});
    if (programme.compr_db) {
        row(out, "Embedded compr", figure(programme.compr_db, "dB"));
    }
    if (programme.stated_lkfs) {
        row(out, "Loudness the stream states", figure(programme.stated_lkfs, "LKFS"));
    }
    if (programme.integrated_lkfs && programme.dialnorm_lkfs) {
        row(out, "Measured less dialnorm",
            fmt::format("{:+.2f} dB", *programme.integrated_lkfs - *programme.dialnorm_lkfs));
    }
    if (programme.derived_dialnorm_lkfs) {
        row(out, "Dialnorm the measurement gives",
            fmt::format("{:g} LKFS{}", *programme.derived_dialnorm_lkfs,
                        programme.derived_dialnorm_lkfs == programme.dialnorm_lkfs ? " (matches)"
                                                                                   : ""));
    }
    out += "</table>\n";
    if (report.presets.empty()) {
        return;
    }
    if (!programme.gated) {
        out += "<p>Measured only: the gates are judged on another presentation.</p>\n";
        return;
    }
    out += "<table class=\"gates\">\n<thead><tr><th scope=\"col\">Gate</th>"
           "<th scope=\"col\">Loudness</th><th scope=\"col\">True peak</th>"
           "<th scope=\"col\">Result</th></tr></thead>\n<tbody>\n";
    for (const meta::QcPresetId id : report.presets) {
        const meta::QcPreset preset = meta::qc_preset(id);
        const meta::QcVerdict verdict = verdict_of(programme, id);
        const std::string limit =
            preset.loudness_limit == meta::QcLoudnessLimit::kCeiling
                ? fmt::format("at most {:+.1f} LKFS", preset.target_lkfs)
                : fmt::format("{:+.1f} ±{:.1f} LKFS", preset.target_lkfs, preset.tolerance_lu);
        out += fmt::format(
            "<tr><th scope=\"row\">{}<small>{}</small></th><td>{} {}</td><td>at most {:+.1f} dBTP "
            "{}</td><td>{}</td></tr>\n",
            meta::qc_preset_name(id), escaped(preset.source), limit, mark(verdict.loudness_pass),
            preset.max_true_peak_dbtp, mark(verdict.true_peak_pass), mark(verdict.pass()));
    }
    out += "</tbody>\n</table>\n";
}

std::string render_html(const QcReport& report) {
    const QcOutcome outcome = qc_outcome(report);
    std::string out;
    out += fmt::format("<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                       "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                       "<title>QC report: {}</title>\n",
                       escaped(report.file_name));
    out += R"(<style>
:root { color-scheme: light dark; --rule: #b8b8b8; --pass: #1a7f37; --fail: #b42318; }
@media (prefers-color-scheme: dark) { :root { --rule: #555; --pass: #57c878; --fail: #ff8b80; } }
body { font: 15px/1.45 system-ui, sans-serif; max-width: 60rem; margin: 2rem auto; padding: 0 1rem; }
h1 { font-size: 1.5rem; margin-bottom: .25rem; }
h2 { font-size: 1.1rem; margin-top: 2rem; }
table { border-collapse: collapse; width: 100%; margin: .5rem 0 1rem; }
th, td { border-bottom: 1px solid var(--rule); padding: .35rem .75rem .35rem 0; text-align: left;
  vertical-align: top; font-variant-numeric: tabular-nums; overflow-wrap: anywhere; }
th[scope=row] { font-weight: 500; width: 17rem; }
small { display: block; font-weight: 400; opacity: .75; }
.pass { color: var(--pass); font-weight: 700; }
.fail { color: var(--fail); font-weight: 700; }
</style>
</head>
<body>
)";
    out += fmt::format("<h1>QC report: {}</h1>\n", escaped(report.file_name));
    out += fmt::format("<p>Result: {}</p>\n",
                       outcome == QcOutcome::kNotGated
                           ? std::string{"measured only, no gate was requested"}
                           : mark(outcome == QcOutcome::kPass));
    out += "<table>\n";
    if (report.file_bytes) {
        row(out, "Size", fmt::format("{} bytes", *report.file_bytes));
    }
    if (!report.sha256.empty()) {
        row(out, "SHA-256", report.sha256);
    }
    row(out, "Codec", report.codec);
    row(out, "Layout", report.layout);
    row(out, "Sample rate", fmt::format("{} Hz", report.sample_rate_hz));
    row(out, "Length", fmt::format("{:.2f} s, {} {}", report.seconds, report.units,
                                   report.unit_label));
    row(out, "Measured", report.measured_at);
    row(out, "Measured with", report.tool);
    out += "</table>\n";
    for (const std::string& note : report.notes) {
        out += fmt::format("<p>Note: {}</p>\n", escaped(note));
    }
    if (!report.checks.empty()) {
        out += "<h2>Integrity</h2>\n<table>\n";
        for (const QcReportCheck& check : report.checks) {
            out += fmt::format("<tr><th scope=\"row\">{}</th><td>{}</td><td>{}</td></tr>\n",
                               escaped(check.name), escaped(check.detail), mark(check.pass));
        }
        out += "</table>\n";
    }
    for (const QcReportProgramme& programme : report.programmes) {
        html_programme(out, report, programme);
    }
    out += "</body>\n</html>\n";
    return out;
}

}  // namespace

std::optional<QcReportFormat> qc_report_format(std::string_view path) {
    const std::size_t dot = path.rfind('.');
    if (dot == std::string_view::npos) {
        return std::nullopt;
    }
    std::string suffix{path.substr(dot)};
    std::ranges::transform(suffix, suffix.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (suffix == ".json") {
        return QcReportFormat::kJson;
    }
    if (suffix == ".html" || suffix == ".htm") {
        return QcReportFormat::kHtml;
    }
    return std::nullopt;
}

bool describe_qc_source(QcReport& report, const std::filesystem::path& path) {
    report.measured_at = fmt::format(
        "{:%FT%TZ}",
        std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now()));
    if (path == "-") {
        report.file_name = "standard input";
        return true;
    }
    const std::u8string name = path.filename().u8string();
    report.file_name.assign(name.begin(), name.end());
    std::ifstream in{path, std::ios::binary};
    if (!in) {
        return false;
    }
    iclforge::base::crypto::Sha256 hash;
    std::uint64_t total = 0;
    std::vector<char> window(std::size_t{1} << 16);
    while (in) {
        in.read(window.data(), static_cast<std::streamsize>(window.size()));
        const auto got = static_cast<std::size_t>(in.gcount());
        hash.update(std::as_bytes(std::span<const char>{window}.first(got)));
        total += got;
    }
    if (!in.eof()) {
        return false;
    }
    std::array<std::byte, 32> digest{};
    hash.finish(digest);
    report.file_bytes = total;
    report.sha256.clear();
    for (const std::byte b : digest) {
        report.sha256 += fmt::format("{:02x}", std::to_integer<unsigned>(b));
    }
    return true;
}

QcOutcome qc_outcome(const QcReport& report) {
    bool judged = !report.checks.empty();
    bool pass = std::ranges::all_of(report.checks, &QcReportCheck::pass);
    for (const QcReportProgramme& programme : report.programmes) {
        if (!programme.gated) {
            continue;
        }
        for (const meta::QcPresetId id : report.presets) {
            judged = true;
            pass = pass && verdict_of(programme, id).pass();
        }
    }
    if (!judged) {
        return QcOutcome::kNotGated;
    }
    return pass ? QcOutcome::kPass : QcOutcome::kFail;
}

std::string render_qc_report(const QcReport& report, QcReportFormat format) {
    return format == QcReportFormat::kJson ? render_json(report) : render_html(report);
}

}  // namespace iclforge::apps
