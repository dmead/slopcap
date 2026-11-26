// Rows of an image split over a few threads that are started once and kept, for work done per frame.
//
// Not new threads per frame: on Windows, NVIDIA's OpenGL driver (616.56 here, 2026-11-25) keeps something for every
// thread a process starts while it renders, and never gives it back. The live stack started up to six threads a frame,
// a few hundred a second, and SlopCap grew by 0.4-1 GB a minute, 50 GB within hours; a test program that only clears
// and swaps a GL window while starting threads grows the same way, one that does either alone doesn't.
#pragma once

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace slopcap {

class BandPool {
public:
    /// `threads` in all, the caller's included: threads - 1 are started here.
    explicit BandPool(int threads) {
        const int extra = std::max(threads, 1) - 1;
        workers_.reserve(static_cast<std::size_t>(extra));
        for (int i = 0; i < extra; ++i) workers_.emplace_back([this, i] { work(i); });
        started().fetch_add(static_cast<uint64_t>(extra), std::memory_order_relaxed);
    }
    ~BandPool() {
        {
            const std::lock_guard lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        for (auto& t : workers_) t.join();
    }
    BandPool(const BandPool&) = delete;
    BandPool& operator=(const BandPool&) = delete;

    int threads() const { return static_cast<int>(workers_.size()) + 1; }

    /// f(first, last) over the rows [0, rows) in bands, one per thread (fewer for fewer rows), the last band on the
    /// calling thread; returns when all are done. One caller at a time.
    void run(int rows, const std::function<void(int, int)>& f) {
        const int bands = std::clamp(threads(), 1, std::max(1, rows));
        if (bands == 1) {
            f(0, rows);
            return;
        }
        {
            const std::lock_guard lock(mutex_);
            job_ = &f, rows_ = rows, bands_ = bands, pending_ = bands - 1;
            ++generation_;
        }
        wake_.notify_all();
        f(rows * (bands - 1) / bands, rows);
        std::unique_lock lock(mutex_);
        done_.wait(lock, [this] { return pending_ == 0; });
        job_ = nullptr;
    }

    /// Worker threads every BandPool has started, process-wide (tests: they must not grow with the frames).
    static std::atomic<uint64_t>& started() {
        static std::atomic<uint64_t> n{0};
        return n;
    }

private:
    void work(int index) {
        uint64_t seen = 0;
        for (;;) {
            const std::function<void(int, int)>* f = nullptr;
            int rows = 0, bands = 0;
            {
                std::unique_lock lock(mutex_);
                wake_.wait(lock, [&] { return stop_ || generation_ != seen; });
                if (stop_) return;
                seen = generation_;
                if (index >= bands_ - 1) continue;   // fewer bands than threads this time
                f = job_, rows = rows_, bands = bands_;
            }
            (*f)(rows * index / bands, rows * (index + 1) / bands);
            bool last = false;
            {
                const std::lock_guard lock(mutex_);
                last = --pending_ == 0;
            }
            if (last) done_.notify_one();
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_, done_;
    const std::function<void(int, int)>* job_ = nullptr;
    int rows_ = 0, bands_ = 0, pending_ = 0;
    uint64_t generation_ = 0;
    bool stop_ = false;
    std::vector<std::thread> workers_;   // last: they use everything above
};

}  // namespace slopcap
