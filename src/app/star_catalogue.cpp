#include "app/star_catalogue.hpp"

#include "app/theme.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <thread>
#include <unordered_map>

namespace slopcap::app {

namespace {

constexpr double kFaintest = 6.5;   ///< every star to this magnitude, and the few fainter ones a constellation line ends on

const QString kD3 = "https://raw.githubusercontent.com/ofrohn/d3-celestial/7e720a3de062059d4c5400a379146a601d9010e0/data/";

double angle(const QJsonValue& v) { return v.toVariant().toDouble(); }

/// A number that may be written as one or as text; nothing for "" and null.
std::optional<double> number(const QJsonValue& v) {
    if (v.isDouble()) return v.toDouble();
    bool ok = false;
    const double d = v.toVariant().toString().toDouble(&ok);
    return ok ? std::optional<double>(d) : std::nullopt;
}

QString text(const QJsonObject& o, const char* key) { return o.value(key).toVariant().toString(); }

/// Degrees between two places given in degrees.
double separation(double ra1, double dec1, double ra2, double dec2) {
    constexpr double r = 3.14159265358979323846 / 180;
    const double h = std::pow(std::sin((dec2 - dec1) * r / 2), 2) +
                     std::cos(dec1 * r) * std::cos(dec2 * r) * std::pow(std::sin((ra2 - ra1) * r / 2), 2);
    return 2 * std::asin(std::min(1.0, std::sqrt(h))) / r;
}

double wrap360(double degrees) {
    const double d = std::fmod(degrees, 360.0);
    return d < 0 ? d + 360.0 : d;
}

bool asciiDigits(const QString& s) {
    if (s.isEmpty()) return false;
    for (const QChar c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

/// "α CMa", "π³ Ori", "61 Cyg", "V1803 Cyg": Bayer's letter first, else Flamsteed's number, else the variable star
/// name; nothing for a star that has none of them.
QString designation(const QJsonObject& entry) {
    const QString c = text(entry, "c");
    if (entry.isEmpty() || c.isEmpty()) return {};
    QString bayer = text(entry, "bayer");
    if (bayer.startsWith("undefined")) bayer.clear();   // (one entry of the file is broken so)
    if (!bayer.isEmpty()) {
        int cut = bayer.size();
        while (cut > 0 && bayer[cut - 1] >= '0' && bayer[cut - 1] <= '9') --cut;
        static const QString sup = QString::fromUtf8("⁰¹²³⁴⁵⁶⁷⁸⁹");
        QString digits;
        for (const QChar d : bayer.mid(cut)) digits += sup[d.unicode() - '0'];
        return bayer.left(cut) + digits + " " + c;
    }
    if (const QString flam = text(entry, "flam"); !flam.isEmpty()) return flam + " " + c;
    QString var = text(entry, "var");
    if (var.isEmpty()) return {};
    if (var[0] == 'V' && asciiDigits(var.mid(1))) {   // V0822 -> V822
        QString n = var.mid(1);
        while (n.startsWith('0')) n.remove(0, 1);
        var = "V" + n;
    }
    return var + " " + c;
}

struct IauName {
    QString name;
    double ra = 0, dec = 0;
};

/// {Hipparcos number: name and place} from the IAU Catalog of Star Names. The name is the first 18 columns (it may
/// have spaces in it); the other fields are counted back from the date, the last but the notes.
std::map<int, IauName> iauNames(const QString& file, QString& error) {
    std::map<int, IauName> names;
    static const QRegularExpression space("\\s+");
    for (QString l : file.split('\n')) {
        l.remove('\r');
        if (l.trimmed().isEmpty() || l[0] == '#' || l[0] == '$') continue;
        const QStringList fields = l.split(space, Qt::SkipEmptyParts);
        int date = -1;
        for (int i = 0; i < fields.size(); ++i) {
            const QString& f = fields[i];
            if (f.size() == 10 && f[4] == '-' && f[7] == '-' && asciiDigits(f.left(4))) date = i;
        }
        if (date < 4) {
            error = "a line of IAU-CSN.txt has no date: " + l;
            return {};
        }
        const QString hip = fields[date - 4], name = l.left(18).trimmed();
        bool ascii = true;
        for (const QChar c : name) ascii = ascii && c.unicode() < 128;
        if (hip == "_" || !ascii) continue;
        const int n = hip.toInt();
        if (names.count(n)) continue;   // (two names for one star: the first)
        names[n] = {name, fields[date - 2].toDouble(), fields[date - 1].toDouble()};
    }
    return names;
}

QJsonDocument parse(const QMap<QString, QByteArray>& files, const QString& name, QString& error) {
    if (!files.contains(name)) {
        error = name + " is missing";
        return {};
    }
    QJsonParseError e;
    QJsonDocument d = QJsonDocument::fromJson(files[name], &e);
    if (d.isNull()) error = name + " isn't JSON: " + e.errorString();
    return d;
}

BuiltStars failure(const QString& why) { return {nullptr, why, {}}; }

}  // namespace

// ------------------------------------------------------------------------------------------------ building

BuiltStars buildStars(const QMap<QString, QByteArray>& files) {
    QString error;
    const QJsonDocument starsFile = parse(files, "stars.8.json", error);
    const QJsonDocument linesFile = error.isEmpty() ? parse(files, "constellations.lines.json", error) : QJsonDocument();
    const QJsonDocument labelsFile = error.isEmpty() ? parse(files, "constellations.json", error) : QJsonDocument();
    const QJsonDocument designationsFile = error.isEmpty() ? parse(files, "starnames.json", error) : QJsonDocument();
    if (error.isEmpty() && !files.contains("IAU-CSN.txt")) error = "IAU-CSN.txt is missing";
    if (!error.isEmpty()) return failure(error);

    // ---- the stars: every one to kFaintest, by its Hipparcos number
    struct Raw {
        int hip = 0;
        double ra = 0, dec = 0;   // degrees
        double mag = 0;
        std::optional<double> bv;
    };
    std::unordered_map<int, Raw> catalogue;
    std::map<std::pair<double, double>, std::vector<int>> byPlace;   // a place, to the last digit: who is there
    for (const QJsonValue f : starsFile.object().value("features").toArray()) {
        const QJsonObject feature = f.toObject();
        const QJsonArray where = feature.value("geometry").toObject().value("coordinates").toArray();
        const QJsonObject p = feature.value("properties").toObject();
        Raw s;
        s.hip = feature.value("id").toVariant().toInt();
        const double lon = angle(where.at(0)), lat = angle(where.at(1));
        s.ra = wrap360(lon);
        s.dec = lat;
        s.mag = number(p.value("mag")).value_or(99);
        s.bv = number(p.value("bv"));
        if (!catalogue.emplace(s.hip, s).second) return failure(QString("HIP %1 is in stars.8.json twice").arg(s.hip));
        byPlace[{lon, lat}].push_back(s.hip);
    }
    if (catalogue.empty()) return failure("stars.8.json has no stars");

    // ---- the lines: each corner is a star's place, to the last digit
    struct Figure {
        QString abbreviation;
        std::vector<std::pair<int, int>> segments;
    };
    std::vector<Figure> figures;
    std::set<int> lineStars;
    for (const QJsonValue f : linesFile.object().value("features").toArray()) {
        const QJsonObject feature = f.toObject();
        Figure figure{feature.value("id").toString(), {}};
        for (const QJsonValue part : feature.value("geometry").toObject().value("coordinates").toArray()) {
            std::vector<int> corners;
            for (const QJsonValue corner : part.toArray()) {
                const double lon = angle(corner.toArray().at(0)), lat = angle(corner.toArray().at(1));
                const auto here = byPlace.find({lon, lat});
                if (here == byPlace.end())
                    return failure(QString("a corner of %1's lines, %2 %3, is no star's place").arg(figure.abbreviation).arg(lon).arg(lat));
                corners.push_back(*std::min_element(here->second.begin(), here->second.end(),
                                                    [&](int a, int b) { return catalogue[a].mag < catalogue[b].mag; }));
            }
            auto& seg = figure.segments;
            for (std::size_t i = 1; i < corners.size(); ++i) {
                const int a = corners[i - 1], b = corners[i];
                if (a != b && std::find(seg.begin(), seg.end(), std::pair(a, b)) == seg.end() &&
                    std::find(seg.begin(), seg.end(), std::pair(b, a)) == seg.end())
                    seg.push_back({a, b});
            }
        }
        for (const auto& [a, b] : figure.segments) lineStars.insert(a), lineStars.insert(b);
        figures.push_back(std::move(figure));
    }

    std::vector<const Raw*> chosen;
    for (const auto& [hip, s] : catalogue)
        if (s.mag <= kFaintest || lineStars.count(hip)) chosen.push_back(&s);
    std::sort(chosen.begin(), chosen.end(), [](const Raw* a, const Raw* b) { return std::tie(a->mag, a->hip) < std::tie(b->mag, b->hip); });   // brightest first
    if (chosen.size() > 65535) return failure("more stars than a 16-bit index reaches");
    std::unordered_map<int, std::uint16_t> index;
    for (std::size_t i = 0; i < chosen.size(); ++i) index[chosen[i]->hip] = static_cast<std::uint16_t>(i);

    // ---- their names (the IAU's) and designations
    const std::map<int, IauName> names = iauNames(QString::fromUtf8(files["IAU-CSN.txt"]), error);
    if (!error.isEmpty()) return failure(error);
    const QJsonObject entries = designationsFile.object();
    auto cat = std::make_unique<analysis::StarCatalogue>();
    int named = 0;
    cat->stars.reserve(chosen.size());
    for (const Raw* s : chosen) {
        analysis::Star star;
        star.ra = s->ra / 15.0;
        star.dec = s->dec;
        star.magnitude = static_cast<float>(s->mag);
        star.colour = s->bv ? static_cast<float>(*s->bv) : analysis::kNoColour;
        star.hip = s->hip;
        if (const auto n = names.find(s->hip); n != names.end()) {
            const double off = separation(s->ra, s->dec, n->second.ra, n->second.dec);
            if (off > 0.05)
                return failure(QString("%1 (HIP %2) is %3° from where the IAU's list has it").arg(n->second.name).arg(s->hip).arg(off, 0, 'f', 3));
            star.nameAt = cat->text(n->second.name.toStdString());
            ++named;
        }
        star.designationAt = cat->text(designation(entries.value(QString::number(s->hip)).toObject()).toStdString());
        cat->stars.push_back(star);
    }

    // ---- the constellations: a name, where to write it, and its lines
    std::map<QString, std::vector<QJsonObject>> labels;
    for (const QJsonValue f : labelsFile.object().value("features").toArray()) labels[f.toObject().value("id").toString()].push_back(f.toObject());
    std::map<QString, std::size_t> seen;
    for (const Figure& figure : figures) {
        const std::size_t nth = seen[figure.abbreviation]++;   // (Serpens is two, in the same order in both files)
        const auto label = labels.find(figure.abbreviation);
        if (label == labels.end() || nth >= label->second.size())
            return failure("constellations.json has no name for " + figure.abbreviation + "'s lines");
        const QJsonObject& l = label->second[nth];
        const QJsonArray where = l.value("geometry").toObject().value("coordinates").toArray();
        analysis::Constellation c;
        c.labelRa = wrap360(angle(where.at(0))) / 15.0;
        c.labelDec = angle(where.at(1));
        c.rank = l.value("properties").toObject().value("rank").toVariant().toInt();
        c.firstLine = static_cast<std::uint16_t>(cat->lines.size());
        c.lineCount = static_cast<std::uint16_t>(figure.segments.size());
        for (const auto& [a, b] : figure.segments) cat->lines.push_back({index[a], index[b]});
        cat->constellationTexts.push_back({cat->text(figure.abbreviation.toStdString()),
                                           cat->text(text(l.value("properties").toObject(), "name").toStdString())});
        cat->constellations.push_back(c);
    }
    for (const auto& [abbreviation, list] : labels)
        if (seen[abbreviation] != list.size()) return failure(abbreviation + " has a name but no lines");

    BuiltStars out;
    const QLocale en(QLocale::English);
    out.summary = QString("%1 stars, %2 named, %3 lines in %4 constellations")
                      .arg(en.toString(static_cast<qlonglong>(cat->stars.size())))
                      .arg(named)
                      .arg(cat->lines.size())
                      .arg(cat->constellations.size());
    out.catalogue = std::move(cat);
    return out;
}

// ------------------------------------------------------------------------------------------------ the files

StarCatalogueFiles& StarCatalogueFiles::stars() {
    static auto* one = new StarCatalogueFiles;   // (never deleted: a load still running at exit may post to it)
    return *one;
}

QList<CatalogueFile> StarCatalogueFiles::published() {
    return {
        {"stars.8.json", QUrl(kD3 + "stars.8.json"), "e3ec6cde89bae0dde064d91c1edb9ec53c3c40d5c12fdf5d30f9a4de5dbc2143"},
        {"starnames.json", QUrl(kD3 + "starnames.json"), "19c84bc885f8a97c3b8e1f6a380084c575a9758dedfe35256e911a823ec3a695"},
        {"constellations.json", QUrl(kD3 + "constellations.json"), "ab4ae692027cbc042c0d6791a84456a65eb7c55656107fd00c58ff6e55d4d8b2"},
        {"constellations.lines.json", QUrl(kD3 + "constellations.lines.json"), "294f66bef5d5cf50b1e17f16d2efa1d97a15131612c68dd935adef6e7373e13c"},
        // (the list as it was on 2026-12-05, "Last updated 2022-04-04": its address always has the newest one, which
        // is refused until its hash is put here)
        {"IAU-CSN.txt", QUrl("https://www.pas.rochester.edu/~emamajek/WGSN/IAU-CSN.txt"), "84fac0c90f1b19abc491c2793469e0caa7b003ad1bc93a790ca41147010d0eb0"},
    };
}

StarCatalogueFiles::StarCatalogueFiles() : sources_(published()) {}

QString StarCatalogueFiles::folder() const {
    if (!folder_.isEmpty()) return folder_;
    const QString env = qEnvironmentVariable("SLOPCAP_CATALOGUES");
    const QString root = env.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/catalogues" : env;
    return root + "/stars";
}

bool StarCatalogueFiles::downloaded() const {
    for (const auto& f : sources_)
        if (!QFile::exists(folder() + "/" + f.name)) return false;
    return true;
}

void StarCatalogueFiles::say(const QString& state) {
    state_ = state;
    emit changed();
}

void StarCatalogueFiles::use(BuiltStars built, const QString& where) {
    if (!built.catalogue) {
        say(where + built.error);
        return;
    }
    analysis::installStars(std::move(built.catalogue));
    say("In use: " + built.summary);
}

namespace {

/// The files from the folder, each checked against its hash; why not, when one is missing or isn't the published one.
QMap<QString, QByteArray> readChecked(const QString& folder, const QList<CatalogueFile>& sources, QString& error) {
    QMap<QString, QByteArray> files;
    for (const auto& f : sources) {
        QFile file(folder + "/" + f.name);
        if (!file.open(QIODevice::ReadOnly)) {
            error = f.name + " is missing";
            return {};
        }
        const QByteArray data = file.readAll();
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() != f.sha256) {
            error = f.name + " isn't the published file";
            return {};
        }
        files[f.name] = data;
    }
    return files;
}

}  // namespace

bool StarCatalogueFiles::load() {
    if (!downloaded()) return false;
    QString error;
    const auto files = readChecked(folder(), sources_, error);
    if (!error.isEmpty()) {
        say("Can't be used: " + error + ". Download it again.");
        return false;
    }
    use(buildStars(files), "Can't be used: ");
    return installed();
}

void StarCatalogueFiles::loadInBackground() {
    if (!downloaded() || busy_) return;
    busy_ = true;
    say("Loading…");
    QPointer<StarCatalogueFiles> self(this);
    std::thread([self, folder = folder(), sources = sources_] {
        QString error;
        const auto files = readChecked(folder, sources, error);
        auto built = std::make_shared<BuiltStars>(error.isEmpty() ? buildStars(files) : failure(error + ". Download it again."));
        QMetaObject::invokeMethod(&StarCatalogueFiles::stars(), [self, built] {
            if (!self) return;
            self->busy_ = false;
            self->use(std::move(*built), "Can't be used: ");
        }, Qt::QueuedConnection);
    }).detach();
}

void StarCatalogueFiles::download() {
    if (busy_) return;
    busy_ = true;
    fetched_.clear();
    next_ = 0;
    if (!net_) net_ = new QNetworkAccessManager(this);
    fetchNext();
}

void StarCatalogueFiles::fetchNext() {
    if (next_ >= sources_.size()) {
        // every file is here and as published: into the folder, then in use
        QDir().mkpath(folder());
        for (auto it = fetched_.cbegin(); it != fetched_.cend(); ++it) {
            QSaveFile f(folder() + "/" + it.key());
            if (!f.open(QIODevice::WriteOnly) || f.write(it.value()) != it.value().size() || !f.commit()) {
                failed("can't write " + it.key() + " in " + QDir::toNativeSeparators(folder()));
                return;
            }
        }
        busy_ = false;
        use(buildStars(fetched_), "Downloaded, but can't be used: ");
        fetched_.clear();
        return;
    }
    const CatalogueFile f = sources_[next_];
    say(QString("Downloading %1 of %2: %3…").arg(next_ + 1).arg(sources_.size()).arg(f.name));
    QNetworkRequest request(f.url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(120000);
    QNetworkReply* reply = net_->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, f] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            failed(f.name + ": " + reply->errorString());
            return;
        }
        const QByteArray data = reply->readAll();
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() != f.sha256) {
            failed(f.name + " isn't the file SlopCap knows (its publisher may have changed it)");
            return;
        }
        fetched_[f.name] = data;
        ++next_;
        fetchNext();
    });
}

void StarCatalogueFiles::failed(const QString& why) {
    busy_ = false;
    fetched_.clear();
    say("Download failed: " + why + (installed() ? ". The catalogue in use stays." : "."));
}

void StarCatalogueFiles::remove() {
    if (busy_) return;
    for (const auto& f : sources_) QFile::remove(folder() + "/" + f.name);
    QDir().rmdir(folder());
    analysis::installStars(nullptr);
    say("Not downloaded");
}

// ------------------------------------------------------------------------------------------------ the Options section

CataloguesBox::CataloguesBox(QWidget* parent) : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    v->addWidget(theme::section("Catalogues"));
    v->addWidget(theme::label("Stars", ""));
    auto* what = theme::label(
        "For the Sky page and Framing: every star to magnitude 6.5, the names of the bright ones and the constellations. "
        "It isn't part of SlopCap: about 6 MB from its publishers, downloaded when you ask and kept on this computer. "
        "The stars are d3-celestial's (Olaf Frohn, BSD license), taken from XHIP, a compilation built on ESA's Hipparcos "
        "mission; the names are the IAU's (Creative Commons Attribution). Whether their terms suit your use is for you "
        "to judge. Without it the Sky page shows the Sun, the Moon and the planets.",
        "dim");
    what->setWordWrap(true);
    v->addWidget(what);
    state_ = theme::label("", "mono");
    state_->setWordWrap(true);
    state_->setAccessibleName("Star catalogue");
    v->addWidget(state_);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    download_ = theme::button("Download");
    download_->setToolTip("Downloads the files from d3-celestial on GitHub and from the IAU's list at the University of "
                          "Rochester, checks each, and puts the stars in use");
    remove_ = theme::button("Delete");
    remove_->setToolTip("Deletes the downloaded files; the Sky page goes back to the Sun, the Moon and the planets");
    buttons->addWidget(download_);
    buttons->addWidget(remove_);
    buttons->addStretch(1);
    v->addLayout(buttons);

    auto& files = StarCatalogueFiles::stars();
    connect(download_, &QPushButton::clicked, &files, &StarCatalogueFiles::download);
    connect(remove_, &QPushButton::clicked, &files, &StarCatalogueFiles::remove);
    connect(&files, &StarCatalogueFiles::changed, this, &CataloguesBox::refresh);
    refresh();
}

void CataloguesBox::refresh() {
    const auto& files = StarCatalogueFiles::stars();
    QString state = files.state();
    if (state.isEmpty()) state = files.installed() ? "In use" : files.downloaded() ? "Downloaded, not loaded yet" : "Not downloaded";
    state_->setText(state);
    const bool wrong = state.startsWith("Download failed") || state.contains("can't be used", Qt::CaseInsensitive);
    theme::setStyleIfChanged(state_, wrong ? QString("color: %1;").arg(theme::kRecText.name()) : QString());
    download_->setEnabled(!files.busy());
    download_->setText(files.installed() || files.downloaded() ? "Download again" : "Download");
    remove_->setEnabled(!files.busy() && (files.downloaded() || files.installed()));
}

}  // namespace slopcap::app
