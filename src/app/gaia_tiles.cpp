// The narrow-field stars (app/solve_catalogue.hpp's GaiaTiles): astrometry.net's 5200-series index files, downloaded
// for a place and a field, read into indexes for the solver.
#include "app/solve_catalogue.hpp"

#include "app/background.hpp"
#include "app/theme.hpp"
#include "util/shared_pool.hpp"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace slopcap::app {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr const char* kGaiaBase = "https://portal.nersc.gov/project/cosmo/temp/dstn/index-5200/LITE/";

/// The 5200 series' quad sizes: scale s holds quads from 2′·√2^s to 2′·√2^(s+1) across.
double scaleLo(int s) { return 2.0 * std::pow(std::sqrt(2.0), s); }

/// The files not read yet, read (on whatever thread calls it).
/// The files read side by side, one to a core (five of 12 to 49 MB: 1.0 s rather than 2.5 s one after another on
/// the NUC's six cores); nothing of Qt's on those threads.
std::map<QString, std::shared_ptr<const analysis::SolveIndex>> readAll(const QString& folder, const QStringList& names, QString& errors) {
    const auto n = static_cast<std::size_t>(names.size());
    std::vector<std::filesystem::path> paths;
    for (const auto& name : names) paths.emplace_back((folder + "/" + name).toStdU16String());
    std::vector<std::optional<analysis::SolveIndex>> got(n);
    std::vector<std::string> why(n);
    sharedBands(static_cast<int>(n), [&](int first, int last) {
        for (auto i = static_cast<std::size_t>(first); i < static_cast<std::size_t>(last); ++i)
            got[i] = analysis::SolveIndex::readAstrometryNet(paths[i], &why[i]);
    });
    std::map<QString, std::shared_ptr<const analysis::SolveIndex>> out;
    for (std::size_t i = 0; i < n; ++i) {
        if (got[i]) out[names[static_cast<qsizetype>(i)]] = std::make_shared<const analysis::SolveIndex>(std::move(*got[i]));
        else errors += (errors.isEmpty() ? "" : "; ") + QString::fromStdString(why[i]);
    }
    return out;
}

}  // namespace

GaiaTiles& GaiaTiles::tiles() {
    static auto* t = new GaiaTiles;   // never destroyed: its thread may still be reading at the end
    return *t;
}

GaiaTiles::GaiaTiles() : url_(&GaiaTiles::urlOf) {}

GaiaTiles::~GaiaTiles() = default;

QUrl GaiaTiles::urlOf(const QString& name) { return QUrl(QString(kGaiaBase) + name); }

QString GaiaTiles::fileName(int scale, int part) {
    return QString("index-52%1-%2.fits").arg(scale, 2, 10, QChar('0')).arg(part, 2, 10, QChar('0'));
}

std::vector<int> GaiaTiles::partsAround(double raDeg, double decDeg, double radiusDeg) {
    // the parts under the place and under points around it, out to the radius
    std::vector<int> parts;
    const analysis::Vec3 c = analysis::unitVector(raDeg, decDeg);
    auto add = [&](const analysis::Vec3& d) {
        double ra = 0, dec = 0;
        analysis::raDecDegrees(d, ra, dec);
        const int p = analysis::astrometryNetPart(ra, dec);
        if (std::find(parts.begin(), parts.end(), p) == parts.end()) parts.push_back(p);
    };
    add(c);
    const double r = radiusDeg * kPi / 180;
    for (double f : {0.5, 1.0})
        for (int k = 0; k < 16; ++k) {
            const double a = k * 2 * kPi / 16;
            add(analysis::deproject(c, std::tan(f * r) * std::sin(a), std::tan(f * r) * std::cos(a)));
        }
    std::sort(parts.begin(), parts.end());
    return parts;
}

std::vector<int> GaiaTiles::scalesFor(double fieldArcmin) {
    // quads from 35 to 65 % of the field across: every scale that overlaps that
    std::vector<int> s;
    for (int k = 0; k <= 6; ++k)
        if (scaleLo(k + 1) > 0.35 * fieldArcmin && scaleLo(k) < 0.65 * fieldArcmin) s.push_back(k);
    return s;
}

QString GaiaTiles::folder() const {
    if (!folder_.isEmpty()) return folder_;
    const QString env = qEnvironmentVariable("SLOPCAP_CATALOGUES");
    const QString root = env.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/catalogues" : env;
    return root + "/gaia";
}

QStringList GaiaTiles::files() const { return QDir(folder()).entryList({"index-52*.fits"}, QDir::Files, QDir::Name); }

qint64 GaiaTiles::bytes() const {
    qint64 n = 0;
    for (const auto& f : QDir(folder()).entryInfoList({"index-52*.fits"}, QDir::Files)) n += f.size();
    return n;
}

void GaiaTiles::say(const QString& s) {
    state_ = s;
    emit changed();
}

QStringList GaiaTiles::missing(double raDeg, double decDeg, double fieldArcmin) const {
    QStringList want;
    const QStringList have = files();
    for (int s : scalesFor(fieldArcmin))
        for (int p : partsAround(raDeg, decDeg, 3.0)) {
            const QString n = fileName(s, p);
            if (!have.contains(n)) want << n;
        }
    return want;
}

void GaiaTiles::download(double raDeg, double decDeg, double fieldArcmin) {
    if (busy()) return;
    if (scalesFor(fieldArcmin).empty()) {
        say(QString("Fields of %1′ are wide enough for Tycho-2: nothing to download").arg(fieldArcmin, 0, 'f', 0));
        return;
    }
    queue_ = missing(raDeg, decDeg, fieldArcmin);
    if (queue_.isEmpty()) {
        say("Everything for that place and field is here already");
        return;
    }
    if (!QDir().mkpath(folder())) {
        say("Download failed: can't make " + QDir::toNativeSeparators(folder()));
        return;
    }
    if (!net_) net_ = new QNetworkAccessManager(this);
    downloading_ = true;
    done_ = 0, total_ = static_cast<int>(queue_.size());
    fetchNext();
}

void GaiaTiles::fetchNext() {
    if (queue_.isEmpty()) {
        downloading_ = false;
        say(QString("Downloaded %1 file%2").arg(done_).arg(done_ == 1 ? "" : "s"));
        prepare();
        return;
    }
    const QString name = queue_.takeFirst();
    out_ = std::make_unique<QSaveFile>(folder() + "/" + name);
    if (!out_->open(QIODevice::WriteOnly)) {
        downloading_ = false;
        say("Download failed: can't write in " + QDir::toNativeSeparators(folder()));
        return;
    }
    QNetworkRequest request(url_(name));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(120000);
    reply_ = net_->get(request);
    const int index = done_ + 1;
    connect(reply_, &QNetworkReply::readyRead, this, [this] {
        const QByteArray chunk = reply_->readAll();
        if (out_->write(chunk) != chunk.size()) reply_->abort();
    });
    connect(reply_, &QNetworkReply::downloadProgress, this, [this, name, index](qint64 got, qint64 total) {
        say(QString("Downloading %1 of %2, %3: %4 of %5 MB")
                .arg(index)
                .arg(total_)
                .arg(name)
                .arg(got / 1'000'000)
                .arg(std::max<qint64>(total, 0) / 1'000'000));
    });
    QNetworkReply* r = reply_;
    connect(reply_, &QNetworkReply::finished, this, [this, r, name] {
        r->deleteLater();
        reply_ = nullptr;
        QString why;
        if (r->error() == QNetworkReply::OperationCanceledError) why = "cancelled";
        else if (r->error() != QNetworkReply::NoError) why = r->errorString();
        else {
            const QByteArray rest = r->readAll();
            if (out_->write(rest) != rest.size()) why = "can't write it (is the disk full?)";
        }
        if (!why.isEmpty()) out_->cancelWriting();
        else if (!out_->commit()) why = "can't write it (is the disk full?)";
        out_.reset();
        if (why.isEmpty()) {
            // checked by reading it as an index (astrometry.net publishes no hashes): one that doesn't read goes
            std::string err;
            if (!analysis::SolveIndex::readAstrometryNet(std::filesystem::path((folder() + "/" + name).toStdU16String()), &err)) {
                QFile::remove(folder() + "/" + name);
                why = "it isn't an index file: " + QString::fromStdString(err);
            }
        }
        if (!why.isEmpty()) {
            downloading_ = false;
            queue_.clear();
            say(QString("Download of %1 failed: %2").arg(name, why) + (done_ > 0 ? QString(" (the %1 before it are kept)").arg(done_) : QString()));
            if (done_ > 0) prepare();
            return;
        }
        ++done_;
        fetchNext();
    });
}

void GaiaTiles::cancel() {
    if (reply_) reply_->abort();
}

void GaiaTiles::removeAll() {
    if (busy()) return;
    for (const auto& f : files()) QFile::remove(folder() + "/" + f);
    QDir().rmdir(folder());
    {
        const std::lock_guard lock(mutex_);
        loaded_.clear();
    }
    say("None downloaded");
}

std::vector<std::shared_ptr<const analysis::SolveIndex>> GaiaTiles::indexes() const {
    const std::lock_guard lock(mutex_);
    std::vector<std::shared_ptr<const analysis::SolveIndex>> out;
    for (const auto& [name, ix] : loaded_) out.push_back(ix);
    return out;
}

bool GaiaTiles::ready() const {
    const QStringList have = files();
    const std::lock_guard lock(mutex_);
    for (const auto& f : have)
        if (!loaded_.count(f)) return false;
    return true;
}

void GaiaTiles::prepare() {
    if (busy()) return;
    QStringList todo;
    const QStringList have = files();
    {
        const std::lock_guard lock(mutex_);
        for (auto it = loaded_.begin(); it != loaded_.end();) it = have.contains(it->first) ? std::next(it) : loaded_.erase(it);
        for (const auto& f : have)
            if (!loaded_.count(f)) todo << f;
    }
    if (todo.isEmpty()) return;
    loading_ = true;
    say(QString("Reading %1 file%2…").arg(todo.size()).arg(todo.size() == 1 ? "" : "s"));
    auto errors = std::make_shared<QString>();
    auto read = std::make_shared<std::map<QString, std::shared_ptr<const analysis::SolveIndex>>>();
    auto seconds = std::make_shared<double>(0);
    inBackground(this, [read, errors, seconds, folder = folder(), todo] {
        const auto t0 = std::chrono::steady_clock::now();
        *read = readAll(folder, todo, *errors);
        *seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }, [this, read, errors, seconds] {
        {
            const std::lock_guard lock(mutex_);
            for (auto& [n, ix] : *read) loaded_[n] = ix;
        }
        loading_ = false;
        qInfo().noquote() << QString("plate solving: %1 narrow-field file%2 read in %3 s%4")
                                 .arg(read->size())
                                 .arg(read->size() == 1 ? "" : "s")
                                 .arg(*seconds, 0, 'f', 2)
                                 .arg(errors->isEmpty() ? QString() : "; can't be used: " + *errors);
        say(errors->isEmpty() ? QString() : "Some can't be used: " + *errors);
    });
}

bool GaiaTiles::prepareNow() {
    QStringList todo;
    {
        const std::lock_guard lock(mutex_);
        for (const auto& f : files())
            if (!loaded_.count(f)) todo << f;
    }
    QString errors;
    auto read = readAll(folder(), todo, errors);
    {
        const std::lock_guard lock(mutex_);
        for (auto& [n, ix] : read) loaded_[n] = ix;
    }
    say(errors.isEmpty() ? QString() : "Some can't be used: " + errors);
    return errors.isEmpty();
}

std::vector<std::shared_ptr<const analysis::SolveIndex>> solveIndexes() {
    std::vector<std::shared_ptr<const analysis::SolveIndex>> all;
    if (auto t = SolveCatalogue::tycho2().index()) all.push_back(t);
    for (auto& g : GaiaTiles::tiles().indexes()) all.push_back(g);
    return all;
}

GaiaTilesBox::GaiaTilesBox(QWidget* parent) : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    v->addWidget(theme::label("Narrow-field stars", ""));
    auto* what = theme::label(
        "For plate solving through a long-focus telescope (fields under about half a degree, too narrow for Tycho-2): "
        "astrometry.net's index files made from ESA's Gaia DR2 and Tycho-2, downloaded from its server for the places "
        "you ask for on the Plate solve page (Download for here), and kept on this computer. Each is one part of the sky "
        "(of 48) at one quad size, 6 to 330 MB. Whether their terms suit your use is for you to judge.",
        "dim");
    what->setWordWrap(true);
    v->addWidget(what);
    state_ = theme::label("", "mono");
    state_->setWordWrap(true);
    state_->setAccessibleName("Narrow-field stars");
    v->addWidget(state_);
    auto* buttons = new QHBoxLayout;
    remove_ = theme::button("Delete them");
    remove_->setToolTip("Deletes every narrow-field file downloaded");
    buttons->addWidget(remove_);
    buttons->addStretch(1);
    v->addLayout(buttons);
    auto& t = GaiaTiles::tiles();
    connect(remove_, &QPushButton::clicked, &t, &GaiaTiles::removeAll);
    connect(&t, &GaiaTiles::changed, this, &GaiaTilesBox::refresh);
    refresh();
}

void GaiaTilesBox::refresh() {
    const auto& t = GaiaTiles::tiles();
    const QStringList f = t.files();
    QString s = t.state();
    if (s.isEmpty())
        s = f.isEmpty() ? QString("None downloaded")
                        : QString("%1 file%2, %3 MB: %4").arg(f.size()).arg(f.size() == 1 ? "" : "s").arg(t.bytes() / 1'000'000).arg(f.join(", "));
    state_->setText(s);
    remove_->setEnabled(!t.busy() && !f.isEmpty());
}

}  // namespace slopcap::app
