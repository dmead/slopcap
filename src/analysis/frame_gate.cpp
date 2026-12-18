#include "analysis/frame_gate.hpp"

#include "util/simd.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <stdexcept>

namespace slopcap::analysis {

std::string FrameGateOptions::describe() const {
    return std::format("keep {:g} % of each {:g} s", std::round(keep * 1000) / 10, windowSeconds);
}

std::optional<FrameGateOptions> parseFrameGate(const std::string& spec) {
    std::string s;
    for (char c : spec)
        if (c != ' ') s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (s == "off" || s == "0" || s == "none" || s == "no") return std::nullopt;
    FrameGateOptions o;
    const auto slash = s.find('/');
    const std::string keep = s.substr(0, slash), window = slash == std::string::npos ? "" : s.substr(slash + 1);
    const auto number = [&spec](const std::string& t) {
        std::size_t used = 0;
        double v = 0;
        try {
            v = std::stod(t, &used);
        } catch (const std::exception&) {
            used = 0;
        }
        if (t.empty() || used != t.size()) throw std::invalid_argument("FrameGate wants KEEP%/SECONDS (25/5), KEEP% (25) or off, not '" + spec + "'");
        return v;
    };
    const double k = number(keep.ends_with('%') ? keep.substr(0, keep.size() - 1) : keep);
    if (!(k >= 1 && k <= 100)) throw std::invalid_argument("FrameGate keeps 1 to 100 % of the frames");
    o.keep = k / 100;
    if (!window.empty()) {
        const double w = number(window.ends_with('s') ? window.substr(0, window.size() - 1) : window);
        if (!(w >= 0.5 && w <= 60)) throw std::invalid_argument("FrameGate's window is 0.5 to 60 seconds");
        o.windowSeconds = w;
    }
    return o;
}

namespace {

/// The frame binned 2x2 (each cell's four samples summed), as floats.
std::vector<float> bin2(std::span<const std::byte> pixels, int width, int height, int bitDepth, int& bw, int& bh) {
    bw = width / 2, bh = height / 2;
    std::vector<float> out(static_cast<std::size_t>(bw) * static_cast<std::size_t>(bh));
    if (bitDepth > 8) {
        const auto* p = reinterpret_cast<const unsigned char*>(pixels.data());
        const auto at = [&](int x, int y) {
            const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 2;
            return static_cast<float>(p[i] | (p[i + 1] << 8));
        };
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x)
                out[static_cast<std::size_t>(y) * static_cast<std::size_t>(bw) + static_cast<std::size_t>(x)] =
                    at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1);
    } else {
        const auto* p = reinterpret_cast<const unsigned char*>(pixels.data());
        for (int y = 0; y < bh; ++y) {
            const unsigned char* r0 = p + static_cast<std::size_t>(2 * y) * static_cast<std::size_t>(width);
            const unsigned char* r1 = r0 + width;
            float* o = out.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(bw);
            for (int x = 0; x < bw; ++x)
                o[x] = static_cast<float>(r0[2 * x] + r0[2 * x + 1] + r1[2 * x] + r1[2 * x + 1]);
        }
    }
    return out;
}

}  // namespace

double frameSharpness(std::span<const std::byte> pixels, int width, int height, int bitDepth) {
    const std::size_t need = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * (bitDepth > 8 ? 2u : 1u);
    if (width < 8 || height < 8 || pixels.size() < need) return 0;
    int w = 0, h = 0;
    const std::vector<float> b = bin2(pixels, width, height, bitDepth, w, h);
    // the sky level: the 5th percentile of a sparse sample (the Moon or a planet never covers 95 % of every frame)
    std::vector<float> sample;
    sample.reserve(b.size() / 49 + 1);
    for (int y = 0; y < h; y += 7)
        for (int x = 0; x < w; x += 7) sample.push_back(b[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)]);
    const auto nth = sample.begin() + static_cast<std::ptrdiff_t>(sample.size() / 20);
    std::nth_element(sample.begin(), nth, sample.end());
    const float bg = *nth;
    double s2 = 0, lap = 0;
    for (int y = 0; y < h; ++y) {
        const float* r = b.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
        float rs = 0;
        SLOPCAP_SIMD_SUM(rs)
        for (int x = 0; x < w; ++x) {
            const float s = r[x] - bg;
            rs += s * s;
        }
        s2 += rs;
    }
    for (int y = 1; y + 1 < h; ++y) {
        const float* up = b.data() + static_cast<std::size_t>(y - 1) * static_cast<std::size_t>(w);
        const float* r = up + w;
        const float* dn = r + w;
        float rl = 0;
        SLOPCAP_SIMD_SUM(rl)
        for (int x = 1; x < w - 1; ++x) {
            const float l = r[x - 1] + r[x + 1] + up[x] + dn[x] - 4.0f * r[x];
            rl += l * l;
        }
        lap += rl;
    }
    return s2 > 0 ? lap / s2 : 0;
}

FrameGate::FrameGate(FrameGateOptions options) : opt_(options) {
    opt_.keep = std::clamp(opt_.keep, 0.0, 1.0);
    opt_.windowSeconds = std::max(0.0, opt_.windowSeconds);
    opt_.warmUp = std::max(0, opt_.warmUp);
}

bool FrameGate::admit(double score, std::chrono::system_clock::time_point t) {
    // forget what has left the window
    const auto horizon = t - std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::duration<double>(opt_.windowSeconds));
    while (!window_.empty() && window_.front().first < horizon) {
        const auto it = std::lower_bound(sorted_.begin(), sorted_.end(), window_.front().second);
        if (it != sorted_.end()) sorted_.erase(it);
        window_.pop_front();
    }
    bool keep = true;
    if (opt_.keep < 1 && sorted_.size() >= static_cast<std::size_t>(std::max(1, opt_.warmUp))) {
        // the (1 - keep) quantile of the window, as the simulation that set it took it (lower of the two neighbours)
        const auto at = static_cast<std::size_t>(std::floor((1 - opt_.keep) * static_cast<double>(sorted_.size() - 1)));
        keep = score >= sorted_[at];
    }
    window_.emplace_back(t, score);
    sorted_.insert(std::upper_bound(sorted_.begin(), sorted_.end(), score), score);
    (keep ? kept_ : gated_)++;
    return keep;
}

}  // namespace slopcap::analysis
