#pragma once

// The delivery report of a QC measurement: the figures `forge qc` prints and the Forge GUI's QC
// panel shows, as a file to keep or to hand over with the stream it is about. JSON for a script,
// and a self-contained HTML page (no script, no outside file) for a person.
//
// The front ends measure; this holds what they measured and writes it down. The verdicts are
// worked out here from the figures, with the evaluate_qc_gate() both front ends show theirs from,
// so that a report cannot say otherwise than the screen did.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/ac3/meta/qc.hpp"

namespace iclforge::apps {

struct QcReportProgramme {
    // Empty for a stream's only programme; "Ch1" and "Ch2" for 1+1; the presentation for TrueHD.
    std::string label = {};
    // Which algorithm the figures came out of. BS.1770 has several, and they need not agree.
    std::string method = {};
    std::optional<double> integrated_lkfs = std::nullopt;
    std::optional<double> loudness_range_lu = std::nullopt;
    std::optional<double> true_peak_dbtp = std::nullopt;
    // What the stream says about itself: the dialnorm as a level (dialnorm 27 is -27 LKFS), the
    // compr word as a gain, and the integrated loudness an AC-4 stream states.
    std::optional<double> dialnorm_lkfs = std::nullopt;
    std::optional<double> compr_db = std::nullopt;
    std::optional<double> stated_lkfs = std::nullopt;
    // The dialnorm the measured loudness would give, in the codec's own step.
    std::optional<double> derived_dialnorm_lkfs = std::nullopt;
    // Whether the gates are judged on this programme. qc judges one presentation of TrueHD and
    // reports the others beside it.
    bool gated = true;
};

// One integrity check of the stream itself, which TrueHD and MLP have (parity, CRC, the lossless
// check, the data rate).
struct QcReportCheck {
    std::string name = {};
    std::string detail = {};
    bool pass = true;
};

struct QcReport {
    std::string file_name = {};  // without its directory, which means nothing to a recipient
    // The file as it was read, so that the report can be matched to it later. Absent for a pipe.
    std::optional<std::uint64_t> file_bytes = std::nullopt;
    std::string sha256 = {};
    std::string measured_at = {};  // UTC, ISO 8601
    std::string tool = {};         // name and version
    std::string codec = {};
    std::string layout = {};
    std::uint32_t sample_rate_hz = 0;
    std::uint64_t units = 0;
    std::string unit_label = {};
    double seconds = 0.0;
    // What the figures do not cover, in a sentence each.
    std::vector<std::string> notes = {};
    std::vector<QcReportCheck> checks = {};
    std::vector<QcReportProgramme> programmes = {};
    std::vector<iclforge::ac3::meta::QcPresetId> presets = {};
};

enum class QcReportFormat : std::uint8_t { kJson, kHtml };

// The format a report's file name asks for (.json, or .html and .htm, in any case); nothing for
// any other name.
[[nodiscard]] std::optional<QcReportFormat> qc_report_format(std::string_view path);

// Fills in file_name, file_bytes and sha256 from the file at `path`, and measured_at from the
// clock. False when the file cannot be read. For "-", standard input, only the name and the time.
[[nodiscard]] bool describe_qc_source(QcReport& report,
                                      const std::filesystem::path& path);

enum class QcOutcome : std::uint8_t { kPass, kFail, kNotGated };

// Pass when every check and every requested gate passed; not gated when there were neither.
[[nodiscard]] QcOutcome qc_outcome(const QcReport& report);

[[nodiscard]] std::string render_qc_report(const QcReport& report, QcReportFormat format);

}  // namespace iclforge::apps
