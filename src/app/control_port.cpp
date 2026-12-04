#include "app/control_port.hpp"

#include "app/arguments.hpp"
#include "app/focus_controller.hpp"
#include "app/main_window.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/focuser.hpp"

#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>

#include <cstdio>
#include <memory>

#ifdef _WIN32
#include <windows.h>
#endif

namespace slopcap::app {

namespace {

/// A request's value as the text setNamed takes, whether it came as a JSON string or a number.
QString text(const QJsonValue& v) {
    if (v.isDouble()) return QString::number(v.toDouble(), 'g', 15);
    if (v.isBool()) return v.toBool() ? "1" : "0";
    return v.toString();
}

QJsonObject refused(const QString& why) { return {{"ok", false}, {"error", why}}; }

/// The thing a request waits on: its connections end with it, it ends with the socket, and it answers once.
struct Pending {
    QObject* ctx;
    std::function<void(const QJsonObject&)> done;
    void finish(const QJsonObject& reply) const {
        if (ctx->property("answered").toBool()) return;
        ctx->setProperty("answered", true);
        ctx->deleteLater();
        done(reply);
    }
    void fail(const QString& why) const { finish(refused(why)); }
};

const char* const kUsage =
    "slopcap ctl [--settings DIR] COMMAND ...     do something to the SlopCap that is running; prints its answer (JSON)\n"
    "  status                        the camera, the recording and the devices\n"
    "  set NAME=VALUE ...            camera controls (Gain=60 Exposure=8000) and anything below, in order\n"
    "  filter NAME|SLOT              turn the filter wheel; answers when it is there\n"
    "  focus POSITION | +N | -N      move the focuser; answers when it has arrived\n"
    "  sweep [range=N] [step=N] [frames=N]   a focus sweep around here; answers with where it ended\n"
    "  roi WxH | WxH+X+Y | full      the part of the sensor read out\n"
    "  bits 8|16\n"
    "  record frames=N [seconds=S]   record N frames; answers with the file as saved\n"
    "  record start | stop           stop answers with the file as saved\n"
    "  limit SECONDS                 the Capture tab's recording limit (0: none)\n"
    "  target NAME                   what files are named after\n"
    "  slots A,B,C                   the filter wheel's slot names\n"
    "  out DIR                       the recording folder\n"
    "  wait camera,wheel,focuser,mount [seconds=S]   until those are connected (20 s unless said)\n"
    "  snapshot FILE                 a picture of the window\n"
    "  quit                          save, put the focuser back if a sweep was running, and close\n"
    "Exit code: 0 done, 1 refused or failed (the answer says why), 2 no SlopCap is running.\n"
    "--settings DIR: the SlopCap that was started with the same --settings.\n";

}  // namespace

ControlPort::ControlPort(MainWindow& window, QObject* parent) : QObject(parent), w_(window) {
    connect(&server_, &QLocalServer::newConnection, this, &ControlPort::accept);
}

ControlPort::~ControlPort() {
    // the clients first, and without their goodbyes: a socket going with the server would call back into what is left
    for (QLocalSocket* s : conns_.keys()) {
        s->disconnect(this);
        delete s;   // (with whatever its requests were waiting on)
    }
    conns_.clear();
    server_.close();
}

QString ControlPort::nameFor(const QString& settingsDir) {
    QString user = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER"));
    for (QChar& c : user)
        if (!c.isLetterOrNumber()) c = '_';
    QString name = "slopcap-control-" + user;
    if (!settingsDir.isEmpty())
        name += "-" + QString(QCryptographicHash::hash(QDir(settingsDir).absolutePath().toUtf8(), QCryptographicHash::Sha1).toHex().left(10));
    return name;
}

bool ControlPort::listen(const QString& name) {
    server_.setSocketOptions(QLocalServer::UserAccessOption);   // this user's programs only
    if (server_.listen(name)) return true;
    // what a SlopCap that crashed left behind (the caller has checked that none answers)
    QLocalServer::removeServer(name);
    return server_.listen(name);
}

void ControlPort::accept() {
    while (QLocalSocket* s = server_.nextPendingConnection()) {
        conns_.insert(s, {});
        connect(s, &QLocalSocket::readyRead, this, [this, s] { read(s); });
        connect(s, &QLocalSocket::disconnected, this, [this, s] {
            conns_.remove(s);
            s->deleteLater();
        });
        read(s);
    }
}

void ControlPort::read(QLocalSocket* s) {
    auto it = conns_.find(s);
    if (it == conns_.end()) return;
    it->buffer += s->readAll();
    for (qsizetype nl; (nl = it->buffer.indexOf('\n')) >= 0;) {
        const QByteArray line = it->buffer.left(nl).trimmed();
        it->buffer.remove(0, nl + 1);
        if (line.isEmpty()) continue;
        QJsonParseError err;
        const auto doc = QJsonDocument::fromJson(line, &err);
        // (a line that isn't a request is answered in its turn too)
        it->queue << (doc.isObject() ? doc.object() : QJsonObject{{"cmd", ""}, {"bad", err.errorString()}});
    }
    next(s);
}

void ControlPort::next(QLocalSocket* s) {
    auto it = conns_.find(s);
    if (it == conns_.end() || it->busy || it->queue.isEmpty()) return;
    it->busy = true;
    const QJsonObject request = it->queue.takeFirst();
    const QString asked = QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact));
    qInfo().noquote() << "control:" << asked;
    QPointer<QLocalSocket> sp(s);
    handle(s, request, [this, sp, asked](const QJsonObject& reply) {
        if (!reply["ok"].toBool()) qWarning().noquote() << "control: not done:" << reply["error"].toString() << "·" << asked;
        if (!sp) return;
        sp->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + "\n");
        sp->flush();
        if (auto c = conns_.find(sp); c != conns_.end()) c->busy = false;
        QTimer::singleShot(0, this, [this, sp] {
            if (sp) next(sp);
        });
    });
}

void ControlPort::handle(QLocalSocket* s, const QJsonObject& request, const Done& done) {
    const QString cmd = request["cmd"].toString();
    const QString arg = text(request["arg"]);
    if (request.contains("bad")) return done(refused("not a JSON object: " + request["bad"].toString()));

    if (cmd == "status") {
        QJsonObject r = w_.status();
        r["ok"] = true;
        return done(r);
    }
    if (cmd == "set") {
        QList<QPair<QString, QString>> todo;
        for (const auto& pair : request["values"].toArray()) todo << qMakePair(pair.toArray().at(0).toString(), text(pair.toArray().at(1)));
        // (written by hand, the names can be the request's own keys; these come in the alphabet's order)
        for (auto it = request.begin(); it != request.end(); ++it)
            if (it.key() != "cmd" && it.key() != "values" && it.key() != "arg") todo << qMakePair(it.key(), text(it.value()));
        if (todo.isEmpty()) return done(refused("set wants NAME=VALUE"));
        return steps(s, todo, {}, done);
    }
    static const QHash<QString, QString> one = {{"filter", "Filter"}, {"focus", "Focus"}, {"roi", "Roi"}, {"bits", "Bits"},
                                                {"target", "Target"}, {"slots", "Slots"}, {"limit", "Limit"}, {"out", "Out"}};
    if (one.contains(cmd)) {
        if (!request.contains("arg")) return done(refused(cmd + " wants a value"));
        return step(s, one[cmd], arg, done);
    }
    if (cmd == "record") {
        const bool counted = request.contains("frames") || request.contains("seconds");
        if (counted) return recordFor(s, text(request["frames"]).toULongLong(), text(request["seconds"]).toDouble(), done);
        const QJsonObject before = w_.status();
        const bool on = before["state"].toString() == "recording";
        if (arg == "start") {
            if (on) return done(refused("already recording"));
            if (const QString why = w_.setNamed("Record", "1"); !why.isEmpty()) return done(refused(why));
            const QJsonObject now = w_.status();
            // (watching another SlopCap's camera: the recording is that one's, and starts when it says so)
            if (now["camera"].toObject()["remote"].toBool()) return done({{"ok", true}});
            if (now["state"].toString() != "recording") return done(refused("the recording did not start"));
            return done({{"ok", true}, {"recording", now["recording"]}});
        }
        if (arg == "stop") {
            if (before["camera"].toObject()["remote"].toBool()) {
                const QString why = w_.setNamed("Record", "0");
                return done(why.isEmpty() ? QJsonObject{{"ok", true}} : refused(why));
            }
            if (!on) return done(refused("not recording"));
            const Pending p{new QObject(s), done};
            connect(&w_, &MainWindow::recordingEnded, p.ctx, [p](const QJsonObject& what) {
                QJsonObject r{{"ok", !what.contains("error")}, {"recording", what}};
                if (what.contains("error")) r["error"] = what["error"];
                p.finish(r);
            });
            if (const QString why = w_.setNamed("Record", "0"); !why.isEmpty()) p.fail(why);
            return;
        }
        return done(refused("record wants start, stop, frames=N or seconds=S"));
    }
    if (cmd == "sweep") return sweep(s, request, done);
    if (cmd == "wait") {
        const QStringList need = arg.split(',', Qt::SkipEmptyParts);
        for (const QString& d : need)
            if (d != "camera" && d != "wheel" && d != "focuser" && d != "mount") return done(refused("wait: no device '" + d + "' (camera, wheel, focuser, mount)"));
        const double seconds = request.contains("seconds") ? text(request["seconds"]).toDouble() : 20;
        const Pending p{new QObject(s), done};
        auto clock = std::make_shared<QElapsedTimer>();
        clock->start();
        auto* poll = new QTimer(p.ctx);
        auto check = [this, p, need, seconds, clock] {
            QStringList missing;
            for (const QString& d : need)
                if (!w_.deviceReady(d)) missing << d;
            if (missing.isEmpty()) p.finish({{"ok", true}});
            else if (static_cast<double>(clock->elapsed()) >= seconds * 1000) p.fail(QString("not connected after %1 s: %2").arg(seconds).arg(missing.join(", ")));
        };
        connect(poll, &QTimer::timeout, p.ctx, check);
        poll->start(100);
        check();
        return;
    }
    if (cmd == "snapshot") {
        if (arg.isEmpty()) return done(refused("snapshot wants a file"));
        return done(w_.grab().save(arg) ? QJsonObject{{"ok", true}, {"file", QDir::toNativeSeparators(arg)}} : refused("could not write " + arg));
    }
    if (cmd == "args") {
        QStringList words{"slopcap"};
        for (const auto& v : request["args"].toArray()) words << v.toString();
        QCommandLineParser parser;
        addOptions(parser);
        if (!parser.parse(words)) return done(refused(parser.errorText()));
        // the window to the front: a second launch is someone (or something) asking for SlopCap
        w_.setWindowState(w_.windowState() & ~Qt::WindowMinimized);
        w_.raise();
        w_.activateWindow();
        const QStringList notDone = applyOptions(w_, parser, false);
        return done({{"ok", true}, {"notDone", QJsonArray::fromStringList(notDone)}});
    }
    if (cmd == "quit") {
        done({{"ok", true}});
        QTimer::singleShot(50, &w_, [this] { w_.quitSafely(); });
        return;
    }
    done(refused("no command '" + cmd + "' (status, set, filter, focus, sweep, roi, bits, record, limit, target, slots, out, wait, snapshot, quit)"));
}

void ControlPort::steps(QLocalSocket* s, QList<QPair<QString, QString>> todo, QJsonObject sofar, const Done& done) {
    if (todo.isEmpty()) {
        sofar["ok"] = true;
        return done(sofar);
    }
    const QPair<QString, QString> first = todo.takeFirst();
    const QString name = first.first, value = first.second;
    QPointer<QLocalSocket> sp(s);
    step(s, name, value, [this, sp, todo, sofar, done, name](const QJsonObject& reply) mutable {
        for (auto it = reply.begin(); it != reply.end(); ++it) sofar[it.key()] = it.value();
        if (!reply["ok"].toBool()) {   // the rest is not done
            sofar["at"] = name;
            return done(sofar);
        }
        if (sp) steps(sp, todo, sofar, done);
    });
}

void ControlPort::step(QLocalSocket* s, const QString& name, const QString& value, const Done& done) {
    if (name == "RecordFrames") {
        bool ok = false;
        const qulonglong frames = value.toULongLong(&ok);
        if (!ok || frames == 0) return done(refused("RecordFrames wants a number of frames"));
        return recordFor(s, frames, 0, done);
    }
    auto& wheel = w_.filterWheel();
    if (name == "Filter" && wheel.ready()) {
        const Pending p{new QObject(s), done};
        auto there = [p, &wheel] { p.finish({{"ok", true}, {"filter", wheel.name(wheel.position())}, {"slot", wheel.position() + 1}}); };
        connect(&wheel, &devices::FilterWheel::arrived, p.ctx, there);
        connect(&wheel, &devices::FilterWheel::failed, p.ctx, [p](const QString& why) { p.fail("filter wheel: " + why); });
        QTimer::singleShot(60000, p.ctx, [p] { p.fail("the filter wheel did not arrive within 60 s"); });
        if (const QString why = w_.setNamed(name, value); !why.isEmpty()) return p.fail(why);
        if (!wheel.moving()) there();   // it was there already
        return;
    }
    if (name == "Focus") {
        auto& f = w_.focusControl().focuser();
        const Pending p{new QObject(s), done};
        connect(&f, &devices::Focuser::arrived, p.ctx, [p](int position) { p.finish({{"ok", true}, {"position", position}}); });
        connect(&f, &devices::Focuser::failed, p.ctx, [p](const QString& why) { p.fail("focuser: " + why); });
        QTimer::singleShot(300000, p.ctx, [p] { p.fail("the focuser did not arrive within 5 min"); });
        if (const QString why = w_.setNamed(name, value); !why.isEmpty()) return p.fail(why);
        if (!f.moving()) p.finish({{"ok", true}, {"position", f.position()}});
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

void ControlPort::recordFor(QLocalSocket* s, quint64 frames, double seconds, const Done& done) {
    if (frames == 0 && seconds <= 0) return done(refused("record wants frames=N or seconds=S"));
    const Pending p{new QObject(s), done};
    connect(&w_, &MainWindow::recordingEnded, p.ctx, [p](const QJsonObject& what) {
        const bool saved = !what.contains("error") && what["frames"].toInteger() > 0;
        QJsonObject r{{"ok", saved}, {"recording", what}};
        if (!saved) r["error"] = what.contains("error") ? what["error"].toString() : QString("no frames were written");
        p.finish(r);
    });
    if (const QString why = w_.record(frames, seconds); !why.isEmpty()) p.fail(why);
}

void ControlPort::sweep(QLocalSocket* s, const QJsonObject& request, const Done& done) {
    auto& fc = w_.focusControl();
    const Pending p{new QObject(s), done};
    auto last = std::make_shared<QString>();   // what the sweep said it ended as
    connect(&fc, &FocusController::sweepProgress, p.ctx, [last](const QString& t) {
        if (t.startsWith("Sweep")) *last = t;
    });
    connect(&fc, &FocusController::sweepStateChanged, p.ctx, [p, last, &fc](bool running) {
        if (running) return;
        // the move to the best focus (or back, if it was stopped) follows: answered when the focuser is there
        auto* poll = new QTimer(p.ctx);
        connect(poll, &QTimer::timeout, p.ctx, [p, last, &fc] {
            const auto& f = fc.focuser();
            if (f.ready() && f.moving()) return;
            const bool complete = last->startsWith("Sweep complete");
            QJsonObject r{{"ok", complete}, {"position", f.position()}, {"message", *last}};
            if (!complete) r["error"] = last->isEmpty() ? QString("the sweep ended early") : *last;
            p.finish(r);
        });
        poll->start(100);
    });
    const QString why = w_.sweep(text(request["range"]).toInt(), text(request["step"]).toInt(), text(request["frames"]).toInt());
    if (!why.isEmpty()) p.fail(why);
}

// ================================================================ the other end

std::optional<QJsonObject> ControlPort::ask(const QString& name, const QJsonObject& request, int connectMs, int replyMs) {
    QLocalSocket sock;
    sock.connectToServer(name);
    if (!sock.waitForConnected(connectMs)) return std::nullopt;
    sock.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + "\n");
    sock.flush();
    QByteArray buffer;
    QElapsedTimer clock;
    clock.start();
    while (!buffer.contains('\n')) {
        const int left = replyMs < 0 ? -1 : std::max(0, replyMs - static_cast<int>(clock.elapsed()));
        if (!sock.waitForReadyRead(left)) {
            buffer += sock.readAll();   // (what came with the disconnect)
            if (!buffer.contains('\n')) return std::nullopt;
        }
        buffer += sock.readAll();
    }
    const auto doc = QJsonDocument::fromJson(buffer.left(buffer.indexOf('\n')));
    if (!doc.isObject()) return std::nullopt;
    return doc.object();
}

int ControlPort::runClient(const QStringList& words) {
#ifdef _WIN32
    // The program is a window program: started from a console with nowhere given for its output, it has none. Take the
    // console it was started from. (Piped or redirected output is left alone.)
    if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_UNKNOWN && AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
#endif
    QString settingsDir, name;
    QStringList rest = words;
    while (!rest.isEmpty() && rest.first().startsWith("--")) {
        const QString opt = rest.takeFirst();
        if (opt == "--help") rest.prepend("help");
        else if (opt == "--settings" && !rest.isEmpty()) settingsDir = rest.takeFirst();
        else if (opt == "--name" && !rest.isEmpty()) name = rest.takeFirst();
        else {
            std::fprintf(stderr, "slopcap ctl: unknown option %s\n%s", qPrintable(opt), kUsage);
            return 1;
        }
    }
    if (rest.isEmpty() || rest.first() == "help") {
        std::fputs(kUsage, stdout);
        return rest.isEmpty() ? 1 : 0;
    }
    if (name.isEmpty()) name = nameFor(settingsDir);
    QJsonObject request{{"cmd", rest.takeFirst()}};
    QJsonArray values;
    for (const QString& word : rest) {
        const qsizetype eq = word.indexOf('=');
        if (request["cmd"] == "set") {
            if (eq <= 0) {
                std::fprintf(stderr, "slopcap ctl: set wants NAME=VALUE, not '%s'\n", qPrintable(word));
                return 1;
            }
            values << QJsonArray{word.left(eq), word.mid(eq + 1)};
        } else if (eq > 0 && !request.contains(word.left(eq)) && word.left(eq) != "cmd" && !word.left(eq).contains(QDir::separator()) && !word.left(eq).contains('/')) {
            request[word.left(eq)] = word.mid(eq + 1);
        } else if (!request.contains("arg")) {
            request["arg"] = word;
        } else {
            std::fprintf(stderr, "slopcap ctl: what is '%s'? (slopcap ctl help)\n", qPrintable(word));
            return 1;
        }
    }
    if (request["cmd"] == "set") request["values"] = values;
    const auto reply = ask(name, request);
    if (!reply) {
        std::fprintf(stderr, "slopcap ctl: no SlopCap is running (nothing answers on %s)\n", qPrintable(name));
        return 2;
    }
    std::fputs(QJsonDocument(*reply).toJson(QJsonDocument::Compact).constData(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    return (*reply)["ok"].toBool() ? 0 : 1;
}

}  // namespace slopcap::app
