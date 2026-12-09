// The star catalogue as an optional download (app/star_catalogue.hpp): the tables built from the publishers' files as
// tools/stars/make_stars.py built them (small made-up files of the same shape, each rule and each refusal), the
// download (from files on this computer, as file: addresses) with its checks, the files kept and loaded again, and the
// Options page's Catalogues section. With SLOPCAP_STAR_FILES naming a folder that holds the five real files, the real
// catalogue is built and held to SIMBAD's places and the U.S. Naval Observatory's altitudes, as before it was a
// download; without them that test is skipped.
//
// SIMBAD: https://simbad.harvard.edu/simbad/sim-id?Ident=NAME, asked on 2026-12-05: "Coordinates(ICRS,ep=J2000,eq=2000)"
// and "Flux V". USNO: the Astronomical Applications Department's celestial navigation data,
// https://aa.usno.navy.mil/api/celnav?date=DATE&time=TIME&coords=LAT,LON, asked on 2026-12-05: each navigational star's
// computed altitude (hc: no refraction) and azimuth (zn), in degrees. It allows for the stars' proper motions, which
// the catalogue does not have: the test says how much that is.
#include "analysis/ephemeris.hpp"
#include "analysis/stars.hpp"
#include "app/star_catalogue.hpp"
#include "app_harness.hpp"
#include "star_fixture.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>
#include <string>

using namespace slopcap;
using namespace slopcap::analysis;
using namespace slopcap::test;
using app::BuiltStars;
using app::CatalogueFile;
using app::StarCatalogueFiles;
using Catch::Approx;

namespace {

/// Five files of the publishers' shapes: six stars (one too faint, one too faint but on a line), names for two of
/// them in the IAU's list (one not in ASCII), designations of each kind, and Orion and Serpens' two halves.
QMap<QString, QByteArray> madeUpFiles() {
    QMap<QString, QByteArray> f;
    f["stars.8.json"] = R"({"type":"FeatureCollection","features":[
        {"type":"Feature","id":1,"properties":{"mag":0.5,"bv":"0.1"},"geometry":{"type":"Point","coordinates":[10.0,20.0]}},
        {"type":"Feature","id":2,"properties":{"mag":1.5,"bv":""},"geometry":{"type":"Point","coordinates":[-30.5,-10.25]}},
        {"type":"Feature","id":3,"properties":{"mag":7.2,"bv":1.0},"geometry":{"type":"Point","coordinates":[11.0,21.0]}},
        {"type":"Feature","id":4,"properties":{"mag":7.5,"bv":0.5},"geometry":{"type":"Point","coordinates":[50.0,50.0]}},
        {"type":"Feature","id":5,"properties":{"mag":3.0,"bv":0.3},"geometry":{"type":"Point","coordinates":[100.0,-60.0]}},
        {"type":"Feature","id":6,"properties":{"mag":4.0,"bv":0.2},"geometry":{"type":"Point","coordinates":[101.0,-61.0]}}]})";
    f["starnames.json"] = R"({"1":{"c":"Ori","bayer":"α","flam":"58"},"2":{"c":"Ori","bayer":"π3"},"3":{"c":"Ori","flam":"61"},
        "5":{"c":"Ser","var":"V0822"},"6":{"c":"Ser","bayer":"undefined3","flam":""}})";
    f["constellations.json"] = R"({"type":"FeatureCollection","features":[
        {"type":"Feature","id":"Ori","properties":{"name":"Orion","rank":"1"},"geometry":{"type":"Point","coordinates":[12.0,15.0]}},
        {"type":"Feature","id":"Ser","properties":{"name":"Serpens Caput","rank":2},"geometry":{"type":"Point","coordinates":[-60.0,-55.0]}},
        {"type":"Feature","id":"Ser","properties":{"name":"Serpens Cauda","rank":2},"geometry":{"type":"Point","coordinates":[105.0,-62.0]}}]})";
    f["constellations.lines.json"] = R"({"type":"FeatureCollection","features":[
        {"type":"Feature","id":"Ori","geometry":{"type":"MultiLineString","coordinates":[[[10.0,20.0],[11.0,21.0],[10.0,20.0]],[[10.0,20.0],[-30.5,-10.25]]]}},
        {"type":"Feature","id":"Ser","geometry":{"type":"MultiLineString","coordinates":[[[100.0,-60.0],[101.0,-61.0]]]}},
        {"type":"Feature","id":"Ser","geometry":{"type":"MultiLineString","coordinates":[[[101.0,-61.0],[100.0,-60.0],[-30.5,-10.25]]]}}]})";
    f["IAU-CSN.txt"] = "# The IAU Catalog of Star Names (made up for a test)\n"
                       "$ a header line\n"
                       "Alpha              alf Ori   _ Ori  58 _ 0.50 V 1 100 10.000100 20.000100 2016-06-30 note\n"
                       "Beta Two           bet Ori   _ Ori  _ _ 1.50 V 2 200 329.500000 -10.250000 2017-02-01\n"
                       "\xc3\x91" "ame              gam Ser   _ Ser  _ _ 3.00 V 5 300 100.000000 -60.000000 2018-08-10\n"
                       "Nothing            del Ser   _ Ser  _ _ 9.00 V _ 400 1.000000 1.000000 2019-09-12\n";
    return f;
}

QByteArray sha(const QByteArray& data) { return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(); }

const Star& star(const char* name) {
    const Star* s = findStar(name);
    REQUIRE(s);
    return *s;
}

/// The catalogue file's state line, as the Options page shows it.
QString shown(app::CataloguesBox& box) {
    auto* l = named<QLabel>(&box, "Star catalogue");
    REQUIRE(l);
    return l->text();
}

}  // namespace

TEST_CASE("star catalogue: the tables built from the publishers' files", "[app][stars]") {
    BuiltStars built = app::buildStars(madeUpFiles());
    REQUIRE(built.error.isEmpty());
    REQUIRE(built.catalogue);
    CHECK(built.summary == "5 stars, 2 named, 5 lines in 3 constellations");
    installStars(std::move(built.catalogue));
    const auto all = stars();
    // to magnitude 6.5, and the one fainter that a line ends on; the brightest first
    REQUIRE(all.size() == 5);
    std::vector<int> order;
    for (const auto& s : all) order.push_back(s.hip);
    CHECK(order == std::vector<int>{1, 2, 5, 6, 3});
    // places in hours and degrees (a negative longitude is an RA past 12 hours), magnitudes, colours
    CHECK(all[0].ra == Approx(10.0 / 15));
    CHECK(all[0].dec == Approx(20.0));
    CHECK(all[1].ra == Approx(329.5 / 15));
    CHECK(all[1].dec == Approx(-10.25));
    CHECK(all[0].colour == Approx(0.1f));   // (written as text)
    CHECK(all[1].colour == kNoColour);      // (none)
    CHECK(all[4].magnitude == Approx(7.2f));
    // the IAU's names, in ASCII and from a star with a number; the designations of each kind
    CHECK(all[0].name() == "Alpha");
    CHECK(all[1].name() == "Beta Two");
    CHECK(all[2].name().empty());   // (its name isn't ASCII)
    CHECK(all[0].designation() == "α Ori");
    CHECK(all[1].designation() == "π³ Ori");
    CHECK(all[4].designation() == "61 Ori");
    CHECK(all[2].designation() == "V822 Ser");
    CHECK(all[3].designation().empty());   // ("undefined3" is no letter)
    CHECK(all[3].label() == "HIP 6");
    CHECK(findStar("beta two") == &all[1]);
    // the figures in the lines' order: Serpens twice, each half with its own name and lines; a line drawn twice in one
    // figure is one line
    const auto figures = constellations();
    REQUIRE(figures.size() == 3);
    CHECK(std::string(figures[0].abbreviation) == "Ori");
    CHECK(std::string(figures[0].name) == "Orion");
    CHECK(figures[0].rank == 1);
    CHECK(figures[0].labelRa == Approx(12.0 / 15));
    CHECK(std::string(figures[1].name) == "Serpens Caput");
    CHECK(figures[1].labelRa == Approx(20.0));
    CHECK(std::string(figures[2].name) == "Serpens Cauda");
    CHECK(std::string(figures[2].abbreviation) == "Ser");
    auto pairs = [&](const Constellation& c) {
        std::vector<std::pair<int, int>> out;
        for (const auto& l : c.lines()) out.push_back({all[l.from].hip, all[l.to].hip});
        return out;
    };
    CHECK(pairs(figures[0]) == std::vector<std::pair<int, int>>{{1, 3}, {1, 2}});
    CHECK(pairs(figures[1]) == std::vector<std::pair<int, int>>{{5, 6}});
    CHECK(pairs(figures[2]) == std::vector<std::pair<int, int>>{{6, 5}, {5, 2}});
    installTestStars();
}

TEST_CASE("star catalogue: files that aren't right are refused, with why", "[app][stars]") {
    auto refused = [](QMap<QString, QByteArray> files) {
        BuiltStars b = app::buildStars(files);
        CHECK_FALSE(b.catalogue);
        return b.error;
    };
    auto files = madeUpFiles();
    files.remove("starnames.json");
    CHECK(refused(files) == "starnames.json is missing");
    files = madeUpFiles();
    files["stars.8.json"] = "{ not json";
    CHECK(refused(files).startsWith("stars.8.json isn't JSON"));
    files = madeUpFiles();
    files["constellations.lines.json"].replace("[11.0,21.0]", "[11.5,21.0]");
    CHECK(refused(files) == "a corner of Ori's lines, 11.5 21, is no star's place");
    files = madeUpFiles();
    files["IAU-CSN.txt"].replace("10.000100 20.000100", "10.200000 20.000100");
    CHECK(refused(files).startsWith("Alpha (HIP 1) is 0.188° from where the IAU's list has it"));
    files = madeUpFiles();
    files["constellations.json"].replace(R"({"type":"Feature","id":"Ori")", R"({"type":"Feature","id":"Lyr","properties":{"name":"Lyra","rank":2},"geometry":{"type":"Point","coordinates":[1.0,1.0]}},{"type":"Feature","id":"Ori")");
    CHECK(refused(files) == "Lyr has a name but no lines");
    files = madeUpFiles();
    files["IAU-CSN.txt"] += "Undated            eps Ori   _ Ori  _ _ 1.00 V 9 900 1.0 1.0\n";
    CHECK(refused(files).startsWith("a line of IAU-CSN.txt has no date"));
}

TEST_CASE("star catalogue: downloaded, checked, kept, loaded again, and removed; the Options page's section", "[app][stars]") {
    TempDir dir;
    const auto files = madeUpFiles();
    QDir().mkpath(dir.file("publisher"));
    QList<CatalogueFile> sources;
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        QFile f(dir.file("publisher/" + it.key()));
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(it.value());
        sources.push_back({it.key(), QUrl::fromLocalFile(f.fileName()), sha(it.value())});
    }
    auto& cat = StarCatalogueFiles::stars();
    cat.setSources(sources);
    cat.setFolder(dir.file("kept/stars"));
    cat.remove();
    REQUIRE(stars().empty());

    app::CataloguesBox box;
    box.show();
    auto* download = button(&box, "Download");
    REQUIRE(download);
    auto* remove = button(&box, "Delete");
    REQUIRE(remove);
    CHECK(shown(box) == "Not downloaded");
    CHECK_FALSE(remove->isEnabled());
    CHECK_FALSE(cat.downloaded());

    // downloaded: every file checked, then kept and in use
    download->click();
    REQUIRE(waitFor([&] { return !cat.busy(); }, 10000));
    CHECK(shown(box) == "In use: 5 stars, 2 named, 5 lines in 3 constellations");
    CHECK(stars().size() == 5);
    CHECK(cat.downloaded());
    for (const auto& s : sources) CHECK(QFile::exists(dir.file("kept/stars/" + s.name)));
    CHECK(download->text() == "Download again");
    CHECK(remove->isEnabled());

    // at the next start: built from the files kept
    installStars(nullptr);
    CHECK(cat.load());
    CHECK(stars().size() == 5);
    cat.loadInBackground();
    REQUIRE(waitFor([&] { return !cat.busy(); }, 10000));
    CHECK(shown(box).startsWith("In use: 5 stars"));
    // a kept file that has changed is not used
    {
        QFile f(dir.file("kept/stars/starnames.json"));
        REQUIRE(f.open(QIODevice::Append));
        f.write(" ");
    }
    CHECK_FALSE(cat.load());
    CHECK(shown(box) == "Can't be used: starnames.json isn't the published file. Download it again.");

    // a download whose file isn't the one known: refused, and the catalogue in use stays
    auto changed = sources;
    changed[2].sha256 = QByteArray(64, '0');
    cat.setSources(changed);
    download->click();
    REQUIRE(waitFor([&] { return !cat.busy(); }, 10000));
    CHECK(shown(box) == QString("Download failed: %1 isn't the file SlopCap knows (its publisher may have changed it). The catalogue in use stays.").arg(changed[2].name));
    CHECK(stars().size() == 5);
    // nor one that isn't there
    changed = sources;
    changed[0].url = QUrl::fromLocalFile(dir.file("publisher/gone.json"));
    cat.setSources(changed);
    download->click();
    REQUIRE(waitFor([&] { return !cat.busy(); }, 10000));
    CHECK(shown(box).startsWith("Download failed: " + changed[0].name + ": "));

    // removed: the files go, and the stars with them
    cat.setSources(sources);
    remove->click();
    CHECK(shown(box) == "Not downloaded");
    CHECK(stars().empty());
    CHECK_FALSE(cat.downloaded());
    CHECK_FALSE(QDir(dir.file("kept/stars")).exists());
    CHECK(download->text() == "Download");

    cat.setSources(StarCatalogueFiles::published());
    cat.setFolder({});
    installTestStars();
}

// ------------------------------------------------------------------------------------------------ the real catalogue

namespace {

constexpr double kMar2021 = 2459288.625, kOct2026 = 2461321.729166667, kJun2033 = 2463770.427083333;
const Site kGreenwich{51.4779, 0.0}, kSouth{-30.0, -70.0};

double hours(int h, int m, double s) { return h + m / 60.0 + s / 3600.0; }
double degrees(int sign, int d, int m, double s) { return sign * (d + m / 60.0 + s / 3600.0); }
double apart(double alt1, double az1, double alt2, double az2) { return separationDeg(az1 / 15, alt1, az2 / 15, alt2) * 3600; }

int indexOf(const char* name) { return static_cast<int>(&star(name) - stars().data()); }

bool joined(const Constellation& c, const char* a, const char* b) {
    const int i = indexOf(a), j = indexOf(b);
    const auto lines = c.lines();
    return std::any_of(lines.begin(), lines.end(), [&](const ConstellationLine& l) { return (l.from == i && l.to == j) || (l.from == j && l.to == i); });
}

const Constellation& constellation(const char* name) {
    for (const auto& c : constellations())
        if (std::string(c.name) == name) return c;
    FAIL("no constellation " << name);
    return constellations().front();
}

}  // namespace

TEST_CASE("star catalogue: the real one, from the publishers' files, where SIMBAD and the USNO have its stars", "[app][stars][real]") {
    const QString folder = qEnvironmentVariable("SLOPCAP_STAR_FILES");
    if (folder.isEmpty()) SKIP("SLOPCAP_STAR_FILES doesn't name a folder with the five files");
    QMap<QString, QByteArray> files;
    for (const auto& f : StarCatalogueFiles::published()) {
        QFile file(folder + "/" + f.name);
        REQUIRE(file.open(QIODevice::ReadOnly));
        files[f.name] = file.readAll();
        CHECK(sha(files[f.name]) == f.sha256);
    }
    BuiltStars built = app::buildStars(files);
    REQUIRE(built.error.isEmpty());
    CHECK(built.summary == "8,876 stars, 339 named, 743 lines in 89 constellations");
    installStars(std::move(built.catalogue));

    // whole: every star to magnitude 6.5, the brightest first, each on the sky
    const auto all = stars();
    CHECK(all.size() == 8876);
    std::set<int> numbers;
    int named = 0, designated = 0, coloured = 0, faint = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Star& s = all[i];
        CHECK(numbers.insert(s.hip).second);
        CHECK((s.ra >= 0 && s.ra < 24));
        CHECK((s.dec >= -90 && s.dec <= 90));
        if (i > 0) CHECK(s.magnitude >= all[i - 1].magnitude);
        faint += s.magnitude > 6.5f;
        coloured += s.colour != kNoColour;
        named += !s.name().empty();
        designated += !s.designation().empty();
    }
    CHECK(faint == 2);   // (the two a line ends on)
    CHECK(coloured == 8872);
    CHECK(named == 339);
    CHECK(designated == 3955);
    auto brighterThan = [&](float m) { return std::count_if(all.begin(), all.end(), [m](const Star& s) { return s.magnitude <= m; }); };
    CHECK(brighterThan(1.5f) == 23);

    // well-known stars where and as bright as SIMBAD has them
    struct Known {
        const char* name;
        const char* designation;
        int hip;
        double ra, dec;
        double v;
    };
    const Known known[] = {
        {"Sirius", "α CMa", 32349, hours(6, 45, 8.91728), degrees(-1, 16, 42, 58.0171), -1.46},
        {"Vega", "α Lyr", 91262, hours(18, 36, 56.33635), degrees(+1, 38, 47, 1.2802), 0.03},
        {"Polaris", "α UMi", 11767, hours(2, 31, 49.09456), degrees(+1, 89, 15, 50.7923), 2.02},
        {"Arcturus", "α Boo", 69673, hours(14, 15, 39.67207), degrees(+1, 19, 10, 56.6730), -0.05},
        {"Canopus", "α Car", 30438, hours(6, 23, 57.10988), degrees(-1, 52, 41, 44.3810), -0.74},
    };
    for (const auto& k : known) {
        INFO(k.name);
        const Star& s = star(k.name);
        CHECK(s.hip == k.hip);
        CHECK(s.designation() == k.designation);
        CHECK(separationDeg(s.ra, s.dec, k.ra, k.dec) * 3600 < 0.4);
        CHECK(s.magnitude == Approx(k.v).margin(k.hip == 30438 ? 0.13 : 0.06));
        CHECK(findStar(k.designation) == &s);
    }
    CHECK(all.front().name() == "Sirius");
    CHECK(star("rigil kentaurus").designation() == "α¹ Cen");
    CHECK(star("61 Cyg").name().empty());
    CHECK(star("π³ Ori").hip == 22449);

    // over a site's horizon where the U.S. Naval Observatory has them
    struct Row {
        const char* name;
        double jd;
        Site site;
        double altitude, azimuth;
        double within;   ///< arcseconds: half of one for a star that stands still, more for one that moves
    };
    const Row rows[] = {
        {"Rigel", kOct2026, kGreenwich, 27.817148, 202.972232, 0.5},
        {"Betelgeuse", kOct2026, kGreenwich, 45.135646, 194.429674, 3},
        {"Alnilam", kOct2026, kGreenwich, 35.831298, 198.578310, 0.5},
        {"Deneb", kOct2026, kGreenwich, 10.531183, 338.266231, 0.5},
        {"Polaris", kOct2026, kGreenwich, 51.858383, 359.198746, 3},
        {"Achernar", kOct2026, kSouth, 62.705501, 185.545130, 4},
        {"Acrux", kOct2026, kSouth, 4.929839, 170.103932, 3},
        {"Deneb", kMar2021, kGreenwich, 32.467288, 56.315460, 0.5},
        {"Hadar", kJun2033, kSouth, 50.692919, 151.864972, 3},
        {"Sirius", kOct2026, kGreenwich, 21.745541, 177.717258, 38},
        {"Rigil Kentaurus", kOct2026, kSouth, 1.388435, 185.309137, 102},
    };
    for (const auto& r : rows) {
        INFO(r.name << " at JD " << r.jd << " from latitude " << r.site.latitude);
        const Star& s = star(r.name);
        const Direction up = skyFrame(r.jd, r.site).starOverHorizon(directionOf(s.ra, s.dec));
        const double arcsec = apart(altitudeOf(up), azimuthOf(up), r.altitude, r.azimuth);
        CAPTURE(arcsec);
        CHECK(arcsec < r.within);
    }

    // the constellations' lines join real stars
    CHECK(constellations().size() == 89);
    int first = 0;
    for (const auto& c : constellations()) first += c.rank == 1;
    CHECK(first == 22);
    const auto& orion = constellation("Orion");
    CHECK(joined(orion, "Alnitak", "Alnilam"));
    CHECK_FALSE(joined(orion, "Betelgeuse", "Rigel"));
    CHECK(joined(constellation("Ursa Major"), "Dubhe", "Merak"));
    CHECK(joined(constellation("Crux"), "Acrux", "Gacrux"));
    CHECK(std::string(constellation("Serpens Cauda").abbreviation) == "Ser");
    installTestStars();
}
