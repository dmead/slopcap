// The Guiding pane's part for guiding with the second camera (app/guider.hpp), shown in PHD2's place when "Guide with"
// says so (app/guiding_pane.hpp). Laid out as PHD2's part is:
//   the facts     the guider's state, the guide star (where, its SNR), the lock position, the calibration (how fast
//                 the star goes for RA and Dec pulses, and which way), the pixel scale (where plate solving has learnt
//                 it), the RMS in RA, Dec and both
//   Guiding       Loop, Calibrate, Guide, Stop, Pause / Resume, Dither, Forget calibration; a line saying what the
//                 guider last said; the algorithms' numbers (aggressiveness, minimum move, longest pulse), the
//                 calibration step, the dither and the settling
//   the picture   the guide camera's last frame, the star in its box and the lock position's cross; a click there
//                 picks the star nearest it
//   Guide graph   the same graph as PHD2's, of this guider's steps
#pragma once

#include <QPointF>
#include <QWidget>

#include <optional>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;

namespace slopcap::app {

class FactsGrid;
class GuideGraph;
class Guider;

/// The guide frame, scaled to fit, with the star's box and the lock position's cross; a click says where (the camera's
/// pixels).
class GuideView : public QWidget {
    Q_OBJECT
public:
    explicit GuideView(QWidget* parent = nullptr);
    void set(const QImage& image, double scale, std::optional<QPointF> star, std::optional<QPointF> lock, double radius);
    QSize sizeHint() const override { return {360, 270}; }

signals:
    void clicked(double x, double y);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(class QMouseEvent* e) override;

private:
    QRectF placed() const;   ///< where the image is drawn
    QImage image_;
    double scale_ = 1, radius_ = 15;
    std::optional<QPointF> star_, lock_;
};

class GuiderPanel : public QWidget {
    Q_OBJECT
public:
    explicit GuiderPanel(Guider& guider, QWidget* parent = nullptr);

    QString fact(const QString& name) const;
    GuideGraph* graph() const { return graph_; }
    GuideView* view() const { return view_; }
    QPushButton* button(const QString& text) const;   ///< (tests) by its text

private:
    void refresh();

    Guider& g_;
    FactsGrid* facts_ = nullptr;
    QLabel* status_ = nullptr;
    QPushButton *loop_ = nullptr, *calibrate_ = nullptr, *guide_ = nullptr, *stop_ = nullptr, *pause_ = nullptr, *dither_ = nullptr,
                *forget_ = nullptr;
    QSpinBox *raAggr_ = nullptr, *decAggr_ = nullptr, *maxPulse_ = nullptr, *calStep_ = nullptr;
    QDoubleSpinBox *minMove_ = nullptr, *ditherBy_ = nullptr, *settlePx_ = nullptr, *settleS_ = nullptr;
    QCheckBox* raOnly_ = nullptr;
    GuideView* view_ = nullptr;
    GuideGraph* graph_ = nullptr;
};

}  // namespace slopcap::app
