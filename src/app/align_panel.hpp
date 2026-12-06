// The Align tab's two columns: drift alignment of the mount's polar axis (analysis/align.hpp says how it works; the
// measuring is Automation::drift, which `slopcap ctl drift` runs too). The live picture stays in the middle.
//   left    what to do, how long to watch, Measure (Stop while it runs), what the last measurement found and what to
//           turn, and the measurements of this session
//   right   the target's drift north and south over the watch with its straight line, and where the mount points now:
//           its hour angle and height, and what a measurement there tells (the azimuth near the meridian, the altitude
//           low in the east or the west), looked at every two seconds while the tab shows
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QWidget>

#include <optional>
#include <utility>
#include <vector>

class QComboBox;
class QLabel;
class QPushButton;
class QTimer;

namespace slopcap::app {

class MainWindow;

/// The target's drift: its places north and south (arcseconds) at each look, and the straight line through them.
class DriftPlot : public QWidget {
    Q_OBJECT
public:
    explicit DriftPlot(QWidget* parent = nullptr);
    /// `points`: [seconds, arcseconds north]; `ratePerMin`: the line's slope. Empty: it says there is nothing yet.
    void set(const std::vector<std::pair<double, double>>& points, double ratePerMin);
    int count() const { return static_cast<int>(points_.size()); }

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    std::vector<std::pair<double, double>> points_;
    double rate_ = 0;
};

class AlignPanel : public QObject {
    Q_OBJECT
public:
    explicit AlignPanel(MainWindow& window, QObject* parent = nullptr);
    QWidget* left() const { return left_; }
    QWidget* right() const { return right_; }
    void setActive(bool on);   ///< the tab shows: where the mount points is looked at, every two seconds

    QString result() const;    ///< what the last measurement found, as shown ("" none yet)
    QString advice() const;    ///< ... and what to turn
    QString where() const;     ///< where the mount points now, and what a measurement there tells
    QString message() const;   ///< why the last one didn't run ("" nothing)
    QStringList history() const;
    DriftPlot* plot() const { return plot_; }
    bool measuring() const;

private:
    void measure();
    void follow();     ///< the button, as the automation goes
    void lookWhere();
    void show(const QJsonObject& r);

    MainWindow& w_;
    QWidget* left_ = nullptr;
    QWidget* right_ = nullptr;
    QComboBox* watch_ = nullptr;
    QPushButton* measure_ = nullptr;
    QLabel* result_ = nullptr;
    QLabel* advice_ = nullptr;
    QLabel* message_ = nullptr;
    QLabel* history_ = nullptr;
    QLabel* where_ = nullptr;
    DriftPlot* plot_ = nullptr;
    QTimer* timer_ = nullptr;
    QStringList lines_;
};

}  // namespace slopcap::app
