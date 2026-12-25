#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>
#include <memory>

#include "iclforge/base/crypto/decryption_keys.hpp"

// The file of decryption keys that a person chose for protected files: which one it is, whether it
// could be read, and the way to choose another or none. What it loads goes to the function that the
// program gives it: iclforge::apps::set_operator_keys() (apps/shared/media/src/operator_keys.hpp),
// where every container that the program opens looks for its key.
//
// Shared by the Forge GUI and Hearth, as LanguageManager is. The settings keep the path of the
// file and never a key, and nothing here gives a key to the window.
class DecryptionKeySetting : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString file READ file NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

   public:
    // Takes the keys that are in use from now on, or null for none.
    using Use = std::function<void(std::shared_ptr<const iclforge::base::crypto::DecryptionKeys>)>;

    explicit DecryptionKeySetting(Use use, QObject* parent = nullptr);

    // Reads the file that was chosen in an earlier run, or what the environment gives. Called once,
    // before the QML loads.
    void applyInitial();

    // The path of the chosen file, in the form the system writes it, or empty.
    [[nodiscard]] QString file() const { return file_; }
    // Whether there are keys. Without a chosen file they are those that the
    // ICLFORGE_DECRYPTION_KEYS variables gave.
    [[nodiscard]] bool active() const { return active_; }
    // Why there are none although a file was chosen or a variable is set: one sentence, with no key
    // in it. Empty otherwise.
    [[nodiscard]] QString error() const { return error_; }

    // Takes the keys of another file, and keeps its path for the next run. The keys before are
    // given up even when it cannot be read, so that `error` always tells about the file that is
    // shown.
    Q_INVOKABLE void choose(const QUrl& file);
    // Forgets the file. The environment's keys, if it has any, are in use again.
    Q_INVOKABLE void clear();

   signals:
    void changed();

   private:
    void load();

    Use use_;
    QString file_;
    bool active_ = false;
    QString error_;
};
