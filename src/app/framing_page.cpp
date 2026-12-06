#include "app/framing_page.hpp"

#include "analysis/ephemeris.hpp"
#include "analysis/events.hpp"
#include "analysis/stars.hpp"
#include "app/framing_view.hpp"
#include "app/sky.hpp"
#include "app/theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTimer>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace slopcap::app {

using analysis::SkyOffset;

const QUrl FramingPage::kMoonMap("https://svs.gsfc.nasa.gov/vis/a000000/a004700/a004720/lroc_color_2k.jpg");
const QUrl FramingPage::kSunNow("https://sdo.gsfc.nasa.gov/assets/img/latest/latest_1024_HMIIC.jpg");

namespace {

const QStringList kTargets{"Moon", "Sun", "Mercury", "Venus", "Mars", "Jupiter", "Saturn", "Uranus", "Neptune"};
constexpr int kPicture = 800;   // the side of the pictures drawn for the Moon and the Sun

QString arcmin(double arcsec) {
    return std::abs(arcsec) >= 60 ? QString("%1′").arg(arcsec / 60, 0, 'f', std::abs(arcsec) >= 3600 ? 0 : 1) : QString("%1″").arg(arcsec, 0, 'f', 0);
}

/// Where the disc is on a picture of the Sun: its middle and radius, from the rows that cross it. A row counts by its
/// longest run brighter than the sky, so that a caption in a corner (SDO's pictures have one) is no part of the disc.
bool findDisc(const QImage& img, double& cx, double& cy, double& r) {
    if (img.isNull()) return false;
    const QImage g = img.convertToFormat(QImage::Format_Grayscale8);
    const int minRun = std::max(24, g.width() / 25);
    int top = -1, bottom = -1, left = g.width(), right = -1;
    for (int y = 0; y < g.height(); ++y) {
        const uchar* row = g.constScanLine(y);
        int bestFirst = -1, bestLength = 0;
        for (int x = 0; x < g.width();) {
            if (row[x] <= 40) {
                ++x;
                continue;
            }
            const int first = x;
            while (x < g.width() && row[x] > 40) ++x;
            if (x - first > bestLength) bestFirst = first, bestLength = x - first;
        }
        if (bestLength < minRun) continue;
        if (top < 0) top = y;
        bottom = y;
        left = std::min(left, bestFirst), right = std::max(right, bestFirst + bestLength - 1);
    }
    if (top < 0 || right - left < 20 || bottom - top < 20) return false;
    cx = (left + right + 1) / 2.0, cy = (top + bottom + 1) / 2.0;
    r = ((right - left + 1) + (bottom - top + 1)) / 4.0;
    return true;
}

}  // namespace

FramingPage::FramingPage(QWidget* parent) : QWidget(parent) {
    cacheDir_ = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/framing";
    net_ = new QNetworkAccessManager(this);
    fetch_ = [this](const QUrl& url, std::function<void(const QByteArray&, const QString&)> done) {
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "SlopCap");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(30000);
        QNetworkReply* reply = net_->get(request);
        connect(reply, &QNetworkReply::finished, this, [reply, done] {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) return done({}, reply->errorString());
            done(reply->readAll(), {});
        });
    };

    QSettings st;
    st.beginGroup("framing");
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(1);
    view_ = new FramingView;
    h->addWidget(view_, 1);
    auto* column = new QWidget;
    column->setObjectName("ground");
    column->setAttribute(Qt::WA_StyledBackground);
    column->setFixedWidth(330);
    auto* v = new QVBoxLayout(column);
    v->setContentsMargins(16, 16, 16, 16);
    v->setSpacing(10);
    h->addWidget(column);

    auto* none = new QFrame;
    none->setProperty("role", "note");
    {
        auto* nl = new QVBoxLayout(none);
        nl->setContentsMargins(12, 10, 12, 10);
        auto* text = theme::label("No site set: the Moon is drawn as from the Earth's centre, up to a degree from where you see it.", "muted");
        text->setWordWrap(true);
        nl->addWidget(text);
        auto* set = theme::button("Set the site");
        connect(set, &QPushButton::clicked, this, &FramingPage::siteRequested);
        nl->addWidget(set);
    }
    noSite_ = none;
    noSite_->hide();
    v->addWidget(noSite_);

    v->addWidget(theme::section("Target"));
    target_ = new QComboBox;
    target_->addItems(kTargets);
    target_->setAccessibleName("Framing target");
    v->addWidget(target_);
    online_ = new QCheckBox("Images from the internet");
    online_->setToolTip("The Moon's map from NASA, the Sun today from SDO, the sky from a survey (CDS). Off: what SlopCap has itself");
    online_->setChecked(st.value("online", true).toBool());
    v->addWidget(online_);
    source_ = theme::label("", "dim");
    source_->setWordWrap(true);
    source_->setAccessibleName("Framing source");
    v->addWidget(source_);
    again_ = theme::button("Load again");
    again_->setToolTip("Fetch the picture again (the Sun's is today's: it changes)");
    v->addWidget(again_);

    v->addWidget(theme::section("The camera's frame"));
    field_ = theme::label("", "mono");
    field_->setWordWrap(true);
    field_->setAccessibleName("Framing field");
    v->addWidget(field_);
    whole_ = new QCheckBox("Whole sensor");
    whole_->setToolTip("The sensor's whole field, not the frame being recorded");
    whole_->setChecked(st.value("whole", false).toBool());
    v->addWidget(whole_);
    auto* angleRow = new QHBoxLayout;
    angleRow->setSpacing(8);
    angleRow->addWidget(theme::label("Angle", "muted"));
    angle_ = new QDoubleSpinBox;
    angle_->setRange(0, 359.9);
    angle_->setDecimals(1);
    angle_->setWrapping(true);
    angle_->setSuffix("°");
    angle_->setKeyboardTracking(false);
    angle_->setAccessibleName("Camera angle");
    angle_->setToolTip("Where the top of the picture points on the sky: 0 north, 90 east");
    angle_->setValue(st.value("angle", 0.0).toDouble());
    angleRow->addWidget(angle_, 1);
    fromMount_ = theme::button("From the mount");
    fromMount_->setToolTip("The angle the picture moved at when the mount was pulsed east and north (learnt by Centre, Hold or Align)");
    angleRow->addWidget(fromMount_);
    v->addLayout(angleRow);
    tiles_ = new QCheckBox("Show the mosaic's tiles");
    tiles_->setToolTip("The tiles the Mosaic tab would take, for the Moon or the Sun");
    tiles_->setChecked(st.value("tiles", false).toBool());
    v->addWidget(tiles_);
    place_ = theme::label("", "muted");
    place_->setWordWrap(true);
    place_->setAccessibleName("Framing place");
    v->addWidget(place_);
    auto* frameButtons = new QHBoxLayout;
    frameButtons->setSpacing(6);
    centre_ = theme::button("On the target");
    centre_->setToolTip("The frame back on the target's centre");
    toMount_ = theme::button("Where the mount is");
    toMount_->setToolTip("The frame where the mount points now");
    frameButtons->addWidget(centre_, 1);
    frameButtons->addWidget(toMount_, 1);
    v->addLayout(frameButtons);
    goTo_ = theme::button("Go to the frame", "accent");
    goTo_->setToolTip("The mount to the frame's centre: the target's place now, plus the frame's offset from it");
    v->addWidget(goTo_);
    v->addStretch(1);
    credit_ = theme::label("", "dim");
    credit_->setWordWrap(true);
    credit_->setAccessibleName("Framing credit");
    v->addWidget(credit_);

    timer_ = new QTimer(this);
    timer_->setInterval(2000);
    connect(timer_, &QTimer::timeout, this, [this] {
        if (++ticks_ % 30 == 0) draw();   // (the phase, the planets' places: once a minute)
        drawFrame();
    });
    connect(target_, &QComboBox::currentIndexChanged, this, [this] {
        view_->setFrameCentre({});
        loadPicture(false);
    });
    connect(online_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("framing/online", on);
        loadPicture(false);
    });
    connect(again_, &QPushButton::clicked, this, [this] { loadPicture(true); });
    connect(whole_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("framing/whole", on);
        drawFrame();
    });
    connect(angle_, &QDoubleSpinBox::valueChanged, this, [this](double a) {
        QSettings().setValue("framing/angle", a);
        drawFrame();
    });
    connect(tiles_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("framing/tiles", on);
        drawFrame();
    });
    connect(fromMount_, &QPushButton::clicked, this, [this] {
        if (const auto a = ctx_.cameraAngle ? ctx_.cameraAngle() : std::nullopt) angle_->setValue(std::round(*a * 10) / 10);
    });
    connect(centre_, &QPushButton::clicked, this, [this] {
        view_->setFrameCentre({});
        showPlace();
    });
    connect(toMount_, &QPushButton::clicked, this, [this] {
        const auto a = anchor();
        const auto m = ctx_.mountPointing ? ctx_.mountPointing() : std::nullopt;
        if (!a || !m) return;
        if (const auto off = analysis::offsetOf(m->first, m->second, a->raDate, a->decDate)) {
            view_->setFrameCentre(*off);
            showPlace();
        }
    });
    connect(goTo_, &QPushButton::clicked, this, [this] {
        const auto a = anchor();
        const auto p = framePlace();
        if (!a || !p) return;
        emit goToRequested(view_->frameCentre().east == 0 && view_->frameCentre().north == 0 ? a->name : QString("the frame on %1").arg(a->name), p->first,
                           p->second, a->body ? a->name : QString());
    });
    connect(view_, &FramingView::frameMoved, this, &FramingPage::showPlace);
}

FramingPage::~FramingPage() = default;

void FramingPage::setContext(Context c) { ctx_ = std::move(c); }

void FramingPage::setFetcher(Fetch f) { fetch_ = std::move(f); }
void FramingPage::setCacheDir(const QString& dir) { cacheDir_ = dir; }

void FramingPage::setNow(std::optional<double> jdUtc) {
    fixedNow_ = jdUtc;
    if (isVisible()) refresh();
}

void FramingPage::setSkyPick(const QString& name, double raHours, double decDegrees) {
    if (name.isEmpty()) return;
    pickName_ = name, pickRa_ = raHours, pickDec_ = decDegrees;
    const QSignalBlocker block(target_);
    const QString current = target_->currentText();
    while (target_->count() > kTargets.size()) target_->removeItem(target_->count() - 1);
    if (!kTargets.contains(name)) {
        target_->insertSeparator(target_->count());
        target_->addItem(name);
    }
    target_->setCurrentText(current);
}

double FramingPage::now() const {
    return fixedNow_ ? *fixedNow_ : analysis::julianDate(std::chrono::system_clock::now());
}

QString FramingPage::target() const { return target_->currentText(); }

bool FramingPage::chooseTarget(const QString& name) {
    const int i = target_->findText(name, Qt::MatchFixedString);
    if (i < 0) return false;
    target_->setCurrentIndex(i);
    return true;
}

QString FramingPage::source() const { return source_->text(); }
QString FramingPage::frameText() const { return field_->text(); }
QString FramingPage::placeText() const { return place_->text(); }
SkyOffset FramingPage::frameOffset() const { return view_->frameCentre(); }

void FramingPage::setFrameOffset(const SkyOffset& at) {
    view_->setFrameCentre(at);
    showPlace();
}

std::optional<FramingPage::Anchor> FramingPage::anchor() const {
    Anchor a;
    a.name = target();
    const double jd = now();
    if (const auto b = analysis::bodyFromName(a.name.toStdString())) {
        std::optional<analysis::Site> site;
        if (const auto s = ctx_.site ? ctx_.site() : std::nullopt) site = analysis::Site{s->first, s->second};
        const auto st = analysis::bodyState(*b, jd, site);
        a.body = true;
        a.raDate = st.ra, a.decDate = st.dec, a.raJ2000 = st.raJ2000, a.decJ2000 = st.decJ2000, a.diameter = st.diameterArcsec;
        return a;
    }
    if (a.name == pickName_ && !pickName_.isEmpty()) {
        a.raDate = pickRa_, a.decDate = pickDec_;
        a.raJ2000 = pickRa_, a.decJ2000 = pickDec_;
        analysis::dateToJ2000(a.raJ2000, a.decJ2000, jd);
        return a;
    }
    return std::nullopt;
}

std::optional<std::pair<double, double>> FramingPage::framePlace() const {
    const auto a = anchor();
    if (!a) return std::nullopt;
    double ra = 0, dec = 0;
    analysis::placeAt(view_->frameCentre(), a->raDate, a->decDate, ra, dec);
    return std::make_pair(ra, dec);
}

void FramingPage::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    // the first time: the window's target, where it is one of the page's
    if (!adopted_ && ctx_.target) {
        adopted_ = true;
        const QString t = ctx_.target().trimmed();
        for (int i = 0; i < kTargets.size(); ++i)
            if (kTargets[i].compare(t, Qt::CaseInsensitive) == 0) {
                const QSignalBlocker block(target_);
                target_->setCurrentIndex(i);
            }
    }
    // the picture after the page is on the screen: drawing the Moon takes a moment, and the rail and the page should
    // show at once (from the last picture, if there is one)
    QTimer::singleShot(20, this, [this] {
        if (isVisible()) refresh();
    });
    timer_->start();
}

void FramingPage::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    timer_->stop();
}

void FramingPage::refresh() {
    loadPicture(false);
}

QUrl FramingPage::skyUrl(const Anchor& a, double fovDeg) const {
    QUrl url("https://alasky.cds.unistra.fr/hips-image-services/hips2fits");
    QUrlQuery q;
    q.addQueryItem("hips", "CDS/P/DSS2/color");
    q.addQueryItem("width", "1000");
    q.addQueryItem("height", "1000");
    q.addQueryItem("fov", QString::number(fovDeg, 'f', 4));
    q.addQueryItem("projection", "TAN");
    q.addQueryItem("coordsys", "icrs");
    q.addQueryItem("ra", QString::number(a.raJ2000 * 15, 'f', 5));
    q.addQueryItem("dec", QString::number(a.decJ2000, 'f', 5));
    q.addQueryItem("format", "jpg");
    url.setQuery(q);
    return url;
}

void FramingPage::get(const QUrl& url, const QString& file, int maxAgeSeconds, bool again, std::function<void(const QImage&, const QString&)> done) {
    const QString path = cacheDir_ + "/" + file;
    const QFileInfo cached(path);
    QImage kept;
    if (cached.exists()) kept.load(path);
    const bool fresh = !kept.isNull() && (maxAgeSeconds < 0 || cached.lastModified().secsTo(QDateTime::currentDateTime()) < maxAgeSeconds);
    if (fresh && !again) return done(kept, {});
    if (!online_->isChecked()) return done(kept, kept.isNull() ? QString("images from the internet are off") : QString());
    busy_ = true;
    requested_ << url;
    source_->setText(QString("Fetching %1 …").arg(url.host()));
    QPointer<FramingPage> self(this);
    fetch_(url, [self, path, kept, done](const QByteArray& bytes, const QString& error) {
        if (!self) return;
        self->busy_ = false;
        if (!error.isEmpty()) return done(kept, error);
        QImage img;
        if (!img.loadFromData(bytes)) return done(kept, "what came back is no picture");
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(bytes);
        done(img, {});
    });
}

void FramingPage::loadPicture(bool again) {
    const auto a = anchor();
    if (!a) {
        view_->setPicture({}, {}, 1, "Pick a target");
        return;
    }
    const int drawsBefore = draws_;
    if (a->name == "Moon") {
        view_->fit(a->diameter * 1.3);
        if (moonMap_.isNull() || again)
            get(kMoonMap, "moon-lroc-color-2k.jpg", -1, again, [this](const QImage& img, const QString& error) {
                if (!img.isNull()) moonMap_ = img.convertToFormat(QImage::Format_RGB32);   // (once: it is read pixel by pixel)
                sourceText_ = error;
                draw();
            });
    } else if (a->name == "Sun") {
        view_->fit(a->diameter * 1.3);
        // today's picture is kept for an hour: within it, the one in memory
        const bool fresh = !sunPicture_.isNull() && sunFetched_.isValid() && sunFetched_.secsTo(QDateTime::currentDateTimeUtc()) < 3600;
        if (!fresh || again)
            get(kSunNow, "sun-hmi-1024.jpg", 3600, again, [this](const QImage& img, const QString& error) {
                if (!img.isNull()) {
                    sunPicture_ = img.convertToFormat(QImage::Format_RGB32);
                    sunDisc_ = std::nullopt;
                    double cx = 0, cy = 0, r = 0;
                    if (findDisc(sunPicture_, cx, cy, r)) sunDisc_ = std::array<double, 3>{cx, cy, r};
                }
                sunFetched_ = QFileInfo(cacheDir_ + "/sun-hmi-1024.jpg").lastModified().toUTC();
                sourceText_ = error;
                draw();
            });
    } else {
        // the sky around it: wide enough to find it by, and the frame several times over
        const auto field = ctx_.field ? ctx_.field(whole_->isChecked()) : std::nullopt;
        const double frame = field ? std::max(field->first, field->second) : 0;
        const double fov = std::clamp(std::max(frame * 5 / 3600, 0.4), 0.4, 3.0);
        const QString key = QString("%1 %2 %3").arg(a->raJ2000 * 15, 0, 'f', 2).arg(a->decJ2000, 0, 'f', 2).arg(fov, 0, 'f', 2);
        view_->fit(fov * 3600);
        if (key != skyKey_ || skyPicture_.isNull() || again) {
            const QUrl url = skyUrl(*a, fov);
            const QString file = "sky-" + QString::fromLatin1(QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha1).toHex().left(16)) + ".jpg";
            const double ra = a->raJ2000, dec = a->decJ2000;
            get(url, file, -1, again, [this, key, fov, ra, dec](const QImage& img, const QString& error) {
                skyPicture_ = img;
                skyKey_ = key, skyFov_ = fov;
                skyPicture_.setText("ra", QString::number(ra, 'f', 8));
                skyPicture_.setText("dec", QString::number(dec, 'f', 8));
                sourceText_ = error;
                draw();
            });
        }
    }
    if (draws_ == drawsBefore) draw();   // (once: a picture already at hand has been drawn by its callback)
}

void FramingPage::draw() {
    ++draws_;
    const auto a = anchor();
    const auto site = ctx_.site ? ctx_.site() : std::nullopt;
    noSite_->setVisible(!site && target() == "Moon");
    if (!a) return;
    const double jd = now();
    std::optional<analysis::Site> where;
    if (site) where = analysis::Site{site->first, site->second};
    std::vector<FramingView::Marker> markers;
    QString source, credit;
    const QString why = sourceText_.isEmpty() ? QString() : QString(" (%1)").arg(sourceText_);
    // the Moon and the Sun are drawn again only when what they look like may have changed: another body, minute, site
    // or picture (a page shown again within the minute shows what it drew)
    const QString pictureKey = QString("%1|%2|%3|%4|%5|%6")
                                   .arg(a->name)
                                   .arg(static_cast<qint64>(std::floor(jd * 1440)))
                                   .arg(site ? QString("%1,%2").arg(site->first).arg(site->second) : QString())
                                   .arg(moonMap_.cacheKey())
                                   .arg(sunPicture_.cacheKey())
                                   .arg(sourceText_);
    if ((a->name == "Moon" || a->name == "Sun") && pictureKey == pictureKey_) {
        if (!busy_) source_->setText(pictureSource_);
        credit_->setText(pictureCredit_);
        view_->setMarkers({});
        drawFrame();
        return;
    }
    if (a->name == "Moon" || a->name == "Sun") {
        const auto st = analysis::bodyState(*analysis::bodyFromName(a->name.toStdString()), jd, where);
        const double span = st.diameterArcsec * 1.3, per = span / kPicture;
        QImage img(kPicture, kPicture, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        if (a->name == "Moon") {
            const analysis::MoonView m{st.diameterArcsec, st.poleAngleDeg, st.librationLongitudeDeg.value_or(0), st.librationLatitudeDeg.value_or(0),
                                       st.colongitudeDeg.value_or(90)};
            const QImage& map = moonMap_;
            for (int y = 0; y < kPicture; ++y) {
                auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
                for (int x = 0; x < kPicture; ++x) {
                    const SkyOffset off{-(x + 0.5 - kPicture / 2.0) * per, -(y + 0.5 - kPicture / 2.0) * per};
                    const auto p = analysis::moonPointAt(off, m);
                    if (!p) continue;
                    QRgb c = qRgb(150, 150, 150);
                    if (!map.isNull()) {
                        const int mx = std::clamp(static_cast<int>((p->longitudeDeg + 180) / 360 * map.width()), 0, map.width() - 1);
                        const int my = std::clamp(static_cast<int>((90 - p->latitudeDeg) / 180 * map.height()), 0, map.height() - 1);
                        c = reinterpret_cast<const QRgb*>(map.constScanLine(my))[mx];
                    }
                    // day, a soft terminator, and the night side dim but there (to frame what will be lit later)
                    const double light = std::clamp((p->sunCos + 0.03) / 0.08, 0.0, 1.0) * 0.88 + 0.12;
                    row[x] = qRgb(static_cast<int>(qRed(c) * light), static_cast<int>(qGreen(c) * light), static_cast<int>(qBlue(c) * light));
                }
            }
            source = moonMap_.isNull() ? QString("The Moon as a disc, lit to its phase: its map isn't here%1.").arg(why.isEmpty() ? QString(" yet") : why)
                                       : QString("The Moon tonight: NASA's map of its surface from the LRO camera, turned to its pole's angle, "
                                                 "librated and lit as it is now.");
            credit = moonMap_.isNull() ? QString() : QString("Moon map: NASA's Scientific Visualization Studio, CGI Moon Kit (LRO).");
        } else {
            const bool picture = !sunPicture_.isNull() && sunDisc_.has_value();
            const double cx = picture ? (*sunDisc_)[0] : 0, cy = picture ? (*sunDisc_)[1] : 0, r = picture ? (*sunDisc_)[2] : 0;
            const QImage& sun = sunPicture_;
            for (int y = 0; y < kPicture; ++y) {
                auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
                for (int x = 0; x < kPicture; ++x) {
                    const SkyOffset off{-(x + 0.5 - kPicture / 2.0) * per, -(y + 0.5 - kPicture / 2.0) * per};
                    const SkyOffset q = analysis::sunPictureAt(off, st.diameterArcsec, st.poleAngleDeg);
                    const double rr = q.east * q.east + q.north * q.north;
                    if (rr > 1) continue;
                    if (picture) {
                        const double rr2 = r - 1.5;   // (inside the rim: its pixels are part sky)
                        const int sx = std::clamp(static_cast<int>(cx + q.east * rr2), 0, sun.width() - 1);
                        const int sy = std::clamp(static_cast<int>(cy - q.north * rr2), 0, sun.height() - 1);
                        row[x] = reinterpret_cast<const QRgb*>(sun.constScanLine(sy))[sx];
                    } else {   // a disc, darker to the limb
                        const double mu = std::sqrt(1 - rr), l = 0.4 + 0.6 * mu;
                        row[x] = qRgb(static_cast<int>(255 * l), static_cast<int>(190 * l), static_cast<int>(90 * l));
                    }
                }
            }
            source = picture ? QString("The Sun today: the Solar Dynamics Observatory's picture (HMI), fetched %1 UT, turned to the solar pole's angle.")
                                   .arg(sunFetched_.toString("d MMM HH:mm"))
                             : QString("The Sun as a disc: today's picture isn't here%1.").arg(why.isEmpty() ? QString(" yet") : why);
            credit = picture ? QString("Sun: courtesy of NASA/SDO and the AIA, EVE, and HMI science teams.") : QString();
        }
        view_->setPicture(img, {}, per);
        pictureKey_ = pictureKey, pictureSource_ = source, pictureCredit_ = credit;
    } else {
        pictureKey_.clear();
        // the sky: the survey's picture where there is one, else the catalogue's stars; the planets on it as they are now
        const double fov = skyFov_ > 0 ? skyFov_ : 1.0;
        const double half = fov * 3600 / 2 * 1.42;
        auto at = [&](double raJ2000, double decJ2000) { return analysis::offsetOf(raJ2000, decJ2000, a->raJ2000, a->decJ2000); };
        const bool picture = !skyPicture_.isNull();
        if (picture) {
            const auto centre = at(skyPicture_.text("ra").toDouble(), skyPicture_.text("dec").toDouble());
            view_->setPicture(skyPicture_, centre.value_or(SkyOffset{}), fov * 3600 / std::max(skyPicture_.width(), skyPicture_.height()));
        } else {
            view_->setPicture({}, {}, 1, {});
        }
        for (const auto& s : analysis::stars()) {
            const bool named = !s.name().empty();
            if (picture && !named) continue;   // (the survey has the stars: only the names)
            if (!picture && s.magnitude > 8) continue;
            const auto o = at(s.ra, s.dec);
            if (!o || std::abs(o->east) > half || std::abs(o->north) > half) continue;
            const int grey = std::clamp(static_cast<int>(255 - (s.magnitude + 1) * 20), 70, 255);
            markers.push_back({named ? QString::fromStdString(std::string(s.name())) : QString(), *o, 0, QColor(grey, grey, grey)});
        }
        for (const auto b : analysis::kAllBodies) {
            if (b == analysis::Body::Sun || b == analysis::Body::Moon) continue;
            const auto st = analysis::bodyState(b, jd, where);
            const auto o = at(st.raJ2000, st.decJ2000);
            if (!o || std::abs(o->east) > half || std::abs(o->north) > half) continue;
            markers.push_back({analysis::bodyName(b), *o, st.diameterArcsec / 2, theme::kAccent});
            if (b == analysis::Body::Jupiter)
                for (const auto& m : analysis::jupiterMoons(jd))
                    if (m.aspect == analysis::MoonAspect::Clear || m.aspect == analysis::MoonAspect::Transit)
                        markers.push_back({analysis::moonName(m.moon), {o->east + m.place.eastArcsec, o->north + m.place.northArcsec}, 0, QColor(0xf0, 0xe6, 0xc8)});
        }
        source = picture ? QString("The sky here: the DSS2 survey in colour, %1° across, from the CDS's hips2fits service; the planets drawn where they "
                                   "are now (the survey's plates are decades old).")
                               .arg(fov, 0, 'f', 1)
                         : QString("The sky here from the star catalogue%1.").arg(why.isEmpty() ? QString(" (no survey picture yet)") : why);
        credit = picture ? QString("Sky: DSS2 colour via hips2fits, a service provided by CDS, Strasbourg.") : QString();
        if (!picture && markers.empty()) view_->setPicture({}, {}, 1, "Nothing bright here");
    }
    view_->setMarkers(markers);
    if (!busy_) source_->setText(source);
    credit_->setText(credit);
    drawFrame();
}

void FramingPage::drawFrame() {
    const auto a = anchor();
    const auto field = ctx_.field ? ctx_.field(whole_->isChecked()) : std::nullopt;
    if (field) {
        frame_ = {field->first, field->second, angle_->value()};
        field_->setText(QString("%1 × %2 at %3°").arg(arcmin(field->first), arcmin(field->second)).arg(angle_->value(), 0, 'f', 1));
    } else {
        frame_ = {};
        field_->setText("No frame: give the focal length in Options and connect the camera (its pixel size and frame).");
    }
    view_->setFrame(frame_);
    std::optional<SkyOffset> mount;
    const auto pointing = ctx_.mountPointing ? ctx_.mountPointing() : std::nullopt;
    if (a && pointing) mount = analysis::offsetOf(pointing->first, pointing->second, a->raDate, a->decDate);
    view_->setMount(mount);
    std::vector<std::array<SkyOffset, 4>> tiles;
    const bool disc = a && (a->name == "Moon" || a->name == "Sun");
    tiles_->setEnabled(disc);
    if (disc && tiles_->isChecked() && ctx_.mosaicPlan) {
        const double t = std::fmod(angle_->value(), 180);
        const bool turned = t > 45 && t < 135;
        const QJsonObject plan = ctx_.mosaicPlan(a->name, turned);
        if (plan["ok"].toBool()) {
            const analysis::FrameGeometry tile{plan["fieldWidth"].toDouble(), plan["fieldHeight"].toDouble(), 0};
            for (const auto& v : plan["tiles"].toArray())
                tiles.push_back(analysis::frameCorners(tile, {v.toArray()[0].toDouble(), v.toArray()[1].toDouble()}));
        }
    }
    view_->setTiles(tiles);
    fromMount_->setEnabled(ctx_.cameraAngle && ctx_.cameraAngle().has_value());
    toMount_->setEnabled(a && pointing.has_value());
    const bool ready = ctx_.mountReady && ctx_.mountReady();
    goTo_->setEnabled(a && ready);
    goTo_->setToolTip(ready ? QString("The mount to the frame's centre: the target's place now, plus the frame's offset from it")
                            : QString("Connect the mount first (Mount, in the rail)"));
    showPlace();
}

void FramingPage::showPlace() {
    const auto a = anchor();
    const auto p = framePlace();
    if (!a || !p) return place_->setText({});
    const SkyOffset o = view_->frameCentre();
    const QString offset = std::hypot(o.east, o.north) < 1
                               ? QString("On the centre of %1").arg(a->name)
                               : QString("%1 %2, %3 %4 of %5's centre")
                                     .arg(arcmin(std::abs(o.east)), o.east >= 0 ? "east" : "west", arcmin(std::abs(o.north)), o.north >= 0 ? "north" : "south", a->name);
    place_->setText(QString("%1\nRA %2 · Dec %3 (of date)").arg(offset, sky::raText(p->first), sky::decText(p->second)));
}

}  // namespace slopcap::app
