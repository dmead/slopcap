#include "fakes/fake_phd2.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpSocket>

#include <algorithm>
#include <cmath>
#include <functional>

namespace slopcap::test {

namespace {

const char* const kMount = "Fake mount";
const int kInvalidParams = -32602, kMethodNotFound = -32601, kParseError = -32700;

/// A param by its place in an array of them or by its name in an object, as PHD2 takes either.
QJsonValue param(const QJsonValue& params, int index, const char* name) {
    if (params.isArray()) return params.toArray().at(index);   // (past the end: undefined)
    return params.toObject().value(name);
}

/// An event by its name, with its attributes. (send() adds what every event has.)
QJsonObject ev(const char* name, QJsonObject attributes = {}) {
    attributes.insert("Event", name);
    return attributes;
}

QJsonObject at(const QPointF& p) { return {{"X", p.x()}, {"Y", p.y()}}; }

/// The settle object `guide` and `dither` need: pixels, time and timeout, all numbers.
bool settleGiven(const QJsonValue& settle, int& code, QString& message) {
    if (!settle.isObject()) {
        code = kInvalidParams;
        message = "expected settle object param";
        return false;
    }
    const QJsonObject o = settle.toObject();
    if (!o.value("pixels").isDouble() || !o.value("time").isDouble() || !o.value("timeout").isDouble()) {
        code = kInvalidParams;
        message = "invalid settle params";
        return false;
    }
    return true;
}

}  // namespace

FakePhd2::FakePhd2(quint16 port, QObject* parent) : QObject(parent) {
    connect(&server_, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket* c = server_.nextPendingConnection()) {
            clients_ << c;
            connect(c, &QTcpSocket::readyRead, this, [this, c] { read(c); });
            connect(c, &QTcpSocket::disconnected, this, [this, c] {
                clients_.removeAll(c);
                buffers_.erase(c);
                c->deleteLater();
            });
            greet(c);
        }
    });
    connect(&timer_, &QTimer::timeout, this, &FakePhd2::tick);
    server_.listen(QHostAddress::LocalHost, port);
    port_ = server_.serverPort();
}

FakePhd2::~FakePhd2() { shutDown(); }

void FakePhd2::drop() {
    const QList<QTcpSocket*> all = clients_;
    clients_.clear();
    buffers_.clear();
    for (QTcpSocket* c : all) {
        c->disconnect(this);
        c->readAll();   // (nothing left unread: the other end then sees a close, not a reset)
        c->abort();
        c->deleteLater();
    }
}

void FakePhd2::shutDown() {
    timer_.stop();
    server_.close();
    drop();
}

void FakePhd2::setState(const QString& state) {
    state_ = state;
    star_ = state != "Stopped";
    if (star_ && !lock_) lock_ = QPointF(320, 240);
    if (state == "Paused") beforePause_ = "Guiding";
    if (state == "Guiding" || state == "LostLock") frame_ = 0;
    if (state == "Stopped" || state == "Selected" || state == "Paused") timer_.stop();
    else timer_.start(frameMs);
}

int FakePhd2::sent(const QString& name) const {
    const auto it = sent_.find(name);
    return it == sent_.end() ? 0 : it->second;
}

int FakePhd2::count(const QString& method) const {
    return static_cast<int>(std::count_if(requests.begin(), requests.end(), [&](const QJsonObject& r) { return r.value("method") == method; }));
}

QJsonObject FakePhd2::last(const QString& method) const {
    for (auto it = requests.rbegin(); it != requests.rend(); ++it)
        if (it->value("method") == method) return *it;
    return {};
}

// ---------------------------------------------------------------- on the wire

void FakePhd2::write(QTcpSocket* client, const QJsonObject& o) { client->write(QJsonDocument(o).toJson(QJsonDocument::Compact) + "\r\n"); }

void FakePhd2::send(QJsonObject e) {
    // what every event has
    e.insert("Timestamp", static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0);
    e.insert("Host", "FAKE");
    e.insert("Inst", 1);
    ++sent_[e.value("Event").toString()];
    for (QTcpSocket* c : clients_) write(c, e);
}

void FakePhd2::sendRaw(const QByteArray& bytes) {
    for (QTcpSocket* c : clients_) {
        c->write(bytes);
        c->flush();
    }
}

void FakePhd2::greet(QTcpSocket* client) {
    if (!greeting.isEmpty()) {
        client->write(greeting);
        return;
    }
    if (!greets) return;
    // The page's "Initial Event Messages": Version, what there is, and AppState last. To this client alone.
    const QList<QTcpSocket*> others = clients_;
    clients_ = {client};
    send(ev("Version", {{"PHDVersion", version}, {"PHDSubver", subver}, {"MsgVersion", 1}, {"OverlapSupport", true}}));
    if (lock_) send(ev("LockPositionSet", at(*lock_)));
    if (star_) send(ev("StarSelected", at(lock_.value_or(QPointF()))));
    if (calibrated) send(ev("CalibrationComplete", {{"Mount", kMount}}));
    if (state_ == "Guiding" || state_ == "LostLock") send(ev("StartGuiding"));
    else if (state_ == "Calibrating") send(ev("StartCalibration", {{"Mount", kMount}}));
    else if (state_ == "Paused") send(ev("Paused"));
    send(ev("AppState", {{"State", state_}}));
    clients_ = others;
}

void FakePhd2::read(QTcpSocket* client) {
    QByteArray& buffer = buffers_[client];
    buffer += client->readAll();
    for (;;) {
        const qsizetype end = buffer.indexOf('\n');
        if (end < 0) return;
        const QByteArray line = buffer.left(end).trimmed();
        buffer.remove(0, end + 1);
        if (!line.isEmpty()) handle(client, line);
        if (!clients_.contains(client)) return;   // dropped by what it asked
    }
}

void FakePhd2::handle(QTcpSocket* client, const QByteArray& line) {
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    if (!doc.isObject()) {
        write(client, {{"jsonrpc", "2.0"}, {"error", QJsonObject{{"code", kParseError}, {"message", "invalid JSON request"}}}, {"id", QJsonValue()}});
        return;
    }
    const QJsonObject request = doc.object();
    requests << request;
    if (mute) return;
    const QString method = request.value("method").toString();
    int code = 0;
    QString message;
    QJsonValue result;
    if (const auto f = failures_.find(method); f != failures_.end()) {
        code = f->second.value("code").toInt();
        message = f->second.value("message").toString();
        failures_.erase(f);
    } else {
        result = call(method, request.value("params"), code, message);
    }
    if (!request.contains("id") || !clients_.contains(client)) return;   // (no id: a notification, not answered)
    QJsonObject response{{"jsonrpc", "2.0"}};
    if (code != 0) response.insert("error", QJsonObject{{"code", code}, {"message", message}});
    else response.insert("result", result);
    response.insert("id", request.value("id"));
    write(client, response);
}

QJsonValue FakePhd2::call(const QString& method, const QJsonValue& params, int& code, QString& message) {
    auto refuse = [&](int c, const QString& m) {
        code = c;
        message = m;
        return QJsonValue();
    };
    // What a method sets off comes after its answer, as from PHD2's event loop (a dither's shift comes before it).
    auto later = [this](std::function<void()> f) { QTimer::singleShot(0, this, std::move(f)); };
    const bool guiding = state_ == "Guiding" || state_ == "LostLock";

    if (method == "get_app_state") return state_;
    if (method == "get_connected") return equipment;
    if (method == "get_pixel_scale") return pixelScale ? QJsonValue(*pixelScale) : QJsonValue();   // (null: unknown, as PHD2 2.6 does)
    if (method == "get_profile") return QJsonObject{{"id", 1}, {"name", profile}};
    if (method == "get_paused") return state_ == "Paused";
    if (method == "get_calibrated") return calibrated;
    if (method == "get_lock_position") return lock_ ? QJsonValue(QJsonArray{lock_->x(), lock_->y()}) : QJsonValue();
    if (method == "set_connected") {
        const QJsonValue on = param(params, 0, "connected");
        if (!on.isBool()) return refuse(kInvalidParams, "expected connected boolean param");
        equipment = on.toBool();
        if (!equipment && timer_.isActive()) later([this] { stopCapture("Stopped"); });
        return 0;
    }
    if (method == "set_lock_position") {
        const QJsonValue x = param(params, 0, "x"), y = param(params, 1, "y"), exact = param(params, 2, "exact");
        if (!x.isDouble() || !y.isDouble()) return refuse(kInvalidParams, "expected lock position x, y params");
        if (!exact.isUndefined() && !exact.isBool()) return refuse(kInvalidParams, "expected boolean param at index 2");
        lock_ = QPointF(x.toDouble(), y.toDouble());
        later([this] { send(ev("LockPositionSet", at(*lock_))); });
        return 0;
    }
    if (method == "set_paused") {
        const QJsonValue paused = param(params, 0, "paused"), type = param(params, 1, "type");
        if (!paused.isBool()) return refuse(kInvalidParams, "expected bool param at index 0");
        if (!type.isUndefined() && !type.isString()) return refuse(kInvalidParams, "expected string param at index 1");
        if (paused.toBool() && state_ != "Paused") {
            beforePause_ = state_;
            state_ = "Paused";
            later([this] { send(ev("Paused")); });
        } else if (!paused.toBool() && state_ == "Paused") {
            state_ = beforePause_;
            later([this] { send(ev("Resumed")); });
        }
        return 0;
    }
    if (method == "loop") {
        if (!equipment) return refuse(1, "could not start looping");
        if (guiding || state_ == "Paused") {   // stop guiding, keep looping
            later([this] {
                send(ev("GuidingStopped"));
                if (settling() || guideAsked_) endSettle("guiding stopped");
                state_ = "Looping";
            });
        } else if (!timer_.isActive()) {
            startCapture();
        }
        return 0;
    }
    if (method == "stop_capture") {
        // (with its star still selected PHD2 is then "Selected", not the "Stopped" of the page's table)
        later([this] { stopCapture(star_ ? "Selected" : "Stopped"); });
        return 0;
    }
    if (method == "guide") {
        if (!settleGiven(param(params, 0, "settle"), code, message)) return {};
        const QJsonValue recalibrate = param(params, 1, "recalibrate");
        if (!recalibrate.isUndefined() && !recalibrate.isBool()) return refuse(kInvalidParams, "expected bool value for recalibrate");
        // (the words of these two are the fake's own: the page says only that `guide` answers with an error)
        if (!equipment) return refuse(1, "all equipment must be connected first");
        if (settling() || guideAsked_) return refuse(1, "cannot guide: a guide or dither is still settling");
        if (recalibrate.toBool()) calibrated = false;
        settleSeconds_ = param(params, 0, "settle").toObject().value("time").toDouble();
        guideAsked_ = true;
        if (!timer_.isActive()) startCapture();
        return 0;
    }
    if (method == "dither") {
        const QJsonValue amount = param(params, 0, "amount"), raOnly = param(params, 1, "raOnly");
        if (!amount.isDouble()) return refuse(kInvalidParams, "expected dither amount param");
        if (!raOnly.isUndefined() && !raOnly.isBool()) return refuse(kInvalidParams, "expected dither raOnly param");
        if (!settleGiven(param(params, 2, "settle"), code, message)) return {};
        if (state_ != "Guiding") return refuse(1, "cannot dither: not guiding");
        if (settling() || guideAsked_) return refuse(1, "cannot dither: a guide or dither is still settling");
        const QPointF shift(amount.toDouble() / 2, raOnly.toBool() ? 0.0 : -amount.toDouble() / 4);
        lock_ = lock_.value_or(QPointF(320, 240)) + shift;
        send(ev("GuidingDithered", {{"dx", shift.x()}, {"dy", shift.y()}}));
        send(ev("LockPositionSet", at(*lock_)));
        settleSeconds_ = param(params, 2, "settle").toObject().value("time").toDouble();
        guideAsked_ = true;   // (the settle begins with the next frame)
        return 0;
    }
    return refuse(kMethodNotFound, "method not found");
}

void FakePhd2::failNext(const QString& method, int code, const QString& message) {
    failures_[method] = QJsonObject{{"code", code}, {"message", message}};
}

// ---------------------------------------------------------------- what it does

void FakePhd2::loseStar(const QString& status) {
    lost_ = true;
    lostStatus_ = status;
}

void FakePhd2::findStar() { lost_ = false; }

void FakePhd2::alert(const QString& msg, const QString& type) { send(ev("Alert", {{"Msg", msg}, {"Type", type}})); }

void FakePhd2::startCapture() {
    state_ = "Looping";
    loopFrame_ = 0;
    timer_.start(frameMs);
}

void FakePhd2::stopCapture(const QString& state) {
    const bool capturing = timer_.isActive() || state_ == "Paused";
    timer_.stop();
    if (state_ == "Guiding" || state_ == "LostLock" || (state_ == "Paused" && beforePause_ != "Looping")) send(ev("GuidingStopped"));
    if (settling() || guideAsked_) endSettle("guiding stopped");   // every accepted `guide` and `dither` gets its SettleDone
    if (capturing) send(ev("LoopingExposuresStopped"));
    state_ = state;
}

void FakePhd2::startGuiding() {
    state_ = "Guiding";
    frame_ = 0;
    send(ev("StartGuiding"));
}

void FakePhd2::beginSettle() {
    guideAsked_ = false;
    settleLeft_ = std::max(1, settleFrames);
    settleTotal_ = settleDropped_ = 0;
    send(ev("SettleBegin"));
}

void FakePhd2::endSettle(const QString& error) {
    guideAsked_ = false;
    settleLeft_ = -1;
    QJsonObject e = ev("SettleDone", {{"Status", error.isEmpty() ? 0 : 1}, {"TotalFrames", settleTotal_}, {"DroppedFrames", settleDropped_}});
    if (!error.isEmpty()) e.insert("Error", error);
    send(e);
}

void FakePhd2::tick() {
    if (timer_.interval() != frameMs) timer_.setInterval(frameMs);   // (changed by the test meanwhile)
    if (state_ == "Looping") {
        send(ev("LoopingExposures", {{"Frame", ++loopFrame_}}));
        if (!guideAsked_) return;
        // `guide`, a step a frame: a star picked, calibration if there is none, then guiding
        if (!star_) {
            star_ = true;
            if (!lock_) lock_ = QPointF(320, 240);
            send(ev("StarSelected", at(*lock_)));
            send(ev("LockPositionSet", at(*lock_)));
        } else if (!calibrated) {
            state_ = "Calibrating";
            calibrationLeft_ = 2;
            send(ev("StartCalibration", {{"Mount", kMount}}));
        } else {
            startGuiding();
        }
        return;
    }
    if (state_ == "Calibrating") {
        const int step = 3 - calibrationLeft_;
        send(ev("Calibrating", {{"Mount", kMount}, {"dir", "West"}, {"dist", 5.0 * step}, {"dx", 5.0 * step}, {"dy", 0.0},
                                   {"pos", QJsonArray{325.0, 240.0}}, {"step", step}, {"State", QString("West step %1").arg(step)}}));
        if (--calibrationLeft_ > 0) return;
        calibrated = true;
        send(ev("CalibrationComplete", {{"Mount", kMount}}));
        if (guideAsked_) startGuiding();
        else state_ = "Looping";
        return;
    }
    if (state_ != "Guiding" && state_ != "LostLock") return;
    if (guideAsked_) beginSettle();   // (also a `guide` while it guides already: only a new settle)
    ++frame_;
    const double seconds = frame_ * frameMs / 1000.0;
    const QPointF offset = offsets.empty() ? QPointF() : offsets[static_cast<std::size_t>(frame_ - 1) % offsets.size()];
    const double distance = std::hypot(offset.x(), offset.y());
    if (lost_) {
        state_ = "LostLock";
        send(ev("StarLost", {{"Frame", frame_}, {"Time", seconds}, {"StarMass", 0}, {"SNR", 2.5}, {"AvgDist", distance}, {"ErrorCode", 2},
                                {"Status", lostStatus_}}));
    } else {
        state_ = "Guiding";
        QJsonObject step = ev("GuideStep", {{"Frame", frame_}, {"Time", seconds}, {"Mount", kMount}, {"dx", offset.x()}, {"dy", offset.y()},
                                               {"RADistanceRaw", offset.x()}, {"DECDistanceRaw", offset.y()},
                                               {"RADistanceGuide", offset.x() * 0.7}, {"DECDistanceGuide", offset.y() * 0.7},
                                               {"StarMass", 51234}, {"SNR", snr}, {"HFD", 2.31}, {"AvgDist", distance}});
        // (a pulse's length and direction are there only when one was sent)
        if (offset.x() != 0) {
            step.insert("RADuration", static_cast<int>(std::lround(std::abs(offset.x()) * 100)));
            step.insert("RADirection", offset.x() > 0 ? "West" : "East");
        }
        if (offset.y() != 0) {
            step.insert("DECDuration", static_cast<int>(std::lround(std::abs(offset.y()) * 100)));
            step.insert("DECDirection", offset.y() > 0 ? "South" : "North");
        }
        send(step);
    }
    if (settleLeft_ < 0) return;
    ++settleTotal_;
    if (lost_) ++settleDropped_;
    const int steady = std::max(1, settleFrames) - settleLeft_;
    send(ev("Settling", {{"Distance", distance}, {"Time", steady * frameMs / 1000.0}, {"SettleTime", settleSeconds_}, {"StarLocked", !lost_}}));
    if (!lost_ && --settleLeft_ == 0) endSettle(settleError);
}

}  // namespace slopcap::test
