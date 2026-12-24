#include "qc_controller.hpp"

#include <QFileInfo>
#include <QSaveFile>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "iclforge/ac3/analysis/levels.hpp"
#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge/ac3/meta/loudness.hpp"
#include "iclforge/ac3/meta/qc.hpp"
#include "iclforge/ac3/version.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#include "iclforge/base/loudness.hpp"
#include "iclforge/base/speaker.hpp"
#include "iclforge/truehd/core/format.hpp"
#include "iclforge/truehd/io/elementary.hpp"
#include "truehd_pcm_source.hpp"
#include "ac4_channels.hpp"
#include "ac4_presentations.hpp"
#include "ac4_sync_word.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "container_input.hpp"
#include "qc_report.hpp"
#include "stream_playback.hpp"

using qc_detail::RawProgramme;
using qc_detail::RawResult;

namespace {

QString to_qstring(std::string_view sv) {
    return QString::fromUtf8(sv.data(), static_cast<qsizetype>(sv.size()));
}

// A human name for each preset - qc_preset_name() (the CLI's kebab-case
// token) is what programmes()'s "id" field reports instead, matched against
// QML's objectName-keying convention (see SegmentedControl.qml's own
// comment on why a stable per-value id matters for Qt Quick Test).
QString preset_display_name(iclforge::ac3::meta::QcPresetId id) {
    switch (id) {
        case iclforge::ac3::meta::QcPresetId::kEbuR128S2: return QStringLiteral("EBU R 128 s2");
        case iclforge::ac3::meta::QcPresetId::kAtscA85: return QStringLiteral("ATSC A/85");
        case iclforge::ac3::meta::QcPresetId::kAtscA85Streaming:
            return QStringLiteral("ATSC A/85 streaming");
        case iclforge::ac3::meta::QcPresetId::kNetflix: return QStringLiteral("Netflix");
        case iclforge::ac3::meta::QcPresetId::kAppleMusicAtmos:
            return QStringLiteral("Apple Music Atmos");
    }
    return QString();
}

// The outcome of one measureFile() attempt, handed back from the worker
// thread to the GUI thread in one QMetaObject::invokeMethod call - see
// QcController::measureFile.
struct MeasureOutcome {
    QString error = QString();  // empty on success
    RawResult result = RawResult();
};

// AC-3 (bsid <= 8): mirrors apps/forge/cli/src/main.cpp's measure_qc_ac3 exactly -
// same per-frame decode loop, same dual-mono split, feeding
// iclforge::ac3::meta::LoudnessMeter instead of printing anything. Kept in step with
// the CLI's own reference implementation deliberately, per this change's own
// brief: run_qc is "exactly what to measure" and "how to read embedded
// metadata off a decoded stream".
std::optional<RawResult> measure_ac3(std::span<const std::byte> stream, QString& error) {
    const auto frames = iclforge::ac3::split_frames(stream);
    if (!frames || frames->empty()) {
        error = QStringLiteral("Not a valid AC-3 stream.");
        return std::nullopt;
    }
    iclforge::ac3::FrameDecoder decoder;
    RawResult result;
    result.codec_label = QStringLiteral("AC-3");
    result.unit_label = QStringLiteral("frame(s)");
    result.unit_count = frames->size();

    bool have_first = false;
    bool dual_mono = false;
    std::optional<iclforge::ac3::meta::LoudnessMeter> meter;      // whole programme
    std::optional<iclforge::ac3::meta::LoudnessMeter> meter_ch1;  // dual mono only
    std::optional<iclforge::ac3::meta::LoudnessMeter> meter_ch2;

    for (const auto& frame : *frames) {
        const auto decoded = decoder.decode_frame(frame);
        if (!decoded) {
            error = QStringLiteral("Decode failed: %1").arg(to_qstring(iclforge::ac3::describe(decoded.error())));
            return std::nullopt;
        }
        if (!have_first) {
            have_first = true;
            dual_mono = decoded->acmod == iclforge::ac3::Acmod::kDualMono;
            result.sample_rate_hz = sample_rate_hz(decoded->sample_rate);
            if (dual_mono) {
                result.layout_label = QStringLiteral("1+1 dual mono");
                meter_ch1.emplace(decoded->sample_rate, iclforge::ac3::Acmod::k1_0, false);
                meter_ch2.emplace(decoded->sample_rate, iclforge::ac3::Acmod::k1_0, false);
                result.programmes.push_back(RawProgramme{.label = QStringLiteral("Ch1"),
                                                          .dialnorm = decoded->dialnorm,
                                                          .compr = decoded->compr});
                result.programmes.push_back(
                    RawProgramme{.label = QStringLiteral("Ch2"),
                                .dialnorm = decoded->dialnorm2.value_or(31),
                                .compr = decoded->compr2});
            } else {
                result.layout_label = to_qstring(iclforge::ac3::analysis::layout_name(decoded->acmod, decoded->lfe));
                meter.emplace(decoded->sample_rate, decoded->acmod, decoded->lfe);
                result.programmes.push_back(
                    RawProgramme{.dialnorm = decoded->dialnorm, .compr = decoded->compr});
            }
        }
        if (dual_mono) {
            const std::array<std::span<const float>, 1> ch1{decoded->channels[0]};
            const std::array<std::span<const float>, 1> ch2{decoded->channels[1]};
            meter_ch1->push(ch1);
            meter_ch2->push(ch2);
        } else {
            std::vector<std::span<const float>> views;
            views.reserve(decoded->channels.size());
            for (const auto& channel : decoded->channels) {
                views.emplace_back(channel);
            }
            meter->push(views);
        }
    }
    // frames is non-empty (checked above), so the loop above ran at least
    // once and its first iteration always emplaces meter_ch1/meter_ch2 or
    // meter, matching dual_mono - both are always engaged by this point.
    if (dual_mono) {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].integrated_lkfs = meter_ch1->integrated_lkfs();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].lra_lu = meter_ch1->loudness_range();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].true_peak_dbtp = meter_ch1->true_peak_dbtp();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[1].integrated_lkfs = meter_ch2->integrated_lkfs();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[1].lra_lu = meter_ch2->loudness_range();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[1].true_peak_dbtp = meter_ch2->true_peak_dbtp();
    } else {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].integrated_lkfs = meter->integrated_lkfs();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].lra_lu = meter->loudness_range();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].true_peak_dbtp = meter->true_peak_dbtp();
    }
    result.seconds = static_cast<double>(result.unit_count) *
                     static_cast<double>(iclforge::ac3::kSamplesPerFrame) /
                     static_cast<double>(result.sample_rate_hz);
    return result;
}

// E-AC-3 (bsid 11-16): mirrors measure_qc_eac3 - measures the INDEPENDENT
// substream's own bed audio only, same scope reasoning that function's own
// comment gives (matching measured_dialnorm's pre-encode pass and, unlike a
// plain decode-and-play, never a dependent's channels). One programme only,
// the first the stream carries, as forge's qc and the player take: a second
// language or an audio description has a loudness and a dialnorm of its own.
std::optional<RawResult> measure_eac3(std::span<const std::byte> stream, QString& error) {
    const auto frames = iclforge::ac3::split_frames(stream);
    const auto ids = iclforge::ac3::programme_ids(stream);
    if (!frames || frames->empty() || !ids || ids->empty()) {
        error = QStringLiteral("Not a valid E-AC-3 stream.");
        return std::nullopt;
    }
    const int programme = ids->front();
    // Heap-allocated (PREfast's C6262, alert #91): Eac3Decoder's per-block
    // scratch members pushed this stack declaration over the threshold -
    // same pattern as examples/atmos_objects.cpp (PR #295).
    auto decoder = std::make_unique<iclforge::ac3::Eac3Decoder>();
    RawResult result;
    result.codec_label = QStringLiteral("E-AC-3");
    result.unit_label = QStringLiteral("access unit(s)");
    if (ids->size() > 1) {
        QStringList carried;
        for (const int id : *ids) {
            carried << QString::number(id);
        }
        result.programme_note = QStringLiteral("programme %1 of %2 (%3)")
                                    .arg(programme)
                                    .arg(ids->size())
                                    .arg(carried.join(QStringLiteral(", ")));
    }

    bool have_first = false;
    bool dual_mono = false;
    std::size_t samples = 0;
    std::optional<iclforge::ac3::meta::LoudnessMeter> meter;
    std::optional<iclforge::ac3::meta::LoudnessMeter> meter_ch1;
    std::optional<iclforge::ac3::meta::LoudnessMeter> meter_ch2;

    const auto ingest = [&](const iclforge::ac3::DecodedSubstream& sub) {
        if (sub.strmtyp == iclforge::ac3::eac3::StreamType::kDependent ||
            sub.substreamid != programme) {
            return;
        }
        if (!have_first) {
            have_first = true;
            dual_mono = sub.acmod == iclforge::ac3::Acmod::kDualMono;
            result.sample_rate_hz = sample_rate_hz(sub.sample_rate);
            if (dual_mono) {
                result.layout_label = QStringLiteral("1+1 dual mono");
                meter_ch1.emplace(sub.sample_rate, iclforge::ac3::Acmod::k1_0, false);
                meter_ch2.emplace(sub.sample_rate, iclforge::ac3::Acmod::k1_0, false);
                result.programmes.push_back(RawProgramme{
                    .label = QStringLiteral("Ch1"), .dialnorm = sub.dialnorm, .compr = sub.compr});
                result.programmes.push_back(
                    RawProgramme{.label = QStringLiteral("Ch2"),
                                .dialnorm = sub.dialnorm2.value_or(31),
                                .compr = sub.compr2});
            } else {
                result.layout_label =
                    to_qstring(iclforge::ac3::analysis::layout_name(sub.acmod, sub.lfe));
                meter.emplace(sub.sample_rate, sub.acmod, sub.lfe);
                result.programmes.push_back(
                    RawProgramme{.dialnorm = sub.dialnorm, .compr = sub.compr});
            }
        }
        ++result.unit_count;
        // §E2.3.1.4: a frame codes 1, 2, 3 or 6 blocks, so its length is its own.
        samples += sub.channels.front().size();
        if (dual_mono) {
            const std::array<std::span<const float>, 1> ch1{sub.channels[0]};
            const std::array<std::span<const float>, 1> ch2{sub.channels[1]};
            meter_ch1->push(ch1);
            meter_ch2->push(ch2);
        } else {
            std::vector<std::span<const float>> views;
            views.reserve(sub.channels.size());
            for (const auto& channel : sub.channels) {
                views.emplace_back(channel);
            }
            meter->push(views);
        }
    };

    for (const auto& frame : *frames) {
        const auto decoded = decoder->decode_substream(frame);
        if (!decoded) {
            error = QStringLiteral("Decode failed (code %1).")
                        .arg(static_cast<int>(decoded.error()));
            return std::nullopt;
        }
        if (decoded->has_value()) {
            ingest(**decoded);
        }
    }
    for (const auto& sub : decoder->flush()) {
        ingest(sub);
    }

    if (!have_first) {
        error = QStringLiteral("Stream carried no independent substream.");
        return std::nullopt;
    }
    // have_first is checked just above and only ingest() sets it, in the same
    // branch that emplaces meter_ch1/meter_ch2 or meter (matching dual_mono),
    // so whichever one dual_mono selects is always engaged by this point.
    if (dual_mono) {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].integrated_lkfs = meter_ch1->integrated_lkfs();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].lra_lu = meter_ch1->loudness_range();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].true_peak_dbtp = meter_ch1->true_peak_dbtp();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[1].integrated_lkfs = meter_ch2->integrated_lkfs();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[1].lra_lu = meter_ch2->loudness_range();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[1].true_peak_dbtp = meter_ch2->true_peak_dbtp();
    } else {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].integrated_lkfs = meter->integrated_lkfs();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].lra_lu = meter->loudness_range();
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        result.programmes[0].true_peak_dbtp = meter->true_peak_dbtp();
    }
    result.seconds = static_cast<double>(samples) / static_cast<double>(result.sample_rate_hz);
    return result;
}

// AC-4: mirrors forge's measure_qc_ac4 (apps/forge/cli/src/commands/analysis.cpp) at
// layout=bed - the presentation `presentation` chooses (the decoder's own
// choice where unset), decoded as the stream codes it (no output level, so no
// DRC, dialogue enhancement or downmix), metered over its 1/0, 2/0, 3/0 or 3/2
// bed in A/52's order, a 7.X element's last pair left out, and compared with
// the dialnorm and stated loudness the stream sends.
std::optional<RawResult> measure_ac4(std::span<const std::byte> stream,
                                     std::optional<std::size_t> presentation, QString& error) {
    const iclforge::ac4::ScanResult scan = iclforge::ac4::scan(stream);
    if (scan.frames.empty()) {
        error = QStringLiteral("Not a valid AC-4 stream.");
        return std::nullopt;
    }
    iclforge::ac4::DecoderConfig config;
    config.presentation.index = presentation;
    iclforge::ac4::Decoder decoder(config);
    RawResult result;
    result.codec_label = QStringLiteral("AC-4");
    result.unit_label = QStringLiteral("frame(s)");
    result.ac4 = true;
    for (const auto& row : forge_gui::ac4_presentation_rows(scan.frames)) {
        result.presentations.append(QString::fromStdString(row.label));
    }
    std::optional<iclforge::ac3::meta::LoudnessMeter> meter;
    std::vector<std::size_t> order;
    std::vector<iclforge::ac4::Speaker> layout;
    std::uint64_t samples = 0;
    std::vector<std::span<const float>> views;
    std::size_t number = 0;
    for (const iclforge::ac4::SyncFrame& frame : scan.frames) {
        ++number;
        const auto decoded = decoder.decode(frame.raw_ac4_frame);
        if (!decoded.has_value()) {
            error = QStringLiteral("Frame %1: %2")
                        .arg(number)
                        .arg(to_qstring(decoder.refusal_reason()));
            return std::nullopt;
        }
        if (!decoded->has_value()) {
            continue;  // waiting for an I-frame
        }
        const iclforge::ac4::DecodedFrame& pcm = **decoded;
        if (!meter) {
            if (pcm.sample_rate_hz != 44100 && pcm.sample_rate_hz != 48000) {
                // The loudness meter's K-weighting is derived for 32, 44.1 and 48 kHz only, and a
                // stream with an HSF extension decodes at 96 or 192 kHz.
                error = QStringLiteral(
                            "This AC-4 stream decodes at %1 Hz, and the loudness meter is made for "
                            "44.1 and 48 kHz only.")
                            .arg(pcm.sample_rate_hz);
                return std::nullopt;
            }
            layout = pcm.speakers;
            result.sample_rate_hz = static_cast<std::uint32_t>(pcm.sample_rate_hz);
            result.presentation = pcm.presentation;
            order =
                iclforge::apps::ac4_order(std::span{pcm.speakers}, iclforge::apps::ac4_meter_rank);
            std::erase_if(order, [&](std::size_t c) {
                return iclforge::apps::ac4_meter_rank(pcm.speakers[c]) >= 99;
            });
            const bool lfe =
                std::ranges::find(pcm.speakers, iclforge::ac4::Speaker::kLfe) != pcm.speakers.end();
            const iclforge::ac3::Acmod acmod = iclforge::apps::ac4_bed_acmod(pcm.speakers);
            const iclforge::ac3::SampleRate rate = pcm.sample_rate_hz == 44100
                                                  ? iclforge::ac3::SampleRate::k44100
                                                  : iclforge::ac3::SampleRate::k48000;
            meter.emplace(rate, acmod, lfe);
            result.layout_label = to_qstring(iclforge::ac3::analysis::layout_name(acmod, lfe));
        } else if (pcm.speakers != layout ||
                   static_cast<std::uint32_t>(pcm.sample_rate_hz) != result.sample_rate_hz) {
            error = QStringLiteral(
                        "Frame %1: the channel layout or sample rate changes mid-stream.")
                        .arg(number);
            return std::nullopt;
        }
        views.clear();
        for (const std::size_t c : order) {
            views.emplace_back(pcm.channels[c]);
        }
        meter->push(views);
        samples += pcm.samples;
        ++result.unit_count;
    }
    if (!meter) {
        error = QStringLiteral("No frame decoded; the stream sent no I-frame.");
        return std::nullopt;
    }
    const iclforge::ac4::PresentationMetadata& metadata = decoder.metadata();
    result.programmes.push_back(RawProgramme{.integrated_lkfs = meter->integrated_lkfs(),
                                             .lra_lu = meter->loudness_range(),
                                             .true_peak_dbtp = meter->true_peak_dbtp(),
                                             .ac4 = true,
                                             .ac4_dialnorm_dbfs = metadata.loudness.dialnorm_dbfs,
                                             .stated_lkfs = metadata.loudness.integrated_lkfs});
    result.seconds = static_cast<double>(samples) / static_cast<double>(result.sample_rate_hz);
    return result;
}

// libs/truehd's channel names, as the speakers the BS.1770-5 Annex 3 weights are keyed on: the
// mapping `forge qc` makes (apps/forge/cli/src/commands/truehd_containers.cpp), so that the window
// and the command line give the same number. The less common pairs map to the nearest speaker.
std::optional<iclforge::base::Speaker> speaker_of(iclforge::truehd::Channel channel) {
    using C = iclforge::truehd::Channel;
    using S = iclforge::base::Speaker;
    switch (channel) {
        case C::kL:
            return S::kLeft;
        case C::kR:
            return S::kRight;
        case C::kC:
            return S::kCentre;
        case C::kLfe:
            return S::kLfe;
        case C::kLs:
        case C::kLsd:
            return S::kLeftSurround;
        case C::kRs:
        case C::kRsd:
            return S::kRightSurround;
        case C::kLvh:
            return S::kTopFrontLeft;
        case C::kRvh:
            return S::kTopFrontRight;
        case C::kLc:
            return S::kLeftScreen;
        case C::kRc:
            return S::kRightScreen;
        case C::kLrs:
            return S::kLeftBack;
        case C::kRrs:
            return S::kRightBack;
        case C::kCs:
            return S::kCentreBack;
        case C::kTs:
            return S::kTopCentre;
        case C::kLw:
            return S::kLeftWide;
        case C::kRw:
            return S::kRightWide;
        case C::kCvh:
            return S::kTopFrontCentre;
        case C::kLfe2:
            return S::kLfe2;
    }
    return std::nullopt;
}

// Whether the file opens as a TrueHD or MLP stream (an access unit with a major sync in its head).
bool is_truehd_file(std::ifstream& in) {
    std::vector<std::byte> head(iclforge::truehd::kMaxLeadingBytes + 4096);
    in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
    in.clear();
    in.seekg(0);
    return head.size() >= 8 && iclforge::truehd::find_stream_start(head).has_value();
}

// TrueHD and MLP, as `forge qc` measures them (apps/forge/cli/src/commands/truehd_tools.cpp): the
// integrated loudness, range and true peak of each presentation the stream has, the dialogue norm
// the major sync stores beside the measurement, and an integrity gate - the lossless check of
// every restart interval, the other checks of the decode, and TH spec section 18's data rate
// against the peak the stream declares. The file is read a window at a time, once for each
// presentation and once through every substream, never held whole.
std::optional<RawResult> measure_truehd(const QString& path, QString& error) {
    namespace th = iclforge::truehd;
    constexpr std::size_t kWindow = 4096;

    // The first major sync: how many substreams there are, and the dialogue norms.
    std::ifstream head_in{path.toStdString(), std::ios::binary};
    std::vector<std::byte> head(th::kMaxLeadingBytes + 4096);
    head_in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(std::max<std::streamsize>(head_in.gcount(), 0)));
    const auto probed = th::probe_stream(head);
    if (!probed) {
        error = QStringLiteral("%1: %2").arg(path, to_qstring(th::to_string(probed.error().kind)));
        return std::nullopt;
    }
    const th::MajorSync& sync = probed->major_sync;
    const int presentations = std::min(probed->num_substreams, 3);
    constexpr std::array<th::Presentation, 3> kDecoder{th::Presentation::k2ch,
                                                       th::Presentation::k6ch,
                                                       th::Presentation::k8ch};
    constexpr std::array<const char*, 3> kNames{"2ch", "6ch", "8ch"};

    RawResult result;
    result.codec_label = sync.kind == th::StreamKind::kTrueHd ? QStringLiteral("TrueHD")
                                                              : QStringLiteral("MLP");
    result.unit_label = QStringLiteral("access unit(s)");
    result.sample_rate_hz = probed->sample_rate;

    for (int i = 0; i < presentations; ++i) {
        auto source = forge_gui::TruehdPcmSource::open(path.toStdString(),
                                                        kDecoder[static_cast<std::size_t>(i)]);
        if (!source) {
            error = QString::fromStdString(source.error());
            return std::nullopt;
        }
        const auto& info = (*source)->info();
        QString names;
        std::vector<iclforge::base::Speaker> speakers;
        for (const th::Channel channel : info.layout) {
            if (const auto speaker = speaker_of(channel)) {
                speakers.push_back(*speaker);
            }
            names += (names.isEmpty() ? QString() : QStringLiteral(" ")) +
                     to_qstring(th::channel_name(channel));
        }
        const bool named = !info.layout.empty() && speakers.size() == info.layout.size();
        std::optional<iclforge::base::LoudnessMeter> meter;
        if (named) {
            meter.emplace(info.sample_rate, std::span<const iclforge::base::Speaker>{speakers});
        }
        std::vector<std::vector<float>> planar;
        std::vector<std::span<const float>> views;
        std::uint64_t at = 0;
        while (const std::size_t got = (*source)->read(at, kWindow, planar)) {
            if (meter) {
                views.clear();
                for (const auto& plane : planar) {
                    views.emplace_back(plane);
                }
                meter->push(views);
            }
            at += got;
        }
        RawProgramme programme;
        programme.label = QStringLiteral("%1 (%2)")
                              .arg(QLatin1String(kNames[static_cast<std::size_t>(i)]),
                                   named ? names : QStringLiteral("%1 channels").arg(info.channels));
        if (meter) {
            programme.integrated_lkfs = meter->integrated_lkfs();
            programme.lra_lu = meter->loudness_range();
            programme.true_peak_dbtp = meter->true_peak_dbtp();
        }
        // The dialogue norm the major sync stores for this presentation (TH spec section 14; its
        // meaning is provisional, libs/truehd/ERRATA.md questions 51 to 55), read as -n dBFS. The 2
        // channel field holds the norm plus 6, which `forge qc` takes off too.
        const auto& meaning = sync.channel_meaning;
        // Outside 1 to 31 the stream states no norm, and 0 stands for that.
        const int norm = sync.kind != th::StreamKind::kTrueHd ? 0
                         : i == 0                             ? meaning.twoch_dialogue_norm - 6
                         : i == 1                             ? meaning.sixch_dialogue_norm
                                                              : meaning.eightch_dialogue_norm;
        programme.dialnorm = norm >= 1 && norm <= 31 ? norm : 0;
        result.programmes.push_back(std::move(programme));
        result.unit_count = info.units;
        result.seconds = static_cast<double>(info.frames) / static_cast<double>(info.sample_rate);
        result.layout_label = named ? names : QStringLiteral("%1 channels").arg(info.channels);
    }

    // The integrity gate: every substream decoded, the checks counted.
    auto all = forge_gui::TruehdPcmSource::open(path.toStdString(), th::Presentation::kAll);
    if (!all) {
        error = QString::fromStdString(all.error());
        return std::nullopt;
    }
    {
        std::vector<std::vector<float>> planar;
        std::uint64_t at = 0;
        while (const std::size_t got = (*all)->read(at, kWindow * 4, planar)) {
            at += got;
        }
    }
    const auto counters = (*all)->counters();
    const auto& rate = (*all)->info().rate;
    const auto ending = iclforge::apps::truehd_probe::terminator_report(counters);
    const std::uint64_t errors = (*all)->decode_errors();
    result.integrity_checked = true;
    result.integrity_ok = counters.lossless_check_failures == 0 && counters.check_failures == 0 &&
                          errors == 0 && rate.violations == 0 && ending.violations() == 0;
    result.integrity_text =
        QStringLiteral("lossless check: %1 restart interval(s) ok, %2 failed · other checks (access "
                       "unit, CRC, parity) failed: %3 · %4 unit(s) could not be decoded · data "
                       "rate: declared peak %5 Mbit/s, largest unit %6 Mbit/s, %7 unit(s) start "
                       "before the unit ahead has arrived (TH spec section 18, worst %8 ms short) · "
                       "stream end (TH spec section 16.5): %9 terminator word(s) at most in a substream, "
                       "%10 out of place")
            .arg(counters.lossless_checks_ok)
            .arg(counters.lossless_check_failures)
            .arg(counters.check_failures)
            .arg(errors)
            .arg(static_cast<double>(rate.declared_bps) / 1e6, 0, 'f', 2)
            .arg(static_cast<double>(rate.max_unit_rate_bps) / 1e6, 0, 'f', 2)
            .arg(rate.violations)
            .arg(rate.worst_overrun_ms, 0, 'f', 2)
            .arg(ending.words)
            .arg(ending.violations());
    if (result.programmes.empty()) {
        error = QStringLiteral("%1 has no presentation to measure.").arg(path);
        return std::nullopt;
    }
    return result;
}

// Reads the whole file, dispatches on the AC-4 sync word and then on what the
// syncframes are (reads_as_access_units, as run_qc does) and measures it. Runs
// entirely on the calling thread - measureFile() below is what moves this off
// the GUI thread.
MeasureOutcome measure_file(const QString& path, std::optional<std::size_t> presentation) {
    MeasureOutcome outcome;
    std::ifstream in{path.toStdString(), std::ios::binary};
    if (!in) {
        outcome.error = QStringLiteral("Could not open %1.").arg(path);
        return outcome;
    }
    // TrueHD and MLP are streamed, a presentation at a time, and never held whole.
    if (is_truehd_file(in)) {
        in.close();
        QString truehd_error;
        auto measured = measure_truehd(path, truehd_error);
        if (!measured) {
            outcome.error = truehd_error;
            return outcome;
        }
        outcome.result = std::move(*measured);
        return outcome;
    }
    const std::vector<char> raw{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (raw.empty()) {
        outcome.error = QStringLiteral("%1 is empty.").arg(path);
        return outcome;
    }
    std::vector<std::byte> file_bytes(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        file_bytes[i] = static_cast<std::byte>(static_cast<unsigned char>(raw[i]));
    }

    // container readers (mkv/mp4/ts): the file itself unchanged if it is not a container this
    // build reads, or the first AC-3/E-AC-3 track demuxed out of one - the
    // same sniff-and-demux forge's own decode/qc/levels/play/monitor use.
    auto demuxed = iclforge::apps::elementary_stream_from_bytes(file_bytes);
    if (!demuxed.error.empty()) {
        outcome.error = QStringLiteral("%1 is a %2").arg(path, to_qstring(demuxed.error));
        return outcome;
    }
    const auto stream = std::move(demuxed.bytes);

    QString error;
    if (iclforge::apps::is_ac4_stream(stream)) {
        auto measured = measure_ac4(stream, presentation, error);
        if (!measured) {
            outcome.error = error;
            return outcome;
        }
        outcome.result = std::move(*measured);
        return outcome;
    }
    const auto bsid = iclforge::ac3::stream_bsid(stream);
    if (!bsid) {
        outcome.error = QStringLiteral("%1 is too short to hold a syncframe.").arg(path);
        return outcome;
    }

    auto measured = iclforge::apps::reads_as_access_units(stream) ? measure_eac3(stream, error)
                                                                  : measure_ac3(stream, error);
    if (!measured) {
        outcome.error = error;
        return outcome;
    }
    outcome.result = std::move(*measured);
    return outcome;
}

// The dialnorm the measured loudness would give, in AC-4's steps of 0.25 dB: a level, 0 to -31.75
// dBFS. 0.0 - x so that 0 dB is not -0.
double ac4_derived_dialnorm(double lkfs) {
    return 0.0 - std::clamp(std::round(-lkfs * 4.0) / 4.0, 0.0, 31.75);
}

// The measurement as the report file holds it, judged as `forge qc` judges it: of a TrueHD stream's
// presentations, the largest.
iclforge::apps::QcReport report_of(const RawResult& result, int preset_index) {
    iclforge::apps::QcReport report{.tool = "Forge " + std::string{iclforge::ac3::version_full},
                                    .codec = result.codec_label.toStdString(),
                                    .layout = result.layout_label.toStdString(),
                                    .sample_rate_hz = result.sample_rate_hz,
                                    .units = result.unit_count,
                                    .unit_label = result.unit_label.toStdString(),
                                    .seconds = result.seconds};
    if (result.integrity_checked) {
        report.checks.push_back({.name = "Integrity",
                                 .detail = result.integrity_text.toStdString(),
                                 .pass = result.integrity_ok});
    }
    if (result.ac4 && result.presentations.size() > 1) {
        report.notes.push_back(
            "Measured presentation: " +
            result.presentations.value(static_cast<qsizetype>(result.presentation)).toStdString());
    }
    if (preset_index == 0) {
        report.presets.assign(iclforge::ac3::meta::kQcPresetIds.begin(),
                              iclforge::ac3::meta::kQcPresetIds.end());
    } else {
        report.presets.push_back(
            iclforge::ac3::meta::kQcPresetIds[static_cast<std::size_t>(preset_index - 1)]);
    }
    for (std::size_t i = 0; i < result.programmes.size(); ++i) {
        const RawProgramme& p = result.programmes[i];
        iclforge::apps::QcReportProgramme programme{
            .label = p.label.toStdString(),
            .method = result.integrity_checked
                          ? "BS.1770-5 Annex 3, by the speakers the major sync names"
                          : "BS.1770 Annex 1, Table 3 weights over the Table 5.8 bed",
            .integrated_lkfs = p.integrated_lkfs,
            .loudness_range_lu = p.lra_lu,
            .true_peak_dbtp = p.true_peak_dbtp,
            .stated_lkfs = p.stated_lkfs,
            .gated = !result.integrity_checked || i + 1 == result.programmes.size()};
        if (p.ac4) {
            programme.dialnorm_lkfs = p.ac4_dialnorm_dbfs;
            if (p.integrated_lkfs) {
                programme.derived_dialnorm_lkfs = ac4_derived_dialnorm(*p.integrated_lkfs);
            }
        } else {
            // A TrueHD presentation may state no norm; the report then leaves it out.
            if (!result.integrity_checked || p.dialnorm != 0) {
                programme.dialnorm_lkfs = 0.0 - static_cast<double>(p.dialnorm);
            }
            if (p.integrated_lkfs) {
                programme.derived_dialnorm_lkfs =
                    0.0 - static_cast<double>(
                              iclforge::ac3::meta::dialnorm_from_lkfs(*p.integrated_lkfs));
            }
            if (p.compr) {
                programme.compr_db =
                    iclforge::ac3::meta::to_db(iclforge::ac3::meta::compr_gain(*p.compr));
            }
        }
        report.programmes.push_back(std::move(programme));
    }
    return report;
}

// Describes the measured file and writes the report; why it could not, or an empty string.
QString write_report(iclforge::apps::QcReport report, const QString& measured, const QString& path,
                     iclforge::apps::QcReportFormat format) {
    if (!iclforge::apps::describe_qc_source(report, QFileInfo{measured}.filesystemFilePath())) {
        return QStringLiteral("Could not read %1 again for the report.").arg(measured);
    }
    const std::string text = iclforge::apps::render_qc_report(report, format);
    // Written whole or not at all, so that a failure leaves an earlier report as it was.
    QSaveFile out{path};
    if (!out.open(QIODevice::WriteOnly) ||
        out.write(text.data(), static_cast<qint64>(text.size())) !=
            static_cast<qint64>(text.size()) ||
        !out.commit()) {
        return QStringLiteral("Could not write %1: %2").arg(path, out.errorString());
    }
    return QString();
}

}  // namespace

QcController::QcController(QObject* parent) : QObject(parent) {}

QcController::~QcController() { jobs_.wait(); }

QString QcController::summaryLine() const {
    if (!result_) {
        return QString();
    }
    auto line = QStringLiteral("%1 · %2 · %3 Hz · %4 %5 · %6 s")
                    .arg(result_->codec_label, result_->layout_label)
                    .arg(result_->sample_rate_hz)
                    .arg(result_->unit_count)
                    .arg(result_->unit_label)
                    .arg(result_->seconds, 0, 'f', 2);
    if (!result_->programme_note.isEmpty()) {
        line += QStringLiteral(" · ") + result_->programme_note;
    }
    return line;
}

QStringList QcController::presetNames() const {
    QStringList names{QStringLiteral("All presets")};
    for (const auto id : iclforge::ac3::meta::kQcPresetIds) {
        names.append(preset_display_name(id));
    }
    return names;
}

void QcController::setPresetIndex(int index) {
    const int clamped =
        std::clamp(index, 0, static_cast<int>(iclforge::ac3::meta::kQcPresetIds.size()));
    if (clamped == preset_index_) {
        return;
    }
    preset_index_ = clamped;
    emit presetChanged();
    emit resultChanged();  // programmes()'s preset filtering depends on this
}

QVariantList QcController::programmes() const {
    QVariantList out;
    if (!result_) {
        return out;
    }
    for (const auto& p : result_->programmes) {
        QVariantMap row;
        row[QStringLiteral("label")] = p.label;
        const bool has_loudness = p.integrated_lkfs.has_value();
        row[QStringLiteral("hasLoudness")] = has_loudness;
        row[QStringLiteral("integratedLkfs")] = p.integrated_lkfs.value_or(0.0);
        const bool has_lra = p.lra_lu.has_value();
        row[QStringLiteral("hasLra")] = has_lra;
        row[QStringLiteral("lra")] = p.lra_lu.value_or(0.0);
        const bool has_true_peak = p.true_peak_dbtp.has_value();
        row[QStringLiteral("hasTruePeak")] = has_true_peak;
        row[QStringLiteral("truePeakDbtp")] = p.true_peak_dbtp.value_or(0.0);
        row[QStringLiteral("hasCompr")] = p.compr.has_value();
        row[QStringLiteral("comprDb")] =
            p.compr ? iclforge::ac3::meta::to_db(iclforge::ac3::meta::compr_gain(*p.compr)) : 0.0;
        row[QStringLiteral("hasStatedLkfs")] = p.stated_lkfs.has_value();
        row[QStringLiteral("statedLkfs")] = p.stated_lkfs.value_or(0.0);
        // A TrueHD presentation may state no norm, held as 0.
        const bool states_dialnorm = !result_->integrity_checked || p.dialnorm != 0;
        if (p.ac4) {
            // AC-4's dialnorm in dB below full scale, in its steps of 0.25
            // (ETSI TS 103 190-1 clause 4.3.12.2.1), and the dialnorm the
            // measured loudness would give, to the same step; 0.0 - x so that
            // 0 dB is not -0.
            const bool has_dialnorm = p.ac4_dialnorm_dbfs.has_value();
            const double dialnorm = has_dialnorm ? 0.0 - *p.ac4_dialnorm_dbfs : 0.0;
            const double implied =
                has_loudness ? std::clamp(std::round(-*p.integrated_lkfs * 4.0) / 4.0, 0.0, 31.75)
                             : dialnorm;
            row[QStringLiteral("hasDialnorm")] = has_dialnorm;
            row[QStringLiteral("dialnorm")] = dialnorm;
            row[QStringLiteral("claimedLkfs")] = -dialnorm;
            row[QStringLiteral("deltaDb")] = has_loudness ? *p.integrated_lkfs + dialnorm : 0.0;
            row[QStringLiteral("impliedDialnorm")] = implied;
            row[QStringLiteral("dialnormMatches")] =
                has_loudness && has_dialnorm && implied == dialnorm;
        } else if (has_loudness) {
            const double claimed_lkfs = -static_cast<double>(p.dialnorm);
            row[QStringLiteral("hasDialnorm")] = states_dialnorm;
            row[QStringLiteral("dialnorm")] = p.dialnorm;
            row[QStringLiteral("claimedLkfs")] = claimed_lkfs;
            const int implied = iclforge::ac3::meta::dialnorm_from_lkfs(*p.integrated_lkfs);
            row[QStringLiteral("deltaDb")] = *p.integrated_lkfs - claimed_lkfs;
            row[QStringLiteral("impliedDialnorm")] = implied;
            row[QStringLiteral("dialnormMatches")] = states_dialnorm && implied == p.dialnorm;
        } else {
            row[QStringLiteral("hasDialnorm")] = states_dialnorm;
            row[QStringLiteral("dialnorm")] = p.dialnorm;
            row[QStringLiteral("claimedLkfs")] = -static_cast<double>(p.dialnorm);
            row[QStringLiteral("deltaDb")] = 0.0;
            row[QStringLiteral("impliedDialnorm")] = p.dialnorm;
            row[QStringLiteral("dialnormMatches")] = false;
        }

        QVariantList presets;
        const auto add_preset = [&](iclforge::ac3::meta::QcPresetId id) {
            const auto preset = iclforge::ac3::meta::qc_preset(id);
            const auto verdict =
                iclforge::ac3::meta::evaluate_qc_gate(preset, p.integrated_lkfs, p.true_peak_dbtp);
            QVariantMap preset_row;
            preset_row[QStringLiteral("id")] = to_qstring(iclforge::ac3::meta::qc_preset_name(id));
            preset_row[QStringLiteral("name")] = preset_display_name(id);
            preset_row[QStringLiteral("targetLkfs")] = preset.target_lkfs;
            preset_row[QStringLiteral("toleranceLu")] = preset.tolerance_lu;
            preset_row[QStringLiteral("maxTruePeakDbtp")] = preset.max_true_peak_dbtp;
            // The document, version and date this row's numbers came out of,
            // and whether its loudness figure is a band to sit inside or a
            // ceiling not to exceed - a verdict against an unnamed edition,
            // or a ceiling drawn as a band, is not a QC result anyone can act
            // on. See ac3/meta/qc.hpp.
            preset_row[QStringLiteral("source")] = to_qstring(preset.source);
            preset_row[QStringLiteral("loudnessIsCeiling")] =
                preset.loudness_limit == iclforge::ac3::meta::QcLoudnessLimit::kCeiling;
            preset_row[QStringLiteral("loudnessDelta")] = verdict.loudness_delta_lu.value_or(0.0);
            preset_row[QStringLiteral("loudnessPass")] = verdict.loudness_pass;
            preset_row[QStringLiteral("truePeakMargin")] =
                verdict.true_peak_margin_dbtp.value_or(0.0);
            preset_row[QStringLiteral("truePeakPass")] = verdict.true_peak_pass;
            preset_row[QStringLiteral("pass")] = verdict.pass();
            presets.append(preset_row);
        };
        if (preset_index_ == 0) {
            for (const auto id : iclforge::ac3::meta::kQcPresetIds) {
                add_preset(id);
            }
        } else {
            add_preset(
                iclforge::ac3::meta::kQcPresetIds[static_cast<std::size_t>(preset_index_ - 1)]);
        }
        row[QStringLiteral("presets")] = presets;

        out.append(row);
    }
    return out;
}

void QcController::measureFile(const QUrl& url) {
    if (busy_) {
        return;
    }
    const QString path = url.toLocalFile();
    if (path.isEmpty()) {
        return;
    }
    // A new file starts at the decoder's own choice of presentation, as a
    // plain `forge qc` does.
    if (path != file_path_ && presentation_index_ != -1) {
        presentation_index_ = -1;
        emit presentationChanged();
    }
    file_path_ = path;
    emit filePathChanged();
    measurePath(path);
}

void QcController::setPresentationIndex(int index) {
    const int wanted = std::max(index, -1);
    if (busy_ || wanted == presentation_index_) {
        return;
    }
    presentation_index_ = wanted;
    emit presentationChanged();
    if (result_ && result_->ac4 && !file_path_.isEmpty()) {
        measurePath(file_path_);
    }
}

void QcController::setReportText(const QString& text, bool failed) {
    if (text == report_text_ && failed == report_failed_) {
        return;
    }
    report_text_ = text;
    report_failed_ = failed;
    emit reportChanged();
}

void QcController::saveReport(const QUrl& url) {
    const QString path = url.toLocalFile();
    if (busy_ || !result_ || path.isEmpty()) {
        return;
    }
    const auto format = iclforge::apps::qc_report_format(path.toStdString());
    if (!format) {
        setReportText(QStringLiteral("A report's name ends in .html or .json."), true);
        return;
    }
    if (QFileInfo{path} == QFileInfo{file_path_}) {
        setReportText(QStringLiteral("%1 is the file that was measured.").arg(path), true);
        return;
    }
    busy_ = true;
    emit busyChanged();
    jobs_.run([this, path, measured = file_path_, format = *format,
               report = report_of(*result_, preset_index_)]() mutable {
        const QString error = write_report(std::move(report), measured, path, format);
        QMetaObject::invokeMethod(this, [this, path, error] {
            busy_ = false;
            emit busyChanged();
            setReportText(error.isEmpty() ? QStringLiteral("Report saved to %1").arg(path) : error,
                          !error.isEmpty());
        });
    });
}

void QcController::measurePath(const QString& path) {
    setReportText(QString(), false);
    busy_ = true;
    emit busyChanged();
    const std::optional<std::size_t> presentation =
        presentation_index_ >= 0
            ? std::optional<std::size_t>{static_cast<std::size_t>(presentation_index_)}
            : std::nullopt;
    jobs_.run([this, path, presentation] {
        auto outcome = measure_file(path, presentation);
        QMetaObject::invokeMethod(this, [this, outcome = std::move(outcome)]() mutable {
            busy_ = false;
            error_ = outcome.error;
            result_ = outcome.error.isEmpty() ? std::make_optional(std::move(outcome.result))
                                              : std::nullopt;
            emit busyChanged();
            emit resultChanged();
        });
    });
}
