// Plate solving in the window: the plate-solving stars downloaded from Options (a made-up sky in their file's form,
// from a file: URL), the main camera's picture of that sky solved on the Plate solve page, the mount synced where it
// points, the second camera's (mirrored, at another scale) solved too, and what is said without the stars or a camera.
#include "app/binocular_panel.hpp"
#include "app/plate_solve_pane.hpp"
#include "app/solve_catalogue.hpp"
#include "analysis/ephemeris.hpp"
#include "app_harness.hpp"
#include "mounts/sim_mount.hpp"
#include "sky_fixture.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QTest>
#include <QUrl>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

namespace {

constexpr double kPi = 3.14159265358979323846;

double arcsecBetween(const analysis::Vec3& a, const analysis::Vec3& b) { return analysis::angleBetween(a, b) * 180 / kPi * 3600; }

/// The Options page's part for the plate-solving stars: its state, and its buttons.
QWidget* solveBox(QWidget* options) {
    for (auto* l : options->findChildren<QLabel*>())
        if (l->accessibleName() == "Plate-solving stars") return l->parentWidget();
    return nullptr;
}

QPushButton* buttonIn(QWidget* w, const QString& text) {
    for (auto* b : w->findChildren<QPushButton*>())
        if (b->text() == text) return b;
    return nullptr;
}

}  // namespace

TEST_CASE("Plate solve: the stars downloaded, a camera's picture solved, the mount synced", "[app][platesolve]") {
    auto& m = Modals::get();
    m.clear();
    clearSettings();
    TempDir dir;
    // the "published" file: a made-up sky, with its own hash
    const QString published = dir.file("tycho2-cut.fits");
    writeCatalogueFits(published.toStdString(), madeUpSky(300'000, 21));
    QByteArray sha;
    {
        QFile f(published);
        REQUIRE(f.open(QIODevice::ReadOnly));
        sha = QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex();
    }
    auto& stars = SolveCatalogue::tycho2();
    stars.setFolder(dir.file("catalogues/tycho2"));
    stars.setSource({"tycho2-cut.fits", QUrl::fromLocalFile(published), sha});

    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    PlateSolvePane& pane = *p.plateSolve;

    // ---- without the stars: it says where to get them
    w.showPane("platesolve");
    CHECK(pane.status().contains("Options → Catalogues"));

    // ---- downloaded from Options: checked, the index made, in use
    w.showPane("options");
    QWidget* box = solveBox(p.rail->panes());
    REQUIRE(box);
    REQUIRE(buttonIn(box, "Download"));
    buttonIn(box, "Download")->click();
    REQUIRE(waitFor([&] { return stars.index() != nullptr; }, 60000));
    CHECK(stars.state().startsWith("In use: 300,000 stars"));
    CHECK(buttonIn(box, "Download again"));

    // ---- the main camera: a picture of the made-up sky, 20" a pixel, turned 30°
    const auto& ix = *stars.index();
    const double ra0 = 150, dec0 = 20;
    const auto truth = analysis::Wcs::make(analysis::unitVector(ra0, dec0), 320, 240, 20.0, 30.0, false);
    writeSkySer(dir.file("main.ser").toStdString(), ix, truth, 640, 480);
    w.connectCamera("sim-loop:" + dir.file("main.ser"));
    REQUIRE(p.cam);
    w.showPane("platesolve");
    pane.solve(PlateSolvePane::Main, false);
    REQUIRE(waitFor([&] { return !pane.busy(); }, 60000));
    auto s = pane.last().solution;
    INFO(pane.status().toStdString());
    REQUIRE(s.solved);
    CHECK(arcsecBetween(analysis::unitVector(s.raDeg, s.decDeg), analysis::unitVector(ra0, dec0)) < 10);
    CHECK(s.scale == Approx(20).epsilon(0.002));
    CHECK(std::abs(std::remainder(s.angle - 30, 360.0)) < 0.1);
    CHECK_FALSE(s.mirrored);
    CHECK(pane.status().startsWith("Solved: 10h 00m"));
    CHECK(pane.fact("Centre (J2000)").startsWith("10h 00m"));
    CHECK(pane.fact("Mount") == "—");   // no mount

    // ---- Solve and sync: a mount 4° off is told where it points (of date)
    auto sim = std::make_shared<mounts::SimMount>();
    double raDate = ra0 / 15, decDate = dec0;
    analysis::j2000ToDate(raDate, decDate, analysis::julianDate(std::chrono::system_clock::now()));
    sim->place(raDate + 0.2, decDate - 2);
    p.mount->setSpec("sim");
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sim); });
    REQUIRE(waitFor([&] { return p.mount->ready() && p.mount->hasCoords(); }, 5000));
    pane.solve(PlateSolvePane::Main, true);
    REQUIRE(waitFor([&] { return !pane.busy(); }, 60000));
    REQUIRE(pane.last().solution.solved);
    CHECK(pane.status().contains("the mount synced there"));
    CHECK(pane.fact("Mount").endsWith("° off"));   // where it was, before the sync
    REQUIRE(waitFor([&] { return std::abs(p.mount->ra() - raDate) < 0.001; }, 5000));
    CHECK(p.mount->dec() == Approx(decDate).margin(0.01));

    // ---- the second camera: mirrored, 12" a pixel; its scale remembered once solved
    const auto truth2 = analysis::Wcs::make(analysis::unitVector(ra0 + 1, dec0 + 0.5), 320, 240, 12.0, 200.0, true);
    writeSkySer(dir.file("second.ser").toStdString(), ix, truth2, 640, 480);
    w.connectSecondCamera("sim-loop:" + dir.file("second.ser"));
    REQUIRE(waitFor([&] { return p.bino->hasSecond(); }, 5000));
    pane.solve(PlateSolvePane::Second, false);
    REQUIRE(waitFor([&] { return !pane.busy(); }, 60000));
    s = pane.last().solution;
    REQUIRE(s.solved);
    CHECK(s.mirrored);
    CHECK(s.scale == Approx(12).epsilon(0.002));
    CHECK(std::abs(std::remainder(s.angle - 200, 360.0)) < 0.1);
    // the mount, synced on the main camera, points a degree from the second's middle (1° of RA and half of Dec away)
    INFO(pane.fact("Mount").toStdString());
    CHECK(pane.fact("Mount") == "1.06° off");
    CHECK(pane.camera() == PlateSolvePane::Second);

    // ---- no second camera: said, nothing tried
    w.connectSecondCamera("");
    pane.solve(PlateSolvePane::Second, false);
    CHECK_FALSE(pane.busy());
    CHECK(pane.status() == "The second camera isn't connected (Cameras)");

    // ---- the stars deleted: said where to get them again
    p.mount->close();
    stars.remove();
    CHECK_FALSE(stars.index());
    pane.solve(PlateSolvePane::Main, false);
    REQUIRE(waitFor([&] { return !pane.busy(); }, 5000));
    CHECK(pane.status().contains("download them in Options → Catalogues"));
    stars.setSource(SolveCatalogue::published());
    stars.setFolder({});
}

// The index made from the plate-solving stars is kept beside them and read back at the next start, not made again;
// one cut short is made again, one kept from another file is never read (and goes), and deleting the stars deletes it.
TEST_CASE("Plate-solving stars: the index made once, kept, and read back at the next start", "[app][platesolve]") {
    TempDir dir;
    auto& stars = SolveCatalogue::tycho2();
    stars.setFolder(dir.file("catalogues/tycho2"));
    REQUIRE(QDir().mkpath(stars.folder()));
    // a made-up sky as the "published" file, its hash, and a copy where a download would have put it
    auto install = [&](unsigned seed) {
        const QString published = dir.file(QString("published-%1.fits").arg(seed));
        writeCatalogueFits(published.toStdString(), madeUpSky(60'000, seed));
        QFile f(published);
        REQUIRE(f.open(QIODevice::ReadOnly));
        stars.setSource({"tycho2-cut.fits", QUrl::fromLocalFile(published), QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex()});
        QFile::remove(stars.file());
        REQUIRE(QFile::copy(published, stars.file()));
    };
    install(3u);

    // the first start: made, and kept
    REQUIRE(stars.prepareNow());
    INFO(stars.state().toStdString());
    CHECK(stars.state().contains("made in"));
    CHECK_FALSE(stars.state().contains("not kept"));
    REQUIRE(QFile::exists(stars.indexFile()));
    const auto made = stars.index();

    // the next start: read back, the same
    stars.forget();
    CHECK_FALSE(stars.index());
    REQUIRE(stars.prepareNow());
    CHECK(stars.state().contains("read in"));
    CHECK(stars.index()->stars() == made->stars());
    CHECK(stars.index()->quads() == made->quads());
    CHECK(stars.index()->bytes() == made->bytes());

    // cut short (a disk that filled up, say): made again, and kept whole
    {
        QFile f(stars.indexFile());
        REQUIRE(f.open(QIODevice::ReadWrite));
        REQUIRE(f.resize(f.size() / 2));
    }
    stars.forget();
    REQUIRE(stars.prepareNow());
    CHECK(stars.state().contains("made in"));
    stars.forget();
    REQUIRE(stars.prepareNow());
    CHECK(stars.state().contains("read in"));

    // another file (its hash another): its own index, the old one deleted
    const QString before = stars.indexFile();
    install(4u);
    CHECK(stars.indexFile() != before);
    stars.forget();
    REQUIRE(stars.prepareNow());
    CHECK(stars.state().contains("made in"));
    CHECK(QFile::exists(stars.indexFile()));
    CHECK_FALSE(QFile::exists(before));
    CHECK(QDir(stars.folder()).entryList({"solve-index-*"}, QDir::Files).size() == 1);

    // deleted from Options: the file and its index, and the folder with them
    stars.remove();
    CHECK_FALSE(QFile::exists(stars.indexFile()));
    CHECK_FALSE(QDir(stars.folder()).exists());
    stars.setSource(SolveCatalogue::published());
    stars.setFolder({});
}

// Narrow fields: the files a place and a field need (made-up ones, in astrometry.net's format, from file: URLs),
// downloaded through GaiaTiles, read, and a long-focus camera's picture (19' across, 1.2" a pixel) solved with them
// alone (no Tycho-2); then deleted from Options.
TEST_CASE("Narrow-field stars: downloaded for a place and a field, and a long-focus picture solved", "[app][platesolve][gaia]") {
    auto& m = Modals::get();
    m.clear();
    clearSettings();
    TempDir dir;
    auto& g = GaiaTiles::tiles();
    g.setFolder(dir.file("gaia"));
    const double ra0 = 299.9, dec0 = 22.7, field = 19.2;
    CHECK(GaiaTiles::scalesFor(field) == std::vector<int>{3, 4, 5});
    CHECK(GaiaTiles::scalesFor(12.7) == std::vector<int>{2, 3, 4});   // M27 at 3 m with 3.76 um pixels
    CHECK(GaiaTiles::scalesFor(40).empty() == false);
    CHECK(GaiaTiles::scalesFor(200).empty());                          // Tycho-2's
    const auto parts = GaiaTiles::partsAround(ra0, dec0, 3.0);
    CHECK(std::find(parts.begin(), parts.end(), 12) != parts.end());
    const QStringList need = g.missing(ra0, dec0, field);
    REQUIRE(need.size() == static_cast<int>(3 * parts.size()));
    CHECK(need.contains("index-5203-12.fits"));
    // the "published" files: each a made-up patch of sky around the place, at its quad size
    const auto patch = madeUpPatch(ra0, dec0, 1.0, 3000, 7);
    QDir().mkpath(dir.file("published"));
    for (const auto& name : need) {
        const int scale = name.mid(8, 2).toInt(), part = name.mid(11, 2).toInt();
        const double lo = 2.0 * std::pow(std::sqrt(2.0), scale);
        writeAstrometryIndex(dir.file("published/" + name).toStdString(), patch, ra0, dec0, 1.0, lo, lo * std::sqrt(2.0), part);
    }
    g.setSource([&](const QString& name) { return QUrl::fromLocalFile(dir.file("published/" + name)); });

    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    g.download(ra0, dec0, field);
    REQUIRE(waitFor([&] { return !g.busy() && g.files().size() == need.size() && g.ready(); }, 60000));
    CHECK(g.missing(ra0, dec0, field).isEmpty());
    CHECK(g.indexes().size() == static_cast<std::size_t>(need.size()));
    g.download(ra0, dec0, field);
    CHECK(g.state() == "Everything for that place and field is here already");

    // the main camera through a long-focus telescope: solved with the narrow-field files alone
    analysis::SolveIndexOptions how;
    how.smallestQuad = 600, how.bandCount = 1;
    const auto withMags = analysis::SolveIndex::build(patch.ra, patch.dec, patch.mag, how);
    writeSkySer(dir.file("sct.ser").toStdString(), withMags, analysis::Wcs::make(analysis::unitVector(ra0, dec0), 480, 360, 1.2, 160.0, false), 960, 720);
    w.connectCamera("sim-loop:" + dir.file("sct.ser"));
    REQUIRE(p.cam);
    PlateSolvePane& pane = *p.plateSolve;
    w.showPane("platesolve");
    pane.solve(PlateSolvePane::Main, false);
    REQUIRE(waitFor([&] { return !pane.busy(); }, 60000));
    INFO(pane.status().toStdString());
    const auto s = pane.last().solution;
    REQUIRE(s.solved);
    CHECK(s.scale == Approx(1.2).epsilon(0.003));
    CHECK(arcsecBetween(analysis::unitVector(s.raDeg, s.decDeg), analysis::unitVector(ra0, dec0)) < 2);
    CHECK(pane.fact("Field").startsWith("19.2 × 14.4′"));

    // deleted from Options: gone, and said
    w.showPane("options");
    QPushButton* del = nullptr;
    for (auto* b : p.rail->panes()->findChildren<QPushButton*>())
        if (b->text() == "Delete them") del = b;
    REQUIRE(del);
    REQUIRE(del->isEnabled());
    del->click();
    CHECK(g.files().isEmpty());
    CHECK(g.indexes().empty());
    g.setFolder({});
    g.setSource(&GaiaTiles::urlOf);
}
