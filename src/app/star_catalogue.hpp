// The star catalogue as an optional download (Options → Catalogues), as N.I.N.A. does with its optional databases: the
// stars are other people's data (analysis/stars.hpp says whose), so SlopCap doesn't carry them. A user who wants them
// downloads the files from their publishers; SlopCap checks each against the SHA-256 recorded here, keeps them in its
// own folder, and builds the tables from them (as tools/stars/make_stars.py did) when they arrive and at each start.
// third_party/stars/README.md lists the files, their licenses and what is done to them.
#pragma once

#include "analysis/stars.hpp"

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QWidget>

#include <memory>

class QLabel;
class QNetworkAccessManager;
class QPushButton;

namespace slopcap::app {

/// One of the catalogue's files: its name in the folder, where it is downloaded from, and its SHA-256 (hex).
struct CatalogueFile {
    QString name;
    QUrl url;
    QByteArray sha256;
};

/// A catalogue made from the files, or why none could be: a file missing or not what it should be.
struct BuiltStars {
    std::unique_ptr<analysis::StarCatalogue> catalogue;
    QString error;     ///< empty when it was made
    QString summary;   ///< "8,876 stars, 339 named, 743 lines in 89 constellations"
};

/// Builds the tables from the files' contents, by name (the five of StarCatalogueFiles::published()). Their hashes
/// are not checked here: the files' owner has done that.
BuiltStars buildStars(const QMap<QString, QByteArray>& files);

/// The catalogue's files on this computer, their download, and the catalogue in use (analysis::installStars). One per
/// program: stars().
class StarCatalogueFiles : public QObject {
    Q_OBJECT
public:
    static StarCatalogueFiles& stars();
    static QList<CatalogueFile> published();   ///< where the publishers have the files, and what each must be

    /// Where the files are kept: the application's data folder (or $SLOPCAP_CATALOGUES), catalogues/stars.
    QString folder() const;
    bool downloaded() const;   ///< every file is in the folder
    bool busy() const { return busy_; }
    bool installed() const { return !analysis::stars().empty(); }
    QString state() const { return state_; }   ///< what the Options page says: not downloaded, downloading, in use, or what went wrong

    /// At the start: builds the catalogue from the files in the folder, if they are there, on a thread of its own
    /// (it takes a moment), and puts it in use.
    void loadInBackground();
    /// The same, here and now (tests).
    bool load();
    /// Downloads every file, checks each, and only when all are as they should be puts them in the folder and the
    /// catalogue in use. Nothing changes on a failure.
    void download();
    /// Deletes the files and takes the catalogue out of use.
    void remove();

    /// (tests) where to download from instead, and the folder to keep them in
    void setSources(QList<CatalogueFile> files) { sources_ = std::move(files); }
    void setFolder(const QString& folder) { folder_ = folder; }

signals:
    void changed();   ///< the state, or the catalogue in use

private:
    StarCatalogueFiles();
    void fetchNext();
    void failed(const QString& why);
    void say(const QString& state);
    void use(BuiltStars built, const QString& where);

    QList<CatalogueFile> sources_;
    QString folder_;
    QNetworkAccessManager* net_ = nullptr;
    QMap<QString, QByteArray> fetched_;   ///< the files downloaded so far, by name
    int next_ = 0;
    bool busy_ = false;
    QString state_;
};

/// The Catalogues section of the Options page: each optional catalogue with what it is, whose, its size, its state,
/// and Download / Delete.
class CataloguesBox : public QWidget {
    Q_OBJECT
public:
    explicit CataloguesBox(QWidget* parent = nullptr);

private:
    void refresh();
    QLabel* state_ = nullptr;
    QPushButton* download_ = nullptr;
    QPushButton* remove_ = nullptr;
};

}  // namespace slopcap::app
