/**
 * @file cli.cpp
 * @brief Implementation of the command-line parser.
 */
#include "cli.hpp"

#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace sttrpsd {

const std::vector<std::string>& available_methods() {
    static const std::vector<std::string> methods = {"greedy"};
    return methods;
}

std::string usage_text() {
    std::string text =
        "Usage: sttrpsd_solver --instance <instance.json> --solution <solution.json>\n"
        "                      [--seed <int>=0] [--time-limit <seconds>=30] [--method <name>]\n"
        "Methods:";
    for (const std::string& name : available_methods()) text += " " + name;
    text += " (default: greedy)\n";
    return text;
}

namespace {

/** @brief Parses a nonnegative decimal integer; rejects signs, spaces and overflow. */
bool parse_seed(const std::string& text, std::uint64_t& value) {
    if (text.empty()) return false;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(text.c_str(), &end, 10);
    if (errno != 0 || *end != '\0') return false;
    value = static_cast<std::uint64_t>(parsed);
    return true;
}

/** @brief Parses a finite, strictly positive number of seconds. */
bool parse_time_limit(const std::string& text, double& value) {
    if (text.empty()) return false;
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (*end != '\0' || !std::isfinite(parsed) || parsed <= 0.0) return false;
    value = parsed;
    return true;
}

}  // namespace

bool parse_arguments(const std::vector<std::string>& arguments, Options& options,
                     std::string& error) {
    bool has_instance = false;
    bool has_solution = false;
    for (size_t i = 0; i < arguments.size(); ++i) {
        const std::string& flag = arguments[i];
        if (flag == "--help" || flag == "-h") {
            options.show_help = true;
            return true;
        }
        if (i + 1 >= arguments.size()) {
            error = "missing value after " + flag;
            return false;
        }
        const std::string& value = arguments[++i];
        if (flag == "--instance") {
            options.instance_path = value;
            has_instance = true;
        } else if (flag == "--solution") {
            options.solution_path = value;
            has_solution = true;
        } else if (flag == "--seed") {
            if (!parse_seed(value, options.seed)) {
                error = "--seed must be a nonnegative integer, got '" + value + "'";
                return false;
            }
        } else if (flag == "--time-limit") {
            if (!parse_time_limit(value, options.time_limit)) {
                error = "--time-limit must be a positive number of seconds, got '" + value + "'";
                return false;
            }
        } else if (flag == "--method") {
            options.method = value;
        } else {
            error = "unknown argument " + flag;
            return false;
        }
    }
    if (!has_instance || !has_solution) {
        error = "--instance and --solution are required";
        return false;
    }
    bool known = false;
    for (const std::string& name : available_methods()) known = known || name == options.method;
    if (!known) {
        error = "unknown method '" + options.method + "'";
        return false;
    }
    return true;
}

}  // namespace sttrpsd
