#include "app/arguments.hpp"

#include "app/main_window.hpp"

#include <QTimer>

namespace slopcap::app {

void addOptions(QCommandLineParser& args) {
    args.addOption({"camera", "Connect to SPEC at start (asi, qhy:1, sim:FILE.ser, ...).", "SPEC"});
    args.addOption({"camera2", "The Live stack tab's second camera, on a binocular's other telescope (the same SPECs).", "SPEC"});
    args.addOption({"out", "Recording folder.", "DIR"});
    args.addOption({"record", "Start recording as soon as the camera is connected."});
    args.addOption({"window", "Window size WIDTHxHEIGHT.", "WxH"});
    args.addOption({"tab", "Open this tab: capture, focus, collimate, adc, align, livestack, sequence or mosaic.", "NAME"});
    args.addOption({"pane", "Open this page of the rail on the left: tonight, sky, framing, cameras, wheel, focuser, mount, guiding, platesolve, session or options.", "NAME"});
    args.addOption({"focuser", "Connect the focuser: HOST:PORT or indi[:HOST:PORT] (an INDI server's), eaf or eaf:N (a ZWO EAF plugged into "
                    "this computer), myfp2:PORT (myFocuserPro2, Gemini EAF), moonlite:PORT, qfocuser:PORT (QHY Q-Focuser), sim "
                    "(simulated). See --list-focusers.", "SPEC"});
    args.addOption({"list-focusers", "List the focusers found on this computer and the serial ports a serial focuser can be on, then quit."});
    args.addOption({"sweep", "Start a focus sweep once the focuser is ready (with --focuser)."});
    args.addOption({"sweep-range", "Sweep +- STEPS around the current position.", "STEPS"});
    args.addOption({"sweep-step", "Sweep step size.", "STEPS"});
    args.addOption({"sweep-frames", "Frames per sweep position.", "N"});
    args.addOption({"mount", "Drive the mount with SlopCap's own driver: lx200:COM3, onstep:tcp://HOST, nexstar:PORT, synscan:PORT, "
                    "skywatcher:PORT or skywatcher:udp://HOST, synscan-app, sim (see --list-mounts).", "SPEC"});
    args.addOption({"list-mounts", "List the mount specs and this computer's serial ports, then quit."});
    args.addOption({"wheel", "Open the filter wheel: efw, efw:N (ZWO EFW N) or sim:N (simulated, N slots).", "SPEC"});
    args.addOption({"list-wheels", "List the connected filter wheels, then quit."});
    args.addOption({"serve", "Share the camera with other SlopCaps on the network (remote viewing)."});
    args.addOption({"listen", "Share on this address only (implies --serve), e.g. 127.0.0.1.", "ADDRESS"});
    args.addOption({"connect", "Watch another SlopCap's camera: HOST[:PORT], or auto for the first one found on the network.", "HOST"});
    args.addOption({"set", "Set something SECONDS after start (default 3): NAME=VALUE[@SECONDS]. A camera control (Gain=60), or Record=1 / "
                    "Record=0, RecordFrames=N (a recording of N frames), Limit=SECONDS, Filter=NAME (turns the wheel), Roi=WxH[+X+Y] or "
                    "full, Bits=8, Focus=POSITION (or +N / -N), Target=NAME, Slots=A,B,C (the wheel's slot names), Out=DIR, Site=NAME (a saved site) or Site=LAT,LON. Repeatable.",
                    "SPEC"});
    args.addOption({"fullscreen", "Start in full view: the preview over the whole screen."});
    args.addOption({"software-preview", "Draw the live view in software, without OpenGL, as SlopCap does by itself where there is no OpenGL 3.3 "
                    "(Remote Desktop). Slower; for trying it. SLOPCAP_SOFTWARE_PREVIEW=1 does the same."});
    args.addOption({"screenshot", "Save a picture of the window to FILE just before quitting (with --quit-after).", "FILE"});
    args.addOption({"snapshot", "At SECONDS, save a picture of the window to FILE and print the status line (keeps running). Repeatable.",
                    "SECONDS:FILE"});
    args.addOption({"quit-after", "Quit after SECONDS (for scripts, smoke tests and screenshots). The exit code is 1 if something asked for "
                    "could not be done (the camera, a --set, a recording).", "SECONDS"});
    args.addOption({"require", "Quit with exit code 3 unless each of these is connected within 20 s, or as soon as one fails: a "
                    "comma-separated list of camera, wheel, focuser and mount.", "DEVICES"});
    args.addOption({"settings", "Keep settings in an INI file under DIR instead of the user's (tests; a second instance on one machine).", "DIR"});
    args.addOption({"new-instance", "Open another SlopCap even if one is running. Without this, a second launch hands its options to the "
                    "running one (see also: slopcap ctl help)."});
}

TimedSet parseSet(const QString& spec) {
    TimedSet t;
    t.name = spec.section('=', 0, 0).trimmed();
    QString rest = spec.section('=', 1);
    // the time is after the last @ (a value can have one of its own, a folder's name say), and only if it is a number
    if (const qsizetype at = rest.lastIndexOf('@'); at >= 0) {
        bool ok = false;
        const double after = rest.mid(at + 1).toDouble(&ok);
        if (ok) t.after = after, rest = rest.left(at);
    }
    t.value = rest;
    return t;
}

QStringList applyOptions(MainWindow& w, const QCommandLineParser& args, bool atStart) {
    QStringList notDone;
    if (!atStart)
        for (const char* o : {"window", "quit-after", "screenshot", "require", "software-preview"})
            if (args.isSet(o)) notDone << QString("--") + o;
    if (args.isSet("out")) w.setOutputDir(args.value("out"));
    if (args.isSet("camera")) w.connectCamera(args.value("camera"));
    if (args.isSet("camera2")) w.connectSecondCamera(args.value("camera2"));
    if (args.isSet("record")) w.toggleRecording();
    if (args.isSet("tab")) w.showTab(args.value("tab"));
    if (args.isSet("pane")) w.showPane(args.value("pane"));
    if (args.isSet("serve") || args.isSet("listen")) w.startSharing(args.value("listen"));
    if (args.isSet("connect")) {
        const QString c = args.value("connect");
        if (c == "auto") w.connectFirstRemote();
        else if (c.count(':') == 1) w.connectRemote(c.section(':', 0, 0), static_cast<quint16>(c.section(':', 1).toUInt()));
        else w.connectRemote(c);
    }
    for (const QString& spec : args.values("set")) {
        TimedSet t = parseSet(spec);
        if (!atStart && !spec.section('=', 1).contains('@')) t.after = 0;   // the window is there already
        QTimer::singleShot(static_cast<int>(t.after * 1000), &w, [&w, t, spec] {
            if (const QString why = w.setNamed(t.name, t.value); !why.isEmpty()) w.noteFailure(QString("--set %1: %2").arg(spec, why));
        });
    }
    if (args.isSet("fullscreen")) w.setFullView(true);
    for (const QString& spec : args.values("snapshot")) {
        const double at = spec.section(':', 0, 0).toDouble();
        const QString file = spec.section(':', 1, -1);   // the rest: a Windows path has its own colon
        QTimer::singleShot(static_cast<int>(at * 1000), &w, [&w, file] {
            w.grab().save(file);
            w.printSummary();
        });
    }
    if (args.isSet("focuser"))
        w.startFocuser(args.value("focuser"), args.isSet("sweep"), args.value("sweep-range").toInt(), args.value("sweep-step").toInt(),
                       args.value("sweep-frames").toInt());
    if (args.isSet("mount")) w.openMount(args.value("mount"));
    if (args.isSet("wheel")) w.openWheel(args.value("wheel"));
    return notDone;
}

}  // namespace slopcap::app
