#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include <optional>

#include "profiling.hpp"

// The Tracy profiler's switch in the settings of the three windows. Compiled into each program, as
// apps/shared/preferences is, because this library has no Qt.
//
// It is not kept between starts, so that no window opens a port that the user forgot about. A build
// that starts the profiler by itself, and --profile on the command line, show here as on.
class ProfilingSetting : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed)
    // One sentence: where it listens, or why it does not. Empty while it was never on.
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)

public:
    explicit ProfilingSetting(QObject* parent = nullptr);

    [[nodiscard]] bool available() const;
    [[nodiscard]] bool on() const;
    void setOn(bool on);
    [[nodiscard]] QString statusText() const;

    // The application's language change, which statusText follows.
    bool eventFilter(QObject* watched, QEvent* event) override;

Q_SIGNALS:
    void changed();

private:
    void refresh();

    iclforge::profiling::Status status_;
    std::optional<iclforge::profiling::Error> error_;
    QTimer poll_;
};
