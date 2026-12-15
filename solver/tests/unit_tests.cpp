/**
 * @file unit_tests.cpp
 * @brief Dependency-free unit tests for the solver modules.
 *
 * Run from the repository root (as `make test` does), or pass the repository
 * root as the first argument. Each failed CHECK prints file:line and the
 * expression; the exit code is 1 if any check failed. The Session 2 tests
 * (main tour and local search) live in local_search_tests.cpp and the
 * Session 3 tests (giant tour, Split, metaheuristic) in meta_tests.cpp; both
 * are run from main() below.
 */
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "cli.hpp"
#include "greedy.hpp"
#include "instance.hpp"
#include "json.hpp"
#include "platform.hpp"
#include "rng.hpp"
#include "solution.hpp"
#include "solution_io.hpp"
#include "timer.hpp"

#include "test_support.hpp"

using namespace sttrpsd;
using namespace sttrpsd_test;

namespace sttrpsd_test {

Instance load_or_fail(const std::string& file) {
    Instance instance;
    std::string error;
    const bool ok = Instance::load(file, instance, error);
    if (!ok) std::fprintf(stderr, "  load error: %s\n", error.c_str());
    CHECK(ok);
    return instance;
}

}  // namespace sttrpsd_test

namespace {

/** @brief Converts dense nodes to original ids. */
std::vector<std::int64_t> ids(const Instance& instance, const std::vector<int>& nodes) {
    std::vector<std::int64_t> out;
    for (int node : nodes) out.push_back(instance.original_id(node));
    return out;
}

/** @brief Original-id view of a trip: {satellite, customer...}. */
std::vector<std::int64_t> trip_ids(const Instance& instance, const Trip& trip) {
    std::vector<std::int64_t> out = {instance.original_id(trip.satellite)};
    for (int c : trip.customers) out.push_back(instance.original_id(c));
    return out;
}

/** @brief Checks the greedy result against expected main tour and trips (original ids). */
void check_greedy(const std::string& file, const std::vector<std::int64_t>& expected_tour,
                  const std::vector<std::vector<std::int64_t>>& expected_trips) {
    const Instance instance = load_or_fail(file);
    const Solution solution = build_greedy(instance);
    std::vector<std::string> errors;
    CHECK(validate(instance, solution, errors));
    CHECK(ids(instance, solution.main_tour) == expected_tour);
    CHECK(solution.trips.size() == expected_trips.size());
    for (size_t t = 0; t < solution.trips.size() && t < expected_trips.size(); ++t) {
        CHECK(trip_ids(instance, solution.trips[t]) == expected_trips[t]);
    }
}

// ---------------------------------------------------------------- rng / timer

void test_rng() {
    Rng a(0), b(0), c(1);
    // Reference values of SplitMix64 for seed 0 (published test vector).
    CHECK(a.next_u64() == 0xE220A8397B1DCDAFULL);
    CHECK(a.next_u64() == 0x6E789E6AA1B965F4ULL);
    b.next_u64();
    b.next_u64();
    CHECK(b.next_u64() == a.next_u64());  // same seed, same sequence
    CHECK(c.next_u64() != Rng(0).next_u64());
    Rng d(42);
    bool in_range = true;
    for (int i = 0; i < 1000; ++i) in_range = in_range && d.uniform_below(7) < 7;
    CHECK(in_range);
    const double u = d.uniform01();
    CHECK(u >= 0.0 && u < 1.0);
}

void test_deadline() {
    CHECK(Deadline::safety_margin(30.0) == 1.5);
    CHECK(Deadline::safety_margin(5.0) == 0.5);
    CHECK(Deadline::safety_margin(0.2) == 0.2);
    const Stopwatch clock;
    const Deadline deadline(clock, 30.0);
    CHECK(deadline.budget_seconds() == 28.5);
    CHECK(!deadline.expired());
    CHECK(Deadline(clock, 0.2).expired());
}

// ----------------------------------------------------------------------- cli

void test_cli() {
    Options options;
    std::string error;
    CHECK(parse_arguments({"--instance", "a b.json", "--solution", "out.json", "--seed", "2",
                           "--time-limit", "30"},
                          options, error));
    CHECK(options.instance_path == "a b.json" && options.seed == 2 && options.time_limit == 30.0);
    CHECK(options.method == "meta");  // the submitted method is the default (harness passes no --method)
    CHECK(options.meta.perturb == "paper" && options.meta.max_daughters < 0);  // paper MS-ELS, by time
    CHECK(options.ops.to_string() == "main,2opt,relocate,resat");
    Options ablation;
    CHECK(parse_arguments({"--instance", "i", "--solution", "o", "--method", "ls", "--ops", "main,2opt"},
                          ablation, error));
    CHECK(ablation.method == "ls" && ablation.ops.to_string() == "main,2opt");
    Options greedy;
    CHECK(parse_arguments({"--instance", "i", "--solution", "o", "--method", "greedy"}, greedy, error));
    CHECK(greedy.method == "greedy");
    Options defaults;
    CHECK(parse_arguments({"--solution", "o", "--instance", "i"}, defaults, error));
    CHECK(defaults.seed == 0 && defaults.time_limit == 30.0);
    Options bad;
    CHECK(!parse_arguments({"--instance", "i"}, bad, error));
    CHECK(!parse_arguments({"--instance", "i", "--solution", "o", "--seed", "-1"}, bad, error));
    CHECK(!parse_arguments({"--instance", "i", "--solution", "o", "--time-limit", "0"}, bad, error));
    CHECK(!parse_arguments({"--instance", "i", "--solution", "o", "--method", "magic"}, bad, error));
    CHECK(!parse_arguments({"--instance", "i", "--solution", "o", "--colour", "x"}, bad, error));
    CHECK(!parse_arguments({"--instance"}, bad, error));
    // --ops: only with ls, known items only, not empty.
    CHECK(!parse_arguments({"--instance", "i", "--solution", "o", "--method", "greedy", "--ops", "main"},
                           bad, error));
    CHECK(!parse_arguments({"--instance", "i", "--solution", "o", "--ops", "swap"}, bad, error));
    CHECK(!parse_arguments({"--instance", "i", "--solution", "o", "--ops", ""}, bad, error));
    Options help;
    CHECK(parse_arguments({"--help"}, help, error) && help.show_help);
}

// ---------------------------------------------------------------------- json

void test_json() {
    json::Value v;
    std::string error;
    CHECK(json::parse("\xEF\xBB\xBF {\"b\": [1, -2.5e1, true, null], \"a\": \"x\\\"y\"}", v, error));
    CHECK(v.find("a") != nullptr && v.find("a")->text == "x\"y");
    const json::Value* b = v.find("b");
    CHECK(b != nullptr && b->items.size() == 4);
    if (b != nullptr && b->items.size() == 4) {
        CHECK(b->items[0].is_integer && b->items[0].integer == 1);
        CHECK(!b->items[1].is_integer && b->items[1].number == -25.0);
        CHECK(b->items[2].boolean);
        CHECK(b->items[3].type == json::Value::Type::Null);
    }
    CHECK(v.find("missing") == nullptr);
    // \u escapes, including a surrogate pair, become UTF-8.
    CHECK(json::parse("\"\\u00e8\\u03a9\\ud83d\\ude00\"", v, error));
    CHECK(v.text == "\xC3\xA8\xCE\xA9\xF0\x9F\x98\x80");
    // Raw UTF-8 is kept, and quote() writes it back unchanged.
    CHECK(json::quote("toy \xCE\xA9 \"q\"\n") == "\"toy \xCE\xA9 \\\"q\\\"\\n\"");
    // Errors.
    CHECK(!json::parse("{\"a\": }", v, error));
    CHECK(!json::parse("[1, 2", v, error));
    CHECK(!json::parse("{} trailing", v, error));
    CHECK(!json::parse("\"\\ud83d\"", v, error));
    CHECK(!json::parse("1e999", v, error));
}

// ------------------------------------------------------------------ instance

void test_instance_toy() {
    const Instance toy = load_or_fail(example_path("toy.json"));
    CHECK(toy.name() == "toy");
    CHECK(toy.num_satellites() == 2 && toy.num_customers() == 4 && toy.num_nodes() == 7);
    CHECK(toy.distance(0, 1) == 2.0 && toy.distance(1, 2) == 6.0);
    CHECK(toy.distance(toy.dense_index(1), toy.dense_index(3)) == 3.0);
    CHECK(toy.demand(toy.dense_index(5)) == 8.0 && toy.demand(0) == 0.0);
    CHECK(toy.original_id(toy.nearest_satellite(toy.dense_index(6))) == 2);
    CHECK(toy.satellites_by_distance(toy.dense_index(3)).size() == 2);
}

void test_instance_shuffled_ids() {
    const Instance instance = load_or_fail(case_path("shuffled_ids.json"));
    // Dense order: depot, satellites by id (3, 7), customers by id (12, 50, 99).
    CHECK(instance.original_id(0) == 100);
    CHECK(instance.original_id(1) == 3 && instance.original_id(2) == 7);
    CHECK(instance.original_id(3) == 12 && instance.original_id(4) == 50 &&
          instance.original_id(5) == 99);
    CHECK(instance.dense_index(99) == 5 && instance.dense_index(1) == -1);
    CHECK(instance.demand(instance.dense_index(50)) == 10.0);
}

void test_instance_rejections() {
    const std::string head = "{\"schema_version\":1,\"name\":\"x\",\"depot\":{\"id\":0,\"x\":0,\"y\":0},"
                             "\"satellites\":[{\"id\":1,\"x\":1,\"y\":0}],";
    const std::string tail = ",\"distance\":{\"type\":\"euclidean\"}}";
    Instance instance;
    std::string error;
    // Valid baseline, with an unknown field that must be ignored.
    CHECK(instance_from_text(head + "\"customers\":[{\"id\":2,\"x\":0,\"y\":1,\"demand\":5}],"
                                    "\"truck_capacity\":10,\"trailer_capacity\":0,\"extra\":[1]" + tail,
                             instance, error));
    // Demand above truck capacity.
    CHECK(!instance_from_text(head + "\"customers\":[{\"id\":2,\"x\":0,\"y\":1,\"demand\":11}],"
                                     "\"truck_capacity\":10,\"trailer_capacity\":5" + tail,
                              instance, error));
    // Total demand above QV + QT.
    CHECK(!instance_from_text(head + "\"customers\":[{\"id\":2,\"x\":0,\"y\":1,\"demand\":8},"
                                     "{\"id\":3,\"x\":0,\"y\":2,\"demand\":8}],"
                                     "\"truck_capacity\":10,\"trailer_capacity\":5" + tail,
                              instance, error));
    // Duplicate id.
    CHECK(!instance_from_text(head + "\"customers\":[{\"id\":1,\"x\":0,\"y\":1,\"demand\":5}],"
                                     "\"truck_capacity\":10,\"trailer_capacity\":0" + tail,
                              instance, error));
    // Non-integer id, missing field, empty customers, wrong schema version.
    CHECK(!instance_from_text(head + "\"customers\":[{\"id\":2.5,\"x\":0,\"y\":1,\"demand\":5}],"
                                     "\"truck_capacity\":10,\"trailer_capacity\":0" + tail,
                              instance, error));
    CHECK(!instance_from_text(head + "\"customers\":[{\"id\":2,\"x\":0,\"y\":1,\"demand\":5}],"
                                     "\"trailer_capacity\":0" + tail,
                              instance, error));
    CHECK(!instance_from_text(head + "\"customers\":[],\"truck_capacity\":10,\"trailer_capacity\":0" + tail,
                              instance, error));
    CHECK(!instance_from_text("{\"schema_version\":2}", instance, error));
    // Unreadable file.
    CHECK(!Instance::load(case_path("does_not_exist.json"), instance, error));
}

void test_instance_metrics() {
    const std::string base = "{\"schema_version\":1,\"name\":\"m\",\"depot\":{\"id\":0,\"x\":0,\"y\":0},"
                             "\"satellites\":[{\"id\":1,\"x\":1,\"y\":1}],"
                             "\"customers\":[{\"id\":2,\"x\":3,\"y\":1,\"demand\":1}],"
                             "\"truck_capacity\":10,\"trailer_capacity\":0,";
    Instance instance;
    std::string error;
    CHECK(instance_from_text(base + "\"distance\":{\"type\":\"rounded_euclidean\"}}", instance, error));
    CHECK(instance.distance(0, 1) == 1.0);  // floor(sqrt(2) + 0.5)
    CHECK(instance_from_text(base + "\"distance\":{\"type\":\"explicit\",\"node_order\":[2,0,1],"
                                    "\"matrix\":[[0,7,4],[7,0,5],[4,5,0]]}}",
                             instance, error));
    CHECK(instance.distance(0, 1) == 5.0 && instance.distance(instance.dense_index(2), 0) == 7.0);
    CHECK(!instance_from_text(base + "\"distance\":{\"type\":\"manhattan\"}}", instance, error));
    // Like the official scorer: explicit matrices must be symmetric, with a zero
    // diagonal and nonnegative entries (the 2-opt delta relies on symmetry).
    CHECK(!instance_from_text(base + "\"distance\":{\"type\":\"explicit\",\"node_order\":[2,0,1],"
                                     "\"matrix\":[[0,7,4],[6,0,5],[4,5,0]]}}",
                              instance, error));
    CHECK(error.find("symmetric") != std::string::npos);
    CHECK(!instance_from_text(base + "\"distance\":{\"type\":\"explicit\",\"node_order\":[2,0,1],"
                                     "\"matrix\":[[1,7,4],[7,0,5],[4,5,0]]}}",
                              instance, error));
    CHECK(!instance_from_text(base + "\"distance\":{\"type\":\"explicit\",\"node_order\":[2,0,1],"
                                     "\"matrix\":[[0,-7,4],[-7,0,5],[4,5,0]]}}",
                              instance, error));
}

// ------------------------------------------------------------------ solution

void test_solution_toy_reference() {
    const Instance toy = load_or_fail(example_path("toy.json"));
    std::string text, error;
    CHECK(read_file(example_path("toy_solution.json"), text));
    Solution reference;
    CHECK(solution_from_json(toy, text, reference, error));
    std::vector<std::string> errors;
    CHECK(validate(toy, reference, errors));
    CHECK(main_tour_cost(toy, reference.main_tour) == 16.0);
    CHECK(std::fabs(evaluate(toy, reference) - 41.54982318546315) < 1e-12);
}

void test_validate_detects_violations() {
    const Instance toy = load_or_fail(example_path("toy.json"));
    const int s1 = toy.dense_index(1), s2 = toy.dense_index(2);
    const int c3 = toy.dense_index(3), c4 = toy.dense_index(4), c5 = toy.dense_index(5),
              c6 = toy.dense_index(6);
    const Solution good{{s1, s2}, {{s1, {c3, c4}}, {s2, {c5}}, {s2, {c6}}}};
    std::vector<std::string> errors;
    CHECK(validate(toy, good, errors));

    Solution missing = good;
    missing.trips.pop_back();  // customer 6 unserved
    CHECK(!validate(toy, missing, errors));
    Solution duplicate = good;
    duplicate.trips[1].customers.push_back(c3);  // customer 3 twice
    CHECK(!validate(toy, duplicate, errors));
    Solution overload = good;
    overload.trips[1].customers.push_back(c6);  // 8 + 7 > 10
    overload.trips.pop_back();
    CHECK(!validate(toy, overload, errors));
    Solution root_absent = good;
    root_absent.main_tour = {s1};  // trips at satellite 2 have no root on the tour
    CHECK(!validate(toy, root_absent, errors));
    Solution repeated = good;
    repeated.main_tour = {s1, s2, s1};
    CHECK(!validate(toy, repeated, errors));
    Solution empty_trip = good;
    empty_trip.trips.push_back(Trip{s1, {}});
    CHECK(!validate(toy, empty_trip, errors));
    Solution empty_tour = good;
    empty_tour.main_tour.clear();
    CHECK(!validate(toy, empty_tour, errors));
    Solution wrong_node = good;
    wrong_node.trips[0].customers.push_back(s2);  // a satellite inside a trip
    CHECK(!validate(toy, wrong_node, errors));
    // An unused satellite on the main tour is allowed (and charged).
    const Solution extra_satellite{{s1, s2}, {{s1, {c3, c4}}, {s1, {c5}}, {s1, {c6}}}};
    CHECK(validate(toy, extra_satellite, errors));
}

void test_solution_json_roundtrip() {
    const Instance instance = load_or_fail(case_path("shuffled_ids.json"));
    const Solution solution = build_greedy(instance);
    const std::string text = solution_to_json(instance, solution, "greedy", 7);
    CHECK(text.find("\"main_route\": [100, 3, 7, 100]") != std::string::npos);
    CHECK(text.find("\"metadata\": {\"method\": \"greedy\", \"seed\": 7}") != std::string::npos);
    const std::string with_ops = solution_to_json(instance, solution, "ls", 0, "main,2opt");
    CHECK(with_ops.find("\"metadata\": {\"method\": \"ls\", \"seed\": 0, \"ops\": \"main,2opt\"}") !=
          std::string::npos);
    CHECK(text.find("cost") == std::string::npos);
    Solution back;
    std::string error;
    CHECK(solution_from_json(instance, text, back, error));
    CHECK(back.main_tour == solution.main_tour && back.trips.size() == solution.trips.size());
}

// -------------------------------------------------------------------- greedy

void test_greedy_toy_acceptance() {
    check_greedy(example_path("toy.json"), {1, 2}, {{1, 3, 4}, {2, 5}, {2, 6}});
    const Instance toy = load_or_fail(example_path("toy.json"));
    CHECK(std::fabs(evaluate(toy, build_greedy(toy)) - 41.54982318546315) < 1e-12);
}

void test_greedy_edge_cases() {
    check_greedy(case_path("minimal_readme.json"), {1}, {{1, 2}});
    const Instance tiny = load_or_fail(case_path("minimal_readme.json"));
    CHECK(evaluate(tiny, build_greedy(tiny)) == 10.0);  // single-customer trip: 2 * 3 + 2 * 2

    check_greedy(case_path("capacity_exact.json"), {1}, {{1, 2, 3}});
    check_greedy(case_path("capacity_over.json"), {1}, {{1, 2}, {1, 3}});
    check_greedy(case_path("demand_equals_capacity.json"), {1}, {{1, 2}, {1, 3}});
    check_greedy(case_path("ties.json"), {1, 2}, {{1, 4, 3, 5}, {2, 6}});
    check_greedy(case_path("unused_satellite.json"), {1}, {{1, 4, 3}});
    check_greedy(case_path("shuffled_ids.json"), {3, 7}, {{3, 12}, {7, 99, 50}});
    check_greedy(case_path("real_values.json"), {1}, {{1, 4}, {1, 2, 3}});
}

void test_trivial_fallback() {
    const char* files[] = {"minimal_readme.json", "capacity_exact.json", "capacity_over.json",
                           "demand_equals_capacity.json", "ties.json", "unused_satellite.json",
                           "shuffled_ids.json", "real_values.json"};
    for (const char* file : files) {
        const Instance instance = load_or_fail(case_path(file));
        const Solution trivial = build_trivial(instance);
        std::vector<std::string> errors;
        CHECK(validate(instance, trivial, errors));
        CHECK(static_cast<int>(trivial.trips.size()) == instance.num_customers());
    }
    const Instance toy = load_or_fail(example_path("toy.json"));
    std::vector<std::string> errors;
    CHECK(validate(toy, build_trivial(toy), errors));
}

}  // namespace

/** @brief Runs every test; argv[1] optionally gives the repository root. */
int main(int argc, char** argv) {
    if (argc > 1) g_root = argv[1];
    test_rng();
    test_deadline();
    test_cli();
    test_json();
    test_instance_toy();
    test_instance_shuffled_ids();
    test_instance_rejections();
    test_instance_metrics();
    test_solution_toy_reference();
    test_validate_detects_violations();
    test_solution_json_roundtrip();
    test_greedy_toy_acceptance();
    test_greedy_edge_cases();
    test_trivial_fallback();
    run_local_search_tests();
    run_meta_tests();
    std::printf("unit tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
