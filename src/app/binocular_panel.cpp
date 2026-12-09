#include "app/binocular_panel.hpp"

#include "app/theme.hpp"
#include "camera/open_camera.hpp"
#include "util/nap.hpp"

#include <QButtonGroup>
#include <QDebug>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <span>
#include <vector>

namespace slopcap::app {

namespace {

using Clock = std::chrono::steady_clock;
using analysis::Planes;

// The share of each wavelet layer (finest first) the mono camera supplies with Detail at 50 % (twice that at 100 %,
// up to all of it). Chosen on simulated pairs with their ground truth: the finest detail that still costs next to no
// error. (The layers' gains follow each stack's own blur: analysis::sharpeningFor.)
constexpr std::array<float, analysis::kFusionLayers> kDetailShare{1.f, 0.5f, 0.2f, 0.f, 0.f};
constexpr int kWindows[] = {5, 10, 20};   // seconds
constexpr double kMinFramesToRegister = 100;
constexpr auto kFusionEvery = std::chrono::seconds(1);   // how often the picture is made afresh

/// The display's levels for a picture: the sky in each channel (what the camera's offset and the sky glow leave: a
/// planet covers well under nine tenths of the frame, so the 10th percentile is sky), and how far above it the
/// brightest part reaches (99.9th percentile of the brightest channel).
struct DisplayLevels {
    std::array<float, 3> black{};
    float range = 0;
};

DisplayLevels levelsOf(const Planes& p) {
    DisplayLevels lv;
    const std::size_t n = p.area();
    const std::array<const float*, 3> ch{p.plane(0), p.plane(std::min(1, p.channels - 1)), p.plane(std::min(2, p.channels - 1))};   // a mono one: thrice
    std::vector<float> v;
    v.reserve(n / 7 + 1);
    for (std::size_t c = 0; c < 3; ++c) {
        v.clear();
        for (std::size_t i = 0; i < n; i += 7) v.push_back(ch[c][i]);
        const auto at = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 10);
        std::nth_element(v.begin(), at, v.end());
        lv.black[c] = *at;
    }
    v.clear();
    for (std::size_t i = 0; i < n; i += 7) v.push_back(std::max({ch[0][i] - lv.black[0], ch[1][i] - lv.black[1], ch[2][i] - lv.black[2]}));
    const auto at = v.begin() + static_cast<std::ptrdiff_t>(v.size() * 999 / 1000);
    std::nth_element(v.begin(), at, v.end());
    lv.range = *at;
    return lv;
}

/// R, G, B planes to a picture: each channel's black to black, `range` above it to white, then the display gamma.
QImage toImage(const Planes& p, const DisplayLevels& lv, double gamma) {
    QImage img(p.width, p.height, QImage::Format_RGB888);
    std::array<uchar, 1024> lut;
    for (std::size_t i = 0; i < lut.size(); ++i)
        lut[i] = static_cast<uchar>(std::lround(255.0 * std::pow(static_cast<double>(i) / (lut.size() - 1), 1.0 / gamma)));
    const float k = lv.range > 0 ? 1023.f / lv.range : 0.f;
    for (int y = 0; y < p.height; ++y) {
        uchar* line = img.scanLine(y);
        const std::size_t row = static_cast<std::size_t>(y) * p.width;
        for (int c = 0; c < 3; ++c) {
            const float* s = p.plane(c) + row;
            const float black = lv.black[static_cast<std::size_t>(c)];
            for (int x = 0; x < p.width; ++x) line[3 * x + c] = lut[static_cast<std::size_t>(std::clamp((s[x] - black) * k, 0.f, 1023.f))];
        }
    }
    return img;
}

/// A frame as the camera gives it, as a picture at the levels of toImage (on the stacks' 8-bit scale, after the white
/// balance): bilinear for a mosaic, each colour from the sites that carry it. Samples are taken on a 12-bit scale, so
/// the mean of two or four neighbours is still an index into a table per channel: a few milliseconds a frame, where
/// preview::renderRgb's floating point per pixel takes a hundred, and the fusion waits for this.
QImage frameImage(std::span<const std::byte> pixels, int w, int h, int bitDepth, Bayer bayer, const DisplayLevels& lv, const std::array<float, 3>& wb,
                  double gamma) {
    std::array<std::array<uchar, 4096>, 3> lut;
    const double range = lv.range > 0 ? lv.range : 255.0;
    for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t q = 0; q < lut[c].size(); ++q) {
            const double x = std::clamp((static_cast<double>(q) / 16.0 * wb[c] - lv.black[c]) / range, 0.0, 1.0);
            lut[c][q] = static_cast<uchar>(std::lround(255.0 * std::pow(x, 1.0 / gamma)));
        }
    const std::byte* p = pixels.data();
    const bool wide = bitDepth > 8;
    auto at = [&](int x, int y) {
        const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
        return wide ? (std::to_integer<unsigned>(p[2 * i]) | (std::to_integer<unsigned>(p[2 * i + 1]) << 8)) >> 4 : std::to_integer<unsigned>(p[i]) << 4;
    };
    QImage img(w, h, QImage::Format_RGB888);
    if (bayer == Bayer::None || w < 2 || h < 2) {
        for (int y = 0; y < h; ++y) {
            uchar* line = img.scanLine(y);
            for (int x = 0; x < w; ++x) {
                const unsigned q = at(x, y);
                line[3 * x] = lut[0][q], line[3 * x + 1] = lut[1][q], line[3 * x + 2] = lut[2][q];
            }
        }
        return img;
    }
    // the colour (0 R, 1 G, 2 B) of the 2x2 block's sites, in reading order
    const std::array<int, 4> site = bayer == Bayer::RGGB   ? std::array{0, 1, 1, 2}
                                    : bayer == Bayer::GRBG ? std::array{1, 0, 2, 1}
                                    : bayer == Bayer::GBRG ? std::array{1, 2, 0, 1}
                                                           : std::array{2, 1, 1, 0};
    auto mirror = [](int v, int n) { return v < 0 ? -v : v >= n ? 2 * n - 2 - v : v; };   // back inside, on the same colour
    for (int y = 0; y < h; ++y) {
        uchar* line = img.scanLine(y);
        for (int x = 0; x < w; ++x) {
            unsigned sum[3] = {0, 0, 0}, n[3] = {0, 0, 0};
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int c = site[static_cast<std::size_t>(((y + dy) & 1) * 2 + ((x + dx) & 1))];
                    sum[c] += at(mirror(x + dx, w), mirror(y + dy, h));
                    ++n[c];
                }
            const int own = site[static_cast<std::size_t>((y & 1) * 2 + (x & 1))];
            for (int c = 0; c < 3; ++c) line[3 * x + c] = lut[static_cast<std::size_t>(c)][c == own ? at(x, y) : sum[c] / n[c]];
        }
    }
    return img;
}

QString describe(Bayer b) { return b == Bayer::None ? "mono" : "colour"; }

}  // namespace

// ---------------------------------------------------------------- StackedView

StackedView::StackedView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void StackedView::present(const QImage& picture, const QString& caption, const std::vector<Pane>& beside) {
    picture_ = picture, beside_ = beside, caption_ = caption;
    if (beside_.empty() == (cursor().shape() == Qt::PointingHandCursor)) setCursor(beside_.empty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
    update();
}

void StackedView::setMessage(const QString& text) {
    if (message_ == text && picture_.isNull() && beside_.empty()) return;
    message_ = text;
    picture_ = {};
    beside_.clear();
    update();
}

std::vector<QRectF> StackedView::placed(QRectF* pictureRoom) const {
    std::vector<QRectF> at(beside_.size() + 1);
    auto fit = [](const QSize& img, const QRectF& area) {
        const double s = std::min(area.width() / img.width(), area.height() / img.height());
        return QRectF(area.center().x() - img.width() * s / 2, area.center().y() - img.height() * s / 2, img.width() * s, img.height() * s);
    };
    if (const int one = alone(); one >= 0) {
        // one of them, over the whole view
        const auto i = static_cast<std::size_t>(one);
        at[i] = fit(i < beside_.size() ? beside_[i].image.size() : picture_.size(), rect());
        return at;
    }
    if (picture_.isNull() && beside_.empty()) return at;
    // the frames in a column on the left, each as large as its share of the height allows and at most half the width
    // between them; the picture in what is left, and the whole centred. Between the column and the picture, room for
    // the lines that join them.
    constexpr double kGap = 12;
    const auto count = static_cast<double>(beside_.size());
    double column = 0, cell = 0;
    if (!beside_.empty()) {
        cell = (height() - kGap * (count - 1)) / count;
        double aspect = 0;
        for (const Pane& b : beside_) aspect = std::max(aspect, static_cast<double>(b.image.width()) / b.image.height());
        column = std::min((width() - kJoin) / 2.0, cell * aspect);
    }
    const QSizeF size = picture_.isNull() ? beside_.front().image.size() : picture_.size();   // the picture's, or the room kept for it
    const double room = width() - (column > 0 ? column + kJoin : 0);
    const double wide = size.width() * std::min(room / size.width(), height() / size.height());
    const double left = (room - wide) / 2;
    for (std::size_t i = 0; i < beside_.size(); ++i)
        at[i] = fit(beside_[i].image.size(), QRectF(left, static_cast<double>(i) * (cell + kGap), column, cell));
    const QRectF area(left + (column > 0 ? column + kJoin : 0), 0, wide, height());
    if (pictureRoom) *pictureRoom = area;
    if (!picture_.isNull()) at.back() = fit(picture_.size(), area);
    return at;
}

void StackedView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kGround);
    auto say = [&](const QRectF& area, const QString& text) {
        p.setPen(theme::kMuted);
        p.drawText(area.adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap, text);
    };
    if (picture_.isNull() && beside_.empty()) {
        say(rect(), message_);
        return;
    }
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto draw = [&](const QImage& img, const QRectF& to, const QString& caption) {
        p.drawImage(to, img);
        if (caption.isEmpty()) return;
        p.setFont(theme::monoFont(9));
        const QRectF box = p.fontMetrics().boundingRect(caption).adjusted(-8, -4, 8, 4).translated(to.left() + 18, to.top() + 22);
        p.fillRect(box, QColor(13, 15, 18, 200));
        p.setPen(theme::kText);
        p.drawText(box, Qt::AlignCenter, caption);
    };
    QRectF room;
    const std::vector<QRectF> at = placed(&room);
    if (const int one = alone(); one >= 0) {
        const auto i = static_cast<std::size_t>(one);
        const bool frame = i < beside_.size();
        draw(frame ? beside_[i].image : picture_, at[i], (frame ? beside_[i].caption : caption_) + " · click for all of them");
        return;
    }
    for (std::size_t i = 0; i < beside_.size(); ++i) draw(beside_[i].image, at[i], beside_[i].caption);
    if (picture_.isNull()) {
        say(room, caption_);
        return;
    }
    const QRectF pic = at.back();
    draw(picture_, pic, caption_);
    if (beside_.empty()) return;

    // two views in, one out: a line from each frame to where they meet, and an arrow from there into the picture
    const QPointF meet(pic.left() - kJoin / 2, pic.center().y());
    p.setRenderHint(QPainter::Antialiasing);
    QPen pen(theme::kAccent, 2);
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCapStyle(Qt::RoundCap);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    for (std::size_t i = 0; i < beside_.size(); ++i) {
        QPainterPath line;
        line.moveTo(at[i].right() + 4, at[i].center().y());
        line.lineTo(meet.x(), at[i].center().y());
        line.lineTo(meet);
        p.drawPath(line);
    }
    const QPointF tip(pic.left() - 3, meet.y());
    p.drawLine(meet, tip - QPointF(6, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(theme::kAccent);
    p.drawPolygon(QPolygonF({tip, tip + QPointF(-9, -6), tip + QPointF(-9, 6)}));
    // where they meet: added together
    p.setBrush(theme::kGround);
    p.setPen(pen);
    p.drawEllipse(meet, 9, 9);
    p.drawLine(meet - QPointF(4, 0), meet + QPointF(4, 0));
    p.drawLine(meet - QPointF(0, 4), meet + QPointF(0, 4));
}

int StackedView::alone() const {
    const int panes = static_cast<int>(beside_.size());
    if (panes == 0 || alone_ < 0 || alone_ > panes || (alone_ == panes && picture_.isNull())) return -1;
    return alone_;
}

QRectF StackedView::drawnAt(int pane) const {
    const std::vector<QRectF> at = placed();
    return pane >= 0 && pane < static_cast<int>(at.size()) ? at[static_cast<std::size_t>(pane)] : QRectF();
}

void StackedView::mousePressEvent(QMouseEvent* e) {
    aloneBeforeClick_ = -1;
    if (e->button() != Qt::LeftButton || beside_.empty()) return QWidget::mousePressEvent(e);
    aloneBeforeClick_ = alone();
    int under = -1;
    if (aloneBeforeClick_ < 0) {   // all of them showing: the one under the click; one showing: back to all
        const std::vector<QRectF> at = placed();
        for (std::size_t i = 0; i < at.size(); ++i)
            if (at[i].contains(e->position())) under = static_cast<int>(i);
    }
    alone_ = under;
    update();
}

void StackedView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return QWidget::mouseDoubleClickEvent(e);
    if (aloneBeforeClick_ >= 0) alone_ = aloneBeforeClick_;   // the pair's first click took it out of the whole view: back
    aloneBeforeClick_ = -1;
    update();
    emit fullViewRequested();
}

// ---------------------------------------------------------------- Feeder

/// One camera's frames into its live stack, on a thread of its own: takes the newest frame whenever it's done with the
/// one before, so a camera faster than the stacker just has some of its frames left out.
class BinocularPanel::Feeder {
public:
    struct Last {
        std::vector<std::byte> pixels;
        FrameInfo info;
        Bayer bayer = Bayer::None;
    };

    explicit Feeder(Clock::time_point epoch) : epoch_(epoch), thread_([this] { run(); }) {}
    ~Feeder() {
        stop_ = true;
        thread_.join();
    }

    LatestFrame tap;
    analysis::LiveStack stack;
    std::atomic<int> bayer{0};
    std::atomic<bool> active{false};

    bool last(Last& out) const {
        const std::lock_guard lock(mutex_);
        if (last_.pixels.empty()) return false;
        out = last_;
        return true;
    }
    /// The share of the camera's frames that went into the stack.
    double used() const {
        const uint64_t taken = taken_.load(), span = lastSeq_.load() - firstSeq_.load() + 1;
        return taken > 1 && span > 0 ? std::min(1.0, static_cast<double>(taken) / static_cast<double>(span)) : 0;
    }
    void forget() {
        stack.reset();
        taken_ = 0;
        const std::lock_guard lock(mutex_);
        last_.pixels.clear();
        ++forgotten_;
    }

private:
    void run() {
        while (!stop_) {
            if (!active) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }
            const LatestFrame::Frame* f = tap.take();
            if (!f) {
                nap(std::chrono::microseconds(500));
                continue;
            }
            const auto kind = static_cast<Bayer>(bayer.load());
            const auto px = std::span(f->pixels).first(f->info.bytes);
            uint64_t before = 0;
            {
                const std::lock_guard lock(mutex_);
                before = forgotten_;
            }
            stack.add(px, f->info.roi.width, f->info.roi.height, f->info.bitDepth, kind, std::chrono::duration<double>(Clock::now() - epoch_).count());
            if (taken_ == 0 || f->info.sequence < lastSeq_) firstSeq_ = f->info.sequence, taken_ = 0;   // the first, or a new stream
            lastSeq_ = f->info.sequence;
            ++taken_;
            const std::lock_guard lock(mutex_);
            if (forgotten_ != before) continue;   // its camera went while this frame was stacked: not one to show
            last_.pixels.assign(px.begin(), px.end());
            last_.info = f->info;
            last_.bayer = kind;
        }
    }

    Clock::time_point epoch_;
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> firstSeq_{0}, lastSeq_{0}, taken_{0};
    mutable std::mutex mutex_;
    Last last_;
    uint64_t forgotten_ = 0;   ///< how often forget() was called (under mutex_)
    std::thread thread_;   // last: it uses everything above
};

struct BinocularPanel::Shared {
    std::mutex mutex;
    std::condition_variable wake;
    bool stop = false, active = false, dirty = false;
    // set by the window's thread
    analysis::FusionSettings fusion;
    double gamma = 1.4;
    View view = Fused;
    // set by the fusion thread
    QImage picture;
    std::vector<StackedView::Pane> beside;
    QString caption, waiting;
    std::optional<analysis::Similarity> similarity;
    std::array<double, 3> colourMean{};   ///< the colour stack's R, G, B over the disc, as stacked
    double fusionMs = 0;
    double blurFirst = 0, blurSecond = 0;   ///< each camera's stack: its limb's width, px (0: not measured)
    uint64_t pictures = 0;
};

// ---------------------------------------------------------------- BinocularPanel

BinocularPanel::BinocularPanel(QObject* parent)
    : QObject(parent), secondReadings_(std::make_shared<CameraReadings>()), shared_(std::make_unique<Shared>()) {
    const auto epoch = Clock::now();
    first_ = std::make_unique<Feeder>(epoch);
    second_ = std::make_unique<Feeder>(epoch);
    view_ = new StackedView;
    view_->setMessage("Connect a camera and point it at a planet");
    buildLeft();
    buildRight();
    settingsChanged();
    refresh();   // (what the cameras' lines say from the start, before the timer's first turn)
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &BinocularPanel::refresh);
    timer->start(500);
    fusion_ = std::thread([this] { fusionLoop(); });
}

BinocularPanel::~BinocularPanel() {
    {
        const std::lock_guard lock(shared_->mutex);
        shared_->stop = true;
    }
    shared_->wake.notify_all();
    fusion_.join();
    if (secondSession_) secondSession_->stop();
    secondSession_.reset();
    secondCamera_.reset();
    for (QWidget* w : {left_, right_, static_cast<QWidget*>(view_)})
        if (!w->parent()) delete w;
}

LatestFrame* BinocularPanel::tap() { return &first_->tap; }

void BinocularPanel::buildLeft() {
    left_ = new QWidget;
    auto* l = new QVBoxLayout(left_);
    l->setContentsMargins(16, 16, 16, 16);
    l->setSpacing(14);
    l->addWidget(theme::section("Live stack"));
    // what this is: in the tips window (app/tips_window.hpp), not in the controls' way
    auto* how = theme::button("How this works");
    how->setToolTip("What the live stack does, with one camera and with two, in a window of its own");
    connect(how, &QPushButton::clicked, this, &BinocularPanel::howRequested);
    l->addWidget(how);

    l->addWidget(theme::section("First camera"));
    firstName_ = theme::label("The Capture tab's camera", "muted");
    firstName_->setWordWrap(true);
    l->addWidget(firstName_);
    firstState_ = theme::label("—", "mono");
    firstState_->setWordWrap(true);
    l->addWidget(firstState_);

    // (which camera it is, and connecting it: the rail's Cameras pane)
    l->addWidget(theme::section("Second camera"));
    secondState_ = theme::label("—", "mono");
    secondState_->setWordWrap(true);
    l->addWidget(secondState_);

    l->addWidget(theme::section("Stack"));
    auto* row = new QHBoxLayout;
    row->addWidget(theme::label("The last", "muted"));
    row->addWidget(theme::segmented({"5 s", "10 s", "20 s"}, window_, true), 1);
    l->addLayout(row);
    const int saved = QSettings().value("binocular/window", 10).toInt();
    window_->button(saved == 5 ? 0 : saved == 20 ? 2 : 1)->setChecked(true);
    connect(window_, &QButtonGroup::idClicked, this, [this](int id) {
        QSettings().setValue("binocular/window", kWindows[id]);
        startAgain();
    });
    auto* again = theme::button("Start again");
    again->setToolTip("Empty the stacks: after moving the telescope, or refocusing");
    l->addWidget(again);
    connect(again, &QPushButton::clicked, this, &BinocularPanel::startAgain);
    registration_ = theme::label("", "dim");
    registration_->setWordWrap(true);
    l->addWidget(registration_);
    l->addStretch(1);
}

void BinocularPanel::buildRight() {
    right_ = new QWidget;
    auto* r = new QVBoxLayout(right_);
    r->setContentsMargins(16, 16, 16, 16);
    r->setSpacing(14);
    r->addWidget(theme::section("Picture"));
    r->addWidget(theme::segmented({"Fused", "Compare", "Colour", "Mono"}, viewGroup_, true));
    viewGroup_->button(Fused)->setChecked(true);
    viewGroup_->button(Compare)->setToolTip("Each camera's newest frame as it gives it, beside the picture");
    viewGroup_->button(ColourOnly)->setToolTip("The colour camera's stack alone, sharpened the same way");
    viewGroup_->button(DetailOnly)->setToolTip("The mono camera's stack alone, sharpened the same way");
    connect(viewGroup_, &QButtonGroup::idClicked, this, [this](int id) { setView(static_cast<View>(id)); });

    QSettings st;
    auto slider = [&](const QString& name, const QString& tip, QSlider*& s, QLabel*& value, int min, int max, int at) {
        auto* top = new QHBoxLayout;
        top->addWidget(new QLabel(name));
        top->addStretch(1);
        value = theme::label("", "mono");
        top->addWidget(value);
        r->addLayout(top);
        s = new QSlider(Qt::Horizontal);
        s->setRange(min, max);
        s->setValue(at);
        s->setToolTip(tip);
        r->addWidget(s);
        connect(s, &QSlider::valueChanged, this, &BinocularPanel::settingsChanged);
    };
    slider("Detail from the mono camera", "How much of the fine layers comes from the mono camera instead of the colour one", detail_,
           detailValue_, 0, 100, st.value("binocular/detail", 50).toInt());
    slider("Sharpen",
           "Wavelet sharpening. At 100 % each camera's stack gets what its own blur calls for (measured at the planet's limb): "
           "more in poor seeing, less in good. It comes in as the stack deepens and its noise goes",
           sharpen_, sharpenValue_, 0, 200,
           st.value("binocular/sharpen", 100).toInt());
    slider("Brightness", "Display gamma", gamma_, gammaValue_, 10, 25, st.value("binocular/gamma", 14).toInt());

    r->addWidget(theme::section("White balance"));
    auto* wb = new QHBoxLayout;
    auto box = [&](const QString& name, QDoubleSpinBox*& b, const char* key) {
        wb->addWidget(theme::label(name, "muted"));
        b = new QDoubleSpinBox;
        b->setRange(0.2, 5.0);
        b->setSingleStep(0.01);
        b->setDecimals(2);
        b->setProperty("role", "mono");
        b->setValue(st.value(key, 1.0).toDouble());
        wb->addWidget(b, 1);
        connect(b, &QDoubleSpinBox::valueChanged, this, &BinocularPanel::settingsChanged);
    };
    box("Red", wbR_, "binocular/wbRed");
    box("Blue", wbB_, "binocular/wbBlue");
    r->addLayout(wb);
    auto* grey = theme::button("Balance on the planet");
    grey->setToolTip("Set red and blue so the whole disc averages grey");
    r->addWidget(grey);
    connect(grey, &QPushButton::clicked, this, &BinocularPanel::autoBalance);

    r->addWidget(theme::section("Stacks"));
    auto* grid = new QGridLayout;
    grid->setSpacing(8);
    grid->addWidget(theme::stat("Frames in the picture", framesValue_), 0, 0);
    grid->addWidget(theme::stat("Per frame", timeValue_), 0, 1);
    grid->addWidget(theme::stat("Seeing's shifts", shiftValue_), 1, 0);
    grid->addWidget(theme::stat("Fusion", fusionValue_), 1, 1);
    grid->addWidget(theme::stat("Blur at the limb", blurValue_), 2, 0, 1, 2);
    blurValue_->setToolTip("How far each stack has spread the planet's edge. The sharpening is set from it");
    r->addLayout(grid);
    r->addStretch(1);
}

void BinocularPanel::settingsChanged() {
    const double detail = detail_->value() / 100.0, sharpen = sharpen_->value() / 100.0;
    detailValue_->setText(QString("%1 %").arg(detail_->value()));
    sharpenValue_->setText(QString("%1 %").arg(sharpen_->value()));
    gammaValue_->setText(QString::number(gamma_->value() / 10.0, 'f', 1));
    QSettings st;
    st.setValue("binocular/detail", detail_->value());
    st.setValue("binocular/sharpen", sharpen_->value());
    st.setValue("binocular/gamma", gamma_->value());
    st.setValue("binocular/wbRed", wbR_->value());
    st.setValue("binocular/wbBlue", wbB_->value());
    {
        const std::lock_guard lock(shared_->mutex);
        shared_->fusion.strength = static_cast<float>(sharpen);
        for (std::size_t j = 0; j < kDetailShare.size(); ++j) shared_->fusion.detail[j] = static_cast<float>(std::min(1.0, kDetailShare[j] * detail * 2));
        shared_->fusion.whiteBalance = {static_cast<float>(wbR_->value()), 1.f, static_cast<float>(wbB_->value())};
        shared_->gamma = gamma_->value() / 10.0;
        shared_->dirty = true;
    }
    shared_->wake.notify_all();
}

void BinocularPanel::setView(View v) {
    viewGroup_->button(v)->setChecked(true);
    {
        const std::lock_guard lock(shared_->mutex);
        shared_->view = v;
        shared_->dirty = true;
    }
    shared_->wake.notify_all();
}

void BinocularPanel::setFirstCamera(const ICamera* camera) {
    const QString model = camera ? QString::fromStdString(camera->info().vendor + " " + camera->info().model) : QString();
    if (camera) first_->bayer = static_cast<int>(camera->info().bayer);
    if (model != firstModel_) first_->forget();   // another camera, or none: not the same picture
    firstModel_ = model;
    refresh();
}

void BinocularPanel::setActive(bool on) {
    if (on == active_) return;
    active_ = on;
    first_->active = on;
    second_->active = on;
    {
        const std::lock_guard lock(shared_->mutex);
        shared_->active = on;
        shared_->dirty = true;
    }
    shared_->wake.notify_all();
    refresh();
}

void BinocularPanel::connectSecond(const QString& spec) {
    if (secondSession_) secondSession_->stop();
    secondSession_.reset();
    secondCamera_.reset();
    second_->forget();
    secondModel_.clear();
    secondSpec_.clear();
    secondError_.clear();
    secondControls_.clear();
    secondValues_.clear();
    {
        const std::lock_guard lock(secondReadings_->mutex);
        secondReadings_->values.clear();
    }
    const QString s = spec.trimmed();
    if (!s.isEmpty()) {
        try {
            secondCamera_ = openCamera(s.toStdString());
            const auto& i = secondCamera_->info();
            second_->bayer = static_cast<int>(i.bayer);
            // its controls as they were left for this camera, whichever of the two it was then (as camera 1's are kept)
            QSettings st;
            st.beginGroup("cameras/" + cameraSettingsKey(i) + "/controls");
            for (const auto& key : st.childKeys()) {
                try {
                    secondCamera_->setControl(key.toStdString(), st.value(key).toDouble());
                } catch (const std::exception&) {
                    // controls differ between drivers / SDK versions: skip what this one doesn't take
                }
            }
            st.endGroup();
            // (asked before it streams: a camera takes calls from one thread)
            secondControls_ = secondCamera_->controls();
            for (const auto& c : secondControls_)
                if (const auto v = secondCamera_->control(c.name)) secondValues_[c.name] = *v;
            secondRoi_ = secondCamera_->roi();
            secondBits_ = secondCamera_->bitDepth();
            CaptureOptions opt;
            opt.stack = &second_->tap;
            opt.solve = &secondSolve_;   // copies only when a plate solve asks
            opt.guide = &secondGuide_;   // ... or the guider
            secondSession_ = std::make_unique<CaptureSession>(*secondCamera_, opt);
            secondSession_->start();
            secondModel_ = QString::fromStdString(i.vendor + " " + i.model);
            secondSpec_ = s;
            QSettings().setValue("binocular/second", s);
            qInfo().noquote() << "binocular: second camera" << s << "·" << secondModel_ << "·" << bayerName(i.bayer);
        } catch (const std::exception& e) {
            secondSession_.reset();
            secondCamera_.reset();
            secondControls_.clear();
            secondValues_.clear();
            secondError_ = cameraOpenError(s, e.what());
            qWarning().noquote() << "binocular: could not open the second camera" << s << "-" << e.what();
            emit message(QString("Second camera: %1").arg(e.what()));
        }
    } else {
        qInfo().noquote() << "binocular: second camera closed";
    }
    refresh();
    emit secondChanged();
}

const CameraInfo* BinocularPanel::secondInfo() const { return secondCamera_ ? &secondCamera_->info() : nullptr; }

std::optional<double> BinocularPanel::secondValue(const std::string& name) const {
    const auto it = secondValues_.find(name);
    return it == secondValues_.end() ? std::nullopt : std::optional(it->second);
}

void BinocularPanel::setSecondControl(const std::string& name, double value) {
    if (!secondCamera_ || !secondSession_) return;
    qInfo().noquote() << "binocular: second camera" << QString::fromStdString(name) << "=" << value;
    secondValues_[name] = value;
    QSettings().setValue("cameras/" + cameraSettingsKey(secondCamera_->info()) + "/controls/" + QString::fromStdString(name), value);
    secondSession_->post([name, value](ICamera& c) { c.setControl(name, value); });
}

CameraNow BinocularPanel::secondNow() {
    CameraNow now;
    if (!hasSecond()) {
        now.state = "Not connected";   // (the area's title and its note say it is optional: the longer text was cut off)
        return now;
    }
    const auto stacked = second_->stack.stats().added;
    now.state = !active_ ? QString("Connected · stacked on the Live stack tab")
                : stacked ? QString("Stacking · %1 frames").arg(stacked)
                          : QString("Connected · no planet in view yet");
    now.roi = secondRoi_;
    now.bitDepth = secondBits_;
    const auto s = secondSession_->stats();
    if (s.seconds >= 1) now.fps = s.captureFps;
    now.dropped = QString::number(s.cameraDropped);
    if (!s.error.empty()) now.state = "Stopped: " + QString::fromStdString(s.error);
    else if (!s.notice.empty()) now.state += " · " + QString::fromStdString(s.notice);   // (a setting it refused)
    now.values = secondValues_;
    // what it only reports (temperature, cooler): asked for now, shown at the next look
    readCamera(*secondCamera_, secondSession_.get(), secondControls_, secondReadings_);
    const std::lock_guard lock(secondReadings_->mutex);
    for (const auto& [name, v] : secondReadings_->values) now.values[name] = v;
    return now;
}

void BinocularPanel::startAgain() {
    analysis::LiveStackOptions opt;
    opt.windowSeconds = kWindows[std::clamp(window_->checkedId(), 0, 2)];
    for (Feeder* f : {first_.get(), second_.get()}) {
        f->stack.restart(opt);
        f->forget();
    }
}

void BinocularPanel::autoBalance() {
    std::array<double, 3> mean;
    {
        const std::lock_guard lock(shared_->mutex);
        mean = shared_->colourMean;
    }
    if (!(mean[0] > 0 && mean[1] > 0 && mean[2] > 0)) {
        emit message("No colour stack to balance on yet");
        return;
    }
    wbR_->setValue(mean[1] / mean[0]);
    wbB_->setValue(mean[1] / mean[2]);
}

void BinocularPanel::refresh() {
    auto state = [](const Feeder& f, const QString& model, bool connected) {
        if (!connected) return QString("not connected");
        const auto s = f.stack.stats();
        const QString kind = describe(static_cast<Bayer>(f.bayer.load()));
        if (s.added == 0) return QString("%1 · %2 · no planet in view yet").arg(model, kind);
        return QString("%1 · %2\n%3 frames stacked · %4 % of the camera's").arg(model, kind).arg(s.added).arg(std::lround(100 * f.used()));
    };
    firstName_->setVisible(firstModel_.isEmpty());
    firstState_->setText(state(*first_, firstModel_, !firstModel_.isEmpty()));
    secondState_->setText(hasSecond() ? state(*second_, secondModel_, true) : QString("not connected · Cameras, in the rail"));
    const auto a = first_->stack.stats(), b = second_->stack.stats();
    auto pair = [&](double x, double y, int decimals, const char* unit) {
        QStringList parts;
        if (a.added) parts << QString::number(x, 'f', decimals);
        if (b.added) parts << QString::number(y, 'f', decimals);
        return parts.isEmpty() ? QString("—") : parts.join(" / ") + unit;
    };
    framesValue_->setText(pair(a.frames, b.frames, 0, ""));
    timeValue_->setText(pair(a.msPerFrame, b.msPerFrame, 1, " ms"));
    shiftValue_->setText(pair(a.localShift, b.localShift, 1, " px"));
    std::optional<analysis::Similarity> sim;
    double ms = 0, blurFirst = 0, blurSecond = 0;
    {
        const std::lock_guard lock(shared_->mutex);
        sim = shared_->similarity, ms = shared_->fusionMs;
        blurFirst = shared_->blurFirst, blurSecond = shared_->blurSecond;
    }
    QStringList blurs;
    if (blurFirst > 0) blurs << QString::number(blurFirst, 'f', 1);
    if (blurSecond > 0) blurs << QString::number(blurSecond, 'f', 1);
    blurValue_->setText(blurs.isEmpty() ? QString("—") : blurs.join(" / ") + " px");
    fusionValue_->setText(ms > 0 ? QString("%1 ms").arg(ms, 0, 'f', 0) : QString("—"));
    registration_->setText(sim ? QString("The cameras are lined up: the colour camera's picture is %1 % the size of the mono one's, turned %2°.")
                                     .arg(100 * sim->scale(), 0, 'f', 2)
                                     .arg(sim->rotationDegrees(), 0, 'f', 2)
                               : QString());
}

QString BinocularPanel::summary() const {
    const auto a = first_->stack.stats(), b = second_->stack.stats();
    std::optional<analysis::Similarity> sim;
    uint64_t pictures = 0;
    double blurFirst = 0, blurSecond = 0;
    {
        const std::lock_guard lock(shared_->mutex);
        sim = shared_->similarity, pictures = shared_->pictures;
        blurFirst = shared_->blurFirst, blurSecond = shared_->blurSecond;
    }
    QString line = QString("binocular: first %1 frames (%2, %3 ms)").arg(a.added).arg(describe(static_cast<Bayer>(first_->bayer.load()))).arg(a.msPerFrame, 0, 'f', 1);
    if (hasSecond())
        line += QString(", second %1 frames (%2, %3 ms)").arg(b.added).arg(describe(static_cast<Bayer>(second_->bayer.load()))).arg(b.msPerFrame, 0, 'f', 1);
    if (sim) line += QString(", registered scale %1 rotation %2").arg(sim->scale(), 0, 'f', 4).arg(sim->rotationDegrees(), 0, 'f', 2);
    if (blurFirst > 0 || blurSecond > 0) line += QString(", limb %1 / %2 px").arg(blurFirst, 0, 'f', 1).arg(blurSecond, 0, 'f', 1);
    return line + QString(", %1 pictures").arg(pictures);
}

void BinocularPanel::showResult() {
    QImage picture;
    std::vector<StackedView::Pane> beside;
    QString caption, waiting;
    {
        const std::lock_guard lock(shared_->mutex);
        picture = shared_->picture, beside = shared_->beside;
        caption = shared_->caption, waiting = shared_->waiting;
    }
    if (picture.isNull() && beside.empty()) view_->setMessage(waiting);
    else view_->present(picture, picture.isNull() ? waiting : caption, beside);
}

void BinocularPanel::fusionLoop() {
    std::optional<analysis::Similarity> sim;
    Clock::time_point registered{};
    DisplayLevels levels;
    // Each stack's blur, for its sharpening: the limb's width changes with the seeing, over seconds, so it is measured
    // once a second and smoothed, and the sharpening doesn't flicker. A jump is a new picture: taken as it is.
    struct Blur {
        double width = 0;   ///< px; 0: no limb to measure
        Clock::time_point at{};
        double of(const Planes& stack) {
            const auto now = Clock::now();
            if (now - at < std::chrono::seconds(1)) return width;
            const double w = analysis::limbWidth(stack);
            at = now;
            return width = w > 0 && width > 0 && std::abs(w / width - 1) < 0.3 ? 0.7 * width + 0.3 * w : w;
        }
    } blurColour, blurDetail;
    auto given = [](double width) { return width > 0 ? width : -1.0; };   // for FusionSettings: measured, or known to have none
    Clock::time_point next = Clock::now();
    for (;;) {
        analysis::FusionSettings settings;
        double gamma = 1.4;
        View view = Fused;
        {
            std::unique_lock lock(shared_->mutex);
            // A picture a second: the stacks change by a few frames in that time, and a picture every time one could be
            // made kept a core and more busy and took time from the stacking. A setting changed is shown at once.
            // Not showing: no deadline, until setActive wakes it. With the one passed it went round again at once,
            // a few hundred thousand times a second, and SlopCap used half a core or more doing nothing.
            const auto woken = [&] { return shared_->stop || shared_->dirty; };
            if (shared_->active) shared_->wake.wait_until(lock, next, woken);
            else shared_->wake.wait(lock, woken);
            if (shared_->stop) return;
            shared_->dirty = false;
            if (!shared_->active) continue;
            settings = shared_->fusion, gamma = shared_->gamma, view = shared_->view;
        }
        const auto t0 = Clock::now();
        next = t0 + kFusionEvery;
        const Planes a = first_->stack.image(), b = second_->stack.image();
        const double framesA = first_->stack.stats().frames, framesB = second_->stack.stats().frames;
        // which is which: the colour camera gives the colours, a mono one the detail
        const Planes* colour = !a.empty() && a.channels == 3 ? &a : !b.empty() && b.channels == 3 ? &b : nullptr;
        const Planes* detail = !a.empty() && a.channels == 1 ? &a : !b.empty() && b.channels == 1 ? &b : nullptr;

        Planes result, colourThere;
        QString caption, waiting;
        double frames = 0, widthColour = 0, widthDetail = 0;
        std::array<double, 3> mean{};
        if (colour) {
            // the disc's mean colour, for "Balance on the planet"
            const float *r = colour->plane(0), *g = colour->plane(1), *bl = colour->plane(2);
            const float top = *std::max_element(g, g + colour->area());
            double n = 0;
            for (std::size_t i = 0; i < colour->area(); i += 5)
                if (g[i] > 0.3f * top) mean[0] += r[i], mean[1] += g[i], mean[2] += bl[i], n += 1;
            if (n > 0)
                for (double& m : mean) m /= n;
        }
        if (colour && detail) {
            frames = std::min(framesA, framesB);
            if (frames < kMinFramesToRegister) sim.reset();   // a new stack: the cameras may have been moved
            const bool due = !sim || Clock::now() - registered > std::chrono::seconds(4);
            if (frames >= kMinFramesToRegister && due) {
                if (const auto found = analysis::registerImages(*detail, *colour)) {
                    // the telescopes don't move against each other: a new fit near the old one only refines it
                    const bool refines = sim && std::abs(found->scale() / sim->scale() - 1) < 0.004 && std::abs(found->rotationDegrees() - sim->rotationDegrees()) < 0.3;
                    if (refines) {
                        sim = analysis::Similarity{0.7 * sim->a + 0.3 * found->a, 0.7 * sim->b + 0.3 * found->b, 0.7 * sim->tx + 0.3 * found->tx,
                                                   0.7 * sim->ty + 0.3 * found->ty};
                    } else {
                        sim = found;
                    }
                }
                registered = Clock::now();
            }
            if (sim) {
                colourThere = analysis::resample(*colour, *sim, detail->width, detail->height);
                widthColour = blurColour.of(colourThere), widthDetail = blurDetail.of(*detail);
                settings.colourBlur = given(widthColour), settings.detailBlur = given(widthDetail);
                if (view == ColourOnly) {
                    result = analysis::fuse(colourThere, {}, settings, frames), caption = "Colour camera alone";
                } else if (view == DetailOnly) {
                    settings.colourBlur = settings.detailBlur;   // the stack in the first place is the mono camera's
                    result = analysis::fuse(*detail, {}, settings, frames), caption = "Mono camera alone";
                } else {
                    result = analysis::fuse(colourThere, *detail, settings, frames);
                    // (said, since the picture is then the colour camera's: analysis::detailGate)
                    const double gate = analysis::detailGate(settings.colourBlur, settings.detailBlur);
                    caption = gate <= 0 ? "Colour camera · the mono camera's stack is no sharper" : gate < 1 ? "Both cameras · the mono camera's in part" : "Both cameras";
                }
            } else {
                widthColour = blurColour.of(*colour);
                settings.colourBlur = given(widthColour);
                result = analysis::fuse(*colour, {}, settings, framesA), caption = "Colour camera · lining up the mono camera";
            }
        } else if (colour || detail) {
            frames = colour == &a || detail == &a ? framesA : framesB;
            if (colour) widthColour = blurColour.of(*colour);
            else widthDetail = blurDetail.of(*detail);
            settings.colourBlur = given(colour ? widthColour : widthDetail);
            result = analysis::fuse(colour ? *colour : *detail, {}, settings, frames);
            caption = colour ? "Colour camera's live stack" : "Mono camera's live stack";
            sim.reset();
        } else {
            waiting = "Waiting for a planet in view";
            sim.reset();
            blurColour = blurDetail = {};
        }

        QImage picture;
        std::vector<StackedView::Pane> beside;
        if (!result.empty()) {
            // the levels follow the picture slowly, so its brightness doesn't flicker as the stack changes
            DisplayLevels now = levelsOf(result);
            now.range *= 1.05f;
            if (levels.range > 0) {
                for (std::size_t c = 0; c < 3; ++c) levels.black[c] = 0.8f * levels.black[c] + 0.2f * now.black[c];
                levels.range = 0.8f * levels.range + 0.2f * now.range;
            } else {
                levels = now;
            }
            picture = toImage(result, levels, gamma);
            caption += QString(" · %1 frames").arg(std::lround(frames));
        } else {
            levels = {};
        }
        if (view == Compare) {
            // each camera's newest frame as it gives it. Its levels: the picture's for the camera the picture's tones
            // are from, its own stack's for the other, and before it has a stack (no planet in view yet) the whole
            // range: what the second camera sees is shown nowhere else, so this is also how its telescope finds the planet
            const Planes* tones = colour ? colour : detail;
            struct Source {
                const Feeder* feeder;
                const Planes* stack;
            };
            for (const Source& from : {Source{first_.get(), &a}, Source{second_.get(), &b}}) {
                Feeder::Last last;
                if (!from.feeder->last(last)) continue;
                const std::array<float, 3> wb = last.bayer == Bayer::None ? std::array{1.f, 1.f, 1.f} : settings.whiteBalance;
                DisplayLevels lv;   // none: 0 to full scale
                if (from.stack == tones && levels.range > 0) {
                    lv = levels;
                } else if (!from.stack->empty()) {
                    lv = levelsOf(*from.stack);   // as stacked: before the white balance
                    for (std::size_t c = 0; c < 3; ++c) lv.black[c] *= wb[c];
                    lv.range *= 1.05f * std::max({wb[0], wb[1], wb[2]});
                }
                beside.push_back({frameImage(last.pixels, last.info.roi.width, last.info.roi.height, last.info.bitDepth, last.bayer, lv, wb, gamma),
                                  QString("%1 camera · one frame").arg(last.bayer == Bayer::None ? "Mono" : "Colour")});
            }
            if (beside.size() == 1) beside.front().caption = "One frame";
        }
        {
            const std::lock_guard lock(shared_->mutex);
            shared_->picture = picture, shared_->beside = beside;
            shared_->caption = caption, shared_->waiting = waiting;
            shared_->similarity = sim;
            const bool colourFirst = colour == &a || (!colour && detail != &a);
            shared_->blurFirst = colourFirst ? widthColour : widthDetail, shared_->blurSecond = colourFirst ? widthDetail : widthColour;
            shared_->colourMean = mean;
            if (!picture.isNull()) {
                shared_->fusionMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
                ++shared_->pictures;
            }
        }
        QMetaObject::invokeMethod(this, [this] { showResult(); }, Qt::QueuedConnection);
    }
}

}  // namespace slopcap::app
