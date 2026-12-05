// A link to PHD2, the guiding program most people already run beside their capture program: SlopCap sees what PHD2 is
// doing and steers it (start and stop guiding, pause, dither, move the lock position) instead of guiding by itself
// and fighting PHD2 for the mount.
//
// PHD2 has a server for this (Tools > Enable Server; TCP port 4400, a second PHD2 on the same computer takes 4401,
// and so on). This is built to its documentation, the page "EventMonitoring" of the PHD2 project's wiki
// (github.com/OpenPHDGuiding/phd2/wiki/EventMonitoring, message protocol version 1, as it stood in December 2026):
//   events     one JSON object per line (CR LF) for everything that happens: Version first, then what PHD2 is doing
//              (AppState), a GuideStep per frame while it guides, Settling and SettleDone after `guide` and `dither`,
//              StarLost, Paused, Resumed, LockPositionSet, Alert and more;
//   requests   JSON-RPC 2.0, a line each way: {"method":"guide","params":{...},"id":7} is answered once, by
//              {"jsonrpc":"2.0","result":0,"id":7} or {"jsonrpc":"2.0","error":{"code":1,"message":"..."},"id":7}.
// Every request made here is answered exactly once through its callback while the Phd2 lives: with PHD2's result,
// with PHD2's error, or with why there was no answer (not connected, PHD2 went away, no reply in time). Callbacks run
// from the event loop, never from inside the call that made the request.
//
// What PHD2 is doing: the page says AppState comes only once, on connecting, and gives the table by which a client
// keeps up from the other events (GuideStep: Guiding, StarLost: LostLock, ...). The table is followed; for the events
// it leaves out (Resumed, GuidingStopped, a star selected, calibration over) PHD2 is asked with get_app_state.
//
// The RMS is what PHD2's own graph calls RMS error: the scatter of the star about its mean place (a standard
// deviation) in RA and in Dec over the last so many steps, their total the two combined, and the steps taken while
// PHD2 was settling after a dither or a start left out. So the numbers agree with the ones in PHD2's window.
//
// Reconnecting is the caller's business: a connection that fails or drops is said once, in plain words (failed()),
// and nothing is tried again. No timer runs while nothing is connected.
#pragma once

#include <QByteArray>
#include <QDeadlineTimer>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QTcpSocket>
#include <QTimer>

#include <deque>
#include <functional>
#include <map>
#include <optional>

namespace slopcap::devices {

class Phd2 : public QObject {
    Q_OBJECT
public:
    static constexpr quint16 kDefaultPort = 4400;
    static constexpr std::size_t kKeepSteps = 1000;   ///< the guide steps kept

    /// What PHD2 is doing, by its own names (the AppState event). Unknown: not connected, or not said yet.
    enum class State { Unknown, Stopped, Selected, Calibrating, Guiding, LostLock, Paused, Looping };
    Q_ENUM(State)
    static QString stateName(State s);   ///< "Guiding", "LostLock", ...: as PHD2 spells them ("" for Unknown)

    /// A request's answer.
    struct Reply {
        bool ok = false;
        QJsonValue result;   ///< what PHD2 answered (ok)
        int code = 0;        ///< PHD2's error code (not ok); 0: PHD2 never answered
        QString error;       ///< why not, in words: PHD2's own message, or why there was no answer
    };
    using Callback = std::function<void(const Reply&)>;

    /// When PHD2 is to call guiding steady, for `guide` and `dither`: the star within `pixels` of the lock position
    /// for `time` seconds, given up after `timeout` seconds. (PHD2 counts both times in whole seconds.)
    struct Settle {
        double pixels = 1.5;
        double time = 10;
        double timeout = 60;
    };

    /// One frame of guiding (the GuideStep event: a line of PHD2's guide log).
    struct GuideStep {
        int frame = 0;                       ///< counts from 1 each time guiding starts
        double time = 0;                     ///< seconds since guiding started
        double dx = 0, dy = 0;               ///< the star's offset from the lock position on the guide camera, pixels
        double ra = 0, dec = 0;              ///< the same along the mount's axes (RADistanceRaw, DECDistanceRaw), pixels
        double raGuide = 0, decGuide = 0;    ///< what the guide algorithms made of it, pixels
        int raPulse = 0, decPulse = 0;       ///< the guide pulses sent, ms (0: none)
        QString raDirection, decDirection;   ///< "East" or "West", "North" or "South" ("" without a pulse)
        double starMass = 0, snr = 0, hfd = 0;
        double avgDist = 0;                  ///< PHD2's smoothed guide distance, pixels
        bool raLimited = false, decLimited = false;   ///< the pulse was cut to PHD2's Max RA / Max Dec setting
        int errorCode = 0;                   ///< the star finder's (1 saturated, 2 low SNR, ...; 0 none)
        bool settling = false;               ///< taken while PHD2 settled (after a start or a dither): not in the RMS
    };

    /// The scatter of the star over some steps, in guide camera pixels and, with PHD2's pixel scale known, arcseconds.
    struct Rms {
        int steps = 0;                       ///< the steps it is over (0: none yet, and the rest is 0)
        double ra = 0, dec = 0, total = 0;   ///< pixels
        std::optional<double> raArcsec, decArcsec, totalArcsec;
    };

    /// Where a PHD2 is, as typed: "localhost", "localhost:4400", "192.168.1.20:4401", "[::1]:4400". nullopt: no host,
    /// or no port number after the colon.
    struct Address {
        QString host;
        quint16 port = kDefaultPort;
    };
    static std::optional<Address> parseAddress(const QString& text);

    explicit Phd2(QObject* parent = nullptr);
    ~Phd2() override;

    /// Connect (letting go of a connection there is). Connected means PHD2 has said its Version: connectedChanged(true)
    /// then, and the facts below fill in over the next moments (changed()). When it can't be done: failed(why).
    void connectToPhd2(const QString& host, quint16 port = kDefaultPort);
    void disconnectFromPhd2();                         ///< on purpose: no failed(), lastError() empty
    bool isConnected() const { return phase_ == Phase::Connected; }
    bool isConnecting() const { return phase_ == Phase::Connecting || phase_ == Phase::Greeting; }
    QString host() const { return host_; }
    quint16 port() const { return port_; }
    QString where() const;                             ///< "localhost"; with the port when it isn't 4400: "localhost:4401"
    /// Why the last connection failed or ended, in plain words; empty while all is well or after a disconnect on purpose.
    QString lastError() const { return lastError_; }

    // ---- what PHD2 said about itself (all unknown again once the connection is gone)
    QString version() const { return version_; }       ///< "2.6.13dev4": PHD2's version and sub-version ("" not connected)
    int messageVersion() const { return msgVersion_; }  ///< of the event messages (1)
    State state() const { return state_; }
    bool settling() const { return settling_; }         ///< between `guide` or a dither and its SettleDone
    std::optional<bool> equipmentConnected() const { return equipment_; }   ///< all of PHD2's equipment is connected
    std::optional<double> pixelScale() const { return scale_; }             ///< arcseconds per guide camera pixel
    std::optional<QPointF> lockPosition() const { return lock_; }           ///< guide camera pixels; nullopt: none set
    QString profile() const { return profile_; }        ///< the equipment profile's name
    std::optional<double> snr() const { return snr_; }  ///< the guide star's, at the last frame that said
    QString starLostStatus() const { return lostStatus_; }   ///< what PHD2 said when it last lost the star

    // ---- requests (PHD2's method names in brackets). `done` is optional everywhere.
    /// Any method of PHD2's, with its params as the documentation gives them (an array or an object; none: leave it
    /// out). Returns the request's id (0: not connected, and `done` hears that).
    int request(const QString& method, const QJsonValue& params = {}, Callback done = {});
    /// Start guiding [guide]: PHD2 starts looping, picks a star and calibrates as needed, guides, and waits until it
    /// is steady. It answers at once; settleDone() says later how it went (PHD2 promises one for every `guide` it
    /// accepted). While it already guides, this only settles again.
    void guide(const Settle& settle, bool recalibrate = false, Callback done = {});
    void stopCapture(Callback done = {});               ///< stop looping and guiding [stop_capture]
    void loop(Callback done = {});                      ///< start looping exposures; while guiding: stop guiding, keep looping [loop]
    /// Pause or resume [set_paused]. Paused, PHD2 keeps taking frames but sends the mount nothing; `full`: no frames either.
    void setPaused(bool paused, bool full = false, Callback done = {});
    /// Shift the lock position at random by up to `pixels` (times PHD2's own dither scale) in RA and Dec, or in RA
    /// alone, and settle [dither]. settleDone() follows. PHD2 refuses while an earlier settle is still on.
    void dither(double pixels, bool raOnly, const Settle& settle, Callback done = {});
    /// Move the lock position [set_lock_position]. `exact`: to exactly there; false: to the star PHD2 finds near there.
    void setLockPosition(double x, double y, bool exact = true, Callback done = {});
    void setEquipmentConnected(bool connected, Callback done = {});   ///< connect or disconnect all of PHD2's equipment [set_connected]
    /// Ask PHD2 again for what it has no event for (state, equipment, pixel scale, profile, lock position). Done by
    /// itself on connecting and when PHD2 says its settings changed; the equipment is asked every few seconds.
    void refresh();

    // ---- guide steps
    const std::deque<GuideStep>& steps() const { return steps_; }   ///< oldest first; a new guiding run starts afresh
    /// The RMS over the last `lastSteps` steps (0: all that are kept), those taken while settling left out.
    Rms rms(int lastSteps = 0) const;
    void clearSteps();

    void setPollInterval(int ms);     ///< how often the equipment is asked after while connected (5 s)
    void setRequestTimeout(int ms);   ///< how long a request waits for its answer (30 s)
    void setConnectTimeout(int ms);   ///< how long connecting, and then PHD2's first word, may take (10 s each)

signals:
    void connectedChanged(bool connected);
    /// The connection could not be made, or was lost (PHD2 closed, the network went): why, in plain words. It comes
    /// from the event loop, with everything already let go of: a slot may connect again there and then.
    void failed(const QString& why);
    void stateChanged(slopcap::devices::Phd2::State state);
    void guideStep(const slopcap::devices::Phd2::GuideStep& step);
    void starLost(const QString& status);   ///< a frame without the star (state() is LostLock until a step finds it)
    /// While settling, per frame: the star's distance from the lock position (pixels), how long it has been within
    /// the tolerance, the time asked for (seconds), and whether the star was found in this frame.
    void settlingProgress(double distance, double time, double settleTime, bool starLocked);
    void settleDone(bool ok, const QString& why);   ///< how a `guide` or a dither ended; `why` when not ok
    void dithered(double dx, double dy);    ///< the lock position was shifted (anyone's dither), pixels
    void alert(const QString& text, const QString& type);   ///< PHD2 showed a message: "info", "question", "warning", "error"
    void eventReceived(const QString& name, const QJsonObject& attributes);   ///< every event as it came, these and the rest
    void changed();                         ///< something above reads differently now (after any of the others, too)

private:
    enum class Phase { Idle, Connecting, Greeting, Connected };
    struct Pending {
        QString method;
        Callback done;
        QDeadlineTimer deadline;
        quint64 heardWhenSent = 0;
    };
    void onSocketConnected();
    void onSocketError(QAbstractSocket::SocketError error);
    void onSocketDisconnected();
    void onReadyRead();
    void onConnectTimeout();
    void onRequestTimeout();
    void handleLine(const QByteArray& line);
    void handleEvent(const QJsonObject& e);
    void handleReply(const QJsonObject& o);
    void handleGuideStep(const QJsonObject& e);
    /// The connection is over: everything forgotten, every pending request answered with `why` (or "disconnected"),
    /// and, when there is a `why`, failed(why).
    void drop(const QString& why);
    void fail(const QString& why);     ///< the connection ended by itself: dropped with `why`, from the event loop
    void answerLater(Callback done, const QString& why);
    void armRequestTimer();
    void setState(State s);
    void setSettling(bool on);
    void askState();
    void askEquipment();
    void askScale();
    void askProfile();
    void askLock();
    void settleRequest(const QString& method, const QJsonObject& params, Callback done);

    QTcpSocket socket_;
    QTimer* connectTimer_ = nullptr;   ///< running while connecting and until PHD2's Version
    QTimer* requestTimer_ = nullptr;   ///< running while a request waits for its answer
    QTimer* pollTimer_ = nullptr;      ///< running while connected
    int connectMs_ = 10000, requestMs_ = 30000;
    Phase phase_ = Phase::Idle;
    bool failing_ = false;             ///< fail() was called: the drop is on its way
    quint64 session_ = 0;              ///< counts connections made and ended: what a callback did is seen by it
    QString host_;
    quint16 port_ = kDefaultPort;
    QString lastError_;
    QByteArray buffer_;
    quint64 heard_ = 0;                ///< lines received on this connection
    int nextId_ = 1;
    std::map<int, Pending> pending_;

    QString version_;
    int msgVersion_ = 0;
    State state_ = State::Unknown;
    bool settling_ = false;
    bool ditherStarted_ = false;       ///< the next step is the first after a dither
    quint64 settlesDone_ = 0;          ///< SettleDone events seen
    std::optional<bool> equipment_;
    std::optional<double> scale_;
    std::optional<QPointF> lock_;
    QString profile_;
    std::optional<double> snr_;
    QString lostStatus_;
    std::deque<GuideStep> steps_;
};

}  // namespace slopcap::devices
