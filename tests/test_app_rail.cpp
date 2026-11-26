// The device rail down the window's left edge (app/device_rail.hpp): its entries, a pane open at a time in the left
// column's place, full view, and the Mount pane through the window (which mount, connect at start, the way from the
// Capture tab's mount panel to the log). What each pane's fields set is with the thing they set: the cameras' in
// test_app_window.cpp and test_app_binocular.cpp, the focuser's and the optics in test_app_window.cpp and
// test_app_focus.cpp, the wheel's in test_app_wheel.cpp, the mount's own settings and the panes on their own in
// test_app_panels.cpp.
#include "app/binocular_panel.hpp"
#include "app/device_panes.hpp"
#include "app/filter_wheel_pane.hpp"
#include "app/focus_controller.hpp"
#include "app/mount_pane.hpp"
#include "app/mount_section.hpp"
#include "app_harness.hpp"
#include "preview/preview_widget.hpp"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

TEST_CASE("rail: an entry per kind of device, one pane open at a time, hidden in full view", "[app][rail]") {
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
    const QStringList keys{"cameras", "wheel", "focuser", "mount", "options"};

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
    CHECK(names == QStringList{"Cameras", "Filter wheel", "Focuser", "Mount", "Options"});
    for (auto* b : rail->findChildren<QPushButton*>()) CHECK_FALSE(b->text().contains("Second"));   // one entry for both cameras
    CHECK(rail->entry("options")->y() - (rail->entry("mount")->y() + rail->entry("mount")->height()) > 100);
    CHECK_FALSE(rail->entry("nothing"));
    // the gear and its dialog are gone from the header
    CHECK_FALSE(button(&w, "⚙"));
    for (auto* b : w.findChildren<QPushButton*>()) CHECK(b->toolTip() != "Settings");

    // nothing open at the start: the tab's own left column
    CHECK(rail->open().isEmpty());
    CHECK_FALSE(rail->panes()->isVisible());
    CHECK(p.left->isVisible());

    // each entry opens its own pane beside the rail, where the left column was; the others close
    const std::vector<QWidget*> content{p.camState, p.wheelPane, p.focuserPane, p.mountPane, p.optionsPane};
    for (int i = 0; i < keys.size(); ++i) {
        CAPTURE(keys[i].toStdString());
        rail->entry(keys[i])->click();
        CHECK(rail->open() == keys[i]);
        CHECK(rail->panes()->isVisible());
        CHECK(rail->panes()->mapTo(&w, QPoint(0, 0)).x() == rail->width() + 1);   // (a 1 px line between them)
        CHECK(rail->pane(keys[i])->isAncestorOf(content[static_cast<std::size_t>(i)]));
        CHECK_FALSE(p.left->isVisible());
        CHECK(p.right->isVisible());
        CHECK(p.preview->isVisible());
        for (int j = 0; j < keys.size(); ++j) {
            CHECK(rail->entry(keys[j])->isChecked() == (i == j));
            CHECK(content[static_cast<std::size_t>(j)]->isVisible() == (i == j));
        }
        CHECK(rail->panes()->width() >= 280);
        CHECK(rail->panes()->width() <= 420);
        CHECK(w.width() == narrowest);   // a pane has the left column's place: it never widens the window
    }
    // Cameras is one pane for up to two cameras: the first camera's block (the one the Capture tab runs), then the
    // second's (Binocular mode's, optional), each with what it is, its connection and its settings
    rail->entry("cameras")->click();
    auto* cameras = rail->pane("cameras");
    QLabel* first = labelWith(cameras, "CAMERA 1 · CAPTURE");
    QLabel* second = labelWith(cameras, "CAMERA 2 · BINOCULAR");
    REQUIRE(first);
    REQUIRE(second);
    CHECK(first->isVisible());
    CHECK(second->isVisible());
    CHECK(first->mapTo(cameras, QPoint(0, 0)).y() < second->mapTo(cameras, QPoint(0, 0)).y());
    CHECK(cameras->isAncestorOf(p.bino->secondPane()));
    CHECK(p.camState->isVisible());
    CHECK(p.camChoices->isVisible());
    CHECK(named<QLineEdit>(p.bino->secondPane(), "Second camera")->isVisible());
    CHECK(button(p.bino->secondPane(), "Connect")->isVisible());
    CHECK(labelWith(p.bino->secondPane(), "Not connected (optional)"));
    CHECK(labelWith(p.bino->secondPane(), "Optional: "));
    rail->entry("wheel")->click();
    CHECK_FALSE(p.bino->secondPane()->isVisible());
    rail->entry("options")->click();
    // the open entry, clicked again, closes its pane
    rail->entry("options")->click();
    CHECK(rail->open().isEmpty());
    CHECK_FALSE(rail->panes()->isVisible());
    CHECK_FALSE(p.optionsPane->isVisible());
    CHECK(p.left->isVisible());
    for (const auto& key : keys) CHECK_FALSE(rail->entry(key)->isChecked());

    // by name, as --pane does: any case; a name it doesn't have changes nothing; none closes
    w.showPane("Mount");
    CHECK(rail->open() == "mount");
    CHECK(p.mountPane->isVisible());
    w.showPane("cameras");
    CHECK(rail->open() == "cameras");
    CHECK_FALSE(p.mountPane->isVisible());
    w.showPane("telescope");
    CHECK(rail->open() == "cameras");
    w.showPane("focuser");
    w.showPane("camera2");   // (the names of the two panes this one was: still its)
    CHECK(rail->open() == "cameras");
    w.showPane("focuser");
    w.showPane("camera");
    CHECK(rail->open() == "cameras");
    w.showPane("mount:log");   // the Mount pane at one of its parts
    CHECK(rail->open() == "mount");
    CHECK(p.mountPane->part() == MountPane::Log);
    w.showPane("mount:settings");
    CHECK(p.mountPane->part() == MountPane::OwnSettings);
    w.showPane("mount:connection");
    CHECK(p.mountPane->part() == MountPane::Connection);
    w.showPane("");
    CHECK(rail->open().isEmpty());
    CHECK(p.left->isVisible());

    // the tabs change under an open pane, and their left column is back when it closes
    w.showPane("focuser");
    w.showTab("binocular");
    CHECK(p.mode == MainWindow::Binocular);
    CHECK(rail->open() == "focuser");
    CHECK(p.focuserPane->isVisible());
    CHECK_FALSE(p.left->isVisible());
    rail->entry("focuser")->click();
    CHECK(p.left->isVisible());
    CHECK(p.left->currentIndex() == MainWindow::Binocular);
    CHECK(p.bino->left()->isVisible());
    w.showTab("capture");

    // full view: the picture has the screen, without the rail or a pane; back, they are as they were
    w.showPane("options");
    w.setFullView(true);
    CHECK_FALSE(rail->isVisible());
    CHECK_FALSE(rail->panes()->isVisible());
    CHECK_FALSE(p.optionsPane->isVisible());
    CHECK_FALSE(p.left->isVisible());
    CHECK_FALSE(p.right->isVisible());
    w.setFullView(false);
    CHECK(rail->isVisible());
    CHECK(rail->open() == "options");
    CHECK(p.optionsPane->isVisible());
    CHECK_FALSE(p.left->isVisible());
    CHECK(p.right->isVisible());
    w.showPane("");
    w.setFullView(true);
    CHECK_FALSE(rail->isVisible());
    CHECK_FALSE(p.left->isVisible());
    w.setFullView(false);
    CHECK(rail->isVisible());
    CHECK(p.left->isVisible());
    CHECK_FALSE(rail->panes()->isVisible());

    // the pane that was open isn't kept for the next start
    w.showPane("mount");
    w.close();
    MainWindow again;
    MainWindowProbe p2(again);
    CHECK(p2.rail->open().isEmpty());
    CHECK(m.takeUnexpected().isEmpty());   // and none of it opened a dialog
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
    CHECK(p.mountPane->part() == MountPane::Connection);
    auto* driver = named<QLineEdit>(p.mountPane, "Mount driver");
    REQUIRE(driver);
    CHECK(driver->isVisible());
    CHECK(driver->text().isEmpty());
    CHECK(labelWith(p.mountPane, "Not connected · INDI at localhost:7624"));
    driver->setText("si");
    CHECK(p.settings.mountSpec.isEmpty());
    type(driver, " sim ");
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
    CHECK(button(p.mountSection, "Stop")->isVisible());   // driving it stays the Capture tab's
    // (a simulated mount has no settings of its own: the pane's Settings part says so, and the mount panel has no
    // button for them)
    button(p.mountPane, "Settings")->click();
    CHECK(p.mountPane->part() == MountPane::OwnSettings);
    CHECK(waitFor([&] { return labelWith(p.mountPane, "can't change this mount's own settings") != nullptr; }, 2000));
    CHECK_FALSE(button(p.mountSection, "Settings and log"));
    button(p.mountPane, "Connection")->click();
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

    // what goes wrong shows in the Capture tab's mount panel with a button, which opens the pane at its log
    p.mount->openBuiltIn();
    REQUIRE(waitFor(connected, 5000));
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
    CHECK(p.mountPane->part() == MountPane::Log);
    CHECK_FALSE(wrong->isVisible());
    CHECK_FALSE(log->isVisible());
    // ... and so does looking at the log in the pane by oneself
    button(p.mountPane, "Connection")->click();
    p.mount->changeSetting("horizon", "5");
    CHECK(waitFor([&] { return wrong->isVisible(); }, 2000));
    button(p.mountPane, "Log")->click();
    CHECK_FALSE(wrong->isVisible());
    // or opening the pane where the log already shows
    w.showPane("");
    p.mount->changeSetting("horizon", "5");
    CHECK(waitFor([&] { return wrong->isVisible(); }, 2000));
    p.rail->entry("mount")->click();
    CHECK_FALSE(wrong->isVisible());
    w.close();

    // the next start: the panes show what was kept, and the mount connects
    MainWindow next;
    MainWindowProbe p2(next);
    CHECK(named<QLineEdit>(p2.mountPane, "Mount driver")->text() == "sim");
    CHECK(checkBox(p2.mountPane, "Connect at start")->isChecked());
    CHECK(named<QSpinBox>(p2.focuserPane, "Backlash")->value() == 321);
    CHECK(waitFor([&] { return p2.mount->ready() && p2.rail->connected("mount"); }, 5000));
    // no mount named again: INDI's, and nothing of SlopCap's own left open
    type(named<QLineEdit>(p2.mountPane, "Mount driver"), "");
    CHECK(p2.settings.mountSpec.isEmpty());
    CHECK_FALSE(p2.mount->builtIn());
    CHECK_FALSE(QSettings().value("mount/spec").toString() == "sim");
    CHECK(m.takeUnexpected().isEmpty());
    clearSettings();
}
