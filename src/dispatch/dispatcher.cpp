#include "elevator/dispatch/dispatcher.hpp"
#include <cstdlib>
#include <limits>

namespace elevator {
std::optional<int> Dispatcher::selectNearest(int origin, const std::vector<Elevator>& available) {
    std::optional<int> result;
    int distance = std::numeric_limits<int>::max();
    for (const auto& cabin : available) {
        const int candidate = std::abs(cabin.floor() - origin);
        if (candidate < distance || (candidate == distance && (!result || cabin.id() < *result))) {
            result = cabin.id();
            distance = candidate;
        }
    }
    return result;
}
} // namespace elevator
