// How long each switch on the rail takes: in the click, and to the window painted after it. Not a test that passes or
// fails (the times depend on the machine and the build): run it by its tag, `slopcap-app-tests "[.timing]"`, when a
// page seems slow to come up.
#include "app_harness.hpp"

#include <QButtonGroup>
#include <QElapsedTimer>
#include <QPushButton>
#include <QSettings>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

#include <iostream>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

TEST_CASE("timing: each switch on the rail", "[.timing]") {
    clearSettings();
    {
        QSettings st;
        st.setValue("site/latitude", 51.4779);
        st.setValue("site/longitude", -0.0015);
        st.setValue("framing/online", false);
        st.setValue("optics/focalLengthMm", 2800);
    }
    TempDir dir;
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(dir.q());
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.connectCamera("sim-loop:" + makeSer(dir.file("a.ser"), 640, 480));
    REQUIRE(p.waitForFrames());
    w.openMount("sim");
    pump(1000);
    struct Step {
        QString name;
        QPushButton* button;
    };
    std::vector<Step> steps;
    for (const QString& key : p.rail->keys()) steps.push_back({key, p.rail->entry(key)});
    for (auto* b : p.modes->buttons()) steps.push_back({b->text(), qobject_cast<QPushButton*>(b)});
    for (int round = 0; round < 2; ++round)
        for (const auto& s : steps) {
            if (!s.button->isEnabled()) continue;
            QElapsedTimer t;
            t.start();
            s.button->click();
            const qint64 handler = t.elapsed();
            pump(0);
            QCoreApplication::processEvents();   // (the paint that follows)
            const qint64 painted = t.elapsed();
            std::cout << "round " << round << "  " << s.name.toStdString() << ": " << handler << " ms in the click, " << painted << " ms to painted\n";
            pump(300);
        }
    clearSettings();
}
