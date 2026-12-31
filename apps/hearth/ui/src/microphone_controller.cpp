#include "microphone_controller.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QVariant>

// Qt's headers define `slots` as a macro, and iclforge::render::OutputLayout has a method of that
// name (hearth-ui-qt-slots-macro-collides-with-render-layout): undone before the engine's headers,
// which reach render.hpp through the item loader.
#undef slots

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

#include "item_loader.hpp"
#include "microphone_input.hpp"
#include "microphone_session.hpp"
#include "reference_melody.hpp"
#include "performance_stream.hpp"
#include "take_recorder.hpp"

namespace iclforge::inline v1::hearth::ui {

namespace {

constexpr int kTickMs = 20;
// What the page is told every this many ticks: 100 ms, which is as often as a meter is worth
// repainting and keeps the bindings quiet.
constexpr int kPublishEvery = 5;
// A line's mark has three levels: under 45 %, under 75 %, and 75 % or more. Where they fall is
// presentation, not measurement; the percentage is shown beside the mark.
constexpr int kLevelMid = 45;
constexpr int kLevelHigh = 75;
// A line the singer was voiced for less than this share of its notes' time is "not sung".
constexpr double kNotSungCoverage = 0.2;
// The takes the card lists: the newest of what is in the folder.
constexpr int kMaxTakesListed = 50;

[[nodiscard]] std::int64_t steady_now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// The same organisation and application HearthController's own settings use.
[[nodiscard]] QSettings kept() {
    return QSettings(QSettings::defaultFormat(), QSettings::UserScope, QStringLiteral("iclforge"),
                     QStringLiteral("Hearth"));
}

[[nodiscard]] double level_from_db(double db) {
    return std::clamp((db + 60.0) / 60.0, 0.0, 1.0);
}

// The tolerances a person can choose, in cents: half a semitone, a semitone, a whole tone.
constexpr int kTolerancePresets[] = {50, 100, 200};

[[nodiscard]] int nearest_tolerance(int cents) {
    int best = kTolerancePresets[0];
    for (const int preset : kTolerancePresets) {
        if (std::abs(preset - cents) < std::abs(best - cents)) {
            best = preset;
        }
    }
    return best;
}

// What the page is told of the score so far.
[[nodiscard]] QVariantMap score_map(const iclforge::hearth::MicrophoneSnapshot& s) {
    QVariantMap score;
    score.insert(QStringLiteral("withheld"), s.score_withheld);
    score.insert(QStringLiteral("percent"),
                 s.total.counted > 0 && s.total.sung > 0
                     ? static_cast<int>(std::lround(s.total.fraction() * 100.0))
                     : -1);
    score.insert(QStringLiteral("coveragePercent"),
                 static_cast<int>(std::lround(s.total.coverage() * 100.0)));
    score.insert(QStringLiteral("meanCents"), s.total.mean_cents);
    score.insert(QStringLiteral("counted"), static_cast<int>(s.total.counted));
    score.insert(QStringLiteral("hit"), static_cast<int>(s.total.hit));
    score.insert(QStringLiteral("unplaced"), static_cast<qulonglong>(s.unplaced_frames));
    score.insert(QStringLiteral("timingEstimated"), s.timing_estimated);
    if (s.lag_ms) {
        score.insert(QStringLiteral("lagMs"), static_cast<int>(*s.lag_ms));
    }
    if (s.key_offset_cents) {
        score.insert(QStringLiteral("keyOffsetCents"), *s.key_offset_cents);
    }
    return score;
}

[[nodiscard]] std::optional<ReferencePart> part_from_text(const QString& text) {
    if (text == QLatin1String("m")) {
        return ReferencePart::kMelodyGuide;
    }
    if (text == QLatin1String("v1")) {
        return ReferencePart::kVocal1;
    }
    if (text == QLatin1String("v2")) {
        return ReferencePart::kVocal2;
    }
    return std::nullopt;
}

}  // namespace

struct MicrophoneController::State {
    State(std::unique_ptr<iclforge::hearth::MicrophoneInput> input,
          std::function<std::int64_t()> clock_fn)
        : session(std::move(input)), clock(std::move(clock_fn)) {}

    iclforge::hearth::MicrophoneSession session;
    // The reference's notes, in time order, for the ribbon: made when the reference arrives. The
    // range is of the whole tune with room, so that the picture does not move as notes come in.
    std::vector<iclforge::pitch::Note> notes;
    double low_midi = 55.0;
    double high_midi = 79.0;

    void set_notes(std::vector<iclforge::pitch::Note> found) {
        notes = std::move(found);
        low_midi = 55.0;
        high_midi = 79.0;
        if (notes.empty()) {
            return;
        }
        double low = notes.front().midi;
        double high = notes.front().midi;
        for (const iclforge::pitch::Note& n : notes) {
            low = std::min(low, n.midi);
            high = std::max(high, n.midi);
        }
        // Two semitones of room each side, and at least an octave and a half so that one note
        // does not fill the picture.
        low -= 2.0;
        high += 2.0;
        const double span = high - low;
        if (span < 18.0) {
            const double grow = (18.0 - span) / 2.0;
            low -= grow;
            high += grow;
        }
        low_midi = low;
        high_midi = high;
    }
    std::function<std::int64_t()> clock;
    // The reference job in flight: stopped by raising its flag, and joined by the destructor.
    std::shared_ptr<std::atomic<bool>> cancel;
    std::jthread worker;
    int generation = 0;

    // The take being saved as a karaoke stream, the same way.
    std::shared_ptr<std::atomic<bool>> performance_cancel;
    std::jthread performance_worker;
};

namespace {

[[nodiscard]] std::function<std::unique_ptr<iclforge::hearth::MicrophoneInput>()>&
test_input_factory() {
    static std::function<std::unique_ptr<iclforge::hearth::MicrophoneInput>()> factory;
    return factory;
}

}  // namespace

void MicrophoneController::set_test_input_factory(
    std::function<std::unique_ptr<iclforge::hearth::MicrophoneInput>()> make) {
    test_input_factory() = std::move(make);
}

MicrophoneController::MicrophoneController(QObject* parent)
    : MicrophoneController(test_input_factory() ? test_input_factory()()
                                                : iclforge::hearth::make_device_input(),
                           parent) {}

MicrophoneController::MicrophoneController(std::unique_ptr<iclforge::hearth::MicrophoneInput> input,
                                           QObject* parent)
    : MicrophoneController(std::move(input), steady_now_ns, parent) {}

MicrophoneController::MicrophoneController(std::unique_ptr<iclforge::hearth::MicrophoneInput> input,
                                           std::function<std::int64_t()> clock, QObject* parent)
    : QObject(parent), state_data_(std::make_unique<State>(std::move(input), std::move(clock))) {
    // The preferences: which input, what the person said of their equipment, how they aligned it.
    // Never "on": a microphone is not opened by anything that was kept.
    QSettings settings = kept();
    device_id_ = settings.value(QStringLiteral("microphone/deviceId")).toString();
    headphones_ = settings.value(QStringLiteral("microphone/headphones"), false).toBool();
    tolerance_cents_ =
        nearest_tolerance(settings.value(QStringLiteral("microphone/toleranceCents"), 100).toInt());
    takes_folder_ = settings.value(QStringLiteral("microphone/takesFolder")).toString();
    if (takes_folder_.isEmpty()) {
        // Offered, not made: the person's own documents, under a folder of Hearth's.
        const QString documents =
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        takes_folder_ = QDir(documents.isEmpty() ? QDir::homePath() : documents)
                            .filePath(QStringLiteral("Hearth takes"));
    }
    input_delay_ms_ = std::clamp(
        settings.value(QStringLiteral("microphone/inputDelayMs"), 0).toInt(), 0, kMaxAlignmentMs);
    offset_ms_ = std::clamp(settings.value(QStringLiteral("microphone/offsetMs"), 0).toInt(),
                            -kMaxAlignmentMs, kMaxAlignmentMs);
    state_data_->session.set_headphones(headphones_);
    apply_score_options();
    state_data_->session.set_input_delay_ms(input_delay_ms_);
    state_data_->session.set_offset_ms(offset_ms_);

    timer_.setInterval(kTickMs);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
    publish(true);
}

MicrophoneController::~MicrophoneController() {
    if (state_data_->cancel) {
        state_data_->cancel->store(true);
    }
    cancelPerformance();
    // Closing the device is part of going away: nothing outlives the window listening.
    state_data_->session.stop();
}

void MicrophoneController::setDeviceId(const QString& id) {
    if (id == device_id_) {
        return;
    }
    device_id_ = id;
    kept().setValue(QStringLiteral("microphone/deviceId"), id);
    emit deviceChanged();
}

void MicrophoneController::setHeadphones(bool headphones) {
    if (headphones == headphones_) {
        return;
    }
    headphones_ = headphones;
    kept().setValue(QStringLiteral("microphone/headphones"), headphones);
    state_data_->session.set_headphones(headphones);
    emit headphonesChanged();
    publish(true);
}

void MicrophoneController::apply_score_options() {
    iclforge::pitch::ScoreOptions options = state_data_->session.score_options();
    options.tolerance_cents = static_cast<double>(tolerance_cents_);
    options.key_shift_cents = key_locked_ ? key_shift_cents_ : 0.0;
    state_data_->session.set_score_options(options);
}

void MicrophoneController::setToleranceCents(int cents) {
    cents = nearest_tolerance(cents);
    if (cents == tolerance_cents_) {
        return;
    }
    tolerance_cents_ = cents;
    kept().setValue(QStringLiteral("microphone/toleranceCents"), cents);
    apply_score_options();
    emit toleranceChanged();
    publish(true);
}

void MicrophoneController::setOwnKey(bool on) {
    if (on == own_key_) {
        return;
    }
    own_key_ = on;
    key_locked_ = false;
    key_shift_cents_ = 0.0;
    apply_score_options();
    // A performance that already has enough sung frames gives the key at once.
    if (on) {
        lock_key(state_data_->session.snapshot().key_offset_cents);
    }
    emit ownKeyChanged();
    publish(true);
}

void MicrophoneController::lock_key(const std::optional<double>& offset_cents) {
    if (!own_key_ || key_locked_ || !offset_cents) {
        return;
    }
    key_shift_cents_ = *offset_cents;
    key_locked_ = true;
    apply_score_options();
    emit ownKeyChanged();
}

void MicrophoneController::unlock_key() {
    if (!key_locked_) {
        return;
    }
    key_locked_ = false;
    key_shift_cents_ = 0.0;
    apply_score_options();
    emit ownKeyChanged();
}

void MicrophoneController::setInputDelayMs(int ms) {
    ms = std::clamp(ms, 0, kMaxAlignmentMs);
    if (ms == input_delay_ms_) {
        return;
    }
    input_delay_ms_ = ms;
    kept().setValue(QStringLiteral("microphone/inputDelayMs"), ms);
    state_data_->session.set_input_delay_ms(ms);
    emit alignmentChanged();
}

void MicrophoneController::setOffsetMs(int ms) {
    ms = std::clamp(ms, -kMaxAlignmentMs, kMaxAlignmentMs);
    if (ms == offset_ms_) {
        return;
    }
    offset_ms_ = ms;
    kept().setValue(QStringLiteral("microphone/offsetMs"), ms);
    state_data_->session.set_offset_ms(ms);
    emit alignmentChanged();
}

void MicrophoneController::refreshDevices() {
    QVariantList list;
    for (const iclforge::hearth::InputDevice& d : state_data_->session.devices()) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromStdString(d.id));
        row.insert(QStringLiteral("name"), QString::fromStdString(d.name));
        row.insert(QStringLiteral("isDefault"), d.is_default);
        list.push_back(row);
    }
    devices_ = list;
    emit devicesChanged();
}

bool MicrophoneController::start() {
    if (on()) {
        return true;
    }
    const auto started = state_data_->session.start(device_id_.toStdString());
    if (!started) {
        fail(QString::fromStdString(started.error()));
        return false;
    }
    state_ = QStringLiteral("on");
    error_text_.clear();
    ticks_ = 0;
    unlock_key();
    // A new performance: the last one's summary is of that one.
    if (!summary_.isEmpty()) {
        summary_.clear();
        emit summaryChanged();
    }
    timer_.start();
    emit stateChanged();
    publish(true);
    return true;
}

void MicrophoneController::capture_summary() {
    // What the performance came to, before the session forgets it. Not when the score is withheld
    // (the person never said they wore headphones, so it is never shown), and not when nothing was
    // scored.
    const iclforge::hearth::MicrophoneSnapshot s = state_data_->session.snapshot();
    if (s.score_withheld || s.total.counted == 0 || s.total.sung == 0) {
        return;
    }
    QVariantMap summary = score_map(s);
    summary.insert(QStringLiteral("reference"), reference_text_);
    summary.insert(QStringLiteral("ownKey"), own_key_ && key_locked_);
    summary.insert(QStringLiteral("keyShiftCents"), key_locked_ ? key_shift_cents_ : 0.0);
    summary.insert(QStringLiteral("toleranceCents"),
                   state_data_->session.score_options().tolerance_cents);
    if (summary != summary_) {
        summary_ = summary;
        emit summaryChanged();
    }
}

void MicrophoneController::stop() {
    // A take running when the microphone is turned off is a take: kept, and reported.
    if (recording_) {
        stopRecording();
    }
    if (on()) {
        capture_summary();
    }
    timer_.stop();
    state_data_->session.stop();
    const bool changed = state_ != QLatin1String("off") || !error_text_.isEmpty();
    state_ = QStringLiteral("off");
    error_text_.clear();
    if (changed) {
        emit stateChanged();
    }
    publish(true);
}

bool MicrophoneController::startRecording() {
    if (recording_) {
        return true;
    }
    take_error_.clear();
    if (!on()) {
        take_error_ = tr("Turn the microphone on first.");
        emit recordingChanged();
        return false;
    }
    const QString title = QFileInfo(item_path_).completeBaseName();
    const QString stamp =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HHmmss"));
    const std::string stem =
        iclforge::hearth::take_file_stem(title.toStdString(), stamp.toStdString());
    // A name is to the second, so a take begun at once after another would write over it: a number
    // is added to the name when the file, or its description, is there already.
    const QString base = QDir(takes_folder_).filePath(QString::fromStdString(stem));
    const auto taken = [](const QString& name) {
        return QFileInfo::exists(name + QStringLiteral(".flac")) ||
               QFileInfo::exists(name + QStringLiteral(".take.json"));
    };
    QString chosen = base;
    for (int n = 2; taken(chosen); ++n) {
        chosen = base + QStringLiteral(" (%1)").arg(n);
    }
    const QString file = chosen + QStringLiteral(".flac");

    iclforge::hearth::TakeMetadata metadata;
    metadata.item_path = item_path_.toStdString();
    metadata.item_title = title.toStdString();
    metadata.reference =
        reference_status_ == QLatin1String("ready") ? reference_text_.toStdString() : std::string{};
    const auto begun =
        state_data_->session.begin_take(std::filesystem::path(file.toStdU16String()), metadata);
    if (!begun) {
        take_error_ = QString::fromStdString(begun.error());
        emit recordingChanged();
        return false;
    }
    recording_ = true;
    take_seconds_ = 0.0;
    emit recordingChanged();
    return true;
}

void MicrophoneController::stopRecording() {
    if (!recording_) {
        return;
    }
    recording_ = false;
    const auto done = state_data_->session.end_take();
    if (done) {
        remember_take(*done);
    } else {
        take_error_ = QString::fromStdString(done.error());
    }
    take_seconds_ = 0.0;
    emit recordingChanged();
}

void MicrophoneController::remember_take(const iclforge::hearth::TakeInfo& info) {
    QVariantMap take;
    const QString path = QString::fromStdU16String(info.audio.u16string());
    take.insert(QStringLiteral("path"), path);
    take.insert(QStringLiteral("name"), QFileInfo(path).fileName());
    take.insert(QStringLiteral("folder"), QFileInfo(path).absolutePath());
    take.insert(QStringLiteral("seconds"), info.seconds);
    last_take_ = take;
    refreshTakes();
}

bool MicrophoneController::deleteLastTake() {
    const QString path = last_take_.value(QStringLiteral("path")).toString();
    if (path.isEmpty() || recording_) {
        return false;
    }
    bool ok = QFile::remove(path);
    QString sidecar = path;
    sidecar.chop(5);  // ".flac"
    sidecar += QStringLiteral(".take.json");
    ok = QFile::remove(sidecar) && ok;
    last_take_.clear();
    emit recordingChanged();
    refreshTakes();
    return ok;
}

void MicrophoneController::refreshTakes() {
    struct Row {
        QString created;
        QString name;
        QVariantMap take;
    };
    std::vector<Row> rows;
    const QDir folder(takes_folder_);
    const QFileInfoList sidecars =
        folder.entryInfoList({QStringLiteral("*.take.json")}, QDir::Files | QDir::Readable);
    for (const QFileInfo& sidecar : sidecars) {
        QFile file(sidecar.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QJsonDocument document = QJsonDocument::fromJson(file.read(64 * 1024));
        if (!document.isObject()) {
            continue;
        }
        const QJsonObject object = document.object();
        if (object.value(QStringLiteral("format")).toString() != QLatin1String("iclforge-take-1")) {
            continue;
        }
        // The audio is a name in this folder: a description that points elsewhere is not a take
        // of this folder, and is not offered for removal.
        const QString audio = object.value(QStringLiteral("audio")).toString();
        if (audio.isEmpty() || audio != QFileInfo(audio).fileName()) {
            continue;
        }
        const QString path = folder.filePath(audio);
        if (!QFileInfo::exists(path)) {
            continue;
        }
        const QJsonObject item = object.value(QStringLiteral("item")).toObject();
        const QJsonValue start = object.value(QStringLiteral("item_start_ms"));
        QVariantMap take;
        take.insert(QStringLiteral("path"), path);
        take.insert(QStringLiteral("name"), audio);
        take.insert(QStringLiteral("folder"), folder.absolutePath());
        take.insert(QStringLiteral("seconds"), object.value(QStringLiteral("seconds")).toDouble());
        take.insert(QStringLiteral("created"),
                    object.value(QStringLiteral("created_utc")).toString());
        take.insert(QStringLiteral("title"), item.value(QStringLiteral("title")).toString());
        take.insert(QStringLiteral("startMs"),
                    start.isDouble() ? static_cast<qlonglong>(start.toDouble()) : qlonglong{-1});
        rows.push_back({object.value(QStringLiteral("created_utc")).toString(), audio, take});
    }
    // Newest first; the name settles takes made in the same second.
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        return a.created != b.created ? a.created > b.created : a.name > b.name;
    });
    QVariantList listed;
    for (const Row& row : rows) {
        if (listed.size() >= kMaxTakesListed) {
            break;
        }
        listed.append(row.take);
    }
    if (listed != takes_) {
        takes_ = listed;
        emit takesChanged();
    }
}

bool MicrophoneController::deleteTake(const QString& path) {
    const QString wanted = QDir::cleanPath(path);
    for (const QVariant& entry : std::as_const(takes_)) {
        const QString listed = entry.toMap().value(QStringLiteral("path")).toString();
        if (QDir::cleanPath(listed) != wanted) {
            continue;
        }
        bool ok = QFile::remove(listed);
        QString sidecar = listed;
        sidecar.chop(5);  // ".flac"
        sidecar += QStringLiteral(".take.json");
        ok = QFile::remove(sidecar) && ok;
        if (QDir::cleanPath(last_take_.value(QStringLiteral("path")).toString()) == wanted) {
            last_take_.clear();
            emit recordingChanged();
        }
        refreshTakes();
        return ok;
    }
    return false;
}

bool MicrophoneController::savePerformance(const QString& path) {
    if (performance_status_ == QLatin1String("saving")) {
        return false;
    }
    performance_progress_ = 0.0;
    performance_path_.clear();
    performance_error_.clear();
    const auto refuse = [this](const QString& why) {
        performance_status_ = QStringLiteral("error");
        performance_error_ = why;
        emit performanceChanged();
        return false;
    };

    // What the take's description says of the song and of where in it the voice begins.
    const QFileInfo audio(path);
    QFile sidecar(QDir(audio.absolutePath())
                      .filePath(audio.completeBaseName() + QStringLiteral(".take.json")));
    if (!sidecar.open(QIODevice::ReadOnly)) {
        return refuse(tr("The take's description cannot be read."));
    }
    const QJsonObject description = QJsonDocument::fromJson(sidecar.readAll()).object();
    const QString item = description.value(QStringLiteral("item"))
                             .toObject()
                             .value(QStringLiteral("path"))
                             .toString();
    const QJsonValue start = description.value(QStringLiteral("item_start_ms"));
    if (!start.isDouble()) {
        return refuse(tr("The take does not say where in the song it begins."));
    }
    if (item.isEmpty() || !QFileInfo::exists(item)) {
        return refuse(tr("The song this was sung to is not where it was."));
    }

    iclforge::hearth::PerformanceStreamRequest request;
    request.item_path = item.toStdString();
    request.take = std::filesystem::path(audio.absoluteFilePath().toStdU16String());
    request.item_start_ms = static_cast<std::int64_t>(start.toDouble());
    request.part = iclforge::hearth::sung_part(
        description.value(QStringLiteral("reference")).toString().toStdString());
    // Beside the take, under its name: a stream made from it before is kept.
    const QString base = QDir(audio.absolutePath()).filePath(audio.completeBaseName());
    QString chosen = base;
    for (int n = 2; QFileInfo::exists(chosen + QStringLiteral(".ac3")) ||
                    QFileInfo::exists(chosen + QStringLiteral(".lrc"));
         ++n) {
        chosen = base + QStringLiteral(" (%1)").arg(n);
    }
    request.out = std::filesystem::path((chosen + QStringLiteral(".ac3")).toStdU16String());

    performance_status_ = QStringLiteral("saving");
    emit performanceChanged();
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    state_data_->performance_cancel = cancel;
    QPointer<MicrophoneController> self(this);
    state_data_->performance_worker = std::jthread([self, cancel, request] {
        // To the window's thread, which alone may look at `self`.
        const auto post = [self](std::function<void(MicrophoneController&)> change) {
            if (QCoreApplication* app = QCoreApplication::instance()) {
                QMetaObject::invokeMethod(
                    app,
                    [self, change = std::move(change)] {
                        if (MicrophoneController* const controller = self.data()) {
                            change(*controller);
                            emit controller->performanceChanged();
                        }
                    },
                    Qt::QueuedConnection);
            }
        };
        int shown = 0;
        const auto saved = iclforge::hearth::save_performance_stream(
            request, make_file_item_loader(), cancel.get(), [&](double part) {
                if (const int percent = static_cast<int>(part * 100.0); percent != shown) {
                    shown = percent;
                    post([part](MicrophoneController& c) { c.performance_progress_ = part; });
                }
            });
        const bool ended = cancel->load();
        post([saved, ended](MicrophoneController& c) {
            if (saved) {
                const std::u16string file = saved->stream.u16string();
                c.performance_path_ = QDir::toNativeSeparators(QString::fromStdU16String(file));
                c.performance_status_ = QStringLiteral("saved");
            } else {
                c.performance_error_ = QString::fromStdString(saved.error());
                c.performance_status_ = ended ? QStringLiteral("none") : QStringLiteral("error");
            }
        });
    });
    return true;
}

void MicrophoneController::cancelPerformance() {
    if (state_data_->performance_cancel) {
        state_data_->performance_cancel->store(true);
    }
}

void MicrophoneController::showTakes() {
    const QString folder = last_take_.contains(QStringLiteral("folder"))
                               ? last_take_.value(QStringLiteral("folder")).toString()
                               : takes_folder_;
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void MicrophoneController::setTakesFolder(const QString& urlOrPath) {
    const QUrl url(urlOrPath);
    const QString path = url.isLocalFile() ? url.toLocalFile() : urlOrPath;
    if (path.isEmpty() || path == takes_folder_) {
        return;
    }
    takes_folder_ = QDir::toNativeSeparators(path);
    kept().setValue(QStringLiteral("microphone/takesFolder"), takes_folder_);
    emit takesFolderChanged();
    refreshTakes();
}

QString MicrophoneController::capture_takes_folder() {
    // Beside the person's own home, in one named for nobody: /home/you, /Users/you, C:/Users/you.
    const QDir homes = QFileInfo(QDir::homePath()).dir();
    return QDir::cleanPath(homes.filePath(QStringLiteral("you/Documents/Hearth takes")));
}

void MicrophoneController::keep_capture_takes_folder() {
    kept().setValue(QStringLiteral("microphone/takesFolder"), capture_takes_folder());
}

void MicrophoneController::limit_take_bytes_for_test(std::uint64_t bytes) {
    state_data_->session.limit_take_bytes(bytes);
}

bool MicrophoneController::use_voice_file(const QString& path, QString* why) {
    auto recording = iclforge::hearth::read_voice_file(std::filesystem::path(path.toStdU16String()));
    if (!recording) {
        if (why != nullptr) {
            *why = QString::fromStdString(recording.error());
        }
        return false;
    }
    stop();
    // The clock the controller runs by, so that the file is sung against the time the session is
    // told the position in.
    state_data_->session.use_input(std::make_unique<iclforge::hearth::VoiceFileInput>(
        std::move(*recording), state_data_->clock));
    refreshDevices();
    return true;
}

void MicrophoneController::restartScore() {
    state_data_->session.clear_singer();
    publish(true);
}

void MicrophoneController::fail(const QString& text) {
    if (recording_) {
        stopRecording();
    }
    if (on()) {
        capture_summary();
    }
    timer_.stop();
    state_data_->session.stop();
    state_ = QStringLiteral("error");
    error_text_ = text;
    emit stateChanged();
    publish(true);
}

QString MicrophoneController::preferredPart(const QString& reproduction, const QString& vocals) {
    if (reproduction == QLatin1String("capable")) {
        if (vocals == QLatin1String("none")) {
            return QStringLiteral("v1");
        }
        if (vocals == QLatin1String("v1")) {
            return QStringLiteral("v2");
        }
        if (vocals == QLatin1String("v2")) {
            return QStringLiteral("v1");
        }
    }
    return QStringLiteral("m");
}

void MicrophoneController::load(const QString& itemPath, const QString& prefer) {
    if (itemPath == item_path_ && prefer == prefer_) {
        return;
    }
    const bool item_changed = itemPath != item_path_;
    item_path_ = itemPath;
    prefer_ = prefer;
    // The score is of an item: another one starts it again, and a microphone left on with nothing
    // to sing along to is closed.
    if (item_changed) {
        if (on()) {
            // The microphone left on with nothing to sing along to is closed. Either way what the
            // performance came to is kept: the item ending is when a summary is wanted.
            if (itemPath.isEmpty()) {
                stop();
            } else {
                capture_summary();
            }
        } else if (!itemPath.isEmpty() && !summary_.isEmpty()) {
            // A summary is of an item: another one, with the microphone off, has none.
            summary_.clear();
            emit summaryChanged();
        }
        state_data_->session.clear_singer();
        unlock_key();
    }

    if (state_data_->cancel) {
        state_data_->cancel->store(true);
    }
    state_data_->session.set_reference(std::nullopt);
    state_data_->set_notes({});
    if (itemPath.isEmpty()) {
        reference_status_ = QStringLiteral("none");
        reference_text_ = tr("Nothing plays now.");
        emit referenceChanged();
        publish(true);
        return;
    }

    reference_status_ = QStringLiteral("loading");
    reference_text_ = tr("Reading the melody…");
    emit referenceChanged();

    // The reading is a pass over the whole stream, so it is not done here. A job that was
    // superseded (its flag raised) is thrown away when it reports.
    const int generation = ++state_data_->generation;
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    state_data_->cancel = cancel;
    const std::string path = itemPath.toStdString();
    const std::optional<ReferencePart> part = part_from_text(prefer);
    QPointer<MicrophoneController> self(this);
    // A previous worker has been told to stop; joining it here is brief (it looks every 256
    // frames) and keeps one at a time.
    if (state_data_->worker.joinable()) {
        state_data_->worker.request_stop();
        state_data_->worker.join();
    }
    state_data_->worker = std::jthread([self, cancel, path, part, generation] {
        struct Outcome {
            bool ok = false;
            QString text;
            std::optional<iclforge::pitch::Contour> contour;
        };
        auto outcome = std::make_shared<Outcome>();
        const auto loaded = make_file_item_loader()(path);
        if (!loaded) {
            outcome->text = QString::fromStdString(loaded.error());
        } else {
            const auto stream = read_item_bytes(*loaded);
            auto result = reference_from_karaoke(stream, part, cancel.get());
            if (result) {
                outcome->ok = true;
                outcome->text = QString::fromStdString(result->description);
                outcome->contour = std::move(result->contour);
            } else {
                outcome->text = QString::fromStdString(result.error());
            }
        }
        if (cancel->load()) {
            return;
        }
        QCoreApplication* app = QCoreApplication::instance();
        if (app == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(
            app,
            [self, outcome, generation] {
                // The QPointer is read once: dereferencing it again for each member lets GCC's
                // flow analysis at -O3 conclude that it may be null at a later use
                // (-Werror=null-dereference).
                MicrophoneController* const controller = self.data();
                if (controller == nullptr || controller->state_data_->generation != generation) {
                    return;
                }
                if (outcome->ok) {
                    controller->reference_status_ = QStringLiteral("ready");
                    controller->reference_text_ = outcome->text;
                    controller->state_data_->set_notes(
                        iclforge::pitch::segment_notes(*outcome->contour));
                    controller->state_data_->session.set_reference(std::move(outcome->contour));
                } else {
                    controller->reference_status_ = QStringLiteral("none");
                    controller->reference_text_ = outcome->text;
                    controller->state_data_->set_notes({});
                    controller->state_data_->session.set_reference(std::nullopt);
                }
                emit controller->referenceChanged();
                controller->publish(true);
            },
            Qt::QueuedConnection);
    });
}

void MicrophoneController::anchor(qlonglong positionMs, bool playing) {
    state_data_->session.anchor(positionMs, playing, state_data_->clock());
}

void MicrophoneController::tick() {
    using Health = iclforge::hearth::MicrophoneHealth;
    const Health health = state_data_->session.pump(state_data_->clock());
    if (health == Health::kGone) {
        fail(tr("The microphone went away. Plug it in again and turn it back on."));
        return;
    }
    if (health == Health::kStalled) {
        fail(tr("The microphone stopped delivering audio. Make sure that it is connected."));
        return;
    }
    if (++ticks_ >= kPublishEvery) {
        ticks_ = 0;
        publish(false);
    }
}

void MicrophoneController::publish(bool force) {
    const iclforge::hearth::MicrophoneSnapshot s = state_data_->session.snapshot();

    const double db = static_cast<double>(s.level_db);
    const double level = level_from_db(db);
    // The card's "no sound" hint hangs on silentSeconds, and a microphone that is muted delivers
    // digital silence, whose level never moves: the silence is announced on its own account, or
    // that hint is only ever shown for a microphone with noise on it.
    const bool meter_changed = force || std::fabs(level - level_) > 0.004 ||
                               s.clipping != clipping_ ||
                               std::fabs(s.silent_seconds - silent_announced_) > 0.5;
    level_db_ = db;
    level_ = level;
    clipping_ = s.clipping;
    silent_seconds_ = s.silent_seconds;
    if (meter_changed) {
        silent_announced_ = s.silent_seconds;
        emit meterChanged();
    }

    if (recording_) {
        if (!s.taking) {
            // The session ended it by itself: the disk filled. Say so, and keep what is there.
            recording_ = false;
            take_error_ = QString::fromStdString(s.take_error);
            if (const auto kept = state_data_->session.take_ended_by_itself()) {
                remember_take(*kept);
            }
            take_seconds_ = 0.0;
            emit recordingChanged();
        } else if (std::fabs(s.take_seconds - take_seconds_) >= 0.1) {
            take_seconds_ = s.take_seconds;
            emit recordingChanged();
        }
    }

    QVariantMap live;
    if (s.live) {
        live.insert(QStringLiteral("voiced"), s.live->voiced);
        live.insert(QStringLiteral("hz"), static_cast<double>(s.live->hz));
        live.insert(QStringLiteral("referenceHz"), static_cast<double>(s.live->reference_hz));
        live.insert(QStringLiteral("itemMs"), static_cast<qlonglong>(s.live->item_ms));
        if (s.live->cents_from_reference) {
            live.insert(QStringLiteral("centsFromReference"), *s.live->cents_from_reference);
        }
    }
    if (live != live_) {
        live_ = live;
        emit liveChanged();
    }

    // The key is taken once, from the first sung frames, when it is asked for.
    lock_key(s.key_offset_cents);
    const QVariantMap score = score_map(s);
    if (score != score_) {
        score_ = score;
        ++score_revision_;
        emit scoreChanged();
    }
}

QVariantMap MicrophoneController::ribbon(qlonglong fromMs, qlonglong toMs) const {
    QVariantMap out;
    const auto& reference = state_data_->session.reference();
    out.insert(QStringLiteral("hasReference"), reference.has_value());
    out.insert(QStringLiteral("lowMidi"), state_data_->low_midi);
    out.insert(QStringLiteral("highMidi"), state_data_->high_midi);

    QVariantList notes;
    for (const iclforge::pitch::Note& note : state_data_->notes) {
        if (note.end_ms <= fromMs) {
            continue;
        }
        if (note.start_ms >= toMs) {
            break;  // in time order
        }
        notes.push_back(static_cast<double>(note.start_ms));
        notes.push_back(static_cast<double>(note.end_ms));
        notes.push_back(note.midi);
    }
    out.insert(QStringLiteral("notes"), notes);

    QVariantList trace;
    const auto* points = state_data_->session.trace();
    if (points != nullptr && reference.has_value() && reference->hop_ms > 0) {
        const iclforge::pitch::ScoreOptions& options = state_data_->session.score_options();
        const auto hop = static_cast<std::int64_t>(reference->hop_ms);
        for (const iclforge::hearth::TracePoint& p : *points) {
            if (p.item_ms < fromMs || p.item_ms > toMs) {
                continue;
            }
            double midi = -1.0;
            double hit = 0.0;
            if (p.hz > 0.0F) {
                midi = 69.0 + 12.0 * std::log2(static_cast<double>(p.hz) / 440.0);
                const auto index = static_cast<std::size_t>(
                    std::max<std::int64_t>(0, (p.item_ms + hop / 2) / hop));
                const bool has_note = index < reference->hz.size() && reference->hz[index] > 0.0F;
                if (!has_note && options.fold_octaves) {
                    // Where the tune has no note there is nothing to be on or off: the voice is
                    // drawn on the octave nearest the middle of the picture, so that it stays in
                    // it.
                    const double centre = (state_data_->low_midi + state_data_->high_midi) / 2.0;
                    midi += 12.0 * std::round((centre - midi) / 12.0);
                }
                if (has_note) {
                    const double target =
                        69.0 + 12.0 * std::log2(static_cast<double>(reference->hz[index]) / 440.0);
                    // As it is scored: octaves do not matter, so the line is drawn on the tune's.
                    if (options.fold_octaves) {
                        midi += 12.0 * std::round((target - midi) / 12.0);
                    }
                    const double cents = (midi - target) * 100.0 - options.key_shift_cents;
                    hit = std::fabs(cents) <= options.tolerance_cents ? 1.0 : 0.0;
                }
            }
            trace.push_back(static_cast<double>(p.item_ms));
            trace.push_back(midi);
            trace.push_back(hit);
        }
    }
    out.insert(QStringLiteral("trace"), trace);
    return out;
}

int MicrophoneController::levelFor(int percent) {
    return percent >= kLevelHigh ? 3 : (percent >= kLevelMid ? 2 : 1);
}

QVariantMap MicrophoneController::lineResult(qlonglong startMs, qlonglong endMs) const {
    QVariantMap out;
    out.insert(QStringLiteral("scored"), false);
    out.insert(QStringLiteral("withheld"), !headphones_);
    out.insert(QStringLiteral("notSung"), false);
    out.insert(QStringLiteral("percent"), -1);
    out.insert(QStringLiteral("level"), 0);
    out.insert(QStringLiteral("counted"), 0);
    // The same rule as the total: never a number without the headphones answer.
    if (!headphones_ || !on() || endMs <= startMs) {
        return out;
    }
    const iclforge::pitch::Tally tally = state_data_->session.tally(startMs, endMs);
    out.insert(QStringLiteral("counted"), static_cast<int>(tally.counted));
    if (!tally.scored()) {
        return out;  // no note of the reference in this line: no mark, which is not a zero
    }
    out.insert(QStringLiteral("scored"), true);
    // Under a fifth of the notes' time voiced is a line the singer did not sing, which is not the
    // same as a line sung badly and is not shown as a score.
    if (tally.coverage() < kNotSungCoverage) {
        out.insert(QStringLiteral("notSung"), true);
        return out;
    }
    const int percent = static_cast<int>(std::lround(tally.fraction() * 100.0));
    out.insert(QStringLiteral("percent"), percent);
    out.insert(QStringLiteral("level"), levelFor(percent));
    return out;
}

}  // namespace iclforge::hearth::ui
