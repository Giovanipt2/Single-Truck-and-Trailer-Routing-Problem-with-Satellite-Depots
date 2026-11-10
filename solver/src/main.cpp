/**
 * @file main.cpp
 * @brief Entry point of sttrpsd_solver: read, solve, verify, write, log.
 *
 * Exit codes: 0 success; 1 instance cannot be read or is invalid;
 * 2 bad command-line arguments; 3 no valid solution could be built;
 * 4 the solution file cannot be written.
 *
 * Standard error receives one short summary line (method, cost, time);
 * the solution JSON never contains logs or the cost.
 */
#include <cinttypes>
#include <cstdio>
#include <string>
#include <vector>

#include "cli.hpp"
#include "greedy.hpp"
#include "instance.hpp"
#include "platform.hpp"
#include "rng.hpp"
#include "solution.hpp"
#include "solution_io.hpp"
#include "timer.hpp"

namespace sttrpsd {
namespace {

/**
 * @brief Runs the method selected by --method.
 *
 * Sessions 2 and 3 add their methods here (e.g. "local_search" starting from
 * build_greedy() and stopping when deadline.expired()). The deadline and the
 * random generator are already passed so that those methods fit in directly.
 */
Solution solve(const Instance& instance, const Options& options, const Deadline& deadline,
               Rng& rng) {
    (void)deadline;  // the greedy finishes in milliseconds
    (void)rng;       // the greedy is deterministic
    if (options.method == "greedy") return build_greedy(instance);
    return build_greedy(instance);  // unreachable: parse_arguments() rejects unknown methods
}

/** @brief Prints up to three validation errors on stderr. */
void report_errors(const char* what, const std::vector<std::string>& errors) {
    std::fprintf(stderr, "warning: %s failed validation (%zu errors)\n", what, errors.size());
    for (size_t i = 0; i < errors.size() && i < 3; ++i) {
        std::fprintf(stderr, "  - %s\n", errors[i].c_str());
    }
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
    Solution solution = solve(instance, options, deadline, rng);
    std::string status = "ok";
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

    const std::string text = solution_to_json(instance, solution, options.method, options.seed);
    if (!write_file_atomically(options.solution_path, text, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 4;
    }
    std::fprintf(stderr, "method=%s status=%s cost=%.17g time=%.6fs seed=%" PRIu64 "\n",
                 options.method.c_str(), status.c_str(), cost, clock.elapsed_seconds(),
                 options.seed);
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
