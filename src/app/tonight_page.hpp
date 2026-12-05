// The rail's Tonight page: the night ahead for a planetary observer, from the site in Options and this computer's
// clock (analysis/plan.hpp works it out). At the top when the Sun sets, when it is dark and when the Sun is back, and
// the Moon's phase. Then a row for the Moon and each planet, in the order they stand highest: what it will look like
// (size, brightness, phase, the rings' tilt), its altitude through the night as a curve over the twilight, with the
// best stretch marked and a line at now, and under it in words when that stretch is, how long a recording may be
// before the planet's turning smears it, and whether the air will spread its colours enough to want the ADC. A row's
// buttons make the body the Target, and send the mount to it once one is connected.
// Another night can be looked at with the buttons at the top. Without a site the page says where to set one. It
// works itself out again every minute while it shows, and not at all while it doesn't.
#pragma once

#include "analysis/plan.hpp"

#include <QTimeZone>
#include <QWidget>

#include <functional>
#include <map>
#include <optional>

class QLabel;
class QPushButton;
class QTimer;
class QVBoxLayout;

namespace slopcap::app {

class TonightPage : public QWidget {
    Q_OBJECT
public:
    /// The telescope and camera, for how long a recording may be; 0: not known.
    struct Optics {
        double focalLengthMm = 0, focalRatio = 0, pixelUm = 0;
        int binning = 1;
        bool operator==(const Optics&) const = default;
    };
    /// More to say about a body in a night (Jupiter's moons and spot, what is on the Moon's terminator): lines for
    /// under its row.
    using Extra = std::function<QStringList(const analysis::BodyPlan& body, const analysis::NightPlan& night)>;

    explicit TonightPage(QWidget* parent = nullptr);

    void setSite(const std::optional<analysis::Site>& site, const QString& name);
    void setOptics(const Optics& optics);
    void setMountReady(bool ready);
    void setExtra(Extra extra);
    void setNow(std::optional<double> jdUtc);   ///< (tests) the moment taken as now; none: the clock
    void setTimeZone(const QTimeZone& zone);    ///< the zone times are written in (this computer's until told)
    void refresh();                             ///< work the night out again and show it

    int nightOffset() const { return offset_; }             ///< 0: tonight; 1: tomorrow night ...
    const analysis::NightPlan* plan() const { return plan_ ? &*plan_ : nullptr; }
    QString headline() const;                               ///< the page's title line, as shown
    QString tile(const QString& caption) const;             ///< a top tile's value ("Sunset" -> "16:31")
    QStringList bodies() const;                             ///< the rows, top to bottom
    QString facts(const QString& body) const;               ///< a row's line of facts
    QString notes(const QString& body) const;               ///< ... and what is under its curve
    QString timeText(double jdUtc) const;                   ///< "21:35", in the page's zone

signals:
    void goToRequested(const QString& body);
    void targetRequested(const QString& body);
    void siteRequested();   ///< "Set the site" was pressed

protected:
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

private:
    class Row;
    class Curve;
    double now() const;
    void showPlan(const analysis::NightPlan& plan, double jdNow);
    std::optional<analysis::Site> site_;
    QString siteName_;
    Optics optics_;
    bool mountReady_ = false;
    Extra extra_;
    std::optional<double> fixedNow_;
    QTimeZone zone_;
    int offset_ = 0;
    std::optional<analysis::NightPlan> plan_;
    QTimer* timer_ = nullptr;
    QLabel* title_ = nullptr;
    QLabel* where_ = nullptr;
    QPushButton* earlier_ = nullptr;
    QPushButton* tonight_ = nullptr;
    QPushButton* later_ = nullptr;
    QWidget* noSite_ = nullptr;
    QWidget* tiles_ = nullptr;
    std::map<QString, QLabel*> tileValues_;
    QLabel* hint_ = nullptr;
    QWidget* legend_ = nullptr;
    QVBoxLayout* list_ = nullptr;
    std::map<analysis::Body, Row*> rows_;
    QList<Row*> order_;
};

}  // namespace slopcap::app
