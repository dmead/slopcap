#include "app/control_port.hpp"

#include "app/arguments.hpp"
#include "app/focus_controller.hpp"
#include "app/guider.hpp"
#include "app/main_window.hpp"
#include "app/plate_solve_pane.hpp"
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
#include <QThread>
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

const char* const kUsage =
    "slopcap ctl [--settings DIR] COMMAND ...     do something to the SlopCap that is running; prints its answer (JSON)\n"
    "  status                        the camera, the recording and the devices\n"
    "  set NAME=VALUE ...            camera controls (Gain=60 Exposure=8000) and anything below, in order\n"
    "  filter NAME|SLOT              turn the filter wheel; answers when it is there\n"
    "  wheel [calibrate] [oneway=on|off]   the filter wheel's slot and settings; turning one way only; a calibration\n"
    "                                run (a ZWO EFW's), answered when the wheel is back on the slot it was on\n"
    "  solve [camera=main|second] [sync=yes]   plate solve the camera's next frame (and sync the mount there);\n"
    "                                answers with where it points, its scale and angle, and how long it took\n"
    "  guide [loop|calibrate|start|stop|pause|resume|dither [pixels=N]]   SlopCap's own guider on the second camera;\n"
    "                                answers at once with its state, star, RMS and time per frame\n"
    "  focus POSITION | +N | -N      move the focuser; answers when it has arrived\n"
    "  sweep [range=N] [step=N] [frames=N]   a focus sweep around here; answers with where it ended\n"
    "  roi WxH | WxH+X+Y | full      the part of the sensor read out\n"
    "  bits 8|16\n"
    "  record frames=N [seconds=S]   record N frames; answers with the file as saved\n"
    "  record start | stop           stop answers with the file as saved\n"
    "  measure [frames=N]            the frame's levels (peak, clipped, background: 0 to 1) and the target's disc\n"
    "  expose [LEVEL]                set the exposure so that the brightest part is at LEVEL of full scale (0.8)\n"
    "  centre [by=roi|mount|auto]    the disc to the middle: the frame moved on the sensor, or the mount by guide pulses\n"
    "  goto NAME | goto ra=HOURS dec=DEGREES\n"
    "                                the mount to a body (Moon, Jupiter, ...) or a place of date; answered when it\n"
    "                                is there. Refused below the horizon (with the site in Options)\n"
    "  sync NAME | sync ra=H dec=D   the mount points at this body (or place, of date) now (it was just centred)\n"
    "  track on|off|sidereal|lunar|solar|target [body=NAME]\n"
    "                                tracking; target: the body's own motion followed, where the mount can\n"
    "  drift [seconds=120] [every=2]  drift alignment: how far the polar axis is off, from the target's drift\n"
    "  mosaic Moon|Sun [overlap=0.2] [frames=N|seconds=S] [settle=3] [turned=yes] [sun=yes]   the disc in tiles:\n"
    "                                the mount to each in turn, a recording of each (-tile01, -tile02, ...)\n"
    "  gate [level=0.85] [wait=600] [frames=N|seconds=S]   a recording started when the air is steady: the live\n"
    "                                sharpness up to that share of the last minutes' best (else the Capture tab's limit)\n"
    "  hold on|off [by=auto|roi|mount] [tolerance=PX] [period=2]\n"
    "                                keep the target in the middle from now on: the frame follows it between\n"
    "                                recordings, the mount is nudged during them (hold alone: how it is doing)\n"
    "  sequence L:10000,R:30s,...    filter by filter: wheel, centre, expose, focus sweep, expose, centre, record that\n"
    "       [level=0.8] [sweep=150/15/30|off] [centre=roi|mount|off] [reserve=10]      many frames (30s: that long)\n"
    "       [rounds=N] [every=SECONDS] [again=yes]       the list N times, a round every so many seconds; again: each\n"
    "                                                    round finds exposure and focus anew (else the first's are put back)\n"
    "  stop                          end whatever is running (a sequence, a sweep, a recording)\n"
    "  limit SECONDS | limit 5000f   the Capture tab's recording limit, by time (0: none) or by frames\n"
    "  target NAME                   what files are named after\n"
    "  slots A,B,C                   the filter wheel's slot names\n"
    "  out DIR                       the recording folder\n"
    "  wait camera,second,wheel,focuser,mount [seconds=S]\n"
    "                                until those are connected (20 s unless said; second: the second camera). In\n"
    "                                PowerShell, quote the list: wait 'camera,mount'\n"
    "  snapshot FILE                 a picture of the window\n"
    "  quit                          save, put the focuser back if a sweep was running, and close\n"
    "Exit code: 0 done, 1 refused or failed (the answer says why), 2 no SlopCap is running.\n"
    "--settings DIR: the SlopCap that was started with the same --settings.\n";

}  // namespace

ControlPort::ControlPort(MainWindow& window, QObject* parent) : QObject(parent), w_(window), auto_(window.automation()) {
    connect(&server_, &QLocalServer::newConnection, this, &ControlPort::accept);
}

ControlPort::~ControlPort() {
    // what the clients wait for is the window's to run, and would answer them after they are gone: ended first
    auto_.stop();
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
    handle(request, [this, sp, asked](const QJsonObject& reply) {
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

void ControlPort::handle(const QJsonObject& request, const Done& done) {
    const QString cmd = request["cmd"].toString();
    const QString arg = text(request["arg"]);
    auto number = [&request](const char* key, double otherwise) { return request.contains(key) ? text(request[key]).toDouble() : otherwise; };
    if (request.contains("bad")) return done(refused("not a JSON object: " + request["bad"].toString()));

    if (cmd == "status") {
        QJsonObject r = w_.status();
        if (const QJsonObject running = auto_.progress(); !running.isEmpty()) r["running"] = running;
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
        return auto_.setAll(todo, done);
    }
    static const QHash<QString, QString> one = {{"filter", "Filter"}, {"focus", "Focus"}, {"roi", "Roi"}, {"bits", "Bits"},
                                                {"target", "Target"}, {"slots", "Slots"}, {"limit", "Limit"}, {"out", "Out"}};
    if (one.contains(cmd)) {
        if (!request.contains("arg")) return done(refused(cmd + " wants a value"));
        return auto_.set(one[cmd], arg, done);
    }
    if (cmd == "record") {
        if (request.contains("frames") || request.contains("seconds"))
            return auto_.record(text(request["frames"]).toULongLong(), text(request["seconds"]).toDouble(), done);
        if (arg == "start") {
            if (w_.status()["state"].toString() == "recording") return done(refused("already recording"));
            if (const QString why = w_.setNamed("Record", "1"); !why.isEmpty()) return done(refused(why));
            const QJsonObject now = w_.status();
            // (watching another SlopCap's camera: the recording is that one's, and starts when it says so)
            if (now["camera"].toObject()["remote"].toBool()) return done({{"ok", true}});
            if (now["state"].toString() != "recording") return done(refused("the recording did not start"));
            return done({{"ok", true}, {"recording", now["recording"]}});
        }
        if (arg == "stop") return auto_.recordStop(done);
        return done(refused("record wants start, stop, frames=N or seconds=S"));
    }
    if (cmd == "wheel") {
        devices::FilterWheel* wh = &w_.filterWheel();
        if (!wh || !wh->ready()) return done(refused("no filter wheel"));
        auto state = [wh] {
            QJsonObject r{{"ok", true}, {"slot", wh->position() + 1}, {"calibrating", wh->calibrating()}, {"canCalibrate", wh->canCalibrate()}};
            if (wh->position() >= 0) r["filter"] = wh->name(wh->position());
            if (const auto u = wh->unidirectional()) r["oneWay"] = *u;
            return r;
        };
        if (request.contains("oneway")) {
            const QString v = text(request["oneway"]).toLower();
            if (!wh->unidirectional()) return done(refused("this wheel has no one-way setting"));
            if (v != "on" && v != "off") return done(refused("oneway wants on or off"));
            wh->setUnidirectional(v == "on");
            if (arg.isEmpty()) return done(state());
        }
        if (arg.isEmpty() || arg == "status") return done(state());
        if (arg != "calibrate") return done(refused("wheel wants calibrate or oneway=on|off"));
        if (!wh->canCalibrate()) return done(refused("this wheel can't calibrate"));
        if (wh->moving() || wh->calibrating()) return done(refused("the wheel is turning"));
        // answered once it has calibrated and is back on its slot
        auto calibrated = std::make_shared<QMetaObject::Connection>(), back = std::make_shared<QMetaObject::Connection>(),
             lost = std::make_shared<QMetaObject::Connection>();
        auto finish = [=](const QJsonObject& r) {
            disconnect(*calibrated), disconnect(*back), disconnect(*lost);
            done(r);
        };
        *calibrated = connect(wh, &devices::FilterWheel::calibrated, this, [=, this](bool ok) {
            disconnect(*calibrated);
            if (!ok) return finish(refused("the calibration failed"));
            if (!wh->moving()) return finish(state());
            *back = connect(wh, &devices::FilterWheel::arrived, this, [=](int) { finish(state()); });
            *lost = connect(wh, &devices::FilterWheel::failed, this, [=](const QString& why) { finish(refused("calibrated, but " + why)); });
        });
        *lost = connect(wh, &devices::FilterWheel::readyChanged, this, [=](bool ready) {
            if (!ready) finish(refused("the wheel went away"));
        });
        wh->calibrate();
        if (!wh->calibrating()) finish(refused("the calibration didn't start"));
        return;
    }
    if (cmd == "solve") {
        // the Plate solve page's Solve (and Solve and sync): answered with the solution, or why there is none
        PlateSolvePane& pane = w_.plateSolvePane();
        if (pane.busy()) return done(refused("a solve is already running"));
        const QString which = request.contains("camera") ? text(request["camera"]) : arg;
        if (!which.isEmpty() && which != "main" && which != "second") return done(refused("solve wants camera=main or camera=second"));
        const auto camera = which == "main" ? PlateSolvePane::Main : which == "second" ? PlateSolvePane::Second : pane.camera();
        const QString s = text(request["sync"]).toLower();
        const bool sync = s == "yes" || s == "on" || s == "1" || s == "true";
        auto conn = std::make_shared<QMetaObject::Connection>();
        auto answered = std::make_shared<bool>(false);   // (a solve that fails at once answers inside solve() below)
        *conn = connect(&pane, &PlateSolvePane::solved, this, [conn, answered, done, &pane](const PlateSolver::Result& r, int) {
            disconnect(*conn);
            *answered = true;
            const auto& sol = r.solution;
            QJsonObject o{{"ok", sol.solved}, {"starsFound", r.starsFound}, {"findSeconds", r.findSeconds}, {"solveSeconds", sol.seconds},
                          {"quads", static_cast<double>(sol.quads)}, {"blind", r.blind}, {"width", r.width}, {"height", r.height}, {"status", pane.status()}};
            if (!sol.solved) {
                o["error"] = QString::fromStdString(sol.why);
                return done(o);
            }
            o["raDeg"] = sol.raDeg, o["decDeg"] = sol.decDeg, o["scale"] = sol.scale, o["angle"] = sol.angle, o["mirrored"] = sol.mirrored;
            o["widthDeg"] = sol.widthDeg, o["heightDeg"] = sol.heightDeg, o["matched"] = sol.matched, o["rmsArcsec"] = sol.rmsArcsec;
            done(o);
        });
        pane.solve(camera, sync);
        if (!*answered && !pane.busy()) {
            disconnect(*conn);
            return done(refused(pane.status()));
        }
        return;
    }
    if (cmd == "guide") {
        // SlopCap's own guider (the second camera): told what to do, answered at once with how it stands
        Guider& g = w_.guider();
        if (arg == "loop") g.loop();
        else if (arg == "calibrate") g.calibrate();
        else if (arg == "start") g.guide();
        else if (arg == "stop") g.stop();
        else if (arg == "pause") g.setPaused(true);
        else if (arg == "resume") g.setPaused(false);
        else if (arg == "dither") g.dither(number("pixels", 3), text(request["raonly"]) == "yes");
        else if (!arg.isEmpty() && arg != "status") return done(refused("guide wants loop, calibrate, start, stop, pause, resume or dither"));
        const char* states[] = {"idle", "looping", "calibrating", "guiding"};
        QJsonObject o{{"ok", true},
                      {"state", states[static_cast<int>(g.state())]},
                      {"paused", g.paused()},
                      {"settling", g.settling()},
                      {"calibrated", g.calibrated()},
                      {"frames", g.frames()},
                      {"processed", g.processed()},
                      {"processMs", g.processMs()},
                      {"processMaxMs", g.processMaxMs()},
                      {"steps", static_cast<int>(g.steps().size())},
                      {"status", g.status()}};
        if (const auto st = g.star()) o["star"] = QJsonObject{{"x", st->x()}, {"y", st->y()}, {"snr", g.snr()}};
        if (const auto l = g.lock()) o["lock"] = QJsonObject{{"x", l->x()}, {"y", l->y()}};
        const auto rms = g.rms();
        if (rms.steps > 0) {
            QJsonObject r{{"ra", rms.ra}, {"dec", rms.dec}, {"total", rms.total}, {"steps", rms.steps}};
            if (const auto scale = g.arcsecPerPixel()) r["arcsecPerPixel"] = *scale;
            o["rmsPx"] = r;
        }
        return done(o);
    }
    if (cmd == "sweep") return auto_.sweep(static_cast<int>(number("range", 0)), static_cast<int>(number("step", 0)), static_cast<int>(number("frames", 0)), done);
    if (cmd == "wait") return auto_.waitFor(arg.split(',', Qt::SkipEmptyParts), number("seconds", 20), done);
    if (cmd == "measure") return auto_.measure(static_cast<int>(number("frames", 3)), static_cast<int>(number("after", 0) * 1000), done);
    if (cmd == "expose") return auto_.expose(request, done);
    if (cmd == "centre" || cmd == "center") return auto_.centre(request, done);
    if (cmd == "hold") return auto_.hold(request, done);
    if (cmd == "gate") return auto_.gate(request, done);
    if (cmd == "drift") return auto_.drift(request, done);
    if (cmd == "mosaic") return auto_.mosaic(request, done);
    if (cmd == "goto") return auto_.goTo(request, done);
    if (cmd == "sync") return auto_.sync(request, done);
    if (cmd == "track") return auto_.track(request, done);
    if (cmd == "sequence") return auto_.sequence(request, done);
    if (cmd == "stop") {
        auto_.stop();
        return done({{"ok", true}});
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
        auto_.stop();
        done({{"ok", true}});
        QTimer::singleShot(50, &w_, [this] { w_.quitSafely(); });
        return;
    }
    done(refused("no command '" + cmd + "' (status, set, filter, focus, sweep, roi, bits, record, measure, expose, centre, hold, goto, sync, track, sequence, stop, limit, "
                                         "target, slots, out, wait, snapshot, quit)"));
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

void ControlPort::useParentConsole() {
#ifdef _WIN32
    if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_UNKNOWN && AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
#endif
}

int ControlPort::runClient(const QStringList& words) {
    useParentConsole();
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
    auto reply = ask(name, request);
    if (!reply && request["cmd"] == "wait") {
        // waiting for a SlopCap that was only just started: it answers once its window is up and its camera open
        const double seconds = request.contains("seconds") ? request["seconds"].toString().toDouble() : 20;
        QElapsedTimer clock;
        clock.start();
        while (!reply && static_cast<double>(clock.elapsed()) < seconds * 1000) {
            QThread::msleep(300);
            reply = ask(name, request, 500);
        }
    }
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
