#include "preview/preview_widget.hpp"

#include <QContextMenuEvent>
#include <QDebug>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLWidget>
#include <QPainter>
#include <QScreen>
#include <QSurfaceFormat>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <span>

namespace slopcap::preview {

namespace {

bool forced = false;   ///< PreviewWidget::forceSoftware

bool softwareForced() {
    if (forced) return true;
    const QByteArray v = qgetenv("SLOPCAP_SOFTWARE_PREVIEW");
    return !v.isEmpty() && v != "0";
}

/// What a fresh OpenGL context here is: empty when the GPU view can run on it (OpenGL 3.3 or newer, not ES), else what
/// it is instead ("OpenGL 1.1, GDI Generic"). A throwaway context on an offscreen surface: no QOpenGLWidget is needed.
QString probeGl() {
    const QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
    QOffscreenSurface surface;
    surface.setFormat(fmt);
    surface.create();
    QOpenGLContext ctx;
    ctx.setFormat(fmt);
    if (!ctx.create() || !ctx.makeCurrent(&surface)) return QString("no OpenGL context");
    const QSurfaceFormat f = ctx.format();
    QString r;
    if (ctx.isOpenGLES() || f.majorVersion() * 10 + f.minorVersion() < 33) {
        const auto* name = reinterpret_cast<const char*>(ctx.functions()->glGetString(GL_RENDERER));
        r = QString("%1 %2.%3%4").arg(ctx.isOpenGLES() ? "OpenGL ES" : "OpenGL").arg(f.majorVersion()).arg(f.minorVersion())
                .arg(name ? QString(", ") + name : QString());
    }
    ctx.doneCurrent();
    return r;
}

/// Can this machine run the GPU view? Asked once, before any QOpenGLWidget exists.
QString glMissing() {
    static const QString why = probeGl();
    return why;
}

bool sameLevels(const Levels& a, const Levels& b) {
    return a.black == b.black && a.white == b.white && a.gamma == b.gamma && a.wb == b.wb;
}

constexpr int kGpuStallMs = 3000;    ///< a frame waiting this long for the GPU view's paint: is OpenGL still there?
constexpr int kGpuProbeMs = 10000;   ///< and asked again at most this often while it waits

}  // namespace

void PreviewWidget::forceSoftware(bool on) { forced = on; }

QSurfaceFormat surfaceFormat() {
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
#ifdef Q_OS_WIN
    // No vsync: Intel's Windows OpenGL driver busy-waits for each vertical blank, which kept a whole core busy at any
    // frame size (2026-10-29, UHD 630: 1.03 cores at 60 paints/s with vsync, 0.11 without). Windows composites every
    // window, so it doesn't tear; the preview paces its own painting (PreviewWidget::poll).
    int swap = 0;
#else
    int swap = 1;
#endif
    if (qEnvironmentVariableIsSet("SLOPCAP_SWAP_INTERVAL")) swap = qEnvironmentVariableIntValue("SLOPCAP_SWAP_INTERVAL");
    fmt.setSwapInterval(swap);
    return fmt;
}

/// The GPU view: a QOpenGLWidget covering the preview, there only when OpenGL 3.3 is. Input goes through to the
/// PreviewWidget (transparent for mouse events); the GL hooks call back into it.
class GlView : public QOpenGLWidget {
public:
    explicit GlView(PreviewWidget* owner) : QOpenGLWidget(owner), owner_(owner) { setAttribute(Qt::WA_TransparentForMouseEvents); }

protected:
    void initializeGL() override { owner_->initializeGL(); }
    void paintGL() override { owner_->paintGL(); }

private:
    PreviewWidget* owner_;
};

/// Transparent child covering the preview; paints the overlays with the raster engine (QPainter straight onto a
/// core-profile GL widget doesn't reliably show). With the software preview, the picture under them as well.
class OverlayLayer : public QWidget {
public:
    explicit OverlayLayer(PreviewWidget* owner) : QWidget(owner), owner_(owner) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_TranslucentBackground);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (owner_->soft_) owner_->paintSoftware(p);
        owner_->paintOverlays(p);
    }

private:
    PreviewWidget* owner_;
};

PreviewWidget::PreviewWidget(QWidget* parent) : QWidget(parent) {
    // Decided before any QOpenGLWidget exists: one in the window on an older OpenGL crashes Qt's compositing
    if (softwareForced()) useSoftware("forced (--software-preview or SLOPCAP_SOFTWARE_PREVIEW)");
    else if (const QString why = glMissing(); !why.isEmpty()) useSoftware(QString("OpenGL 3.3 isn't available here (%1)").arg(why));
    else gl_ = new GlView(this);
    overlayLayer_ = new OverlayLayer(this);   // after the GPU view, so it stacks on top
    setMinimumSize(320, 240);
    setFocusPolicy(Qt::StrongFocus);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &PreviewWidget::poll);
    fpsClock_.start();
}

PreviewWidget::~PreviewWidget() {
    disconnect(glLost_);   // the GPU view's context goes after this body, when renderer_ already has
    if (glReady_ && gl_) {
        gl_->makeCurrent();
        renderer_.destroy();
        gl_->doneCurrent();
    }
}

void PreviewWidget::makeCurrent() {
    ++ownContextSwitches_;
    gl_->makeCurrent();
}

void PreviewWidget::refresh() {
    if (gl_) gl_->update();   // paintGL also repaints the overlays
    else overlayLayer_->update();
}

void PreviewWidget::useSoftware(const QString& why) {
    if (soft_) return;
    soft_ = true;
    softReason_ = why.left(300);
    qWarning().noquote() << "preview: drawing in software:" << softReason_;
    disconnect(glLost_);
    if (glReady_ && gl_) {   // let go of the GPU objects while their context is there
        makeCurrent();
        renderer_.destroy();
        gl_->doneCurrent();
    }
    glReady_ = false;
    gpuStallClock_.invalidate();
    pending_ = !shownPixels_.empty();   // the frame the GPU view was given: drawn at once
    if (gl_) {
        // Not deleted here: this can be inside its own initializeGL
        QOpenGLWidget* g = gl_;
        gl_ = nullptr;
        QTimer::singleShot(0, g, [g] {
            g->hide();
            g->deleteLater();
        });
    }
    if (overlayLayer_) overlayLayer_->update();
}

void PreviewWidget::checkGpuStall() {
    // No paints is normal while nothing is on screen (minimised, hidden): only a window that is shown should paint
    const QWindow* win = window()->windowHandle();
    if (!isVisible() || !win || !win->isExposed()) {
        gpuStallClock_.invalidate();
        return;
    }
    if (gpuProbeClock_.isValid() && gpuProbeClock_.elapsed() < kGpuProbeMs) return;
    gpuProbeClock_.start();
    // The session may have changed under the GPU view (a Remote Desktop connection): what does a new context get now?
    if (const QString why = probeGl(); !why.isEmpty()) {
        useSoftware(QString("the GPU view stopped painting and OpenGL 3.3 isn't available any more (%1)").arg(why));
    } else if (static bool said = false; !said) {   // (once: a GPU view that waits for a reason of its own asks every 10 s)
        said = true;
        qInfo().noquote() << "preview: the GPU view hasn't painted for" << gpuStallClock_.elapsed() / 1000 << "s; OpenGL 3.3 is still here";
    }
}

void PreviewWidget::setSource(LatestFrame* source, Bayer bayer) {
    source_ = source;
    bayer_ = bayer;
    shownClock_.invalidate();   // show the new source's first frame at once, balanced at once
    wbClock_.invalidate();
    peakWhite_ = 0;
    if (source_) {
        source_->request();
        timer_.start(8);   // poll faster than the display so a frame waits at most ~8 ms
    } else {
        timer_.stop();
        fps_ = 0;
    }
}

void PreviewWidget::setAutoStretch(bool on) { auto_ = on; }

void PreviewWidget::setAutoWhiteBalance(bool on) {
    autoWb_ = on;
    if (!on) levels_.wb = {1, 1, 1};
}

void PreviewWidget::setLevels(const Levels& lv) {
    auto_ = false;
    const auto wb = levels_.wb;
    levels_ = lv;
    levels_.wb = wb;
    if (glReady_ && !timer_.isActive()) {   // paused: re-stretch the frame on screen
        makeCurrent();
        renderer_.reprocess(levels_);
        gl_->doneCurrent();
        refresh();
    } else if (soft_ && !timer_.isActive()) {
        shownLevels_ = levels_;
        refresh();
    }
}

void PreviewWidget::setOverlay(const QString& key, Overlay overlay) {
    if (!overlay && !overlays_.contains(key)) return;   // nothing to remove (the target box is cleared every frame without a target)
    if (overlay) overlays_[key] = std::move(overlay);
    else overlays_.erase(key);
    overlayDirty_ = true;
    if (!timer_.isActive()) updateOverlays();   // not previewing: no poll to do it
}

void PreviewWidget::setCrosshair(bool on) {
    crosshair_ = on;
    overlayDirty_ = true;
    if (!timer_.isActive()) updateOverlays();
}

void PreviewWidget::updateOverlays() {
    // Only the overlay layer: the picture under it hasn't changed. At most once per shown frame while previewing, as
    // the target box moves with every frame.
    if (timer_.isActive() && overlayClock_.isValid() && static_cast<double>(overlayClock_.elapsed()) < frameMs() - 2.0) return;
    overlayClock_.start();
    overlayDirty_ = false;
    overlayLayer_->update();
}

double PreviewWidget::refreshMs() const {
    const double hz = screen() && screen()->refreshRate() > 1 ? screen()->refreshRate() : 60.0;
    return 1000.0 / hz;
}

double PreviewWidget::frameMs() const { return displayLimit_ > 0 ? std::max(refreshMs(), 1000.0 / displayLimit_) : refreshMs(); }

void PreviewWidget::fitToWindow() {
    zoom_ = 1;
    centre_ = {-1, -1};
    refresh();
    emit zoomChanged();
}

void PreviewWidget::zoomOneToOne() { zoomTo(1.0); }

void PreviewWidget::zoomTo(double k) {
    const double fs = fitScale();
    zoom_ = fs > 0 ? k / fs : 1;
    refresh();
    emit zoomChanged();
}

void PreviewWidget::setDebayer(bool on) { debayer_ = on; }

void PreviewWidget::initializeGL() {
    if (soft_) return;
    // A context made again (the view moved to another window, the session changed) can be a lesser one
    const QOpenGLContext* ctx = gl_->context();
    if (const QSurfaceFormat f = ctx->format(); ctx->isOpenGLES() || f.majorVersion() * 10 + f.minorVersion() < 33) {
        useSoftware(QString("the GPU view's OpenGL context is %1 %2.%3, not 3.3")
                        .arg(ctx->isOpenGLES() ? "OpenGL ES" : "OpenGL").arg(f.majorVersion()).arg(f.minorVersion()));
        return;
    }
    try {
        renderer_.initialize();
        glReady_ = true;
        // Qt swaps in a new context when the view lands in a different window: started inside a grab while hidden (the
        // window opened on the Focus tab), then shown. Let go of this one's objects; the next initializeGL starts again.
        disconnect(glLost_);
        glLost_ = connect(gl_->context(), &QOpenGLContext::aboutToBeDestroyed, this, [this] {
            if (!glReady_) return;
            makeCurrent();
            renderer_.destroy();
            gl_->doneCurrent();
            glReady_ = false;
            pending_ = false;
        });
    } catch (const std::exception& e) {
        // The probe said 3.3, but the renderer can't start (shaders, framebuffers)
        useSoftware(QString("the GPU renderer can't start (%1)").arg(QString::fromLocal8Bit(e.what())));
    }
}

void PreviewWidget::poll() {
    // A GPU view that is on screen but not started yet gets a moment; a hidden one (the window opened on the Focus tab)
    // may not start for a long time, and focus sweeps can't wait for it.
    if (glReady_ && gpuStallClock_.isValid() && gpuStallClock_.elapsed() >= kGpuStallMs) checkGpuStall();
    const LatestFrame::Frame* f = nullptr;
    if (source_ && (glReady_ || soft_ || !isVisible())) f = source_->take();   // valid until the next take()
    bool shown = false;
    if (f) {
        // Every frame goes to the analyses (focus, collimation, ...); the display work only to one per shown frame (the
        // display limit, at most the screen's rate), and not while the last one still waits for its paint (unless no
        // paint has come for 100 ms: minimised). Done for every frame, up to 125 a second, it kept SlopCap's window
        // thread busy (2026-10-29).
        const bool waiting = pending_ && shownClock_.elapsed() < 100;
        shown = !waiting && (!shownClock_.isValid() || static_cast<double>(shownClock_.elapsed()) >= frameMs() - 2.0);
        if (shown) present(*f);
        rawShown_ = shown;
        emit rawFrame(*f);
        rawShown_ = false;
    }
    // Overlays the analyses changed go out with the frame's paint: the window is composited once per shown frame, not
    // again for each layer that changed in between. Without paints (no frames), on their own after 100 ms.
    if (overlayDirty_ && (shown || !shownClock_.isValid() || shownClock_.elapsed() >= 100)) updateOverlays();
}

void PreviewWidget::present(const LatestFrame::Frame& f) {
    shownClock_.start();
    const auto& fi = f.info;
    const auto pixels = std::span(f.pixels).first(fi.bytes);
    const auto px = static_cast<std::size_t>(fi.roi.width) * static_cast<std::size_t>(fi.roi.height);
    const auto hist = histogram(pixels, fi.bitDepth, histogramStride(px));
    if (auto_) {
        const auto wb = levels_.wb;
        levels_ = autoLevels(hist);
        levels_.wb = wb;
    }
    if (autoWb_ && bayer_ != Bayer::None) {
        // ten times a second: smoothed anyway, so seeing and noise don't make the colour flicker
        if (!wbClock_.isValid() || wbClock_.elapsed() >= 100) {
            wbClock_.start();
            const auto g = autoWhiteBalance(pixels, fi.roi.width, fi.roi.height, fi.bitDepth, bayer_);
            for (std::size_t c = 0; c < 3; ++c) levels_.wb[c] = levels_.wb[c] == 1.0 && c != 1 ? g[c] : 0.85 * levels_.wb[c] + 0.15 * g[c];
            // the gains apply before the levels: keep the white point above the balanced planet, so the gains don't paint
            // its bright zones white (the raw histogram that set it doesn't know about them)
            if (auto_) peakWhite_ = balancedPeak(pixels, fi.roi.width, fi.roi.height, fi.bitDepth, bayer_, levels_.wb) * 1.02;
        }
        if (auto_) levels_.white = std::clamp(peakWhite_, levels_.white, 1.0);
    }
    if (glReady_ || soft_) {
        // Uploaded in paintGL, where Qt makes the context current anyway: making it current here as well, per frame, is
        // costly on Intel's Windows driver. The software preview draws it when the overlay layer paints.
        shownPixels_.assign(pixels.begin(), pixels.end());
        shownInfo_ = fi;
        shownLevels_ = levels_;
        pending_ = true;
        if (soft_) {
            overlayLayer_->update();
        } else {
            gl_->update();
            if (!gpuStallClock_.isValid()) gpuStallClock_.start();   // until paintGL takes it
        }
    } else {
        refresh();
    }
    emit frameShown(hist, levels_, fi);
}

double PreviewWidget::fitScale() const {
    const QSize s = imageSize();
    if (s.isEmpty()) return 1;
    return std::min(static_cast<double>(width()) / s.width(), static_cast<double>(height()) / s.height());
}

QTransform PreviewWidget::imageToWidget() const {
    const QSize s = imageSize();
    const QPointF c = centre_.x() < 0 ? QPointF(s.width() / 2.0, s.height() / 2.0) : centre_;
    const double k = scale();
    return QTransform(k, 0, 0, k, width() / 2.0 - c.x() * k, height() / 2.0 - c.y() * k);
}

void PreviewWidget::paintGL() {
    if (!glReady_) {
        overlayLayer_->update();
        return;
    }
    gpuStallClock_.invalidate();
    if (pending_) {
        const auto& fi = shownInfo_;
        const QSize before = imageSize();
        auto lv = shownLevels_;
        if (!debayer_) lv.wb = {1, 1, 1};
        renderer_.process(shownPixels_.data(), fi.roi.width, fi.roi.height, fi.bitDepth, debayer_ ? bayer_ : Bayer::None, lv);
        pending_ = false;
        if (imageSize() != before) centre_ = {-1, -1};   // new ROI: recentre
        ++fpsFrames_;
        if (fpsClock_.elapsed() >= 1000) {
            fps_ = fpsFrames_ * 1000.0 / static_cast<double>(fpsClock_.restart());
            fpsFrames_ = 0;
        }
    }
    const qreal dpr = devicePixelRatioF();
    const QTransform t = imageToWidget();
    const QSize s = imageSize();
    const QRectF r = t.mapRect(QRectF(0, 0, s.width(), s.height()));
    renderer_.draw(gl_->defaultFramebufferObject(), static_cast<int>(width() * dpr), static_cast<int>(height() * dpr), r.x() * dpr,
                   r.y() * dpr, r.width() * dpr, r.height() * dpr);
    // The overlays sit in image coordinates: repaint them when zoom, pan, size or the image changed, not with every
    // frame (Qt then copies the whole overlay layer into a texture, every paint).
    if (t != overlayTransform_) {
        overlayTransform_ = t;
        overlayLayer_->update();
    }
}

void PreviewWidget::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    if (gl_) gl_->setGeometry(rect());
    overlayLayer_->setGeometry(rect());
}

void PreviewWidget::paintSoftware(QPainter& p) {
    if (pending_) {   // a new frame
        pending_ = false;
        ++softFrame_;
        const QSize before = softSize_;
        softSize_ = QSize(shownInfo_.roi.width, shownInfo_.roi.height);
        if (softSize_ != before) centre_ = {-1, -1};   // new ROI: recentre
        ++fpsFrames_;
        if (fpsClock_.elapsed() >= 1000) {
            fps_ = fpsFrames_ * 1000.0 / static_cast<double>(fpsClock_.restart());
            fpsFrames_ = 0;
        }
    }
    p.fillRect(rect(), QColor(10, 10, 13));   // the GPU view's background
    if (softSize_.isEmpty() || shownPixels_.empty()) return;
    // The image pixels on screen (whole ones), drawn at the screen's resolution when shrinking and at the image's when
    // enlarging, where the painter repeats them (as the GPU view does, to show the real pixels)
    const QTransform t = imageToWidget();
    const QRectF vis = t.mapRect(QRectF(0, 0, softSize_.width(), softSize_.height())).intersected(QRectF(rect()));
    if (vis.isEmpty()) return;
    const QRectF sf = t.inverted().mapRect(vis);
    const QRect src = QRect(QPoint(static_cast<int>(std::floor(sf.left())), static_cast<int>(std::floor(sf.top()))),
                            QPoint(static_cast<int>(std::ceil(sf.right())) - 1, static_cast<int>(std::ceil(sf.bottom())) - 1))
                          .intersected(QRect(QPoint(0, 0), softSize_));
    if (src.isEmpty()) return;
    const QRectF target = t.mapRect(QRectF(src));
    const qreal dpr = devicePixelRatioF();
    const QSize out(std::clamp(static_cast<int>(std::ceil(target.width() * dpr)), 1, src.width()),
                    std::clamp(static_cast<int>(std::ceil(target.height() * dpr)), 1, src.height()));
    Levels lv = shownLevels_;
    if (!debayer_) lv.wb = {1, 1, 1};
    if (softImageFrame_ != softFrame_ || softSource_ != src || softOut_ != out || softDebayer_ != debayer_ || !sameLevels(softLevels_, lv)) {
        if (softImage_.size() != out) softImage_ = QImage(out, QImage::Format_RGB32);
        const auto& fi = shownInfo_;
        softRenderer_.render(std::span<const std::byte>(shownPixels_), fi.roi.width, fi.roi.height, fi.bitDepth, debayer_ ? bayer_ : Bayer::None,
                             lv, src.x(), src.y(), src.width(), src.height(), reinterpret_cast<uint32_t*>(softImage_.bits()), out.width(),
                             out.height(), softImage_.bytesPerLine() / 4);
        softImageFrame_ = softFrame_;
        softSource_ = src;
        softOut_ = out;
        softDebayer_ = debayer_;
        softLevels_ = lv;
    }
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.drawImage(target, softImage_);
    p.restore();
    // say so, small, in a corner: it explains a lower frame rate
    p.save();
    QFont note = font();
    note.setPointSizeF(std::max(6.0, note.pointSizeF() * 0.8));
    p.setFont(note);
    p.setPen(QColor(150, 150, 160, 150));
    p.drawText(rect().adjusted(8, 0, -8, -6), Qt::AlignLeft | Qt::AlignBottom, "software preview");
    p.restore();
}

void PreviewWidget::paintOverlays(QPainter& p) const {
    if (!hasImage() || (overlays_.empty() && !crosshair_)) return;
    const QTransform t = imageToWidget();
    const QSize s = imageSize();
    p.setRenderHint(QPainter::Antialiasing);
    if (crosshair_) {
        p.setPen(QPen(QColor(255, 80, 80, 170), 1));
        const QPointF c = t.map(QPointF(s.width() / 2.0, s.height() / 2.0));
        p.drawLine(QPointF(c.x(), 0), QPointF(c.x(), height()));
        p.drawLine(QPointF(0, c.y()), QPointF(width(), c.y()));
        p.drawEllipse(c, 30, 30);
    }
    p.setTransform(t);
    for (const auto& [_, o] : overlays_) {
        p.save();
        o(p, scale());
        p.restore();
    }
}

void PreviewWidget::wheelEvent(QWheelEvent* e) {
    if (!hasImage()) return;
    const QPointF at = e->position();
    const QPointF img = imageToWidget().inverted().map(at);   // keep this image point under the cursor
    const double factor = std::pow(1.0015, e->angleDelta().y());
    zoom_ = std::clamp(zoom_ * factor, 0.5, 64.0);
    const double k = scale();
    centre_ = QPointF(img.x() - (at.x() - width() / 2.0) / k, img.y() - (at.y() - height() / 2.0) / k);
    refresh();
    emit zoomChanged();
}

void PreviewWidget::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    dragging_ = true;
    dragStart_ = e->position();
    const QSize s = imageSize();
    dragCentre_ = centre_.x() < 0 ? QPointF(s.width() / 2.0, s.height() / 2.0) : centre_;
    setCursor(Qt::ClosedHandCursor);
}

void PreviewWidget::mouseMoveEvent(QMouseEvent* e) {
    if (!dragging_) return;
    centre_ = dragCentre_ - (e->position() - dragStart_) / scale();
    refresh();
}

void PreviewWidget::mouseReleaseEvent(QMouseEvent*) {
    dragging_ = false;
    unsetCursor();
}

void PreviewWidget::mouseDoubleClickEvent(QMouseEvent*) { fitToWindow(); }

void PreviewWidget::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_F) fitToWindow();
    else if (e->key() == Qt::Key_1) zoomOneToOne();
    else if (e->key() == Qt::Key_C) setCrosshair(!crosshair_);
    else QWidget::keyPressEvent(e);
}

void PreviewWidget::contextMenuEvent(QContextMenuEvent* e) {
    if (!hasImage()) return;
    const QPointF img = imageToWidget().inverted().map(QPointF(e->pos()));
    QMenu m(this);
    m.addAction("Centre ROI here", this, [this, img] { emit centreRequested(img); });
    m.addSeparator();
    m.addAction("Fit (F)", this, &PreviewWidget::fitToWindow);
    m.addAction("1:1 (1)", this, &PreviewWidget::zoomOneToOne);
    auto* ch = m.addAction("Crosshair (C)", this, [this] { setCrosshair(!crosshair_); });
    ch->setCheckable(true);
    ch->setChecked(crosshair_);
    m.exec(e->globalPos());
}

}  // namespace slopcap::preview
