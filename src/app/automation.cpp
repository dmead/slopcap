#include "app/automation.hpp"

#include "app/focus_controller.hpp"
#include "app/main_window.hpp"
#include "app/seeing.hpp"
#include "app/settings.hpp"
#include "app/sky.hpp"
#include "analysis/align.hpp"
#include "analysis/ephemeris.hpp"
#include "analysis/framing.hpp"
#include "analysis/mosaic.hpp"
#include "analysis/sidecar.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/focuser.hpp"
#include "devices/mount.hpp"

#include <QDateTime>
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

/// The hold, as it goes.
struct Automation::Hold {
    bool on = false;
    QString want = "auto";   ///< as it was asked for
    QString by;              ///< what the last correction moved: "roi" or "mount"
    double tolerance = 0;    ///< pixels; 0: by the frame's size
    QTimer timer;
    bool looking = false;    ///< a look (and its correction) is under way
    QString state;
    double dx = 0, dy = 0;   ///< where the target was at the last look, from the middle
    bool seen = false;
    int corrections = 0, lost = 0, worse = 0;
    double lastError = -1;
    int northSign = 0, northOpposed = 0;   ///< declination: which way it was last moved, and how often the other was wanted
};

Automation::Automation(MainWindow& window, QObject* parent) : QObject(parent), w_(window), hold_(std::make_unique<Hold>()) {
    connect(&hold_->timer, &QTimer::timeout, this, &Automation::holdLook);
    followTimer_ = new QTimer(this);
    connect(followTimer_, &QTimer::timeout, this, &Automation::followNow);
}

Automation::~Automation() = default;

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
        if (d != "camera" && d != "second" && d != "wheel" && d != "focuser" && d != "mount")
            return done(refused("wait: no device '" + d + "' (camera, second, wheel, focuser, mount)"));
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
        // Where the target is, for what keeps it in the middle: the centre of its disc where the limb fits a circle
        // (a crescent's is the whole Moon's), else the middle of its lit part: a ringed planet's outline is no
        // circle, and its middle is its centre all the same.
        {
            bool discs = false;
            for (const auto& g : got) discs = discs || g.m.disc;
            std::vector<double> xs, ys;
            for (const auto& g : got)
                if (discs ? g.m.disc : g.m.target) {
                    xs.push_back(discs ? g.m.cx : (g.m.x0 + g.m.x1) / 2.0);
                    ys.push_back(discs ? g.m.cy : (g.m.y0 + g.m.y1) / 2.0);
                }
            if (!xs.empty()) {
                const double x = middle(xs), y = middle(ys);
                r["centre"] = QJsonObject{{"x", round1(x)},
                                          {"y", round1(y)},
                                          {"dx", round1(x - last.m.width / 2.0)},
                                          {"dy", round1(y - last.m.height / 2.0)},
                                          {"sensorX", round1(last.roi.x + x)},
                                          {"sensorY", round1(last.roi.y + y)},
                                          {"from", discs ? "limb" : "lit part"}};
            }
        }
        op.finish(r);
    });
}

int Automation::exposureSettleMs() const {
    const double exposureMs = w_.controlValue("Exposure").value_or(0) / 1000.0;
    return static_cast<int>(std::clamp(3 * exposureMs + 150, 250.0, 20000.0));
}

/// Setting the exposure (or another control) for a level, step by step.
struct Automation::Exposing {
    QString control;
    double level = 0.8, tolerance = 0.03;
    bool isExposure = true;
    double start = 0;            ///< the value before: put back if this fails above it with nothing better found
    double ceiling = 0;          ///< never above this: 2 s of exposure unless asked for (max=), or what it was already
    int iteration = 0;
    double lastValue = 0, lastPeak = -1;   ///< the measurement before (-1: none)
    bool changed = false;        ///< the picture was seen to follow the last step: the next measurement counts
    int deaf = 0;                ///< steps in a row the picture did not follow
    double bestValue = 0, bestPeak = -1;   ///< the measurement nearest the level so far (-1: none worth having)
    Done done;
};

void Automation::expose(const QJsonObject& request, const Done& done) {
    const double level = number(request, "level", number(request, "arg", 0.8));
    const QString control = request.contains("control") ? text(request["control"]) : QString("Exposure");
    if (level <= 0.02 || level >= 0.98) return done(refused("expose wants a level between 0.02 and 0.98 of full scale (0.8, say)"));
    const auto info = w_.controlInfo(control);
    if (!info) return done(refused(w_.deviceReady("camera") ? "this camera has no control '" + control + "'" : QString("no camera")));
    auto e = std::make_shared<Exposing>();
    e->control = control, e->level = level;
    e->tolerance = std::clamp(number(request, "tolerance", 0.03), 0.005, 0.3);
    e->isExposure = control == "Exposure";
    e->start = w_.controlValue(control).value_or(info->min);
    e->ceiling = e->isExposure ? std::min(info->max, std::max(e->start, number(request, "max", 2e6))) : info->max;
    e->done = shown({{"running", "expose"}, {"control", control}}, done);
    exposeStep(e);
}

// Frames come late, and not always by the same: a QHY533M's were up to 2 s old (2026-12-22), and nothing in them says
// what they were exposed with. A measurement counts once the picture was seen to follow the last step, or, where that
// can't be told (a small step, one from a saturated frame to another), once even late frames have come.
void Automation::exposeStep(const std::shared_ptr<Exposing>& e) {
    measure(3, w_.msSincePictureChange() < exposureSettleMs() ? exposureSettleMs() : 100, [this, e](const QJsonObject& m) {
        constexpr double kFull = 0.985;   // a peak from here on: saturated
        const QString& control = e->control;
        const double level = e->level, tolerance = e->tolerance;
        const int iteration = e->iteration;
        // A failure leaves the best exposure there was; without one, none far above the one before: at 28 s a camera
        // looks dead (2026-12-20).
        const Done done = [this, e](const QJsonObject& r) {
            if (r["ok"].toBool()) return e->done(r);
            QJsonObject failed = r;
            const double now = w_.controlValue(e->control).value_or(0);
            if (e->bestPeak > 0) {
                if (now != e->bestValue) w_.setNamed(e->control, QString::number(e->bestValue, 'g', 12));
                failed["control"] = e->control, failed["value"] = e->bestValue, failed["peak"] = e->bestPeak;
            } else if (e->isExposure && now > e->start) {
                w_.setNamed(e->control, QString::number(e->start, 'g', 12));
            }
            e->done(failed);
        };
        if (!m["ok"].toBool()) return done(m);
        const auto info = w_.controlInfo(control);
        const auto value = w_.controlValue(control);
        if (!info || !value) return done(refused("the camera went away"));
        const double peak = m["peak"].toDouble();
        const bool saturated = peak >= kFull, wasSaturated = e->lastPeak >= kFull;
        const double exposureMs = (e->isExposure ? std::max(*value, e->lastValue) : w_.controlValue("Exposure").value_or(0)) / 1000;
        const double lateMs = 3000 + 3 * exposureMs, deafMs = 2 * lateMs, since = w_.msSincePictureChange();
        if (!e->changed && since < deafMs) {
            // how far the picture was to go, and how far it went that way (in proportion to the exposure, as logarithms)
            const double ratio = e->isExposure && e->lastPeak > 0 ? std::log(*value / e->lastValue) : 0, asked = std::abs(ratio);
            const double got = e->lastPeak > 0 && peak > 0 ? std::log(peak / e->lastPeak) * (ratio < 0 ? -1 : 1) : 0;
            if (asked > std::log(1.2) && (got > 0.5 * asked || (wasSaturated && peak < 0.93))) {
                e->changed = true;   // (some of these frames may still have been from before, or half and half)
                return exposeStep(e);
            }
            // No sign of it although there should be one: longer still. (From saturated to saturated there is none.)
            const bool missing = asked > std::log(1.5) && !saturated && got < 0.2 * asked;
            if (since < lateMs || missing) return exposeStep(e);
        }
        // A camera that ignores the exposure, or nothing lit in the frame: the exposure is another and the peak is not.
        // Stepping on in proportion multiplies the same factor in each time (42 ms, 1.1 s, 28 s).
        if (e->isExposure && e->lastPeak > 0 && peak > 0 && !(saturated && wasSaturated)) {
            const double asked = std::abs(std::log(*value / e->lastValue)), got = std::abs(std::log(peak / e->lastPeak));
            if (asked <= std::log(1.5) || got >= 0.2 * asked) e->deaf = 0;
            else if (++e->deaf >= 3)
                return done(refused(QString("the picture does not follow the exposure (the peak stays at %1): is the target in the frame?").arg(peak)));
        }
        qInfo().noquote() << "automation:" << control << *value << "gives a peak of" << peak << QString("(%1 s after the change)").arg(since / 1000, 0, 'f', 1);
        if (!saturated && peak > 0.1 && (e->bestPeak < 0 || std::abs(std::log(peak / level)) < std::abs(std::log(e->bestPeak / level))))
            e->bestValue = *value, e->bestPeak = peak;
        if (!saturated && std::abs(peak - level) <= tolerance)
            return done({{"ok", true}, {"control", control}, {"value", *value}, {"peak", peak}, {"clipped", m["clipped"]}, {"iterations", iteration}});
        if (iteration >= 12) return done(refused(QString("the level did not settle: the peak is %1 at %2=%3").arg(peak).arg(control).arg(*value)));
        // In proportion; from a saturated frame the cut is anyone's guess (it underestimates), and from a black one
        // the rise: by a fixed factor then. The cut is a deep one: a frame that is no longer saturated tells at once
        // that it is a new one, another saturated one has to be waited for.
        double next = saturated ? *value * 0.25 : peak < 0.01 ? *value * 4 : *value * std::min(level / peak, e->isExposure ? 8.0 : 1e9);
        if (info->step > 0) next = std::round(next / info->step) * info->step;
        next = std::clamp(next, info->min, e->ceiling);
        if (next == *value)
            return done(refused(QString("%1 is at its limit (%2) and the peak is %3, not %4").arg(control).arg(*value).arg(peak).arg(level)));
        if (const QString why = w_.setNamed(control, QString::number(next, 'g', 12)); !why.isEmpty()) return done(refused(why));
        e->lastValue = *value, e->lastPeak = peak;
        e->changed = false;
        ++e->iteration;
        exposeStep(e);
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
        if (!m.contains("centre")) return done(refused("no target found in the frame"));
        const QJsonObject disc = m["centre"].toObject();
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
            if (!after.contains("centre")) return done(refused("the target was lost when the frame moved"));
            const QJsonObject d = after["centre"].toObject();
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
        if (!m.contains("centre")) return st->done(refused("no target found in the frame"));
        const QJsonObject d = m["centre"].toObject();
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
                    const bool sameWay = std::abs(e.x() * n.x() + e.y() * n.y()) > 0.6 * le * ln;
                    const QString moved = QString("%1, %2 px for %3 ms east and %4, %5 px for as long north")
                                              .arg(round1(e.x()))
                                              .arg(round1(e.y()))
                                              .arg(t)
                                              .arg(round1(n.x()))
                                              .arg(round1(n.y()));
                    qInfo().noquote() << "centre: the picture moved" << moved;
                    // Too little to tell a direction from the seeing: longer pulses. (2026-12-22: 1.5 s at 0.25x is
                    // some 4 px of a whole Moon, and the seeing made that "the same way" twice.) At the longest, 3 px do.
                    constexpr int kLongestTry = 12000;
                    if (t < kLongestTry && (std::min(le, ln) < 10 || sameWay)) {
                        st->pulseMs = std::min(kLongestTry, 4 * t);
                        return mountCalibrate(st, afterNorth);
                    }
                    if (le < 3 || ln < 3) return st->done(refused("the picture does not move with the mount's guide pulses (" + moved + ")"));
                    if (sameWay)
                        return st->done(refused("east and north pulses move the picture the same way: one of the mount's axes is not answering (" + moved + ")"));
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

// ================================================================ the mount: to a body, and with it

namespace {

double jdNow() { return analysis::julianDate(std::chrono::system_clock::now()); }

bool hasRate(const devices::Mount& mount, mounts::TrackRate r) {
    const auto rates = mount.trackRates();
    return std::find(rates.begin(), rates.end(), r) != rates.end();
}

}  // namespace

void Automation::goTo(const QJsonObject& request, const Done& done) {
    auto& mount = w_.mountDevice();
    if (!mount.ready()) return done(refused("no mount"));
    if (mount.parked() == true) return done(refused("the mount is parked: unpark it first"));
    if (mount.slewing()) return done(refused("the mount is slewing"));
    const double jd = jdNow();
    const Settings& site = w_.settings();
    QString name = request.contains("arg") ? text(request["arg"]).trimmed() : QString();
    double ra = 0, dec = 0;
    std::optional<double> altitude;
    if (!name.isEmpty()) {
        const auto p = sky::place(name, jd, site.latitude, site.longitude);
        if (!p) return done(refused(QString("no body '%1' (%2)").arg(name, sky::bodies().join(", "))));
        name = p->name;
        if (name == "Sun" && text(request["sun"]).compare("yes", Qt::CaseInsensitive) != 0)
            return done(refused("the Sun only with a solar filter over the whole aperture: goto Sun sun=yes says that it is on"));
        ra = p->ra, dec = p->dec, altitude = p->altitude;
    } else if (request.contains("ra") && request.contains("dec")) {
        ra = number(request, "ra", -1), dec = number(request, "dec", 999);
        if (ra < 0 || ra >= 24 || dec < -90 || dec > 90) return done(refused("goto wants ra= in hours (0 to 24) and dec= in degrees (-90 to 90), of date"));
        if (site.latitude && site.longitude) altitude = analysis::altitudeDeg(ra, dec, jd, *site.latitude, *site.longitude);
    } else {
        return done(refused(QString("goto NAME (%1), or goto ra=HOURS dec=DEGREES").arg(sky::bodies().join(", "))));
    }
    const QString to = name.isEmpty() ? QString("RA %1 Dec %2").arg(sky::raText(ra), sky::decText(dec)) : name;
    if (altitude && *altitude < 0) return done(refused(QString("%1 is %2 degrees below the horizon").arg(to).arg(round1(-*altitude))));
    followOff();   // (another body's motion is not this one's)
    const Op op = Op::begin(this, shown({{"running", "goto"}, {"to", to}}, done));
    auto started = std::make_shared<bool>(false);
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    auto there = [this, op, name, to, ra, dec, altitude, clock, &mount] {
        if (!op.live()) return;
        // the rate for what it is, where the mount has rates to choose from
        if (!name.isEmpty()) {
            const auto want = name == "Moon" ? mounts::TrackRate::Lunar : name == "Sun" ? mounts::TrackRate::Solar : mounts::TrackRate::Sidereal;
            if (mount.trackRates().size() > 1 && hasRate(mount, want) && mount.trackRate() != want) mount.setTrackRate(want);
            lastBody_ = name;
        }
        QJsonObject r{{"ok", true}, {"to", to}, {"ra", std::round(ra * 1e5) / 1e5}, {"dec", std::round(dec * 1e4) / 1e4}, {"seconds", round1(static_cast<double>(clock->elapsed()) / 1000)}};
        if (altitude) r["altitude"] = round1(*altitude);
        op.finish(r);
    };
    connect(&mount, &devices::Mount::failed, op.ctx, [op](const QString& why) { op.fail("mount: " + why); });
    // (a slew too short to be seen as one counts when the mount says it is there)
    auto* poll = new QTimer(op.ctx);
    connect(poll, &QTimer::timeout, op.ctx, [op, started, clock, there, ra, dec, &mount] {
        if (!mount.ready()) return op.fail("the mount went away");
        if (mount.slewing()) {
            *started = true;
            return;
        }
        const bool near = mount.hasCoords() && analysis::separationDeg(mount.ra(), mount.dec(), ra, dec) < 0.05;
        if (*started || (clock->elapsed() > 1500 && near)) return there();
        if (clock->elapsed() > 15000) op.fail("the mount did not start to slew");
    });
    poll->start(200);
    QTimer::singleShot(600000, op.ctx, [op] { op.fail("the mount did not arrive within 10 min"); });
    qInfo().noquote() << "goto:" << to << "· RA" << sky::raText(ra) << "Dec" << sky::decText(dec)
                      << (altitude ? QString("· %1 degrees up").arg(round1(*altitude)) : QString("· site unknown: the horizon is not checked"));
    mount.goTo(ra, dec);
}

void Automation::sync(const QJsonObject& request, const Done& done) {
    auto& mount = w_.mountDevice();
    if (!mount.ready()) return done(refused("no mount"));
    if (!mount.canSync()) return done(refused("this mount's driver has no sync"));
    if (mount.slewing()) return done(refused("the mount is slewing"));
    const QString name = request.contains("arg") ? text(request["arg"]).trimmed() : QString();
    const Settings& site = w_.settings();
    if (const auto p = sky::place(name, jdNow(), site.latitude, site.longitude)) {
        mount.sync(p->ra, p->dec);
        lastBody_ = p->name;
        return done({{"ok", true}, {"body", p->name}, {"ra", std::round(p->ra * 1e5) / 1e5}, {"dec", std::round(p->dec * 1e4) / 1e4}});
    }
    // a place given by its numbers (a star picked on the Sky page): of date, as the mount has them
    if (request.contains("ra") && request.contains("dec")) {
        const double ra = number(request, "ra", -1), dec = number(request, "dec", 999);
        if (ra < 0 || ra >= 24 || dec < -90 || dec > 90) return done(refused("sync wants ra= in hours (0 to 24) and dec= in degrees (-90 to 90), of date"));
        mount.sync(ra, dec);
        lastBody_.clear();   // (no body's own motion to follow)
        const QString what = name.isEmpty() ? QString("RA %1 Dec %2").arg(sky::raText(ra), sky::decText(dec)) : name;
        return done({{"ok", true}, {"body", what}, {"ra", std::round(ra * 1e5) / 1e5}, {"dec", std::round(dec * 1e4) / 1e4}});
    }
    done(refused(QString("sync NAME: the body the mount points at now (%1), or sync ra=HOURS dec=DEGREES").arg(sky::bodies().join(", "))));
}

QString Automation::following() const { return followBody_; }

std::optional<double> Automation::cameraAngle() const {
    if (!calibration_.valid) return std::nullopt;
    return analysis::cameraAngle(calibration_.east.x(), calibration_.east.y(), calibration_.north.x(), calibration_.north.y());
}

void Automation::followOff() {
    if (followBody_.isEmpty()) return;
    qInfo().noquote() << "track: no longer following" << followBody_;
    followBody_.clear();
    followTimer_->stop();
    auto& mount = w_.mountDevice();
    if (mount.ready() && mount.canTrackOwnRate()) mount.setRateOffsets(0, 0);
    emit followChanged();
}

void Automation::followNow() {
    if (followBody_.isEmpty()) return;
    auto& mount = w_.mountDevice();
    const Settings& site = w_.settings();
    const auto p = sky::place(followBody_, jdNow(), site.latitude, site.longitude);
    if (!mount.ready() || !mount.canTrackOwnRate() || !p || mount.parked() == true || mount.tracking() == false) {
        // (the mount is gone, parked or stopped: nothing to follow with)
        followBody_.clear();
        followTimer_->stop();
        emit followChanged();
        return;
    }
    mount.setRateOffsets(p->raRate, p->decRate);   // (how the body's RA and Dec grow: the mount keeps up with that)
}

void Automation::track(const QJsonObject& request, const Done& done) {
    auto& mount = w_.mountDevice();
    if (!mount.ready()) return done(refused("no mount"));
    const QString arg = request.contains("arg") ? text(request["arg"]).trimmed().toLower() : QString();
    auto reply = [this, &mount] {
        QJsonObject r{{"ok", true}, {"rate", mounts::trackRateName(mount.trackRate())}};
        if (const auto t = mount.tracking()) r["tracking"] = *t;
        if (!followBody_.isEmpty()) r["following"] = followBody_;
        return r;
    };
    if (arg.isEmpty()) return done(reply());
    const auto caps = mount.capabilities();
    if (arg == "off" || arg == "on") {
        if (!caps.tracking) return done(refused("this mount's tracking can't be switched from here"));
        if (arg == "off") followOff();
        mount.setTracking(arg == "on");
        QJsonObject r = reply();
        r["tracking"] = arg == "on";   // (as asked: the mount says so with its next status)
        return done(r);
    }
    if (arg == "target") {
        if (!mount.canTrackOwnRate()) return done(refused("this mount can't track at a rate of its own (lunar and solar are in its list of rates, where it has them)"));
        if (mount.parked() == true) return done(refused("the mount is parked"));
        QString name = request.contains("body") ? text(request["body"]).trimmed() : lastBody_;
        if (name.isEmpty()) name = w_.status()["target"].toString();
        const Settings& site = w_.settings();
        const auto p = sky::place(name, jdNow(), site.latitude, site.longitude);
        if (!p) return done(refused(QString("track target body=NAME: whose motion (%1)").arg(sky::bodies().join(", "))));
        // on top of the stars' rate: the Moon's own motion is all of its difference from them
        if (mount.trackRate() != mounts::TrackRate::Sidereal && hasRate(mount, mounts::TrackRate::Sidereal)) mount.setTrackRate(mounts::TrackRate::Sidereal);
        if (mount.tracking() == false && caps.tracking) mount.setTracking(true);
        followBody_ = p->name;
        lastBody_ = p->name;
        qInfo().noquote() << QString("track: following %1 · %2 arcsec/s in RA, %3 in Dec against the stars").arg(p->name).arg(round3(p->raRate)).arg(round3(p->decRate));
        mount.setRateOffsets(p->raRate, p->decRate);
        followTimer_->start(30000);
        emit followChanged();
        QJsonObject r = reply();
        r["rate"] = "sidereal", r["raRate"] = round3(p->raRate), r["decRate"] = round3(p->decRate);
        return done(r);
    }
    for (const auto rate : mount.trackRates())
        if (arg == QString(mounts::trackRateName(rate)).toLower()) {
            followOff();
            mount.setTrackRate(rate);
            QJsonObject r = reply();
            r["rate"] = mounts::trackRateName(rate);
            return done(r);
        }
    QStringList rates;
    for (const auto rate : mount.trackRates()) rates << QString(mounts::trackRateName(rate)).toLower();
    done(refused(QString("track on, off, target%1").arg(rates.isEmpty() ? QString() : ", or one of this mount's rates: " + rates.join(", "))));
}

// ================================================================ the hold

bool Automation::holding() const { return hold_->on; }

QJsonObject Automation::holdState() const {
    if (!hold_->on) return {};
    QJsonObject o{{"by", hold_->by.isEmpty() ? hold_->want : hold_->by}, {"state", hold_->state}, {"corrections", hold_->corrections}};
    if (hold_->seen) o["dx"] = round1(hold_->dx), o["dy"] = round1(hold_->dy);
    return o;
}

QString Automation::describeHold() const {
    if (!hold_->on) return {};
    QString text = hold_->state;
    if (hold_->seen) text += QString(" · %1, %2 px from the middle").arg(std::lround(hold_->dx)).arg(std::lround(hold_->dy));
    if (hold_->corrections > 0) text += QString(" · %1 correction%2").arg(hold_->corrections).arg(hold_->corrections == 1 ? "" : "s");
    return text;
}

void Automation::holdOff(const QString& why) {
    if (!hold_->on) return;
    hold_->on = false;
    hold_->timer.stop();
    qInfo().noquote() << "hold: off ·" << why << "·" << hold_->corrections << "corrections";
    emit holdChanged();
}

void Automation::holdEnd(const QString& state) {
    hold_->looking = false;
    if (!hold_->on) return;
    if (state != hold_->state) qInfo().noquote() << "hold:" << state;
    hold_->state = state;
    emit holdChanged();
}

QString Automation::holdWay() const {
    if (hold_->want != "auto") return hold_->want;
    const QJsonObject status = w_.status(), cam = status["camera"].toObject();
    const bool whole = cam["roi"].toString().section('+', 0, 0) == cam["sensor"].toString();
    const bool recording = status["state"].toString() == "recording";
    auto& mount = w_.mountDevice();
    const bool pulses = mount.ready() && mount.canPulse();
    // the frame where it can move (nothing else has to); the mount under a frame that is the whole sensor, and while a
    // recording runs (its frame stays where it is)
    if (!whole && !recording) return "roi";
    return pulses ? "mount" : whole ? QString() : QString("roi");
}

void Automation::hold(const QJsonObject& request, const Done& done) {
    const QString arg = request.contains("arg") ? text(request["arg"]).toLower() : QString();
    auto reply = [this] {
        QJsonObject r = holdState();
        r["ok"] = true, r["holding"] = hold_->on;
        return r;
    };
    if (arg.isEmpty() || arg == "status") return done(reply());
    if (arg == "off" || arg == "0") {
        holdOff("asked");
        return done(reply());
    }
    if (arg != "on" && arg != "1") return done(refused("hold on, hold off, or hold alone for how it is doing"));
    const QString by = request.contains("by") ? text(request["by"]) : QString("auto");
    if (by != "auto" && by != "roi" && by != "mount")
        return done(refused("hold by=auto, by=roi (the frame follows the target) or by=mount (the mount's guide pulses)"));
    if (!w_.deviceReady("camera")) return done(refused("no camera"));
    auto& mount = w_.mountDevice();
    if (by == "mount" && !mount.ready()) return done(refused("no mount"));
    if (by == "mount" && !mount.canPulse()) return done(refused("this mount takes no guide pulses"));
    hold_->by.clear();
    hold_->looking = false, hold_->seen = false;
    hold_->dx = hold_->dy = 0;
    hold_->corrections = hold_->lost = hold_->worse = 0;
    hold_->lastError = -1;
    hold_->northSign = hold_->northOpposed = 0;
    hold_->on = true;
    hold_->want = by;
    hold_->tolerance = std::clamp(number(request, "tolerance", 0), 0.0, 500.0);
    hold_->state = "starting";
    const int periodMs = static_cast<int>(std::clamp(number(request, "period", 2), 0.2, 60.0) * 1000);
    qInfo().noquote() << "hold: on · by" << by << "· every" << periodMs << "ms · tolerance"
                      << (hold_->tolerance > 0 ? QString::number(hold_->tolerance) + " px" : QString("by the frame's size"));
    hold_->timer.start(periodMs);
    emit holdChanged();
    // How the picture moves with the mount is learnt before the first correction, by centring the target once (which
    // says so in the window's strip): pulses sent without knowing would as likely push it away.
    if (holdWay() == "mount" && !calibration_.valid) {
        hold_->looking = true;
        return centre({{"by", "mount"}}, [this, done, reply](const QJsonObject& r) {
            hold_->looking = false;
            if (!r["ok"].toBool()) {
                holdOff(r["error"].toString());
                return done(r);
            }
            holdEnd("holding");
            done(reply());
        });
    }
    done(reply());
    holdLook();
}

void Automation::holdLook() {
    if (!hold_->on || hold_->looking) return;
    // what centres by itself has the frame and the mount for as long as it takes
    const QString running = progress_.value("running").toString();
    if (running == "centre" || (running == "sequence" && progress_.value("step").toString() == "centre")) return;
    if (w_.mountDevice().ready() && w_.mountDevice().slewing()) return;
    hold_->looking = true;
    measure(2, 0, [this](const QJsonObject& m) {
        if (!hold_->on) {
            hold_->looking = false;
            return;
        }
        if (!m["ok"].toBool()) return holdEnd(m["error"].toString() == "stopped" ? hold_->state : "no frames to look at");
        if (!m.contains("centre")) {
            hold_->seen = false;
            return holdEnd(++hold_->lost >= 2 ? "target lost: waiting for it" : hold_->state);
        }
        const QJsonObject disc = m["centre"].toObject();
        hold_->lost = 0, hold_->seen = true;
        hold_->dx = disc["dx"].toDouble(), hold_->dy = disc["dy"].toDouble();
        const QStringList frame = m["frame"].toString().split('x');
        const double side = frame.size() == 2 ? std::min(frame[0].toDouble(), frame[1].toDouble()) : 0;
        const double tolerance = hold_->tolerance > 0 ? hold_->tolerance : std::max(8.0, 0.04 * side);
        const double error = std::hypot(hold_->dx, hold_->dy);
        if (error <= tolerance) {
            hold_->worse = 0, hold_->lastError = error;
            return holdEnd("holding");
        }
        const QString way = holdWay();
        if (way == "roi") return holdByFrame(disc, error);
        if (way == "mount") return holdByMount(hold_->dx, hold_->dy, error, tolerance);
        holdEnd("off the middle, and nothing to move: a frame smaller than the sensor, or a mount that takes guide pulses");
    });
}

void Automation::holdByFrame(const QJsonObject& disc, double error) {
    const QJsonObject status = w_.status(), cam = status["camera"].toObject();
    if (status["state"].toString() == "recording")
        return holdEnd(QString("%1 px off: the frame follows when the recording ends").arg(std::lround(error)));
    static const QRegularExpression roiForm("^(\\d+)x(\\d+)\\+(\\d+)\\+(\\d+)$"), sensorForm("^(\\d+)x(\\d+)$");
    const auto roi = roiForm.match(cam["roi"].toString()), sensor = sensorForm.match(cam["sensor"].toString());
    if (!roi.hasMatch() || !sensor.hasMatch()) return holdEnd("no camera");
    const int w = roi.captured(1).toInt(), h = roi.captured(2).toInt(), sw = sensor.captured(1).toInt(), sh = sensor.captured(2).toInt();
    if (w >= sw && h >= sh) return holdEnd("the frame is the whole sensor: nothing to move (a smaller frame, or the mount)");
    const int wantX = static_cast<int>(std::lround(disc["sensorX"].toDouble() - w / 2.0)), wantY = static_cast<int>(std::lround(disc["sensorY"].toDouble() - h / 2.0));
    const int x = std::clamp(wantX, 0, sw - w), y = std::clamp(wantY, 0, sh - h);
    if (const QString why = w_.setNamed("Roi", QString("%1x%2+%3+%4").arg(w).arg(h).arg(x).arg(y)); !why.isEmpty()) return holdEnd(why);
    hold_->by = "roi";
    ++hold_->corrections;
    // (the frame stops at the sensor's edge: from there on it is the mount's to bring the target back)
    const bool edge = std::abs(wantX - x) > 16 || std::abs(wantY - y) > 16;
    holdEnd(edge ? "at the sensor's edge: the frame cannot follow further (move the mount)" : "holding");
}

void Automation::holdByMount(double dx, double dy, double error, double tolerance) {
    auto& mount = w_.mountDevice();
    if (!mount.ready() || !mount.canPulse()) return holdEnd("the mount is gone");
    if (!calibration_.valid) {
        // not known (any more) how the picture moves with the mount: learnt by centring once; not in the middle of a
        // recording, which the long pulses of that would spoil
        if (w_.status()["state"].toString() == "recording")
            return holdEnd("how the mount moves the picture is learnt again when the recording ends");
        return centre({{"by", "mount"}}, [this](const QJsonObject& r) {
            if (!r["ok"].toBool() && r["error"].toString() != "stopped") return holdEnd("the mount did not bring it back: " + r["error"].toString());
            holdEnd("holding");
        });
    }
    // corrections that leave it further off each time: what was learnt about the mount no longer holds
    hold_->worse = hold_->lastError >= 0 && error > 1.15 * hold_->lastError ? hold_->worse + 1 : 0;
    hold_->lastError = error;
    if (hold_->worse >= 4) {
        hold_->worse = 0;
        calibration_.valid = false;
        return holdEnd("the pulses are not bringing it back: the mount's way with the picture is learnt again");
    }
    const QPointF off(-dx, -dy), e = calibration_.east, n = calibration_.north;
    const double det = e.x() * n.y() - n.x() * e.y();
    if (std::abs(det) < 1e-12) {
        calibration_.valid = false;
        return holdEnd(hold_->state);
    }
    // most of the way, not all of it (the seeing moves the limb about, and what is left is looked at again soon), and
    // no pulse longer than the time between two looks
    constexpr double kGain = 0.7;
    const double longest = std::min(2000.0, static_cast<double>(hold_->timer.interval()));
    double east = std::clamp(kGain * (off.x() * n.y() - n.x() * off.y()) / det, -longest, longest);
    double north = std::clamp(kGain * (e.x() * off.y() - e.y() * off.x()) / det, -longest, longest);
    // Declination is not turned round for a small error: its gears have slack, and a mount that is sent back and
    // forth across it goes nowhere. Only for an error that stays (three looks), or a large one.
    const int sign = north > 0 ? 1 : north < 0 ? -1 : 0;
    if (std::abs(north) >= 20 && hold_->northSign != 0 && sign != hold_->northSign && error < 3 * tolerance && ++hold_->northOpposed < 3) {
        north = 0;
    } else if (std::abs(north) >= 20) {
        hold_->northSign = sign;
        hold_->northOpposed = 0;
    }
    hold_->by = "mount";
    if (std::abs(east) >= 20 || std::abs(north) >= 20) ++hold_->corrections;
    pulseAndWait(static_cast<int>(std::lround(east)), static_cast<int>(std::lround(north)), [this](const QJsonObject& r) {
        holdEnd(r["ok"].toBool() || r["error"].toString() == "stopped" ? QString("holding") : r["error"].toString());
    });
}

// ================================================================ waiting for steady air

void Automation::gate(const QJsonObject& request, const Done& given) {
    const double level = number(request, "level", 0.85), wait = number(request, "wait", 600);
    if (level < 0.5 || level > 0.99) return given(refused("level is the share of the best sharpness to wait for: 0.5 to 0.99"));
    if (wait <= 0) return given(refused("wait is the most seconds to wait: more than 0"));
    quint64 frames = static_cast<quint64>(std::max(0.0, number(request, "frames", 0)));
    double seconds = std::max(0.0, number(request, "seconds", 0));
    const QJsonObject status = w_.status();
    if (status["camera"].toObject().isEmpty()) return given(refused("no camera"));
    if (status["camera"].toObject()["remote"].toBool()) return given(refused("the air is watched on the SlopCap that has the camera"));
    if (status["state"].toString() == "recording") return given(refused("already recording"));
    if (frames == 0 && seconds <= 0) {   // the Capture tab's limit
        frames = static_cast<quint64>(status["limitFrames"].toInteger());
        seconds = status["limit"].toDouble();
    }
    if (frames == 0 && seconds <= 0)
        return given(refused("a recording the air starts has to end by itself: give frames= or seconds=, or set a Limit"));
    // (what it says changes as it waits, so it is said here, and taken back here, not by shown())
    const bool showing = progress_.isEmpty();
    const QJsonObject what{{"running", "gate"}, {"level", level}};
    if (showing) setProgress(what);
    const Done done = [this, showing, given](const QJsonObject& r) {
        if (showing && progress_.value("running").toString() == "gate") setProgress({});
        given(r);
    };
    const Op op = Op::begin(this, done);
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    auto* poll = new QTimer(op.ctx);
    auto check = [this, op, level, wait, frames, seconds, clock, poll, what] {
        const auto now = w_.seeing().now();
        if (progress_.value("running").toString() == "gate") {   // (a sequence says what it is doing itself)
            QJsonObject p = what;
            if (now) p["now"] = std::round(*now * 100) / 100;
            setProgress(p);
        }
        if (now && *now >= level) {
            poll->stop();
            const double at = *now;
            qInfo().noquote() << QString("gate: the air is steady (%1 % of the best, wanted %2 %): recording").arg(std::lround(at * 100)).arg(std::lround(level * 100));
            if (progress_.value("step").toString() == "steady") {   // a sequence's: it says what it does now
                QJsonObject recording = progress_;
                recording["step"] = "record";
                setProgress(recording);
            }
            // the recording answers for the wait; the op is ended first, so that stop() during it is the recording's
            Done then = [op, at](const QJsonObject& r) {
                QJsonObject out = r;
                out["seeing"] = std::round(at * 100) / 100;
                op.finish(out);
            };
            return record(frames, seconds, then);
        }
        if (static_cast<double>(clock->elapsed()) >= wait * 1000)
            op.fail(QString("the air did not get steady enough in %1 s (it is at %2 of the best; %3 % was wanted)")
                        .arg(wait)
                        .arg(now ? QString("%1 %").arg(std::lround(*now * 100)) : QString("? %"))
                        .arg(std::lround(level * 100)));
    };
    connect(poll, &QTimer::timeout, op.ctx, check);
    poll->start(250);
    check();
}

// ================================================================ a mosaic

struct Automation::Mosaic {
    QString body;
    analysis::MosaicPlan plan;
    quint64 frames = 0;
    double seconds = 0, settle = 3;
    int at = 0;
    QJsonArray results;
    Done done;
};

QJsonObject Automation::mosaicPlan(const QJsonObject& request) const {
    QString body = request.contains("body") ? text(request["body"]) : text(request["arg"]);
    if (body.isEmpty()) {
        const QString target = w_.status()["target"].toString();
        body = target.compare("Sun", Qt::CaseInsensitive) == 0 ? QString("Sun") : QString("Moon");
    }
    const auto b = analysis::bodyFromName(body.toStdString());
    if (!b || (*b != analysis::Body::Moon && *b != analysis::Body::Sun)) return refused("a mosaic is of the Moon or the Sun");
    const QJsonObject cam = w_.status()["camera"].toObject();
    if (cam.isEmpty()) return refused("no camera");
    const Settings& site = w_.settings();
    const auto scale = analysis::imageScale(site.focalLengthMm > 0 ? std::optional<double>(site.focalLengthMm) : std::nullopt,
                                            cam["pixelUm"].toDouble(), std::max(1, cam["bin"].toInt()));
    if (!scale) return refused("the field isn't known: give the focal length in Options (and a camera that says its pixel size)");
    const QString roi = cam["roi"].toString().section('+', 0, 0);
    double width = roi.section('x', 0, 0).toDouble() * *scale, height = roi.section('x', 1, 1).toDouble() * *scale;
    const QString turned = text(request["turned"]).toLower();
    if (turned == "yes" || turned == "1" || turned == "true") std::swap(width, height);
    std::optional<analysis::Site> where;
    if (site.latitude && site.longitude) where = analysis::Site{*site.latitude, *site.longitude};
    const double diameter = analysis::bodyState(*b, jdNow(), where).diameterArcsec;
    const auto plan = analysis::planMosaic(diameter, width, height, number(request, "overlap", 0.2), number(request, "margin", 0.03));
    QJsonArray tiles;
    for (const auto& t : plan.tiles) tiles.append(QJsonArray{round1(t.east), round1(t.north), t.row, t.column});
    return {{"ok", true},
            {"body", QString(analysis::bodyName(*b))},
            {"diameter", round1(diameter)},
            {"fieldWidth", round1(plan.fieldWidth)},
            {"fieldHeight", round1(plan.fieldHeight)},
            {"rows", plan.rows},
            {"columns", plan.columns},
            {"tiles", tiles}};
}

void Automation::mosaic(const QJsonObject& request, const Done& given) {
    if (progress_.value("running").toString() == "mosaic") return given(refused("a mosaic is already running (stop it first)"));
    const QJsonObject planned = mosaicPlan(request);
    if (!planned["ok"].toBool()) return given(planned);
    const QString body = planned["body"].toString();
    if (body == "Sun" && text(request["sun"]).compare("yes", Qt::CaseInsensitive) != 0)
        return given(refused("the Sun only with a solar filter over the whole aperture: sun=yes says that it is on"));
    const double overlap = number(request, "overlap", 0.2), settle = number(request, "settle", 3);
    if (overlap < 0.05 || overlap > 0.6) return given(refused("overlap is the share of the field neighbours share: 0.05 to 0.6"));
    if (settle < 0 || settle > 60) return given(refused("settle is the seconds to wait after each slew: 0 to 60"));
    const QJsonObject status = w_.status();
    if (status["camera"].toObject()["remote"].toBool()) return given(refused("a mosaic runs on the SlopCap that has the camera"));
    if (status["state"].toString() == "recording") return given(refused("not while recording"));
    auto& mount = w_.mountDevice();
    if (!mount.ready()) return given(refused("no mount"));
    if (mount.parked() == true) return given(refused("the mount is parked: unpark it first"));
    const Settings& site = w_.settings();
    if (!site.latitude || !site.longitude) return given(refused("no site: give it in Options (the mount goes to where the body is from there)"));
    auto mo = std::make_shared<Mosaic>();
    mo->body = body;
    mo->settle = settle;
    mo->frames = static_cast<quint64>(std::max(0.0, number(request, "frames", 0)));
    mo->seconds = std::max(0.0, number(request, "seconds", 0));
    if (mo->frames == 0 && mo->seconds <= 0) {   // the Capture tab's limit, else 500 frames
        mo->frames = static_cast<quint64>(status["limitFrames"].toInteger());
        mo->seconds = status["limit"].toDouble();
        if (mo->frames == 0 && mo->seconds <= 0) mo->frames = 500;
    }
    for (const auto& v : planned["tiles"].toArray()) {
        const auto t = v.toArray();
        mo->plan.tiles.push_back({t[2].toInt(), t[3].toInt(), t[0].toDouble(), t[1].toDouble()});
    }
    mo->plan.rows = planned["rows"].toInt(), mo->plan.columns = planned["columns"].toInt();
    const int n = static_cast<int>(mo->plan.tiles.size());
    if (n == 0) return given(refused("no tiles: the field or the disc is none"));
    if (n > 400) return given(refused(QString("%1 tiles: a longer focal length than this wants a frame larger than it is").arg(n)));
    const double fps = std::max(1.0, status["fps"].toDouble());
    const double perTile = static_cast<double>(mo->frames) + std::ceil(mo->seconds * fps);
    const double needGB = perTile * n * status["camera"].toObject()["frameBytes"].toDouble() / 1e9;
    const double freeGB = status["freeGB"].toDouble(), reserve = std::max(0.0, number(request, "reserve", 10));
    if (needGB + reserve > freeGB)
        return given(refused(QString("not enough disk: %1 tiles need %2 GB, and %3 GB are free (%4 GB are left alone: reserve=)")
                                 .arg(n)
                                 .arg(round1(needGB))
                                 .arg(round1(freeGB))
                                 .arg(round1(reserve))));
    qInfo().noquote() << QString("mosaic: %1 in %2 tiles (%3 rows, %4 columns), a field of %5\" x %6\"")
                             .arg(body)
                             .arg(n)
                             .arg(mo->plan.rows)
                             .arg(mo->plan.columns)
                             .arg(planned["fieldWidth"].toDouble())
                             .arg(planned["fieldHeight"].toDouble());
    mo->done = [this, given](const QJsonObject& r) {
        w_.setRecordingTag({});
        setProgress({});
        given(r);
    };
    mosaicStep(mo);
}

void Automation::mosaicStep(const std::shared_ptr<Mosaic>& mo) {
    const int n = static_cast<int>(mo->plan.tiles.size());
    if (mo->at >= n)
        return mo->done({{"ok", true}, {"body", mo->body}, {"rows", mo->plan.rows}, {"columns", mo->plan.columns}, {"tiles", mo->results}});
    const auto tile = mo->plan.tiles[static_cast<std::size_t>(mo->at)];
    const QString which = QString("tile %1 of %2").arg(mo->at + 1).arg(n);
    auto fail = [mo, which](const QString& step) {
        return [mo, which, step](const QJsonObject& r) {
            QJsonObject failed = r;
            failed["at"] = which + ": " + step;
            failed["tiles"] = mo->results;
            mo->done(failed);
        };
    };
    auto say = [this, mo, n](const QString& step) {
        setProgress({{"running", "mosaic"}, {"body", mo->body}, {"tile", mo->at}, {"of", n}, {"step", step}});
    };
    // the body's centre now, and the tile's place from it
    const Settings& site = w_.settings();
    const auto p = sky::place(mo->body, jdNow(), site.latitude, site.longitude);
    if (!p) return fail("goto")(refused("no place for " + mo->body));
    double ra = p->ra + tile.east / 3600 / 15 / std::cos(p->dec * 3.14159265358979323846 / 180);
    const double dec = std::clamp(p->dec + tile.north / 3600, -90.0, 90.0);
    ra = std::fmod(ra + 24, 24);
    say("goto");
    goTo({{"ra", ra}, {"dec", dec}}, [this, mo, tile, ra, dec, which, fail, say](const QJsonObject& r) {
        if (!r["ok"].toBool()) return fail("goto")(r);
        // the body's own rate where the mount has it (a goto by place tracks at the sidereal rate)
        track({{"arg", mo->body == "Moon" ? "lunar" : "solar"}}, [this, mo, tile, ra, dec, which, fail, say](const QJsonObject&) {
            say("settle");
            const Op op = Op::begin(this, [this, mo, tile, ra, dec, which, fail, say](const QJsonObject& settled) {
                if (!settled["ok"].toBool()) return fail("settle")(settled);
                say("record");
                const int count = static_cast<int>(mo->plan.tiles.size());
                w_.setRecordingTag(QString("tile%1").arg(mo->at + 1, count >= 100 ? 3 : 2, 10, QChar('0')),
                                   {{"Mosaic", QString("%1, %2 tiles in %3 rows and %4 columns").arg(mo->body).arg(count).arg(mo->plan.rows).arg(mo->plan.columns)},
                                    {"Tile", QString("%1 of %2 (row %3, column %4, from the north and the east)").arg(mo->at + 1).arg(count).arg(tile.row + 1).arg(tile.column + 1)},
                                    {"TileOffset", QString("%1 arcsec east, %2 arcsec north of the centre").arg(round1(tile.east)).arg(round1(tile.north))}});
                record(mo->frames, mo->seconds, [this, mo, tile, ra, dec, fail](const QJsonObject& rec) {
                    if (!rec["ok"].toBool()) return fail("record")(rec);
                    mo->results.append(QJsonObject{{"row", tile.row},
                                                   {"column", tile.column},
                                                   {"east", round1(tile.east)},
                                                   {"north", round1(tile.north)},
                                                   {"ra", std::round(ra * 1e5) / 1e5},
                                                   {"dec", std::round(dec * 1e4) / 1e4},
                                                   {"recording", rec["recording"]}});
                    ++mo->at;
                    mosaicStep(mo);
                });
            });
            QTimer::singleShot(static_cast<int>(mo->settle * 1000), op.ctx, [op] { op.finish({{"ok", true}}); });
        });
    });
}

// ================================================================ drift alignment

void Automation::drift(const QJsonObject& request, const Done& given) {
    const double seconds = number(request, "seconds", 120), every = number(request, "every", 2);
    if (seconds < 20 || seconds > 1800) return given(refused("seconds is how long to watch the drift: 20 to 1800"));
    if (every < 0.5 || every > seconds / 5) return given(refused("every is the seconds between looks: 0.5 to a fifth of the time watched"));
    const QJsonObject status = w_.status();
    const QJsonObject cam = status["camera"].toObject();
    if (cam.isEmpty()) return given(refused("no camera"));
    if (cam["remote"].toBool()) return given(refused("the drift is measured on the SlopCap that has the camera"));
    if (holding()) return given(refused("not while the hold is on: it moves what is being measured"));
    auto& mount = w_.mountDevice();
    if (!mount.ready() || !mount.hasCoords()) return given(refused("no mount: the drift is the mount's, and where it points says what the drift means"));
    const Settings& site = w_.settings();
    if (!site.latitude || !site.longitude) return given(refused("no site: give it in Options (where it is says which way the pole is)"));
    const auto scale = analysis::imageScale(site.focalLengthMm > 0 ? std::optional<double>(site.focalLengthMm) : std::nullopt,
                                            cam["pixelUm"].toDouble(), std::max(1, cam["bin"].toInt()));
    if (!scale) return given(refused("the image scale isn't known: give the focal length in Options (the drift is measured in arcseconds)"));
    if (!calibration_.valid && !mount.canPulse())
        return given(refused("which way north is in the picture is learnt from the mount's guide pulses, and this mount takes none"));

    const bool showing = progress_.isEmpty();
    if (showing) setProgress({{"running", "drift"}, {"left", seconds}});
    const Done done = [this, showing, given](const QJsonObject& r) {
        if (showing && progress_.value("running").toString() == "drift") setProgress({});
        given(r);
    };
    const double arcsecPerPx = *scale;
    auto watch = [this, seconds, every, arcsecPerPx, showing, done] {
        const Op op = Op::begin(this, done);
        struct Look {
            double t, x, y;
        };
        auto looks = std::make_shared<std::vector<Look>>();
        auto clock = std::make_shared<QElapsedTimer>();
        auto busy = std::make_shared<bool>(false);
        clock->start();
        auto* timer = new QTimer(op.ctx);
        auto finish = [this, op, looks, arcsecPerPx, seconds] {
            if (looks->size() < 5)
                return op.fail(QString("the target was found in only %1 of the looks: is it in the frame, and is the mount tracking?").arg(looks->size()));
            // which way north and east are in the picture: the picture moves along the calibration's vectors when the
            // mount is pulsed north or east, so a target that moves north on the sky moves the other way
            const QPointF n = calibration_.north / std::hypot(calibration_.north.x(), calibration_.north.y());
            const QPointF e = calibration_.east / std::hypot(calibration_.east.x(), calibration_.east.y());
            std::vector<analysis::DriftSample> samples;
            QJsonArray points;
            for (const auto& l : *looks) {
                const double dx = l.x - looks->front().x, dy = l.y - looks->front().y;
                samples.push_back({l.t, -(dx * n.x() + dy * n.y()) * arcsecPerPx, -(dx * e.x() + dy * e.y()) * arcsecPerPx});
                points.append(QJsonArray{round3(l.t), round3(samples.back().north)});
            }
            const auto fit = analysis::fitDrift(samples);
            // the target's own motion against the stars is no drift of the mount's (unless the mount follows it already)
            double own = 0;
            const Settings& st = w_.settings();
            const double jd = jdNow();
            const QString target = w_.status()["target"].toString();
            if (const auto body = analysis::bodyFromName(target.toStdString()); body && following().isEmpty())
                own = analysis::bodyState(*body, jd, analysis::Site{*st.latitude, *st.longitude}).decRate * 60;
            const double rate = fit.northRate - own;
            auto& m = w_.mountDevice();
            double hourAngle = analysis::localSiderealDeg(jd, *st.longitude) / 15 - m.ra();
            while (hourAngle > 12) hourAngle -= 24;
            while (hourAngle < -12) hourAngle += 24;
            const double altitude = analysis::altitudeDeg(m.ra(), m.dec(), jd, *st.latitude, *st.longitude);
            const auto advice = analysis::polarAdvice(rate, hourAngle, altitude, *st.latitude, fit.northRateError);
            QJsonObject r{{"ok", true},
                          {"northRate", round3(rate)},
                          {"eastRate", round3(fit.eastRate)},
                          {"rateError", round3(fit.northRateError)},
                          {"scatter", round3(fit.northScatter)},
                          {"ownMotion", round3(own)},
                          {"samples", fit.samples},
                          {"seconds", round1(fit.span)},
                          {"hourAngle", round3(hourAngle)},
                          {"altitude", round1(altitude)},
                          {"place", analysis::driftPlaceName(advice.place)},
                          {"advice", QString::fromStdString(advice.text)},
                          {"points", points}};
            if (advice.eastArcmin) r["east"] = round1(*advice.eastArcmin);
            if (advice.lowArcmin) r["low"] = round1(*advice.lowArcmin);
            if (advice.azimuthTurnArcmin) r["azimuthTurn"] = round1(*advice.azimuthTurnArcmin);
            qInfo().noquote() << QString("drift: %1\"/min north (%2 own motion taken out, +-%3) over %4 s at hour angle %5 h, %6 deg up: %7")
                                     .arg(round3(rate))
                                     .arg(round3(own))
                                     .arg(round3(fit.northRateError))
                                     .arg(round1(fit.span))
                                     .arg(round3(hourAngle))
                                     .arg(round1(altitude))
                                     .arg(QString::fromStdString(advice.text));
            (void)seconds;
            op.finish(r);
        };
        auto look = [this, op, looks, clock, busy, timer, seconds, showing, finish] {
            if (!op.live() || *busy) return;
            const double t = static_cast<double>(clock->elapsed()) / 1000;
            if (t >= seconds) {
                timer->stop();
                return finish();
            }
            if (showing && progress_.value("running").toString() == "drift") setProgress({{"running", "drift"}, {"left", std::ceil(seconds - t)}});
            *busy = true;
            measure(1, 0, [op, looks, busy, t](const QJsonObject& m) {
                *busy = false;
                if (!op.live() || !m["ok"].toBool() || !m.contains("centre")) return;
                const QJsonObject c = m["centre"].toObject();
                looks->push_back({t, c["sensorX"].toDouble(), c["sensorY"].toDouble()});
            });
        };
        connect(timer, &QTimer::timeout, op.ctx, look);
        timer->start(static_cast<int>(every * 1000));
        look();
    };
    if (calibration_.valid) return watch();
    // first which way north is: the mount's pulses, centring the target as it goes
    centreByMount(8, 180, [this, watch, done](const QJsonObject& r) {
        if (!r["ok"].toBool()) return done(r);
        if (!calibration_.valid) return done(refused("which way north is in the picture could not be learnt from the mount's pulses"));
        watch();
    });
}

// ================================================================ a sequence

struct Automation::Sequence {
    struct Filter {
        QString name;         ///< "-": no filter is asked for (the Filter box is left as it is)
        quint64 frames = 0;   ///< so many frames, or
        double seconds = 0;   ///< ... so long
    };
    QList<Filter> filters;
    double level = 0.8;
    bool sweepOn = true;
    int range = 150, step = 15, frames = 30;
    QString centre = "auto";
    double steady = 0;    ///< each recording waits for the air to be this steady (0: it doesn't)
    double steadyWait = 300;
    int rounds = 1;       ///< times through the filters
    double every = 0;     ///< seconds from one round's start to the next's (0: one after the other)
    bool again = false;   ///< each round finds the exposure and the focus anew (else the first round's are used again)
    int round = 0;        ///< which round
    int at = 0;           ///< which filter
    int stage = 0;        ///< which step of it
    QElapsedTimer roundClock;          ///< since the round began
    QHash<QString, double> exposure;   ///< as found for each filter
    QHash<QString, int> focus;
    QJsonArray results;
    QJsonObject current;
    Done done;
};

void Automation::sequence(const QJsonObject& request, const Done& done) {
    if (progress_.value("running").toString() == "sequence") return done(refused("a sequence is already running (stop it first)"));
    auto sq = std::make_shared<Sequence>();
    const QString spec = request.contains("filters") ? text(request["filters"]) : text(request["arg"]);
    quint64 frameTotal = 0;
    double secondTotal = 0;
    for (const QString& part : spec.split(',', Qt::SkipEmptyParts)) {
        // so many frames ("R:3334"), or so long ("R:30s")
        const QString amount = part.section(':', 1).trimmed();
        bool ok = false;
        quint64 frames = 0;
        double seconds = 0;
        if (amount.endsWith('s', Qt::CaseInsensitive)) seconds = amount.chopped(1).toDouble(&ok), ok = ok && seconds > 0;
        else frames = amount.toULongLong(&ok), ok = ok && frames > 0;
        if (!ok || part.section(':', 0, 0).trimmed().isEmpty())
            return done(refused("sequence wants FILTER:FRAMES,... (L:10000,R:3334,G:3334,B:3334; R:30s records for 30 seconds), not '" + part + "'"));
        sq->filters.append({part.section(':', 0, 0).trimmed(), frames, seconds});
        frameTotal += frames;
        secondTotal += seconds;
    }
    if (sq->filters.isEmpty()) return done(refused("sequence wants FILTER:FRAMES,... (L:10000,R:3334,G:3334,B:3334; R:30s records for 30 seconds)"));
    sq->rounds = static_cast<int>(number(request, "rounds", 1));
    if (sq->rounds < 1 || sq->rounds > 10000) return done(refused("rounds is how many times through the filters: 1 to 10000"));
    sq->every = number(request, "every", 0);
    if (sq->every < 0 || sq->every > 86400) return done(refused("every is the seconds from one round's start to the next's: 0 (one after the other) to 86400"));
    const QString againSpec = request.contains("again") ? text(request["again"]).toLower() : QString("no");
    if (!QStringList{"yes", "no", "1", "0", "true", "false"}.contains(againSpec)) return done(refused("again is yes (each round finds the exposure and the focus anew) or no"));
    sq->again = againSpec == "yes" || againSpec == "1" || againSpec == "true";
    sq->steady = number(request, "steady", 0);
    if (sq->steady != 0 && (sq->steady < 0.5 || sq->steady > 0.99)) return done(refused("steady is the share of the best sharpness to wait for: 0.5 to 0.99 (0: don't wait)"));
    sq->steadyWait = number(request, "steadyWait", 300);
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
            if (f.name == "-") continue;   // (no filter asked for: the wheel stays where it is)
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
    // (what is recorded by the clock is counted at the rate the camera runs at now)
    const quint64 total = static_cast<quint64>(sq->rounds) * (frameTotal + static_cast<quint64>(std::ceil(secondTotal * status["fps"].toDouble())));
    const double needGB = static_cast<double>(total) * cam["frameBytes"].toDouble() / 1e9;
    const double freeGB = status["freeGB"].toDouble(), reserve = std::max(0.0, number(request, "reserve", 10));
    if (needGB + reserve > freeGB)
        return done(refused(QString("not enough disk: %1 frames need %2 GB, and %3 GB are free (%4 GB are left alone: reserve=)")
                                .arg(total)
                                .arg(round1(needGB))
                                .arg(round1(freeGB))
                                .arg(round1(reserve))));
    qInfo().noquote() << "sequence:" << spec << "·" << sq->rounds << "round(s)" << (sq->every > 0 ? QString("every %1 s").arg(sq->every) : QString())
                      << "· level" << sq->level << "· sweep" << (sq->sweepOn ? sweepSpec : QString("off")) << "· centre" << sq->centre
                      << QString("· %1 GB of %2 free").arg(round1(needGB)).arg(round1(freeGB));
    sq->roundClock.start();
    sq->done = [this, done](const QJsonObject& r) {
        setProgress({});
        done(r);
    };
    sequenceStep(sq);
}

void Automation::sequenceStep(const std::shared_ptr<Sequence>& sq) {
    if (sq->at >= sq->filters.size()) {
        // a round is through: the next one, when its time has come
        if (sq->round + 1 >= sq->rounds) return sq->done({{"ok", true}, {"filters", sq->results}, {"rounds", sq->rounds}});
        ++sq->round, sq->at = 0, sq->stage = 0;
        const qint64 wait = std::llround(sq->every * 1000) - sq->roundClock.elapsed();
        if (wait > 0) {
            setProgress(QJsonObject{{"running", "sequence"},
                                    {"step", "wait"},
                                    {"round", sq->round},
                                    {"rounds", sq->rounds},
                                    {"at", QDateTime::currentDateTime().addMSecs(wait).toString("HH:mm:ss")}});
            const Op op = Op::begin(this, [this, sq](const QJsonObject& r) {
                if (!r["ok"].toBool()) {   // stopped while it waited
                    QJsonObject failed = r;
                    failed["at"] = QString("waiting for round %1").arg(sq->round + 1);
                    failed["filters"] = sq->results;
                    return sq->done(failed);
                }
                sq->roundClock.restart();
                sequenceStep(sq);
            });
            QTimer::singleShot(wait, op.ctx, [op] { op.finish({{"ok", true}}); });
            return;
        }
        sq->roundClock.restart();
    }
    const auto& f = sq->filters[sq->at];
    // filter, centre, expose, sweep, expose (focus sharpens the limb), centre, record
    static const char* const kStages[] = {"filter", "centre", "expose", "sweep", "expose", "centre", "record"};
    const int stage = sq->stage;
    if (stage == 0) {
        sq->current = QJsonObject{{"filter", f.name}};
        if (sq->rounds > 1) sq->current["round"] = sq->round + 1;
    }
    if (stage >= 7) {
        sq->results.append(sq->current);
        ++sq->at, sq->stage = 0;
        return sequenceStep(sq);
    }
    const QString what = kStages[stage];
    setProgress(QJsonObject{{"running", "sequence"},
                            {"filter", f.name},
                            {"step", what},
                            {"done", sq->at},
                            {"of", static_cast<int>(sq->filters.size())},
                            {"round", sq->round},
                            {"rounds", sq->rounds}});
    auto next = [this, sq, what, name = f.name](const QJsonObject& r) {
        if (!r["ok"].toBool()) {
            QJsonObject failed = r;
            failed["at"] = name + ": " + what;
            if (!sq->current.isEmpty()) sq->results.append(sq->current);
            failed["filters"] = sq->results;
            return sq->done(failed);
        }
        if (what == "expose" && r.contains("value")) sq->current["exposure"] = r["value"], sq->current["peak"] = r["peak"], sq->exposure[name] = r["value"].toDouble();
        if (what == "sweep" && r.contains("position")) sq->current["focus"] = r["position"], sq->focus[name] = r["position"].toInt();
        if (what == "centre" && r.contains("dx")) sq->current["dx"] = r["dx"], sq->current["dy"] = r["dy"];
        if (what == "record") sq->current["recording"] = r["recording"];
        ++sq->stage;
        sequenceStep(sq);
    };
    const QJsonObject skipped{{"ok", true}};
    // After the first round the exposure and the focus found for a filter are put back as they were found, which
    // takes a moment where finding them takes a minute: a round every so many seconds can then be kept to.
    const bool known = sq->round > 0 && !sq->again;
    if (what == "filter") return f.name == "-" ? next(skipped) : set("Filter", f.name, next);
    if (what == "centre") return sq->centre == "off" ? next(skipped) : centre({{"by", sq->centre}}, next);
    if (what == "expose") {
        if (sq->level == 0) return next(skipped);
        if (known && sq->exposure.contains(f.name))
            return stage == 2 ? set("Exposure", QString::number(sq->exposure[f.name], 'f', 0), next) : next(skipped);
        return expose({{"level", sq->level}}, next);
    }
    if (what == "sweep") {
        if (!sq->sweepOn) return next(skipped);
        if (known && sq->focus.contains(f.name)) return set("Focus", QString::number(sq->focus[f.name]), next);
        return sweep(sq->range, sq->step, sq->frames, next);
    }
    if (sq->steady > 0) {
        QJsonObject waiting = progress_;
        waiting["step"] = "steady";   // (the gate makes it "record" when the air lets it)
        setProgress(waiting);
        return gate({{"level", sq->steady}, {"wait", sq->steadyWait}, {"frames", static_cast<double>(f.frames)}, {"seconds", f.seconds}}, next);
    }
    record(f.frames, f.seconds, next);
}

// ================================================================ stopping

void Automation::stop() {
    const bool slewing = progress_.value("running").toString() == "goto";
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
    if (slewing && w_.mountDevice().ready()) w_.mountDevice().abort();   // (a goto: the mount stops where it is)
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
    if (what == "goto") return "Going to " + progress_.value("to").toString();
    if (what == "drift") return QString("Measuring the drift: %1 s left").arg(progress_.value("left").toInt());
    if (what == "mosaic") {
        const QString step = progress_.value("step").toString();
        return QString("Mosaic of the %1 · tile %2 of %3 · %4")
            .arg(progress_.value("body").toString())
            .arg(progress_.value("tile").toInt() + 1)
            .arg(progress_.value("of").toInt())
            .arg(step == "goto" ? "going there" : step == "settle" ? "settling" : "recording");
    }
    if (what == "gate")
        return QString("Waiting for steady air: %1, %2 % wanted")
            .arg(progress_.contains("now") ? QString("now %1 % of the best").arg(std::lround(progress_.value("now").toDouble() * 100)) : QString("still watching"))
            .arg(std::lround(progress_.value("level").toDouble() * 100));
    if (what == "centre") return progress_.value("by").toString() == "mount" ? "Centring the target with the mount" : "Centring the frame on the target";
    if (what == "sequence") {
        const QString step = progress_.value("step").toString();
        const int rounds = progress_.value("rounds").toInt(1), round = progress_.value("round").toInt();
        if (step == "wait")
            return QString("Sequence · round %1 of %2 starts at %3").arg(round + 1).arg(rounds).arg(progress_.value("at").toString());
        const QString doing = step == "filter"   ? "turning the wheel"
                              : step == "centre" ? "centring"
                              : step == "expose" ? "setting the exposure"
                              : step == "sweep"  ? "focusing"
                              : step == "record" ? "recording"
                              : step == "steady" ? "waiting for steady air"
                                                 : step;
        const QString filter = progress_.value("filter").toString();
        return QString("Sequence · %1%2 (%3 of %4) · %5")
            .arg(rounds > 1 ? QString("round %1 of %2 · ").arg(round + 1).arg(rounds) : QString())
            .arg(filter == "-" ? QString("recording") : filter)
            .arg(progress_.value("done").toInt() + 1)
            .arg(progress_.value("of").toInt())
            .arg(doing);
    }
    return what;
}

}  // namespace slopcap::app
