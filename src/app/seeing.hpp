// How steady the air is, as the camera sees it: the live sharpness of the target (analysis/focus.hpp, the number the
// focus bars show) kept over the last few minutes, and where it stands now as a share of the best in that time. The
// sharpness figure doesn't change with exposure or gain, so with the focus left alone what moves it from second to
// second is the seeing: 100 % is as sharp as the target has been in the window, 60 % is mush. A graph of it sits in
// the Capture tab's right column, and "record when it is sharp" (Automation::gate) starts a recording when it rises
// over a chosen share.
// It has nothing to say until it has watched for a little while, and starts again when what it watched changes (the
// camera, the frame).
#pragma once

#include <QObject>
#include <QWidget>

#include <deque>
#include <optional>

namespace slopcap::app {

class Seeing : public QObject {
    Q_OBJECT
public:
    struct Sample {
        qint64 ms = 0;      ///< when, on the clock given to add()
        double value = 0;   ///< the sharpness figure
    };
    static constexpr int kWindowMs = 180'000;   ///< how far back "the best" looks
    static constexpr int kWarmUpMs = 8'000;     ///< it says nothing before it has watched this long
    static constexpr int kEveryMs = 250;        ///< one sample kept per this long (the scores come 15 or more a second)

    explicit Seeing(QObject* parent = nullptr) : QObject(parent) {}

    /// A frame's sharpness at `ms` (any steady clock). Kept one per quarter second of that clock: the highest of
    /// those that came in it would favour noise, so the last is taken.
    void add(double sharpness, qint64 ms);
    void clear();   ///< what is watched changed: start again

    const std::deque<Sample>& samples() const { return samples_; }
    /// The best second in the window: the highest of each second's middle sample (0: none yet). Single frames are
    /// too noisy to be measured against.
    double best() const;
    /// Where it stands now, 0..1 of best(): the middle one of the last second's samples, so that one lucky frame is
    /// not a good spell. None until it has watched for kWarmUpMs.
    std::optional<double> now() const;

signals:
    void changed();   ///< a sample was kept, or it was cleared

private:
    std::deque<Sample> samples_;
    qint64 pendingSince_ = -1;
};

/// The last minutes of a Seeing as a line, 0 to 100 % of its best, with the share a gate waits for as a dashed line.
class SeeingGraph : public QWidget {
    Q_OBJECT
public:
    explicit SeeingGraph(Seeing& seeing, QWidget* parent = nullptr);
    void setLevel(std::optional<double> level);   ///< the gate's share (0..1), drawn while one is set

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    Seeing& seeing_;
    std::optional<double> level_;
};

}  // namespace slopcap::app
