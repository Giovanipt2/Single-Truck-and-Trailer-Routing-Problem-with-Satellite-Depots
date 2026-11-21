/**
 * @file split.cpp
 * @brief Implementation of the Split dynamic programme (see split.hpp).
 */
#include "split.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <limits>

namespace sttrpsd {
namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

}  // namespace

std::vector<int> all_satellites(const Instance& instance) {
    std::vector<int> satellites;
    for (int k = 0; k < instance.num_satellites(); ++k) satellites.push_back(instance.satellite(k));
    return satellites;
}

SplitResult split_giant_tour(const Instance& instance, const std::vector<int>& tour,
                             const std::vector<int>& allowed) {
    assert(!allowed.empty());
    const int n = static_cast<int>(tour.size());
    const int p = static_cast<int>(allowed.size());
    const double limit = instance.truck_capacity() + capacity_tolerance(instance.truck_capacity());
    const auto d = [&](int a, int b) { return instance.distance(a, b); };
    const auto at = [n](int l, int j) { return static_cast<size_t>(l) * static_cast<size_t>(n + 1) +
                                               static_cast<size_t>(j); };

    // F[l][j]: best model cost of serving tour[0..j-1] with the last trip at allowed[l].
    // Back pointers: where the last trip starts (start) and the previous satellite (prev, -1 = depot).
    std::vector<double> F(static_cast<size_t>(p) * static_cast<size_t>(n + 1), kInfinity);
    std::vector<int> start(F.size(), -1);
    std::vector<int> prev(F.size(), -1);
    std::vector<double> arrive(static_cast<size_t>(p));  // A[l][i] for the current i
    std::vector<int> arrive_from(static_cast<size_t>(p));

    for (int i = 0; i < n; ++i) {
        // A[l][i]: cheapest way to stand at satellite l after serving the first i customers.
        for (int l = 0; l < p; ++l) {
            double best = kInfinity;
            int best_k = -1;
            if (i == 0) {
                best = d(Instance::depot(), allowed[static_cast<size_t>(l)]);
            } else {
                for (int k = 0; k < p; ++k) {
                    const double f = F[at(k, i)];
                    if (f == kInfinity) continue;
                    const double cost = f + d(allowed[static_cast<size_t>(k)], allowed[static_cast<size_t>(l)]);
                    if (cost < best) {  // strict: ties keep the smallest k (deterministic)
                        best = cost;
                        best_k = k;
                    }
                }
            }
            arrive[static_cast<size_t>(l)] = best;
            arrive_from[static_cast<size_t>(l)] = best_k;
        }
        // Every trip tour[i..j-1] that fits in the truck, from every allowed satellite.
        const int first = tour[static_cast<size_t>(i)];
        double load = 0.0;
        double path = 0.0;  // d(t_{i+1}, t_{i+2}) + ... + d(t_{j-1}, t_j)
        for (int j = i + 1; j <= n; ++j) {
            const int last = tour[static_cast<size_t>(j - 1)];
            load += instance.demand(last);
            if (load > limit) break;  // longer trips do not fit either
            if (j > i + 1) path += d(tour[static_cast<size_t>(j - 2)], last);
            for (int l = 0; l < p; ++l) {
                const double a = arrive[static_cast<size_t>(l)];
                if (a == kInfinity) continue;
                const int s = allowed[static_cast<size_t>(l)];
                const double cost = a + d(s, first) + path + d(last, s);
                if (cost < F[at(l, j)]) {
                    F[at(l, j)] = cost;
                    start[at(l, j)] = i;
                    prev[at(l, j)] = arrive_from[static_cast<size_t>(l)];
                }
            }
        }
    }

    // Close the chain at the depot and backtrack the optimal trips.
    SplitResult result;
    result.model_cost = kInfinity;
    int last_l = -1;
    for (int l = 0; l < p; ++l) {
        const double cost = F[at(l, n)] + d(allowed[static_cast<size_t>(l)], Instance::depot());
        if (cost < result.model_cost) {
            result.model_cost = cost;
            last_l = l;
        }
    }
    assert(last_l >= 0);  // a one-customer trip always fits, so state [l, n] is reachable
    for (int l = last_l, j = n; j > 0;) {
        const int i = start[at(l, j)];
        Trip trip;
        trip.satellite = allowed[static_cast<size_t>(l)];
        trip.customers.assign(tour.begin() + i, tour.begin() + j);
        result.trips.push_back(trip);
        const int k = prev[at(l, j)];
        j = i;
        l = k;
    }
    std::reverse(result.trips.begin(), result.trips.end());
    return result;
}

Solution solution_from_split(const SplitResult& result, MainTourCache& cache) {
    Solution solution;
    solution.trips = result.trips;
    std::vector<int> open;
    for (const Trip& trip : solution.trips) open.push_back(trip.satellite);
    std::sort(open.begin(), open.end());
    open.erase(std::unique(open.begin(), open.end()), open.end());
    solution.main_tour = cache.get(open).order;  // weak splittings disappear here
    return solution;
}

}  // namespace sttrpsd
