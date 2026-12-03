#pragma once
#include "elevator/model/request.hpp"
namespace elevator {
struct ScheduledRequest {
    Tick tick;
    int origin;
    int destination;
};
} // namespace elevator
