// Binocular mode in the window: two replayed recordings as the two telescopes' cameras (one colour, one mono, at
// slightly different scales), stacked live, lined up and fused into one picture; the panel's controls, the views, one
// camera alone, a second camera that can't be opened, and full view.
#include "app/binocular_panel.hpp"
#include "app_harness.hpp"
#include "io/ser.hpp"
#include "util/cpu_time.hpp"

#include <QButtonGroup>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QTest>
#include <QTimer>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

namespace {

/// A recording of a planet (a limb-darkened disc with a belt and two spots) that wanders a little: an RGGB one in
/// warm colours, or a mono one `scale` times the size.
QString planetSer(const QString& path, bool colour, double scale) {
    const int w = 320, h = 240, frames = 40;
    ser::Header hd;
    hd.colorId = colour ? ser::ColorId::BayerRGGB : ser::ColorId::Mono;
    hd.width = w, hd.height = h, hd.bitDepth = 8;
    ser::Writer wr(path.toStdString(), hd);
    std::vector<std::byte> f(hd.frameBytes());
    const double gains[3] = {1.0, 0.8, 0.55};
    for (int i = 0; i < frames; ++i) {
        const double cx = w / 2.0 + 5 * std::sin(i * 0.5), cy = h / 2.0 + 3 * std::cos(i * 0.37), radius = 60 * scale;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const double dx = (x - cx) / scale, dy = (y - cy) / scale, r = std::hypot(dx, dy) / 60.0;
                double v = 0;
                if (r < 1) {
                    v = 0.5 + 0.4 * std::sqrt(1 - r * r) - 0.2 * std::exp(-std::pow((dy + 14) / 6.0, 2));
                    v -= 0.3 * std::exp(-(std::pow(dx + 25, 2) + std::pow(dy - 12, 2)) / 30.0) + 0.25 * std::exp(-(std::pow(dx - 28, 2) + std::pow(dy - 30, 2)) / 20.0);
                    v *= std::clamp((1 - r) * radius, 0.0, 1.0);
                }
                if (colour) v *= gains[(x & 1) + (y & 1)];
                f[static_cast<std::size_t>(y) * w + x] = static_cast<std::byte>(std::lround(8 + 220 * std::clamp(v, 0.0, 1.0)));
            }
        wr.writeFrame(f, 639270383770360000 + int64_t{i} * 200'000);   // 50 a second
    }
    return path;
}

QString stateOf(BinocularPanel& panel) {
    QString all;
    for (auto* l : panel.left()->findChildren<QLabel*>()) all += l->text() + "\n";
    return all;
}

}  // namespace

// The fusion thread, with Binocular mode not showing, went round its loop a few hundred thousand times a second:
// SlopCap used half a core and more with nothing to do, and recording 0.5-1.1 cores where 0.1.3 used under 0.1.
TEST_CASE("The window with nothing to do costs next to no CPU", "[app][binocular]") {
    clearSettings();
    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    CHECK_FALSE(p.bino->active());
    pump(500);   // started up
    for (const bool binocular : {false, true}) {
        if (binocular) {
            p.modes->button(MainWindow::Binocular)->click();   // showing, with no camera: a picture a second at most
            pump(500);
        }
        const auto cpu0 = processCpuTime();
        QEventLoop idle;   // (not pump(): it keeps this thread busy)
        QTimer::singleShot(1000, &idle, &QEventLoop::quit);
        idle.exec();
        const double ms = std::chrono::duration<double>(processCpuTime() - cpu0).count() * 1e3;
        INFO((binocular ? "Binocular mode" : "Capture") << ": " << ms << " ms CPU in 1 s");
        CHECK(ms < 250);
    }
}

TEST_CASE("Binocular mode: two cameras, one picture", "[app][binocular]") {
    auto& m = Modals::get();
    m.clear();
    clearSettings();
    TempDir dir;
    const QString colour = planetSer(dir.file("colour.ser"), true, 1.0), mono = planetSer(dir.file("mono.ser"), false, 1.06);

    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    BinocularPanel& bino = *p.bino;
    CHECK_FALSE(bino.active());
    CHECK(bino.summary().startsWith("binocular: first 0 frames"));

    // the mode with no camera: nothing to show, and it says so
    p.modes->button(MainWindow::Binocular)->click();
    CHECK(p.mode == MainWindow::Binocular);
    CHECK(bino.active());
    CHECK(waitFor([&] { return p.headerInfo->text().startsWith("Live stack"); }, 2000));
    pump(400);
    CHECK(bino.view()->picture().isNull());
    CHECK(stateOf(bino).contains("not connected"));

    // one camera: its live stack, sharpened
    w.connectCamera("sim-loop:" + colour);
    REQUIRE(waitFor([&] { return !bino.view()->picture().isNull(); }, 15000));
    CHECK(waitFor([&] { return stateOf(bino).contains("frames stacked"); }, 5000));
    CHECK(stateOf(bino).contains("colour"));
    CHECK(bino.view()->picture().width() == 320);
    CHECK_FALSE(bino.hasSecond());
    button(bino.right(), "Compare")->click();   // its newest frame beside the stack
    REQUIRE(waitFor([&] { return bino.view()->beside().size() == 1; }, 3000));
    CHECK(bino.view()->beside()[0].caption == "One frame");
    CHECK(bino.view()->beside()[0].image.width() == 320);
    button(bino.right(), "Fused")->click();
    CHECK(waitFor([&] { return bino.view()->beside().empty(); }, 3000));

    // a second camera that isn't there: a message, and the first carries on
    w.connectSecondCamera("sim:" + dir.file("nothing.ser"));
    CHECK_FALSE(bino.hasSecond());
    CHECK(waitFor([&] { return p.fMessage->text().startsWith("Second camera:"); }, 2000));

    // the second camera: stacked on its own, lined up with the first, fused
    w.connectSecondCamera("sim-loop:" + mono);
    REQUIRE(bino.hasSecond());
    CHECK(p.camerasPage->second()->connectButton()->text() == "Disconnect");
    CHECK_FALSE(button(bino.left(), "Disconnect"));   // connecting is the rail's Cameras pane's; the tab says how it's doing
    CHECK(p.rail->connected("cameras"));   // (the entry's dot is the first camera's)
    REQUIRE(waitFor([&] { return bino.summary().contains("registered"); }, 30000));
    CHECK(waitFor([&] { return stateOf(bino).contains("lined up"); }, 3000));
    CHECK(bino.summary().contains("second"));
    CHECK(waitFor([&] { return bino.summary().contains("limb"); }, 5000));   // each stack's blur, for its sharpening
    CHECK(labelWith(bino.right(), " px"));
    CHECK(stateOf(bino).contains("mono"));
    // the mono camera's planet is 6 % larger: the colour one's is 94 % of its size
    const QString line = bino.summary();
    const double scale = line.section("registered scale ", 1).section(' ', 0, 0).toDouble();
    CHECK(scale == Approx(1 / 1.06).margin(0.012));
    CHECK(bino.view()->picture().width() == 320);
    // the planet sits in the middle of the picture, wherever the frames have it
    {
        const QImage img = bino.view()->picture();
        double sx = 0, sy = 0, n = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                if (qGreen(img.pixel(x, y)) > 60) sx += x, sy += y, n += 1;
        REQUIRE(n > 1000);
        CHECK(sx / n == Approx(159.5).margin(2.5));
        CHECK(sy / n == Approx(119.5).margin(2.5));
        // in the colours of the colour camera (red over blue), not grey
        const QRgb mid = img.pixel(170, 95);
        CHECK(qRed(mid) > qBlue(mid) + 20);
    }

    // the views
    button(bino.right(), "Compare")->click();   // both cameras' frames beside the picture: the colour one's, the mono one's
    REQUIRE(waitFor([&] { return bino.view()->beside().size() == 2; }, 3000));
    CHECK_FALSE(bino.view()->picture().isNull());
    {
        const auto frames = bino.view()->beside();
        CHECK(frames[0].caption.startsWith("Colour camera"));
        CHECK(frames[1].caption.startsWith("Mono camera"));
        const QRgb grey = frames[1].image.pixel(170, 95);
        CHECK(qRed(grey) == qBlue(grey));
        CHECK(qGreen(grey) > 40);   // at its own stack's levels: the planet is bright, not left dark by the colour camera's
    }
    bino.view()->repaint();
    button(bino.right(), "Colour")->click();
    pump(400);
    button(bino.right(), "Mono")->click();
    pump(600);
    {
        const QRgb mid = bino.view()->picture().pixel(170, 95);   // the mono camera alone: grey
        CHECK(std::abs(qRed(mid) - qBlue(mid)) <= 2);
    }
    button(bino.right(), "Fused")->click();

    // the sliders and the white balance: applied and remembered
    auto sliders = bino.right()->findChildren<QSlider*>();
    REQUIRE(sliders.size() == 3);
    sliders[0]->setValue(100);
    sliders[1]->setValue(150);
    sliders[2]->setValue(20);
    CHECK(labelWith(bino.right(), "150 %"));
    CHECK(QSettings().value("binocular/sharpen").toInt() == 150);
    auto boxes = bino.right()->findChildren<QDoubleSpinBox*>();
    REQUIRE(boxes.size() == 2);
    button(bino.right(), "Balance on the planet")->click();   // red down, blue up: the disc averages grey
    CHECK(waitFor([&] { return boxes[0]->value() < 0.95 && boxes[1]->value() > 1.3; }, 3000));
    CHECK(waitFor([&] {
        const QRgb mid = bino.view()->picture().pixel(170, 95);
        return std::abs(qRed(mid) - qBlue(mid)) < 25;
    }, 5000));
    CHECK(QSettings().value("binocular/second").toString() == "sim-loop:" + mono);

    // another window length, and starting again: the stacks empty and fill
    button(bino.left(), "5 s")->click();
    CHECK(QSettings().value("binocular/window").toInt() == 5);
    button(bino.left(), "Start again")->click();
    CHECK(waitFor([&] { return bino.summary().contains("registered"); }, 30000));

    // full view: the picture over the whole screen
    w.setFullView(true);
    CHECK(waitFor([&] { return w.isFullScreen(); }, 3000));
    CHECK(p.mode == MainWindow::Binocular);
    CHECK(bino.view()->isVisible());
    w.setFullView(false);

    // the status line for scripts
    w.printSummary();

    // without the second camera: the first one's stack again; and without the first, nothing
    // the Cameras page has both: the first camera's area, and under it the second's
    w.showPane("cameras");
    auto* two = p.camerasPage->second();
    CHECK(p.rail->pane("cameras")->isAncestorOf(two));
    CHECK(two->isVisible());
    CHECK(p.camerasPage->first()->connectButton()->isVisible());
    CHECK(labelWith(two, "CAMERA 2 · BINOCULAR"));
    CHECK(two->fact("Maker") == "Simulated");
    CHECK(two->fact("Name").contains("mono.ser"));
    CHECK(two->fact("Sensor") == "Mono");
    CHECK(waitFor([&] { return two->fact("State").startsWith("Stacking · "); }, 3000));   // (Binocular mode goes on under the page)
    CHECK(two->chosen() == "sim-loop:" + mono);
    CHECK_FALSE(two->box()->isEnabled());
    two->connectButton()->click();
    CHECK_FALSE(bino.hasSecond());
    CHECK(p.cam);                          // the second camera's Disconnect leaves the first alone
    CHECK(p.rail->connected("cameras"));
    CHECK(two->fact("State") == "Not connected");
    CHECK(two->fact("Name") == "—");
    CHECK(two->connectButton()->text() == "Connect");
    CHECK(stateOf(bino).contains("not connected"));
    CHECK(waitFor([&] { return !bino.summary().contains("registered"); }, 5000));
    w.showTab("capture");
    CHECK_FALSE(bino.active());
    w.showTab("binocular");
    CHECK(bino.active());
    w.showPane("cameras");
    two->connectButton()->click();   // the camera of before is still in the box
    CHECK(bino.hasSecond());
    CHECK(bino.secondSpec() == "sim-loop:" + mono);
    w.showPane("");
    w.stopCapture();
    CHECK(m.takeUnexpected().isEmpty());
}

TEST_CASE("Binocular mode: the picture's view on its own", "[app][binocular]") {
    StackedView view;
    view.resize(400, 300);
    view.setMessage("Waiting");
    view.setMessage("Waiting");
    CHECK(view.grab().toImage().pixelColor(5, 5) == view.grab().toImage().pixelColor(390, 290));   // nothing but the ground
    QImage red(64, 48, QImage::Format_RGB888), blue(64, 48, QImage::Format_RGB888);
    red.fill(Qt::red);
    blue.fill(Qt::blue);
    view.present(red, "the picture");
    CHECK(view.grab().toImage().pixelColor(200, 200) == QColor(Qt::red));
    view.present(red, "the picture", {{blue, "one frame"}});   // side by side: the frame on the left
    const QImage both = view.grab().toImage();
    CHECK(both.pixelColor(100, 200) == QColor(Qt::blue));
    CHECK(both.pixelColor(300, 200) == QColor(Qt::red));
    QImage green(64, 48, QImage::Format_RGB888);
    green.fill(Qt::green);
    view.present(red, "the picture", {{blue, "one camera"}, {green, "the other"}});   // two frames: one above the other
    const QImage three = view.grab().toImage();
    CHECK(three.pixelColor(96, 100) == QColor(Qt::blue));
    CHECK(three.pixelColor(96, 250) == QColor(Qt::green));
    CHECK(three.pixelColor(300, 150) == QColor(Qt::red));
    // two views in, one out: lines from the frames meet between the column and the picture and point into it
    const QPointF meet(view.drawnAt(2).left() - 28, view.drawnAt(2).center().y());
    const QColor join = three.pixelColor(meet.toPoint());
    CHECK(join.red() > 200);
    CHECK(join.blue() < 120);
    CHECK(three.pixelColor(QPointF(meet.x(), view.drawnAt(0).center().y()).toPoint()).red() > 150);   // the upper frame's line
    CHECK(view.alone() == -1);

    // (a double click as the window system gives it: a click, then the double click; QTest sends the second alone)
    auto doubleClick = [](StackedView& on, QPoint at) {
        QTest::mouseClick(&on, Qt::LeftButton, {}, at);
        QTest::mouseDClick(&on, Qt::LeftButton, {}, at);
    };
    // a click on a frame: that frame over the whole view; a click anywhere: the three again
    QSignalSpy full(&view, &StackedView::fullViewRequested);
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(96, 250));
    CHECK(view.alone() == 1);
    CHECK(view.grab().toImage().pixelColor(300, 150) == QColor(Qt::green));
    CHECK(view.grab().toImage().pixelColor(96, 100) == QColor(Qt::green));
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(300, 150));
    CHECK(view.alone() == -1);
    CHECK(view.grab().toImage().pixelColor(96, 100) == QColor(Qt::blue));
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(300, 150));   // the picture
    CHECK(view.alone() == 2);
    CHECK(view.grab().toImage().pixelColor(96, 150) == QColor(Qt::red));
    CHECK(full.count() == 0);
    // a double click: full screen asked for, and what had the view keeps it
    doubleClick(view, QPoint(200, 150));
    CHECK(full.count() == 1);
    CHECK(view.alone() == 2);
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(200, 150));
    CHECK(view.alone() == -1);
    doubleClick(view, QPoint(96, 100));   // from the three: the frame under it, full screen
    CHECK(full.count() == 2);
    CHECK(view.alone() == 0);
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(96, 100));
    // with nothing beside the picture there is nothing to choose: a click changes nothing, a double click still asks
    view.present(red, "the picture");
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(200, 150));
    CHECK(view.alone() == -1);
    doubleClick(view, QPoint(200, 150));
    CHECK(full.count() == 3);

    view.present({}, "No planet yet", {{blue, "one camera"}, {green, "the other"}});   // the frames, before there is a picture
    const QImage frames = view.grab().toImage();
    CHECK(frames.pixelColor(96, 100) == QColor(Qt::blue));
    CHECK(frames.pixelColor(96, 250) == QColor(Qt::green));
    CHECK(frames.pixelColor(390, 10) == frames.pixelColor(390, 290));   // the ground where the picture will be
    view.setMessage("Gone");
    CHECK(view.picture().isNull());
    CHECK(view.beside().empty());
}
