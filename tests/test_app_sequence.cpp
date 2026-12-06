// The Sequence tab (app/sequence_panel.hpp) in the window: the plan's rows from the wheel's filters, what it comes
// to, a run through the filters round after round, a round every so many seconds, Stop, and the plan kept for the
// next start. The sequence itself (centring, exposure, focus) is test_app_automation.cpp's.
#include "app/automation.hpp"
#include "app/focus_controller.hpp"
#include "app/sequence_panel.hpp"
#include "app_harness.hpp"
#include "devices/filter_wheel.hpp"
#include "preview/preview_widget.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

namespace {

/// The rows' boxes, top to bottom.
QList<QComboBox*> filters(SequencePanel* s) {
    QList<QComboBox*> out;
    for (auto* c : s->left()->findChildren<QComboBox*>())
        if (c->accessibleName() == "Sequence filter") out << c;
    return out;
}
QList<QSpinBox*> amounts(SequencePanel* s) {
    QList<QSpinBox*> out;
    for (auto* c : s->left()->findChildren<QSpinBox*>())
        if (c->accessibleName() == "Sequence amount") out << c;
    return out;
}

}  // namespace

TEST_CASE("sequence: the tab: a plan from the wheel's filters, run round after round, timed, stopped, and kept", "[app][sequence]") {
    clearSettings();
    QSettings().remove("wheel");
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    const QString out = dir.file("out");
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(out);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto* seq = p.sequence;
    REQUIRE(seq);
    auto* run = button(seq->left(), "Run the sequence");
    auto* rounds = named<QSpinBox>(seq->left(), "Rounds");
    auto* every = named<QSpinBox>(seq->left(), "A round every");
    auto* now = named<QLabel>(seq->right(), "Sequence now");
    REQUIRE(run);
    REQUIRE(rounds);
    REQUIRE(every);
    REQUIRE(now);

    // the tab, from the rail: the plan on the left, the picture in the middle, the run on the right with the focuser
    p.modes->button(MainWindow::Sequence)->click();
    CHECK(p.mode == MainWindow::Sequence);
    CHECK(seq->left()->isVisible());
    CHECK(seq->right()->isVisible());
    CHECK(p.preview->isVisible());
    CHECK(p.headerInfo->text().startsWith("Sequence"));
    w.showTab("capture");
    CHECK_FALSE(seq->left()->isVisible());
    w.showTab("sequence");
    CHECK(seq->left()->isVisible());

    // nothing connected: one row, for the filter the Filter box names; more rows want a wheel
    REQUIRE(filters(seq).size() == 1);
    CHECK(filters(seq)[0]->currentText() == "the Filter box's");
    CHECK_FALSE(filters(seq)[0]->isEditable());
    CHECK(amounts(seq)[0]->value() == 5000);
    CHECK(seq->filters() == "-:5000");
    CHECK_FALSE(button(seq->left(), "Add a filter")->isEnabled());
    CHECK(button(seq->left(), "Add a filter")->toolTip().contains("needs a filter wheel"));
    CHECK_FALSE(button(seq->left(), "One per slot")->isEnabled());
    CHECK_FALSE(named<QPushButton>(seq->left(), "Remove this filter")->isEnabled());   // (a sequence of nothing is none)
    CHECK(seq->estimate() == "1 recording · connect a camera to see what they come to");
    CHECK(rounds->value() == 1);
    CHECK_FALSE(every->isEnabled());   // (one round: nothing to space)
    CHECK(every->text() == "back to back");
    CHECK(now->text() == "No sequence is running");
    CHECK(seq->message().isEmpty());
    // Run without what it needs says so under the button, and starts nothing
    CHECK(checkBox(seq->left(), "Focus: a sweep around where the focuser is")->isChecked());
    run->click();
    CHECK(seq->message() == "Connect the focuser, or untick Focus.");
    checkBox(seq->left(), "Focus: a sweep around where the focuser is")->setChecked(false);
    CHECK_FALSE(named<QSpinBox>(seq->left(), "Sweep range")->isEnabled());
    run->click();
    CHECK(seq->message() == "no camera");
    CHECK_FALSE(seq->running());

    // a camera (a recording replayed), and the plan as a script writes it: no filter asked for, twenty frames, the
    // exposure and the frame left alone
    const QString ser = makeSer(dir.file("moon.ser"));
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.cam);
    REQUIRE(p.waitForFrames());
    p.target->setCurrentText("Moon");
    p.filter->setCurrentText("IR");
    checkBox(seq->left(), "Set the exposure, to a peak of")->setChecked(false);
    CHECK_FALSE(named<QSpinBox>(seq->left(), "Exposure level")->isEnabled());
    REQUIRE(pick(named<QComboBox>(seq->left(), "Centre the target by"), "not at all"));
    amounts(seq)[0]->setValue(20);
    CHECK(seq->request()["filters"].toString() == "-:20");
    CHECK(seq->request()["level"].toDouble() == 0);
    CHECK(seq->request()["sweep"].toString() == "off");
    CHECK(seq->request()["centre"].toString() == "off");
    CHECK(seq->request()["rounds"].toInt() == 1);
    CHECK(seq->request()["steady"].toDouble() == 0);
    checkBox(seq->left(), "Wait for steady air before each recording")->setChecked(true);
    CHECK(seq->request()["steady"].toDouble() == 0.85);   // (the level set beside Record when steady)
    checkBox(seq->left(), "Wait for steady air before each recording")->setChecked(false);
    seq->setActive(true);   // (counts again, the camera running)
    CHECK(seq->estimate().startsWith("1 recording · about 0.0 GB of "));
    CHECK(seq->estimate().endsWith(" of recording"));
    QStringList said;
    QObject::connect(&w.automation(), &Automation::changed, &w, [&] { said << w.automation().describe(); });
    QSignalSpy ended(&w, &MainWindow::recordingEnded);
    run->click();
    CHECK(seq->running());
    CHECK(run->text() == "Stop the sequence");
    REQUIRE(waitFor([&] { return !seq->running(); }, 30000));
    CHECK(seq->message() == "Done: 1 recording.");
    CHECK(run->text() == "Run the sequence");
    CHECK(now->text() == "The sequence has ended");
    REQUIRE(ended.size() == 1);
    // the Filter box was left alone, and names the file; the right column has the recording
    CHECK(p.filter->currentText() == "IR");
    CHECK(ended[0][0].toJsonObject()["file"].toString().endsWith("-IR-Moon.ser"));
    CHECK(ended[0][0].toJsonObject()["frames"].toInt() == 20);
    REQUIRE(seq->log().size() == 1);
    CHECK(seq->log()[0].contains("-IR-Moon.ser"));
    CHECK(seq->log()[0].contains("20 frames"));
    CHECK(named<QLabel>(seq->right(), "Sequence log")->text().contains("-IR-Moon.ser"));
    CHECK(said.contains("Sequence · recording (1 of 1) · recording"));

    // a wheel: its filters in the rows' boxes; Add makes a row for the next one; One per slot a row for each
    w.openWheel("sim:5");
    REQUIRE(waitFor([&] { return p.wheel->ready(); }, 10000));
    REQUIRE(w.setNamed("Slots", "L,R,G,B,IR").isEmpty());
    REQUIRE(waitFor([&] { return filters(seq)[0]->count() == 5; }, 3000));
    CHECK(filters(seq)[0]->itemText(1) == "R");
    CHECK(filters(seq)[0]->currentText() == "L");   // (it asked for none: the wheel's first)
    CHECK(button(seq->left(), "Add a filter")->isEnabled());
    button(seq->left(), "Add a filter")->click();
    REQUIRE(filters(seq).size() == 2);
    CHECK(filters(seq)[1]->currentText() == "R");   // the next one, with the amount of the row above
    CHECK(amounts(seq)[1]->value() == 20);
    CHECK(seq->filters() == "L:20,R:20");
    button(seq->left(), "One per slot")->click();
    REQUIRE(filters(seq).size() == 5);
    CHECK(seq->filters() == "L:20,R:20,G:20,B:20,IR:20");
    // a row taken out; a row's filter and unit changed
    for (int i = 0; i < 3; ++i) {
        QPushButton* last = nullptr;
        for (auto* b : seq->left()->findChildren<QPushButton*>())
            if (b->accessibleName() == "Remove this filter") last = b;
        REQUIRE(last);
        last->click();
        pump(20);
    }
    REQUIRE(filters(seq).size() == 2);
    REQUIRE(pick(filters(seq)[1], "B"));
    auto units = [&] {
        QList<QComboBox*> u;
        for (auto* c : seq->left()->findChildren<QComboBox*>())
            if (c->accessibleName() == "Sequence unit") u << c;
        return u;
    };
    REQUIRE(pick(units()[1], "seconds"));
    amounts(seq)[1]->setValue(1);
    CHECK(seq->filters() == "L:20,B:1s");

    // two rounds, one after the other: four recordings, the wheel turned for each, named after their filters
    rounds->setValue(2);
    CHECK(every->isEnabled());
    CHECK(seq->estimate().startsWith("4 recordings · about "));
    ended.clear();
    said.clear();
    run->click();
    REQUIRE(waitFor([&] { return !seq->running(); }, 60000));
    CHECK(seq->message() == "Done: 4 recordings.");
    REQUIRE(ended.size() == 4);
    const char* expected[] = {"-L-Moon.ser", "-B-Moon.ser", "-L-Moon.ser", "-B-Moon.ser"};
    for (int i = 0; i < 4; ++i) {
        CAPTURE(i);
        const QJsonObject rec = ended[i][0].toJsonObject();
        CHECK(rec["file"].toString().endsWith(expected[i]));
        if (i % 2 == 0) CHECK(rec["frames"].toInt() == 20);
        else CHECK(rec["seconds"].toDouble() >= 0.9);   // (by the clock)
    }
    CHECK(seq->log().size() == 4);
    CHECK(said.contains("Sequence · round 1 of 2 · L (1 of 2) · recording"));
    CHECK(said.contains("Sequence · round 2 of 2 · B (2 of 2) · recording"));
    CHECK(p.wheel->name(p.wheel->position()) == "B");

    // a round every so many seconds: the second waits for its time, and the tab says when that is
    seq->setFilters("R:10");
    CHECK(filters(seq).size() == 1);
    every->setValue(4);
    CHECK(seq->request()["every"].toInt() == 4);
    CHECK(seq->estimate().contains("from first to last"));
    ended.clear();
    QElapsedTimer clock;
    clock.start();
    run->click();
    REQUIRE(waitFor([&] { return w.automation().progress()["step"].toString() == "wait"; }, 20000));
    CHECK(ended.size() == 1);
    CHECK(now->text().startsWith("Sequence · round 2 of 2 starts at "));
    CHECK(w.status()["state"].toString() == "previewing");
    REQUIRE(waitFor([&] { return !seq->running(); }, 30000));
    CHECK(clock.elapsed() >= 4000);
    CHECK(ended.size() == 2);
    CHECK(seq->message() == "Done: 2 recordings.");

    // Stop while it waits: answered as stopped, with what it had made
    every->setValue(600);
    ended.clear();
    run->click();
    REQUIRE(waitFor([&] { return w.automation().progress()["step"].toString() == "wait"; }, 20000));
    CHECK(run->text() == "Stop the sequence");
    run->click();
    CHECK_FALSE(seq->running());
    CHECK(seq->message() == "Stopped at waiting for round 2, after 1 of 2 recordings.");
    CHECK(run->text() == "Run the sequence");
    CHECK(ended.size() == 1);
    // ... and while it records: the recording is kept
    seq->setFilters("G:100000");
    rounds->setValue(1);
    ended.clear();
    run->click();
    REQUIRE(waitFor([&] { return p.recording; }, 20000));
    pump(300);
    run->click();
    REQUIRE(waitFor([&] { return ended.size() == 1 && !p.recording; }, 10000));
    CHECK(seq->message() == "Stopped at G: record, after 0 of 1 recordings.");
    CHECK(ended[0][0].toJsonObject()["frames"].toInt() > 0);
    CHECK(QFile::exists(ended[0][0].toJsonObject()["path"].toString()));

    // a sequence a script starts shows here too, with Stop
    w.automation().sequence({{"arg", "R:100000"}, {"level", "0"}, {"sweep", "off"}, {"centre", "off"}, {"reserve", "0"}}, [](const QJsonObject&) {});
    REQUIRE(waitFor([&] { return p.recording; }, 20000));
    CHECK(seq->running());
    CHECK(run->text() == "Stop the sequence");
    CHECK(now->text().startsWith("Sequence · R (1 of 1)"));
    run->click();
    REQUIRE(waitFor([&] { return !p.recording; }, 10000));
    CHECK(run->text() == "Run the sequence");

    // the plan is kept: the next start has it, the wheel's filters asked for even before the wheel is there
    seq->setFilters("R:300,G:15s,B:300");
    rounds->setValue(3);
    every->setValue(90);
    checkBox(seq->left(), "Find exposure and focus again every round")->setChecked(true);
    w.close();
    MainWindow next;
    MainWindowProbe p2(next);
    auto* seq2 = p2.sequence;
    CHECK(named<QSpinBox>(seq2->left(), "Rounds")->value() == 3);
    CHECK(named<QSpinBox>(seq2->left(), "A round every")->value() == 90);
    CHECK_FALSE(checkBox(seq2->left(), "Set the exposure, to a peak of")->isChecked());
    CHECK_FALSE(checkBox(seq2->left(), "Focus: a sweep around where the focuser is")->isChecked());
    CHECK(named<QComboBox>(seq2->left(), "Centre the target by")->currentData().toString() == "off");
    CHECK(checkBox(seq2->left(), "Find exposure and focus again every round")->isChecked());
    REQUIRE(filters(seq2).size() == 3);
    CHECK(amounts(seq2)[1]->value() == 15);
    CHECK(seq2->filters() == "-:300,-:15s,-:300");   // (no wheel yet)
    next.openWheel("sim:5");
    REQUIRE(waitFor([&] { return p2.wheel->ready(); }, 10000));
    REQUIRE(next.setNamed("Slots", "L,R,G,B,IR").isEmpty());
    REQUIRE(waitFor([&] { return seq2->filters() == "R:300,G:15s,B:300"; }, 3000));
    CHECK(m.takeUnexpected().isEmpty());
    clearSettings();
    QSettings().remove("wheel");
}
