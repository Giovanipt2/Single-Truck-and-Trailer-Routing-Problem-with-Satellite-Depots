/**
 * @file meta.cpp
 * @brief The MS-ELS loop (see meta.hpp for the algorithm and its invariants).
 */
#include "meta.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include "giant_tour.hpp"
#include "local_search.hpp"
#include "main_tour.hpp"
#include "perturbation.hpp"
#include "rng.hpp"
#include "satellite_sampler.hpp"
#include "split.hpp"

namespace sttrpsd {
namespace {

/**
 * @brief Largest number of satellite sets kept in the main-tour cache.
 *
 * Bounds memory on long runs with many satellites. Clearing never changes a
 * result (the cache only memoises a deterministic function).
 */
constexpr std::size_t kCacheLimit = 200000;

/** @brief Improvement threshold, relative to the cost (as in the local search). */
double eps(double cost) { return 1e-9 * std::max(1.0, cost); }

}  // namespace

std::string MetaConfig::to_string() const {
    std::string text = "perturb=" + perturb + ",nc=" + std::to_string(nc) + ",ni=" + std::to_string(ni) +
                       ",bmax=" + std::to_string(bmax) + ",bpert=" + std::to_string(bpert);
    if (perturb == "sat") {
        char block[64];
        std::snprintf(block, sizeof(block), ",f=%g-%g", f_min, f_max);
        text += ",m=" + std::to_string(sat_daughters) + ",sampler=" + sampler + block;
    }
    return text;
}

Solution run_meta(const Instance& instance, const Solution& greedy, const Deadline& deadline,
                  const MetaConfig& config, std::uint64_t seed, MetaStats& stats,
                  const std::function<void(double)>& on_best) {
    stats = MetaStats();
    MainTourCache cache(instance, true);  // one cache for every VND call of the run
    const LocalSearchOps ops;             // the submitted local search: all components

    // Improve a solution with the VND, keeping the shared cache bounded.
    const auto improve = [&](const Solution& start) {
        LocalSearchStats ignored;
        Solution result = local_search(instance, start, deadline, ops, ignored, {}, cache);
        stats.cache_peak = std::max(stats.cache_peak, cache.size());
        if (cache.size() > kCacheLimit) cache.clear();
        return result;
    };
    const auto feasible = [&](const Solution& solution) {
        std::vector<std::string> errors;
        if (validate(instance, solution, errors)) return true;
        ++stats.rejected;
        return false;
    };

    // First mother: the Session 2 local optimum, so the result is never worse than ls.
    stats.greedy_cost = evaluate(instance, greedy);
    Solution mother = improve(greedy);
    double mother_cost = evaluate(instance, mother);
    stats.ls_cost = mother_cost;
    Solution best = mother;
    double best_cost = mother_cost;
    if (on_best) on_best(best_cost);
    const auto record_best = [&]() {
        if (mother_cost < best_cost - eps(best_cost)) {
            best = mother;
            best_cost = mother_cost;
            ++stats.best_updates;
            if (on_best) on_best(best_cost);
        }
    };

    if (instance.num_customers() < 2) {  // nothing to perturb
        stats.stop_reason = "trivial";
        stats.final_cost = best_cost;
        return best;
    }

    // Independent random streams derived from the seed: the paper's path uses
    // its own stream, so later perturbation kinds do not shift its draws.
    Rng master(seed);
    Rng paper_rng(master.next_u64());
    Rng kick_rng(master.next_u64());
    GiantTourMutation paper(instance, cache, paper_rng);
    // Our satellite kick, only with perturb = "sat": the last m daughters of each generation.
    const bool use_kick = config.perturb == "sat" && config.sat_daughters > 0;
    const int m = use_kick ? std::min(config.sat_daughters, config.nc) : 0;
    // Which satellite the kick chooses: uniform (no memory) or pheromone (memory kept across restarts).
    UniformSampler uniform;
    PheromoneSampler pheromone(instance, config.alpha, config.beta, config.rho, config.tau_min, config.tau_max);
    SatelliteSampler& sampler = config.sampler == "pheromone" ? static_cast<SatelliteSampler&>(pheromone)
                                                              : static_cast<SatelliteSampler&>(uniform);
    std::unique_ptr<SatelliteKick> kick;
    if (use_kick) kick = std::make_unique<SatelliteKick>(instance, cache, kick_rng, sampler, config.f_min, config.f_max);

    const auto search_start = std::chrono::steady_clock::now();
    const auto out_of_budget = [&]() {
        if (config.max_daughters >= 0 && stats.daughters >= config.max_daughters) {
            stats.stop_reason = "max_daughters";
            return true;
        }
        if (deadline.expired()) {
            stats.stop_reason = "deadline";
            return true;
        }
        return false;
    };

    int b = 1;  // as in the paper: reset only when the mother improves, not at restarts
    while (!out_of_budget()) {
        // ---- ELS: ni generations of nc daughters from the same mother.
        for (int generation = 0; generation < config.ni && !out_of_budget(); ++generation) {
            const std::vector<int> mother_tour = concat(instance, mother);
            Solution best_daughter;
            double best_daughter_cost = std::numeric_limits<double>::infinity();
            int best_daughter_kind = -1;  // -1: paper; otherwise the KickKind of a kick daughter
            for (int c = 0; c < config.nc && !out_of_budget(); ++c) {
                Solution daughter;
                bool kicked = false;
                if (c >= config.nc - m) {
                    kicked = kick->perturb(mother, mother_tour, b, daughter);
                    if (!kicked) ++stats.kick_fallbacks;  // no kick possible: the paper's daughter instead
                }
                if (!kicked && !paper.perturb(mother, mother_tour, b, daughter)) continue;
                daughter = improve(daughter);
                ++stats.daughters;
                int kind = -1;
                if (kicked) {
                    ++stats.sat_daughters;
                    kick->note_improved(daughter);
                    kind = static_cast<int>(kick->last_kind());
                } else {
                    ++stats.paper_daughters;
                }
                const double cost = evaluate(instance, daughter);
                if (std::fabs(cost - mother_cost) <= eps(mother_cost)) ++stats.same_as_mother;
                if (cost < best_daughter_cost) {
                    best_daughter_cost = cost;
                    best_daughter = std::move(daughter);
                    best_daughter_kind = kind;
                }
            }
            ++stats.generations;
            // (1 + nc) selection: the mother is replaced only by a strictly better daughter.
            if (best_daughter_cost < mother_cost - eps(mother_cost) && feasible(best_daughter)) {
                mother = std::move(best_daughter);
                mother_cost = best_daughter_cost;
                ++stats.mother_updates;
                if (best_daughter_kind >= 0) kick->note_accepted(static_cast<KickKind>(best_daughter_kind));
                b = 1;
                record_best();
            } else {
                b = std::min(b + 1, config.bmax);
            }
            sampler.end_of_generation(mother);
        }
        if (out_of_budget()) break;

        // ---- Restart: a strong perturbation (bpert exchanges) of the best solution.
        std::vector<int> tour = concat(instance, best);
        mutate(tour, config.bpert, paper_rng);
        const SplitResult cut = split_giant_tour(instance, tour, all_satellites(instance));
        Solution restarted = improve(solution_from_split(cut, cache));
        ++stats.restarts;
        if (feasible(restarted)) {
            mother = std::move(restarted);
            mother_cost = evaluate(instance, mother);
            record_best();
        } else {
            mother = best;  // should never happen: restart from the best itself
            mother_cost = best_cost;
        }
    }

    stats.search_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - search_start).count();
    if (kick) {
        const KickCounters& close = kick->counters(KickKind::Close);
        const KickCounters& open = kick->counters(KickKind::Open);
        stats.close_tried = close.tried;
        stats.close_null = close.null;
        stats.close_reverted = close.reverted;
        stats.close_accepted = close.accepted;
        stats.open_tried = open.tried;
        stats.open_null = open.null;
        stats.open_reverted = open.reverted;
        stats.open_accepted = open.accepted;
    }
    stats.final_cost = best_cost;
    return best;
}

}  // namespace sttrpsd
