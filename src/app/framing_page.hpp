// The rail's Framing page (under Plan): a real picture of the target with the camera's frame on it, at its true
// size and angle, to place the target in the frame before the mount goes there.
//   the Moon   NASA's colour map of its surface (the LRO camera's, from the Scientific Visualization Studio's CGI Moon
//              Kit), drawn as it is tonight: turned to its pole's angle, with its libration, lit to its phase
//   the Sun    today's picture of it from the Solar Dynamics Observatory (HMI's continuum, with its sunspots), turned
//              to the solar pole's angle and scaled to its size
//   a planet, the star the Sky page has picked, or a deep-sky object
//              a picture of the sky there from a survey (DSS2 in colour, cut out by the CDS's hips2fits service),
//              with the planets drawn on it where they are now, Jupiter's moons included, and the outlines of the
//              galaxies, nebulae and clusters the catalogue has there (analysis/deepsky.hpp)
// The deep-sky short list beside it is what suits the frame tonight: the catalogue's objects that fit it (or would,
// with the camera turned) without being a speck in it, and stand 30 degrees up for an hour or more of the dark; the
// best twenty, longest up and best filling first, narrowed to galaxies, nebulae or clusters if asked. Picking one makes
// it the target.
// Without the internet (or with "Images from the internet" off) it draws what it has: the Moon and the Sun as discs,
// the sky from the star catalogue. Pictures fetched are kept (the Sun's for an hour), and the page says where each
// came from. Nothing about the user goes with a request: the maps are fixed addresses, a survey cut-out is asked for
// by the place in the sky.
// The frame is the camera's frame as it is recorded (or the whole sensor), from the focal length and the pixel size;
// its angle is typed, or taken from how the picture moved when the mount was pulsed (the automation learns that for
// Centre, Hold and drift alignment). Drag it to where the target should sit; Go to sends the mount there: the target's
// place at that moment plus the frame's offset, so a frame on a crater stays on it as the Moon moves.
#pragma once

#include "analysis/deepsky.hpp"
#include "analysis/framing.hpp"

#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QUrl>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QNetworkAccessManager;
class QPushButton;
class QTableWidget;
class QTimer;

namespace slopcap::app {

class FramingView;

class FramingPage : public QWidget {
    Q_OBJECT
public:
    /// What the page asks of the window, each time it looks.
    struct Context {
        std::function<std::optional<std::pair<double, double>>()> site;                  ///< latitude, longitude
        std::function<std::optional<std::pair<double, double>>(bool whole)> field;      ///< arcseconds: the frame, or the sensor
        std::function<std::optional<double>()> cameraAngle;                              ///< learnt from the mount's pulses
        std::function<bool()> mountReady;
        std::function<std::optional<std::pair<double, double>>()> mountPointing;         ///< RA (hours), Dec, of date
        std::function<QJsonObject(const QString& body, bool turned)> mosaicPlan;          ///< Automation::mosaicPlan
        std::function<QString()> target;                                                 ///< the window's Target box
    };
    /// Fetches an address and calls back with its bytes, or with why not.
    using Fetch = std::function<void(const QUrl& url, std::function<void(const QByteArray& bytes, const QString& error)> done)>;

    static const QUrl kMoonMap;   ///< NASA SVS CGI Moon Kit, lroc_color_2k.jpg
    static const QUrl kSunNow;    ///< SDO's latest HMI continuum picture, 1024 px

    explicit FramingPage(QWidget* parent = nullptr);
    ~FramingPage() override;
    void setContext(Context c);
    void setFetcher(Fetch f);                       ///< (tests) instead of the network
    void setCacheDir(const QString& dir);           ///< where pictures are kept (the user's cache unless told)
    void setNow(std::optional<double> jdUtc);       ///< (tests) the moment; none: the clock
    /// The star (or anything) the Sky page picked, of date: offered as a target.
    void setSkyPick(const QString& name, double raHours, double decDegrees);
    void refresh();                                 ///< look at the window again, and draw

    QString target() const;                         ///< "Moon", "Sun", a planet, the Sky page's pick's name, or a deep-sky object's title
    /// As picked in the box, or a deep-sky object by any of its names ("M31", "NGC 7000": analysis::findDeepSky());
    /// false: neither.
    bool chooseTarget(const QString& name);
    QString source() const;                         ///< what the picture is and where it came from, as shown
    QString frameText() const;                      ///< the frame's size and angle, as shown
    QString placeText() const;                      ///< where the frame is, as shown
    analysis::SkyOffset frameOffset() const;
    void setFrameOffset(const analysis::SkyOffset& at);
    /// Where the frame's centre is now, of date: RA (hours), Dec (degrees). None without a place for the target.
    std::optional<std::pair<double, double>> framePlace() const;
    FramingView* view() const { return view_; }
    QList<QUrl> fetched() const { return requested_; }   ///< (tests) the addresses asked for, in order
    /// The deep-sky short list as shown, the best first, and what is said under it.
    const std::vector<analysis::ShortListEntry>& shortList() const { return listed_; }
    QString shortListNote() const;

signals:
    /// Go to pressed: the frame's centre now, of date, what it is on, and (a body) the rate to track at.
    void goToRequested(const QString& what, double raHours, double decDegrees, const QString& body);
    void siteRequested();

protected:
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

private:
    struct Anchor {   ///< the target's centre now
        QString name;
        bool body = false;
        double raDate = 0, decDate = 0, raJ2000 = 0, decJ2000 = 0;
        double diameter = 0;   ///< arcseconds (a body; a deep-sky object's length)
        const analysis::DeepSkyObject* deep = nullptr;
    };
    double now() const;
    std::optional<Anchor> anchor() const;
    void loadPicture(bool again);       ///< the target's picture: from the cache or fetched
    void get(const QUrl& url, const QString& file, int maxAgeSeconds, bool again, std::function<void(const QImage&, const QString& error)> done);
    void draw();                        ///< the picture for the target now, from what has been fetched
    void drawFrame();                   ///< the frame, the mount, the tiles, the readouts
    void showPlace();
    QUrl skyUrl(const Anchor& a, double fovDeg) const;
    void setTargets();                  ///< the box's lines: the bodies, then the Sky page's pick and the deep-sky one
    void pickDeepSky(int row);          ///< the short list's row as the target
    void showShortList();               ///< worked out again when what it depends on has changed

    Context ctx_;
    Fetch fetch_;
    QNetworkAccessManager* net_ = nullptr;
    QString cacheDir_;
    std::optional<double> fixedNow_;
    QString pickName_;
    double pickRa_ = 0, pickDec_ = 0;
    QImage moonMap_, sunPicture_, skyPicture_;
    QString skyKey_;                    ///< the place and size the sky picture is for
    double skyFov_ = 0;
    QDateTime sunFetched_;
    QString sourceText_;
    bool busy_ = false;
    QList<QUrl> requested_;
    analysis::FrameGeometry frame_;

    QComboBox* target_ = nullptr;
    QCheckBox* online_ = nullptr;
    QLabel* source_ = nullptr;
    QPushButton* again_ = nullptr;
    QLabel* field_ = nullptr;
    QCheckBox* whole_ = nullptr;
    QDoubleSpinBox* angle_ = nullptr;
    QPushButton* fromMount_ = nullptr;
    QCheckBox* tiles_ = nullptr;
    QLabel* place_ = nullptr;
    QPushButton* centre_ = nullptr;
    QPushButton* toMount_ = nullptr;
    QPushButton* goTo_ = nullptr;
    QLabel* credit_ = nullptr;
    QWidget* noSite_ = nullptr;
    FramingView* view_ = nullptr;
    QTimer* timer_ = nullptr;
    int ticks_ = 0;
    int draws_ = 0;                     ///< draw() so far (loadPicture draws once)
    std::optional<std::array<double, 3>> sunDisc_;   ///< the Sun's picture's disc: its middle and radius
    QString pictureKey_, pictureSource_, pictureCredit_;   ///< what the Moon's or the Sun's picture was drawn for
    bool adopted_ = false;   ///< the window's target has been taken
    const analysis::DeepSkyObject* deepPick_ = nullptr;   ///< the deep-sky object in the box
    QButtonGroup* kinds_ = nullptr;
    QTableWidget* list_ = nullptr;
    QLabel* listNote_ = nullptr;
    QString listKey_;                   ///< what the list was worked out for
    std::vector<analysis::ShortListEntry> listed_;
};

}  // namespace slopcap::app
