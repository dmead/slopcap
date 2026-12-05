// The things a script asks of SlopCap that take a while, each answered once with a JSON object when it is over
// ({"ok": true, ...} or {"ok": false, "error": WHY}): a wheel turned, a focuser moved, a sweep, a recording, and what
// is built from those and from measuring the frames (analysis/disc.hpp):
//   expose    the exposure for which the target's brightest part is at a given level
//   centre    the target's disc in the middle of the frame, by moving the frame on the sensor or the mount under it
//             ("auto": the frame where it can move, the mount under a frame that is the whole sensor)
//   sequence  filter by filter: turn the wheel, centre, expose, focus, expose, centre, record so many frames
// They go on if whoever asked goes away; stop() ends whatever is running. The window has one of these: its own
// buttons (Auto exposure, Centre) and the control port (app/control_port.hpp) ask it, and its strip under the header
// says what runs (describe()) with a Stop.
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPair>
#include <QPointF>
#include <QString>

#include <functional>
#include <memory>

namespace slopcap::app {

class MainWindow;

class Automation : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(const QJsonObject&)>;

    explicit Automation(MainWindow& window, QObject* parent = nullptr);

    /// One named thing (MainWindow::setNamed), answered when it has finished.
    void set(const QString& name, const QString& value, const Done& done);
    /// Several, in order; stops at the first that can't be done ("at": its name).
    void setAll(QList<QPair<QString, QString>> todo, const Done& done, QJsonObject sofar = {});
    void record(quint64 frames, double seconds, const Done& done);   ///< answered when it is saved
    void recordStop(const Done& done);
    void sweep(int range, int step, int frames, const Done& done);   ///< answered when the focuser is where it sent it
    void waitFor(const QStringList& devices, double seconds, const Done& done);
    /// The levels and the disc over `frames` frames (the middle one of each number), from `afterMs` on.
    void measure(int frames, int afterMs, const Done& done);
    /// request: level (0.8), control ("Exposure"), tolerance (0.03).
    void expose(const QJsonObject& request, const Done& done);
    /// request: by ("roi", "mount": guide pulses, or "auto"), tolerance (pixels: 8), seconds (the most a mount may
    /// take: 180).
    void centre(const QJsonObject& request, const Done& done);
    /// request: arg or filters ("L:10000,R:3334"), level (0.8; 0: leave the exposure), sweep ("150/15/30"; "off"),
    /// centre ("roi", "mount", "off"), reserve (GB of disk to leave free: 10).
    void sequence(const QJsonObject& request, const Done& done);
    /// End whatever is running: each is answered "stopped", a sweep puts the focuser back, a recording is saved.
    void stop();
    QJsonObject progress() const;   ///< what is running, for status ({} when nothing)
    bool busy() const { return !progress_.isEmpty(); }
    QString describe() const;       ///< ... in words, for the window's strip ("" when nothing)

signals:
    void changed();                 ///< what is running changed: it began, a sequence went a step on, it ended

private:
    friend struct AutomationOp;
    struct Calibration {   ///< how the picture moves with the mount: sensor pixels per millisecond of guide pulse
        bool valid = false;
        QPointF east, north;
    };
    struct MountCentre;   ///< one centring by the mount, as it goes
    struct Sequence;      ///< one sequence, as it goes
    void exposeStep(const QString& control, double level, double tolerance, int iteration, const Done& done);
    void centreByRoi(double tolerance, const Done& done);
    void centreByMount(double tolerance, double seconds, const Done& done);
    void mountLocate(const std::shared_ptr<MountCentre>& st, const std::function<void(QPointF at, QPointF target)>& then);
    void mountCalibrate(const std::shared_ptr<MountCentre>& st, QPointF from);
    void mountCorrect(const std::shared_ptr<MountCentre>& st);
    void pulseAndWait(int eastMs, int northMs, const Done& then);   ///< negative: west, south
    void sequenceStep(const std::shared_ptr<Sequence>& sq);
    int exposureSettleMs() const;   ///< how long until frames are ones exposed after a change made now
    void setProgress(const QJsonObject& p);
    /// `done`, with `what` said to be running until it is answered; as it is when something larger runs already
    /// (a sequence says what it is doing itself).
    Done shown(const QJsonObject& what, const Done& done);

    MainWindow& w_;
    QHash<quint64, Done> active_;   ///< what waits for something, to be answered by stop()
    quint64 ids_ = 0;
    Calibration calibration_;
    QJsonObject progress_;
};

}  // namespace slopcap::app
