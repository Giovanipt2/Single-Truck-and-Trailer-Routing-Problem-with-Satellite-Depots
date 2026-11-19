/**
 * @file ls_vns.hpp
 * @brief Variable Neighbourhood Search (VNS) outer algorithm.
 *
 * Outer loop:
 *   1. Shaking      : perturb the current solution by k random moves.
 *   2. Local search : call VND (2-opt -> Relocate -> Swap -> Resat).
 *   3. Evaluate     : compare candidate cost with incumbent.
 *   4. Acceptance   : accept if better (reset k=1), else increase k.
 *   Repeat until the deadline expires.
 */
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "instance.hpp"
#include "main_tour.hpp"
#include "solution.hpp"
#include "timer.hpp"

namespace sttrpsd {

class Rng;

/** @brief Which VND neighbourhoods are used inside VNS. */
struct VnsOps {
    bool main = true;
    bool two_opt = true;
    bool relocate = true;
    bool swap = true;
    bool resat = true;

    std::string to_string() const;
    static bool parse(const std::string& text, VnsOps& ops, std::string& error);
};

/** @brief What happened during one VNS run (printed on stderr). */
struct VnsStats {
    double start_cost = 0.0;
    double best_cost = 0.0;
    int iterations = 0;   ///< number of VNS iterations (shake + VND)
    int shakes = 0;       ///< number of shaking perturbations applied
    int improvements = 0; ///< number of accepted improvements
    std::string stop_reason;  ///< "deadline" or "no_improvement"
};

/**
 * @brief Variable Neighbourhood Search.
 *
 * @param instance Problem data.
 * @param start    Initial feasible solution (greedy in practice).
 * @param deadline Wall-clock budget.
 * @param ops      VND neighbourhoods enabled inside each local search.
 * @param stats    Output statistics.
 * @param rng      Random generator for shaking (reproducible via --seed).
 * @param on_improvement Callback called when best cost improves.
 * @return Best solution found before the deadline.
 */
Solution vns_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                    const VnsOps& ops, VnsStats& stats,
                    Rng& rng,
                    const std::function<void(double)>& on_improvement);

}  // namespace sttrpsd