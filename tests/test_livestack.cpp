// The live stack and the two-camera fusion (src/analysis/livestack, fusion) on a small drawn planet: frames that
// wander, wobble and carry noise go in, and the stack must hold the planet still, clean and in its colours; two views
// of it at slightly different scales and angles must be lined up; and the fused picture must take fine detail from the
// detail camera and its tones from the colour one.
#include "analysis/fusion.hpp"
#include "analysis/livestack.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

using namespace slopcap;
using namespace slopcap::analysis;
using Catch::Approx;

namespace {

constexpr int kSize = 256;

/// A planet, brightness 0..1 at (x, y): a limb-darkened disc of radius 80 about (cx, cy) with two belts, three spots
/// off to the sides (so its rotation shows) and, optionally, one small spot only the detail camera sees.
double planet(double x, double y, double cx, double cy, bool fineSpot = false) {
    const double dx = x - cx, dy = y - cy, r = std::hypot(dx, dy) / 80.0;
    if (r >= 1) return 0;
    double v = 0.55 + 0.35 * std::sqrt(1 - r * r);
    v -= 0.18 * std::exp(-std::pow((dy + 22) / 7.0, 2)) + 0.14 * std::exp(-std::pow((dy - 30) / 9.0, 2));
    auto spot = [&](double sx, double sy, double size, double depth) { v -= depth * std::exp(-(std::pow(dx - sx, 2) + std::pow(dy - sy, 2)) / (size * size)); };
    spot(-38, 4, 6, 0.3), spot(30, -44, 5, 0.25), spot(45, 12, 4, -0.2);
    if (fineSpot) spot(-6, 2, 1.6, 0.35);
    return std::clamp(v, 0.0, 1.0) * std::clamp((1 - r) * 80, 0.0, 1.0);
}

struct Wobble {
    double amplitude = 0, phase = 0;   ///< a smooth local shift, px: what the seeing does across a big planet
    double x(double px, double py) const { return amplitude * std::sin(px / 37.0 + phase) * std::cos(py / 41.0); }
    double y(double px, double py) const { return amplitude * std::cos(px / 43.0 - phase) * std::sin(py / 35.0 + 1); }
};

/// One 8-bit frame of the planet at (cx, cy): mono, or an RGGB mosaic whose colours are `gains` times the brightness.
std::vector<std::byte> frame(double cx, double cy, Bayer bayer, std::mt19937& rng, double noise, Wobble wobble = {},
                             std::array<double, 3> gains = {1, 1, 1}) {
    std::vector<std::byte> px(static_cast<std::size_t>(kSize) * kSize);
    std::normal_distribution<double> n(0, std::max(noise, 1e-9));
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) {
            double v = 200 * planet(x + wobble.x(x, y), y + wobble.y(x, y), cx, cy);
            if (bayer != Bayer::None) v *= gains[static_cast<std::size_t>((x & 1) + (y & 1))];   // RGGB: R, G, G, B
            px[static_cast<std::size_t>(y) * kSize + x] = static_cast<std::byte>(std::clamp(std::lround(v + n(rng) + 6), 0L, 255L));
        }
    return px;
}

Planes drawn(double cx, double cy, double scale = 1, double degrees = 0, bool fineSpot = false) {
    Planes p(kSize, kSize, 1);
    const double a = degrees * std::numbers::pi / 180, c = std::cos(a) / scale, s = std::sin(a) / scale;
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) {
            const double dx = x - cx, dy = y - cy;   // the planet turned and resized about its own centre
            p.px[static_cast<std::size_t>(y) * kSize + x] = static_cast<float>(200 * planet(cx + c * dx + s * dy, cy - s * dx + c * dy, cx, cy, fineSpot));
        }
    return p;
}

double at(const Planes& p, int c, int x, int y) { return p.plane(c)[static_cast<std::size_t>(y) * p.width + x]; }

/// The brightness-weighted centre of a plane's disc.
std::pair<double, double> centre(const Planes& p, int c = 0) {
    const float top = *std::max_element(p.plane(c), p.plane(c) + p.area());
    double sx = 0, sy = 0, n = 0;
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
            if (at(p, c, x, y) > 0.25 * top) sx += x, sy += y, n += 1;
    return {sx / n, sy / n};
}

/// How far a plane is from the truth over the inside of the disc (not its limb, where a fraction of a pixel is a lot).
double rmsAgainst(const Planes& p, const Planes& truth, int c = 0) {
    double sum = 0, n = 0;
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x)
            if (std::hypot(x - 127.5, y - 127.5) < 62) sum += std::pow(at(p, c, x, y) - at(truth, 0, x, y), 2), n += 1;
    return std::sqrt(sum / n);
}

/// A plane blurred: what is left of it under `levels` a trous layers (about 1, 2.2, 4.6 px of blur for 1, 2, 3).
Planes blurred(const Planes& p, int levels) {
    std::vector<std::vector<float>> layers;
    Planes out(p.width, p.height, 1);
    atrous(p.plane(0), p.width, p.height, levels, layers, out.px);
    return out;
}

LiveStackOptions options(double windowSeconds, int slices) {
    LiveStackOptions o;
    o.windowSeconds = windowSeconds, o.slices = slices;
    return o;
}

}  // namespace

TEST_CASE("live stack: a wandering, noisy planet comes out still and clean", "[livestack]") {
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> wander(-7, 7);
    LiveStack stack;
    for (int i = 0; i < 90; ++i) CHECK(stack.add(frame(128 + wander(rng), 126 + wander(rng), Bayer::None, rng, 12), kSize, kSize, 8, Bayer::None, i * 0.01));
    const auto s = stack.stats();
    CHECK(s.added == 90);
    CHECK(s.rejected == 0);
    CHECK(s.frames == Approx(90).margin(1));
    CHECK(s.msPerFrame > 0);
    CHECK(s.localShift < 0.5);   // nothing but the wander, which the disc's centre takes out

    const Planes img = stack.image();
    REQUIRE(img.channels == 1);
    REQUIRE(img.width == kSize);
    const auto [cx, cy] = centre(img);
    CHECK(cx == Approx(127.5).margin(0.6));   // the middle of the stack, wherever the frames had it
    CHECK(cy == Approx(127.5).margin(0.6));
    // against the planet drawn there: far less noise than one frame's 12, and the offset the frames carry (6)
    Planes truth = drawn(127.5, 127.5);
    for (float& v : truth.px) v += 6;
    CHECK(rmsAgainst(img, truth) < 3.5);
}

TEST_CASE("live stack: a colour camera's mosaic becomes three planes in its colours", "[livestack]") {
    std::mt19937 rng(2);
    std::uniform_real_distribution<double> wander(-5, 5);
    LiveStack stack;
    for (int i = 0; i < 60; ++i)
        stack.add(frame(128 + wander(rng), 128 + wander(rng), Bayer::RGGB, rng, 4, {}, {1.0, 0.8, 0.5}), kSize, kSize, 8, Bayer::RGGB, i * 0.01);
    const Planes img = stack.image();
    REQUIRE(img.channels == 3);
    // on the disc, away from the features: red, green, blue as 1 : 0.8 : 0.5 of the brightness (less the offset)
    double r = 0, g = 0, b = 0;
    for (int y = 100; y < 110; ++y)
        for (int x = 120; x < 136; ++x) r += at(img, 0, x, y) - 6, g += at(img, 1, x, y) - 6, b += at(img, 2, x, y) - 6;
    CHECK(g / r == Approx(0.8).epsilon(0.03));
    CHECK(b / r == Approx(0.5).epsilon(0.03));
    const auto [cx, cy] = centre(img, 1);
    CHECK(cx == Approx(127.5).margin(0.8));
    CHECK(cy == Approx(127.5).margin(0.8));
}

TEST_CASE("live stack: local shifts are found and undone", "[livestack]") {
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> phase(0, 6.28);
    LiveStackOptions opt, never;
    opt.bootstrapFrames = 20;
    opt.referenceSeconds = 0.2;
    never.bootstrapFrames = 1000000;   // no reference, so no points are ever matched
    LiveStack stack(opt), blind(never);
    for (int i = 0; i < 150; ++i) {
        const auto f = frame(128, 128, Bayer::None, rng, 3, Wobble{2.5, phase(rng)});
        stack.add(f, kSize, kSize, 8, Bayer::None, i * 0.01);
        blind.add(f, kSize, kSize, 8, Bayer::None, i * 0.01);
    }
    CHECK(stack.stats().localShift > 0.8);
    Planes truth = drawn(127.5, 127.5);
    for (float& v : truth.px) v += 6;
    const double matched = rmsAgainst(stack.image(), truth), unmatched = rmsAgainst(blind.image(), truth);
    CHECK(matched < 0.8 * unmatched);   // the wobble blurs the blind stack's features; the matched one keeps them
}

TEST_CASE("live stack: the window, a clock that goes back, frames with nothing in them, starting again", "[livestack]") {
    std::mt19937 rng(4);
    LiveStack stack(options(1, 4));
    for (int i = 0; i < 300; ++i) stack.add(frame(128, 128, Bayer::None, rng, 2), kSize, kSize, 8, Bayer::None, i * 0.01);   // 3 s
    CHECK(stack.stats().added == 300);
    CHECK(stack.stats().frames > 70);    // the last second, give or take the slice that is filling
    CHECK(stack.stats().frames <= 100);

    // nothing in view: not stacked, and counted
    std::vector<std::byte> dark(static_cast<std::size_t>(kSize) * kSize, std::byte{3});
    CHECK_FALSE(stack.add(dark, kSize, kSize, 8, Bayer::None, 3.0));
    CHECK(stack.stats().rejected == 1);
    // too small, a depth that isn't one, too few bytes
    CHECK_FALSE(stack.add(dark, 32, 32, 8, Bayer::None, 3.0));
    CHECK_FALSE(stack.add(dark, kSize, kSize, 12, Bayer::None, 3.0));
    CHECK_FALSE(stack.add(std::span(dark).first(100), kSize, kSize, 8, Bayer::None, 3.0));

    // the clock went back (a recording played again): a new stack
    stack.add(frame(128, 128, Bayer::None, rng, 2), kSize, kSize, 8, Bayer::None, 0.5);
    CHECK(stack.stats().added == 1);

    stack.reset();
    CHECK(stack.image().empty());
    CHECK(stack.stats().added == 0);
    stack.add(frame(128, 128, Bayer::None, rng, 2), kSize, kSize, 8, Bayer::None, 0.6);
    CHECK(stack.stats().added == 1);
    CHECK_FALSE(stack.image().empty());

    stack.restart(options(0.2, 2));
    for (int i = 0; i < 100; ++i) stack.add(frame(128, 128, Bayer::None, rng, 2), kSize, kSize, 8, Bayer::None, 1 + i * 0.01);
    CHECK(stack.stats().frames <= 20);

    // 16-bit frames: the same picture on the same scale
    LiveStack narrow, wide;
    std::vector<std::byte> f8 = frame(128, 128, Bayer::None, rng, 0), f16(f8.size() * 2);
    for (std::size_t i = 0; i < f8.size(); ++i) f16[2 * i] = f8[i], f16[2 * i + 1] = f8[i];   // v * 257
    narrow.add(f8, kSize, kSize, 8, Bayer::None, 0);
    wide.add(f16, kSize, kSize, 16, Bayer::None, 0);
    CHECK(at(wide.image(), 0, 128, 100) > 50);
    CHECK(at(wide.image(), 0, 128, 100) == Approx(at(narrow.image(), 0, 128, 100)).margin(0.01));
}

TEST_CASE("live stack: a planet small in a large frame is stacked in a box about it", "[livestack]") {
    // A full sensor with the planet a few hundred px across (two 8 megapixel cameras on Saturn took 70 ms a frame and
    // over a second a picture): the stack is the box, the picture of the planet the same as the whole frame's.
    constexpr int kWide = 960, kHigh = 640;
    auto large = [&](const std::vector<std::byte>& small, int ox, int oy) {   // the small frame's planet at (ox + .., oy + ..)
        std::vector<std::byte> px(static_cast<std::size_t>(kWide) * kHigh, std::byte{6});
        for (int y = 0; y < kSize; ++y)
            std::copy_n(small.begin() + static_cast<std::ptrdiff_t>(y) * kSize, kSize, px.begin() + static_cast<std::ptrdiff_t>(oy + y) * kWide + ox);
        return px;
    };
    std::mt19937 rng(6);
    std::uniform_int_distribution<int> wander(-20, 20);
    LiveStackOptions whole;
    whole.cropToPlanet = false;
    LiveStack boxed, direct, unboxed(whole);
    int ox = 0, oy = 0;
    for (int i = 0; i < 40; ++i) {
        const auto f = frame(128, 128, Bayer::RGGB, rng, 0, {}, {1.0, 0.8, 0.5});
        ox = 2 * (240 + wander(rng)), oy = 2 * (90 + wander(rng));   // even: the mosaic keeps its pattern
        CHECK(boxed.add(large(f, ox, oy), kWide, kHigh, 8, Bayer::RGGB, i * 0.01));
        direct.add(f, kSize, kSize, 8, Bayer::RGGB, i * 0.01);
        if (i < 3) unboxed.add(large(f, ox, oy), kWide, kHigh, 8, Bayer::RGGB, i * 0.01);
    }
    const Planes img = boxed.image(), small = direct.image();
    REQUIRE(img.channels == 3);
    REQUIRE(img.width == img.height);
    CHECK(img.width >= 256);
    CHECK(img.width < kHigh);
    CHECK(img.width % 32 == 0);
    const auto s = boxed.stats();
    CHECK(s.added == 40);
    CHECK(s.rejected == 0);
    CHECK(s.width == img.width);
    CHECK(s.centreX == Approx(ox + 128).margin(1.5));   // in the camera's frame, not the box
    CHECK(s.centreY == Approx(oy + 128).margin(1.5));
    // the planet in the middle of the box, as in the middle of the small frame: the same picture
    const int off = img.width / 2 - kSize / 2;
    // (not to the last digit: the box sits on whole mosaic cells, so its frames are moved by a pixel or so to the
    // middle where the small frames, drawn there, are not, and a moved frame's sharpest spots are a little softer)
    double worst = 0, sum = 0, n = 0;
    for (int c = 0; c < 3; ++c)
        for (int y = 40; y < kSize - 40; y += 3)
            for (int x = 40; x < kSize - 40; x += 3) {
                const double d = std::abs(at(img, c, x + off, y + off) - at(small, c, x, y));
                worst = std::max(worst, d), sum += d * d, n += 1;
            }
    CHECK(std::sqrt(sum / n) < 1.0);   // of a planet 200 bright
    CHECK(worst < 8.0);
    CHECK(at(img, 1, 4, 4) == Approx(6).margin(1));   // sky in the box's corner

    // nothing in view: the stack in its box is kept, the frame counted
    const std::vector<std::byte> dark(static_cast<std::size_t>(kWide) * kHigh, std::byte{3});
    CHECK_FALSE(boxed.add(dark, kWide, kHigh, 8, Bayer::RGGB, 0.5));
    CHECK(boxed.stats().added == 40);
    CHECK(boxed.stats().rejected == 1);
    CHECK(boxed.image().width == img.width);

    // nothing in view from the start: counted, no stack, and none of the frame's work done; then a planet starts one
    LiveStack late;
    for (int i = 0; i < 5; ++i) CHECK_FALSE(late.add(dark, kWide, kHigh, 8, Bayer::RGGB, i * 0.01));
    CHECK(late.stats().rejected == 5);
    CHECK(late.stats().added == 0);
    CHECK(late.stats().msPerFrame == 0);
    CHECK(late.image().empty());
    CHECK(late.add(large(frame(128, 128, Bayer::RGGB, rng, 0, {}, {1.0, 0.8, 0.5}), 480, 180), kWide, kHigh, 8, Bayer::RGGB, 0.1));
    CHECK(late.stats().added == 1);
    CHECK(late.image().width == img.width);
    // and after starting again with nothing in view: empty again, not the old picture
    late.reset();
    CHECK_FALSE(late.add(dark, kWide, kHigh, 8, Bayer::RGGB, 0.2));
    CHECK(late.image().empty());
    CHECK(late.stats().added == 0);
    CHECK(late.stats().rejected == 1);

    // asked for the whole frame: the whole frame
    CHECK(unboxed.image().width == kWide);
    CHECK(unboxed.image().height == kHigh);
    // and a planet that fills its frame is never boxed (every other case in this file)
    CHECK(small.width == kSize);
}

TEST_CASE("live stack: its threads are started once, not per frame", "[livestack]") {
    // Threads started per frame (a few hundred a second) made NVIDIA's OpenGL driver on Windows grow SlopCap by up to
    // a gigabyte a minute (util/band_pool.hpp). The work is the same however many threads share it.
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> wander(-4, 4);
    LiveStackOptions four = options(1, 4), one = options(1, 4);
    four.threads = 4, one.threads = 1;
    four.bootstrapFrames = one.bootstrapFrames = 20;
    four.referenceSeconds = one.referenceSeconds = 0.1;
    LiveStack shared(four), alone(one);
    const uint64_t before = BandPool::started().load();
    for (int i = 0; i < 300; ++i) {
        const auto f = frame(128 + wander(rng), 128 + wander(rng), Bayer::None, rng, 3, Wobble{1.5, 0.01 * i});
        shared.add(f, kSize, kSize, 8, Bayer::None, i * 0.01);
        alone.add(f, kSize, kSize, 8, Bayer::None, i * 0.01);
    }
    CHECK(BandPool::started().load() - before == 3);   // the 4-thread stack's three helpers, once; the other needs none
    CHECK(shared.stats().localShift > 0);              // points were matched, so both kinds of band work ran
    const Planes a = shared.image(), b = alone.image();
    REQUIRE(a.px.size() == b.px.size());
    double worst = 0;
    for (std::size_t i = 0; i < a.px.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(a.px[i] - b.px[i])));
    CHECK(worst < 1e-3);

    // and on with other options: a new set of threads only when their number changes
    shared.restart(options(1, 4));   // threads 0: a quarter of the cores, 1 to 4
    shared.add(frame(128, 128, Bayer::None, rng, 3), kSize, kSize, 8, Bayer::None, 3.0);
    const uint64_t afterRestart = BandPool::started().load();
    for (int i = 0; i < 50; ++i) shared.add(frame(128, 128, Bayer::None, rng, 3), kSize, kSize, 8, Bayer::None, 3.01 + i * 0.01);
    CHECK(BandPool::started().load() == afterRestart);
}

TEST_CASE("band pool: every row once, whatever the rows and threads", "[livestack]") {
    for (int threads : {1, 2, 3, 4, 7})
        for (int rows : {0, 1, 2, 3, 5, 64, 101}) {
            BandPool pool(threads);
            for (int round = 0; round < 20; ++round) {
                std::vector<std::atomic<int>> hits(static_cast<std::size_t>(rows));
                pool.run(rows, [&](int first, int last) {
                    for (int r = first; r < last; ++r) hits[static_cast<std::size_t>(r)].fetch_add(1);
                });
                for (int r = 0; r < rows; ++r) CHECK(hits[static_cast<std::size_t>(r)].load() == 1);
            }
        }
}

TEST_CASE("fusion: a trous layers add back up", "[fusion]") {
    const Planes p = drawn(120, 130);
    std::vector<std::vector<float>> layers;
    std::vector<float> rest;
    atrous(p.plane(0), kSize, kSize, kFusionLayers, layers, rest);
    REQUIRE(layers.size() == static_cast<std::size_t>(kFusionLayers));
    double worst = 0;
    for (std::size_t i = 0; i < p.area(); ++i) {
        double sum = rest[i];
        for (const auto& l : layers) sum += l[i];
        worst = std::max(worst, std::abs(sum - p.px[i]));
    }
    CHECK(worst < 1e-3);
}

TEST_CASE("fusion: two views of the planet are lined up", "[fusion]") {
    const Planes reference = drawn(128, 128);
    const Planes moving = drawn(133, 124, 1.025, 1.6);   // 2.5 % larger, turned 1.6 degrees, off by (5, -4)
    const auto sim = registerImages(reference, moving);
    REQUIRE(sim);
    CHECK(sim->scale() == Approx(1.025).margin(0.003));
    CHECK(std::abs(sim->rotationDegrees()) == Approx(1.6).margin(0.2));
    // the reference's centre lands on the moving one's
    CHECK(sim->a * 128 - sim->b * 128 + sim->tx == Approx(133).margin(0.5));
    CHECK(sim->b * 128 + sim->a * 128 + sim->ty == Approx(124).margin(0.5));
    // and brought into the reference's frame, the moving view is the reference
    const Planes back = resample(moving, *sim, kSize, kSize);
    CHECK(rmsAgainst(back, reference) < 2.0);

    CHECK_FALSE(registerImages(reference, Planes(kSize, kSize, 1)));   // nothing there
    CHECK_FALSE(registerImages(Planes(), moving));
}

TEST_CASE("fusion: detail from one camera, tones and colours from the other", "[fusion]") {
    // the colour camera: the planet without its small spot, in three colours
    const Planes soft = drawn(128, 128);
    Planes colour(kSize, kSize, 3);
    for (std::size_t i = 0; i < soft.area(); ++i) colour.px[i] = soft.px[i], colour.plane(1)[i] = 0.8f * soft.px[i], colour.plane(2)[i] = 0.5f * soft.px[i];
    // the detail camera: with the spot, and brighter on its left half (a tone the colour camera doesn't see)
    Planes detail = drawn(128, 128, 1, 0, true);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < 110; ++x) detail.px[static_cast<std::size_t>(y) * kSize + x] *= 1.3f;

    FusionSettings plain;
    plain.adaptive = false;   // the gains as given
    plain.sharpen = {1, 1, 1, 1, 1};
    plain.detail = {0, 0, 0, 0, 0};
    const Planes alone = fuse(colour, {}, plain, 1000);
    REQUIRE(alone.channels == 3);
    CHECK(at(alone, 0, 128, 100) == Approx(at(colour, 0, 128, 100)).epsilon(0.02));   // nothing asked: the stack as it is
    CHECK(at(alone, 2, 128, 100) / at(alone, 0, 128, 100) == Approx(0.5).epsilon(0.02));

    FusionSettings mixed = plain;
    mixed.detail = {1, 1, 0.5f, 0, 0};
    const Planes fused = fuse(colour, detail, mixed, 1000);
    // the spot at (122, 130) is there now, and only there
    const double dipAlone = at(alone, 0, 122, 130) / at(alone, 0, 122, 138), dipFused = at(fused, 0, 122, 130) / at(fused, 0, 122, 138);
    CHECK(dipAlone > 0.95);
    CHECK(dipFused < 0.85);
    // the detail camera's brighter half did not come along: the tone is the colour camera's
    CHECK(at(fused, 0, 70, 100) == Approx(at(alone, 0, 70, 100)).epsilon(0.04));
    CHECK(at(fused, 1, 128, 100) / at(fused, 0, 128, 100) == Approx(0.8).epsilon(0.02));

    // sharpening comes in with the stack's depth
    FusionSettings sharp = plain;
    sharp.sharpen = {1, 5, 3, 1, 1};
    const Planes shallow = fuse(colour, {}, sharp, 0), deep = fuse(colour, {}, sharp, 1000);
    CHECK(at(shallow, 0, 90, 132) == Approx(at(alone, 0, 90, 132)).epsilon(0.001));
    CHECK(std::abs(at(deep, 0, 90, 132) - at(alone, 0, 90, 132)) > 1.0);   // at the first spot's edge (-38, 4)

    // white balance, and a mono camera alone
    FusionSettings balanced = plain;
    balanced.whiteBalance = {1.f, 1.25f, 2.f};
    const Planes grey = fuse(colour, {}, balanced, 1000);
    CHECK(at(grey, 1, 128, 100) / at(grey, 0, 128, 100) == Approx(1.0).epsilon(0.02));
    CHECK(at(grey, 2, 128, 100) / at(grey, 0, 128, 100) == Approx(1.0).epsilon(0.02));
    const Planes mono = fuse(soft, {}, plain, 1000);
    REQUIRE(mono.channels == 3);
    CHECK(at(mono, 0, 128, 100) == Approx(at(soft, 0, 128, 100)).epsilon(0.001));
    CHECK(at(mono, 2, 128, 100) == at(mono, 0, 128, 100));
    CHECK(fuse(Planes(), {}, plain, 10).empty());
}

TEST_CASE("fusion: the limb tells how blurred a stack is, and the sharpening follows it", "[fusion]") {
    Planes sharp = drawn(128, 128);
    for (float& v : sharp.px) v += 6;   // the sky's level, as a camera's offset leaves it
    const Planes soft = blurred(sharp, 2), softer = blurred(sharp, 3);
    const double w0 = limbWidth(sharp), w2 = limbWidth(soft), w3 = limbWidth(softer);
    CHECK(w0 > 0.5);
    CHECK(w0 < 3);
    CHECK(w2 > 1.5 * w0);
    CHECK(w3 > 1.6 * w2);   // twice the blur, about twice the width
    CHECK(w3 < 2.6 * w2);
    // whatever the brightness, and in three planes as in one
    Planes bright(kSize, kSize, 3);
    for (std::size_t i = 0; i < soft.area(); ++i) bright.px[i] = 2 * soft.px[i], bright.plane(1)[i] = 1.5f * soft.px[i], bright.plane(2)[i] = soft.px[i];
    CHECK(limbWidth(bright) == Approx(w2).epsilon(0.02));
    // nothing to measure: no picture, no disc, a disc too small, a disc that runs off the frame
    CHECK(limbWidth(Planes()) == 0);
    CHECK(limbWidth(Planes(kSize, kSize, 1)) == 0);
    Planes dot(kSize, kSize, 1);
    for (int y = 120; y < 136; ++y)
        for (int x = 120; x < 136; ++x) dot.px[static_cast<std::size_t>(y) * kSize + x] = 100;
    CHECK(limbWidth(dot) == 0);
    CHECK(limbWidth(drawn(30, 128)) == 0);
    // a planet so large that the frame ends before its sky does, on four sides: still measured, from the limb itself
    const double large = limbWidth(drawn(127.5, 127.5, 1.3));
    CHECK(large > 0.5);
    CHECK(large < 4);

    // the gains: none for no blur, more and at coarser scales the wider the limb, never the finest layer, never past the limit
    const auto none = sharpeningFor(0), good = sharpeningFor(7), poor = sharpeningFor(16);
    for (const float g : none) CHECK(g == 1.f);
    CHECK(good[0] == 1.f);
    CHECK(good[1] == Approx(8.4).margin(0.3));
    CHECK(good[2] > 1.5f);
    CHECK(good[2] < good[1]);
    CHECK(poor[1] == 12.f);
    CHECK(poor[2] == 12.f);
    CHECK(poor[3] > good[3]);
    CHECK(poor[4] > 1.f);
    CHECK(poor[4] < 1.5f);
    // twice the widest limb the defaults were chosen on (a planet sampled twice as finely as that): the same gains an
    // octave coarser, and the layers finer than that left alone
    const auto wide = sharpeningFor(16.5), twice = sharpeningFor(33, kFusionLayers + 1);
    REQUIRE(twice.size() == static_cast<std::size_t>(kFusionLayers + 1));
    CHECK(twice[0] == 1.f);
    CHECK(twice[1] == Approx(1).margin(1e-4));
    for (std::size_t j = 1; j < wide.size(); ++j) CHECK(twice[j + 1] == Approx(wide[j]).epsilon(1e-4));

    // the shares as set, for stacks within the defaults; for a detail stack sampled twice as finely, an octave coarser
    // the gate: the detail camera's shares only when its stack is clearly the sharper one
    CHECK(detailGate(6.5, 5.9) == 0);                       // the same seeing: about 1.1 times apart
    CHECK(detailGate(12, 10) == 0);                         // 1.2 times: still nothing
    CHECK(detailGate(14, 10) == Approx(0.5));               // 1.4: half
    CHECK(detailGate(16, 10) == Approx(1));                 // 1.6: all
    CHECK(detailGate(16.45, 5.87) == 1);                    // the colour side in far worse seeing
    CHECK(detailGate(5, 9) == 0);                           // the detail stack the more blurred one
    CHECK(detailGate(0, 6) == 1);                           // not measured: the shares as set
    CHECK(detailGate(6, -1) == 1);
    {
        FusionSettings gated;
        for (float s : fusionLayers(6.5, 5.9, true, gated).detailShare) CHECK(s == 0);
        const auto half = fusionLayers(8.4, 6, true, gated);   // 1.4 times
        CHECK(half.detailShare[0] == Approx(0.5).margin(0.01));
        CHECK(half.detailShare[1] > 0.2);
        CHECK(half.detailShare[1] < 0.5);
        CHECK(fusionLayers(16.45, 5.87, true, gated).detailShare[0] == 1);
        // the gains are each camera's own whatever the gate
        CHECK(fusionLayers(6.5, 5.9, true, gated).colourGains == sharpeningFor(6.5, 5));
    }

    FusionSettings shares;
    shares.gate = false;   // (the shares' own rules, below, without it)
    const auto within = fusionLayers(9, 8, true, shares);
    REQUIRE(within.detailShare.size() == static_cast<std::size_t>(kFusionLayers));
    for (std::size_t j = 0; j < within.detailShare.size(); ++j) CHECK(within.detailShare[j] == Approx(shares.detail[j]));
    const auto finer = fusionLayers(20, 18, true, shares);
    REQUIRE(finer.detailShare.size() == static_cast<std::size_t>(kFusionLayers + 1));
    CHECK(finer.detailShare[0] == 1.f);
    for (std::size_t j = 0; j < shares.detail.size(); ++j) CHECK(finer.detailShare[j + 1] == Approx(shares.detail[j]));
    CHECK(fusionLayers(20, 0, false, shares).detailShare == std::vector<float>(finer.detailShare.size(), 0.f));
    // the detail camera's layers get more than the colour camera's would for the same limb (they stand in for them at
    // a lower contrast), within the same limit and with the finest layer left alone; the colour camera's are sharpeningFor's
    const auto alike = fusionLayers(6, 6, true, shares);
    CHECK(alike.colourGains == sharpeningFor(6));
    CHECK(alike.colourGains[1] == Approx(5.2).margin(0.2));
    CHECK(alike.detailGains[1] == Approx(10.0).margin(0.4));
    CHECK(alike.detailGains[0] == 1.f);
    for (std::size_t j = 1; j < alike.detailGains.size(); ++j) CHECK(alike.detailGains[j] > alike.colourGains[j]);
    CHECK(fusionLayers(16, 16, true, shares).detailGains[1] == 12.f);

    // in the picture: a stack with a limb is sharpened by its width, measured here or given; one without, by `sharpen`
    FusionSettings fixed;
    fixed.adaptive = false;
    fixed.sharpen = {1, 1, 1, 1, 1};
    const Planes asStacked = fuse(soft, {}, fixed, 1000);
    auto change = [&](const Planes& p) { return std::abs(at(p, 0, 90, 132) - at(asStacked, 0, 90, 132)); };   // at a spot's edge
    FusionSettings adaptive;
    adaptive.sharpen = {1, 1, 1, 1, 1};
    const Planes measured = fuse(soft, {}, adaptive, 1000);
    CHECK(change(measured) > 1.0);
    adaptive.colourBlur = w2;
    CHECK(at(fuse(soft, {}, adaptive, 1000), 0, 90, 132) == Approx(at(measured, 0, 90, 132)).epsilon(1e-4));
    adaptive.colourBlur = 3 * w2;
    const Planes more = fuse(soft, {}, adaptive, 1000);
    CHECK(change(more) > 1.5 * change(measured));
    // nothing darker than the sky: no dark ring around the limb, however hard the coarse layers are raised
    CHECK(*std::min_element(more.plane(0), more.plane(0) + more.area()) > 5.9f);
    adaptive.strength = 0;   // the slider at nothing
    CHECK(change(fuse(soft, {}, adaptive, 1000)) < 1e-3);
    adaptive.strength = 1;
    adaptive.colourBlur = -1;   // known to have no limb: the fixed gains, here none
    CHECK(change(fuse(soft, {}, adaptive, 1000)) < 1e-3);

    // two cameras: each one's layers by its own blur. The detail camera's sharp spot comes through at its own, small
    // gain, not at what the blurred colour camera's layers get
    Planes colour(kSize, kSize, 3);
    for (std::size_t i = 0; i < softer.area(); ++i) colour.px[i] = colour.plane(1)[i] = colour.plane(2)[i] = softer.px[i];
    Planes detail = drawn(128, 128, 1, 0, true);
    for (float& v : detail.px) v += 6;
    FusionSettings both;
    both.gate = false;   // (these are about the gains and the shares between two cameras, as blurred as each other too)
    both.detail = {1, 1, 1, 0, 0};
    both.colourBlur = w3, both.detailBlur = w0;
    const Planes own = fuse(colour, detail, both, 1000);
    both.detailBlur = w3;   // as if the detail camera were as blurred: its layers raised as much
    const Planes same = fuse(colour, detail, both, 1000);
    const double dipOwn = at(own, 0, 122, 138) - at(own, 0, 122, 130), dipSame = at(same, 0, 122, 138) - at(same, 0, 122, 130);
    CHECK(dipOwn > 20);   // the spot at (122, 130), from the detail camera
    CHECK(dipSame > 1.5 * dipOwn);
    // a layer shared half and half goes to the detail camera when the colour camera's blur has emptied it: the spot as
    // deep as with all of the layer asked for, and deeper than half would give between two equally sharp cameras
    both.detail = {0, 0.5f, 0, 0, 0};
    both.colourBlur = 20, both.detailBlur = w0;
    const Planes lifted = fuse(colour, detail, both, 1000);
    both.detail = {0, 1, 0, 0, 0};
    const Planes whole = fuse(colour, detail, both, 1000);
    both.detail = {0, 0.5f, 0, 0, 0};
    both.colourBlur = w0;
    const Planes half = fuse(colour, detail, both, 1000);
    auto dip = [&](const Planes& p) { return at(p, 0, 122, 138) - at(p, 0, 122, 130); };
    CHECK(dip(lifted) == Approx(dip(whole)).epsilon(0.01));
    CHECK(dip(lifted) > 1.3 * dip(half));
}
