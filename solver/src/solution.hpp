/**
 * @file solution.hpp
 * @brief Solution representation, full cost evaluation and feasibility check.
 *
 * Representation (all nodes are dense indices, see instance.hpp):
 *  - main_tour: satellites visited by truck+trailer, in order. The depot is
 *    implicit at both ends: the route is depot -> main_tour... -> depot.
 *  - trips: truck-only trips; each has a root satellite and an ordered list
 *    of customers. The root is implicit at both ends of the trip.
 *
 * evaluate() recomputes the complete objective from scratch. It is the
 * source of truth: incremental move evaluations added in Session 2 must be
 * checked against it.
 */
#pragma once

#include <string>
#include <vector>

#include "instance.hpp"

namespace sttrpsd {

/** @brief One truck-only trip: root satellite -> customers... -> root satellite. */
struct Trip {
    int satellite = -1;          ///< Root satellite (dense index).
    std::vector<int> customers;  ///< Customers in visiting order (dense indices).
};

/** @brief A complete STTRPSD solution. */
struct Solution {
    std::vector<int> main_tour;  ///< Satellites in main-tour order (depot implicit).
    std::vector<Trip> trips;     ///< All truck-only trips.
};

/** @brief Cost of the main tour depot -> s1 -> ... -> sk -> depot. */
double main_tour_cost(const Instance& instance, const std::vector<int>& main_tour);

/** @brief Cost of one closed trip, including the return to its satellite. */
double trip_cost(const Instance& instance, const Trip& trip);

/** @brief Total demand carried by a trip. */
double trip_load(const Instance& instance, const Trip& trip);

/** @brief Complete objective: main tour plus all trips (the source of truth). */
double evaluate(const Instance& instance, const Solution& solution);

/**
 * @brief Checks every feasibility rule of the official scorer.
 *
 * Rules: main tour nonempty, made of distinct satellites; every trip nonempty,
 * rooted at a satellite of the main tour, containing customers only, with
 * load <= QV + 1e-9*max(1, QV); every customer in exactly one trip.
 *
 * @param instance Problem data.
 * @param solution Solution to check.
 * @param[out] errors One message per violation (cleared first).
 * @return true if the solution is feasible.
 */
bool validate(const Instance& instance, const Solution& solution, std::vector<std::string>& errors);

}  // namespace sttrpsd
