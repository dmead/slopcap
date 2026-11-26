// A temperature against time, for the rail's pages (a camera's sensor, the focuser's probe): the newest value at the
// right, the last hour at most, a y axis in degrees C that fits the values, the time in minutes along the foot, and
// the value now written in a corner. A second series, in percent on an axis of its own at the right, is for a
// camera's cooler. With nothing to show it says so in words: a flat line would be an invented temperature.
// The graph keeps its own values (it is small: a sample every few seconds for an hour), so it has a past whenever its
// page is opened. They are in memory only: not written anywhere, gone with the device.
#pragma once

#include <QString>
#include <QWidget>

#include <deque>
#include <optional>

namespace slopcap::app {

class TemperatureGraph : public QWidget {
    Q_OBJECT
public:
    struct Sample {
        double at = 0;                  ///< seconds, on now()'s clock
        double value = 0;               ///< degrees C
        std::optional<double> second;   ///< percent (a cooler's power)
    };
    static constexpr double kKeepSeconds = 3600;   ///< the past it keeps
    static constexpr std::size_t kMaxSamples = 2000;

    explicit TemperatureGraph(QWidget* parent = nullptr);
    /// A value now (`at`: at that time on now()'s clock instead, for a past made up in tests). What is older than the
    /// hour goes.
    void add(double value, std::optional<double> second = std::nullopt, std::optional<double> at = std::nullopt);
    void clear();
    const std::deque<Sample>& samples() const { return samples_; }
    double now() const;                      ///< seconds on a clock that only runs forward
    /// What the corner says: "21.5 °C", "-10.0 °C · cooler 40 %"; without values, what the middle says.
    QString readout() const;
    void setEmptyText(const QString& text);   ///< instead of "No temperature reported"
    /// The minutes the time axis covers now: as far back as the values go, in steps (5, 10, 15, 30, 60).
    int minutesShown() const;
    QSize sizeHint() const override { return {300, 170}; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    std::deque<Sample> samples_;
    QString empty_ = "No temperature reported";
};

}  // namespace slopcap::app
