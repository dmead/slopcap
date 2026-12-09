// The rail's Guiding pane (app/device_rail.hpp): SlopCap's view of PHD2, the guiding program most people already run,
// and its few buttons for it. SlopCap doesn't guide here: PHD2 does, with its own camera, star and calibration, and
// this page watches it and tells it what to do through PHD2's server (devices/phd2.hpp; in PHD2: Tools > Enable
// Server). Laid out as the other device pages are:
//   a top row    where PHD2 is (an address, localhost:4400 unless typed otherwise) and Connect / Disconnect; under
//                it, in plain words, why it didn't connect or why the connection ended
//   the facts    PHD2's version, profile and state, whether its equipment is connected, the lock position, the guide
//                star's SNR, the pixel scale, and the RMS in RA, in Dec and in total over the graph's steps (in
//                arcseconds where PHD2 knows its pixel scale, else in pixels)
//   Guiding      Start guiding, Stop, Pause / Resume and Dither, each enabled only while it can do something; a line
//                saying what PHD2 last said (settling, settled or why not, the star lost, an alert); the settle numbers
//                `guide` and `dither` are given (within so many pixels, for so many seconds, given up after so many);
//                the dither's size; Connect at start
//   Guide graph  the last hundred guide steps in RA and Dec, on an axis that fits them and says its scale
// The pane owns its Phd2 and keeps its own settings (QSettings, guiding/...): the address, connect at start, the
// settle and dither numbers. It has no timer of its own, and the Phd2's run only while it is connected.
// A connection that fails or drops is said and left: nothing reconnects by itself, except once at the start when
// Connect at start is ticked.
#pragma once

#include "devices/phd2.hpp"

#include <QPointF>
#include <QString>
#include <QWidget>

#include <deque>
#include <optional>
#include <functional>
#include <vector>

class QCheckBox;
class QComboBox;
class QFrame;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace slopcap::app {

class FactsGrid;

/// The guide star's distance from the lock position, step by step: RA and Dec as two lines, the newest step at the
/// right, zero in the middle and the axis as far up and down as the steps go (0.5, 1, 2, 4, ... arcseconds, or pixels
/// while PHD2 doesn't know its pixel scale). With nothing to show it says so in words.
class GuideGraph : public QWidget {
    Q_OBJECT
public:
    static constexpr int kSteps = 100;   ///< the guide steps it shows, and the pane's RMS is over

    explicit GuideGraph(QWidget* parent = nullptr);
    /// The last kSteps of `steps`; `arcsecPerPixel`: PHD2's pixel scale (nullopt: not known, the graph is in pixels);
    /// `readout`: what the corner says (the RMS).
    void set(const std::deque<devices::Phd2::GuideStep>& steps, std::optional<double> arcsecPerPixel, const QString& readout);
    void clear();
    void setEmptyText(const QString& text);   ///< what the middle says without steps
    int count() const { return static_cast<int>(points_.size()); }
    const std::vector<QPointF>& points() const { return points_; }   ///< RA (x) and Dec (y) of each step shown, in unit()
    QString unit() const { return arcsec_ ? QString("″") : QString("px"); }
    double range() const;                     ///< the axis runs from -range() to +range(), in unit()
    QString readout() const { return points_.empty() ? empty_ : readout_; }
    QSize sizeHint() const override { return {300, 170}; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    std::vector<QPointF> points_;
    bool arcsec_ = false;
    QString readout_;
    QString empty_ = "Not guiding";
};

class GuidingPane : public QWidget {
    Q_OBJECT
public:
    static constexpr const char* kDefaultAddress = "localhost:4400";

    explicit GuidingPane(QWidget* parent = nullptr);

    devices::Phd2* phd2() const { return phd2_; }
    /// for the rail's dot: PHD2 connected, or the second camera's guider at work
    bool connected() const { return phd2_->isConnected() || (ownBusy_ && ownBusy_()); }
    QString address() const;                   ///< where PHD2 is, as the field has it
    void connectTo(const QString& address);    ///< into the field, kept for the next start, and connected
    void connectNow();                         ///< what Connect does: to the field's address
    void disconnectNow();                      ///< what Disconnect does (also while still connecting)
    QString problem() const;                   ///< why it isn't connected, as the red line says ("" nothing)
    QString status() const;                    ///< what the line under the buttons says ("" nothing)
    QString fact(const QString& name) const;   ///< (tests) a fact's value as shown
    GuideGraph* graph() const { return graph_; }
    QPushButton* connectButton() const { return connect_; }
    /// Guiding with the second camera: its part (app/guider_panel.hpp), shown in PHD2's place when "Guide with" says
    /// so, and whether that guider is at work.
    void setOwnGuider(QWidget* part, std::function<bool()> busy);
    bool usingOwn() const;
    void useOwn(bool on);

signals:
    void connectedChanged(bool connected);
    void message(const QString& text);         ///< for the status footer: what a user should hear of wherever they are

private:
    devices::Phd2::Settle settle() const;      ///< the settle numbers, from their boxes
    void setProblem(const QString& text);
    void say(const QString& text);             ///< into the status line, until something else is said
    void refresh();                            ///< the connection, the buttons, the facts and the graph, as PHD2 is now

    devices::Phd2* phd2_ = nullptr;
    QLineEdit* address_ = nullptr;
    QPushButton* connect_ = nullptr;
    QLabel* problem_ = nullptr;
    FactsGrid* facts_ = nullptr;
    QPushButton* start_ = nullptr;
    QPushButton* stop_ = nullptr;
    QPushButton* pause_ = nullptr;
    QPushButton* dither_ = nullptr;
    QLabel* status_ = nullptr;
    QString said_;                             ///< what PHD2 or a button last gave to say
    QDoubleSpinBox* settlePixels_ = nullptr;
    QSpinBox* settleSeconds_ = nullptr;
    QSpinBox* settleTimeout_ = nullptr;
    QDoubleSpinBox* ditherPixels_ = nullptr;
    QCheckBox* ditherRaOnly_ = nullptr;
    QCheckBox* auto_ = nullptr;
    GuideGraph* graph_ = nullptr;
    QComboBox* with_ = nullptr;
    QFrame *phd2Frame_ = nullptr, *ownFrame_ = nullptr;
    std::function<bool()> ownBusy_;
    bool lost_ = false;                        ///< the star is lost, and that has been said
};

}  // namespace slopcap::app
