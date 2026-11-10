/**
 * @file instance.hpp
 * @brief Immutable problem data and the preprocessing done when it is read.
 *
 * Node numbering. The file identifies nodes by arbitrary integer ids. Inside
 * the solver every node gets a dense index:
 *   - 0                    : main depot
 *   - 1 .. p               : satellites, sorted by increasing original id
 *   - p+1 .. p+n           : customers, sorted by increasing original id
 * Because the order inside each category follows the original ids, "break
 * ties by the smallest id" is the same as "break ties by the smallest dense
 * index". original_id() converts back when the solution is written.
 */
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "json.hpp"

namespace sttrpsd {

/** @brief Capacity tolerance used by the official scorer: 1e-9 * max(1, Q). */
double capacity_tolerance(double capacity);

/** @brief Read-only STTRPSD instance with a precomputed distance matrix. */
class Instance {
public:
    /** @brief Instance name, copied verbatim into the solution file. */
    const std::string& name() const { return name_; }

    /** @brief Number of satellites p. */
    int num_satellites() const { return num_satellites_; }
    /** @brief Number of customers n. */
    int num_customers() const { return num_customers_; }
    /** @brief Total number of nodes 1 + p + n. */
    int num_nodes() const { return 1 + num_satellites_ + num_customers_; }

    /** @brief Dense index of the main depot (always 0). */
    static constexpr int depot() { return 0; }
    /** @brief Dense index of the k-th satellite, k in [0, p). */
    int satellite(int k) const { return 1 + k; }
    /** @brief Dense index of the k-th customer, k in [0, n). */
    int customer(int k) const { return 1 + num_satellites_ + k; }
    /** @brief True if @p node is a satellite. */
    bool is_satellite(int node) const { return node >= 1 && node <= num_satellites_; }
    /** @brief True if @p node is a customer. */
    bool is_customer(int node) const { return node > num_satellites_ && node < num_nodes(); }

    /** @brief Travel distance between two dense nodes (row-major contiguous matrix). */
    double distance(int a, int b) const {
        return distances_[static_cast<size_t>(a) * static_cast<size_t>(num_nodes()) +
                          static_cast<size_t>(b)];
    }

    /** @brief Demand of a node (0 for the depot and satellites). */
    double demand(int node) const { return demands_[static_cast<size_t>(node)]; }
    /** @brief Truck capacity QV (the only capacity checked per trip). */
    double truck_capacity() const { return truck_capacity_; }
    /** @brief Trailer capacity QT (only used in the total-demand check at load time). */
    double trailer_capacity() const { return trailer_capacity_; }

    /** @brief Original file id of a dense node. */
    std::int64_t original_id(int node) const { return original_ids_[static_cast<size_t>(node)]; }
    /** @brief Dense index of an original id, or -1 if unknown. */
    int dense_index(std::int64_t original) const;

    /** @brief Satellite closest to customer @p c (ties: smallest id). */
    int nearest_satellite(int c) const { return satellites_by_distance(c).front(); }
    /** @brief All satellites sorted by distance to customer @p c (ties: smallest id). */
    const std::vector<int>& satellites_by_distance(int c) const {
        return satellites_by_distance_[static_cast<size_t>(c - customer(0))];
    }

    // Extension points for Session 2 (not implemented yet):
    //  - k-nearest-neighbour lists between customers, to restrict relocate/swap moves;
    //  - a cache of main-tour costs keyed by the set of open satellites, to evaluate
    //    open/close-satellite moves quickly.

    /**
     * @brief Builds an instance from a parsed JSON document.
     * @param document Parsed instance file.
     * @param[out] instance Result on success.
     * @param[out] error Reason why the file is not a valid instance.
     * @return true on success.
     */
    static bool from_json(const json::Value& document, Instance& instance, std::string& error);

    /**
     * @brief Reads and parses an instance file.
     * @param utf8_path Path of the JSON file.
     * @param[out] instance Result on success.
     * @param[out] error Reason for failure (I/O, JSON syntax or contract violation).
     * @return true on success.
     */
    static bool load(const std::string& utf8_path, Instance& instance, std::string& error);

private:
    std::string name_;
    int num_satellites_ = 0;
    int num_customers_ = 0;
    double truck_capacity_ = 0.0;
    double trailer_capacity_ = 0.0;
    std::vector<std::int64_t> original_ids_;             // dense -> original
    std::unordered_map<std::int64_t, int> dense_of_;     // original -> dense
    std::vector<double> xs_, ys_;                        // coordinates by dense index
    std::vector<double> demands_;                        // by dense index
    std::vector<double> distances_;                      // num_nodes x num_nodes, row-major
    std::vector<std::vector<int>> satellites_by_distance_;  // per customer (offset customer(0))

    void compute_preprocessing();
};

}  // namespace sttrpsd
