#include "app/solve_catalogue.hpp"

#include "app/background.hpp"
#include "app/theme.hpp"
#include "io/fits_table.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <chrono>
#include <filesystem>

namespace slopcap::app {

namespace {

struct Made {
    std::shared_ptr<const analysis::SolveIndex> index;
    QString error, summary;
};

std::filesystem::path fsPath(const QString& p) { return std::filesystem::path(p.toStdU16String()); }

QString inUse(const analysis::SolveIndex& ix, const QString& how, double seconds) {
    const QLocale c(QLocale::English);
    return QString("In use: %1 stars, %2 quads (%3 MB), %4 in %5 s")
        .arg(c.toString(static_cast<qulonglong>(ix.stars())), c.toString(static_cast<qulonglong>(ix.quads())))
        .arg(ix.bytes() / 1'000'000)
        .arg(how)
        .arg(seconds, 0, 'f', 1);
}

/// The index kept beside the file by an earlier run, when there is one and it reads back whole (0.1 s on the NUC).
/// Else the file is read and checked, the index made from it (5 s there, most of the cores) and kept for the next
/// start: written under another name and then renamed, so that one cut short is never read, and the ones another
/// recipe or file made deleted.
Made make(const QString& path, const QString& kept, const QByteArray& sha256) {
    Made m;
    const auto t0 = std::chrono::steady_clock::now();
    const auto since = [&t0] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    if (QFile::exists(kept)) {
        if (auto ix = analysis::SolveIndex::load(fsPath(kept)); ix && !ix->empty()) {
            m.index = std::make_shared<analysis::SolveIndex>(std::move(*ix));
            m.summary = inUse(*m.index, "read", since());
            return m;
        }
        QFile::remove(kept);   // cut short, or not this version's: made again
    }
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            m.error = "the file is missing: download it again";
            return m;
        }
        QCryptographicHash h(QCryptographicHash::Sha256);
        if (!h.addData(&f) || h.result().toHex() != sha256) {
            m.error = "the file isn't the published one: download it again";
            return m;
        }
    }
    std::string err;
    const auto table = fits::readTable(std::filesystem::path(path.toStdU16String()), {}, &err);
    const fits::Column *ra = table ? table->column("RA") : nullptr, *dec = table ? table->column("DEC") : nullptr,
                       *mag = table ? table->column("MAG") : nullptr;
    if (!ra || !dec || !mag) {
        m.error = "the file can't be read (" + QString::fromStdString(err.empty() ? "no RA, DEC and MAG columns" : err) + "): download it again";
        return m;
    }
    auto index = std::make_shared<analysis::SolveIndex>(analysis::SolveIndex::build(table->doubles(*ra), table->doubles(*dec), table->floats(*mag)));
    m.summary = inUse(*index, "made", since());
    const QString part = kept + QString(".part%1").arg(QCoreApplication::applicationPid());
    std::string why;
    bool keptNow = index->save(fsPath(part), &why);
    if (keptNow) {
        QFile::remove(kept);
        keptNow = QFile::rename(part, kept);
        if (!keptNow) why = "can't rename " + QDir::toNativeSeparators(part).toStdString();
    }
    if (keptNow) {
        const QDir folder = QFileInfo(kept).dir();
        for (const QString& old : folder.entryList({"solve-index-*"}, QDir::Files))
            if (old != QFileInfo(kept).fileName()) QFile::remove(folder.filePath(old));
    } else {
        QFile::remove(part);
        m.summary += " (not kept for the next start: " + QString::fromStdString(why) + ")";
    }
    m.index = std::move(index);
    return m;
}

}  // namespace

SolveCatalogue& SolveCatalogue::tycho2() {
    static auto* c = new SolveCatalogue;   // never destroyed: its thread may still be making the index at the end
    return *c;
}

CatalogueFile SolveCatalogue::published() {
    return {"tycho2-cut.fits", QUrl("https://data.astrometry.net/tycho2-cut.fits"),
            "df742a9136b0b55a55753e1184e96fb4f100ab9665feee1a88ca824eded15ff0"};
}

SolveCatalogue::SolveCatalogue() : source_(published()) {}

SolveCatalogue::~SolveCatalogue() = default;

QString SolveCatalogue::folder() const {
    if (!folder_.isEmpty()) return folder_;
    const QString env = qEnvironmentVariable("SLOPCAP_CATALOGUES");
    const QString root = env.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/catalogues" : env;
    return root + "/tycho2";
}

QString SolveCatalogue::file() const { return folder() + "/" + source_.name; }

QString SolveCatalogue::indexFile() const {
    return folder() + QString("/solve-index-r%1-%2.bin").arg(analysis::SolveIndex::kRecipe).arg(QString::fromLatin1(source_.sha256.left(16)));
}

bool SolveCatalogue::downloaded() const { return QFile::exists(file()); }

void SolveCatalogue::forget() {
    if (building_) return;
    {
        const std::lock_guard lock(mutex_);
        index_.reset();
    }
    say({});
}

std::shared_ptr<const analysis::SolveIndex> SolveCatalogue::index() const {
    const std::lock_guard lock(mutex_);
    return index_;
}

void SolveCatalogue::say(const QString& state) {
    state_ = state;
    emit changed();
}

void SolveCatalogue::prepare() {
    if (index() || building_ || downloading_ || !downloaded()) return;
    building_ = true;
    say(QFile::exists(indexFile()) ? "Reading the index…" : "Making the index…");
    auto made = std::make_shared<Made>();
    inBackground(this, [made, path = file(), kept = indexFile(), sha = source_.sha256] { *made = make(path, kept, sha); }, [this, made] {
        building_ = false;
        if (!made->index) {
            qInfo().noquote() << "plate solving: Tycho-2 can't be used: " + made->error;
            say("Can't be used: " + made->error);
            return;
        }
        {
            const std::lock_guard lock(mutex_);
            index_ = made->index;
        }
        qInfo().noquote() << "plate solving: Tycho-2 " + made->summary;
        say(made->summary);
        emit ready();
    });
}

bool SolveCatalogue::prepareNow() {
    if (index()) return true;
    if (!downloaded()) return false;
    Made made = make(file(), indexFile(), source_.sha256);
    if (!made.index) {
        say("Can't be used: " + made.error);
        return false;
    }
    {
        const std::lock_guard lock(mutex_);
        index_ = made.index;
    }
    say(made.summary);
    emit ready();
    return true;
}

void SolveCatalogue::download() {
    if (busy()) return;
    if (!net_) net_ = new QNetworkAccessManager(this);
    if (!QDir().mkpath(folder())) {
        say("Download failed: can't make " + QDir::toNativeSeparators(folder()));
        return;
    }
    out_ = std::make_unique<QSaveFile>(file());
    if (!out_->open(QIODevice::WriteOnly)) {
        say("Download failed: can't write in " + QDir::toNativeSeparators(folder()));
        out_.reset();
        return;
    }
    hash_ = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    downloading_ = true;
    say("Downloading…");
    QNetworkRequest request(source_.url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(120000);   // (nothing for two minutes: given up)
    reply_ = net_->get(request);
    connect(reply_, &QNetworkReply::readyRead, this, [this] {
        const QByteArray chunk = reply_->readAll();
        hash_->addData(chunk);
        if (out_->write(chunk) != chunk.size()) reply_->abort();
    });
    connect(reply_, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64 total) {
        say(total > 0 ? QString("Downloading: %1 of %2 MB").arg(got / 1'000'000).arg(total / 1'000'000)
                      : QString("Downloading: %1 MB").arg(got / 1'000'000));
    });
    QNetworkReply* r = reply_;
    connect(reply_, &QNetworkReply::finished, this, [this, r] { finished(r); });
}

void SolveCatalogue::finished(QNetworkReply* reply) {
    reply->deleteLater();
    reply_ = nullptr;
    downloading_ = false;
    QString why;
    if (reply->error() == QNetworkReply::OperationCanceledError) why = "cancelled";
    else if (reply->error() != QNetworkReply::NoError) why = reply->errorString();
    else {
        const QByteArray rest = reply->readAll();
        hash_->addData(rest);
        if (out_->write(rest) != rest.size()) why = "can't write " + QDir::toNativeSeparators(file()) + " (is the disk full?)";
        else if (hash_->result().toHex() != source_.sha256) why = "it isn't the file SlopCap knows (its publisher may have changed it)";
    }
    if (!why.isEmpty()) {
        out_->cancelWriting();
        out_.reset();
        say("Download failed: " + why + (index() ? ". The index in use stays." : "."));
        return;
    }
    if (!out_->commit()) {
        out_.reset();
        say("Download failed: can't write " + QDir::toNativeSeparators(file()) + " (is the disk full?)");
        return;
    }
    out_.reset();
    {
        const std::lock_guard lock(mutex_);
        index_.reset();   // made again from the new file
    }
    say("Downloaded");
    prepare();
}

void SolveCatalogue::cancel() {
    if (reply_) reply_->abort();
}

void SolveCatalogue::remove() {
    if (downloading_) cancel();
    if (building_) return;
    QFile::remove(file());
    const QDir dir(folder());
    for (const QString& kept : dir.entryList({"solve-index-*"}, QDir::Files)) QFile::remove(dir.filePath(kept));
    QDir().rmdir(folder());
    {
        const std::lock_guard lock(mutex_);
        index_.reset();
    }
    say("Not downloaded");
}

// ------------------------------------------------------------------------------------------------ the Options section

SolveCatalogueBox::SolveCatalogueBox(QWidget* parent) : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    v->addWidget(theme::label("Plate-solving stars", ""));
    auto* what = theme::label(
        "For plate solving (the Plate solve page) and guiding with the second camera: Tycho-2, 2.5 million stars to about "
        "magnitude 12 from ESA's Hipparcos mission (Høg et al. 2000), as astrometry.net publishes it. It isn't part of "
        "SlopCap: one file of 82 MB from data.astrometry.net, downloaded when you ask and kept on this computer, with the "
        "solver's index made from it at the first solve (about 100 MB, kept beside it so the next start needn't make it "
        "again). It solves "
        "pictures from about 0.4° to 20° across: a guide scope's, a finder's, a short refractor's. Whether its terms suit "
        "your use is for you to judge.",
        "dim");
    what->setWordWrap(true);
    v->addWidget(what);
    state_ = theme::label("", "mono");
    state_->setWordWrap(true);
    state_->setAccessibleName("Plate-solving stars");
    v->addWidget(state_);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    download_ = theme::button("Download");
    download_->setToolTip("Downloads tycho2-cut.fits (82 MB) from data.astrometry.net, checks it, and makes the solver's index from it");
    remove_ = theme::button("Delete");
    remove_->setToolTip("Deletes the downloaded file and the index made from it; plate solving and the guider's solving stop until it is downloaded again");
    buttons->addWidget(download_);
    buttons->addWidget(remove_);
    buttons->addStretch(1);
    v->addLayout(buttons);

    auto& c = SolveCatalogue::tycho2();
    connect(download_, &QPushButton::clicked, &c, [&c] {
        if (c.downloading()) c.cancel();
        else c.download();
    });
    connect(remove_, &QPushButton::clicked, &c, &SolveCatalogue::remove);
    connect(&c, &SolveCatalogue::changed, this, &SolveCatalogueBox::refresh);
    refresh();
}

void SolveCatalogueBox::refresh() {
    const auto& c = SolveCatalogue::tycho2();
    QString state = c.state();
    if (state.isEmpty()) state = c.index() ? "In use" : c.downloaded() ? "Downloaded: the index is made when it is first needed" : "Not downloaded";
    state_->setText(state);
    const bool wrong = state.startsWith("Download failed") || state.contains("can't be used", Qt::CaseInsensitive);
    theme::setStyleIfChanged(state_, wrong ? QString("color: %1;").arg(theme::kRecText.name()) : QString());
    download_->setEnabled(!c.busy() || c.downloading());
    download_->setText(c.downloading() ? "Cancel" : c.downloaded() ? "Download again" : "Download");
    remove_->setEnabled(!c.busy() && c.downloaded());
}

}  // namespace slopcap::app
