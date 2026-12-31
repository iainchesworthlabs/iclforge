#include "signature_check_controller.hpp"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QMetaObject>
#include <QStringList>

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "content_signer.hpp"
#include "iclforge/ac4/io/content_signature.hpp"
#include "iclforge/base/crypto/credentials.hpp"

namespace {

namespace crypto = iclforge::base::crypto;

std::span<const std::byte> as_bytes(const QByteArray& data) {
    return std::as_bytes(
        std::span<const char>(data.constData(), static_cast<std::size_t>(data.size())));
}

// The sync word of an AC-4 frame, without and with a CRC (ETSI TS 103 190-1 Annex G). The signature
// is a trailer after the last sync frame, so no other file has one (CS spec v2.6 section 8.3.2).
bool is_raw_ac4(const QByteArray& data) {
    return data.size() >= 2 && static_cast<unsigned char>(data[0]) == 0xACU &&
           (static_cast<unsigned char>(data[1]) == 0x40U ||
            static_cast<unsigned char>(data[1]) == 0x41U);
}

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

}  // namespace

SignatureCheckController::SignatureCheckController(QObject* parent) : QObject(parent) {}

SignatureCheckController::~SignatureCheckController() {
    jobs_.wait();
}

QString SignatureCheckController::outcome() const {
    return report_ ? QString::fromUtf8(crypto::to_string(crypto::classify(*report_))) : QString();
}

QString SignatureCheckController::signer() const {
    return report_ ? text(report_->signer) : QString();
}

QString SignatureCheckController::signedDate() const {
    return report_ ? text(report_->signed_date) : QString();
}

QString SignatureCheckController::publisher() const {
    return report_ ? text(report_->publisher) : QString();
}

QString SignatureCheckController::anchor() const {
    return report_ ? text(report_->anchor) : QString();
}

QString SignatureCheckController::findings() const {
    // The headline says all there is to say of a stream with no signature.
    if (!report_ || report_->no_signature) {
        return QString();
    }
    QStringList lines;
    const auto add = [&lines](const std::vector<crypto::CheckResult>& results) {
        for (const crypto::CheckResult& result : results) {
            if (!result.ok) {
                lines.append(text(result.name) + QStringLiteral(": ") + text(result.detail));
            }
        }
    };
    add(report_->checks);
    add(report_->notes);
    if (lines.isEmpty() && report_->fault) {
        lines.append(text(report_->fault->message));
    }
    return lines.join(QLatin1Char('\n'));
}

void SignatureCheckController::setAtSignedDate(bool on) {
    if (on == at_signed_date_) {
        return;
    }
    at_signed_date_ = on;
    emit trustChanged();
    start();
}

void SignatureCheckController::check(const QString& path) {
    path_ = path;
    // What is on show is about another file from here on.
    if (report_) {
        report_.reset();
        emit resultChanged();
    }
    start();
}

void SignatureCheckController::setTrust(const QUrl& url) {
    const QString path = url.toLocalFile();
    if (path.isEmpty()) {
        return;
    }
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) {
        trust_error_ = QStringLiteral("Could not read %1: %2").arg(path, file.errorString());
        emit trustChanged();
        return;
    }
    const QByteArray data = file.readAll();
    auto anchors = crypto::parse_certificates(as_bytes(data));
    auto key = crypto::parse_p256_public_key(as_bytes(data));
    const bool has_anchors = anchors.has_value() && !anchors->empty();
    if (!has_anchors && !key.has_value()) {
        trust_error_ = QStringLiteral("%1 has no certificate and no P-256 public key.")
                           .arg(QFileInfo{path}.fileName());
        emit trustChanged();
        return;
    }
    anchors_.clear();
    keys_.clear();
    if (has_anchors) {
        anchors_ = std::move(*anchors);
    } else {
        keys_.push_back(*key);
    }
    trust_name_ = QFileInfo{path}.fileName();
    trust_error_.clear();
    emit trustChanged();
    start();
}

void SignatureCheckController::clearTrust() {
    anchors_.clear();
    keys_.clear();
    trust_name_.clear();
    trust_error_.clear();
    emit trustChanged();
    start();
}

void SignatureCheckController::start() {
    if (path_.isEmpty()) {
        return;
    }
    if (busy_) {
        again_ = true;
        return;
    }
    busy_ = true;
    emit busyChanged();
    jobs_.run([this, path = path_, anchors = anchors_, keys = keys_, at_signed = at_signed_date_] {
        std::optional<crypto::VerifyReport> report;
        QFile file{path};
        if (file.open(QIODevice::ReadOnly) && is_raw_ac4(file.peek(2))) {
            const QByteArray data = file.readAll();
            crypto::VerifyPolicy policy;
            policy.trust_anchors = anchors;
            policy.trust_keys = keys;
            policy.time_basis =
                at_signed ? crypto::TimeBasis::kSignedDate : crypto::TimeBasis::kNow;
            policy.now = iclforge::apps::now_epoch();
            report = iclforge::ac4::verify_stream(as_bytes(data), policy);
        }
        QMetaObject::invokeMethod(this, [this, report = std::move(report)]() mutable {
            busy_ = false;
            // A result that something has overtaken is not shown.
            if (std::exchange(again_, false)) {
                start();
                return;
            }
            report_ = std::move(report);
            emit busyChanged();
            emit resultChanged();
        });
    });
}
