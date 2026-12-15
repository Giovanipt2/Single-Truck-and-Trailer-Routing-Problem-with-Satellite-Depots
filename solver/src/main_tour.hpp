/**
 * @file main_tour.hpp
 * @brief The main tour as a function of the set of open satellites (Session 2).
 *
 * In the local search the main tour is not a neighbourhood of its own: once we
 * know WHICH satellites have trips (the set S), the main tour is rebuilt by a
 * small deterministic heuristic and its cost is called main_cost(S):
 *
 *   1. nearest neighbour from the depot (exactly the Session 1 rule, ties by
 *      smallest id);
 *   2. if improvement is enabled: best-improvement descent with two moves on
 *      the closed tour depot -> s1 -> ... -> sk -> depot,
 *        - 2-opt (reverse a segment of satellites),
 *        - or-opt (move one satellite to another position),
 *      until no move improves by more than eps = 1e-9 * max(1, cost).
 *
 * The result (order AND cost) is cached per set S, because the local search
 * asks for the same sets many times (p <= 20 satellites in the public
 * instances, but nothing here assumes a bound on p).
 *
 * This is a heuristic, not an exact TSP solver; the unit tests compare it with
 * exhaustive enumeration on sets of up to 8 satellites.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

#include "instance.hpp"

namespace sttrpsd {

/** @brief A main tour: satellites in visiting order (depot implicit) and its exact cost. */
struct MainTour {
    std::vector<int> order;  ///< Satellites in visiting order.
    double cost = 0.0;       ///< main_tour_cost(order), recomputed from scratch.
};

/**
 * @brief Builds the main tour through a set of satellites.
 * @param instance Problem data.
 * @param satellites Satellites to visit (any order, no repetition).
 * @param improve false: nearest neighbour only (Session 1 rule);
 *                true: nearest neighbour followed by 2-opt / or-opt descent.
 * @return The tour and its cost. The cost never exceeds the nearest-neighbour cost.
 */
MainTour build_main_tour(const Instance& instance, const std::vector<int>& satellites, bool improve);

/**
 * @brief Memoises build_main_tour() per set of satellites.
 *
 * Two key types are supported:
 *   - A sorted std::vector<int> of satellite ids (generic, no size limit).
 *   - A 64-bit bitmask (uint64_t), where bit i means satellite i has a trip.
 *     The bitmask key is much faster: no heap allocation, O(1) hash, works for up
 *     to 64 satellites (all public instances have p <= 20).
 */
class MainTourCache {
public:
    /**
     * @param instance Problem data (must outlive the cache).
     * @param improve Passed to build_main_tour() (the \"main\" option of --ops).
     */
    MainTourCache(const Instance& instance, bool improve) : instance_(instance), improve_(improve) {}

    /**
     * @brief Returns the main tour of a set of satellites, computing it once.
     * @param sorted_satellites The set S, sorted increasingly (checked by assert).
     * @return Reference to the cached tour (valid while the cache lives).
     */
    const MainTour& get(const std::vector<int>& sorted_satellites);

    /**
     * @brief Returns the main tour of a set of satellites, computing it once.
     * @param mask 64-bit bitmask of satellites in set S (bit i = satellite i has a trip).
     * @return Reference to the cached tour (valid while the cache lives).
     */
    const MainTour& get(uint64_t mask);

    /** @brief Number of distinct sets computed so far. */
    std::size_t size() const { return cache_.size(); }

    /** @brief True if tours are improved by 2-opt / or-opt (the "main" option). */
    bool improves() const { return improve_; }

    /**
     * @brief Forgets every stored tour (used by the metaheuristic to bound memory).
     *
     * Results never change: the cache only memoises a deterministic function,
     * so a cleared entry is simply recomputed identically when asked again.
     */
    void clear() { cache_.clear(); }

private:
    /** @brief Convert bitmask to sorted satellite list for building. */
    static std::vector<int> mask_to_satellites(const Instance& instance, uint64_t mask);

    const Instance& instance_;
    bool improve_;
    std::map<uint64_t, MainTour> cache_;
};

}  // namespace sttrpsd
