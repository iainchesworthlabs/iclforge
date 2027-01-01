#include "profiling_setting.hpp"

#include <QCoreApplication>
#include <QEvent>

#include <chrono>

using iclforge::profiling::State;

ProfilingSetting::ProfilingSetting(QObject* parent)
    : QObject(parent), status_{iclforge::profiling::status()} {
    QCoreApplication::instance()->installEventFilter(this);
    // Whether a profiler is connected: Tracy has no callback for it.
    poll_.setInterval(std::chrono::seconds{1});
    connect(&poll_, &QTimer::timeout, this, &ProfilingSetting::refresh);
    if (on()) {
        poll_.start();
    }
}

bool ProfilingSetting::available() const { return status_.state != State::kNotBuilt; }

bool ProfilingSetting::on() const { return status_.state == State::kOn; }

void ProfilingSetting::setOn(bool on) {
    error_.reset();
    if (on) {
        if (const auto result = iclforge::profiling::turn_on(); !result) {
            error_ = result.error();
        }
        poll_.start();
    } else {
        iclforge::profiling::turn_off();
        poll_.stop();
    }
    status_ = iclforge::profiling::status();
    if (!this->on()) {
        poll_.stop();
    }
    // Also when nothing changed: a switch that the user moved goes back.
    Q_EMIT changed();
}

QString ProfilingSetting::statusText() const {
    if (!available()) {
        return tr("This build has no profiler in it.");
    }
    if (error_) {
        return *error_ == iclforge::profiling::Error::kPortTaken
                   ? tr("It did not start, because there is no free port.")
                   : tr("It did not start.");
    }
    switch (status_.state) {
        case State::kOn:
            if (status_.connected) {
                return tr("A profiler is connected on port %1.").arg(status_.port);
            }
            return status_.remote
                       ? tr("Ready for a profiler on every network address, port %1.").arg(status_.port)
                       : tr("Ready for a profiler on 127.0.0.1, port %1.").arg(status_.port);
        case State::kPaused:
            return tr("Off, but port %1 stays open until the program closes.").arg(status_.port);
        case State::kOff:
        case State::kNotBuilt:
            break;
    }
    return {};
}

bool ProfilingSetting::eventFilter(QObject* watched, QEvent* event) {
    if (watched == QCoreApplication::instance() && event->type() == QEvent::LanguageChange) {
        Q_EMIT changed();
    }
    return QObject::eventFilter(watched, event);
}

void ProfilingSetting::refresh() {
    const auto now = iclforge::profiling::status();
    if (now.state != status_.state || now.connected != status_.connected) {
        status_ = now;
        Q_EMIT changed();
    }
}
