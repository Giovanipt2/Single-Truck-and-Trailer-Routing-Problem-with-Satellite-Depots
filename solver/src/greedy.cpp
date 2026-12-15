/**
 * @file greedy.cpp
 * @brief Implementation of the Session 1 greedy and of the fallback solution.
 *
 * Tie-breaking: candidates are scanned in increasing dense index (= increasing
 * original id within a category) and replaced only by a STRICTLY closer one,
 * so among equally close candidates the smallest id wins.
 */
#include "greedy.hpp"
#include "rng.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <utility>

namespace sttrpsd {

std::vector<std::vector<int>> assign_customers_to_nearest_satellite(const Instance& instance) {
    std::vector<std::vector<int>> clusters(static_cast<size_t>(instance.num_satellites()));
    for (int k = 0; k < instance.num_customers(); ++k) {
        const int c = instance.customer(k);
        const int s = instance.nearest_satellite(c);  // ties already broken by smallest id
        clusters[static_cast<size_t>(s - instance.satellite(0))].push_back(c);
    }
    return clusters;
}

std::vector<Trip> build_trips_for_satellite(const Instance& instance, int satellite,
                                            const std::vector<int>& cluster) {
    const double limit = instance.truck_capacity() + capacity_tolerance(instance.truck_capacity());
    std::vector<bool> served(cluster.size(), false);
    size_t remaining = cluster.size();
    std::vector<Trip> trips;

    while (remaining > 0) {
        Trip trip;
        trip.satellite = satellite;
        int position = satellite;
        double load = 0.0;
        while (true) {
            // Closest unserved customer that still fits (ties: smallest id).
            int best = -1;
            for (size_t i = 0; i < cluster.size(); ++i) {
                if (served[i] || load + instance.demand(cluster[i]) > limit) continue;
                if (best < 0 || instance.distance(position, cluster[i]) <
                                    instance.distance(position, cluster[static_cast<size_t>(best)])) {
                    best = static_cast<int>(i);
                }
            }
            if (best < 0) break;  // nobody fits: close this trip
            const int customer = cluster[static_cast<size_t>(best)];
            served[static_cast<size_t>(best)] = true;
            --remaining;
            trip.customers.push_back(customer);
            load += instance.demand(customer);
            position = customer;
        }
        // Every demand is <= QV (checked at load time), so an empty truck always
        // takes at least one customer and this loop terminates.
        trips.push_back(trip);
    }
    return trips;
}

std::vector<int> order_main_tour_nearest_neighbor(const Instance& instance,
                                                  std::vector<int> satellites) {
    std::vector<int> tour;
    int position = Instance::depot();
    while (!satellites.empty()) {
        size_t best = 0;
        for (size_t i = 1; i < satellites.size(); ++i) {
            const double di = instance.distance(position, satellites[i]);
            const double db = instance.distance(position, satellites[best]);
            if (di < db || (di == db && satellites[i] < satellites[best])) best = i;
        }
        position = satellites[best];
        tour.push_back(position);
        satellites.erase(satellites.begin() + static_cast<std::ptrdiff_t>(best));
    }
    return tour;
}

Solution build_greedy(const Instance& instance) {
    Solution solution;
    const std::vector<std::vector<int>> clusters = assign_customers_to_nearest_satellite(instance);
    std::vector<int> open_satellites;
    for (int k = 0; k < instance.num_satellites(); ++k) {
        const std::vector<int>& cluster = clusters[static_cast<size_t>(k)];
        if (cluster.empty()) continue;  // satellites without customers stay closed
        const int s = instance.satellite(k);
        for (Trip& trip : build_trips_for_satellite(instance, s, cluster)) {
            solution.trips.push_back(std::move(trip));
        }
        open_satellites.push_back(s);
    }
    solution.main_tour = order_main_tour_nearest_neighbor(instance, open_satellites);
    return solution;
}

Solution build_grasp(const Instance& instance, int k, Rng& rng) {
    const int n_customers = instance.num_customers();
    const int n_satellites = instance.num_satellites();

    // For each customer, find the k nearest satellites (RCL)
    std::vector<std::vector<int>> customer_rcl(static_cast<size_t>(n_customers));
    for (int ck = 0; ck < n_customers; ++ck) {
        const int c = instance.customer(ck);
        // Collect all (satellite_id, distance) pairs
        std::vector<std::pair<double, int>> sat_dists;
        sat_dists.reserve(static_cast<size_t>(n_satellites));
        for (int sk = 0; sk < n_satellites; ++sk) {
            const int s = instance.satellite(sk);
            sat_dists.emplace_back(instance.distance(c, s), s);
        }
        // Sort by distance ascending
        std::sort(sat_dists.begin(), sat_dists.end());
        // Take the k nearest
        int take = std::min(k, n_satellites);
        std::vector<int>& rcl = customer_rcl[static_cast<size_t>(ck)];
        rcl.reserve(static_cast<size_t>(take));
        double inv_sum = 0.0;
        for (int i = 0; i < take; ++i) {
            rcl.push_back(sat_dists[static_cast<size_t>(i)].second);
            inv_sum += 1.0 / sat_dists[static_cast<size_t>(i)].first;
        }
        // Convert distances to cumulative probabilities (weighted by 1/d)
        // We'll select using inverse-distance weighting
        (void)inv_sum;
    }

    // Assign each customer to a satellite from its RCL using inverse-distance weighting
    std::vector<std::vector<int>> clusters(static_cast<size_t>(n_satellites));
    for (int ck = 0; ck < n_customers; ++ck) {
        const int c = instance.customer(ck);
        const std::vector<int>& rcl = customer_rcl[static_cast<size_t>(ck)];

        // Compute weights: w_i = (1/d_i) / sum(1/d_j)
        double total_weight = 0.0;
        std::vector<double> weights(rcl.size(), 0.0);
        for (size_t i = 0; i < rcl.size(); ++i) {
            const int s = rcl[static_cast<size_t>(i)];
            double d = instance.distance(c, s);
            weights[static_cast<size_t>(i)] = 1.0 / d;
            total_weight += weights[static_cast<size_t>(i)];
        }

        // Roulette wheel selection
        double r = rng.uniform01() * total_weight;
        double cum = 0.0;
        int chosen = rcl[0];
        for (size_t i = 0; i < rcl.size(); ++i) {
            cum += weights[static_cast<size_t>(i)];
            if (r <= cum) {
                chosen = rcl[static_cast<size_t>(i)];
                break;
            }
        }

        // Map satellite id to cluster index
        int sat_bit = -1;
        for (int sk = 0; sk < n_satellites; ++sk) {
            if (instance.satellite(sk) == chosen) { sat_bit = sk; break; }
        }
        clusters[static_cast<size_t>(sat_bit)].push_back(c);
    }

    // Build trips and main tour (same as greedy)
    Solution solution;
    std::vector<int> open_satellites;
    for (int sk = 0; sk < n_satellites; ++sk) {
        const std::vector<int>& cluster = clusters[static_cast<size_t>(sk)];
        if (cluster.empty()) continue;
        const int s = instance.satellite(sk);
        for (Trip& trip : build_trips_for_satellite(instance, s, cluster)) {
            solution.trips.push_back(std::move(trip));
        }
        open_satellites.push_back(s);
    }
    solution.main_tour = order_main_tour_nearest_neighbor(instance, open_satellites);
    return solution;
}

Solution build_trivial(const Instance& instance) {
    Solution solution;
    std::vector<bool> used(static_cast<size_t>(instance.num_nodes()), false);
    std::vector<int> open_satellites;
    for (int k = 0; k < instance.num_customers(); ++k) {
        const int c = instance.customer(k);
        const int s = instance.nearest_satellite(c);
        solution.trips.push_back(Trip{s, {c}});
        if (!used[static_cast<size_t>(s)]) {
            used[static_cast<size_t>(s)] = true;
            open_satellites.push_back(s);
        }
    }
    solution.main_tour = order_main_tour_nearest_neighbor(instance, open_satellites);
    return solution;
}

}  // namespace sttrpsd
