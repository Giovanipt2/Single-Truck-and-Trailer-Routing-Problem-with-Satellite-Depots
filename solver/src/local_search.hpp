/**
 * @file local_search.hpp
 * @brief Session 2: local search by variable neighbourhood descent (VND).
 *
 * Starting point: any feasible solution (the Session 1 greedy in practice).
 * First, the main tour is replaced by main_tour(S) (see main_tour.hpp). Then
 * three neighbourhoods are explored in a fixed order, with BEST improvement:
 *
 *   1. 2-opt inside a trip        : reverse a segment of customers;
 *   2. relocate                   : move one customer to another position, in
 *                                   the same trip or in another existing trip;
 *   3. satellite change ("resat") : a whole trip leaves from another satellite.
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
 * (full recomputation) remains the source of truth: the unit tests compare
 * every delta with evaluate(after) - evaluate(before), and the solver compares
 * the tracked cost with evaluate() before writing the solution.
 *
 * Feasibility is kept at every step (invariants):
 *  - coverage: a move only reorders customers or moves one customer from one
 *    trip to exactly one other place, so each customer stays in exactly one trip;
 *  - capacity: only relocate to ANOTHER trip adds load; it is checked
 *    (load(B) + q_c <= QV + tol) before the move is even evaluated;
 *  - no empty trip: a trip emptied by relocate is deleted;
 *  - main tour: always visits exactly the satellites that have trips.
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

/** @brief Which components are enabled (the --ops option; all by default). */
struct LocalSearchOps {
    bool main = true;      ///< Improve main_tour(S) by 2-opt/or-opt (else nearest neighbour only).
    bool two_opt = true;   ///< Neighbourhood 1: 2-opt inside a trip.
    bool relocate = true;  ///< Neighbourhood 2: relocate one customer.
    bool resat = true;     ///< Neighbourhood 3: change the satellite of a trip.

    /** @brief Canonical text, e.g. "main,2opt,relocate,resat" (fixed order). */
    std::string to_string() const;

    /**
     * @brief Parses a comma-separated list of main, 2opt, relocate, resat.
     * @param text The list (any order, no duplicates, at least one item).
     * @param[out] ops Result: listed items enabled, the others disabled.
     * @param[out] error Reason for failure.
     * @return true on success.
     */
    static bool parse(const std::string& text, LocalSearchOps& ops, std::string& error);
};

/** @brief What happened during one local search run (printed on stderr). */
struct LocalSearchStats {
    double start_cost = 0.0;     ///< Cost of the starting solution (the greedy).
    double tracked_cost = 0.0;   ///< Final cost obtained by summing the applied deltas.
    int moves_two_opt = 0;       ///< Applied 2-opt moves.
    int moves_relocate = 0;      ///< Applied relocate moves.
    int moves_resat = 0;         ///< Applied satellite changes.
    int iterations = 0;          ///< Passes of the VND loop.
    std::string stop_reason;     ///< "local_optimum" or "deadline".
};

/**
 * @brief Current solution plus the data needed to evaluate moves quickly.
 *
 * Built by make_search_state() and modified only by the apply_* functions,
 * which keep every field consistent.
 */
struct SearchState {
    const Instance* instance = nullptr;  ///< Problem data.
    MainTourCache* cache = nullptr;      ///< main_tour(S) for every set S.
    Solution solution;                   ///< main_tour always equals cache->get(open).order.
    std::vector<double> trip_load;       ///< Load of each trip (same index as solution.trips).
    std::vector<int> trips_at;           ///< Number of trips per node index (satellites only).
    std::vector<int> open;               ///< The set S, sorted.
    double main_cost = 0.0;              ///< main_cost(S) = cache->get(open).cost.
    double total_cost = 0.0;             ///< Tracked objective (updated with each delta).
};

/**
 * @brief Prepares a search state from a feasible solution.
 *
 * The main tour of @p start is replaced by main_tour(S); total_cost is
 * computed once with the full formula.
 */
SearchState make_search_state(const Instance& instance, const Solution& start, MainTourCache& cache);

/** @brief Node at position @p i of the closed route [s, c1, ..., ck, s] of a trip. */
int route_node(const Trip& trip, int i);

// ------------------------------------------------------------ neighbourhood 1

/** @brief 2-opt inside trip @p trip: reverse the customers at positions i..j (1 <= i < j <= k). */
struct TwoOptMove {
    int trip = -1;         ///< Trip index; -1 means "no move".
    int i = 0, j = 0;      ///< Route positions of the reversed segment.
    double delta = 0.0;    ///< Cost change.
};

/** @brief delta = d(r[i-1],r[j]) + d(r[i],r[j+1]) - d(r[i-1],r[i]) - d(r[j],r[j+1]). */
double delta_two_opt(const SearchState& state, const TwoOptMove& move);

/** @brief Best 2-opt move over all trips (smallest delta; ties: first found), or trip = -1. */
TwoOptMove best_two_opt(const SearchState& state, const Deadline& deadline);

/** @brief Applies a 2-opt move (capacity and coverage cannot change). */
void apply_two_opt(SearchState& state, const TwoOptMove& move);

// ------------------------------------------------------------ neighbourhood 2

/**
 * @brief Relocate: the customer at route position @c from_pos of trip @c from_trip
 *        goes between positions to_pos-1 and to_pos of trip @c to_trip.
 *
 * Positions of the destination refer to its route WITHOUT the moved customer
 * when to_trip == from_trip, so to_pos ranges over 1..k'+1 where k' is the
 * number of customers left in the destination route.
 */
struct RelocateMove {
    int from_trip = -1;    ///< Origin trip A; -1 means "no move".
    int from_pos = 0;      ///< Route position of the customer in A (1..kA).
    int to_trip = -1;      ///< Destination trip B (may equal A).
    int to_pos = 0;        ///< Insertion position in B's route (see above).
    double delta = 0.0;    ///< Cost change, including main_cost(S') - main_cost(S).
};

/** @brief Capacity check: true if B == A or load(B) + q_c <= QV + tol. */
bool relocate_fits(const SearchState& state, const RelocateMove& move);

/**
 * @brief delta = [d(u,c) + d(c,v) - d(u,v)] - [d(p,c) + d(c,n) - d(p,n)]
 *        (+ main_cost(S without s_A) - main_cost(S) if A was the last trip of s_A).
 */
double delta_relocate(const SearchState& state, const RelocateMove& move);

/** @brief Best feasible relocate move (smallest delta; ties: first found), or from_trip = -1. */
RelocateMove best_relocate(const SearchState& state, const Deadline& deadline);

/** @brief Applies a relocate move; deletes A if it becomes empty and updates S. */
void apply_relocate(SearchState& state, const RelocateMove& move);

// ------------------------------------------------------------ neighbourhood 3

/** @brief Satellite change: trip @c trip leaves from @c new_satellite instead (same customer order). */
struct ResatMove {
    int trip = -1;           ///< Trip index; -1 means "no move".
    int new_satellite = -1;  ///< s' (any satellite other than the current one).
    double delta = 0.0;      ///< Cost change, including main_cost(S') - main_cost(S).
};

/** @brief delta = d(s',c1) + d(ck,s') - d(s,c1) - d(ck,s) + main_cost(S') - main_cost(S). */
double delta_resat(const SearchState& state, const ResatMove& move);

/** @brief Best satellite change (smallest delta; ties: first found), or trip = -1. */
ResatMove best_resat(const SearchState& state, const Deadline& deadline);

/** @brief Applies a satellite change and updates S and the main tour. */
void apply_resat(SearchState& state, const ResatMove& move);

// ---------------------------------------------------------------- the descent

/**
 * @brief Variable neighbourhood descent from a feasible starting solution.
 * @param instance Problem data.
 * @param start Feasible starting solution (the greedy).
 * @param deadline Stop as soon as it expires; the current solution is always feasible.
 * @param ops Enabled components.
 * @param[out] stats Counters and stop reason.
 * @param on_improvement Called with the new tracked cost after the main-tour
 *        re-optimisation and after every applied move (may be empty).
 * @return The local optimum (or the best solution reached before the deadline).
 */
Solution local_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                      const LocalSearchOps& ops, LocalSearchStats& stats,
                      const std::function<void(double)>& on_improvement);

/**
 * @brief Same descent, but with a main-tour cache supplied by the caller.
 *
 * The metaheuristic calls the descent thousands of times; sharing one cache
 * means each set of satellites has its main tour computed only once for the
 * whole run. The result is exactly the same as with a private cache.
 *
 * @param cache Cache whose improves() must equal ops.main (checked by assert).
 */
Solution local_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                      const LocalSearchOps& ops, LocalSearchStats& stats,
                      const std::function<void(double)>& on_improvement, MainTourCache& cache);

}  // namespace sttrpsd
