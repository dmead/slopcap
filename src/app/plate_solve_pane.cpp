#include "app/plate_solve_pane.hpp"

#include "analysis/deepsky.hpp"
#include "analysis/ephemeris.hpp"
#include "analysis/stars.hpp"
#include "app/cameras_page.hpp"
#include "app/sky.hpp"
#include "app/solve_catalogue.hpp"
#include "app/theme.hpp"
#include "devices/mount.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <chrono>
#include <cmath>

namespace slopcap::app {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kMostTries = 5;

const char* key(PlateSolvePane::Which c) { return c == PlateSolvePane::Main ? "main" : "second"; }

QVBoxLayout* part(QHBoxLayout* body, const QString& title, int minWidth, int maxWidth, int stretch) {
    auto* w = new QWidget;
    w->setMinimumWidth(minWidth);
    w->setMaximumWidth(maxWidth);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    v->addWidget(theme::section(title));
    body->addWidget(w, stretch, Qt::AlignTop);
    return v;
}

void note(QVBoxLayout* v, const QString& text) {
    auto* l = theme::label(text, "dim");
    l->setWordWrap(true);
    v->addWidget(l);
}

double jdNow() { return analysis::julianDate(std::chrono::system_clock::now()); }

QString scaleKey(int which, const CameraInfo* info) {
    return QString("platesolve/scale/%1/%2").arg(key(static_cast<PlateSolvePane::Which>(which)), info ? QString::fromStdString(info->serial) : QString());
}

double arcminBetween(const analysis::Vec3& a, const analysis::Vec3& b) { return analysis::angleBetween(a, b) * 180 / kPi * 60; }

QString distanceText(double arcmin) {
    return arcmin < 1 ? QString("%1″").arg(arcmin * 60, 0, 'f', 0) : arcmin < 60 ? QString("%1′").arg(arcmin, 0, 'f', 1) : QString("%1°").arg(arcmin / 60, 0, 'f', 2);
}

QString placeText(const analysis::Vec3& d) {
    double ra = 0, dec = 0;
    analysis::raDecDegrees(d, ra, dec);
    return sky::raText(ra / 15) + "  " + sky::decText(dec);
}

/// J2000 to the mount's of date, hours and degrees.
void ofDate(const analysis::Vec3& d, double& raHours, double& decDeg) {
    double ra = 0, dec = 0;
    analysis::raDecDegrees(d, ra, dec);
    raHours = ra / 15, decDeg = dec;
    analysis::j2000ToDate(raHours, decDeg, jdNow());
}

}  // namespace

std::optional<double> solvedScale(int which, const CameraInfo* info) {
    const double s = QSettings().value(scaleKey(which, info), 0.0).toDouble();
    return s > 0 ? std::optional<double>(s) : std::nullopt;
}

std::optional<CameraOffset> CameraOffset::saved() {
    const QSettings st;
    if (!st.contains("platesolve/offset/x")) return std::nullopt;
    CameraOffset o;
    o.x = st.value("platesolve/offset/x").toDouble();
    o.y = st.value("platesolve/offset/y").toDouble();
    o.angle = st.value("platesolve/offset/angle").toDouble();
    o.secondScale = st.value("platesolve/offset/secondScale").toDouble();
    return o;
}

void CameraOffset::save() const {
    QSettings st;
    st.setValue("platesolve/offset/x", x);
    st.setValue("platesolve/offset/y", y);
    st.setValue("platesolve/offset/angle", angle);
    st.setValue("platesolve/offset/secondScale", secondScale);
}

void CameraOffset::forget() { QSettings().remove("platesolve/offset"); }

std::optional<analysis::Vec3> targetPlace(const QString& text, double jdUtc) {
    const QString t = text.trimmed();
    if (t.isEmpty()) return std::nullopt;
    if (const auto* o = analysis::findDeepSky(t.toStdString())) return analysis::unitVector(o->ra * 15, o->dec);
    if (const auto p = sky::place(t, jdUtc, std::nullopt, std::nullopt)) {
        double ra = p->ra, dec = p->dec;   // of date
        analysis::dateToJ2000(ra, dec, jdUtc);
        return analysis::unitVector(ra * 15, dec);
    }
    if (const auto* s = analysis::findStar(t.toStdString())) return analysis::unitVector(s->ra * 15, s->dec);
    // a place: six numbers (h m s, d m s) or two (degrees, or hours if the first has an h)
    static const QRegularExpression num(R"([-+]?\d+(?:\.\d+)?)");
    std::vector<double> v;
    for (auto it = num.globalMatch(t); it.hasNext();) v.push_back(it.next().captured().toDouble());
    const bool south = t.contains(QRegularExpression(R"((^|\s|[hms\d"″])-\s*\d)"));
    if (v.size() == 6) {
        const double ra = (v[0] + v[1] / 60 + v[2] / 3600) * 15, dec = (std::abs(v[3]) + v[4] / 60 + v[5] / 3600) * (south || v[3] < 0 ? -1 : 1);
        if (ra >= 0 && ra < 360 && std::abs(dec) <= 90) return analysis::unitVector(ra, dec);
    } else if (v.size() == 2) {
        const double ra = t.contains('h', Qt::CaseInsensitive) ? v[0] * 15 : v[0];
        if (ra >= 0 && ra < 360 && std::abs(v[1]) <= 90) return analysis::unitVector(ra, v[1]);
    }
    return std::nullopt;
}

PlateSolvePane::PlateSolvePane(devices::Mount& mount, Camera main, Camera second, QWidget* parent)
    : QWidget(parent), mount_(mount), cameras_{std::move(main), std::move(second)} {
    solver_ = new PlateSolver(this);
    const QSettings st;

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 16);
    auto* frame = new QFrame;
    frame->setObjectName("deviceArea");
    frame->setStyleSheet(QString("QFrame#deviceArea { border: 1px solid %1; border-radius: 8px; }").arg(theme::kLine.name()));
    outer->addWidget(frame);
    outer->addStretch(1);
    auto* v = new QVBoxLayout(frame);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(10);

    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    auto* title = theme::section("Plate solve");
    title->setFixedWidth(250);
    top->addWidget(title);
    which_ = new QComboBox;
    which_->addItem("Main camera");
    which_->addItem("Second camera");
    which_->setAccessibleName("Camera to solve with");
    which_->setCurrentIndex(st.value("platesolve/camera", static_cast<int>(Second)).toInt() == Main ? 0 : 1);
    which_->setMinimumWidth(220);
    top->addWidget(which_, 1);
    solve_ = theme::button("Solve", "accent");
    solve_->setToolTip("Takes the camera's next frame, finds its stars and works out where it points");
    sync_ = theme::button("Solve and sync");
    sync_->setToolTip("The same, then tells the mount it points there (where the main camera points, once Solve both has "
                      "learnt where that is on the second camera's picture), so that its go-tos land from then on");
    both_btn_ = theme::button("Solve both");
    both_btn_->setToolTip("Solves the second camera, then the main one near it, and keeps where the main camera's middle is "
                          "on the second camera's picture");
    top->addWidget(solve_);
    top->addWidget(sync_);
    top->addWidget(both_btn_);
    top->addStretch(0);
    v->addLayout(top);
    status_ = theme::label("", "muted");
    status_->setWordWrap(true);
    status_->setAccessibleName("Plate solve status");
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(status_);

    auto* body = new QHBoxLayout;
    body->setSpacing(28);
    facts_ = new FactsGrid;
    facts_->setMinimumWidth(420);
    facts_->setMaximumWidth(560);
    body->addWidget(facts_, 5, Qt::AlignTop);

    // ---- both cameras: the offset, and centring by it
    auto* nv = part(body, "Both cameras", 280, 380, 3);
    offset_ = theme::label("", "mono");
    offset_->setWordWrap(true);
    offset_->setAccessibleName("Offset");
    nv->addWidget(offset_);
    auto* tr = new QHBoxLayout;
    target_ = new QLineEdit;
    target_->setPlaceholderText("M27, Jupiter, Vega, 19h 59m 36s +22 43 16");
    target_->setAccessibleName("Target to centre");
    target_->setText(st.value("platesolve/target").toString());
    tr->addWidget(target_, 1);
    centre_ = theme::button("Centre");
    centre_->setToolTip("Sends the mount there, solves, and syncs and sends it again until the target is in the main camera's middle");
    tr->addWidget(centre_);
    nv->addLayout(tr);
    auto* tl = new QHBoxLayout;
    tl->addWidget(theme::label("Within", "dim"), 1);
    tolerance_ = new QDoubleSpinBox;
    tolerance_->setRange(0.05, 60);
    tolerance_->setDecimals(2);
    tolerance_->setSingleStep(0.25);
    tolerance_->setSuffix("′");
    tolerance_->setValue(st.value("platesolve/tolerance", 1.0).toDouble());
    tolerance_->setAccessibleName("Centre within");
    tl->addWidget(tolerance_);
    nv->addLayout(tl);
    nav_ = theme::label("", "muted");
    nav_->setWordWrap(true);
    nav_->setAccessibleName("Centring status");
    nv->addWidget(nav_);
    note(nv, "Solve both once, with the second camera riding on the main telescope: from then on solving the second "
             "camera says where the main one points, whatever is (or isn't) in its own picture, and Solve and sync "
             "syncs the mount there. Solve both again after moving either camera.");

    // ---- what helps
    auto* sv = part(body, "Solving", 260, 360, 3);
    auto* fl = new QHBoxLayout;
    fl->addWidget(theme::label("Second telescope's focal length", "dim"), 1);
    secondFocal_ = new QDoubleSpinBox;
    secondFocal_->setRange(0, 5000);
    secondFocal_->setDecimals(0);
    secondFocal_->setSuffix(" mm");
    secondFocal_->setSpecialValueText("not known");
    secondFocal_->setValue(st.value("platesolve/secondFocalLength", 0.0).toDouble());
    secondFocal_->setAccessibleName("Second telescope's focal length");
    fl->addWidget(secondFocal_);
    sv->addLayout(fl);
    near_ = new QCheckBox("Look near where the mount points");
    near_->setChecked(st.value("platesolve/near", true).toBool());
    auto* nl = new QHBoxLayout;
    nl->addWidget(near_, 1);
    radius_ = new QSpinBox;
    radius_->setRange(1, 90);
    radius_->setSuffix("°");
    radius_->setPrefix("within ");
    radius_->setValue(st.value("platesolve/radius", 15).toInt());
    radius_->setAccessibleName("Search radius");
    nl->addWidget(radius_);
    sv->addLayout(nl);
    note(sv, "Both only make it faster: a picture that isn't where the mount says, or not at that scale, is solved "
             "anyway, knowing nothing, a moment later. Once a camera is solved its scale is remembered. The main "
             "camera's focal length is in Options.");
    stars_ = theme::label("", "mono");
    stars_->setWordWrap(true);
    stars_->setAccessibleName("Plate-solving stars' state");
    sv->addWidget(stars_);
    gaia_ = theme::label("", "mono");
    gaia_->setWordWrap(true);
    gaia_->setAccessibleName("Narrow-field stars' state");
    sv->addWidget(gaia_);
    download_ = theme::button("Download narrow-field stars here");
    download_->setToolTip("Downloads astrometry.net's Gaia index files for the main camera's field, around where the mount points");
    sv->addWidget(download_);
    body->addStretch(1);
    v->addLayout(body);

    slewWait_.setInterval(250);
    connect(&slewWait_, &QTimer::timeout, this, &PlateSolvePane::centreStep);
    connect(solve_, &QPushButton::clicked, this, [this] {
        if (busy()) stop();
        else solve(camera(), false);
    });
    connect(sync_, &QPushButton::clicked, this, [this] { solve(camera(), true); });
    connect(both_btn_, &QPushButton::clicked, this, &PlateSolvePane::solveBoth);
    connect(centre_, &QPushButton::clicked, this, [this] {
        if (centring_) stop();
        else centre(target_->text());
    });
    connect(target_, &QLineEdit::returnPressed, this, [this] {
        if (!busy()) centre(target_->text());
    });
    connect(download_, &QPushButton::clicked, this, &PlateSolvePane::downloadHere);
    connect(which_, &QComboBox::currentIndexChanged, this, [this](int i) {
        QSettings().setValue("platesolve/camera", i);
        refresh();
    });
    connect(secondFocal_, &QDoubleSpinBox::valueChanged, this, [](double mm) { QSettings().setValue("platesolve/secondFocalLength", mm); });
    connect(near_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("platesolve/near", on);
        radius_->setEnabled(on);
    });
    connect(radius_, &QSpinBox::valueChanged, this, [](int deg) { QSettings().setValue("platesolve/radius", deg); });
    connect(tolerance_, &QDoubleSpinBox::valueChanged, this, [](double m) { QSettings().setValue("platesolve/tolerance", m); });
    connect(solver_, &PlateSolver::progress, this, &PlateSolvePane::say);
    connect(solver_, &PlateSolver::finished, this, &PlateSolvePane::finished);
    connect(&SolveCatalogue::tycho2(), &SolveCatalogue::changed, this, &PlateSolvePane::refresh);
    connect(&GaiaTiles::tiles(), &GaiaTiles::changed, this, &PlateSolvePane::refresh);
    radius_->setEnabled(near_->isChecked());
    refresh();
}

PlateSolvePane::Which PlateSolvePane::camera() const { return which_->currentIndex() == 0 ? Main : Second; }

void PlateSolvePane::setCamera(Which c) { which_->setCurrentIndex(c == Main ? 0 : 1); }

QString PlateSolvePane::status() const { return status_->text(); }

QString PlateSolvePane::navigation() const { return nav_->text(); }

QString PlateSolvePane::fact(const QString& name) const { return facts_->fact(name); }

void PlateSolvePane::setTolerance(double arcmin) { tolerance_->setValue(arcmin); }

void PlateSolvePane::say(const QString& text) { status_->setText(text); }

void PlateSolvePane::sayNav(const QString& text) {
    nav_->setText(text);
    if (!text.isEmpty()) emit message("Centre: " + text);
}

std::optional<double> PlateSolvePane::scaleHint(Which c, double& spread) const {
    // the scale last solved for this camera, or the focal length's and the pixels'
    const CameraInfo* info = cameras_[c].info ? cameras_[c].info() : nullptr;
    if (const auto solved = solvedScale(c, info)) {
        spread = 0.1;
        return solved;
    }
    const double focal = c == Second ? secondFocal_->value() : (cameras_[c].focalLengthMm ? cameras_[c].focalLengthMm() : 0);
    if (info && info->pixelUm > 0 && focal > 0) {
        spread = 0.15;
        return 206.265 * info->pixelUm / focal;
    }
    return std::nullopt;
}

std::optional<double> PlateSolvePane::mainField() const {
    const CameraInfo* info = cameras_[Main].info ? cameras_[Main].info() : nullptr;
    double spread = 0;
    const auto s = scaleHint(Main, spread);
    if (!info || !s || info->sensorWidth <= 0) return std::nullopt;
    return std::min(info->sensorWidth, info->sensorHeight > 0 ? info->sensorHeight : info->sensorWidth) * *s / 60;
}

void PlateSolvePane::solve(Which c, bool sync) {
    if (busy()) return;
    std::optional<analysis::Vec3> near;
    mountAt_.reset();
    if (mount_.ready() && mount_.hasCoords()) {
        double ra = mount_.ra(), dec = mount_.dec();
        analysis::dateToJ2000(ra, dec, jdNow());
        mountAt_ = analysis::unitVector(ra * 15, dec);
        if (near_->isChecked()) near = mountAt_;
    }
    if (sync && !(mount_.ready() && mount_.canSync())) {
        say(mount_.ready() ? "This mount can't be synced" : "No mount connected to sync");
        return;
    }
    start(c, sync, near, radius_->value());
}

void PlateSolvePane::start(Which c, bool sync, std::optional<analysis::Vec3> near, double radiusDeg) {
    setCamera(c);
    solving_ = c;
    syncAfter_ = sync;
    PlateSolver::Job job;
    job.frames = cameras_[c].frames ? cameras_[c].frames() : nullptr;
    const CameraInfo* info = cameras_[c].info ? cameras_[c].info() : nullptr;
    job.bayer = info ? info->bayer : Bayer::None;
    double spread = 0;
    if (const auto s = scaleHint(c, spread)) job.scaleLow = *s * (1 - spread), job.scaleHigh = *s * (1 + spread);   // (its own pixels, unbinned)
    job.near = near;
    job.nearRadiusDeg = radiusDeg;
    if (!job.frames) {
        const QString why = c == Main ? "The main camera isn't connected (Cameras)" : "The second camera isn't connected (Cameras)";
        say(why);
        if (both_ || centring_) {
            both_ = centring_ = 0;
            slewWait_.stop();
            sayNav(why);
            emit centred(false, why);
        }
        refresh();
        return;
    }
    solver_->start(job);
    refresh();
}

void PlateSolvePane::solveBoth() {
    if (busy()) return;
    both_ = 1;
    sayNav("Solving the second camera…");
    std::optional<analysis::Vec3> near;
    mountAt_.reset();
    if (mount_.ready() && mount_.hasCoords()) {
        double ra = mount_.ra(), dec = mount_.dec();
        analysis::dateToJ2000(ra, dec, jdNow());
        mountAt_ = analysis::unitVector(ra * 15, dec);
        if (near_->isChecked()) near = mountAt_;
    }
    start(Second, false, near, radius_->value());
}

std::optional<analysis::Vec3> PlateSolvePane::mainThrough(const PlateSolver::Result& second) const {
    const auto o = CameraOffset::saved();
    if (!o || !second.solution.solved) return std::nullopt;
    // the offset is in the camera's own pixels: into this frame's (binned) ones
    const double b = std::max(1, second.bin);
    return second.solution.wcs.sky((o->x + 0.5) / b - 0.5, (o->y + 0.5) / b - 0.5);
}

void PlateSolvePane::centre(const QString& target) {
    if (busy()) return;
    const auto place = targetPlace(target, jdNow());
    if (!place) {
        sayNav("“" + target.trimmed() + "” isn't a target SlopCap knows, nor a place (19h 59m 36s +22 43 16)");
        return;
    }
    if (!mount_.ready()) {
        sayNav("No mount connected");
        return;
    }
    QSettings().setValue("platesolve/target", target.trimmed());
    target_place_ = *place;
    targetName_ = target.trimmed();
    tries_ = 0;
    centring_ = 1;
    double ra = 0, dec = 0;
    ofDate(*place, ra, dec);
    sayNav(QString("Going to %1…").arg(targetName_));
    mount_.goTo(ra, dec);
    slewMs_ = stillMs_ = 0;
    slewWait_.start();
    refresh();
}

void PlateSolvePane::stop() {
    const bool was = centring_ || both_;
    slewWait_.stop();
    centring_ = both_ = 0;
    if (solver_->busy()) solver_->cancel();
    if (was) {
        sayNav("Stopped");
        emit centred(false, "stopped");
    }
    refresh();
}

void PlateSolvePane::centreStep() {
    if (centring_ != 1) return;
    // the slew over: the mount still for a second and a half (and not sooner than a second after the go-to)
    slewMs_ += slewWait_.interval();
    stillMs_ = mount_.slewing() ? 0 : stillMs_ + slewWait_.interval();
    if (slewMs_ < 1000 || stillMs_ < 1500) {
        if (slewMs_ > 300'000) {
            stop();
            sayNav("The mount didn't finish its slew in five minutes");
        }
        return;
    }
    slewWait_.stop();
    centring_ = 2;
    ++tries_;
    // the second camera (with the offset) if it can, else the main one: near the target either way
    const bool bySecond = CameraOffset::saved() && cameras_[Second].frames && cameras_[Second].frames();
    sayNav(QString("Solving the %1 camera (try %2)…").arg(bySecond ? "second" : "main").arg(tries_));
    start(bySecond ? Second : Main, false, target_place_, 10);
}

void PlateSolvePane::finished(const PlateSolver::Result& r) {
    last_ = r;
    const auto& s = r.solution;
    CameraFacts facts;
    if (!s.solved) {
        const QString why = QString::fromStdString(s.why);
        say("Not solved: " + why);
        facts.push_back({"State", "Not solved"});
        facts.push_back({"Why", why});
        if (r.starsFound > 0 || r.width > 0) facts.push_back({"Stars", QString("%1 found").arg(r.starsFound)});
        facts_->setFacts(facts);
        emit message("Plate solve: not solved (" + why + ")");
        if (both_ || centring_) {
            both_ = centring_ = 0;
            sayNav(QString("The %1 camera didn't solve: %2").arg(solving_ == Main ? "main" : "second", why));
            emit centred(false, why);
        }
        refresh();
        emit solved(r, solving_);
        return;
    }
    const auto centreDir = analysis::unitVector(s.raDeg, s.decDeg);
    double raDate = 0, decDate = 0;
    ofDate(centreDir, raDate, decDate);
    const QString centre = sky::raText(s.raDeg / 15) + "  " + sky::decText(s.decDeg);
    facts.push_back({"State", r.blind ? "Solved, knowing nothing (the hints were off)" : "Solved"});
    facts.push_back({"Camera", solving_ == Main ? "Main" : "Second"});
    facts.push_back({"Centre (J2000)", centre});
    facts.push_back({"Centre (of date)", sky::raText(raDate) + "  " + sky::decText(decDate)});
    facts.push_back({"Scale", QString("%1″ a pixel").arg(s.scale, 0, 'f', 3)});
    facts.push_back({"Angle", QString("%1°%2 (up, from north through east)").arg(s.angle, 0, 'f', 2).arg(s.mirrored ? ", mirrored" : "")});
    facts.push_back({"Field", QString("%1 × %2′").arg(s.widthDeg * 60, 0, 'f', 1).arg(s.heightDeg * 60, 0, 'f', 1)});
    facts.push_back({"Stars", QString("%1 of %2 matched, %3″ apart on average; %4 found")
                                  .arg(s.matched)
                                  .arg(s.compared)
                                  .arg(s.rmsArcsec, 0, 'f', 2)
                                  .arg(r.starsFound)});
    const auto main = solving_ == Second ? mainThrough(r) : std::optional<analysis::Vec3>(centreDir);
    if (solving_ == Second) facts.push_back({"Main camera at", main ? placeText(*main) : QString("— (Solve both to learn it)")});
    if (mountAt_) facts.push_back({"Mount", distanceText(arcminBetween(*mountAt_, main ? *main : centreDir)) + " off"});
    else facts.push_back({"Mount", "—"});
    facts.push_back({"Time", QString("%1 s finding the stars, %2 s solving").arg(r.findSeconds, 0, 'f', 2).arg(s.seconds, 0, 'f', 2)});
    facts_->setFacts(facts);
    // its scale, for next time (per camera, of its own pixels unbinned)
    const CameraInfo* info = cameras_[solving_].info ? cameras_[solving_].info() : nullptr;
    QSettings().setValue(scaleKey(solving_, info), s.scale / std::max(1, r.bin));
    QString said = "Solved: " + centre + QString(" · %1″/px · %2°").arg(s.scale, 0, 'f', 2).arg(s.angle, 0, 'f', 1);
    if (syncAfter_) {
        // the mount is told where the main camera points: through the offset when it was the second camera's picture
        const analysis::Vec3 at = main ? *main : centreDir;
        if (mount_.ready() && mount_.canSync()) {
            double ra = 0, dec = 0;
            ofDate(at, ra, dec);
            mount_.sync(ra, dec);
            said += solving_ == Second && main ? " · the mount synced where the main camera points" : " · the mount synced there";
        } else {
            said += " · not synced: no mount that can be";
        }
    }
    say(said);
    emit message("Plate solve: " + said.mid(8));
    emit solved(r, solving_);

    // ---- Solve both: the second camera's done, now the main one near it; then the offset
    if (both_ == 1 && solving_ == Second) {
        bothSecond_ = r;
        both_ = 2;
        sayNav("Solving the main camera near the second's…");
        start(Main, false, centreDir, 5);
        return;
    }
    if (both_ == 2 && solving_ == Main) {
        both_ = 0;
        double x = 0, y = 0;
        const auto& w2 = bothSecond_.solution.wcs;
        if (!w2.pixel(centreDir, x, y)) {
            sayNav("The main camera points nowhere near the second: are they on the same mount?");
        } else {
            CameraOffset o;
            const double b = std::max(1, bothSecond_.bin);
            o.x = (x + 0.5) * b - 0.5, o.y = (y + 0.5) * b - 0.5;
            o.angle = std::remainder(s.angle - bothSecond_.solution.angle, 360.0);
            o.secondScale = bothSecond_.solution.scale / b;
            o.save();
            sayNav(QString("Learnt: the main camera's middle is %1 from the second's").arg(distanceText(arcminBetween(centreDir, analysis::unitVector(bothSecond_.solution.raDeg, bothSecond_.solution.decDeg)))));
        }
        refresh();
        return;
    }
    // ---- Centre: near enough, or synced and sent again
    if (centring_ == 2) {
        const analysis::Vec3 at = main ? *main : centreDir;
        const double off = arcminBetween(at, target_place_);
        if (off <= tolerance_->value()) {
            centring_ = 0;
            sayNav(QString("Centred on %1: %2 off, in %3 tr%4").arg(targetName_, distanceText(off)).arg(tries_).arg(tries_ == 1 ? "y" : "ies"));
            emit centred(true, {});
        } else if (tries_ >= kMostTries) {
            centring_ = 0;
            sayNav(QString("Still %1 off after %2 tries: giving up").arg(distanceText(off)).arg(tries_));
            emit centred(false, "not within the tolerance");
        } else {
            // where the main camera really points becomes where the mount thinks it does; then the target again
            double ra = 0, dec = 0;
            if (mount_.canSync()) {
                ofDate(at, ra, dec);
                mount_.sync(ra, dec);
                ofDate(target_place_, ra, dec);
            } else {
                // a mount that can't be synced: aimed off by what it missed by
                double tra = 0, tdec = 0, ara = 0, adec = 0;
                ofDate(target_place_, tra, tdec);
                ofDate(at, ara, adec);
                ra = tra + std::remainder(tra - ara, 24.0), dec = tdec + (tdec - adec);
            }
            sayNav(QString("%1 off: %2, going again…").arg(distanceText(off), mount_.canSync() ? "synced" : "aiming off"));
            centring_ = 1;
            mount_.goTo(ra, dec);
            slewMs_ = stillMs_ = 0;
            slewWait_.start();
        }
    }
    refresh();
}

void PlateSolvePane::downloadHere() {
    auto& g = GaiaTiles::tiles();
    if (g.downloading()) {
        g.cancel();
        return;
    }
    std::optional<analysis::Vec3> here;
    if (mount_.ready() && mount_.hasCoords()) {
        double ra = mount_.ra(), dec = mount_.dec();
        analysis::dateToJ2000(ra, dec, jdNow());
        here = analysis::unitVector(ra * 15, dec);
    } else if (last_.solution.solved) {
        here = analysis::unitVector(last_.solution.raDeg, last_.solution.decDeg);
    }
    const auto field = mainField();
    if (!here || !field) {
        say(!here ? "Where? Connect the mount, or solve a picture first" : "The main camera's field isn't known: its focal length in Options, or a solve of it");
        return;
    }
    double ra = 0, dec = 0;
    analysis::raDecDegrees(*here, ra, dec);
    g.download(ra, dec, *field);
}

void PlateSolvePane::refresh() {
    const bool b = busy();
    solve_->setText(b ? "Cancel" : "Solve");
    sync_->setEnabled(!b);
    both_btn_->setEnabled(!b);
    which_->setEnabled(!b);
    centre_->setText(centring_ ? "Stop" : "Centre");
    centre_->setEnabled(!b || centring_);
    auto& cat = SolveCatalogue::tycho2();
    QString state = cat.state();
    if (state.isEmpty()) state = cat.index() ? "In use" : cat.downloaded() ? "Downloaded: the index is made at the first solve" : "Not downloaded: Options → Catalogues";
    stars_->setText("Plate-solving stars: " + state);
    auto& g = GaiaTiles::tiles();
    QString gs = g.state();
    if (gs.isEmpty()) gs = g.files().isEmpty() ? QString("none") : QString("%1 file%2, %3 MB").arg(g.files().size()).arg(g.files().size() == 1 ? "" : "s").arg(g.bytes() / 1'000'000);
    const auto field = mainField();
    gaia_->setText("Narrow-field stars: " + gs + (field ? QString(" · the main camera's field: %1′").arg(*field, 0, 'f', 1) : QString()));
    download_->setText(g.downloading() ? "Cancel the download" : "Download narrow-field stars here");
    download_->setEnabled(g.downloading() || !g.busy());
    if (const auto o = CameraOffset::saved()) {
        offset_->setText(QString("The main camera's middle: %1, %2 on the second's picture, turned %3° to it")
                             .arg(o->x, 0, 'f', 0)
                             .arg(o->y, 0, 'f', 0)
                             .arg(o->angle, 0, 'f', 1));
    } else {
        offset_->setText("Not learnt yet: Solve both");
    }
    if (status_->text().isEmpty() && !cat.downloaded() && g.files().isEmpty()) say("Download the plate-solving stars first: Options → Catalogues");
}

}  // namespace slopcap::app
