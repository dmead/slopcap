#include "app/session_page.hpp"

#include "app/theme.hpp"

#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace slopcap::app {

namespace {

const QStringList kColumns{"Time", "Target", "Filter", "Frames", "Length", "Rate", "Dropped", "Size", "Exposure", "Gain"};

/// "12.5 s", "3 min 20 s".
QString lengthText(double seconds) {
    if (seconds < 60) return QString("%1 s").arg(seconds, 0, 'f', 1);
    const int whole = static_cast<int>(std::lround(seconds));
    return QString("%1 min %2 s").arg(whole / 60).arg(whole % 60);
}

QString sizeText(qint64 bytes) {
    const double gb = static_cast<double>(bytes) / 1e9;
    return gb >= 1 ? QString("%1 GB").arg(gb, 0, 'f', gb >= 10 ? 0 : 1) : QString("%1 MB").arg(static_cast<double>(bytes) / 1e6, 0, 'f', 0);
}

QString exposureText(double us) {
    if (us <= 0) return "—";
    return us < 1000 ? QString("%1 µs").arg(us, 0, 'f', 0) : us < 1e6 ? QString("%1 ms").arg(us / 1000, 0, 'f', us < 10000 ? 2 : 1) : QString("%1 s").arg(us / 1e6, 0, 'f', 2);
}

QString thousands(qint64 v) { return QLocale(QLocale::English).toString(v); }

}  // namespace

QList<Recording> recordingsIn(const QString& folder, int most) {
    QList<Recording> out;
    const QDir dir(folder);
    if (folder.isEmpty() || !dir.exists()) return out;
    const auto files = dir.entryInfoList({"*.ser"}, QDir::Files, QDir::Time);   // newest first, by when they were written
    for (const QFileInfo& ser : files) {
        if (out.size() >= most) break;
        Recording r;
        r.path = ser.absoluteFilePath();
        r.name = ser.completeBaseName();
        r.bytes = ser.size();
        r.start = ser.lastModified().toUTC();
        QFile notes(ser.absolutePath() + "/" + r.name + ".txt");
        if (notes.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream in(&notes);
            while (!in.atEnd()) {
                const QString line = in.readLine();
                const qsizetype eq = line.indexOf('=');
                if (eq <= 0) continue;   // (the title line, and anything that is no KEY=VALUE)
                const QString key = line.left(eq).trimmed(), value = line.mid(eq + 1).trimmed();
                r.notes.append({key, value});
                r.hasNotes = true;
                if (key == "Target") r.target = value;
                else if (key == "Filter") r.filter = value;
                else if (key == "Camera") r.camera = value;
                else if (key == "ROI") r.roi = value;
                else if (key == "Error") r.error = value;
                else if (key == "Frames") r.frames = value.toLongLong();
                else if (key == "Duration") r.seconds = value.section(' ', 0, 0).toDouble();
                else if (key == "FPS") r.fps = value.toDouble();
                else if (key == "Dropped(camera)") r.droppedCamera = value.toLongLong();
                else if (key == "Dropped(disk)") r.droppedDisk = value.toLongLong();
                else if (key == "Exposure") r.exposureUs = value.toDouble();
                else if (key == "Gain") r.gain = value.toDouble();
                else if (key == "Start(UT)") {
                    QDateTime t = QDateTime::fromString(value, Qt::ISODateWithMs);
                    if (t.isValid()) {
                        t.setTimeZone(QTimeZone::UTC);
                        r.start = t;
                    }
                }
            }
        }
        out.append(r);
    }
    std::stable_sort(out.begin(), out.end(), [](const Recording& a, const Recording& b) { return a.start > b.start; });
    return out;
}

SessionPage::SessionPage(QWidget* parent) : QWidget(parent) {
    open_ = [](const QUrl& url) { return QDesktopServices::openUrl(url); };
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(20, 16, 20, 16);
    v->setSpacing(12);

    auto* head = new QHBoxLayout;
    head->setSpacing(10);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(2);
    titles->addWidget(theme::label("Session", "title"));
    where_ = theme::label("", "muted");
    where_->setAccessibleName("Recording folder");
    where_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    titles->addWidget(where_);
    head->addLayout(titles, 1);
    span_ = new QComboBox;
    span_->addItems({"Tonight", "The last 7 days", "Everything in the folder"});
    span_->setAccessibleName("Recordings shown");
    span_->setToolTip("Tonight: since the last noon");
    head->addWidget(span_, 0, Qt::AlignTop);
    auto* again = new QPushButton;
    again->setIcon(theme::refreshIcon());
    again->setAccessibleName("Refresh");
    again->setToolTip("Refresh: read the folder again");
    head->addWidget(again, 0, Qt::AlignTop);
    openFolder_ = theme::button("Open the folder");
    head->addWidget(openFolder_, 0, Qt::AlignTop);
    v->addLayout(head);

    summary_ = theme::label("", "muted");
    summary_->setAccessibleName("Session summary");
    summary_->setWordWrap(true);
    v->addWidget(summary_);

    auto* body = new QHBoxLayout;
    body->setSpacing(16);
    table_ = new QTableWidget(0, static_cast<int>(kColumns.size()));
    table_->setHorizontalHeaderLabels(kColumns);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->setHighlightSections(false);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table_->setAccessibleName("Recordings");
    body->addWidget(table_, 3);

    auto* side = new QVBoxLayout;
    side->setSpacing(8);
    side->addWidget(theme::section("Notes"));
    pickedName_ = theme::label("Pick a recording to see its notes", "muted");
    pickedName_->setWordWrap(true);
    pickedName_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    side->addWidget(pickedName_);
    notes_ = new QPlainTextEdit;
    notes_->setReadOnly(true);
    notes_->setFont(theme::monoFont());
    notes_->setAccessibleName("Recording notes");
    notes_->setStyleSheet(QString("QPlainTextEdit { background: %1; border: 1px solid %2; border-radius: 6px; }").arg(theme::kControl.name(), theme::kControlLine.name()));
    side->addWidget(notes_, 1);
    openNotes_ = theme::button("Open the notes");
    openNotes_->setToolTip("The recording's .txt, in the system's own program for text");
    openNotes_->setEnabled(false);
    side->addWidget(openNotes_);
    auto* sideBox = new QWidget;
    sideBox->setLayout(side);
    sideBox->setMinimumWidth(300);
    sideBox->setMaximumWidth(460);
    body->addWidget(sideBox, 2);
    v->addLayout(body, 1);

    connect(span_, &QComboBox::currentIndexChanged, this, &SessionPage::load);
    connect(again, &QPushButton::clicked, this, &SessionPage::load);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &SessionPage::showPicked);
    connect(openFolder_, &QPushButton::clicked, this, [this] {
        if (!folder_.isEmpty()) open_(QUrl::fromLocalFile(folder_));
    });
    connect(openNotes_, &QPushButton::clicked, this, [this] {
        const int row = table_->currentRow();
        if (row < 0 || row >= shown_.size() || !shown_[row].hasNotes) return;
        const QFileInfo ser(shown_[row].path);
        open_(QUrl::fromLocalFile(ser.absolutePath() + "/" + ser.completeBaseName() + ".txt"));
    });
}

void SessionPage::setFolder(const QString& folder) {
    if (folder == folder_) return;
    folder_ = folder;
    refresh();
}

void SessionPage::refresh() {
    if (isVisible()) load();
}

void SessionPage::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    load();
}

int SessionPage::count() const { return table_->rowCount(); }

QString SessionPage::cell(int row, const QString& column) const {
    const auto at = kColumns.indexOf(column);
    const auto* item = at < 0 ? nullptr : table_->item(row, static_cast<int>(at));
    return item ? item->text() : QString();
}

QString SessionPage::summary() const { return summary_->text(); }
QString SessionPage::details() const { return notes_->toPlainText(); }

void SessionPage::load() {
    where_->setText(folder_.isEmpty() ? QString("No recording folder yet") : QDir::toNativeSeparators(folder_));
    openFolder_->setEnabled(!folder_.isEmpty() && QDir(folder_).exists());
    const QString picked = table_->currentRow() >= 0 && table_->currentRow() < shown_.size() ? shown_[table_->currentRow()].path : QString();
    const QList<Recording> all = recordingsIn(folder_);

    // tonight: since the last noon, by this computer's clock
    const QDateTime now = QDateTime::currentDateTime();
    QDateTime noon(now.date(), QTime(12, 0));
    if (now < noon) noon = noon.addDays(-1);
    const QDateTime since = span_->currentIndex() == Tonight ? noon : span_->currentIndex() == Week ? now.addDays(-7) : QDateTime();
    shown_.clear();
    for (const auto& r : all)
        if (!since.isValid() || r.start >= since.toUTC()) shown_.append(r);

    qint64 frames = 0, bytes = 0;
    int dropped = 0, failed = 0;
    {
        const QSignalBlocker block(table_);
        table_->clearContents();
        table_->setRowCount(static_cast<int>(shown_.size()));
        for (int row = 0; row < shown_.size(); ++row) {
            const Recording& r = shown_[row];
            const QDateTime local = r.start.toLocalTime();
            const qint64 drops = r.droppedCamera + r.droppedDisk;
            if (r.frames > 0) frames += r.frames;
            bytes += r.bytes;
            dropped += drops > 0;
            failed += !r.error.isEmpty();
            const QStringList cells{
                local.date() == now.date() ? local.toString("HH:mm:ss") : QLocale(QLocale::English).toString(local, "d MMM HH:mm"),
                r.target.isEmpty() ? r.name : r.target,
                r.filter.isEmpty() ? QString("—") : r.filter,
                r.frames < 0 ? QString("—") : thousands(r.frames),
                r.hasNotes ? lengthText(r.seconds) : QString("—"),
                r.fps > 0 ? QString("%1 fps").arg(r.fps, 0, 'f', 1) : QString("—"),
                !r.hasNotes ? QString("—") : drops == 0 ? QString("0") : QString("%1 (camera %2, disk %3)").arg(drops).arg(r.droppedCamera).arg(r.droppedDisk),
                sizeText(r.bytes),
                exposureText(r.exposureUs),
                r.gain < 0 ? QString("—") : QString::number(r.gain, 'f', 0),
            };
            for (int c = 0; c < cells.size(); ++c) {
                auto* item = new QTableWidgetItem(cells[c]);
                if (c >= 3) item->setFont(theme::monoFont());
                // what went wrong shows: dropped frames, a recording that failed, one without its notes
                if ((c == 6 && drops > 0) || (c == 1 && !r.error.isEmpty())) item->setForeground(theme::kRecText);
                if (!r.hasNotes) item->setForeground(theme::kDim);
                item->setToolTip(!r.error.isEmpty() ? "It ended with: " + r.error : !r.hasNotes ? QString("No notes beside this file: it was cut short, or made by another program") : r.name);
                table_->setItem(row, c, item);
            }
            if (r.path == picked) table_->setCurrentCell(row, 0);
        }
    }
    const QString which = span_->currentIndex() == Tonight ? "tonight" : span_->currentIndex() == Week ? "in the last 7 days" : "in the folder";
    if (shown_.isEmpty()) {
        summary_->setText(all.isEmpty() ? QString("No recordings in this folder yet. Record on the Capture tab and they are listed here.")
                                        : QString("No recordings %1 (%2 older ones are in the folder: pick a longer span at the right).").arg(which).arg(all.size()));
    } else {
        QStringList parts{QString("%1 recording%2 %3").arg(shown_.size()).arg(shown_.size() == 1 ? "" : "s").arg(which),
                          QString("%1 frames").arg(thousands(frames)), sizeText(bytes)};
        if (dropped) parts << QString("%1 with dropped frames").arg(dropped);
        if (failed) parts << QString("%1 ended with an error").arg(failed);
        summary_->setText(parts.join(" · "));
    }
    showPicked();
}

void SessionPage::showPicked() {
    const int row = table_->currentRow();
    if (row < 0 || row >= shown_.size()) {
        pickedName_->setText("Pick a recording to see its notes");
        notes_->clear();
        openNotes_->setEnabled(false);
        return;
    }
    const Recording& r = shown_[row];
    pickedName_->setText(QFileInfo(r.path).fileName());
    QString text;
    for (const auto& [key, value] : r.notes) text += QString("%1 = %2\n").arg(key, -18).arg(value);
    notes_->setPlainText(r.hasNotes ? text : QString("This recording has no notes beside it (a .txt of the same name).\nIt was cut short, or made by another program."));
    openNotes_->setEnabled(r.hasNotes);
}

}  // namespace slopcap::app
