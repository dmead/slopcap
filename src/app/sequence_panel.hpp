// The Sequence tab's two columns: on the left the plan, on the right how its run is going; the live picture stays in
// the middle. A sequence is a recording per filter (turn the wheel, centre the target, set the exposure, focus,
// record so many frames or so long), and the whole list as many times as asked, a round every so many seconds: the
// timed colour sets WinJUPOS derotates, or one filter over and over for a time-lapse. The work is the automation's
// (app/automation.hpp: the same sequence a script starts with `slopcap ctl sequence`); this is its face in the
// window. The plan is made of rows (a filter, an amount, frames or seconds), the rounds, and what is done before each
// recording; under it what that comes to in recordings, disk and time, and Run. While a sequence runs (whoever
// started it) the button is Stop, and the right column lists each recording as it is saved.
// The filters are the connected wheel's; without a wheel there is one row, for the filter the Filter box names.
// The plan is kept between runs of the program.
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QVBoxLayout;
class QWidget;

namespace slopcap::app {

class MainWindow;

class SequencePanel : public QObject {
    Q_OBJECT
public:
    explicit SequencePanel(MainWindow& window, QObject* parent = nullptr);
    QWidget* left() const { return left_; }
    QWidget* right() const { return right_; }
    void setActive(bool on);   ///< the tab shows: the rows' filters and the estimate follow the wheel and the camera

    /// The plan as text, the way `slopcap ctl sequence` takes it: "L:10000,R:30s" (a filter "-": none asked for).
    QString filters() const;
    /// ... and put into the rows (what isn't FILTER:AMOUNT is left out); with a wheel, a filter it doesn't have
    /// becomes its first.
    void setFilters(const QString& spec);
    QJsonObject request() const;   ///< what Run asks of Automation::sequence
    QString estimate() const;      ///< the line over Run
    QString message() const;       ///< what the last run came to, or why it didn't start ("" nothing)
    QStringList log() const;       ///< the right column's lines, oldest first
    bool running() const;          ///< a sequence is running (this panel's, or a script's)

private:
    struct Row {
        QWidget* box = nullptr;
        QComboBox* filter = nullptr;
        QSpinBox* amount = nullptr;
        QComboBox* unit = nullptr;
        QPushButton* remove = nullptr;
    };
    void addRow(const QString& filter, quint64 amount, bool seconds);
    void removeRow(QWidget* box);
    void fillFilters();    ///< each row's list: the wheel's slots, or the Filter box's
    void changed();        ///< the plan was edited: keep it, and count again
    void count();          ///< the estimate
    void run();
    void follow();         ///< the button and the right column, as the automation goes
    void say(const QString& text, bool wrong = false);
    void note(const QString& line);
    void load();
    void save() const;

    MainWindow& w_;
    QWidget* left_ = nullptr;
    QWidget* right_ = nullptr;
    QVBoxLayout* rowsBox_ = nullptr;
    std::vector<Row> rows_;
    QPushButton* add_ = nullptr;
    QPushButton* perSlot_ = nullptr;
    QSpinBox* rounds_ = nullptr;
    QSpinBox* every_ = nullptr;
    QCheckBox* expose_ = nullptr;
    QSpinBox* level_ = nullptr;
    QCheckBox* focus_ = nullptr;
    QSpinBox* range_ = nullptr;
    QSpinBox* step_ = nullptr;
    QSpinBox* frames_ = nullptr;
    QComboBox* centre_ = nullptr;
    QCheckBox* again_ = nullptr;
    QCheckBox* steady_ = nullptr;
    QLabel* estimate_ = nullptr;
    QPushButton* run_ = nullptr;
    QLabel* message_ = nullptr;
    QLabel* now_ = nullptr;
    QLabel* log_ = nullptr;
    QStringList lines_;
    bool active_ = false;
    bool loading_ = false;
    bool wasRunning_ = false;
};

}  // namespace slopcap::app
