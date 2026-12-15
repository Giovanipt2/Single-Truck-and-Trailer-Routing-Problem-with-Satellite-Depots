/**
 * @file test_support.hpp
 * @brief Minimal shared test infrastructure (no external framework).
 *
 * Every test file includes this header. CHECK() counts checks and failures in
 * global counters; main() in unit_tests.cpp prints the totals and returns 1 if
 * any check failed. Paths are relative to the repository root (g_root), which
 * `make test` passes implicitly by running from the root.
 */
#pragma once

#include <cstdio>
#include <string>

#include "instance.hpp"
#include "json.hpp"

namespace sttrpsd_test {

inline int g_checks = 0;          ///< Number of CHECKs evaluated.
inline int g_failures = 0;        ///< Number of failed CHECKs.
inline std::string g_root = ".";  ///< Repository root (argv[1] of the test binary).

/** @brief Path of a file relative to the repository root. */
inline std::string path(const std::string& relative) { return g_root + "/" + relative; }

/** @brief Path of an edge-case instance in solver/tests/cases. */
inline std::string case_path(const std::string& name) { return path("solver/tests/cases/" + name); }

/** @brief Path of a file in the professor's examples directory. */
inline std::string example_path(const std::string& name) {
    return path("third_party/imtma-2ia-combinopt2026/examples/" + name);
}

/** @brief Path of one of the ten public instances (e.g. "STTRP-25-5-1-rd"). */
inline std::string public_path(const std::string& name) {
    return path("third_party/imtma-2ia-combinopt2026/instances/public/" + name + ".json");
}

/**
 * @brief Builds an instance from inline JSON text.
 * @param text JSON document following the course instance schema.
 * @param[out] instance Result on success.
 * @param[out] error Reason for failure.
 * @return true on success.
 */
inline bool instance_from_text(const std::string& text, sttrpsd::Instance& instance,
                               std::string& error) {
    sttrpsd::json::Value document;
    if (!sttrpsd::json::parse(text, document, error)) return false;
    return sttrpsd::Instance::from_json(document, instance, error);
}

/** @brief Loads an instance file, recording a failed check if it cannot be read. */
sttrpsd::Instance load_or_fail(const std::string& file);

/** @brief Runs the Session 2 tests (main tour and local search); defined in local_search_tests.cpp. */
void run_local_search_tests();

/** @brief Runs the Session 3 tests (giant tour, Split, metaheuristic); defined in meta_tests.cpp. */
void run_meta_tests();

}  // namespace sttrpsd_test

/** @brief Records one check; prints the failing expression and its location. */
#define CHECK(condition)                                                                       \
    do {                                                                                       \
        ++::sttrpsd_test::g_checks;                                                            \
        if (!(condition)) {                                                                    \
            ++::sttrpsd_test::g_failures;                                                      \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
        }                                                                                      \
    } while (0)
