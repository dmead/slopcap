// The rail's Session page (under Review): what has been recorded, read back from the recording folder. Every
// recording is a .ser with a .txt of notes beside it (docs/files-and-logs.md); the page lists them newest first with
// what one wants to know at the telescope before going on: when, which target and filter, how many frames at what
// rate, how many were dropped (in red: a recording with drops is a reason to look at the disk or the cable), how
// long and how big. Picking one shows its notes in full. Tonight's are shown at first (since the last noon), or the
// last week's, or everything in the folder. Nothing here changes a file: the buttons open the folder and the notes
// in the system's own programs.
// The page reads the folder when it is opened and when a recording ends, never while it isn't showing.
#pragma once

#include <QDateTime>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>
#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace slopcap::app {

/// A recording, as its notes describe it.
struct Recording {
    QString path;                 ///< the .ser
    QString name;                 ///< its name without the extension
    QDateTime start;              ///< UTC: the notes' Start(UT), else when the file was last written
    QString target, filter, camera, roi, error;
    qint64 frames = -1;           ///< -1: not known (a .ser without notes: it was cut short, or is someone else's)
    double seconds = 0, fps = 0;
    qint64 droppedCamera = 0, droppedDisk = 0;
    qint64 bytes = 0;
    double exposureUs = 0, gain = -1;   ///< as recorded; 0 and -1: not in the notes
    bool hasNotes = false;
    QList<QPair<QString, QString>> notes;   ///< every line of the notes, in their order
};

/// The recordings in a folder (not in folders inside it), newest first; at most `most`.
QList<Recording> recordingsIn(const QString& folder, int most = 2000);

class SessionPage : public QWidget {
    Q_OBJECT
public:
    enum Span { Tonight = 0, Week = 1, Everything = 2 };

    explicit SessionPage(QWidget* parent = nullptr);
    void setFolder(const QString& folder);   ///< the recording folder (read when the page shows)
    void refresh();                          ///< read the folder again, if the page is showing
    /// (tests) what opens a folder or a file; the system's programs unless told otherwise.
    void setOpener(std::function<bool(const QUrl&)> open) { open_ = std::move(open); }

    int count() const;                       ///< rows in the list
    QString cell(int row, const QString& column) const;   ///< a cell's text, by its column's heading
    QString summary() const;                 ///< the line over the list
    QString details() const;                 ///< the picked recording's notes, as shown
    QTableWidget* table() const { return table_; }

protected:
    void showEvent(QShowEvent* e) override;

private:
    void load();
    void showPicked();
    QString folder_;
    QList<Recording> shown_;
    std::function<bool(const QUrl&)> open_;
    QLabel* where_ = nullptr;
    QLabel* summary_ = nullptr;
    QComboBox* span_ = nullptr;
    QTableWidget* table_ = nullptr;
    QLabel* pickedName_ = nullptr;
    QPlainTextEdit* notes_ = nullptr;
    QPushButton* openFolder_ = nullptr;
    QPushButton* openNotes_ = nullptr;
};

}  // namespace slopcap::app
