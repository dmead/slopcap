// slopcap-binofuse: the live stack and the two-camera fusion (src/analysis/livestack, fusion) on two recordings, as
// fast as the frames can be read, with the stages timed. For measuring the result against something known (a simulated
// pair with its ground truth) and for trying settings without a telescope.
//   slopcap-binofuse --colour OSC.ser [--detail MONO.ser] --out PREFIX [--seconds S] [--window W] [--wb R,G,B]
//                    [--sharpen g0,g1,g2,g3,g4] [--strength X] [--share s0,s1,s2,s3,s4] [--full-strength FRAMES]
// Each stack is sharpened to suit its own blur, measured at the limb; --sharpen gives fixed gains instead.
// Writes 16-bit PNMs (the cameras' 8-bit scale times 256): PREFIX-fused.ppm, PREFIX-colour-alone.ppm (the colour
// camera through the same sharpening), PREFIX-colour-stack.ppm (in the detail camera's frame, as stacked),
// PREFIX-colour-own.ppm (in its own frame) and PREFIX-detail-stack.pgm.
//   slopcap-binofuse --register DETAIL.pgm --with COLOUR.ppm     only line up two stacks written earlier
#include "analysis/fusion.hpp"
#include "analysis/livestack.hpp"
#include "io/ser.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace slopcap;

namespace {

Bayer bayerOf(ser::ColorId id) {
    switch (id) {
        case ser::ColorId::BayerRGGB: return Bayer::RGGB;
        case ser::ColorId::BayerGRBG: return Bayer::GRBG;
        case ser::ColorId::BayerGBRG: return Bayer::GBRG;
        case ser::ColorId::BayerBGGR: return Bayer::BGGR;
        default: return Bayer::None;
    }
}

std::vector<float> numbers(const std::string& s) {
    std::vector<float> v;
    std::stringstream in(s);
    for (std::string part; std::getline(in, part, ',');) v.push_back(std::stof(part));
    return v;
}

void writePnm(const std::string& path, const analysis::Planes& img) {
    std::ofstream out(path, std::ios::binary);
    out << (img.channels == 1 ? "P5" : "P6") << "\n" << img.width << " " << img.height << "\n65535\n";
    std::vector<unsigned char> row(static_cast<std::size_t>(img.width) * img.channels * 2);
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x)
            for (int c = 0; c < img.channels; ++c) {
                const float f = img.plane(c)[static_cast<std::size_t>(y) * img.width + x] * 256.f;
                const unsigned v = static_cast<unsigned>(std::clamp(f + 0.5f, 0.f, 65535.f));
                const std::size_t i = (static_cast<std::size_t>(x) * img.channels + c) * 2;
                row[i] = static_cast<unsigned char>(v >> 8), row[i + 1] = static_cast<unsigned char>(v & 0xff);   // big-endian
            }
        out.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row.size()));
    }
}

analysis::Planes readPnm(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::string magic;
    int w = 0, h = 0, top = 0;
    in >> magic >> w >> h >> top;
    in.get();
    if (!in || (magic != "P5" && magic != "P6") || top != 65535) throw std::runtime_error(path + ": not a 16-bit PGM or PPM");
    analysis::Planes img(w, h, magic == "P5" ? 1 : 3);
    std::vector<unsigned char> row(static_cast<std::size_t>(w) * img.channels * 2);
    for (int y = 0; y < h; ++y) {
        in.read(reinterpret_cast<char*>(row.data()), static_cast<std::streamsize>(row.size()));
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < img.channels; ++c) {
                const std::size_t i = (static_cast<std::size_t>(x) * img.channels + c) * 2;
                img.plane(c)[static_cast<std::size_t>(y) * w + x] = static_cast<float>((row[i] << 8) | row[i + 1]) / 256.f;
            }
    }
    return img;
}

/// Every frame of a recording (up to `seconds`) through a LiveStack; the stack's stats.
analysis::LiveStack::Stats stackFile(const std::string& path, double seconds, analysis::LiveStack& stack, const char* name) {
    ser::Reader r(path);
    const auto& h = r.header();
    const Bayer bayer = bayerOf(h.colorId);
    const auto& ts = r.timestamps();
    std::vector<std::byte> buf(h.frameBytes());
    const auto t0 = std::chrono::steady_clock::now();
    int64_t used = 0;
    for (int64_t i = 0; i < r.frameCount(); ++i) {
        const double t = ts ? static_cast<double>((*ts)[static_cast<std::size_t>(i)] - (*ts)[0]) / ser::kTicksPerSecond : static_cast<double>(i) / 100.0;
        if (seconds > 0 && t >= seconds) break;
        r.readFrame(i, buf);
        stack.add(buf, h.width, h.height, h.bitDepth > 8 ? 16 : 8, bayer, t);
        ++used;
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const auto s = stack.stats();
    std::printf("%s: %dx%d %s, stacked %dx%d, %lld frames in %.1f s (%.1f ms each with reading, %.2f ms stacking), %llu rejected, "
                "%.0f behind the centre, local shifts %.2f px rms\n",
                name, h.width, h.height, bayerName(bayer), s.width, s.height, static_cast<long long>(used), wall, 1000 * wall / std::max<int64_t>(used, 1),
                s.msPerFrame, static_cast<unsigned long long>(s.rejected), s.frames, s.localShift);
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    std::map<std::string, std::string> arg;
    for (int i = 1; i + 1 < argc; i += 2) arg[argv[i]] = argv[i + 1];
    if (arg.count("--register") && arg.count("--with")) {
        try {
            const auto t0 = std::chrono::steady_clock::now();
            const auto sim = analysis::registerImages(readPnm(arg["--register"]), readPnm(arg["--with"]));
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (!sim) {
                std::fprintf(stderr, "the two stacks could not be registered\n");
                return 1;
            }
            std::printf("registration: scale %.5f, rotation %.4f deg, shift %.2f, %.2f px (%.0f ms)\n", sim->scale(), sim->rotationDegrees(),
                        sim->tx, sim->ty, ms);
            return 0;
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s\n", e.what());
            return 1;
        }
    }
    if (!arg.count("--colour") || !arg.count("--out")) {
        std::fprintf(stderr, "usage: slopcap-binofuse --colour OSC.ser [--detail MONO.ser] --out PREFIX [--seconds S] [--window W] [--wb R,G,B] [--crop 0]\n"
                             "                        [--sharpen g0,..,g4] [--strength X] [--share s0,..,s4] [--gate 0] [--full-strength FRAMES]\n");
        return 2;
    }
    try {
        const double seconds = arg.count("--seconds") ? std::stod(arg["--seconds"]) : 0;
        analysis::LiveStackOptions opt;
        opt.windowSeconds = arg.count("--window") ? std::stod(arg["--window"]) : 3600;   // by default, everything read
        if (arg.count("--window")) opt.slices = 10;
        else opt.slices = 1;
        if (arg.count("--crop")) opt.cropToPlanet = arg["--crop"] != "0";   // 0: the whole frame, however small the planet in it
        analysis::FusionSettings fs;
        auto take = [&](const char* key, auto& into) {
            if (!arg.count(key)) return;
            const auto v = numbers(arg[key]);
            for (std::size_t i = 0; i < std::min(v.size(), into.size()); ++i) into[i] = v[i];
        };
        take("--wb", fs.whiteBalance);
        take("--sharpen", fs.sharpen);
        fs.adaptive = !arg.count("--sharpen");
        if (arg.count("--strength")) fs.strength = std::stof(arg["--strength"]);
        take("--share", fs.detail);
        if (arg.count("--gate")) fs.gate = arg["--gate"] != "0";   // 0: the shares whatever the two blurs
        if (arg.count("--full-strength")) fs.fullStrengthFrames = std::stod(arg["--full-strength"]);
        const std::string out = arg["--out"];

        analysis::LiveStack colourStack(opt), detailStack(opt);
        const auto cs = stackFile(arg["--colour"], seconds, colourStack, "colour");
        analysis::Planes colour = colourStack.image(), detail;
        double frames = cs.frames;
        if (arg.count("--detail")) {
            const auto ds = stackFile(arg["--detail"], seconds, detailStack, "detail");
            detail = detailStack.image();
            frames = std::min(frames, ds.frames);
            const auto t0 = std::chrono::steady_clock::now();
            const auto sim = analysis::registerImages(detail, colour);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (!sim) {
                std::fprintf(stderr, "the two stacks could not be registered\n");
                return 1;
            }
            std::printf("registration: scale %.5f, rotation %.4f deg, shift %.2f, %.2f px (%.0f ms)\n", sim->scale(), sim->rotationDegrees(),
                        sim->tx, sim->ty, ms);
            writePnm(out + "-colour-own.ppm", colour);
            colour = analysis::resample(colour, *sim, detail.width, detail.height);
            writePnm(out + "-detail-stack.pgm", detail);
        }
        writePnm(out + "-colour-stack.ppm", colour);
        {
            const double colourWidth = analysis::limbWidth(colour), detailWidth = detail.empty() ? 0.0 : analysis::limbWidth(detail);
            const auto plan = analysis::fusionLayers(fs.adaptive ? colourWidth : 0.0, fs.adaptive ? detailWidth : 0.0, !detail.empty(), fs);
            auto list = [](const std::vector<float>& v) {
                std::string s;
                char one[16];
                for (const float x : v) std::snprintf(one, sizeof one, s.empty() ? "%.2f" : " %.2f", x), s += one;
                return s;
            };
            std::printf("colour: limb %.2f px wide, gains %s\n", colourWidth, list(plan.colourGains).c_str());
            if (!detail.empty()) {
                std::printf("detail: limb %.2f px wide, gains %s\n", detailWidth, list(plan.detailGains).c_str());
                std::printf("detail shares %s\n", list(plan.detailShare).c_str());
            }
        }
        const auto t0 = std::chrono::steady_clock::now();
        const analysis::Planes fused = analysis::fuse(colour, detail, fs, frames);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("fusion: %.0f ms\n", ms);
        writePnm(out + "-fused.ppm", fused);
        writePnm(out + "-colour-alone.ppm", analysis::fuse(colour, {}, fs, frames));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    return 0;
}
