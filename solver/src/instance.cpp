/**
 * @file instance.cpp
 * @brief Instance reading, validation and preprocessing.
 */
#include "instance.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

#include "platform.hpp"

namespace sttrpsd {

double capacity_tolerance(double capacity) { return 1e-9 * std::max(1.0, capacity); }

int Instance::dense_index(std::int64_t original) const {
    const auto it = dense_of_.find(original);
    return it == dense_of_.end() ? -1 : it->second;
}

namespace {

/** @brief A node as read from the file, before dense renumbering. */
struct RawNode {
    std::int64_t id = 0;
    double x = 0.0;
    double y = 0.0;
    double demand = 0.0;
};

/** @brief Reads a finite number member; sets @p error if absent or not a number. */
bool read_number(const json::Value& object, const std::string& key, const std::string& where,
                 double& out, std::string& error) {
    const json::Value* value = object.find(key);
    if (value == nullptr || value->type != json::Value::Type::Number) {
        error = where + "." + key + " must be a number";
        return false;
    }
    out = value->number;
    return true;
}

/** @brief Reads one node object (id, x, y and, for customers, demand). */
bool read_node(const json::Value& object, const std::string& where, bool is_customer,
               RawNode& node, std::string& error) {
    if (object.type != json::Value::Type::Object) {
        error = where + " must be an object";
        return false;
    }
    const json::Value* id = object.find("id");
    if (id == nullptr || id->type != json::Value::Type::Number || !id->is_integer) {
        error = where + ".id must be an integer";
        return false;
    }
    node.id = id->integer;
    if (!read_number(object, "x", where, node.x, error)) return false;
    if (!read_number(object, "y", where, node.y, error)) return false;
    if (is_customer) {
        if (!read_number(object, "demand", where, node.demand, error)) return false;
        if (!(node.demand > 0.0)) {
            error = where + ".demand must be positive";
            return false;
        }
    }
    return true;
}

/** @brief Reads a nonempty array of nodes. */
bool read_node_array(const json::Value& document, const std::string& key, bool is_customer,
                     std::vector<RawNode>& nodes, std::string& error) {
    const json::Value* array = document.find(key);
    if (array == nullptr || array->type != json::Value::Type::Array || array->items.empty()) {
        error = key + " must be a nonempty array";
        return false;
    }
    for (size_t i = 0; i < array->items.size(); ++i) {
        RawNode node;
        const std::string where = key + "[" + std::to_string(i) + "]";
        if (!read_node(array->items[i], where, is_customer, node, error)) return false;
        nodes.push_back(node);
    }
    return true;
}

}  // namespace

bool Instance::from_json(const json::Value& document, Instance& instance, std::string& error) {
    instance = Instance();
    if (document.type != json::Value::Type::Object) {
        error = "instance must be a JSON object";
        return false;
    }
    const json::Value* version = document.find("schema_version");
    if (version == nullptr || !version->is_integer || version->integer != 1) {
        error = "schema_version must be the integer 1";
        return false;
    }
    const json::Value* name = document.find("name");
    if (name == nullptr || name->type != json::Value::Type::String || name->text.empty()) {
        error = "name must be a nonempty string";
        return false;
    }
    instance.name_ = name->text;
    if (!read_number(document, "truck_capacity", "instance", instance.truck_capacity_, error) ||
        !read_number(document, "trailer_capacity", "instance", instance.trailer_capacity_, error)) {
        return false;
    }
    if (!(instance.truck_capacity_ > 0.0) || instance.trailer_capacity_ < 0.0) {
        error = "truck_capacity must be positive and trailer_capacity nonnegative";
        return false;
    }

    RawNode depot;
    const json::Value* depot_object = document.find("depot");
    if (depot_object == nullptr) {
        error = "depot is missing";
        return false;
    }
    if (!read_node(*depot_object, "depot", false, depot, error)) return false;
    std::vector<RawNode> satellites, customers;
    if (!read_node_array(document, "satellites", false, satellites, error)) return false;
    if (!read_node_array(document, "customers", true, customers, error)) return false;

    // Dense numbering: depot, then satellites and customers sorted by original id.
    const auto by_id = [](const RawNode& a, const RawNode& b) { return a.id < b.id; };
    std::sort(satellites.begin(), satellites.end(), by_id);
    std::sort(customers.begin(), customers.end(), by_id);
    std::vector<RawNode> nodes;
    nodes.push_back(depot);
    nodes.insert(nodes.end(), satellites.begin(), satellites.end());
    nodes.insert(nodes.end(), customers.begin(), customers.end());

    instance.num_satellites_ = static_cast<int>(satellites.size());
    instance.num_customers_ = static_cast<int>(customers.size());
    for (size_t k = 0; k < nodes.size(); ++k) {
        if (!instance.dense_of_.emplace(nodes[k].id, static_cast<int>(k)).second) {
            error = "duplicate node id " + std::to_string(nodes[k].id);
            return false;
        }
        instance.original_ids_.push_back(nodes[k].id);
        instance.xs_.push_back(nodes[k].x);
        instance.ys_.push_back(nodes[k].y);
        instance.demands_.push_back(nodes[k].demand);
    }

    // Input feasibility, exactly as the official loader checks it.
    double total_demand = 0.0;
    for (const RawNode& c : customers) {
        if (c.demand > instance.truck_capacity_ + capacity_tolerance(instance.truck_capacity_)) {
            error = "customer " + std::to_string(c.id) + " demand exceeds truck capacity";
            return false;
        }
        total_demand += c.demand;
    }
    const double combined = instance.truck_capacity_ + instance.trailer_capacity_;
    if (total_demand > combined + capacity_tolerance(combined)) {
        error = "total demand exceeds truck plus trailer capacity";
        return false;
    }

    // Distance matrix.
    const json::Value* distance = document.find("distance");
    const json::Value* type = distance == nullptr ? nullptr : distance->find("type");
    if (type == nullptr || type->type != json::Value::Type::String) {
        error = "distance.type is missing";
        return false;
    }
    const size_t n = nodes.size();
    instance.distances_.assign(n * n, 0.0);
    if (type->text == "euclidean" || type->text == "rounded_euclidean") {
        const bool rounded = type->text == "rounded_euclidean";
        for (size_t a = 0; a < n; ++a) {
            for (size_t b = 0; b < n; ++b) {
                const double dx = instance.xs_[a] - instance.xs_[b];
                const double dy = instance.ys_[a] - instance.ys_[b];
                double d = std::sqrt(dx * dx + dy * dy);
                if (rounded) d = std::floor(d + 0.5);  // official rule: floor(d + 0.5)
                instance.distances_[a * n + b] = d;
            }
        }
    } else if (type->text == "explicit") {
        const json::Value* order = distance->find("node_order");
        const json::Value* matrix = distance->find("matrix");
        if (order == nullptr || matrix == nullptr || order->type != json::Value::Type::Array ||
            matrix->type != json::Value::Type::Array || order->items.size() != n ||
            matrix->items.size() != n) {
            error = "explicit distances need node_order and an n x n matrix";
            return false;
        }
        std::vector<int> dense_row(n);
        std::unordered_set<int> seen;
        for (size_t i = 0; i < n; ++i) {
            const json::Value& id = order->items[i];
            const int dense = id.is_integer ? instance.dense_index(id.integer) : -1;
            if (dense < 0 || !seen.insert(dense).second) {
                error = "distance.node_order must list every node id exactly once";
                return false;
            }
            dense_row[i] = dense;
        }
        for (size_t i = 0; i < n; ++i) {
            const json::Value& row = matrix->items[i];
            if (row.type != json::Value::Type::Array || row.items.size() != n) {
                error = "distance.matrix must be n x n";
                return false;
            }
            for (size_t j = 0; j < n; ++j) {
                if (row.items[j].type != json::Value::Type::Number || row.items[j].number < 0.0) {
                    error = "distance.matrix entries must be nonnegative numbers";
                    return false;
                }
                instance.distances_[static_cast<size_t>(dense_row[i]) * n +
                                    static_cast<size_t>(dense_row[j])] = row.items[j].number;
            }
        }
        // Same rules as the official scorer. Symmetry is also what makes the
        // 2-opt delta valid: a reversed segment keeps the length of its inner arcs.
        for (size_t a = 0; a < n; ++a) {
            if (instance.distances_[a * n + a] != 0.0) {
                error = "explicit distance matrix diagonal must be zero";
                return false;
            }
            for (size_t b = 0; b < a; ++b) {
                if (instance.distances_[a * n + b] != instance.distances_[b * n + a]) {
                    error = "explicit distance matrix must be symmetric";
                    return false;
                }
            }
        }
    } else {
        error = "unsupported distance.type '" + type->text + "'";
        return false;
    }

    instance.compute_preprocessing();
    return true;
}

void Instance::compute_preprocessing() {
    // Satellites sorted by distance for each customer; ties by smallest id,
    // i.e. smallest dense index. front() is the nearest satellite.
    satellites_by_distance_.assign(static_cast<size_t>(num_customers_), {});
    for (int k = 0; k < num_customers_; ++k) {
        const int c = customer(k);
        std::vector<int>& order = satellites_by_distance_[static_cast<size_t>(k)];
        for (int s = 0; s < num_satellites_; ++s) order.push_back(satellite(s));
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            if (distance(c, a) != distance(c, b)) return distance(c, a) < distance(c, b);
            return a < b;
        });
    }
}

bool Instance::load(const std::string& utf8_path, Instance& instance, std::string& error) {
    std::string content;
    if (!read_file(utf8_path, content)) {
        error = "cannot read instance file '" + utf8_path + "'";
        return false;
    }
    json::Value document;
    if (!json::parse(content, document, error)) {
        error = "invalid JSON in '" + utf8_path + "': " + error;
        return false;
    }
    if (!from_json(document, instance, error)) {
        error = "invalid instance '" + utf8_path + "': " + error;
        return false;
    }
    return true;
}

}  // namespace sttrpsd
