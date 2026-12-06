#include "devices/phd2.hpp"

#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace slopcap::devices {

namespace {

constexpr qsizetype kMaxLine = 4 << 20;   // a line this long is nothing PHD2 sends (a star image is a few kB)

const std::pair<Phd2::State, const char*> kStates[] = {
    {Phd2::State::Stopped, "Stopped"},         {Phd2::State::Selected, "Selected"}, {Phd2::State::Calibrating, "Calibrating"},
    {Phd2::State::Guiding, "Guiding"},         {Phd2::State::LostLock, "LostLock"}, {Phd2::State::Paused, "Paused"},
    {Phd2::State::Looping, "Looping"},
};

Phd2::State stateNamed(const QString& name) {
    for (const auto& [s, n] : kStates)
        if (name == n) return s;
    return Phd2::State::Unknown;
}

QJsonObject settleJson(const Phd2::Settle& s) { return {{"pixels", s.pixels}, {"time", s.time}, {"timeout", s.timeout}}; }

/// A standard deviation about the mean, as PHD2's graph computes its "RMS error".
double sigma(const std::vector<double>& v) {
    if (v.empty()) return 0;
    double s1 = 0, s2 = 0;
    for (double x : v) s1 += x, s2 += x * x;
    const double n = static_cast<double>(v.size());
    return std::sqrt(std::max(0.0, n * s2 - s1 * s1)) / n;
}

}  // namespace

QString Phd2::stateName(State s) {
    for (const auto& [state, name] : kStates)
        if (state == s) return name;
    return {};
}

std::optional<Phd2::Address> Phd2::parseAddress(const QString& text) {
    const QString t = text.trimmed();
    Address a;
    QString port;
    if (t.startsWith('[')) {   // an IPv6 address in brackets, as a port after it needs
        const qsizetype close = t.indexOf(']');
        if (close < 0) return std::nullopt;
        a.host = t.mid(1, close - 1);
        const QString rest = t.mid(close + 1);
        if (!rest.isEmpty() && !rest.startsWith(':')) return std::nullopt;
        port = rest.mid(1);
        if (!rest.isEmpty() && port.isEmpty()) return std::nullopt;
    } else if (t.count(':') == 1) {
        a.host = t.section(':', 0, 0).trimmed();
        port = t.section(':', 1, 1).trimmed();
        if (port.isEmpty()) return std::nullopt;
    } else {
        a.host = t;   // a name, or a bare IPv6 address
    }
    if (a.host.isEmpty() || a.host.contains(' ')) return std::nullopt;
    if (!port.isEmpty()) {
        bool ok = false;
        const uint n = port.toUInt(&ok);
        if (!ok || n == 0 || n > 65535) return std::nullopt;
        a.port = static_cast<quint16>(n);
    }
    return a;
}

Phd2::Phd2(QObject* parent) : QObject(parent) {
    connectTimer_ = new QTimer(this);
    connectTimer_->setSingleShot(true);
    requestTimer_ = new QTimer(this);
    requestTimer_->setSingleShot(true);
    pollTimer_ = new QTimer(this);
    pollTimer_->setInterval(5000);
    connect(connectTimer_, &QTimer::timeout, this, &Phd2::onConnectTimeout);
    connect(requestTimer_, &QTimer::timeout, this, &Phd2::onRequestTimeout);
    connect(pollTimer_, &QTimer::timeout, this, &Phd2::askEquipment);
    connect(&socket_, &QTcpSocket::connected, this, &Phd2::onSocketConnected);
    connect(&socket_, &QTcpSocket::errorOccurred, this, &Phd2::onSocketError);
    connect(&socket_, &QTcpSocket::disconnected, this, &Phd2::onSocketDisconnected);
    connect(&socket_, &QTcpSocket::readyRead, this, &Phd2::onReadyRead);
}

Phd2::~Phd2() {
    // The socket is destroyed after this object's own members; don't let its last signals reach a half-gone link.
    // (Requests still waiting are not answered: whoever asked is going, too.)
    socket_.disconnect(this);
    socket_.abort();
}

QString Phd2::where() const { return port_ == kDefaultPort ? host_ : QString("%1:%2").arg(host_).arg(port_); }

void Phd2::setPollInterval(int ms) { pollTimer_->setInterval(ms); }

void Phd2::setRequestTimeout(int ms) { requestMs_ = ms; }

void Phd2::setConnectTimeout(int ms) { connectMs_ = ms; }

// ---------------------------------------------------------------- the connection

void Phd2::connectToPhd2(const QString& host, quint16 port) {
    lastError_.clear();
    drop({});
    host_ = host.trimmed();
    port_ = port;
    phase_ = Phase::Connecting;
    ++session_;
    connectTimer_->start(connectMs_);
    socket_.connectToHost(host_, port_);
    emit changed();
}

void Phd2::disconnectFromPhd2() {
    lastError_.clear();
    drop({});
    emit changed();
}

void Phd2::onSocketConnected() {
    if (phase_ != Phase::Connecting) return;
    phase_ = Phase::Greeting;          // PHD2 speaks first: its Version
    connectTimer_->start(connectMs_);
}

void Phd2::onConnectTimeout() {
    if (failing_) return;
    const double seconds = connectMs_ / 1000.0;
    if (phase_ == Phase::Connecting)
        drop(QString("No answer from %1 within %2 seconds: is that the computer PHD2 runs on, and is it on the network?").arg(where()).arg(seconds));
    else if (phase_ == Phase::Greeting)
        drop(QString("Something answered at %1 (port %2), but not as PHD2 does. PHD2's server is on port 4400; a second PHD2 on the same "
                     "computer is on 4401.").arg(host_).arg(port_));
}

void Phd2::onSocketError(QAbstractSocket::SocketError error) {
    if (phase_ == Phase::Idle || failing_) return;
    const QString detail = socket_.errorString();
    if (phase_ == Phase::Connected || phase_ == Phase::Greeting) {
        if (error == QAbstractSocket::RemoteHostClosedError) return onSocketDisconnected();
        return fail(QString("The connection to PHD2 on %1 was lost (%2).").arg(where(), detail));
    }
    if (error == QAbstractSocket::ConnectionRefusedError)
        fail(QString("PHD2 isn't running on %1, or its server is off: in PHD2, Tools > Enable Server.").arg(where()));
    else if (error == QAbstractSocket::HostNotFoundError)
        fail(QString("No computer called \"%1\" was found on the network.").arg(host_));
    else
        fail(QString("Could not reach PHD2 on %1 (%2).").arg(where(), detail));
}

void Phd2::onSocketDisconnected() {
    if (phase_ == Phase::Idle || failing_) return;   // our own doing, or known already
    if (phase_ == Phase::Connected)
        fail(QString("PHD2 on %1 closed the connection: it was shut down, or its server was switched off (Tools > Enable Server).").arg(where()));
    else
        fail(QString("%1 (port %2) closed the connection before saying anything: that is not PHD2's server.").arg(host_).arg(port_));
}

void Phd2::fail(const QString& why) {
    // Where the socket's own signals end up. Nothing more is read from this connection or written to it, and it is
    // dropped from the event loop, not from inside the socket's signal: whoever hears failed() may connect again at once.
    if (failing_) return;
    failing_ = true;
    const quint64 session = session_;
    QMetaObject::invokeMethod(this, [this, session, why] {
        if (session == session_) drop(why);
    }, Qt::QueuedConnection);
}

void Phd2::drop(const QString& why) {
    const bool was = phase_ == Phase::Connected, any = phase_ != Phase::Idle;
    phase_ = Phase::Idle;
    failing_ = false;
    ++session_;
    connectTimer_->stop();
    requestTimer_->stop();
    pollTimer_->stop();
    socket_.abort();   // (its disconnected() finds the phase idle)
    buffer_.clear();
    heard_ = 0;
    version_.clear();
    msgVersion_ = 0;
    settling_ = ditherStarted_ = false;
    equipment_.reset();
    scale_.reset();
    lock_.reset();
    profile_.clear();
    snr_.reset();
    lostStatus_.clear();
    steps_.clear();
    if (!why.isEmpty()) lastError_ = why;
    // (taken out first: a callback may ask again, or connect)
    std::map<int, Pending> waiting;
    waiting.swap(pending_);
    const QString said = !why.isEmpty() ? why : QString("Disconnected from PHD2 before it answered.");
    for (auto& [id, p] : waiting) answerLater(std::move(p.done), said);
    const State before = state_;
    state_ = State::Unknown;
    if (before != State::Unknown) emit stateChanged(state_);
    if (was) emit connectedChanged(false);
    if (any && !why.isEmpty()) emit failed(why);
    if (any) emit changed();
}

void Phd2::onReadyRead() {
    if (failing_) return;
    buffer_ += socket_.readAll();
    const quint64 session = session_;
    for (;;) {
        const qsizetype end = buffer_.indexOf('\n');
        if (end < 0) break;
        const QByteArray line = buffer_.left(end).trimmed();
        buffer_.remove(0, end + 1);
        if (!line.isEmpty()) handleLine(line);
        if (session != session_ || failing_) return;   // the connection ended in there (or another began): the buffer isn't ours
    }
    if (buffer_.size() > kMaxLine)
        fail(QString("What %1 (port %2) sends is not what PHD2 sends: that is not PHD2's server.").arg(host_).arg(port_));
}

void Phd2::handleLine(const QByteArray& line) {
    ++heard_;
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    const QJsonObject o = doc.object();
    if (phase_ == Phase::Greeting) {
        // PHD2's first line is its Version. Anything else is another program on that port.
        if (o.value("Event").toString() != "Version")
            return fail(QString("Something answered at %1 (port %2), but not as PHD2 does. PHD2's server is on port 4400; a second PHD2 on "
                                "the same computer is on 4401.").arg(host_).arg(port_));
    }
    if (o.contains("Event")) handleEvent(o);
    else if (o.contains("id") && (o.contains("result") || o.contains("error"))) handleReply(o);
    // (anything else: not for us. PHD2 answers a line it can't read with an error under id 0, and we send none such.)
}

// ---------------------------------------------------------------- requests

void Phd2::answerLater(Callback done, const QString& why) {
    if (!done) return;
    QMetaObject::invokeMethod(this, [done = std::move(done), why] {
        Reply r;
        r.error = why;
        done(r);
    }, Qt::QueuedConnection);
}

int Phd2::request(const QString& method, const QJsonValue& params, Callback done) {
    if (phase_ != Phase::Connected) {
        answerLater(std::move(done), "Not connected to PHD2.");
        return 0;
    }
    const int id = nextId_++;
    QJsonObject o{{"method", method}, {"id", id}};
    if (params.isArray() || params.isObject()) o.insert("params", params);
    pending_.emplace(id, Pending{method, std::move(done), QDeadlineTimer(requestMs_), heard_});
    if (!failing_) socket_.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + "\r\n");   // (failing: answered when it is dropped)
    armRequestTimer();
    return id;
}

void Phd2::armRequestTimer() {
    if (pending_.empty()) return requestTimer_->stop();
    qint64 soonest = pending_.begin()->second.deadline.remainingTime();
    for (const auto& [id, p] : pending_) soonest = std::min(soonest, p.deadline.remainingTime());
    requestTimer_->start(static_cast<int>(std::max<qint64>(soonest, 0)) + 1);
}

void Phd2::onRequestTimeout() {
    if (failing_) return;
    // Nothing at all from PHD2 since a request that is now overdue was sent: the link is dead, or PHD2 hangs. With
    // other lines still coming in, only that request went unanswered.
    std::vector<Pending> late;
    bool silent = false;
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (!it->second.deadline.hasExpired()) {
            ++it;
            continue;
        }
        silent |= it->second.heardWhenSent == heard_;
        late.push_back(std::move(it->second));
        it = pending_.erase(it);
    }
    const double seconds = requestMs_ / 1000.0;
    if (silent) {
        const QString why = QString("PHD2 on %1 stopped answering (nothing from it for %2 seconds).").arg(where()).arg(seconds);
        for (auto& p : late) answerLater(std::move(p.done), why);
        return drop(why);
    }
    for (auto& p : late) answerLater(std::move(p.done), QString("PHD2 didn't answer \"%1\" within %2 seconds.").arg(p.method).arg(seconds));
    armRequestTimer();
}

void Phd2::handleReply(const QJsonObject& o) {
    const auto it = pending_.find(o.value("id").toInt(-1));
    if (it == pending_.end()) return;   // (answered already as overdue, or never ours)
    const Callback done = std::move(it->second.done);
    pending_.erase(it);
    armRequestTimer();
    if (!done) return;
    Reply r;
    if (o.contains("error")) {
        const QJsonObject e = o.value("error").toObject();
        r.code = e.value("code").toInt();
        r.error = e.value("message").toString();
        if (r.error.isEmpty()) r.error = QString("PHD2 answered with error %1.").arg(r.code);
    } else {
        r.ok = true;
        r.result = o.value("result");
    }
    done(r);
}

void Phd2::settleRequest(const QString& method, const QJsonObject& params, Callback done) {
    // An accepted `guide` or `dither` is settling from then on, until its SettleDone (which PHD2 promises).
    const quint64 session = session_, settles = settlesDone_;
    request(method, params, [this, session, settles, done = std::move(done)](const Reply& r) {
        if (r.ok && session == session_ && settles == settlesDone_) setSettling(true);
        if (done) done(r);
    });
}

void Phd2::guide(const Settle& settle, bool recalibrate, Callback done) {
    settleRequest("guide", QJsonObject{{"settle", settleJson(settle)}, {"recalibrate", recalibrate}}, std::move(done));
}

void Phd2::dither(double pixels, bool raOnly, const Settle& settle, Callback done) {
    settleRequest("dither", QJsonObject{{"amount", pixels}, {"raOnly", raOnly}, {"settle", settleJson(settle)}}, std::move(done));
}

void Phd2::stopCapture(Callback done) { request("stop_capture", {}, std::move(done)); }

void Phd2::loop(Callback done) { request("loop", {}, std::move(done)); }

void Phd2::setPaused(bool paused, bool full, Callback done) {
    QJsonArray params{paused};
    if (paused && full) params.append("full");
    request("set_paused", params, std::move(done));
}

void Phd2::setLockPosition(double x, double y, bool exact, Callback done) {
    request("set_lock_position", QJsonArray{x, y, exact}, std::move(done));
}

void Phd2::setEquipmentConnected(bool connected, Callback done) {
    const quint64 session = session_;
    request("set_connected", QJsonArray{connected}, [this, session, done = std::move(done)](const Reply& r) {
        if (session == session_) askEquipment();
        if (done) done(r);
    });
}

void Phd2::refresh() {
    if (phase_ != Phase::Connected) return;
    askState();
    askEquipment();
    askScale();
    askProfile();
    askLock();
}

// (The answers come in the order PHD2 dealt with the requests, among its events: what a reply says is true as of its
// place in the stream, so it is simply taken.)
void Phd2::askState() {
    if (phase_ != Phase::Connected) return;
    request("get_app_state", {}, [this](const Reply& r) {
        if (!r.ok) return;
        setState(stateNamed(r.result.toString()));
        emit changed();
    });
}

void Phd2::askEquipment() {
    if (phase_ != Phase::Connected) return;
    request("get_connected", {}, [this](const Reply& r) {
        if (!r.ok || !r.result.isBool()) return;
        const bool on = r.result.toBool();
        if (equipment_ == on) return;
        const bool first = !equipment_.has_value();
        equipment_ = on;
        if (!first) {   // equipment connected or let go of in PHD2: the scale, the profile and the star may be other ones
            askState();
            askScale();
            askProfile();
            askLock();
        }
        emit changed();
    });
}

void Phd2::askScale() {
    if (phase_ != Phase::Connected) return;
    request("get_pixel_scale", {}, [this](const Reply& r) {
        if (!r.ok) return;
        // a number of arcseconds per pixel; PHD2 without a focal length to work it out from answers null
        std::optional<double> scale;
        if (r.result.isDouble() && r.result.toDouble() > 0) scale = r.result.toDouble();
        if (scale == scale_) return;
        scale_ = scale;
        emit changed();
    });
}

void Phd2::askProfile() {
    if (phase_ != Phase::Connected) return;
    request("get_profile", {}, [this](const Reply& r) {
        if (!r.ok) return;
        const QString name = r.result.toObject().value("name").toString();
        if (name == profile_) return;
        profile_ = name;
        emit changed();
    });
}

void Phd2::askLock() {
    if (phase_ != Phase::Connected) return;
    request("get_lock_position", {}, [this](const Reply& r) {
        if (!r.ok) return;
        std::optional<QPointF> lock;   // [x, y], or null while none is set
        if (const QJsonArray a = r.result.toArray(); a.size() == 2) lock = QPointF(a.at(0).toDouble(), a.at(1).toDouble());
        if (lock == lock_) return;
        lock_ = lock;
        emit changed();
    });
}

// ---------------------------------------------------------------- events

void Phd2::setState(State s) {
    if (s == state_) return;
    state_ = s;
    // nothing is looked at any more: no star to have an SNR, no settling going on
    if (s == State::Stopped || s == State::Selected || s == State::Unknown) snr_.reset();
    emit stateChanged(s);
}

void Phd2::setSettling(bool on) {
    if (on == settling_) return;
    settling_ = on;
    emit changed();
}

void Phd2::handleEvent(const QJsonObject& e) {
    const QString name = e.value("Event").toString();
    if (name == "Version") {
        version_ = e.value("PHDVersion").toString() + e.value("PHDSubver").toString();
        msgVersion_ = e.value("MsgVersion").toInt();
        if (phase_ == Phase::Greeting) {
            phase_ = Phase::Connected;
            connectTimer_->stop();
            pollTimer_->start();
            emit connectedChanged(true);
            // what PHD2 has no event for. (Its state follows by itself: AppState ends the events it greets with.)
            askEquipment();
            askScale();
            askProfile();
            askLock();
        }
    } else if (name == "AppState") {
        setState(stateNamed(e.value("State").toString()));
    } else if (name == "GuideStep") {
        handleGuideStep(e);
    } else if (name == "StarLost") {
        if (e.contains("SNR")) snr_ = e.value("SNR").toDouble();
        lostStatus_ = e.value("Status").toString();
        setState(State::LostLock);
        emit starLost(lostStatus_);
    } else if (name == "Paused") {
        setState(State::Paused);
    } else if (name == "StartCalibration") {
        setState(State::Calibrating);
    } else if (name == "LoopingExposures") {
        if (e.contains("SNR")) snr_ = e.value("SNR").toDouble();   // (PHD2 2.6 adds the star's, once one is selected)
        setState(State::Looping);
    } else if (name == "LoopingExposuresStopped") {
        settling_ = false;   // (no frames, no settling: PHD2 has said SettleDone by now, and if it hasn't, this ends it)
        setState(State::Stopped);
        askState();   // (Selected, when PHD2 still has its star)
    } else if (name == "StartGuiding") {
        steps_.clear();   // a new run: its steps count from 1 again
        askState();
    } else if (name == "Resumed" || name == "GuidingStopped" || name == "StarSelected" || name == "CalibrationComplete" ||
               name == "CalibrationFailed") {
        askState();   // the page's table has no state for these
    } else if (name == "LockPositionSet") {
        lock_ = QPointF(e.value("X").toDouble(), e.value("Y").toDouble());
    } else if (name == "LockPositionLost") {
        lock_.reset();
        askState();
    } else if (name == "SettleBegin") {
        settling_ = true;
    } else if (name == "Settling") {
        settling_ = true;
        emit settlingProgress(e.value("Distance").toDouble(), e.value("Time").toDouble(), e.value("SettleTime").toDouble(),
                              e.value("StarLocked").toBool());
    } else if (name == "SettleDone") {
        ++settlesDone_;
        settling_ = false;
        const bool ok = e.value("Status").toInt() == 0;
        QString why = e.value("Error").toString();
        if (!ok && why.isEmpty()) why = QString("PHD2 gave status %1 and no reason.").arg(e.value("Status").toInt());
        emit settleDone(ok, ok ? QString() : why);
    } else if (name == "GuidingDithered") {
        ditherStarted_ = true;
        emit dithered(e.value("dx").toDouble(), e.value("dy").toDouble());
    } else if (name == "Alert") {
        emit alert(e.value("Msg").toString(), e.value("Type").toString());
    } else if (name == "ConfigurationChange") {
        askScale();
        askProfile();
    }
    emit eventReceived(name, e);
    emit changed();
}

void Phd2::handleGuideStep(const QJsonObject& e) {
    GuideStep s;
    s.frame = e.value("Frame").toInt();
    s.time = e.value("Time").toDouble();
    s.dx = e.value("dx").toDouble();
    s.dy = e.value("dy").toDouble();
    s.ra = e.value("RADistanceRaw").toDouble();
    s.dec = e.value("DECDistanceRaw").toDouble();
    s.raGuide = e.value("RADistanceGuide").toDouble();
    s.decGuide = e.value("DECDistanceGuide").toDouble();
    s.raPulse = e.value("RADuration").toInt();
    s.decPulse = e.value("DECDuration").toInt();
    s.raDirection = e.value("RADirection").toString();
    s.decDirection = e.value("DECDirection").toString();
    s.starMass = e.value("StarMass").toDouble();
    s.snr = e.value("SNR").toDouble();
    s.hfd = e.value("HFD").toDouble();
    s.avgDist = e.value("AvgDist").toDouble();
    s.raLimited = e.value("RALimited").toBool();
    s.decLimited = e.value("DecLimited").toBool();
    s.errorCode = e.value("ErrorCode").toInt();
    s.settling = settling_ || ditherStarted_;
    ditherStarted_ = false;
    // a frame number that doesn't go on from the last: guiding was started again (and its StartGuiding missed)
    if (!steps_.empty() && s.frame <= steps_.back().frame) steps_.clear();
    steps_.push_back(s);
    while (steps_.size() > kKeepSteps) steps_.pop_front();
    if (e.contains("SNR")) snr_ = s.snr;
    setState(State::Guiding);
    emit guideStep(s);
}

Phd2::Rms Phd2::rms(int lastSteps) const {
    const std::size_t n = lastSteps > 0 ? std::min(steps_.size(), static_cast<std::size_t>(lastSteps)) : steps_.size();
    std::vector<double> ra, dec;
    for (std::size_t i = steps_.size() - n; i < steps_.size(); ++i) {
        if (steps_[i].settling) continue;
        ra.push_back(steps_[i].ra);
        dec.push_back(steps_[i].dec);
    }
    Rms r;
    r.steps = static_cast<int>(ra.size());
    r.ra = sigma(ra);
    r.dec = sigma(dec);
    r.total = std::hypot(r.ra, r.dec);
    if (scale_ && r.steps > 0) {
        r.raArcsec = r.ra * *scale_;
        r.decArcsec = r.dec * *scale_;
        r.totalArcsec = r.total * *scale_;
    }
    return r;
}

void Phd2::clearSteps() {
    if (steps_.empty()) return;
    steps_.clear();
    emit changed();
}

}  // namespace slopcap::devices
