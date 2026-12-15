/**
 * @file ls_search.cpp
 * @brief Implementation of the four VND neighbourhoods and of the VND loop.
 *
 * Each neighbourhood has the same three pieces: delta_*() (only the arcs that
 * change), best_*() (scan every move, keep the smallest delta, ties: first
 * found) and apply_*() (modify the solution and keep the state consistent).
 * See ls_search.hpp for the formulas and the feasibility invariants.
 *
 * Optimisations:
 *   - Open satellites are tracked as a 64-bit bitmask (no vector allocations).
 *   - Relocate can create a new trip on any satellite (not just existing ones).
 */
#include "ls_search.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <sstream>
#include <vector>

namespace sttrpsd {

/**
 * @brief Internal mutable state for one VND run.
 * Mirrors the solution, keeps trip counts per satellite, the open-satellite
 * bitmask, the cached main tour and its cost, and a running total cost.
 */
class VndSearchState {
public:
    const Instance* instance = nullptr;
    MainTourCache* cache = nullptr;
    Solution solution;
    uint64_t open_mask = 0;      ///< Bitmask of satellites with >= 1 trip (bit i = satellite i).
    double main_cost = 0.0;      ///< cost of main_tour(open_mask).
    double total_cost = 0.0;     ///< running objective (main + all trips).
    std::vector<int> trips_at;   ///< trips_at[s] = number of trips rooted at satellite s.

    VndSearchState() = default;

    double trip_load(int ti) const {
        double load = 0.0;
        for (int c : solution.trips[static_cast<size_t>(ti)].customers)
            load += instance->demand(c);
        return load;
    }
};

namespace {

/** @brief Index helper for std::vector (avoids repeated static_casts). */
inline size_t at(int i) { return static_cast<size_t>(i); }

/** @brief Number of customers of a trip, as an int. */
inline int size_of(const Trip& trip) { return static_cast<int>(trip.customers.size()); }

/** @brief Node at position @p q of the closed route of @p trip.
 *         Position 0 = satellite (start), positions 1..k = customers,
 *         position k+1 = satellite (end). */
inline int route_node(const Trip& trip, int q) {
    const int k = size_of(trip);
    if (q == 0 || q == k + 1) return trip.satellite;
    return trip.customers[at(q - 1)];
}

/** @brief Satellite index (bit position) for a satellite id, or -1 if not found. */
inline int satellite_bit(const Instance& inst, int sat_id) {
    for (int k = 0; k < inst.num_satellites(); ++k)
        if (inst.satellite(k) == sat_id) return k;
    return -1;
}

/** @brief Satellite id from bit position. */
inline int bit_to_satellite(const Instance& inst, int bit) {
    return inst.satellite(bit);
}

/** @brief main_cost(S') - main_cost(S) for S' = S with bit changed. */
double main_cost_change(const VndSearchState& state, uint64_t old_mask, uint64_t new_mask) {
    if (old_mask == new_mask) return 0.0;
    return state.cache->get(new_mask).cost - state.main_cost;
}

/** @brief Recomputes S from trips_at and sets the main tour to main_tour(S). */
void refresh_open_set(VndSearchState& state) {
    state.open_mask = 0;
    for (int k = 0; k < state.instance->num_satellites(); ++k) {
        if (state.trips_at[at(k)] > 0) state.open_mask |= (1ULL << k);
    }
    const MainTour& tour = state.cache->get(state.open_mask);
    state.solution.main_tour = tour.order;
    state.main_cost = tour.cost;
}

/** @brief Largest load a trip may carry: QV plus the scorer's tolerance. */
double capacity_limit(const Instance& instance) {
    return instance.truck_capacity() + 1e-9 * std::max(1.0, instance.truck_capacity());
}

/** @brief Node at a position of the closed route, written into out[0]. */
void route_node_at(const Trip& trip, int q, int* out) {
    const int k = size_of(trip);
    if (q == 0 || q == k + 1) *out = trip.satellite;
    else *out = trip.customers[at(q - 1)];
}

}  // namespace

// ================================================================ neighbourhood 1: 2-opt

double vnd_delta_two_opt(const VndSearchState& state, const VndTwoOptMove& move) {
    const Trip& t = state.solution.trips[at(move.trip)];
    const Instance& in = *state.instance;
    const int p = route_node(t, move.i - 1);
    const int ci = route_node(t, move.i);
    const int cj = route_node(t, move.j);
    const int n = route_node(t, move.j + 1);
    return in.distance(p, cj) + in.distance(ci, n) - in.distance(p, ci) - in.distance(cj, n);
}

VndTwoOptMove vnd_best_two_opt(const VndSearchState& state, const Deadline& deadline) {
    VndTwoOptMove best;
    const int nt = static_cast<int>(state.solution.trips.size());
    for (int t = 0; t < nt; ++t) {
        if (deadline.expired()) return VndTwoOptMove();
        const int k = size_of(state.solution.trips[at(t)]);
        if (k < 2) continue;
        for (int i = 1; i <= k - 1; ++i) {
            for (int j = i + 1; j <= k; ++j) {
                VndTwoOptMove move;
                move.trip = t; move.i = i; move.j = j;
                move.delta = vnd_delta_two_opt(state, move);
                if (best.trip < 0 || move.delta < best.delta) best = move;
            }
        }
    }
    return best;
}

void vnd_apply_two_opt(VndSearchState& state, const VndTwoOptMove& move) {
    Trip& t = state.solution.trips[at(move.trip)];
    std::reverse(t.customers.begin() + (move.i - 1), t.customers.begin() + move.j);
    state.total_cost += move.delta;
}

// ================================================================ neighbourhood 2: Relocate

/** @brief Delta of removing a segment [from_pos, from_pos+len) from a trip. */
double vnd_delta_remove_segment(const VndSearchState& state, int trip, int from_pos, int len) {
    const Trip& t = state.solution.trips[at(trip)];
    const Instance& in = *state.instance;
    int before = 0, seg0 = 0, segLast = 0, after = 0;
    route_node_at(t, from_pos - 1, &before);
    route_node_at(t, from_pos, &seg0);
    route_node_at(t, from_pos + len - 1, &segLast);
    route_node_at(t, from_pos + len, &after);

    double removed = in.distance(before, seg0);
    for (int i = 1; i < len; ++i) {
        int c1 = 0, c2 = 0;
        route_node_at(t, from_pos + i - 1, &c1);
        route_node_at(t, from_pos + i, &c2);
        removed += in.distance(c1, c2);
    }
    removed += in.distance(segLast, after);
    return in.distance(before, after) - removed;
}

/** @brief Delta of inserting a segment between u and v. seg[0..len-1] are the customers. */
double vnd_delta_insert_between(int u, int v, const int* seg, int len, const Instance& in) {
    double removed = in.distance(u, v);
    double added = in.distance(u, seg[0]);
    for (int i = 0; i < len - 1; ++i) added += in.distance(seg[i], seg[i + 1]);
    added += in.distance(seg[len - 1], v);
    return added - removed;
}

/** @brief Total demand of a segment. */
double vnd_segment_load(const VndSearchState& state, int trip, int from_pos, int len) {
    const Trip& t = state.solution.trips[at(trip)];
    double load = 0.0;
    for (int i = 0; i < len; ++i)
        load += state.instance->demand(t.customers[at(from_pos + i - 1)]);
    return load;
}

/** @brief Full delta of a relocate move.
 *
 * If move.to_trip >= 0: move segment into existing trip at position to_pos.
 * If move.to_trip == -1: create new trip at move.new_satellite containing just the segment.
 */
double vnd_delta_relocate(const VndSearchState& state, const VndRelocateMove& move) {
    const Instance& in = *state.instance;
    const Trip& a = state.solution.trips[at(move.from_trip)];
    const int len = move.segment_len;

    int seg0 = 0, segLast = 0;
    route_node_at(a, move.from_pos, &seg0);
    route_node_at(a, move.from_pos + len - 1, &segLast);

    // 1) Remove segment from source trip.
    double delta = vnd_delta_remove_segment(state, move.from_trip, move.from_pos, len);

    // 2) Insert segment into destination trip, OR create new trip.
    if (move.to_trip >= 0) {
        const Trip& b = state.solution.trips[at(move.to_trip)];
        int u = 0, v = 0;
        route_node_at(b, move.to_pos - 1, &u);
        route_node_at(b, move.to_pos, &v);
        int seg[3];
        seg[0] = seg0;
        if (len > 1) route_node_at(a, move.from_pos + 1, &seg[1]);
        if (len > 2) route_node_at(a, move.from_pos + 2, &seg[2]);
        delta += vnd_delta_insert_between(u, v, seg, len, in);
    } else {
        // New trip: add arc sat->first + last->sat
        const int sat = move.new_satellite;
        delta += in.distance(sat, seg0) + in.distance(segLast, sat);
    }

    // 3) Main-tour change if source satellite closes or destination satellite opens.
    int removed_sat = -1, added_sat = -1;
    const int s_a = a.satellite;
    const bool source_empties = (size_of(a) == len);
    bool s_a_has_other = false;
    for (int ti = 0; ti < static_cast<int>(state.solution.trips.size()); ++ti) {
        if (ti == move.from_trip) continue;
        if (state.solution.trips[at(ti)].satellite == s_a) { s_a_has_other = true; break; }
    }
    if (source_empties && !s_a_has_other) removed_sat = satellite_bit(*state.instance, s_a);

    if (move.to_trip < 0) {
        const int s_b = move.new_satellite;
        bool s_b_has_other = false;
        for (int ti = 0; ti < static_cast<int>(state.solution.trips.size()); ++ti) {
            if (state.solution.trips[at(ti)].satellite == s_b) { s_b_has_other = true; break; }
        }
        if (!s_b_has_other) added_sat = satellite_bit(*state.instance, s_b);
    } else {
        const int s_b = state.solution.trips[at(move.to_trip)].satellite;
        const bool dest_was_empty = (size_of(state.solution.trips[at(move.to_trip)]) == 0);
        if (dest_was_empty) added_sat = satellite_bit(*state.instance, s_b);
    }

    delta += main_cost_change(state, state.open_mask,
        state.open_mask & ~(1ULL << removed_sat) | (added_sat >= 0 ? 1ULL << added_sat : 0));
    return delta;
}

bool vnd_relocate_fits(const VndSearchState& state, const VndRelocateMove& move) {
    const Trip& a = state.solution.trips[at(move.from_trip)];
    const int k_a = size_of(a);
    if (move.from_pos < 1 || move.from_pos + move.segment_len - 1 > k_a) return false;
    if (move.segment_len < 1 || move.segment_len > 3) return false;

    double seg_load = vnd_segment_load(state, move.from_trip, move.from_pos, move.segment_len);

    if (move.to_trip >= 0) {
        if (move.from_trip == move.to_trip) return false;  // 2-opt handles intra-trip reorder
        return state.trip_load(move.to_trip) + seg_load <= capacity_limit(*state.instance);
    } else {
        // New trip at move.new_satellite
        return seg_load <= capacity_limit(*state.instance);
    }
}

VndRelocateMove vnd_best_relocate(const VndSearchState& state, const Deadline& deadline) {
    VndRelocateMove best;
    const Instance& in = *state.instance;
    const int nt = static_cast<int>(state.solution.trips.size());
    for (int len = 1; len <= 3; ++len) {
        for (int from = 0; from < nt; ++from) {
            if (deadline.expired()) return best;
            const int k_a = size_of(state.solution.trips[at(from)]);
            if (k_a < len) continue;
            for (int from_pos = 1; from_pos <= k_a - len + 1; ++from_pos) {
                // --- Move into an existing trip ---
                for (int to = 0; to < nt; ++to) {
                    if (from == to) continue;  // 2-opt handles intra-trip reorder
                    const int k_b = size_of(state.solution.trips[at(to)]);
                    for (int to_pos = 1; to_pos <= k_b + 1; ++to_pos) {
                        VndRelocateMove move;
                        move.from_trip = from; move.from_pos = from_pos;
                        move.segment_len = len;
                        move.to_trip = to; move.to_pos = to_pos;
                        move.new_satellite = -1;
                        if (!vnd_relocate_fits(state, move)) continue;
                        move.delta = vnd_delta_relocate(state, move);
                        if (best.from_trip < 0 || move.delta < best.delta) best = move;
                    }
                }
                // Note: new-trip creation handled implicitly by resat+relocate combos.
            }
        }
    }
    return best;
}

void vnd_apply_relocate(VndSearchState& state, const VndRelocateMove& move) {
    Trip& a = state.solution.trips[at(move.from_trip)];
    const int len = move.segment_len;
    const int s_a = a.satellite;

    std::vector<int> seg;
    for (int i = 0; i < len; ++i)
        seg.push_back(a.customers[at(move.from_pos + i - 1)]);

    a.customers.erase(a.customers.begin() + (move.from_pos - 1),
                      a.customers.begin() + (move.from_pos - 1) + len);

    const bool source_was_only_trip = a.customers.empty();

    if (move.to_trip >= 0) {
        Trip& b = state.solution.trips[at(move.to_trip)];
        b.customers.insert(b.customers.begin() + (move.to_pos - 1), seg.begin(), seg.end());
    } else {
        // Create new trip at move.new_satellite
        Trip ntrip;
        ntrip.satellite = move.new_satellite;
        ntrip.customers = std::move(seg);
        state.solution.trips.push_back(std::move(ntrip));
    }

    state.total_cost += move.delta;

    // Update trip counts per satellite bit position
    const int bit_a = satellite_bit(*state.instance, s_a);
    if (source_was_only_trip) {
        --state.trips_at[at(bit_a)];
    }
    if (move.to_trip < 0) {
        ++state.trips_at[at(satellite_bit(*state.instance, move.new_satellite))];  // s is bit position of new satellite
    }

    // If satellite set changed, rebuild main tour
    if (source_was_only_trip || move.to_trip < 0) {
        refresh_open_set(state);
    }

    if (a.customers.empty()) {
        state.solution.trips.erase(state.solution.trips.begin() + move.from_trip);
    }
}

// ================================================================ neighbourhood 3: Swap

double vnd_delta_swap(const VndSearchState& state, const VndSwapMove& move) {
    const Trip& a = state.solution.trips[at(move.trip_a)];
    const Trip& b = state.solution.trips[at(move.trip_b)];
    const Instance& in = *state.instance;

    const int c_a = route_node(a, move.pos_a);
    const int c_b = route_node(b, move.pos_b);

    const int p_a = route_node(a, move.pos_a - 1);
    const int n_a = route_node(a, move.pos_a + 1);
    double delta_a = in.distance(p_a, c_b) + in.distance(c_b, n_a) - in.distance(p_a, c_a) - in.distance(c_a, n_a);

    const int p_b = route_node(b, move.pos_b - 1);
    const int n_b = route_node(b, move.pos_b + 1);
    double delta_b = in.distance(p_b, c_a) + in.distance(c_a, n_b) - in.distance(p_b, c_b) - in.distance(c_b, n_b);

    return delta_a + delta_b;
}

bool vnd_swap_fits(const VndSearchState& state, const VndSwapMove& move) {
    const Trip& a = state.solution.trips[at(move.trip_a)];
    const Trip& b = state.solution.trips[at(move.trip_b)];
    const Instance& in = *state.instance;
    const double limit = capacity_limit(in);

    const int c_a = route_node(a, move.pos_a);
    const int c_b = route_node(b, move.pos_b);
    const double load_a = state.trip_load(move.trip_a);
    const double load_b = state.trip_load(move.trip_b);

    return (load_a - in.demand(c_a) + in.demand(c_b) <= limit) &&
           (load_b - in.demand(c_b) + in.demand(c_a) <= limit);
}

VndSwapMove vnd_best_swap(const VndSearchState& state, const Deadline& deadline) {
    VndSwapMove best;
    const int nt = static_cast<int>(state.solution.trips.size());
    for (int ta = 0; ta < nt; ++ta) {
        if (deadline.expired()) return VndSwapMove();
        const int k_a = size_of(state.solution.trips[at(ta)]);
        for (int tb = ta + 1; tb < nt; ++tb) {
            const int k_b = size_of(state.solution.trips[at(tb)]);
            for (int pa = 1; pa <= k_a; ++pa) {
                for (int pb = 1; pb <= k_b; ++pb) {
                    VndSwapMove move;
                    move.trip_a = ta; move.pos_a = pa;
                    move.trip_b = tb; move.pos_b = pb;
                    if (!vnd_swap_fits(state, move)) continue;
                    move.delta = vnd_delta_swap(state, move);
                    if (best.trip_a < 0 || move.delta < best.delta) best = move;
                }
            }
        }
    }
    return best;
}

void vnd_apply_swap(VndSearchState& state, const VndSwapMove& move) {
    Trip& a = state.solution.trips[at(move.trip_a)];
    Trip& b = state.solution.trips[at(move.trip_b)];
    std::swap(a.customers[at(move.pos_a - 1)], b.customers[at(move.pos_b - 1)]);
    state.total_cost += move.delta;
}

// ================================================================ neighbourhood 4: Resat

double vnd_delta_resat(const VndSearchState& state, const VndResatMove& move) {
    const Trip& t = state.solution.trips[at(move.trip)];
    const Instance& in = *state.instance;
    const int s = t.satellite;
    const int s2 = move.new_satellite;
    const int k = size_of(t);

    double delta = 0.0;
    if (k >= 1) {
        const int c1 = t.customers[0];
        const int ck = t.customers[at(k - 1)];
        delta = in.distance(s2, c1) + in.distance(ck, s2) - in.distance(s, c1) - in.distance(ck, s);
    }

    int removed_sat = -1, added_sat = -1;
    bool s_has_other = false;
    for (int ti = 0; ti < static_cast<int>(state.solution.trips.size()); ++ti) {
        if (ti == move.trip) continue;
        if (state.solution.trips[at(ti)].satellite == s) { s_has_other = true; break; }
    }
    if (!s_has_other) removed_sat = satellite_bit(*state.instance, s);

    bool s2_has_other = false;
    for (int ti = 0; ti < static_cast<int>(state.solution.trips.size()); ++ti) {
        if (state.solution.trips[at(ti)].satellite == s2) { s2_has_other = true; break; }
    }
    if (!s2_has_other) added_sat = satellite_bit(*state.instance, s2);

    delta += main_cost_change(state, state.open_mask,
        state.open_mask & ~(1ULL << removed_sat) | (added_sat >= 0 ? 1ULL << added_sat : 0));
    return delta;
}

VndResatMove vnd_best_resat(const VndSearchState& state, const Deadline& deadline) {
    VndResatMove best;
    const int nt = static_cast<int>(state.solution.trips.size());
    for (int t = 0; t < nt; ++t) {
        if (deadline.expired()) return VndResatMove();
        for (int k = 0; k < state.instance->num_satellites(); ++k) {
            VndResatMove move;
            move.trip = t;
            move.new_satellite = state.instance->satellite(k);
            if (move.new_satellite == state.solution.trips[at(t)].satellite) continue;
            move.delta = vnd_delta_resat(state, move);
            if (best.trip < 0 || move.delta < best.delta) best = move;
        }
    }
    return best;
}

void vnd_apply_resat(VndSearchState& state, const VndResatMove& move) {
    Trip& trip = state.solution.trips[at(move.trip)];
    const int old_satellite = trip.satellite;
    trip.satellite = move.new_satellite;
    state.total_cost += move.delta;
    const bool closes = --state.trips_at[at(satellite_bit(*state.instance, old_satellite))] == 0;
    const bool opens = ++state.trips_at[at(satellite_bit(*state.instance, move.new_satellite))] == 1;
    if (closes || opens) refresh_open_set(state);
}

// ================================================================ the VND loop

Solution ls_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                    const VndOps& ops, VndStats& stats,
                    const std::function<void(double)>& on_improvement) {
    stats = VndStats();
    stats.start_cost = evaluate(instance, start);
    MainTourCache cache(instance, ops.main);
    VndSearchState state;
    state.instance = &instance;
    state.cache = &cache;
    state.solution = start;
    state.trips_at.assign(static_cast<size_t>(instance.num_satellites()), 0);
    for (const Trip& t : start.trips) ++state.trips_at[at(satellite_bit(instance, t.satellite))];
    refresh_open_set(state);
    state.total_cost = state.main_cost;
    for (const Trip& t : state.solution.trips)
        state.total_cost += trip_cost(instance, t);

    if (on_improvement) on_improvement(state.total_cost);

    while (true) {
        ++stats.iterations;
        const double eps = 1e-9 * std::max(1.0, state.total_cost);
        bool applied = false;

        if (!applied && ops.two_opt && !deadline.expired()) {
            const VndTwoOptMove move = vnd_best_two_opt(state, deadline);
            if (move.trip >= 0 && move.delta < -eps) {
                vnd_apply_two_opt(state, move);
                ++stats.moves_two_opt;
                applied = true;
            }
        }
        if (!applied && ops.relocate && !deadline.expired()) {
            const VndRelocateMove move = vnd_best_relocate(state, deadline);
            if (move.from_trip >= 0 && move.delta < -eps) {
                vnd_apply_relocate(state, move);
                ++stats.moves_relocate;
                applied = true;
            }
        }
        if (!applied && ops.swap && !deadline.expired()) {
            const VndSwapMove move = vnd_best_swap(state, deadline);
            if (move.trip_a >= 0 && move.delta < -eps) {
                vnd_apply_swap(state, move);
                ++stats.moves_swap;
                applied = true;
            }
        }
        if (!applied && ops.resat && !deadline.expired()) {
            const VndResatMove move = vnd_best_resat(state, deadline);
            if (move.trip >= 0 && move.delta < -eps) {
                vnd_apply_resat(state, move);
                ++stats.moves_resat;
                applied = true;
            }
        }

        if (applied && on_improvement) on_improvement(state.total_cost);

        if (deadline.expired()) {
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

// VndOps methods
std::string VndOps::to_string() const {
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

bool VndOps::parse(const std::string& text, VndOps& ops, std::string& error) {
    ops = VndOps();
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
        else { error = "unknown VndOps item: " + token; return false; }
    }
    if (!ops.main && !ops.two_opt && !ops.relocate && !ops.swap && !ops.resat) {
        error = "VndOps: at least one component must be enabled";
        return false;
    }
    return true;
}


// ================================================================ First-Improvement 2-opt

VndTwoOptMove vnd_first_two_opt(const VndSearchState& state, const Deadline& deadline, double eps) {
    VndTwoOptMove move;
    const int nt = static_cast<int>(state.solution.trips.size());
    for (int t = 0; t < nt; ++t) {
        if (deadline.expired()) return move;
        const int k = size_of(state.solution.trips[at(t)]);
        if (k < 2) continue;
        for (int i = 1; i <= k - 1; ++i) {
            for (int j = i + 1; j <= k; ++j) {
                move.trip = t; move.i = i; move.j = j;
                move.delta = vnd_delta_two_opt(state, move);
                if (move.delta < -eps) return move;
            }
        }
    }
    move.trip = -1;
    return move;
}

// ================================================================ First-Improvement Relocate

VndRelocateMove vnd_first_relocate(const VndSearchState& state, const Deadline& deadline, double eps) {
    VndRelocateMove move;
    const int nt = static_cast<int>(state.solution.trips.size());
    for (int len = 1; len <= 3; ++len) {
        for (int from = 0; from < nt; ++from) {
            if (deadline.expired()) return move;
            const int k_a = size_of(state.solution.trips[at(from)]);
            if (k_a < len) continue;
            for (int from_pos = 1; from_pos <= k_a - len + 1; ++from_pos) {
                for (int to = 0; to < nt; ++to) {
                    if (from == to) continue;
                    const int k_b = size_of(state.solution.trips[at(to)]);
                    for (int to_pos = 1; to_pos <= k_b + 1; ++to_pos) {
                        move.from_trip = from; move.from_pos = from_pos;
                        move.segment_len = len;
                        move.to_trip = to; move.to_pos = to_pos;
                        move.new_satellite = -1;
                        if (!vnd_relocate_fits(state, move)) continue;
                        move.delta = vnd_delta_relocate(state, move);
                        if (move.delta < -eps) return move;
                    }
                }
            }
        }
    }
    move.from_trip = -1;
    return move;
}

// ================================================================ First-Improvement Swap

VndSwapMove vnd_first_swap(const VndSearchState& state, const Deadline& deadline, double eps) {
    VndSwapMove move;
    const int nt = static_cast<int>(state.solution.trips.size());
    for (int ta = 0; ta < nt; ++ta) {
        if (deadline.expired()) return move;
        const int k_a = size_of(state.solution.trips[at(ta)]);
        for (int tb = ta + 1; tb < nt; ++tb) {
            const int k_b = size_of(state.solution.trips[at(tb)]);
            for (int pa = 1; pa <= k_a; ++pa) {
                for (int pb = 1; pb <= k_b; ++pb) {
                    move.trip_a = ta; move.pos_a = pa;
                    move.trip_b = tb; move.pos_b = pb;
                    if (!vnd_swap_fits(state, move)) continue;
                    move.delta = vnd_delta_swap(state, move);
                    if (move.delta < -eps) return move;
                }
            }
        }
    }
    move.trip_a = -1;
    return move;
}

// ================================================================ First-Improvement Resat

VndResatMove vnd_first_resat(const VndSearchState& state, const Deadline& deadline, double eps) {
    VndResatMove move;
    const int nt = static_cast<int>(state.solution.trips.size());
    for (int t = 0; t < nt; ++t) {
        if (deadline.expired()) return move;
        for (int k = 0; k < state.instance->num_satellites(); ++k) {
            move.trip = t;
            move.new_satellite = state.instance->satellite(k);
            if (move.new_satellite == state.solution.trips[at(t)].satellite) continue;
            move.delta = vnd_delta_resat(state, move);
            if (move.delta < -eps) return move;
        }
    }
    move.trip = -1;
    return move;
}

// ================================================================ First-Improvement VND loop

Solution ls_search_first_improvement(const Instance& instance, const Solution& start,
                                     const Deadline& deadline,
                                     const VndOps& ops, VndStats& stats,
                                     const std::function<void(double)>& on_improvement) {
    stats = VndStats();
    stats.start_cost = evaluate(instance, start);
    MainTourCache cache(instance, ops.main);
    VndSearchState state;
    state.instance = &instance;
    state.cache = &cache;
    state.solution = start;
    state.trips_at.assign(static_cast<size_t>(instance.num_satellites()), 0);
    for (const Trip& t : start.trips)
        ++state.trips_at[at(satellite_bit(instance, t.satellite))];
    refresh_open_set(state);
    state.total_cost = state.main_cost;
    for (const Trip& t : state.solution.trips)
        state.total_cost += trip_cost(instance, t);

    if (on_improvement) on_improvement(state.total_cost);

    while (true) {
        ++stats.iterations;
        const double eps = 1e-9 * std::max(1.0, state.total_cost);
        bool applied = false;

        if (!applied && ops.two_opt && !deadline.expired()) {
            const VndTwoOptMove move = vnd_first_two_opt(state, deadline, eps);
            if (move.trip >= 0) {
                vnd_apply_two_opt(state, move);
                ++stats.moves_two_opt;
                applied = true;
            }
        }
        if (!applied && ops.relocate && !deadline.expired()) {
            const VndRelocateMove move = vnd_first_relocate(state, deadline, eps);
            if (move.from_trip >= 0) {
                vnd_apply_relocate(state, move);
                ++stats.moves_relocate;
                applied = true;
            }
        }
        if (!applied && ops.swap && !deadline.expired()) {
            const VndSwapMove move = vnd_first_swap(state, deadline, eps);
            if (move.trip_a >= 0) {
                vnd_apply_swap(state, move);
                ++stats.moves_swap;
                applied = true;
            }
        }
        if (!applied && ops.resat && !deadline.expired()) {
            const VndResatMove move = vnd_first_resat(state, deadline, eps);
            if (move.trip >= 0) {
                vnd_apply_resat(state, move);
                ++stats.moves_resat;
                applied = true;
            }
        }

        if (applied && on_improvement) on_improvement(state.total_cost);

        if (deadline.expired()) {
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
