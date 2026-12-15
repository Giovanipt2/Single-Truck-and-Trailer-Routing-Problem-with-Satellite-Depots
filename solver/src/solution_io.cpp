/**
 * @file solution_io.cpp
 * @brief Solution JSON writer and reader.
 */
#include "solution_io.hpp"

#include "json.hpp"

namespace sttrpsd {

std::string solution_to_json(const Instance& instance, const Solution& solution,
                             const std::string& method, std::uint64_t seed,
                             const std::string& ops, const std::string& config) {
    const auto id = [&](int node) { return std::to_string(instance.original_id(node)); };
    std::string out = "{\n";
    out += "  \"schema_version\": 1,\n";
    out += "  \"instance\": " + json::quote(instance.name()) + ",\n";
    out += "  \"main_route\": [" + id(Instance::depot());
    for (int satellite : solution.main_tour) out += ", " + id(satellite);
    out += ", " + id(Instance::depot()) + "],\n";
    out += "  \"truck_routes\": [\n";
    for (size_t t = 0; t < solution.trips.size(); ++t) {
        const Trip& trip = solution.trips[t];
        out += "    {\"satellite\": " + id(trip.satellite) + ", \"customers\": [";
        for (size_t k = 0; k < trip.customers.size(); ++k) {
            if (k > 0) out += ", ";
            out += id(trip.customers[k]);
        }
        out += "]}";
        out += (t + 1 < solution.trips.size()) ? ",\n" : "\n";
    }
    out += "  ],\n";
    out += "  \"metadata\": {\"method\": " + json::quote(method) +
           ", \"seed\": " + std::to_string(seed);
    if (!ops.empty()) out += ", \"ops\": " + json::quote(ops);
    if (!config.empty()) out += ", \"config\": " + json::quote(config);
    out += "}\n";
    out += "}\n";
    return out;
}

namespace {

/** @brief Maps one JSON integer id to its dense index. */
bool to_dense(const Instance& instance, const json::Value& value, int& dense, std::string& error) {
    dense = value.is_integer ? instance.dense_index(value.integer) : -1;
    if (dense < 0) {
        error = "unknown or non-integer node id in solution";
        return false;
    }
    return true;
}

}  // namespace

bool solution_from_json(const Instance& instance, const std::string& text, Solution& solution,
                        std::string& error) {
    solution = Solution();
    json::Value document;
    if (!json::parse(text, document, error)) return false;
    const json::Value* main = document.find("main_route");
    const json::Value* trips = document.find("truck_routes");
    if (main == nullptr || trips == nullptr || main->type != json::Value::Type::Array ||
        trips->type != json::Value::Type::Array || main->items.size() < 2) {
        error = "solution needs main_route and truck_routes arrays";
        return false;
    }
    for (size_t k = 0; k < main->items.size(); ++k) {
        int node = -1;
        if (!to_dense(instance, main->items[k], node, error)) return false;
        const bool endpoint = (k == 0 || k + 1 == main->items.size());
        if (endpoint != (node == Instance::depot())) {
            error = "main_route must start and end (only) at the depot";
            return false;
        }
        if (!endpoint) solution.main_tour.push_back(node);
    }
    for (const json::Value& entry : trips->items) {
        const json::Value* satellite = entry.find("satellite");
        const json::Value* customers = entry.find("customers");
        if (satellite == nullptr || customers == nullptr ||
            customers->type != json::Value::Type::Array) {
            error = "each truck route needs satellite and customers";
            return false;
        }
        Trip trip;
        if (!to_dense(instance, *satellite, trip.satellite, error)) return false;
        for (const json::Value& c : customers->items) {
            int node = -1;
            if (!to_dense(instance, c, node, error)) return false;
            trip.customers.push_back(node);
        }
        solution.trips.push_back(trip);
    }
    return true;
}

}  // namespace sttrpsd
