// Both cameras on one mount, as a guide scope rides on an SCT: the main camera (a recording of a made-up sky's narrow
// field, 10" a pixel) and the second (the fake ZWO camera, drawing that sky live at 30" a pixel where a simulated mount
// points, its axis 0.9° off the main one's). The mount's coordinates are off by most of a degree, as an unaligned
// mount's are. Solve both learns where the main camera's middle is on the second camera's picture; Centre then sends
// the mount to M27, solves the second camera, works out where the main camera points, syncs and goes again, until
// the main camera is on M27; Solve and sync with the second camera syncs where the main camera points.
#include "analysis/ephemeris.hpp"
#include "app/binocular_panel.hpp"
#include "app/plate_solve_pane.hpp"
#include "app/solve_catalogue.hpp"
#include "app_harness.hpp"
#include "devices/mount.hpp"
#include "fakes/fake_sdk.hpp"
#include "mounts/sim_mount.hpp"
#include "sky_fixture.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

#ifdef SLOPCAP_FAKE_ASI

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180;

double jdNow() { return analysis::julianDate(std::chrono::system_clock::now()); }

/// Where the telescope really points: the mount's coordinates (of date) and what they are off by.
struct NavSky {
    std::shared_ptr<mounts::SimMount> mount = std::make_shared<mounts::SimMount>();
    std::atomic<double> dRa{0}, dDec{0};   // hours, degrees: true less reported
    const analysis::SolveIndex* index = nullptr;
    std::atomic<unsigned> seed{1};

    analysis::Vec3 mainTrue() const {
        const auto s = mount->state();
        double ra = s.ra + dRa, dec = s.dec + dDec;
        analysis::dateToJ2000(ra, dec, jdNow());
        return analysis::unitVector(ra * 15, dec);
    }
    /// the guide scope's axis: 0.7° east and 0.55° north of the main one's
    analysis::Wcs guide() const {
        return analysis::Wcs::make(analysis::deproject(mainTrue(), 0.7 * kDeg, 0.55 * kDeg), 320, 240, 30.0, 40.0, false);
    }
    void draw() {
        fake::setAsiDraw([this](uint8_t* px, int w, int h, int bps, int) {
            const auto pic = renderSky(*index, guide(), w, h, seed++);
            for (std::size_t i = 0; i < pic.pixels.size(); ++i) {
                const float v = std::clamp(pic.pixels[i], 0.0f, 65535.0f);
                if (bps == 2) {
                    const auto s = static_cast<uint16_t>(v);
                    px[2 * i] = static_cast<uint8_t>(s & 0xff), px[2 * i + 1] = static_cast<uint8_t>(s >> 8);
                } else {
                    px[i] = static_cast<uint8_t>(std::min(255.0f, v / 256));
                }
            }
        });
    }
};

/// The simulated mount, whose sync leaves where the telescope really points alone (only its coordinates change).
class SkyDriver : public mounts::SimDriver {
public:
    SkyDriver(std::shared_ptr<mounts::SimMount> m, NavSky& sky) : SimDriver(m), m_(std::move(m)), sky_(sky) {}
    void sync(double ra, double dec) override {
        const auto s = m_->state();
        sky_.dRa = sky_.dRa + (s.ra - ra);
        sky_.dDec = sky_.dDec + (s.dec - dec);
        SimDriver::sync(ra, dec);
    }

private:
    std::shared_ptr<mounts::SimMount> m_;
    NavSky& sky_;
};

double arcmin(const analysis::Vec3& a, const analysis::Vec3& b) { return analysis::angleBetween(a, b) / kDeg * 60; }

}  // namespace

TEST_CASE("Both cameras: the offset learnt, and M27 centred through the second camera", "[app][platesolve][navigate]") {
    if (!useFakeAsi(640, 480)) SKIP("no fake ZWO SDK in this build");
    auto& m = Modals::get();
    m.clear();
    clearSettings();
    TempDir dir;
    // the plate-solving stars: a made-up sky, from a file: URL
    const QString published = dir.file("tycho2-cut.fits");
    writeCatalogueFits(published.toStdString(), madeUpSky(600'000, 33));
    QByteArray sha;
    {
        QFile f(published);
        REQUIRE(f.open(QIODevice::ReadOnly));
        sha = QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex();
    }
    auto& stars = SolveCatalogue::tycho2();
    stars.setFolder(dir.file("catalogues/tycho2"));
    stars.setSource({"tycho2-cut.fits", QUrl::fromLocalFile(published), sha});
    stars.download();
    REQUIRE(waitFor([&] { return stars.index() != nullptr; }, 60000));

    NavSky sky;
    sky.index = stars.index().get();
    // where the main telescope really is at first: 1.5° west and a degree north of M27; its coordinates 0.05 h and
    // 0.4° off that
    const auto* m27 = analysis::findDeepSky("M27");
    REQUIRE(m27);
    const analysis::Vec3 target = analysis::unitVector(m27->ra * 15, m27->dec);
    const analysis::Vec3 p0 = analysis::deproject(target, -1.5 * kDeg, 1.0 * kDeg);
    double ra0 = 0, dec0 = 0;
    analysis::raDecDegrees(p0, ra0, dec0);
    ra0 /= 15;
    analysis::j2000ToDate(ra0, dec0, jdNow());
    sky.dRa = 0.05, sky.dDec = -0.4;
    sky.mount->place(ra0 - 0.05, dec0 + 0.4);
    REQUIRE(arcmin(sky.mainTrue(), p0) < 0.1);
    sky.draw();
    writeSkySer(dir.file("main.ser").toStdString(), *sky.index, analysis::Wcs::make(p0, 320, 240, 10.0, 37.0, false), 640, 480);

    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    PlateSolvePane& pane = *p.plateSolve;
    w.connectCamera("sim-loop:" + dir.file("main.ser"));
    REQUIRE(p.cam);
    w.connectSecondCamera("asi");
    REQUIRE(waitFor([&] { return p.bino->hasSecond(); }, 5000));
    p.mount->setSpec("sim");
    p.mount->openWith([&] { return std::make_unique<SkyDriver>(sky.mount, sky); });
    REQUIRE(waitFor([&] { return p.mount->ready() && p.mount->hasCoords(); }, 5000));
    w.showPane("platesolve");

    // ---- Centre before the offset is known, and a name it doesn't know: said
    pane.centre("Nowhere In Particular");
    CHECK(pane.navigation().contains("isn't a target SlopCap knows"));
    CHECK_FALSE(CameraOffset::saved());

    // ---- Solve both: the offset
    pane.solveBoth();
    REQUIRE(waitFor([&] { return !pane.busy(); }, 60000));
    INFO(pane.navigation().toStdString() << " / " << pane.status().toStdString());
    const auto o = CameraOffset::saved();
    REQUIRE(o);
    double ex = 0, ey = 0;
    REQUIRE(sky.guide().pixel(p0, ex, ey));
    CHECK(o->x == Approx(ex).margin(1.0));
    CHECK(o->y == Approx(ey).margin(1.0));
    CHECK(std::abs(std::remainder(o->angle - (37.0 - 40.0), 360.0)) < 0.2);
    CHECK(o->secondScale == Approx(30).epsilon(0.002));
    CHECK(pane.navigation().startsWith("Learnt"));

    // ---- Centre on M27 through the second camera: synced and sent again until the main camera is on it
    pane.setTolerance(0.5);
    QSignalSpy centred(&pane, &PlateSolvePane::centred);
    pane.centre("M27");
    REQUIRE(waitFor([&] { return centred.count() == 1; }, 120000));
    INFO(pane.navigation().toStdString());
    CHECK(centred.at(0).at(0).toBool());
    CHECK(pane.navigation().startsWith("Centred on M27"));
    pump(500);
    const double off = arcmin(sky.mainTrue(), target);
    INFO("the main camera really is " << off << "' from M27");
    CHECK(off < 0.6);
    CHECK(std::abs(sky.dRa) < 0.002);   // the mount's coordinates now agree with where the main telescope points
    CHECK(std::abs(sky.dDec) < 0.02);

    // ---- Solve and sync with the second camera: the mount synced where the main camera points (no change now)
    pane.solve(PlateSolvePane::Second, true);
    REQUIRE(waitFor([&] { return !pane.busy(); }, 60000));
    CHECK(pane.status().contains("the mount synced where the main camera points"));
    CHECK(pane.fact("Main camera at").startsWith("19h 59m"));
    CHECK(std::abs(sky.dRa) < 0.002);

    p.mount->close();
    w.connectSecondCamera("");
    fake::setAsiDraw({});
    stars.remove();
    stars.setSource(SolveCatalogue::published());
    stars.setFolder({});
    CameraOffset::forget();
}

#endif
