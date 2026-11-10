/**
 * @file solution.cpp
 * @brief Full cost evaluation and feasibility validation.
 */
#include "solution.hpp"

namespace sttrpsd {

double main_tour_cost(const Instance& instance, const std::vector<int>& main_tour) {
    double cost = 0.0;
    int previous = Instance::depot();
    for (int satellite : main_tour) {
        cost += instance.distance(previous, satellite);
        previous = satellite;
    }
    cost += instance.distance(previous, Instance::depot());
    return cost;
}

double trip_cost(const Instance& instance, const Trip& trip) {
    double cost = 0.0;
    int previous = trip.satellite;
    for (int customer : trip.customers) {
        cost += instance.distance(previous, customer);
        previous = customer;
    }
    cost += instance.distance(previous, trip.satellite);  // return leg, always charged
    return cost;
}

double trip_load(const Instance& instance, const Trip& trip) {
    double load = 0.0;
    for (int customer : trip.customers) load += instance.demand(customer);
    return load;
}

double evaluate(const Instance& instance, const Solution& solution) {
    double cost = main_tour_cost(instance, solution.main_tour);
    for (const Trip& trip : solution.trips) cost += trip_cost(instance, trip);
    return cost;
}

bool validate(const Instance& instance, const Solution& solution, std::vector<std::string>& errors) {
    errors.clear();

    // Main tour: at least one satellite, only satellites, none repeated.
    std::vector<bool> in_tour(static_cast<size_t>(instance.num_nodes()), false);
    if (solution.main_tour.empty()) errors.push_back("main tour visits no satellite");
    for (int node : solution.main_tour) {
        if (!instance.is_satellite(node)) {
            errors.push_back("main tour contains a non-satellite node");
        } else if (in_tour[static_cast<size_t>(node)]) {
            errors.push_back("satellite " + std::to_string(instance.original_id(node)) +
                             " visited twice on the main tour");
        } else {
            in_tour[static_cast<size_t>(node)] = true;
        }
    }

    // Trips: nonempty, rooted on the main tour, customers only, within capacity.
    std::vector<int> times_served(static_cast<size_t>(instance.num_nodes()), 0);
    const double limit = instance.truck_capacity() + capacity_tolerance(instance.truck_capacity());
    for (size_t t = 0; t < solution.trips.size(); ++t) {
        const Trip& trip = solution.trips[t];
        const std::string label = "trip " + std::to_string(t);
        if (!instance.is_satellite(trip.satellite)) {
            errors.push_back(label + " is not rooted at a satellite");
        } else if (!in_tour[static_cast<size_t>(trip.satellite)]) {
            errors.push_back(label + " uses a satellite absent from the main tour");
        }
        if (trip.customers.empty()) errors.push_back(label + " is empty");
        bool only_customers = true;
        for (int node : trip.customers) {
            if (!instance.is_customer(node)) {
                only_customers = false;
            } else {
                ++times_served[static_cast<size_t>(node)];
            }
        }
        if (!only_customers) {
            errors.push_back(label + " contains a non-customer node");
        } else if (trip_load(instance, trip) > limit) {
            errors.push_back(label + " exceeds truck capacity");
        }
    }

    // Coverage: every customer exactly once.
    for (int k = 0; k < instance.num_customers(); ++k) {
        const int c = instance.customer(k);
        const int count = times_served[static_cast<size_t>(c)];
        if (count != 1) {
            errors.push_back("customer " + std::to_string(instance.original_id(c)) + " served " +
                             std::to_string(count) + " times");
        }
    }
    return errors.empty();
}

}  // namespace sttrpsd
