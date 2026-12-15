/**
 * @file main_tour.cpp
 * @brief Main-tour heuristic (nearest neighbour + 2-opt / or-opt) and its cache.
 *
 * Positions refer to the closed route r = [depot, s1, ..., sk, depot]:
 * r[0] = r[k+1] = depot and r[i] = order[i-1] for 1 <= i <= k.
 */
#include "main_tour.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>

#include "greedy.hpp"
#include "solution.hpp"

namespace sttrpsd {
namespace {

/** @brief Node at position @p i of the closed route [depot, order..., depot]. */
int route_node(const std::vector<int>& order, int i) {
    const int k = static_cast<int>(order.size());
    return (i == 0 || i == k + 1) ? Instance::depot() : order[static_cast<size_t>(i - 1)];
}

/**
 * @brief One improving step: the best 2-opt or or-opt move, applied if it improves.
 * @return true if a move was applied.
 */
bool improve_once(const Instance& instance, std::vector<int>& order, double eps) {
    const int k = static_cast<int>(order.size());
    const auto d = [&](int a, int b) { return instance.distance(a, b); };
    const auto r = [&](int i) { return route_node(order, i); };

    // 2-opt: reverse r[i..j]. Removed arcs (r[i-1],r[i]) and (r[j],r[j+1]);
    // added arcs (r[i-1],r[j]) and (r[i],r[j+1]). Inner arcs keep their length.
    double best_two_opt = 0.0;
    int best_i = -1, best_j = -1;
    for (int i = 1; i < k; ++i) {
        for (int j = i + 1; j <= k; ++j) {
            if (i == 1 && j == k) continue;  // reversing the whole tour changes nothing
            const double delta = d(r(i - 1), r(j)) + d(r(i), r(j + 1)) - d(r(i - 1), r(i)) -
                                 d(r(j), r(j + 1));
            if (delta < best_two_opt) {
                best_two_opt = delta;
                best_i = i;
                best_j = j;
            }
        }
    }

    // or-opt: take the satellite at position i out and insert it between
    // consecutive nodes (u, v) of the remaining route.
    double best_or_opt = 0.0;
    int best_from = -1, best_to = -1;
    for (int i = 1; i <= k; ++i) {
        const int s = r(i), p = r(i - 1), n = r(i + 1);
        const double removal = d(p, s) + d(s, n) - d(p, n);
        // Route without s has positions 0..k; node t is r(t) if t < i else r(t+1).
        const auto without = [&](int t) { return t < i ? r(t) : r(t + 1); };
        for (int t = 0; t < k; ++t) {
            if (t == i - 1) continue;  // that is where s already was
            const int u = without(t), v = without(t + 1);
            const double delta = d(u, s) + d(s, v) - d(u, v) - removal;
            if (delta < best_or_opt) {
                best_or_opt = delta;
                best_from = i;
                best_to = t;
            }
        }
    }

    if (std::min(best_two_opt, best_or_opt) >= -eps) return false;
    if (best_two_opt <= best_or_opt) {
        std::reverse(order.begin() + (best_i - 1), order.begin() + best_j);
    } else {
        const int s = order[static_cast<size_t>(best_from - 1)];
        order.erase(order.begin() + (best_from - 1));
        order.insert(order.begin() + best_to, s);  // between without(t) and without(t+1)
    }
    return true;
}

}  // namespace

MainTour build_main_tour(const Instance& instance, const std::vector<int>& satellites, bool improve) {
    MainTour tour;
    tour.order = order_main_tour_nearest_neighbor(instance, satellites);
    if (improve) {
        // Each applied move lowers the cost by more than eps, so this terminates.
        while (improve_once(instance, tour.order,
                            1e-9 * std::max(1.0, main_tour_cost(instance, tour.order)))) {
        }
    }
    tour.cost = main_tour_cost(instance, tour.order);  // exact, same sum as evaluate()
    return tour;
}

std::vector<int> MainTourCache::mask_to_satellites(const Instance& instance, uint64_t mask) {
    std::vector<int> sats;
    for (int k = 0; k < instance.num_satellites(); ++k) {
        if (mask & (1ULL << k)) sats.push_back(instance.satellite(k));
    }
    return sats;
}

const MainTour& MainTourCache::get(const std::vector<int>& sorted_satellites) {
    assert(std::is_sorted(sorted_satellites.begin(), sorted_satellites.end()));
    // Convert to bitmask key and delegate
    uint64_t mask = 0;
    for (int s : sorted_satellites) {
        // Find the bit position for this satellite
        for (int k = 0; k < instance_.num_satellites(); ++k) {
            if (instance_.satellite(k) == s) {
                mask |= (1ULL << k);
                break;
            }
        }
    }
    return get(mask);
}

const MainTour& MainTourCache::get(uint64_t mask) {
    const auto found = cache_.find(mask);
    if (found != cache_.end()) return found->second;
    std::vector<int> sats = mask_to_satellites(instance_, mask);
    return cache_.emplace(mask, build_main_tour(instance_, sats, improve_))
        .first->second;
}

}  // namespace sttrpsd
