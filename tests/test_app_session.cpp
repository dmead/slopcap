// The rail's Session page (app/session_page.hpp): the recordings in the recording folder read back from their notes,
// newest first, with what went wrong shown, a recording's notes in full, the spans (tonight, a week, everything), and
// that it follows a recording that ends while it shows.
#include "app/session_page.hpp"
#include "app/theme.hpp"
#include "app_harness.hpp"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTest>
#include <QTextStream>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

namespace {

/// A recording as SlopCap leaves one: a .ser (of `bytes` of anything: the page reads only the notes) and its notes.
void leave(const QString& folder, const QString& name, const QDateTime& startUtc, const QStringList& lines, qint64 bytes = 1000) {
    QFile ser(folder + "/" + name + ".ser");
    REQUIRE(ser.open(QIODevice::WriteOnly));
    ser.write(QByteArray(static_cast<int>(bytes), 'x'));
    ser.close();
    if (lines.isEmpty()) return;
    QFile notes(folder + "/" + name + ".txt");
    REQUIRE(notes.open(QIODevice::WriteOnly | QIODevice::Text));
    QTextStream o(&notes);
    o << "SlopCap capture\nFile=" << name << ".ser\nStart(UT)=" << startUtc.toString(Qt::ISODateWithMs) << "\n";
    for (const QString& line : lines) o << line << "\n";
}

}  // namespace

TEST_CASE("session: recordings read back from their notes", "[app][session]") {
    TempDir dir;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    // (nothing there, and a folder that isn't)
    CHECK(recordingsIn(dir.q()).isEmpty());
    CHECK(recordingsIn(dir.file("missing")).isEmpty());
    CHECK(recordingsIn("").isEmpty());

    leave(dir.q(), "2026-12-05-2101_2-L-Jupiter", now.addSecs(-600),
          {"Target=Jupiter", "Filter=L", "Camera=ZWO ASI585MC", "Duration=62.500 s", "Frames=7500", "FPS=120.00", "Dropped(camera)=0", "Dropped(disk)=0",
           "ROI=640x480", "Exposure=8000", "Gain=250", "CM2=123.4 deg"},
          5000);
    leave(dir.q(), "2026-12-05-2104_0-R-Jupiter", now.addSecs(-300),
          {"Target=Jupiter", "Filter=R", "Duration=30.000 s", "Frames=3000", "FPS=100.00", "Dropped(camera)=3", "Dropped(disk)=40", "Exposure=9500.5", "Gain=300"});
    leave(dir.q(), "2026-12-05-2106_0-Saturn", now.addSecs(-100), {"Target=Saturn", "Duration=1.000 s", "Frames=10", "FPS=10.00", "Error=the disk is full"});
    leave(dir.q(), "cut-short", now, {});   // a .ser with no notes
    leave(dir.q(), "2026-11-20-0100_0-Moon", now.addDays(-15), {"Target=Moon", "Duration=5.000 s", "Frames=500", "FPS=100.00"});
    QDir(dir.q()).mkdir("inside");
    leave(dir.file("inside"), "not-listed", now, {"Target=Mars"});   // (folders inside are someone else's business)
    QFile other(dir.file("sweep.csv"));
    REQUIRE(other.open(QIODevice::WriteOnly));
    other.close();

    const auto all = recordingsIn(dir.q());
    REQUIRE(all.size() == 5);
    // newest first, by when they began (the one without notes: by its file's time, which is now)
    CHECK(all[0].name == "cut-short");
    CHECK_FALSE(all[0].hasNotes);
    CHECK(all[0].frames == -1);
    CHECK(all[1].name == "2026-12-05-2106_0-Saturn");
    CHECK(all[1].error == "the disk is full");
    CHECK(all[2].name == "2026-12-05-2104_0-R-Jupiter");
    CHECK(all[2].droppedCamera == 3);
    CHECK(all[2].droppedDisk == 40);
    CHECK(all[2].exposureUs == Approx(9500.5));
    CHECK(all[3].name == "2026-12-05-2101_2-L-Jupiter");
    CHECK(all[3].hasNotes);
    CHECK(all[3].target == "Jupiter");
    CHECK(all[3].filter == "L");
    CHECK(all[3].camera == "ZWO ASI585MC");
    CHECK(all[3].frames == 7500);
    CHECK(all[3].seconds == Approx(62.5));
    CHECK(all[3].fps == Approx(120));
    CHECK(all[3].roi == "640x480");
    CHECK(all[3].gain == 250);
    CHECK(all[3].bytes == 5000);
    CHECK(std::abs(all[3].start.secsTo(now.addSecs(-600))) <= 1);
    CHECK(all[3].notes.contains({"CM2", "123.4 deg"}));
    CHECK(all[3].path.endsWith("2026-12-05-2101_2-L-Jupiter.ser"));
    CHECK(all[4].name == "2026-11-20-0100_0-Moon");
    CHECK(recordingsIn(dir.q(), 2).size() == 2);
}

TEST_CASE("session: the page: what was recorded, what went wrong, a recording's notes, and one that just ended", "[app][session]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    QDir().mkpath(dir.file("out"));
    const QString out = dir.file("out");
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(out);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto* page = p.sessionPage;
    QList<QUrl> opened;
    page->setOpener([&](const QUrl& url) {
        opened << url;
        return true;
    });

    // in the rail under Review; an empty folder says what will be here
    p.rail->entry("session")->click();
    CHECK(p.rail->open() == "session");
    CHECK(page->isVisible());
    CHECK(named<QLabel>(page, "Recording folder")->text() == QDir::toNativeSeparators(out));
    CHECK(page->count() == 0);
    CHECK(page->summary().startsWith("No recordings in this folder yet"));
    CHECK(page->details().isEmpty());
    CHECK_FALSE(button(page, "Open the notes")->isEnabled());
    button(page, "Open the folder")->click();
    REQUIRE(opened.size() == 1);
    CHECK(opened.back() == QUrl::fromLocalFile(out));

    // what other sessions left: one from tonight with drops, one that failed, one cut short, one from two weeks ago
    const QDateTime now = QDateTime::currentDateTimeUtc();
    leave(out, "a-R-Jupiter", now.addSecs(-30),
          {"Target=Jupiter", "Filter=R", "Duration=30.000 s", "Frames=3000", "FPS=100.00", "Dropped(camera)=3", "Dropped(disk)=40", "Exposure=9500", "Gain=300"},
          2'500'000);
    leave(out, "b-Saturn", now.addSecs(-20), {"Target=Saturn", "Duration=95.000 s", "Frames=10", "FPS=10.00", "Dropped(camera)=0", "Dropped(disk)=0", "Error=the disk is full"});
    leave(out, "cut-short", now.addSecs(-10), {});
    leave(out, "old-Moon", now.addDays(-15), {"Target=Moon", "Duration=5.000 s", "Frames=500", "FPS=100.00"});
    named<QPushButton>(page, "Refresh")->click();
    REQUIRE(page->count() == 3);   // tonight's
    CHECK(page->summary() == "3 recordings tonight · 3,010 frames · 3 MB · 1 with dropped frames · 1 ended with an error");
    // newest first; a .ser without notes is listed by its name, with dashes
    CHECK(page->cell(0, "Target") == "cut-short");
    CHECK(page->cell(0, "Frames") == "—");
    CHECK(page->cell(0, "Dropped") == "—");
    CHECK(page->cell(1, "Target") == "Saturn");
    CHECK(page->cell(1, "Filter") == "—");
    CHECK(page->cell(1, "Length") == "1 min 35 s");
    CHECK(page->cell(1, "Dropped") == "0");
    CHECK(page->table()->item(1, 1)->foreground().color() == theme::kRecText);   // it failed: its name in red
    CHECK(page->table()->item(1, 1)->toolTip() == "It ended with: the disk is full");
    CHECK(page->cell(2, "Target") == "Jupiter");
    CHECK(page->cell(2, "Filter") == "R");
    CHECK(page->cell(2, "Frames") == "3,000");
    CHECK(page->cell(2, "Length") == "30.0 s");
    CHECK(page->cell(2, "Rate") == "100.0 fps");
    CHECK(page->cell(2, "Dropped") == "43 (camera 3, disk 40)");
    CHECK(page->table()->item(2, 6)->foreground().color() == theme::kRecText);
    CHECK(page->cell(2, "Size") == "3 MB");
    CHECK(page->cell(2, "Exposure") == "9.50 ms");
    CHECK(page->cell(2, "Gain") == "300");
    CHECK(page->cell(2, "Time") == now.addSecs(-30).toLocalTime().toString("HH:mm:ss"));
    CHECK_FALSE(page->table()->editTriggers());   // nothing here changes a file

    // picking one shows its notes in full, and the notes open in the system's program
    page->table()->selectRow(2);
    CHECK(page->details().contains("Target             = Jupiter"));
    CHECK(page->details().contains("Dropped(disk)      = 40"));
    CHECK(labelWith(page, "a-R-Jupiter.ser")->isVisible());
    REQUIRE(button(page, "Open the notes")->isEnabled());
    button(page, "Open the notes")->click();
    REQUIRE(opened.size() == 2);
    CHECK(opened.back() == QUrl::fromLocalFile(out + "/a-R-Jupiter.txt"));
    page->table()->selectRow(0);
    CHECK(page->details().startsWith("This recording has no notes beside it"));
    CHECK_FALSE(button(page, "Open the notes")->isEnabled());

    // the spans: a week is the same three, everything has the old one too; back to tonight
    auto* span = named<QComboBox>(page, "Recordings shown");
    REQUIRE(pick(span, "The last 7 days"));
    CHECK(page->count() == 3);
    CHECK(page->summary().startsWith("3 recordings in the last 7 days"));
    REQUIRE(pick(span, "Everything in the folder"));
    REQUIRE(page->count() == 4);
    CHECK(page->cell(3, "Target") == "Moon");
    CHECK(page->cell(3, "Time").contains(QLocale(QLocale::English).toString(now.addDays(-15).toLocalTime(), "d MMM")));
    CHECK(page->summary().startsWith("4 recordings in the folder"));
    REQUIRE(pick(span, "Tonight"));
    CHECK(page->count() == 3);

    // a recording made now is in the list when it ends, the page showing; the one picked stays picked
    page->table()->selectRow(2);
    const QString ser = makeSer(dir.file("moon.ser"));
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.cam);
    REQUIRE(p.waitForFrames());
    QSignalSpy ended(&w, &MainWindow::recordingEnded);
    p.target->setCurrentText("Moon");
    CHECK(w.setNamed("RecordFrames", "20").isEmpty());
    REQUIRE(waitFor([&] { return ended.size() == 1; }, 15000));
    REQUIRE(waitFor([&] { return page->count() == 4; }, 3000));
    CHECK(page->cell(0, "Target") == "Moon");
    CHECK(page->cell(0, "Frames") == "20");
    CHECK(page->cell(0, "Dropped") == "0");
    CHECK(page->cell(0, "Gain") == "200");
    CHECK(page->table()->currentRow() == 3);
    CHECK(labelWith(page, "a-R-Jupiter.ser")->isVisible());
    page->table()->selectRow(0);
    CHECK(page->details().contains("Frames             = 20"));
    CHECK(page->details().contains("Camera             = "));

    // not showing: the folder is left alone until it is opened again
    w.showPane("");
    leave(out, "later-Mars", QDateTime::currentDateTimeUtc(), {"Target=Mars", "Duration=1.000 s", "Frames=5", "FPS=5.00"});
    page->refresh();
    CHECK(page->count() == 4);
    w.showPane("session");
    CHECK(page->count() == 5);
    CHECK(page->cell(0, "Target") == "Mars");

    // another folder: its recordings (none), and where the old ones are said to be when a span hides them
    QDir().mkpath(dir.file("other"));
    w.setOutputDir(dir.file("other"));
    CHECK(page->count() == 0);
    CHECK(named<QLabel>(page, "Recording folder")->text() == QDir::toNativeSeparators(dir.file("other")));
    leave(dir.file("other"), "old-Moon", now.addDays(-15), {"Target=Moon", "Duration=5.000 s", "Frames=500", "FPS=100.00"});
    named<QPushButton>(page, "Refresh")->click();
    CHECK(page->count() == 0);
    CHECK(page->summary() == "No recordings tonight (1 older ones are in the folder: pick a longer span at the right).");
    CHECK(m.takeUnexpected().isEmpty());
    p.disconnectCamera();
    clearSettings();
}
