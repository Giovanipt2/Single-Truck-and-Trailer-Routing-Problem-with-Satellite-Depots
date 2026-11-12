/**
 * @file local_search_tests.cpp
 * @brief Session 2 tests: main-tour heuristic and local search moves.
 *
 * Main ideas:
 *  - main tour: the non-improved heuristic reproduces the greedy's tour, the
 *    improved one is never worse, and its quality is measured against the
 *    optimum obtained by enumerating every order (sets of up to 8 satellites);
 *  - delta property (the most important test): on random small instances and
 *    random feasible solutions, the incremental delta of hundreds of random
 *    moves of every neighbourhood equals evaluate(after) - evaluate(before).
 *    "after" is built by INDEPENDENT test code (copy the solution, edit it,
 *    rebuild the main tour), never by the apply_* functions under test;
 *  - edge cases of each move, built by hand;
 *  - descent: the cost never increases, the result is feasible, and at a local
 *    optimum a brute-force scan of all three neighbourhoods (full evaluate())
 *    finds no improving move.
 */
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "greedy.hpp"
#include "instance.hpp"
#include "local_search.hpp"
#include "main_tour.hpp"
#include "rng.hpp"
#include "solution.hpp"
#include "timer.hpp"

#include "test_support.hpp"

using namespace sttrpsd;

namespace sttrpsd_test {
namespace {

/** @brief The ten public instances (read-only, from the course submodule). */
const char* const kPublicInstances[] = {
    "STTRP-25-5-1-rd",  "STTRP-25-5-2-rd",  "STTRP-25-10-1-rd",  "STTRP-50-5-2-c",
    "STTRP-50-10-1-c",  "STTRP-50-10-2-c",  "STTRP-100-20-1-rd", "STTRP-100-20-2-rd",
    "STTRP-200-10-1-c", "STTRP-200-10-2-c"};

/** @brief Satellites that have at least one trip, sorted (the set S). */
std::vector<int> open_satellites(const Solution& solution) {
    std::vector<int> open;
    for (const Trip& trip : solution.trips) open.push_back(trip.satellite);
    std::sort(open.begin(), open.end());
    open.erase(std::unique(open.begin(), open.end()), open.end());
    return open;
}

/** @brief Optimal main-tour cost by enumerating every visiting order (small sets only). */
double optimal_main_tour_cost(const Instance& instance, std::vector<int> satellites) {
    std::sort(satellites.begin(), satellites.end());
    double best = main_tour_cost(instance, satellites);
    while (std::next_permutation(satellites.begin(), satellites.end())) {
        best = std::min(best, main_tour_cost(instance, satellites));
    }
    return best;
}


/** @brief Relative tolerance used to compare a delta with a full recomputation. */
bool close_enough(double a, double b, double scale) {
    return std::fabs(a - b) <= 1e-9 * std::max(1.0, std::fabs(scale));
}

/** @brief Uniform integer in [0, bound). */
int below(Rng& rng, int bound) { return static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(bound))); }

/** @brief Formats a double for JSON with full precision. */
std::string num(double value) {
    char buffer[40];
    std::snprintf(buffer, sizeof(buffer), "%.17g", value);
    return buffer;
}

/**
 * @brief Random small instance: p satellites, n customers, real coordinates and
 *        demands, non-contiguous ids listed in shuffled order in the file.
 */
Instance random_instance(Rng& rng, int p, int n) {
    // Distinct, non-contiguous ids: 7, 7+gap, ... then shuffled between nodes.
    std::vector<long long> ids;
    long long next = 7;
    for (int k = 0; k < 1 + p + n; ++k) {
        next += 1 + below(rng, 50);
        ids.push_back(next);
    }
    for (int k = static_cast<int>(ids.size()) - 1; k > 0; --k) std::swap(ids[size_t(k)], ids[size_t(below(rng, k + 1))]);
    const double capacity = 100.0;
    const auto node = [&](size_t k) {
        return "\"id\":" + std::to_string(ids[k]) + ",\"x\":" + num(100.0 * rng.uniform01()) +
               ",\"y\":" + num(100.0 * rng.uniform01());
    };
    std::string text = "{\"schema_version\":1,\"name\":\"random\",\"depot\":{" + node(0) + "},\"satellites\":[";
    for (int k = 0; k < p; ++k) text += std::string(k ? "," : "") + "{" + node(size_t(1 + k)) + "}";
    text += "],\"customers\":[";
    double total = 0.0;
    for (int k = 0; k < n; ++k) {
        const double demand = 1.0 + 59.0 * rng.uniform01();
        total += demand;
        text += std::string(k ? "," : "") + "{" + node(size_t(1 + p + k)) + ",\"demand\":" + num(demand) + "}";
    }
    text += "],\"truck_capacity\":" + num(capacity) + ",\"trailer_capacity\":" + num(total) +
            ",\"distance\":{\"type\":\"euclidean\"}}";
    Instance instance;
    std::string error;
    const bool ok = instance_from_text(text, instance, error);
    if (!ok) std::fprintf(stderr, "  random instance error: %s\n", error.c_str());
    CHECK(ok);
    return instance;
}

/**
 * @brief Random feasible solution: customers in random order, each put in a
 *        random fitting trip of a random satellite (or in a new trip there).
 */
Solution random_solution(const Instance& instance, Rng& rng) {
    const double limit = instance.truck_capacity() + capacity_tolerance(instance.truck_capacity());
    std::vector<int> customers;
    for (int k = 0; k < instance.num_customers(); ++k) customers.push_back(instance.customer(k));
    for (int k = static_cast<int>(customers.size()) - 1; k > 0; --k) std::swap(customers[size_t(k)], customers[size_t(below(rng, k + 1))]);
    // Only a random subset of satellites is used, so that some stay closed.
    const int used = 1 + below(rng, instance.num_satellites());
    Solution solution;
    std::vector<double> loads;
    for (int c : customers) {
        const int s = instance.satellite(below(rng, used));
        std::vector<int> candidates;
        for (size_t t = 0; t < solution.trips.size(); ++t) {
            if (solution.trips[t].satellite == s && loads[t] + instance.demand(c) <= limit) candidates.push_back(int(t));
        }
        if (candidates.empty() || below(rng, 4) == 0) {
            solution.trips.push_back(Trip{s, {c}});
            loads.push_back(instance.demand(c));
        } else {
            const size_t t = size_t(candidates[size_t(below(rng, int(candidates.size())))]);
            std::vector<int>& list = solution.trips[t].customers;
            list.insert(list.begin() + below(rng, int(list.size()) + 1), c);
            loads[t] += instance.demand(c);
        }
    }
    solution.main_tour = open_satellites(solution);
    return solution;
}

/** @brief Independent reference: the solution's main tour := main_tour(S), then full evaluate(). */
double reference_cost(const Instance& instance, Solution& solution, bool improve) {
    solution.main_tour = build_main_tour(instance, open_satellites(solution), improve).order;
    return evaluate(instance, solution);
}

/** @brief Independent 2-opt: reverse customers i..j (1-based) of trip t. */
Solution neighbour_two_opt(const Solution& base, int t, int i, int j) {
    Solution out = base;
    std::vector<int>& list = out.trips[size_t(t)].customers;
    std::reverse(list.begin() + (i - 1), list.begin() + j);
    return out;
}

/** @brief Independent relocate (same position conventions as RelocateMove). */
Solution neighbour_relocate(const Solution& base, int from_trip, int from_pos, int to_trip, int to_pos) {
    Solution out = base;
    std::vector<int>& from = out.trips[size_t(from_trip)].customers;
    const int c = from[size_t(from_pos - 1)];
    from.erase(from.begin() + (from_pos - 1));
    std::vector<int>& to = out.trips[size_t(to_trip)].customers;
    to.insert(to.begin() + (to_pos - 1), c);
    if (out.trips[size_t(from_trip)].customers.empty()) out.trips.erase(out.trips.begin() + from_trip);
    return out;
}

/** @brief Independent satellite change. */
Solution neighbour_resat(const Solution& base, int t, int satellite) {
    Solution out = base;
    out.trips[size_t(t)].satellite = satellite;
    return out;
}

/** @brief A deadline that never expires during a test. */
struct NoDeadline {
    Stopwatch clock;
    Deadline deadline{clock, 1e6};
};

/** @brief Checks that the tracked state agrees with a full recomputation. */
void check_state_consistent(const SearchState& state, bool improve) {
    const Instance& instance = *state.instance;
    std::vector<std::string> errors;
    const bool feasible = validate(instance, state.solution, errors);
    if (!feasible) std::fprintf(stderr, "  state infeasible: %s\n", errors.front().c_str());
    CHECK(feasible);
    CHECK(close_enough(state.total_cost, evaluate(instance, state.solution), state.total_cost));
    CHECK(state.open == open_satellites(state.solution));
    CHECK(state.solution.main_tour == build_main_tour(instance, state.open, improve).order);
    for (size_t t = 0; t < state.solution.trips.size(); ++t) {
        // Reordering real demands may change the last bits of the sum: compare with a tolerance.
        CHECK(close_enough(state.trip_load[t], trip_load(instance, state.solution.trips[t]),
                           instance.truck_capacity()));
    }
}

// ----------------------------------------------------------------- main tour

void test_main_tour_matches_greedy_and_improves() {
    for (const char* name : kPublicInstances) {
        const Instance instance = load_or_fail(public_path(name));
        const Solution greedy = build_greedy(instance);
        const std::vector<int> open = open_satellites(greedy);
        const MainTour plain = build_main_tour(instance, open, false);
        CHECK(plain.order == greedy.main_tour);  // "main" off = Session 1 rule
        CHECK(plain.cost == main_tour_cost(instance, greedy.main_tour));
        const MainTour improved = build_main_tour(instance, open, true);
        CHECK(improved.cost <= plain.cost);
        CHECK(improved.cost == main_tour_cost(instance, improved.order));  // exact cost
        std::vector<int> sorted = improved.order;
        std::sort(sorted.begin(), sorted.end());
        CHECK(sorted == open);  // same satellites, each once
    }
}

void test_main_tour_cache() {
    const Instance instance = load_or_fail(public_path("STTRP-50-10-1-c"));
    MainTourCache cache(instance, true);
    const std::vector<int> set = {instance.satellite(1), instance.satellite(4), instance.satellite(7)};
    const MainTour& first = cache.get(set);
    const double cost = first.cost;
    CHECK(cache.size() == 1);
    CHECK(cache.get(set).cost == cost && cache.size() == 1);  // second call: cache hit
    CHECK(cost == build_main_tour(instance, set, true).cost);
    cache.get({instance.satellite(1), instance.satellite(4)});
    CHECK(cache.size() == 2);
}

/**
 * @brief Quality of the heuristic against exhaustive enumeration.
 *
 * Random subsets of 1..8 satellites of every public instance (fixed seed).
 * The heuristic can never beat the optimum (that would be a bug); how often
 * it matches and the worst relative gap are printed, not asserted.
 */
void test_main_tour_quality_against_enumeration() {
    Rng rng(2026);
    int sets = 0, matches = 0;
    double worst_gap = 0.0, sum_gap = 0.0;
    for (const char* name : kPublicInstances) {
        const Instance instance = load_or_fail(public_path(name));
        const int p = instance.num_satellites();
        for (int size = 1; size <= std::min(8, p); ++size) {
            for (int repeat = 0; repeat < 15; ++repeat) {
                // Random subset of `size` satellites (partial Fisher-Yates shuffle).
                std::vector<int> all;
                for (int k = 0; k < p; ++k) all.push_back(instance.satellite(k));
                for (int i = 0; i < size; ++i) {
                    const int j = i + static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(p - i)));
                    std::swap(all[static_cast<size_t>(i)], all[static_cast<size_t>(j)]);
                }
                std::vector<int> subset(all.begin(), all.begin() + size);
                std::sort(subset.begin(), subset.end());
                const double heuristic = build_main_tour(instance, subset, true).cost;
                const double optimum = optimal_main_tour_cost(instance, subset);
                CHECK(heuristic >= optimum - 1e-9 * std::max(1.0, optimum));
                const double gap = optimum > 0.0 ? heuristic / optimum - 1.0 : 0.0;
                ++sets;
                if (gap <= 1e-12) ++matches;
                worst_gap = std::max(worst_gap, gap);
                sum_gap += gap;
            }
        }
    }
    std::printf("main tour vs enumeration: %d sets of 1..8 satellites, %d optimal (%.1f%%), "
                "mean gap %.3f%%, worst gap %.3f%%\n",
                sets, matches, 100.0 * matches / sets, 100.0 * sum_gap / sets, 100.0 * worst_gap);
}


// ------------------------------------------------------------- delta property

/**
 * @brief The incremental delta equals evaluate(after) - evaluate(before).
 *
 * 60 random instances (p in 1..6, n in 1..15), random feasible starting
 * solutions, 60 random moves per instance across the three neighbourhoods.
 * Half of the moves are also applied, so later moves start from many
 * different states (emptied trips, closed and reopened satellites).
 */
void test_delta_property() {
    Rng rng(12345);
    int checked[3] = {0, 0, 0};
    int rejected_capacity = 0;
    for (int trial = 0; trial < 60; ++trial) {
        const Instance instance = random_instance(rng, 1 + below(rng, 6), 1 + below(rng, 15));
        const bool improve = below(rng, 2) == 0;
        MainTourCache cache(instance, improve);
        SearchState state = make_search_state(instance, random_solution(instance, rng), cache);
        check_state_consistent(state, improve);
        for (int step = 0; step < 60; ++step) {
            const std::vector<Trip>& trips = state.solution.trips;
            const int t = below(rng, int(trips.size()));
            const int k = int(trips[size_t(t)].customers.size());
            const double before = evaluate(instance, state.solution);
            const int kind = below(rng, 3);
            Solution after;
            double delta = 0.0;
            bool apply_it = below(rng, 2) == 0;
            if (kind == 0) {
                if (k < 2) continue;
                TwoOptMove move;
                move.trip = t;
                move.i = 1 + below(rng, k - 1);
                move.j = move.i + 1 + below(rng, k - move.i);
                move.delta = delta = delta_two_opt(state, move);
                after = neighbour_two_opt(state.solution, t, move.i, move.j);
                CHECK(close_enough(delta, reference_cost(instance, after, improve) - before, before));
                if (apply_it) apply_two_opt(state, move);
            } else if (kind == 1) {
                RelocateMove move;
                move.from_trip = t;
                move.from_pos = 1 + below(rng, k);
                move.to_trip = below(rng, int(trips.size()));
                const int kb = move.to_trip == t ? k - 1 : int(trips[size_t(move.to_trip)].customers.size());
                move.to_pos = 1 + below(rng, kb + 1);
                if (move.to_trip == t && move.to_pos == move.from_pos) continue;
                after = neighbour_relocate(state.solution, t, move.from_pos, move.to_trip, move.to_pos);
                // The capacity check agrees with the full validation of the neighbour.
                std::vector<std::string> errors;
                const bool fits = relocate_fits(state, move);
                CHECK(fits == validate(instance, after, errors));
                if (!fits) {
                    ++rejected_capacity;
                    continue;
                }
                move.delta = delta = delta_relocate(state, move);
                CHECK(close_enough(delta, reference_cost(instance, after, improve) - before, before));
                if (apply_it) apply_relocate(state, move);
            } else {
                if (instance.num_satellites() < 2) continue;
                ResatMove move;
                move.trip = t;
                do {
                    move.new_satellite = instance.satellite(below(rng, instance.num_satellites()));
                } while (move.new_satellite == trips[size_t(t)].satellite);
                move.delta = delta = delta_resat(state, move);
                after = neighbour_resat(state.solution, t, move.new_satellite);
                CHECK(close_enough(delta, reference_cost(instance, after, improve) - before, before));
                if (apply_it) apply_resat(state, move);
            }
            ++checked[kind];
            if (apply_it) {
                // The state reached by apply_* is exactly the independent neighbour.
                CHECK(state.solution.trips.size() == after.trips.size());
                for (size_t x = 0; x < after.trips.size() && x < state.solution.trips.size(); ++x) {
                    CHECK(state.solution.trips[x].satellite == after.trips[x].satellite);
                    CHECK(state.solution.trips[x].customers == after.trips[x].customers);
                }
                CHECK(state.solution.main_tour == after.main_tour);
                check_state_consistent(state, improve);
            }
        }
    }
    std::printf("delta property: %d 2-opt, %d relocate, %d resat moves checked against evaluate() "
                "(%d relocations rejected by capacity)\n",
                checked[0], checked[1], checked[2], rejected_capacity);
    CHECK(checked[0] > 300 && checked[1] > 300 && checked[2] > 300);
}

// ----------------------------------------------------------------- edge cases

/**
 * @brief Hand-made instance for the edge cases (QV = 10, euclidean).
 *
 * depot 0 (0,0); satellites 1 (10,0), 2 (20,0), 3 (10,10);
 * customers 11 (12,0) q=7, 12 (13,0) q=3, 13 (11,1) q=4, 14 (21,0) q=1,
 *           15 (22,0) q=1, 16 (23,0) q=1.
 * Only the customers listed in @p used are included, so that each test
 * solution serves every customer of its instance.
 */
Instance edge_instance(const std::vector<long long>& used) {
    struct Customer { long long id; int x, y, demand; };
    const Customer all[] = {{11, 12, 0, 7}, {12, 13, 0, 3}, {13, 11, 1, 4},
                            {14, 21, 0, 1}, {15, 22, 0, 1}, {16, 23, 0, 1}};
    std::string customers;
    for (const Customer& c : all) {
        if (std::find(used.begin(), used.end(), c.id) == used.end()) continue;
        customers += std::string(customers.empty() ? "" : ",") + "{\"id\":" + std::to_string(c.id) +
                     ",\"x\":" + std::to_string(c.x) + ",\"y\":" + std::to_string(c.y) +
                     ",\"demand\":" + std::to_string(c.demand) + "}";
    }
    const std::string text =
        "{\"schema_version\":1,\"name\":\"edges\",\"depot\":{\"id\":0,\"x\":0,\"y\":0},"
        "\"satellites\":[{\"id\":1,\"x\":10,\"y\":0},{\"id\":2,\"x\":20,\"y\":0},{\"id\":3,\"x\":10,\"y\":10}],"
        "\"customers\":[" + customers + "],"
        "\"truck_capacity\":10,\"trailer_capacity\":10,\"distance\":{\"type\":\"euclidean\"}}";
    Instance instance;
    std::string error;
    const bool ok = instance_from_text(text, instance, error);
    if (!ok) std::fprintf(stderr, "  edge instance error: %s\n", error.c_str());
    CHECK(ok);
    return instance;
}

/** @brief Builds a solution from original ids: trips = {satellite, customers...}. */
Solution solution_of(const Instance& instance, const std::vector<std::vector<long long>>& trips) {
    Solution solution;
    for (const auto& trip : trips) {
        Trip t;
        t.satellite = instance.dense_index(trip[0]);
        for (size_t k = 1; k < trip.size(); ++k) t.customers.push_back(instance.dense_index(trip[k]));
        solution.trips.push_back(t);
    }
    solution.main_tour = open_satellites(solution);
    return solution;
}

/** @brief Delta of a relocate equals the independent recomputation (and returns it). */
double check_relocate(SearchState& state, int from_trip, int from_pos, int to_trip, int to_pos) {
    RelocateMove move{from_trip, from_pos, to_trip, to_pos, 0.0};
    move.delta = delta_relocate(state, move);
    Solution after = neighbour_relocate(state.solution, from_trip, from_pos, to_trip, to_pos);
    const double before = evaluate(*state.instance, state.solution);
    CHECK(close_enough(move.delta, reference_cost(*state.instance, after, true) - before, before));
    return move.delta;
}

void test_two_opt_edges() {
    NoDeadline time;
    // Trips of 1 and 2 customers: the only 2-opt candidate would be (1, k), skipped.
    {
        const Instance instance = edge_instance({11, 14, 15});
        MainTourCache cache(instance, true);
        const SearchState state = make_search_state(instance, solution_of(instance, {{1, 11}, {2, 14, 15}}), cache);
        CHECK(best_two_opt(state, time.deadline).trip < 0);
    }
    // Trip of 3 customers in a bad order: 2-opt finds the improving reversal.
    {
        const Instance instance = edge_instance({14, 15, 16});
        MainTourCache cache(instance, true);
        SearchState state = make_search_state(instance, solution_of(instance, {{2, 16, 14, 15}}), cache);
        const TwoOptMove move = best_two_opt(state, time.deadline);
        CHECK(move.trip == 0 && !(move.i == 1 && move.j == 3));
        CHECK(move.delta < 0.0);
        Solution after = neighbour_two_opt(state.solution, 0, move.i, move.j);
        const double before = evaluate(instance, state.solution);
        CHECK(close_enough(move.delta, reference_cost(instance, after, true) - before, before));
        apply_two_opt(state, move);
        check_state_consistent(state, true);
    }
}

void test_relocate_edges() {
    const int s1 = 1, s2 = 2;  // satellites 1, 2, 3 are dense indices 1, 2, 3
    // Capacity: trip {11} has load 7. Adding 12 (q=3) gives exactly QV = 10: accepted.
    // Adding 13 (q=4) gives 11 > 10: rejected.
    {
        const Instance instance = edge_instance({11, 12, 13});
        MainTourCache cache(instance, true);
        SearchState state = make_search_state(instance, solution_of(instance, {{1, 11}, {1, 12}, {1, 13}}), cache);
        CHECK(relocate_fits(state, RelocateMove{1, 1, 0, 2, 0.0}));   // 7 + 3 = 10
        CHECK(!relocate_fits(state, RelocateMove{2, 1, 0, 2, 0.0}));  // 7 + 4 = 11
        // Emptying trip {12} while satellite 1 keeps other trips: no main-tour term.
        const double delta = check_relocate(state, 1, 1, 0, 2);
        const Instance& in = instance;
        const int c11 = in.dense_index(11), c12 = in.dense_index(12);
        CHECK(close_enough(delta, (in.distance(c11, c12) + in.distance(c12, s1) - in.distance(c11, s1)) -
                                      2.0 * in.distance(s1, c12), 1.0));
        apply_relocate(state, RelocateMove{1, 1, 0, 2, delta});
        CHECK(state.solution.trips.size() == 2 && state.open == std::vector<int>{s1});
        check_state_consistent(state, true);
        // The best relocate never proposes an over-capacity move.
        NoDeadline time;
        const RelocateMove best = best_relocate(state, time.deadline);
        if (best.from_trip >= 0) CHECK(relocate_fits(state, best));
    }
    // Relocate inside the same trip.
    {
        const Instance instance = edge_instance({14, 15, 16});
        MainTourCache cache(instance, true);
        // Route 20 -> 22 -> 21 -> 23 -> 20 (length 8); moving 14 (x=21) to the front gives 6.
        SearchState state = make_search_state(instance, solution_of(instance, {{2, 15, 14, 16}}), cache);
        const double delta = check_relocate(state, 0, 2, 0, 1);
        CHECK(close_enough(delta, -2.0, 1.0));
        apply_relocate(state, RelocateMove{0, 2, 0, 1, delta});
        CHECK(state.solution.trips[0].customers ==
              (std::vector<int>{instance.dense_index(14), instance.dense_index(15), instance.dense_index(16)}));
        check_state_consistent(state, true);
    }
    // Emptying the last trip of satellite 2 closes it: the delta includes the main-tour term.
    {
        const Instance instance = edge_instance({11, 12});
        MainTourCache cache(instance, true);
        SearchState state = make_search_state(instance, solution_of(instance, {{1, 11}, {2, 12}}), cache);
        CHECK(state.open == (std::vector<int>{s1, s2}));
        const double delta = check_relocate(state, 1, 1, 0, 2);
        const double tour_term = cache.get({s1}).cost - cache.get({s1, s2}).cost;
        CHECK(tour_term < 0.0);
        apply_relocate(state, RelocateMove{1, 1, 0, 2, delta});
        CHECK(state.open == std::vector<int>{s1} && state.solution.main_tour == std::vector<int>{s1});
        check_state_consistent(state, true);
    }
}

void test_resat_edges() {
    const int s1 = 1, s2 = 2, s3 = 3;  // satellites 1, 2, 3 are dense indices 1, 2, 3
    const auto check_resat = [&](SearchState& state, int trip, int satellite,
                                 const std::vector<int>& expected_open) {
        ResatMove move{trip, satellite, 0.0};
        move.delta = delta_resat(state, move);
        Solution after = neighbour_resat(state.solution, trip, satellite);
        const double before = evaluate(*state.instance, state.solution);
        CHECK(close_enough(move.delta, reference_cost(*state.instance, after, true) - before, before));
        apply_resat(state, move);
        CHECK(state.open == expected_open);
        check_state_consistent(state, true);
    };
    {  // Opening a new satellite (3) while satellite 1 keeps a trip.
        const Instance instance = edge_instance({11, 13});
        MainTourCache cache(instance, true);
        SearchState state = make_search_state(instance, solution_of(instance, {{1, 11}, {1, 13}}), cache);
        check_resat(state, 1, s3, {s1, s3});
    }
    {  // Closing the origin: the only trip of satellite 2 moves to satellite 1 (already open).
        const Instance instance = edge_instance({11, 14});
        MainTourCache cache(instance, true);
        SearchState state = make_search_state(instance, solution_of(instance, {{1, 11}, {2, 14}}), cache);
        check_resat(state, 1, s1, {s1});
    }
    {  // To a satellite already on the tour, origin keeps a trip: S unchanged, no tour term.
        const Instance instance = edge_instance({11, 14, 15});
        MainTourCache cache(instance, true);
        SearchState state =
            make_search_state(instance, solution_of(instance, {{1, 11}, {1, 14}, {2, 15}}), cache);
        const double main_before = state.main_cost;
        check_resat(state, 1, s2, {s1, s2});
        CHECK(state.main_cost == main_before);
    }
}

// -------------------------------------------------------------------- descent

/**
 * @brief Brute force: smallest cost over ALL neighbours of the three
 *        neighbourhoods, each built independently and fully evaluated.
 */
double best_neighbour_cost(const Instance& instance, const Solution& solution, const LocalSearchOps& ops) {
    const double limit = instance.truck_capacity() + capacity_tolerance(instance.truck_capacity());
    double best = 1e300;
    const int trips = int(solution.trips.size());
    for (int t = 0; t < trips; ++t) {
        const int k = int(solution.trips[size_t(t)].customers.size());
        if (ops.two_opt) {
            for (int i = 1; i <= k; ++i) {
                for (int j = i + 1; j <= k; ++j) {
                    Solution n = neighbour_two_opt(solution, t, i, j);
                    best = std::min(best, reference_cost(instance, n, ops.main));
                }
            }
        }
        if (ops.relocate) {
            for (int from = 1; from <= k; ++from) {
                const int c = solution.trips[size_t(t)].customers[size_t(from - 1)];
                for (int b = 0; b < trips; ++b) {
                    if (b != t && trip_load(instance, solution.trips[size_t(b)]) + instance.demand(c) > limit) continue;
                    const int kb = b == t ? k - 1 : int(solution.trips[size_t(b)].customers.size());
                    for (int to = 1; to <= kb + 1; ++to) {
                        Solution n = neighbour_relocate(solution, t, from, b, to);
                        best = std::min(best, reference_cost(instance, n, ops.main));
                    }
                }
            }
        }
        if (ops.resat) {
            for (int s = 0; s < instance.num_satellites(); ++s) {
                if (instance.satellite(s) == solution.trips[size_t(t)].satellite) continue;
                Solution n = neighbour_resat(solution, t, instance.satellite(s));
                best = std::min(best, reference_cost(instance, n, ops.main));
            }
        }
    }
    return best;
}

void test_descent() {
    Rng rng(777);
    int optima = 0;
    for (int trial = 0; trial < 40; ++trial) {
        const Instance instance = random_instance(rng, 1 + below(rng, 5), 2 + below(rng, 11));
        LocalSearchOps ops;
        ops.main = below(rng, 2) == 0;  // both main-tour variants
        const Solution start = (trial % 2 == 0) ? build_greedy(instance) : random_solution(instance, rng);
        std::vector<double> costs;
        LocalSearchStats stats;
        NoDeadline time;
        const Solution result = local_search(instance, start, time.deadline, ops, stats,
                                             [&](double cost) { costs.push_back(cost); });
        std::vector<std::string> errors;
        CHECK(validate(instance, result, errors));
        const double final_cost = evaluate(instance, result);
        CHECK(close_enough(stats.tracked_cost, final_cost, final_cost));
        // From the greedy, main_tour(S) starts from the greedy's own nearest-neighbour tour and
        // only improves it, so the result is never worse. (From a random start this is not
        // guaranteed: its arbitrary main tour is replaced by the heuristic's.)
        if (trial % 2 == 0) CHECK(final_cost <= stats.start_cost + 1e-9 * std::max(1.0, stats.start_cost));
        for (size_t k = 1; k < costs.size(); ++k) CHECK(costs[k] < costs[k - 1]);  // strictly decreasing
        CHECK(stats.stop_reason == "local_optimum");
        CHECK(stats.iterations == stats.moves_two_opt + stats.moves_relocate + stats.moves_resat + 1);
        // No neighbour of the result is better by more than eps.
        const double eps = 1e-9 * std::max(1.0, final_cost);
        CHECK(best_neighbour_cost(instance, result, ops) >= final_cost - 2.0 * eps);
        ++optima;
        // Deterministic: a second run gives the same solution.
        LocalSearchStats again;
        const Solution second = local_search(instance, start, time.deadline, ops, again, {});
        CHECK(evaluate(instance, second) == final_cost && second.main_tour == result.main_tour);
    }
    // From the greedy, "main" can only lower the main tour, so the result is never worse.
    for (const char* name : {"STTRP-25-10-1-rd", "STTRP-50-5-2-c"}) {
        const Instance instance = load_or_fail(public_path(name));
        const Solution greedy = build_greedy(instance);
        LocalSearchStats stats;
        NoDeadline time;
        const Solution result = local_search(instance, greedy, time.deadline, LocalSearchOps(), stats, {});
        std::vector<std::string> errors;
        CHECK(validate(instance, result, errors));
        CHECK(evaluate(instance, result) <= evaluate(instance, greedy));
        CHECK(close_enough(stats.tracked_cost, evaluate(instance, result), stats.tracked_cost));
    }
    std::printf("descent: %d local optima confirmed by brute force\n", optima);
}

void test_descent_deadline_and_ops() {
    // An already expired deadline: the main tour is re-optimised, nothing else.
    const Instance instance = load_or_fail(public_path("STTRP-200-10-1-c"));
    const Solution greedy = build_greedy(instance);
    const Stopwatch clock;
    const Deadline expired(clock, 0.2);  // margin = whole limit: budget 0
    LocalSearchStats stats;
    const Solution result = local_search(instance, greedy, expired, LocalSearchOps(), stats, {});
    std::vector<std::string> errors;
    CHECK(validate(instance, result, errors));
    CHECK(stats.stop_reason == "deadline");
    CHECK(stats.moves_two_opt + stats.moves_relocate + stats.moves_resat == 0);
    CHECK(evaluate(instance, result) <= evaluate(instance, greedy));

    // --ops parsing.
    LocalSearchOps ops;
    std::string error;
    CHECK(LocalSearchOps::parse("resat,main", ops, error) && ops.main && ops.resat && !ops.two_opt &&
          !ops.relocate);
    CHECK(ops.to_string() == "main,resat");  // canonical (VND) order
    CHECK(LocalSearchOps().to_string() == "main,2opt,relocate,resat");
    CHECK(!LocalSearchOps::parse("", ops, error));
    CHECK(!LocalSearchOps::parse("main,,2opt", ops, error));
    CHECK(!LocalSearchOps::parse("swap", ops, error));
    CHECK(!LocalSearchOps::parse("2opt,2opt", ops, error));
}

}  // namespace

void run_local_search_tests() {
    test_main_tour_matches_greedy_and_improves();
    test_main_tour_cache();
    test_main_tour_quality_against_enumeration();
    test_delta_property();
    test_two_opt_edges();
    test_relocate_edges();
    test_resat_edges();
    test_descent();
    test_descent_deadline_and_ops();
}

}  // namespace sttrpsd_test
