/**
 * @file rng.hpp
 * @brief Small, portable pseudo-random number generator.
 *
 * The standard library's distributions (std::uniform_int_distribution, ...)
 * are implementation-defined, so the same seed can give different sequences
 * with libstdc++, libc++ and MSVC. To keep Sessions 2 and 3 reproducible on
 * every platform we use our own generator (SplitMix64, Steele et al. 2014)
 * and our own bounded-integer routine. std::random_device is never used:
 * the only source of randomness is the --seed argument.
 *
 * The Session 1 greedy is deterministic and does not draw any number; the
 * generator is created from the seed so that later methods can use it.
 */
#pragma once

#include <cstdint>

namespace sttrpsd {

/**
 * @brief SplitMix64 generator: 64-bit state, one addition and a mixing step.
 */
class Rng {
public:
    /** @brief Seeds the generator; equal seeds always give equal sequences. */
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    /** @brief Returns the next 64-bit pseudo-random value. */
    std::uint64_t next_u64() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    /**
     * @brief Returns a uniform integer in [0, bound).
     * @param bound Exclusive upper bound; must be positive.
     *
     * Uses rejection sampling so that every value is exactly equally likely
     * (a plain modulo would slightly favour small values).
     */
    std::uint64_t uniform_below(std::uint64_t bound) {
        const std::uint64_t limit = UINT64_MAX - (UINT64_MAX % bound);
        std::uint64_t value = next_u64();
        while (value >= limit) value = next_u64();
        return value % bound;
    }

    /** @brief Returns a uniform double in [0, 1) using the top 53 bits. */
    double uniform01() { return static_cast<double>(next_u64() >> 11) * 0x1.0p-53; }

private:
    std::uint64_t state_;
};

}  // namespace sttrpsd
