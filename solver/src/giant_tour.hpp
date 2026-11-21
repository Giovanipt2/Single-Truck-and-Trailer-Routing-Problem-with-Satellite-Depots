/**
 * @file giant_tour.hpp
 * @brief Giant tours for the Session 3 metaheuristic (Villegas et al. 2010, §3.2).
 *
 * A giant tour T is a permutation of all the customers (dense indices). It
 * forgets where the trips are cut and which satellites serve them, and keeps
 * only the visiting ORDER. The metaheuristic perturbs this order (Mutate) and
 * rebuilds a solution from it with the Split procedure (split.hpp):
 *
 *     solution --Concat--> T --Mutate--> T' --Split--> new solution
 *
 * Mutating a permutation can never create an infeasible solution, because
 * feasibility (capacity, coverage) is restored by Split.
 */
#pragma once

#include <vector>

#include "instance.hpp"
#include "rng.hpp"
#include "solution.hpp"

namespace sttrpsd {

/**
 * @brief Concat: chains the customers of a solution into a giant tour.
 *
 * Satellites are taken in main-tour order; for each satellite, its trips in
 * their order in solution.trips; inside each trip, its customers in order.
 * Trips of the same satellite are therefore consecutive in T.
 *
 * @param instance Problem data.
 * @param solution A feasible solution (every trip rooted on the main tour).
 * @return A permutation of all the customers.
 */
std::vector<int> concat(const Instance& instance, const Solution& solution);

/**
 * @brief Mutate: exchanges @p b pairs of customers chosen uniformly at random.
 *
 * Each exchange picks two distinct positions i != j. @p b is capped at n/2 so
 * that the perturbation stays a perturbation; nothing happens if n < 2.
 *
 * @param tour Giant tour, modified in place.
 * @param b Number of exchanges (the paper's mutation strength).
 * @param rng Random generator (the only source of randomness of the move).
 */
void mutate(std::vector<int>& tour, int b, Rng& rng);

}  // namespace sttrpsd
