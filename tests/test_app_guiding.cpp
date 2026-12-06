// The rail's Guiding pane (app/guiding_pane.hpp) against a fake PHD2 (tests/fakes/fake_phd2.*), driven as a user
// drives it: the address typed and Connect pressed, the facts filled in, Start guiding and its settle, the RMS and
// the graph for known guide steps, Dither, Pause and Resume, Stop; the star lost and PHD2 gone mid-guiding said in
// plain words with the buttons back as they were; nothing listening; and the settings kept for the next start.
#include "app/guiding_pane.hpp"
#include "app/theme.hpp"
#include "app_harness.hpp"
#include "devices/phd2.hpp"
#include "fakes/fake_phd2.hpp"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTimer>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <string>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Matchers::WithinAbs;

namespace {

std::string params(const FakePhd2& fake, const QString& method) {
    const QJsonValue p = fake.last(method).value("params");
    return (p.isArray() ? QJsonDocument(p.toArray()) : QJsonDocument(p.toObject())).toJson(QJsonDocument::Compact).toStdString();
}

int activeTimers(const QObject& o) {
    int n = 0;
    for (const QTimer* t : o.findChildren<QTimer*>()) n += t->isActive();
    return n;
}

QStringList said(const QSignalSpy& spy) {
    QStringList out;
    for (const auto& call : spy) out << call.at(0).toString();
    return out;
}

/// The pane's buttons, as found by what they say.
struct Buttons {
    QPushButton *connect, *start, *stop, *pause, *dither;
    explicit Buttons(GuidingPane& pane)
        : connect(pane.connectButton()), start(button(&pane, "Start guiding")), stop(button(&pane, "Stop")), pause(button(&pane, "Pause")),
          dither(button(&pane, "Dither")) {}
    bool found() const { return connect && start && stop && pause && dither; }
    /// Which of the four can be pressed, in their order: "start stop pause dither".
    std::string enabled() const {
        QStringList on;
        if (start->isEnabled()) on << "start";
        if (stop->isEnabled()) on << "stop";
        if (pause->isEnabled()) on << "pause";
        if (dither->isEnabled()) on << "dither";
        return on.join(' ').toStdString();
    }
};

/// How many pixels of a picture are (nearly) this colour.
int pixelsOf(const QImage& image, const QColor& colour) {
    int n = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = image.pixelColor(x, y);
            n += std::abs(c.red() - colour.red()) + std::abs(c.green() - colour.green()) + std::abs(c.blue() - colour.blue()) < 40;
        }
    return n;
}

}  // namespace

TEST_CASE("guiding: PHD2 connected, its facts, guiding started and settled, the RMS, dither, pause and stop", "[app][guiding]") {
    QSettings().remove("guiding");
    FakePhd2 fake;
    fake.profile = "C14 with the guide scope";
    fake.calibrated = false;
    fake.frameMs = 30;
    fake.settleFrames = 4;
    fake.offsets = {{0.3, 0.4}, {-0.3, -0.4}};   // pixels in RA and Dec, at 2 arcsec per pixel

    GuidingPane pane;
    pane.resize(1500, 620);
    pane.show();
    pane.phd2()->setPollInterval(50);   // (how often PHD2 is asked whether its equipment is connected: 5 s in use)
    QSignalSpy connected(&pane, &GuidingPane::connectedChanged);
    QSignalSpy messages(&pane, &GuidingPane::message);
    Buttons b(pane);
    REQUIRE(b.found());
    auto* address = named<QLineEdit>(&pane, "PHD2 address");
    REQUIRE(address);

    // nothing connected: where PHD2 usually is, Connect, and nothing else to press; no timer runs
    CHECK(address->text() == "localhost:4400");
    CHECK(address->isEnabled());
    CHECK(b.connect->text() == "Connect");
    CHECK(b.connect->isEnabled());
    CHECK(b.enabled() == "");
    CHECK_FALSE(pane.connected());
    CHECK(pane.fact("State") == "Not connected");
    for (const char* name : {"PHD2 version", "Profile", "Equipment", "Lock position", "Star SNR", "Pixel scale", "RMS RA", "RMS Dec", "RMS total"})
        CHECK(pane.fact(name) == "—");
    CHECK(pane.problem().isEmpty());
    CHECK(pane.status().isEmpty());
    CHECK(pane.graph()->count() == 0);
    CHECK(pane.graph()->readout() == "PHD2 not connected");
    CHECK(activeTimers(pane) == 0);
    CHECK_FALSE(pane.grab().isNull());   // (drawn, with its graph empty)

    // the address typed, Connect pressed
    type(address, fake.address());
    CHECK(QSettings().value("guiding/address").toString() == fake.address());
    b.connect->click();
    REQUIRE(waitFor([&] { return pane.connected(); }, 5000));
    REQUIRE(connected.count() == 1);
    CHECK(connected.at(0).at(0).toBool());
    CHECK(b.connect->text() == "Disconnect");
    CHECK_FALSE(address->isEnabled());
    CHECK(pane.problem().isEmpty());
    // the facts, within moments
    REQUIRE(waitFor([&] { return pane.fact("Profile") != "—" && pane.fact("Pixel scale") != "—" && pane.fact("Equipment") != "—"; }, 3000));
    CHECK(pane.fact("PHD2 version") == "2.6.13dev4");
    CHECK(pane.fact("Profile") == "C14 with the guide scope");
    CHECK(pane.fact("State") == "Stopped");
    CHECK(pane.fact("Equipment") == "Connected");
    CHECK(pane.fact("Pixel scale") == "2.00″/px");
    CHECK(pane.fact("Star SNR") == "—");
    CHECK(pane.fact("RMS total") == "—");
    CHECK(pane.graph()->readout() == "No guide steps yet");
    CHECK(b.enabled() == "start");   // stopped: guiding can start, and there is nothing to stop, pause or dither
    CHECK(said(messages).contains("PHD2 2.6.13dev4 connected"));

    // the settle numbers beside the buttons go with Start guiding
    auto* within = named<QDoubleSpinBox>(&pane, "Settle within");
    auto* settleFor = named<QSpinBox>(&pane, "Settle for");
    auto* timeout = named<QSpinBox>(&pane, "Settle timeout");
    auto* ditherBy = named<QDoubleSpinBox>(&pane, "Dither by");
    auto* raOnly = checkBox(&pane, "Dither in RA only");
    REQUIRE((within && settleFor && timeout && ditherBy && raOnly));
    CHECK_THAT(within->value(), WithinAbs(1.5, 1e-9));   // as PHD2's documentation has them in its example
    CHECK(settleFor->value() == 10);
    CHECK(timeout->value() == 60);
    within->setValue(2.5);
    settleFor->setValue(6);
    timeout->setValue(45);
    b.start->click();
    CHECK(pane.status().startsWith("Starting"));
    REQUIRE(waitFor([&] { return fake.count("guide") == 1 && !b.start->isEnabled(); }, 3000));
    CHECK(params(fake, "guide") == R"({"recalibrate":false,"settle":{"pixels":2.5,"time":6,"timeout":45}})");
    CHECK(b.enabled() == "stop");   // on its way: only stopping makes sense
    // PHD2 loops, picks a star, calibrates, guides and settles; the page says so when it is steady
    REQUIRE(waitFor([&] { return pane.status() == "Settled: guiding is steady."; }, 8000));
    CHECK(pane.fact("State") == "Guiding");
    CHECK(pane.fact("Lock position") == "320.0, 240.0");
    CHECK(pane.fact("Star SNR") == "25.0");
    CHECK(b.enabled() == "stop pause dither");
    CHECK(b.pause->text() == "Pause");
    CHECK(said(messages).contains("Settled: guiding is steady."));

    // the RMS over the graph's hundred steps: +-0.3 px in RA and +-0.4 px in Dec are 0.6 and 0.8 arcsec, 1.0 in total
    fake.frameMs = 4;   // (a hundred steps, quickly)
    REQUIRE(waitFor([&] { return pane.phd2()->steps().size() >= 110; }, 15000));
    fake.frameMs = 30;
    CHECK(pane.fact("RMS RA") == "0.60″ (0.30 px)");
    CHECK(pane.fact("RMS Dec") == "0.80″ (0.40 px)");
    CHECK(pane.fact("RMS total") == "1.00″ (0.50 px)");
    auto* graph = pane.graph();
    CHECK(graph->count() == 100);
    CHECK(graph->unit() == "″");
    CHECK_THAT(graph->range(), WithinAbs(1.0, 1e-9));   // the axis fits them: +-1 arcsec
    CHECK(graph->readout() == "RMS 1.00″ · RA 0.60″ · Dec 0.80″");
    for (const QPointF& q : graph->points()) {
        CHECK_THAT(std::abs(q.x()), WithinAbs(0.6, 1e-9));
        CHECK_THAT(std::abs(q.y()), WithinAbs(0.8, 1e-9));
    }
    CHECK(graph->points().back() == QPointF(pane.phd2()->steps().back().ra * 2, pane.phd2()->steps().back().dec * 2));   // the newest last
    // drawn: both lines are in the picture
    const QImage picture = graph->grab().toImage();
    CHECK(pixelsOf(picture, theme::kChannel[2]) > 50);   // RA
    CHECK(pixelsOf(picture, theme::kChannel[0]) > 50);   // Dec

    // PHD2 no longer knows its pixel scale (no focal length in its profile): everything in pixels
    fake.pixelScale.reset();
    fake.send({{"Event", "ConfigurationChange"}});
    REQUIRE(waitFor([&] { return pane.fact("Pixel scale") == "Not known to PHD2"; }, 3000));
    CHECK(pane.fact("RMS RA") == "0.30 px");
    CHECK(pane.fact("RMS Dec") == "0.40 px");
    CHECK(pane.fact("RMS total") == "0.50 px");
    CHECK(graph->unit() == "px");
    CHECK_THAT(graph->range(), WithinAbs(0.5, 1e-9));
    CHECK(graph->readout() == "RMS 0.50 px · RA 0.30 px · Dec 0.40 px");
    fake.pixelScale = 2.0;
    fake.send({{"Event", "ConfigurationChange"}});
    REQUIRE(waitFor([&] { return pane.fact("Pixel scale") == "2.00″/px"; }, 3000));

    // Dither, with its size and the settle numbers
    ditherBy->setValue(4.0);
    raOnly->setChecked(true);
    b.dither->click();
    REQUIRE(waitFor([&] { return fake.count("dither") == 1 && !b.dither->isEnabled(); }, 3000));
    CHECK(params(fake, "dither") == R"({"amount":4,"raOnly":true,"settle":{"pixels":2.5,"time":6,"timeout":45}})");
    CHECK(pane.fact("State") == "Guiding · settling");
    CHECK(b.enabled() == "stop pause");   // no second dither while the first settles
    CHECK(pane.fact("Lock position") == "322.0, 240.0");
    REQUIRE(waitFor([&] { return pane.status() == "Settled: guiding is steady." && b.dither->isEnabled(); }, 5000));
    CHECK(pane.fact("State") == "Guiding");
    // one that doesn't settle: PHD2's reason
    fake.settleError = "timed-out waiting for guider to settle";
    raOnly->setChecked(false);
    b.dither->click();
    REQUIRE(waitFor([&] { return pane.status().startsWith("Guiding did not settle"); }, 5000));
    CHECK(pane.status() == "Guiding did not settle: timed-out waiting for guider to settle.");
    CHECK(params(fake, "dither") == R"({"amount":4,"raOnly":false,"settle":{"pixels":2.5,"time":6,"timeout":45}})");
    CHECK(said(messages).contains("Guiding did not settle: timed-out waiting for guider to settle."));
    CHECK(b.enabled() == "stop pause dither");
    fake.settleError.clear();

    // Pause and Resume: one button
    b.pause->click();
    REQUIRE(waitFor([&] { return pane.fact("State") == "Paused"; }, 3000));
    CHECK(params(fake, "set_paused") == "[true]");
    CHECK(b.pause->text() == "Resume");
    CHECK(b.enabled() == "stop pause");
    b.pause->click();
    REQUIRE(waitFor([&] { return pane.fact("State") == "Guiding"; }, 3000));
    CHECK(params(fake, "set_paused") == "[false]");
    CHECK(b.pause->text() == "Pause");
    CHECK(b.enabled() == "stop pause dither");

    // Stop: PHD2 keeps its star, and guiding can be started again
    b.stop->click();
    REQUIRE(waitFor([&] { return pane.fact("State") == "Star selected"; }, 3000));
    CHECK(fake.count("stop_capture") == 1);
    CHECK(b.enabled() == "start");
    CHECK(pane.fact("Star SNR") == "—");
    CHECK(pane.status().isEmpty());

    // PHD2 says no: its words, on the page
    fake.failNext("guide", 1, "could not start looping");
    b.start->click();
    REQUIRE(waitFor([&] { return pane.status().startsWith("PHD2 would not"); }, 3000));
    CHECK(pane.status() == "PHD2 would not start guiding: could not start looping.");
    CHECK(b.enabled() == "start");
    // its equipment disconnected in PHD2: nothing to start, and the page says what to do
    fake.equipment = false;
    REQUIRE(waitFor([&] { return pane.fact("Equipment") == "Not connected"; }, 3000));
    CHECK(b.enabled() == "");
    b.stop->click();   // (disabled: nothing happens)
    CHECK(fake.count("stop_capture") == 1);
    pane.phd2()->refresh();
    fake.equipment = true;
    REQUIRE(waitFor([&] { return pane.fact("Equipment") == "Connected"; }, 3000));
    CHECK(b.enabled() == "start");

    // Disconnect: as at the start
    CHECK(activeTimers(pane) >= 1);
    b.connect->click();
    CHECK_FALSE(pane.connected());
    REQUIRE(connected.count() == 2);
    CHECK_FALSE(connected.at(1).at(0).toBool());
    CHECK(b.connect->text() == "Connect");
    CHECK(address->isEnabled());
    CHECK(b.enabled() == "");
    CHECK(pane.fact("State") == "Not connected");
    CHECK(pane.fact("PHD2 version") == "—");
    CHECK(pane.fact("RMS total") == "—");
    CHECK(pane.problem().isEmpty());   // on purpose: nothing went wrong
    CHECK(pane.status().isEmpty());
    CHECK(graph->count() == 0);
    CHECK(activeTimers(pane) == 0);
    REQUIRE(waitFor([&] { return fake.clients() == 0; }, 3000));
    QSettings().remove("guiding");
}

TEST_CASE("guiding: the equipment not connected in PHD2 is said, with what to do", "[app][guiding]") {
    QSettings().remove("guiding");
    FakePhd2 fake;
    fake.equipment = false;
    fake.pixelScale.reset();
    GuidingPane pane;
    pane.show();
    pane.phd2()->setPollInterval(50);
    Buttons b(pane);
    pane.connectTo(fake.address());
    REQUIRE(waitFor([&] { return pane.fact("Equipment") == "Not connected"; }, 5000));
    CHECK(named<QLineEdit>(&pane, "PHD2 address")->text() == fake.address());
    CHECK(b.enabled() == "");
    CHECK(pane.status().startsWith("PHD2's equipment isn't connected. Connect it in PHD2"));
    CHECK(pane.fact("Pixel scale") == "Not known to PHD2");
    // connected there: the line goes, Start guiding can be pressed
    fake.equipment = true;
    REQUIRE(waitFor([&] { return b.start->isEnabled(); }, 3000));
    CHECK(pane.status().isEmpty());
    CHECK(pane.fact("Equipment") == "Connected");
    QSettings().remove("guiding");
}

TEST_CASE("guiding: the star lost, an alert, PHD2 gone mid-guiding, and nothing listening", "[app][guiding]") {
    QSettings().remove("guiding");
    FakePhd2 fake;
    fake.setState("Guiding");   // found guiding, as when SlopCap is started second
    GuidingPane pane;
    pane.resize(1500, 620);
    pane.show();
    QSignalSpy connected(&pane, &GuidingPane::connectedChanged);
    QSignalSpy messages(&pane, &GuidingPane::message);
    Buttons b(pane);
    auto* address = named<QLineEdit>(&pane, "PHD2 address");
    pane.connectTo(fake.address());
    REQUIRE(waitFor([&] {
        return pane.fact("State") == "Guiding" && pane.fact("Equipment") == "Connected" && pane.fact("Pixel scale") == "2.00″/px" && pane.graph()->count() >= 5;
    }, 5000));
    CHECK(b.enabled() == "stop pause dither");
    CHECK(pane.fact("Lock position") == "320.0, 240.0");
    CHECK(pane.fact("RMS total") == "0.00″ (0.00 px)");   // a star that sits still

    // the star lost: said once, in plain words, though every frame without it is reported
    fake.loseStar("Star lost - low SNR");
    REQUIRE(waitFor([&] { return pane.fact("State") == "Star lost"; }, 3000));
    CHECK(pane.status() == "PHD2 lost the guide star (Star lost - low SNR).");
    CHECK(pane.fact("Star SNR") == "2.5");
    CHECK(b.enabled() == "stop pause");
    const int frames = fake.sent("StarLost");
    REQUIRE(waitFor([&] { return fake.sent("StarLost") >= frames + 4; }, 3000));
    pump(30);
    CHECK(said(messages).count("PHD2 lost the guide star (Star lost - low SNR).") == 1);
    CHECK(pane.status() == "PHD2 lost the guide star (Star lost - low SNR).");
    // ... and found again
    fake.findStar();
    REQUIRE(waitFor([&] { return pane.fact("State") == "Guiding"; }, 3000));
    CHECK(pane.status() == "PHD2 has the guide star again.");
    CHECK(said(messages).contains("PHD2 has the guide star again."));
    CHECK(b.enabled() == "stop pause dither");

    // what PHD2 puts up in its own window is passed on
    fake.alert("The mount stopped responding", "error");
    REQUIRE(waitFor([&] { return pane.status().startsWith("PHD2 says"); }, 3000));
    CHECK(pane.status() == "PHD2 says: The mount stopped responding.");
    CHECK(said(messages).contains("PHD2 says: The mount stopped responding."));

    // PHD2 closed while it guided: said plainly, and the page is as before connecting
    const QString gone = "PHD2 on " + fake.address() + " closed the connection: it was shut down, or its server was switched off (Tools > Enable Server).";
    fake.shutDown();
    REQUIRE(waitFor([&] { return !pane.connected(); }, 3000));
    CHECK(pane.problem() == gone);
    CHECK(said(messages).count(gone) == 1);
    REQUIRE(connected.count() == 2);
    CHECK_FALSE(connected.at(1).at(0).toBool());
    CHECK(b.connect->text() == "Connect");
    CHECK(b.connect->isEnabled());
    CHECK(address->isEnabled());
    CHECK(b.enabled() == "");
    CHECK(b.pause->text() == "Pause");
    CHECK(pane.fact("State") == "Not connected");
    CHECK(pane.fact("Star SNR") == "—");
    CHECK(pane.fact("RMS total") == "—");
    CHECK(pane.status().isEmpty());
    CHECK(pane.graph()->count() == 0);
    CHECK(pane.graph()->readout() == "PHD2 not connected");
    CHECK(activeTimers(pane) == 0);   // and nothing tries again by itself
    pump(200);
    CHECK(pane.problem() == gone);
    CHECK_FALSE(pane.phd2()->isConnecting());
    CHECK_FALSE(pane.grab().isNull());

    // Connect with nothing listening there: why, and what to switch on
    b.connect->click();
    REQUIRE(waitFor([&] { return !pane.problem().isEmpty() && pane.problem() != gone; }, 8000));
    CHECK(pane.problem() == "PHD2 isn't running on " + fake.address() + ", or its server is off: in PHD2, Tools > Enable Server.");
    CHECK(said(messages).contains(pane.problem()));
    CHECK(b.connect->text() == "Connect");
    CHECK(address->isEnabled());
    CHECK_FALSE(pane.connected());
    CHECK(connected.count() == 2);
    CHECK(activeTimers(pane) == 0);

    // something typed that is no address: said, and nothing tried
    type(address, "localhost:phd");
    b.connect->click();
    CHECK(pane.problem().startsWith("\"localhost:phd\" is not an address."));
    CHECK_FALSE(pane.phd2()->isConnecting());
    CHECK(b.connect->text() == "Connect");
    CHECK(QSettings().value("guiding/address").toString() == fake.address());   // and not kept

#ifdef __linux__
    // the field emptied: PHD2's usual place, localhost:4400. (With a fake PHD2 put there, and only where nothing else
    // has that port: a real PHD2 on this computer is left alone. On Linux only, as in tests/test_phd2.cpp.)
    FakePhd2 usual(devices::Phd2::kDefaultPort);
    if (usual.listening()) {
        type(address, "");
        b.connect->click();
        CHECK(address->text() == "localhost:4400");
        CHECK(pane.phd2()->isConnecting());
        CHECK(pane.fact("State") == "Connecting…");
        CHECK(b.connect->text() == "Disconnect");   // (which calls it off, while it is still trying)
        CHECK_FALSE(address->isEnabled());
        REQUIRE(waitFor([&] { return pane.connected(); }, 5000));
        CHECK(pane.problem().isEmpty());
        b.connect->click();
        CHECK_FALSE(pane.connected());
        CHECK(b.connect->text() == "Connect");
        CHECK(activeTimers(pane) == 0);
    }
#endif
    QSettings().remove("guiding");
}

TEST_CASE("guiding: the settings are kept for the next start, and Connect at start connects", "[app][guiding]") {
    QSettings().remove("guiding");
    FakePhd2 fake;
    {
        // nothing kept yet: the usual numbers, and no connecting by itself
        GuidingPane pane;
        CHECK(named<QLineEdit>(&pane, "PHD2 address")->text() == "localhost:4400");
        CHECK_THAT(named<QDoubleSpinBox>(&pane, "Settle within")->value(), WithinAbs(1.5, 1e-9));
        CHECK(named<QSpinBox>(&pane, "Settle for")->value() == 10);
        CHECK(named<QSpinBox>(&pane, "Settle timeout")->value() == 60);
        CHECK_THAT(named<QDoubleSpinBox>(&pane, "Dither by")->value(), WithinAbs(5.0, 1e-9));
        CHECK_FALSE(checkBox(&pane, "Dither in RA only")->isChecked());
        CHECK_FALSE(checkBox(&pane, "Connect at start")->isChecked());
        pump(100);
        CHECK_FALSE(pane.phd2()->isConnecting());
        CHECK_FALSE(pane.connected());

        type(named<QLineEdit>(&pane, "PHD2 address"), fake.address());
        named<QDoubleSpinBox>(&pane, "Settle within")->setValue(0.8);
        named<QSpinBox>(&pane, "Settle for")->setValue(4);
        named<QSpinBox>(&pane, "Settle timeout")->setValue(90);
        named<QDoubleSpinBox>(&pane, "Dither by")->setValue(7.5);
        checkBox(&pane, "Dither in RA only")->setChecked(true);
        checkBox(&pane, "Connect at start")->setChecked(true);
    }
    QSettings st;
    CHECK(st.value("guiding/address").toString() == fake.address());
    CHECK_THAT(st.value("guiding/settlePixels").toDouble(), WithinAbs(0.8, 1e-9));
    CHECK(st.value("guiding/settleSeconds").toInt() == 4);
    CHECK(st.value("guiding/settleTimeout").toInt() == 90);
    CHECK_THAT(st.value("guiding/ditherPixels").toDouble(), WithinAbs(7.5, 1e-9));
    CHECK(st.value("guiding/ditherRaOnly").toBool());
    CHECK(st.value("guiding/connectAtStart").toBool());
    {
        // the next start: the fields as they were left, and PHD2 connected without a click
        GuidingPane pane;
        QSignalSpy connected(&pane, &GuidingPane::connectedChanged);   // (the window wires the pane after making it)
        CHECK(named<QLineEdit>(&pane, "PHD2 address")->text() == fake.address());
        CHECK_THAT(named<QDoubleSpinBox>(&pane, "Settle within")->value(), WithinAbs(0.8, 1e-9));
        CHECK(named<QSpinBox>(&pane, "Settle for")->value() == 4);
        CHECK(named<QSpinBox>(&pane, "Settle timeout")->value() == 90);
        CHECK_THAT(named<QDoubleSpinBox>(&pane, "Dither by")->value(), WithinAbs(7.5, 1e-9));
        CHECK(checkBox(&pane, "Dither in RA only")->isChecked());
        CHECK(checkBox(&pane, "Connect at start")->isChecked());
        REQUIRE(waitFor([&] { return pane.connected(); }, 5000));
        CHECK(connected.count() == 1);
        REQUIRE(waitFor([&] { return pane.fact("Equipment") == "Connected"; }, 3000));
        // the kept numbers are the ones PHD2 is given
        button(&pane, "Start guiding")->click();
        REQUIRE(waitFor([&] { return fake.count("guide") == 1; }, 3000));
        CHECK(params(fake, "guide") == R"({"recalibrate":false,"settle":{"pixels":0.8,"time":4,"timeout":90}})");
        REQUIRE(waitFor([&] { return pane.fact("State") == "Guiding" && pane.phd2()->state() == devices::Phd2::State::Guiding && !pane.phd2()->settling(); }, 5000));
        button(&pane, "Dither")->click();
        REQUIRE(waitFor([&] { return fake.count("dither") == 1; }, 3000));
        CHECK(params(fake, "dither") == R"({"amount":7.5,"raOnly":true,"settle":{"pixels":0.8,"time":4,"timeout":90}})");
    }
    REQUIRE(waitFor([&] { return fake.clients() == 0; }, 3000));   // the pane gone: its connection with it
    {
        // PHD2 not running at the next start: said on the page, tried once
        fake.shutDown();
        GuidingPane pane;
        REQUIRE(waitFor([&] { return !pane.problem().isEmpty(); }, 8000));
        CHECK(pane.problem() == "PHD2 isn't running on " + fake.address() + ", or its server is off: in PHD2, Tools > Enable Server.");
        CHECK_FALSE(pane.connected());
        CHECK_FALSE(pane.phd2()->isConnecting());
        CHECK(activeTimers(pane) == 0);
        checkBox(&pane, "Connect at start")->setChecked(false);
    }
    CHECK_FALSE(QSettings().value("guiding/connectAtStart").toBool());
    {
        GuidingPane pane;
        pump(150);
        CHECK(pane.problem().isEmpty());   // nothing tried
        CHECK_FALSE(pane.phd2()->isConnecting());
    }
    QSettings().remove("guiding");
}

// Not part of the normal run ([.] hides it): the page while PHD2 guides, saved for the user guide.
//   SLOPCAP_DOCS_DIR=DIR slopcap-app-tests "[docs]"   writes DIR/guiding.png
TEST_CASE("docs: the Guiding page while PHD2 guides (screenshot)", "[.][docs]") {
    const QString out = qEnvironmentVariable("SLOPCAP_DOCS_DIR");
    if (out.isEmpty()) SKIP("set SLOPCAP_DOCS_DIR to where the screenshot goes");
    QSettings().remove("guiding");
    FakePhd2 fake;
    fake.profile = "C14 · 60 mm guide scope";
    fake.pixelScale = 3.21;
    fake.frameMs = 4;
    fake.snr = 41.7;
    // a star wandering a few tenths of a pixel: slow swings with quick ones on top
    fake.offsets.clear();
    for (int i = 0; i < 400; ++i)
        fake.offsets.emplace_back(0.22 * std::sin(i * 0.21) + 0.12 * std::sin(i * 1.9 + 1) + 0.05 * std::sin(i * 3.3),
                                  0.10 * std::sin(i * 0.09 + 2) + 0.09 * std::sin(i * 2.6) + 0.04 * std::sin(i * 4.1 + 0.5));
    GuidingPane pane;
    pane.resize(1290, 540);   // (the page's width in a window of the usual size)
    pane.show();
    pane.connectTo(fake.address());
    REQUIRE(waitFor([&] { return pane.fact("Equipment") == "Connected"; }, 5000));
    button(&pane, "Start guiding")->click();
    REQUIRE(waitFor([&] { return pane.phd2()->steps().size() >= 140; }, 20000));
    fake.setState("Paused");   // (its frames held: the picture is of one moment, as while it guides)
    pump(100);
    named<QLineEdit>(&pane, "PHD2 address")->setText("localhost:4400");
    CHECK(pane.grab().save(out + "/guiding.png"));
    QSettings().remove("guiding");
}
