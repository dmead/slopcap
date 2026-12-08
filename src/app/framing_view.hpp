// The Framing page's picture (app/framing_page.hpp): the sky around a target as seen with north up and east to the
// left, with the camera's frame on it at its size and angle (analysis/framing.hpp), where the mount points, the names
// of what is in it, and a mosaic's tiles. Everything is placed by its offset on the sky from the target's centre.
//   drag the frame        moves it (frameMoved: where to)
//   drag elsewhere        pans; the wheel zooms about the pointer; a double click fits the picture again
#pragma once

#include "analysis/framing.hpp"

#include <QColor>
#include <QImage>
#include <QWidget>

#include <array>
#include <optional>
#include <vector>

namespace slopcap::app {

class FramingView : public QWidget {
    Q_OBJECT
public:
    struct Marker {
        QString name;                 ///< drawn beside it ("" none)
        analysis::SkyOffset at;
        double radiusArcsec = 0;      ///< a disc this size (a planet), or a dot (0)
        QColor colour;
        /// An outline instead (a deep-sky object's): an ellipse with radiusArcsec and minorArcsec for its half axes,
        /// the long one at angleDeg from north through east.
        bool outline = false;
        double minorArcsec = 0;
        double angleDeg = 0;
    };

    explicit FramingView(QWidget* parent = nullptr);

    /// The picture: its middle at `centre`, `arcsecPerPixel` across and down, its rows along west (to the right) and its
    /// columns along south (downward). A null picture: `why` in its place.
    void setPicture(const QImage& picture, const analysis::SkyOffset& centre, double arcsecPerPixel, const QString& why = {});
    void setFrame(const analysis::FrameGeometry& frame);         ///< its size and angle (0 x 0: none)
    void setFrameCentre(const analysis::SkyOffset& centre);
    analysis::SkyOffset frameCentre() const { return frameCentre_; }
    void setMarkers(const std::vector<Marker>& markers);
    void setMount(const std::optional<analysis::SkyOffset>& at);   ///< where the mount points; none: no reticle
    void setTiles(const std::vector<std::array<analysis::SkyOffset, 4>>& tiles);
    /// Show this many arcseconds across (about the middle of the picture); 0: the picture's own width.
    void fit(double acrossArcsec = 0);

    QPointF screenOf(const analysis::SkyOffset& at) const;   ///< (tests) where a place is drawn
    analysis::SkyOffset skyOf(const QPointF& screen) const;
    QImage picture() const { return picture_; }
    double arcsecPerPixel() const { return arcsecPerPixel_; }
    QString why() const { return why_; }
    const std::vector<Marker>& markers() const { return markers_; }
    analysis::FrameGeometry frame() const { return frame_; }

signals:
    void frameMoved(const analysis::SkyOffset& centre);   ///< dragged there by hand

protected:
    void paintEvent(QPaintEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    QImage picture_;
    analysis::SkyOffset pictureCentre_;
    double arcsecPerPixel_ = 1;
    QString why_;
    analysis::FrameGeometry frame_;
    analysis::SkyOffset frameCentre_;
    std::vector<Marker> markers_;
    std::optional<analysis::SkyOffset> mount_;
    std::vector<std::array<analysis::SkyOffset, 4>> tiles_;
    // the view: the sky offset at the widget's middle, and screen pixels per arcsecond
    analysis::SkyOffset viewCentre_;
    double scale_ = 0.1;
    double fitAcross_ = 0;
    enum class Drag { None, Frame, Pan } drag_ = Drag::None;
    QPointF pressAt_;
    analysis::SkyOffset pressSky_, pressFrame_, pressView_;
};

}  // namespace slopcap::app
