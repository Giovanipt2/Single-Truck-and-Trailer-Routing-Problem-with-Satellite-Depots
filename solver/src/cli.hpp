/**
 * @file cli.hpp
 * @brief Command-line options of the solver.
 *
 * Harness contract: --instance <json> --solution <json> --seed <int>
 * --time-limit <seconds>. The optional --method selects the algorithm; the
 * harness never passes it, so the default must be the method we submit
 * (currently "meta" with the paper's perturbation: greedy, local search, then
 * the MS-ELS metaheuristic for the whole time budget). The development option
 * --ops (only with --method ls) enables a subset of the local search
 * components, for the ablation study of the report. --perturb, --sampler and
 * --max-daughters (only with --method meta) configure the metaheuristic; its
 * numeric parameters are fixed a priori and live in MetaConfig (meta.hpp).
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "local_search.hpp"
#include "meta.hpp"

namespace sttrpsd {

/** @brief Parsed command-line options. */
struct Options {
    std::string instance_path;   ///< Input instance JSON (UTF-8 path).
    std::string solution_path;   ///< Output solution JSON (UTF-8 path).
    std::uint64_t seed = 0;      ///< Random seed (recorded in the output metadata).
    double time_limit = 30.0;    ///< Wall-clock budget in seconds.
    std::string method = "meta"; ///< Algorithm name; see available_methods().
    LocalSearchOps ops;          ///< Local search components (--ops; all by default).
    MetaConfig meta;             ///< Metaheuristic parameters (--perturb, --sampler, --max-daughters).
    bool show_help = false;      ///< True when --help was requested.
};

/** @brief Names accepted by --method: "greedy", "ls" and "meta". */
const std::vector<std::string>& available_methods();

/** @brief Usage text printed by --help and after argument errors. */
std::string usage_text();

/**
 * @brief Parses the argument list (without the program name).
 * @param arguments Arguments as UTF-8 strings.
 * @param[out] options Parsed values.
 * @param[out] error Description of the problem when parsing fails.
 * @return true on success; false on a missing, unknown or malformed argument
 *         (including --ops with a method other than ls).
 */
bool parse_arguments(const std::vector<std::string>& arguments, Options& options,
                     std::string& error);

}  // namespace sttrpsd
