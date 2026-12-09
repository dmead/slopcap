#include "app/solve_catalogue.hpp"

#include "app/theme.hpp"
#include "io/fits_table.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <chrono>
#include <filesystem>
#include <thread>

namespace slopcap::app {

namespace {

struct Made {
    std::shared_ptr<const analysis::SolveIndex> index;
    QString error, summary;
};

/// Reads the file, checks it, and makes the index from it.
Made make(const QString& path, const QByteArray& sha256) {
    Made m;
    const auto t0 = std::chrono::steady_clock::now();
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
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const QLocale c(QLocale::English);
    m.summary = QString("In use: %1 stars, %2 quads (%3 MB), made in %4 s")
                    .arg(c.toString(static_cast<qulonglong>(index->stars())), c.toString(static_cast<qulonglong>(index->quads())))
                    .arg(index->bytes() / 1'000'000)
                    .arg(seconds, 0, 'f', 1);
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

bool SolveCatalogue::downloaded() const { return QFile::exists(file()); }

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
    say("Making the index…");
    QPointer<SolveCatalogue> self(this);
    std::thread([self, path = file(), sha = source_.sha256] {
        auto made = std::make_shared<Made>(make(path, sha));
        QMetaObject::invokeMethod(&SolveCatalogue::tycho2(), [self, made] {
            if (!self) return;
            self->building_ = false;
            if (!made->index) {
                self->say("Can't be used: " + made->error);
                return;
            }
            {
                const std::lock_guard lock(self->mutex_);
                self->index_ = made->index;
            }
            self->say(made->summary);
            emit self->ready();
        }, Qt::QueuedConnection);
    }).detach();
}

bool SolveCatalogue::prepareNow() {
    if (index()) return true;
    if (!downloaded()) return false;
    Made made = make(file(), source_.sha256);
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
        "SlopCap: one file of 82 MB from data.astrometry.net, downloaded when you ask and kept on this computer. It solves "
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
    remove_->setToolTip("Deletes the downloaded file; plate solving and the guider's solving stop until it is downloaded again");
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
