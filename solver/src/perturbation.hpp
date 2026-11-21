/**
 * @file perturbation.hpp
 * @brief How the metaheuristic builds a daughter from the current mother.
 *
 * The MS-ELS loop (meta.hpp) only knows this small interface: "give me a new,
 * feasible, not yet improved solution derived from the mother". Each variant
 * hides its own details behind it:
 *
 *  - GiantTourMutation (the paper): Concat(mother) -> Mutate(b) -> Split.
 *  - SatelliteKick (our contribution): close or open one satellite, then Split.
 *
 * Every daughter is feasible by construction because it comes out of Split.
 * The loop then improves it with the local search (VND).
 */
#pragma once

#include <vector>

#include "instance.hpp"
#include "main_tour.hpp"
#include "rng.hpp"
#include "satellite_sampler.hpp"
#include "solution.hpp"

namespace sttrpsd {

/** @brief A way of deriving a daughter from the mother. */
class Perturbation {
public:
    virtual ~Perturbation() = default;

    /**
     * @brief Builds one daughter.
     * @param mother Current mother (feasible).
     * @param mother_tour Concat(mother), computed once per generation by the loop.
     * @param b Current mutation strength of the ELS (1..bmax).
     * @param[out] daughter The new solution, feasible, before local search.
     * @return false if no daughter could be built (a "null" perturbation).
     */
    virtual bool perturb(const Solution& mother, const std::vector<int>& mother_tour, int b,
                         Solution& daughter) = 0;
};

/**
 * @brief The paper's perturbation: exchange b pairs of customers in the giant
 *        tour of the mother, then Split it over all the satellites.
 */
class GiantTourMutation final : public Perturbation {
public:
    /**
     * @param instance Problem data.
     * @param cache Main-tour cache shared with the local search.
     * @param rng Random stream of the paper's path (Mutate only).
     */
    GiantTourMutation(const Instance& instance, MainTourCache& cache, Rng& rng);

    /** @copydoc Perturbation::perturb */
    bool perturb(const Solution& mother, const std::vector<int>& mother_tour, int b,
                 Solution& daughter) override;

private:
    const Instance& instance_;
    MainTourCache& cache_;
    Rng& rng_;
    std::vector<int> satellites_;  ///< All satellites: Split may use any of them.
};


/** @brief The two kinds of satellite kick. */
enum class KickKind { Close = 0, Open = 1 };

/** @brief Counters of one kind of satellite kick (printed on stderr). */
struct KickCounters {
    long long tried = 0;     ///< Kicks attempted (one satellite chosen and Split run).
    long long null = 0;      ///< Open kicks whose Split did not use the new satellite (no daughter).
    long long reverted = 0;  ///< Daughters whose VND undid the kick (reopened s / closed s').
    long long accepted = 0;  ///< Kick daughters that became the new mother.
};

/**
 * @brief Our perturbation: close an open satellite or open a closed one.
 *
 * Close s (needs at least two open satellites): Split the mother's giant tour
 * (no mutation) with every satellite allowed except s. The trips of s are cut
 * again and moved to other satellites.
 *
 * Open s' (a closed satellite that at least two customers would be closer
 * to): one customer moved alone to s' would be sent back at once by the VND
 * (returning it closes s' and saves the whole detour of the main tour), so
 * the kick moves a BLOCK of customers at once:
 *   1. saving(c) = d(c, current satellite of c) - d(c, s'), kept if > 0;
 *   2. block size k = max(3, round(f * n)), f uniform in [f_min, f_max],
 *      at most the number of customers with a positive saving;
 *   3. the k customers are drawn among the 2k largest savings, so the kick
 *      differs between calls, and chained by nearest neighbour from s';
 *   4. the block is taken out of the giant tour and put back, contiguous, at
 *      the place that matches the cheapest insertion of s' in the main tour;
 *   5. Split with the satellites of the mother plus s'.
 * If Split does not use s', the kick is null: another s' is drawn (at most 3
 * attempts). The caller falls back to the paper's perturbation when no kick
 * is possible or all attempts are null.
 *
 * The kind is drawn with probability 1/2 each (the other kind if only one is
 * possible). All draws use the kick's own random stream.
 */
class SatelliteKick final : public Perturbation {
public:
    /**
     * @param instance Problem data.
     * @param cache Main-tour cache shared with the local search.
     * @param rng Random stream of the satellite kicks (separate from the paper's).
     * @param sampler Chooses which satellite to close or open.
     * @param f_min Smallest block size, as a fraction of n.
     * @param f_max Largest block size, as a fraction of n.
     */
    SatelliteKick(const Instance& instance, MainTourCache& cache, Rng& rng, SatelliteSampler& sampler,
                  double f_min, double f_max);

    /** @copydoc Perturbation::perturb (b is not used: kicks have no strength parameter) */
    bool perturb(const Solution& mother, const std::vector<int>& mother_tour, int b,
                 Solution& daughter) override;

    /** @brief Close kick on a given satellite (public for the tests). */
    void close_satellite(const Solution& mother, const std::vector<int>& mother_tour, int s, Solution& daughter);

    /**
     * @brief Open kick on a given closed satellite (public for the tests).
     * @return false if the kick is null (Split did not use @p s).
     */
    bool open_satellite(const KickContext& context, int s, Solution& daughter);

    /** @brief Closed satellites that at least two customers would be closer to. */
    std::vector<int> open_candidates(const KickContext& context) const;

    /** @brief After the VND: counts the last kick as reverted if the VND undid it. */
    void note_improved(const Solution& improved);

    /** @brief The last kick's daughter became the mother. */
    void note_accepted(KickKind kind) { counters_[static_cast<int>(kind)].accepted++; }

    /** @brief Kind of the last successful kick. */
    KickKind last_kind() const { return last_kind_; }

    /** @brief Counters of one kind. */
    const KickCounters& counters(KickKind kind) const { return counters_[static_cast<int>(kind)]; }

private:
    const Instance& instance_;
    MainTourCache& cache_;
    Rng& rng_;
    SatelliteSampler& sampler_;
    double f_min_;
    double f_max_;
    KickCounters counters_[2];
    KickKind last_kind_ = KickKind::Close;
    int last_satellite_ = -1;
};

}  // namespace sttrpsd
