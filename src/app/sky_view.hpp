// The sky as a chart, for the Sky page (app/sky_page.hpp): the whole sky as it stands over the site, to see what is
// up, where the mount points, and to pick something to send the mount to. Drawn by SlopCap itself from what it
// carries (analysis/stars.hpp, analysis/ephemeris.hpp), so it works at the telescope with no network.
//
// The chart is the sky as seen lying on one's back: the zenith in the middle, the horizon a circle round it, NORTH
// UP AND EAST TO THE LEFT. The projection is stereographic (a point's distance from the middle is tan of half its
// zenith distance): angles are kept, so a constellation has its own shape wherever it stands and a circle on the sky
// is a circle on the chart; the price is the scale, which at the horizon is twice the zenith's. Altitudes are
// geometric (no refraction, which lifts things at the horizon by half a degree), and nothing below the horizon is
// drawn. It shows
//   the horizon with N, E, S and W, and circles of altitude at 30° and 60°
//   stars, sized by magnitude and tinted by colour, the brightest named: to magnitude 5.5 with the whole sky in view,
//   all 8,876 (to 6.5) from twice that zoom on
//   the constellations' lines and names, and the ecliptic
//   the Sun, the Moon with its phase turned as it is in the sky, and the planets, each with its name
//   where the mount points (a green reticle), the chosen target (an amber ring) and what was picked (a white ring)
// The wheel zooms about the pointer, a drag moves the chart (when zoomed in), a double click puts it back. Moving
// the pointer over something names it at the foot of the chart; over empty sky it reads the altitude and azimuth
// there. A click picks the nearest body within 10 pixels, else the nearest star that has a name or a designation
// within 8, and says so with objectPicked(): its place OF DATE, as the site sees it, which is what Mount::goTo takes.
//
// The chart shows one moment: the clock's, kept up every two seconds while the chart is visible (no timer runs while
// it is hidden), or one given with setTime(). Without a site there is no horizon to draw: it says "Set the site in
// Options" and nothing else.
#pragma once

#include "analysis/ephemeris.hpp"

#include <QPointF>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>

namespace slopcap::app {

class SkyView : public QWidget {
    Q_OBJECT
public:
    enum class Kind { Body, Star };   ///< the Sun, the Moon or a planet; or a star
    Q_ENUM(Kind)
    /// What can be left out of the picture.
    enum class Layer { ConstellationLines, ConstellationNames, StarNames, Ecliptic, AltitudeCircles };

    /// Something on the sky at a moment, from the site.
    struct Object {
        QString name;          ///< "Jupiter"; a star's name, else its designation ("Vega", "61 Cyg")
        Kind kind = Kind::Star;
        QString designation;   ///< of a star that has a name as well ("α Lyr"); else empty
        double ra = 0;         ///< hours, OF DATE: the apparent place (what Mount::goTo takes)
        double dec = 0;        ///< degrees
        double altitude = 0, azimuth = 0;   ///< degrees, no refraction; azimuth from north through east
        double magnitude = 0;
    };

    explicit SkyView(QWidget* parent = nullptr);

    /// Where the observer is (degrees, north and east positive); without both, the chart is empty and says why.
    void setSite(std::optional<double> latitude, std::optional<double> longitude);
    std::optional<analysis::Site> site() const { return site_; }

    /// The moment shown (a Julian date, UTC): this one, until followClock().
    void setTime(double jdUtc);
    /// The moment shown is the clock's from now on (as at the start).
    void followClock();
    bool followsClock() const { return follow_; }
    double time() const { return jd_; }
    /// The clock: the present moment as a Julian date (the system's; a test's stands still).
    void setClock(std::function<double()> jdNow);
    double now() const { return clock_(); }

    /// Where the mount points, RA (hours) / Dec (degrees) of date; none: no mount, or it doesn't say.
    void setMountPointing(std::optional<double> raHours, std::optional<double> decDegrees);
    /// The target to ring: a body's or a star's name, any case ("" or anything else: none).
    void setTarget(const QString& name);
    QString target() const { return target_; }

    void setShown(Layer layer, bool on);
    bool shown(Layer layer) const { return shown_[static_cast<int>(layer)]; }

    /// The body or star of that name at the chart's moment (or at another); none without a site, or for another text.
    std::optional<Object> object(const QString& name, std::optional<double> jdUtc = std::nullopt) const;
    /// What was picked, as it is at the chart's moment.
    std::optional<Object> picked() const { return object(picked_); }
    /// Pick by name, as a click on it does ("" or an unknown name: nothing picked, and no signal).
    void pick(const QString& name);
    /// Where it is drawn, in the widget's coordinates; none when it is below the horizon (or there is no site).
    std::optional<QPointF> positionOf(const QString& name) const;
    /// What the foot of the chart says with the pointer there: "Jupiter · magnitude -2.4 · altitude 43.2° · azimuth
    /// 121.0°"; over empty sky the altitude and azimuth alone; outside the horizon nothing.
    QString textAt(const QPointF& pos) const;
    QString hoverText() const { return hover_; }

    double zoom() const { return zoom_; }   ///< 1: the whole sky fits; up to 64
    void resetView();                       ///< the whole sky again

    QSize sizeHint() const override { return {720, 720}; }

signals:
    /// A click picked this: its name, what it is, and its RA (hours) / Dec (degrees) of date at the chart's moment.
    void objectPicked(const QString& name, slopcap::app::SkyView::Kind kind, double raHours, double decDegrees);
    void pickChanged();               ///< what is picked is another thing, or nothing any more
    void timeChanged(double jdUtc);   ///< the moment shown is another (the clock's tick, setTime(), followClock())

protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    struct Sky;   ///< everything over the horizon at jd_, worked out once per moment
    const Sky& sky() const;
    void moment(double jdUtc, bool say = false);   ///< show this moment (`say`: timeChanged() even if it is the same)
    double radius() const;                         ///< of the horizon on the chart at zoom 1, pixels
    QPointF toWidget(const analysis::Direction& overHorizon) const;
    std::optional<analysis::Direction> fromWidget(const QPointF& pos) const;   ///< none outside the horizon
    void clampCentre();
    double faintest() const;   ///< the faintest magnitude drawn at this zoom
    /// The nearest thing drawn within reach of `pos`: a body before a star. `anyStar`: also a star with neither name
    /// nor designation (to hover over; a click wants one it can name).
    std::optional<Object> objectNear(const QPointF& pos, bool anyStar) const;
    void setPicked(const std::optional<Object>& o);
    void hover(const QPointF& pos);

    std::optional<analysis::Site> site_;
    std::function<double()> clock_;
    double jd_ = 0;
    bool follow_ = true;
    QTimer tick_;
    std::optional<analysis::Direction> mount_;   ///< of date
    QString target_, picked_;
    bool shown_[5] = {true, true, true, true, true};

    double zoom_ = 1;
    QPointF centre_{0, 0};   ///< the chart's point at the widget's centre (the horizon's radius is 1)
    QPointF pressAt_, centreAtPress_;
    bool pressed_ = false, dragging_ = false;
    std::optional<QPointF> pointer_;   ///< where the pointer is over the chart
    QString hover_;                    ///< what the foot of the chart says about that

    mutable std::shared_ptr<Sky> sky_;   ///< (empty: to be worked out again)
};

}  // namespace slopcap::app
