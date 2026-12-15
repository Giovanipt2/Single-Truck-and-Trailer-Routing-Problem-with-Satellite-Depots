/**
 * @file solution_io.hpp
 * @brief Conversion between Solution and the course's solution JSON format.
 *
 * Output contains exactly the schema fields: schema_version, instance,
 * main_route (depot at both ends), truck_routes and metadata {method, seed}
 * (plus "ops" for the local search and "config" for the metaheuristic, to
 * identify the variant that produced the file).
 * Node ids are the original ids of the instance file. No cost is written:
 * the scorer rejects unknown top-level fields; the cost goes to stderr only.
 */
#pragma once

#include <cstdint>
#include <string>

#include "instance.hpp"
#include "solution.hpp"

namespace sttrpsd {

/**
 * @brief Serializes a solution as course-format JSON text.
 * @param instance Problem data (for the name and original ids).
 * @param solution Solution to write.
 * @param method Method name recorded in metadata.
 * @param seed Seed recorded in metadata.
 * @param ops Local search components recorded in metadata.ops; omitted when empty.
 * @param config Metaheuristic configuration recorded in metadata.config; omitted when empty.
 * @return The JSON document, terminated by a newline.
 */
std::string solution_to_json(const Instance& instance, const Solution& solution,
                             const std::string& method, std::uint64_t seed,
                             const std::string& ops = "", const std::string& config = "");

/**
 * @brief Parses a course-format solution (used by the tests to read reference files).
 * @param instance Problem data (to map original ids to dense indices).
 * @param text JSON document.
 * @param[out] solution Result on success.
 * @param[out] error Reason for failure.
 * @return true on success (structure only; call validate() for feasibility).
 */
bool solution_from_json(const Instance& instance, const std::string& text, Solution& solution,
                        std::string& error);

}  // namespace sttrpsd
