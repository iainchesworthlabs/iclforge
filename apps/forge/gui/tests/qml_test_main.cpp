#include <QtQuickTest/quicktest.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QObject>
#include <QProcess>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>

#include <QVariantList>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "../../../shared/preferences/src/decryption_key_setting.hpp"
#include "../../../shared/profiling/src/profiling_setting.hpp"
#include "../../../shared/preferences/src/language_manager.hpp"
#include "iclforge/ac3/io/wav.hpp"
#include "iclforge/ac3/version.hpp"
#include "iclforge/base/crypto/pem.hpp"
#include "operator_keys.hpp"
#include "qml_garbage.hpp"
#include "test_pki.hpp"

// Standard Qt Quick Test entry point: discovers and runs every tst_*.qml
// file under QUICK_TEST_SOURCE_DIR (set in CMakeLists.txt), exercising the
// real EncoderController the qmldir already embedded into this binary
// resolves - see CMakeLists.txt for why that is a second embedding of the
// module rather than a shared library with forge-gui.

// The seam the byte-equality suites need and QML does not have: running the
// command line a page echoes through the forge this build made, in a folder
// of the test's choosing, and comparing what it wrote with what the page
// wrote. ICLFORGE_GUI_TEST_CLI is the build's own forge, or empty where the
// build has none (apps/forge/gui/tests/qml.cmake); then available() is false
// and a suite skips.
class CliRunner : public QObject {
    Q_OBJECT

public:
    [[nodiscard]] Q_INVOKABLE bool available() const {
        return !program().isEmpty() && QFile::exists(program());
    }

    // Runs `line` ("forge <command> <args>", quoted as the command bar quotes
    // a path with a space) with `folder` as the working directory; the exit
    // code, or -1 where it did not start or finish within two minutes.
    [[nodiscard]] Q_INVOKABLE int run(const QString& line, const QUrl& folder) {
        QStringList args = QProcess::splitCommand(line);
        if (!available() || args.isEmpty() || args.front() != QStringLiteral("forge")) {
            return -1;
        }
        args.removeFirst();
        QProcess process;
        process.setWorkingDirectory(folder.toLocalFile());
        process.setProcessChannelMode(QProcess::ForwardedChannels);
        process.start(program(), args);
        if (!process.waitForFinished(120000) || process.exitStatus() != QProcess::NormalExit) {
            return -1;
        }
        return process.exitCode();
    }

    // A fresh, empty folder at `folder`, and `source` copied into it under its
    // own name - the working directory an echoed line names its files in.
    [[nodiscard]] Q_INVOKABLE bool prepare(const QUrl& folder, const QUrl& source) {
        QDir dir(folder.toLocalFile());
        if (dir.exists() && !dir.removeRecursively()) {
            return false;
        }
        if (!QDir().mkpath(dir.path())) {
            return false;
        }
        const QString from = source.toLocalFile();
        return QFile::copy(from, dir.filePath(QFileInfo(from).fileName()));
    }

    // `file` copied into `folder`, which prepare() made, under its own name: a
    // further input an echoed line names beside the first (a second source, the
    // scene file an AC-4 object encode writes).
    [[nodiscard]] Q_INVOKABLE bool copyInto(const QUrl& folder, const QUrl& file) {
        const QString from = file.toLocalFile();
        const QString to = QDir(folder.toLocalFile()).filePath(QFileInfo(from).fileName());
        QFile::remove(to);
        return QFile::copy(from, to);
    }

    // Whether the two files hold the same bytes, both present and non-empty.
    [[nodiscard]] Q_INVOKABLE bool sameBytes(const QUrl& a, const QUrl& b) const {
        QFile first(a.toLocalFile());
        QFile second(b.toLocalFile());
        if (!first.open(QIODevice::ReadOnly) || !second.open(QIODevice::ReadOnly)) {
            return false;
        }
        const QByteArray left = first.readAll();
        return !left.isEmpty() && left == second.readAll();
    }

    [[nodiscard]] Q_INVOKABLE qint64 size(const QUrl& file) const {
        return QFileInfo(file.toLocalFile()).size();
    }

private:
    [[nodiscard]] static QString program() { return QStringLiteral(ICLFORGE_GUI_TEST_CLI); }
};

// Generated audio for the suites that need parts of a known sound: a WAV of one
// sine tone a channel, so that what a stream carries on each output can be named
// by its frequencies. 16-bit PCM, at most two channels (more would need
// WAVE_FORMAT_EXTENSIBLE, which the fixtures/ directory has real files for).
class AudioFixtures : public QObject {
    Q_OBJECT

public:
    explicit AudioFixtures(QString folder) : folder_(std::move(folder)) {}

    // `tones`: the frequency of each channel in Hz. The file's URL, or an empty
    // one where it could not be written.
    [[nodiscard]] Q_INVOKABLE QUrl writeTones(const QString& name, int rate, double seconds,
                                              const QVariantList& tones) const {
        const int channels = static_cast<int>(tones.size());
        if (channels < 1 || channels > 2 || rate <= 0 || seconds <= 0.0) {
            return {};
        }
        const auto frames = static_cast<std::uint32_t>(seconds * rate);
        const std::uint32_t data_bytes = frames * static_cast<std::uint32_t>(channels) * 2U;
        QByteArray out;
        const auto put32 = [&out](std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.append(static_cast<char>((v >> (8 * i)) & 0xFF));
        };
        const auto put16 = [&out](std::uint16_t v) {
            out.append(static_cast<char>(v & 0xFF));
            out.append(static_cast<char>((v >> 8) & 0xFF));
        };
        out.append("RIFF", 4);
        put32(36U + data_bytes);
        out.append("WAVEfmt ", 8);
        put32(16U);
        put16(1);  // PCM
        put16(static_cast<std::uint16_t>(channels));
        put32(static_cast<std::uint32_t>(rate));
        put32(static_cast<std::uint32_t>(rate) * static_cast<std::uint32_t>(channels) * 2U);
        put16(static_cast<std::uint16_t>(channels * 2));
        put16(16);
        out.append("data", 4);
        put32(data_bytes);
        for (std::uint32_t f = 0; f < frames; ++f) {
            for (int c = 0; c < channels; ++c) {
                const double hz = tones.at(c).toDouble();
                const double v = 0.1 * std::sin(2.0 * std::numbers::pi * hz * f / rate);
                put16(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(v * 32767.0))));
            }
        }
        const QString path = QDir(folder_).filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(out) != out.size()) {
            return {};
        }
        return QUrl::fromLocalFile(path);
    }

    // A 32-bit float WAV of `channels` channels, each a tone of its own, for the layouts past
    // writeTones' two.
    [[nodiscard]] Q_INVOKABLE QUrl writeLayout(const QString& name, int channels,
                                               double seconds) const {
        const auto frames = static_cast<std::size_t>(seconds * 48000.0);
        std::vector<std::vector<float>> planes(static_cast<std::size_t>(channels),
                                               std::vector<float>(frames));
        for (std::size_t c = 0; c < planes.size(); ++c) {
            // The fourth channel is the LFE of the layouts that have one.
            const double hz = c == 3 ? 50.0 : 200.0 + 90.0 * static_cast<double>(c);
            for (std::size_t f = 0; f < frames; ++f) {
                planes[c][f] =
                    static_cast<float>(0.05 * std::sin(2.0 * std::numbers::pi * hz *
                                                       static_cast<double>(f) / 48000.0));
            }
        }
        const QString path = QDir(folder_).filePath(name);
        return iclforge::ac3::io::write_wav_f32(path.toStdString(), planes, 48000).has_value()
                   ? QUrl::fromLocalFile(path)
                   : QUrl();
    }

    // The test certificate chain as an operator holds one, valid today: signer.key,
    // chain.pem, and root.pem to check a signature against.
    [[nodiscard]] Q_INVOKABLE bool writeSigningFiles() const {
        const auto chain = iclforge::test::pki::make_chain("2045-01-01T00:00:00");
        const auto write = [this](const char* name, const auto& bytes) {
            QFile file(QDir(folder_).filePath(QLatin1String(name)));
            const auto size = static_cast<qint64>(bytes.size());
            return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                   file.write(reinterpret_cast<const char*>(bytes.data()), size) == size;
        };
        std::string bundle;
        for (const auto& certificate : chain.certificates) {
            bundle += iclforge::base::crypto::pem_encode("CERTIFICATE", certificate);
        }
        return write("signer.key", chain.leaf_key.scalar()) && write("chain.pem", bundle) &&
               write("root.pem",
                     iclforge::base::crypto::pem_encode("CERTIFICATE", chain.certificates[0]));
    }

    // The same tones as the raw 32-bit float file the software capture device replays
    // (live_null.conf.in), whose path ICLFORGE_GUI_TEST_CAPTURE holds. False without one.
    [[nodiscard]] Q_INVOKABLE bool writeCapture(double seconds, const QVariantList& tones) const {
        constexpr double kRate = 48000.0;
        const QString path = qEnvironmentVariable("ICLFORGE_GUI_TEST_CAPTURE");
        QFile file(path);
        if (path.isEmpty() || !file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        const auto frames = static_cast<std::size_t>(seconds * kRate);
        std::vector<float> samples;
        samples.reserve(frames * static_cast<std::size_t>(tones.size()));
        for (std::size_t f = 0; f < frames; ++f) {
            for (const QVariant& hz : tones) {
                samples.push_back(
                    static_cast<float>(0.1 * std::sin(2.0 * std::numbers::pi * hz.toDouble() *
                                                      static_cast<double>(f) / kRate)));
            }
        }
        const auto bytes = static_cast<qint64>(samples.size() * sizeof(float));
        return file.write(reinterpret_cast<const char*>(samples.data()), bytes) == bytes;
    }

    // The peak magnitude of one channel of a WAV file (any the library reads: the player's own
    // export is 32-bit float), so that a suite can say what a stream put in a channel and
    // not only that it decoded. -1 where the file or the channel is not there.
    [[nodiscard]] Q_INVOKABLE double channelPeak(const QUrl& file, int channel) const {
        const auto wav = iclforge::ac3::io::read_wav(file.toLocalFile().toStdString());
        if (!wav.has_value() || channel < 0 ||
            static_cast<std::size_t>(channel) >= wav->channels.size()) {
            return -1.0;
        }
        double peak = 0.0;
        for (const float sample : wav->channels[static_cast<std::size_t>(channel)]) {
            peak = std::max(peak, static_cast<double>(std::abs(sample)));
        }
        return peak;
    }

    // Whether each frame of a two-channel WAV file is one of the frames writeCapture()
    // wrote, to the last of 24 bits (which a float's own rounding moves): what a lossless take
    // decodes to. The software device can drop frames,
    // which are then absent and not wrong, and gives silence once the file has ended; 1000 frames
    // at least have to be more than that. The tones used here all repeat within 1200 samples.
    [[nodiscard]] Q_INVOKABLE bool matchesCapture(const QUrl& file) const {
        const auto wav = iclforge::ac3::io::read_wav(file.toLocalFile().toStdString());
        QFile capture(qEnvironmentVariable("ICLFORGE_GUI_TEST_CAPTURE"));
        if (!wav.has_value() || wav->channels.size() != 2 || !capture.open(QIODevice::ReadOnly)) {
            return false;
        }
        const QByteArray bytes = capture.read(1200 * 2 * static_cast<qint64>(sizeof(float)));
        std::vector<float> samples(static_cast<std::size_t>(bytes.size()) / sizeof(float));
        std::memcpy(samples.data(), bytes.constData(), samples.size() * sizeof(float));
        const auto frame = [](float left, float right) {
            return std::pair{std::lround(left * 8388608.0F), std::lround(right * 8388608.0F)};
        };
        std::set<std::pair<long, long>> captured;
        for (std::size_t i = 0; i + 1 < samples.size(); i += 2) {
            const auto [left, right] = frame(samples[i], samples[i + 1]);
            for (long dl = -1; dl <= 1; ++dl) {
                for (long dr = -1; dr <= 1; ++dr) {
                    captured.emplace(left + dl, right + dr);
                }
            }
        }
        std::size_t sounding = 0;
        for (std::size_t i = 0; i < wav->channels.front().size(); ++i) {
            const auto got = frame(wav->channels[0][i], wav->channels[1][i]);
            if (got == std::pair{0L, 0L}) {
                continue;
            }
            if (!captured.contains(got)) {
                return false;
            }
            ++sounding;
        }
        return sounding > 1000;
    }

    // A text file of the test's own beside the generated audio: a project that another
    // version wrote, say. The file's URL, or an empty one where it could not be written.
    [[nodiscard]] Q_INVOKABLE QUrl writeText(const QString& name, const QString& text) const {
        const QString path = QDir(folder_).filePath(name);
        QFile file(path);
        const QByteArray bytes = text.toUtf8();
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            file.write(bytes) != bytes.size()) {
            return {};
        }
        return QUrl::fromLocalFile(path);
    }

    // A binary file of the test's own: a CD+G disc beside a stream, whose packets are not text.
    // `bytes` is a list of numbers 0 to 255 (Qt.btoa() does not carry the high ones). The
    // file's URL, or an empty one where it could not be written.
    [[nodiscard]] Q_INVOKABLE QUrl writeBytes(const QString& name, const QVariantList& bytes) const {
        QByteArray out;
        out.reserve(static_cast<qsizetype>(bytes.size()));
        for (const QVariant& value : bytes) {
            out.append(static_cast<char>(value.toInt() & 0xFF));
        }
        const QString path = QDir(folder_).filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(out) != out.size()) {
            return {};
        }
        return QUrl::fromLocalFile(path);
    }

    // A text file's content; empty where there is none.
    [[nodiscard]] Q_INVOKABLE QString readText(const QUrl& url) const {
        QFile file(url.toLocalFile());
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }

    // The folder the generated files go in, as a URL: a project written there refers to the
    // parts beside it by their names.
    [[nodiscard]] Q_INVOKABLE QUrl folder() const { return QUrl::fromLocalFile(folder_); }

    // Whether `file` is gone: a run's output removed before it is made again, so that a file
    // left by an earlier run is not mistaken for this one's.
    [[nodiscard]] Q_INVOKABLE bool remove(const QUrl& file) const {
        const QString path = file.toLocalFile();
        return !QFileInfo::exists(path) || QFile::remove(path);
    }

private:
    QString folder_;
};

// The setup object exists for one reason: Main.qml's QML Settings must be
// HERMETIC here. With no organization/application identifiers, Qt 6.8's
// Settings failed to initialise and every window saw in-memory defaults -
// accidental but perfect isolation. Qt 6.10's fallback store PERSISTS
// instead, across windows and across runs, so every freshly created test
// window restored the previous window's saved session on top of the one
// live controller they all share - one duplicated source per test, and
// assignments reappearing from runs that finished days earlier. Real
// identifiers plus a QTemporaryDir settings path make the store behave
// normally and evaporate with the process; session restore itself is
// seeded OFF because restoring is a fresh-process feature no test wants
// firing under a shared controller.
class SettingsIsolation : public QObject {
    Q_OBJECT

public slots:
    void applicationAvailable() {
        // As main.cpp does, and before Qt Quick Test makes its engine.
        iclforge::theme::collect_qml_garbage_in_one_go();
        QCoreApplication::setOrganizationName(QStringLiteral("iclforge-tests"));
        QCoreApplication::setApplicationName(QStringLiteral("forge_gui_qmltests"));

        // main.cpp forces Fusion before its engine loads any QML - see that
        // file's own comment: it renders identically on every platform,
        // where the native style would restyle controls at runtime. This
        // binary never did, which matters for more than looks: without it,
        // Qt Quick Controls resolves to the platform's native style, whose
        // native-theme queries are the documented cause of a real,
        // reproducible hang under the offscreen QPA platform (see
        // apps/forge/gui/assets/qml/Main.qml's "native Button inside a Repeater fed real
        // data" comment for the first occurrence, on Windows). That
        // occurrence was worked around locally in QML; a second one surfaced
        // here on macOS - not in the Repeater that fix already covers, but
        // in addDeviceBox (Main.qml), a plain native ComboBox populated from
        // EncoderController.captureDevices once a live capture session with
        // a real device selects it. Matching main.cpp's style here removes
        // the native-theme code path this binary was the only place still
        // exercising, rather than chasing each control it happens to affect
        // one at a time - and it is also more correct on its own terms: the
        // QML under test customizes several controls' contentItem (e.g.
        // Main.qml:1584, the exact line the "current style does not support
        // customization" QWARN below names), which only works under a
        // non-native style - Fusion, same as the shipped app - so this
        // binary had been exercising a style forge-gui never actually ships
        // with.
        QQuickStyle::setStyle(QStringLiteral("Fusion"));

        scratch_.emplace();
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch_->path());

        QSettings settings;
        settings.beginGroup(QStringLiteral("workbench"));
        settings.setValue(QStringLiteral("restoreSession"), false);
    }

    // Quick Test's real per-suite hook (confirmed against CountdownSolver's
    // own tests/qml/tst_qml.cpp, which uses the identical mechanism): fires
    // once per tst_*.qml file, after applicationAvailable() above has already
    // pointed QSettings at this process's own scratch directory, so
    // LanguageManager::applyInitialLanguage() reads that isolated store
    // rather than a developer's real settings. Registers the exact
    // "languageManager" context property main.cpp installs for the real
    // app, so every suite can drive Preferences' language picker and
    // ICLFORGE_GUI_LOCALE-forced suites (tst_localisation_pipeline.qml) see the
    // same object the shipped app does.
    void qmlEngineAvailable(QQmlEngine* engine) {
        // Constructed lazily rather than as a plain member: LanguageManager
        // holds reference members (to the application and the engine),
        // neither of which exists yet when SettingsIsolation itself is
        // constructed.
        language_manager_.emplace(*qGuiApp, *engine);
        language_manager_->applyInitialLanguage();
        engine->rootContext()->setContextProperty(QStringLiteral("languageManager"),
                                                   &*language_manager_);
        decryption_keys_.emplace(iclforge::apps::set_operator_keys);
        decryption_keys_->applyInitial();
        engine->rootContext()->setContextProperty(QStringLiteral("decryptionKeySetting"),
                                                  &*decryption_keys_);
        profiling_setting_.emplace();
        engine->rootContext()->setContextProperty(QStringLiteral("profilingSetting"),
                                                  &*profiling_setting_);
        // Same context property, same value, main.cpp installs: without it
        // AboutDialog's version line is a ReferenceError here and the About
        // dialog could only ever be tested showing nothing.
        engine->rootContext()->setContextProperty(
            QStringLiteral("appVersionDetails"),
            QString::fromStdString(iclforge::ac3::version_details()));
        engine->rootContext()->setContextProperty(QStringLiteral("cliRunner"), &cli_runner_);
        audio_fixtures_.emplace(scratch_->path());
        engine->rootContext()->setContextProperty(QStringLiteral("audioFixtures"), &*audio_fixtures_);
    }

private:
    std::optional<QTemporaryDir> scratch_;
    std::optional<LanguageManager> language_manager_;
    std::optional<DecryptionKeySetting> decryption_keys_;
    std::optional<ProfilingSetting> profiling_setting_;
    std::optional<AudioFixtures> audio_fixtures_;
    CliRunner cli_runner_;
};

QUICK_TEST_MAIN_WITH_SETUP(forge-gui, SettingsIsolation)

#include "qml_test_main.moc"
