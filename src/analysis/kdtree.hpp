// A k-d tree that is built once and then asked which of its points lie within a distance of a place: for the plate
// solver (analysis/platesolve.hpp), over the stars' directions (3 dimensions: unit vectors) and over the quads' codes
// (4). Balanced: each node splits its points in half at the median of the dimension they spread along most, so every
// leaf is at the same depth and holds at most kLeaf points, and nothing but the split values need be kept.
//
// build() reorders the points into the tree's order and says where each came from, so that whatever is kept beside
// the points (a star's brightness, a quad's stars) can be put in the same order; from then on a point is known by its
// place in the tree. The tree is plain arrays, so it is saved and read back as they are (analysis/solve_index.hpp).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <thread>
#include <vector>

namespace slopcap::analysis {

template <int D>
class KdTree {
public:
    static constexpr int kDims = D;
    static constexpr std::size_t kLeaf = 8;

    /// Builds the tree over `points` (point after point, D floats each). Returns, for each place in the tree's order,
    /// the index in `points` of the point now there.
    std::vector<std::uint32_t> build(std::span<const float> points) {
        n_ = points.size() / D;
        depth_ = 0;
        while ((n_ >> depth_) > kLeaf) ++depth_;
        split_.assign((std::size_t{1} << depth_) - 1, 0.0f);
        dim_.assign(split_.size(), 0);
        std::vector<std::uint32_t> order(n_);
        std::iota(order.begin(), order.end(), 0u);
        node(0, 0, n_, 0, order, points);
        pts_.resize(n_ * D);
        for (std::size_t i = 0; i < n_; ++i)
            std::copy_n(&points[std::size_t{order[i]} * D], D, &pts_[i * D]);
        return order;
    }

    /// Calls f(i) for each point within `radius` of q (D floats), i its place in the tree's order.
    template <class F>
    void within(const float* q, float radius, F&& f) const {
        if (n_ > 0) visit(0, 0, n_, 0, q, radius, radius * radius, f);
    }

    std::size_t size() const { return n_; }
    const float* point(std::size_t i) const { return &pts_[i * D]; }

    // What a saved tree is: the points in the tree's order, and each node's split (analysis/solve_index.cpp).
    std::vector<float>& points() { return pts_; }
    std::vector<float>& splits() { return split_; }
    std::vector<std::uint8_t>& splitDims() { return dim_; }
    const std::vector<float>& points() const { return pts_; }
    const std::vector<float>& splits() const { return split_; }
    const std::vector<std::uint8_t>& splitDims() const { return dim_; }
    /// After the arrays have been filled from a saved tree: the rest follows from how many points there are.
    bool adopt() {
        n_ = pts_.size() / D;
        depth_ = 0;
        while ((n_ >> depth_) > kLeaf) ++depth_;
        return split_.size() == (std::size_t{1} << depth_) - 1 && dim_.size() == split_.size();
    }

private:
    void node(std::size_t at, std::size_t lo, std::size_t hi, int level, std::vector<std::uint32_t>& order,
              std::span<const float> p) {
        if (level == depth_) return;
        float mn[D], mx[D];
        std::fill_n(mn, D, 3.4e38f);
        std::fill_n(mx, D, -3.4e38f);
        for (std::size_t i = lo; i < hi; ++i)
            for (int d = 0; d < D; ++d) {
                const float v = p[std::size_t{order[i]} * D + d];
                mn[d] = std::min(mn[d], v), mx[d] = std::max(mx[d], v);
            }
        int d = 0;
        for (int k = 1; k < D; ++k)
            if (mx[k] - mn[k] > mx[d] - mn[d]) d = k;
        const std::size_t mid = lo + (hi - lo) / 2;
        std::nth_element(order.begin() + static_cast<std::ptrdiff_t>(lo), order.begin() + static_cast<std::ptrdiff_t>(mid),
                         order.begin() + static_cast<std::ptrdiff_t>(hi),
                         [&](std::uint32_t a, std::uint32_t b) { return p[std::size_t{a} * D + d] < p[std::size_t{b} * D + d]; });
        split_[at] = p[std::size_t{order[mid]} * D + d];
        dim_[at] = static_cast<std::uint8_t>(d);
        // the top few levels on threads of their own: a few million points take a second on one
        if (level < 3 && hi - lo > 200'000) {
            std::thread left([&] { node(2 * at + 1, lo, mid, level + 1, order, p); });
            node(2 * at + 2, mid, hi, level + 1, order, p);
            left.join();
        } else {
            node(2 * at + 1, lo, mid, level + 1, order, p);
            node(2 * at + 2, mid, hi, level + 1, order, p);
        }
    }

    template <class F>
    void visit(std::size_t at, std::size_t lo, std::size_t hi, int level, const float* q, float r, float r2, F& f) const {
        if (level == depth_) {
            for (std::size_t i = lo; i < hi; ++i) {
                const float* p = &pts_[i * D];
                float d2 = 0;
                for (int d = 0; d < D; ++d) d2 += (p[d] - q[d]) * (p[d] - q[d]);
                if (d2 <= r2) f(i);
            }
            return;
        }
        const std::size_t mid = lo + (hi - lo) / 2;
        const float diff = q[dim_[at]] - split_[at];
        if (diff <= r) visit(2 * at + 1, lo, mid, level + 1, q, r, r2, f);   // the left half: at or below the split
        if (diff >= -r) visit(2 * at + 2, mid, hi, level + 1, q, r, r2, f);  // the right: at or above it
    }

    std::vector<float> pts_, split_;
    std::vector<std::uint8_t> dim_;
    std::size_t n_ = 0;
    int depth_ = 0;
};

}  // namespace slopcap::analysis
