/**
 * @file satellite_sampler.cpp
 * @brief Kick context helpers and the uniform and pheromone samplers.
 */
#include "satellite_sampler.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace sttrpsd {

KickContext make_kick_context(const Instance& instance, const Solution& mother) {
    KickContext context{instance, mother, {}, std::vector<int>(static_cast<size_t>(instance.num_nodes()), -1)};
    for (const Trip& trip : mother.trips) {
        context.open.push_back(trip.satellite);
        for (int c : trip.customers) context.served_by[static_cast<size_t>(c)] = trip.satellite;
    }
    std::sort(context.open.begin(), context.open.end());
    context.open.erase(std::unique(context.open.begin(), context.open.end()), context.open.end());
    return context;
}

double saving(const KickContext& context, int c, int s) {
    const int current = context.served_by[static_cast<size_t>(c)];
    return context.instance.distance(c, current) - context.instance.distance(c, s);
}

double open_potential(const KickContext& context, int s) {
    double total = 0.0;
    for (int k = 0; k < context.instance.num_customers(); ++k) {
        total += std::max(0.0, saving(context, context.instance.customer(k), s));
    }
    return total;
}

int served_count(const KickContext& context, int s) {
    int count = 0;
    for (int k = 0; k < context.instance.num_customers(); ++k) {
        count += context.served_by[static_cast<size_t>(context.instance.customer(k))] == s;
    }
    return count;
}

int UniformSampler::choose_close(const KickContext& context, Rng& rng) {
    assert(!context.open.empty());
    return context.open[static_cast<size_t>(rng.uniform_below(context.open.size()))];
}

int UniformSampler::choose_open(const KickContext& context, const std::vector<int>& candidates, Rng& rng) {
    (void)context;
    assert(!candidates.empty());
    return candidates[static_cast<size_t>(rng.uniform_below(candidates.size()))];
}

namespace {

/** @brief Normalises nonnegative weights into probabilities (uniform if they sum to 0). */
std::vector<double> normalise(std::vector<double> weights) {
    double total = 0.0;
    for (double w : weights) total += w;
    for (double& w : weights) w = total > 0.0 ? w / total : 1.0 / static_cast<double>(weights.size());
    return weights;
}

/** @brief Roulette-wheel draw of an index according to @p probabilities. */
size_t draw(const std::vector<double>& probabilities, Rng& rng) {
    const double r = rng.uniform01();
    double cumulative = 0.0;
    for (size_t i = 0; i < probabilities.size(); ++i) {
        cumulative += probabilities[i];
        if (r < cumulative) return i;
    }
    return probabilities.size() - 1;  // rounding: the last one
}

}  // namespace

PheromoneSampler::PheromoneSampler(const Instance& instance, double alpha, double beta, double rho,
                                   double tau_min, double tau_max)
    : alpha_(alpha), beta_(beta), rho_(rho), tau_min_(tau_min), tau_max_(tau_max),
      tau_(static_cast<size_t>(instance.num_nodes()), tau_max) {}

std::vector<double> PheromoneSampler::close_probabilities(const KickContext& context) const {
    std::vector<double> weights;
    for (int s : context.open) {
        const double count = std::max(1, served_count(context, s));
        weights.push_back(std::pow(1.0 / tau(s), alpha_) * std::pow(1.0 / count, beta_));
    }
    return normalise(weights);
}

std::vector<double> PheromoneSampler::open_probabilities(const KickContext& context,
                                                         const std::vector<int>& candidates) const {
    std::vector<double> weights;
    for (int s : candidates) {
        weights.push_back(std::pow(tau(s), alpha_) * std::pow(open_potential(context, s), beta_));
    }
    return normalise(weights);
}

int PheromoneSampler::choose_close(const KickContext& context, Rng& rng) {
    assert(!context.open.empty());
    return context.open[draw(close_probabilities(context), rng)];
}

int PheromoneSampler::choose_open(const KickContext& context, const std::vector<int>& candidates, Rng& rng) {
    assert(!candidates.empty());
    return candidates[draw(open_probabilities(context, candidates), rng)];
}

void PheromoneSampler::end_of_generation(const Solution& mother) {
    std::vector<bool> used(tau_.size(), false);
    for (const Trip& trip : mother.trips) used[static_cast<size_t>(trip.satellite)] = true;
    for (size_t s = 0; s < tau_.size(); ++s) {
        const double updated = (1.0 - rho_) * tau_[s] + rho_ * (used[s] ? 1.0 : 0.0);
        tau_[s] = std::min(tau_max_, std::max(tau_min_, updated));
    }
}

}  // namespace sttrpsd
