// The plate solver's stars as an optional download (Options → Catalogues), as the Sky page's are (app/star_catalogue.hpp
// says why SlopCap carries no star data): Tycho-2 (Høg et al. 2000, from ESA's Hipparcos mission: 2.5 million stars to
// about magnitude 12, every part of the sky), as astrometry.net publishes it in one file, tycho2-cut.fits, 82 MB. It is
// checked against the SHA-256 recorded here and kept on this computer.
//
// The solver's index (analysis/solve_index.hpp) is made from it when a solve or the guider first wants it, on a thread
// of its own (5 s of six cores on the telescope's NUC; about 100 MB of memory), and kept beside it (about as much on
// disk) to be read back at the next start in a tenth of a second; deleted with it. Pictures from about 0.4° to
// 20° across solve with it: a guide scope's, a finder's, a short refractor's. Narrower fields (a long-focus telescope's)
// need fainter stars, which Tycho-2 hasn't.
#pragma once

#include "analysis/solve_index.hpp"
#include "app/star_catalogue.hpp"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QWidget>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

class QLabel;
class QNetworkAccessManager;
class QNetworkReply;
class QPushButton;
class QSaveFile;
class QCryptographicHash;

namespace slopcap::app {

class SolveCatalogue : public QObject {
    Q_OBJECT
public:
    static SolveCatalogue& tycho2();
    static CatalogueFile published();   ///< where astrometry.net has the file, and what it must be

    /// catalogues/tycho2 in the application's data folder (or under $SLOPCAP_CATALOGUES)
    QString folder() const;
    QString file() const;
    /// Where the index made from it is kept: named for the file's published hash and the index's recipe, so that one
    /// made from another file or by another way of making it is never read
    QString indexFile() const;
    bool downloaded() const;
    bool busy() const { return downloading_ || building_; }
    bool downloading() const { return downloading_; }
    QString state() const { return state_; }

    /// The index, once made; nullptr until then (prepare() makes it).
    std::shared_ptr<const analysis::SolveIndex> index() const;
    /// Makes the index from the file in the background if it is downloaded and not made yet; ready() when it is.
    void prepare();
    /// The same, here and now (tests): true when there is an index.
    bool prepareNow();

    /// Downloads the file into the folder, checking it as it comes; nothing changes on a failure or when cancelled.
    void download();
    void cancel();
    /// Deletes the file, and the index with it.
    void remove();

    /// (tests) where to download from instead, and the folder to keep it in
    void setSource(CatalogueFile f) { source_ = std::move(f); }
    void setFolder(const QString& folder) { folder_ = folder; }
    /// (tests) lets go of the index, as a new start would; the file and the index kept beside it stay
    void forget();

signals:
    void changed();   ///< the state, the download's progress, or the index
    void ready();     ///< the index is made

private:
    SolveCatalogue();
    ~SolveCatalogue() override;
    void say(const QString& state);
    void finished(QNetworkReply* reply);

    CatalogueFile source_;
    QString folder_;
    QString state_;
    QNetworkAccessManager* net_ = nullptr;
    QNetworkReply* reply_ = nullptr;
    std::unique_ptr<QSaveFile> out_;
    std::unique_ptr<QCryptographicHash> hash_;
    bool downloading_ = false, building_ = false;
    mutable std::mutex mutex_;
    std::shared_ptr<const analysis::SolveIndex> index_;
};

/// The stars for narrow fields (a long-focus telescope's: the Cocoon at 1680 mm is 23′ across, M27 at 3 m 13′), too
/// faint for Tycho-2: astrometry.net's 5200 series (Gaia DR2 with Tycho-2), one file per quad size and per one of 48
/// parts of the sky (HEALPix, Nside 2), 6 MB to 330 MB each. Downloaded for a place and a field: the parts of the sky
/// within a few degrees of it, at the quad sizes that suit the field (35 to 65 % of it), into catalogues/gaia. A file
/// is checked by reading it whole (astrometry.net publishes no hashes for them); each is read into an index of its
/// own when solving first needs it (a few tenths of a second).
class GaiaTiles : public QObject {
    Q_OBJECT
public:
    static GaiaTiles& tiles();
    static QUrl urlOf(const QString& name);   ///< where astrometry.net has a file
    /// The parts of the sky (HEALPix, Nside 2, numbered as astrometry.net does) within `radiusDeg` of a place (J2000).
    static std::vector<int> partsAround(double raDeg, double decDeg, double radiusDeg);
    /// The quad sizes (5200 + this) that suit a field this many arcminutes across.
    static std::vector<int> scalesFor(double fieldArcmin);
    static QString fileName(int scale, int part);   ///< "index-5204-12.fits"

    QString folder() const;
    QStringList files() const;     ///< downloaded, by name
    qint64 bytes() const;          ///< all of them
    bool busy() const { return downloading_ || loading_; }
    bool downloading() const { return downloading_; }
    QString state() const { return state_; }

    /// The files a place and field need that aren't here yet, and their total size where known (0 before asking).
    QStringList missing(double raDeg, double decDeg, double fieldArcmin) const;
    /// Downloads those, one after another (Cancel stops it; what has come down stays).
    void download(double raDeg, double decDeg, double fieldArcmin);
    void cancel();
    void removeAll();

    /// The indexes made from the files, for the solver; made when first asked for (prepare()) and again after a change.
    std::vector<std::shared_ptr<const analysis::SolveIndex>> indexes() const;
    void prepare();
    bool prepareNow();   ///< (tests)
    bool ready() const;  ///< every file here has its index

    void setFolder(const QString& folder) { folder_ = folder; }   ///< (tests)
    void setSource(std::function<QUrl(const QString&)> url) { url_ = std::move(url); }   ///< (tests)

signals:
    void changed();

private:
    GaiaTiles();
    ~GaiaTiles() override;
    void fetchNext();
    void say(const QString& s);

    QString folder_, state_;
    std::function<QUrl(const QString&)> url_;
    QNetworkAccessManager* net_ = nullptr;
    QNetworkReply* reply_ = nullptr;
    std::unique_ptr<QSaveFile> out_;
    QStringList queue_;
    int done_ = 0, total_ = 0;
    bool downloading_ = false, loading_ = false;
    mutable std::mutex mutex_;
    std::map<QString, std::shared_ptr<const analysis::SolveIndex>> loaded_;
};

/// Every index plate solving has now: Tycho-2's (when made) and the narrow-field files' (those made).
std::vector<std::shared_ptr<const analysis::SolveIndex>> solveIndexes();

/// The Catalogues section's part for them: what they are, whose, what is here, and Delete.
class GaiaTilesBox : public QWidget {
    Q_OBJECT
public:
    explicit GaiaTilesBox(QWidget* parent = nullptr);

private:
    void refresh();
    QLabel* state_ = nullptr;
    QPushButton* remove_ = nullptr;
};

/// The Catalogues section's part for it: what it is, whose, its size, its state, and Download / Delete (Cancel while it
/// comes down).
class SolveCatalogueBox : public QWidget {
    Q_OBJECT
public:
    explicit SolveCatalogueBox(QWidget* parent = nullptr);

private:
    void refresh();
    QLabel* state_ = nullptr;
    QPushButton* download_ = nullptr;
    QPushButton* remove_ = nullptr;
};

}  // namespace slopcap::app
