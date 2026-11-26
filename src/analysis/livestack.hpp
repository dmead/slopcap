// A live stack of a planet: every frame is moved onto the ones before it and added, and the mean of the last few
// seconds is the picture. What a stacking program does after the night, done as the frames arrive, for a view that is
// steadier, cleaner and (once sharpened, analysis/fusion.hpp) more detailed than any single frame.
//
// Per frame: the disc's centre puts the planet in the middle of the stack (so drift and shake are gone); then a grid of
// alignment points, each a box matched against the reference (the stack so far, at half resolution), gives the local
// shifts the air put on top, since the seeing moves different parts of a large planet differently; the frame is
// resampled through those shifts and added. A colour camera's frames are sampled per colour straight from the mosaic,
// each colour from its own sites, so nothing is interpolated twice. The window is kept as time slices: the oldest goes
// as a new one starts, and the reference follows the stack, so it also follows the planet's rotation.
//
// A stack that is its own reference creeps: each new reference inherits the last one's small errors, and over a
// minute the planet grows, shrinks or turns by a pixel or more (measured: 0.4 % and 0.7 degrees in 15 s). So the
// reference is pinned to an anchor, the running mean of the frames placed by their centres alone: blurred by the
// seeing's shifts, but with the planet's true shape, since those shifts average to nothing. Whenever the reference is
// taken from the stack it is matched against the anchor point by point and moved back onto it.
//
// One thread calls add(); image() and stats() may be called from another.
#pragma once

#include "camera/camera.hpp"
#include "util/band_pool.hpp"

#include <cstddef>
#include <cstdint>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace slopcap::analysis {

/// A float image in planes: plane c is px[c * width * height] onwards.
struct Planes {
    int width = 0, height = 0, channels = 0;
    std::vector<float> px;

    Planes() = default;
    Planes(int w, int h, int c) : width(w), height(h), channels(c), px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * static_cast<std::size_t>(c)) {}
    std::size_t area() const { return static_cast<std::size_t>(width) * static_cast<std::size_t>(height); }
    float* plane(int c) { return px.data() + static_cast<std::size_t>(c) * area(); }
    const float* plane(int c) const { return px.data() + static_cast<std::size_t>(c) * area(); }
    bool empty() const { return px.empty(); }
};

struct LiveStackOptions {
    double windowSeconds = 10;   ///< how far back the stack reaches
    int slices = 10;             ///< the window is kept as this many time slices
    int pointStep = 32;          ///< alignment point spacing, px (even; the boxes are twice as wide)
    int search = 8;              ///< how far the air may move a point from where the disc's centre puts it, px
    int bootstrapFrames = 30;    ///< frames placed by the disc's centre alone, which make the first reference
    int anchorFrames = 600;      ///< the anchor is the mean of about this many of the latest frames
    double referenceSeconds = 1; ///< how often the reference is taken afresh from the stack
    int threads = 0;             ///< threads a frame's matching and resampling are split over; 0: a quarter of the cores, 1 to 4
    /// A planet that is small in its frame (a full sensor, the planet a few hundred px across) is stacked in a square
    /// box about it, not the whole frame: the same picture of the planet for a fraction of the work and the memory.
    /// The box's size is set by the first frame with the planet in it and kept until the stack starts again.
    bool cropToPlanet = true;
};

class LiveStack {
public:
    struct Stats {
        uint64_t added = 0;      ///< frames in the stack since the last reset
        uint64_t rejected = 0;   ///< frames with no disc in them
        double frames = 0;       ///< frames behind the middle of the picture now
        double msPerFrame = 0;   ///< time to add one, smoothed
        double centreX = 0, centreY = 0;   ///< the disc's centre in the last frame, px of the camera's frame
        double localShift = 0;   ///< rms of the last frame's local shifts, px
        int width = 0, height = 0;   ///< the stack's picture, px: the camera's frame, or the box about the planet
    };

    explicit LiveStack(LiveStackOptions options = {});

    /// Add one raw frame (8-bit, or 16-bit little-endian; mono or a Bayer mosaic) taken at `seconds` on any clock that
    /// runs forward. A frame of another size or kind than the ones before starts the stack again. False: no disc found.
    bool add(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer, double seconds);

    /// The mean over the window: one plane for a mono camera, R, G, B for a colour one, in the camera's own units
    /// (8-bit scale), the planet in its middle. As large as the camera's frame, or as the box about the planet
    /// (LiveStackOptions::cropToPlanet). Pixels nothing has reached yet are 0. Empty before the first frame.
    Planes image() const;
    Stats stats() const;
    void reset();   ///< start again with the next frame
    void restart(const LiveStackOptions& options);   ///< the same, with other options

private:
    struct Slice {
        long long index = 0;
        Planes sum;                  ///< channels + 1: the last plane is the weight
    };

    void start(int width, int height, int bitDepth, Bayer bayer);
    /// One frame, all of it, into the stack: add() without the box about the planet.
    bool addFrame(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer, double seconds);
    /// Where the planet is in a whole frame, from one mosaic cell in every 8 px: its centre and how far it reaches,
    /// px. False: nothing there (the same rule as findDisc).
    bool locate(std::span<const std::byte> pixels, int width, int height, int bitDepth, double& cx, double& cy, int& extent);
    void makeLuminance(std::vector<float>& out) const;                 ///< raw_ at half resolution, lightly blurred
    bool findDisc(const std::vector<float>& lum, double& cx, double& cy) const;
    void setReference(const std::vector<float>& ref);
    void referenceFromStack();
    /// Where each alignment point of the reference sits in `lum` (half resolution, its planet (gx, gy) from the
    /// middle): the local part, in full-resolution px, x and y per point, smoothed over neighbours. Returns its rms.
    double matchPoints(const std::vector<float>& lum, double gx, double gy, std::vector<float>& shifts) const;
    void accumulate(double gx, double gy, Slice& slice);
    void ensureTotal() const;        ///< total_ = the slices' sum, if any changed (mutex_ held)

    LiveStackOptions opt_;
    int width_ = 0, height_ = 0, bits_ = 0, channels_ = 0;
    Bayer bayer_ = Bayer::None;
    int hw_ = 0, hh_ = 0;            ///< half-resolution size
    int grid_ = 0, gridH_ = 0;       ///< alignment points across and down
    std::vector<float> raw_;         ///< the frame being added, as floats
    std::vector<float> lum_, tmp_;
    std::vector<float> ref_;         ///< reference luminance, half resolution, planet centred
    std::vector<float> anchor_;      ///< the frames placed by their centres alone, running mean (half resolution)
    int anchorCount_ = 0;
    bool haveRef_ = false;
    double refTime_ = 0;             ///< when the reference was last taken from the stack
    std::vector<unsigned char> pointValid_;
    std::vector<float> shift_;       ///< per point: x, y
    double localShift_ = 0;          ///< rms of the last frame's local shifts
    std::unique_ptr<BandPool> bands_;   ///< the threads a frame's work is split over, started once (opt_.threads in all)
    // the box about the planet (cropToPlanet)
    int fullW_ = 0, fullH_ = 0, fullBits_ = 0;   ///< the camera's frames, as last given to add()
    Bayer fullBayer_ = Bayer::None;
    int box_ = 0;                    ///< the box's side, px; 0: not chosen yet, -1: the whole frame
    int boxX_ = 0, boxY_ = 0;        ///< where the box sits in the frame being added (even, so a mosaic keeps its pattern)
    std::vector<std::byte> boxed_;   ///< the frame's pixels inside the box
    std::vector<float> coarse_, coarseTmp_;
    std::atomic<bool> resetAsked_{false};
    std::mutex pendingMutex_;
    std::optional<LiveStackOptions> pending_;   ///< restart()'s, until the next frame

    mutable std::mutex mutex_;       ///< guards slices_, total_, stats_
    std::deque<Slice> slices_;
    mutable Planes total_;           ///< the slices' sum, made when asked for
    mutable bool totalDirty_ = false;
    Stats stats_;
};

}  // namespace slopcap::analysis
