/**
 * @file ls_vns.cpp
 * @brief Implementation of the Variable Neighbourhood Search outer loop.
 *
 * Shaking -> VND (2-opt, Relocate, Swap, Resat) -> Evaluate -> Accept/Increase k.
 */
#include "ls_vns.hpp"
#include "ls_search.hpp"
#include "local_search.hpp"
#include "greedy.hpp"
#include "rng.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>

namespace sttrpsd {

namespace {

/** @brief Randomly relocate one customer from a random trip to another trip or a new satellite. */
bool shake_relocate(const Instance& instance, Solution& sol, Rng& rng,
                    double capacity_limit) {
    const int nt = static_cast<int>(sol.trips.size());
    if (nt == 0) return false;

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
            if (load_to + instance.demand(customer) > capacity_limit) continue;

            sol.trips[static_cast<size_t>(from)].customers.erase(
                sol.trips[static_cast<size_t>(from)].customers.begin() + (from_pos - 1));
            sol.trips[static_cast<size_t>(to)].customers.insert(
                sol.trips[static_cast<size_t>(to)].customers.begin() + (to_pos - 1), customer);

            if (sol.trips[static_cast<size_t>(from)].customers.empty()) {
                sol.trips.erase(sol.trips.begin() + from);
            }
            return true;
        } else {
            const int ns = instance.num_satellites();
            const int sat = instance.satellite(static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(ns))));
            if (instance.demand(customer) > capacity_limit) continue;

            sol.trips[static_cast<size_t>(from)].customers.erase(
                sol.trips[static_cast<size_t>(from)].customers.begin() + (from_pos - 1));
            if (sol.trips[static_cast<size_t>(from)].customers.empty()) {
                sol.trips.erase(sol.trips.begin() + from);
            }
            Trip ntrip;
            ntrip.satellite = sat;
            ntrip.customers.push_back(customer);
            sol.trips.push_back(std::move(ntrip));
            return true;
        }
    }
    return false;
}

}  // namespace

std::string VnsOps::to_string() const {
    std::ostringstream os;
    bool first = true;
    auto w = [&](const char* name, bool v) {
        if (v) { if (!first) os << ','; os << name; first = false; }
    };
    w("main", main);
    w("2opt", two_opt);
    w("relocate", relocate);
    w("swap", swap);
    w("resat", resat);
    return os.str();
}

bool VnsOps::parse(const std::string& text, VnsOps& ops, std::string& error) {
    ops = VnsOps();
    std::string token;
    std::istringstream iss(text);
    while (std::getline(iss, token, ',')) {
        size_t a = token.find_first_not_of(" \t");
        size_t b = token.find_last_not_of(" \t");
        if (a == std::string::npos) continue;
        token = token.substr(a, b - a + 1);
        if (token == "main") ops.main = true;
        else if (token == "2opt") ops.two_opt = true;
        else if (token == "relocate") ops.relocate = true;
        else if (token == "swap") ops.swap = true;
        else if (token == "resat") ops.resat = true;
        else { error = "unknown VnsOps item: " + token; return false; }
    }
    if (!ops.main && !ops.two_opt && !ops.relocate && !ops.swap && !ops.resat) {
        error = "VnsOps: at least one component must be enabled";
        return false;
    }
    return true;
}

Solution vns_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                    const VnsOps& ops, VnsStats& stats,
                    Rng& rng,
                    const std::function<void(double)>& on_improvement) {
    stats = VnsStats();
    stats.start_cost = evaluate(instance, start);
    stats.best_cost = stats.start_cost;

    Solution best = start;
    Solution current = start;

    const double limit = instance.truck_capacity() + 1e-9 * std::max(1.0, instance.truck_capacity());
    const int max_shaking = 4;
    int k = 1;

    stats.iterations = 0;
    stats.shakes = 0;
    stats.improvements = 0;

    while (!deadline.expired()) {
        ++stats.iterations;

        // --- 1. Shaking: apply k random perturbations ---
        Solution shaken = current;
        for (int s = 0; s < k; ++s) {
            shake_relocate(instance, shaken, rng, limit);
        }
        stats.shakes += k;

        // Rebuild main tour after shaking (nearest neighbour over open satellites).
        std::vector<int> open_sats;
        for (const Trip& t : shaken.trips) {
            bool found = false;
            for (int s : open_sats) {
                if (s == t.satellite) { found = true; break; }
            }
            if (!found) open_sats.push_back(t.satellite);
        }
        std::sort(open_sats.begin(), open_sats.end());
        shaken.main_tour = order_main_tour_nearest_neighbor(instance, open_sats);

        // --- 2. Local search: VND on shaken solution ---
        VndOps vnd_ops;
        vnd_ops.main = ops.main;
        vnd_ops.two_opt = ops.two_opt;
        vnd_ops.relocate = ops.relocate;
        vnd_ops.swap = ops.swap;
        vnd_ops.resat = ops.resat;
        VndStats vnd_stats;
        Solution candidate = ls_search(instance, shaken, deadline, vnd_ops, vnd_stats,
                                       [&](double) {});

        // --- 3. Evaluate candidate ---
        const double cand_cost = evaluate(instance, candidate);

        // --- 4. Acceptance ---
        if (cand_cost < stats.best_cost - 1e-9 * std::max(1.0, stats.best_cost)) {
            best = candidate;
            current = candidate;
            stats.best_cost = cand_cost;
            ++stats.improvements;
            k = 1;
            if (on_improvement) on_improvement(cand_cost);
        } else {
            current = candidate;
            k = std::min(k + 1, max_shaking);
        }

        if (deadline.expired()) {
            stats.stop_reason = "deadline";
            break;
        }
    }

    if (stats.stop_reason.empty()) stats.stop_reason = "time_limit";
    return best;
}

}  // namespace sttrpsd
