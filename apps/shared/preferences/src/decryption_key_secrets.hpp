#pragma once

#include <QRegularExpression>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QtEnvironmentVariables>

// What a diagnostics report must not have in it because of decryption keys
// (decryption_key_setting.hpp): the paths of the files that hold them, and the keys that the
// environment holds. Read to be taken out of the text, and for nothing else.

namespace iclforge::inline v1::apps {

inline constexpr auto kDecryptionKeyFileSetting = "decryption/keyFile";

[[nodiscard]] inline QStringList decryption_key_paths() {
    QStringList out{QSettings{}.value(QLatin1String(kDecryptionKeyFileSetting)).toString(),
                    qEnvironmentVariable("ICLFORGE_DECRYPTION_KEYS_FILE")};
    out.removeAll(QString{});
    return out;
}

// The parts of the list that are key IDs, keys and initialisation vectors: a message could have one
// without the others.
[[nodiscard]] inline QStringList decryption_key_values() {
    static const QRegularExpression separators{QStringLiteral("[\\s,;:#]+")};
    constexpr qsizetype kShortestValue = 16;
    QStringList out;
    for (const QString& part :
         qEnvironmentVariable("ICLFORGE_DECRYPTION_KEYS").split(separators, Qt::SkipEmptyParts)) {
        if (part.size() >= kShortestValue) {
            out.push_back(part);
        }
    }
    return out;
}

}  // namespace iclforge::apps
