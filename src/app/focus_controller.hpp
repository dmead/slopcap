// Focus logic shared by the Capture sidebar and Focus mode: the INDI focuser, live per-channel sharpness (median of the
// last N frames, as a fraction of each channel's own best), and the focus sweep (PLAN.md §7a): step the focuser
// through a range, score every frame with every metric, fit each channel's curve. A sweep whose peak lands at an end
// of its range carries on past that end until the curve comes down on both sides, then goes to the best focus.
#pragma once

#include "analysis/focus.hpp"
#include "analysis/sweep.hpp"
#include "devices/focuser.hpp"
#include "devices/indi_client.hpp"
#include "preview/latest_frame.hpp"

#include <QFile>
#include <QElapsedTimer>
#include <QObject>
#include <QTextStream>
#include <QTimer>

#include <array>
#include <chrono>
#include <deque>
#include <memory>
#include <optional>
#include <vector>

namespace slopcap::app {

struct LiveFocus {
    analysis::FocusScores last;        ///< this frame
    std::array<double, 3> median{};    ///< median of the recent frames, per channel
    std::array<double, 3> fraction{};  ///< median / peak so far, per channel
    std::array<bool, 3> clipped{};
    int frameWidth = 0, frameHeight = 0;
};

struct SweepSettings {
    int from = 0, to = 0, step = 50, frames = 60, settleMs = 400;
    bool fourier = true;
    bool extend = true;     ///< a peak at an end: 3 more positions past it at a time, up to twice the range again
    bool goToBest = true;   ///< when complete: to the target's best focus (no peak: the sharpest position swept)
};

class FocusController : public QObject {
    Q_OBJECT
public:
    explicit FocusController(QObject* parent = nullptr);
    ~FocusController() override;

    devices::Focuser& focuser() { return focuser_; }
    devices::IndiClient& indi() { return indi_; }
    /// Connect a focuser by its name: "indi" (the INDI server set with setServer()), "indi:HOST:PORT" or plain
    /// HOST:PORT (that server), or one of SlopCap's own (devices/focuser_driver.hpp: "eaf", "eaf:1", "sim"). It is
    /// the chosen one from then on. One that can't be opened: the focuser's failed().
    void connectFocuser(const QString& spec);
    void connectChosen() { connectFocuser(spec_); }   ///< the one chosen last (Connect in the tabs' focuser panels)
    void disconnectFocuser();              ///< one of SlopCap's own: let go of it; INDI's: leave the server
    /// The INDI server alone, for the mount that is on it: the focuser stays whichever it is.
    void connectServer();
    QString server() const { return server_; }
    void setServer(const QString& hostPort) { server_ = hostPort; }   ///< the INDI server, for "indi"
    QString spec() const { return spec_; }  ///< the chosen focuser: "indi", "eaf", "eaf:1", "sim"
    void setSpec(const QString& spec);      ///< chosen, not connected
    /// The chosen focuser in a few words, for "Not connected · ...": the INDI server's address, or the spec.
    QString chosenText() const { return spec_ == "indi" ? server_ : spec_; }
    /// The link is up (INDI: the server's, whether or not it has a focuser yet).
    bool linked() const { return focuser_.builtIn() || (spec_ == "indi" && indi_.isConnected()); }

    void setOutputDir(const QString& dir) { outDir_ = dir; }
    void setLiveMetric(analysis::Metric m);
    analysis::Metric liveMetric() const { return metric_; }
    void setSmoothing(int frames) { smooth_ = std::max(1, frames); }
    void resetPeaks();
    const LiveFocus& live() const { return live_; }

    /// Every displayed frame. Scores it for the live readout; collects it during a sweep.
    void onFrame(const LatestFrame::Frame& frame, Bayer bayer);

    void startSweep(const SweepSettings& s);
    void stopSweep();
    /// How long a sweep waits at a position for a frame with something in it to score, before it gives up and puts
    /// the focuser back (an empty sky, a closed roof: it would wait for ever).
    static constexpr int kNothingToScoreMs = 15000;
    void stopFocuser();                    ///< STOP: halt the motor now, ending any sweep where it is
    bool sweeping() const { return state_ != State::Idle; }
    const analysis::SweepAnalysis& sweep() const { return analysis_; }
    int sweepStart() const { return startPosition_; }
    const SweepSettings& sweepSettings() const { return settings_; }
    /// The positions the running sweep covers, extensions included (nothing while idle).
    std::optional<std::pair<int, int>> sweepSpan() const;
    /// Positions done, and planned so far.
    std::pair<int, int> sweepCount() const { return {static_cast<int>(index_), static_cast<int>(positions_.size())}; }
    /// Whose best focus a finished sweep goes to (the Focus tab's "Focus on").
    void setTarget(analysis::FocusTarget t) { target_ = t; }
    analysis::FocusTarget target() const { return target_; }

    // Optics, for the critical focus zone: ±2.44 λ N² (λ = 550 nm), converted to steps.
    void setOptics(double focalRatio, double micronsPerStep) { fRatio_ = focalRatio, umPerStep_ = micronsPerStep; }
    std::optional<double> criticalZoneSteps() const;
    double focalRatio() const { return fRatio_; }

signals:
    void focuserChanged();                 ///< connection, position or motion changed
    void liveUpdated();                    ///< live() has a new frame
    void sweepStateChanged(bool running);
    void sweepProgress(const QString& text);
    void sweepUpdated();                   ///< new points (or a new sweep)

private:
    enum class State { Idle, Moving, Settling, Collecting };
    void nextPosition();
    std::vector<int> extension() const;   ///< positions past an end where a peak still is (empty: the curve is bracketed)
    void complete();                      ///< every position done: say so, and go to the best focus
    void finish(const QString& why, std::optional<int> thenGoTo);

    devices::IndiClient indi_;
    devices::Focuser focuser_;
    QString server_ = "localhost:7624", outDir_;
    QString spec_ = "indi";
    analysis::Metric metric_ = analysis::Metric::Gradient;
    int smooth_ = 9;
    std::deque<analysis::FocusScores> recent_;
    std::array<double, 3> peak_{};
    LiveFocus live_;

    State state_ = State::Idle;
    SweepSettings settings_;
    std::vector<int> positions_;
    std::size_t index_ = 0;
    int collected_ = 0, startPosition_ = 0;
    int lowLimit_ = 0, highLimit_ = 0;   ///< how far past the range extensions may go
    analysis::FocusTarget target_ = analysis::FocusTarget::Green;
    QTimer settle_;
    QElapsedTimer collectClock_;   ///< since the last frame a sweep could score (or since it began to collect here)
    std::chrono::steady_clock::time_point collectFrom_;   ///< when the focuser had settled at this position
    analysis::SweepAnalysis analysis_;
    std::unique_ptr<QFile> csv_;
    std::unique_ptr<QTextStream> csvOut_;
    double fRatio_ = 0, umPerStep_ = 0;
};

}  // namespace slopcap::app
