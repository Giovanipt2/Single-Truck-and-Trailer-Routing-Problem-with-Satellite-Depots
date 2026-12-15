/**
 * @file main.cpp
 * @brief Entry point of sttrpsd_solver: read, solve, verify, write, log.
 *
 * Exit codes: 0 success; 1 instance cannot be read or is invalid;
 * 2 bad command-line arguments; 3 no valid solution could be built;
 * 4 the solution file cannot be written.
 *
 * Standard error receives one short summary line, always the last line:
 *   method=… status=… cost=… time=…s seed=…   [ls only: greedy_cost=… iterations=…
 *   moves=2opt:a,relocate:b,resat:c stop=local_optimum|deadline ops=…]
 * The local search also prints one "trace t=<s> cost=<c>" line per improvement
 * (at most 1000 lines, about 44 KB, below the harness's 64 KiB log limit, so
 * the summary line is never truncated).
 * The solution JSON never contains logs or the cost.
 */
#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "cli.hpp"
#include "greedy.hpp"
#include "instance.hpp"
#include "local_search.hpp"
#include "meta.hpp"
#include "platform.hpp"
#include "rng.hpp"
#include "solution.hpp"
#include "solution_io.hpp"
#include "timer.hpp"
#include "ls_search.hpp"
#include "ls_vns.hpp"
#include "simulated_annealing.hpp"

namespace sttrpsd {
namespace {

/** @brief Prints up to three validation errors on stderr. */
void report_errors(const char* what, const std::vector<std::string>& errors) {
    std::fprintf(stderr, "warning: %s failed validation (%zu errors)\n", what, errors.size());
    for (size_t i = 0; i < errors.size() && i < 3; ++i) {
        std::fprintf(stderr, "  - %s\n", errors[i].c_str());
    }
}

/**
 * @brief Prints "trace t=<s> cost=<c>" lines (one per improvement).
 *
 * At most 1000 lines (about 44 bytes each), so stderr stays below the
 * harness's 64 KiB capture limit; a truncated log would lose the final
 * summary line. The summary line always records the final cost.
 */
class TraceLog {
public:
    /** @param clock Stopwatch started on the first line of main(). */
    explicit TraceLog(const Stopwatch& clock) : clock_(clock) {}

    /** @brief Reports a new current cost (printed unless the line budget is used up). */
    void add(double cost) {
        if (lines_ >= kMaxLines) return;
        std::fprintf(stderr, "trace t=%.6f cost=%.17g\n", clock_.elapsed_seconds(), cost);
        ++lines_;
    }

private:
    static constexpr int kMaxLines = 1000;
    const Stopwatch& clock_;
    int lines_ = 0;
};

/** @brief What solve() returns: the solution and the method-specific log fields. */
struct SolveResult {
    Solution solution;
    std::string status = "ok";  ///< "ok", "greedy_fallback" (ls rejected) or "ls_fallback" (meta rejected).
    std::string details;        ///< Extra "key=value" fields for the summary line (ls only).
};

/**
 * @brief The metaheuristic branch of solve(): run, log, check.
 *
 * The summary fields include overshoot_ms = time at which the search really
 * stopped minus the usable budget of the Deadline (negative when it stopped
 * early, e.g. with --max-daughters).
 */
SolveResult solve_meta(const Instance& instance, const Options& options, const Deadline& deadline,
                       const Stopwatch& clock, const Solution& greedy) {
    SolveResult result;
    TraceLog trace(clock);
    MetaStats stats;
    result.solution = run_meta(instance, greedy, deadline, options.meta, options.seed, stats,
                               [&trace](double cost) { trace.add(cost); });
    const double overshoot_ms = 1000.0 * (clock.elapsed_seconds() - deadline.budget_seconds());
    const double ms_per_daughter =
        stats.daughters > 0 ? 1000.0 * stats.search_seconds / static_cast<double>(stats.daughters) : 0.0;
    const double same_pct =
        stats.daughters > 0 ? 100.0 * static_cast<double>(stats.same_as_mother) / static_cast<double>(stats.daughters) : 0.0;
    // Kick counters: tried/null/reverted/accepted for each kind.
    char buffer[768];
    std::snprintf(buffer, sizeof(buffer),
                  " greedy_cost=%.17g ls_cost=%.17g restarts=%lld generations=%lld daughters=%lld"
                  " paper=%lld sat=%lld kick_fallbacks=%lld close=%lld/%lld/%lld/%lld open=%lld/%lld/%lld/%lld"
                  " same_as_mother=%.1f%% mother_updates=%lld best_updates=%lld"
                  " rejected=%lld cache=%zu ms_per_daughter=%.3f overshoot_ms=%.1f stop=%s config=%s",
                  stats.greedy_cost, stats.ls_cost, stats.restarts, stats.generations, stats.daughters,
                  stats.paper_daughters, stats.sat_daughters, stats.kick_fallbacks, stats.close_tried,
                  stats.close_null, stats.close_reverted, stats.close_accepted, stats.open_tried,
                  stats.open_null, stats.open_reverted, stats.open_accepted, same_pct,
                  stats.mother_updates, stats.best_updates, stats.rejected, stats.cache_peak,
                  ms_per_daughter, overshoot_ms, stats.stop_reason.c_str(), options.meta.to_string().c_str());
    result.details = buffer;

    std::vector<std::string> errors;
    if (!validate(instance, result.solution, errors)) {
        report_errors("metaheuristic", errors);
        LocalSearchStats ls_stats;  // the plain ls result: deterministic, a few milliseconds
        result.solution = local_search(instance, greedy, deadline, LocalSearchOps(), ls_stats, {});
        result.status = "ls_fallback";
    }
    return result;
}

/**
 * @brief Runs the method selected by --method.
 *
 *  - greedy: the Session 1 constructor, unchanged.
 *  - ls:     greedy, then the local search (VND) until a local optimum or the
 *            deadline. Its result is checked before being accepted: it must be
 *            feasible and its tracked cost (sum of the deltas) must agree with
 *            evaluate() within 1e-6 relative; otherwise a warning is printed
 *            and the greedy solution is returned instead.
 *
 *  - meta:   the MS-ELS (meta.hpp), started from ls(greedy) and stopped by the
 *            deadline. If its result were infeasible, a warning is printed and
 *            the plain local search result is returned instead.
 *
 * The random generator of main() is not used: the metaheuristic derives its
 * own streams from the seed (greedy and local search are deterministic).
 */
SolveResult solve(const Instance& instance, const Options& options, const Deadline& deadline,
                  Rng& rng, const Stopwatch& clock) {
    (void)rng;
    SolveResult result;
    const Solution greedy = build_greedy(instance);
    if (options.method == "greedy") {
        result.solution = greedy;
        return result;
    }
    if (options.method == "meta") return solve_meta(instance, options, deadline, clock, greedy);

    TraceLog trace(clock);

    if (options.method == "vnd") {
        VndOps vnd_ops;
        vnd_ops.main = options.ops.main;
        vnd_ops.two_opt = options.ops.two_opt;
        vnd_ops.relocate = options.ops.relocate;
        vnd_ops.swap = true;   // LocalSearchOps has no swap; VND always includes it
        vnd_ops.resat = options.ops.resat;
        VndStats vnd_stats;
        result.solution = ls_search(instance, greedy, deadline, vnd_ops, vnd_stats,
                                     [&trace](double cost) { trace.add(cost); });
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      " greedy_cost=%.17g iterations=%d moves=2opt:%d,relocate:%d,swap:%d,resat:%d stop=%s ops=%s",
                      vnd_stats.start_cost, vnd_stats.iterations, vnd_stats.moves_two_opt,
                      vnd_stats.moves_relocate, vnd_stats.moves_swap, vnd_stats.moves_resat,
                      vnd_stats.stop_reason.c_str(), vnd_ops.to_string().c_str());
        result.details = buffer;

        std::vector<std::string> errors;
        if (!validate(instance, result.solution, errors)) {
            report_errors("vnd", errors);
            result.solution = greedy;
            result.status = "greedy_fallback";
            return result;
        }
        const double recomputed = evaluate(instance, result.solution);
        if (std::fabs(vnd_stats.tracked_cost - recomputed) > 1e-6 * std::max(1.0, std::fabs(recomputed))) {
            std::fprintf(stderr, "warning: vnd tracked cost %.17g != evaluate() %.17g\n",
                         vnd_stats.tracked_cost, recomputed);
            result.solution = greedy;
            result.status = "greedy_fallback";
            return result;
        }
        return result;
    }

    if (options.method == "vns") {
        VnsOps vns_ops;
        vns_ops.main = options.ops.main;
        vns_ops.two_opt = options.ops.two_opt;
        vns_ops.relocate = options.ops.relocate;
        vns_ops.swap = true;
        vns_ops.resat = options.ops.resat;
        VnsStats vns_stats;
        result.solution = vns_search(instance, greedy, deadline, vns_ops, vns_stats,
                                     rng,
                                     [&trace](double cost) { trace.add(cost); });
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      " greedy_cost=%.17g iterations=%d shakes=%d improvements=%d stop=%s ops=%s",
                      vns_stats.start_cost, vns_stats.iterations, vns_stats.shakes,
                      vns_stats.improvements, vns_stats.stop_reason.c_str(), vns_ops.to_string().c_str());
        result.details = buffer;

        std::vector<std::string> errors;
        if (!validate(instance, result.solution, errors)) {
            report_errors("vns", errors);
            result.solution = greedy;
            result.status = "greedy_fallback";
            return result;
        }
        const double recomputed = evaluate(instance, result.solution);
        if (std::fabs(vns_stats.best_cost - recomputed) > 1e-6 * std::max(1.0, std::fabs(recomputed))) {
            std::fprintf(stderr, "warning: vns best cost %.17g != evaluate() %.17g\n",
                         vns_stats.best_cost, recomputed);
            result.solution = greedy;
            result.status = "greedy_fallback";
            return result;
        }
        return result;
    }

    if (options.method == "sa") {
        SAStrategy sa_strategy;
        sa_strategy.relocate = true;
        sa_strategy.swap = true;
        sa_strategy.two_opt = options.ops.two_opt;
        SAStats sa_stats;
        result.solution = sa_search(instance, greedy, deadline, sa_strategy, sa_stats,
                                     rng,
                                     [&trace](double cost) { trace.add(cost); });
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      " greedy_cost=%.17g iterations=%d accepts=%d improvements=%d stop=%s ops=%s",
                      sa_stats.start_cost, sa_stats.iterations, sa_stats.accepts,
                      sa_stats.improvements, sa_stats.stop_reason.c_str(), sa_strategy.to_string().c_str());
        result.details = buffer;

        std::vector<std::string> errors;
        if (!validate(instance, result.solution, errors)) {
            report_errors("sa", errors);
            result.solution = greedy;
            result.status = "greedy_fallback";
            return result;
        }
        const double recomputed = evaluate(instance, result.solution);
        if (std::fabs(sa_stats.best_cost - recomputed) > 1e-6 * std::max(1.0, std::fabs(recomputed))) {
            std::fprintf(stderr, "warning: sa best cost %.17g != evaluate() %.17g\n",
                         sa_stats.best_cost, recomputed);
            result.solution = greedy;
            result.status = "greedy_fallback";
            return result;
        }
        return result;
    }

    LocalSearchStats stats;
    result.solution = local_search(instance, greedy, deadline, options.ops, stats,
                                   [&trace](double cost) { trace.add(cost); });
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer),
                  " greedy_cost=%.17g iterations=%d moves=2opt:%d,relocate:%d,resat:%d stop=%s ops=%s",
                  stats.start_cost, stats.iterations, stats.moves_two_opt, stats.moves_relocate,
                  stats.moves_resat, stats.stop_reason.c_str(), options.ops.to_string().c_str());
    result.details = buffer;

    std::vector<std::string> errors;
    if (!validate(instance, result.solution, errors)) {
        report_errors("local search", errors);
        result.solution = greedy;
        result.status = "greedy_fallback";
        return result;
    }
    const double recomputed = evaluate(instance, result.solution);
    if (std::fabs(stats.tracked_cost - recomputed) > 1e-6 * std::max(1.0, std::fabs(recomputed))) {
        std::fprintf(stderr, "warning: local search tracked cost %.17g != evaluate() %.17g\n",
                     stats.tracked_cost, recomputed);
        result.solution = greedy;
        result.status = "greedy_fallback";
    }
    return result;
}

/**
 * @brief The whole program once arguments are UTF-8 strings.
 * @param arguments Command-line arguments without the program name.
 * @param clock Stopwatch started on the first line of main().
 * @return Process exit code.
 */
int run(const std::vector<std::string>& arguments, const Stopwatch& clock) {
    Options options;
    std::string error;
    if (!parse_arguments(arguments, options, error)) {
        std::fprintf(stderr, "error: %s\n%s", error.c_str(), usage_text().c_str());
        return 2;
    }
    if (options.show_help) {
        std::fprintf(stdout, "%s", usage_text().c_str());
        return 0;
    }
    const Deadline deadline(clock, options.time_limit);
    Rng rng(options.seed);

    Instance instance;
    if (!Instance::load(options.instance_path, instance, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }

    // Build, then verify independently; fall back to a trivially safe solution.
    SolveResult result = solve(instance, options, deadline, rng, clock);
    Solution& solution = result.solution;
    std::string status = result.status;
    std::vector<std::string> errors;
    if (!validate(instance, solution, errors)) {
        report_errors(options.method.c_str(), errors);
        solution = build_trivial(instance);
        status = "fallback";
        if (!validate(instance, solution, errors)) {
            report_errors("fallback", errors);
            return 3;
        }
    }
    const double cost = evaluate(instance, solution);  // full recomputation

    const std::string ops = (options.method == "ls" || options.method == "vnd" || options.method == "vns" || options.method == "sa") ? options.ops.to_string() : "";
    const std::string text = solution_to_json(instance, solution, options.method, options.seed, ops);
    if (!write_file_atomically(options.solution_path, text, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 4;
    }
    std::fprintf(stderr, "method=%s status=%s cost=%.17g time=%.6fs seed=%" PRIu64 "%s\n",
                 options.method.c_str(), status.c_str(), cost, clock.elapsed_seconds(),
                 options.seed, result.details.c_str());
    return 0;
}

}  // namespace
}  // namespace sttrpsd

#ifdef _WIN32
/** @brief Windows entry point: UTF-16 arguments, converted to UTF-8 (link with -municode). */
int wmain(int argc, wchar_t** argv) {
    const sttrpsd::Stopwatch clock;  // first line: the harness counts time from process start
    std::vector<std::string> arguments;
    for (int i = 1; i < argc; ++i) arguments.push_back(sttrpsd::wide_to_utf8(argv[i]));
    return sttrpsd::run(arguments, clock);
}
#else
/** @brief POSIX entry point: arguments are already bytes (UTF-8 on macOS/Linux). */
int main(int argc, char** argv) {
    const sttrpsd::Stopwatch clock;  // first line: the harness counts time from process start
    std::vector<std::string> arguments(argv + 1, argv + argc);
    return sttrpsd::run(arguments, clock);
}
#endif
