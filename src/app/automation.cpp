#include "app/automation.hpp"

#include "app/focus_controller.hpp"
#include "app/main_window.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/focuser.hpp"
#include "devices/mount.hpp"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <vector>

namespace slopcap::app {

namespace {

QJsonObject refused(const QString& why) { return {{"ok", false}, {"error", why}}; }

QString text(const QJsonValue& v) {
    if (v.isDouble()) return QString::number(v.toDouble(), 'g', 15);
    if (v.isBool()) return v.toBool() ? "1" : "0";
    return v.toString();
}

double number(const QJsonObject& o, const QString& key, double otherwise) {
    if (!o.contains(key)) return otherwise;
    bool ok = false;
    const double v = text(o[key]).toDouble(&ok);
    return ok ? v : otherwise;
}

double round1(double v) { return std::round(v * 10) / 10; }
double round3(double v) { return std::round(v * 1000) / 1000; }

}  // namespace

/// Something being waited for: answered once, by what it waited for or by stop(); its connections end with it.
struct AutomationOp {
    QPointer<Automation> a;
    quint64 id = 0;
    QObject* ctx = nullptr;   ///< (there while live(): used only then, and in connections that end with it)

    static AutomationOp begin(Automation* a, const Automation::Done& done) {
        AutomationOp op{a, ++a->ids_, new QObject(a)};
        op.ctx->setObjectName(QString::number(op.id));
        a->active_.insert(op.id, done);
        return op;
    }
    bool live() const { return a && a->active_.contains(id); }
    void finish(const QJsonObject& reply) const {
        if (!live()) return;
        const Automation::Done done = a->active_.take(id);
        ctx->deleteLater();
        done(reply);
    }
    void fail(const QString& why) const { finish(refused(why)); }
};
using Op = AutomationOp;

Automation::Automation(MainWindow& window, QObject* parent) : QObject(parent), w_(window) {}

// ================================================================ one thing at a time

void Automation::set(const QString& name, const QString& value, const Done& done) {
    if (name == "RecordFrames") {
        bool ok = false;
        const qulonglong frames = value.toULongLong(&ok);
        if (!ok || frames == 0) return done(refused("RecordFrames wants a number of frames"));
        return record(frames, 0, done);
    }
    auto& wheel = w_.filterWheel();
    if (name == "Filter" && wheel.ready()) {
        const Op op = Op::begin(this, done);
        auto there = [op, &wheel] { op.finish({{"ok", true}, {"filter", wheel.name(wheel.position())}, {"slot", wheel.position() + 1}}); };
        connect(&wheel, &devices::FilterWheel::arrived, op.ctx, there);
        connect(&wheel, &devices::FilterWheel::failed, op.ctx, [op](const QString& why) { op.fail("filter wheel: " + why); });
        QTimer::singleShot(60000, op.ctx, [op] { op.fail("the filter wheel did not arrive within 60 s"); });
        if (const QString why = w_.setNamed(name, value); !why.isEmpty()) return op.fail(why);
        if (!wheel.moving()) there();   // it was there already
        return;
    }
    if (name == "Focus") {
        auto& f = w_.focusControl().focuser();
        const Op op = Op::begin(this, done);
        connect(&f, &devices::Focuser::arrived, op.ctx, [op](int position) { op.finish({{"ok", true}, {"position", position}}); });
        connect(&f, &devices::Focuser::failed, op.ctx, [op](const QString& why) { op.fail("focuser: " + why); });
        QTimer::singleShot(300000, op.ctx, [op] { op.fail("the focuser did not arrive within 5 min"); });
        if (const QString why = w_.setNamed(name, value); !why.isEmpty()) return op.fail(why);
        if (!f.moving()) op.finish({{"ok", true}, {"position", f.position()}});
        return;
    }
    const QString why = w_.setNamed(name, value);
    if (!why.isEmpty()) return done(refused(why));
    QJsonObject r{{"ok", true}};
    if (name == "Roi" || name == "Bits") {
        const QJsonObject cam = w_.status()["camera"].toObject();
        r["roi"] = cam["roi"], r["bits"] = cam["bits"];
    }
    done(r);
}

void Automation::setAll(QList<QPair<QString, QString>> todo, const Done& done, QJsonObject sofar) {
    if (todo.isEmpty()) {
        sofar["ok"] = true;
        return done(sofar);
    }
    const QPair<QString, QString> first = todo.takeFirst();
    const QString name = first.first;
    set(name, first.second, [this, todo, sofar, done, name](const QJsonObject& reply) mutable {
        for (auto it = reply.begin(); it != reply.end(); ++it) sofar[it.key()] = it.value();
        if (!reply["ok"].toBool()) {   // the rest is not done
            sofar["at"] = name;
            return done(sofar);
        }
        setAll(todo, done, sofar);
    });
}

void Automation::record(quint64 frames, double seconds, const Done& done) {
    if (frames == 0 && seconds <= 0) return done(refused("record wants frames=N or seconds=S"));
    const Op op = Op::begin(this, done);
    connect(&w_, &MainWindow::recordingEnded, op.ctx, [op](const QJsonObject& what) {
        const bool saved = !what.contains("error") && what["frames"].toInteger() > 0;
        QJsonObject r{{"ok", saved}, {"recording", what}};
        if (!saved) r["error"] = what.contains("error") ? what["error"].toString() : QString("no frames were written");
        op.finish(r);
    });
    if (const QString why = w_.record(frames, seconds); !why.isEmpty()) op.fail(why);
}

void Automation::recordStop(const Done& done) {
    const QJsonObject before = w_.status();
    if (before["camera"].toObject()["remote"].toBool()) {   // the recording is the other SlopCap's
        const QString why = w_.setNamed("Record", "0");
        return done(why.isEmpty() ? QJsonObject{{"ok", true}} : refused(why));
    }
    if (before["state"].toString() != "recording") return done(refused("not recording"));
    const Op op = Op::begin(this, done);
    connect(&w_, &MainWindow::recordingEnded, op.ctx, [op](const QJsonObject& what) {
        QJsonObject r{{"ok", !what.contains("error")}, {"recording", what}};
        if (what.contains("error")) r["error"] = what["error"];
        op.finish(r);
    });
    if (const QString why = w_.setNamed("Record", "0"); !why.isEmpty()) op.fail(why);
}

void Automation::sweep(int range, int step, int frames, const Done& done) {
    auto& fc = w_.focusControl();
    const Op op = Op::begin(this, done);
    auto last = std::make_shared<QString>();   // what the sweep said it ended as
    auto heard = std::make_shared<QElapsedTimer>();   // ... and when it last said anything
    heard->start();
    connect(&fc, &FocusController::sweepProgress, op.ctx, [last, heard](const QString& t) {
        heard->start();
        if (t.startsWith("Sweep")) *last = t;
    });
    // a sweep that says nothing for two minutes (the camera delivers no frames) is stopped: the focuser goes back
    auto* watch = new QTimer(op.ctx);
    connect(watch, &QTimer::timeout, op.ctx, [heard, &fc] {
        if (heard->elapsed() > 120000 && fc.sweeping()) fc.stopSweep();
    });
    watch->start(5000);
    connect(&fc, &FocusController::sweepStateChanged, op.ctx, [op, last, &fc](bool running) {
        if (running || !op.live()) return;
        // the move to the best focus (or back, if it was stopped) follows: answered when the focuser is there
        auto* poll = new QTimer(op.ctx);
        connect(poll, &QTimer::timeout, op.ctx, [op, last, &fc] {
            const auto& f = fc.focuser();
            if (f.ready() && f.moving()) return;
            const bool complete = last->startsWith("Sweep complete");
            QJsonObject r{{"ok", complete}, {"position", f.position()}, {"message", *last}};
            if (!complete) r["error"] = last->isEmpty() ? QString("the sweep ended early") : *last;
            op.finish(r);
        });
        poll->start(100);
    });
    if (const QString why = w_.sweep(range, step, frames); !why.isEmpty()) op.fail(why);
}

void Automation::waitFor(const QStringList& devices, double seconds, const Done& done) {
    for (const QString& d : devices)
        if (d != "camera" && d != "wheel" && d != "focuser" && d != "mount") return done(refused("wait: no device '" + d + "' (camera, wheel, focuser, mount)"));
    const Op op = Op::begin(this, done);
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    auto* poll = new QTimer(op.ctx);
    auto check = [this, op, devices, seconds, clock] {
        QStringList missing;
        for (const QString& d : devices)
            if (!w_.deviceReady(d)) missing << d;
        if (missing.isEmpty()) op.finish({{"ok", true}});
        else if (static_cast<double>(clock->elapsed()) >= seconds * 1000) op.fail(QString("not connected after %1 s: %2").arg(seconds).arg(missing.join(", ")));
    };
    connect(poll, &QTimer::timeout, op.ctx, check);
    poll->start(100);
    check();
}

// ================================================================ measuring

void Automation::measure(int frames, int afterMs, const Done& done) {
    const Op op = Op::begin(this, done);
    w_.measureFrames(std::clamp(frames, 1, 50), afterMs, [op](const std::vector<MainWindow::Measured>& got) {
        if (!op.live()) return;
        if (got.empty()) return op.fail("no frames to measure (no camera, or it is not delivering)");
        // the middle one of each number over the frames: the seeing moves the limb about, a passing aircraft the peak
        auto middle = [](std::vector<double> v) {
            std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
            return v[v.size() / 2];
        };
        auto of = [&](auto get, bool discsOnly = false) {
            std::vector<double> v;
            for (const auto& g : got)
                if (!discsOnly || g.m.disc) v.push_back(get(g));
            return v;
        };
        const auto& last = got.back();
        double clipped = 0;
        for (const auto& g : got) clipped = std::max(clipped, g.m.clipped);
        QJsonObject r{{"ok", true},
                      {"frames", static_cast<int>(got.size())},
                      {"frame", QString("%1x%2").arg(last.m.width).arg(last.m.height)},
                      {"peak", round3(middle(of([](const auto& g) { return g.m.peak; })))},
                      {"max", round3(middle(of([](const auto& g) { return g.m.max; })))},
                      {"background", round3(middle(of([](const auto& g) { return g.m.background; })))},
                      {"clipped", std::round(clipped * 1e6) / 1e6},
                      {"target", last.m.target},
                      {"cut", last.m.cut}};
        if (!of([](const auto& g) { return g.m.cx; }, true).empty()) {
            const double cx = middle(of([](const auto& g) { return g.m.cx; }, true)), cy = middle(of([](const auto& g) { return g.m.cy; }, true));
            r["disc"] = QJsonObject{{"x", round1(cx)},
                                    {"y", round1(cy)},
                                    {"radius", round1(middle(of([](const auto& g) { return g.m.radius; }, true)))},
                                    {"lit", round3(middle(of([](const auto& g) { return g.m.lit; }, true)))},
                                    // from the middle of the frame: what centring brings to 0, 0
                                    {"dx", round1(cx - last.m.width / 2.0)},
                                    {"dy", round1(cy - last.m.height / 2.0)},
                                    {"sensorX", round1(last.roi.x + cx)},
                                    {"sensorY", round1(last.roi.y + cy)}};
        }
        op.finish(r);
    });
}

int Automation::exposureSettleMs() const {
    const double exposureMs = w_.controlValue("Exposure").value_or(0) / 1000.0;
    return static_cast<int>(std::clamp(3 * exposureMs + 150, 250.0, 20000.0));
}

void Automation::expose(const QJsonObject& request, const Done& done) {
    const double level = number(request, "level", number(request, "arg", 0.8));
    const QString control = request.contains("control") ? text(request["control"]) : QString("Exposure");
    if (level <= 0.02 || level >= 0.98) return done(refused("expose wants a level between 0.02 and 0.98 of full scale (0.8, say)"));
    const auto info = w_.controlInfo(control);
    if (!info) return done(refused(w_.deviceReady("camera") ? "this camera has no control '" + control + "'" : QString("no camera")));
    exposeStep(control, level, std::clamp(number(request, "tolerance", 0.03), 0.005, 0.3), 0, shown({{"running", "expose"}, {"control", control}}, done));
}

void Automation::exposeStep(const QString& control, double level, double tolerance, int iteration, const Done& done) {
    measure(3, exposureSettleMs(), [this, control, level, tolerance, iteration, done](const QJsonObject& m) {
        if (!m["ok"].toBool()) return done(m);
        const auto info = w_.controlInfo(control);
        const auto value = w_.controlValue(control);
        if (!info || !value) return done(refused("the camera went away"));
        const double peak = m["peak"].toDouble();
        const bool saturated = peak >= 0.985;
        if (!saturated && std::abs(peak - level) <= tolerance)
            return done({{"ok", true}, {"control", control}, {"value", *value}, {"peak", peak}, {"clipped", m["clipped"]}, {"iterations", iteration}});
        if (iteration >= 12) return done(refused(QString("the level did not settle: the peak is %1 at %2=%3").arg(peak).arg(control).arg(*value)));
        // In proportion; from a saturated frame the cut is anyone's guess (it underestimates), and from a black one
        // the rise: by a fixed factor then.
        double next = saturated ? *value * 0.4 : peak < 0.01 ? *value * 4 : *value * level / peak;
        if (info->step > 0) next = std::round(next / info->step) * info->step;
        next = std::clamp(next, info->min, info->max);
        if (next == *value)
            return done(refused(QString("%1 is at its limit (%2) and the peak is %3, not %4").arg(control).arg(*value).arg(peak).arg(level)));
        if (const QString why = w_.setNamed(control, QString::number(next, 'g', 12)); !why.isEmpty()) return done(refused(why));
        exposeStep(control, level, tolerance, iteration + 1, done);
    });
}

// ================================================================ centring

void Automation::centre(const QJsonObject& request, const Done& done) {
    QString by = request.contains("by") ? text(request["by"]) : request.contains("arg") ? text(request["arg"]) : QString("roi");
    const double tolerance = std::clamp(number(request, "tolerance", 8), 2.0, 500.0);
    if (by == "auto") {
        // the frame where it can move on the sensor (nothing else moves then); under a frame that is the whole
        // sensor, the mount where there is one that takes pulses
        const QJsonObject cam = w_.status()["camera"].toObject();
        const bool whole = cam["roi"].toString().section('+', 0, 0) == cam["sensor"].toString();
        by = whole && w_.mountDevice().ready() && w_.mountDevice().canPulse() ? "mount" : "roi";
    }
    if (by == "roi") return centreByRoi(tolerance, shown({{"running", "centre"}, {"by", "roi"}}, done));
    if (by == "mount")
        return centreByMount(tolerance, std::clamp(number(request, "seconds", 180), 10.0, 1800.0), shown({{"running", "centre"}, {"by", "mount"}}, done));
    done(refused("centre by=roi (move the frame on the sensor), by=mount (move the mount with guide pulses) or by=auto"));
}

void Automation::centreByRoi(double tolerance, const Done& done) {
    measure(2, 0, [this, tolerance, done](const QJsonObject& m) {
        if (!m["ok"].toBool()) return done(m);
        if (!m.contains("disc")) return done(refused("no disc found in the frame"));
        const QJsonObject disc = m["disc"].toObject();
        const double dx = disc["dx"].toDouble(), dy = disc["dy"].toDouble();
        if (std::hypot(dx, dy) <= tolerance) return done({{"ok", true}, {"moved", false}, {"dx", dx}, {"dy", dy}});
        const QJsonObject cam = w_.status()["camera"].toObject();
        static const QRegularExpression roiForm("^(\\d+)x(\\d+)\\+(\\d+)\\+(\\d+)$"), sensorForm("^(\\d+)x(\\d+)$");
        const auto roi = roiForm.match(cam["roi"].toString()), sensor = sensorForm.match(cam["sensor"].toString());
        if (!roi.hasMatch() || !sensor.hasMatch()) return done(refused("no camera"));
        const int w = roi.captured(1).toInt(), h = roi.captured(2).toInt(), sw = sensor.captured(1).toInt(), sh = sensor.captured(2).toInt();
        if (w >= sw && h >= sh)
            return done(refused("the frame is the whole sensor: there is nothing to move (centre by=mount, or set a smaller Roi first)"));
        const int x = std::clamp(static_cast<int>(std::lround(disc["sensorX"].toDouble() - w / 2.0)), 0, sw - w);
        const int y = std::clamp(static_cast<int>(std::lround(disc["sensorY"].toDouble() - h / 2.0)), 0, sh - h);
        if (const QString why = w_.setNamed("Roi", QString("%1x%2+%3+%4").arg(w).arg(h).arg(x).arg(y)); !why.isEmpty()) return done(refused(why));
        measure(2, 300, [this, tolerance, done](const QJsonObject& after) {
            if (!after["ok"].toBool()) return done(after);
            if (!after.contains("disc")) return done(refused("the disc was lost when the frame moved"));
            const QJsonObject d = after["disc"].toObject();
            QJsonObject r{{"ok", true}, {"moved", true}, {"dx", d["dx"]}, {"dy", d["dy"]}, {"roi", w_.status()["camera"].toObject()["roi"]}};
            // (the frame goes in steps of 8 across, and stops at the sensor's edge)
            if (std::hypot(d["dx"].toDouble(), d["dy"].toDouble()) > std::max(tolerance, 8.0)) {
                r["ok"] = false;
                r["error"] = QString("the disc is too near the sensor's edge for the frame to follow: still %1, %2 px off (centre by=mount)")
                                 .arg(d["dx"].toDouble())
                                 .arg(d["dy"].toDouble());
            }
            done(r);
        });
    });
}

struct Automation::MountCentre {
    double tolerance = 8, maxMs = 180000;
    QElapsedTimer clock;
    int iteration = 0, calibrations = 0, pulseMs = 1500;
    double lastError = -1;
    bool lastFull = false;   ///< the last correction was the whole of what was asked (not cut to the longest pulse)
    Done done;
};

void Automation::centreByMount(double tolerance, double seconds, const Done& done) {
    auto& mount = w_.mountDevice();
    if (!mount.ready()) return done(refused("no mount (SlopCap's own connection to it: --mount, or the Mount page)"));
    if (!mount.canPulse()) return done(refused("this mount takes no guide pulses"));
    if (mount.slewing()) return done(refused("the mount is slewing"));
    auto st = std::make_shared<MountCentre>();
    st->tolerance = tolerance, st->maxMs = seconds * 1000;
    st->clock.start();
    st->done = done;
    mountCorrect(st);
}

void Automation::mountLocate(const std::shared_ptr<MountCentre>& st, const std::function<void(QPointF, QPointF)>& then) {
    measure(2, exposureSettleMs(), [st, then](const QJsonObject& m) {
        if (!m["ok"].toBool()) return st->done(m);
        if (!m.contains("disc")) return st->done(refused("no disc found in the frame"));
        const QJsonObject d = m["disc"].toObject();
        const QPointF at(d["sensorX"].toDouble(), d["sensorY"].toDouble());
        then(at, at - QPointF(d["dx"].toDouble(), d["dy"].toDouble()));   // (the frame's middle, on the sensor)
    });
}

void Automation::pulseAndWait(int eastMs, int northMs, const Done& then) {
    auto& mount = w_.mountDevice();
    const bool east = std::abs(eastMs) >= 20, north = std::abs(northMs) >= 20;
    if (!east && !north) return then({{"ok", true}});
    const Op op = Op::begin(this, then);
    connect(&mount, &devices::Mount::pulseDone, op.ctx, [op] {
        if (!op.live()) return;
        QTimer::singleShot(500, op.ctx, [op] { op.finish({{"ok", true}}); });   // (the mount settles)
    });
    connect(&mount, &devices::Mount::failed, op.ctx, [op](const QString& why) { op.fail("mount: " + why); });
    QTimer::singleShot(std::max(std::abs(eastMs), std::abs(northMs)) + 8000, op.ctx, [op] { op.fail("the mount did not finish its guide pulse"); });
    using D = devices::Mount::Direction;
    if (east) mount.pulse(eastMs > 0 ? D::East : D::West, std::abs(eastMs));
    if (north) mount.pulse(northMs > 0 ? D::North : D::South, std::abs(northMs));
}

void Automation::mountCalibrate(const std::shared_ptr<MountCentre>& st, QPointF from) {
    const int t = st->pulseMs;
    pulseAndWait(t, 0, [this, st, from, t](const QJsonObject& r) {
        if (!r["ok"].toBool()) return st->done(r);
        mountLocate(st, [this, st, from, t](QPointF afterEast, QPointF) {
            pulseAndWait(0, t, [this, st, from, afterEast, t](const QJsonObject& r2) {
                if (!r2["ok"].toBool()) return st->done(r2);
                mountLocate(st, [this, st, from, afterEast, t](QPointF afterNorth, QPointF) {
                    const QPointF e = afterEast - from, n = afterNorth - afterEast;
                    const double le = std::hypot(e.x(), e.y()), ln = std::hypot(n.x(), n.y());
                    if (le < 3 || ln < 3) {   // too little to tell a direction from the seeing: longer pulses
                        if (++st->calibrations >= 3)
                            return st->done(refused(QString("the picture does not move with the mount's guide pulses (%1 and %2 px for %3 ms east and north)")
                                                        .arg(round1(le))
                                                        .arg(round1(ln))
                                                        .arg(t)));
                        st->pulseMs *= 3;
                        return mountCalibrate(st, afterNorth);
                    }
                    if (std::abs(e.x() * n.x() + e.y() * n.y()) / (le * ln) > 0.6)
                        return st->done(refused("east and north pulses move the picture the same way: one of the mount's axes is not answering"));
                    calibration_ = {true, e / t, n / t};
                    qInfo().noquote() << QString("centre: the picture moves %1, %2 px/s for an east pulse and %3, %4 px/s for a north one")
                                             .arg(round1(e.x() / t * 1000))
                                             .arg(round1(e.y() / t * 1000))
                                             .arg(round1(n.x() / t * 1000))
                                             .arg(round1(n.y() / t * 1000));
                    st->lastError = -1;
                    mountCorrect(st);
                });
            });
        });
    });
}

void Automation::mountCorrect(const std::shared_ptr<MountCentre>& st) {
    mountLocate(st, [this, st](QPointF at, QPointF target) {
        const QPointF off = target - at;
        const double error = std::hypot(off.x(), off.y());
        const double took = static_cast<double>(st->clock.elapsed()) / 1000;
        if (error <= st->tolerance)
            return st->done({{"ok", true}, {"dx", round1(-off.x())}, {"dy", round1(-off.y())}, {"pulses", st->iteration}, {"seconds", round1(took)}});
        auto still = [&] { return QString("still %1, %2 px off").arg(round1(-off.x())).arg(round1(-off.y())); };
        if (static_cast<double>(st->clock.elapsed()) > st->maxMs) return st->done(refused(QString("not centred after %1 s: %2").arg(round1(took)).arg(still())));
        if (!calibration_.valid) return mountCalibrate(st, at);
        if (st->lastError >= 0 && st->lastFull && error > 0.7 * st->lastError) {
            // a whole correction that did not bring it in: what was learnt about the mount no longer holds (the other
            // side of the pier, a camera turned): learnt again, once
            calibration_.valid = false;
            if (++st->calibrations >= 3) return st->done(refused("the mount's pulses are not bringing the disc in: " + still()));
            return mountCalibrate(st, at);
        }
        if (++st->iteration > 25) return st->done(refused("not centred after 25 corrections: " + still()));
        const QPointF e = calibration_.east, n = calibration_.north;
        const double det = e.x() * n.y() - n.x() * e.y();
        if (std::abs(det) < 1e-12) {
            calibration_.valid = false;
            return mountCalibrate(st, at);
        }
        double east = (off.x() * n.y() - n.x() * off.y()) / det, north = (e.x() * off.y() - e.y() * off.x()) / det;
        constexpr double kLongest = 10000;   // ms: the picture is looked at again at least this often
        st->lastFull = std::abs(east) <= kLongest && std::abs(north) <= kLongest;
        east = std::clamp(east, -kLongest, kLongest), north = std::clamp(north, -kLongest, kLongest);
        st->lastError = error;
        pulseAndWait(static_cast<int>(std::lround(east)), static_cast<int>(std::lround(north)), [this, st](const QJsonObject& r) {
            if (!r["ok"].toBool()) return st->done(r);
            mountCorrect(st);
        });
    });
}

// ================================================================ a sequence

struct Automation::Sequence {
    struct Filter {
        QString name;
        quint64 frames = 0;
    };
    QList<Filter> filters;
    double level = 0.8;
    bool sweepOn = true;
    int range = 150, step = 15, frames = 30;
    QString centre = "auto";
    int at = 0;       ///< which filter
    int stage = 0;    ///< which step of it
    QJsonArray results;
    QJsonObject current;
    Done done;
};

void Automation::sequence(const QJsonObject& request, const Done& done) {
    if (progress_.value("running").toString() == "sequence") return done(refused("a sequence is already running (stop it first)"));
    auto sq = std::make_shared<Sequence>();
    const QString spec = request.contains("filters") ? text(request["filters"]) : text(request["arg"]);
    quint64 total = 0;
    for (const QString& part : spec.split(',', Qt::SkipEmptyParts)) {
        bool ok = false;
        const quint64 frames = part.section(':', 1).toULongLong(&ok);
        if (!ok || frames == 0 || part.section(':', 0, 0).trimmed().isEmpty())
            return done(refused("sequence wants FILTER:FRAMES,... (L:10000,R:3334,G:3334,B:3334), not '" + part + "'"));
        sq->filters.append({part.section(':', 0, 0).trimmed(), frames});
        total += frames;
    }
    if (sq->filters.isEmpty()) return done(refused("sequence wants FILTER:FRAMES,... (L:10000,R:3334,G:3334,B:3334)"));
    sq->level = number(request, "level", 0.8);
    if (sq->level != 0 && (sq->level <= 0.02 || sq->level >= 0.98)) return done(refused("level is between 0.02 and 0.98 of full scale (0: leave the exposure)"));
    const QString sweepSpec = request.contains("sweep") ? text(request["sweep"]) : QString("150/15/30");
    sq->sweepOn = sweepSpec != "off" && sweepSpec != "0";
    if (sq->sweepOn) {
        sq->range = sweepSpec.section('/', 0, 0).toInt(), sq->step = sweepSpec.section('/', 1, 1).toInt(), sq->frames = sweepSpec.section('/', 2, 2).toInt();
        if (sq->range <= 0 || sq->step <= 0 || sq->frames <= 0) return done(refused("sweep is RANGE/STEP/FRAMES (150/15/30) or off"));
    }
    sq->centre = request.contains("centre") ? text(request["centre"]) : request.contains("center") ? text(request["center"]) : QString("auto");
    if (sq->centre != "auto" && sq->centre != "roi" && sq->centre != "mount" && sq->centre != "off") return done(refused("centre is roi, mount or off"));

    // everything it needs, before anything moves
    const QJsonObject status = w_.status();
    const QJsonObject cam = status["camera"].toObject();
    if (cam.isEmpty()) return done(refused("no camera"));
    if (cam["remote"].toBool()) return done(refused("a sequence runs on the SlopCap that has the camera"));
    if (status["state"].toString() == "recording") return done(refused("not while recording"));
    if (!w_.filterWheel().ready() && sq->filters.size() > 1) return done(refused("no filter wheel, and more than one filter asked for"));
    if (w_.filterWheel().ready())
        for (const auto& f : sq->filters) {
            bool isNumber = false;
            const int slot = f.name.toInt(&isNumber);
            if (w_.filterWheel().slotNamed(f.name) < 0 && !(isNumber && slot >= 1 && slot <= w_.filterWheel().slotCount()))
                return done(refused(QString("the wheel has no filter '%1' (it has %2)").arg(f.name, w_.filterWheel().names().join(", "))));
        }
    if (sq->sweepOn && !w_.deviceReady("focuser")) return done(refused("no focuser (sweep=off to record without focusing)"));
    if (sq->centre == "mount" && !w_.deviceReady("mount")) return done(refused("no mount (centre=roi or centre=off)"));
    if (sq->centre == "auto") {   // the frame follows the disc where it can; a frame that is the whole sensor stays
        const QString roi = cam["roi"].toString().section('+', 0, 0);
        sq->centre = roi == cam["sensor"].toString() ? "off" : "roi";
    }
    const double needGB = static_cast<double>(total) * cam["frameBytes"].toDouble() / 1e9;
    const double freeGB = status["freeGB"].toDouble(), reserve = std::max(0.0, number(request, "reserve", 10));
    if (needGB + reserve > freeGB)
        return done(refused(QString("not enough disk: %1 frames need %2 GB, and %3 GB are free (%4 GB are left alone: reserve=)")
                                .arg(total)
                                .arg(round1(needGB))
                                .arg(round1(freeGB))
                                .arg(round1(reserve))));
    qInfo().noquote() << "sequence:" << spec << "· level" << sq->level << "· sweep" << (sq->sweepOn ? sweepSpec : QString("off")) << "· centre" << sq->centre
                      << QString("· %1 GB of %2 free").arg(round1(needGB)).arg(round1(freeGB));
    sq->done = [this, done](const QJsonObject& r) {
        setProgress({});
        done(r);
    };
    sequenceStep(sq);
}

void Automation::sequenceStep(const std::shared_ptr<Sequence>& sq) {
    if (sq->at >= sq->filters.size()) return sq->done({{"ok", true}, {"filters", sq->results}});
    const auto& f = sq->filters[sq->at];
    // filter, centre, expose, sweep, expose (focus sharpens the limb), centre, record
    static const char* const kStages[] = {"filter", "centre", "expose", "sweep", "expose", "centre", "record"};
    const int stage = sq->stage;
    if (stage == 0) sq->current = QJsonObject{{"filter", f.name}};
    if (stage >= 7) {
        sq->results.append(sq->current);
        ++sq->at, sq->stage = 0;
        return sequenceStep(sq);
    }
    const QString what = kStages[stage];
    setProgress(QJsonObject{{"running", "sequence"}, {"filter", f.name}, {"step", what}, {"done", sq->at}, {"of", static_cast<int>(sq->filters.size())}});
    auto next = [this, sq, what, name = f.name](const QJsonObject& r) {
        if (!r["ok"].toBool()) {
            QJsonObject failed = r;
            failed["at"] = name + ": " + what;
            if (!sq->current.isEmpty()) sq->results.append(sq->current);
            failed["filters"] = sq->results;
            return sq->done(failed);
        }
        if (what == "expose") sq->current["exposure"] = r["value"], sq->current["peak"] = r["peak"];
        if (what == "sweep") sq->current["focus"] = r["position"];
        if (what == "centre" && r.contains("dx")) sq->current["dx"] = r["dx"], sq->current["dy"] = r["dy"];
        if (what == "record") sq->current["recording"] = r["recording"];
        ++sq->stage;
        sequenceStep(sq);
    };
    const QJsonObject skipped{{"ok", true}};
    if (what == "filter") return set("Filter", f.name, next);
    if (what == "centre") return sq->centre == "off" ? next(skipped) : centre({{"by", sq->centre}}, next);
    if (what == "expose") return sq->level == 0 ? next(skipped) : expose({{"level", sq->level}}, next);
    if (what == "sweep") return sq->sweepOn ? sweep(sq->range, sq->step, sq->frames, next) : next(skipped);
    record(f.frames, 0, next);
}

// ================================================================ stopping

void Automation::stop() {
    // what waits is answered first, so that nothing built from it goes on to its next step...
    const QList<quint64> waiting = active_.keys();
    for (const quint64 id : waiting)
        if (const auto it = active_.find(id); it != active_.end()) {
            const Done done = *it;
            active_.erase(it);
            for (QObject* ctx : findChildren<QObject*>(QString::number(id), Qt::FindDirectChildrenOnly)) ctx->deleteLater();
            done(refused("stopped"));
        }
    setProgress({});
    // ... then the things themselves
    if (w_.focusControl().sweeping()) w_.focusControl().stopSweep();
    if (w_.status()["state"].toString() == "recording") w_.setNamed("Record", "0");
}

QJsonObject Automation::progress() const { return progress_; }

void Automation::setProgress(const QJsonObject& p) {
    if (p == progress_) return;
    progress_ = p;
    emit changed();
}

Automation::Done Automation::shown(const QJsonObject& what, const Done& done) {
    if (!progress_.isEmpty()) return done;
    setProgress(what);
    return [this, what, done](const QJsonObject& r) {
        if (progress_ == what) setProgress({});
        done(r);
    };
}

QString Automation::describe() const {
    const QString what = progress_.value("running").toString();
    if (what == "expose") return "Setting the exposure";
    if (what == "centre") return progress_.value("by").toString() == "mount" ? "Centring the target with the mount" : "Centring the frame on the target";
    if (what == "sequence") {
        const QString step = progress_.value("step").toString();
        const QString doing = step == "filter"   ? "turning the wheel"
                              : step == "centre" ? "centring"
                              : step == "expose" ? "setting the exposure"
                              : step == "sweep"  ? "focusing"
                              : step == "record" ? "recording"
                                                 : step;
        return QString("Sequence · %1 (%2 of %3) · %4")
            .arg(progress_.value("filter").toString())
            .arg(progress_.value("done").toInt() + 1)
            .arg(progress_.value("of").toInt())
            .arg(doing);
    }
    return what;
}

}  // namespace slopcap::app
