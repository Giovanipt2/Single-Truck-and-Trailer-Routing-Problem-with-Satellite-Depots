/**
 * @file greedy.hpp
 * @brief Session 1 constructor (cluster-first, route-second) and a safe fallback.
 *
 * Greedy, deterministic, in three steps (Villegas et al. 2010, CFRS idea):
 *  1. Clustering: each customer goes to its nearest satellite (ties: smallest id).
 *  2. Trips: for each satellite (increasing id), build trips by nearest
 *     neighbour, adding the closest unserved customer of its cluster that still
 *     fits in the truck; close the trip when none fits.
 *  3. Main tour: nearest neighbour over the satellites that received trips,
 *     starting from the depot (ties: smallest id), then back to the depot.
 *
 * Known limitation: step 1 ignores the main-tour cost, so the greedy may open
 * too many satellites. Session 2 open/close-satellite moves address this.
 */
#pragma once

#include <vector>

#include "instance.hpp"
#include "solution.hpp"

namespace sttrpsd {

class Rng;  // forward declaration

/**
 * @brief Step 1: assigns every customer to its nearest satellite.
 * @return clusters[k] = customers of satellite(k), in increasing id order.
 */
std::vector<std::vector<int>> assign_customers_to_nearest_satellite(const Instance& instance);

/**
 * @brief Step 2: splits one cluster into capacity-feasible nearest-neighbour trips.
 * @param instance Problem data.
 * @param satellite Root satellite (dense index).
 * @param cluster Customers assigned to this satellite.
 * @return Trips rooted at @p satellite; every customer of the cluster appears once.
 */
std::vector<Trip> build_trips_for_satellite(const Instance& instance, int satellite,
                                            const std::vector<int>& cluster);

/**
 * @brief Step 3: orders satellites by nearest neighbour starting from the depot.
 * @param instance Problem data.
 * @param satellites Satellites to visit (each once).
 * @return The same satellites in visiting order (depot implicit at both ends).
 */
std::vector<int> order_main_tour_nearest_neighbor(const Instance& instance,
                                                  std::vector<int> satellites);

/** @brief Full Session 1 greedy: steps 1, 2 and 3. */
Solution build_greedy(const Instance& instance);

/**
 * @brief GRASP initialization: each customer is assigned to one of its k
 *        nearest satellites chosen with probability weighted by inverse distance.
 *        Then trips are built by nearest neighbour and the main tour by NN.
 * @param instance Problem data.
 * @param k      Size of the Restricted Candidate List (default 3).
 * @param rng    Random generator for reproducibility.
 * @return A feasible solution with randomized satellite assignment.
 */
Solution build_grasp(const Instance& instance, int k, Rng& rng);

/**
 * @brief Trivially feasible fallback: one trip per customer at its nearest
 *        satellite, main tour through the used satellites (nearest neighbour).
 *
 * Used only if the main method's output fails validation.
 */
Solution build_trivial(const Instance& instance);

}  // namespace sttrpsd
