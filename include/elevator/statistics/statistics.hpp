#pragma once

#include "elevator/model/request.hpp"
#include <cstddef>
#include <optional>
#include <vector>

namespace elevator {
enum class EventType { Created, Assigned, Arrived, DoorsOpened, DoorsClosed, Boarded, Completed };
struct Event {
    Tick tick;
    EventType type;
    std::optional<int> elevator_id;
    std::optional<RequestId> request_id;
    int floor;
};
struct Metrics {
    std::size_t created = 0;
    std::size_t completed = 0;
    std::size_t unfinished = 0;
    std::optional<double> average_wait;
    std::optional<Tick> maximum_wait;
    std::optional<double> average_ride;
};
class Statistics {
public:
    [[nodiscard]] static Metrics compute(const std::vector<Request>& requests);
};
} // namespace elevator
