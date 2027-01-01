#include <QtQuickTest/quicktest.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QObject>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QString>
#include <QVariantList>
#include <QStringList>
#include <QHostAddress>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../../shared/preferences/src/language_manager.hpp"
#include "../../../shared/profiling/src/profiling_setting.hpp"
#include "default_device.hpp"
#include "session_monitor.hpp"
#include "slots.hpp"
#include "virtual_device.hpp"
#include "../src/app_icon_provider.hpp"
#include "../src/crucible_controller.hpp"
#include "fake_devices.hpp"
#include "fake_services.hpp"
#include "qml_garbage.hpp"

// Qt Quick Test entry point for the Crucible's window: runs every
// tst_*.qml under QUICK_TEST_SOURCE_DIR against the REAL CrucibleController the
// embedded Crucible module registers - the same rule apps/forge/gui/tests
// follows, and for the same reason: a parallel fake API is a second thing
// the real one can silently disagree with. The controller starts the
// engine only when a test (or Main.qml) calls start(), so suites that never
// do are hardware-free; the ones that do skip when start() refuses, which
// is what happens on a machine with no audio endpoint.
//
// The setup object mirrors the GUI harness's SettingsIsolation: real
// organisation and application names plus a QTemporaryDir settings path,
// so CrucibleController's QSettings (organisation "iclforge", application
// "Crucible", the shipped app's own) read and write a store that is empty at
// start and gone at exit rather than the developer's own. The store is seeded
// as having seen the first-run explanation, so no suite that instantiates the
// shell meets a modal it did not ask for; tst_firstrun.qml clears the key in
// its own init(). The
// Basic style is what ui/main.cpp sets; the offscreen platform (set on the
// ctest entries) has no native theme to consult, and the QML customises
// contentItems that a native style would refuse.

// The scripted default device, kept in step with the scripted devices the
// engine probes. The two fakes answer separately - FakeDefaultDevice is the
// sound settings, FakeDevices is the enumeration behind the engine's
// endpoint table - and on a real machine a move shows in both, so a move
// made through this one rewrites the other's is_default flags too. Without
// it the Signal path table would say applications still play on the old
// default after "Send applications here", which no machine does.
class LinkedDefaultDevice final : public iclforge::crucible::DefaultDevice {
public:
    LinkedDefaultDevice(std::shared_ptr<iclforge::crucible::testing::FakeDefaultDevice> settings,
                        std::shared_ptr<iclforge::crucible::testing::FakeDevices> devices)
        : settings_(std::move(settings)), devices_(std::move(devices)) {}

    std::vector<iclforge::crucible::RenderEndpoint> endpoints() override { return settings_->endpoints(); }
    std::string default_id() override { return settings_->default_id(); }
    std::expected<void, std::string> set_default(std::string_view endpoint_id) override {
        auto moved = settings_->set_default(endpoint_id);
        if (moved) {
            const std::lock_guard lock(devices_->mutex);
            for (auto& facts : devices_->devices) {
                facts.is_default = facts.id == endpoint_id;
            }
        }
        return moved;
    }
    bool moves_default() const override { return settings_->moves_default(); }
    std::string find_endpoint(std::string_view name_substring) override {
        return settings_->find_endpoint(name_substring);
    }
    void open_sound_settings() override { settings_->open_sound_settings(); }

private:
    std::shared_ptr<iclforge::crucible::testing::FakeDefaultDevice> settings_;
    std::shared_ptr<iclforge::crucible::testing::FakeDevices> devices_;
};

// A silent device this application makes itself, the way the Linux arm
// does: absent until install() creates it, which adds it to both fakes'
// endpoint lists, and gone again after remove(). Each action finishes at
// once with exit code 0, so the controller's action poll reports it on its
// next tick. What the "Create device" and "Remove device" buttons, and a
// Send that has to create the device first, are driven against.
class ScriptedSilentDevice final : public iclforge::crucible::VirtualDevice {
public:
    ScriptedSilentDevice(std::shared_ptr<iclforge::crucible::testing::FakeDefaultDevice> settings,
                         std::shared_ptr<iclforge::crucible::testing::FakeDevices> devices)
        : settings_(std::move(settings)), devices_(std::move(devices)) {}

    std::string device_name() const override { return "Crucible Silent Output"; }
    std::string how_to_get_one() const override { return "this application creates it"; }
    iclforge::crucible::SilentDeviceState state(
        const iclforge::crucible::SilentDeviceQuery& query) override {
        return {.needed = true,
                .present = query.endpoint_present,
                .in_use = query.endpoint_is_default,
                .can_install = true,
                .blocker = {},
                .detail = {"scripted: the application makes its own silent device"}};
    }
    std::expected<void, std::string> install() override {
        const auto facts = iclforge::crucible::testing::null_sink();
        auto endpoints = settings_->endpoints();
        endpoints.push_back({.id = facts.id, .name = facts.name, .is_default = false});
        settings_->set_endpoints(std::move(endpoints));
        {
            const std::lock_guard lock(devices_->mutex);
            devices_->devices.push_back(facts);
        }
        last_ = {.running = false, .exit_code = 0, .log_tail = {"created Crucible Silent Output"}};
        return {};
    }
    std::expected<void, std::string> remove() override {
        const auto id = iclforge::crucible::testing::null_sink().id;
        auto endpoints = settings_->endpoints();
        std::erase_if(endpoints, [&](const auto& e) { return e.id == id; });
        settings_->set_endpoints(std::move(endpoints));
        {
            const std::lock_guard lock(devices_->mutex);
            std::erase_if(devices_->devices, [&](const auto& e) { return e.id == id; });
        }
        last_ = {.running = false, .exit_code = 0, .log_tail = {"removed Crucible Silent Output"}};
        return {};
    }
    iclforge::crucible::DeviceActionStatus action_status() override { return last_; }

private:
    std::shared_ptr<iclforge::crucible::testing::FakeDefaultDevice> settings_;
    std::shared_ptr<iclforge::crucible::testing::FakeDevices> devices_;
    iclforge::crucible::DeviceActionStatus last_;
};

// The machine, scripted: the five platform seams replaced by the same fakes
// the engine's Catch2 cases use (apps/crucible/engine/tests/fake_services.hpp,
// fake_devices.hpp), so a suite can say "there are two applications with
// sound and one stereo endpoint" and then drive the real controller and the
// real engine over that.
//
// A suite that never calls scriptSessions() or scriptMachineWithNoOutput()
// sees the machine, exactly as before: this changes nothing for the suites
// that were written against it. One process per suite (one ctest entry
// each), so a scripted room in one cannot reach another.
class TestServices : public QObject {
    Q_OBJECT

public:
    // `files_dir` is where writeTextFile() and writeBinaryFile() put what a suite imports: the
    // process's own scratch directory, so two runs of the suites at once (two build trees, two
    // ctest jobs on one runner) never write the same file name in a folder they share.
    TestServices(QQmlEngine& engine, QString files_dir) : engine_(&engine), files_dir_(std::move(files_dir)) {}

    // [{ app: 900, name: "Chrome", active: true }, ...]. False when the
    // controller singleton cannot be reached, so a suite can skip rather
    // than fail on a harness that did not register it. Optional per-entry
    // fields: `window` (false: a background process), `session` (false: a
    // running application with no audio session, listed greyed).
    Q_INVOKABLE bool scriptSessions(const QVariantList& apps) {
        // One real endpoint and one silent device, which is the least a
        // start() needs to choose an output and open a sink.
        return script(apps, {iclforge::crucible::testing::realtek_default(),
                             iclforge::crucible::testing::null_sink()});
    }

    // The same, over a chosen set of endpoints by name: "avr" (an HDMI
    // receiver taking E-AC-3 and AC-3), "realtek" (the stereo default),
    // "null" (the silent device), "headphones" (a spatial endpoint). What
    // the Signal path suites need to see a pin change the mode the engine
    // settles on, which one stereo endpoint cannot show.
    Q_INVOKABLE bool scriptMachine(const QVariantList& apps, const QStringList& endpoints) {
        std::vector<iclforge::crucible::DeviceFacts> facts;
        for (const QString& name : endpoints) {
            if (name == QLatin1String("avr")) {
                facts.push_back(iclforge::crucible::testing::hdmi_avr());
            } else if (name == QLatin1String("realtek")) {
                facts.push_back(iclforge::crucible::testing::realtek_default());
            } else if (name == QLatin1String("null")) {
                facts.push_back(iclforge::crucible::testing::null_sink());
            } else if (name == QLatin1String("headphones")) {
                facts.push_back(iclforge::crucible::testing::headphones_spatial());
            } else {
                return false;
            }
        }
        return script(apps, facts);
    }

    // The machine with nothing to play into. start() refuses on this,
    // which is the branch every engine-driving suite has a skip for and no
    // real machine here produces to order: a developer's box has endpoints,
    // and whether a CI runner does is not a thing a test should rest on.
    Q_INVOKABLE bool scriptMachineWithNoOutput() { return script({}, {}); }

    // A receiver and a stereo default, and no silent device yet - one this
    // application can make itself (ScriptedSilentDevice above).
    Q_INVOKABLE bool scriptMachineThatMakesItsSilentDevice(const QVariantList& apps) {
        return script(apps, {iclforge::crucible::testing::hdmi_avr(), iclforge::crucible::testing::realtek_default()},
                      /*makes_its_own=*/true);
    }

    // A scripted room changed while the engine runs: an application
    // arriving or leaving is the next refresh's answer.
    Q_INVOKABLE bool setSessions(const QVariantList& apps) {
        if (!sessions_) {
            return false;
        }
        sessions_->set_apps(to_sessions(apps));
        return true;
    }

    // The application (by id) that is full-screen now, or 0 for none.
    Q_INVOKABLE bool setFullscreen(int app) {
        if (!foreground_) {
            return false;
        }
        foreground_->set_fullscreen_pid(app > 0 ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(app))
                                                : std::nullopt);
        return true;
    }

    // The scripted full-screen seam saying it cannot answer, the way Wayland does and a machine
    // with no display does: the reason is what the Room's note then prints, and the rule is off.
    // Call it after a scripted machine exists and before the engine starts. False before that.
    Q_INVOKABLE bool setFullscreenUnsupported(const QString& reason) {
        if (!foreground_) {
            return false;
        }
        foreground_->set_unsupported(reason.toStdString());
        return true;
    }

    // How many times the scripted machine was asked to open its sound
    // settings: what "Open Sound settings" and a refused move do.
    Q_INVOKABLE int soundSettingsOpened() const {
        return default_device_ ? static_cast<int>(default_device_->settings_opened()) : -1;
    }

    // Makes the scripted default device refuse every move from now on,
    // the way the platform's policy can.
    Q_INVOKABLE bool refuseDefaultMoves(const QString& reason) {
        if (!default_device_) {
            return false;
        }
        default_device_->refuse_set_default(reason.toStdString());
        return true;
    }

    // A key as the isolated settings store has it on disk, read through a
    // QSettings of its own rather than the controller's: what the next
    // launch would read. Invalid when the key is absent.
    Q_INVOKABLE QVariant storedSetting(const QString& key) const {
        const QSettings store(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("iclforge"),
                              QStringLiteral("Crucible"));
        return store.value(key);
    }

    // `text` (UTF-8) as a file called `name` in this process's own scratch directory, and its
    // path; empty when it could not be written. For the lyrics suite, which imports a file by
    // its path.
    Q_INVOKABLE QString writeTextFile(const QString& name, const QString& text) const {
        QDir().mkpath(files_dir_);
        const QString path = QDir(files_dir_).filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return {};
        }
        file.write(text.toUtf8());
        return path;
    }

    // `bytes` (a list of numbers 0 to 255) as a file of this process's own: for a lyrics file that
    // is not text (a MIDI karaoke file). Its path, or empty when it could not be written. A list and
    // not a string, since a script string does not carry a byte above 0x7F through Qt.btoa().
    Q_INVOKABLE QString writeBinaryFile(const QString& name, const QVariantList& bytes) const {
        QDir().mkpath(files_dir_);
        const QString path = QDir(files_dir_).filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return {};
        }
        QByteArray data;
        data.reserve(bytes.size());
        for (const QVariant& value : bytes) {
            data.append(static_cast<char>(value.toInt() & 0xFF));
        }
        return file.write(data) == data.size() ? path : QString{};
    }

    // A loopback UDP port for the lyric events the window sends over OSC (CrucibleLyrics' OSC
    // settings): a socket on an ephemeral port of this machine, and its number; 0 when it could not
    // be had. What arrives is read with oscReceived(). A second call starts again.
    Q_INVOKABLE int oscListen() {
        osc_received_.clear();
        osc_socket_ = std::make_unique<QUdpSocket>();
        if (!osc_socket_->bind(QHostAddress::LocalHost, 0)) {
            osc_socket_.reset();
            return 0;
        }
        return static_cast<int>(osc_socket_->localPort());
    }

    // Every OSC message that has arrived since oscListen(), as "address arg arg ...": an integer
    // as its number and a string as it is, the same shape CrucibleLyrics.oscMessagesAt() reads out.
    Q_INVOKABLE QStringList oscReceived() {
        if (osc_socket_ == nullptr) {
            return {};
        }
        while (osc_socket_->hasPendingDatagrams()) {
            QByteArray datagram;
            datagram.resize(static_cast<qsizetype>(osc_socket_->pendingDatagramSize()));
            osc_socket_->readDatagram(datagram.data(), datagram.size());
            osc_received_.push_back(decode_osc(datagram));
        }
        return osc_received_;
    }

    // The machine back. Every scripted suite calls this in cleanup(),
    // because two of the five seams are held by the controller rather than
    // handed to the engine at start(): a case that ran after a scripted one
    // would otherwise read the fake default device and the fake silent
    // device, and CONSTANT properties over them would answer from before the
    // swap. A no-op when nothing was scripted, so an unscripted case pays
    // nothing for it.
    Q_INVOKABLE bool clear() {
        if (!scripted_) {
            return true;
        }
        auto* controller = find_controller();
        if (controller == nullptr) {
            return false;
        }
        controller->set_test_services(nullptr, nullptr, nullptr, nullptr, nullptr);
        scripted_ = false;
        sessions_.reset();
        foreground_.reset();
        default_device_.reset();
        return true;
    }

private:
    // One OSC 1.0 message (strings and int32 only: what the window sends) as a line of text.
    static QString decode_osc(const QByteArray& data) {
        qsizetype pos = 0;
        const auto read_string = [&data, &pos]() {
            const qsizetype end = data.indexOf('\0', pos);
            if (end < 0) {
                pos = data.size();
                return QString{};
            }
            const QString text = QString::fromUtf8(data.mid(pos, end - pos));
            pos = (end + 4) & ~static_cast<qsizetype>(3);
            return text;
        };
        const QString address = read_string();
        const QString tags = read_string();
        QString line = address;
        for (qsizetype i = 1; i < tags.size(); ++i) {
            line += QLatin1Char(' ');
            if (tags.at(i) == QLatin1Char('s')) {
                line += read_string();
            } else if (tags.at(i) == QLatin1Char('i') && pos + 4 <= data.size()) {
                const auto byte = [&data, &pos](int k) { return static_cast<quint32>(static_cast<unsigned char>(data.at(pos + k))); };
                const quint32 bits = (byte(0) << 24U) | (byte(1) << 16U) | (byte(2) << 8U) | byte(3);
                line += QString::number(static_cast<qint32>(bits));
                pos += 4;
            }
        }
        return line;
    }

    std::unique_ptr<QUdpSocket> osc_socket_;
    QStringList osc_received_;

    static std::vector<iclforge::crucible::AppSession> to_sessions(const QVariantList& apps) {
        std::vector<iclforge::crucible::AppSession> listed;
        listed.reserve(static_cast<std::size_t>(apps.size()));
        for (const QVariant& entry : apps) {
            const QVariantMap fields = entry.toMap();
            iclforge::crucible::AppSession session;
            session.app = static_cast<iclforge::crucible::AppId>(fields.value(QStringLiteral("app")).toUInt());
            session.name = fields.value(QStringLiteral("name")).toString().toStdString();
            session.active = fields.value(QStringLiteral("active"), true).toBool();
            session.has_window = fields.value(QStringLiteral("window"), true).toBool();
            session.has_session = fields.value(QStringLiteral("session"), true).toBool();
            session.session_pids.push_back(session.app);
            listed.push_back(std::move(session));
        }
        return listed;
    }

    bool script(const QVariantList& apps,
                const std::vector<iclforge::crucible::DeviceFacts>& endpoints,
                bool makes_its_own = false) {
        auto* controller = find_controller();
        if (controller == nullptr) {
            return false;
        }
        auto sessions = std::make_shared<iclforge::crucible::testing::FakeSessionMonitor>();
        sessions->set_apps(to_sessions(apps));

        auto devices = std::make_shared<iclforge::crucible::testing::FakeDevices>();
        devices->devices = endpoints;

        auto foreground = std::make_shared<iclforge::crucible::testing::FakeForeground>();

        // The sound settings agree with what the engine can see, so a
        // machine with no output has an empty endpoint list there too.
        auto default_device = std::make_shared<iclforge::crucible::testing::FakeDefaultDevice>();
        std::vector<iclforge::crucible::RenderEndpoint> in_settings;
        in_settings.reserve(endpoints.size());
        for (const auto& endpoint : endpoints) {
            in_settings.push_back({.id = endpoint.id, .name = endpoint.name, .is_default = endpoint.is_default});
        }
        default_device->set_endpoints(std::move(in_settings));

        std::shared_ptr<iclforge::crucible::VirtualDevice> virtual_device;
        if (makes_its_own) {
            virtual_device = std::make_shared<ScriptedSilentDevice>(default_device, devices);
        } else {
            auto fake = std::make_shared<iclforge::crucible::testing::FakeVirtualDevice>();
            fake->set_device_name("Crucible Silent Output");
            fake->set_state({.needed = true,
                             .present = true,
                             .in_use = false,
                             .can_install = false,
                             .blocker = {},
                             .detail = {}});
            virtual_device = std::move(fake);
        }

        sessions_ = sessions;
        foreground_ = foreground;
        default_device_ = default_device;
        auto linked = std::make_shared<LinkedDefaultDevice>(default_device, devices);
        controller->set_test_services(std::move(sessions), std::move(devices), std::move(foreground),
                                      std::move(linked), std::move(virtual_device));
        scripted_ = true;
        return true;
    }

    [[nodiscard]] CrucibleController* find_controller() const {
        return engine_->singletonInstance<CrucibleController*>(QStringLiteral("Crucible"),
                                                               QStringLiteral("CrucibleController"));
    }

    QQmlEngine* engine_ = nullptr;
    QString files_dir_;
    bool scripted_ = false;
    // The scripted machine's seams, kept so a case can change them while
    // the engine runs over them.
    std::shared_ptr<iclforge::crucible::testing::FakeSessionMonitor> sessions_;
    std::shared_ptr<iclforge::crucible::testing::FakeForeground> foreground_;
    std::shared_ptr<iclforge::crucible::testing::FakeDefaultDevice> default_device_;
};

// The isolation described above: settings, style, language and the icon
// provider, plus the scripted machine registered for the suites that ask.
class DeskIsolation : public QObject {
    Q_OBJECT

public slots:
    void applicationAvailable() {
        // As main.cpp does, and before Qt Quick Test makes its engine.
        iclforge::theme::collect_qml_garbage_in_one_go();
        // The window reads what other players are playing (media_monitor.hpp) while an application
        // has lyrics to follow; a developer's own music must not move a case, so the reader is off
        // and the lyrics suite scripts what the system would have said (applySessionList).
        qputenv("ICLFORGE_CRUCIBLE_MEDIA_SESSIONS", "off");
        QCoreApplication::setOrganizationName(QStringLiteral("iclforge"));
        QCoreApplication::setApplicationName(QStringLiteral("Crucible"));
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        scratch_.emplace();
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch_->path());
        QSettings seed(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("iclforge"),
                       QStringLiteral("Crucible"));
        seed.setValue(QStringLiteral("firstRun/acknowledgedVersion"), kFirstRunVersion);
        seed.sync();
    }

    // Once per tst_*.qml: the same LanguageManager singleton ui/main.cpp
    // registers, under the same URI, pointed at this app's translations.
    void qmlEngineAvailable(QQmlEngine* engine) {
        language_manager_.emplace(*qGuiApp, *engine, QStringLiteral("crucible"));
        language_manager_->applyInitialLanguage();
        qmlRegisterSingletonInstance("CrucibleLanguage", 1, 0, "LanguageManager", &*language_manager_);
        profiling_setting_.emplace();
        qmlRegisterSingletonInstance("CrucibleProfiling", 1, 0, "ProfilingSetting",
                                     &*profiling_setting_);
        // The same appicon image provider ui/main.cpp registers, so an
        // AppIcon under test reaches the platform's provider (tst_icons.qml)
        // rather than Image.Error for every id. The engine owns it.
        engine->addImageProvider(QStringLiteral("appicon"),
                                 new iclforge::crucible::ui::AppIconProvider);
        // The scripted machine, under its own URI so nothing the window
        // itself imports can reach it.
        test_services_.emplace(*engine, QDir(scratch_->path()).filePath(QStringLiteral("files")));
        qmlRegisterSingletonInstance("CrucibleTest", 1, 0, "TestServices", &*test_services_);
    }

private:
    std::optional<QTemporaryDir> scratch_;
    std::optional<LanguageManager> language_manager_;
    std::optional<ProfilingSetting> profiling_setting_;
    std::optional<TestServices> test_services_;
};

QUICK_TEST_MAIN_WITH_SETUP(crucible, DeskIsolation)

#include "qml_test_main.moc"
