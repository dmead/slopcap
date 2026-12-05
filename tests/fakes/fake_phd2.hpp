// A fake PHD2 for the tests of the link to it (src/devices/phd2.*) and of the Guiding page: a server on a port of its
// own on this computer that speaks as the PHD2 wiki's "EventMonitoring" page says PHD2 does. It greets a client with
// Version, what it has (lock position, star, calibration) and AppState; answers the methods the link uses (JSON-RPC,
// a line each way) and "method not found" for the rest; and, once told to guide, goes through what the page lists
// for `guide`: looping, a star picked, calibration if it has none, StartGuiding, then a GuideStep per frame with the
// offsets the test gave it, Settling per frame while it settles, and SettleDone. On command it loses the star, shows
// an alert, answers a method with an error, answers nothing at all, or drops its clients.
// The page fixes the methods, their params and the events; where it leaves PHD2's behaviour open (the words of its
// errors, the state after stop_capture with a star still selected) the fake does what PHD2 2.6's source does, as noted.
// It runs on the test's own event loop: nothing happens while the test doesn't pump it.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QTcpServer>
#include <QTimer>

#include <map>
#include <optional>
#include <vector>

class QTcpSocket;

namespace slopcap::test {

class FakePhd2 : public QObject {
public:
    /// Listens at once, on a free port of its own; or on the one named (PHD2's 4400), where that is free.
    explicit FakePhd2(quint16 port = 0, QObject* parent = nullptr);
    ~FakePhd2() override;

    bool listening() const { return server_.isListening(); }
    quint16 port() const { return port_; }
    QString address() const { return QString("127.0.0.1:%1").arg(port_); }
    void shutDown();                 ///< as PHD2 closing: its clients dropped and nothing listening any more
    void drop();                     ///< its clients dropped; it still listens (the server switched off and on)
    int clients() const { return static_cast<int>(clients_.size()); }

    // ---- what this PHD2 is: set before a client connects, or any time
    QString version = "2.6.13", subver = "dev4";
    QString profile = "Fake scope";
    bool equipment = true;                     ///< all its equipment is connected
    std::optional<double> pixelScale = 2.0;    ///< arcsec per pixel; nullopt: it doesn't know (answers null)
    bool calibrated = true;                    ///< false: `guide` calibrates first
    bool greets = true;                        ///< false: it says nothing to a new client (some other server)
    QByteArray greeting;                       ///< non-empty: sent to a new client instead of PHD2's events
    /// Put it in a state as it is found on connecting ("Stopped", "Looping", "Guiding", "Paused", ...), without events.
    void setState(const QString& state);
    QString state() const { return state_; }
    std::optional<QPointF> lock() const { return lock_; }
    bool settling() const { return settleLeft_ >= 0; }

    // ---- its frames
    int frameMs = 20;                          ///< a frame every so often while it loops, calibrates or guides (taken up at the next frame)
    std::vector<QPointF> offsets{{0, 0}};      ///< the guide steps' RA and Dec distances, pixels, gone through in turn
    double snr = 25.0;
    int settleFrames = 3;                      ///< the frames a settle takes
    QString settleError;                       ///< non-empty: settles end with this error instead of well
    int guideFrames() const { return frame_; }           ///< frames of this guiding run so far
    int sent(const QString& event) const;                ///< how many events of that name it has sent

    // ---- on command
    void loseStar(const QString& status = "Star lost - low SNR");   ///< every frame is a StarLost from now on
    void findStar();                                                ///< ... until this
    void alert(const QString& msg, const QString& type = "warning");
    void failNext(const QString& method, int code, const QString& message);   ///< the next such request: this error
    bool mute = false;                         ///< requests are taken in and never answered
    void send(QJsonObject event);              ///< an event to every client (Timestamp, Host and Inst added)
    void sendRaw(const QByteArray& bytes);     ///< bytes as they are, to every client

    // ---- what it was asked
    QList<QJsonObject> requests;               ///< every request, as it came
    int count(const QString& method) const;
    QJsonObject last(const QString& method) const;   ///< the last request of that method (empty: none)

private:
    void greet(QTcpSocket* client);
    void read(QTcpSocket* client);
    void handle(QTcpSocket* client, const QByteArray& line);
    /// A method's result, or an error (`code` non-zero, `message`).
    QJsonValue call(const QString& method, const QJsonValue& params, int& code, QString& message);
    void tick();                               ///< a frame
    void startCapture();
    void stopCapture(const QString& state);
    void beginSettle();
    void endSettle(const QString& error);
    void startGuiding();
    void write(QTcpSocket* client, const QJsonObject& o);

    QTcpServer server_;
    quint16 port_ = 0;
    QList<QTcpSocket*> clients_;
    std::map<QTcpSocket*, QByteArray> buffers_;
    QTimer timer_;
    QString state_ = "Stopped", beforePause_;
    bool star_ = false, lost_ = false, guideAsked_ = false;
    QString lostStatus_;
    std::optional<QPointF> lock_;
    int loopFrame_ = 0, frame_ = 0, calibrationLeft_ = 0;
    int settleLeft_ = -1, settleTotal_ = 0, settleDropped_ = 0;   ///< settleLeft_ < 0: not settling
    double settleSeconds_ = 0;
    std::map<QString, QJsonObject> failures_;
    std::map<QString, int> sent_;
};

}  // namespace slopcap::test
