// CPU reference for what the preview shader does: bilinear Bayer demosaic, levels stretch (black/white point,
// gamma), plus the histogram and auto-stretch the preview uses. The GPU path must match this; it's also the fallback.
// Also the per-channel readout histogram the Capture sidebar shows.
#pragma once

#include "camera/camera.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace slopcap::preview {

struct Levels {
    double black = 0.0;   ///< input level mapped to 0 (0..1 of full scale)
    double white = 1.0;   ///< input level mapped to 1
    double gamma = 1.0;   ///< applied after the black/white mapping (output = x^(1/gamma))
    std::array<double, 3> wb{1.0, 1.0, 1.0};   ///< display white balance: R, G, B gains applied before the levels
};

/// Gray-world white balance on the target: gains that make the bright part of the frame neutral (G stays 1).
/// Display only; recordings stay raw.
std::array<double, 3> autoWhiteBalance(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer);

/// How bright the target gets once `gains` are applied (its brightest channel, 99.9th percentile of the 2x2 cells), 0..1
/// of full scale; 0 for mono or nothing there. The auto stretch's white point must not sit below it, or the white
/// balance pushes the planet's bright zones to white while the data aren't clipped.
double balancedPeak(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer,
                    const std::array<double, 3>& gains);

/// 256-bin histogram of one frame (8-bit samples directly, 16-bit by their high byte), optionally on every Nth pixel.
std::array<uint32_t, 256> histogram(std::span<const std::byte> pixels, int bitDepth, int stride = 1);

/// The stride the preview's histogram uses for a frame of `pixels`: about 100k samples, which is plenty for the
/// auto-stretch levels. Odd, so a Bayer mosaic's sites are all sampled (an even stride on an even-width frame would
/// land on two of the four only).
int histogramStride(std::size_t pixels);

/// The raw readout per colour channel (R, G, B by Bayer site; one channel for mono), in the sensor's own units:
/// 16-bit samples are MSB-aligned, so with a known ADC depth they are shifted down to 0..2^adcBits-1.
struct RawHistogram {
    int channels = 0;                            ///< 3 colour, 1 mono, 0 = no frame
    int fullScale = 255;                         ///< the top of the range, in ADU (255, 4095, 65535, ...)
    int adcBits = 8;                             ///< bits of the range above (fullScale = 2^adcBits - 1)
    std::array<std::vector<uint32_t>, 3> bins;   ///< `bins` equal-width bins over 0..fullScale, per channel
    std::array<int, 3> median{}, max{};          ///< ADU
    std::array<double, 3> clipped{};             ///< fraction of samples at full scale
    std::array<uint64_t, 3> samples{};
};

/// Every channel of a raw frame, on at most about `maxSamples` pixels (whole 2x2 Bayer blocks, evenly spaced).
RawHistogram rawHistogram(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer,
                          std::optional<int> adcBits, int bins = 128, std::size_t maxSamples = std::size_t{1} << 18);

/// Auto-stretch: black just above the background, white at the brightest `whitePercentile` of the histogram.
Levels autoLevels(const std::array<uint32_t, 256>& hist, double blackPercentile = 0.5, double whitePercentile = 0.9995);

/// Demosaic + stretch one raw frame to 8-bit RGB (3 bytes per pixel). Mono frames are replicated to grey.
/// Bayer: bilinear interpolation, edges mirrored. 16-bit input is little-endian, full-scale 65535.
std::vector<uint8_t> renderRgb(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer, const Levels& lv);

/// A smaller raw frame cut from one: the region (x, y, w, h), clipped to the frame and taken in whole 2x2 cells from an
/// even corner, keeping every `cellStep`-th cell each way, so a Bayer frame keeps its pattern (for a thumbnail that
/// renderRgb then draws at a fraction of the cost). Its size goes to outWidth / outHeight (0 when nothing is left).
std::vector<std::byte> sampleMosaic(std::span<const std::byte> pixels, int width, int height, int bitDepth, int x, int y, int w, int h,
                                    int cellStep, int& outWidth, int& outHeight);

/// The software preview's picture (no OpenGL 3.3: Remote Desktop, Windows' own OpenGL 1.1): the part of a raw frame that
/// is on screen, drawn straight at the size it is shown, so the cost follows the window rather than the frame. Each
/// output pixel takes the frame where its centre falls: a Bayer frame (`bayer` not None) by the 2x2 cell there, R, the
/// mean of the two Gs and B (half the colour resolution of renderRgb's bilinear demosaic, at a fraction of its cost);
/// grey (mono, or the mosaic undebayered) by the pixel, or the mean of a 2x2 block when shrinking by 2 or more. The
/// stretch is renderRgb's, through a lookup table kept while the levels stay the same.
class ViewRenderer {
public:
    /// Draw the region (x, y, w, h) of the frame, in image pixels, into `out`: outWidth x outHeight pixels as 0xffRRGGBB
    /// words (QImage::Format_RGB32), rows `outStride` words apart. The region should lie inside the frame.
    void render(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer, const Levels& lv, double x, double y,
                double w, double h, uint32_t* out, int outWidth, int outHeight, std::ptrdiff_t outStride);

private:
    void buildLut(int bitDepth, const Levels& lv);
    std::array<std::vector<uint8_t>, 3> lut_;   ///< per channel: sample value (8- or 16-bit) to display value
    Levels lutLevels_;
    int lutBits_ = 0;
    std::vector<int> cols_;   ///< per output column, the frame column its centre falls in
};

}  // namespace slopcap::preview
