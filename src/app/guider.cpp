#include "app/guider.hpp"

#include "devices/mount.hpp"
#include "preview/latest_frame.hpp"

#include <QRandomGenerator>
#include <QSettings>

#include <algorithm>
#include <cmath>

namespace slopcap::app {

namespace {

using Clock = std::chrono::steady_clock;
using analysis::GuideDir;

devices::Mount::Direction toMount(GuideDir d) {
    switch (d) {
        case GuideDir::North: return devices::Mount::Direction::North;
        case GuideDir::South: return devices::Mount::Direction::South;
        case GuideDir::East: return devices::Mount::Direction::East;
        case GuideDir::West: return devices::Mount::Direction::West;
    }
    return devices::Mount::Direction::North;
}

}  // namespace

Guider::Guider(devices::Mount& mount, Camera camera, QObject* parent) : QObject(parent), mount_(mount), camera_(std::move(camera)) {
    poll_.setInterval(20);
    connect(&poll_, &QTimer::timeout, this, &Guider::poll);
    loadCalibration();
    const QSettings st;
    settings.raAggressiveness = st.value("guiding/own/raAggressiveness", settings.raAggressiveness).toDouble();
    settings.decAggressiveness = st.value("guiding/own/decAggressiveness", settings.decAggressiveness).toDouble();
    settings.minMove = st.value("guiding/own/minMove", settings.minMove).toDouble();
    settings.maxPulseMs = st.value("guiding/own/maxPulseMs", settings.maxPulseMs).toInt();
    calibrationStepMs = st.value("guiding/own/calibrationStepMs", calibrationStepMs).toInt();
}

Guider::~Guider() = default;

void Guider::say(const QString& text) {
    status_ = text;
    emit changed();
}

void Guider::startLooking() {
    if (!camera_.frames || !camera_.frames()) {
        state_ = State::Idle;
        say("No second camera: connect one on the Cameras page");
        emit message("Guiding: no second camera");
        return;
    }
    camera_.frames()->take();   // nothing from before now
    // the counts and the times are this run's, not the last one's too
    frames_ = processed_ = 0;
    processMs_ = processMaxMs_ = 0;
    skip_ = 0;
    busyUntil_ = {};
    poll_.start();
}

void Guider::loop() {
    if (state_ == State::Calibrating || state_ == State::Guiding) return;
    state_ = State::Looping;
    say(star_ ? "Looping" : "Looping: looking for a guide star");
    startLooking();
}

void Guider::calibrate() {
    if (!mount_.ready() || !mount_.canPulse()) {
        say(mount_.ready() ? "The mount doesn't take guide pulses" : "No mount: connect one on the Mount page");
        return;
    }
    if (state_ == State::Idle) startLooking();
    if (state_ == State::Idle && !poll_.isActive()) return;
    state_ = State::Calibrating;
    calibrator_ = analysis::GuideCalibrator(calibrationStepMs, calibrationDistance);
    calibrator_.start(star_ ? star_->x() : 0, star_ ? star_->y() : 0, mount_.hasCoords() ? mount_.dec() : 0);
    calibrationPier_ = static_cast<int>(mount_.pierSide());
    say(star_ ? "Calibrating" : "Calibrating: looking for a guide star first");
    emit message("Guiding: calibrating");
}

void Guider::guide() {
    if (state_ == State::Guiding) return;
    if (!mount_.ready() || !mount_.canPulse()) {
        say(mount_.ready() ? "The mount doesn't take guide pulses" : "No mount: connect one on the Mount page");
        return;
    }
    if (!calibrated()) {
        guideAfterCalibration_ = true;
        calibrate();
        return;
    }
    if (state_ == State::Idle) startLooking();
    if (!poll_.isActive()) return;
    state_ = State::Guiding;
    paused_ = false;
    algorithm_.reset();
    steps_.clear();
    frame_ = 0;
    guideStart_ = Clock::now();
    lock_ = star_;
    // settling at the start, as after a dither
    settling_ = true;
    settleStart_ = Clock::now();
    settleSince_.reset();
    say(star_ ? "Guiding" : "Guiding: looking for a guide star first");
    emit message("Guiding: started");
}

void Guider::stop() {
    const bool was = state_ != State::Idle;
    poll_.stop();
    state_ = State::Idle;
    guideAfterCalibration_ = false;
    paused_ = false;
    if (settling_) {
        settling_ = false;
        emit settled(false, "stopped");
    }
    say("Stopped");
    if (was) emit message("Guiding: stopped");
}

void Guider::setPaused(bool on) {
    if (state_ != State::Guiding) return;
    paused_ = on;
    say(on ? "Paused: the star is watched, nothing is sent" : "Guiding");
}

void Guider::dither(double pixels, bool raOnly) {
    if (state_ != State::Guiding || !lock_) return;
    auto* rng = QRandomGenerator::global();
    double dx = 0, dy = 0;
    if (raOnly && calibration_.valid()) {
        const double along = (rng->generateDouble() * 2 - 1) * pixels;
        dx = along * calibration_.westX / calibration_.westRate(), dy = along * calibration_.westY / calibration_.westRate();
    } else {
        dx = (rng->generateDouble() * 2 - 1) * pixels, dy = (rng->generateDouble() * 2 - 1) * pixels;
    }
    lock_ = QPointF(lock_->x() + dx, lock_->y() + dy);
    settling_ = true;
    settleStart_ = Clock::now();
    settleSince_.reset();
    say(QString("Dithered by %1, %2 px: settling").arg(dx, 0, 'f', 1).arg(dy, 0, 'f', 1));
}

void Guider::selectStar(double x, double y) {
    wanted_ = QPointF(x, y);
    if (state_ == State::Idle) loop();
}

void Guider::clearCalibration() {
    calibration_ = {};
    calibrationPier_ = 0;
    QSettings().remove("guiding/own/calibration");
    emit changed();
}

void Guider::poll() {
    LatestFrame* tap = camera_.frames ? camera_.frames() : nullptr;
    if (!tap) {
        stop();
        say("The second camera is gone");
        return;
    }
    const LatestFrame::Frame* f = tap->take();
    if (!f) return;
    ++frames_;
    // a frame exposed while pulses ran (or ending then) only shows where the star is, not where they took it
    const bool busy = Clock::now() < busyUntil_ || skip_ > 0;
    if (Clock::now() >= busyUntil_ && skip_ > 0) --skip_;
    std::vector<std::byte> px(f->pixels.begin(), f->pixels.begin() + static_cast<std::ptrdiff_t>(std::min(f->info.bytes, f->pixels.size())));
    const FrameInfo info = f->info;
    bin_ = std::max(1, info.roi.bin);
    if (busy && state_ != State::Looping) {
        // (still drawn, so the picture doesn't stand still)
        const CameraInfo* ci = camera_.info ? camera_.info() : nullptr;
        setPicture(analysis::pictureOf(px, info.roi.width, info.roi.height, info.bitDepth, ci && ci->bayer != Bayer::None));
        emit changed();
        return;
    }
    const auto t0 = Clock::now();
    process(px, info);
    // how long a frame takes (the stars found, the corrections worked out and sent, the picture made): a running
    // mean over about the last ten, and the longest
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    processMs_ = processed_ == 0 ? ms : 0.9 * processMs_ + 0.1 * ms;
    processMaxMs_ = std::max(processMaxMs_, ms);
    ++processed_;
}

void Guider::setPicture(const analysis::Picture& pic) {
    if (pic.width <= 0) return;
    // the sky black, a bright star white: the sky's level and 20 times its noise, by a quick sample
    std::vector<float> sample;
    for (std::size_t i = 0; i < pic.pixels.size(); i += 97) sample.push_back(pic.pixels[i]);
    std::sort(sample.begin(), sample.end());
    const float lo = sample.empty() ? 0 : sample[sample.size() / 2];
    const float spread = sample.empty() ? 1 : std::max(1.0f, sample[sample.size() * 84 / 100] - sample[sample.size() / 2]);
    const float hi = lo + 25 * spread;
    const int step = std::max(1, (pic.width + 639) / 640);
    const int w = pic.width / step, h = pic.height / step;
    QImage img(w, h, QImage::Format_Grayscale8);
    for (int y = 0; y < h; ++y) {
        uchar* line = img.scanLine(y);
        const float* src = &pic.pixels[static_cast<std::size_t>(y * step) * static_cast<std::size_t>(pic.width)];
        for (int x = 0; x < w; ++x) {
            const float v = (src[x * step] - lo) / (hi - lo);
            line[x] = static_cast<uchar>(std::clamp(std::sqrt(std::max(v, 0.0f)) * 255.0f, 0.0f, 255.0f));
        }
    }
    picture_ = img;
    pictureScale_ = static_cast<double>(step) * pic.binned;
}

void Guider::send(GuideDir d, int ms) {
    if (ms <= 0) return;
    mount_.pulse(toMount(d), ms);
    busyUntil_ = std::max(busyUntil_, Clock::now() + std::chrono::milliseconds(ms + 100));
    skip_ = 1;
}

analysis::GuideCalibration Guider::calibrationNow() const {
    analysis::GuideCalibration c = calibration_;
    if (mount_.hasCoords() && calibration_.declination != 0) c = c.at(mount_.dec());
    // after a meridian flip the camera is turned half round on the sky: both directions reversed on it
    const int pier = static_cast<int>(mount_.pierSide());
    if (calibrationPier_ != 0 && pier != 0 && pier != calibrationPier_) c.westX = -c.westX, c.westY = -c.westY, c.northX = -c.northX, c.northY = -c.northY;
    return c;
}

void Guider::process(const std::vector<std::byte>& pixels, const FrameInfo& info) {
    const CameraInfo* ci = camera_.info ? camera_.info() : nullptr;
    const analysis::Picture pic = analysis::pictureOf(pixels, info.roi.width, info.roi.height, info.bitDepth, ci && ci->bayer != Bayer::None);
    setPicture(pic);
    // ---- the star: picked (or the one clicked), then followed
    std::optional<analysis::FoundStar> s;
    if (wanted_) {
        s = analysis::locateStar(pic, wanted_->x(), wanted_->y(), 3 * searchRadius);
        wanted_.reset();
        if (s && state_ == State::Guiding) lock_ = QPointF(s->x, s->y);
    } else if (!star_) {
        s = analysis::pickGuideStar(analysis::findStars(pic), pic.width * pic.binned, pic.height * pic.binned);
        if (!s) {
            say("No guide star: none bright enough and clear of the edges (a longer exposure, more gain, or click one)");
            return;
        }
    } else {
        s = analysis::locateStar(pic, star_->x(), star_->y(), searchRadius);
    }
    if (!s) {
        if (++lost_ == 3) {
            say("The guide star is lost: clouds, or it moved further than the search radius");
            emit message("Guiding: the star is lost");
        }
        emit changed();
        return;
    }
    if (lost_ >= 3) say(state_ == State::Guiding ? "Guiding: the star found again" : "The star found again");
    lost_ = 0;
    const bool first = !star_;
    star_ = QPointF(s->x, s->y);
    snr_ = s->snr;
    if (first && state_ == State::Looping) say("Looping");
    if (first && state_ == State::Guiding && !paused_) say(settling_ ? "Guiding: settling" : "Guiding");
    if (first && state_ == State::Calibrating) say("Calibrating");

    switch (state_) {
        case State::Idle:
        case State::Looping: break;
        case State::Calibrating: {
            if (first) calibrator_.start(s->x, s->y, mount_.hasCoords() ? mount_.dec() : 0);
            if (const auto p = calibrator_.next(s->x, s->y)) {
                say("Calibrating: " + QString::fromStdString(calibrator_.phase()));
                send(p->dir, p->ms);
            } else if (calibrator_.done()) {
                finishCalibration();
            } else {
                const QString why = QString::fromStdString(calibrator_.why());
                state_ = State::Looping;
                guideAfterCalibration_ = false;
                say("Calibration failed: " + why);
                emit message("Guiding: calibration failed");
            }
            break;
        }
        case State::Guiding: {
            if (!lock_) lock_ = star_;
            const double dx = s->x - lock_->x(), dy = s->y - lock_->y();
            devices::Phd2::GuideStep step;
            step.frame = ++frame_;
            step.time = std::chrono::duration<double>(Clock::now() - guideStart_).count();
            step.dx = dx, step.dy = dy;
            step.snr = s->snr, step.starMass = s->flux;
            step.settling = settling_;
            if (!paused_) {
                const auto c = algorithm_.step(dx, dy, calibrationNow(), settings);
                step.ra = c.ra, step.dec = c.dec, step.raGuide = c.raGuide, step.decGuide = c.decGuide;
                step.raLimited = c.raLimited, step.decLimited = c.decLimited;
                if (c.raMs > 0) {
                    step.raPulse = c.raMs, step.raDirection = analysis::guideDirName(c.raDir);
                    send(c.raDir, c.raMs);
                }
                if (c.decMs > 0) {
                    step.decPulse = c.decMs, step.decDirection = analysis::guideDirName(c.decDir);
                    send(c.decDir, c.decMs);
                }
            } else {
                calibrationNow().toAxes(dx, dy, step.ra, step.dec);
            }
            steps_.push_back(step);
            while (steps_.size() > 1000) steps_.pop_front();
            // settling: near the lock position long enough, or given up
            if (settling_) {
                const auto now = Clock::now();
                if (std::hypot(dx, dy) <= settle.pixels) {
                    if (!settleSince_) settleSince_ = now;
                    if (now - *settleSince_ >= std::chrono::duration<double>(settle.seconds)) {
                        settling_ = false;
                        say("Guiding: settled");
                        emit settled(true, {});
                    }
                } else {
                    settleSince_.reset();
                }
                if (settling_ && now - settleStart_ >= std::chrono::duration<double>(settle.timeout)) {
                    settling_ = false;
                    say("Guiding: didn't settle in time");
                    emit settled(false, QString("not within %1 px for %2 s in %3 s").arg(settle.pixels).arg(settle.seconds).arg(settle.timeout));
                }
            }
            break;
        }
    }
    emit changed();
}

void Guider::finishCalibration() {
    calibration_ = calibrator_.result();
    saveCalibration();
    const auto& c = calibration_;
    const QString said = QString("Calibrated: RA %1 px/s at %2°, Dec %3 px/s at %4°, %5° from square")
                             .arg(c.westRate() * 1000, 0, 'f', 1)
                             .arg(c.raAngle(), 0, 'f', 0)
                             .arg(c.northRate() * 1000, 0, 'f', 1)
                             .arg(c.decAngle(), 0, 'f', 0)
                             .arg(c.orthogonalityError(), 0, 'f', 1);
    emit message("Guiding: " + said);
    if (guideAfterCalibration_) {
        guideAfterCalibration_ = false;
        state_ = State::Looping;
        guide();
    } else {
        state_ = State::Looping;
        say(said);
    }
}

void Guider::saveCalibration() {
    QSettings st;
    st.beginGroup("guiding/own/calibration");
    st.setValue("westX", calibration_.westX);
    st.setValue("westY", calibration_.westY);
    st.setValue("northX", calibration_.northX);
    st.setValue("northY", calibration_.northY);
    st.setValue("declination", calibration_.declination);
    st.setValue("pier", calibrationPier_);
    st.endGroup();
}

void Guider::loadCalibration() {
    QSettings st;
    st.beginGroup("guiding/own/calibration");
    calibration_.westX = st.value("westX", 0.0).toDouble();
    calibration_.westY = st.value("westY", 0.0).toDouble();
    calibration_.northX = st.value("northX", 0.0).toDouble();
    calibration_.northY = st.value("northY", 0.0).toDouble();
    calibration_.declination = st.value("declination", 0.0).toDouble();
    calibrationPier_ = st.value("pier", 0).toInt();
    st.endGroup();
}

Guider::Rms Guider::rms(int n) const {
    Rms r;
    double ra2 = 0, dec2 = 0;
    for (auto it = steps_.rbegin(); it != steps_.rend() && r.steps < n; ++it) {
        if (it->settling) continue;
        ra2 += it->ra * it->ra, dec2 += it->dec * it->dec;
        ++r.steps;
    }
    if (r.steps > 0) {
        r.ra = std::sqrt(ra2 / r.steps), r.dec = std::sqrt(dec2 / r.steps);
        r.total = std::sqrt(r.ra * r.ra + r.dec * r.dec);
    }
    return r;
}

}  // namespace slopcap::app
