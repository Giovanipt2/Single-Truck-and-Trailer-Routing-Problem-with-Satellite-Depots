/**
 * @file meta_tests.cpp
 * @brief Session 3 tests: giant tours (Concat, Mutate), Split and the metaheuristic.
 *
 * Split is checked against brute force on tiny instances: every way of
 * cutting the giant tour into consecutive trips, combined with every
 * assignment of allowed satellites, is evaluated with the same model cost,
 * and the minimum must equal Split's optimum.
 *
 * The metaheuristic is checked with a daughter limit (max_daughters) instead
 * of the clock, which makes it reproducible: feasibility, never worse than
 * the local search, identical output for the same seed, coherent counters,
 * and the deadline / trivial-instance exits.
 */
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "giant_tour.hpp"
#include "greedy.hpp"
#include "instance.hpp"
#include "local_search.hpp"
#include "main_tour.hpp"
#include "meta.hpp"
#include "perturbation.hpp"
#include "rng.hpp"
#include "satellite_sampler.hpp"
#include "solution.hpp"
#include "split.hpp"
#include "timer.hpp"

#include "test_support.hpp"

using namespace sttrpsd;

namespace sttrpsd_test {
namespace {

/** @brief The ten public instances. */
const char* const kPublic[] = {"STTRP-25-5-1-rd",  "STTRP-25-5-2-rd",  "STTRP-25-10-1-rd",
                               "STTRP-50-5-2-c",   "STTRP-50-10-1-c",  "STTRP-50-10-2-c",
                               "STTRP-100-20-1-rd", "STTRP-100-20-2-rd", "STTRP-200-10-1-c",
                               "STTRP-200-10-2-c"};

/** @brief Uniform integer in [0, bound). */
int below(Rng& rng, int bound) { return static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(bound))); }

/** @brief Full-precision number for JSON. */
std::string num(double value) {
    char buffer[40];
    std::snprintf(buffer, sizeof(buffer), "%.17g", value);
    return buffer;
}

/**
 * @brief Random small instance with shuffled, non-contiguous ids.
 * @param demand_max Largest demand (QV = 100): small values give long trips.
 */
Instance tiny_instance(Rng& rng, int p, int n, double demand_max) {
    std::vector<long long> ids;
    long long next = 3;
    for (int k = 0; k < 1 + p + n; ++k) ids.push_back(next += 1 + below(rng, 40));
    for (int k = static_cast<int>(ids.size()) - 1; k > 0; --k) std::swap(ids[size_t(k)], ids[size_t(below(rng, k + 1))]);
    const auto node = [&](size_t k) {
        return "\"id\":" + std::to_string(ids[k]) + ",\"x\":" + num(100 * rng.uniform01()) +
               ",\"y\":" + num(100 * rng.uniform01());
    };
    std::string text = "{\"schema_version\":1,\"name\":\"tiny\",\"depot\":{" + node(0) + "},\"satellites\":[";
    for (int k = 0; k < p; ++k) text += std::string(k ? "," : "") + "{" + node(size_t(1 + k)) + "}";
    text += "],\"customers\":[";
    double total = 0;
    for (int k = 0; k < n; ++k) {
        const double demand = 1 + (demand_max - 1) * rng.uniform01();
        total += demand;
        text += std::string(k ? "," : "") + "{" + node(size_t(1 + p + k)) + ",\"demand\":" + num(demand) + "}";
    }
    text += "],\"truck_capacity\":100,\"trailer_capacity\":" + num(total) + ",\"distance\":{\"type\":\"euclidean\"}}";
    Instance instance;
    std::string error;
    CHECK(instance_from_text(text, instance, error));
    return instance;
}

/** @brief Model cost of given trips (same definition as in split.hpp). */
double model_cost(const Instance& instance, const std::vector<Trip>& trips) {
    double cost = 0.0;
    int position = Instance::depot();
    for (const Trip& trip : trips) {
        cost += instance.distance(position, trip.satellite) + trip_cost(instance, trip);
        position = trip.satellite;
    }
    return cost + instance.distance(position, Instance::depot());
}

/** @brief Brute-force optimum of the Split model: all cuts × all satellite assignments. */
double brute_force_split(const Instance& instance, const std::vector<int>& tour, const std::vector<int>& allowed) {
    const int n = static_cast<int>(tour.size());
    const double limit = instance.truck_capacity() + capacity_tolerance(instance.truck_capacity());
    double best = 1e300;
    for (int mask = 0; mask < (1 << (n - 1)); ++mask) {  // bit k set: cut after position k
        std::vector<std::vector<int>> blocks(1);
        for (int k = 0; k < n; ++k) {
            blocks.back().push_back(tour[size_t(k)]);
            if (k < n - 1 && (mask >> k) & 1) blocks.emplace_back();
        }
        bool fits = true;
        for (const auto& block : blocks) {
            double load = 0;
            for (int c : block) load += instance.demand(c);
            fits = fits && load <= limit;
        }
        if (!fits) continue;
        const int m = static_cast<int>(blocks.size());
        std::vector<int> choice(size_t(m), 0);  // odometer over allowed^m
        while (true) {
            std::vector<Trip> trips;
            for (int t = 0; t < m; ++t) trips.push_back(Trip{allowed[size_t(choice[size_t(t)])], blocks[size_t(t)]});
            best = std::min(best, model_cost(instance, trips));
            int t = 0;
            while (t < m && ++choice[size_t(t)] == static_cast<int>(allowed.size())) choice[size_t(t++)] = 0;
            if (t == m) break;
        }
    }
    return best;
}

/** @brief Greedy followed by the Session 2 local search (all components). */
Solution ls_solution(const Instance& instance) {
    const Stopwatch clock;
    const Deadline deadline(clock, 1e6);
    LocalSearchStats stats;
    return local_search(instance, build_greedy(instance), deadline, LocalSearchOps(), stats, {});
}

/** @brief Sorted customers of a giant tour, to compare with the customer list. */
bool is_customer_permutation(const Instance& instance, std::vector<int> tour) {
    std::sort(tour.begin(), tour.end());
    std::vector<int> customers;
    for (int k = 0; k < instance.num_customers(); ++k) customers.push_back(instance.customer(k));
    return tour == customers;
}

// --------------------------------------------------------------- giant tours

void test_concat_and_mutate() {
    for (const char* name : kPublic) {
        const Instance instance = load_or_fail(public_path(name));
        const Solution solution = ls_solution(instance);
        std::vector<int> tour = concat(instance, solution);
        CHECK(is_customer_permutation(instance, tour));
        // Concat keeps every trip as a block of consecutive customers, in main-tour order.
        size_t position = 0;
        for (int satellite : solution.main_tour) {
            for (const Trip& trip : solution.trips) {
                if (trip.satellite != satellite) continue;
                CHECK(std::equal(trip.customers.begin(), trip.customers.end(), tour.begin() + long(position)));
                position += trip.customers.size();
            }
        }
        // Mutate: still a permutation; b exchanges change at most 2b positions.
        Rng rng(11);
        for (int b : {1, 2, 4, 10}) {
            std::vector<int> mutated = tour;
            mutate(mutated, b, rng);
            CHECK(is_customer_permutation(instance, mutated));
            int changed = 0;
            for (size_t k = 0; k < tour.size(); ++k) changed += mutated[k] != tour[k];
            CHECK(changed <= 2 * b);
        }
    }
    // Degenerate sizes: nothing to exchange.
    std::vector<int> one = {5};
    Rng rng(1);
    mutate(one, 3, rng);
    CHECK(one == std::vector<int>{5});
}

// --------------------------------------------------------------------- Split

/** @brief Split equals brute force on tiny random instances, including restricted allowed sets. */
void test_split_brute_force() {
    Rng rng(2024);
    int cases = 0;
    for (int trial = 0; trial < 150; ++trial) {
        const int p = 1 + below(rng, 3), n = 1 + below(rng, 7);
        const Instance instance = tiny_instance(rng, p, n, trial % 2 ? 60.0 : 25.0);
        std::vector<int> tour;
        for (int k = 0; k < n; ++k) tour.push_back(instance.customer(k));
        for (int k = n - 1; k > 0; --k) std::swap(tour[size_t(k)], tour[size_t(below(rng, k + 1))]);
        std::vector<int> allowed = all_satellites(instance);
        if (p > 1 && below(rng, 2)) allowed.erase(allowed.begin() + below(rng, p));  // restricted set
        const SplitResult result = split_giant_tour(instance, tour, allowed);
        const double optimum = brute_force_split(instance, tour, allowed);
        CHECK(std::fabs(result.model_cost - optimum) <= 1e-9 * std::max(1.0, optimum));
        CHECK(std::fabs(model_cost(instance, result.trips) - result.model_cost) <= 1e-9 * std::max(1.0, optimum));
        // The trips are the giant tour cut into blocks, all on allowed satellites, all within capacity.
        std::vector<int> joined;
        for (const Trip& trip : result.trips) {
            CHECK(!trip.customers.empty());
            CHECK(std::find(allowed.begin(), allowed.end(), trip.satellite) != allowed.end());
            CHECK(trip_load(instance, trip) <= instance.truck_capacity() + capacity_tolerance(instance.truck_capacity()));
            joined.insert(joined.end(), trip.customers.begin(), trip.customers.end());
        }
        CHECK(joined == tour);
        MainTourCache cache(instance, true);
        std::vector<std::string> errors;
        CHECK(validate(instance, solution_from_split(result, cache), errors));
        ++cases;
    }
    std::printf("split vs brute force: %d tiny instances (n <= 7, p <= 3), all equal\n", cases);
}

/**
 * @brief Split(Concat(s)) on the local search solutions of the public instances.
 *
 * Concat keeps the trips of s as blocks, so the model can rebuild s exactly:
 * the model optimum is at most the cost of s. The real cost uses main_tour(S)
 * instead of the model chain; any case where it exceeds cost(s) is printed.
 */
void test_split_of_local_optima() {
    std::printf("split(concat(ls)) on the public instances:\n");
    for (const char* name : kPublic) {
        const Instance instance = load_or_fail(public_path(name));
        const Solution solution = ls_solution(instance);
        const double cost = evaluate(instance, solution);
        const std::vector<int> tour = concat(instance, solution);
        MainTourCache cache(instance, true);
        const SplitResult result = split_giant_tour(instance, tour, all_satellites(instance));
        const Solution rebuilt = solution_from_split(result, cache);
        std::vector<std::string> errors;
        CHECK(validate(instance, rebuilt, errors));
        const double real = evaluate(instance, rebuilt);
        const double tol = 1e-9 * cost;
        CHECK(result.model_cost <= cost + tol);
        if (real > cost + tol) std::printf("  EXCEPTION %s: real cost %.4f > ls %.4f\n", name, real, cost);
        CHECK(real <= cost + tol);
        std::printf("  %-18s ls %9.3f  model %9.3f  real %9.3f  (real - model %+8.3f)\n", name, cost,
                    result.model_cost, real, real - result.model_cost);
    }
}

/** @brief Running times: Split and a cold main_tour on the public instances, plus a long-trip worst case. */
void test_split_timing() {
    const auto ms = [](auto start) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    std::printf("timings (ms): split per call (mean of 50), cold main_tour of all satellites\n");
    for (const char* name : kPublic) {
        const Instance instance = load_or_fail(public_path(name));
        const std::vector<int> tour = concat(instance, build_greedy(instance));
        const auto start = std::chrono::steady_clock::now();
        for (int r = 0; r < 50; ++r) split_giant_tour(instance, tour, all_satellites(instance));
        const double split_ms = ms(start) / 50;
        const auto tour_start = std::chrono::steady_clock::now();
        build_main_tour(instance, all_satellites(instance), true);
        std::printf("  %-18s split %7.3f  main_tour(all %2d) %7.3f\n", name, split_ms, instance.num_satellites(),
                    ms(tour_start));
    }
    // Worst case for b: n = 200, p = 20, demands 1..3 with QV = 100, so up to ~50 customers per trip.
    Rng rng(5);
    const Instance big = tiny_instance(rng, 20, 200, 3.0);
    std::vector<int> tour;
    for (int k = 0; k < big.num_customers(); ++k) tour.push_back(big.customer(k));
    const auto start = std::chrono::steady_clock::now();
    const SplitResult result = split_giant_tour(big, tour, all_satellites(big));
    const double split_ms = ms(start);
    const auto tour_start = std::chrono::steady_clock::now();
    build_main_tour(big, all_satellites(big), true);
    std::printf("  long-trip worst case (n=200, p=20, ~50 customers/trip): split %.3f ms, "
                "cold main_tour(20) %.3f ms, %zu trips\n",
                split_ms, ms(tour_start), result.trips.size());
    CHECK(!result.trips.empty());
}


// ------------------------------------------------------------ metaheuristic

/** @brief Runs the metaheuristic with a daughter limit and a generous clock. */
Solution run_limited(const Instance& instance, const MetaConfig& config, std::uint64_t seed, MetaStats& stats) {
    const Stopwatch clock;
    const Deadline deadline(clock, 1e6);
    return run_meta(instance, build_greedy(instance), deadline, config, seed, stats, {});
}

/** @brief Same routes (main tour and every trip, in order). */
bool same_solution(const Solution& a, const Solution& b) {
    if (a.main_tour != b.main_tour || a.trips.size() != b.trips.size()) return false;
    for (size_t t = 0; t < a.trips.size(); ++t) {
        if (a.trips[t].satellite != b.trips[t].satellite || a.trips[t].customers != b.trips[t].customers) return false;
    }
    return true;
}

/** @brief Checks shared by the ILS and ELS configurations. */
void check_meta_run(const Instance& instance, const MetaConfig& config, std::uint64_t seed, MetaStats& stats) {
    const Solution result = run_limited(instance, config, seed, stats);
    std::vector<std::string> errors;
    CHECK(validate(instance, result, errors));
    const double cost = evaluate(instance, result);
    CHECK(cost == stats.final_cost);
    CHECK(cost <= stats.ls_cost);  // the first mother is ls(greedy): never worse
    CHECK(std::fabs(stats.ls_cost - evaluate(instance, ls_solution(instance))) <= 1e-9 * stats.ls_cost);
    CHECK(stats.rejected == 0);
    CHECK(stats.stop_reason == "max_daughters");
    CHECK(stats.daughters == config.max_daughters);
    CHECK(stats.paper_daughters == stats.daughters);  // only the paper's perturbation so far
    CHECK(stats.same_as_mother <= stats.daughters);
    CHECK(stats.mother_updates <= stats.generations);
    // Reproducible: same seed and daughter limit -> same solution.
    MetaStats again;
    CHECK(same_solution(result, run_limited(instance, config, seed, again)));
    CHECK(again.generations == stats.generations && again.restarts == stats.restarts);
}

/** @brief M2: ILS (one daughter, fixed b = 1, no restart). */
void test_meta_ils() {
    MetaConfig ils;
    ils.nc = 1;
    ils.bmax = 1;            // b stays 1
    ils.ni = 1000000000;     // no restart within the daughter limit
    ils.max_daughters = 150;
    for (const char* name : {"STTRP-25-5-2-rd", "STTRP-50-10-2-c", "STTRP-100-20-1-rd"}) {
        const Instance instance = load_or_fail(public_path(name));
        MetaStats stats;
        check_meta_run(instance, ils, 3, stats);
        CHECK(stats.restarts == 0);
        CHECK(stats.generations == stats.daughters);  // nc = 1: one daughter per generation
        std::printf("ILS  %-18s ls %9.3f -> %9.3f after %lld daughters\n", name, stats.ls_cost, stats.final_cost,
                    stats.daughters);
    }
}

/** @brief M3: the full ELS with the paper's parameters (adaptive b, restarts). */
void test_meta_els() {
    MetaConfig els;  // nc = 5, ni = 10, bmax = 4, bpert = 10
    els.max_daughters = 250;
    for (const char* name : {"STTRP-25-5-2-rd", "STTRP-50-10-2-c", "STTRP-100-20-1-rd", "STTRP-200-10-2-c"}) {
        const Instance instance = load_or_fail(public_path(name));
        MetaStats stats;
        check_meta_run(instance, els, 3, stats);
        CHECK(stats.generations == stats.daughters / els.nc);  // full generations of 5
        CHECK(stats.restarts == (stats.generations - 1) / els.ni);  // a restart after every 10 generations but the last
        std::printf("ELS  %-18s ls %9.3f -> %9.3f after %lld daughters, %lld restarts\n", name, stats.ls_cost,
                    stats.final_cost, stats.daughters, stats.restarts);
    }
    // Another seed explores differently (not required, but expected on a nontrivial instance).
    const Instance instance = load_or_fail(public_path("STTRP-200-10-2-c"));
    MetaStats a, b;
    const Solution first = run_limited(instance, els, 1, a);
    const Solution second = run_limited(instance, els, 2, b);
    CHECK(!same_solution(first, second) || a.final_cost == b.final_cost);
}

/** @brief Deadline already expired, and an instance with a single customer. */
void test_meta_exits() {
    const Instance instance = load_or_fail(public_path("STTRP-200-10-1-c"));
    const Stopwatch clock;
    const Deadline expired(clock, 0.2);  // the whole limit is safety margin: budget 0
    MetaStats stats;
    const Solution result = run_meta(instance, build_greedy(instance), expired, MetaConfig(), 0, stats, {});
    std::vector<std::string> errors;
    CHECK(validate(instance, result, errors));
    CHECK(stats.stop_reason == "deadline" && stats.daughters == 0);
    CHECK(evaluate(instance, result) <= evaluate(instance, build_greedy(instance)));

    const Instance tiny = load_or_fail(case_path("minimal_readme.json"));  // one customer
    MetaStats tiny_stats;
    const Solution tiny_result = run_limited(tiny, MetaConfig(), 0, tiny_stats);
    CHECK(validate(tiny, tiny_result, errors));
    CHECK(tiny_stats.stop_reason == "trivial" && tiny_stats.daughters == 0);
}

// ------------------------------------------------------------ satellite kick

/** @brief Satellites that have trips (the set S). */
std::vector<int> used_satellites(const Solution& solution) {
    std::vector<int> open;
    for (const Trip& trip : solution.trips) open.push_back(trip.satellite);
    std::sort(open.begin(), open.end());
    open.erase(std::unique(open.begin(), open.end()), open.end());
    return open;
}

/** @brief M5: every close kick and every open kick, on the ls optimum of each public instance. */
void test_satellite_kicks() {
    long long opens = 0, nulls = 0;
    for (const char* name : kPublic) {
        const Instance instance = load_or_fail(public_path(name));
        const Solution mother = ls_solution(instance);
        MainTourCache cache(instance, true);
        Rng rng(9);
        UniformSampler sampler;
        SatelliteKick kick(instance, cache, rng, sampler, 0.05, 0.10);
        const KickContext context = make_kick_context(instance, mother);
        const std::vector<int> tour = concat(instance, mother);
        std::vector<std::string> errors;
        // Close: feasible, and the closed satellite is gone (before the VND).
        if (context.open.size() >= 2) {
            for (int s : context.open) {
                Solution daughter;
                kick.close_satellite(mother, tour, s, daughter);
                CHECK(validate(instance, daughter, errors));
                const std::vector<int> open = used_satellites(daughter);
                CHECK(std::find(open.begin(), open.end(), s) == open.end());
            }
        }
        // Open: either null (Split did not use s') or feasible and using s'.
        for (int s : kick.open_candidates(context)) {
            CHECK(!std::binary_search(context.open.begin(), context.open.end(), s));
            Solution daughter;
            ++opens;
            if (!kick.open_satellite(context, s, daughter)) {
                ++nulls;
                continue;
            }
            CHECK(validate(instance, daughter, errors));
            const std::vector<int> open = used_satellites(daughter);
            CHECK(std::find(open.begin(), open.end(), s) != open.end());
        }
    }
    std::printf("satellite kicks on the ls optima: every close feasible and without s; "
                "%lld open kicks, %lld null, the others feasible and using s'\n", opens, nulls);
}

/** @brief M5: the metaheuristic with the kick (m = 1), its counters, and m = 0 equal to the paper. */
void test_meta_with_kick() {
    MetaConfig sat;
    sat.perturb = "sat";
    sat.max_daughters = 300;
    for (const char* name : {"STTRP-25-10-1-rd", "STTRP-100-20-2-rd", "STTRP-200-10-2-c"}) {
        const Instance instance = load_or_fail(public_path(name));
        MetaStats stats;
        const Solution result = run_limited(instance, sat, 5, stats);
        std::vector<std::string> errors;
        CHECK(validate(instance, result, errors));
        CHECK(stats.final_cost <= stats.ls_cost);
        CHECK(stats.rejected == 0);
        // Counters: each kick slot is a kick daughter or a fallback; one slot per generation (m = 1).
        CHECK(stats.daughters == stats.paper_daughters + stats.sat_daughters);
        CHECK(stats.sat_daughters + stats.kick_fallbacks == stats.generations);
        CHECK(stats.sat_daughters ==
              (stats.close_tried - stats.close_null) + (stats.open_tried - stats.open_null));
        CHECK(stats.close_null == 0);
        CHECK(stats.close_reverted <= stats.close_tried);
        CHECK(stats.open_reverted <= stats.open_tried - stats.open_null);
        CHECK(stats.close_accepted + stats.open_accepted <= stats.mother_updates);
        MetaStats again;
        CHECK(same_solution(result, run_limited(instance, sat, 5, again)));  // reproducible
        std::printf("SAT  %-18s ls %9.3f -> %9.3f  close %lld/%lld/%lld/%lld  open %lld/%lld/%lld/%lld "
                    "(tried/null/reverted/accepted)\n", name, stats.ls_cost, stats.final_cost,
                    stats.close_tried, stats.close_null, stats.close_reverted, stats.close_accepted,
                    stats.open_tried, stats.open_null, stats.open_reverted, stats.open_accepted);
    }
    // m = 0: the kick is never used, so the run is exactly the paper's.
    MetaConfig paper;
    paper.max_daughters = 300;
    MetaConfig none = sat;
    none.sat_daughters = 0;
    for (const char* name : {"STTRP-50-10-1-c", "STTRP-200-10-1-c"}) {
        const Instance instance = load_or_fail(public_path(name));
        MetaStats a, b;
        CHECK(same_solution(run_limited(instance, paper, 8, a), run_limited(instance, none, 8, b)));
        CHECK(b.sat_daughters == 0 && b.close_tried == 0 && b.open_tried == 0);
    }
}

// ------------------------------------------------------------------- pheromone

/** @brief M6: pheromone bounds, evaporation/deposit, probabilities, and the full run. */
void test_pheromone_sampler() {
    const Instance instance = load_or_fail(public_path("STTRP-100-20-1-rd"));
    const Solution mother = ls_solution(instance);
    const KickContext context = make_kick_context(instance, mother);
    PheromoneSampler sampler(instance, 1.0, 1.0, 0.1, 0.05, 1.0);
    // Starts at tau_max for every satellite.
    for (int k = 0; k < instance.num_satellites(); ++k) CHECK(sampler.tau(instance.satellite(k)) == 1.0);
    // 100 generations with the same mother: used satellites stay at tau_max, the others
    // evaporate as 0.9^g and stop at tau_min (bounds hold throughout).
    for (int g = 1; g <= 100; ++g) {
        sampler.end_of_generation(mother);
        for (int k = 0; k < instance.num_satellites(); ++k) {
            const int s = instance.satellite(k);
            const double tau = sampler.tau(s);
            CHECK(tau >= 0.05 && tau <= 1.0);
            const bool used = std::binary_search(context.open.begin(), context.open.end(), s);
            const double expected = used ? 1.0 : std::max(0.05, std::pow(0.9, g));
            CHECK(std::fabs(tau - expected) <= 1e-12);
        }
    }
    // The memory persists: a later different mother (e.g. after a restart) starts from these values.
    Solution other = mother;
    other.trips.front().satellite = context.open.front() == instance.satellite(0) ? instance.satellite(1) : instance.satellite(0);
    const double before = sampler.tau(other.trips.front().satellite);
    sampler.end_of_generation(other);
    CHECK(std::fabs(sampler.tau(other.trips.front().satellite) - (0.9 * before + 0.1)) <= 1e-12 ||
          before == 1.0);
    // Probabilities are a distribution.
    MainTourCache cache(instance, true);
    Rng rng(4);
    SatelliteKick kick(instance, cache, rng, sampler, 0.05, 0.10);
    const std::vector<int> candidates = kick.open_candidates(context);
    for (const std::vector<double>& probabilities :
         {sampler.close_probabilities(context), sampler.open_probabilities(context, candidates)}) {
        double total = 0.0;
        for (double q : probabilities) {
            CHECK(q >= 0.0);
            total += q;
        }
        if (!probabilities.empty()) CHECK(std::fabs(total - 1.0) <= 1e-12);
    }
    // Full metaheuristic with the pheromone sampler: feasible, never worse than ls, reproducible.
    MetaConfig config;
    config.perturb = "sat";
    config.sampler = "pheromone";
    config.max_daughters = 300;
    for (const char* name : {"STTRP-100-20-2-rd", "STTRP-200-10-1-c"}) {
        const Instance inst = load_or_fail(public_path(name));
        MetaStats stats, again;
        const Solution result = run_limited(inst, config, 6, stats);
        std::vector<std::string> errors;
        CHECK(validate(inst, result, errors));
        CHECK(stats.final_cost <= stats.ls_cost && stats.rejected == 0);
        CHECK(stats.sat_daughters + stats.kick_fallbacks == stats.generations);
        CHECK(same_solution(result, run_limited(inst, config, 6, again)));
        std::printf("PHER %-18s ls %9.3f -> %9.3f  close %lld/%lld/%lld/%lld  open %lld/%lld/%lld/%lld\n", name,
                    stats.ls_cost, stats.final_cost, stats.close_tried, stats.close_null, stats.close_reverted,
                    stats.close_accepted, stats.open_tried, stats.open_null, stats.open_reverted, stats.open_accepted);
    }
}

}  // namespace

void run_meta_tests() {
    test_concat_and_mutate();
    test_split_brute_force();
    test_split_of_local_optima();
    test_split_timing();
    test_meta_ils();
    test_meta_els();
    test_meta_exits();
    test_satellite_kicks();
    test_meta_with_kick();
    test_pheromone_sampler();
}

}  // namespace sttrpsd_test
