/**
 * @file local_search.cpp
 * @brief Implementation of the three neighbourhoods and of the VND loop.
 *
 * Each neighbourhood has the same three pieces: delta_*() (only the arcs that
 * change), best_*() (scan every move, keep the smallest delta, ties: first
 * found) and apply_*() (modify the solution and keep the state consistent).
 * See local_search.hpp for the formulas and the feasibility invariants.
 */
#include "local_search.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>

namespace sttrpsd {
namespace {

/** @brief Index helper for std::vector (avoids repeated static_casts). */
inline size_t at(int i) { return static_cast<size_t>(i); }

/** @brief Number of customers of a trip, as an int. */
inline int size_of(const Trip& trip) { return static_cast<int>(trip.customers.size()); }

/**
 * @brief Node at position @p q of the route of @p trip once the customer at
 *        position @p removed has been taken out (positions 0..k-1+1).
 */
int route_node_without(const Trip& trip, int removed, int q) {
    const int k = size_of(trip);
    if (q == 0 || q == k) return trip.satellite;  // the shorter route has k-1 customers
    const int index = (q - 1 < removed - 1) ? q - 1 : q;  // skip the removed customer
    return trip.customers[at(index)];
}

/** @brief S with @p removed taken out and @p added put in (-1 = none), kept sorted. */
std::vector<int> changed_set(const std::vector<int>& open, int removed, int added) {
    std::vector<int> set;
    for (int s : open) {
        if (s != removed) set.push_back(s);
    }
    if (added >= 0) set.insert(std::lower_bound(set.begin(), set.end(), added), added);
    return set;
}

/** @brief main_cost(S') - main_cost(S) for S' = S - {removed} + {added} (-1 = none). */
double main_cost_change(const SearchState& state, int removed, int added) {
    if (removed < 0 && added < 0) return 0.0;
    return state.cache->get(changed_set(state.open, removed, added)).cost - state.main_cost;
}

/** @brief Recomputes S from trips_at and sets the main tour to main_tour(S). */
void refresh_open_set(SearchState& state) {
    state.open.clear();
    for (int k = 0; k < state.instance->num_satellites(); ++k) {
        const int s = state.instance->satellite(k);
        if (state.trips_at[at(s)] > 0) state.open.push_back(s);
    }
    const MainTour& tour = state.cache->get(state.open);
    state.solution.main_tour = tour.order;
    state.main_cost = tour.cost;
}

/** @brief Largest load a trip may carry: QV plus the scorer's tolerance. */
double capacity_limit(const Instance& instance) {
    return instance.truck_capacity() + capacity_tolerance(instance.truck_capacity());
}

/** @brief Relocate, removal part: d(p,c) + d(c,n) - d(p,n) (= 2 d(s,c) if c is alone). */
double removal_gain(const SearchState& state, int from_trip, int from_pos) {
    const Trip& a = state.solution.trips[at(from_trip)];
    const int p = route_node(a, from_pos - 1), c = route_node(a, from_pos),
              n = route_node(a, from_pos + 1);
    const Instance& in = *state.instance;
    return in.distance(p, c) + in.distance(c, n) - in.distance(p, n);
}

/**
 * @brief Relocate, main-tour part when the customer leaves trip A for ANOTHER trip:
 *        nonzero only if A has a single customer and is the last trip of its satellite.
 */
double closing_term(const SearchState& state, int from_trip) {
    const Trip& a = state.solution.trips[at(from_trip)];
    if (size_of(a) > 1 || state.trips_at[at(a.satellite)] > 1) return 0.0;
    return main_cost_change(state, a.satellite, -1);
}

/** @brief Relocate, insertion part: d(u,c) + d(c,v) - d(u,v). */
double insertion_cost(const SearchState& state, const RelocateMove& move) {
    const Trip& a = state.solution.trips[at(move.from_trip)];
    const Trip& b = state.solution.trips[at(move.to_trip)];
    const int c = route_node(a, move.from_pos);
    int u, v;
    if (move.to_trip == move.from_trip) {
        u = route_node_without(a, move.from_pos, move.to_pos - 1);
        v = route_node_without(a, move.from_pos, move.to_pos);
    } else {
        u = route_node(b, move.to_pos - 1);
        v = route_node(b, move.to_pos);
    }
    const Instance& in = *state.instance;
    return in.distance(u, c) + in.distance(c, v) - in.distance(u, v);
}

}  // namespace

// ------------------------------------------------------------------- options

std::string LocalSearchOps::to_string() const {
    std::string text;
    const auto add = [&](bool enabled, const char* name) {
        if (!enabled) return;
        if (!text.empty()) text += ",";
        text += name;
    };
    add(main, "main");
    add(two_opt, "2opt");
    add(relocate, "relocate");
    add(resat, "resat");
    return text;
}

bool LocalSearchOps::parse(const std::string& text, LocalSearchOps& ops, std::string& error) {
    LocalSearchOps result;
    result.main = result.two_opt = result.relocate = result.resat = false;
    size_t start = 0;
    int count = 0;
    while (true) {
        const size_t comma = text.find(',', start);
        const std::string item = text.substr(start, comma == std::string::npos ? std::string::npos
                                                                                : comma - start);
        bool* flag = nullptr;
        if (item == "main") flag = &result.main;
        else if (item == "2opt") flag = &result.two_opt;
        else if (item == "relocate") flag = &result.relocate;
        else if (item == "resat") flag = &result.resat;
        if (flag == nullptr) {
            error = "unknown --ops item '" + item + "' (expected main, 2opt, relocate, resat)";
            return false;
        }
        if (*flag) {
            error = "--ops item '" + item + "' given twice";
            return false;
        }
        *flag = true;
        ++count;
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    ops = result;
    return count > 0;
}

// --------------------------------------------------------------------- state

int route_node(const Trip& trip, int i) {
    const int k = size_of(trip);
    return (i == 0 || i == k + 1) ? trip.satellite : trip.customers[at(i - 1)];
}

SearchState make_search_state(const Instance& instance, const Solution& start, MainTourCache& cache) {
    SearchState state;
    state.instance = &instance;
    state.cache = &cache;
    state.solution = start;
    state.trips_at.assign(at(instance.num_nodes()), 0);
    for (const Trip& trip : state.solution.trips) {
        state.trip_load.push_back(trip_load(instance, trip));
        ++state.trips_at[at(trip.satellite)];
    }
    refresh_open_set(state);  // main tour := main_tour(S)
    state.total_cost = evaluate(instance, state.solution);
    return state;
}

// ----------------------------------------------------------- 1. 2-opt (intra)

double delta_two_opt(const SearchState& state, const TwoOptMove& move) {
    const Trip& trip = state.solution.trips[at(move.trip)];
    const int a = route_node(trip, move.i - 1), b = route_node(trip, move.i);
    const int c = route_node(trip, move.j), d = route_node(trip, move.j + 1);
    const Instance& in = *state.instance;
    return in.distance(a, c) + in.distance(b, d) - in.distance(a, b) - in.distance(c, d);
}

TwoOptMove best_two_opt(const SearchState& state, const Deadline& deadline) {
    TwoOptMove best;
    for (int t = 0; t < static_cast<int>(state.solution.trips.size()); ++t) {
        if (deadline.expired()) return TwoOptMove();  // interrupted scan: no move
        const int k = size_of(state.solution.trips[at(t)]);
        TwoOptMove move;
        move.trip = t;
        for (move.i = 1; move.i < k; ++move.i) {
            for (move.j = move.i + 1; move.j <= k; ++move.j) {
                if (move.i == 1 && move.j == k) continue;  // whole trip reversed: delta = 0
                move.delta = delta_two_opt(state, move);
                if (best.trip < 0 || move.delta < best.delta) best = move;
            }
        }
    }
    return best;
}

void apply_two_opt(SearchState& state, const TwoOptMove& move) {
    std::vector<int>& customers = state.solution.trips[at(move.trip)].customers;
    std::reverse(customers.begin() + (move.i - 1), customers.begin() + move.j);
    state.total_cost += move.delta;  // same customers, same load: nothing else changes
}

// --------------------------------------------------------------- 2. relocate

bool relocate_fits(const SearchState& state, const RelocateMove& move) {
    if (move.to_trip == move.from_trip) return true;  // same trip: load unchanged
    const int c = route_node(state.solution.trips[at(move.from_trip)], move.from_pos);
    return state.trip_load[at(move.to_trip)] + state.instance->demand(c) <=
           capacity_limit(*state.instance);
}

double delta_relocate(const SearchState& state, const RelocateMove& move) {
    const double closing = move.to_trip == move.from_trip ? 0.0 : closing_term(state, move.from_trip);
    return insertion_cost(state, move) - removal_gain(state, move.from_trip, move.from_pos) + closing;
}

RelocateMove best_relocate(const SearchState& state, const Deadline& deadline) {
    RelocateMove best;
    const int trips = static_cast<int>(state.solution.trips.size());
    for (int a = 0; a < trips; ++a) {
        const int ka = size_of(state.solution.trips[at(a)]);
        for (int from = 1; from <= ka; ++from) {
            if (deadline.expired()) return RelocateMove();  // interrupted scan: no move
            // The removal part and the main-tour part do not depend on the destination.
            const double removal = removal_gain(state, a, from);
            const double closing_if_leaves = closing_term(state, a);
            for (int b = 0; b < trips; ++b) {
                RelocateMove move;
                move.from_trip = a;
                move.from_pos = from;
                move.to_trip = b;
                if (!relocate_fits(state, move)) continue;  // capacity checked first
                const double closing = (b == a) ? 0.0 : closing_if_leaves;
                const int kb = (b == a) ? ka - 1 : size_of(state.solution.trips[at(b)]);
                for (move.to_pos = 1; move.to_pos <= kb + 1; ++move.to_pos) {
                    if (b == a && move.to_pos == from) continue;  // its current place
                    move.delta = insertion_cost(state, move) - removal + closing;
                    if (best.from_trip < 0 || move.delta < best.delta) best = move;
                }
            }
        }
    }
    return best;
}

void apply_relocate(SearchState& state, const RelocateMove& move) {
    std::vector<Trip>& trips = state.solution.trips;
    std::vector<int>& from = trips[at(move.from_trip)].customers;
    const int c = from[at(move.from_pos - 1)];
    state.total_cost += move.delta;
    from.erase(from.begin() + (move.from_pos - 1));
    if (move.to_trip == move.from_trip) {
        from.insert(from.begin() + (move.to_pos - 1), c);  // same trip: same load
        return;
    }
    std::vector<int>& to = trips[at(move.to_trip)].customers;
    to.insert(to.begin() + (move.to_pos - 1), c);
    // Loads are recomputed exactly (no drift from repeated additions).
    state.trip_load[at(move.to_trip)] = trip_load(*state.instance, trips[at(move.to_trip)]);
    state.trip_load[at(move.from_trip)] = trip_load(*state.instance, trips[at(move.from_trip)]);
    if (!trips[at(move.from_trip)].customers.empty()) return;

    // Trip A is empty: delete it; its satellite may leave S.
    const int satellite = trips[at(move.from_trip)].satellite;
    trips.erase(trips.begin() + move.from_trip);
    state.trip_load.erase(state.trip_load.begin() + move.from_trip);
    if (--state.trips_at[at(satellite)] == 0) refresh_open_set(state);
}

// ------------------------------------------------------ 3. satellite change

double delta_resat(const SearchState& state, const ResatMove& move) {
    const Trip& trip = state.solution.trips[at(move.trip)];
    const int s = trip.satellite, t = move.new_satellite;
    const int first = trip.customers.front(), last = trip.customers.back();
    const Instance& in = *state.instance;
    const double arcs =
        in.distance(t, first) + in.distance(last, t) - in.distance(s, first) - in.distance(last, s);
    const int removed = state.trips_at[at(s)] == 1 ? s : -1;  // s loses its last trip
    const int added = state.trips_at[at(t)] == 0 ? t : -1;    // s' was not in S
    return arcs + main_cost_change(state, removed, added);
}

ResatMove best_resat(const SearchState& state, const Deadline& deadline) {
    ResatMove best;
    for (int t = 0; t < static_cast<int>(state.solution.trips.size()); ++t) {
        if (deadline.expired()) return ResatMove();  // interrupted scan: no move
        for (int k = 0; k < state.instance->num_satellites(); ++k) {
            ResatMove move;
            move.trip = t;
            move.new_satellite = state.instance->satellite(k);
            if (move.new_satellite == state.solution.trips[at(t)].satellite) continue;
            move.delta = delta_resat(state, move);
            if (best.trip < 0 || move.delta < best.delta) best = move;
        }
    }
    return best;
}

void apply_resat(SearchState& state, const ResatMove& move) {
    Trip& trip = state.solution.trips[at(move.trip)];
    const int old_satellite = trip.satellite;
    trip.satellite = move.new_satellite;
    state.total_cost += move.delta;
    const bool closes = --state.trips_at[at(old_satellite)] == 0;
    const bool opens = ++state.trips_at[at(move.new_satellite)] == 1;
    if (closes || opens) refresh_open_set(state);
    assert(std::binary_search(state.open.begin(), state.open.end(), move.new_satellite));
}

// ----------------------------------------------------------------- the VND

Solution local_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                      const LocalSearchOps& ops, LocalSearchStats& stats,
                      const std::function<void(double)>& on_improvement) {
    MainTourCache cache(instance, ops.main);  // private cache: the Session 2 behaviour
    return local_search(instance, start, deadline, ops, stats, on_improvement, cache);
}

Solution local_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                      const LocalSearchOps& ops, LocalSearchStats& stats,
                      const std::function<void(double)>& on_improvement, MainTourCache& cache) {
    assert(cache.improves() == ops.main);
    stats = LocalSearchStats();
    stats.start_cost = evaluate(instance, start);
    SearchState state = make_search_state(instance, start, cache);  // main tour := main_tour(S)
    if (on_improvement) on_improvement(state.total_cost);

    while (true) {
        ++stats.iterations;
        const double eps = 1e-9 * std::max(1.0, state.total_cost);
        bool applied = false;
        // Fixed order; after any applied move the next pass starts again at 2-opt.
        if (!applied && ops.two_opt && !deadline.expired()) {
            const TwoOptMove move = best_two_opt(state, deadline);
            if (move.trip >= 0 && move.delta < -eps) {
                apply_two_opt(state, move);
                ++stats.moves_two_opt;
                applied = true;
            }
        }
        if (!applied && ops.relocate && !deadline.expired()) {
            const RelocateMove move = best_relocate(state, deadline);
            if (move.from_trip >= 0 && move.delta < -eps) {
                apply_relocate(state, move);
                ++stats.moves_relocate;
                applied = true;
            }
        }
        if (!applied && ops.resat && !deadline.expired()) {
            const ResatMove move = best_resat(state, deadline);
            if (move.trip >= 0 && move.delta < -eps) {
                apply_resat(state, move);
                ++stats.moves_resat;
                applied = true;
            }
        }
        if (applied && on_improvement) on_improvement(state.total_cost);
        if (deadline.expired()) {  // a scan may have been interrupted: no optimality claim
            stats.stop_reason = "deadline";
            break;
        }
        if (!applied) {
            stats.stop_reason = "local_optimum";
            break;
        }
    }
    stats.tracked_cost = state.total_cost;
    return state.solution;
}

}  // namespace sttrpsd
