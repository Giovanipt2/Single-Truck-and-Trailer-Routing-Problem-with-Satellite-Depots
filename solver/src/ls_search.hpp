/**
 * @file ls_search.hpp
 * @brief Variable neighbourhood descent (VND) local search with four
 *        neighbourhoods in fixed order: 2-opt, Relocate, Swap, Resat.
 *
 * Starting point: any feasible solution (the Session 1 greedy in practice).
 * First, the main tour is replaced by main_tour(S) (see main_tour.hpp).
 * Then four neighbourhoods are explored in this order, with BEST improvement:
 *
 *   1. 2-opt inside a trip          : reverse a segment of customers;
 *   2. relocate                     : move one customer to another position,
 *                                     in the same trip or in another trip;
 *   3. swap                         : exchange two customers between two
 *                                     different trips, checking capacity;
 *   4. satellite change ("resat")   : a whole trip leaves from another satellite.
 *
 * After any applied move the search restarts at neighbourhood 1. It stops when
 * none of the enabled neighbourhoods has a move with delta < -eps (a local
 * optimum), or when the deadline expires. eps = 1e-9 * max(1, current cost).
 *
 * Notation: a trip T with satellite s and customers c1..ck has the closed
 * route r = [s, c1, ..., ck, s], so r[0] = r[k+1] = s and r[i] = c_i. S is the
 * set of satellites that have at least one trip; the main tour is always
 * main_tour(S) and its cost main_cost(S).
 *
 * Every move is evaluated incrementally: only the arcs that change are summed
 * (the "delta"), plus main_cost(S') - main_cost(S) when S changes. evaluate()
 * (full recomputation) remains the source of truth.
 *
 * Feasibility is kept at every step (invariants):
 *  - coverage: a move only reorders customers or moves one customer from one
 *    trip to exactly one other place, so each customer stays in exactly one trip;
 *  - capacity: relocate/swap only if both trips respect load <= QV + tol;
 *  - no empty trip: a trip emptied by relocate is deleted;
 *  - main tour: always visits exactly the satellites that have trips.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "instance.hpp"
#include "main_tour.hpp"
#include "solution.hpp"
#include "timer.hpp"

namespace sttrpsd {

/** @brief Which VND components are enabled. */
struct VndOps {
    bool main = true;
    bool two_opt = true;
    bool relocate = true;
    bool swap = true;
    bool resat = true;

    std::string to_string() const;
    static bool parse(const std::string& text, VndOps& ops, std::string& error);
};

/** @brief What happened during one VND run (printed on stderr). */
struct VndStats {
    double start_cost = 0.0;
    double tracked_cost = 0.0;
    int iterations = 0;
    int moves_two_opt = 0;
    int moves_relocate = 0;
    int moves_swap = 0;
    int moves_resat = 0;
    std::string stop_reason;
};

// ------------------------------------------------------------ neighbourhood 1

struct VndTwoOptMove {
    int trip = -1;
    int i = 0;
    int j = 0;
    double delta = 0.0;
};

VndTwoOptMove vnd_best_two_opt(const class VndSearchState& state, const Deadline& deadline);
double vnd_delta_two_opt(const class VndSearchState& state, const VndTwoOptMove& move);
void vnd_apply_two_opt(class VndSearchState& state, const VndTwoOptMove& move);

// ------------------------------------------------------------ neighbourhood 2

struct VndRelocateMove {
    int from_trip = -1;
    int from_pos = 0;          ///< start position (1-based) of the segment in the source trip
    int segment_len = 1;       ///< number of consecutive customers to move (1, 2, or 3)
    int to_trip = -1;          ///< -1 = create a new trip at new_satellite
    int to_pos = 0;            ///< insertion position (1-based) in the destination trip
    int new_satellite = -1;    ///< satellite for a new trip (used when to_trip == -1)
    double delta = 0.0;
};

bool vnd_relocate_fits(const class VndSearchState& state, const VndRelocateMove& move);
VndRelocateMove vnd_best_relocate(const class VndSearchState& state, const Deadline& deadline);
double vnd_delta_relocate(const class VndSearchState& state, const VndRelocateMove& move);
void vnd_apply_relocate(class VndSearchState& state, const VndRelocateMove& move);

// ------------------------------------------------------------ neighbourhood 3

struct VndSwapMove {
    int trip_a = -1;
    int pos_a = 0;
    int trip_b = -1;
    int pos_b = 0;
    double delta = 0.0;
};

bool vnd_swap_fits(const class VndSearchState& state, const VndSwapMove& move);
VndSwapMove vnd_best_swap(const class VndSearchState& state, const Deadline& deadline);
double vnd_delta_swap(const class VndSearchState& state, const VndSwapMove& move);
void vnd_apply_swap(class VndSearchState& state, const VndSwapMove& move);

// ------------------------------------------------------------ neighbourhood 4

struct VndResatMove {
    int trip = -1;
    int new_satellite = -1;
    double delta = 0.0;
};

VndResatMove vnd_best_resat(const class VndSearchState& state, const Deadline& deadline);
void vnd_apply_resat(class VndSearchState& state, const VndResatMove& move);

// First-improvement neighbourhood scans
VndTwoOptMove vnd_first_two_opt(const class VndSearchState& state, const Deadline& deadline, double eps);
VndRelocateMove vnd_first_relocate(const class VndSearchState& state, const Deadline& deadline, double eps);
VndSwapMove vnd_first_swap(const class VndSearchState& state, const Deadline& deadline, double eps);
VndResatMove vnd_first_resat(const class VndSearchState& state, const Deadline& deadline, double eps);

// ---------------------------------------------------------------- the descent

Solution ls_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                    const VndOps& ops, VndStats& stats,
                    const std::function<void(double)>& on_improvement);


/** @brief First-improvement VND (faster, for use inside SA inner loop). */
Solution ls_search_first_improvement(const Instance& instance, const Solution& start,
                                     const Deadline& deadline,
                                     const VndOps& ops, VndStats& stats,
                                     const std::function<void(double)>& on_improvement);

// First-improvement neighbourhood scans
VndTwoOptMove vnd_first_two_opt(const class VndSearchState& state, const Deadline& deadline, double eps);
VndRelocateMove vnd_first_relocate(const class VndSearchState& state, const Deadline& deadline, double eps);
VndSwapMove vnd_first_swap(const class VndSearchState& state, const Deadline& deadline, double eps);
VndResatMove vnd_first_resat(const class VndSearchState& state, const Deadline& deadline, double eps);

}  // namespace sttrpsd
