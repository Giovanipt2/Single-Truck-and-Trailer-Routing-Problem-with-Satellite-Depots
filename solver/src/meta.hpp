/**
 * @file meta.hpp
 * @brief Session 3: multi-start evolutionary local search (MS-ELS, Villegas et al. 2010, §3.2).
 *
 * Idea. The local search (VND) stops at the first local optimum. To leave it,
 * the ELS repeatedly builds nc "daughters" of the current solution (the
 * "mother") with a small random perturbation, improves each daughter with the
 * VND, and keeps the best daughter if it beats the mother. When ni such
 * generations are over, the search restarts from a strong perturbation of
 * the best solution found so far (multi-start). It stops when the time
 * budget (Deadline) runs out and returns the best solution seen.
 *
 *     mother = ls(greedy) = best;  b = 1
 *     while time remains:
 *         repeat ni generations:
 *             nc daughters: perturb(mother, b) -> VND
 *             best daughter < mother - eps -> mother = daughter, b = 1
 *             otherwise                     -> b = min(b + 1, bmax)
 *         best = min(best, mother)
 *         mother = VND(Split(Mutate(Concat(best), bpert)))   (restart)
 *     return best
 *
 * Differences from the paper (documented in the report, report/main.tex): the
 * first mother is our Session 2 local search optimum (so the result is never
 * worse than `ls`), our VND has 3 neighbourhoods instead of 5, the main tour
 * comes from the main-tour cache, and the stop is by time, not by a fixed
 * number of VND calls. As in the paper's Algorithm 5, b is reset to 1 only
 * when the mother improves (not at restarts).
 *
 * Our contribution (perturb = "sat"): in every generation, the last m of the
 * nc daughters are built by the satellite kick (close or open one satellite,
 * perturbation.hpp) instead of Mutate + Split; the other nc - m are the
 * paper's. With m = 0 the run is exactly the paper's (separate random streams).
 *
 * Every solution that becomes a mother passes validate(), and the returned
 * solution is the best mother seen, so it is always feasible.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "instance.hpp"
#include "solution.hpp"
#include "timer.hpp"

namespace sttrpsd {

/** @brief All the parameters of the metaheuristic (one struct, one loop). */
struct MetaConfig {
    // Paper values (Villegas et al. 2010, §4.3), not tuned.
    int nc = 5;     ///< Daughters per generation.
    int ni = 10;    ///< Generations per ELS run (between two restarts).
    int bmax = 4;   ///< Largest mutation strength b (pairs exchanged per daughter).
    int bpert = 10; ///< Pairs exchanged once, at each restart, from the best solution.
    std::string perturb = "paper";  ///< "paper" (Mutate+Split only) or "sat" (paper + satellite kick).
    // Our satellite kick (used only when perturb == "sat"); fixed a priori, not tuned.
    int sat_daughters = 1;           ///< m: daughters per generation built by the satellite kick (0..nc).
    std::string sampler = "uniform"; ///< How the kicked satellite is chosen.
    double f_min = 0.05;             ///< Smallest pull-block size, as a fraction of n.
    double f_max = 0.10;             ///< Largest pull-block size, as a fraction of n.
    // Pheromone sampler (sampler == "pheromone"); fixed a priori, not tuned.
    double alpha = 1.0;              ///< Weight of the pheromone.
    double beta = 1.0;               ///< Weight of the heuristic.
    double rho = 0.1;                ///< Evaporation rate.
    double tau_min = 0.05;           ///< Lower bound of the pheromone.
    double tau_max = 1.0;            ///< Upper bound and initial value of the pheromone.
    /** @brief Stop after this many daughters (development and tests; -1 = no limit). */
    long long max_daughters = -1;

    /** @brief Short description written to the solution metadata and the log. */
    std::string to_string() const;
};

/** @brief Counters of one run (printed on stderr). */
struct MetaStats {
    double greedy_cost = 0.0;       ///< Cost of the greedy solution.
    double ls_cost = 0.0;           ///< Cost of the first mother, ls(greedy).
    double final_cost = 0.0;        ///< Cost of the returned (best) solution.
    long long daughters = 0;        ///< Daughters built and improved by the VND.
    long long paper_daughters = 0;  ///< ... of which built by Mutate + Split.
    long long sat_daughters = 0;    ///< ... of which built by a satellite kick.
    long long kick_fallbacks = 0;   ///< Kick slots that fell back to Mutate + Split (no kick possible).
    long long close_tried = 0, close_null = 0, close_reverted = 0, close_accepted = 0;  ///< Close kicks.
    long long open_tried = 0, open_null = 0, open_reverted = 0, open_accepted = 0;      ///< Open kicks.
    long long generations = 0;      ///< Completed or interrupted generations.
    long long restarts = 0;         ///< Multi-start restarts.
    long long same_as_mother = 0;   ///< Daughters whose cost equals the mother's (within eps).
    long long mother_updates = 0;   ///< Generations whose best daughter replaced the mother.
    long long best_updates = 0;     ///< Improvements of the best solution after ls.
    long long rejected = 0;         ///< Candidate mothers rejected by validate() (should stay 0).
    std::size_t cache_peak = 0;     ///< Largest number of sets held by the main-tour cache.
    double search_seconds = 0.0;    ///< Time spent after the first local search.
    std::string stop_reason;        ///< "deadline", "max_daughters" or "trivial".
};

/**
 * @brief Runs the MS-ELS from the greedy solution.
 * @param instance Problem data.
 * @param greedy The Session 1 greedy solution (feasible).
 * @param deadline Time budget; checked before each daughter and inside the VND.
 * @param config Parameters.
 * @param seed Seed of the run (sub-streams are derived from it).
 * @param[out] stats Counters.
 * @param on_best Called with the new best cost whenever it improves (may be empty).
 * @return The best solution seen; never worse than ls(greedy).
 */
Solution run_meta(const Instance& instance, const Solution& greedy, const Deadline& deadline,
                  const MetaConfig& config, std::uint64_t seed, MetaStats& stats,
                  const std::function<void(double)>& on_best);

}  // namespace sttrpsd
