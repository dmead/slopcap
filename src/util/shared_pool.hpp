// Threads kept for the whole program for work split into bands (util/band_pool.hpp says why they are kept rather
// than started each time): finding stars in a guide frame, trying a plate solve's quads. One caller at a time has them;
// another meanwhile does its work on its own thread, which is slower but never waits.
#pragma once

#include "util/band_pool.hpp"

#include <algorithm>
#include <functional>
#include <mutex>
#include <thread>

namespace slopcap {

/// f(first, last) over [0, count) in bands, on the shared threads when they are free.
inline void sharedBands(int count, const std::function<void(int, int)>& f) {
    struct Pool {
        std::mutex busy;
        BandPool pool{std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 8)};
    };
    static Pool* p = new Pool;   // never destroyed: a static's destructor may still use it at the end
    std::unique_lock lock(p->busy, std::try_to_lock);
    if (!lock || count < 2) {
        f(0, count);
        return;
    }
    p->pool.run(count, f);
}

}  // namespace slopcap
