// The Sky page, which the rail opens: the chart of the sky over the site (app/sky_view.hpp) with a column beside it, to
// see what is up tonight and when, to pick a planet or a star, and to send the mount there. The column has
//   time     the moment the chart shows: Now (the clock, kept up while the page is open), or anywhere in tonight on the
//            slider, from sunset to sunrise (analysis::night; where the Sun doesn't set or rise, the next 24 hours)
//   show     the chart's layers, each on or off: the constellations' lines and names, the stars' names, the ecliptic,
//            the circles of altitude
//   picked   what a click on the chart picked: its name, RA and Dec of date, altitude and azimuth at the chart's
//            moment, magnitude, and for the Sun, the Moon and the planets when they next rise, cross the meridian and
//            set after it
//   buttons  Go to and Sync, for a mount: enabled once setMountReady(true), with something picked that is above the
//            horizon NOW; Set as target, for the Sun, the Moon and the planets
// The page only shows and asks: it has no mount and no settings. Go to and Sync say where the picked thing is AT THE
// PRESENT MOMENT (the mount moves now), whatever moment the chart shows; when those differ, a line under the buttons
// says so. It asks nothing about the Sun: whoever answers goToRequested() must (a solar filter over the aperture).
// Without a site the chart is empty, and a button asks for one (siteRequested()).
// Hidden, the page costs nothing: its one timer, the chart's, runs only while the chart is visible.
#pragma once

#include "app/sky_view.hpp"

#include <QString>
#include <QWidget>

#include <optional>
#include <utility>
#include <vector>

class QLabel;
class QPushButton;
class QSlider;

namespace slopcap::app {

class SkyPage : public QWidget {
    Q_OBJECT
public:
    explicit SkyPage(QWidget* parent = nullptr);

    SkyView* view() const { return view_; }
    /// Where the observer is (degrees, north and east positive), as Options has it; none: not set.
    void setSite(std::optional<double> latitude, std::optional<double> longitude);
    /// A mount is connected and takes a goto (Go to and Sync can be pressed).
    void setMountReady(bool ready);
    /// Where the mount points, RA (hours) / Dec (degrees) of date, for the chart's reticle; none: not known.
    void setMountPointing(std::optional<double> raHours, std::optional<double> decDegrees);
    /// The window's target, for the chart's amber ring ("Jupiter"; "" or a text that names nothing: no ring).
    void setTarget(const QString& name);

    /// What the column says about the picked thing under this caption ("RA", "Dec", "Altitude", "Azimuth",
    /// "Magnitude", "Rises", "Transits", "Sets").
    QString fact(const QString& name) const;

signals:
    /// Go to / Sync pressed: the picked thing's name and its RA (hours) / Dec (degrees) of date at the present moment.
    void goToRequested(const QString& name, double raHours, double decDegrees);
    void syncRequested(const QString& name, double raHours, double decDegrees);
    void targetRequested(const QString& name);   ///< Set as target pressed: "Sun", "Moon" or a planet's name
    void siteRequested();                        ///< "Set the site" pressed: there is none

protected:
    void showEvent(QShowEvent*) override;

private:
    void tonight();   ///< the night the slider runs through, from the present moment
    void refresh();   ///< everything the column says, from the chart
    void setFact(const QString& name, const QString& text);
    void request(bool toSync);   ///< Go to or Sync pressed

    SkyView* view_ = nullptr;
    QLabel *time_ = nullptr, *date_ = nullptr, *dusk_ = nullptr, *dawn_ = nullptr;
    QPushButton* now_ = nullptr;
    QSlider* slider_ = nullptr;
    QLabel *name_ = nullptr, *what_ = nullptr, *note_ = nullptr;
    std::vector<std::pair<QString, QLabel*>> facts_;
    QPushButton *goTo_ = nullptr, *sync_ = nullptr, *target_ = nullptr;
    QWidget* siteBox_ = nullptr;
    std::vector<QWidget*> needSite_;   ///< what is of no use without a site
    bool mountReady_ = false;
    double from_ = 0, to_ = 0;   ///< the slider's ends, Julian dates
};

}  // namespace slopcap::app
