#include "preview/latest_frame.hpp"
#include "preview/render_cpu.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

using namespace slopcap;
using namespace slopcap::preview;

namespace {

std::vector<std::byte> filled(std::size_t n, uint8_t v) { return std::vector<std::byte>(n, static_cast<std::byte>(v)); }

}  // namespace

TEST_CASE("LatestFrame gives the consumer only the newest frame, once") {
    LatestFrame lf;
    CHECK(lf.take() == nullptr);   // nothing published yet
    CHECK(lf.wanted());

    FrameInfo fi;
    for (uint64_t i = 1; i <= 3; ++i) {
        fi.sequence = i;
        lf.publish(filled(10, static_cast<uint8_t>(i)), fi);
    }
    CHECK_FALSE(lf.wanted());   // the consumer hasn't asked since
    const auto* f = lf.take();
    REQUIRE(f);
    CHECK(f->info.sequence == 3);
    CHECK(f->info.bytes == 10);
    CHECK(f->pixels[9] == std::byte{3});
    CHECK(lf.take() == nullptr);   // already taken
    CHECK(lf.wanted());
}

TEST_CASE("LatestFrame never hands out a frame the producer is writing") {
    // Producer fills every byte of a frame with its sequence number; the consumer checks every frame is uniform.
    LatestFrame lf;
    constexpr std::size_t kBytes = 1 << 16;
    std::atomic<bool> done{false};
    std::thread producer([&] {
        std::vector<std::byte> buf(kBytes);
        FrameInfo fi;
        for (uint64_t i = 1; i <= 20000; ++i) {
            if (!lf.wanted()) continue;
            std::memset(buf.data(), static_cast<int>(i & 0xff), kBytes);
            fi.sequence = i;
            lf.publish(buf, fi);
        }
        done = true;
    });
    uint64_t got = 0, last = 0;
    bool torn = false;
    while (!done || got == 0) {
        if (const auto* f = lf.take()) {
            const auto v = static_cast<std::byte>(f->info.sequence & 0xff);
            for (std::size_t i = 0; i < kBytes; i += 997) torn |= f->pixels[i] != v;
            torn |= f->pixels[kBytes - 1] != v;
            CHECK(f->info.sequence > last);
            last = f->info.sequence;
            ++got;
        }
    }
    producer.join();
    CHECK_FALSE(torn);
    CHECK(got > 0);
}

TEST_CASE("histogram bins 8-bit samples directly and 16-bit by the high byte") {
    std::vector<std::byte> p8 = {std::byte{0}, std::byte{0}, std::byte{7}, std::byte{255}};
    auto h = histogram(p8, 8);
    CHECK(h[0] == 2);
    CHECK(h[7] == 1);
    CHECK(h[255] == 1);

    std::vector<std::byte> p16 = {std::byte{0xff}, std::byte{0x01}, std::byte{0x00}, std::byte{0x80}};   // 0x01ff, 0x8000
    h = histogram(p16, 16);
    CHECK(h[1] == 1);
    CHECK(h[0x80] == 1);
}

// The preview histograms each shown frame for its auto-stretch levels: over every pixel of a 1024x768 frame that was
// 7% of SlopCap's window thread on a small PC (2026-10-29). About 100k samples set the levels just as well.
TEST_CASE("the preview's histogram stride: about 100k samples a frame, and every Bayer site in them") {
    CHECK(histogramStride(0) == 1);
    CHECK(histogramStride(50'000) == 1);
    for (const std::size_t px : {std::size_t{640} * 480, std::size_t{1024} * 768, std::size_t{1920} * 1080, std::size_t{3840} * 2160,
                                 std::size_t{6248} * 4176}) {
        const auto s = static_cast<std::size_t>(histogramStride(px));
        INFO(px << " pixels: stride " << s);
        CHECK(s % 2 == 1);   // an even stride on an even width samples two of the four sites
        CHECK(px / s >= 50'000);
        CHECK(px / s <= 200'000);
    }
    // RGGB at R 40, G 120, B 220: a quarter, a half and a quarter of the samples
    for (const auto [w, hgt] : {std::pair{640, 480}, {1920, 1080}, {3840, 2160}}) {
        std::vector<std::byte> img(static_cast<std::size_t>(w) * static_cast<std::size_t>(hgt));
        for (int y = 0; y < hgt; ++y)
            for (int x = 0; x < w; ++x)
                img[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] =
                    std::byte{static_cast<uint8_t>(y % 2 == 0 ? (x % 2 == 0 ? 40 : 120) : (x % 2 == 0 ? 120 : 220))};
        const auto hist = histogram(img, 8, histogramStride(img.size()));
        const double n = hist[40] + hist[120] + hist[220];
        INFO(w << "x" << hgt << ": R " << hist[40] << " G " << hist[120] << " B " << hist[220]);
        CHECK(hist[40] / n == Catch::Approx(0.25).margin(0.03));
        CHECK(hist[120] / n == Catch::Approx(0.5).margin(0.03));
        CHECK(hist[220] / n == Catch::Approx(0.25).margin(0.03));
    }
}

TEST_CASE("rawHistogram splits a Bayer frame by channel, in the ADC's units") {
    // 64x32 RGGB, 16-bit, from a 12-bit ADC (MSB-aligned): R = 1000, G = 2000, B saturated (4095) on half the B sites.
    const int w = 64, h = 32;
    std::vector<std::byte> px(static_cast<std::size_t>(w * h * 2));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int site = (y & 1) * 2 + (x & 1);   // RGGB: 0 R, 1 and 2 G, 3 B
            const unsigned adu = site == 0 ? 1000 : site == 3 ? (x % 4 == 1 ? 4095 : 3000) : 2000;
            const unsigned v = adu << 4;
            const std::size_t i = static_cast<std::size_t>(y * w + x) * 2;
            px[i] = static_cast<std::byte>(v & 0xff);
            px[i + 1] = static_cast<std::byte>(v >> 8);
        }
    const auto r = rawHistogram(px, w, h, 16, Bayer::RGGB, 12, 64);
    REQUIRE(r.channels == 3);
    CHECK(r.fullScale == 4095);
    CHECK(r.adcBits == 12);
    CHECK(r.median[0] == 1000);
    CHECK(r.median[1] == 2000);
    CHECK(r.max[2] == 4095);
    CHECK(r.samples[1] == 2 * r.samples[0]);   // two G sites per block
    CHECK(r.clipped[0] == 0.0);
    CHECK(r.clipped[2] == Catch::Approx(0.5));
    CHECK(r.bins[0][1000 * 64 / 4096] == r.samples[0]);
    CHECK(r.bins[2][63] == r.samples[2] / 2);

    // Unknown ADC depth: the full 16-bit range.
    CHECK(rawHistogram(px, w, h, 16, Bayer::RGGB, std::nullopt).fullScale == 65535);

    // Sampling a big frame keeps whole blocks: still exactly two G per R.
    std::vector<std::byte> big(static_cast<std::size_t>(1000 * 800), std::byte{40});
    const auto s = rawHistogram(big, 1000, 800, 8, Bayer::GRBG, std::nullopt, 128, 10000);
    CHECK(s.samples[1] == 2 * s.samples[0]);
    CHECK(s.samples[0] + s.samples[1] + s.samples[2] <= 12000);
    CHECK(s.median[2] == 40);
}

TEST_CASE("rawHistogram: mono 8-bit, and frames too small to read") {
    std::vector<std::byte> px(16 * 16, std::byte{255});
    const auto r = rawHistogram(px, 16, 16, 8, Bayer::None, std::nullopt);
    REQUIRE(r.channels == 1);
    CHECK(r.fullScale == 255);
    CHECK(r.clipped[0] == 1.0);
    CHECK(r.samples[0] == 256);
    CHECK(rawHistogram(px, 16, 32, 8, Bayer::None, std::nullopt).channels == 0);   // buffer shorter than the frame
}

TEST_CASE("autoLevels puts black at the background and white at the bright tail") {
    std::array<uint32_t, 256> h{};
    h[20] = 9000;   // background
    h[21] = 900;
    h[200] = 100;   // planet
    const auto lv = autoLevels(h, 0.5, 0.995);
    CHECK(lv.black == Catch::Approx(20 / 255.0));
    CHECK(lv.white == Catch::Approx(201 / 255.0));
    CHECK(autoLevels({}).white == 1.0);   // empty histogram: identity
}

TEST_CASE("balancedPeak: where white must be once the white balance is applied") {
    // an RGGB field, R=60, G=120, B=40 of 255 everywhere: gray world wants R x2, B x3, and every channel is then 120
    const int w = 64, h = 48;
    std::vector<std::byte> raw(w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const bool ry = (y & 1) == 0, rx = (x & 1) == 0;
            raw[static_cast<std::size_t>(y * w + x)] = static_cast<std::byte>(ry && rx ? 60 : (!ry && !rx ? 40 : 120));
        }
    const auto gains = autoWhiteBalance(raw, w, h, 8, Bayer::RGGB);
    CHECK(gains[0] == Catch::Approx(2.0).epsilon(0.01));
    CHECK(gains[2] == Catch::Approx(3.0).epsilon(0.01));
    CHECK(balancedPeak(raw, w, h, 8, Bayer::RGGB, gains) == Catch::Approx(120 / 255.0).epsilon(0.01));
    // a bluer balance pushes blue above green: the peak follows it
    CHECK(balancedPeak(raw, w, h, 8, Bayer::RGGB, {2.0, 1.0, 4.5}) == Catch::Approx(180 / 255.0).epsilon(0.01));
    CHECK(balancedPeak(raw, w, h, 8, Bayer::None, gains) == 0);
    CHECK(balancedPeak(filled(w * h, 0), w, h, 8, Bayer::RGGB, gains) == 0);
}

TEST_CASE("renderRgb demosaics a flat colour field exactly") {
    // RGGB 4x4 with R=200, G=100, B=50 everywhere: every output pixel must be (200,100,50).
    const int w = 4, h = 4;
    std::vector<std::byte> raw(w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const bool ry = (y & 1) == 0, rx = (x & 1) == 0;
            raw[static_cast<std::size_t>(y * w + x)] = static_cast<std::byte>(ry && rx ? 200 : (!ry && !rx ? 50 : 100));
        }
    const auto rgb = renderRgb(raw, w, h, 8, Bayer::RGGB, {});
    for (int i = 0; i < w * h; ++i) {
        INFO("pixel " << i);
        CHECK(rgb[static_cast<std::size_t>(i) * 3 + 0] == 200);
        CHECK(rgb[static_cast<std::size_t>(i) * 3 + 1] == 100);
        CHECK(rgb[static_cast<std::size_t>(i) * 3 + 2] == 50);
    }

    // Same field as BGGR swaps red and blue.
    const auto bgr = renderRgb(raw, w, h, 8, Bayer::BGGR, {});
    CHECK(bgr[0] == 50);
    CHECK(bgr[2] == 200);
}

TEST_CASE("renderRgb stretches and handles 16-bit mono") {
    // 16-bit mono: 0x4000 (0.25) with black 0.25 -> 0; 0x8000 (~0.5) with white 0.5 -> 255.
    std::vector<std::byte> raw = {std::byte{0x00}, std::byte{0x40}, std::byte{0x00}, std::byte{0x80}};
    const auto rgb = renderRgb(raw, 2, 1, 16, Bayer::None, {0.25, 0.5, 1.0});
    CHECK(rgb[0] == 0);
    CHECK(rgb[1] == 0);
    CHECK(rgb[3] == 255);
    CHECK(rgb[5] == 255);

    // gamma 2 lifts the midtones: 0.25 -> 0.5
    std::vector<std::byte> mid = {std::byte{64}};
    CHECK(renderRgb(mid, 1, 1, 8, Bayer::None, {0.0, 1.0, 2.0})[0] == Catch::Approx(128).margin(1));
}

TEST_CASE("sampleMosaic cuts and thins a frame in whole Bayer cells") {
    // 16-bit RGGB, 12 x 8: every sample says where it came from (x in the low byte, y in the high one), and the
    // colour of a site follows from its parity
    const int w = 12, h = 8;
    std::vector<std::byte> raw(static_cast<std::size_t>(w) * h * 2);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto i = (static_cast<std::size_t>(y) * w + x) * 2;
            raw[i] = static_cast<std::byte>(x), raw[i + 1] = static_cast<std::byte>(y);
        }
    auto at = [](const std::vector<std::byte>& v, int ow, int x, int y) {
        const auto i = (static_cast<std::size_t>(y) * ow + x) * 2;
        return std::pair{static_cast<int>(v[i]), static_cast<int>(v[i + 1])};
    };
    int ow = 0, oh = 0;
    // an odd corner moves to the even one before it; every second cell each way
    const auto cut = sampleMosaic(raw, w, h, 16, 3, 1, 9, 7, 2, ow, oh);
    CHECK(ow == 6);   // cells from x = 2: 2, 6, 10 (cells 2-3, 6-7, 10-11)
    CHECK(oh == 4);   // cells from y = 0: 0, 4
    CHECK(at(cut, ow, 0, 0) == std::pair{2, 0});
    CHECK(at(cut, ow, 1, 1) == std::pair{3, 1});   // the cell's own blue stays blue
    CHECK(at(cut, ow, 2, 0) == std::pair{6, 0});
    CHECK(at(cut, ow, 5, 3) == std::pair{11, 5});
    // clipped to the frame; nothing left is nothing
    const auto all = sampleMosaic(raw, w, h, 16, -4, -4, 100, 100, 1, ow, oh);
    CHECK(ow == w);
    CHECK(oh == h);
    CHECK(all == raw);
    CHECK(sampleMosaic(raw, w, h, 16, 20, 0, 4, 4, 1, ow, oh).empty());
    CHECK(ow == 0);
    CHECK(sampleMosaic(raw, w, h, 8, 0, 0, 4, 4, 1, ow, oh).size() == 16);   // 8-bit: one byte a sample
    CHECK(sampleMosaic(std::span(raw).first(10), w, h, 16, 0, 0, 4, 4, 1, ow, oh).empty());   // short buffer
}

namespace {

uint32_t rgb32(int r, int g, int b) { return 0xff000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b); }

}  // namespace

TEST_CASE("ViewRenderer (the software preview) draws grey frames as renderRgb does, at 1:1 and shrunk") {
    // 8-bit mono 6 x 4, a ramp; 1:1 is renderRgb pixel for pixel, levels and white balance included
    const int w = 6, h = 4;
    std::vector<std::byte> raw(w * h);
    for (int i = 0; i < w * h; ++i) raw[static_cast<std::size_t>(i)] = static_cast<std::byte>(i * 10);
    const Levels lv{0.1, 0.8, 1.5, {1.0, 0.9, 1.1}};
    const auto ref = renderRgb(raw, w, h, 8, Bayer::None, lv);
    ViewRenderer v;
    std::vector<uint32_t> out(w * h);
    v.render(raw, w, h, 8, Bayer::None, lv, 0, 0, w, h, out.data(), w, h, w);
    for (int i = 0; i < w * h; ++i) {
        INFO("pixel " << i);
        const auto s = static_cast<std::size_t>(i);
        CHECK(out[s] == rgb32(ref[s * 3], ref[s * 3 + 1], ref[s * 3 + 2]));
    }
    // a part of it, into a wider buffer (the stride): (2, 1) 3 x 2
    std::vector<uint32_t> part(10 * 2, 0);
    v.render(raw, w, h, 8, Bayer::None, {}, 2, 1, 3, 2, part.data(), 3, 2, 10);
    CHECK(part[0] == rgb32(80, 80, 80));     // (2, 1) = 8
    CHECK(part[2] == rgb32(100, 100, 100));  // (4, 1)
    CHECK(part[10] == rgb32(140, 140, 140)); // (2, 2) = 14
    CHECK(part[3] == 0);                     // past the row: untouched
    // shrunk by 2: each output pixel is the mean of its 2x2 block
    std::vector<uint32_t> half(3 * 2);
    v.render(raw, w, h, 8, Bayer::None, {}, 0, 0, w, h, half.data(), 3, 2, 3);
    CHECK(half[0] == rgb32(35, 35, 35));     // (0 + 10 + 60 + 70) / 4
    CHECK(half[5] == rgb32(195, 195, 195));  // (160 + 170 + 220 + 230) / 4
    // enlarged: the pixel under each output pixel's centre
    std::vector<uint32_t> big(4 * 4);
    v.render(raw, w, h, 8, Bayer::None, {}, 0, 0, 2, 2, big.data(), 4, 4, 4);
    CHECK(big[0] == rgb32(0, 0, 0));
    CHECK(big[3] == rgb32(10, 10, 10));
    CHECK(big[15] == rgb32(70, 70, 70));
}

TEST_CASE("ViewRenderer draws a Bayer frame by its 2x2 cells, and 16-bit with the stretch") {
    // RGGB 8 x 4, R=200, G=100, B=50 everywhere: every output pixel (200, 100, 50), at any size; BGGR swaps R and B
    const int w = 8, h = 4;
    std::vector<std::byte> raw(w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const bool ry = (y & 1) == 0, rx = (x & 1) == 0;
            raw[static_cast<std::size_t>(y * w + x)] = static_cast<std::byte>(ry && rx ? 200 : (!ry && !rx ? 50 : 100));
        }
    ViewRenderer v;
    for (const auto& [ow, oh] : {std::pair{8, 4}, std::pair{3, 2}, std::pair{16, 8}}) {
        INFO(ow << " x " << oh);
        std::vector<uint32_t> out(static_cast<std::size_t>(ow * oh));
        v.render(raw, w, h, 8, Bayer::RGGB, {}, 0, 0, w, h, out.data(), ow, oh, ow);
        for (auto px : out) CHECK(px == rgb32(200, 100, 50));
        v.render(raw, w, h, 8, Bayer::BGGR, {}, 0, 0, w, h, out.data(), ow, oh, ow);
        for (auto px : out) CHECK(px == rgb32(50, 100, 200));
    }
    // the two greens are averaged; a region from an odd corner takes the cell it falls in
    raw[1] = std::byte{120};   // G at (1, 0)
    raw[8] = std::byte{80};    // G at (0, 1)
    std::vector<uint32_t> one(1);
    v.render(raw, w, h, 8, Bayer::RGGB, {}, 1, 1, 1, 1, one.data(), 1, 1, 1);
    CHECK(one[0] == rgb32(200, 100, 50));
    raw[1] = std::byte{130};
    v.render(raw, w, h, 8, Bayer::RGGB, {}, 1, 1, 1, 1, one.data(), 1, 1, 1);
    CHECK(one[0] == rgb32(200, 105, 50));

    // 16-bit mono: 0x4000 (0.25) with black 0.25 -> 0; 0x8000 (~0.5) with white 0.5 -> 255; the table follows new levels
    std::vector<std::byte> r16 = {std::byte{0x00}, std::byte{0x40}, std::byte{0x00}, std::byte{0x80}};
    std::vector<uint32_t> two(2);
    v.render(r16, 2, 1, 16, Bayer::None, {0.25, 0.5, 1.0}, 0, 0, 2, 1, two.data(), 2, 1, 2);
    CHECK(two[0] == rgb32(0, 0, 0));
    CHECK(two[1] == rgb32(255, 255, 255));
    v.render(r16, 2, 1, 16, Bayer::None, {}, 0, 0, 2, 1, two.data(), 2, 1, 2);
    CHECK(two[0] == rgb32(64, 64, 64));
    CHECK(two[1] == rgb32(128, 128, 128));
    // too few bytes for the frame: black, not a read past the end
    v.render(std::span(r16).first(3), 2, 1, 16, Bayer::None, {}, 0, 0, 2, 1, two.data(), 2, 1, 2);
    CHECK(two[0] == rgb32(0, 0, 0));
}
