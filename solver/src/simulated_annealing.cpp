/**
 * @file simulated_annealing.cpp
 * @brief Implementation of Simulated Annealing for STTRPSD.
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

/** @brief Pick one random feasible move and apply it to @p sol.
 *  @return true if a move was applied, false if no move possible. */
bool random_neighbour(const Instance& instance, Solution& sol, Rng& rng,
                      const SAStrategy& strat) {
    const int nt = static_cast<int>(sol.trips.size());
    if (nt == 0) return false;

    const double limit = instance.truck_capacity() + 1e-9 * std::max(1.0, instance.truck_capacity());
    const int choice = static_cast<int>(rng.uniform_below(3));

    // ---------------- relocate: move one customer ----------------
    if (choice == 0 && strat.relocate) {
        for (int attempt = 0; attempt < 20; ++attempt) {
            const int from = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
            const int k_from = static_cast<int>(sol.trips[static_cast<size_t>(from)].customers.size());
            if (k_from == 0) continue;

            const int from_pos = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k_from))) + 1;
            const int customer = sol.trips[static_cast<size_t>(from)].customers[static_cast<size_t>(from_pos - 1)];

            if (rng.uniform01() < 0.5 && nt > 1) {
                // move into an existing different trip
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
                // new trip at random satellite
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

    // ---------------- swap: exchange two customers between trips ----------------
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

    // ---------------- two-opt: reverse segment inside one trip ----------------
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
    stats.initial_temperature = 0.05 * std::max(1.0, stats.start_cost);

    Solution current = start;
    Solution best = start;
    double current_cost = stats.start_cost;
    double best_cost = stats.start_cost;

    double T = stats.initial_temperature;
    const double alpha = 0.9995;
    const double T_min = 1e-9;

    stats.iterations = 0;
    stats.accepts = 0;
    stats.improvements = 0;

    while (!deadline.expired() && T > T_min) {
        ++stats.iterations;

        // --- 1. Generate random neighbour ---
        Solution neighbour = current;
        if (!random_neighbour(instance, neighbour, rng, strategy)) {
            T *= alpha;
            continue;
        }

        // Rebuild main tour if satellites opened/closed
        rebuild_main_tour(instance, neighbour);

        // --- 2. Local search: VND on shaken neighbour ---
        VndOps vnd_ops;
        vnd_ops.main = true;
        vnd_ops.two_opt = strategy.two_opt;
        vnd_ops.relocate = strategy.relocate;
        vnd_ops.swap = strategy.swap;
        vnd_ops.resat = true;
        VndStats vnd_stats;
        Solution candidate = ls_search(instance, neighbour, deadline, vnd_ops, vnd_stats,
                                       [&](double) {});

        // --- 3. Evaluate candidate (after VND) ---
        const double candidate_cost = evaluate(instance, candidate);
        const double delta = candidate_cost - current_cost;

        // --- 3. Acceptance ---
        bool accept = false;
        if (delta <= 0.0) {
            accept = true;
        } else if (T > 1e-15) {
            const double p = std::exp(-delta / T);
            accept = rng.uniform01() < p;
        }

        if (accept) {
            current = std::move(candidate);
            current_cost = candidate_cost;
            ++stats.accepts;

            if (candidate_cost < best_cost - 1e-9 * std::max(1.0, best_cost)) {
                best = current;
                best_cost = candidate_cost;
                stats.best_cost = best_cost;
                ++stats.improvements;
                if (on_improvement) on_improvement(best_cost);
            }
        }

        T *= alpha;
    }

    stats.final_temperature = T;
    stats.stop_reason = (T <= T_min) ? "temperature_min" : "deadline";
    return best;
}

}  // namespace sttrpsd
