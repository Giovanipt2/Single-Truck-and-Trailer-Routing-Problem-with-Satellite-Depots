/**
 * @file giant_tour.cpp
 * @brief Implementation of Concat and Mutate.
 */
#include "giant_tour.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace sttrpsd {

std::vector<int> concat(const Instance& instance, const Solution& solution) {
    std::vector<int> tour;
    tour.reserve(static_cast<size_t>(instance.num_customers()));
    for (int satellite : solution.main_tour) {
        for (const Trip& trip : solution.trips) {
            if (trip.satellite != satellite) continue;
            tour.insert(tour.end(), trip.customers.begin(), trip.customers.end());
        }
    }
    assert(static_cast<int>(tour.size()) == instance.num_customers());
    return tour;
}

void mutate(std::vector<int>& tour, int b, Rng& rng) {
    const int n = static_cast<int>(tour.size());
    if (n < 2) return;
    const int exchanges = std::min(b, n / 2);
    for (int k = 0; k < exchanges; ++k) {
        const auto i = static_cast<size_t>(rng.uniform_below(static_cast<std::uint64_t>(n)));
        // j is uniform among the n-1 positions other than i.
        auto j = static_cast<size_t>(rng.uniform_below(static_cast<std::uint64_t>(n - 1)));
        if (j >= i) ++j;
        std::swap(tour[i], tour[j]);
    }
}

}  // namespace sttrpsd
