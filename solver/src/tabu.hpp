/**
 * @file tabu.hpp
 * @brief Tabu Search (TS) outer algorithm for STTRPSD.
 *
 * Tabu Search maintains a short-term memory (tabu list) of recently applied
 * moves to prevent cycling, and an aspiration criterion that allows a tabu
 * move if it improves the best-known solution.
 *
 * Neighbourhood operators (in fixed order, best-improvement):
 *   1. Relocate  : move one customer to another trip / position (respecting capacity)
 *   2. Swap      : exchange two customers between two different trips
 *   3. 2-opt     : reverse a customer segment inside one trip
 *   4. Resat     : reassign a whole trip to another satellite
 *
 * Every move is evaluated incrementally (delta cost).  The best non-tabu
 * neighbour is applied each iteration; tabu neighbours are accepted only if
 * they improve the incumbent best cost (aspiration).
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

/** @brief Which neighbourhoods Tabu Search may use. */
struct TabuStrategy {
    bool relocate = true;
    bool swap = true;
    bool two_opt = true;
    bool resat = true;

    /** @brief Tabu tenure (iterations a move stays forbidden). */
    int tenure = 7;

    std::string to_string() const;
};

/** @brief Statistics from one Tabu Search run. */
struct TabuStats {
    double start_cost = 0.0;
    double best_cost = 0.0;
    int iterations = 0;         ///< total iterations performed
    int tabu_rejected = 0;      ///< moves rejected because tabu
    int aspiration_used = 0;    ///< tabu moves accepted via aspiration
    std::string stop_reason;    ///< "deadline" or "time_limit"
};

/**
 * @brief Tabu Search search.
 *
 * @param instance  Problem data.
 * @param start     Initial feasible solution (greedy in practice).
 * @param deadline  Wall-clock budget.
 * @param strategy  Which neighbourhoods and tabu tenure to use.
 * @param stats     Output statistics.
 * @param rng       Random generator (reproducible via --seed; used only for
 *                  tie-breaking among equal-delta moves).
 * @param on_improvement  Callback when a new best cost is found.
 * @return Best solution found before the deadline.
 */
Solution tabu_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                     const TabuStrategy& strategy, TabuStats& stats,
                     Rng& rng,
                     const std::function<void(double)>& on_improvement);

}  // namespace sttrpsd