/**
 * @file tabu.cpp
 * @brief Implementation of Tabu Search for STTRPSD.
 *
 * Main loop (best-improvement):
 *   1. Generate all neighbours (relocate, swap, 2-opt, resat).
 *   2. Score each with incremental delta cost.
 *   3. Pick the best non-tabu neighbour; if the best is tabu but passes
 *      aspiration (improves global best), accept it anyway.
 *   4. Apply the move, update the tabu list with expiration = iteration + kTabuTenure.
 *   5. Track best-known solution; repeat until deadline.
 *
 * Tabu attributes forbid reversing a recent move:
 *   - Relocate (c from trip A to trip B): forbid moving c back to A.
 *   - Swap (c1 in trip A <-> c2 in trip B): forbid swapping c1 <-> c2 again.
 *   - 2-opt (reverse segment i..j in trip T): forbid reversing same segment.
 *   - Resat (trip T from sat S1 to S2): forbid moving T back to S1.
 */
#include "tabu.hpp"
#include "greedy.hpp"
#include "local_search.hpp"
#include "main_tour.hpp"
#include "rng.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>

namespace sttrpsd {

namespace {

/** @brief 64-bit hash combining two integers (for tabu keys). */
inline std::uint64_t hash2(std::uint64_t a, std::uint64_t b) {
    a = (a ^ 61) ^ (a >> 16);
    a = a * 9;
    a = (a ^ 61) ^ (a >> 16);
    a = a * 9;
    a = (a ^ 61) ^ (a >> 16);
    b = (b ^ 61) ^ (b >> 16);
    b = b * 9;
    b = (b ^ 61) ^ (b >> 16);
    b = b * 9;
    b = (b ^ 61) ^ (b >> 16);
    return a ^ b;
}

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

/** @brief Largest load a trip may carry: QV plus the scorer's tolerance. */
double capacity_limit(const Instance& instance) {
    return instance.truck_capacity() + 1e-9 * std::max(1.0, instance.truck_capacity());
}

/** @brief Delta of removing a segment [from_pos, from_pos+len) from a trip. */
double delta_remove_segment(const Solution& sol, int trip_idx, int from_pos, int len,
                            const Instance& in) {
    const Trip& t = sol.trips[static_cast<size_t>(trip_idx)];
    const int k = static_cast<int>(t.customers.size());
    int before = 0, seg0 = 0, segLast = 0, after = 0;
    auto node_at = [&](int q) -> int {
        if (q == 0 || q == k + 1) return t.satellite;
        return t.customers[static_cast<size_t>(q - 1)];
    };
    before = node_at(from_pos - 1);
    seg0 = node_at(from_pos);
    segLast = node_at(from_pos + len - 1);
    after = node_at(from_pos + len);

    double removed = in.distance(before, seg0);
    for (int i = 1; i < len; ++i) {
        int c1 = node_at(from_pos + i - 1);
        int c2 = node_at(from_pos + i);
        removed += in.distance(c1, c2);
    }
    removed += in.distance(segLast, after);
    return in.distance(before, after) - removed;
}

/** @brief Delta of inserting a segment between nodes u and v. */
double delta_insert_between(int u, int v, const int* seg, int len, const Instance& in) {
    double removed = in.distance(u, v);
    double added = in.distance(u, seg[0]);
    for (int i = 0; i < len - 1; ++i) added += in.distance(seg[i], seg[i + 1]);
    added += in.distance(seg[len - 1], v);
    return added - removed;
}

/** @brief Total demand of a segment. */
double segment_load(const Solution& sol, int trip_idx, int from_pos, int len) {
    const Trip& t = sol.trips[static_cast<size_t>(trip_idx)];
    double load = 0.0;
    for (int i = 0; i < len; ++i)
        load += t.customers[static_cast<size_t>(from_pos + i - 1)];  // demand via instance below
    return load;  // placeholder; actual demand uses instance in callers
}

/** @brief Best relocate neighbour found during a scan. */
struct TabuRelocateMove {
    int from_trip = -1;
    int from_pos = 0;
    int segment_len = 1;
    int to_trip = -1;
    int to_pos = 0;
    int customer = -1;
    int from_satellite = -1;
    double delta = 0.0;
    bool valid = false;
};

/** @brief Best swap neighbour found during a scan. */
struct TabuSwapMove {
    int trip_a = -1;
    int pos_a = 0;
    int trip_b = -1;
    int pos_b = 0;
    int customer_a = -1;
    int customer_b = -1;
    double delta = 0.0;
    bool valid = false;
};

/** @brief Best 2-opt neighbour found during a scan. */
struct TabuTwoOptMove {
    int trip = -1;
    int i = 0;
    int j = 0;
    double delta = 0.0;
    bool valid = false;
};

/** @brief Best resat neighbour found during a scan. */
struct TabuResatMove {
    int trip = -1;
    int new_satellite = -1;
    int old_satellite = -1;
    double delta = 0.0;
    bool valid = false;
};
}  // namespace


// ============================================================ Relocate scan

/** @brief Scan all relocate moves and return the best. */
TabuRelocateMove best_relocate(const Solution& sol, const Instance& in,
                           const std::unordered_map<std::uint64_t, int>& tabu,
                           int iteration, int /*tenure*/) {
    TabuRelocateMove best;
    const int nt = static_cast<int>(sol.trips.size());
    const double limit = capacity_limit(in);

    for (int from = 0; from < nt; ++from) {
        const int k_from = static_cast<int>(sol.trips[static_cast<size_t>(from)].customers.size());
        for (int from_pos = 1; from_pos <= k_from; ++from_pos) {
            for (int len = 1; len <= 3 && from_pos + len - 1 <= k_from; ++len) {
                double seg_load = 0.0;
                for (int i = 0; i < len; ++i)
                    seg_load += in.demand(sol.trips[static_cast<size_t>(from)].customers[static_cast<size_t>(from_pos + i - 1)]);

                for (int to = 0; to < nt; ++to) {
                    if (from == to) continue;
                    const int k_to = static_cast<int>(sol.trips[static_cast<size_t>(to)].customers.size());
                    for (int to_pos = 1; to_pos <= k_to + 1; ++to_pos) {
                        double load_dest = 0.0;
                        for (int c : sol.trips[static_cast<size_t>(to)].customers)
                            load_dest += in.demand(c);
                        if (load_dest + seg_load > limit) continue;

                        double delta = delta_remove_segment(sol, from, from_pos, len, in);

                        int seg[3];
                        seg[0] = sol.trips[static_cast<size_t>(from)].customers[static_cast<size_t>(from_pos - 1)];
                        if (len > 1) seg[1] = sol.trips[static_cast<size_t>(from)].customers[static_cast<size_t>(from_pos)];
                        if (len > 2) seg[2] = sol.trips[static_cast<size_t>(from)].customers[static_cast<size_t>(from_pos + 1)];

                        auto node_at = [&](const Trip& t, int q) -> int {
                            const int kk = static_cast<int>(t.customers.size());
                            if (q == 0 || q == kk + 1) return t.satellite;
                            return t.customers[static_cast<size_t>(q - 1)];
                        };
                        int u = node_at(sol.trips[static_cast<size_t>(to)], to_pos - 1);
                        int v = node_at(sol.trips[static_cast<size_t>(to)], to_pos);
                        delta += delta_insert_between(u, v, seg, len, in);

                        const std::uint64_t key = hash2(static_cast<std::uint64_t>(seg[0]),
                                                         static_cast<std::uint64_t>(from));
                        auto it = tabu.find(key);
                        bool is_tabu = (it != tabu.end() && it->second > iteration);
                        if (is_tabu) continue;

                        if (!best.valid || delta < best.delta) {
                            best.from_trip = from;
                            best.from_pos = from_pos;
                            best.segment_len = len;
                            best.to_trip = to;
                            best.to_pos = to_pos;
                            best.customer = seg[0];
                            best.from_satellite = sol.trips[static_cast<size_t>(from)].satellite;
                            best.delta = delta;
                            best.valid = true;
                        }
                    }
                }
            }
            }
        }
    return best;
}

// ================================================================ Swap scan

/** @brief Scan all swap moves and return the best. */
TabuSwapMove best_swap(const Solution& sol, const Instance& in,
                   const std::unordered_map<std::uint64_t, int>& tabu,
                   int iteration, int /*tenure*/) {
    TabuSwapMove best;
    const int nt = static_cast<int>(sol.trips.size());
    const double limit = capacity_limit(in);

    for (int ta = 0; ta < nt; ++ta) {
        const int k_a = static_cast<int>(sol.trips[static_cast<size_t>(ta)].customers.size());
        for (int tb = ta + 1; tb < nt; ++tb) {
            const int k_b = static_cast<int>(sol.trips[static_cast<size_t>(tb)].customers.size());
            for (int pa = 1; pa <= k_a; ++pa) {
                for (int pb = 1; pb <= k_b; ++pb) {
                    const int ca = sol.trips[static_cast<size_t>(ta)].customers[static_cast<size_t>(pa - 1)];
                    const int cb = sol.trips[static_cast<size_t>(tb)].customers[static_cast<size_t>(pb - 1)];

                    double load_a = 0.0, load_b = 0.0;
                    for (int c : sol.trips[static_cast<size_t>(ta)].customers) load_a += in.demand(c);
                    for (int c : sol.trips[static_cast<size_t>(tb)].customers) load_b += in.demand(c);
                    if (load_a - in.demand(ca) + in.demand(cb) > limit) continue;
                    if (load_b - in.demand(cb) + in.demand(ca) > limit) continue;

                    auto node_at = [&](const Trip& t, int q) -> int {
                        const int kk = static_cast<int>(t.customers.size());
                        if (q == 0 || q == kk + 1) return t.satellite;
                        return t.customers[static_cast<size_t>(q - 1)];
                    };
                    const Trip& A = sol.trips[static_cast<size_t>(ta)];
                    const Trip& B = sol.trips[static_cast<size_t>(tb)];

                    int p_a = node_at(A, pa - 1);
                    int n_a = node_at(A, pa + 1);
                    int p_b = node_at(B, pb - 1);
                    int n_b = node_at(B, pb + 1);

                    double delta_a = in.distance(p_a, cb) + in.distance(cb, n_a)
                                   - in.distance(p_a, ca) - in.distance(ca, n_a);
                    double delta_b = in.distance(p_b, ca) + in.distance(ca, n_b)
                                   - in.distance(p_b, cb) - in.distance(cb, n_b);
                    double delta = delta_a + delta_b;

                    const std::uint64_t key = hash2(static_cast<std::uint64_t>(ca),
                                                     static_cast<std::uint64_t>(cb));
                    auto it = tabu.find(key);
                    bool is_tabu = (it != tabu.end() && it->second > iteration);
                    if (is_tabu) continue;

                    if (!best.valid || delta < best.delta) {
                        best.trip_a = ta;
                        best.pos_a = pa;
                        best.trip_b = tb;
                        best.pos_b = pb;
                        best.customer_a = ca;
                        best.customer_b = cb;
                        best.delta = delta;
                        best.valid = true;
                    }
                }
            }
        }
    }
    return best;
}

// =============================================================== 2-opt scan

/** @brief Scan all 2-opt moves and return the best. */
TabuTwoOptMove best_two_opt(const Solution& sol, const Instance& in,
                        const std::unordered_map<std::uint64_t, int>& tabu,
                        int iteration, int /*tenure*/) {
    TabuTwoOptMove best;
    const int nt = static_cast<int>(sol.trips.size());

    for (int t = 0; t < nt; ++t) {
        const int k = static_cast<int>(sol.trips[static_cast<size_t>(t)].customers.size());
        if (k < 2) continue;
        for (int i = 1; i <= k - 1; ++i) {
            for (int j = i + 1; j <= k; ++j) {
                auto node_at = [&](const Trip& tr, int q) -> int {
                    const int kk = static_cast<int>(tr.customers.size());
                    if (q == 0 || q == kk + 1) return tr.satellite;
                    return tr.customers[static_cast<size_t>(q - 1)];
                };
                const Trip& T = sol.trips[static_cast<size_t>(t)];
                int p = node_at(T, i - 1);
                int ci = node_at(T, i);
                int cj = node_at(T, j);
                int n = node_at(T, j + 1);
                double delta = in.distance(p, cj) + in.distance(ci, n)
                             - in.distance(p, ci) - in.distance(cj, n);

                const std::uint64_t key = hash2(static_cast<std::uint64_t>(t),
                                                 static_cast<std::uint64_t>(i * 1000 + j));
                auto it = tabu.find(key);
                bool is_tabu = (it != tabu.end() && it->second > iteration);
                if (is_tabu) continue;

                if (!best.valid || delta < best.delta) {
                    best.trip = t;
                    best.i = i;
                    best.j = j;
                    best.delta = delta;
                    best.valid = true;
                }
            }
        }
    }
    return best;
}

// =============================================================== Resat scan

/** @brief Scan all resat moves and return the best. */
TabuResatMove best_resat(const Solution& sol, const Instance& in,
                     const std::unordered_map<std::uint64_t, int>& tabu,
                     int iteration, int /*tenure*/) {
    TabuResatMove best;
    const int nt = static_cast<int>(sol.trips.size());
    const int ns = in.num_satellites();

    for (int t = 0; t < nt; ++t) {
        const int old_sat = sol.trips[static_cast<size_t>(t)].satellite;
        for (int s = 0; s < ns; ++s) {
            const int new_sat = in.satellite(s);
            if (new_sat == old_sat) continue;

            const Trip& T = sol.trips[static_cast<size_t>(t)];
            const int k = static_cast<int>(T.customers.size());
            double delta = 0.0;
            if (k >= 1) {
                const int c1 = T.customers[0];
                const int ck = T.customers[static_cast<size_t>(k - 1)];
                delta = in.distance(new_sat, c1) + in.distance(ck, new_sat)
                      - in.distance(old_sat, c1) - in.distance(ck, old_sat);
            }

            const std::uint64_t key = hash2(static_cast<std::uint64_t>(t),
                                             static_cast<std::uint64_t>(old_sat));
            auto it = tabu.find(key);
            bool is_tabu = (it != tabu.end() && it->second > iteration);
            if (is_tabu) continue;

            if (!best.valid || delta < best.delta) {
                best.trip = t;
                best.new_satellite = new_sat;
                best.old_satellite = old_sat;
                best.delta = delta;
                best.valid = true;
            }
        }
    }
    return best;
}

// ================================================================ Apply moves

/** @brief Apply a relocate move to the solution. */
void apply_relocate(Solution& sol, const TabuRelocateMove& mv) {
    Trip& src = sol.trips[static_cast<size_t>(mv.from_trip)];
    Trip& dst = sol.trips[static_cast<size_t>(mv.to_trip)];
    std::vector<int> seg;
    for (int i = 0; i < mv.segment_len; ++i)
        seg.push_back(src.customers[static_cast<size_t>(mv.from_pos + i - 1)]);

    src.customers.erase(src.customers.begin() + (mv.from_pos - 1),
                        src.customers.begin() + (mv.from_pos - 1) + mv.segment_len);
    dst.customers.insert(dst.customers.begin() + (mv.to_pos - 1), seg.begin(), seg.end());

    if (src.customers.empty())
        sol.trips.erase(sol.trips.begin() + mv.from_trip);
}

/** @brief Apply a swap move to the solution. */
void apply_swap(Solution& sol, const TabuSwapMove& mv) {
    Trip& A = sol.trips[static_cast<size_t>(mv.trip_a)];
    Trip& B = sol.trips[static_cast<size_t>(mv.trip_b)];
    std::swap(A.customers[static_cast<size_t>(mv.pos_a - 1)],
              B.customers[static_cast<size_t>(mv.pos_b - 1)]);
}

/** @brief Apply a 2-opt move to the solution. */
void apply_two_opt(Solution& sol, const TabuTwoOptMove& mv) {
    Trip& T = sol.trips[static_cast<size_t>(mv.trip)];
    std::reverse(T.customers.begin() + (mv.i - 1), T.customers.begin() + mv.j);
}

/** @brief Apply a resat move to the solution. */
void apply_resat(Solution& sol, const TabuResatMove& mv) {
    sol.trips[static_cast<size_t>(mv.trip)].satellite = mv.new_satellite;
}
// Tabu search constants
const int kTabuTenure = 5;
const int kMaxStagnation = 150;

/** @brief Apply k random relocate perturbations to escape local optima. */
void perturb(Solution& sol, const Instance& in, Rng& rng, int k) {
    const int nt = static_cast<int>(sol.trips.size());
    const double limit = capacity_limit(in);
    for (int z = 0; z < k; ++z) {
        if (nt == 0) break;
        int from = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
        const int k_from = static_cast<int>(sol.trips[static_cast<size_t>(from)].customers.size());
        if (k_from == 0) continue;
        int pos = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k_from))) + 1;
        int customer = sol.trips[static_cast<size_t>(from)].customers[static_cast<size_t>(pos - 1)];
        if (in.demand(customer) > limit) continue;

        sol.trips[static_cast<size_t>(from)].customers.erase(
            sol.trips[static_cast<size_t>(from)].customers.begin() + (pos - 1));
        if (sol.trips[static_cast<size_t>(from)].customers.empty())
            sol.trips.erase(sol.trips.begin() + from);

        // New trip at random satellite
        const int ns = in.num_satellites();
        int sat = in.satellite(static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(ns))));
        Trip ntrip;
        ntrip.satellite = sat;
        ntrip.customers.push_back(customer);
        sol.trips.push_back(std::move(ntrip));
    }

}


std::string TabuStrategy::to_string() const {
    std::ostringstream os;
    bool first = true;
    auto w = [&](const char* name, bool v) {
        if (v) { if (!first) os << ','; os << name; first = false; }
    };
    w("relocate", relocate);
    w("swap", swap);
    w("2opt", two_opt);
    w("resat", resat);
    return os.str();
}

Solution tabu_search(const Instance& instance, const Solution& start, const Deadline& deadline,
                     const TabuStrategy& strategy, TabuStats& stats,
                     Rng& rng,
                     const std::function<void(double)>& on_improvement) {
    (void)rng;
    stats = TabuStats();
    stats.start_cost = evaluate(instance, start);
    stats.best_cost = stats.start_cost;

    Solution current = start;
    Solution best = start;
    double current_cost = stats.start_cost;
    double best_cost = stats.start_cost;

    std::unordered_map<std::uint64_t, int> tabu;
    const int tenure = strategy.tenure;

    stats.iterations = 0;
    stats.tabu_rejected = 0;
    stats.aspiration_used = 0;
    int iterations_since_improvement = 0;
    int iterations_since_any_improvement = 0;

    while (!deadline.expired()) {
        ++stats.iterations;
        const int iteration = stats.iterations;

        TabuRelocateMove best_rel;
        TabuSwapMove best_swap_m;
        TabuTwoOptMove best_2opt;
        TabuResatMove best_resat_m;

        if (strategy.relocate) best_rel = best_relocate(current, instance, tabu, iteration, tenure);
        if (strategy.swap) best_swap_m = best_swap(current, instance, tabu, iteration, tenure);
        if (strategy.two_opt) best_2opt = best_two_opt(current, instance, tabu, iteration, tenure);
        if (strategy.resat) best_resat_m = best_resat(current, instance, tabu, iteration, tenure);

        bool have_move = false;
        double best_delta = 0.0;
        int move_type = -1;

        auto consider = [&](bool valid, double delta, int type) {
            if (!valid) return;
            if (!have_move || delta < best_delta) {
                have_move = true;
                best_delta = delta;
                move_type = type;
            }
        };
        consider(best_rel.valid, best_rel.delta, 0);
        consider(best_swap_m.valid, best_swap_m.delta, 1);
        consider(best_2opt.valid, best_2opt.delta, 2);
        consider(best_resat_m.valid, best_resat_m.delta, 3);

        if (!have_move) {
            ++iterations_since_any_improvement;
            // Accept worsening move periodically to escape local optima
            if (iterations_since_any_improvement > 100) {
                const int nt = static_cast<int>(current.trips.size());
                if (nt >= 2) {
                    int from = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(nt)));
                    const int k_from = static_cast<int>(current.trips[static_cast<size_t>(from)].customers.size());
                    if (k_from > 0) {
                        int pos = static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(k_from))) + 1;
                        int customer = current.trips[static_cast<size_t>(from)].customers[static_cast<size_t>(pos - 1)];
                        const double limit = capacity_limit(instance);
                        if (instance.demand(customer) <= limit) {
                            current.trips[static_cast<size_t>(from)].customers.erase(
                                current.trips[static_cast<size_t>(from)].customers.begin() + (pos - 1));
                            const int ns = instance.num_satellites();
                            int sat = instance.satellite(static_cast<int>(rng.uniform_below(static_cast<std::uint64_t>(ns))));
                            Trip ntrip;
                            ntrip.satellite = sat;
                            ntrip.customers.push_back(customer);
                            current.trips.push_back(std::move(ntrip));
                            rebuild_main_tour(instance, current);
                            current_cost = evaluate(instance, current);
                            tabu.clear();
                            iterations_since_any_improvement = 0;
                            continue;
                        }
                    }
                }
            }
            // Diversify: perturb when stuck
            perturb(current, instance, rng, 3);
            rebuild_main_tour(instance, current);
            current_cost = evaluate(instance, current);
            tabu.clear();
            iterations_since_improvement = 0;
            iterations_since_any_improvement = 0;
            continue;
        }
        iterations_since_any_improvement = 0;

        bool is_tabu = false;
        if (move_type == 0 && best_rel.valid) {
            const std::uint64_t key = hash2(static_cast<std::uint64_t>(best_rel.customer),
                                             static_cast<std::uint64_t>(best_rel.from_trip));
            auto it = tabu.find(key);
            is_tabu = (it != tabu.end() && it->second > iteration);
        } else if (move_type == 1 && best_swap_m.valid) {
            const std::uint64_t key = hash2(static_cast<std::uint64_t>(best_swap_m.customer_a),
                                             static_cast<std::uint64_t>(best_swap_m.customer_b));
            auto it = tabu.find(key);
            is_tabu = (it != tabu.end() && it->second > iteration);
        } else if (move_type == 2 && best_2opt.valid) {
            const std::uint64_t key = hash2(static_cast<std::uint64_t>(best_2opt.trip),
                                             static_cast<std::uint64_t>(best_2opt.i * 1000 + best_2opt.j));
            auto it = tabu.find(key);
            is_tabu = (it != tabu.end() && it->second > iteration);
        } else if (move_type == 3 && best_resat_m.valid) {
            const std::uint64_t key = hash2(static_cast<std::uint64_t>(best_resat_m.trip),
                                             static_cast<std::uint64_t>(best_resat_m.old_satellite));
            auto it = tabu.find(key);
            is_tabu = (it != tabu.end() && it->second > iteration);
        }

        if (is_tabu) {
            if (current_cost + best_delta < best_cost - 1e-9 * std::max(1.0, best_cost)) {
                stats.aspiration_used++;
            } else {
                stats.tabu_rejected++;
                continue;
            }
        }

        if (move_type == 0 && best_rel.valid) {
            apply_relocate(current, best_rel);
            const std::uint64_t key = hash2(static_cast<std::uint64_t>(best_rel.customer),
                                             static_cast<std::uint64_t>(best_rel.from_trip));
            tabu[key] = iteration + kTabuTenure;
        } else if (move_type == 1 && best_swap_m.valid) {
            apply_swap(current, best_swap_m);
            const std::uint64_t key = hash2(static_cast<std::uint64_t>(best_swap_m.customer_a),
                                             static_cast<std::uint64_t>(best_swap_m.customer_b));
            tabu[key] = iteration + kTabuTenure;
        } else if (move_type == 2 && best_2opt.valid) {
            apply_two_opt(current, best_2opt);
            const std::uint64_t key = hash2(static_cast<std::uint64_t>(best_2opt.trip),
                                             static_cast<std::uint64_t>(best_2opt.i * 1000 + best_2opt.j));
            tabu[key] = iteration + kTabuTenure;
        } else if (move_type == 3 && best_resat_m.valid) {
            apply_resat(current, best_resat_m);
            const std::uint64_t key = hash2(static_cast<std::uint64_t>(best_resat_m.trip),
                                             static_cast<std::uint64_t>(best_resat_m.old_satellite));
            tabu[key] = iteration + kTabuTenure;
        }

        rebuild_main_tour(instance, current);
        current_cost += best_delta;

        // Periodic full re-evaluation to prevent delta drift
        if (stats.iterations % 100 == 0) {
            current_cost = evaluate(instance, current);
        }

        if (current_cost < best_cost - 1e-9 * std::max(1.0, best_cost)) {
            best = current;
            best_cost = evaluate(instance, current);  // true cost
            stats.best_cost = best_cost;
            iterations_since_improvement = 0;
            if (on_improvement) on_improvement(best_cost);
        } else {
            ++iterations_since_improvement;
        }

        // Diversification: perturb when stuck in local optimum
        if (iterations_since_improvement >= kMaxStagnation) {
            perturb(current, instance, rng, 3);
            rebuild_main_tour(instance, current);
            current_cost = evaluate(instance, current);
            tabu.clear();
            iterations_since_improvement = 0;
        }
    }

    stats.stop_reason = "deadline";
    return best;
}

}  // namespace sttrpsd
