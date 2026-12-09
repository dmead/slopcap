#include "analysis/guide.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace slopcap::analysis {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

const char* guideDirName(GuideDir d) {
    switch (d) {
        case GuideDir::North: return "North";
        case GuideDir::South: return "South";
        case GuideDir::East: return "East";
        case GuideDir::West: return "West";
    }
    return "";
}

std::optional<FoundStar> pickGuideStar(const FoundStars& found, int width, int height, double minSnr, double margin) {
    for (const auto& s : found.stars) {
        if (s.saturated || s.snr < minSnr) continue;
        if (s.x < margin || s.y < margin || s.x > width - 1 - margin || s.y > height - 1 - margin) continue;
        return s;
    }
    return std::nullopt;
}

std::optional<FoundStar> locateStar(const Picture& pic, double x, double y, double radius) {
    const int b = std::max(1, pic.binned);
    // the part of the picture around it, in its own pixels, wide enough for the sky's squares
    const double px = (x + 0.5) / b - 0.5, py = (y + 0.5) / b - 0.5, r = radius / b + 12;
    const int x0 = std::clamp(static_cast<int>(std::floor(px - r)), 0, pic.width), x1 = std::clamp(static_cast<int>(std::ceil(px + r)) + 1, 0, pic.width);
    const int y0 = std::clamp(static_cast<int>(std::floor(py - r)), 0, pic.height), y1 = std::clamp(static_cast<int>(std::ceil(py + r)) + 1, 0, pic.height);
    if (x1 - x0 < 16 || y1 - y0 < 16) return std::nullopt;
    Picture part;
    part.width = x1 - x0, part.height = y1 - y0, part.binned = b, part.saturation = pic.saturation;
    part.pixels.resize(static_cast<std::size_t>(part.width) * static_cast<std::size_t>(part.height));
    for (int yy = y0; yy < y1; ++yy)
        std::copy_n(&pic.pixels[static_cast<std::size_t>(yy) * static_cast<std::size_t>(pic.width) + static_cast<std::size_t>(x0)], part.width,
                    &part.pixels[static_cast<std::size_t>(yy - y0) * static_cast<std::size_t>(part.width)]);
    StarFinding how;
    how.most = 20;
    how.edge = 2;
    how.threads = 1;
    const auto found = findStars(part, how);
    std::optional<FoundStar> best;
    for (auto s : found.stars) {
        s.x += x0 * b, s.y += y0 * b;
        if (std::hypot(s.x - x, s.y - y) > radius) continue;
        if (!best || s.flux > best->flux) best = s;
    }
    return best;
}

// ------------------------------------------------------------------------------------------------ calibration

bool GuideCalibration::valid() const {
    return westRate() > 1e-6 && northRate() > 1e-6 && orthogonalityError() < 45;
}

double GuideCalibration::westRate() const { return std::hypot(westX, westY); }
double GuideCalibration::northRate() const { return std::hypot(northX, northY); }
double GuideCalibration::raAngle() const { return std::atan2(westY, westX) * 180 / kPi; }
double GuideCalibration::decAngle() const { return std::atan2(northY, northX) * 180 / kPi; }

double GuideCalibration::orthogonalityError() const {
    const double w = westRate(), n = northRate();
    if (w <= 0 || n <= 0) return 90;
    const double c = std::clamp((westX * northX + westY * northY) / (w * n), -1.0, 1.0);
    return std::abs(std::acos(c) * 180 / kPi - 90);
}

GuideCalibration GuideCalibration::at(double declinationDeg) const {
    GuideCalibration c = *this;
    if (std::abs(declination) > 85 || std::abs(declinationDeg) > 85) return c;   // near a pole: as it was
    const double f = std::cos(declinationDeg * kPi / 180) / std::cos(declination * kPi / 180);
    c.westX *= f, c.westY *= f;
    c.declination = declinationDeg;
    return c;
}

bool GuideCalibration::toAxes(double dx, double dy, double& ra, double& dec) const {
    const double w = westRate(), n = northRate();
    if (w <= 0 || n <= 0) return false;
    const double ax = westX / w, ay = westY / w, bx = northX / n, by = northY / n;
    const double det = ax * by - ay * bx;
    if (std::abs(det) < 1e-6) return false;
    ra = (dx * by - dy * bx) / det;
    dec = (ax * dy - ay * dx) / det;
    return true;
}

GuideCalibrator::GuideCalibrator(int pulseMs, double distance, int maxSteps) : pulseMs_(pulseMs), maxSteps_(maxSteps), distance_(distance) {}

void GuideCalibrator::start(double x, double y, double declination) {
    phase_ = Phase::West;
    steps_ = westSteps_ = northSteps_ = 0;
    x0_ = x, y0_ = y;
    cal_ = {};
    cal_.declination = declination;
    why_.clear();
}

void GuideCalibrator::fail(const std::string& why) {
    phase_ = Phase::Failed;
    why_ = why;
}

std::optional<GuideCalibrator::Pulse> GuideCalibrator::next(double x, double y) {
    const double moved = std::hypot(x - x0_, y - y0_);
    char buf[200];
    switch (phase_) {
        case Phase::West:
            if (steps_ > 0 && moved >= distance_) {
                cal_.westX = (x - x0_) / (steps_ * pulseMs_), cal_.westY = (y - y0_) / (steps_ * pulseMs_);
                westSteps_ = steps_;
                phase_ = Phase::East;
                steps_ = 1;
                return Pulse{GuideDir::East, pulseMs_};
            }
            if (steps_ >= maxSteps_) {
                std::snprintf(buf, sizeof buf, "the star moved %.1f px in %d west pulses of %d ms: is the mount taking guide pulses? Longer pulses would help", moved, steps_, pulseMs_);
                fail(buf);
                return std::nullopt;
            }
            ++steps_;
            return Pulse{GuideDir::West, pulseMs_};
        case Phase::East:
            if (steps_ < westSteps_) {
                ++steps_;
                return Pulse{GuideDir::East, pulseMs_};
            }
            // north: first until it moves at all (the slack in Dec's gears taken up), then measured
            phase_ = Phase::Backlash;
            x0_ = x, y0_ = y;
            xs_ = x, ys_ = y;
            steps_ = 1;
            return Pulse{GuideDir::North, pulseMs_};
        case Phase::Backlash:
            if (moved >= std::min(3.0, distance_ / 4)) {
                phase_ = Phase::North;
                x0_ = x, y0_ = y;
                northSteps_ = steps_;   // (counted for the way back)
                steps_ = 1;
                return Pulse{GuideDir::North, pulseMs_};
            }
            if (steps_ >= maxSteps_) {
                std::snprintf(buf, sizeof buf, "the star didn't move in %d north pulses of %d ms: is Dec taking guide pulses?", steps_, pulseMs_);
                fail(buf);
                return std::nullopt;
            }
            ++steps_;
            return Pulse{GuideDir::North, pulseMs_};
        case Phase::North:
            if (moved >= distance_) {
                cal_.northX = (x - x0_) / (steps_ * pulseMs_), cal_.northY = (y - y0_) / (steps_ * pulseMs_);
                northSteps_ += steps_;
                phase_ = Phase::South;
                steps_ = 1;
                return Pulse{GuideDir::South, pulseMs_};
            }
            if (steps_ >= maxSteps_) {
                std::snprintf(buf, sizeof buf, "the star moved %.1f px in %d north pulses of %d ms: Dec moves too little to calibrate", moved, steps_, pulseMs_);
                fail(buf);
                return std::nullopt;
            }
            ++steps_;
            return Pulse{GuideDir::North, pulseMs_};
        case Phase::South: {
            // back to where north began, by where the star is (the slack is taken up again on the way): while another
            // step brings it nearer
            const double away = std::hypot(x - xs_, y - ys_), step = cal_.northRate() * pulseMs_;
            if (away > step / 2 && steps_ < northSteps_ + 6) {
                ++steps_;
                return Pulse{GuideDir::South, pulseMs_};
            }
            if (cal_.orthogonalityError() > 30) {
                std::snprintf(buf, sizeof buf, "RA and Dec came out %.0f° from square: the mount may have moved meanwhile (wind, a cable); calibrate again",
                              cal_.orthogonalityError());
                fail(buf);
                return std::nullopt;
            }
            phase_ = Phase::Done;
            return std::nullopt;
        }
        case Phase::Done:
        case Phase::Failed: return std::nullopt;
    }
    return std::nullopt;
}

std::string GuideCalibrator::phase() const {
    switch (phase_) {
        case Phase::West: return "West, step " + std::to_string(steps_);
        case Phase::East: return "East (back), step " + std::to_string(steps_) + " of " + std::to_string(westSteps_);
        case Phase::Backlash: return "North, clearing Dec's backlash, step " + std::to_string(steps_);
        case Phase::North: return "North, step " + std::to_string(steps_);
        case Phase::South: return "South (back), step " + std::to_string(steps_) + " of " + std::to_string(northSteps_);
        case Phase::Done: return "Done";
        case Phase::Failed: return "Failed";
    }
    return {};
}

// ------------------------------------------------------------------------------------------------ the algorithms

void GuideAlgorithm::reset() {
    lastRa_ = 0;
    decWay_ = 0;
    decLast_.clear();
}

GuideCorrection GuideAlgorithm::step(double dx, double dy, const GuideCalibration& cal, const GuideSettings& how) {
    GuideCorrection c;
    if (!cal.toAxes(dx, dy, c.ra, c.dec)) return c;
    // RA: smoothed with the last, a share of it corrected; the star where a west pulse takes it wants an east one
    c.raGuide = (1 - how.raHysteresis) * c.ra + how.raHysteresis * lastRa_;
    lastRa_ = c.raGuide;
    if (std::abs(c.ra) >= how.minMove) {
        const double px = how.raAggressiveness * std::abs(c.raGuide);
        int ms = static_cast<int>(std::lround(px / cal.westRate()));
        if (ms > how.maxPulseMs) ms = how.maxPulseMs, c.raLimited = true;
        c.raMs = ms;
        c.raDir = c.raGuide > 0 ? GuideDir::East : GuideDir::West;
    }
    // Dec: one way at a time
    c.decGuide = c.dec;
    decLast_.push_back(c.dec);
    if (decLast_.size() > 3) decLast_.pop_front();
    if (how.dec != GuideSettings::Dec::Off && std::abs(c.dec) >= how.minMove) {
        const int want = c.dec > 0 ? -1 : +1;   // north of where it should be: a south pulse
        bool allowed = true;
        if (how.dec == GuideSettings::Dec::NorthOnly) allowed = want > 0;
        else if (how.dec == GuideSettings::Dec::SouthOnly) allowed = want < 0;
        else if (decWay_ == 0) decWay_ = want;
        else if (want != decWay_) {
            // resisting the switch: only once the star has been off the other way three frames running, by more than
            // seeing moves it (three times the minimum move on average), and not for seeing's jitter about the middle
            double sum = 0;
            bool same = decLast_.size() == 3;
            for (double d : decLast_) {
                same = same && (d > 0 ? -1 : +1) == want;
                sum += std::abs(d);
            }
            if (same && sum / 3 >= 3 * how.minMove) decWay_ = want;
            else allowed = false;
        }
        if (allowed) {
            int ms = static_cast<int>(std::lround(how.decAggressiveness * std::abs(c.dec) / cal.northRate()));
            if (ms > how.maxPulseMs) ms = how.maxPulseMs, c.decLimited = true;
            c.decMs = ms;
            c.decDir = want > 0 ? GuideDir::North : GuideDir::South;
        }
    }
    return c;
}

}  // namespace slopcap::analysis
