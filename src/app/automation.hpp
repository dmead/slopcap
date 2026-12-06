// The things a script asks of SlopCap that take a while, each answered once with a JSON object when it is over
// ({"ok": true, ...} or {"ok": false, "error": WHY}): a wheel turned, a focuser moved, a sweep, a recording, and what
// is built from those and from measuring the frames (analysis/disc.hpp):
//   expose    the exposure for which the target's brightest part is at a given level
//   centre    the target's disc in the middle of the frame, by moving the frame on the sensor or the mount under it
//             ("auto": the frame where it can move, the mount under a frame that is the whole sensor)
//   sequence  filter by filter: turn the wheel, centre, expose, focus, expose, centre, record so many frames or so
//             long; the whole list so many times, a round every so many seconds (timed sets for WinJUPOS)
//   goto      the mount to a body by its name (or to a place), refused below the horizon; sync: "you point at this
//             body now"; track: tracking on and off, the mount's rates, and a body's own motion against the stars
//             followed with the mount's rate offsets, kept up to date while it goes on
//   mosaic    the Moon or the Sun in tiles: the mount to each tile's place in turn, a moment to settle, a recording
//             of each, named and noted as the tile it is (analysis/mosaic.hpp lays them out)
//   drift     drift alignment: the target watched for a while as the mount tracks it, its drift in declination
//             turned into how far the polar axis is off and which way to turn it (analysis/align.hpp)
//   gate      a recording started when the air is steady: the live sharpness (app/seeing.hpp) up to a share of
//             the best of the last minutes
//   hold      the target kept in the middle from then on: looked at every couple of seconds and brought back when it
//             has drifted off, by the frame moved on the sensor (between recordings) or by the mount's guide pulses
//             (during them too). Not one of the things that end: it goes on beside the others until it is turned
//             off, and steps aside while one of them centres.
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
#include <optional>

class QTimer;

namespace slopcap::app {

class MainWindow;

class Automation : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(const QJsonObject&)>;

    explicit Automation(MainWindow& window, QObject* parent = nullptr);
    ~Automation() override;

    /// One named thing (MainWindow::setNamed), answered when it has finished.
    void set(const QString& name, const QString& value, const Done& done);
    /// Several, in order; stops at the first that can't be done ("at": its name).
    void setAll(QList<QPair<QString, QString>> todo, const Done& done, QJsonObject sofar = {});
    void record(quint64 frames, double seconds, const Done& done);   ///< answered when it is saved
    void recordStop(const Done& done);
    void sweep(int range, int step, int frames, const Done& done);   ///< answered when the focuser is where it sent it
    void waitFor(const QStringList& devices, double seconds, const Done& done);
    /// The levels and the disc over `frames` frames (the middle one of each number), from `afterMs` on; and "centre",
    /// where the target is for what keeps it in the middle: its disc's centre, else the middle of its lit part (a
    /// ringed planet has no limb that fits a circle).
    void measure(int frames, int afterMs, const Done& done);
    /// request: level (0.8), control ("Exposure"), tolerance (0.03).
    void expose(const QJsonObject& request, const Done& done);
    /// request: by ("roi", "mount": guide pulses, or "auto"), tolerance (pixels: 8), seconds (the most a mount may
    /// take: 180).
    void centre(const QJsonObject& request, const Done& done);
    /// request: arg or filters ("L:10000,R:3334": frames; "R:30s": seconds; the filter "-": none asked for, the
    /// Filter box is left alone), level (0.8; 0: leave the exposure), sweep ("150/15/30"; "off"), centre ("roi",
    /// "mount", "off"), reserve (GB of disk to leave free: 10), rounds (times through the filters: 1), every
    /// (seconds from one round's start to the next's; 0: one after the other), again ("yes": each round finds the
    /// exposure and the focus anew; else the first round's are put back for each filter, which takes a moment),
    /// steady (0: record at once; else each recording waits for the air as gate() does, at that level, up to
    /// steadyWait seconds: 300).
    void sequence(const QJsonObject& request, const Done& done);
    /// request: level (0.85: the share of the last minutes' best sharpness to wait for), wait (seconds to wait at
    /// most: 600), frames or seconds (else the Capture tab's limit; with none of the three, refused: a recording the
    /// air starts has to end by itself). Answered when the recording is saved, with "seeing", the share it began at.
    void gate(const QJsonObject& request, const Done& done);
    /// request: seconds (how long to watch: 120), every (seconds between looks: 2). Needs the mount (where it points
    /// says what the drift means), the site, and the image scale (the focal length in Options); which way north is in
    /// the picture is learnt from the mount's guide pulses first, centring the target, where it isn't known yet.
    /// Answered with northRate and eastRate (arcseconds a minute, the target's own motion taken out), rateError,
    /// scatter, samples, hourAngle, altitude, place, east / low / azimuthTurn (arcminutes), advice, and points: the
    /// target's [seconds, arcseconds north] for a graph.
    void drift(const QJsonObject& request, const Done& done);
    /// request: arg or body ("Moon" or "Sun"; else the target, if it is one of them), overlap (0.2), frames or seconds
    /// a tile (else the Capture tab's limit, else 500 frames), settle (seconds after each slew: 3), turned ("yes": the
    /// camera's long side along declination), margin (0.03), sun=yes for the Sun, reserve (GB to leave free: 10). The
    /// field is the frame as it is now. Answered with tiles: for each its row, column, east, north (arcseconds from the
    /// disc's centre), ra, dec and recording; and rows, columns, body.
    void mosaic(const QJsonObject& request, const Done& done);
    /// The tiles a mosaic of `body` would have now, with these (as mosaic() takes them): fieldWidth, fieldHeight,
    /// diameter (arcseconds), rows, columns, tiles [[east, north, row, column] ...]; or ok false and why not.
    QJsonObject mosaicPlan(const QJsonObject& request) const;
    /// request: arg "on" or "off" (none: how it is doing), by ("auto": the frame where it can move and no recording
    /// runs, else the mount; "roi"; "mount"), tolerance (pixels off the middle that are let be; 0: 4 % of the frame's
    /// smaller side, 8 at least), period (seconds between looks: 2). Answered at once, or, where the mount's way
    /// with the picture has to be learnt first, after it has centred the target once.
    void hold(const QJsonObject& request, const Done& done);
    /// request: arg, a body's name as the sky list has them ("Jupiter"; app/sky.hpp), or ra= (hours) and dec=
    /// (degrees) of date. Refused while parked, below the horizon where the site is known, and for the Sun unless
    /// sun=yes says a solar filter is on. Answered when the slew has ended; the tracking rate is then the body's kind
    /// where the mount has it (lunar for the Moon, solar for the Sun, sidereal for the rest).
    void goTo(const QJsonObject& request, const Done& done);
    /// request: arg, a body's name: "the mount points at it now" (it was just centred in the camera); or ra= (hours)
    /// and dec= (degrees) of date, with arg as the name to say (a star).
    void sync(const QJsonObject& request, const Done& done);
    /// request: arg "on" or "off", one of the mount's rates ("sidereal", "lunar", "solar", "king"), or "target": the own
    /// motion against the stars of body= (else the body last gone to or synced on) followed with the mount's rate
    /// offsets, sent again every half minute. None: how it is tracking.
    void track(const QJsonObject& request, const Done& done);
    QString following() const;       ///< the body whose own motion the mount follows ("" none)
    /// The camera's angle on the sky (analysis::cameraAngle: where the picture's top points, from north through east),
    /// from how the picture moved when the mount was pulsed; none until Centre, Hold or Align has learnt it.
    std::optional<double> cameraAngle() const;
    bool holding() const;
    QJsonObject holdState() const;   ///< {} while off: else by, state, dx, dy, corrections
    QString describeHold() const;    ///< ... in words, for the window ("" while off)
    /// End whatever is running: each is answered "stopped", a sweep puts the focuser back, a recording is saved.
    /// (A hold stays on: it is turned off by name.)
    void stop();
    QJsonObject progress() const;   ///< what is running, for status ({} when nothing)
    bool busy() const { return !progress_.isEmpty(); }
    QString describe() const;       ///< ... in words, for the window's strip ("" when nothing)

signals:
    void changed();                 ///< what is running changed: it began, a sequence went a step on, it ended
    void holdChanged();             ///< the hold was turned on or off, or has something else to say
    void followChanged();           ///< the mount began or stopped following a body's own motion

private:
    friend struct AutomationOp;
    struct Calibration {   ///< how the picture moves with the mount: sensor pixels per millisecond of guide pulse
        bool valid = false;
        QPointF east, north;
    };
    struct MountCentre;   ///< one centring by the mount, as it goes
    struct Hold;          ///< the hold, while it is on
    void followNow();     ///< the followed body's rates, to the mount
    void followOff();
    void holdOff(const QString& why);
    void holdLook();                                             ///< one look, and what it calls for
    void holdEnd(const QString& state);                          ///< a look is over
    QString holdWay() const;                                     ///< "roi", "mount", or "" (nothing can move)
    void holdByFrame(const QJsonObject& disc, double error);
    void holdByMount(double dx, double dy, double error, double tolerance);
    struct Sequence;      ///< one sequence, as it goes
    struct Mosaic;        ///< one mosaic, as it goes
    void mosaicStep(const std::shared_ptr<Mosaic>& mo);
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
    std::unique_ptr<Hold> hold_;
    QString followBody_;             ///< the body whose motion the mount follows ("" none)
    QString lastBody_;               ///< the body last gone to or synced on
    QTimer* followTimer_ = nullptr;
};

}  // namespace slopcap::app
