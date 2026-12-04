// The program's command-line options, and doing what they ask to a window: at the start (src/app/main.cpp), and again
// when a second launch hands its options to the SlopCap already running (app/control_port.hpp) instead of opening
// another window that would find the camera taken.
#pragma once

#include <QCommandLineParser>
#include <QStringList>

namespace slopcap::app {

class MainWindow;

void addOptions(QCommandLineParser& args);

/// A --set's NAME=VALUE[@SECONDS] taken apart (seconds: 3 unless given).
struct TimedSet {
    QString name, value;
    double after = 3;
};
TimedSet parseSet(const QString& spec);

/// Everything the options ask of the window: the camera, the devices, the tab, the timed --sets and --snapshots.
/// atStart: this is the program's own start. Otherwise the options came from a second launch: they are done now (a
/// --set with no @SECONDS at once), and the ones that only mean something for a new window (--window, --quit-after,
/// --screenshot, --require) are returned as not done.
QStringList applyOptions(MainWindow& w, const QCommandLineParser& args, bool atStart);

}  // namespace slopcap::app
