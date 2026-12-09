#include "devices/filter_wheel.hpp"

#include <QSettings>

namespace slopcap::devices {

namespace {
constexpr int kIdlePollMs = 1000, kMovePollMs = 150;
constexpr int kMoveTimeoutMs = 30000;   // a full turn of an 8-slot EFW is ~6 s
constexpr int kCalibrateTimeoutMs = 90000;   // a calibration turns it round once or twice
}

FilterWheel::FilterWheel(QObject* parent) : QObject(parent) {
    connect(&poll_, &QTimer::timeout, this, &FilterWheel::poll);
}

FilterWheel::~FilterWheel() = default;

bool FilterWheel::open(const QString& spec) {
    close();
    try {
        wheel_ = openWheel(spec.toStdString());
    } catch (const WheelError& e) {
        emit failed(QString::fromStdString(e.what()));
        return false;
    }
    spec_ = spec;
    model_ = QString::fromStdString(wheel_->model());
    serial_ = QString::fromStdString(wheel_->serial());
    const QStringList saved = QSettings().value("wheel/" + serial_ + "/names").toStringList();
    names_.clear();
    for (int i = 0; i < wheel_->slotCount(); ++i) names_ << (i < saved.size() && !saved[i].trimmed().isEmpty() ? saved[i].trimmed() : QString::number(i + 1));
    position_ = target_ = -1;
    calibrating_ = false;
    try {
        unidirectional_ = wheel_->unidirectional();
        // an EFW forgets its one-way setting once it is closed (seen on a real one, 2026-12-09; N.I.N.A. keeps it in its
        // profile for the same reason): kept here for this wheel, and set again
        const QVariant oneWay = QSettings().value("wheel/" + serial_ + "/oneWay");
        if (unidirectional_ && oneWay.isValid() && oneWay.toBool() != *unidirectional_) {
            wheel_->setUnidirectional(oneWay.toBool());
            unidirectional_ = wheel_->unidirectional().value_or(oneWay.toBool());
        }
    } catch (const WheelError& e) {
        unidirectional_.reset();
        emit failed(QString::fromStdString(e.what()));
    }
    emit namesChanged();
    emit readyChanged(true);
    poll();
    poll_.start(kIdlePollMs);
    return wheel_ != nullptr;
}

void FilterWheel::close() {
    if (!wheel_) return;
    poll_.stop();
    wheel_.reset();
    position_ = target_ = -1;
    unidirectional_.reset();
    if (calibrating_) {
        calibrating_ = false;
        emit calibrated(false);
    }
    emit readyChanged(false);
}

void FilterWheel::setUnidirectional(bool on) {
    if (!wheel_ || !unidirectional_ || *unidirectional_ == on) return;
    try {
        wheel_->setUnidirectional(on);
        unidirectional_ = wheel_->unidirectional().value_or(on);
        if (!serial_.isEmpty()) QSettings().setValue("wheel/" + serial_ + "/oneWay", *unidirectional_);
    } catch (const WheelError& e) {
        emit failed(QString::fromStdString(e.what()));
    }
    emit settingsChanged();
}

void FilterWheel::calibrate() {
    if (!wheel_ || calibrating_ || moving() || !wheel_->canCalibrate()) return;
    returnTo_ = position_ >= 0 ? position_ : target_;
    try {
        wheel_->calibrate();
    } catch (const WheelError& e) {
        emit failed(QString::fromStdString(e.what()));
        emit calibrated(false);
        return;
    }
    calibrating_ = true;
    moveClock_.start();
    if (position_ != -1) {
        position_ = -1;
        emit positionChanged(-1);
    }
    emit settingsChanged();
    poll_.start(kMovePollMs);
}

void FilterWheel::setNames(const QStringList& names) {
    QStringList n;
    for (int i = 0; i < names_.size(); ++i) n << (i < names.size() && !names[i].trimmed().isEmpty() ? names[i].trimmed() : QString::number(i + 1));
    if (n == names_) return;
    names_ = n;
    if (!serial_.isEmpty()) QSettings().setValue("wheel/" + serial_ + "/names", names_);
    emit namesChanged();
}

QString FilterWheel::name(int slot) const { return slot >= 0 && slot < names_.size() ? names_[slot] : QString(); }

int FilterWheel::slotNamed(const QString& name) const {
    const QString n = name.trimmed();
    if (n.isEmpty()) return -1;
    for (int i = 0; i < names_.size(); ++i)
        if (names_[i].compare(n, Qt::CaseInsensitive) == 0) return i;
    return -1;
}

void FilterWheel::goTo(int slot) {
    if (!wheel_ || calibrating_ || slot < 0 || slot >= names_.size()) return;
    if (slot == target_ && (moving() || position_ == slot)) return;
    try {
        wheel_->setPosition(slot);
    } catch (const WheelError& e) {
        emit failed(QString::fromStdString(e.what()));
        return;
    }
    target_ = slot;
    moveClock_.start();
    if (position_ != -1) {
        position_ = -1;
        emit positionChanged(-1);
    }
    poll_.start(kMovePollMs);
}

void FilterWheel::poll() {
    if (!wheel_) return;
    int p = -1;
    try {
        p = wheel_->position();
    } catch (const WheelError& e) {
        lost(QString::fromStdString(e.what()));
        return;
    }
    if (calibrating_) {
        // over once the wheel says where it is again; then back to the slot it was on
        if (p >= 0) {
            calibrating_ = false;
            moveClock_.invalidate();
            position_ = target_ = p;
            poll_.start(kIdlePollMs);
            emit positionChanged(p);
            // on its way back before it says so: whoever hears calibrated() sees it moving, and waits for arrived()
            if (returnTo_ >= 0 && returnTo_ != p && returnTo_ < names_.size()) goTo(returnTo_);
            emit settingsChanged();
            emit calibrated(true);
        } else if (moveClock_.elapsed() > kCalibrateTimeoutMs) {
            calibrating_ = false;
            moveClock_.invalidate();
            poll_.start(kIdlePollMs);
            emit settingsChanged();
            emit failed(QString("the calibration didn't finish in %1 s").arg(kCalibrateTimeoutMs / 1000));
            emit calibrated(false);
        }
        return;
    }
    if (p != position_) {
        position_ = p;
        if (!moveClock_.isValid() && p >= 0) target_ = p;   // opened, or turned by another program
        emit positionChanged(p);
    }
    if (moveClock_.isValid()) {
        if (p == target_) {
            moveClock_.invalidate();
            poll_.start(kIdlePollMs);
            emit arrived(p);
        } else if (p >= 0 && p != target_) {
            // stopped somewhere else (the SDK reports the slot it ended on)
            moveClock_.invalidate();
            poll_.start(kIdlePollMs);
            emit failed(QString("the wheel stopped at slot %1, not %2").arg(p + 1).arg(target_ + 1));
            target_ = p;
        } else if (moveClock_.elapsed() > kMoveTimeoutMs) {
            moveClock_.invalidate();
            poll_.start(kIdlePollMs);
            emit failed(QString("the wheel didn't reach slot %1 in %2 s").arg(target_ + 1).arg(kMoveTimeoutMs / 1000));
        }
    }
}

void FilterWheel::lost(const QString& why) {
    emit failed(why);
    close();
}

}  // namespace slopcap::devices
