/**
 * @file tabu.hpp
 * @brief Tabu Search (TS) outer algorithm for STTRPSD.
 *
 * Best-improvement Tabu Search with:
 *   - Short-term memory (tabu list) preventing cycling
 *   - Aspiration criterion: tabu moves accepted if they beat global best
 *   - Diversification: perturbs and restarts when stuck
 *   - Warm start: can begin from any feasible solution (SA/VNS result)
 *
 * Neighbourhoods (best-improvement, fixed scan order):
 *   1. Relocate : move segment of 1-3 customers between trips
 *   2. Swap     : exchange two customers between trips
 *   3. 2-opt    : reverse segment inside a trip
 *   4. Resat    : reassign trip to another satellite
 */
#pragma once

#include <functional>
#include <string>
#include <unordered_map>

#include "instance.hpp"
#include "main_tour.hpp"
#include "solution.hpp"
#include "timer.hpp"

namespace sttrpsd {

class Rng;

/** @brief Tabu Search configuration. */
struct TabuStrategy {
    bool relocate = true;
    bool swap = true;
    bool two_opt = true;
    bool resat = true;

    int tenure = 4;                  ///< tabu tenure (iterations a move stays forbidden)
    int max_no_improve = 500;        ///< diversification: restart if no best improvement for N iters
    int perturb_strength = 3;        ///< number of random relocates during diversification
    double diversify_threshold = 0.05; ///< accept worse moves up to this fraction during restart

    std::string to_string() const;
};

/** @brief Statistics from one Tabu Search run. */
struct TabuStats {
    double start_cost = 0.0;
    double best_cost = 0.0;
    int iterations = 0;
    int tabu_rejected = 0;
    int aspiration_used = 0;
    int diversifications = 0;
    std::string stop_reason;
};

/**
 * @brief Tabu Search search.
 * @param start     Initial feasible solution (SA/VNS result in practice).
 * @param deadline  Wall-clock budget.
 * @param strategy  Tabu configuration.
 * @param stats     Output statistics.
 * @param rng       Random generator.
 * @param on_improvement  Callback when a new best cost is found.
 * @return Best solution found before the deadline.
 */
Solution tabu_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                     const TabuStrategy& strategy, TabuStats& stats,
                     Rng& rng,
                     const std::function<void(double)>& on_improvement);

}  // namespace sttrpsd