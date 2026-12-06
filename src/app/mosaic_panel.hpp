// The Mosaic tab's two columns: the Moon or the Sun in tiles (analysis/mosaic.hpp lays them out, Automation::mosaic
// runs them, as `slopcap ctl mosaic` does). The live picture stays in the middle.
//   left    which body, how much the tiles overlap, how much to record in each and how long to let the mount settle,
//           whether the camera is turned a quarter; what that comes to (tiles, field, time, disk) and Run
//   right   the tiles over the disc as they are now (the field is the frame as it is), the one under way lit and the
//           ones done filled in, and each tile's recording as it is saved
// The plan is worked out again when something it depends on changes and, while the tab shows, every ten seconds (the
// disc's size changes a little through a night). It is kept between runs.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;

namespace slopcap::app {

class MainWindow;

/// The disc and its tiles, north up and east to the left as the sky is.
class MosaicDiagram : public QWidget {
    Q_OBJECT
public:
    explicit MosaicDiagram(QWidget* parent = nullptr);
    /// A plan as Automation::mosaicPlan() gives it ({} or not ok: none), the tile under way (-1: none) and how many are done.
    void set(const QJsonObject& plan, int current, int done);

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    QJsonObject plan_;
    int current_ = -1, done_ = 0;
};

class MosaicPanel : public QObject {
    Q_OBJECT
public:
    explicit MosaicPanel(MainWindow& window, QObject* parent = nullptr);
    QWidget* left() const { return left_; }
    QWidget* right() const { return right_; }
    void setActive(bool on);

    QJsonObject request() const;   ///< what Run asks of Automation::mosaic (without sun=yes)
    QString estimate() const;      ///< the line over Run
    QString message() const;       ///< what the last run came to, or why it didn't start ("" nothing)
    QStringList log() const;       ///< the recordings of the last run, oldest first
    bool running() const;
    int tiles() const;             ///< in the plan as it stands (0: none)
    MosaicDiagram* diagram() const { return diagram_; }

private:
    void replan();
    void run();
    void follow();
    void say(const QString& text, bool wrong = false);
    void save() const;

    MainWindow& w_;
    QWidget* left_ = nullptr;
    QWidget* right_ = nullptr;
    QComboBox* body_ = nullptr;
    QSpinBox* overlap_ = nullptr;
    QSpinBox* amount_ = nullptr;
    QComboBox* unit_ = nullptr;
    QSpinBox* settle_ = nullptr;
    QCheckBox* turned_ = nullptr;
    QLabel* estimate_ = nullptr;
    QPushButton* run_ = nullptr;
    QLabel* message_ = nullptr;
    QLabel* now_ = nullptr;
    QLabel* log_ = nullptr;
    MosaicDiagram* diagram_ = nullptr;
    QTimer* timer_ = nullptr;
    QJsonObject plan_;
    QStringList lines_;
    bool active_ = false;
};

}  // namespace slopcap::app
