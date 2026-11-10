/**
 * @file timer.hpp
 * @brief Wall-clock time measurement and deadline handling.
 *
 * The harness measures wall-clock time from process creation, so the solver
 * starts a Stopwatch on the first line of main() and derives a Deadline from
 * the --time-limit argument minus a safety margin. The greedy constructor
 * finishes in milliseconds, but local search (Session 2) and the
 * metaheuristic (Session 3) will poll Deadline::expired() in their loops.
 */
#pragma once

#include <algorithm>
#include <chrono>

namespace sttrpsd {

/**
 * @brief Measures elapsed wall-clock time with a monotonic clock.
 *
 * std::chrono::steady_clock never jumps backwards (unlike the system clock),
 * which makes it the right choice for time budgets.
 */
class Stopwatch {
public:
    /** @brief Starts measuring immediately. */
    Stopwatch() : start_(std::chrono::steady_clock::now()) {}

    /** @brief Returns the seconds elapsed since construction. */
    double elapsed_seconds() const {
        const auto now = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(now - start_).count();
    }

private:
    std::chrono::steady_clock::time_point start_;
};

/**
 * @brief A point in time, relative to a Stopwatch, after which work must stop.
 *
 * The usable budget is the time limit minus a safety margin that leaves room
 * for writing the solution file and exiting cleanly:
 * margin = max(0.5 s, 5% of the limit), never more than the limit itself.
 */
class Deadline {
public:
    /**
     * @brief Builds a deadline from the user-supplied time limit.
     * @param clock Stopwatch started at the beginning of main().
     * @param time_limit_seconds Total wall-clock budget given by --time-limit.
     */
    Deadline(const Stopwatch& clock, double time_limit_seconds)
        : clock_(clock),
          budget_seconds_(std::max(0.0, time_limit_seconds - safety_margin(time_limit_seconds))) {}

    /** @brief Safety margin (seconds) reserved for output and process exit. */
    static double safety_margin(double time_limit_seconds) {
        return std::min(time_limit_seconds, std::max(0.5, 0.05 * time_limit_seconds));
    }

    /** @brief Usable seconds measured from the start of the Stopwatch. */
    double budget_seconds() const { return budget_seconds_; }

    /** @brief Seconds left before the deadline (0 when expired). */
    double remaining_seconds() const {
        return std::max(0.0, budget_seconds_ - clock_.elapsed_seconds());
    }

    /** @brief True once the usable budget has been consumed. */
    bool expired() const { return clock_.elapsed_seconds() >= budget_seconds_; }

private:
    const Stopwatch& clock_;
    double budget_seconds_;
};

}  // namespace sttrpsd
