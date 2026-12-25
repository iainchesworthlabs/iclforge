#include "decryption_key_setting.hpp"

#include <QDir>
#include <QSettings>

#include <memory>
#include <string>
#include <utility>

#include "decryption_key_secrets.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"
#include "operator_keys.hpp"

using iclforge::apps::kDecryptionKeyFileSetting;

DecryptionKeySetting::DecryptionKeySetting(QObject* parent) : QObject(parent) {}

void DecryptionKeySetting::applyInitial() {
    file_ = QSettings{}.value(QLatin1String(kDecryptionKeyFileSetting)).toString();
    load();
}

void DecryptionKeySetting::choose(const QUrl& file) {
    if (!file.isLocalFile()) {
        return;
    }
    file_ = QDir::toNativeSeparators(file.toLocalFile());
    QSettings{}.setValue(QLatin1String(kDecryptionKeyFileSetting), file_);
    load();
}

void DecryptionKeySetting::clear() {
    file_.clear();
    QSettings{}.remove(QLatin1String(kDecryptionKeyFileSetting));
    load();
}

void DecryptionKeySetting::load() {
    namespace crypto = iclforge::base::crypto;
    error_.clear();
    auto keys = crypto::load_decryption_keys(file_.toStdString());
    active_ = keys.has_value();
    if (active_) {
        iclforge::apps::set_operator_keys(
            std::make_shared<const crypto::DecryptionKeys>(*std::move(keys)));
    } else {
        iclforge::apps::set_operator_keys(nullptr);
        if (keys.error().kind != crypto::KeyErrorKind::kAbsent) {
            error_ = QString::fromStdString(keys.error().message);
        }
    }
    emit changed();
}
