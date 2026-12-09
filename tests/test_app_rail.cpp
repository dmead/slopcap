// The rail down the window's left edge (app/device_rail.hpp): its headings and entries (the devices' pages, the
// window's tabs, Options), a pane open at a time as a page in the tab's columns' place, full view; the Cameras page
// with its two areas (app/cameras_page.hpp: the same cameras in
// both boxes, connecting each, why one didn't open, the facts, the settings); and the Mount pane through the window
// (which mount, connect at start, the way from the Capture tab's mount panel to the log). What the other panes' fields
// set is with the thing they set: the focuser's and the optics in test_app_window.cpp and test_app_focus.cpp, the
// wheel's in test_app_wheel.cpp, the mount's own settings and the panes on their own in test_app_panels.cpp.
#include "app/binocular_panel.hpp"
#include "app/cameras_page.hpp"
#include "app/device_panes.hpp"
#include "app/filter_wheel_pane.hpp"
#include "app/focus_controller.hpp"
#include "app/mount_pane.hpp"
#include "app/mount_section.hpp"
#include "app_harness.hpp"
#ifdef SLOPCAP_FAKE_ASI
#include "fakes/fake_sdk.hpp"
#endif
#include "preview/preview_widget.hpp"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

#include <map>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

namespace {

/// The cameras a box lists (not its "Replay a recording…" line, nor the rule above that).
QStringList listed(CameraArea* area) {
    QStringList out;
    for (int i = 0; i < area->box()->count(); ++i)
        if (!area->box()->itemText(i).startsWith("Replay") && !area->box()->itemText(i).isEmpty()) out << area->box()->itemText(i);
    return out;
}

/// An INDI server with one focuser, as much of one as SlopCap's client asks of it: a position, and (where `probe`)
/// the temperature probe most focusers have. On a port of its own, so two of these never meet.
class FakeFocuserServer : public QTcpServer {
public:
    explicit FakeFocuserServer(std::optional<double> probe) {
        listen(QHostAddress::LocalHost, 0);
        connect(this, &QTcpServer::newConnection, this, [this, probe] {
            client_ = nextPendingConnection();
            say(R"(<defNumberVector device="Fake Focuser" name="ABS_FOCUS_POSITION" state="Ok" perm="rw">)"
                R"(<defNumber name="FOCUS_ABSOLUTE_POSITION" min="0" max="100000" step="1">5000</defNumber></defNumberVector>)");
            if (probe)
                say(QString(R"(<defNumberVector device="Fake Focuser" name="FOCUS_TEMPERATURE" state="Ok" perm="ro">)"
                            R"(<defNumber name="TEMPERATURE" min="-50" max="70" step="0">%1</defNumber></defNumberVector>)")
                        .arg(*probe));
        });
    }
    QString address() const { return QString("127.0.0.1:%1").arg(serverPort()); }
    void setTemperature(double t) {
        say(QString(R"(<setNumberVector device="Fake Focuser" name="FOCUS_TEMPERATURE" state="Ok"><oneNumber name="TEMPERATURE">%1</oneNumber></setNumberVector>)").arg(t));
    }

private:
    void say(const QString& xml) {
        if (!client_) return;
        client_->write(xml.toUtf8());
        client_->flush();
    }
    QPointer<QTcpSocket> client_;
};

/// The window's header: the bar the Target box is in.
QWidget* header(MainWindow& w) {
    for (auto* f : w.findChildren<QFrame*>())
        if (f->property("role").toString() == "header") return f;
    return nullptr;
}

/// How the rail's entries looked when last painted, and that as it stood when a page was shown: the rail is to show
/// the choice before the page it opens is laid out and drawn (a page that takes a moment would otherwise leave the
/// old entry lit beside the new one meanwhile).
class PaintWatch : public QObject {
public:
    PaintWatch(const QList<QAbstractButton*>& entries, QWidget* page) {
        for (auto* b : entries) b->installEventFilter(this);
        page->installEventFilter(this);
    }
    std::map<QAbstractButton*, bool> painted;   ///< each entry: lit when it was last painted
    std::optional<std::map<QAbstractButton*, bool>> atShow;   ///< `painted` when the page was first shown

protected:
    bool eventFilter(QObject* o, QEvent* e) override {
        auto* b = qobject_cast<QAbstractButton*>(o);
        if (b && e->type() == QEvent::Paint) painted[b] = b->isChecked();
        if (!b && e->type() == QEvent::Show && !atShow) atShow = painted;
        return false;
    }
};

bool pickable(CameraArea* area, int line) { return static_cast<bool>(area->box()->model()->flags(area->box()->model()->index(line, 0)) & Qt::ItemIsEnabled); }

}  // namespace

TEST_CASE("rail: the one menu under its headings, one pane open at a time as a page, hidden in full view", "[app][rail]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(400, 900);   // (as narrow as the window gets)
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    const int narrowest = w.width();
    CHECK(narrowest > 1000);
    auto* rail = p.rail;
    const QStringList keys{"tonight", "sky", "framing", "cameras", "wheel", "focuser", "mount", "guiding", "platesolve", "session", "options"};

    // the entries, top to bottom at the window's left edge, Options at the foot
    CHECK(rail->keys() == keys);
    CHECK(rail->isVisible());
    CHECK(rail->mapTo(&w, QPoint(0, 0)).x() == 0);
    CHECK(rail->mapTo(&w, QPoint(0, 0)).x() + rail->width() < p.preview->mapTo(&w, QPoint(0, 0)).x());
    QStringList names;
    int below = -1;
    for (const auto& key : keys) {
        CAPTURE(key.toStdString());
        auto* e = rail->entry(key);
        REQUIRE(e);
        CHECK(e->isVisible());
        CHECK(e->isCheckable());
        CHECK_FALSE(e->isChecked());
        CHECK(e->y() > below);
        below = e->y() + e->height() - 1;
        names << e->accessibleName();
        CHECK_FALSE(rail->connected(key));   // nothing is connected yet
    }
    CHECK(names == QStringList{"Tonight", "Sky", "Framing", "Cameras", "Filter wheel", "Focuser", "Mount", "Guiding", "Plate solve", "Session", "Options"});
    for (auto* b : rail->findChildren<QPushButton*>()) {
        CHECK_FALSE(b->text().contains("Second"));   // one entry for both cameras
        CHECK_FALSE(b->text().contains('\n'));       // each name on one line
        CHECK(b->x() + b->width() <= rail->width());
    }
    CHECK_FALSE(rail->entry("nothing"));
    // the tabs are entries of the rail too (the header has none): in the order of a night under their headings, the
    // ones not built yet shown but not to be picked; Options at the foot, apart from the rest
    QStringList tabs;
    int under = rail->entry("guiding")->y();
    for (const int id : {MainWindow::Collimate, MainWindow::Adc, MainWindow::Focus, MainWindow::Align, MainWindow::Capture,
                         MainWindow::Binocular, MainWindow::Sequence, MainWindow::Mosaic}) {
        auto* b = p.modes->button(id);
        REQUIRE(b);
        CHECK(rail->isAncestorOf(b));
        CHECK(b->isVisible());
        CHECK(b->isCheckable());
        CHECK(b->y() > under);
        under = b->y();
        CHECK(b->isEnabled());
        CHECK_FALSE(b->toolTip().isEmpty());
        tabs << b->text();
    }
    CHECK(tabs == QStringList{"Collimate", "ADC", "Focus", "Align", "Capture", "Live stack", "Sequence", "Mosaic"});
    CHECK_FALSE(header(w)->isAncestorOf(p.modes->button(MainWindow::Capture)));
    QStringList headings;
    int last = -1;
    for (auto* l : rail->findChildren<QLabel*>()) {
        CHECK(l->isVisible());
        CHECK(l->y() > last);
        last = l->y();
        headings << l->accessibleName();
    }
    CHECK(headings == QStringList{"Plan", "Equipment", "Set up", "Image", "Review"});
    CHECK(rail->findChildren<QLabel*>().at(4)->y() > p.modes->button(MainWindow::Mosaic)->y());
    CHECK(rail->findChildren<QLabel*>().at(4)->y() < rail->entry("session")->y());
    CHECK(rail->findChildren<QLabel*>().at(0)->y() < rail->entry("tonight")->y());
    CHECK(rail->findChildren<QLabel*>().at(1)->y() < rail->entry("cameras")->y());
    CHECK(rail->findChildren<QLabel*>().at(1)->y() > rail->entry("framing")->y());
    CHECK(rail->findChildren<QLabel*>().at(2)->y() > rail->entry("guiding")->y());
    CHECK(rail->findChildren<QLabel*>().at(3)->y() > p.modes->button(MainWindow::Align)->y());
    CHECK(rail->entry("options")->y() - (rail->entry("session")->y() + rail->entry("session")->height()) > 40);
    CHECK(rail->entry("options")->y() + rail->entry("options")->height() <= rail->height());
    // the gear and its dialog are gone from the header
    CHECK_FALSE(button(&w, "⚙"));
    for (auto* b : w.findChildren<QPushButton*>()) CHECK(b->toolTip() != "Settings");

    // nothing open at the start: the tab's own columns
    CHECK(rail->open().isEmpty());
    CHECK_FALSE(rail->panes()->isVisible());
    CHECK(p.left->isVisible());

    // each entry opens its own pane: a page with everything to the right of the rail, where the tab's three columns
    // were; the others close
    const std::vector<QWidget*> content{p.tonightPage, p.skyPage, p.framingPage, p.camerasPage, p.wheelPane, p.focuserPane, p.mountPane, p.guidingPane, p.plateSolve, p.sessionPage, p.optionsPane};
    for (int i = 0; i < keys.size(); ++i) {
        CAPTURE(keys[i].toStdString());
        rail->entry(keys[i])->click();
        CHECK(rail->open() == keys[i]);
        CHECK(rail->panes()->isVisible());
        CHECK(rail->panes()->mapTo(&w, QPoint(0, 0)).x() == rail->width() + 1);   // (a 1 px line between them)
        CHECK(rail->panes()->width() == w.width() - rail->width() - 1);
        CHECK(rail->pane(keys[i])->isAncestorOf(content[static_cast<std::size_t>(i)]));
        CHECK_FALSE(p.left->isVisible());
        CHECK_FALSE(p.right->isVisible());
        CHECK_FALSE(p.preview->isVisible());
        CHECK(p.modes->button(MainWindow::Capture)->isVisible());   // the rail stays, with the way back to the tabs
        CHECK(p.target->isVisible());                               // and the header
        CHECK(p.fState->isVisible());                               // and the bar at the foot
        for (int j = 0; j < keys.size(); ++j) {
            CHECK(rail->entry(keys[j])->isChecked() == (i == j));
            CHECK(content[static_cast<std::size_t>(j)]->isVisible() == (i == j));
        }
        CHECK(w.width() == narrowest);   // a pane never widens the window
    }
    // the open entry, clicked again, closes its pane: the tab as it was
    rail->entry("options")->click();
    CHECK(rail->open().isEmpty());
    CHECK_FALSE(rail->panes()->isVisible());
    CHECK_FALSE(p.optionsPane->isVisible());
    CHECK(p.left->isVisible());
    CHECK(p.right->isVisible());
    CHECK(p.preview->isVisible());
    CHECK(w.width() == narrowest);
    for (const auto& key : keys) CHECK_FALSE(rail->entry(key)->isChecked());

    // by name, as --pane does: any case; a name it doesn't have changes nothing; none closes; the names of the panes
    // and parts there once were open the page that has them now
    w.showPane("Mount");
    CHECK(rail->open() == "mount");
    CHECK(p.mountPane->isVisible());
    w.showPane("cameras");
    CHECK(rail->open() == "cameras");
    CHECK_FALSE(p.mountPane->isVisible());
    w.showPane("telescope");
    CHECK(rail->open() == "cameras");
    w.showPane("focuser");
    w.showPane("camera2");
    CHECK(rail->open() == "cameras");
    w.showPane("focuser");
    w.showPane("camera");
    CHECK(rail->open() == "cameras");
    w.showPane("mount:log");
    CHECK(rail->open() == "mount");
    w.showPane("");
    CHECK(rail->open().isEmpty());
    CHECK(p.left->isVisible());

    // one thing shows, one thing is lit: no tab while a page of the rail's has the window, the tab again after it
    auto litTabs = [&] {
        int n = 0;
        for (auto* b : p.modes->buttons()) n += b->isChecked();
        return n;
    };
    w.showPane({});
    CHECK(litTabs() == 1);
    CHECK(p.modes->checkedId() == static_cast<int>(p.mode));
    w.showPane("wheel");
    CHECK(litTabs() == 0);
    CHECK(rail->entry("wheel")->isChecked());
    w.showPane("mount");   // from one page to another: still none
    CHECK(litTabs() == 0);
    w.setMode(MainWindow::Focus);   // the tab under the page changes (a sweep asked for from elsewhere): still none lit
    CHECK(litTabs() == 0);
    rail->entry("mount")->click();   // the page closed from the rail: the tab that is showing lights up
    CHECK(litTabs() == 1);
    CHECK(p.modes->checkedId() == MainWindow::Focus);
    for (const QString& key : rail->keys()) CHECK_FALSE(rail->entry(key)->isChecked());
    w.setMode(MainWindow::Capture);

    // a tab picked in the rail goes back to the tabs, at that one; also the tab that was showing
    w.showPane("focuser");
    p.modes->button(MainWindow::Binocular)->click();
    CHECK(rail->open().isEmpty());
    CHECK(litTabs() == 1);
    CHECK(p.modes->checkedId() == MainWindow::Binocular);
    CHECK_FALSE(p.focuserPane->isVisible());
    CHECK(p.mode == MainWindow::Binocular);
    CHECK(p.left->isVisible());
    CHECK(p.left->currentIndex() == MainWindow::Binocular);
    CHECK(p.bino->left()->isVisible());
    w.showPane("options");
    p.modes->button(MainWindow::Binocular)->click();
    CHECK(rail->open().isEmpty());
    CHECK(p.bino->left()->isVisible());
    w.showPane("options");
    w.showTab("capture");
    CHECK(rail->open().isEmpty());
    CHECK(p.mode == MainWindow::Capture);
    CHECK(p.preview->isVisible());

    // the rail is painted with the choice before the page is shown: one entry lit, never two while a page is built
    {
        QList<QAbstractButton*> entries = p.modes->buttons();
        for (const QString& key : rail->keys()) entries << rail->entry(key);
        auto* capture = p.modes->button(MainWindow::Capture);
        pump(100);
        PaintWatch toPage(entries, p.framingPage);
        rail->entry("framing")->click();
        REQUIRE(toPage.atShow);
        CHECK(toPage.atShow->count(rail->entry("framing")));
        CHECK(toPage.atShow->count(capture));
        CHECK(toPage.atShow->at(rail->entry("framing")) == true);
        CHECK(toPage.atShow->at(capture) == false);
        pump(100);
        PaintWatch toTab(entries, p.left);
        capture->click();
        REQUIRE(toTab.atShow);
        CHECK(toTab.atShow->count(rail->entry("framing")));
        CHECK(toTab.atShow->count(capture));
        CHECK(toTab.atShow->at(rail->entry("framing")) == false);
        CHECK(toTab.atShow->at(capture) == true);
        CHECK(rail->open().isEmpty());
    }

    // full view: the picture has the screen, without the rail or a pane; back, they are as they were
    w.showPane("options");
    w.setFullView(true);
    CHECK_FALSE(rail->isVisible());
    CHECK_FALSE(rail->panes()->isVisible());
    CHECK_FALSE(p.optionsPane->isVisible());
    CHECK_FALSE(p.left->isVisible());
    CHECK_FALSE(p.right->isVisible());
    CHECK(p.preview->isVisible());
    w.setFullView(false);
    CHECK(rail->isVisible());
    CHECK(rail->open() == "options");
    CHECK(p.optionsPane->isVisible());
    CHECK_FALSE(p.left->isVisible());
    CHECK_FALSE(p.right->isVisible());
    CHECK_FALSE(p.preview->isVisible());
    w.showPane("");
    w.setFullView(true);
    CHECK_FALSE(rail->isVisible());
    CHECK_FALSE(p.left->isVisible());
    w.setFullView(false);
    CHECK(rail->isVisible());
    CHECK(p.left->isVisible());
    CHECK(p.right->isVisible());
    CHECK_FALSE(rail->panes()->isVisible());

    // the pane that was open isn't kept for the next start
    w.showPane("mount");
    w.close();
    MainWindow again;
    MainWindowProbe p2(again);
    CHECK(p2.rail->open().isEmpty());
    CHECK(m.takeUnexpected().isEmpty());   // and none of it opened a dialog
}

TEST_CASE("rail: the Cameras page: two areas alike, each with its box, why a camera didn't open, facts and settings", "[app][rail][cameras]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.showPane("cameras");
    auto* one = p.camerasPage->first();
    auto* two = p.camerasPage->second();
    auto* page = p.rail->pane("cameras");

    // one above the other, named by what they are for
    QLabel* first = labelWith(page, "CAMERA 1 · CAPTURE");
    QLabel* second = labelWith(page, "CAMERA 2 · BINOCULAR (OPTIONAL)");
    REQUIRE(first);
    REQUIRE(second);
    CHECK(one->isAncestorOf(first));
    CHECK(two->isAncestorOf(second));
    CHECK(one->isVisible());
    CHECK(two->isVisible());
    CHECK(one->mapTo(page, QPoint(0, 0)).y() + one->height() <= two->mapTo(page, QPoint(0, 0)).y());
    CHECK(one->width() == two->width());
    // laid out alike: the box, the refresh button and Connect in a row at the same places, the facts and the settings under them
    for (auto* area : {one, two}) {
        CHECK(area->box()->isVisible());
        CHECK_FALSE(area->box()->isEditable());   // picked from, never typed into
        CHECK(area->box()->currentIndex() == -1);
        CHECK(area->box()->placeholderText() == "Pick a camera");
        CHECK(area->box()->isEnabled());
        CHECK(area->againButton()->isVisible());
        CHECK(area->againButton()->text().isEmpty());   // an icon, with its name for a screen reader and in the tooltip
        CHECK_FALSE(area->againButton()->icon().isNull());
        CHECK(area->againButton()->accessibleName() == "Refresh");
        CHECK(area->againButton()->toolTip().startsWith("Refresh"));
        CHECK(area->connectButton()->isVisible());
        CHECK(area->connectButton()->text() == "Connect");
        CHECK(area->box()->x() < area->againButton()->x());
        CHECK(area->againButton()->x() < area->connectButton()->x());
        CHECK(labelWith(area, "SETTINGS"));
        CHECK(area->controls()->boxes().empty());
        CHECK(area->message().isEmpty());
    }
    CHECK(one->box()->x() == two->box()->x());
    CHECK(one->connectButton()->x() == two->connectButton()->x());
    // the facts: the same names in both, a dash for everything while there is no camera
    const QStringList facts{"State", "Name", "Maker", "Serial", "Sensor", "Sensor size", "Pixel size", "ADC", "Binning", "In use",
                            "Exposure", "Gain", "Offset", "Frame rate", "Dropped", "Temperature", "Cooler", "SDK"};
    for (auto* area : {one, two})
        for (const auto& name : facts) {
            CAPTURE(name.toStdString());
            CHECK(labelWith(area, name));
            if (name != "State") CHECK(area->fact(name) == "—");
        }
    CHECK(one->fact("State") == "Not connected");
    CHECK(two->fact("State") == "Not connected");
    CHECK(labelWith(two, "Optional: "));

    // both boxes list the same cameras, and each offers to replay a recording (nothing can be typed into them)
    CHECK(listed(one) == listed(two));
    CHECK(one->box()->findText("Replay a recording", Qt::MatchStartsWith) >= 0);
    CHECK(two->box()->findText("Replay a recording", Qt::MatchStartsWith) >= 0);
    // a click anywhere on a box opens its list, at its left end as at its arrow
    for (const int x : {12, one->box()->width() / 2, one->box()->width() - 8}) {
        CAPTURE(x);
        QTest::mouseClick(one->box(), Qt::LeftButton, Qt::NoModifier, QPoint(x, one->box()->height() / 2));
        CHECK(waitFor([&] { return one->box()->view()->isVisible(); }, 2000));
        one->box()->hidePopup();
        CHECK(waitFor([&] { return !one->box()->view()->isVisible(); }, 2000));
    }
    // Connect with nothing picked says what to do
    for (auto* area : {one, two}) {
        area->choose("");
        area->connectButton()->click();
        CHECK(area->message().contains("Pick a camera"));
        CHECK(labelWith(area, "Pick a camera")->isVisible());
    }
    CHECK_FALSE(p.cam);
    CHECK_FALSE(p.bino->hasSecond());

    // a camera that doesn't open says why beside its box, in both areas, and stays said; no dialog over the page
    one->choose("sim:" + dir.file("missing.ser"));   // (as --camera names it: not one of the lines)
    one->connectButton()->click();
    CHECK_FALSE(p.cam);
    CHECK(one->message().startsWith("Could not open sim:"));
    CHECK(labelWith(one, "Could not open sim:")->isVisible());
    CHECK_FALSE(one->message().contains("Another program"));   // (a recording isn't a camera someone else has)
    two->choose("sim-loop:" + dir.file("missing.ser"));
    two->connectButton()->click();
    CHECK_FALSE(p.bino->hasSecond());
    CHECK(two->message().startsWith("Could not open sim-loop:"));
    CHECK(labelWith(two, "Could not open sim-loop:")->isVisible());
    CHECK(p.fMessage->text().startsWith("Second camera:"));
    CHECK(two->box()->isEnabled());
    CHECK(two->connectButton()->text() == "Connect");
    pump(1200);   // (the facts' timer has turned)
    CHECK(one->message().startsWith("Could not open sim:"));
    CHECK(two->message().startsWith("Could not open sim-loop:"));
    CHECK(m.takeUnexpected().isEmpty());

    // a camera that is none of the lines has a line of its own, the first, while it is chosen: a recording as camera
    // 1, another as camera 2
    const QString a = makeSer(dir.file("a.ser")), b = makeSer(dir.file("b.ser"), 160, 120);
    one->choose(" sim-loop:" + a + " ");
    CHECK(one->box()->currentIndex() == 0);
    CHECK(one->box()->currentText() == "Replaying a.ser");
    one->connectButton()->click();
    REQUIRE(p.cam);
    CHECK(one->message().isEmpty());
    CHECK_FALSE(p.bino->hasSecond());
    CHECK(p.rail->connected("cameras"));
    CHECK(one->connectButton()->text() == "Disconnect");
    CHECK_FALSE(one->box()->isEnabled());
    CHECK(one->chosen() == "sim-loop:" + a);
    two->choose("sim-loop:" + b);
    two->connectButton()->click();
    REQUIRE(p.bino->hasSecond());
    CHECK(two->message().isEmpty());
    CHECK(p.bino->secondSpec() == "sim-loop:" + b);
    CHECK(two->connectButton()->text() == "Disconnect");
    CHECK_FALSE(two->box()->isEnabled());
    CHECK(QSettings().value("binocular/second").toString() == "sim-loop:" + b);

    // each area has its own camera's facts; what a replayed recording doesn't say is a dash
    CHECK(one->fact("Name") == "SER replay: a.ser");
    CHECK(two->fact("Name") == "SER replay: b.ser");
    for (auto* area : {one, two}) {
        CHECK(area->fact("Maker") == "Simulated");
        CHECK(area->fact("Sensor") == "Colour · RGGB");
        CHECK(area->fact("ADC") == "8-bit");
        CHECK(area->fact("Binning") == "1×");
        CHECK(area->fact("Exposure").startsWith("10 ms ("));
        CHECK(area->fact("Gain") == "200 (0 – 600)");
        CHECK(area->fact("Offset") == "1 (0 – 200)");
        for (const char* none : {"Pixel size", "Temperature", "Cooler", "SDK"}) CHECK(area->fact(none) == "—");
    }
    CHECK(one->fact("Sensor size") == "320 × 240 px");
    CHECK(two->fact("Sensor size") == "160 × 120 px");
    CHECK(one->fact("In use") == "320 × 240 at 0, 0 · 8-bit");
    CHECK(two->fact("In use") == "160 × 120 at 0, 0 · 8-bit");
    CHECK(one->fact("State") == "Previewing");
    CHECK(two->fact("State") == "Connected · stacked on the Live stack tab");
    // the live ones come with the timer, while the page shows
    CHECK(waitFor([&] { return one->fact("Frame rate").endsWith(" fps") && two->fact("Frame rate").endsWith(" fps"); }, 5000));
    CHECK(one->fact("Dropped") == "0");
    CHECK(two->fact("Dropped") == "0");

    // each has its camera's settings, several to a row; camera 1's are the window's (the Capture tab's sliders follow)
    REQUIRE(one->controls()->boxes().size() == 3);
    REQUIRE(two->controls()->boxes().size() == 3);
    CHECK(one->controls()->boxes().at("Gain") == p.controlBoxes.at("Gain"));
    CHECK(one->controls()->boxes().at("Gain")->y() == one->controls()->boxes().at("Offset")->y());   // (a row, not a column)
    CHECK(one->controls()->boxes().at("Gain")->isVisible());
    CHECK(two->controls()->boxes().at("Gain")->isVisible());
    one->controls()->boxes().at("Gain")->setValue(111);
    CHECK(p.gain->value() == 111);
    CHECK(waitFor([&] { return p.cam->control("Gain") == 111; }, 2000));
    CHECK(waitFor([&] { return one->fact("Gain") == "111 (0 – 600)"; }, 3000));
    // camera 2's go to camera 2, and are kept for that camera
    two->controls()->boxes().at("Gain")->setValue(222);
    two->controls()->boxes().at("Exposure")->setValue(5000);
    CHECK(p.bino->secondValue("Gain") == 222);
    CHECK(p.gain->value() == 111);
    CHECK(waitFor([&] { return two->fact("Gain") == "222 (0 – 600)" && two->fact("Exposure").startsWith("5 ms"); }, 3000));
    CHECK(QSettings().value("cameras/Simulated-SER_replay__b_ser-sim_b_ser/controls/Gain").toDouble() == 222);

    // both areas fit in a window of the usual size without scrolling
    CHECK(w.height() == 950);
    CHECK(p.camerasPage->scroll()->verticalScrollBar()->maximum() == 0);
    CHECK(two->mapTo(page, QPoint(0, 0)).y() + two->height() <= page->height());

    // Binocular mode goes on under the page, and camera 2's state says so
    p.modes->button(MainWindow::Binocular)->click();
    CHECK(p.rail->open().isEmpty());
    w.showPane("cameras");
    CHECK(p.mode == MainWindow::Binocular);
    CHECK(waitFor([&] { return two->fact("State").startsWith("Stacking · ") || two->fact("State") == "Connected · no planet in view yet"; }, 5000));

    // Disconnect, each its own camera; the camera stays in its box, a Connect away, with its settings as left
    two->connectButton()->click();
    CHECK_FALSE(p.bino->hasSecond());
    CHECK(p.cam);
    CHECK(two->fact("Name") == "—");
    CHECK(two->controls()->boxes().empty());
    CHECK(two->chosen() == "sim-loop:" + b);
    two->connectButton()->click();
    REQUIRE(p.bino->hasSecond());
    CHECK(two->controls()->boxes().at("Gain")->value() == 222);
    CHECK(two->fact("Gain") == "222 (0 – 600)");
    one->connectButton()->click();
    CHECK_FALSE(p.cam);
    CHECK(p.bino->hasSecond());
    CHECK_FALSE(p.rail->connected("cameras"));   // (the dot is the first camera's)
    CHECK(one->fact("State") == "Not connected");
    CHECK(one->controls()->boxes().empty());
    CHECK(p.controlBoxes.empty());
    CHECK(one->box()->isEnabled());
    two->connectButton()->click();

    // the next start has the cameras of last time in the boxes, and --camera2's fills the second
    w.close();
    MainWindow next;
    MainWindowProbe p2(next);
    CHECK(p2.camerasPage->first()->chosen() == "sim-loop:" + a);
    CHECK(p2.camerasPage->second()->chosen() == "sim-loop:" + b);
    next.connectSecondCamera("sim-loop:" + a);
    CHECK(p2.camerasPage->second()->chosen() == "sim-loop:" + a);
    CHECK(p2.camerasPage->second()->connectButton()->text() == "Disconnect");
    // a camera asked for from elsewhere than the page (--camera) that doesn't open: said in a box of its own, and on the page
    m.answer(QMessageBox::Ok);
    next.connectCamera("bogus:1");
    REQUIRE(m.done());
    CHECK(m.lastSeen().contains("Could not open bogus:1"));
    CHECK(p2.camerasPage->first()->message().contains("unknown camera spec"));
    next.connectSecondCamera("");
    CHECK(m.takeUnexpected().isEmpty());
    clearSettings();
}

#ifdef SLOPCAP_FAKE_ASI
TEST_CASE("rail: the Cameras page with a ZWO camera (fake SDK): picked from the box, its facts, in use in the other box", "[app][rail][cameras]") {
    REQUIRE(useFakeAsi());
    auto& f = fake::asi();
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(dir.file("out"));
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.showPane("cameras");
    auto* one = p.camerasPage->first();
    auto* two = p.camerasPage->second();
    p.tempTimer.setInterval(100);   // (the temperatures' samples: every 5 s outside tests)
    // each area has its temperature graph, at the right of its settings; with no camera it says there is nothing
    for (auto* area : {one, two}) {
        REQUIRE(area->graph());
        CHECK(area->graph()->isVisible());
        CHECK(area->graph()->x() > area->controls()->x());
        CHECK(area->graph()->samples().empty());
        CHECK(area->graph()->readout() == "No temperature reported");
    }

    // the camera that is plugged in is in both boxes, and can be picked in both
    const int line = one->box()->findText("asi:0", Qt::MatchStartsWith);
    REQUIRE(line >= 0);
    CHECK(listed(one) == listed(two));
    CHECK(one->box()->itemText(line).contains("ZWO ASI585MC"));
    CHECK(pickable(one, line));
    CHECK(pickable(two, line));

    // it doesn't open (another program has it, say): the area says so in plain words, with the SDK's own, and no dialog
    f.fail["ASIOpenCamera"] = 2;
    REQUIRE(pick(one->box(), "asi:0"));
    CHECK(one->chosen() == "asi:0");
    one->connectButton()->click();
    CHECK_FALSE(p.cam);
    CHECK(one->message().startsWith("Could not open asi:0: "));
    CHECK(one->message().contains("Another program may be using it"));
    CHECK(labelWith(one, "Another program may be using it")->isVisible());
    CHECK(one->box()->isEnabled());
    CHECK(one->connectButton()->text() == "Connect");
    REQUIRE(pick(two->box(), "asi:0"));
    two->connectButton()->click();
    CHECK_FALSE(p.bino->hasSecond());
    CHECK(two->message().startsWith("Could not open asi:0: "));
    CHECK(two->message().contains("Another program may be using it"));
    CHECK(labelWith(two, "Another program may be using it")->isVisible());
    CHECK(m.takeUnexpected().isEmpty());
    f.fail.clear();

    // picked and connected in the first area: camera 1, not camera 2; the message goes
    one->connectButton()->click();
    REQUIRE(p.cam);
    CHECK(p.cam->info().vendor == "ZWO");
    CHECK_FALSE(p.bino->hasSecond());
    CHECK(one->message().isEmpty());
    CHECK(p.rail->connected("cameras"));
    CHECK(one->connectButton()->text() == "Disconnect");

    // its facts, as the camera gives them
    CHECK(one->fact("Name") == "ZWO ASI585MC");
    CHECK(one->fact("Maker") == "ZWO");
    CHECK(one->fact("Serial") == "a0a1a2a3a4a5a6a7");
    CHECK(one->fact("Sensor") == "Colour · RGGB");
    CHECK(one->fact("Sensor size") == "640 × 480 px");
    CHECK(one->fact("Pixel size") == "2.90 µm");
    CHECK(one->fact("ADC") == "12-bit");
    CHECK(one->fact("Binning") == "1×, 2×");
    CHECK(one->fact("In use") == "640 × 480 at 0, 0 · 8-bit");
    CHECK(one->fact("SDK") == "ZWO SDK 1, 37, 0, 0");
    CHECK(one->fact("Gain").contains(" ("));
    CHECK(one->fact("Exposure").contains(" ms ("));
    CHECK(one->fact("Cooler") == "—");   // it has none
    CHECK(one->fact("State") == "Previewing");
    // what it reports now and then comes with the timer
    CHECK(waitFor([&] { return one->fact("Temperature") == "21.5 °C" && one->fact("Frame rate").endsWith(" fps"); }, 5000));
    f.control("Temperature")->value = -100;
    CHECK(waitFor([&] { return one->fact("Temperature") == "-10.0 °C"; }, 5000));
    p.bits->button(16)->click();
    CHECK(waitFor([&] { return one->fact("In use") == "640 × 480 at 0, 0 · 16-bit"; }, 3000));
    p.record->click();
    CHECK(waitFor([&] { return one->fact("State") == "Recording"; }, 3000));
    p.record->click();
    CHECK(waitFor([&] { return one->fact("State") == "Previewing"; }, 3000));
    // its settings: every writable control, several to a row
    CHECK(one->controls()->boxes().size() == 5);
    CHECK(one->controls()->boxes().count("WB_R") == 1);
    CHECK(one->controls()->boxes().count("Temperature") == 0);
    one->controls()->boxes().at("WB_R")->setValue(61);
    CHECK(waitFor([&] { return f.control("WB_R")->value == 61; }, 3000));

    // its temperature over time is in its graph: what it said first, then the change made above
    auto* graph = one->graph();
    REQUIRE(waitFor([&] { return !graph->samples().empty() && graph->samples().back().value == -10.0; }, 5000));
    CHECK(graph->samples().front().value == 21.5);
    CHECK(graph->readout() == "-10.0 °C");
    CHECK_FALSE(graph->samples().back().second);   // (no cooler: one line)
    CHECK(two->graph()->samples().empty());
    // sampled with the page closed too: it has its past when the page is opened again
    w.showPane("");
    CHECK_FALSE(graph->isVisible());
    const auto before = graph->samples().size();
    f.control("Temperature")->value = 55;
    CHECK(waitFor([&] { return graph->samples().size() > before && graph->samples().back().value == 5.5; }, 5000));
    w.showPane("cameras");
    CHECK(graph->isVisible());
    CHECK(graph->samples().front().value == 21.5);
    CHECK(graph->samples().size() > before);
    CHECK(graph->readout() == "5.5 °C");
    CHECK_FALSE(graph->grab().isNull());

    // the second box still lists it, as camera 1's: shown, not to be picked; named anyway (--camera2), it says why not
    const int there = two->box()->findText("asi:0", Qt::MatchStartsWith);
    REQUIRE(there >= 0);
    CHECK(listed(two).size() == listed(one).size());
    CHECK(two->box()->itemText(there).contains("in use as camera 1"));
    CHECK_FALSE(pickable(two, there));
    CHECK_FALSE(pick(two->box(), "asi:0"));
    CHECK_FALSE(one->box()->itemText(line).contains("in use"));
    two->choose("asi");
    two->connectButton()->click();
    CHECK_FALSE(p.bino->hasSecond());
    CHECK(two->message().contains("is camera 1"));
    CHECK(p.cam);

    // another camera as the second while the first runs (the list used to go once camera 1 was connected)
    const QString ser = makeSer(dir.file("second.ser"));
    two->choose("sim-loop:" + ser);
    two->connectButton()->click();
    REQUIRE(p.bino->hasSecond());
    CHECK(two->message().isEmpty());
    CHECK(two->fact("Name") == "SER replay: second.ser");
    CHECK(one->fact("Name") == "ZWO ASI585MC");
    // a camera that reports no temperature: its graph says so, and has no line made up for it
    pump(600);
    CHECK(two->graph()->samples().empty());
    CHECK(two->graph()->readout() == "No temperature reported");
    CHECK_FALSE(graph->samples().empty());
    // both areas, one with a real camera's controls, fit without scrolling
    pump(100);
    CHECK(p.camerasPage->scroll()->verticalScrollBar()->maximum() == 0);

    // the refresh button lists afresh: a second camera plugged in shows in both boxes, and the second area can pick it
    two->connectButton()->click();
    CHECK_FALSE(p.bino->hasSecond());
    auto extra = f.cam();
    extra.id = 1;
    extra.name = "ZWO ASI290MM";
    f.cams.push_back(extra);
    CHECK(two->box()->findText("asi:1", Qt::MatchStartsWith) < 0);
    two->againButton()->click();
    const int other = two->box()->findText("asi:1", Qt::MatchStartsWith);
    REQUIRE(other >= 0);
    CHECK(pickable(two, other));
    CHECK(one->box()->findText("asi:1", Qt::MatchStartsWith) >= 0);
    CHECK_FALSE(pickable(two, two->box()->findText("asi:0", Qt::MatchStartsWith)));

    // the first camera disconnected: the second box can pick it again
    one->connectButton()->click();
    CHECK_FALSE(p.cam);
    CHECK(pickable(two, two->box()->findText("asi:0", Qt::MatchStartsWith)));
    CHECK_FALSE(two->box()->itemText(two->box()->findText("asi:0", Qt::MatchStartsWith)).contains("in use"));
    // ... and its temperatures went with it
    CHECK(graph->samples().empty());
    CHECK(graph->readout() == "No temperature reported");
    pump(400);
    CHECK(graph->samples().empty());

    // a cooled camera: the cooler's power is the graph's second series, and in the facts
    f.cam().controls.push_back({"CoolPowerPerc", 15 /* ASI_COOLER_POWER_PERC */, 0, 100, 0, 40, false, false, false});
    f.control("Temperature")->value = -150;
    REQUIRE(pick(one->box(), "asi:0"));
    one->connectButton()->click();
    REQUIRE(p.cam);
    REQUIRE(waitFor([&] { return !graph->samples().empty(); }, 5000));
    CHECK(graph->samples().front().value == -15.0);
    CHECK(graph->samples().back().second == 40.0);
    CHECK(graph->readout() == "-15.0 °C · cooler 40 %");
    CHECK(waitFor([&] { return one->fact("Cooler") == "40 %"; }, 3000));
    f.control("CoolPowerPerc")->value = 75;
    CHECK(waitFor([&] { return graph->samples().back().second == 75.0; }, 5000));
    CHECK_FALSE(graph->grab().isNull());
    one->connectButton()->click();
    CHECK(graph->samples().empty());
    CHECK(m.takeUnexpected().isEmpty());
    useFakeAsi();
    clearSettings();
}
#endif

TEST_CASE("rail: the Focuser page: the focuser's temperature probe, as a number and over time", "[app][rail]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.showPane("focuser");
    auto* pane = p.focuserPane;
    auto* graph = pane->graph();
    auto* number = named<QLabel>(pane, "Focuser temperature");
    auto& focuser = p.focus->focuser();
    pane->setSampleInterval(100);   // (every 5 s outside tests)

    // in the room at the right of the page, saying there is no focuser yet
    REQUIRE(graph);
    REQUIRE(number);
    CHECK(labelWith(pane, "TEMPERATURE"));
    CHECK(graph->isVisible());
    CHECK(number->isVisible());
    CHECK(graph->mapTo(pane, QPoint(0, 0)).x() > named<QSpinBox>(pane, "Backlash")->mapTo(pane, QPoint(0, 0)).x());
    CHECK(graph->samples().empty());
    CHECK(graph->readout() == "No focuser connected");
    CHECK(number->text() == "—");
    CHECK_FALSE(focuser.temperature());

    // a focuser with a probe: its temperature as a number, and into the graph
    FakeFocuserServer server(12.5);
    type(named<QLineEdit>(pane, "INDI server"), server.address());
    button(pane, "Connect")->click();
    REQUIRE(waitFor([&] { return focuser.ready(); }, 5000));
    CHECK(focuser.device() == "Fake Focuser");
    REQUIRE(waitFor([&] { return !graph->samples().empty(); }, 3000));
    CHECK(focuser.temperature() == 12.5);
    CHECK(graph->samples().front().value == 12.5);
    CHECK(number->text() == "12.5 °C");
    CHECK(graph->readout() == "12.5 °C");
    // it changes: the number at once, the graph with its next sample; the past stays
    server.setTemperature(11.25);
    CHECK(waitFor([&] { return number->text() == "11.3 °C" || number->text() == "11.2 °C"; }, 3000));
    CHECK(waitFor([&] { return graph->samples().back().value == 11.25; }, 3000));
    CHECK(graph->samples().front().value == 12.5);
    CHECK_FALSE(graph->samples().back().second);
    // sampled with the page closed too: the graph has its past when the page is opened again
    p.modes->button(MainWindow::Capture)->click();
    CHECK_FALSE(graph->isVisible());
    const auto before = graph->samples().size();
    server.setTemperature(10.0);
    CHECK(waitFor([&] { return graph->samples().size() > before && graph->samples().back().value == 10.0; }, 3000));
    w.showPane("focuser");
    CHECK(graph->isVisible());
    CHECK(graph->samples().front().value == 12.5);
    CHECK(graph->readout() == "10.0 °C");
    CHECK_FALSE(graph->grab().isNull());

    // disconnected: its temperatures go with it
    button(pane, "Disconnect")->click();
    REQUIRE(waitFor([&] { return !focuser.ready(); }, 5000));
    CHECK(waitFor([&] { return graph->samples().empty(); }, 2000));
    CHECK(graph->readout() == "No focuser connected");
    CHECK(number->text() == "—");

    // a focuser without a probe: it says none is reported, and draws no line
    FakeFocuserServer plain(std::nullopt);
    type(named<QLineEdit>(pane, "INDI server"), plain.address());
    button(pane, "Connect")->click();
    REQUIRE(waitFor([&] { return focuser.ready(); }, 5000));
    pump(500);
    CHECK_FALSE(focuser.temperature());
    CHECK(graph->samples().empty());
    CHECK(graph->readout() == "No temperature reported");
    CHECK(number->text() == "—");
    button(pane, "Disconnect")->click();
    REQUIRE(waitFor([&] { return !focuser.ready(); }, 5000));
    CHECK(m.takeUnexpected().isEmpty());
    clearSettings();
}

TEST_CASE("rail: the Mount pane: which mount, Connect, connect at start, and the way to its log", "[app][rail]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1500, 900);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto connected = [&] { return p.mount->ready(); };

    // INDI's mount until one of SlopCap's own is named; a name is taken when it's finished
    w.showPane("mount");
    auto* driver = named<QComboBox>(p.mountPane, "Mount driver");
    auto* port = named<QComboBox>(p.mountPane, "Mount port");
    auto* speed = named<QComboBox>(p.mountPane, "Mount speed");
    auto* address = named<QLineEdit>(p.mountPane, "Mount address");
    REQUIRE(driver);
    REQUIRE(port);
    REQUIRE(speed);
    REQUIRE(address);
    CHECK(driver->isVisible());
    CHECK(driver->currentText() == "INDI server's mount");
    CHECK(driver->currentData().toString().isEmpty());
    CHECK_FALSE(driver->isEditable());   // picked, not typed
    CHECK_FALSE(port->isVisible());      // INDI's mount has no port of SlopCap's
    CHECK(labelWith(p.mountPane, "Not connected · INDI at localhost:7624"));
    // the page has the connection, the mount's own settings and the log side by side
    QLabel* own = labelWith(p.mountPane, "THE MOUNT'S OWN SETTINGS");
    QLabel* logTitle = labelWith(p.mountPane, "LOG");
    REQUIRE(own);
    REQUIRE(logTitle);
    CHECK(own->isVisible());
    CHECK(logTitle->isVisible());
    CHECK(driver->mapTo(p.mountPane, QPoint(0, 0)).x() + driver->width() < own->mapTo(p.mountPane, QPoint(0, 0)).x());
    CHECK(own->mapTo(p.mountPane, QPoint(0, 0)).x() < logTitle->mapTo(p.mountPane, QPoint(0, 0)).x());
    CHECK(own->mapTo(p.mountPane, QPoint(0, 0)).y() == logTitle->mapTo(p.mountPane, QPoint(0, 0)).y());
    CHECK(checkBox(p.mountPane, "Hide status polls")->isVisible());
    CHECK(labelWith(p.mountPane, "Connect the mount to see its settings")->isVisible());
    // one of SlopCap's own drivers: its port is picked from the ones found, and none is put there for the user (a port
    // is written to only once it was chosen). Until then it is no mount to keep or to connect.
    REQUIRE(pick(driver, "OnStep"));
    CHECK(port->isVisible());
    CHECK_FALSE(port->isEditable());
    CHECK(port->currentIndex() == -1);
    CHECK(port->placeholderText() == "Pick the port");
    CHECK_FALSE(speed->isVisible());
    CHECK_FALSE(address->isVisible());
    CHECK(p.settings.mountSpec.isEmpty());
    button(p.mountPane, "Connect")->click();
    CHECK(labelWith(p.mountPane, "Pick the mount's port first")->isVisible());
    CHECK_FALSE(p.mount->builtIn());
    CHECK_FALSE(p.focus->linked());   // (nor was INDI's asked for instead)
    // over the network: the last line of the port's list, and the address in a field of its own, taken when finished
    REQUIRE(pick(port, "Network address"));
    CHECK(address->isVisible());
    CHECK_FALSE(labelWith(p.mountPane, "Pick the mount's port first")->isVisible());
    CHECK(p.settings.mountSpec.isEmpty());
    address->setText("scope.la");   // (being typed: not taken yet)
    CHECK(p.settings.mountSpec.isEmpty());
    type(address, " scope.lan ");
    CHECK(p.settings.mountSpec == "onstep:tcp://scope.lan");
    CHECK(p.mountPane->spec() == "onstep:tcp://scope.lan");
    CHECK_FALSE(p.mount->builtIn());   // named, not opened
    named<QPushButton>(p.mountPane, "Refresh")->click();   // the ports again: what was chosen stays
    CHECK(p.mountPane->spec() == "onstep:tcp://scope.lan");
    // a Sky-Watcher's Wi-Fi speaks UDP; the SynScan app is on this computer unless another is named
    REQUIRE(pick(driver, "Sky-Watcher mount itself"));
    CHECK(p.mountPane->spec() == "skywatcher:udp://scope.lan");
    REQUIRE(pick(driver, "SynScan app"));
    CHECK(port->itemText(0) == "This computer");
    REQUIRE(pick(port, "This computer"));
    CHECK(p.settings.mountSpec == "synscan-app");
    REQUIRE(pick(driver, "Simulated mount"));
    CHECK_FALSE(port->isVisible());
    CHECK(p.settings.mountSpec == "sim");
    CHECK(QSettings().value("mount/spec").toString() == "sim");
    CHECK(p.mount->builtInSpec());
    CHECK_FALSE(p.mount->builtIn());   // named, not connected
    CHECK(labelWith(p.mountPane, "Not connected · sim"));
    CHECK_FALSE(p.rail->connected("mount"));

    // Connect and Disconnect
    button(p.mountPane, "Connect")->click();
    REQUIRE(waitFor(connected, 5000));
    CHECK(waitFor([&] { return p.rail->connected("mount"); }, 2000));
    CHECK(labelWith(p.mountPane, "Connected · "));
    // (a simulated mount has no settings of its own: the page says so in their column, and the mount panel has no
    // button for them)
    CHECK(waitFor([&] { return labelWith(p.mountPane, "can't change this mount's own settings") != nullptr; }, 2000));
    CHECK_FALSE(button(p.mountPane, "Apply changes")->isVisible());
    CHECK_FALSE(button(p.mountSection, "Settings and log"));
    button(p.mountPane, "Disconnect")->click();
    CHECK_FALSE(p.mount->builtIn());
    CHECK_FALSE(p.mount->ready());
    CHECK_FALSE(p.rail->connected("mount"));
    CHECK(button(p.mountPane, "Connect")->isVisible());

    // connect at start: kept, and connected now as the settings dialog's OK did
    checkBox(p.mountPane, "Connect at start")->setChecked(true);
    CHECK(p.settings.mountAutoConnect);
    CHECK(QSettings().value("mount/autoConnect").toBool());
    REQUIRE(waitFor(connected, 5000));
    // ... but a mount disconnected by hand stays so while another setting is made
    button(p.mountPane, "Disconnect")->click();
    w.showPane("focuser");
    named<QSpinBox>(p.focuserPane, "Backlash")->setValue(321);
    CHECK(p.settings.backlash == 321);
    CHECK(p.settings.mountSpec == "sim");
    CHECK_FALSE(p.mount->builtIn());
    w.showPane("");

    // what goes wrong shows in the Capture tab's mount panel with a button, which opens the page, where the log is
    p.mount->openBuiltIn();
    REQUIRE(waitFor(connected, 5000));
    // driving it stays the Capture tab's (shown once the panel has heard that the mount is ready: a signal, queued)
    CHECK(waitFor([&] { return button(p.mountSection, "Stop")->isVisible(); }, 3000));
    auto* log = button(p.mountSection, "Log");
    REQUIRE(log);
    CHECK_FALSE(log->isVisible());
    p.mount->changeSetting("horizon", "5");   // (it has none)
    QLabel* wrong = nullptr;
    REQUIRE(waitFor([&] { return (wrong = labelWith(p.mountSection, "can't be changed")) != nullptr && wrong->isVisible(); }, 2000));
    REQUIRE(log->isVisible());
    log->click();
    CHECK(p.rail->open() == "mount");
    CHECK(p.mountPane->isVisible());
    CHECK(logTitle->isVisible());
    w.showPane("");
    CHECK_FALSE(wrong->isVisible());   // (the tab is back: it has been seen, and is gone from the panel)
    CHECK_FALSE(log->isVisible());
    // ... and so does opening the page by oneself
    p.mount->changeSetting("horizon", "5");
    CHECK(waitFor([&] { return wrong->isVisible(); }, 2000));
    p.rail->entry("mount")->click();
    p.rail->entry("mount")->click();
    CHECK(p.rail->open().isEmpty());
    CHECK_FALSE(wrong->isVisible());
    w.close();

    // the next start: the panes show what was kept, and the mount connects
    MainWindow next;
    MainWindowProbe p2(next);
    CHECK(named<QComboBox>(p2.mountPane, "Mount driver")->currentData().toString() == "sim");
    CHECK(checkBox(p2.mountPane, "Connect at start")->isChecked());
    CHECK(named<QSpinBox>(p2.focuserPane, "Backlash")->value() == 321);
    CHECK(waitFor([&] { return p2.mount->ready() && p2.rail->connected("mount"); }, 5000));
    // no mount named again: INDI's, and nothing of SlopCap's own left open
    REQUIRE(pick(named<QComboBox>(p2.mountPane, "Mount driver"), "INDI server's mount"));
    CHECK(p2.settings.mountSpec.isEmpty());
    CHECK_FALSE(p2.mount->builtIn());
    CHECK_FALSE(QSettings().value("mount/spec").toString() == "sim");
    CHECK(m.takeUnexpected().isEmpty());
    clearSettings();
}
