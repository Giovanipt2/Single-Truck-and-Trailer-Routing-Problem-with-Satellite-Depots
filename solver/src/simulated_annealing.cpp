/**
 * @file simulated_annealing.cpp
 * @brief Optimized Simulated Annealing with Ruin & Recreate for STTRPSD.
 *
 * Key improvements:
 *   1. Ruin & Recreate: destroy 15-25% of customers when stuck, rebuild with Regret-2.
 *   2. Slower cooling (ae=0.0001) for better exploration.
 *   3. Multiple neighbours per iteration, keep the best.
 *   4. Sigmoid acceptance with exponential temperature schedule.
 *   5. Final VND polish.
 */
#include "simulated_annealing.hpp"
#include "greedy.hpp"
#include "ls_search.hpp"
#include "local_search.hpp"
#include "main_tour.hpp"
#include "rng.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>
#include <vector>

namespace sttrpsd {

namespace {

/** @brief Rebuild main_tour from the set of satellites that have trips. */
void rebuild_main_tour(const Instance& instance, Solution& sol) {
    std::vector<int> open_sats;
    for (const Trip& t : sol.trips) {
        bool found = false;
        for (int s : open_sats) {
            if (s == t.satellite) { found = true; break; }
        }
        if (!found) open_sats.push_back(t.satellite);
    }
    std::sort(open_sats.begin(), open_sats.end());
    sol.main_tour = order_main_tour_nearest_neighbor(instance, open_sats);
}

/** @brief Demand of a customer. */
inline double demand_of(const Instance& inst, int c) { return inst.demand(c); }

/** @brief Distance between two nodes. */
inline double dist_of(const Instance& inst, int a, int b) { return inst.distance(a, b); }

/** @brief Capacity limit with tolerance. */
inline double cap_limit(const Instance& inst) {
    return inst.truck_capacity() + 1e-9 * std::max(1.0, inst.truck_capacity());
}

/** @brief Pick one random feasible move and apply it to @p sol. */
bool random_neighbour(const Instance& instance, Solution& sol, Rng& rng,
                      const SAStrategy& strat) {
    const int nt = static_cast<int>(sol.trips.size());
    if (nt == 0) return false;

    const double limit = cap_limit(instance);
    const int choice = static_cast<int>(rng.uniform_below(3));

    if (choice == 0 && strat.relocate) {
        for (int attempt = 0; attempt < 20; ++attempt) {
            const int from = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
            const int k_from = static_cast<int>(sol.trips[static_cast<size_t>(from)].customers.size());
            if (k_from == 0) continue;

            const int from_pos = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k_from))) + 1;
            const int customer = sol.trips[static_cast<size_t>(from)].customers[static_cast<size_t>(from_pos - 1)];

            if (rng.uniform01() < 0.5 && nt > 1) {
                int to = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
                while (to == from && nt > 1)
                    to = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
                const int k_to = static_cast<int>(sol.trips[static_cast<size_t>(to)].customers.size());
                const int to_pos = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k_to + 1))) + 1;

                double load_to = 0.0;
                for (int c : sol.trips[static_cast<size_t>(to)].customers)
                    load_to += instance.demand(c);
                if (load_to + instance.demand(customer) > limit) continue;

                sol.trips[static_cast<size_t>(from)].customers.erase(
                    sol.trips[static_cast<size_t>(from)].customers.begin() + (from_pos - 1));
                sol.trips[static_cast<size_t>(to)].customers.insert(
                    sol.trips[static_cast<size_t>(to)].customers.begin() + (to_pos - 1), customer);
                if (sol.trips[static_cast<size_t>(from)].customers.empty())
                    sol.trips.erase(sol.trips.begin() + from);
                return true;
            } else {
                const int ns = instance.num_satellites();
                const int sat = instance.satellite(static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(ns))));
                if (instance.demand(customer) > limit) continue;

                sol.trips[static_cast<size_t>(from)].customers.erase(
                    sol.trips[static_cast<size_t>(from)].customers.begin() + (from_pos - 1));
                if (sol.trips[static_cast<size_t>(from)].customers.empty())
                    sol.trips.erase(sol.trips.begin() + from);
                Trip ntrip;
                ntrip.satellite = sat;
                ntrip.customers.push_back(customer);
                sol.trips.push_back(std::move(ntrip));
                return true;
            }
        }
    }

    if (choice == 1 && strat.swap && nt >= 2) {
        for (int attempt = 0; attempt < 20; ++attempt) {
            const int ta = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
            const int tb = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
            if (ta == tb) continue;
            const int k_a = static_cast<int>(sol.trips[static_cast<size_t>(ta)].customers.size());
            const int k_b = static_cast<int>(sol.trips[static_cast<size_t>(tb)].customers.size());
            if (k_a == 0 || k_b == 0) continue;

            const int pa = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k_a))) + 1;
            const int pb = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k_b))) + 1;
            const int ca = sol.trips[static_cast<size_t>(ta)].customers[static_cast<size_t>(pa - 1)];
            const int cb = sol.trips[static_cast<size_t>(tb)].customers[static_cast<size_t>(pb - 1)];

            double load_a = 0.0, load_b = 0.0;
            for (int c : sol.trips[static_cast<size_t>(ta)].customers) load_a += instance.demand(c);
            for (int c : sol.trips[static_cast<size_t>(tb)].customers) load_b += instance.demand(c);
            if (load_a - instance.demand(ca) + instance.demand(cb) > limit) continue;
            if (load_b - instance.demand(cb) + instance.demand(ca) > limit) continue;

            std::swap(sol.trips[static_cast<size_t>(ta)].customers[static_cast<size_t>(pa - 1)],
                      sol.trips[static_cast<size_t>(tb)].customers[static_cast<size_t>(pb - 1)]);
            return true;
        }
    }

    if (choice == 2 && strat.two_opt) {
        for (int attempt = 0; attempt < 20; ++attempt) {
            const int t = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
            const int k = static_cast<int>(sol.trips[static_cast<size_t>(t)].customers.size());
            if (k < 2) continue;
            const int i = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k - 1))) + 1;
            const int j = i + static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k - i + 1)));
            std::reverse(sol.trips[static_cast<size_t>(t)].customers.begin() + (i - 1),
                         sol.trips[static_cast<size_t>(t)].customers.begin() + j);
            return true;
        }
    }

    return false;
}

/** @brief Ruin: remove @p num_remove customers using Shaw removal (geographic proximity).
 *  @return Vector of removed customer ids. */
std::vector<int> ruin_shaw(const Instance& instance, Solution& sol, int num_remove, Rng& rng) {
    std::vector<int> removed;
    if (sol.trips.empty()) return removed;

    // Pick a random customer to start the ruin
    int total_customers = 0;
    for (const auto& t : sol.trips) total_customers += static_cast<int>(t.customers.size());
    if (total_customers == 0) return removed;

    num_remove = std::min(num_remove, total_customers);

    // Build flat list of (trip_idx, pos) for random access
    std::vector<std::pair<int,int>> all_positions;
    for (int ti = 0; ti < static_cast<int>(sol.trips.size()); ++ti) {
        for (int pi = 0; pi < static_cast<int>(sol.trips[static_cast<size_t>(ti)].customers.size()); ++pi) {
            all_positions.push_back({ti, pi});
        }
    }

    // Start with random customer
    int start_idx = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(all_positions.size())));
    int start_trip = all_positions[start_idx].first;
    int start_pos = all_positions[start_idx].second;
    int start_cust = sol.trips[static_cast<size_t>(start_trip)].customers[static_cast<size_t>(start_pos)];

    removed.push_back(start_cust);

    // Remove start customer from its trip
    sol.trips[static_cast<size_t>(start_trip)].customers.erase(
        sol.trips[static_cast<size_t>(start_trip)].customers.begin() + start_pos);
    if (sol.trips[static_cast<size_t>(start_trip)].customers.empty())
        sol.trips.erase(sol.trips.begin() + start_trip);

    // Greedily remove customers closest to already-removed ones
    while (static_cast<int>(removed.size()) < num_remove && !all_positions.empty()) {
        // Find customer closest to any removed customer
        int best_trip = -1, best_pos = -1, best_cust = -1;
        double best_dist = 1e18;

        for (int ti = 0; ti < static_cast<int>(sol.trips.size()); ++ti) {
            for (int pi = 0; pi < static_cast<int>(sol.trips[static_cast<size_t>(ti)].customers.size()); ++pi) {
                int cust = sol.trips[static_cast<size_t>(ti)].customers[static_cast<size_t>(pi)];
                // Distance to closest removed customer
                double min_d = 1e18;
                for (int rc : removed) {
                    min_d = std::min(min_d, dist_of(instance, cust, rc));
                }
                if (min_d < best_dist) {
                    best_dist = min_d;
                    best_trip = ti;
                    best_pos = pi;
                    best_cust = cust;
                }
            }
        }

        if (best_trip < 0) break;

        removed.push_back(best_cust);
        sol.trips[static_cast<size_t>(best_trip)].customers.erase(
            sol.trips[static_cast<size_t>(best_trip)].customers.begin() + best_pos);
        if (sol.trips[static_cast<size_t>(best_trip)].customers.empty())
            sol.trips.erase(sol.trips.begin() + best_trip);
    }

    return removed;
}

/** @brief Recreate: insert removed customers using Regret-2 heuristic.
 *  For each customer, compute cost difference between best and 2nd best insertion.
 *  Insert customer with highest regret first. */
void recreate_regret2(const Instance& instance, Solution& sol,
                      const std::vector<int>& removed, Rng& rng) {
    const double limit = cap_limit(instance);

    std::vector<int> remaining = removed;
    std::sort(remaining.begin(), remaining.end());  // deterministic order

    while (!remaining.empty()) {
        // Compute regret for each remaining customer
        int best_customer = -1;
        int best_trip = -1, best_pos = -1, best_sat = -1;
        double best_cost = 1e18;
        double best_regret = -1e18;

        for (int cust : remaining) {
            double best1 = 1e18, best2 = 1e18;
            int b1_trip = -1, b1_pos = -1, b1_sat = -1;

            // Try inserting into existing trips
            for (int ti = 0; ti < static_cast<int>(sol.trips.size()); ++ti) {
                double load = 0.0;
                for (int c : sol.trips[static_cast<size_t>(ti)].customers) load += instance.demand(c);
                if (load + instance.demand(cust) > limit) continue;

                const int k = static_cast<int>(sol.trips[static_cast<size_t>(ti)].customers.size());
                for (int pi = 1; pi <= k + 1; ++pi) {
                    int u = 0, v = 0;
                    // node at pi-1 and pi
                    auto node_at = [&](const Trip& t, int q) -> int {
                        const int kk = static_cast<int>(t.customers.size());
                        if (q == 0 || q == kk + 1) return t.satellite;
                        return t.customers[static_cast<size_t>(q - 1)];
                    };
                    u = node_at(sol.trips[static_cast<size_t>(ti)], pi - 1);
                    v = node_at(sol.trips[static_cast<size_t>(ti)], pi);
                    double delta = dist_of(instance, u, cust) + dist_of(instance, cust, v) - dist_of(instance, u, v);
                    if (delta < best1) {
                        best2 = best1;
                        best1 = delta;
                        b1_trip = ti; b1_pos = pi; b1_sat = sol.trips[static_cast<size_t>(ti)].satellite;
                    } else if (delta < best2) {
                        best2 = delta;
                    }
                }
            }

            // Try creating new trip at any satellite
            for (int s = 0; s < instance.num_satellites(); ++s) {
                int sat = instance.satellite(s);
                if (instance.demand(cust) > limit) continue;
                double delta = dist_of(instance, sat, cust) + dist_of(instance, cust, sat);
                if (delta < best1) {
                    best2 = best1;
                    best1 = delta;
                    b1_trip = -1; b1_pos = 1; b1_sat = sat;
                } else if (delta < best2) {
                    best2 = delta;
                }
            }

            double regret = best2 - best1;  // higher = more urgent to insert
            if (regret > best_regret || (regret == best_regret && best1 < best_cost)) {
                best_regret = regret;
                best_customer = cust;
                best_cost = best1;
                best_trip = b1_trip; best_pos = b1_pos; best_sat = b1_sat;
            }
        }

        if (best_customer < 0) break;

        // Insert best_customer
        if (best_trip >= 0) {
            sol.trips[static_cast<size_t>(best_trip)].customers.insert(
                sol.trips[static_cast<size_t>(best_trip)].customers.begin() + (best_pos - 1), best_customer);
        } else {
            Trip ntrip;
            ntrip.satellite = best_sat;
            ntrip.customers.push_back(best_customer);
            sol.trips.push_back(std::move(ntrip));
        }

        remaining.erase(std::remove(remaining.begin(), remaining.end(), best_customer), remaining.end());
    }

    rebuild_main_tour(instance, sol);
}

}  // namespace

std::string SAStrategy::to_string() const {
    std::ostringstream os;
    bool first = true;
    auto w = [&](const char* name, bool v) {
        if (v) { if (!first) os << ','; os << name; first = false; }
    };
    w("relocate", relocate);
    w("swap", swap);
    w("2opt", two_opt);
    return os.str();
}

Solution sa_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                   const SAStrategy& strategy, SAStats& stats,
                   Rng& rng,
                   const std::function<void(double)>& on_improvement) {
    stats = SAStats();
    stats.start_cost = evaluate(instance, start);
    stats.best_cost = stats.start_cost;

    Solution best = start;
    Solution current = start;
    double best_cost = stats.start_cost;
    double current_cost = stats.start_cost;

    // --- Estimate initial temperature from sampled deltas ---
    double sum_abs_delta = 0.0;
    int samples = 0;
    {
        Solution probe = start;
        for (int s = 0; s < 50 && !deadline.expired(); ++s) {
            Solution p = probe;
            if (!random_neighbour(instance, p, rng, strategy)) continue;
            rebuild_main_tour(instance, p);
            const double c = evaluate(instance, p);
            const double d = std::fabs(c - current_cost);
            sum_abs_delta += d;
            ++samples;
            probe = p;
        }
    }
    const double mean_delta = samples > 0 ? sum_abs_delta / static_cast<double>(samples) : 1.0;
    double T0 = mean_delta / 1.1;
    if (T0 < 1e-6) T0 = 0.05 * std::max(1.0, stats.start_cost);
    stats.initial_temperature = T0;

    const double ae = 0.0001;
    const int kMaxNeighbors = 8;
    const int maxShake = 8;
    const int shakeBase = 3;
    const int ruin_stagnation = 100;  // trigger ruin after 100 iterations without improvement
    const double ruin_fraction = 0.20; // destroy 20% of customers

    double T = T0;
    int numItBetweenImprovement = 0;
    int cntIters = 0;

    stats.iterations = 0;
    stats.accepts = 0;
    stats.improvements = 0;

    while (!deadline.expired() && T > 1e-9) {
        ++stats.iterations;
        ++cntIters;
        ++numItBetweenImprovement;

        T = T0 * std::exp(-ae * static_cast<double>(cntIters));

        int k = std::min(shakeBase + numItBetweenImprovement / 20, maxShake);

        // --- Ruin & Recreate when stuck ---
        if (numItBetweenImprovement > ruin_stagnation) {
            int total_customers = 0;
            for (const auto& t : current.trips) total_customers += static_cast<int>(t.customers.size());
            int num_remove = std::max(3, static_cast<int>(total_customers * ruin_fraction));

            Solution ruined = current;
            std::vector<int> removed = ruin_shaw(instance, ruined, num_remove, rng);
            if (!removed.empty()) {
                recreate_regret2(instance, ruined, removed, rng);
                double ruined_cost = evaluate(instance, ruined);

                // Apply VND to polish the ruined solution
                VndOps vnd_ops;
                vnd_ops.main = true;
                vnd_ops.two_opt = strategy.two_opt;
                vnd_ops.relocate = strategy.relocate;
                vnd_ops.swap = strategy.swap;
                vnd_ops.resat = true;
                VndStats vnd_stats;
                Solution ruined_polished = ls_search(instance, ruined, deadline, vnd_ops, vnd_stats,
                                                     [&](double) {});
                double polished_cost = evaluate(instance, ruined_polished);

                // Accept if better than current (always) or accept with SA probability
                double delta = polished_cost - current_cost;
                bool accept = false;
                if (delta <= 0.0) accept = true;
                else if (T > 1e-15) {
                    double p = 1.0 / (1.0 + std::exp(delta / T));
                    accept = rng.uniform01() < p;
                }

                if (accept) {
                    current = std::move(ruined_polished);
                    current_cost = polished_cost;
                    ++stats.accepts;
                    if (current_cost < best_cost - 1e-9 * std::max(1.0, best_cost)) {
                        best = current;
                        best_cost = current_cost;
                        stats.best_cost = best_cost;
                        ++stats.improvements;
                        numItBetweenImprovement = 0;
                        if (on_improvement) on_improvement(best_cost);
                    }
                } else {
                    current = best;
                    current_cost = best_cost;
                }
                numItBetweenImprovement = 0;  // reset stagnation after ruin
            }
            T *= 0.999;
            continue;
        }

        // --- Check kMaxNeighbors random neighbours, keep the best ---
        Solution best_neighbor;
        bool have_best_neighbor = false;
        double best_neighbor_cost = 0.0;

        for (int n = 0; n < kMaxNeighbors; ++n) {
            Solution neighbor = current;
            int shakes_applied = 0;
            for (int s = 0; s < k; ++s) {
                if (random_neighbour(instance, neighbor, rng, strategy)) {
                    ++shakes_applied;
                }
            }
            if (shakes_applied == 0) continue;

            rebuild_main_tour(instance, neighbor);

            VndOps vnd_ops;
            vnd_ops.main = true;
            vnd_ops.two_opt = strategy.two_opt;
            vnd_ops.relocate = strategy.relocate;
            vnd_ops.swap = strategy.swap;
            vnd_ops.resat = true;
            VndStats vnd_stats;
            Solution candidate = ls_search(instance, neighbor, deadline, vnd_ops, vnd_stats,
                                           [&](double) {});

            const double cand_cost = evaluate(instance, candidate);
            if (!have_best_neighbor || cand_cost < best_neighbor_cost) {
                best_neighbor = std::move(candidate);
                best_neighbor_cost = cand_cost;
                have_best_neighbor = true;
            }
        }

        if (!have_best_neighbor) {
            T *= 0.999;
            continue;
        }

        const double delta = best_neighbor_cost - current_cost;

        bool accept = false;
        if (delta <= 0.0) {
            accept = true;
        } else if (T > 1e-15) {
            const double p = 1.0 / (1.0 + std::exp(delta / T));
            accept = rng.uniform01() < p;
        }

        if (accept) {
            current = std::move(best_neighbor);
            current_cost = best_neighbor_cost;
            ++stats.accepts;

            if (current_cost < best_cost - 1e-9 * std::max(1.0, best_cost)) {
                best = current;
                best_cost = current_cost;
                stats.best_cost = best_cost;
                ++stats.improvements;
                numItBetweenImprovement = 0;
                if (on_improvement) on_improvement(best_cost);
            }
        } else {
            current = best;
            current_cost = best_cost;
        }
    }

    stats.final_temperature = T;
    stats.stop_reason = (T <= 1e-9) ? "temperature_min" : "deadline";

    // --- Final VND polish on the best solution ---
    {
        VndOps vnd_ops;
        vnd_ops.main = true;
        vnd_ops.two_opt = true;
        vnd_ops.relocate = true;
        vnd_ops.swap = true;
        vnd_ops.resat = true;
        VndStats vnd_stats;
        Solution polished = ls_search(instance, best, deadline, vnd_ops, vnd_stats,
                                      [&](double) {});
        const double polished_cost = evaluate(instance, polished);
        if (polished_cost < best_cost - 1e-9 * std::max(1.0, best_cost)) {
            best = polished;
            best_cost = polished_cost;
            stats.best_cost = best_cost;
        }
    }

    return best;
}

}  // namespace sttrpsd
