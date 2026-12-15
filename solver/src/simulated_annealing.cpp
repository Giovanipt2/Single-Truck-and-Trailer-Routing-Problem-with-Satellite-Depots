/**
 * @file simulated_annealing.cpp
 * @brief Optimized Simulated Annealing for STTRPSD.
 *
 * Optimizations inspired by reference implementations:
 *   1. Check K random neighbours per iteration, keep the best.
 *   2. Adaptive shaking strength: grows with iterations-without-improvement.
 *   3. Exponential temperature schedule: T = T0 * exp(-ae * iterations).
 *   4. Sigmoid acceptance: 1 / (1 + exp(-delta / T)).
 *   5. Reset local solution to best when a worse move is rejected.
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
 *  @return true if a move was applied. */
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
            probe = p;  // keep walking so deltas stay relevant
        }
    }
    const double mean_delta = samples > 0 ? sum_abs_delta / static_cast<double>(samples) : 1.0;
    // T0 chosen so that a neutral move (delta = mean_delta) is accepted with ~50% probability
    // under sigmoid: 1/(1+exp(-delta/T)) = 0.5 when delta=0; for delta=mean we want ~0.5-ish.
    // Use T0 = mean_delta / ln(3) ≈ 0.91 * mean_delta gives decent exploration.
    double T0 = mean_delta / 1.1;
    if (T0 < 1e-6) T0 = 0.05 * std::max(1.0, stats.start_cost);
    stats.initial_temperature = T0;

    const double ae = 0.0001;      // exponential cooling rate (5x slower for better exploration)
    const int kMaxNeighbors = 8;   // neighbours to check per iteration
    const int maxShake = 8;        // max shaking strength
    const int shakeBase = 3;       // base number of shake moves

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

        // Exponential temperature schedule: T = T0 * exp(-ae * cntIters)
        T = T0 * std::exp(-ae * static_cast<double>(cntIters));

        // Adaptive shaking strength: grows when we go long without improvement
        int k = std::min(shakeBase + numItBetweenImprovement / 20, maxShake);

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

            // Apply VND to polish the neighbour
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

        // --- Acceptance: sigmoid for improvements (always), probabilistic for worsenings ---
        bool accept = false;
        if (delta <= 0.0) {
            accept = true;  // always accept improvements
        } else if (T > 1e-15) {
            const double p = 1.0 / (1.0 + std::exp(delta / T));  // sigmoid: 1/(1+exp(delta/T))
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
                numItBetweenImprovement = 0;  // reset stagnation counter
                if (on_improvement) on_improvement(best_cost);
            }
        } else {
            // Reset local solution to best (don't drift away from incumbent)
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
