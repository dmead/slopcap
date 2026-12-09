#include "app/plate_solver.hpp"

#include "analysis/star_detect.hpp"
#include "app/solve_catalogue.hpp"
#include "preview/latest_frame.hpp"

#include <QCoreApplication>
#include <QPointer>

#include <thread>

namespace slopcap::app {

PlateSolver::PlateSolver(QObject* parent) : QObject(parent) {
    static const int registered = qRegisterMetaType<PlateSolver::Result>();
    (void)registered;
    poll_.setInterval(50);
    connect(&poll_, &QTimer::timeout, this, &PlateSolver::poll);
}

PlateSolver::~PlateSolver() {
    if (cancel_) *cancel_ = true;
}

void PlateSolver::start(const Job& job) {
    if (busy_) return;
    busy_ = true;
    job_ = job;
    cancel_ = std::make_shared<std::atomic<bool>>(false);
    if (!job.frames) {
        fail("the camera isn't connected");
        return;
    }
    auto& stars = SolveCatalogue::tycho2();
    auto& gaia = GaiaTiles::tiles();
    auto waitForFrame = [this] {
        job_.frames->take();   // a frame from before now, if one is waiting: not that one
        waited_ = 0;
        emit progress("Waiting for a frame…");
        poll_.start();
    };
    if (!stars.index() && !stars.downloaded() && gaia.files().isEmpty()) {
        fail("there are no plate-solving stars: download them in Options → Catalogues");
        return;
    }
    // the indexes not made yet, made first (Tycho-2's: a second or two; the narrow-field files': a few tenths each)
    auto pending = [] {
        const auto& s = SolveCatalogue::tycho2();
        const auto& g = GaiaTiles::tiles();
        return (s.downloaded() && !s.index() && s.busy()) || (!g.ready() && g.busy());
    };
    if (stars.downloaded() && !stars.index()) stars.prepare();
    if (!gaia.ready()) gaia.prepare();
    if (!pending()) {
        if (solveIndexes().empty()) fail(stars.state().isEmpty() ? QString("the plate-solving stars can't be used") : stars.state());
        else waitForFrame();
        return;
    }
    emit progress("Making the index…");
    auto check = [this, waitForFrame, pending] {
        if (pending()) return;
        disconnect(waitingForIndex_);
        disconnect(waitingForTiles_);
        if (!cancel_ || *cancel_) fail("stopped");
        else if (solveIndexes().empty()) fail(SolveCatalogue::tycho2().state());
        else waitForFrame();
    };
    waitingForIndex_ = connect(&stars, &SolveCatalogue::changed, this, check);
    waitingForTiles_ = connect(&gaia, &GaiaTiles::changed, this, check);
}

void PlateSolver::cancel() {
    if (!busy_) return;
    if (cancel_) *cancel_ = true;
    if (poll_.isActive()) fail("stopped");
}

void PlateSolver::poll() {
    if (cancel_ && *cancel_) {
        fail("stopped");
        return;
    }
    const LatestFrame::Frame* f = job_.frames->take();
    if (!f) {
        waited_ += poll_.interval();
        if (waited_ > job_.frameWaitMs) fail(QString("no frame from the camera in %1 s").arg(job_.frameWaitMs / 1000));
        return;
    }
    poll_.stop();
    pixels_.assign(f->pixels.begin(), f->pixels.begin() + static_cast<std::ptrdiff_t>(std::min(f->info.bytes, f->pixels.size())));
    info_ = f->info;
    run();
}

void PlateSolver::run() {
    emit progress("Solving…");
    const auto held = solveIndexes();   // (held while the solve runs)
    QPointer<PlateSolver> self(this);
    std::thread([self, held, job = job_, pixels = std::move(pixels_), info = info_, cancel = cancel_] {
        Result r;
        r.width = info.roi.width, r.height = info.roi.height;
        const auto t0 = std::chrono::steady_clock::now();
        const analysis::Picture pic = analysis::pictureOf(pixels, info.roi.width, info.roi.height, info.bitDepth, job.bayer != Bayer::None);
        const auto found = analysis::findStars(pic);
        std::vector<const analysis::SolveIndex*> indexes;
        for (const auto& ix : held) indexes.push_back(ix.get());
        r.starsFound = static_cast<int>(found.stars.size());
        r.findSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        analysis::SolveRequest req;
        req.width = info.roi.width, req.height = info.roi.height;
        req.near = job.near;
        req.nearRadiusDeg = job.nearRadiusDeg;
        r.bin = std::max(1, info.roi.bin);
        req.scaleLow = job.scaleLow * r.bin, req.scaleHigh = job.scaleHigh * r.bin;
        req.limit = job.limit;
        req.cancel = cancel.get();
        r.solution = analysis::solve(indexes, found.stars, req);
        const bool hinted = req.near || req.scaleLow > 0;
        if (!r.solution.solved && hinted && !*cancel && found.stars.size() >= 4) {
            // the hints may be wrong (a mount not aligned yet, another focal length): with none
            const auto spent = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::duration<double>(r.solution.seconds));
            req.near.reset();
            req.scaleLow = req.scaleHigh = 0;
            req.limit = std::max(std::chrono::milliseconds(2000), job.limit - spent);
            const double before = r.solution.seconds;
            r.solution = analysis::solve(indexes, found.stars, req);
            r.solution.seconds += before;
            r.blind = true;
        }
        QMetaObject::invokeMethod(qApp, [self, r] {
            if (!self) return;
            self->busy_ = false;
            emit self->finished(r);
        }, Qt::QueuedConnection);
    }).detach();
}

void PlateSolver::fail(const QString& why) {
    poll_.stop();
    if (waitingForIndex_) disconnect(waitingForIndex_);
    if (waitingForTiles_) disconnect(waitingForTiles_);
    busy_ = false;
    Result r;
    r.solution.why = why.toStdString();
    emit finished(r);
}

}  // namespace slopcap::app
