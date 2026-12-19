// slopcap: the capture application.
//   slopcap [--camera SPEC] [--out DIR] [--record] [--screenshot FILE.png] [--quit-after SECONDS]
//   slopcap --camera SPEC --serve        share the camera with other SlopCaps on the network
//   slopcap --connect HOST[:PORT]|auto   watch (and steer) another SlopCap's camera
//   slopcap --camera A --camera2 B --tab binocular   two cameras on a binocular telescope, one live picture
//   slopcap --mount lx200:COM3           drive the mount without INDI (--list-mounts for the others)
//   slopcap --wheel efw                  open the ZWO filter wheel (--list-wheels)
//   slopcap --focuser eaf                connect the ZWO EAF on this computer's USB (--list-focusers)
//   slopcap --pane mount                 open one of the rail's panes (a device's connection and settings)
//   slopcap ctl COMMAND ...              do something to the SlopCap that is running (app/control_port.hpp)
// A second launch hands its options to the SlopCap already running, unless --new-instance.
#include "app/arguments.hpp"
#include "app/control_port.hpp"
#include "app/focus_controller.hpp"
#include "app/main_window.hpp"
#include "app/session_log.hpp"
#include "app/star_catalogue.hpp"
#include "app/theme.hpp"
#include "camera/open_camera.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/focuser.hpp"
#include "devices/mount.hpp"
#include "devices/serial_focusers.hpp"
#include "devices/wheel.hpp"
#include "mounts/open_mount.hpp"
#include "preview/preview_widget.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QSettings>
#include <QSurfaceFormat>
#include <QSysInfo>
#include <QTimer>

#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>

#ifdef _WIN32
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <windows.h>
#endif

namespace {

#ifdef _WIN32
/// Make the camera SDKs loadable before anything calls into them (they are delay-loaded). A DLL next to the exe wins
/// (lets you try a newer SDK); otherwise the copy embedded in the exe is written once to
/// %LOCALAPPDATA%\SlopCap\SlopCap\sdk\<content hash>\ and loaded from there. Without either, that camera brand is reported
/// as missing on the Cameras page.
void prepareCameraSdks() {
    const QString exeDir = QCoreApplication::applicationDirPath();
    for (const char* name : {"ASICamera2.dll", "qhyccd.dll", "PlayerOneCamera.dll", "toupcam.dll", "mallincam.dll", "EFW_filter.dll", "EAF_focuser.dll"}) {
        const QString beside = exeDir + "/" + name;
        if (QFile::exists(beside)) {
            LoadLibraryW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(beside).utf16()));
            continue;
        }
        QFile res(QString(":/sdk/") + name);
        if (!res.open(QIODevice::ReadOnly)) continue;
        const QByteArray bytes = res.readAll();
        const QString hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().left(12);
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/sdk/" + hash;
        const QString path = dir + "/" + name;
        if (!QFile::exists(path)) {
            QDir().mkpath(dir);
            QFile out(path + ".part");
            if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size()) continue;
            out.close();
            QFile::rename(path + ".part", path);
        }
        LoadLibraryW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()));
    }
}
#endif

void addAllOptions(QCommandLineParser& args) {
    args.setApplicationDescription("Planetary capture");
    args.addHelpOption();
    args.addVersionOption();
    slopcap::app::addOptions(args);
}

/// Options that only print something and quit (--help, --version, --list-*) open no window: with no display (over ssh
/// on Linux) QApplication aborts before anything is printed. Decided from argv, before there is an application to ask.
bool onlyPrints(int argc, char** argv) {
    QStringList list;
    for (int i = 0; i < argc; ++i) list << QString::fromLocal8Bit(argv[i]);
    QCommandLineParser args;
    addAllOptions(args);
    if (!args.parse(list)) return false;   // (Qt's own -platform and the like: answered once QApplication has taken them)
    for (const char* o : {"help", "help-all", "version", "list-mounts", "list-focusers", "list-wheels"})
        if (args.isSet(o)) return true;
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "ctl") == 0) {   // a word to the SlopCap that is running: no window, no log
        QCoreApplication app(argc, argv);
        return slopcap::app::ControlPort::runClient(QCoreApplication::arguments().mid(2));
    }
    QSurfaceFormat::setDefaultFormat(slopcap::preview::surfaceFormat());

    std::unique_ptr<QCoreApplication> appHolder;
    if (onlyPrints(argc, argv)) appHolder = std::make_unique<QCoreApplication>(argc, argv);
    else appHolder = std::make_unique<QApplication>(argc, argv);
    QCoreApplication& app = *appHolder;
    QCoreApplication::setOrganizationName("SlopCap");
    QCoreApplication::setApplicationName("SlopCap");
    QCoreApplication::setApplicationVersion(SLOPCAP_GIT);
    QCommandLineParser args;
    addAllOptions(args);
    // Not process(): on Windows that answers --help, --version and a wrong option in a message box, which waits for
    // ever where nobody can press OK (over ssh, from a script). They are answered on the console instead.
    if (!args.parse(QCoreApplication::arguments())) {
        slopcap::app::ControlPort::useParentConsole();
        std::fprintf(stderr, "slopcap: %s\n(slopcap --help lists the options)\n", qPrintable(args.errorText()));
        return 2;
    }
    if (args.isSet("version")) {
        slopcap::app::ControlPort::useParentConsole();
        std::printf("SlopCap %s\n", SLOPCAP_GIT);
        return 0;
    }
    if (args.isSet("help") || args.isSet("help-all")) {
        slopcap::app::ControlPort::useParentConsole();
        std::fputs(qPrintable(args.helpText()), stdout);
        return 0;
    }
    QStringList required;
    for (const QString& d : args.value("require").split(',', Qt::SkipEmptyParts)) {
        required << d.trimmed().toLower();
        if (required.back() != "camera" && required.back() != "wheel" && required.back() != "focuser" && required.back() != "mount") {
            std::fprintf(stderr, "slopcap: --require: no device '%s' (camera, wheel, focuser, mount)\n", qPrintable(d));
            return 2;
        }
    }
    const bool lists = args.isSet("list-mounts") || args.isSet("list-focusers") || args.isSet("list-wheels");
    // One SlopCap per user and settings folder: a second launch would find the camera and the devices taken, so its
    // options go to the one that is running, which also comes to the front.
    const QString portName = slopcap::app::ControlPort::nameFor(args.value("settings"));
    bool portTaken = false;
    if (!lists) {
        if (args.isSet("new-instance")) {
            portTaken = slopcap::app::ControlPort::ask(portName, {{"cmd", "status"}}, 300, 3000).has_value();
        } else if (const auto reply = slopcap::app::ControlPort::ask(
                       portName, {{"cmd", "args"}, {"args", QJsonArray::fromStringList(QCoreApplication::arguments().mid(1))}}, 300, 30000)) {
            const QStringList notDone = (*reply)["notDone"].toVariant().toStringList();
            std::fprintf(stderr, "slopcap: already running: it was given these options%s%s\n",
                         notDone.isEmpty() ? "" : ", except ", qPrintable(notDone.join(", ")));
            if (!(*reply)["ok"].toBool()) std::fprintf(stderr, "slopcap: %s\n", qPrintable((*reply)["error"].toString()));
            return (*reply)["ok"].toBool() ? 0 : 1;
        }
    }

    const QString logFile = slopcap::app::sessionlog::start();
    qInfo().noquote() << "SlopCap" << SLOPCAP_GIT << "· Qt" << qVersion() << "·" << QSysInfo::prettyProductName() << "·"
                      << QSysInfo::machineHostName() << "· args:" << QCoreApplication::arguments().mid(1).join(' ');
    qInfo().noquote() << "log:" << (logFile.isEmpty() ? "(stderr only)" : logFile);
#ifdef _WIN32
    prepareCameraSdks();
#endif
    // Joined however main ends, so the SDK is never mid-call at exit. (Not std::jthread: Xcode 16's libc++ lacks it.)
    struct JoinOnExit {
        std::thread t;
        ~JoinOnExit() { t.join(); }
    } cameraPrep{std::thread([] { slopcap::prepareCameras(); })};

    if (args.isSet("list-mounts")) {
        std::fputs(slopcap::mounts::mountSpecHelp().c_str(), stdout);
        return 0;
    }
    if (args.isSet("list-focusers")) {
        // what was found, then how the ones that can't be found by looking are named (no serial port is written to here)
        for (const auto& l : slopcap::listSdkFocusers()) std::printf("%s\n", l.c_str());
        std::printf("indi     the focuser on an INDI server (indi:HOST:PORT; the one set on the Focuser page otherwise)\n");
        std::printf("on a serial port, by kind: myfp2:PORT (myFocuserPro2, Gemini EAF), moonlite:PORT, qfocuser:PORT (PORT@BAUD for another speed)\n");
        return 0;
    }
    if (args.isSet("list-wheels")) {
        for (const auto& l : slopcap::listWheels()) std::printf("%s\n", l.c_str());
        return 0;
    }
    if (args.isSet("settings")) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, args.value("settings"));
    }
    slopcap::app::theme::apply(static_cast<QApplication&>(app));   // (everything that only prints has returned by now)
    slopcap::app::StarCatalogueFiles::stars().loadInBackground();   // the stars, if they were downloaded (Options → Catalogues)
    if (args.isSet("software-preview")) slopcap::preview::PreviewWidget::forceSoftware(true);   // (before the window makes its preview)

    slopcap::app::MainWindow w;
    // run by a script: nothing waits for a click, and what could not be done is in the exit code
    const bool unattended = args.isSet("quit-after") || !required.isEmpty();
    w.setUnattended(unattended);
    if (args.isSet("window")) {
        const auto wh = args.value("window").split('x');
        w.resize(wh.value(0).toInt(), wh.value(1).toInt());
    }
    w.show();
    slopcap::app::ControlPort port(w);
    if (portTaken) qInfo().noquote() << "control: another SlopCap has the control port" << portName << "(this one has none: give it its own --settings)";
    else if (port.listen(portName)) qInfo().noquote() << "control: listening on" << port.name();
    else qWarning().noquote() << "control: can't listen on" << portName << "-" << port.errorString();
    slopcap::app::applyOptions(w, args, true);
    if (!args.isSet("quit-after")) w.showTipsAtStart();   // not over a smoke test's or a screenshot's window

    if (!required.isEmpty()) {
        // Unless everything asked for is there, stop now: a night's script carrying on without its mount records the
        // wrong thing for hours.
        auto* armed = new bool(true);
        auto fail = [&w, &app, armed](const QString& why) {
            if (!*armed) return;
            *armed = false;
            qCritical().noquote() << "require:" << why;
            std::fprintf(stderr, "slopcap: --require: %s\n", qPrintable(why));
            w.stopCapture();
            QTimer::singleShot(0, &app, [] { QCoreApplication::exit(3); });
        };
        auto missing = [&w, required] {
            QStringList m;
            for (const QString& d : required)
                if (!w.deviceReady(d)) m << d;
            return m;
        };
        if (required.contains("camera") && !w.deviceReady("camera")) fail("the camera did not open");
        if (required.contains("wheel")) QObject::connect(&w.filterWheel(), &slopcap::devices::FilterWheel::failed, &w, [fail](const QString& why) { fail("filter wheel: " + why); });
        if (required.contains("focuser")) QObject::connect(&w.focusControl().focuser(), &slopcap::devices::Focuser::failed, &w, [fail](const QString& why) { fail("focuser: " + why); });
        if (required.contains("mount")) QObject::connect(&w.mountDevice(), &slopcap::devices::Mount::failed, &w, [fail](const QString& why) { fail("mount: " + why); });
        auto* poll = new QTimer(&w);
        auto* clock = new QElapsedTimer;
        clock->start();
        QObject::connect(poll, &QTimer::timeout, &w, [poll, clock, armed, fail, missing] {
            const QStringList m = missing();
            if (m.isEmpty()) {
                if (*armed) qInfo().noquote() << "require: all connected";
                *armed = false;   // (a device lost later is the night's business, not the start's)
                poll->stop();
            } else if (clock->elapsed() >= 20000) {
                fail("not connected after 20 s: " + m.join(", "));
                poll->stop();
            }
        });
        poll->start(100);
    }
    if (args.isSet("quit-after")) {
        QTimer::singleShot(static_cast<int>(args.value("quit-after").toDouble() * 1000), &app, [&] {
            if (args.isSet("screenshot")) w.grab().save(args.value("screenshot"));
            w.printSummary();   // live numbers
            w.stopCapture();
            w.printSummary();   // what was saved, if recording
            w.quitSafely();     // (a sweep still running: the focuser back first)
        });
    }
    const int code = QApplication::exec();
    return code ? code : w.failures() ? 1 : 0;
}
