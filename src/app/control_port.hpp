// The control port: a running SlopCap done things to from outside, by a script or another program, instead of by
// starting a new SlopCap for every step or clicking in its window. A local socket (a named pipe on Windows) that only
// this user's programs on this computer can open; nothing listens on the network.
//
// One JSON object a line each way. A request is {"cmd": NAME, ...}; the answer comes when the thing is done (the wheel
// has arrived, the sweep has ended, the recording is saved), as {"ok": true, ...} or {"ok": false, "error": WHY}.
// Requests on one connection are done in order.
//   status                         the camera, the recording and the devices
//   set      values [[N, V], ...]  each as --set does (app/main_window.hpp: setNamed), waiting for each to finish
//   filter | focus | roi | bits | target | slots | limit | out      arg: one of those by itself
//   record   arg start | stop, or frames N and / or seconds S: the last waits and answers with the file as saved
//   sweep    range, step, frames   a focus sweep around where the focuser is; answers with where it ended
//   wait     arg camera,wheel,...  until those are connected (seconds: how long at most, 20)
//   snapshot arg FILE              a picture of the window
//   args     args [...]            a second launch's command line (app/arguments.hpp)
//   quit                           MainWindow::quitSafely()
// `slopcap ctl COMMAND ...` (runClient) is the same from a command line: `slopcap ctl help`.
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QLocalServer>
#include <QObject>
#include <QStringList>

#include <functional>
#include <optional>

class QLocalSocket;

namespace slopcap::app {

class MainWindow;

class ControlPort : public QObject {
    Q_OBJECT
public:
    explicit ControlPort(MainWindow& window, QObject* parent = nullptr);
    ~ControlPort() override;

    /// The port's name for a SlopCap keeping its settings in `settingsDir` (--settings; empty: the user's own): one
    /// SlopCap per user and settings folder has it.
    static QString nameFor(const QString& settingsDir);
    bool listen(const QString& name);   ///< false: errorString()
    QString errorString() const { return server_.errorString(); }
    QString name() const { return server_.serverName(); }

    /// One request to the SlopCap listening on `name`, and its answer. nullopt: none is listening (or, after replyMs,
    /// it did not answer; -1: wait as long as it takes).
    static std::optional<QJsonObject> ask(const QString& name, const QJsonObject& request, int connectMs = 1000, int replyMs = -1);
    /// `slopcap ctl ...` (the words after ctl): prints the answer; 0 done, 1 refused or failed, 2 no SlopCap listening.
    static int runClient(const QStringList& words);

private:
    using Done = std::function<void(const QJsonObject&)>;
    void accept();
    void read(QLocalSocket* s);
    void next(QLocalSocket* s);
    void handle(QLocalSocket* s, const QJsonObject& request, const Done& done);
    /// One named thing (setNamed), answered when it has finished: the wheel in place, the focuser arrived, the
    /// recording saved.
    void step(QLocalSocket* s, const QString& name, const QString& value, const Done& done);
    void steps(QLocalSocket* s, QList<QPair<QString, QString>> todo, QJsonObject sofar, const Done& done);
    void recordFor(QLocalSocket* s, quint64 frames, double seconds, const Done& done);
    void sweep(QLocalSocket* s, const QJsonObject& request, const Done& done);

    struct Conn {
        QByteArray buffer;
        QList<QJsonObject> queue;
        bool busy = false;   ///< a request is being done: the next waits for its answer
    };
    MainWindow& w_;
    QLocalServer server_;
    QHash<QLocalSocket*, Conn> conns_;
};

}  // namespace slopcap::app
