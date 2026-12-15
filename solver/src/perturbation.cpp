/**
 * @file perturbation.cpp
 * @brief Implementation of the daughter-building perturbations.
 */
#include "perturbation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "giant_tour.hpp"
#include "split.hpp"

namespace sttrpsd {

GiantTourMutation::GiantTourMutation(const Instance& instance, MainTourCache& cache, Rng& rng)
    : instance_(instance), cache_(cache), rng_(rng), satellites_(all_satellites(instance)) {}

bool GiantTourMutation::perturb(const Solution& mother, const std::vector<int>& mother_tour, int b,
                                Solution& daughter) {
    (void)mother;  // the giant tour already carries everything this perturbation needs
    std::vector<int> tour = mother_tour;
    mutate(tour, b, rng_);
    daughter = solution_from_split(split_giant_tour(instance_, tour, satellites_), cache_);
    return true;
}


// ------------------------------------------------------------- satellite kick

SatelliteKick::SatelliteKick(const Instance& instance, MainTourCache& cache, Rng& rng,
                             SatelliteSampler& sampler, double f_min, double f_max)
    : instance_(instance), cache_(cache), rng_(rng), sampler_(sampler), f_min_(f_min), f_max_(f_max) {}

std::vector<int> SatelliteKick::open_candidates(const KickContext& context) const {
    std::vector<int> candidates;
    for (int k = 0; k < instance_.num_satellites(); ++k) {
        const int s = instance_.satellite(k);
        if (std::binary_search(context.open.begin(), context.open.end(), s)) continue;
        int closer = 0;
        for (int i = 0; i < instance_.num_customers() && closer < 2; ++i) {
            closer += saving(context, instance_.customer(i), s) > 0.0;
        }
        if (closer >= 2) candidates.push_back(s);
    }
    return candidates;
}

void SatelliteKick::close_satellite(const Solution& mother, const std::vector<int>& mother_tour, int s,
                                    Solution& daughter) {
    (void)mother;
    std::vector<int> allowed;
    for (int satellite : all_satellites(instance_)) {
        if (satellite != s) allowed.push_back(satellite);
    }
    daughter = solution_from_split(split_giant_tour(instance_, mother_tour, allowed), cache_);
}

bool SatelliteKick::open_satellite(const KickContext& context, int s, Solution& daughter) {
    const Solution& mother = context.mother;
    // 1. Customers that would be closer to s', largest saving first (ties: smallest index).
    std::vector<std::pair<double, int>> gains;
    for (int k = 0; k < instance_.num_customers(); ++k) {
        const int c = instance_.customer(k);
        const double g = saving(context, c, s);
        if (g > 0.0) gains.emplace_back(-g, c);
    }
    std::sort(gains.begin(), gains.end());
    // 2. Block size, a fraction of n drawn in [f_min, f_max].
    const double f = f_min_ + (f_max_ - f_min_) * rng_.uniform01();
    const int wanted = std::max(3, static_cast<int>(std::lround(f * instance_.num_customers())));
    const int k = std::min(wanted, static_cast<int>(gains.size()));
    // 3. k customers drawn among the 2k largest savings (partial Fisher-Yates shuffle).
    const int pool = std::min(2 * k, static_cast<int>(gains.size()));
    for (int i = 0; i < k; ++i) {
        const int j = i + static_cast<int>(rng_.uniform_below(static_cast<std::uint64_t>(pool - i)));
        std::swap(gains[static_cast<size_t>(i)], gains[static_cast<size_t>(j)]);
    }
    std::vector<int> remaining;
    std::vector<bool> in_block(static_cast<size_t>(instance_.num_nodes()), false);
    for (int i = 0; i < k; ++i) {
        remaining.push_back(gains[static_cast<size_t>(i)].second);
        in_block[static_cast<size_t>(gains[static_cast<size_t>(i)].second)] = true;
    }
    std::sort(remaining.begin(), remaining.end());
    // Chain the block by nearest neighbour from s' (ties: smallest index).
    std::vector<int> block;
    int position = s;
    while (!remaining.empty()) {
        size_t best = 0;
        for (size_t i = 1; i < remaining.size(); ++i) {
            if (instance_.distance(position, remaining[i]) < instance_.distance(position, remaining[best])) best = i;
        }
        position = remaining[best];
        block.push_back(position);
        remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(best));
    }
    // 4. Cheapest insertion of s' in the mother's main tour: after route position `after`.
    const std::vector<int>& tour = mother.main_tour;
    const auto route = [&](size_t i) { return (i == 0 || i == tour.size() + 1) ? Instance::depot() : tour[i - 1]; };
    size_t after = 0;
    double best_insertion = 0.0;
    for (size_t i = 0; i <= tour.size(); ++i) {
        const double cost = instance_.distance(route(i), s) + instance_.distance(s, route(i + 1)) -
                            instance_.distance(route(i), route(i + 1));
        if (i == 0 || cost < best_insertion) {
            best_insertion = cost;
            after = i;
        }
    }
    // The giant tour of the mother (Concat order) without the block, with the block put back there.
    std::vector<int> giant;
    if (after == 0) giant.insert(giant.end(), block.begin(), block.end());
    for (size_t i = 0; i < tour.size(); ++i) {
        for (const Trip& trip : mother.trips) {
            if (trip.satellite != tour[i]) continue;
            for (int c : trip.customers) {
                if (!in_block[static_cast<size_t>(c)]) giant.push_back(c);
            }
        }
        if (after == i + 1) giant.insert(giant.end(), block.begin(), block.end());
    }
    // 5. Split over the mother's satellites plus s'.
    std::vector<int> allowed = context.open;
    allowed.insert(std::lower_bound(allowed.begin(), allowed.end(), s), s);
    const SplitResult result = split_giant_tour(instance_, giant, allowed);
    bool uses_s = false;
    for (const Trip& trip : result.trips) uses_s = uses_s || trip.satellite == s;
    if (!uses_s) return false;
    daughter = solution_from_split(result, cache_);
    return true;
}

bool SatelliteKick::perturb(const Solution& mother, const std::vector<int>& mother_tour, int b,
                            Solution& daughter) {
    (void)b;
    const KickContext context = make_kick_context(instance_, mother);
    const bool can_close = context.open.size() >= 2;
    std::vector<int> candidates = open_candidates(context);
    const bool can_open = !candidates.empty();
    if (!can_close && !can_open) return false;
    const bool close = can_close && (!can_open || rng_.uniform01() < 0.5);
    if (close) {
        const int s = sampler_.choose_close(context, rng_);
        counters_[static_cast<int>(KickKind::Close)].tried++;
        close_satellite(mother, mother_tour, s, daughter);
        last_kind_ = KickKind::Close;
        last_satellite_ = s;
        return true;
    }
    for (int attempt = 0; attempt < 3 && !candidates.empty(); ++attempt) {
        const int s = sampler_.choose_open(context, candidates, rng_);
        counters_[static_cast<int>(KickKind::Open)].tried++;
        if (open_satellite(context, s, daughter)) {
            last_kind_ = KickKind::Open;
            last_satellite_ = s;
            return true;
        }
        counters_[static_cast<int>(KickKind::Open)].null++;
        candidates.erase(std::find(candidates.begin(), candidates.end(), s));
    }
    return false;
}

void SatelliteKick::note_improved(const Solution& improved) {
    bool uses = false;
    for (const Trip& trip : improved.trips) uses = uses || trip.satellite == last_satellite_;
    // Reverted: a closed satellite came back, or an opened one disappeared again.
    if ((last_kind_ == KickKind::Close) == uses) counters_[static_cast<int>(last_kind_)].reverted++;
}

}  // namespace sttrpsd
