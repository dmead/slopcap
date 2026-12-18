// Unattended use: things done by name (MainWindow::setNamed, what --set takes), a recording that ends by its count,
// the control port (app/control_port.hpp) with a client on its socket, quitting in the middle of a sweep, and the
// program itself: `slopcap ctl`, a second launch handing its options to the first, --require, and the exit code.
#include "app/control_port.hpp"
#include "app/focus_controller.hpp"
#include "app_harness.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/focuser.hpp"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QUuid>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

namespace {

/// A client on the port's socket, in this thread: the answers come as the event loop runs.
struct Client {
    QLocalSocket sock;
    QByteArray buffer;
    explicit Client(const QString& name) {
        sock.connectToServer(name);
        waitFor([&] { return sock.state() == QLocalSocket::ConnectedState; }, 3000);
    }
    bool connected() const { return sock.state() == QLocalSocket::ConnectedState; }
    void send(const QByteArray& line) {
        sock.write(line + "\n");
        sock.flush();
    }
    /// The next answer ({} if none came in `ms`).
    QJsonObject answer(int ms = 10000) {
        waitFor(
            [&] {
                buffer += sock.readAll();
                return buffer.contains('\n');
            },
            ms);
        const qsizetype nl = buffer.indexOf('\n');
        if (nl < 0) return {};
        const QByteArray line = buffer.left(nl);
        buffer.remove(0, nl + 1);
        return QJsonDocument::fromJson(line).object();
    }
    QJsonObject ask(const QJsonObject& request, int ms = 10000) {
        send(QJsonDocument(request).toJson(QJsonDocument::Compact));
        return answer(ms);
    }
};

QString portName() { return "slopcap-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8); }

QString program() {
    if (QFile::exists(SLOPCAP_PROGRAM)) return SLOPCAP_PROGRAM;
    return QCoreApplication::applicationDirPath() + "/" + QFileInfo(SLOPCAP_PROGRAM).fileName();
}

struct Run {
    int code = -1;
    QString out, err;
    QJsonObject json() const { return QJsonDocument::fromJson(out.toUtf8()).object(); }
};

Run runProgram(const QStringList& args, int ms = 60000) {
    QProcess p;
    p.start(program(), args);
    Run r;
    if (!p.waitForStarted(10000)) return r;
    if (!p.waitForFinished(ms)) {
        p.kill();
        p.waitForFinished(3000);
    }
    r.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    r.out = QString::fromUtf8(p.readAllStandardOutput());
    r.err = QString::fromUtf8(p.readAllStandardError());
    return r;
}

}  // namespace

TEST_CASE("control: things done by name, as --set does them", "[app][control]") {
    clearSettings();
    Modals::get().clear();
    TempDir dir;
    const QString ser = makeSer(dir.file("moon.ser"));
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.setOutputDir(dir.file("out"));
    w.show();
    CHECK(w.setNamed("Gain", "100") == "no camera");
    CHECK(w.setNamed("Roi", "160x120") == "no camera");
    CHECK(w.setNamed("RecordFrames", "10") == "no camera");
    CHECK(w.setNamed("Focus", "100") == "no focuser");
    CHECK(w.setNamed("Slots", "L,R") .startsWith("no filter wheel"));
    CHECK_FALSE(w.deviceReady("camera"));
    CHECK(w.status()["state"].toString() == "no camera");

    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.cam);
    REQUIRE(p.waitForFrames(2));
    CHECK(w.deviceReady("camera"));
    // a camera control: set, or said why not
    CHECK(w.setNamed("Gain", "123").isEmpty());
    CHECK(w.status()["camera"].toObject()["controls"].toObject()["Gain"].toDouble() == 123);
    CHECK(w.setNamed("Gain", "lots") == "Gain wants a number");
    CHECK(w.setNamed("Zoom", "2").startsWith("this camera has no control 'Zoom' (it has "));
    // the part of the sensor read out
    CHECK(w.setNamed("Roi", "160x120").isEmpty());
    CHECK(w.status()["camera"].toObject()["roi"].toString() == "160x120+80+60");
    CHECK(w.setNamed("Roi", "160x120+16+8").isEmpty());
    CHECK(w.status()["camera"].toObject()["roi"].toString() == "160x120+16+8");
    CHECK(w.setNamed("Roi", "9000x9000").startsWith("Roi 9000x9000 does not fit the sensor (320 x 240)"));
    CHECK(w.setNamed("Roi", "wide") == "Roi wants WIDTHxHEIGHT, WIDTHxHEIGHT+X+Y or full");
    CHECK(w.setNamed("Roi", "full").isEmpty());
    CHECK(w.status()["camera"].toObject()["roi"].toString() == "320x240+0+0");
    CHECK(w.setNamed("Bits", "16").isEmpty());
    CHECK(w.status()["camera"].toObject()["bits"].toInt() == 16);
    CHECK(w.setNamed("Bits", "12") == "this camera has no 12-bit mode");
    CHECK(w.setNamed("Bits", "8").isEmpty());
    // what files are named after; without a wheel the filter is only a name
    CHECK(w.setNamed("Target", "Moon").isEmpty());
    CHECK(w.setNamed("Filter", "L").isEmpty());
    CHECK(p.target->currentText() == "Moon");
    CHECK(p.filter->currentText() == "L");
    // the limit: one of the list's, or any number of seconds
    CHECK(w.setNamed("Limit", "60").isEmpty());
    CHECK(w.status()["limit"].toInt() == 60);
    CHECK(w.setNamed("Limit", "45").isEmpty());
    CHECK(w.status()["limit"].toInt() == 45);
    CHECK(w.setNamed("Limit", "soon") == "Limit wants seconds (0: none), or a count as 5000f");
    CHECK(w.setNamed("Out", dir.file("elsewhere")).isEmpty());
    CHECK(QDir(w.status()["out"].toString()) == QDir(dir.file("elsewhere")));

    // a recording of so many frames ends by itself, and says what it was saved as (not the name it started under)
    REQUIRE(p.waitForFrames(2));
    QSignalSpy ended(&w, &MainWindow::recordingEnded);
    CHECK(w.setNamed("Limit", "1").isEmpty());   // (a count sets the limit aside)
    CHECK(w.setNamed("RecordFrames", "40").isEmpty());
    CHECK(p.recording);
    CHECK(w.setNamed("RecordFrames", "5") == "already recording");
    CHECK(w.setNamed("Roi", "160x120") == "not while recording");
    CHECK(w.status()["state"].toString() == "recording");
    CHECK(w.status()["recording"].toObject()["file"].toString().endsWith("-L-Moon.ser"));
    REQUIRE(waitFor([&] { return ended.count() == 1; }, 20000));
    const QJsonObject what = ended.first().first().toJsonObject();
    CHECK(what["frames"].toInt() == 40);
    CHECK(what["seconds"].toDouble() > 1.2);   // 40 frames at 25 a second: past the 1 s limit
    CHECK(what["file"].toString().endsWith("-L-Moon.ser"));
    CHECK(QFile::exists(what["path"].toString()));
    CHECK(QFileInfo(what["path"].toString()).fileName() == what["file"].toString());
    CHECK_FALSE(what.contains("error"));
    CHECK(waitFor([&] { return !p.recording && p.session; }, 5000));   // back to the live view
    CHECK(QDir(dir.file("elsewhere")).entryList({"*.ser"}).size() == 1);
    CHECK(w.failures() == 0);
    // stopped by hand: the same is said
    CHECK(w.setNamed("Record", "1").isEmpty());
    CHECK(p.recording);
    pump(400);
    CHECK(w.setNamed("Record", "0").isEmpty());
    CHECK(ended.count() == 2);
    CHECK(ended.at(1).first().toJsonObject()["frames"].toInt() > 0);

    // the seeing gate: only the sharpest frames written; the pool counted by the limit, what was left out said
    CHECK(w.status()["frameGate"].toBool() == false);
    CHECK(w.setNamed("FrameGate", "sharp").startsWith("FrameGate wants KEEP%/SECONDS"));
    CHECK(w.setNamed("FrameGate", "50/5").isEmpty());
    CHECK(w.status()["frameGate"].toObject()["keep"].toDouble() == Catch::Approx(0.5));
    CHECK(w.status()["frameGate"].toObject()["window"].toDouble() == Catch::Approx(5));
    CHECK(w.setNamed("RecordFrames", "60").isEmpty());
    CHECK(w.setNamed("FrameGate", "off") == "not while recording");
    REQUIRE(waitFor([&] { return ended.count() == 3; }, 20000));
    const QJsonObject gated = ended.at(2).first().toJsonObject();
    QFile side(QFileInfo(gated["path"].toString()).path() + "/" + QFileInfo(gated["path"].toString()).completeBaseName() + ".txt");
    REQUIRE(side.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString text = QString::fromUtf8(side.readAll());
    CHECK(text.contains("\nFrameGate=keep 50 % of each 5 s"));
    CHECK(text.contains("\nDelivered=60\n"));
    const auto field = [&](const QString& key) {
        const auto m = QRegularExpression("\n" + key + "=(\\d+)\n").match(text);
        return m.hasMatch() ? m.captured(1).toInt() : -1;
    };
    CHECK(field("Frames") == gated["frames"].toInt());
    CHECK(field("Frames") + field("Gated") + field("Dropped\\(disk\\)") == 60);
    CHECK(field("Frames") >= 20);   // the warm-up's at least
    CHECK(waitFor([&] { return !p.recording && p.session; }, 5000));
    CHECK(w.setNamed("FrameGate", "off").isEmpty());
    CHECK(w.status()["frameGate"].toBool() == false);

    // unattended: what would be a box to click away is counted and said in the footer instead
    w.connectCamera("sim:" + dir.file("no-such.ser"));
    CHECK(w.failures() == 1);
    CHECK(Modals::get().takeUnexpected().isEmpty());
}

TEST_CASE("control: the wheel and the focuser by name", "[app][control]") {
    clearSettings();
    QSettings().remove("wheel");
    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    w.openWheel("sim:5");
    REQUIRE(waitFor([&] { return p.wheel->ready() && p.wheel->position() == 0; }, 3000));
    CHECK(w.deviceReady("wheel"));
    CHECK(w.setNamed("Slots", "L,R,G,B").isEmpty());
    CHECK(p.wheel->names() == QStringList{"L", "R", "G", "B", "5"});
    CHECK(w.setNamed("Filter", "G").isEmpty());
    CHECK(p.wheel->moving());
    REQUIRE(waitFor([&] { return p.wheel->position() == 2; }, 5000));
    CHECK(p.filter->currentText() == "G");
    CHECK(w.setNamed("Filter", "4").isEmpty());   // a slot by its number
    REQUIRE(waitFor([&] { return p.wheel->position() == 3; }, 5000));
    CHECK(w.setNamed("Filter", "Ha") == "the wheel has no filter 'Ha' (it has L, R, G, B, 5)");
    const QJsonObject wheel = w.status()["wheel"].toObject();
    CHECK(wheel["slot"].toInt() == 4);
    CHECK(wheel["names"].toArray().size() == 5);

    w.startFocuser("sim", false, 0, 0, 0);
    auto& f = p.focus->focuser();
    REQUIRE(waitFor([&] { return f.ready(); }, 3000));
    CHECK(w.deviceReady("focuser"));
    const int at = f.position();
    CHECK(w.setNamed("Focus", "+40").isEmpty());
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == at + 40; }, 20000));
    CHECK(w.setNamed("Focus", QString::number(at - 60)).isEmpty());
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == at - 60; }, 20000));
    CHECK(w.setNamed("Focus", "near") == "Focus wants a position, or +N / -N steps from here");
    CHECK(w.setNamed("Focus", "70000") == "the focuser ends at 60000");
    CHECK(w.status()["focuser"].toObject()["position"].toInt() == at - 60);
    CHECK_FALSE(w.deviceReady("mount"));
    CHECK_FALSE(w.deviceReady("telescope"));
}

TEST_CASE("control: the port: requests answered when the thing is done, in order", "[app][control]") {
    clearSettings();
    QSettings().remove("wheel");
    Modals::get().clear();
    TempDir dir;
    const QString ser = makeSer(dir.file("moon.ser"));
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.setOutputDir(dir.file("out"));
    w.show();
    ControlPort port(w);
    const QString name = portName();
    REQUIRE(port.listen(name));
    CHECK(port.name() == name);
    // one per user and settings folder
    CHECK(ControlPort::nameFor("").startsWith("slopcap-control-"));
    CHECK(ControlPort::nameFor(dir.q()) != ControlPort::nameFor(""));
    CHECK(ControlPort::nameFor(dir.q()) == ControlPort::nameFor(dir.q() + "/."));

    Client c(name);
    REQUIRE(c.connected());
    QJsonObject r = c.ask({{"cmd", "status"}});
    CHECK(r["ok"].toBool());
    CHECK(r["state"].toString() == "no camera");
    CHECK_FALSE(r["wheel"].toObject()["ready"].toBool());
    // what can't be done says why
    r = c.ask({{"cmd", "roi"}, {"arg", "160x120"}});
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["error"].toString() == "no camera");
    r = c.ask({{"cmd", "dance"}});
    CHECK(r["error"].toString().startsWith("no command 'dance'"));
    c.send("not json");
    CHECK(c.answer()["error"].toString().startsWith("not a JSON object"));
    r = c.ask({{"cmd", "wait"}, {"arg", "camera,wheel"}, {"seconds", 0.3}});
    CHECK(r["error"].toString() == "not connected after 0.3 s: camera, wheel");
    r = c.ask({{"cmd", "wait"}, {"arg", "telescope"}});
    CHECK(r["error"].toString().startsWith("wait: no device 'telescope'"));

    w.connectCamera("sim-loop:" + ser);
    w.openWheel("sim:5");
    w.startFocuser("sim", false, 0, 0, 0);
    r = c.ask({{"cmd", "wait"}, {"arg", "camera,wheel,focuser"}});
    CHECK(r["ok"].toBool());
    REQUIRE(p.waitForFrames(2));

    // several things in one request, in the order given; the answer comes when the wheel is there
    r = c.ask({{"cmd", "set"},
               {"values", QJsonArray{QJsonArray{"Slots", "L,R,G,B"}, QJsonArray{"Gain", "88"}, QJsonArray{"Target", "Moon"}, QJsonArray{"Filter", "B"}}}});
    CHECK(r["ok"].toBool());
    CHECK(r["filter"].toString() == "B");
    CHECK(r["slot"].toInt() == 4);
    CHECK(p.wheel->position() == 3);
    CHECK_FALSE(p.wheel->moving());
    CHECK(w.status()["camera"].toObject()["controls"].toObject()["Gain"].toDouble() == 88);
    // ... and stops at the one that can't be done
    r = c.ask({{"cmd", "set"}, {"values", QJsonArray{QJsonArray{"Filter", "Ha"}, QJsonArray{"Gain", "99"}}}});
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["at"].toString() == "Filter");
    CHECK(r["error"].toString().startsWith("the wheel has no filter 'Ha'"));
    CHECK(w.status()["camera"].toObject()["controls"].toObject()["Gain"].toDouble() == 88);
    r = c.ask({{"cmd", "filter"}, {"arg", "B"}});   // there already
    CHECK(r["ok"].toBool());
    CHECK(r["slot"].toInt() == 4);
    r = c.ask({{"cmd", "filter"}});
    CHECK(r["error"].toString() == "filter wants a value");
    // the wheel's settings: turning one way only, and a calibration run answered once it is back on B
    r = c.ask({{"cmd", "wheel"}});
    CHECK(r["ok"].toBool());
    CHECK(r["slot"].toInt() == 4);
    CHECK(r["oneWay"].toBool() == false);
    CHECK(r["canCalibrate"].toBool());
    r = c.ask({{"cmd", "wheel"}, {"oneway", "on"}});
    CHECK(r["oneWay"].toBool());
    CHECK(*p.wheel->unidirectional());
    CHECK(w.status()["wheel"].toObject()["oneWay"].toBool());
    r = c.ask({{"cmd", "wheel"}, {"oneway", "sideways"}});
    CHECK(r["error"].toString() == "oneway wants on or off");
    r = c.ask({{"cmd", "wheel"}, {"arg", "calibrate"}}, 20000);
    CHECK(r["ok"].toBool());
    CHECK(r["slot"].toInt() == 4);
    CHECK(r["filter"].toString() == "B");
    CHECK_FALSE(r["calibrating"].toBool());
    CHECK(p.wheel->position() == 3);
    CHECK_FALSE(p.wheel->moving());
    r = c.ask({{"cmd", "wheel"}, {"oneway", "off"}});
    CHECK_FALSE(r["oneWay"].toBool());
    r = c.ask({{"cmd", "wheel"}, {"arg", "spin"}});
    CHECK(r["error"].toString() == "wheel wants calibrate or oneway=on|off");
    // plate solving and the guider by name: answered, also when they can't (no stars downloaded, no second camera)
    r = c.ask({{"cmd", "solve"}, {"camera", "main"}}, 20000);
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["error"].toString().contains("download them in Options"));
    r = c.ask({{"cmd", "solve"}, {"camera", "second"}});
    CHECK(r["error"].toString() == "The second camera isn't connected (Cameras)");
    r = c.ask({{"cmd", "solve"}, {"camera", "third"}});
    CHECK(r["error"].toString() == "solve wants camera=main or camera=second");
    r = c.ask({{"cmd", "guide"}});
    CHECK(r["ok"].toBool());
    CHECK(r["state"].toString() == "idle");
    r = c.ask({{"cmd", "guide"}, {"arg", "loop"}});
    CHECK(r["state"].toString() == "idle");
    CHECK(r["status"].toString().startsWith("No second camera"));
    r = c.ask({{"cmd", "guide"}, {"arg", "fly"}});
    CHECK(r["error"].toString().startsWith("guide wants loop"));
    // the second camera waited for; the guider's counts and times are each run's, not the last one's too
    r = c.ask({{"cmd", "wait"}, {"arg", "second"}, {"seconds", 0.3}});
    CHECK(r["error"].toString() == "not connected after 0.3 s: second");
    w.connectSecondCamera("sim-loop:" + ser);
    r = c.ask({{"cmd", "wait"}, {"arg", "camera,second"}});
    CHECK(r["ok"].toBool());
    r = c.ask({{"cmd", "guide"}, {"arg", "loop"}});
    CHECK(r["state"].toString() == "looping");
    REQUIRE(waitFor([&] { return w.guider().processed() >= 3; }, 10000));
    r = c.ask({{"cmd", "guide"}});
    CHECK(r["frames"].toInt() >= 3);
    CHECK(r["processMaxMs"].toDouble() > 0);
    c.ask({{"cmd", "guide"}, {"arg", "stop"}});
    r = c.ask({{"cmd", "guide"}, {"arg", "loop"}});
    CHECK(r["frames"].toInt() == 0);
    CHECK(r["processed"].toInt() == 0);
    CHECK(r["processMaxMs"].toDouble() == 0);
    c.ask({{"cmd", "guide"}, {"arg", "stop"}});
    w.connectSecondCamera("");

    auto& f = p.focus->focuser();
    const int at = f.position();
    r = c.ask({{"cmd", "focus"}, {"arg", "+50"}}, 30000);
    CHECK(r["ok"].toBool());
    CHECK(r["position"].toInt() == at + 50);
    CHECK(f.position() == at + 50);
    CHECK_FALSE(f.moving());

    r = c.ask({{"cmd", "roi"}, {"arg", "160x120"}});
    CHECK(r["ok"].toBool());
    CHECK(r["roi"].toString() == "160x120+80+60");

    // a recording by its count: answered when it is saved, with the name it kept
    REQUIRE(p.waitForFrames(2));
    r = c.ask({{"cmd", "record"}, {"frames", 30}}, 30000);
    CHECK(r["ok"].toBool());
    QJsonObject rec = r["recording"].toObject();
    CHECK(rec["frames"].toInt() == 30);
    CHECK(rec["file"].toString().endsWith("-B-Moon.ser"));
    CHECK(QFile::exists(rec["path"].toString()));
    CHECK(rec["droppedDisk"].toInt() == 0);
    // ... by its length
    r = c.ask({{"cmd", "record"}, {"seconds", "0.6"}}, 30000);
    CHECK(r["ok"].toBool());
    CHECK(r["recording"].toObject()["frames"].toInt() > 5);
    // ... started and stopped
    r = c.ask({{"cmd", "record"}, {"arg", "stop"}});
    CHECK(r["error"].toString() == "not recording");
    r = c.ask({{"cmd", "record"}, {"arg", "start"}});
    CHECK(r["ok"].toBool());
    CHECK(r["recording"].toObject()["file"].toString().endsWith(".ser"));
    r = c.ask({{"cmd", "record"}, {"arg", "start"}});
    CHECK(r["error"].toString() == "already recording");
    r = c.ask({{"cmd", "status"}});
    CHECK(r["state"].toString() == "recording");
    pump(400);
    r = c.ask({{"cmd", "record"}, {"arg", "stop"}});
    CHECK(r["ok"].toBool());
    CHECK(r["recording"].toObject()["frames"].toInt() > 0);
    CHECK(QFile::exists(r["recording"].toObject()["path"].toString()));
    CHECK(QDir(dir.file("out")).entryList({"*.ser"}).size() == 3);
    r = c.ask({{"cmd", "record"}});
    CHECK(r["error"].toString() == "record wants start, stop, frames=N or seconds=S");

    // two requests sent together: the second waits for the first's answer
    c.send(R"({"cmd":"filter","arg":"L"})" "\n" R"({"cmd":"status"})");
    r = c.answer();
    CHECK(r["slot"].toInt() == 1);
    r = c.answer();
    CHECK(r["wheel"].toObject()["slot"].toInt() == 1);
    CHECK(r["filter"].toString() == "L");

    r = c.ask({{"cmd", "snapshot"}, {"arg", dir.file("window.png")}});
    CHECK(r["ok"].toBool());
    CHECK(QFile::exists(dir.file("window.png")));

    // a second launch's options (app/arguments.hpp): done to this window; the ones for a new window are said back
    r = c.ask({{"cmd", "args"}, {"args", QJsonArray{"--set", "Target=Mars", "--pane", "wheel", "--quit-after", "1", "--window", "800x600"}}});
    CHECK(r["ok"].toBool());
    CHECK(r["notDone"].toArray() == QJsonArray{"--window", "--quit-after"});
    CHECK(waitFor([&] { return p.target->currentText() == "Mars"; }, 2000));
    CHECK(p.rail->open() == "wheel");
    r = c.ask({{"cmd", "args"}, {"args", QJsonArray{"--no-such-option"}}});
    CHECK_FALSE(r["ok"].toBool());

    // the other end's own call, and a client that goes away in the middle of a wait
    {
        Client gone(name);
        gone.send(R"({"cmd":"focus","arg":"+200"})");
        pump(100);
    }
    REQUIRE(waitFor([&] { return !f.moving(); }, 30000));
    CHECK_FALSE(ControlPort::ask(portName(), {{"cmd", "status"}}, 200).has_value());   // nothing listening there
    CHECK(Modals::get().takeUnexpected().isEmpty());
}

TEST_CASE("control: a sweep through the port, and quitting in the middle of one", "[app][control]") {
    clearSettings();
    {
        QSettings st;
        st.setValue("focuser/backlash", 20);
    }
    TempDir dir;
    const QString ser = makeSer(dir.file("moon.ser"));
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.setOutputDir(dir.q());
    w.show();
    ControlPort port(w);
    const QString name = portName();
    REQUIRE(port.listen(name));
    Client c(name);
    REQUIRE(c.connected());
    QJsonObject r = c.ask({{"cmd", "sweep"}});
    CHECK(r["error"].toString() == "no focuser");
    w.startFocuser("sim", false, 0, 0, 0);
    auto& f = p.focus->focuser();
    REQUIRE(waitFor([&] { return f.ready(); }, 3000));
    r = c.ask({{"cmd", "sweep"}});
    CHECK(r["error"].toString() == "no camera");
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.waitForFrames(2));
    const int start = f.position();
    r = c.ask({{"cmd", "sweep"}, {"range", "5"}, {"step", "20"}});
    CHECK(r["error"].toString().startsWith("the range is too small"));

    // answered when the sweep is over and the focuser has gone where the sweep sent it
    r = c.ask({{"cmd", "sweep"}, {"range", "40"}, {"step", "20"}, {"frames", "3"}}, 120000);
    CHECK(r["ok"].toBool());
    CHECK(r["message"].toString().startsWith("Sweep complete"));
    CHECK_FALSE(p.focus->sweeping());
    CHECK_FALSE(f.moving());
    CHECK(r["position"].toInt() == f.position());

    // quitting while one runs: the sweep stopped, the focuser back where it started, and only then the window closed
    const int before = f.position();
    c.send(R"({"cmd":"sweep","range":"400","step":"100","frames":"3"})");
    REQUIRE(waitFor([&] { return p.focus->sweeping() && f.position() != before; }, 20000));
    w.close();   // (as the window's own close button)
    CHECK(w.isVisible());
    r = c.answer(30000);
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["error"].toString().startsWith("Sweep stopped"));
    REQUIRE(waitFor([&] { return !w.isVisible(); }, 40000));
    CHECK(f.position() == before);
    CHECK_FALSE(f.moving());
    CHECK(start > 0);
}

TEST_CASE("program: slopcap ctl, a second launch, --require and the exit code", "[app][program][control]") {
    TempDir dir;
    const QString ser = makeSer(dir.file("moon.ser"));
    const QString settings = dir.file("settings");

    const auto help = runProgram({"ctl", "help"});
    CHECK(help.code == 0);
    CHECK(help.out.contains("slopcap ctl"));
    CHECK(help.out.contains("record frames=N"));
    const auto nobody = runProgram({"ctl", "--settings", settings, "status"});
    CHECK(nobody.code == 2);
    CHECK(nobody.err.contains("no SlopCap is running"));
    CHECK(runProgram({"ctl", "--settings", settings, "set", "Gain"}).code == 1);

    QProcess first;
    first.start(program(), {"--settings", settings, "--camera", "sim-loop:" + ser, "--wheel", "sim:5", "--out", dir.file("out"), "--require",
                            "camera,wheel", "--quit-after", "120"});
    REQUIRE(first.waitForStarted(10000));
    QString log;
    REQUIRE(waitFor(
        [&] {
            log += QString::fromUtf8(first.readAllStandardError());
            return log.contains("control: listening on") && log.contains("require: all connected");
        },
        20000));

    auto ctl = [&](QStringList words) { return runProgram(QStringList{"ctl", "--settings", settings} + words); };
    auto r = ctl({"wait", "camera,wheel"});
    CHECK(r.code == 0);
    r = ctl({"status"});
    CHECK(r.code == 0);
    CHECK(r.json()["state"].toString() == "previewing");
    r = ctl({"set", "Slots=L,R,G,B", "Gain=42", "Target=Moon", "Filter=R"});
    CHECK(r.code == 0);
    CHECK(r.json()["filter"].toString() == "R");
    r = ctl({"set", "Zoom=2"});
    CHECK(r.code == 1);
    CHECK(r.json()["error"].toString().contains("no control 'Zoom'"));
    r = ctl({"record", "frames=20"});
    CHECK(r.code == 0);
    const QJsonObject rec = r.json()["recording"].toObject();
    CHECK(rec["frames"].toInt() == 20);
    CHECK(rec["file"].toString().endsWith("-R-Moon.ser"));
    CHECK(QFile::exists(rec["path"].toString()));

    // a second launch with the same settings folder: no second window; its options go to the first
    const auto second = runProgram({"--settings", settings, "--set", "Target=Mars", "--quit-after", "30"}, 20000);
    CHECK(second.code == 0);
    CHECK(second.err.contains("already running"));
    CHECK(second.err.contains("except --quit-after"));
    CHECK(waitFor([&] { return ctl({"status"}).json()["target"].toString() == "Mars"; }, 5000));
    // ... unless it is asked for: it runs, without a control port of its own
    const auto another = runProgram({"--settings", settings, "--new-instance", "--quit-after", "1"});
    CHECK(another.code == 0);
    CHECK(another.err.contains("another SlopCap has the control port"));

    r = ctl({"quit"});
    CHECK(r.code == 0);
    REQUIRE(first.waitForFinished(30000));
    CHECK(first.exitCode() == 0);
    log += QString::fromUtf8(first.readAllStandardError());
    CHECK(log.contains("record: saved"));
    CHECK(log.contains(rec["file"].toString()));
    CHECK(ctl({"status"}).code == 2);

    // --require: not there, not started
    const auto noCamera = runProgram({"--settings", dir.file("a"), "--camera", "sim:" + dir.file("none.ser"), "--require", "camera", "--quit-after", "60"}, 30000);
    CHECK(noCamera.code == 3);
    CHECK(noCamera.err.contains("--require: the camera did not open"));
    const auto noMount = runProgram({"--settings", dir.file("b"), "--mount", "onstep:tcp://127.0.0.1:1", "--require", "mount", "--quit-after", "60"}, 40000);
    CHECK(noMount.code == 3);
    CHECK(noMount.err.contains("--require: "));
    CHECK(runProgram({"--settings", dir.file("c"), "--require", "telescope"}).code == 2);
    const auto withMount = runProgram({"--settings", dir.file("d"), "--mount", "sim", "--require", "mount", "--quit-after", "2"});
    CHECK(withMount.code == 0);
    CHECK(withMount.err.contains("require: all connected"));

    // the exit code of a run that could not do what it was asked
    const auto badSet = runProgram({"--settings", dir.file("e"), "--camera", "sim-loop:" + ser, "--set", "Zoom=2@0.5", "--quit-after", "1.5"});
    CHECK(badSet.code == 1);
    CHECK(badSet.err.contains("failed: --set Zoom=2@0.5: this camera has no control 'Zoom'"));
    const auto badCamera = runProgram({"--settings", dir.file("f"), "--camera", "sim:" + dir.file("none.ser"), "--quit-after", "1"});
    CHECK(badCamera.code == 1);
    // ... and of one that did: the verbs, timed
    const auto good = runProgram({"--settings", dir.file("g"), "--camera", "sim-loop:" + ser, "--out", dir.file("timed"), "--set", "Target=Moon@0.2",
                                  "--set", "Filter=IR@0.2", "--set", "Roi=160x120@0.4", "--set", "RecordFrames=15@1.2", "--quit-after", "4"});
    CHECK(good.code == 0);
    CHECK(good.err.contains("ROI 160 x 120"));
    const QStringList files = QDir(dir.file("timed")).entryList({"*.ser"});
    REQUIRE(files.size() == 1);
    CHECK(files.first().endsWith("-IR-Moon.ser"));
    CHECK(good.err.contains("record: saved"));
    CHECK(good.err.contains("15 frames"));
}
