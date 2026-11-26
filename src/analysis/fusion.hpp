// From stacks to a picture: wavelet sharpening, and the fusion of two cameras looking at one planet through two
// telescopes side by side (a binocular), one with a colour sensor and one with a mono sensor behind a filter that the
// seeing blurs less (near infrared). The colour camera gives the colours and the tones; the other's finer detail is
// added to them.
//
//   registerImages   the similarity (scale, rotation, shift) between the two stacks, from their edges: the limb, the
//                    belts, moons and shadows, whichever colour or sign each has in each camera
//   resample         one stack in the other's frame
//   limbWidth        how blurred a stack is, from the one feature whose true shape is known: the planet's edge
//   sharpeningFor    the wavelet gains that give back what that much blur took
//   fusionLayers     what fuse does with each layer: both cameras' gains and the detail camera's share, moved to
//                    coarser layers for a planet sampled finer than the defaults suit
//   fuse             brightness rebuilt layer by layer (a trous wavelets): each camera's layers sharpened by its own
//                    blur, and each layer taken from the colour camera, the detail camera, or a mix; colours from
//                    the colour camera's ratios
//
// The detail camera only ever supplies layers of fine structure, relative to its own smooth brightness. So a feature
// that looks different in its filter (Jupiter's Great Red Spot is pale in infrared, dark in blue) keeps the tone the
// colour camera saw: swapping the whole brightness, the classic luminance + colour blend, would not.
#pragma once

#include "analysis/livestack.hpp"

#include <array>
#include <optional>
#include <vector>

namespace slopcap::analysis {

constexpr int kFusionLayers = 5;

/// B3-spline a trous decomposition of one plane: `layers` finest first (1, 2, 4, 8, 16 px), and what is left.
void atrous(const float* src, int width, int height, int levels, std::vector<std::vector<float>>& layers, std::vector<float>& residual);

/// (x, y) -> (a x - b y + tx, b x + a y + ty).
struct Similarity {
    double a = 1, b = 0, tx = 0, ty = 0;
    double scale() const;
    double rotationDegrees() const;
};

/// The similarity taking `reference` pixels to `moving` pixels, for two views of one planet whose scales and
/// orientations differ a little (a few percent, a few degrees). None when either has no disc or the fit fails.
std::optional<Similarity> registerImages(const Planes& reference, const Planes& moving);

/// `src` seen through `toSrc`: out(p) = src(toSrc(p)), bicubic; 0 outside.
Planes resample(const Planes& src, const Similarity& toSrc, int width, int height);

/// How far a stack has spread the planet's limb, px: the brightness above the sky over the radial slope where the
/// profile across the limb is steepest. It goes as the blur's width, whatever the planet's brightness or limb
/// darkening. Measured in sectors around the disc (up to 96); the lower quartile, so a terminator, rings or a moon on the
/// limb don't count. 0 when there is no disc to measure (none, too small, or cut by the frame).
double limbWidth(const Planes& stack);

/// The gain of each of `levels` wavelet layers (finest first) for a stack whose limb is this wide: what blur of that
/// size took from each scale, given back, as far as the noise allows. The finest layer is left as it is, and with a
/// limb wider than the defaults were chosen on (a planet sampled finer than its blur needs), every layer finer than
/// the blur's own octave.
std::vector<float> sharpeningFor(double limbWidthPx, int levels = kFusionLayers);

struct FusionSettings {
    /// Each stack sharpened to suit its own blur (limbWidth, sharpeningFor): a blurred stack more and at coarser
    /// scales, a sharp one less. Off, or for a stack with no limb to measure: `sharpen` as it is.
    bool adaptive = true;
    /// Gain of each wavelet layer, finest first; 1 leaves it as stacked.
    std::array<float, kFusionLayers> sharpen{1.f, 12.f, 1.f, 1.1f, 1.1f};
    /// How much of what the gains add is applied: 0 leaves the stacks as they are, 2 doubles it.
    float strength = 1.f;
    /// The stacks' limb widths when the caller has measured them (a live picture measures now and then and smooths
    /// them, so the sharpening doesn't flicker); 0: measured here; negative: known to have no limb to measure.
    double colourBlur = 0, detailBlur = 0;
    /// Share of each layer taken from the detail camera (0 = colour camera only, 1 = detail camera only), for a
    /// detail stack whose limb is up to some 9 px wide. With `adaptive`, a wider one moves the shares to coarser layers,
    /// an octave for every doubling (fusionLayers); and a layer that has a share and that the colour camera's blur
    /// has all but emptied while the detail camera's has not (far worse seeing on the colour side) goes to the detail
    /// camera further, up to all of it.
    std::array<float, kFusionLayers> detail{1.f, 0.5f, 0.2f, 0.f, 0.f};
    /// The detail camera's layers are only taken when its stack is clearly the sharper one (detailGate): with the two
    /// about as blurred, a blend costs more than it gives. Off: the shares as set, whatever the blurs.
    bool gate = true;
    std::array<float, 3> whiteBalance{1.f, 1.f, 1.f};   ///< R, G, B gains on the colour camera
    /// Sharpening comes in with the stack's depth, as its noise goes: full strength from this many frames on.
    double fullStrengthFrames = 400;
};

/// What fuse() does with each wavelet layer, finest first: each camera's gain and the detail camera's share. Five
/// layers, more for a stack blurred over more pixels than the defaults were chosen on, so its coarsest still holds
/// scales the blur took from. A blur of 0: not measured (the fixed `sharpen`, the shares as set); `fused` false: the
/// colour camera alone (no shares). The detail camera's gains are higher than sharpeningFor gives for the same limb:
/// its layers stand in for the colour camera's, at a lower contrast than those would have had.
/// How much of its shares the detail camera gets, 0 to 1, from the two stacks' limb widths: nothing while the colour
/// stack's limb is under 1.2 times as wide as the detail stack's, all from 1.6 times. (Those who blend infrared into
/// colour by hand report the same: no gain unless the infrared picture is much the better one. On simulated pairs in
/// the same seeing, about 1.1 times apart, the blend raised the error in good seeing and never lowered it by much;
/// with the colour side in far worse seeing, 2.8 times, it took a third off.) 1 when either width isn't known.
double detailGate(double colourBlur, double detailBlur);

struct FusionLayers {
    std::vector<float> colourGains, detailGains, detailShare;
};
FusionLayers fusionLayers(double colourBlur, double detailBlur, bool fused, const FusionSettings& settings);

/// The picture: R, G, B planes. `colour` has three planes or one (a mono camera alone: grey); `detail` is one plane
/// in the same frame, or empty for the colour camera alone. `frames`: how many frames the stacks hold.
Planes fuse(const Planes& colour, const Planes& detail, const FusionSettings& settings, double frames);

}  // namespace slopcap::analysis
