/**
 * @file split.hpp
 * @brief Split: optimal cutting of a giant tour into trips (Villegas et al. 2010, §3.1.1).
 *
 * Given a giant tour T = (t1, ..., tn), Split cuts it into trips made of
 * CONSECUTIVE customers of T and gives each trip a satellite from a set of
 * allowed satellites. It minimises a model cost:
 *
 *     sum of the trip costs
 *   + the cost of chaining the satellites in the order of the trips
 *     (depot -> satellite of trip 1 -> ... -> satellite of the last trip -> depot;
 *      two consecutive trips at the same satellite add 0).
 *
 * Dynamic programming. F[l][j] = smallest model cost of serving t1..tj with
 * the last trip leaving from satellite l (return to the depot not included):
 *
 *     F[l][j] = min over i < j with load(t_{i+1..j}) <= QV + tol of
 *               A[l][i] + y(i+1..j, l)
 *     A[l][i] = d(depot, l)                          if i = 0
 *             = min over k of F[k][i] + d(k, l)      otherwise
 *     y(i+1..j, l) = d(l, t_{i+1}) + d(t_{i+1}, t_{i+2}) + ... + d(t_j, l)
 *
 * A[l][i] ("cheapest way to be at satellite l after serving t1..ti") is
 * computed once per (l, i), so the work is O(n·p² + n·b·p), where b is the
 * largest number of customers that fits in one trip. The paper's version,
 * which scans every (k, l) pair for every trip, is O(n·b·p²); the optimum is
 * the same. The model optimum is min over l of F[l][n] + d(l, depot).
 *
 * Feasibility. Every demand is at most QV (checked when the instance is
 * read), so a one-customer trip always fits and Split always succeeds when at
 * least one satellite is allowed. Each customer of T ends up in exactly one
 * trip, and every trip respects the capacity.
 *
 * From the model to a Solution. The DP may use the same satellite in
 * non-consecutive places of the chain ("weak splitting" in the paper). We do
 * not keep that chain: trips are grouped by satellite and the main tour is
 * main_tour(S) from the cache (the same heuristic as the local search). The
 * real cost, evaluate(), therefore differs from the model cost; with the
 * triangle inequality it is usually lower, but this is not guaranteed
 * because main_tour(S) is a heuristic. The tests report the difference.
 */
#pragma once

#include <vector>

#include "instance.hpp"
#include "main_tour.hpp"
#include "solution.hpp"

namespace sttrpsd {

/** @brief Result of the Split dynamic programme (model level). */
struct SplitResult {
    std::vector<Trip> trips;  ///< Trips in giant-tour order (each one a block of consecutive customers).
    double model_cost = 0.0;  ///< Optimal model cost (trips + chaining of their satellites).
};

/**
 * @brief Optimal split of a giant tour.
 * @param instance Problem data.
 * @param tour Giant tour: a permutation of all the customers.
 * @param allowed Satellites that trips may use (nonempty, no repetition).
 * @return The optimal trips and their model cost.
 */
SplitResult split_giant_tour(const Instance& instance, const std::vector<int>& tour,
                             const std::vector<int>& allowed);

/**
 * @brief Turns Split trips into a Solution.
 *
 * Trips keep their order in @p result; the main tour is main_tour(S) for the
 * set S of satellites that received trips, taken from @p cache.
 */
Solution solution_from_split(const SplitResult& result, MainTourCache& cache);

/** @brief All the satellites of the instance (the usual "allowed" set). */
std::vector<int> all_satellites(const Instance& instance);

}  // namespace sttrpsd
