/**
 * @file simulated_annealing.hpp
 * @brief Simulated Annealing (SA) outer algorithm for STTRPSD.
 *
 * SA starts from a feasible solution (greedy) and repeatedly:
 *   1. Generates a random neighbour (relocate / swap / 2-opt).
 *   2. Evaluates it with the full objective.
 *   3. Accepts it if better, or with probability exp(-delta / T) if worse.
 *   4. Cools the temperature T geometrically.
 *
 * The uphill moves let SA escape local optima that trap plain VND / VNS.
 */
#pragma once

#include <functional>
#include <string>

#include "instance.hpp"
#include "main_tour.hpp"
#include "solution.hpp"
#include "timer.hpp"

namespace sttrpsd {

class Rng;

/** @brief Which neighbour moves SA may use. */
struct SAStrategy {
    bool relocate = true;
    bool swap = true;
    bool two_opt = true;

    std::string to_string() const;
};

/** @brief What happened during one SA run (printed on stderr). */
struct SAStats {
    double start_cost = 0.0;
    double best_cost = 0.0;
    double initial_temperature = 0.0;
    double final_temperature = 0.0;
    int iterations = 0;       ///< total neighbour generations
    int accepts = 0;          ///< accepted neighbours (better or uphill)
    int improvements = 0;     ///< new best solutions found
    std::string stop_reason;  ///< "deadline" or "temperature_min"
};

/**
 * @brief Simulated Annealing search.
 * @param instance  Problem data.
 * @param start     Initial feasible solution (greedy in practice).
 * @param deadline  Wall-clock budget.
 * @param strategy  Which neighbour moves are enabled.
 * @param stats     Output statistics.
 * @param rng       Random generator (reproducible via --seed).
 * @param on_improvement  Callback when a new best cost is found.
 * @return Best solution found before the deadline.
 */
Solution sa_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                   const SAStrategy& strategy, SAStats& stats,
                   Rng& rng,
                   const std::function<void(double)>& on_improvement);

}  // namespace sttrpsd