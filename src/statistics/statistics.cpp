#include "elevator/statistics/statistics.hpp"
#include <algorithm>

namespace elevator {
Metrics Statistics::compute(const std::vector<Request>& requests) {
    Metrics result;
    result.created = requests.size();
    double wait_sum = 0, ride_sum = 0;
    std::size_t boarded = 0;
    Tick max_wait = 0;
    for (const auto& request : requests) {
        if (request.boarded_at) {
            const Tick wait = *request.boarded_at - request.created_at;
            wait_sum += static_cast<double>(wait);
            max_wait = std::max(max_wait, wait);
            ++boarded;
        }
        if (request.completed_at) {
            ride_sum += static_cast<double>(*request.completed_at - *request.boarded_at);
            ++result.completed;
        }
    }
    result.unfinished = result.created - result.completed;
    if (boarded != 0) {
        result.average_wait = wait_sum / static_cast<double>(boarded);
        result.maximum_wait = max_wait;
    }
    if (result.completed != 0) result.average_ride = ride_sum / static_cast<double>(result.completed);
    return result;
}
} // namespace elevator
