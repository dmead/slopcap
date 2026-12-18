// A seeing gate for recordings: only the sharpest frames are written. Lucky imaging stacks a few hundred of the best
// frames of a capture and never uses the rest, so a long capture can keep far fewer on disk at no loss to the stack.
//
// Each frame's sharpness: the squared 4-neighbour Laplacian over the squared signal (the focus "laplacian" metric,
// analysis/focus.hpp), over the whole frame binned 2x2 (a Bayer frame's 2x2 cells summed, so it is the same for mono
// and colour). Scale-invariant, so exposure, gain and haze don't move it; what moves it from frame to frame is the
// seeing. A frame is kept when it is at least as sharp as the (1 - keep) quantile of the frames of the last `window`
// seconds before it: a rolling bar, so the gate follows slow changes (altitude, haze, the Moon's own phase) without a
// threshold to tune, and needs no frames held back.
//
// Measured against lunation's stacker on two long lunar L captures (5911 and 9899 frames, 2026-12-04 and -16): this
// score ranks frames as the stacker's quality does (Spearman 0.97 and 0.95). Keeping 20-30 % of each 5 s held 94-100 %
// of the 600 frames the stacker picks from the whole capture; on 50 s captures, keeping 25 % wrote 700-900 frames
// whose best 600 were within 0.4 % of the whole capture's best 600 in mean quality.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace slopcap::analysis {

struct FrameGateOptions {
    double keep = 0.25;          ///< share of frames written, 0 < keep <= 1 (1: every frame)
    double windowSeconds = 5;    ///< how far back the bar looks
    int warmUp = 20;             ///< frames kept before the window has this many scores to judge by

    std::string describe() const;   ///< "keep 25 % of each 5 s"
};

/// Parse "25/5" (keep 25 % of each 5 s), "25" (5 s), or "off" / "0" (no gate: nullopt). Throws std::invalid_argument
/// on anything else: keep must be 1..100 %, the window 0.5..60 s.
std::optional<FrameGateOptions> parseFrameGate(const std::string& spec);

/// The gate's score of one raw frame (8-bit, or 16-bit little-endian): higher is sharper. 0 for a blank frame.
double frameSharpness(std::span<const std::byte> pixels, int width, int height, int bitDepth);

class FrameGate {
public:
    explicit FrameGate(FrameGateOptions options);

    /// Whether to write a frame with this score, taken at `t`. Judged against the frames before it, then remembered.
    bool admit(double score, std::chrono::system_clock::time_point t);

    uint64_t kept() const { return kept_; }
    uint64_t gated() const { return gated_; }
    const FrameGateOptions& options() const { return opt_; }

private:
    FrameGateOptions opt_;
    std::deque<std::pair<std::chrono::system_clock::time_point, double>> window_;   ///< in arrival order
    std::vector<double> sorted_;                                                       ///< the same scores, sorted
    uint64_t kept_ = 0, gated_ = 0;
};

}  // namespace slopcap::analysis
