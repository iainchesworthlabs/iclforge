#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQmlIntegration>

#include <optional>
#include <vector>

#include "background_jobs.hpp"
#include "iclforge/base/crypto/content_signature.hpp"
#include "iclforge/base/crypto/ecdsa_p256.hpp"
#include "iclforge/base/crypto/x509.hpp"

// The content signature of an AC-4 file, checked as `forge ac4-verify` checks it
// (docs/concepts/object-signing.md). It is separate from QcController because the two answer
// different questions and fail apart: a stream that was altered may no longer decode, and its
// signature still has a verdict. The QC dialog shows both.
//
// The certificate or key to trust is the operator's own. It is held for as long as the window is
// open, and is in neither a project nor the settings.
class SignatureCheckController : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(SignatureCheck)
    QML_SINGLETON

    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // True once a raw AC-4 file has been checked. No other file can carry the signature.
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
    // iclforge::base::crypto::to_string(VerifyOutcome): "valid", "untrusted", "no-signature", ...
    Q_PROPERTY(QString outcome READ outcome NOTIFY resultChanged)
    Q_PROPERTY(QString signer READ signer NOTIFY resultChanged)
    Q_PROPERTY(QString signedDate READ signedDate NOTIFY resultChanged)
    Q_PROPERTY(QString publisher READ publisher NOTIFY resultChanged)
    Q_PROPERTY(QString anchor READ anchor NOTIFY resultChanged)
    // The checks that failed and the remarks on the signer's information, one on each line.
    Q_PROPERTY(QString findings READ findings NOTIFY resultChanged)
    // The file name of the certificates or the public key to trust, or empty.
    Q_PROPERTY(QString trustName READ trustName NOTIFY trustChanged)
    Q_PROPERTY(QString trustError READ trustError NOTIFY trustChanged)
    // Off: certificates must be valid now, as for ac4-verify. On: at the date in the signature, as
    // for verify-time=signed.
    Q_PROPERTY(bool atSignedDate READ atSignedDate WRITE setAtSignedDate NOTIFY trustChanged)

   public:
    explicit SignatureCheckController(QObject* parent = nullptr);
    ~SignatureCheckController() override;

    [[nodiscard]] bool busy() const { return busy_; }
    [[nodiscard]] bool hasResult() const { return report_.has_value(); }
    [[nodiscard]] QString outcome() const;
    [[nodiscard]] QString signer() const;
    [[nodiscard]] QString signedDate() const;
    [[nodiscard]] QString publisher() const;
    [[nodiscard]] QString anchor() const;
    [[nodiscard]] QString findings() const;
    [[nodiscard]] QString trustName() const { return trust_name_; }
    [[nodiscard]] QString trustError() const { return trust_error_; }
    [[nodiscard]] bool atSignedDate() const { return at_signed_date_; }
    void setAtSignedDate(bool on);

    // Checks the file at `path`, off the GUI thread. A file that is not a raw AC-4 stream leaves no
    // result. A second call while one runs is done after it.
    Q_INVOKABLE void check(const QString& path);

    // Trusts the certificates or the P-256 public key in a file, in place of what was trusted
    // before, and checks the last file again. A file with neither changes nothing but trustError.
    Q_INVOKABLE void setTrust(const QUrl& url);
    Q_INVOKABLE void clearTrust();

   signals:
    void busyChanged();
    void resultChanged();
    void trustChanged();

   private:
    void start();

    QString path_;
    bool busy_ = false;
    bool again_ = false;
    std::optional<iclforge::base::crypto::VerifyReport> report_;
    std::vector<iclforge::base::crypto::Certificate> anchors_;
    std::vector<iclforge::base::crypto::P256PublicKey> keys_;
    QString trust_name_;
    QString trust_error_;
    bool at_signed_date_ = false;

    // Declared last, and waited for in the destructor: see background_jobs.hpp.
    forge_gui::BackgroundJobs jobs_;
};
