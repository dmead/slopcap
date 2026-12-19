#include "analysis/frame_gate.hpp"
#include "camera/sim_camera.hpp"
#include "io/ser.hpp"
#include "pipeline/capture_session.hpp"
#include "test_util.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <vector>

using namespace slopcap;
using namespace std::chrono_literals;
using slopcap::test::TempDir;

namespace {

/// A lunar-ish frame: dark sky, a bright disc covered in small craters (sharp), or the same scene blurred.
std::vector<std::byte> scene(int w, int h, bool sharp, double gain = 1.0, unsigned seed = 7) {
    std::vector<double> v(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 8.0);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0, 1);
    const double cx = w / 2.0, cy = h / 2.0, r = std::min(w, h) * 0.42;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (std::hypot(x - cx, y - cy) < r) v[static_cast<std::size_t>(y * w + x)] = 120 + 40 * u(rng);
    if (!sharp)
        for (int pass = 0; pass < 3; ++pass) {   // a 3x3 box, three times: seeing smears the craters out
            std::vector<double> o = v;
            for (int y = 1; y + 1 < h; ++y)
                for (int x = 1; x + 1 < w; ++x) {
                    double s = 0;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) s += v[static_cast<std::size_t>((y + dy) * w + x + dx)];
                    o[static_cast<std::size_t>(y * w + x)] = s / 9;
                }
            v = o;
        }
    std::vector<std::byte> f(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) f[i] = static_cast<std::byte>(std::clamp(std::lround(v[i] * gain), 0L, 255L));
    return f;
}

std::vector<std::byte> to16(const std::vector<std::byte>& f8) {
    std::vector<std::byte> f(f8.size() * 2);
    for (std::size_t i = 0; i < f8.size(); ++i) f[2 * i + 1] = f8[i];   // MSB-aligned, as every backend delivers
    return f;
}

}  // namespace

TEST_CASE("FrameGate settings: KEEP%/SECONDS, KEEP%, or off") {
    auto g = analysis::parseFrameGate("25/5");
    REQUIRE(g);
    CHECK(g->keep == Catch::Approx(0.25));
    CHECK(g->windowSeconds == Catch::Approx(5));
    CHECK(g->describe() == "keep 25 % of each 5 s");
    g = analysis::parseFrameGate(" 30% / 10s ");
    REQUIRE(g);
    CHECK(g->keep == Catch::Approx(0.30));
    CHECK(g->windowSeconds == Catch::Approx(10));
    g = analysis::parseFrameGate("40");
    REQUIRE(g);
    CHECK(g->windowSeconds == Catch::Approx(5));
    CHECK_FALSE(analysis::parseFrameGate("off"));
    CHECK_FALSE(analysis::parseFrameGate("0"));
    CHECK_THROWS_AS(analysis::parseFrameGate("sharp"), std::invalid_argument);
    CHECK_THROWS_AS(analysis::parseFrameGate("0.5"), std::invalid_argument);    // under 1 %
    CHECK_THROWS_AS(analysis::parseFrameGate("101"), std::invalid_argument);
    CHECK_THROWS_AS(analysis::parseFrameGate("25/100"), std::invalid_argument);  // window over 60 s
    CHECK_THROWS_AS(analysis::parseFrameGate("25/5/3"), std::invalid_argument);
}

TEST_CASE("frameSharpness: a sharper frame scores higher; exposure and bit depth don't move it") {
    const int w = 160, h = 120;
    const auto sharp = scene(w, h, true), soft = scene(w, h, false);
    const double s = analysis::frameSharpness(sharp, w, h, 8), b = analysis::frameSharpness(soft, w, h, 8);
    CHECK(s > 3 * b);
    CHECK(b > 0);
    // half the light: the same score, to the rounding of 8-bit samples
    CHECK(analysis::frameSharpness(scene(w, h, true, 0.5), w, h, 8) == Catch::Approx(s).epsilon(0.05));
    // the same frame as 16-bit samples: the same score
    CHECK(analysis::frameSharpness(to16(sharp), w, h, 16) == Catch::Approx(s).epsilon(1e-4));
    // nothing to score
    std::vector<std::byte> blank(static_cast<std::size_t>(w * h), std::byte{9});
    CHECK(analysis::frameSharpness(blank, w, h, 8) == 0);
    CHECK(analysis::frameSharpness(sharp, w, h + 10, 8) == 0);   // shorter than the frame it says it is
}

TEST_CASE("FrameGate keeps every frame while it warms up, then the share it is set to") {
    analysis::FrameGate gate({0.25, 5, 20});
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> u(0, 1);
    const auto t0 = std::chrono::system_clock::time_point(std::chrono::hours(500000));
    int keptAfter = 0, after = 0;
    for (int i = 0; i < 1200; ++i) {   // 20 s at 60 fps
        const bool k = gate.admit(u(rng), t0 + std::chrono::microseconds(i * 16'667));
        if (i < 20) CHECK(k);
        if (i >= 300) ++after, keptAfter += k;   // once the window is full
    }
    CHECK(static_cast<double>(keptAfter) / after == Catch::Approx(0.25).margin(0.04));
    CHECK(gate.kept() + gate.gated() == 1200);
}

TEST_CASE("FrameGate's bar rolls: after the seeing turns worse it keeps the best of the new frames") {
    analysis::FrameGate gate({0.25, 5, 20});
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> u(0, 1);
    const auto t0 = std::chrono::system_clock::time_point(std::chrono::hours(500000));
    int keptLate = 0, late = 0, keptJustAfter = 0, justAfter = 0;
    for (int i = 0; i < 1200; ++i) {
        const double score = i < 600 ? 10 + u(rng) : 1 + u(rng);   // 10 s of good seeing, then 10 s of bad
        const bool k = gate.admit(score, t0 + std::chrono::microseconds(i * 16'667));
        if (i >= 600 && i < 800) ++justAfter, keptJustAfter += k;   // good frames still fill over a quarter of the window
        if (i >= 960) ++late, keptLate += k;                         // they have left it
    }
    CHECK(justAfter == 200);
    CHECK(keptJustAfter == 0);
    CHECK(static_cast<double>(keptLate) / late == Catch::Approx(0.25).margin(0.05));
}

TEST_CASE("FrameGate set to keep everything keeps everything") {
    analysis::FrameGate gate({1.0, 5, 20});
    const auto t0 = std::chrono::system_clock::time_point(std::chrono::hours(500000));
    for (int i = 0; i < 200; ++i) CHECK(gate.admit(200 - i, t0 + std::chrono::milliseconds(i * 10)));
    CHECK(gate.gated() == 0);
}

TEST_CASE("CaptureSession with the seeing gate writes only the sharp frames") {
    TempDir dir;
    const int w = 96, h = 80, n = 120;
    const auto sharp = scene(w, h, true), soft = scene(w, h, false);
    const auto src = dir / "src.ser";
    {
        ser::Header hd;
        hd.width = w;
        hd.height = h;
        ser::Writer wr(src, hd);
        for (int i = 0; i < n; ++i) wr.writeFrame(i % 2 ? soft : sharp, 639270383770360000 + i * 160'000);   // 16 ms apart
    }
    SimCamera cam(src, {SimPace::AsFastAsPossible, false});
    CaptureOptions opt;
    opt.output = dir / "out.ser";
    opt.frameGate = analysis::FrameGateOptions{0.4, 5, 4};
    CaptureSession session(cam, opt);
    session.start();
    REQUIRE(session.wait(20s));
    const CaptureStats s = session.stats();
    CHECK(s.error.empty());
    CHECK(s.delivered == static_cast<uint64_t>(n));
    CHECK(s.written + s.gated + s.ringDropped == s.delivered);
    CHECK(s.ringDropped == 0);
    // the warm-up's four, then the 58 sharp frames that came after it; none of the soft ones
    CHECK(s.written == 4 + 58);
    CHECK(s.gated == 58);

    ser::Reader rd(opt.output);
    REQUIRE(rd.frameCount() == static_cast<int64_t>(s.written));
    REQUIRE(rd.timestamps());
    std::vector<std::byte> f(rd.header().frameBytes());
    const double sharpScore = analysis::frameSharpness(sharp, w, h, 8);
    for (int64_t i = 4; i < rd.frameCount(); ++i) {
        rd.readFrame(i, f);
        CHECK(analysis::frameSharpness(f, w, h, 8) == Catch::Approx(sharpScore));
    }
    // each written frame keeps its own time: the gaps are 32 ms (every other frame) once the warm-up is over
    const auto& ts = *rd.timestamps();
    CHECK(ts[5] - ts[4] == 320'000);
}
