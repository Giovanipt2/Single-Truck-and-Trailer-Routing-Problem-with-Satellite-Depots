/**
 * @file satellite_sampler.hpp
 * @brief Which satellite the satellite kick closes or opens (Session 3, our contribution).
 *
 * The satellite kick (perturbation.hpp) asks a sampler for one satellite to
 * close (among the open ones) or to open (among the closed candidates). The
 * sampler is a small interface so the kick does not depend on how the choice
 * is made:
 *
 *  - UniformSampler: every candidate equally likely (the baseline of idea 1);
 *  - PheromoneSampler: ACO-style memory (idea 2).
 */
#pragma once

#include <vector>

#include "instance.hpp"
#include "rng.hpp"
#include "solution.hpp"

namespace sttrpsd {

/** @brief What a sampler may look at when choosing a satellite. */
struct KickContext {
    const Instance& instance;    ///< Problem data.
    const Solution& mother;      ///< Current mother.
    std::vector<int> open;       ///< Satellites with at least one trip in the mother (sorted).
    std::vector<int> served_by;  ///< Satellite of each customer in the mother (by node index; -1 otherwise).
};

/** @brief Builds the context of a mother (open satellites and customer -> satellite). */
KickContext make_kick_context(const Instance& instance, const Solution& mother);

/**
 * @brief Saving of customer @p c if it were served from satellite @p s:
 *        d(c, current satellite of c) - d(c, s).
 */
double saving(const KickContext& context, int c, int s);

/** @brief Opening potential of a closed satellite: sum of the positive savings of all customers. */
double open_potential(const KickContext& context, int s);

/** @brief Number of customers served by satellite @p s in the mother. */
int served_count(const KickContext& context, int s);

/** @brief Chooses the satellite of a satellite kick. */
class SatelliteSampler {
public:
    virtual ~SatelliteSampler() = default;

    /**
     * @brief Satellite to close, among context.open (at least two are open).
     * @return A satellite of context.open.
     */
    virtual int choose_close(const KickContext& context, Rng& rng) = 0;

    /**
     * @brief Satellite to open, among @p candidates (closed satellites that at
     *        least two customers would be closer to). @p candidates is nonempty.
     */
    virtual int choose_open(const KickContext& context, const std::vector<int>& candidates, Rng& rng) = 0;

    /** @brief Called at the end of every generation with the current mother (memory update). */
    virtual void end_of_generation(const Solution& mother) { (void)mother; }
};

/** @brief Uniform choice: the baseline without memory. */
class UniformSampler final : public SatelliteSampler {
public:
    /** @copydoc SatelliteSampler::choose_close */
    int choose_close(const KickContext& context, Rng& rng) override;
    /** @copydoc SatelliteSampler::choose_open */
    int choose_open(const KickContext& context, const std::vector<int>& candidates, Rng& rng) override;
};

/**
 * @brief Pheromone memory in the style of ant colony optimisation (MAX-MIN bounds).
 *
 * This is NOT a full ACO (no ant builds a whole solution): it is an ACO-style
 * memory that only guides which satellite the kick closes or opens; Split and
 * the VND play the role of the construction.
 *
 * One pheromone value tau_s in [tau_min, tau_max] per satellite, started at
 * tau_max and kept for the whole run, across the restarts of the multi-start
 * (this is the memory the multi-start alone does not have). At the end of
 * each generation:
 *     tau_s <- (1 - rho) * tau_s + rho * [s is used by the mother]
 * clamped to [tau_min, tau_max], so a closed satellite never becomes
 * impossible to try.
 *
 * Open s' with probability proportional to tau_s^alpha * eta_s^beta, where
 * eta_s = open_potential (sum of the positive savings): satellites that good
 * mothers used and that many customers would be closer to.
 * Close s with probability proportional to (1/tau_s)^alpha * (1/n_s)^beta,
 * n_s = customers served by s. Note: open satellites usually all have a high
 * tau, so when closing the heuristic part (few customers) matters more than
 * the pheromone; the pheromone is mostly informative when opening.
 */
class PheromoneSampler final : public SatelliteSampler {
public:
    /**
     * @param instance Problem data.
     * @param alpha Weight of the pheromone.
     * @param beta Weight of the heuristic.
     * @param rho Evaporation rate (0 < rho <= 1).
     * @param tau_min Lower bound of the pheromone (> 0).
     * @param tau_max Upper bound and initial value of the pheromone.
     */
    PheromoneSampler(const Instance& instance, double alpha, double beta, double rho, double tau_min,
                     double tau_max);

    /** @copydoc SatelliteSampler::choose_close */
    int choose_close(const KickContext& context, Rng& rng) override;
    /** @copydoc SatelliteSampler::choose_open */
    int choose_open(const KickContext& context, const std::vector<int>& candidates, Rng& rng) override;
    /** @brief Evaporation and deposit on the satellites used by the mother. */
    void end_of_generation(const Solution& mother) override;

    /** @brief Selection probabilities of closing each satellite of context.open (same order). */
    std::vector<double> close_probabilities(const KickContext& context) const;
    /** @brief Selection probabilities of opening each candidate (same order). */
    std::vector<double> open_probabilities(const KickContext& context, const std::vector<int>& candidates) const;
    /** @brief Current pheromone of a satellite. */
    double tau(int satellite) const { return tau_[static_cast<size_t>(satellite)]; }

private:
    double alpha_, beta_, rho_, tau_min_, tau_max_;
    std::vector<double> tau_;  ///< By node index (only satellites are used).
};

}  // namespace sttrpsd
